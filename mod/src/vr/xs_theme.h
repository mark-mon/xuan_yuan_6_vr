#pragma once
// Xuan-Yuan Sword: Gates of Firmament look for the vrkit settings menu (xs_theme.cpp).
#include <string>
#include "vrkit_menu_core.h"
struct ImGuiIO;
namespace xs_theme {
void SetGameDir(const std::wstring& dir);                    // folder of SWD6E.exe (fonts are read from its asset bundles)
bool LoadFonts(ImGuiIO& io);                                 // the game's LiShu font (false: vrkit's default font)
void Draw(const vrkit::menu::FrameState& fs, const std::string& version, const std::string& status);
}
