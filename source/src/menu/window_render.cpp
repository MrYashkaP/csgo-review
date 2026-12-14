#include "skeet/menu/theme.hpp"
#include "skeet/menu/window_render.hpp"
#include "skeet/menu_window.hpp"
#include <bit>

namespace skeet::ui {
void draw_window_frame(RenderQueue& queue, const WindowRenderState& window) { // 0x433AD3F2
    const auto& b = window.bounds;
    // Quiet layered frame; existing window geometry and input stay intact.
    queue.rectangle({b.x+4,b.y+6,b.width,b.height,0x50000000});
    queue.rectangle({b.x,b.y,b.width,b.height,theme::canvas});
    queue.rectangle_outline({b.x,b.y,b.width,b.height,theme::border},1);
    queue.rectangle_outline({b.x+1,b.y+1,b.width-2,b.height-2,0xff0d0b09},1);
    if (window.background_texture != UINT32_MAX) {
        queue.texture({b.x+6,b.y+10,window.background_texture,0xffffffff,0,0,b.width-12,b.height-16,0,1.f});
        queue.rectangle({b.x+6,b.y+10,b.width-12,b.height-16,0x99171310});
    }

}
void draw_window_accent(RenderQueue& queue, const WindowRenderState& window) { // 0x4338490E
    const auto& b=window.bounds;
    queue.horizontal_gradient({b.x+2,b.y+2,b.width-4,2,window.accent,theme::tint(window.accent,0x35)});

}
void draw_window_decorations(RenderQueue& queue, const WindowRenderState& window,
                             const Rectangle& active_tab) { // 0x433D2AB3
    draw_window_frame(queue,window);
    const auto& b=window.bounds;
    const auto width=active_tab.width;
    queue.rectangle({b.x+6,b.y+6,width,b.height-12,theme::sidebar});
    queue.rectangle({b.x+6+width,b.y+10,1,b.height-20,theme::border});
    draw_window_accent(queue,window);

}
void MenuWindow::update_transition(RenderQueue& queue) { // 0x43384045
    if (transition_state == 2) {
        const auto elapsed = read_ticks(clock_context) - transition_started;
        opacity = static_cast<float>(elapsed) / 150.0f;
        if (opacity > 1.0f) {
            transition_state = 0;
            opacity = 1.0f;
        }
    } else if (transition_state == 1) {
        const auto elapsed = read_ticks(clock_context) - transition_started;
        auto progress = static_cast<float>(elapsed) / 150.0f;
        if (progress > 1.0f) {
            input.mouse_flags &= ~std::uint32_t(12);
            transition_state = 0;
            opacity = 1.0f;
            auto flags = input.mouse_flags;
            if (!tabs.empty()) {
                for (auto* tab : std::span(tabs))
                    tab->reset_input();
                flags = input.mouse_flags;
                progress = opacity;
            } else
                progress = 1.0f;
            input.mouse_flags = flags & ~std::uint32_t(1);
        }
        opacity = 1.0f - progress;
    } else
        opacity = 1.0f;
    queue.set_alpha(opacity);
}
void MenuWindow::draw(RenderQueue& queue, std::uint32_t accent) { // 0x433AC5E2
    update_transition(queue);
    if (!(input.mouse_flags & 1))
        return;
    const WindowRenderState state{{position.x, position.y, geometry.size.x, geometry.size.y},
                                  background_texture, accent};
    draw_window_decorations(queue, state, tabs.at(navigation.active_tab)->geometry.bounds);
    for (auto* tab : std::span(tabs))
        if (tab->visible)
            tab->draw(queue, position, accent);
    if (companion) companion->draw(*this, queue, accent);
}
}
