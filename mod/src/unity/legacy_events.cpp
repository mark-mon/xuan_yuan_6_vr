// GL.IssuePluginEvent(IntPtr callback, int id) for Unity < 5.2, which only has the legacy IssuePluginEvent(int) that
// calls the UnityRenderEvent export of registered native plugins (our proxy DLL is not one).
//
// Emulation: a few tiny "marker" render textures. To queue a call, the main thread makes marker k active and clears it
// (GL.Clear). Unity turns that into ID3D11DeviceContext::ClearRenderTargetView on its render thread, in command order,
// exactly where a plugin event would run. A hook on ClearRenderTargetView recognises the marker and runs the callback.
#include "unity.h"
#include "legacy_events.h"
#include "common/log.h"
#include <d3d11.h>
#include <atomic>
#include "MinHook.h"

namespace uxr::unity::legacy {
using namespace uxr::il2cpp;
namespace {

constexpr int kMarkers = 16;
typedef void(__stdcall* Callback)(int);
struct Pending { std::atomic<Callback> cb{nullptr}; std::atomic<int> id{0}; };

Handle g_rt[kMarkers];
std::atomic<ID3D11Resource*> g_tex[kMarkers];
Pending g_pending[kMarkers];
int g_next = 0;
bool g_ready = false, g_failed = false;
std::atomic<uint32_t> g_issued{0}, g_ran{0}, g_lost{0};

typedef void(STDMETHODCALLTYPE* ClearRTV_t)(ID3D11DeviceContext*, ID3D11RenderTargetView*, const FLOAT[4]);
ClearRTV_t o_ClearRTV = nullptr;

void STDMETHODCALLTYPE hk_ClearRTV(ID3D11DeviceContext* ctx, ID3D11RenderTargetView* rtv, const FLOAT c[4]) {
    if (rtv) {
        ID3D11Resource* r = nullptr;
        rtv->GetResource(&r);
        if (r) {
            r->Release();
            for (int k = 0; k < kMarkers; k++) {
                if (g_tex[k].load(std::memory_order_relaxed) != r) continue;
                Callback cb = g_pending[k].cb.exchange(nullptr);
                if (cb) { g_ran++; cb(g_pending[k].id.load()); }
                return;   // the marker itself needs no clear
            }
        }
    }
    o_ClearRTV(ctx, rtv, c);
}

bool InstallHook(ID3D11Resource* anyTex) {
    ID3D11Device* dev = nullptr;
    anyTex->GetDevice(&dev);
    if (!dev) return false;
    ID3D11DeviceContext* ctx = nullptr;
    dev->GetImmediateContext(&ctx);
    dev->Release();
    if (!ctx) return false;
    void** vt = *(void***)ctx;
    void* target = vt[50];   // ID3D11DeviceContext::ClearRenderTargetView
    ctx->Release();
    if (MH_CreateHook(target, (void*)&hk_ClearRTV, (void**)&o_ClearRTV) != MH_OK || MH_EnableHook(target) != MH_OK) {
        LOGE("legacy events: hook on ClearRenderTargetView failed");
        return false;
    }
    LOGI("legacy events: ClearRenderTargetView hooked at %p", target);
    return true;
}

bool EnsureMarkers() {
    if (g_failed) return false;
    for (int k = 0; k < kMarkers; k++) {
        Object* rt = g_rt[k].get();
        if (!rt) {
            char name[32];
            snprintf(name, sizeof(name), "UnityVR_Marker%d", k);
            rt = NewRenderTexture(4, 4, 0, 0, name);
            if (!rt) { g_failed = true; LOGE("legacy events: marker texture failed"); return false; }
            g_rt[k].set(rt);
        }
        // Unity re-creates render textures on device / resolution changes: always use the current native texture.
        g_tex[k] = (ID3D11Resource*)I.Texture_GetNativeTexturePtr(rt);
    }
    if (!g_ready) {
        if (!g_tex[0] || !InstallHook(g_tex[0])) { g_failed = true; return false; }
        g_ready = true;
    }
    return true;
}

void IssuePluginEvent(void* callback, int id) {
    if (!EnsureMarkers()) return;
    int k = g_next;
    g_next = (g_next + 1) % kMarkers;
    if (g_pending[k].cb.load()) g_lost++;   // render thread more than kMarkers events behind: the old call is dropped
    g_pending[k].id = id;
    g_pending[k].cb = (Callback)callback;
    Object* prev = I.RenderTexture_GetActive();
    I.RenderTexture_SetActive(g_rt[k].get());
    Color c{0, 0, 0, 0};
    I.GL_Clear(false, true, &c, 1.0f);
    I.RenderTexture_SetActive(prev);
    uint32_t n = ++g_issued;
    if (n == 300 && g_ran.load() == 0) LOGE("legacy events: 300 events issued, none reached the render thread (Unity does not clear with ClearRenderTargetView?)");
}

} // namespace

void Install() {
    I.GL_IssuePluginEvent = &IssuePluginEvent;
    LOGI("legacy events: Unity < 5.2, GL.IssuePluginEvent(IntPtr,int) emulated with marker clears");
}

void Stats(uint32_t* issued, uint32_t* ran, uint32_t* lost) {
    *issued = g_issued.exchange(0); *ran = g_ran.exchange(0); *lost = g_lost.exchange(0);
}

} // namespace uxr::unity::legacy
