// Losing heart containers (mod "Gameplay Extras"). Link dies, is back in the stronghold, catches his breath, and then a heart
// container comes out, gets smaller and is gone, with the sound of getting one played backwards.
//
// The bean seller sells them, and how many were bought is what the game goes by, for the price as well. Losing one takes one off
// there too, so it's for sale again. What was lost costs a quarter less.
//
// The sound is music the game makes as it plays, not a recording. So the first time it's played with nothing to be heard,
// while Link catches his breath, and kept in a file next to the settings.

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>

#include "ap.h"
#include "game.h"
#include "ut.h"

using namespace game;

#define act_out func_80029510
#define show_held func_80082D70
#define play_motion func_8009654C
#define motion_length func_800947A4
#define set_up_clear func_800879DC
#define play_fanfare func_800DA060
extern "C" {
recomp_func_t act_out; // (play, 0, action)
recomp_func_t show_held; // (link), what the hands look like
recomp_func_t play_motion; // (play, skeleton, motion, speed, from, to, mode, blend)
recomp_func_t motion_length; // (motion)
recomp_func_t set_up_clear; // (graphics)
recomp_func_t play_fanfare; // (music)
}

// ---- the sound ----

namespace {
struct {
    std::mutex mutex;
    std::vector<int16_t> samples; // both sides, forward
    uint32_t rate = 0;
    enum { Quiet, Listens, Plays } state = Quiet;
    double at = 0;
    bool from_file = false;
} sound;
std::filesystem::path sound_file;
constexpr float longest = 3.2f; // seconds

// Without the silence around it. False if there's nothing.
bool trim() {
    auto loud = [&](size_t i) { return std::abs(sound.samples[i]) > 60; };
    size_t first = 0, last = sound.samples.size();
    while (first < last && !loud(first)) first++;
    while (last > first && !loud(last - 1)) last--;
    first &= ~(size_t)1;
    last = std::min((last + 1) & ~(size_t)1, first + (size_t)(sound.rate * longest) * 2);
    if (last - first < sound.rate) return false;
    sound.samples = std::vector<int16_t>(sound.samples.begin() + first, sound.samples.begin() + std::min(last, sound.samples.size()));
    return true;
}
bool sound_known() {
    std::lock_guard lock{ sound.mutex };
    if (sound.state == sound.Listens) return false;
    if (sound.samples.empty() && !sound.from_file) {
        sound.from_file = true;
        std::ifstream file{ sound_file, std::ios::binary };
        char mark[4];
        uint32_t rate = 0, count = 0;
        if (file.read(mark, 4) && memcmp(mark, "HRT1", 4) == 0 && file.read((char*)&rate, 4) && file.read((char*)&count, 4) && rate >= 8000 && rate <= 96000 && count <= 96000 * 8) {
            std::vector<int16_t> samples(count & ~1u);
            if (file.read((char*)samples.data(), samples.size() * 2)) sound.samples = std::move(samples), sound.rate = rate;
        }
    }
    return !sound.samples.empty();
}
void sound_listen() {
    std::lock_guard lock{ sound.mutex };
    sound.samples.clear();
    sound.state = sound.Listens;
}
void sound_heard(bool good) {
    std::lock_guard lock{ sound.mutex };
    if (sound.state != sound.Listens) return;
    sound.state = sound.Quiet;
    if (!good || !trim()) {
        sound.samples.clear();
        return;
    }
    std::ofstream file{ sound_file, std::ios::binary };
    uint32_t count = (uint32_t)sound.samples.size();
    file.write("HRT1", 4).write((const char*)&sound.rate, 4).write((const char*)&count, 4).write((const char*)sound.samples.data(), count * 2);
}
float sound_play() { // seconds
    std::lock_guard lock{ sound.mutex };
    if (sound.samples.empty() || sound.rate == 0) return 0;
    sound.state = sound.Plays;
    sound.at = 0;
    return (float)sound.samples.size() / 2 / sound.rate;
}
} // namespace

void ut::hearts_init(const std::filesystem::path& folder) { sound_file = folder / "heart_sound.bin"; }

// What the game wants to be heard, both sides
void ut::hearts_mix(int16_t* samples, size_t count, uint32_t rate) {
    std::lock_guard lock{ sound.mutex };
    if (sound.state == sound.Listens) {
        sound.rate = rate;
        if (sound.samples.size() < (size_t)rate * 2 * 8) sound.samples.insert(sound.samples.end(), samples, samples + count);
        std::fill(samples, samples + count, (int16_t)0);
    } else if (sound.state == sound.Plays) {
        size_t length = sound.samples.size() / 2;
        double step = (double)sound.rate / rate;
        for (size_t i = 0; i + 1 < count; i += 2) {
            size_t n = (size_t)sound.at;
            if (n + 1 >= length) {
                sound.state = sound.Quiet;
                return;
            }
            float part = (float)(sound.at - (double)n), fade = std::min({ (float)n / 1500, (float)(length - n) / 600, 1.0f });
            for (int side = 0; side < 2; side++) {
                float now = sound.samples[(length - 1 - n) * 2 + side], next = sound.samples[(length - 2 - n) * 2 + side];
                samples[i + side] = (int16_t)std::clamp(samples[i + side] * (1 - 0.6f * fade) + (now * (1 - part) + next * part) * fade, -32768.0f, 32767.0f);
            }
            sound.at += step;
        }
    }
}

// ---- what is lost ----

namespace {
constexpr int scene_stronghold = 0xB;
constexpr uint32_t bean_slot = 0x8010CE43; // where the number of bought ones is
constexpr uint32_t kept = save_scenes + 6 * 0x1C + 0x10, mark = 0x48000000; // an unused word of a scene's flags: to lose, and lost
constexpr int prices[] = { 25, 25, 50, 50, 75, 75, 100, 100, 100, 125, 125, 150, 150, 175, 175, 200, 200 };

struct Lost {
    int waiting = 0, gone = 0;
};
Lost load(uint8_t* rdram) {
    uint32_t word = game::word(rdram, kept);
    if ((word & 0xFF000000) != mark) return {};
    return { (int)(word >> 8 & 0xFF), (int)(word & 0xFF) };
}
void store(uint8_t* rdram, Lost lost) { MEM_W(0, at(kept)) = (int32_t)(mark | (uint32_t)std::clamp(lost.waiting, 0, 255) << 8 | (uint32_t)std::clamp(lost.gone, 0, 255)); }
uint32_t bought(uint8_t* rdram) { return save_ammo + MEM_BU(0, at(bean_slot)); }
int how_many(uint8_t* rdram, int wanted) {
    int hearts = MEM_H(0, at(save_health_capacity)) / 16;
    return std::max(std::min({ wanted, hearts - ut::hearts_kept, (int)MEM_B(0, at(bought(rdram))) }), 0);
}
int cheaper(int price) { return (price * 3 + 2) / 4; }
bool on() { return ut::hearts_on && !ap::plays_file(); } // there they are checks
} // namespace

// Link dies and there's no fairy
extern "C" void ut_hearts_death(uint8_t* rdram) {
    if (!on()) return;
    Lost lost = load(rdram);
    if (how_many(rdram, ut::hearts_lost) == 0) return;
    lost.waiting = ut::hearts_lost;
    store(rdram, lost);
}

// The price, before it's compared with what Link has and when it's paid
extern "C" int ut_hearts_price(uint8_t* rdram, int price, int pays) {
    Lost lost = load(rdram);
    if (!on() || lost.gone == 0) return price;
    if (pays) {
        lost.gone--;
        store(rdram, lost);
    }
    return cheaper(price);
}

// The bean seller's offer was loaded. The price is in it as a number.
void game::hearts_text(uint8_t* rdram, uint32_t play, int id) {
    constexpr uint32_t play_text = 0xFE88, play_text_size = 0x103D8;
    if (id < 0x405E || id > 0x4066 || id == 0x405F || !on() || load(rdram).gone == 0) return;
    int count = MEM_B(0, at(bought(rdram)));
    if (count < 0 || count >= (int)std::size(prices)) return;
    int size = MEM_W(0, at(play + play_text_size));
    if (size <= 0 || size > 0x500) return;
    std::string text;
    for (int i = 0; i < size; i++) text += (char)MEM_B(0, at(play + play_text + i));
    std::string full = std::to_string(prices[count]);
    size_t found = text.find(full);
    if (found == std::string::npos) return;
    text.replace(found, full.size(), std::to_string(cheaper(prices[count])));
    for (size_t i = 0; i < text.size(); i++) MEM_B(0, at(play + play_text + (uint32_t)i)) = text[i];
    MEM_W(0, at(play + play_text_size)) = (int32_t)text.size();
}

// ---- back in the stronghold ----

namespace {
constexpr int waits = 8, done = 7; // actions for cutscenes
constexpr uint32_t skeleton = 0x1B8, motion_frame = 0x1D0, motion_end = 0x1C8, link_action = 0x448, held_action = 0x155, held_item = 0x156, link_flags = 0x680, link_ground = 0x88;
constexpr uint32_t play_message_mode = 0x103DC, play_transition = 0x11E41;
constexpr int tired = 0x040033B8, panting = 0x040033C0; // the game's own for when there's nearly no health left
constexpr int voice_breath = 0x6809, music_heart = 0x90E;
constexpr int breath_frames = 58, listen_frames = 96, rises = 12, stays = 10; // 20 a second

enum State { Idle, Breathes, Rises, Shrinks, Ends } state = Idle;
int frames = 0, ready = 0, losing = 0, shrink_frames = 50;
uint32_t last_frame = 0;
bool listens = false;

void move(uint8_t* rdram, const recomp_context* ctx, uint32_t play, uint32_t link, int motion, bool again, float blend) {
    int length = (int16_t)Call(rdram, ctx).args(motion).run(motion_length);
    Call(rdram, ctx).args(at(play), at(link + skeleton), motion, bits(2 / 3.0f)).stack(0x10, 0).stack(0x14, bits((float)length)).stack(0x18, again ? 0 : 2).stack(0x1C, bits(blend)).run(play_motion);
}
void stop() {
    if (listens) sound_heard(false);
    listens = false;
    state = Idle;
    ready = 0;
}
} // namespace

bool game::hearts_shown() { return state != Idle; }

// Before Link does anything
void game::hearts_frame(uint8_t* rdram, const recomp_context* ctx, uint32_t play, uint32_t link) {
    uint32_t now = word(rdram, play + play_frame);
    bool here = on() && MEM_H(0, at(play + play_scene)) == scene_stronghold && MEM_H(0, at(save_health)) > 0;
    if (!here) {
        if (state != Idle) {
            if (MEM_B(0, at(link + link_action)) == waits) Call(rdram, ctx).args(at(play), 0, done).run(act_out); // or Link would stay like that
            stop();
        }
        ready = 0;
        return;
    }
    Lost lost = load(rdram);
    if (state == Idle) {
        if (lost.waiting == 0) return;
        bool free = now > 20 && MEM_B(0, at(link + link_action)) == 0 && (word(rdram, link + link_flags) & 0x3C8020C0) == 0 && (MEM_HU(0, at(link + link_ground)) & 1) != 0 &&
                    word(rdram, play + play_message_mode) >> 24 == 0 && MEM_BU(0, at(play + play_transition)) == 0 && std::abs(real(rdram, link + link_speed)) < 1;
        ready = free ? ready + 1 : 0;
        if (ready < 6) return;
        losing = how_many(rdram, lost.waiting);
        if (losing == 0) {
            lost.waiting = 0;
            store(rdram, lost);
            return;
        }
        if (MEM_B(held_action, at(link)) != 0) { // not with a sword in the hand
            MEM_B(held_action, at(link)) = 0;
            MEM_B(held_item, at(link)) = (int8_t)0xFE;
            Call(rdram, ctx).args(at(link)).run(show_held);
        }
        write_real(rdram, link + link_speed, 0);
        Call(rdram, ctx).args(at(play), 0, waits).run(act_out);
        state = Breathes;
        frames = 0;
        last_frame = now;
        return;
    }
    if (MEM_B(0, at(link + link_action)) == 0 && frames > 2) { // something else happened, it's tried again
        stop();
        return;
    }
    frames++;
    if (state == Breathes) {
        if (frames == 2) {
            move(rdram, ctx, play, link, tired, false, -8);
            listens = !sound_known();
            if (listens) {
                sound_listen();
                Call(rdram, ctx).args(music_heart).run(play_fanfare);
            }
        }
        if (frames > 4 && real(rdram, link + motion_frame) >= real(rdram, link + motion_end) - 0.5f && (frames < 200) && MEM_W(0, at(link + skeleton + 0x8)) == tired) move(rdram, ctx, play, link, panting, true, -4);
        if (frames > 2 && frames % 26 == 10) play_sound(rdram, ctx, link, voice_breath);
        if (frames < (listens ? listen_frames : breath_frames)) return;
        if (listens) sound_heard(true);
        listens = false;
        state = Rises;
        frames = 0;
    } else if (state == Rises && frames >= rises + stays) {
        float seconds = sound_play();
        shrink_frames = seconds > 0 ? std::clamp((int)std::lround(seconds * 20), 30, 80) : 50;
        state = Shrinks;
        frames = 0;
    } else if (state == Shrinks && frames >= shrink_frames) {
        int hearts = MEM_H(0, at(save_health_capacity)) / 16 - losing;
        MEM_H(0, at(save_health_capacity)) = (int16_t)(hearts * 16);
        MEM_H(0, at(save_health)) = std::min<int16_t>(MEM_H(0, at(save_health)), (int16_t)(hearts * 16));
        MEM_B(0, at(bought(rdram))) -= (int8_t)losing;
        lost.waiting = 0;
        lost.gone += losing;
        store(rdram, lost);
        ap::notify((losing == 1 ? std::string("You lost a Heart Container, the bean seller has it") : "You lost " + std::to_string(losing) + " Heart Containers, the bean seller has them") + " for a quarter less", false);
        state = Ends;
        frames = 0;
    } else if (state == Ends && frames >= 14) {
        Call(rdram, ctx).args(at(play), 0, done).run(act_out);
        state = Idle;
        ready = 0;
    }
}

void game::hearts_draw(uint8_t* rdram, const recomp_context* ctx, uint32_t play, uint32_t link) {
    constexpr int object_hearts = 0xBD;
    constexpr uint32_t border = 0x06001290, inside = 0x06001470;
    static uint32_t object = 0;
    static float turn = 0;
    if (state != Rises && state != Shrinks) return;
    if (object == 0) object = load_object(rdram, ctx, object_hearts);
    if (object == 0) return;
    float size = 1, high = 1, shake = 0;
    if (state == Rises) size = high = std::min((float)frames / rises, 1.0f);
    else {
        float left = 1 - (float)frames / shrink_frames;
        size = std::sqrt(std::max(left, 0.0f));
        shake = std::sin(frames * 2.4f) * 0.7f * left;
    }
    high = high * high * (3 - 2 * high);
    turn += 0.12f + (1 - size) * 0.5f;
    Call(rdram, ctx).args(at(word(rdram, play))).run(set_up_clear);
    List list(rdram, play, 0x2D0);
    if (!list.room(0x400)) return;
    Vec feet = vec(rdram, link + actor_pos), ahead = facing(MEM_H(0, at(link + actor_yaw))), side = cross({ 0, 1, 0 }, ahead);
    bool child = word(rdram, save + 4) != 0;
    float chest = child ? 28.0f : 40.0f, top = child ? 62.0f : 82.0f;
    list.high_memory(true);
    list.add(0xDB060018, object);
    int shown = std::min(losing, 5);
    for (int i = 0; i < shown; i++) {
        Vec at_ = feet + ahead * (14 * high) + side * ((i - (shown - 1) * 0.5f) * 20 * high + shake);
        at_.y += chest + (top - chest) * high;
        float s = std::sin(turn), c = std::cos(turn), big = 0.24f * std::max(size, 0.004f);
        uint32_t matrix = list.take(64);
        write_matrix(rdram, matrix, { Vec{ c, 0, -s } * big, Vec{ 0, big, 0 }, Vec{ s, 0, c } * big, at_ });
        ut::name_matrix(matrix, 0x188 + i, state == Rises && frames <= 1);
        list.add(0xDA380003, matrix);
        list.add(0xDE000000, border);
        list.add(0xDE000000, inside);
    }
    list.add(0xE7000000, 0);
    list.high_memory(false);
    list.done();
}
