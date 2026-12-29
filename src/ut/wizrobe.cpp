// The fire and ice a Wizzrobe leaves on the floor. They are drawn at the height of the collision and only where the picture of
// the floor is at that depth, almost exactly. The Abyssal Arena's paint is a little above its stone, so the fire was only seen
// on the paint, and which parts of it flickered with the camera. This allows a larger distance, see RasterPS.hlsl.

#include "recomp.h"

extern "C" void ut_floor_magic(uint8_t* rdram, gpr play, int on) {
    constexpr int xlu = 0x2D0, distance = 10;
    gpr gfx = MEM_W(0, play), list = MEM_W(xlu, gfx);
    MEM_W(0, list) = 0xEE000000; // the depth for this drawing
    MEM_W(4, list) = on ? 0x5A5A0000 | distance * 16 : 0;
    MEM_W(xlu, gfx) = ADD32(list, 8);
}
