// The voice and steps of who's drawn in place of Link (voice.bin in an .rtz).
//
// voice.bin, little endian: "VOX1", sample rate, number of clips, for each clip its first sample and length, 34 events with a
// count and up to 15 clips one of which is picked, then the samples, 16 bit mono. Events 0 to 31 are Link's voice by the
// sound's number, 32 and 33 steps on hard and soft ground. An event with count 255 stays Link's. "VOX2" has the events twice,
// for the child as well.
//
// "VOXG" has no sounds of its own: 32 numbers of the game's sounds, 16 bit, that are played for those of Link's voice.
// 0 stays Link's.

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>

#include "recomp.h"

#include "game.h"
#include "link_model.h"

namespace {
constexpr int event_count = 34, event_hard = 32, event_soft = 33;
constexpr uint32_t save_age = 0x80149D94;

struct Voice {
    uint32_t rate = 0;
    std::vector<std::pair<uint32_t, uint32_t>> clips;
    uint8_t events[2][event_count][16]{}; // for each age
    std::vector<int16_t> samples;
    uint16_t games[32]{}; // sounds of the game
    bool from_game = false;
};
struct Playing {
    std::shared_ptr<const Voice> voice;
    int clip = -1;
    double at = 0;
    float volume = 1;
};

std::mutex mutex;
std::shared_ptr<const Voice> current;
Playing speaking, steps[3];
int last_clip = -1;

// Returns true if Link's own sound isn't wanted
bool play(int event, bool child) {
    std::string mod = ut::link_model_mod();
    if (mod.empty() || ut::mod_choice(mod, "voice") != 0) return false;
    std::lock_guard lock{ mutex };
    if (!current || current->from_game) return false;
    const uint8_t* clips = current->events[child][event];
    int count = clips[0];
    if (count == 255) return false;
    if (count == 0) return true;
    int clip = clips[1 + rand() % count];
    if (count > 1 && clip == last_clip) clip = clips[1 + rand() % count];
    last_clip = clip;
    if (event >= event_hard) {
        static int next = 0;
        steps[next = (next + 1) % 3] = { current, clip, 0.0, 0.3f };
    } else {
        // some sounds are asked for in every frame, they go on
        static int last_event = -1;
        if (speaking.clip >= 0 && event == last_event && speaking.at < speaking.voice->rate * 0.35) return true;
        last_event = event;
        speaking = { current, clip, 0.0, 0.75f };
    }
    return true;
}

// The game's sound that's played instead, 0 for Link's own. -1 if it still goes on.
int games_sound(int event) {
    std::string mod = ut::link_model_mod();
    if (mod.empty() || ut::mod_choice(mod, "voice") != 0) return 0;
    std::lock_guard lock{ mutex };
    if (!current || !current->from_game || event >= 32 || current->games[event] == 0) return 0;
    static int last_event = -1; // some are asked for in every frame
    static std::chrono::steady_clock::time_point last_time;
    auto now = std::chrono::steady_clock::now();
    if (event == last_event && now - last_time < std::chrono::milliseconds(350)) return -1;
    last_event = event;
    last_time = now;
    return current->games[event];
}

void mix(Playing& sound, int16_t* samples, size_t count, uint32_t rate) {
    if (sound.clip < 0) return;
    auto [first, length] = sound.voice->clips[sound.clip];
    const int16_t* from = sound.voice->samples.data() + first;
    double step = (double)sound.voice->rate / rate;
    for (size_t i = 0; i + 1 < count; i += 2) {
        size_t n = (size_t)sound.at;
        if (n + 1 >= length) {
            sound.clip = -1;
            return;
        }
        float part = (float)(sound.at - (double)n);
        float value = (from[n] * (1 - part) + from[n + 1] * part) * sound.volume;
        for (int side = 0; side < 2; side++) samples[i + side] = (int16_t)std::clamp(samples[i + side] + value, -32768.0f, 32767.0f);
        sound.at += step;
    }
}
} // namespace

void ut::link_voice_set(std::vector<char> file) {
    auto voice = std::make_shared<Voice>();
    if (file.size() == 4 + sizeof(voice->games) && memcmp(file.data(), "VOXG", 4) == 0) {
        memcpy(voice->games, file.data() + 4, sizeof(voice->games));
        voice->from_game = true;
        std::lock_guard lock{ mutex };
        current = voice;
        return;
    }
    uint32_t header[2]{};
    size_t at = 12;
    bool good = file.size() > at && (memcmp(file.data(), "VOX1", 4) == 0 || memcmp(file.data(), "VOX2", 4) == 0);
    bool ages = good && file[3] == '2';
    if (good) {
        memcpy(header, file.data() + 4, 8);
        voice->rate = header[0];
        good = header[0] >= 4000 && header[1] > 0 && header[1] < 255 && file.size() >= at + header[1] * 8 + sizeof(voice->events[0]) * (ages ? 2 : 1);
    }
    if (good) {
        voice->clips.resize(header[1]);
        for (auto& [first, length] : voice->clips) {
            memcpy(&first, file.data() + at, 4);
            memcpy(&length, file.data() + at + 4, 4);
            at += 8;
        }
        for (int age = 0; age < 2; age++) {
            memcpy(voice->events[age], file.data() + at, sizeof(voice->events[age]));
            if (age == 1 || ages) at += sizeof(voice->events[age]);
        }
        voice->samples.resize((file.size() - at) / 2);
        memcpy(voice->samples.data(), file.data() + at, voice->samples.size() * 2);
        for (auto& [first, length] : voice->clips) good &= (uint64_t)first + length <= voice->samples.size();
        for (auto& events : voice->events) {
            for (auto& event : events) {
                if (event[0] == 255) continue;
                good &= event[0] <= 15;
                for (int i = 1; good && i <= event[0]; i++) good &= event[i] < voice->clips.size();
            }
        }
    }
    std::lock_guard lock{ mutex };
    current = good ? voice : nullptr;
}

void ut::link_voice_mix(int16_t* samples, size_t count, uint32_t rate) {
    std::lock_guard lock{ mutex };
    mix(speaking, samples, count, rate);
    for (Playing& step : steps) mix(step, samples, count, rate);
}

// A sound of Link's voice, true if it was replaced
extern "C" int ut_link_voice(uint8_t* rdram, recomp_context* ctx, gpr actor, uint32_t sound) {
    if (MEM_BU(2, actor) != 2 || (sound & 0xF000) != 0x6000 || (sound & 0x7FF) >= 0x40) return 0; // others' voices come after his
    if (getenv("UT_LIMBS") != nullptr) fprintf(stderr, "VOICE %X\n", sound);
    if (int instead = games_sound(sound & 0x1F); instead != 0) {
        if (instead > 0) game::play_sound(rdram, ctx, (uint32_t)actor, instead);
        return 1;
    }
    return play(sound & 0x1F, MEM_W(0, (gpr)(int32_t)save_age) != 0);
}

// The same for a step. Water, lava, ladders and iron boots keep their sound, and so does a child's.
extern "C" int ut_link_step(uint8_t* rdram, gpr link) {
    if (MEM_W(0, (gpr)(int32_t)save_age) != 0 || MEM_B(0x153, link) == 1) return 0;
    int ground = MEM_HU(0x8A2, link);
    if ((ground >= 4 && ground <= 7) || ground == 10 || ground >= 12) return 0;
    return play(ground == 1 || ground == 3 || ground == 8 ? event_soft : event_hard, false);
}
