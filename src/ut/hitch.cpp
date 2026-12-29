#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <deque>
#include <mutex>
#include <thread>
#include <utility>

#ifdef __linux__
#include <sys/resource.h>
#endif

#include "debug.h"
#include "hitch.h"

namespace {
using Clock = std::chrono::steady_clock;

// The game makes 20 frames a second. The screen gets more, how many depends on the display.
constexpr double game_limit = 100, shown_limit = 45, timer_limit = 30; // ms
constexpr double settle = 1000; // until what belongs to a hitch is known
constexpr double recent = 3000; // how old a note can be to be mentioned
constexpr size_t max_size = 512 * 1024;

struct Note { Clock::time_point when; std::string what; };

std::mutex mutex;
std::condition_variable wake;
std::thread watcher;
std::atomic_bool running = false;
FILE* out = nullptr;
std::deque<Note> notes;
int area = -1;
// The older of two samples counts, the newer one can be from the middle of a hitch
size_t shaders = 0, shaders_before[2] = {};
long faults_before[2] = {};
Clock::time_point last_game, last_shown;
double average_shown = 16;

struct Hitch {
    bool open = false;
    Clock::time_point when; // the end of its first long frame
    time_t wall = 0;
    double game = 0, shown = 0, timer = 0;
    size_t shaders = 0;
    long faults = 0;
} hitch;

double ms(Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); }

long disk_faults() { // times the program waited for the disk to give it its own memory
#ifdef __linux__
    rusage usage{};
    getrusage(RUSAGE_SELF, &usage);
    return usage.ru_majflt;
#else
    return 0;
#endif
}

// with the lock
void add(double Hitch::*which, double length, Clock::time_point now) {
    if (!hitch.open) {
        hitch = {};
        hitch.open = true;
        hitch.when = now;
        hitch.wall = time(nullptr);
        hitch.shaders = shaders_before[0];
        hitch.faults = faults_before[0];
    }
    hitch.*which = std::max(hitch.*which, length);
}

void write() {
    char when[32];
    strftime(when, sizeof(when), "%F %T", localtime(&hitch.wall));
    std::string line = when;
    line += area >= 0 && area < ut::debug_area_count() ? std::string("  ") + ut::debug_area_name(area) : "  not in an area";
    auto part = [&](const char* name, double length) {
        char text[64];
        snprintf(text, sizeof(text), "  %s %.0f ms", name, length);
        if (length > 0) line += text;
    };
    part("screen", hitch.shown);
    part("game", hitch.game);
    part("system", hitch.timer);
    if (shaders > hitch.shaders) line += "  new shaders " + std::to_string(shaders - hitch.shaders);
    if (long faults = disk_faults() - hitch.faults; faults > 0) line += "  disk waits " + std::to_string(faults);
    for (const Note& note : notes) {
        double before = ms(hitch.when - note.when);
        if (before > recent || before < -settle) continue;
        char text[32];
        snprintf(text, sizeof(text), " %.1f s %s", std::abs(before) / 1000, before >= 0 ? "before" : "after");
        line += "  [" + note.what + text + "]";
    }
    fprintf(out, "%s\n", line.c_str());
    fflush(out);
    hitch.open = false;
}

void watch() {
    std::unique_lock lock{ mutex };
    Clock::time_point last = Clock::now(), sampled = last;
    while (running) {
        wake.wait_for(lock, std::chrono::milliseconds(10), [] { return !running; });
        Clock::time_point now = Clock::now();
        // Nothing but the system keeps this thread from running, the lock is never held for long
        if (double late = ms(now - last) - 10; late > timer_limit) add(&Hitch::timer, late, now);
        last = now;
        if (hitch.open && ms(now - hitch.when) > settle) write();
        if (!hitch.open && ms(now - sampled) > 500) {
            sampled = now;
            shaders_before[0] = std::exchange(shaders_before[1], shaders);
            faults_before[0] = std::exchange(faults_before[1], disk_faults());
        }
        last = Clock::now();
    }
    if (hitch.open) write();
}
} // namespace

void ut::hitch_start(const std::filesystem::path& file) {
    std::lock_guard lock{ mutex };
    if (running) return;
    std::error_code error;
    bool big = std::filesystem::file_size(file, error) > max_size && !error;
#ifdef _WIN32
    out = _wfopen(file.c_str(), big ? L"w" : L"a");
#else
    out = fopen(file.c_str(), big ? "w" : "a");
#endif
    if (out == nullptr) return;
    fprintf(out, "--- started\n");
    fflush(out);
    faults_before[0] = faults_before[1] = disk_faults();
    running = true;
    watcher = std::thread(watch);
    std::atexit(hitch_stop); // whichever way the program ends
}

void ut::hitch_stop() {
    {
        std::lock_guard lock{ mutex };
        if (!running) return;
        running = false;
    }
    wake.notify_all();
    watcher.join();
    std::lock_guard lock{ mutex };
    fclose(out);
    out = nullptr;
}

void ut::hitch_game_frame() {
    if (!running) return;
    std::lock_guard lock{ mutex };
    Clock::time_point now = Clock::now();
    if (last_game != Clock::time_point{}) {
        if (double length = ms(now - last_game); length > game_limit) add(&Hitch::game, length, now);
    }
    last_game = now;
}

void ut::hitch_shown_frame() {
    if (!running) return;
    std::lock_guard lock{ mutex };
    Clock::time_point now = Clock::now();
    if (last_shown != Clock::time_point{}) {
        double length = ms(now - last_shown);
        if (length > std::max(shown_limit, average_shown * 2.2)) add(&Hitch::shown, length, now);
        average_shown += (std::min(length, 100.0) - average_shown) * 0.05;
    }
    last_shown = now;
}

void ut::hitch_area(int scene) {
    if (!running) return;
    std::lock_guard lock{ mutex };
    if (scene == area) return;
    area = scene;
    if (scene >= 0) notes.push_back({ Clock::now(), "entered the area" });
}

void ut::hitch_shaders(size_t total) {
    if (!running) return;
    std::lock_guard lock{ mutex };
    shaders = total;
}

void ut::hitch_note(const std::string& what) {
    if (!running) return;
    std::lock_guard lock{ mutex };
    notes.push_back({ Clock::now(), what });
    while (notes.size() > 20) notes.pop_front();
}
