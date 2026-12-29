#include "setup.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <mutex>
#include <optional>
#include <system_error>

#include "librecomp/game.hpp"
#include "miniz.h"
#include "nfd.h"
#ifdef _WIN32
#define NFD_TEXT(text) L##text
#else
#define NFD_TEXT(text) text
#endif

#include "settings.h"

namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;

namespace {
constexpr uint32_t base_crc = 0xCD16C529; // Ocarina of Time, NTSC 1.0
constexpr uint32_t hack_crc = 0x627C0746; // Ultimate Trial 1.2.3
constexpr size_t largest = 80 << 20; // of any file that's read

std::mutex mutex;
ut::Setup state;
Bytes base_rom, patch_file; // main thread

uint32_t crc(const uint8_t* data, size_t size) { return (uint32_t)mz_crc32(MZ_CRC32_INIT, data, size); }

uint32_t little(const Bytes& data, size_t at) {
    return data[at] | data[at + 1] << 8 | data[at + 2] << 16 | (uint32_t)data[at + 3] << 24;
}

void say(const std::string& message, bool problem) {
    fprintf(stderr, "setup: %s\n", message.c_str());
    std::lock_guard lock{ mutex };
    state.message = message;
    state.problem = problem;
}

Bytes read(const fs::path& path) {
    std::error_code error;
    auto size = fs::file_size(path, error);
    if (error || size == 0 || size > largest) return {};
    Bytes data(size);
    std::ifstream file{ path, std::ios::binary };
    file.read((char*)data.data(), (std::streamsize)size);
    return file ? data : Bytes{};
}

bool is_patch(const Bytes& data) { return data.size() > 20 && memcmp(data.data(), "BPS1", 4) == 0; }

// to the order it has in the cartridge (.z64), false if it's no ROM
bool order_rom(Bytes& data) {
    if (data.size() < 0x1000 || data.size() % 4 != 0) return false;
    const std::array<uint8_t, 4> start{ data[0], data[1], data[2], data[3] };
    if (start == std::array<uint8_t, 4>{ 0x80, 0x37, 0x12, 0x40 }) return true;
    if (start == std::array<uint8_t, 4>{ 0x37, 0x80, 0x40, 0x12 }) { // .v64
        for (size_t i = 0; i < data.size(); i += 2) std::swap(data[i], data[i + 1]);
        return true;
    }
    if (start == std::array<uint8_t, 4>{ 0x40, 0x12, 0x37, 0x80 }) { // .n64
        for (size_t i = 0; i < data.size(); i += 4) std::reverse(&data[i], &data[i] + 4);
        return true;
    }
    return false;
}

// The runtime checks it once more and keeps its own copy
bool store(const Bytes& rom) {
    fs::path path = ut::config_folder() / "patched.tmp";
    {
        std::ofstream file{ path, std::ios::binary };
        file.write((const char*)rom.data(), (std::streamsize)rom.size());
        file.close();
        if (!file) {
            std::error_code error;
            fs::remove(path, error);
            say("The patched game couldn't be written. Is the disk full?", true);
            return false;
        }
    }
    bool good = recomp::select_rom(path, ut::rom_id()) == recomp::RomValidationError::Good;
    std::error_code error;
    fs::remove(path, error);
    recomp::check_all_stored_roms();
    ut::setup_check();
    if (!good || !ut::setup_state().ready) {
        say("The patched game couldn't be stored.", true);
        return false;
    }
    base_rom = {};
    patch_file = {};
    return true;
}

// What's wrong with a file, or nothing
std::optional<std::string> take(Bytes data) {
    if (is_patch(data)) {
        size_t end = data.size() - 12;
        if (crc(data.data(), data.size() - 4) != little(data, end + 8)) return "This patch file is damaged. Download it again.";
        if (little(data, end + 4) != hack_crc || little(data, end) != base_crc) {
            return "This patch is for another hack or version. It has to be the one of Ultimate Trial 1.2.3 for the N64.";
        }
        patch_file = std::move(data);
        return {};
    }
    if (!order_rom(data)) return "This is neither an N64 ROM nor a .bps patch.";
    uint32_t found = crc(data.data(), data.size());
    if (found == base_crc) {
        base_rom = std::move(data);
        return {};
    }
    if (found == hack_crc) {
        if (store(data)) say("This ROM is patched already. The game is ready.", false);
        return {};
    }
    if (memcmp(&data[0x20], "THE LEGEND OF ZELDA", 19) == 0) {
        return "This is another version of Ocarina of Time, or a changed one. It has to be the American 1.0.";
    }
    if (memcmp(&data[0x20], "ZELDA ULTIMATE TRIAL", 20) == 0) return "This isn't version 1.2.3 of Ultimate Trial for the N64.";
    return "This is another game. It has to be Ocarina of Time, the American version 1.0.";
}

// The files in a .zip that could be meant
std::vector<Bytes> unzip(const Bytes& zip) {
    std::vector<Bytes> out;
    mz_zip_archive archive{};
    if (!mz_zip_reader_init_mem(&archive, zip.data(), zip.size(), 0)) return out;
    for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&archive) && out.size() < 8; i++) {
        mz_zip_archive_file_stat stat;
        if (!mz_zip_reader_file_stat(&archive, i, &stat) || stat.m_is_directory || stat.m_uncomp_size > largest) continue;
        std::string kind = ut::utf8(fs::path(stat.m_filename).extension());
        std::transform(kind.begin(), kind.end(), kind.begin(), [](unsigned char c) { return (char)tolower(c); });
        if (kind != ".bps" && kind != ".z64" && kind != ".n64" && kind != ".v64") continue;
        Bytes data(stat.m_uncomp_size);
        if (mz_zip_reader_extract_to_mem(&archive, i, data.data(), data.size(), 0)) out.push_back(std::move(data));
    }
    mz_zip_reader_end(&archive);
    return out;
}

// after files were added: says what's missing, or makes the game
void next_step() {
    {
        std::lock_guard lock{ mutex };
        if (state.ready) return;
        state.rom = !base_rom.empty();
        state.patch = !patch_file.empty();
    }
    if (base_rom.empty() && patch_file.empty()) return;
    if (patch_file.empty()) return say("That's the right ROM. Now the patch of Ultimate Trial 1.2.3 is missing.", false);
    if (base_rom.empty()) return say("That's the right patch. Now the Ocarina of Time ROM is missing.", false);
    Bytes patched = ut::apply_bps(base_rom, patch_file);
    if (patched.empty() || crc(patched.data(), patched.size()) != hack_crc) return say("The patch couldn't be applied.", true);
    if (store(patched)) say("The patch is applied. The game is ready.", false);
}
} // namespace

// https://www.romhacking.net/documents/746/ : a list of pieces to copy from the ROM, the patch or what's written already
Bytes ut::apply_bps(const Bytes& rom, const Bytes& patch) {
    if (!is_patch(patch)) return {};
    const size_t end = patch.size() - 12;
    size_t at = 4;
    bool good = true;
    auto number = [&] {
        uint64_t value = 0, shift = 1;
        for (int i = 0; i < 9; i++) {
            if (at >= end) break;
            uint8_t byte = patch[at++];
            value += (byte & 0x7F) * shift;
            if (byte & 0x80) return value;
            shift <<= 7;
            value += shift;
        }
        good = false;
        return uint64_t(0);
    };
    uint64_t from_size = number(), to_size = number(), notes = number();
    if (!good || from_size != rom.size() || to_size > largest || notes > end - at) return {};
    at += notes;
    Bytes out(to_size);
    size_t to = 0;
    int64_t from_rom = 0, from_out = 0;
    while (at < end) {
        uint64_t command = number(), length = (command >> 2) + 1;
        if (!good || length > out.size() - to) return {};
        int kind = command & 3;
        if (kind == 0) { // the same place in the ROM
            if (to + length > rom.size()) return {};
            memcpy(&out[to], &rom[to], length);
        } else if (kind == 1) { // from the patch
            if (length > end - at) return {};
            memcpy(&out[to], &patch[at], length);
            at += length;
        } else { // from anywhere in the ROM or what's written
            uint64_t step = number();
            if (!good || step >> 1 > largest) return {};
            int64_t& from = kind == 2 ? from_rom : from_out;
            from += step & 1 ? -(int64_t)(step >> 1) : (int64_t)(step >> 1);
            if (from < 0) return {};
            if (kind == 2) {
                if (from + length > rom.size()) return {};
                memcpy(&out[to], &rom[from], length);
            } else {
                if ((uint64_t)from >= to) return {};
                for (uint64_t i = 0; i < length; i++) out[to + i] = out[from + i]; // they may overlap
            }
            from += (int64_t)length;
        }
        to += length;
    }
    return to == out.size() ? out : Bytes{};
}

ut::Setup ut::setup_state() {
    std::lock_guard lock{ mutex };
    return state;
}

bool ut::launcher_open() {
    std::lock_guard lock{ mutex };
    return state.launcher;
}

void ut::set_launcher(bool open) {
    std::lock_guard lock{ mutex };
    state.launcher = open;
}

void ut::setup_check() {
    bool ready = recomp::is_rom_valid(ut::rom_id());
    std::lock_guard lock{ mutex };
    state.ready = ready;
}

void ut::setup_add(const fs::path& path) {
    if (setup_state().ready) return;
    Bytes data = read(path);
    if (data.empty()) return say("This file can't be read, or it's too large.", true);
    std::optional<std::string> wrong;
    if (memcmp(data.data(), "PK\3\4", std::min<size_t>(4, data.size())) == 0) {
        std::vector<Bytes> files = unzip(data);
        if (files.empty()) return say("There's no ROM and no .bps patch in this .zip.", true);
        bool any = false;
        for (Bytes& file : files) {
            std::optional<std::string> about = take(std::move(file));
            any |= !about;
            if (about) wrong = about;
        }
        if (any) wrong.reset(); // others may lie next to the right one
    } else {
        wrong = take(std::move(data));
    }
    if (wrong) return say(*wrong, true);
    next_step();
}

void ut::setup_look_in(const fs::path& folder) {
    std::error_code error;
    int looked = 0;
    for (fs::directory_iterator i{ folder, error }, end; !error && i != end && looked < 16; i.increment(error)) {
        std::string kind = ut::utf8(i->path().extension());
        std::transform(kind.begin(), kind.end(), kind.begin(), [](unsigned char c) { return (char)tolower(c); });
        std::error_code ignored;
        if ((kind != ".bps" && kind != ".z64" && kind != ".n64" && kind != ".v64") || !i->is_regular_file(ignored)) continue;
        looked++;
        Bytes data = read(i->path());
        if (!data.empty()) take(std::move(data));
        if (setup_state().ready) return;
    }
    next_step();
}

void ut::setup_choose_file() {
    nfdnchar_t* path = nullptr;
    const nfdnfilteritem_t filter[] = { { NFD_TEXT("ROM or patch"), NFD_TEXT("z64,n64,v64,bps,zip") } };
    nfdresult_t result = NFD_OpenDialogN(&path, filter, 1, nullptr);
    if (result == NFD_ERROR) {
        return say("The file window can't be opened here. Put the ROM and the patch next to the program and start it again.", true);
    }
    if (result != NFD_OKAY) return;
    fs::path chosen = path;
    NFD_FreePathN(path);
    setup_add(chosen);
}
