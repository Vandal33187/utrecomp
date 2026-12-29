#pragma once

#include <atomic>
#include <filesystem>
#include <memory>

#include "common/rt64_user_configuration.h"
#include "ultramodern/renderer_context.hpp"

namespace RT64 {
    struct Application;
}

namespace ut {
    // mouse aiming, in degrees
    bool is_aiming(int within = 200); // milliseconds
    void aim(float right, float down);
    void reset_aim();

    // frames put on screen, for UT_FPS
    // what's on in the mod Gameplay Extras (assets/gameplay_extras.rtz), set by mods_refresh()
    inline std::atomic<bool> move_aim = false, stamina_on = false, dodge_on = false, hearts_on = false, short_death_on = false, bank_on = false, loans_on = false, sleep_on = false, info_on = false;
    inline std::atomic<int> hearts_lost = 1, hearts_kept = 3; // for each death, at least
    inline std::atomic<bool> pinwheel_on = false; // the mod in assets/endless_pinwheel.rtz
    bool walks_aiming(int within); // aim.cpp: the left stick is for walking in first person now
    void aim_walk(float x, float y); // the left stick then, up is positive
    void name_matrix(uint32_t address, uint32_t id, bool jumped, int limb = 0); // smooth.cpp; limb is the one of Link it hangs on
    void hearts_init(const std::filesystem::path& folder); // hearts.cpp
    void hearts_mix(int16_t* samples, size_t count, uint32_t rate);
    void link_drawn(bool on); // the matrices from here on are Link's
    void link_drawn_limb(int limb, const float* matrix);
    inline std::atomic<int> shown_frames = 0;
    inline std::atomic<int> named_matrices = 0, snapped_matrices = 0, camera_cuts = 0;
    class RT64Context final : public ultramodern::renderer::RendererContext {
    public:
        ~RT64Context() override;
        RT64Context(uint8_t* rdram, ultramodern::renderer::WindowHandle window_handle, bool developer_mode);

        bool valid() override { return static_cast<bool>(app); }
        bool update_config(const ultramodern::renderer::GraphicsConfig& old_config,
                           const ultramodern::renderer::GraphicsConfig& new_config) override;
        void enable_instant_present() override;
        void send_dl(const OSTask* task) override;
        void update_screen() override;
        void shutdown() override;
        uint32_t get_display_framerate() const override;
        float get_resolution_scale() const override;

    private:
        std::unique_ptr<RT64::Application> app;
    };

    std::unique_ptr<ultramodern::renderer::RendererContext>
    create_render_context(uint8_t* rdram, ultramodern::renderer::WindowHandle window_handle, bool developer_mode);
} // namespace ut
