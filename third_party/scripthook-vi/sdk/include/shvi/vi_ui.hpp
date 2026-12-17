// ScriptHook VI - GTA VI drawing backend for shvi/ui.hpp.
//
// GTA VI has no public native names, so the backend calls three engine
// functions by name (sdk::EngineHash). The profile binds them to whatever
// draws in that build: the game's own HUD functions once they are found
// (native discovery, docs/SCRIPT_MODDING.md), or the overlay (ARCHITECTURE §F). On PS5 the
// runtime answers them itself and draws on the CPU (platforms/ps5/runtime/draw.h).
// Until a profile binds them the calls do nothing: the invoker logs an
// unknown hash once and returns zeros, so a menu plugin loads and runs blind.
//
// Contract (all coordinates normalised 0..1, origin top-left; colour 0xRRGGBBAA):
//   UI_DRAW_RECT(float x, float y, float w, float h, u32 rgba)
//   UI_DRAW_TEXT(const char* utf8, float x, float y, float scale, i32 font, u32 rgba, i32 align)
//                align 0 left (x = left edge), 1 centre, 2 right (x = right edge)
//   UI_DISABLE_MENU_CONTROLS()   keep menu keys away from the game this frame
//   UI_DRAW_MIRROR(float x, float y, float w, float h, float sx, float sy, float sw, float sh)
//                (ProxyMenu) the piece sx/sy/sw/sh of the game's own picture, scaled into x/y/w/h: a live
//                camera window. Check shvi::native_exists("UI_DRAW_MIRROR"): older cores lack it.
// Call these from a script fiber or tick callback (they run on the game thread).
#pragma once
#include "shvi.hpp"
#include "ui.hpp"

#include <cstdint>

namespace shvi::vi {

namespace engine {
inline constexpr std::uint64_t UI_DRAW_RECT = sdk::EngineHash("UI_DRAW_RECT");
inline constexpr std::uint64_t UI_DRAW_TEXT = sdk::EngineHash("UI_DRAW_TEXT");
inline constexpr std::uint64_t UI_DISABLE_MENU_CONTROLS = sdk::EngineHash("UI_DISABLE_MENU_CONTROLS");
inline constexpr std::uint64_t UI_DRAW_MIRROR = sdk::EngineHash("UI_DRAW_MIRROR");
}  // namespace engine

constexpr std::uint32_t PackRgba(const ui::Color& c) {
    return (std::uint32_t(c.r) << 24) | (std::uint32_t(c.g) << 16) | (std::uint32_t(c.b) << 8) | std::uint32_t(c.a);
}

class EngineBackend final : public ui::Backend {
public:
    void Draw(const ui::DrawCmd& c) override {
        if (c.kind == ui::DrawCmd::Rect) {
            invoke<void>(engine::UI_DRAW_RECT, c.x, c.y, c.w, c.h, PackRgba(c.color));
            return;
        }
        int align = c.align == ui::Align::Left ? 0 : c.align == ui::Align::Center ? 1 : 2;
        invoke<void>(engine::UI_DRAW_TEXT, c.text.c_str(), c.x, c.y, c.scale, c.font, PackRgba(c.color), align);
    }
};

inline void DisableMenuControls() { invoke<void>(engine::UI_DISABLE_MENU_CONTROLS); }

// A piece of the game's picture (source sx/sy/sw/sh) scaled into x/y/w/h, all normalised 0..1.
inline void DrawMirror(float x, float y, float w, float h, float sx, float sy, float sw, float sh) {
    invoke<void>(engine::UI_DRAW_MIRROR, x, y, w, h, sx, sy, sw, sh);
}

}  // namespace shvi::vi
