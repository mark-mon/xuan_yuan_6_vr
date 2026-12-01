// Unity VR - entry point. Loaded as version.dll by UnityPlayer.dll (Unity 2017+) or by the game exe (Unity 5.x).
// Waits for the scripting runtime (IL2CPP GameAssembly.dll or embedded Mono), hooks Unity's per-camera and per-frame
// callbacks on the main thread, then runs the probe and/or native stereo. The game profile comes from the exe name.
#include <windows.h>
#include <string>
#include "common/log.h"
#include "common/config.h"
#include "unity/il2cpp.h"
#include "unity/unity.h"
#include "unity/gui_capture.h"
#include "unity/probe.h"
#include "vr/stereo.h"
#include "vr/xrout.h"
#include "MinHook.h"
#include "game.h"
#include "common/watchdog.h"
#include "vrkit_input.h"

using namespace uxr;

static std::wstring g_gameDir;
static Config g_cfg;
static bool g_probe = true;
static bool g_vr = false;
static bool g_kbdPad = false;
static bool g_cfgReplaced = false;
// Bump when a default in kDefaultConfig changes in a way an old config.txt would break (cameras, HUD size).
static constexpr int kConfigVersion = 2;

static const char kDefaultConfig[] =
    "# %TITLE% - configuration\n"
    "# key = value. Lines starting with # are comments. Restart the game after editing.\n"
    "# Written by the mod; a config from an older, incompatible mod version is renamed to config_old.txt and rewritten.\n"
    "config_version = %CFGVER%\n"
    "\n"
    "# 0 = mod does nothing at all\n"
    "enabled = 1\n"
    "# 0 error, 1 warn, 2 info, 3 debug, 4 trace\n"
    "log_level = 2\n"
    "\n"
    "# ---- VR output (native OpenXR, SteamVR or any OpenXR runtime)\n"
    "vr = 1\n"
    "# Per-eye render size: headset recommended size x preset (performance 70%, balanced 85%, native 100%, high 120%,\n"
    "# ultra 140%, custom = render_scale), or eye_width/eye_height if both > 0\n"
    "render_preset = native\n"
    "render_scale = 1.0\n"
    "# image effects that size their buffers from Screen.width/height (SMAA, SSAO) see the eye size while eyes render\n"
    "eye_screen_size = 1\n"

    "# logos / pre-rendered movies (drawn with OnGUI) shown on the big panel in the headset\n"
    "gui_capture = 1\n"
    "# LumaSharpen on the 3D view: 0 = off, 0.65 = classic, up to 2\n"
    "luma_sharpen = 0\n"
    "eye_width = 0\n"
    "eye_height = 0\n"
    "# Head tracking moves the game camera with your head. world_scale = game units per metre of head motion\n"
    "head_tracking = 1\n"
    "world_scale = 1.0\n"
    "# 1 = remove the game camera's downward tilt (keep its heading) so the horizon stays level\n"
    "level_camera = 0\n"
    "\n"
    "# Unity renders into D3D textures upside down; the headset images are flipped back (set 0 if upside down)\n"
    "flip_eyes_y = 1\n"
    "flip_hud_y = 1\n"
    "# Mirror left-right (only if the image looks mirrored)\n"
    "flip_eyes_x = 0\n"
    "flip_hud_x = 0\n"
    "\n"
    "# ---- Performance\n"
    "# Render at most one game frame per headset frame (stops the game from flooding the GPU)\n"
    "frame_pacing = 1\n"
    "# 0 = do not also render the 3D world to the monitor (saves a full-resolution render per frame; the monitor then\n"
    "#     shows only what the game draws on top)\n"
    "desktop_world = 1\n"
    "# One performance line per second in %LOG% (perf_log_slow_ms > 0: only seconds with a slower game frame)\n"
    "perf_log = 0\n"
    "perf_log_slow_ms = 0\n"
    "\n"
    "# ---- HUD / UI on its own panel\n"
    "hud_layer = 1\n"
    "# Screen Space Overlay canvases (no UI camera) are moved onto a HUD camera of the mod so they reach the HUD panel\n"
    "hud_overlay_canvases = 1\n"
    "# HUD texture size; 0 = same as the game window (keeps mouse clicks on the UI exact)\n"
    "hud_tex_width = 0\n"
    "hud_tex_height = 0\n"
    "hud_distance = 1.6\n"
    "hud_size = 1.6\n"
    "hud_offset_y = -0.05\n"
    "hud_follow_head = 0\n"
    "# Draw the mouse pointer on the HUD panel while the game shows it (scale 0 = auto)\n"
    "hud_cursor = 1\n"
    "hud_cursor_scale = 0\n"
    "# Full-screen menus (no 3D world) are shown on a larger panel\n"
    "menu_distance = 2.0\n"
    "menu_size = 2.4\n"
    "\n"
    "# ---- In-headset settings menu: hold L3+R3 (both stick clicks) or press Insert. Changes are saved here on close.\n"
    "settings_menu = 1\n"
    "settings_menu_distance = 1.0\n"
    "settings_menu_size = 0.9\n"
    "# 0 = the menu stays fixed in the room where you looked when it opened; 1 = it follows your head\n"
    "settings_menu_follow_head = 0\n"
    "\n"
    "# ---- Cameras (names as logged in %LOG%). world_mode = first: the first listed world camera that renders is used;\n"
    "# stack: every listed camera that renders to the screen is rendered per eye, in camera depth order (layered cameras)\n"
    "world_mode = %MODE%\n"
    "# matrix: the game camera's pose comes from its view matrix (works when the game sets it directly); transform\n"
    "camera_pose = matrix\n"
    "world_cameras = %WORLD%\n"
    "hud_cameras = %HUD%\n"
    "\n"
    "# ---- Keys (virtual-key codes): F9 recenter, F10 HUD on/off, F11 debug dump of the headset images\n"
    "key_recenter = 0x78\n"
    "key_hud = 0x79\n"
    "key_dump = 0x7A\n"
    "\n"
    "# ---- Diagnostics\n"
    "# Logs every camera / canvas on scene changes and on the hotkey (F8) - for adapting the mod\n"
    "probe = %PROBE%\n"
    "probe_hotkey = 0x77\n"
    "# Testing: request a headset image dump this many seconds after VR starts (0 = off)\n"
    "debug_dump_at_sec = 0\n";

// ---- hooks (Unity main thread)
typedef void (*FireOnPreCull_t)(il2cpp::Object* cam, const il2cpp::MethodInfo* mi);
typedef void (*SendWillRenderCanvases_t)(const il2cpp::MethodInfo* mi);
static FireOnPreCull_t o_FireOnPreCull = nullptr;
static SendWillRenderCanvases_t o_SendWillRenderCanvases = nullptr;
static SendWillRenderCanvases_t o_InvokeOnBeforeRender = nullptr;   // same signature: static void (MethodInfo*)
static int g_lastStereoFrame = -2;
static int g_beforeRenderFrames = 0;   // how often the preferred per-frame hook has fired

// Stereo runs once per frame after LateUpdate and before rendering. Preferred: Application.InvokeOnBeforeRender
// (exactly once per frame). Fallback: the first Canvas.SendWillRenderCanvases of a frame (the game can force extra
// canvas updates, so it may fire several times per frame).
static void StereoTick(bool fromBeforeRender) {
    if (!g_vr) return;
    if (fromBeforeRender) g_beforeRenderFrames++;
    else if (g_beforeRenderFrames > 0) return;
    int f = unity::FrameCount();
    if (f == g_lastStereoFrame) return;
    g_lastStereoFrame = f;
    stereo::OnFrame();
}
static int g_lastTickFrame = -2;
static bool g_firstTick = true;

static void FrameTick() {
    watchdog::Beat(watchdog::kMain, "game main");
    int f = unity::FrameCount();
    if (f == g_lastTickFrame) return;
    g_lastTickFrame = f;
    if (g_firstTick) {
        g_firstTick = false;
        LOGI("first main-thread tick on thread %lu (frame %d)", GetCurrentThreadId(), f);
        probe::LogSystem();
    }
    if (g_probe) probe::Tick();
    static DWORD s_padScan = 0;   // the game may load its XInput DLL late: (re)try the hooks now and then
    if (g_kbdPad && GetTickCount() - s_padScan > 2000) { s_padScan = GetTickCount(); vrkit::input::InstallHooks(); }
}

static void h_SendWillRenderCanvases(const il2cpp::MethodInfo* mi) {
    FrameTick();
    StereoTick(false);
    o_SendWillRenderCanvases(mi);
}

typedef void (*CameraRender_t)(il2cpp::Object* cam, const il2cpp::MethodInfo* mi);
static CameraRender_t o_CameraRender = nullptr;
// Camera.Render() called by game scripts (our own eye renders call the icall directly and never come through here).
static void h_CameraRender(il2cpp::Object* cam, const il2cpp::MethodInfo* mi) {
    if (g_vr && !stereo::OnGameCameraRender(cam)) return;
    o_CameraRender(cam, mi);
}

static void h_InvokeOnBeforeRender(const il2cpp::MethodInfo* mi) {
    StereoTick(true);
    o_InvokeOnBeforeRender(mi);
}

static void h_FireOnPreCull(il2cpp::Object* cam, const il2cpp::MethodInfo* mi) {
    FrameTick(); // fallback when no canvas exists
    if (g_vr) stereo::OnCameraPreCull(cam);
    if (g_probe && !stereo::InOwnRender()) probe::OnCameraPreCull(cam);
    o_FireOnPreCull(cam, mi);
}

typedef int(__cdecl* ScreenDim_t)();
static ScreenDim_t o_ScreenW = nullptr, o_ScreenH = nullptr;
static int __cdecl h_ScreenW() { int v; return stereo::EyeScreenSize(&v, nullptr) ? v : o_ScreenW(); }
static int __cdecl h_ScreenH() { int v; return stereo::EyeScreenSize(nullptr, &v) ? v : o_ScreenH(); }

static void HookIcall(const il2cpp::MethodInfo* m, const char* name, void* detour, void** orig) {
    void* t = il2cpp::IcallAddress(m, name);
    if (t && MH_CreateHook(t, detour, orig) == MH_OK && MH_EnableHook(t) == MH_OK) LOGI("hooked icall %s at %p", name, t);
    else LOGE("hook icall %s failed (%p)", name, t);
}

static bool HookMethod(const il2cpp::MethodInfo* m, void* detour, void** orig, const char* what) {
    void* target = il2cpp::CompiledCode(m);
    if (!target) { LOGE("hook %s: no method pointer", what); return false; }
    if (MH_CreateHook(target, detour, orig) != MH_OK || MH_EnableHook(target) != MH_OK) {
        LOGE("hook %s: MinHook failed", what);
        return false;
    }
    if (il2cpp::IsMono()) LOGI("hooked %s at %p (JIT)", what, target);
    else LOGI("hooked %s at GameAssembly+0x%llx", what, (unsigned long long)((char*)target - (char*)il2cpp::gameAssembly));
    return true;
}

// Scripting runtime: IL2CPP (GameAssembly.dll) or embedded Mono (Unity 5.x mono.dll, 2017+ mono-2.0-bdwgc.dll).
static bool FindRuntime(DWORD timeoutMs) {
    static const wchar_t* kMono[] = {L"mono-2.0-bdwgc.dll", L"mono-2.0-sgen.dll", L"mono.dll"};
    for (DWORD t0 = GetTickCount(); GetTickCount() - t0 < timeoutMs; Sleep(5)) {
        if (HMODULE ga = GetModuleHandleW(L"GameAssembly.dll")) {
            LOGI("GameAssembly.dll at %p: IL2CPP", ga);
            return il2cpp::LoadApi(ga);
        }
        for (auto* n : kMono)
            if (HMODULE m = GetModuleHandleW(n)) {
                LOGI("%ls at %p: Mono", n, m);
                return il2cpp::LoadMonoApi(m);
            }
    }
    LOGE("no scripting runtime (GameAssembly.dll / mono) loaded within %lu ms", timeoutMs);
    return false;
}

static DWORD WINAPI AttachedInit(void*);

static DWORD WINAPI InitThread(void*) {
    if (!FindRuntime(120000)) { LOGE("scripting runtime API incomplete; giving up"); return 0; }
    if (!il2cpp::WaitForRuntime(120000)) { LOGE("%s runtime did not initialise", il2cpp::BackendName()); return 0; }
    // Unity 5's Boehm GC only knows threads created after mono.dll loaded (it registers them on DLL_THREAD_ATTACH);
    // this thread was created from our DllMain before that, so attaching it aborts ("not registered with the GC").
    // Do the runtime work on a fresh thread.
    if (il2cpp::IsMono()) {
        CloseHandle(CreateThread(nullptr, 0, AttachedInit, nullptr, 0, nullptr));
        return 0;
    }
    return AttachedInit(nullptr);
}

static DWORD WINAPI AttachedInit(void*) {
    Sleep(200);
    il2cpp::AttachThisThread();
    LOGI("%s runtime up", il2cpp::BackendName());
    if (!unity::Init()) { LOGE("UnityEngine classes not found"); return 0; }
    g_vr = stereo::Init(g_cfg, g_gameDir);

    if (MH_Initialize() != MH_OK) { LOGE("MH_Initialize failed"); return 0; }
    if (g_cfg.GetBool("crash_log", true)) {
        bool ok = watchdog::HookExits([](void* t, void* d, void** o) {
            return t && MH_CreateHook(t, d, o) == MH_OK && MH_EnableHook(t) == MH_OK;
        });
        LOGI("exit logging %s", ok ? "on" : "FAILED");
    }
    if (g_vr) xrout::EnableSettingsMenu();
    if (g_vr && g_cfg.GetBool("gui_capture", true)) uxr::unity::gui::Install();
    if (g_vr) {   // always hooked; stereo::EyeScreenSize() follows the live eye_screen_size option
        HookIcall(unity::M.Screen_get_width, "UnityEngine.Screen::get_width()", (void*)h_ScreenW, (void**)&o_ScreenW);
        HookIcall(unity::M.Screen_get_height, "UnityEngine.Screen::get_height()", (void*)h_ScreenH, (void**)&o_ScreenH);
    }
    if (g_kbdPad) { vrkit::input::SetKeyboardPad(true); vrkit::input::InstallHooks(); LOGI("debug_keyboard_pad: numpad = pad 0"); }
    HookMethod(unity::M.Camera_FireOnPreCull, (void*)h_FireOnPreCull, (void**)&o_FireOnPreCull, "Camera.FireOnPreCull");
    if (unity::M.Canvas_SendWillRenderCanvases)
        HookMethod(unity::M.Canvas_SendWillRenderCanvases, (void*)h_SendWillRenderCanvases,
                   (void**)&o_SendWillRenderCanvases, "Canvas.SendWillRenderCanvases");
    if (const il2cpp::MethodInfo* render = il2cpp::FindMethod(unity::M.Camera, "Render", 0))
        HookMethod(render, (void*)h_CameraRender, (void**)&o_CameraRender, "Camera.Render (managed)");
    if (unity::M.Application_InvokeOnBeforeRender)
        HookMethod(unity::M.Application_InvokeOnBeforeRender, (void*)h_InvokeOnBeforeRender,
                   (void**)&o_InvokeOnBeforeRender, "Application.InvokeOnBeforeRender");
    else LOGI("no Application.InvokeOnBeforeRender (Unity < 2017.1): per-frame work runs from the first canvas update");
    il2cpp::DetachInitThread();
    LogFlush();
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(inst);

    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    g_gameDir = exe;
    g_gameDir = g_gameDir.substr(0, g_gameDir.find_last_of(L"\\/"));
    // Only activate inside the game itself (UnityCrashHandler etc. may also load version.dll from here).
    std::wstring exeName = std::wstring(exe).substr(g_gameDir.size() + 1);
    if (_wcsnicmp(exeName.c_str(), L"UnityCrashHandler", 17) == 0) return TRUE;
    game::Select(exeName.c_str());
    const game::Profile& prof = game::Current();

    std::wstring cfgPath = g_gameDir + L"\\config.txt";
    {
        std::string text = kDefaultConfig;
        auto rep = [&](const char* k, const std::string& v) {
            for (size_t p; (p = text.find(k)) != std::string::npos;) text.replace(p, strlen(k), v);
        };
        rep("%TITLE%", prof.title); rep("%WORLD%", prof.worldCams); rep("%MODE%", prof.worldMode); rep("%HUD%", prof.hudCams); rep("%PROBE%", prof.probe);
        rep("%LOG%", std::string(prof.tag) + ".log");
        rep("%CFGVER%", std::to_string(kConfigVersion));
        WriteDefaultConfig(cfgPath.c_str(), text.c_str());
        g_cfg.Load(cfgPath.c_str());
        // Defaults that matter changed (per-game cameras, HUD size): an old config would keep the stale values.
        if (g_cfg.GetInt("config_version", 0) < kConfigVersion) {
            MoveFileExW(cfgPath.c_str(), (g_gameDir + L"\\config_old.txt").c_str(), MOVEFILE_REPLACE_EXISTING);
            WriteDefaultConfig(cfgPath.c_str(), text.c_str());
            g_cfgReplaced = true;
        }
    }
    g_cfg = Config{};
    g_cfg.Load(cfgPath.c_str());
    if (!g_cfg.GetBool("enabled", true)) return TRUE;

    LogInit((g_gameDir + L"\\" + game::WTag() + L".log").c_str(), g_cfg.GetInt("log_level", LOG_INFO));
    LOGI("%s (Unity VR " UNITYVR_VERSION ", %s) built " __DATE__ " " __TIME__ "; exe '%ls'", prof.title,
         sizeof(void*) == 8 ? "x64" : "x86", exeName.c_str());
    if (g_cfgReplaced) LOGW("config.txt was from an older mod version: saved as config_old.txt, new defaults written");
    g_cfg.Dump();
    g_probe = g_cfg.GetBool("probe", false);
    g_kbdPad = g_cfg.GetBool("debug_keyboard_pad", false);
    probe::SetHotkey(g_cfg.GetInt("probe_hotkey", VK_F8));

    if (g_cfg.GetBool("crash_log", true)) watchdog::InstallCrashLogger();
    if (g_cfg.GetBool("watchdog", true)) watchdog::Start((DWORD)g_cfg.GetInt("watchdog_ms", 10000));
    CloseHandle(CreateThread(nullptr, 0, InitThread, nullptr, 0, nullptr));
    return TRUE;
}
