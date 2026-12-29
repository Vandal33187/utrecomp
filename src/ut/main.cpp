// Ultimate Trial: Recompiled. The window, sound, input and settings around the recompiled game.
#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cinttypes>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <span>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <timeapi.h>
#else
#include <execinfo.h>
#include <unistd.h>
#endif

#include "nfd.h"
#include "json/json.hpp"

#include "ultramodern/ultra64.h"
#include "ultramodern/ultramodern.hpp"
#include "ultramodern/config.hpp"
#define SDL_MAIN_HANDLED
#include "SDL2/SDL.h"
#ifdef _WIN32
#include "SDL2/SDL_syswm.h"
#endif

#include "ap.h"
#include "menu.h"
#include "randomizer.h"
#include "mods.h"
#include "hitch.h"
#include "settings.h"
#include "setup.h"
#include "ut.h"
#include "link_model.h"
#include "recomp.h"
#include "librecomp/game.hpp"
#include "librecomp/overlays.hpp"
#include "librecomp/helpers.hpp"

#include "game/recomp_overlays.inl"

namespace fs = std::filesystem;
using ultramodern::renderer::GraphicsConfig;

static const char* const title = "Ultimate Trial: Recompiled";
static std::u8string game_id = u8"ultimate_trial.n64.1.2.3";
SDL_Window* window = nullptr; // the menus use it too

// ---- settings ----

ut::Settings ut::settings;
using ut::settings;
using ut::Binding;

const char* const ut::action_names[] = { "A", "B", "Z", "Start", "L", "R", "C up", "C down", "C left", "C right", "D-pad up", "D-pad down",
                                         "D-pad left", "D-pad right", "Extra 1", "Extra 2", "Extra 3", "Extra 4", "Extra 5", "Extra 6", "Extra 7", "Extra 8", "Extra 9", "Extra 0", "Stick up", "Stick down", "Stick left", "Stick right",
                                         "Menu", "Menu accept", "Menu reset" };

ut::Bindings ut::default_bindings() {
    using B = Binding;
    auto key = [](SDL_Scancode code) { return B{ B::Key, code }; };
    auto pad = [](SDL_GameControllerButton button) { return B{ B::Button, button }; };
    auto up = [](SDL_GameControllerAxis axis) { return B{ B::AxisUp, axis }; };
    auto down = [](SDL_GameControllerAxis axis) { return B{ B::AxisDown, axis }; };
    Bindings b;
    b[keyboard][act_a][0] = key(SDL_SCANCODE_SPACE);
    b[keyboard][act_b][0] = key(SDL_SCANCODE_LSHIFT);
    b[keyboard][act_z][0] = key(SDL_SCANCODE_Q);
    b[keyboard][act_start][0] = key(SDL_SCANCODE_RETURN);
    b[keyboard][act_l][0] = key(SDL_SCANCODE_E);
    b[keyboard][act_r][0] = key(SDL_SCANCODE_R);
    b[keyboard][act_cu][0] = key(SDL_SCANCODE_UP);
    b[keyboard][act_cd][0] = key(SDL_SCANCODE_DOWN);
    b[keyboard][act_cl][0] = key(SDL_SCANCODE_LEFT);
    b[keyboard][act_cr][0] = key(SDL_SCANCODE_RIGHT);
    b[keyboard][act_du][0] = key(SDL_SCANCODE_I);
    b[keyboard][act_dd][0] = key(SDL_SCANCODE_K);
    b[keyboard][act_dl][0] = key(SDL_SCANCODE_J);
    b[keyboard][act_dr][0] = key(SDL_SCANCODE_L);
    b[keyboard][act_extra1][0] = key(SDL_SCANCODE_1);
    b[keyboard][act_extra2][0] = key(SDL_SCANCODE_2);
    b[keyboard][act_extra3][0] = key(SDL_SCANCODE_3);
    b[keyboard][act_extra4][0] = key(SDL_SCANCODE_4);
    b[keyboard][act_extra5][0] = key(SDL_SCANCODE_5);
    b[keyboard][act_extra6][0] = key(SDL_SCANCODE_6);
    b[keyboard][act_extra7][0] = key(SDL_SCANCODE_7);
    b[keyboard][act_extra8][0] = key(SDL_SCANCODE_8);
    b[keyboard][act_extra9][0] = key(SDL_SCANCODE_9);
    b[keyboard][act_extra0][0] = key(SDL_SCANCODE_0);
    b[keyboard][act_up][0] = key(SDL_SCANCODE_W);
    b[keyboard][act_down][0] = key(SDL_SCANCODE_S);
    b[keyboard][act_left][0] = key(SDL_SCANCODE_A);
    b[keyboard][act_right][0] = key(SDL_SCANCODE_D);
    b[keyboard][act_accept][0] = key(SDL_SCANCODE_RETURN);

    b[controller][act_a][0] = pad(SDL_CONTROLLER_BUTTON_A);
    b[controller][act_b][0] = pad(SDL_CONTROLLER_BUTTON_X);
    b[controller][act_z][0] = up(SDL_CONTROLLER_AXIS_TRIGGERLEFT);
    b[controller][act_start][0] = pad(SDL_CONTROLLER_BUTTON_START);
    b[controller][act_l][0] = pad(SDL_CONTROLLER_BUTTON_LEFTSHOULDER);
    b[controller][act_r][0] = up(SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
    b[controller][act_cu] = { down(SDL_CONTROLLER_AXIS_RIGHTY), pad(SDL_CONTROLLER_BUTTON_RIGHTSTICK) };
    b[controller][act_cd] = { up(SDL_CONTROLLER_AXIS_RIGHTY), pad(SDL_CONTROLLER_BUTTON_B) };
    b[controller][act_cl] = { down(SDL_CONTROLLER_AXIS_RIGHTX), pad(SDL_CONTROLLER_BUTTON_Y) };
    b[controller][act_cr] = { up(SDL_CONTROLLER_AXIS_RIGHTX), pad(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) };
    b[controller][act_du][0] = pad(SDL_CONTROLLER_BUTTON_DPAD_UP);
    b[controller][act_dd][0] = pad(SDL_CONTROLLER_BUTTON_DPAD_DOWN);
    b[controller][act_dl][0] = pad(SDL_CONTROLLER_BUTTON_DPAD_LEFT);
    b[controller][act_dr][0] = pad(SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
    b[controller][act_up][0] = down(SDL_CONTROLLER_AXIS_LEFTY);
    b[controller][act_down][0] = up(SDL_CONTROLLER_AXIS_LEFTY);
    b[controller][act_left][0] = down(SDL_CONTROLLER_AXIS_LEFTX);
    b[controller][act_right][0] = up(SDL_CONTROLLER_AXIS_LEFTX);
    b[controller][act_menu][0] = pad(SDL_CONTROLLER_BUTTON_BACK);
    b[controller][act_accept][0] = pad(SDL_CONTROLLER_BUTTON_A);
    b[controller][act_reset][0] = pad(SDL_CONTROLLER_BUTTON_Y);
    return b;
}

static fs::path config_dir() {
    if (fs::exists("portable.txt")) {
        return fs::current_path();
    }
    if (const char* dir = getenv("UT_CONFIG_DIR")) {
        return dir;
    }
    char* pref = SDL_GetPrefPath("", "UTRecompiled");
    fs::path path = pref != nullptr ? fs::path{ reinterpret_cast<const char8_t*>(pref) } : fs::current_path();
    SDL_free(pref);
    return path;
}

std::filesystem::path ut::config_folder() { return config_dir(); }
std::u8string& ut::rom_id() { return game_id; }

// Through another file, so there's always a whole one if the power goes or the disk is full
void ut::write_file(const fs::path& path, const std::string& text) {
    fs::path fresh = path;
    fresh += ".new";
    std::ofstream file{ fresh, std::ios::binary };
    file << text;
    file.close();
    std::error_code error;
    if (file) {
        fs::rename(fresh, path, error);
    }
    if (!file || error) {
        fprintf(stderr, "couldn't write %s\n", ut::utf8(path).c_str());
        fs::remove(fresh, error);
    }
}

static const char* const device_names[] = { "keyboard", "controller" };

static void save_settings() {
    const GraphicsConfig& g = ultramodern::renderer::get_graphics_config();
    nlohmann::json j;
    j["volume"] = settings.volume;
    j["deadzone"] = settings.deadzone;
    j["rumble_strength"] = settings.rumble;
    j["music_volume"] = settings.music;
    j["effects_volume"] = settings.effects;
    j["gyro_sensitivity"] = settings.gyro_sensitivity;
    j["aim_invert"] = settings.aim_invert;
    j["free_camera"] = settings.free_camera;
    j["camera_speed"] = settings.camera_speed;
    j["camera_invert"] = settings.camera_invert;
    j["background_input"] = settings.background_input;
    j["autosave"] = settings.autosave;
    j["launcher"] = settings.launcher;
    j["update_check"] = settings.update_check;
    j["put_away_now"] = settings.put_away_now;
    j["hold_b_for_text"] = settings.hold_b_for_text;
    j["show_extra_items"] = settings.show_extra_items;
    j["hide_version"] = settings.hide_version;
    j["dpad"] = settings.dpad;
    j["plain_text"] = settings.plain_text;
    j["hide_hud"] = settings.hide_hud;
    for (int d = 0; d < ut::num_devices; d++) {
        for (int a = 0; a < ut::num_actions; a++) {
            for (const Binding& binding : settings.bindings[d][a]) {
                j["bindings"][device_names[d]][ut::action_names[a]].push_back({ (int)binding.type, binding.id });
            }
        }
    }
    j["mouse_sensitivity"] = settings.mouse_sensitivity;
    j["mouse_invert_y"] = settings.mouse_invert_y;
    j["resolution"] = g.res_option;
    j["window_mode"] = g.wm_option;
    j["aspect_ratio"] = g.ar_option;
    j["hud_placement"] = g.hr_option;
    j["antialiasing"] = g.msaa_option;
    j["frame_rate"] = g.rr_option;
    j["frame_rate_manual"] = g.rr_manual_value;
    j["supersampling"] = g.ds_option;
    ut::write_file(config_dir() / "settings.json", j.dump(4) + "\n");
}

GraphicsConfig ut::default_graphics() {
    GraphicsConfig g{};
    g.res_option = ultramodern::renderer::Resolution::Auto;
    g.wm_option = ultramodern::renderer::WindowMode::Windowed;
    g.hr_option = ultramodern::renderer::HUDRatioMode::Original;
    g.api_option = ultramodern::renderer::GraphicsApi::Auto;
    g.ar_option = ultramodern::renderer::AspectRatio::Original;
    g.msaa_option = ultramodern::renderer::Antialiasing::MSAA2X;
    // The game runs at 20 fps and the renderer draws the frames in between, see smooth.cpp
    g.rr_option = ultramodern::renderer::RefreshRate::Display;
    g.hpfb_option = ultramodern::renderer::HighPrecisionFramebuffer::Auto;
    g.rr_manual_value = 60;
    g.ds_option = 1;
    return g;
}

static void load_settings() {
    GraphicsConfig g = ut::default_graphics();
    settings.bindings = ut::default_bindings();
    std::ifstream file{ config_dir() / "settings.json" };
    if (file.good()) {
        try {
            nlohmann::json j = nlohmann::json::parse(file);
            settings.volume = std::clamp(j.value("volume", settings.volume), 0, 100);
            settings.deadzone = std::clamp(j.value("deadzone", settings.deadzone), 0.0f, 0.9f);
            if (j.contains("rumble") && j["rumble"] == false) settings.rumble = 0; // before there was a strength
            settings.rumble = std::clamp(j.value("rumble_strength", settings.rumble), 0, 100);
            settings.music = std::clamp(j.value("music_volume", settings.music), 0, 100);
            settings.effects = std::clamp(j.value("effects_volume", settings.effects), 0, 100);
            settings.gyro_sensitivity = std::clamp(j.value("gyro_sensitivity", settings.gyro_sensitivity), 0.0f, 20.0f);
            settings.aim_invert = j.value("aim_invert", settings.aim_invert) & 3;
            settings.free_camera = j.value("free_camera", settings.free_camera);
            settings.camera_speed = std::clamp(j.value("camera_speed", settings.camera_speed), 0.05f, 20.0f);
            settings.camera_invert = j.value("camera_invert", settings.camera_invert) & 3;
            settings.background_input = j.value("background_input", settings.background_input);
            settings.autosave = j.value("autosave", settings.autosave);
            settings.launcher = j.value("launcher", settings.launcher);
            settings.update_check = j.value("update_check", settings.update_check);
            settings.put_away_now = j.value("put_away_now", settings.put_away_now);
            settings.hold_b_for_text = j.value("hold_b_for_text", settings.hold_b_for_text);
            settings.show_extra_items = j.value("show_extra_items", settings.show_extra_items);
            settings.hide_version = j.value("hide_version", settings.hide_version);
            settings.dpad = std::clamp(j.value("dpad", settings.dpad), 0, 2);
            settings.plain_text = j.value("plain_text", settings.plain_text);
            settings.hide_hud = j.value("hide_hud", 0);
            if (settings.hide_hud < 0 || settings.hide_hud > 2) settings.hide_hud = 0;
            for (int d = 0; j.contains("bindings") && d < ut::num_devices; d++) {
                nlohmann::json device = j["bindings"].value(device_names[d], nlohmann::json::object());
                for (int a = 0; a < ut::num_actions; a++) {
                    nlohmann::json list = device.value(ut::action_names[a], nlohmann::json());
                    // 5 to 0 were for the buttons on the back and the stick clicks at first
                    static const char* const names_before[] = { "Back L4", "Back R4", "Back L5", "Back R5", "Left stick click", "Right stick click" };
                    if (list.is_null() && a >= ut::act_extra5 && a <= ut::act_extra0) list = device.value(names_before[a - ut::act_extra5], nlohmann::json());
                    for (size_t i = 0; list.is_array() && i < 2 && i < list.size(); i++) {
                        settings.bindings[d][a][i] = { (Binding::Type)std::clamp(list[i].at(0).get<int>(), 0, 5), list[i].at(1).get<int>() };
                    }
                }
            }
            settings.mouse_sensitivity = std::clamp(j.value("mouse_sensitivity", settings.mouse_sensitivity), 0.05f, 20.0f);
            settings.mouse_invert_y = j.value("mouse_invert_y", settings.mouse_invert_y);
            g.res_option = j.value("resolution", g.res_option);
            g.wm_option = j.value("window_mode", g.wm_option);
            g.ar_option = j.value("aspect_ratio", g.ar_option);
            g.hr_option = j.value("hud_placement", g.hr_option);
            g.msaa_option = j.value("antialiasing", g.msaa_option);
            g.rr_option = j.value("frame_rate", g.rr_option);
            g.rr_manual_value = j.value("frame_rate_manual", g.rr_manual_value);
            g.ds_option = std::clamp(j.value("supersampling", g.ds_option), 1, 4);
        } catch (const std::exception& e) {
            fprintf(stderr, "settings.json ignored: %s\n", e.what());
        }
    }
    ultramodern::renderer::set_graphics_config(g);
}

static void message_box(const char* msg) {
    fprintf(stderr, "[ERROR] %s\n", msg);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title, msg, window);
}

// ---- sound ----

static SDL_AudioCVT audio_convert;
static SDL_AudioDeviceID audio_device = 0;
static uint32_t sample_rate = 48000;
static uint32_t output_sample_rate = 48000;
constexpr uint32_t input_channels = 2;
static uint32_t output_channels = 2;
// Frames repeated from the last chunk so resampling has something to work with at the edges, and how many of those to
// skip in the output
constexpr uint32_t duplicated_input_frames = 4;
static uint32_t discarded_output_frames;
constexpr uint32_t bytes_per_frame = input_channels * sizeof(float);

template <typename... Ts> static void exit_error(const char* str, Ts... args) {
    char msg[512];
    snprintf(msg, sizeof(msg), str, args...);
    message_box(msg);
    ULTRAMODERN_QUICK_EXIT();
}

void queue_samples(int16_t* audio_data, size_t sample_count) {
    ut::hearts_mix(audio_data, sample_count, sample_rate);
    ut::link_voice_mix(audio_data, sample_count, sample_rate);

    // Buffer for holding the output of swapping the audio channels. This is reused across
    // calls to reduce runtime allocations.
    static std::vector<float> swap_buffer;
    static std::array<float, duplicated_input_frames * input_channels> duplicated_sample_buffer;

    // Make sure the swap buffer is large enough to hold the audio data, including any extra space needed for resampling.
    size_t resampled_sample_count = sample_count + duplicated_input_frames * input_channels;
    size_t max_sample_count = std::max(resampled_sample_count, resampled_sample_count * audio_convert.len_mult);
    if (max_sample_count > swap_buffer.size()) {
        swap_buffer.resize(max_sample_count);
    }

    // Copy the duplicated frames from last chunk into this chunk
    for (size_t i = 0; i < duplicated_input_frames * input_channels; i++) {
        swap_buffer[i] = duplicated_sample_buffer[i];
    }

    // Convert the audio from 16-bit values to floats and swap the audio channels into the
    // swap buffer to correct for the address xor caused by endianness handling.
    float cur_main_volume = settings.volume / 100.0f;
    for (size_t i = 0; i < sample_count; i += input_channels) {
        swap_buffer[i + 0 + duplicated_input_frames * input_channels] =
            audio_data[i + 1] * (0.5f / 32768.0f) * cur_main_volume;
        swap_buffer[i + 1 + duplicated_input_frames * input_channels] =
            audio_data[i + 0] * (0.5f / 32768.0f) * cur_main_volume;
    }
    // TODO handle cases where a chunk is smaller than the duplicated frame count.
    assert(sample_count > duplicated_input_frames * input_channels);

    // Copy the last converted samples into the duplicated sample buffer to reuse in resampling the next queued chunk.
    for (size_t i = 0; i < duplicated_input_frames * input_channels; i++) {
        duplicated_sample_buffer[i] = swap_buffer[i + sample_count];
    }

    audio_convert.buf = reinterpret_cast<Uint8*>(swap_buffer.data());
    audio_convert.len = (sample_count + duplicated_input_frames * input_channels) * sizeof(swap_buffer[0]);

    int ret = SDL_ConvertAudio(&audio_convert);

    if (ret < 0) {
        printf("Error using SDL audio converter: %s\n", SDL_GetError());
        throw std::runtime_error("Error using SDL audio converter");
    }

    uint64_t cur_queued_microseconds =
        uint64_t(SDL_GetQueuedAudioSize(audio_device)) / bytes_per_frame * 1000000 / sample_rate;
    uint32_t num_bytes_to_queue =
        audio_convert.len_cvt - output_channels * discarded_output_frames * sizeof(swap_buffer[0]);
    float* samples_to_queue = swap_buffer.data() + output_channels * discarded_output_frames / 2;

    // Keep latency from building up after a stall (a scene load, say) by dropping the chunk. Dropping every other sample
    // instead played it an octave up, which is how falling into a grotto sometimes sounded.
    if (cur_queued_microseconds >= 100000) {
        return;
    }

    // Queue the swapped audio data.
    // Offset the data start by only half the discarded frame count as the other half of the discarded frames are at the end of the buffer.
    SDL_QueueAudio(audio_device, samples_to_queue, num_bytes_to_queue);
}

size_t get_frames_remaining() {
    constexpr float buffer_offset_frames = 1.0f;
    // Get the number of remaining buffered audio bytes.
    uint64_t buffered_byte_count = SDL_GetQueuedAudioSize(audio_device);

    // Scale the byte count based on the ratio of sample rates and channel counts.
    buffered_byte_count = buffered_byte_count * 2 * sample_rate / output_sample_rate / output_channels;

    // Adjust the reported count to be some number of refreshes in the future, so that
    // there are enough samples even if the audio thread experiences a small amount of lag. This prevents
    // audio popping on games that use the buffered audio byte count to determine how many samples
    // to generate.
    uint32_t frames_per_vi = (sample_rate / 60);
    if (buffered_byte_count > (buffer_offset_frames * bytes_per_frame * frames_per_vi)) {
        buffered_byte_count -= (buffer_offset_frames * bytes_per_frame * frames_per_vi);
    } else {
        buffered_byte_count = 0;
    }
    // Convert from byte count to sample count.
    return static_cast<uint32_t>(buffered_byte_count / bytes_per_frame);
}

void update_audio_converter() {
    int ret = SDL_BuildAudioCVT(&audio_convert, AUDIO_F32, input_channels, sample_rate, AUDIO_F32, output_channels,
                                output_sample_rate);

    if (ret < 0) {
        printf("Error creating SDL audio converter: %s\n", SDL_GetError());
        throw std::runtime_error("Error creating SDL audio converter");
    }

    // Calculate the number of samples to discard based on the sample rate ratio and the duplicate frame count.
    discarded_output_frames = duplicated_input_frames * output_sample_rate / sample_rate;
}

void set_frequency(uint32_t freq) {
    sample_rate = freq;

    update_audio_converter();
}

void reset_audio(uint32_t output_freq) {
    SDL_AudioSpec spec_desired{ .freq = (int)output_freq,
                                .format = AUDIO_F32,
                                .channels = (Uint8)output_channels,
                                .silence = 0, // calculated
                                .samples =
                                    0x100,    // Fairly small sample count to reduce the latency of internal buffering
                                .padding = 0, // unused
                                .size = 0,    // calculated
                                .callback = nullptr,
                                .userdata = nullptr };

    audio_device = SDL_OpenAudioDevice(nullptr, false, &spec_desired, nullptr, 0);
    if (audio_device == 0) { // nothing to play on is no reason not to start
        fprintf(stderr, "No sound: %s\n", SDL_GetError());
        SDL_AudioQuit();
        if (SDL_AudioInit("dummy") == 0) {
            audio_device = SDL_OpenAudioDevice(nullptr, false, &spec_desired, nullptr, 0);
        }
    }
    if (audio_device == 0) {
        exit_error("SDL error opening audio device: %s\n", SDL_GetError());
    }
    SDL_PauseAudioDevice(audio_device, 0);

    output_sample_rate = output_freq;
    update_audio_converter();
}

// ---- input ----

// N64 controller bits, and above them the buttons that only hold items, which dpad.cpp asks for (take_item_buttons)
enum : uint32_t {
    BTN_A = 0x8000, BTN_B = 0x4000, BTN_Z = 0x2000, BTN_START = 0x1000,
    BTN_DU = 0x0800, BTN_DD = 0x0400, BTN_DL = 0x0200, BTN_DR = 0x0100,
    BTN_L = 0x0020, BTN_R = 0x0010, BTN_CU = 0x0008, BTN_CD = 0x0004, BTN_CL = 0x0002, BTN_CR = 0x0001,
    BTN_X1 = 0x10000, BTN_X2 = 0x20000, BTN_X3 = 0x40000, BTN_X4 = 0x80000, BTN_X5 = 0x100000,
    BTN_X6 = 0x200000, BTN_X7 = 0x400000, BTN_X8 = 0x800000, BTN_X9 = 0x1000000, BTN_X0 = 0x2000000,
};

static constexpr uint32_t action_buttons[] = { BTN_A, BTN_B, BTN_Z, BTN_START, BTN_L, BTN_R, BTN_CU, BTN_CD, BTN_CL, BTN_CR,
                                               BTN_DU, BTN_DD, BTN_DL, BTN_DR, 
                                               BTN_X1, BTN_X2, BTN_X3, BTN_X4, BTN_X5, BTN_X6, BTN_X7, BTN_X8, BTN_X9, BTN_X0 };

static std::mutex input_mutex;
static std::vector<SDL_GameController*> controllers;
static uint32_t cur_buttons = 0;
static uint32_t item_pressed = 0; // since the game asked last
static uint32_t items_on = 0; // which of the buttons for items have one, L4 first
static float cur_x = 0.0f, cur_y = 0.0f;

// UT_INPUT="seconds:buttons:duration,..." plays inputs by itself for testing, buttons in hex, l r u d for the stick,
// L R U D for the mouse and M for its button
struct ScriptedInput { double at, length; uint32_t buttons; float x, y; int mouse_x, mouse_y; bool click; float turn = 0; }; // turn is the right stick
static std::vector<ScriptedInput> script;
static std::chrono::steady_clock::time_point script_start;

static void load_script() {
    const char* text = getenv("UT_INPUT");
    script_start = std::chrono::steady_clock::now();
    while (text != nullptr && *text != '\0') {
        double at = 0, length = 0.15;
        char what[16] = "";
        if (sscanf(text, "%lf:%15[^:,]:%lf", &at, what, &length) >= 2) {
            ScriptedInput in{ at, length, 0, 0, 0, 0, 0, false };
            switch (what[0]) {
                case 'l': in.x = -1; break;
                case 'r': in.x = 1; break;
                case 'u': in.y = 1; break;
                case 'd': in.y = -1; break;
                case 'L': in.mouse_x = -5; break;
                case 'R': in.mouse_x = 5; break;
                case 'U': in.mouse_y = -5; break;
                case 'D': in.mouse_y = 5; break;
                case 'M': in.click = true; break;
                case '<': in.turn = -1; break;
                case '>': in.turn = 1; break;
                default: in.buttons = (uint32_t)strtoul(what, nullptr, 16); break;
            }
            script.push_back(in);
        }
        text = strchr(text, ',');
        text = text != nullptr ? text + 1 : nullptr;
    }
}

// ---- mouse ----

static constexpr float mouse_degrees = 0.05f; // per step of the mouse
static bool mouse_aiming = false; // the pointer is hidden and moves the view

// The pointer stays inside the window, on another screen a click would take the keyboard away from the game. In a window
// the menu lets go of it. SDL does it only while the window has the focus.
static void hold_mouse() {
    static bool held = false;
    bool wanted = (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) || !ut::menu_open();
    if (wanted != held) {
        held = wanted;
        SDL_SetWindowMouseGrab(window, wanted ? SDL_TRUE : SDL_FALSE);
    }
}

static void update_mouse() {
    hold_mouse();
    bool wanted = ut::is_aiming() && !ut::menu_open() && (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS);
    if (wanted != mouse_aiming) {
        mouse_aiming = wanted;
        SDL_SetRelativeMouseMode(wanted ? SDL_TRUE : SDL_FALSE);
        SDL_FlushEvent(SDL_MOUSEMOTION);
        ut::reset_aim();
    }
}

static void mouse_moved(int x, int y) {
    if (mouse_aiming) {
        float scale = mouse_degrees * settings.mouse_sensitivity;
        ut::aim(x * scale, y * (settings.mouse_invert_y ? -scale : scale));
    }
}

static void gyro_moved(const SDL_ControllerSensorEvent& event) {
    static Uint32 last = 0;
    if (event.sensor != SDL_SENSOR_GYRO) {
        return;
    }
    float seconds = std::min((event.timestamp - last) / 1000.0f, 0.05f);
    last = event.timestamp;
    if (settings.gyro_sensitivity > 0 && ut::is_aiming() && !ut::menu_open()) {
        // radians per second, positive is up and left
        float scale = seconds * 57.29578f * settings.gyro_sensitivity;
        ut::aim(-event.data[1] * scale, -event.data[0] * scale);
    }
}

// The arrow keys are out of reach with a hand on the mouse, so its button is the item button pressed last
static uint32_t with_mouse_button(uint32_t buttons, bool pressed) {
    static uint32_t item = 0;
    for (uint32_t button : { BTN_CL, BTN_CD, BTN_CR, BTN_DU, BTN_DD, BTN_DL, BTN_DR, 
                                               BTN_X1, BTN_X2, BTN_X3, BTN_X4, BTN_X5, BTN_X6, BTN_X7, BTN_X8, BTN_X9, BTN_X0 }) {
        if (buttons & button) {
            item = button;
        }
    }
    return mouse_aiming && pressed ? buttons | item : buttons;
}

// A button with something on it doesn't do the other things it's bound to, like looking around with the right stick's click
static bool has_item(ut::Device device, const Binding& binding) {
    for (int i = 0; i < 10; i++) {
        if (!(items_on >> i & 1)) continue;
        for (const Binding& other : settings.bindings[device][ut::act_extra1 + i]) {
            if (other == binding) return true;
        }
    }
    return false;
}

static void poll_input() {
    std::lock_guard lock{ input_mutex };
    uint32_t buttons = 0;
    float x = 0, y = 0;

    Uint32 mouse = SDL_GetMouseState(nullptr, nullptr);
    float turn_x = 0, turn_y = 0;
    // What was pressed to leave the menu isn't for the game, until it's let go
    static bool menu_was_open = false;
    static uint32_t still_held = 0;
    if (ut::menu_open()) { // it has the controls then
        menu_was_open = true;
    } else {
        const Uint8* state = SDL_GetKeyboardState(nullptr);
        auto pressed = [&](int action) {
            for (const Binding& binding : settings.bindings[ut::keyboard][action]) {
                if (items_on != 0 && action < ut::act_extra1 && has_item(ut::keyboard, binding)) continue;
                if (binding.type == Binding::Key && binding.id >= 0 && binding.id < SDL_NUM_SCANCODES && state[binding.id]) return true;
                if (binding.type == Binding::Mouse && binding.id >= 1 && binding.id <= 5 && (mouse & SDL_BUTTON(binding.id))) return true;
            }
            return false;
        };
        if (!(SDL_GetModState() & KMOD_ALT)) {
            for (size_t i = 0; i < std::size(action_buttons); i++) {
                if (pressed((int)i)) buttons |= action_buttons[i];
            }
        }
        x += (float)pressed(ut::act_right) - (float)pressed(ut::act_left);
        y += (float)pressed(ut::act_up) - (float)pressed(ut::act_down);

        float pad_x = 0, pad_y = 0;
        for (SDL_GameController* pad : controllers) {
            auto axis = [pad](int a) { return std::clamp(SDL_GameControllerGetAxis(pad, (SDL_GameControllerAxis)a) / 32767.0f, -1.0f, 1.0f); };
            auto strength = [&](int action) {
                float most = 0;
                for (const Binding& binding : settings.bindings[ut::controller][action]) {
                    if (items_on != 0 && action < ut::act_extra1 && has_item(ut::controller, binding)) continue;
                    if (binding.type == Binding::Button && SDL_GameControllerGetButton(pad, (SDL_GameControllerButton)binding.id)) most = 1;
                    if (binding.type != Binding::AxisUp && binding.type != Binding::AxisDown) continue;
                    if (settings.free_camera && action < ut::act_up &&
                        (binding.id == SDL_CONTROLLER_AXIS_RIGHTX || binding.id == SDL_CONTROLLER_AXIS_RIGHTY)) continue;
                    most = std::max(most, binding.type == Binding::AxisUp ? axis(binding.id) : -axis(binding.id));
                }
                return most;
            };
            for (size_t i = 0; i < std::size(action_buttons); i++) {
                if (strength((int)i) > 0.4f) buttons |= action_buttons[i];
            }
            auto stick = [](float px, float py, float& to_x, float& to_y) {
                float length = std::sqrt(px * px + py * py);
                if (length > settings.deadzone) {
                    float scale = (std::min(length, 1.0f) - settings.deadzone) / (1.0f - settings.deadzone) / length;
                    // The one that's pushed the most. Steam can show the same pad twice, that mustn't double the tilt.
                    if (std::hypot(px * scale, py * scale) > std::hypot(to_x, to_y)) {
                        to_x = px * scale;
                        to_y = py * scale;
                    }
                }
            };
            stick(strength(ut::act_right) - strength(ut::act_left), strength(ut::act_up) - strength(ut::act_down), pad_x, pad_y);
            stick(axis(SDL_CONTROLLER_AXIS_RIGHTX), -axis(SDL_CONTROLLER_AXIS_RIGHTY), turn_x, turn_y);
        }
        x += pad_x;
        y += pad_y;
        still_held = menu_was_open ? buttons : still_held & buttons;
        menu_was_open = false;
        buttons &= ~still_held;
    }

    bool click = mouse & SDL_BUTTON_LMASK;
    double now = std::chrono::duration<double>(std::chrono::steady_clock::now() - script_start).count();
    for (const ScriptedInput& in : script) {
        if (now >= in.at && now < in.at + in.length) {
            buttons |= in.buttons;
            x += in.x;
            y += in.y;
            click |= in.click;
            turn_x += in.turn;
            mouse_moved(in.mouse_x, in.mouse_y);
        }
    }
    buttons = with_mouse_button(buttons, click);

    // The camera's stick has no camera to turn in first person, so it aims there. The game does that every 50 ms, soon after the
    // last time it would make Link walk
    if (ut::walks_aiming(110)) {
        ut::aim_walk(x, y);
        x = y = 0.0f;
    }
    if (settings.free_camera && ut::is_aiming(110)) {
        x += turn_x;
        y += turn_y;
    }

    float length = std::sqrt(x * x + y * y);
    if (length > 1.0f) {
        x /= length;
        y /= length;
    }
    if (ut::is_aiming(110)) {
        if (settings.aim_invert & ut::invert_x) x = -x;
        if (!(settings.aim_invert & ut::invert_y)) y = -y; // the game itself looks down when the stick goes up
    }
    ut::set_camera_stick(std::clamp(turn_x, -1.0f, 1.0f), std::clamp(turn_y, -1.0f, 1.0f));
    item_pressed |= buttons & ~cur_buttons;
    cur_buttons = buttons;
    cur_x = x;
    cur_y = y;
}

static bool get_input(int controller, uint16_t* buttons, float* x, float* y) {
    if (controller != 0) {
        return false;
    }
    std::lock_guard lock{ input_mutex };
    *buttons = (uint16_t)cur_buttons;
    *x = cur_x;
    *y = cur_y;
    return true;
}

// Held in the lowest bits: 1 to 9 and 0. From bit 16 what was pressed since the last time.
namespace host {
uint32_t take_item_buttons();
void set_item_buttons(uint32_t used);
}
uint32_t host::take_item_buttons() {
    std::lock_guard lock{ input_mutex };
    uint32_t result = (cur_buttons >> 16 & 1023) | (item_pressed >> 16 & 1023) << 16;
    item_pressed = 0;
    return result;
}
void host::set_item_buttons(uint32_t used) {
    std::lock_guard lock{ input_mutex };
    items_on = used;
}

static uintptr_t rumble_start = 0; // counts up with every start and stop

static void send_rumble(bool on) {
    for (SDL_GameController* pad : controllers) {
        Uint16 strength = on ? (Uint16)(0x9000 * settings.rumble / 100) : 0;
        SDL_GameControllerRumble(pad, strength, strength, on ? 1000 : 0);
    }
}

// Whenever an area loads the game looks for the Rumble Pak again and tries it out: it starts the motor and stops it right
// away. The N64's never got to turn, today's controllers buzz. So a start only counts if it's still on a moment later.
static void set_rumble(int controller, bool on) {
    if (controller != 0) {
        return;
    }
    std::lock_guard lock{ input_mutex };
    uintptr_t start = ++rumble_start;
    if (!on) {
        send_rumble(false);
        return;
    }
    auto later = [](Uint32, void* start) -> Uint32 {
        std::lock_guard lock{ input_mutex };
        if (rumble_start == (uintptr_t)start) send_rumble(true);
        return 0;
    };
    if (SDL_AddTimer(5, later, (void*)start) == 0) {
        send_rumble(true);
    }
}

static ultramodern::input::connected_device_info_t get_device(int controller) {
    using namespace ultramodern::input;
    if (controller == 0) {
        return { Device::Controller, Pak::RumblePak };
    }
    return { Device::None, Pak::None };
}

// ---- window ----

static void apply_window_mode();

void ut::change_graphics(const std::function<void(GraphicsConfig&)>& change) {
    GraphicsConfig g = ultramodern::renderer::get_graphics_config();
    change(g);
    auto mode = ultramodern::renderer::get_graphics_config().wm_option;
    ultramodern::renderer::set_graphics_config(g);
    if (g.wm_option != mode) {
        apply_window_mode();
    }
    settings_changed();
}

static std::mutex task_mutex;
static std::vector<std::function<void()>> tasks;
static bool unsaved = false;
static Uint32 changed_at = 0;

void ut::post(std::function<void()> task) {
    std::lock_guard lock{ task_mutex };
    tasks.push_back(std::move(task));
}

void ut::settings_changed() {
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, settings.background_input ? "1" : "0");
    unsaved = true;
    changed_at = SDL_GetTicks();
}

void ut::quit() {
    if (unsaved) {
        save_settings();
    }
    ultramodern::quit();
}

static void run_tasks() {
    std::vector<std::function<void()>> now;
    {
        std::lock_guard lock{ task_mutex };
        now.swap(tasks);
    }
    for (auto& task : now) {
        task();
    }
    // not for every step of a slider
    if (unsaved && SDL_GetTicks() - changed_at > 500) {
        unsaved = false;
        ut::hitch_note("settings saved");
        save_settings();
    }
}

static void apply_window_mode() {
    bool full = ultramodern::renderer::get_graphics_config().wm_option == ultramodern::renderer::WindowMode::Fullscreen;
    SDL_SetWindowFullscreen(window, full ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
}

static void update_cursor() {
    bool full = ultramodern::renderer::get_graphics_config().wm_option == ultramodern::renderer::WindowMode::Fullscreen;
    bool wanted = ut::menu_open() ? ut::menu_pointer() : !full;
    static bool shown = true;
    if (wanted != shown) {
        shown = wanted;
        SDL_ShowCursor(wanted ? SDL_ENABLE : SDL_DISABLE);
    }
}

// The runtime needs a blank screen up before the game can start, so wait for a few vertical blanks
static std::atomic_int blanks = 0;

static void count_blank() {
    if (blanks < 5) {
        blanks++;
    }
}

static bool started = false;
static std::atomic_bool load_failed = false;

// from the runtime, for its own errors as well
static void show_error(const char* text) {
    if (strncmp(text, "Error loading mods", 18) == 0) {
        ut::mods_turn_off(text);
        message_box((std::string(text) + "\nThey have been turned off, the menu's Mods page can turn them on again.").c_str());
        load_failed = true;
        return;
    }
    message_box(text);
}

static void update_gfx(void*) {
    update_cursor();
    static bool mods_known = false;
    if (!mods_known) { // the runtime has looked for them by now
        mods_known = true;
        ut::mods_apply_waiting();
    }
    if (load_failed.exchange(false)) { // the mods, they can be turned off there
        started = false; // and again without them
        ut::game_started(nullptr);
    }
    if (!started && blanks == 5 && !ut::launcher_open()) {
        started = true;
        load_script();
        recomp::start_game(game_id);
    }

    run_tasks();
    update_mouse();
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (ut::menu_event(&event)) {
            continue;
        }
        switch (event.type) {
            case SDL_MOUSEMOTION: mouse_moved(event.motion.xrel, event.motion.yrel); break;
            case SDL_QUIT: ut::quit(); break;
            case SDL_DROPFILE:
                if (ut::launcher_open()) {
                    ut::setup_add(reinterpret_cast<const char8_t*>(event.drop.file));
                }
                SDL_free(event.drop.file);
                break;
            case SDL_CONTROLLERSENSORUPDATE: gyro_moved(event.csensor); break;
            case SDL_KEYDOWN:
                if (event.key.repeat) {
                    break;
                }
                if (event.key.keysym.scancode == SDL_SCANCODE_F11 ||
                    (event.key.keysym.scancode == SDL_SCANCODE_RETURN && (event.key.keysym.mod & KMOD_ALT))) {
                    ut::change_graphics([](GraphicsConfig& g) {
                        using ultramodern::renderer::WindowMode;
                        g.wm_option =
                            g.wm_option == WindowMode::Fullscreen ? WindowMode::Windowed : WindowMode::Fullscreen;
                    });
                } else if (event.key.keysym.scancode == SDL_SCANCODE_F10) {
                    ut::change_graphics([](GraphicsConfig& g) {
                        using ultramodern::renderer::AspectRatio;
                        g.ar_option = g.ar_option == AspectRatio::Expand ? AspectRatio::Original : AspectRatio::Expand;
                    });
                } else if (event.key.keysym.scancode == SDL_SCANCODE_F9) {
                    ut::change_graphics([](GraphicsConfig& g) {
                        using ultramodern::renderer::RefreshRate;
                        g.rr_option = g.rr_option == RefreshRate::Original ? RefreshRate::Display : RefreshRate::Original;
                    });
                } else if (event.key.keysym.scancode == SDL_SCANCODE_MINUS ||
                           event.key.keysym.scancode == SDL_SCANCODE_EQUALS) {
                    int step = event.key.keysym.scancode == SDL_SCANCODE_EQUALS ? 10 : -10;
                    settings.volume = std::clamp(settings.volume + step, 0, 100);
                    ut::settings_changed();
                }
                break;
            case SDL_CONTROLLERDEVICEADDED: {
                std::lock_guard lock{ input_mutex };
                if (SDL_GameController* pad = SDL_GameControllerOpen(event.cdevice.which)) {
                    controllers.push_back(pad);
                    bool gyro = SDL_GameControllerHasSensor(pad, SDL_SENSOR_GYRO) &&
                                SDL_GameControllerSetSensorEnabled(pad, SDL_SENSOR_GYRO, SDL_TRUE) == 0;
                    fprintf(stderr, "controller: %s%s\n", SDL_GameControllerName(pad), gyro ? ", with gyro" : "");
                }
                break;
            }
            case SDL_CONTROLLERDEVICEREMOVED: {
                std::lock_guard lock{ input_mutex };
                SDL_GameController* pad = SDL_GameControllerFromInstanceID(event.cdevice.which);
                std::erase(controllers, pad);
                if (pad != nullptr) {
                    SDL_GameControllerClose(pad);
                }
                break;
            }
        }
    }
}

static std::vector<fs::path> file_arguments;

// The ROM is copied next to the saves, so this is only needed once. Without it the launcher asks for it.
static void find_rom() {
    ut::setup_check();
    if (!file_arguments.empty()) { // a ROM, with the patch if it isn't patched yet
        if (file_arguments.size() > 1 || recomp::select_rom(file_arguments[0], game_id) != recomp::RomValidationError::Good) {
            for (const fs::path& file : file_arguments) {
                ut::setup_add(file);
            }
        } else {
            recomp::check_all_stored_roms();
            ut::setup_check();
        }
    }
    if (!ut::setup_state().ready) {
        if (char* folder = SDL_GetBasePath()) {
            ut::setup_look_in(folder);
            SDL_free(folder);
        }
    }
    // scripted runs go straight to the game
    ut::set_launcher(!ut::setup_state().ready ||
                     (settings.launcher && (getenv("UT_INPUT") == nullptr || getenv("UT_LAUNCHER") != nullptr)));
}

static ultramodern::gfx_callbacks_t::gfx_data_t create_gfx() {
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, settings.background_input ? "1" : "0");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) {
        exit_error("Failed to initialize SDL2: %s", SDL_GetError());
    }
    NFD_Init();
    find_rom();
    return {};
}

static ultramodern::renderer::WindowHandle create_window(ultramodern::gfx_callbacks_t::gfx_data_t) {
    int width = 1280, height = 960;
    SDL_Rect usable;
    if (SDL_GetDisplayUsableBounds(0, &usable) == 0 && usable.w > 0 && usable.h > 0) {
        float scale = std::min({ 1.0f, usable.w * 0.9f / width, usable.h * 0.9f / height });
        width = (int)(width * scale);
        height = (int)(height * scale);
    }
    window = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, width, height,
                              SDL_WINDOW_RESIZABLE | SDL_WINDOW_VULKAN);
    if (window == nullptr) {
        exit_error("Failed to create window: %s", SDL_GetError());
    }
    apply_window_mode();
#ifdef _WIN32
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (!SDL_GetWindowWMInfo(window, &info)) exit_error("Failed to get the window: %s", SDL_GetError());
    return { info.info.win.window, GetCurrentThreadId() };
#else
    return window;
#endif
}

// ---- game ----

extern RspUcodeFunc njpgdspMain;
extern RspUcodeFunc aspMain;

static RspUcodeFunc* get_rsp_microcode(const OSTask* task) {
    switch (task->t.type) {
        case M_AUDTASK: return aspMain;
        case M_NJPEGTASK: return njpgdspMain;
        default: fprintf(stderr, "Unknown RSP task: %" PRIu32 "\n", task->t.type); return nullptr;
    }
}

// The game checks if this counts to tell an N64 from an emulator without an RDP, see tools/recomp/ut.toml
extern "C" uint32_t ut_rdp_clock(void) {
    return (uint32_t)(std::chrono::steady_clock::now().time_since_epoch().count() & 0xFFFFFF) | 1;
}

extern "C" void recomp_entrypoint(uint8_t* rdram, recomp_context* ctx);
gpr get_entrypoint_address();

// code isn't in the ROM's first megabyte, so the runtime doesn't register its functions by itself
static void load_code(uint8_t* rdram, recomp_context*) {
    ut::game_started(rdram);
    load_overlays(0xBBD000, (int32_t)0x8001AAC0, 0x11A650);
}

static std::string thread_name(const OSThread* t) {
    switch (t->id) {
        case 1: return "[Game] IDLE";
        case 2: return "[Game] FAULT";
        case 3: return "[Game] MAIN";
        case 4: return "[Game] GRAPH";
        case 5: return "[Game] SCHED";
        case 7: return "[Game] PADMGR";
        case 10: return "[Game] AUDIO";
        case 18: return "[Game] DMAMGR";
        case 19: return "[Game] IRQMGR";
        default: return "[Game] " + std::to_string(t->id);
    }
}

#ifndef _WIN32
static void crash_handler(int sig) {
    char head[] = "\ncrashed, signal 00\n";
    head[17] = char('0' + sig / 10);
    head[18] = char('0' + sig % 10);
    (void)!write(STDERR_FILENO, head, sizeof(head) - 1);
    void* frames[64];
    backtrace_symbols_fd(frames, backtrace(frames, 64), STDERR_FILENO);
    signal(sig, SIG_DFL);
    raise(sig);
}
#endif

int main(int argc, char** argv) {
#ifndef _WIN32
    setvbuf(stdout, nullptr, _IOLBF, 0);
    for (int sig : { SIGSEGV, SIGBUS, SIGILL, SIGABRT, SIGFPE }) {
        signal(sig, crash_handler);
    }
#endif
    for (int i = 1; i < argc; i++) {
        file_arguments.push_back(argv[i]);
    }
    recomp::Version version{};
    recomp::Version::from_string("0.1.0", version);

    fs::create_directories(config_dir());
#ifdef _WIN32
    // there's no console to write to
    if (_wfreopen((config_dir() / "log.txt").c_str(), L"w", stderr) != nullptr) setvbuf(stderr, nullptr, _IONBF, 0);
    timeBeginPeriod(1); // otherwise waiting takes up to 16 ms longer
    SDL_setenv("SDL_AUDIODRIVER", "wasapi", 1); // directsound has trouble with the queue
#endif
    recomp::register_config_path(config_dir());

    SDL_InitSubSystem(SDL_INIT_AUDIO);
    reset_audio(48000);

    recomp::register_game({
        .rom_hash = 0x0F158BAD819FF922ULL,
        .internal_name = "ZELDA ULTIMATE TRIAL",
        .game_id = game_id,
        .mod_game_id = ut::mod_game_id,
        .save_type = recomp::SaveType::Sram,
        .is_enabled = true,
        .decompression_routine = ut::decompress_rom,
        .has_compressed_code = true,
        .entrypoint_address = get_entrypoint_address(),
        .entrypoint = recomp_entrypoint,
        .on_init_callback = load_code,
    });

    recomp::overlays::register_overlays(
        { .code_sections = section_table, .num_code_sections = std::size(section_table), .total_num_sections = num_sections },
        { .table = overlay_sections_by_index, .len = std::size(overlay_sections_by_index) });

    load_settings();
    ut::hitch_start(config_dir() / "hitches.txt");
    rando::init(config_dir());
    ap::init(config_dir());
    ut::hearts_init(config_dir());
    ut::mods_register();

    recomp::start(version, {}, { .get_rsp_microcode = get_rsp_microcode },
                  { .create_render_context = ut::create_render_context },
                  { .queue_samples = queue_samples, .get_frames_remaining = get_frames_remaining, .set_frequency = set_frequency },
                  { .poll_input = poll_input, .get_input = get_input, .set_rumble = set_rumble, .get_connected_device_info = get_device },
                  { .create_gfx = create_gfx, .create_window = create_window, .update_gfx = update_gfx },
                  { .vi_callback = count_blank }, { .message_box = show_error }, { .get_game_thread_name = thread_name });
    ut::hitch_stop();
    NFD_Quit();
    return EXIT_SUCCESS;
}
