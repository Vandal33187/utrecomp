#pragma once

// Where sunlight lands in the title clearing, for the light baked into the room on load (patches/title_light.c) and
// the shafts the UI draws over it (src/ui/ui_launcher_light.cpp)

// clearing center, on the ground at the stump
#define TITLE_CLEARING_X -1060.0f
#define TITLE_CLEARING_Y -335.0f
#define TITLE_CLEARING_Z 100.0f

#define TITLE_SHAFT_COUNT 7
// length of each shaft from its foot toward the sun, and its foot height above the ground
#define TITLE_SHAFT_LENGTH 1000.0f
#define TITLE_SHAFT_FOOT 40.0f

typedef struct TitleShaft {
    // where it lands and how wide it is there
    float groundX;
    float groundZ;
    float width;
    float strength;
    // brighten and dim timing, like leaves moving overhead
    float phase;
} TitleShaft;

// around the stump, the clearing's back wall is close behind it
static const TitleShaft kTitleShafts[TITLE_SHAFT_COUNT] = {
    { -802.0f, 314.0f, 190.0f, 0.75f, 0.0f },   { -1012.0f, 282.0f, 240.0f, 1.0f, 1.7f },
    { -1064.0f, 64.0f, 140.0f, 0.6f, 3.1f },    { -1266.0f, 25.0f, 220.0f, 0.9f, 4.4f },
    { -1210.0f, -218.0f, 160.0f, 0.65f, 2.3f }, { -801.0f, 470.0f, 300.0f, 0.7f, 5.2f },
    { -1384.0f, -255.0f, 170.0f, 0.6f, 0.9f },
};

// toward the sun from a shaft's foot, away from the camera and to its right, unit length
static const float kTitleSunDir[3] = { -0.473f, 0.88f, 0.052f };
