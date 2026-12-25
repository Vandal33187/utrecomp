#include <array>
#include <cstring>
#include <fstream>

#include "librecomp/game.hpp"
#include "tml_game.h"
#include "tml_config.h"
#include "tml_support.h"

// Applies the game's bps to a vanilla rom so players just pick their OoT rom. Same format and checks as
// tools/romtool.py.

namespace {
    std::vector<uint8_t> read_file(const std::filesystem::path& path) {
        std::ifstream file{ path, std::ios::binary };
        if (!file.good()) {
            return {};
        }
        return std::vector<uint8_t>{ std::istreambuf_iterator<char>(file), {} };
    }

    uint32_t crc32(const uint8_t* data, size_t size) {
        static const std::array<uint32_t, 256> table = [] {
            std::array<uint32_t, 256> t{};
            for (uint32_t i = 0; i < 256; i++) {
                uint32_t c = i;
                for (int k = 0; k < 8; k++) {
                    c = (c & 1) ? 0xEDB88320 ^ (c >> 1) : c >> 1;
                }
                t[i] = c;
            }
            return t;
        }();

        uint32_t crc = 0xFFFFFFFF;
        for (size_t i = 0; i < size; i++) {
            crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
        }
        return crc ^ 0xFFFFFFFF;
    }

    uint32_t read_u32_le(const uint8_t* p) {
        return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
    }

    // v64 and n64 roms get swapped to big endian
    bool normalize(std::vector<uint8_t>& rom) {
        if (rom.size() < 4) {
            return false;
        }
        if (rom[0] == 0x80 && rom[1] == 0x37 && rom[2] == 0x12 && rom[3] == 0x40) {
            return true;
        }
        if (rom[0] == 0x37 && rom[1] == 0x80 && rom[2] == 0x40 && rom[3] == 0x12) {
            for (size_t i = 0; i + 1 < rom.size(); i += 2) {
                std::swap(rom[i], rom[i + 1]);
            }
            return true;
        }
        if (rom[0] == 0x40 && rom[1] == 0x12 && rom[2] == 0x37 && rom[3] == 0x80) {
            for (size_t i = 0; i + 3 < rom.size(); i += 4) {
                std::swap(rom[i], rom[i + 3]);
                std::swap(rom[i + 1], rom[i + 2]);
            }
            return true;
        }
        return false;
    }

    struct Reader {
        const std::vector<uint8_t>& data;
        size_t pos;

        uint64_t vint() {
            uint64_t value = 0, shift = 1;
            while (pos < data.size()) {
                uint8_t x = data[pos++];
                value += (x & 0x7F) * shift;
                if (x & 0x80) {
                    break;
                }
                shift <<= 7;
                value += shift;
            }
            return value;
        }
    };

    bool apply_bps(const std::vector<uint8_t>& src, const std::vector<uint8_t>& patch, std::vector<uint8_t>& out) {
        if (patch.size() < 16 || memcmp(patch.data(), "BPS1", 4) != 0) {
            return false;
        }
        size_t footer = patch.size() - 12;
        if (crc32(patch.data(), patch.size() - 4) != read_u32_le(&patch[footer + 8])) {
            return false;
        }

        Reader r{ patch, 4 };
        uint64_t src_size = r.vint();
        uint64_t dst_size = r.vint();
        r.pos += r.vint();
        if (src_size != src.size()) {
            return false;
        }

        out.assign(dst_size, 0);
        size_t o = 0, src_rel = 0, dst_rel = 0;
        while (r.pos < footer) {
            uint64_t cmd = r.vint();
            size_t length = (cmd >> 2) + 1;
            if (o + length > out.size()) {
                return false;
            }
            switch (cmd & 3) {
                case 0:
                    if (o + length > src.size()) {
                        return false;
                    }
                    memcpy(&out[o], &src[o], length);
                    break;
                case 1:
                    if (r.pos + length > footer) {
                        return false;
                    }
                    memcpy(&out[o], &patch[r.pos], length);
                    r.pos += length;
                    break;
                case 2: {
                    uint64_t off = r.vint();
                    src_rel += (off & 1) ? -(int64_t)(off >> 1) : (int64_t)(off >> 1);
                    if (src_rel + length > src.size()) {
                        return false;
                    }
                    memcpy(&out[o], &src[src_rel], length);
                    src_rel += length;
                    break;
                }
                case 3: {
                    uint64_t off = r.vint();
                    dst_rel += (off & 1) ? -(int64_t)(off >> 1) : (int64_t)(off >> 1);
                    if (dst_rel >= o) {
                        return false;
                    }
                    // can overlap
                    for (size_t i = 0; i < length; i++) {
                        out[o + i] = out[dst_rel++];
                    }
                    break;
                }
            }
            o += length;
        }

        return crc32(out.data(), out.size()) == read_u32_le(&patch[footer + 4]);
    }

    std::filesystem::path find_patch() {
        for (const auto& path : { tml::get_program_path() / game::patch_file, tml::get_asset_path(game::patch_file),
                                  tml::get_app_folder_path() / game::patch_file }) {
            if (std::filesystem::exists(path)) {
                return path;
            }
        }
        return {};
    }
} // namespace

tml::RomPatchResult tml::patch_base_rom(const std::filesystem::path& rom_path, const std::filesystem::path& out_path) {
    std::filesystem::path patch_path = find_patch();
    if (patch_path.empty()) {
        return RomPatchResult::MissingPatch;
    }

    std::vector<uint8_t> patch = read_file(patch_path);
    std::vector<uint8_t> rom = read_file(rom_path);
    if (patch.size() < 16 || !normalize(rom)) {
        return RomPatchResult::NotBase;
    }

    // the patch has the crc of the rom it expects
    if (crc32(rom.data(), rom.size()) != read_u32_le(&patch[patch.size() - 12])) {
        return RomPatchResult::NotBase;
    }

    std::vector<uint8_t> patched;
    if (!apply_bps(rom, patch, patched)) {
        return RomPatchResult::BadPatch;
    }

    std::ofstream out{ out_path, std::ios::binary };
    out.write(reinterpret_cast<const char*>(patched.data()), patched.size());
    return out.good() ? RomPatchResult::Patched : RomPatchResult::BadPatch;
}

std::string tml::import_rom(const std::filesystem::path& path, std::u8string& game_id) {
    std::filesystem::path patched_path = get_app_folder_path() / "patched.z64";
    switch (patch_base_rom(path, patched_path)) {
        case RomPatchResult::Patched: break;
        case RomPatchResult::MissingPatch: return game::missing_patch;
        case RomPatchResult::BadPatch: return game::bad_patch;
        case RomPatchResult::NotBase: patched_path.clear(); break;
    }

    auto result = recomp::select_rom(patched_path.empty() ? path : patched_path, game_id);
    if (!patched_path.empty()) {
        std::error_code error;
        std::filesystem::remove(patched_path, error);
    }
    using Error = recomp::RomValidationError;
    switch (result) {
        case Error::Good: return {};
        case Error::FailedToOpen: return "Failed to open ROM file.";
        case Error::NotARom: return "This is not a valid ROM file.";
        case Error::IncorrectRom: return game::wrong_rom;
        case Error::NotYet: return "This game isn't supported yet.";
        case Error::IncorrectVersion: return game::other_version;
        case Error::OtherError: break;
    }
    return "An unknown error has occurred.";
}
