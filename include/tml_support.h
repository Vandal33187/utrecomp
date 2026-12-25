#pragma once

#include <filesystem>
#include <functional>
#include <optional>

namespace tml {
    std::filesystem::path get_program_path();
    std::filesystem::path get_asset_path(const char* asset);
    // Native picker for callers already on the platform UI thread.
    std::optional<std::filesystem::path> pick_file();
    void open_file_dialog(std::function<void(bool success, const std::filesystem::path& path)> callback);

// Apple specific methods that usually require Objective-C. Implemented in support_apple.mm.
#ifdef __APPLE__
    void dispatch_on_ui_thread(std::function<void()> func);
    std::optional<std::filesystem::path> get_application_support_directory();
    std::filesystem::path get_bundle_resource_directory();
    std::filesystem::path get_bundle_directory();
#endif
} // namespace tml
