// vrkit - renderer-independent part of the in-game settings menu (used by the D3D11 and D3D9 backends).
// Owns the ImGui context, input handling (open/close, navigation) and the menu layout. A backend creates its
// device objects, calls InitImGui once, and each frame: UpdateInput(); if open: <backend>_NewFrame(), BuildFrame(),
// then renders ImGui::GetDrawData().
#pragma once
#include <string>
#include <functional>
#include <vector>
struct ImGuiIO;
#include "vrkit_input.h"

namespace vrkit { namespace menu {

// What a custom frame drawer gets (Settings::drawFrame): the panel size and the menu state.
struct FrameState {
    float W = 0, H = 0;
    std::vector<std::string> pages;
    int page = 0, sel = 0;
    std::vector<int> items;   // indices into Options::Get().All() on this page
};

struct Settings {
    std::string title = "VR mod";
    unsigned texW = 1280, texH = 960;   // menu size (layout units = texture pixels for D3D11)
    float fontPx = 34.f;                // text size in layout units
    float fontOversample = 1.f;         // D3D9 backend: rasterise the font this much larger (the menu is scaled up when drawn)
    float backgroundAlpha = 0.94f;      // panel opacity (1 = nothing behind the menu shows through)
    std::wstring configPath;            // where Options::Save writes on close (empty: not saved)
    std::function<std::string()> statusLine;   // optional line under the title (fps, version...)
    input::Settings input;
    // Optional game theme: loadFonts replaces the default font (add fonts to io.Fonts; return false -> default font),
    // drawFrame replaces the default layout (called between ImGui::Begin/End of the full-panel window).
    std::function<bool(ImGuiIO&)> loadFonts;
    std::function<bool(const FrameState&)> drawFrame;   // false: draw the default layout this frame
};

namespace core {
bool InitImGui(const Settings& s);    // ImGui context, font, style (also configures + hooks input)
void ShutdownImGui();
const Settings& Get();
// Poll input, handle open/close and navigation. Returns true while the menu is open.
bool UpdateInput();
// Build this frame's menu (ImGui::NewFrame ... ImGui::Render). Call after the backend's NewFrame.
void BuildFrame();
bool IsOpen();
void Inject(uint32_t buttons);   // dev / tests: input::Button bits handled at the next UpdateInput
void SetOpen(bool open);
} // namespace core

} } // namespace vrkit::menu
