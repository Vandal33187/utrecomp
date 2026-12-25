#pragma once

#include <memory>
#include "recomp_ui.h"

namespace RT64 {
    struct RenderInterface;
    struct RenderDevice;
    struct RenderCommandList;
    struct RenderFramebuffer;
}; // namespace RT64

namespace Rml {
    class RenderInterface;
}

namespace recompui {
    class RmlRenderInterface_RT64_impl;

    class RmlRenderInterface_RT64 {
    private:
        std::unique_ptr<RmlRenderInterface_RT64_impl> impl;

    public:
        RmlRenderInterface_RT64();
        ~RmlRenderInterface_RT64();
        void reset();
        void init(RT64::RenderInterface* interface, RT64::RenderDevice* device);
        Rml::RenderInterface* get_rml_interface();

        // a frame spans the whole UI hook, drawing is the part of it that renders the contexts
        void begin_frame(RT64::RenderCommandList* list);
        void end_frame();
        void begin_draw(int image_width, int image_height);
        void end_draw(RT64::RenderFramebuffer* framebuffer);
        void queue_image_from_bytes_file(const std::string& src, const std::vector<char>& bytes);
        void queue_image_from_bytes_rgba32(const std::string& src, const std::vector<char>& bytes, uint32_t width,
                                           uint32_t height);
        void queue_image_release(const std::string& src);
    };
} // namespace recompui
