// Per-game profile, chosen at runtime from the executable name. One build serves every game of the same bitness;
// an unknown Unity game gets the generic profile (probe it, then add a line here or set the cameras in config.txt).
#pragma once
#include <string>
#include <windows.h>

#define UNITYVR_VERSION "1.0rc1"

namespace uxr::game {

struct Profile {
    const wchar_t* exe;        // executable file name (case-insensitive); nullptr = generic
    const char* title;         // shown in the menu / OpenXR application name
    const char* tag;           // log file <tag>.log, dumps <tag>_dump_*.bmp
    const char* worldCams;     // default world_cameras (priority order)
    const char* hudCams;       // default hud_cameras
    const char* worldMode = "first";  // default world_mode (first | stack)
    const char* probe = "0";          // default probe (1 while a game is still being adapted)
};

inline const Profile kProfiles[] = {
    {L"NEO The World Ends with You.exe", "NEO: The World Ends with You VR", "neovr", "GameCamera,Camera,Main Camera",
     "UICamera3D,UICamera2D,UICamera2DDialog,UICamera2DBG"},
    {L"LOST SPHEAR.exe", "LOST SPHEAR VR", "lostsphearvr", "MainCamera", "UiRootBack,UiRootFront", "first", "1"},
    {L"mordheim.exe", "Mordheim VR", "mordheimvr", "game_camera", ""},   // UI: Overlay canvases
    {L"shadows.exe", "Shadows: Awakening VR", "shadowsvr", "real_camera,main_camera", ""},   // UI: Overlay canvases; PostFX_Camera after main_camera
    {L"Last Epoch.exe", "Last Epoch VR", "lastepochvr", "Main Camera", "UI Camera"},
    {L"SWD6E.exe", "Xuan-Yuan Sword: Gates of Firmament VR", "xuanswordvr", "Main Camera,FightCamera,Camera_*,BigMap Camera,boxCamera_*",
     "Camera,Camera__Depth 1,FightEffectCamera", "first", "1"},   // Unity 5.0.2 x86, -force-d3d11
    {nullptr, "Unity VR", "unityvr", "Main Camera,Camera", ""},
};

inline const Profile* g_cur = &kProfiles[sizeof(kProfiles) / sizeof(kProfiles[0]) - 1];

inline void Select(const wchar_t* exeName) {
    for (auto& p : kProfiles)
        if (p.exe && _wcsicmp(p.exe, exeName) == 0) { g_cur = &p; return; }
}
inline const Profile& Current() { return *g_cur; }
inline std::wstring WTag() { std::string t = g_cur->tag; return std::wstring(t.begin(), t.end()); }

} // namespace uxr::game
