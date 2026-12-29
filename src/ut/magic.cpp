// Where the game keeps Link's hearts full, the stronghold among them, it only fills his magic when he comes in. This keeps
// the magic full there too.

#include <algorithm>

#include "recomp.h"

// Every frame in those areas, where the game looks at whether the hearts are full
extern "C" void ut_magic_full(uint8_t* rdram) {
    const gpr save = (gpr)(int32_t)0x80149D90;
    constexpr int magic_level = 0x32, magic = 0x33, magic_state = 0xADE, idle = 0, lens = 7, other_drain = 8;
    // 7 and 8 are items that use magic for as long as they're on. A spell counts the magic down to what's left after it, which would never end if it was filled meanwhile
    int state = MEM_H(magic_state, save), level = MEM_BU(magic_level, save);
    if (level == 0 || (state != idle && state != lens && state != other_drain)) return;
    MEM_B(magic, save) = (int8_t)(std::min(level, 2) * 0x30);
}
