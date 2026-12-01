// x86 output: the same xrout.h interface as the in-process OpenXR output (xrout.cpp), implemented on XrBridge.
// 32-bit games can't load a 64-bit OpenXR runtime, so a 64-bit XrBridgeHost.exe (shipped next to the game exe) owns the
// OpenXR session. The game side copies left | right | HUD into a ring of 4 keyed-mutex shared D3D11 atlases on Unity's
// own device (render thread) and hands each one over with the poses it was rendered with.
//
//   atlas layout:  +-----------+-----------+
//                  |  left eye | right eye |    eyeW x eyeH each
//                  +-----------+-----------+
//                  |  HUD (hudW x hudH)    |  settings menu (vrkit, when enabled)
//                  +-----------------------+
// Unity D3D render textures are stored upside down: the host flips them in its blit (IpcShared::flipFlags).
#include "xrout.h"
#include "common/log.h"
#include "xrbridge/client.h"
#include "vrkit_menu.h"
#include "vrkit_input.h"
#include "xs_theme.h"
#include "game.h"
#include <dxgi.h>
#include <atomic>
#include <mutex>

namespace uxr::xrout {
namespace {

Settings g_s;
bool g_init = false;
unsigned g_recW = 0, g_recH = 0;

// render thread state
ID3D11Device* g_dev = nullptr;
struct Atlas { ID3D11Texture2D* tex = nullptr; IDXGIKeyedMutex* km = nullptr; };
Atlas g_atlas[xrb::kSlots];
UINT g_eyeW = 0, g_eyeH = 0, g_hudW = 0, g_hudH = 0, g_atlasW = 0, g_atlasH = 0;
DXGI_FORMAT g_atlasFmt = DXGI_FORMAT_UNKNOWN;
int g_next = 0;
bool g_failed = false;
UINT g_setW = 0, g_setH = 0;   // settings menu region (0 = none)

// settings menu (vrkit), driven on the render thread with Unity's device
std::atomic<bool> g_menuAllowed{false}, g_menuOpen{false};
bool g_menuInit = false, g_menuFailed = false;

std::atomic<uint32_t> st_submitted{0}, st_noSlot{0}, st_recreated{0};
uint32_t g_lastBeat = 0, g_lastBeatNew = 0;
std::atomic<uint32_t> g_lastSubmitBeat{0};
std::atomic<uint32_t> st_newFrames{0};

void ReleaseAtlases() {
    for (auto& a : g_atlas) {
        if (a.km) a.km->Release();
        if (a.tex) a.tex->Release();
        a = {};
    }
}

// Family of the game texture -> an UNORM atlas format with the same bits (CopySubresourceRegion needs the same group).
DXGI_FORMAT AtlasFormat(DXGI_FORMAT src) {
    switch (src) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS: case DXGI_FORMAT_R8G8B8A8_UNORM: case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        return DXGI_FORMAT_R8G8B8A8_UNORM;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS: case DXGI_FORMAT_B8G8R8A8_UNORM: case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        return DXGI_FORMAT_B8G8R8A8_UNORM;
    default: return DXGI_FORMAT_UNKNOWN;
    }
}

bool CreateAtlases(UINT ew, UINT eh, UINT hw, UINT hh, DXGI_FORMAT fmt) {
    ReleaseAtlases();
    UINT row2w = hw + g_setW, row2h = hh > g_setH ? hh : g_setH;
    UINT aw = ew * 2 > row2w ? ew * 2 : row2w, ah = eh + row2h;
    xrb::TextureSet ts;
    ts.atlasWidth = aw; ts.atlasHeight = ah; ts.dxgiFormat = fmt; ts.sync = xrb::SYNC_KEYED_MUTEX;
    ts.eyeRect[0] = {0, 0, (int32_t)ew, (int32_t)eh};
    ts.eyeRect[1] = {(int32_t)ew, 0, (int32_t)ew, (int32_t)eh};
    ts.hudRect = {0, (int32_t)eh, (int32_t)hw, (int32_t)hh};
    if (g_setW) ts.settingsRect = {(int32_t)hw, (int32_t)eh, (int32_t)g_setW, (int32_t)g_setH};
    for (int i = 0; i < xrb::kSlots; i++) {
        D3D11_TEXTURE2D_DESC d{};
        d.Width = aw; d.Height = ah; d.MipLevels = 1; d.ArraySize = 1; d.Format = fmt; d.SampleDesc.Count = 1;
        d.Usage = D3D11_USAGE_DEFAULT; d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
        d.MiscFlags = D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX;
        HRESULT hr = g_dev->CreateTexture2D(&d, nullptr, &g_atlas[i].tex);
        if (FAILED(hr)) { LOGE("xrout(bridge): shared atlas %ux%u fmt %d failed 0x%08lx", aw, ah, fmt, hr); ReleaseAtlases(); return false; }
        g_atlas[i].tex->QueryInterface(__uuidof(IDXGIKeyedMutex), (void**)&g_atlas[i].km);
        IDXGIResource* r = nullptr;
        HANDLE h = nullptr;
        if (SUCCEEDED(g_atlas[i].tex->QueryInterface(__uuidof(IDXGIResource), (void**)&r))) { r->GetSharedHandle(&h); r->Release(); }
        if (!h || !g_atlas[i].km) { LOGE("xrout(bridge): atlas %d has no shared handle / keyed mutex", i); ReleaseAtlases(); return false; }
        ts.handles[i] = (uint64_t)(uintptr_t)h;
    }
    xrb::ClientPublishTextures(ts);
    g_eyeW = ew; g_eyeH = eh; g_hudW = hw; g_hudH = hh; g_atlasW = aw; g_atlasH = ah; g_atlasFmt = fmt;
    st_recreated++;
    LOGI("xrout(bridge): atlases %ux%u (eyes %ux%u, HUD %ux%u) format %d", aw, ah, ew, eh, hw, hh, fmt);
    return true;
}

} // namespace

bool Init(const Settings& s) {
    g_s = s;
    xrb::ClientSettings cs;
    std::string tag(s.dumpPrefix.begin(), s.dumpPrefix.end());
    cs.instanceName = tag.empty() ? "UnityVR" : tag;
    cs.appName = s.appName;
    cs.hostExePath = s.dumpDir + L"\\XrBridgeHost.exe";
    cs.hostLogPath = s.dumpDir + L"\\" + s.dumpPrefix + L"_xrhost.log";
    cs.hudDistance = s.hudDistance; cs.hudWidth = s.hudWidth; cs.hudOffsetY = s.hudOffsetY; cs.hudFollowHead = s.hudFollowHead;
    cs.hudPremultiplied = true;   // UI drawn over transparent black
    cs.menuDistance = s.menuDistance; cs.menuWidth = s.menuWidth;
    if (!xrb::ClientInit(cs)) return false;
    xrb::ClientSetFlip((s.flipEyesY ? xrb::FLIP_EYES_Y : 0) | (s.flipHudY ? xrb::FLIP_HUD_Y : 0));
    xrb::ClientSetSettingsPanel(s.settingsMenuDistance, s.settingsMenuSize);
    xs_theme::SetGameDir(s.dumpDir);
    g_init = true;
    LOGI("xrout(bridge): host %S", cs.hostExePath.c_str());
    return true;
}

void Shutdown() {
    if (g_menuInit) { vrkit::menu::Shutdown(); g_menuInit = false; }
    if (g_init) xrb::ClientShutdown();
}

bool Ready() {
    if (!g_init || !xrb::ClientHostConnected()) return false;
    unsigned w, h;
    return RecommendedSize(&w, &h);
}

bool LatestPoses(Pose pose[2], Fov fov[2], int64_t* time) {
    static_assert(sizeof(Pose) == sizeof(xrb::IpcPose) && sizeof(Fov) == sizeof(xrb::IpcFov), "layout");
    return g_init && xrb::ClientGetLatestPoses((xrb::IpcPose*)pose, (xrb::IpcFov*)fov, time);
}

bool RecommendedSize(unsigned* w, unsigned* h) {
    if (!g_recW) {
        if (!g_init || !xrb::ClientHostConnected()) return false;
        unsigned rw = 0, rh = 0;
        if (!xrb::ClientWaitRecommendedSize(&rw, &rh, 1)) return false;
        g_recH = rh; g_recW = rw;
    }
    *w = g_recW; *h = g_recH;
    return true;
}

void Recenter() { if (g_init) xrb::ClientRequestRecenter(); }
void RequestDump(uint32_t id) { if (g_init) xrb::ClientRequestDump(id); }
void SetHud(float distance, float width, float offsetY, bool followHead) { if (g_init) xrb::ClientSetHud(distance, width, offsetY, followHead); }
void SetMenuPanel(float distance, float width) { if (g_init) xrb::ClientSetMenu(distance, width); }
void EnableSettingsMenu() {
    if (!g_s.settingsMenu) return;
    vrkit::input::InstallHooks();   // neutral pad for the game while the menu is open
    g_menuAllowed = true;
}
bool SettingsMenuOpen() { return g_menuOpen.load(); }

namespace {
// Render thread, Unity's device. vrkit keeps its own device-context state, so Unity's bindings are untouched.
void InitMenu(ID3D11DeviceContext* ctx) {
    vrkit::menu::Settings ms;
    ms.title = g_s.menuTitle;
    ms.configPath = g_s.configPath;
    ms.statusLine = g_s.menuStatus;
    ms.loadFonts = [](ImGuiIO& io) { return xs_theme::LoadFonts(io); };
    const bool* style = g_s.menuGameStyle;
    auto status = g_s.menuStatus;
    ms.drawFrame = [style, status](const vrkit::menu::FrameState& fs) {
        if (style && !*style) return false;
        xs_theme::Draw(fs, "v" UNITYVR_VERSION, status ? status() : std::string());
        return true;
    };
    if (!vrkit::menu::Init(g_dev, ctx, ms)) { LOGE("xrout(bridge): settings menu unavailable"); g_menuFailed = true; return; }
    vrkit::input::InstallHooks();   // again: the game may have loaded its XInput DLL after start-up
    g_setW = vrkit::menu::Width(); g_setH = vrkit::menu::Height();
    g_menuInit = true;
    LOGI("xrout(bridge): settings menu ready %ux%u (hold L3+R3 or press Insert)", g_setW, g_setH);
}
}

void MenuInject(uint32_t buttons) { vrkit::menu::core::Inject(buttons); }

namespace { std::atomic<bool> g_closeMenu{false}; }
void SetSharpen(float v) { if (g_init) xrb::ClientSetSharpen(v); }
bool RecordAvailable() { return g_init && (xrb::ClientRecordState(nullptr) & xrb::RECORD_AVAILABLE); }
void RequestRecord(int seconds) {
    if (!g_init) return;
    xrb::ClientRequestRecord((uint32_t)seconds);
    g_closeMenu = true;   // the menu itself would be in the video: close it (next render-thread frame)
    LOGI("record: asked the host for a %d s clip", seconds);
}
std::string RecordStatus() {
    if (!g_init) return {};
    float sec = 0;
    uint32_t st = xrb::ClientRecordState(&sec);
    char b[32] = {};
    if (st & xrb::RECORD_ACTIVE) snprintf(b, sizeof(b), "REC %d:%02d", (int)sec / 60, (int)sec % 60);
    else if (st & xrb::RECORD_ERROR) snprintf(b, sizeof(b), "recorder error");
    return b;
}

void SubmitRenderThread(ID3D11Texture2D* left, ID3D11Texture2D* right, ID3D11Texture2D* hud, DXGI_FORMAT viewFormat,
                        const FrameInfo& fi) {
    if (!g_init || g_failed || !left || !right || !xrb::ClientHostConnected()) return;
    if (!g_dev) { left->GetDevice(&g_dev); if (!g_dev) return; }
    ID3D11DeviceContext* ctx = nullptr;
    g_dev->GetImmediateContext(&ctx);
    D3D11_TEXTURE2D_DESC ed{}, hd{};
    left->GetDesc(&ed);
    if (hud) hud->GetDesc(&hd);
    if (g_menuAllowed && !g_menuInit && !g_menuFailed) InitMenu(ctx);
    bool menuOpen = false;
    if (g_menuInit) {
        if (g_closeMenu.exchange(false)) vrkit::menu::SetOpen(false);
        menuOpen = vrkit::menu::Update();
        if (menuOpen != g_menuOpen.load()) LOGI("xrout(bridge): settings menu %s", menuOpen ? "opened" : "closed");
        g_menuOpen = menuOpen;
    }
    DXGI_FORMAT fmt = AtlasFormat(ed.Format);
    if (fmt == DXGI_FORMAT_UNKNOWN) { LOGE("xrout(bridge): unsupported eye format %d", ed.Format); g_failed = true; ctx->Release(); return; }
    UINT hw = hud ? hd.Width : g_hudW ? g_hudW : 16, hh = hud ? hd.Height : g_hudH ? g_hudH : 16;
    static UINT atlasSetW = 0;
    if (!g_atlas[0].tex || atlasSetW != g_setW || ed.Width != g_eyeW || ed.Height != g_eyeH || hw != g_hudW || hh != g_hudH || fmt != g_atlasFmt) {
        if (!CreateAtlases(ed.Width, ed.Height, hw, hh, fmt)) { g_failed = true; ctx->Release(); return; }
        atlasSetW = g_setW;
    }
    // Free slot: key 0 = released by the host (or never used). Key 1 = submitted but not taken yet: reusable unless it
    // is the newest one (the host may be about to take it).
    int last = xrb::ClientLastSubmittedSlot(), slot = -1;
    for (int k = 0; k < xrb::kSlots && slot < 0; k++) {
        int s = (g_next + k) % xrb::kSlots;
        if (g_atlas[s].km->AcquireSync(0, 0) == S_OK) slot = s;
        else if (s != last && g_atlas[s].km->AcquireSync(1, 0) == S_OK) slot = s;
    }
    if (slot < 0) { st_noSlot++; ctx->Release(); return; }
    ID3D11Texture2D* dst = g_atlas[slot].tex;
    ctx->CopySubresourceRegion(dst, 0, 0, 0, 0, left, 0, nullptr);
    ctx->CopySubresourceRegion(dst, 0, g_eyeW, 0, 0, right, 0, nullptr);
    if (hud && AtlasFormat(hd.Format) == fmt) ctx->CopySubresourceRegion(dst, 0, 0, g_eyeH, 0, hud, 0, nullptr);
    if (menuOpen && g_setW && fmt == DXGI_FORMAT_R8G8B8A8_UNORM)
        ctx->CopySubresourceRegion(dst, 0, g_hudW, g_eyeH, 0, vrkit::menu::Texture(), 0, nullptr);
    g_atlas[slot].km->ReleaseSync(1);
    ctx->Release();
    uint32_t flags = 0;
    if (fi.flags & FRAME_HUD_VISIBLE) flags |= xrb::SLOT_HUD_VISIBLE;
    if (fi.flags & FRAME_MENU_MODE) flags |= xrb::SLOT_MENU_MODE;
    if (menuOpen && g_setW) flags |= xrb::SLOT_SETTINGS;
    xrb::ClientSubmitSlot(slot, (const xrb::IpcPose*)fi.pose, (const xrb::IpcFov*)fi.fov, fi.time, flags);
    g_next = (slot + 1) % xrb::kSlots;
    st_submitted++;
    uint32_t beat = xrb::ClientHostFrameCount();
    if (beat != g_lastSubmitBeat.exchange(beat)) st_newFrames++;
}

double WaitForHeadsetFrame(DWORD timeoutMs) {
    if (!g_init) return 0;
    LARGE_INTEGER f, a, b;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&a);
    xrb::ClientWaitHostFrame(timeoutMs);
    QueryPerformanceCounter(&b);
    return (b.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart;
}

XrPerf TakeXrPerf() {
    XrPerf p{};
    int64_t per = g_init ? xrb::ClientDisplayPeriodNs() : 0;
    p.periodMs = per / 1e6;
    uint32_t beat = g_init ? xrb::ClientHostFrameCount() : 0;
    p.frames = beat - g_lastBeat;
    g_lastBeat = beat;
    p.intervalAvg = p.periodMs;
    return p;
}

Stats TakeStats() {
    Stats s{};
    s.submitted = st_submitted.exchange(0);
    s.noSlot = st_noSlot.exchange(0);
    s.recreated = st_recreated.exchange(0);
    uint32_t beat = g_init ? xrb::ClientHostFrameCount() : 0;
    s.xrFrames = beat - g_lastBeatNew;
    g_lastBeatNew = beat;
    s.xrNewFrames = st_newFrames.exchange(0);
    s.xrNoFrame = s.xrFrames > s.xrNewFrames ? s.xrFrames - s.xrNewFrames : 0;
    return s;
}

const char* StateName() {
    if (!g_init) return "off";
    if (*xrb::ClientHostError()) return "host error";
    if (xrb::ClientHostVisible()) return "visible";
    if (xrb::ClientHostConnected()) return "connected";
    return "waiting for host";
}

} // namespace uxr::xrout
