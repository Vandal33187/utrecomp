#pragma once

#include <string>
#include <vector>

namespace ut {
    // link.bin of a mod, empty for none. The mod's id is for its options. From any thread.
    void link_model_set(const std::string& mod, std::vector<char> file);
    std::string link_model_mod(); // the mod it came from, empty without one
    // Where a limb of Link (1 to 21) was drawn last: three axes in hundredths, then the place. False if it wasn't.
    bool link_limb(int limb, float axes_and_place[16]);
    // voice.bin of a mod, see link_voice.cpp
    void link_voice_set(std::vector<char> file);
    void link_voice_mix(int16_t* samples, size_t count, uint32_t rate); // into what the game plays, from the audio thread
    void visor_light(uint32_t play, const float place[3], const float ahead[3], uint32_t color); // for the frame that's drawn, visor.cpp
    int mod_choice(const std::string& mod, const char* option); // what's picked in a mod's list, 0 without one
}
