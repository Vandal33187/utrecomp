// Is there a newer version? There are no finished builds to download, so what counts are the changes on GitHub since the one this
// was built from. Only that change's number is sent. Without a network, or for a change GitHub doesn't know, nothing is shown.

#include "update.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <string>
#include <thread>

#include <SDL.h>

#include "json/json.hpp"

#include "ap.h"
#include "build_commit.h"

namespace {
constexpr const char* project = "Vandal33187/utrecomp";
std::atomic<int> changes = 0;
} // namespace

void ut::look_for_update() {
    static bool looked = false;
    if (looked) return;
    looked = true;
    const char* other = getenv("UT_BUILD_COMMIT"); // for tests
    std::string commit = other != nullptr ? other : UT_BUILD_COMMIT;
    if (commit.empty()) return;
    std::thread([commit] {
        try {
            // the second page doesn't have the changed files
            std::string answer = ap::https_get("api.github.com", std::string("/repos/") + project + "/compare/" + commit + "...main?per_page=1&page=2");
            changes = nlohmann::json::parse(answer).value("ahead_by", 0);
        } catch (const std::exception& e) {
            fprintf(stderr, "no update check: %s\n", e.what());
        }
    }).detach();
}

int ut::newer_changes() { return changes; }

void ut::open_project_page() {
    std::string url = std::string("https://github.com/") + project;
    if (SDL_OpenURL(url.c_str()) != 0) ap::notify("The page is " + url, false);
}
