// The ROM is compressed. Mods that hook into the game's functions are made from the original code, so the runtime wants
// it the way the game sees it: every file at its own address.

#include <algorithm>
#include <cstring>

#include "mods.h"

static uint32_t word(std::span<const uint8_t> data, size_t at) {
    return data[at] << 24 | data[at + 1] << 16 | data[at + 2] << 8 | data[at + 3];
}

static void unpack(std::span<const uint8_t> in, uint8_t* out, size_t size) { // Yaz0
    size_t from = 16, to = 0;
    while (to < size && from < in.size()) {
        uint8_t flags = in[from++];
        for (int bit = 7; bit >= 0 && to < size && from < in.size(); bit--) {
            if (flags >> bit & 1) {
                out[to++] = in[from++];
                continue;
            }
            if (from + 1 >= in.size()) return;
            size_t back = ((in[from] & 0xF) << 8 | in[from + 1]) + 1, count = in[from] >> 4;
            from += 2;
            if (count == 0) {
                if (from >= in.size()) return;
                count = in[from++] + 0x12;
            } else {
                count += 2;
            }
            if (back > to) return;
            for (; count > 0 && to < size; count--, to++) out[to] = out[to - back];
        }
    }
}

std::vector<uint8_t> ut::decompress_rom(std::span<const uint8_t> rom) {
    constexpr size_t files = 0x111F0;
    std::vector<uint8_t> out;
    for (size_t at = files; at + 16 <= rom.size(); at += 16) { // address, its end, place in the ROM, its end if compressed
        uint32_t start = word(rom, at), end = word(rom, at + 4), from = word(rom, at + 8), from_end = word(rom, at + 12);
        if (end == 0) break;
        if (end <= start || end > 0x8000000 || from >= rom.size()) continue;
        if (out.size() < end) out.resize(end);
        size_t size = end - start;
        if (from_end == 0) memcpy(&out[start], &rom[from], std::min(size, rom.size() - from));
        else if (from_end > from && from_end <= rom.size()) unpack(rom.subspan(from, from_end - from), &out[start], size);
    }
    return out;
}
