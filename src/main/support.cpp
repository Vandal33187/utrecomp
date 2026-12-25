#include "tml_support.h"

#include <SDL.h>
#include "nfd.h"

namespace tml {
    std::optional<std::filesystem::path> pick_file() {
        nfdnchar_t* native_path = nullptr;
        nfdresult_t result = NFD_OpenDialogN(&native_path, nullptr, 0, nullptr);
        if (result != NFD_OKAY) {
            if (result == NFD_ERROR) {
                SDL_Log("Unable to open file picker: %s", NFD_GetError());
            }
            return std::nullopt;
        }
        std::filesystem::path path{ native_path };
        NFD_FreePathN(native_path);
        return path;
    }

    static void perform_file_dialog_operation(const std::function<void(bool, const std::filesystem::path&)>& callback) {
        auto path = pick_file();
        callback(path.has_value(), path.value_or(std::filesystem::path{}));
    }

    std::filesystem::path get_program_path() {
#if defined(__APPLE__)
        return get_bundle_resource_directory();
#elif defined(__linux__) && defined(RECOMP_FLATPAK)
        return "/app/bin";
#else
        return "";
#endif
    }

    std::filesystem::path get_asset_path(const char* asset) {
        return get_program_path() / "assets" / asset;
    }

    void open_file_dialog(std::function<void(bool success, const std::filesystem::path& path)> callback) {
#ifdef __APPLE__
        dispatch_on_ui_thread([callback]() { perform_file_dialog_operation(callback); });
#else
        perform_file_dialog_operation(callback);
#endif
    }
} // namespace tml
