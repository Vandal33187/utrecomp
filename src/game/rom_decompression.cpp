#include <algorithm>
#include <cassert>
#include <cstring>
#include <fstream>

#include "librecomp/game.hpp"
#include "recomp.h"
#include "tml_game.h"

void naive_copy(std::span<uint8_t> dst, std::span<const uint8_t> src) {
    for (size_t i = 0; i < src.size(); i++) {
        dst[i] = src[i];
    }
}

void yaz0_decompress(std::span<const uint8_t> input, std::span<uint8_t> output) {
    size_t input_pos = 0;
    size_t output_pos = 0;

    size_t input_size = input.size();
    size_t output_size = output.size();

    while (input_pos < input_size) {
        int32_t layoutBitIndex = 0;
        uint8_t layoutBits = input[input_pos++];

        while (layoutBitIndex < 8 && input_pos < input_size && output_pos < output_size) {
            if (layoutBits & 0x80) {
                output[output_pos++] = input[input_pos++];
            } else {
                int32_t firstByte = input[input_pos++];
                int32_t secondByte = input[input_pos++];
                uint32_t bytes = firstByte << 8 | secondByte;
                uint32_t offset = (bytes & 0x0FFF) + 1;
                uint32_t length;

                // Check how the group length is encoded
                if ((firstByte & 0xF0) == 0) {
                    // 3 byte encoding, 0RRRNN
                    int32_t thirdByte = input[input_pos++];
                    length = thirdByte + 0x12;
                } else {
                    // 2 byte encoding, NRRR
                    length = ((bytes & 0xF000) >> 12) + 2;
                }

                naive_copy(output.subspan(output_pos, length), output.subspan(output_pos - offset, length));
                output_pos += length;
            }

            layoutBitIndex++;
            layoutBits <<= 1;
        }
    }
}

#ifdef _MSC_VER
inline uint32_t byteswap(uint32_t val) {
    return _byteswap_ulong(val);
}
#else
constexpr uint32_t byteswap(uint32_t val) {
    return __builtin_bswap32(val);
}
#endif

struct DmaDataEntry {
    uint32_t vrom_start;
    uint32_t vrom_end;
    uint32_t rom_start;
    uint32_t rom_end;

    void bswap() {
        vrom_start = byteswap(vrom_start);
        vrom_end = byteswap(vrom_end);
        rom_start = byteswap(rom_start);
        rom_end = byteswap(rom_end);
    }
};

namespace {
    constexpr size_t dma_data_rom_addr = game::dmadata_rom;

    // ROM file table, up to the empty entry that ends it
    std::vector<DmaDataEntry> dma_entries(std::span<const uint8_t> rom) {
        std::vector<DmaDataEntry> entries{};
        while (dma_data_rom_addr + (entries.size() + 1) * sizeof(DmaDataEntry) <= rom.size()) {
            DmaDataEntry entry{};
            memcpy(&entry, rom.data() + dma_data_rom_addr + entries.size() * sizeof(DmaDataEntry),
                   sizeof(DmaDataEntry));
            entry.bswap();
            if (entry.vrom_end == 0 && !entries.empty()) {
                break;
            }
            entries.push_back(entry);
        }
        return entries;
    }

    // a file's contents into output, which is the file's size. Copied if stored uncompressed, Yaz0 otherwise.
    bool unpack(std::span<const uint8_t> rom, const DmaDataEntry& entry, std::span<uint8_t> output) {
        if (entry.rom_end == 0) {
            if (entry.rom_start + output.size() > rom.size()) {
                return false;
            }
            memcpy(output.data(), rom.data() + entry.rom_start, output.size());
            return true;
        }
        if (entry.rom_end > rom.size() || entry.rom_start + 0x10 > entry.rom_end ||
            memcmp(rom.data() + entry.rom_start, "Yaz0", 4) != 0) {
            return false;
        }
        size_t data_start = entry.rom_start + 0x10;
        yaz0_decompress(rom.subspan(data_start, entry.rom_end - data_start), output);
        return true;
    }
} // namespace

// lays every file out at its vrom address, same as tools/romtool.py does for the recompiler
std::vector<uint8_t> tml::decompress_rom(std::span<const uint8_t> compressed_rom) {
    if (compressed_rom.size() < dma_data_rom_addr) {
        assert(false);
        return {};
    }

    std::vector<DmaDataEntry> entries = dma_entries(compressed_rom);
    size_t content_end = 0;
    for (const DmaDataEntry& entry : entries) {
        content_end = std::max<size_t>(content_end, entry.vrom_end);
    }
    content_end = (content_end + 0x1000 - 1) & -0x1000;

    std::vector<uint8_t> ret{};
    ret.resize(content_end);

    for (DmaDataEntry& entry : entries) {
        size_t size = entry.vrom_end - entry.vrom_start;
        if (size == 0) {
            continue;
        }
        if (!unpack(compressed_rom, entry, std::span{ ret }.subspan(entry.vrom_start, size))) {
            assert(false);
            return {};
        }
        entry.rom_start = entry.vrom_start;
        entry.rom_end = 0;
    }

    for (size_t i = 0; i < entries.size(); i++) {
        DmaDataEntry entry = entries[i];
        entry.bswap();
        memcpy(ret.data() + dma_data_rom_addr + i * sizeof(DmaDataEntry), &entry, sizeof(DmaDataEntry));
    }

    return ret;
}

std::vector<uint8_t> tml::rom_file(std::span<const uint8_t> rom, uint32_t vrom_start) {
    for (const DmaDataEntry& entry : dma_entries(rom)) {
        if (entry.vrom_start == vrom_start && entry.vrom_end > vrom_start) {
            std::vector<uint8_t> file(entry.vrom_end - entry.vrom_start);
            return unpack(rom, entry, file) ? file : std::vector<uint8_t>{};
        }
    }
    return {};
}

// loads a whole ROM file into the patch's RDRAM, which uses host byte order within each word
extern "C" void recomp_load_rom_file(uint8_t* rdram, recomp_context* ctx) {
    std::vector<uint8_t> file = tml::rom_file(recomp::get_rom(), static_cast<uint32_t>(ctx->r5));
    ctx->r2 = 0;
    if (file.empty() || file.size() != static_cast<uint32_t>(ctx->r6)) {
        return;
    }
    for (size_t i = 0; i < file.size(); i++) {
        MEM_B(i, ctx->r4) = file[i];
    }
    ctx->r2 = 1;
}
