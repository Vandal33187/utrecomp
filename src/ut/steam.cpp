// "Add to Steam" in the launcher. Steam keeps the games that aren't its own in userdata/<account>/config/shortcuts.vdf, a tree
// of named values: 0 starts a group, 1 is a text, 2 a number of 4 bytes, 7 one of 8, and 8 ends a group. Steam reads it when it starts.

#include "steam.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <optional>
#include <system_error>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include "ap.h"
#include "settings.h"

namespace fs = std::filesystem;

namespace {
using Bytes = std::vector<unsigned char>;
constexpr const char* game_name = "Ultimate Trial: Recompiled";

fs::path steam_folder() {
    if (const char* other = getenv("UT_STEAM_DIR")) return other; // for tests
#ifdef _WIN32
    wchar_t path[1024];
    DWORD size = sizeof(path);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", RRF_RT_REG_SZ, nullptr, path, &size) == ERROR_SUCCESS) return path;
#else
    if (const char* home = getenv("HOME")) {
        for (const char* place : { ".local/share/Steam", ".steam/steam", "Library/Application Support/Steam" }) {
            std::error_code error;
            if (fs::is_directory(fs::path(home) / place / "userdata", error)) return fs::path(home) / place;
        }
    }
#endif
    return {};
}

// of the account that was used last, empty if nobody has signed in yet
fs::path shortcuts_file() {
    std::error_code error;
    fs::path steam = steam_folder(), best;
    if (steam.empty()) return {};
    fs::file_time_type newest{};
    for (fs::directory_iterator it(steam / "userdata", error), end; !error && it != end; it.increment(error)) {
        if (it->path().filename() == "0") continue;
        std::error_code missing;
        fs::file_time_type time = fs::last_write_time(it->path() / "config" / "localconfig.vdf", missing);
        if (!missing && (best.empty() || time > newest)) best = it->path() / "config" / "shortcuts.vdf", newest = time;
    }
    return best;
}

// The script next to the program sets things up for Steam, so that's what it should start
fs::path program_file() {
#ifdef _WIN32
    wchar_t path[2048];
    DWORD length = GetModuleFileNameW(nullptr, path, 2048);
    return length == 0 || length == 2048 ? fs::path() : fs::path(path);
#else
    std::error_code error;
    fs::path program = fs::read_symlink("/proc/self/exe", error);
    if (error) return {};
    fs::path script = program.parent_path() / "start.sh";
    return fs::exists(script, error) ? script : program;
#endif
}

std::optional<Bytes> read(const fs::path& file) {
    std::error_code error;
    if (!fs::exists(file, error)) {
        if (error) return {};
        const char none[] = "\0shortcuts\0\x08\x08";
        return Bytes(none, none + sizeof(none) - 1);
    }
    std::ifstream in(file, std::ios::binary);
    if (!in) return {};
    Bytes out{ std::istreambuf_iterator<char>(in), {} };
    if (in.bad()) return {};
    return out;
}

struct Reader {
    const Bytes& list;
    size_t at = 0;
    bool good = true;
    std::string text() {
        std::string out;
        while (at < list.size() && list[at] != 0) out += (char)list[at++];
        if (at++ >= list.size()) good = false;
        return out;
    }
    void skip(size_t size) { at += size, good = good && at <= list.size(); }
    // up to the end of the group it's in
    template <typename Found> void group(int depth, const Found& found) {
        while (good) {
            if (at >= list.size() || depth > 8) good = false;
            if (!good) return;
            int type = list[at++];
            if (type == 8) return;
            std::string name = text();
            if (type == 0) found(depth, name, std::string()), group(depth + 1, found);
            else if (type == 1) { std::string value = text(); found(depth, name, value); }
            else if (type == 2) skip(4);
            else if (type == 7) skip(8);
            else good = false;
        }
    }
};

std::string lower(std::string s) {
    for (char& c : s) c = c >= 'A' && c <= 'Z' ? (char)(c + 32) : c;
    return s;
}

uint32_t crc32(const std::string& s) {
    uint32_t crc = ~0u;
    for (unsigned char c : s) {
        crc ^= c;
        for (int i = 0; i < 8; i++) crc = crc >> 1 ^ (crc & 1 ? 0xEDB88320u : 0);
    }
    return ~crc;
}

int added = -1; // not looked yet
} // namespace

bool ut::with_shortcut(Bytes& list, const std::string& name, const std::string& program, const std::string& folder, const std::string& icon) {
    Reader reader{ list };
    int next = 0;
    bool there = false;
    if (list.empty() || list[reader.at++] != 0 || lower(reader.text()) != "shortcuts") return false;
    reader.group(0, [&](int depth, const std::string& key, const std::string& value) {
        if (depth == 0) next = std::max(next, atoi(key.c_str()) + 1);
        if (depth == 1 && lower(key) == "exe" && value.find(program) != std::string::npos) there = true;
    });
    if (!reader.good || there || reader.at >= list.size() || list[reader.at] != 8) return false;

    Bytes entry;
    auto put = [&](int type, const std::string& key) {
        entry.push_back((unsigned char)type);
        entry.insert(entry.end(), key.begin(), key.end());
        entry.push_back(0);
    };
    auto text = [&](const std::string& key, const std::string& value) {
        put(1, key);
        entry.insert(entry.end(), value.begin(), value.end());
        entry.push_back(0);
    };
    auto number = [&](const std::string& key, uint32_t value) {
        put(2, key);
        for (int i = 0; i < 4; i++) entry.push_back((unsigned char)(value >> i * 8));
    };
    std::string exe = "\"" + program + "\"";
    put(0, std::to_string(next));
    number("appid", crc32(exe + name) | 0x80000000u);
    text("AppName", name);
    text("Exe", exe);
    text("StartDir", "\"" + folder + "\"");
    text("icon", icon);
    text("ShortcutPath", "");
    text("LaunchOptions", "");
    number("IsHidden", 0);
    number("AllowDesktopConfig", 1);
    number("AllowOverlay", 1);
    number("OpenVR", 0);
    number("Devkit", 0);
    text("DevkitGameID", "");
    number("DevkitOverrideAppID", 0);
    number("LastPlayTime", 0);
    text("FlatpakAppID", "");
    put(0, "tags");
    entry.push_back(8);
    entry.push_back(8);
    list.insert(list.begin() + (ptrdiff_t)reader.at - 1, entry.begin(), entry.end()); // before the end of the group
    return true;
}

bool ut::steam_can_add() {
    if (added < 0) {
        added = 1;
        fs::path file = shortcuts_file(), program = program_file();
        if (!file.empty() && !program.empty()) {
            if (std::optional<Bytes> list = read(file)) added = !with_shortcut(*list, game_name, ut::utf8(program), "", "");
        }
    }
    return added == 0;
}

void ut::steam_add() {
    if (!steam_can_add()) return;
    std::error_code error;
    fs::path file = shortcuts_file(), program = program_file(), folder = program.parent_path(), icon = folder / "icon.png";
    std::optional<Bytes> list = read(file);
    bool good = list && with_shortcut(*list, game_name, ut::utf8(program), ut::utf8(folder), fs::exists(icon, error) ? ut::utf8(icon) : "");
    fs::path fresh = file, before = file;
    fresh += ".new", before += ".before-ultimate-trial";
    if (good) {
        std::ofstream out(fresh, std::ios::binary);
        out.write((const char*)list->data(), (std::streamsize)list->size());
        out.close();
        good = !out.fail();
    }
    if (good && fs::exists(file, error)) good = fs::copy_file(file, before, fs::copy_options::overwrite_existing, error);
    if (good) {
        fs::rename(fresh, file, error);
        good = !error;
    }
    if (!good) {
        fs::remove(fresh, error);
        ap::notify("Steam's list of games couldn't be changed.", false);
        return;
    }
    added = 1;
    ap::notify("Added to Steam. Restart Steam to see it in the library.", false);
}
