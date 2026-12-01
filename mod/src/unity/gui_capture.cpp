// Immediate-mode GUI (OnGUI) capture for the headset.
// OnGUI draws go straight to the window's back buffer after all cameras, so they never reach the eye or HUD textures.
// Xuan-Yuan Sword plays its logos and movies that way (AVProWindowsMediaGUIDisplay.OnGUI, Logo.OnGUI,
// M_ScreenWipes.OnGUI -> GUI.DrawTexture). A hook on GUI.DrawTexture(Rect, Texture, ScaleMode, bool, float) records
// every repaint draw (texture, rect, GUI.color); stereo replays last frame's list into the HUD texture just before it is
// handed to the headset (same frame order as the screen: cameras, then GUI). Covered screen fraction -> menu panel.
#include "gui_capture.h"
#include "unity.h"
#include "common/log.h"
#include "MinHook.h"
#include <vector>
#include <algorithm>

namespace uxr::unity::gui {
using namespace uxr::il2cpp;
namespace {

struct Draw { Handle tex; Rect screen; Rect src; Color color; };
std::vector<Draw> g_cur, g_last;
float g_lastCover = 0.f;
int g_lastW = 0, g_lastH = 0;

Class *g_Event = nullptr, *g_GUI = nullptr, *g_GL = nullptr, *g_Graphics = nullptr;
const MethodInfo *m_Event_current = nullptr, *m_Event_type = nullptr, *m_GUI_color = nullptr, *m_Tex_w = nullptr,
                 *m_Tex_h = nullptr, *m_GL_Push = nullptr, *m_GL_Pop = nullptr, *m_GL_Pixel = nullptr,
                 *m_Gfx_Draw = nullptr, *m_DrawTexture = nullptr;
bool g_installed = false;

typedef void(__cdecl* DrawTexture_t)(Rect position, Object* image, int scaleMode, int alphaBlend, float imageAspect, const MethodInfo* mi);
DrawTexture_t o_DrawTexture = nullptr;

int TexDim(const MethodInfo* m, Object* tex) { int v = 0; InvokeValue(m, tex, v); return v; }

// UnityEngine.GUI.CalculateScaledTextureRects
void ScaledRects(const Rect& pos, int mode, float aspect, Rect& screen, Rect& src) {
    screen = pos;
    src = {0, 0, 1, 1};
    if (pos.w <= 0 || pos.h <= 0 || aspect <= 0) return;
    const float pa = pos.w / pos.h;
    if (mode == 1) {   // ScaleAndCrop
        if (aspect > pa) { float s = pa / aspect; src = {(1 - s) * 0.5f, 0, s, 1}; }
        else { float s = aspect / pa; src = {0, (1 - s) * 0.5f, 1, s}; }
    } else if (mode == 2) {   // ScaleToFit
        if (aspect > pa) { float h = pos.w / aspect; screen = {pos.x, pos.y + (pos.h - h) * 0.5f, pos.w, h}; }
        else { float w = pos.h * aspect; screen = {pos.x + (pos.w - w) * 0.5f, pos.y, w, pos.h}; }
    }
}

void __cdecl hk_DrawTexture(Rect position, Object* image, int scaleMode, int alphaBlend, float imageAspect, const MethodInfo* mi) {
    o_DrawTexture(position, image, scaleMode, alphaBlend, imageAspect, mi);
    if (!image) return;
    Object* ev = Invoke(m_Event_current, nullptr);
    int type = -1;
    if (!ev || !InvokeValue(m_Event_type, ev, type) || type != 7) return;   // EventType.Repaint
    Draw d;
    d.tex.set(image);
    float aspect = imageAspect;
    if (aspect == 0) {
        int w = TexDim(m_Tex_w, image), h = TexDim(m_Tex_h, image);
        aspect = h > 0 ? (float)w / h : 1.f;
    }
    ScaledRects(position, scaleMode, aspect, d.screen, d.src);
    d.color = {1, 1, 1, 1};
    InvokeValue(m_GUI_color, nullptr, d.color);
    if (g_cur.size() < 64) g_cur.push_back(std::move(d));
}

const MethodInfo* Need(Class* c, const char* n, int args) {
    const MethodInfo* m = c ? FindMethod(c, n, args) : nullptr;
    if (!m) LOGW("gui capture: %s(%d) not found", n, args);
    return m;
}
}  // namespace

bool Install() {
    if (g_installed) return true;
    // GUI / Event: UnityEngine.dll (5.x) or UnityEngine.IMGUIModule (2017.2+): search all images
    g_Event = FindClass("UnityEngine", "Event");
    g_GUI = FindClass("UnityEngine", "GUI");
    g_GL = FindClass("UnityEngine", "GL");
    g_Graphics = FindClass("UnityEngine", "Graphics");
    m_Event_current = Need(g_Event, "get_current", 0);
    m_Event_type = Need(g_Event, "get_type", 0);
    m_GUI_color = Need(g_GUI, "get_color", 0);
    m_Tex_w = Need(M.Texture, "get_width", 0);
    m_Tex_h = Need(M.Texture, "get_height", 0);
    m_GL_Push = Need(g_GL, "PushMatrix", 0);
    m_GL_Pop = Need(g_GL, "PopMatrix", 0);
    m_GL_Pixel = Need(g_GL, "LoadPixelMatrix", 4);
    // (Rect, Texture, Rect src, int l, r, t, b, Color, Material): the only 9-argument overload in Unity 5.0. NOT 8 args:
    // there are two 8-argument overloads and the (..., Material) one comes first (test 009 crash: Color read as Material).
    m_Gfx_Draw = Need(g_Graphics, "DrawTexture", 9);
    m_DrawTexture = Need(g_GUI, "DrawTexture", 5);
    if (!m_Event_current || !m_Event_type || !m_GUI_color || !m_Tex_w || !m_GL_Push || !m_GL_Pixel || !m_Gfx_Draw || !m_DrawTexture)
        return false;
    void* target = CompiledCode(m_DrawTexture);
    if (!target || MH_CreateHook(target, (void*)&hk_DrawTexture, (void**)&o_DrawTexture) != MH_OK || MH_EnableHook(target) != MH_OK) {
        LOGE("gui capture: hook on GUI.DrawTexture failed");
        return false;
    }
    g_installed = true;
    LOGI("gui capture: hooked GUI.DrawTexture at %p (OnGUI logos / movies -> headset)", target);
    return true;
}

void BeginFrame(int screenW, int screenH) {
    g_last.swap(g_cur);
    g_cur.clear();
    g_lastW = screenW; g_lastH = screenH;
    // fraction of the screen covered by the biggest opaque-ish draw (a movie / logo screen)
    float best = 0;
    for (auto& d : g_last) {
        if (d.color.a < 0.05f || !d.tex.get()) continue;
        float x0 = (std::max)(0.f, d.screen.x), y0 = (std::max)(0.f, d.screen.y);
        float x1 = (std::min)((float)screenW, d.screen.x + d.screen.w), y1 = (std::min)((float)screenH, d.screen.y + d.screen.h);
        if (x1 > x0 && y1 > y0 && screenW > 0 && screenH > 0) best = (std::max)(best, (x1 - x0) * (y1 - y0) / ((float)screenW * screenH));
    }
    static bool wasFull = false;
    bool full = best > 0.5f;
    if (full != wasFull) LOGI("gui capture: full-screen GUI draw %s (%zu draws, cover %.2f)", full ? "started" : "ended", g_last.size(), best);
    wasFull = full;
    g_lastCover = best;
}

float LastCover() { return g_lastCover; }
size_t LastCount() { return g_last.size(); }

void Replay(Object* rt) {
    if (!g_installed || g_last.empty() || !rt || g_lastW <= 0) return;
    Object* prev = I.RenderTexture_GetActive();
    I.RenderTexture_SetActive(rt);
    Invoke(m_GL_Push, nullptr);
    // LoadPixelMatrix(left, right, bottom, top). GUI rects are y-down; Unity's cameras leave render textures upside down
    // in memory (the host flips the HUD back), but immediate GL drawing into the RT does not: so bottom = 0, top = H
    // (test 010: bottom = H, top = 0 came out upside down in the headset).
    float l = 0, r = (float)g_lastW, b = 0, t = (float)g_lastH;
    void* pa[] = {&l, &r, &b, &t};
    Invoke(m_GL_Pixel, nullptr, pa);
    for (auto& d : g_last) {
        Object* tex = d.tex.get();
        if (!tex || !*(void**)((char*)tex + il2cpp::cachedPtrOffset)) continue;   // destroyed
        // Graphics.DrawTexture's neutral colour is 0.5 (GUI's internal shader doubles it)
        Color c{d.color.r * 0.5f, d.color.g * 0.5f, d.color.b * 0.5f, d.color.a * 0.5f};
        int z = 0;
        void* a[] = {&d.screen, tex, &d.src, &z, &z, &z, &z, &c, nullptr};   // material null = GUI default
        Invoke(m_Gfx_Draw, nullptr, a);
    }
    Invoke(m_GL_Pop, nullptr);
    I.RenderTexture_SetActive(prev);
}

}  // namespace uxr::unity::gui
