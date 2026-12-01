// VR settings menu in the style of Xuan-Yuan Sword: Gates of Firmament's own menus.
// Title screen: starry night-blue backdrop, a dark ink-brush band behind the entries, off-white LiShu lettering, the
// selected entry glowing cyan with a glowing swirl emblem in front of it, secondary text in pale gold. In-game panels
// (minimap, skill bar) use dark jade-green frames.
// Font: the game's own "DFPLiShuW5" (DynaFont LiShu), read at runtime from Assetbundles\GUI_EN\Font.unity3d (an
// uncompressed UnityRaw bundle: the Font asset's m_FontData is the raw TTF, preceded by its int32 length).
#include "xs_theme.h"

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "common/log.h"
#include "imgui.h"
#include "vrkit_options.h"

namespace xs_theme {
namespace {

std::wstring g_gameDir;
std::vector<unsigned char> g_ttf;   // must outlive the font atlas (FontDataOwnedByAtlas = false)
struct Fonts { ImFont *title = nullptr, *heading = nullptr, *body = nullptr, *small = nullptr; } g_f;

// colours (title screen 1600x1024 capture + HUD frames)
const ImU32 kPanelTop = IM_COL32(16, 20, 44, 246), kPanelBottom = IM_COL32(5, 6, 15, 248);
const ImU32 kJade = IM_COL32(72, 150, 128, 255), kJadeDim = IM_COL32(40, 86, 76, 255), kTeal = IM_COL32(96, 214, 226, 255);
const ImU32 kGlow = IM_COL32(80, 220, 255, 255);
const ImU32 kText = IM_COL32(238, 238, 242, 255), kTextDim = IM_COL32(150, 158, 182, 255), kRowText = IM_COL32(206, 210, 222, 255);
const ImU32 kGold = IM_COL32(214, 194, 136, 255), kGoldBright = IM_COL32(240, 224, 170, 255);
const ImU32 kInk = IM_COL32(2, 4, 8, 215), kInkEdge = IM_COL32(2, 4, 8, 0);
const ImU32 kWarn = IM_COL32(226, 96, 84, 255), kBoxBg = IM_COL32(6, 10, 18, 225);

ImFont* F(ImFont* f) { return f ? f : ImGui::GetFont(); }
float Sz(ImFont* f) { return F(f)->FontSize; }
ImVec2 TextSize(ImFont* f, const char* s) { return F(f)->CalcTextSizeA(Sz(f), 1e9f, 0.f, s); }
void Text(ImDrawList* dl, ImFont* f, ImVec2 p, ImU32 c, const char* s) { dl->AddText(F(f), Sz(f), ImVec2(floorf(p.x), floorf(p.y)), c, s); }
// the title screen's selected entry: soft cyan halo around off-white letters
void GlowText(ImDrawList* dl, ImFont* f, ImVec2 p, ImU32 c, ImU32 glow, const char* s, float r = 3.f) {
    const ImU32 g = (glow & 0x00FFFFFF) | (46u << 24);
    for (int i = 0; i < 8; ++i) {
        float a = i * 0.785398f;
        Text(dl, f, ImVec2(p.x + cosf(a) * r, p.y + sinf(a) * r), g, s);
    }
    Text(dl, f, p, c, s);
}
void TextCentered(ImDrawList* dl, ImFont* f, float cx, float y, ImU32 c, const char* s) { Text(dl, f, ImVec2(cx - TextSize(f, s).x * 0.5f, y), c, s); }

// horizontal rule fading out at both ends
void Rule(ImDrawList* dl, float x0, float x1, float y, ImU32 c, float thick = 1.5f) {
    const ImU32 clear = c & 0x00FFFFFF;
    const float xm = (x0 + x1) * 0.5f;
    dl->AddRectFilledMultiColor(ImVec2(x0, y), ImVec2(xm, y + thick), clear, c, c, clear);
    dl->AddRectFilledMultiColor(ImVec2(xm, y), ImVec2(x1, y + thick), c, clear, clear, c);
}
// the swirl emblem in front of the title-screen entries: a ring with a spiral inside
void Swirl(ImDrawList* dl, ImVec2 c, float r, ImU32 col, bool glow) {
    if (glow) for (int i = 3; i >= 1; --i) dl->AddCircleFilled(c, r + i * 4.f, (col & 0x00FFFFFF) | ((uint32_t)(22 * (4 - i)) << 24), 32);
    dl->AddCircle(c, r, col, 32, 2.f);
    ImVec2 pts[40];
    for (int i = 0; i < 40; ++i) {
        float t = i / 39.f, a = t * 9.4f, rr = r * 0.78f * (1.f - t * 0.85f);
        pts[i] = ImVec2(c.x + cosf(a) * rr, c.y + sinf(a) * rr);
    }
    dl->AddPolyline(pts, 40, col, 0, 2.f);
}
// the dark ink-brush band behind the title-screen entries: soft-edged, ragged ends
void InkBand(ImDrawList* dl, float x0, float x1, float y0, float y1, ImU32 c = kInk) {
    const float fade = (x1 - x0) * 0.14f, ce = c & 0x00FFFFFF;
    dl->AddRectFilledMultiColor(ImVec2(x0, y0), ImVec2(x0 + fade, y1), ce, c, c, ce);
    dl->AddRectFilled(ImVec2(x0 + fade, y0), ImVec2(x1 - fade, y1), c);
    dl->AddRectFilledMultiColor(ImVec2(x1 - fade, y0), ImVec2(x1, y1), c, ce, ce, c);
    // dry-brush streaks along the edges
    for (int i = 0; i < 9; ++i) {
        float sx = x0 + fade * 0.4f + (x1 - x0 - fade * 0.8f) * (i * 0.113f + 0.02f * (i % 3));
        float len = (x1 - x0) * (0.06f + 0.03f * (i % 4));
        dl->AddRectFilled(ImVec2(sx, y0 - 2.f - (i % 2)), ImVec2(sx + len, y0), (c & 0x00FFFFFF) | (120u << 24));
        dl->AddRectFilled(ImVec2(sx + len * 0.3f, y1), ImVec2(sx + len * 1.2f, y1 + 2.f + (i % 3)), (c & 0x00FFFFFF) | (110u << 24));
    }
}
void Selected(ImDrawList* dl, float x0, float x1, float y0, float y1) {
    InkBand(dl, x0, x1, y0, y1, IM_COL32(8, 30, 40, 230));
    Rule(dl, x0 + 40.f, x1 - 40.f, y0, IM_COL32(96, 214, 226, 120), 1.f);
    Rule(dl, x0 + 40.f, x1 - 40.f, y1 - 1.f, IM_COL32(96, 214, 226, 120), 1.f);
}
void Arrow(ImDrawList* dl, ImVec2 c, float r, bool right, ImU32 col) {
    const float d = right ? 1.f : -1.f;
    dl->AddTriangleFilled(ImVec2(c.x + d * r, c.y), ImVec2(c.x - d * r * 0.6f, c.y - r), ImVec2(c.x - d * r * 0.6f, c.y + r), col);
}
// corner ornament: jade bracket + small swirl
void Corner(ImDrawList* dl, ImVec2 p, float sx, float sy) {
    dl->AddLine(p, ImVec2(p.x + sx * 46.f, p.y), kJade, 3.f);
    dl->AddLine(p, ImVec2(p.x, p.y + sy * 46.f), kJade, 3.f);
    Swirl(dl, ImVec2(p.x + sx * 16.f, p.y + sy * 16.f), 8.f, kJade, false);
}
// "A  Change" prompt; returns the width used
float Prompt(ImDrawList* dl, float x, float y, const char* key, const char* what) {
    ImFont* sm = g_f.small;
    const ImVec2 ks = TextSize(sm, key), ws = TextSize(sm, what);
    const float h = Sz(sm) * 1.2f, padX = 11.f;
    dl->AddRectFilled(ImVec2(x, y), ImVec2(x + ks.x + 2 * padX, y + h), IM_COL32(8, 16, 26, 240), h * 0.5f);
    dl->AddRect(ImVec2(x, y), ImVec2(x + ks.x + 2 * padX, y + h), kJade, h * 0.5f, 0, 1.5f);
    Text(dl, sm, ImVec2(x + padX, y + (h - Sz(sm)) * 0.5f), kText, key);
    const float wx = x + ks.x + 2 * padX + 10.f;
    Text(dl, sm, ImVec2(wx, y + (h - Sz(sm)) * 0.5f), kTextDim, what);
    return ks.x + 2 * padX + 10.f + ws.x;
}

// The TTF inside a UnityRaw bundle: int32 length L, then an sfnt header (0x00010000 or 'OTTO') with cmap + glyf/CFF.
bool FindTtf(const std::vector<unsigned char>& d, size_t* off, size_t* len) {
    size_t best = 0, bestLen = 0;
    for (size_t p = 4; p + 12 < d.size(); ++p) {
        if (!((d[p] == 0 && d[p + 1] == 1 && d[p + 2] == 0 && d[p + 3] == 0) || memcmp(&d[p], "OTTO", 4) == 0)) continue;
        uint32_t L; memcpy(&L, &d[p - 4], 4);
        if (L < 65536 || p + L > d.size() || L <= bestLen) continue;
        unsigned n = (d[p + 4] << 8) | d[p + 5];
        if (n < 6 || n > 40 || p + 12 + 16 * n > d.size()) continue;
        bool cmap = false, glyphs = false;
        for (unsigned i = 0; i < n; ++i) {
            const unsigned char* t = &d[p + 12 + 16 * i];
            if (!memcmp(t, "cmap", 4)) cmap = true;
            if (!memcmp(t, "glyf", 4) || !memcmp(t, "CFF ", 4)) glyphs = true;
        }
        if (cmap && glyphs) { best = p; bestLen = L; }
    }
    *off = best; *len = bestLen;
    return bestLen > 0;
}

bool ReadFile(const std::wstring& path, std::vector<unsigned char>& out) {
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    out.resize(n > 0 ? n : 0);
    bool ok = n > 0 && fread(out.data(), 1, n, f) == (size_t)n;
    fclose(f);
    return ok;
}
}  // namespace

void SetGameDir(const std::wstring& dir) { g_gameDir = dir; }

bool LoadFonts(ImGuiIO& io) {
    g_f = {};
    for (const wchar_t* sub : {L"\\Assetbundles\\GUI_EN\\Font.unity3d", L"\\Assetbundles\\GUI_CH\\Font.unity3d", L"\\Assetbundles\\GUI_JP\\Font.unity3d"}) {
        std::vector<unsigned char> b;
        if (!ReadFile(g_gameDir + sub, b)) continue;
        size_t off, len;
        if (!FindTtf(b, &off, &len)) { LOGW("menu theme: no TrueType font in %S", sub); continue; }
        g_ttf.assign(b.begin() + off, b.begin() + off + len);
        ImFontConfig fc;
        fc.FontDataOwnedByAtlas = false;
        fc.OversampleH = 2;
        static const ImWchar ranges[] = {0x0020, 0x00FF, 0x2010, 0x2027, 0x2190, 0x2193, 0x25A0, 0x25CF, 0};
        g_f.body = io.Fonts->AddFontFromMemoryTTF(g_ttf.data(), (int)g_ttf.size(), 36.f, &fc, ranges);
        g_f.title = io.Fonts->AddFontFromMemoryTTF(g_ttf.data(), (int)g_ttf.size(), 66.f, &fc, ranges);
        g_f.heading = io.Fonts->AddFontFromMemoryTTF(g_ttf.data(), (int)g_ttf.size(), 40.f, &fc, ranges);
        g_f.small = io.Fonts->AddFontFromMemoryTTF(g_ttf.data(), (int)g_ttf.size(), 29.f, &fc, ranges);
        if (!g_f.body) { g_f = {}; return false; }
        io.FontDefault = g_f.body;
        LOGI("menu theme: game font loaded from %S (%zu bytes)", sub, len);
        return true;
    }
    LOGW("menu theme: game font not found, using the default font");
    return false;
}

void Draw(const vrkit::menu::FrameState& fs, const std::string& version, const std::string& status) {
    using namespace vrkit;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float W = fs.W, H = fs.H;
    const float body = Sz(g_f.body);
    const float pad = 52.f;

    // night-sky panel with a few stars, jade double frame, corner ornaments
    dl->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(W, H), kPanelTop, kPanelTop, kPanelBottom, kPanelBottom);
    dl->AddRectFilledMultiColor(ImVec2(W * 0.25f, 0), ImVec2(W * 0.75f, H * 0.28f), IM_COL32(70, 60, 150, 0), IM_COL32(70, 60, 150, 0),
                                IM_COL32(70, 60, 150, 0), IM_COL32(70, 60, 150, 0));
    dl->AddCircleFilled(ImVec2(W * 0.5f, 70.f), 200.f, IM_COL32(60, 70, 170, 26), 48);
    dl->AddCircleFilled(ImVec2(W * 0.5f, 70.f), 110.f, IM_COL32(110, 140, 230, 22), 48);
    for (int i = 0; i < 70; ++i) {   // fixed pseudo-random star field
        uint32_t h = (uint32_t)i * 2654435761u;
        float x = (float)(h % 10007) / 10007.f * W, y = (float)((h >> 8) % 9973) / 9973.f * H;
        float r = 0.8f + (h >> 20) % 3 * 0.5f;
        dl->AddCircleFilled(ImVec2(x, y), r, IM_COL32(200, 215, 255, 60 + (h >> 24) % 90), 6);
    }
    dl->AddRect(ImVec2(8, 8), ImVec2(W - 8, H - 8), kJadeDim, 6.f, 0, 3.f);
    dl->AddRect(ImVec2(17, 17), ImVec2(W - 17, H - 17), IM_COL32(72, 150, 128, 150), 4.f, 0, 1.2f);
    Corner(dl, ImVec2(17, 17), 1, 1); Corner(dl, ImVec2(W - 17, 17), -1, 1);
    Corner(dl, ImVec2(17, H - 17), 1, -1); Corner(dl, ImVec2(W - 17, H - 17), -1, -1);

    // title lockup like the logo: "Xuan-Yuan Sword", "Gates of Firmament  -  VR" under it; version / status at the right
    float y = 26.f;
    {
        const char* t = "Xuan-Yuan Sword";
        const ImVec2 ts = TextSize(g_f.title, t);
        GlowText(dl, g_f.title, ImVec2(W * 0.5f - ts.x * 0.5f, y), kText, IM_COL32(120, 140, 255, 255), t, 4.f);
    }
    y += Sz(g_f.title) * 0.98f;
    TextCentered(dl, g_f.heading, W * 0.5f, y, kGold, "Gates of Firmament  -  VR");
    const ImVec2 vs = TextSize(g_f.small, version.c_str());
    Text(dl, g_f.small, ImVec2(W - pad - vs.x, 40.f), IM_COL32(120, 130, 160, 255), version.c_str());
    y += Sz(g_f.heading) * 1.2f;
    Rule(dl, pad, W - pad, y, kJade, 2.f);
    Swirl(dl, ImVec2(W * 0.5f, y + 1.f), 9.f, kJade, false);
    y += 20.f;

    // page tabs on an ink band (like the title menu row); the current page glows with its swirl emblem
    {
        const float gap = 70.f, th = Sz(g_f.heading) * 1.35f, emb = 34.f;
        float total = 0;
        for (auto& p : fs.pages) total += TextSize(g_f.heading, p.c_str()).x + emb;
        total += gap * (fs.pages.size() > 1 ? fs.pages.size() - 1 : 0);
        InkBand(dl, W * 0.5f - total * 0.5f - 110.f, W * 0.5f + total * 0.5f + 110.f, y, y + th);
        float x = W * 0.5f - total * 0.5f;
        for (int p = 0; p < (int)fs.pages.size(); ++p) {
            const bool cur = p == fs.page;
            const ImVec2 ts = TextSize(g_f.heading, fs.pages[p].c_str());
            const float cy = y + th * 0.5f;
            Swirl(dl, ImVec2(x + 12.f, cy), 11.f, cur ? kTeal : kJadeDim, cur);
            const ImVec2 tp(x + emb, y + (th - Sz(g_f.heading)) * 0.5f);
            if (cur) GlowText(dl, g_f.heading, tp, kText, kGlow, fs.pages[p].c_str());
            else Text(dl, g_f.heading, tp, kTextDim, fs.pages[p].c_str());
            x += emb + ts.x + gap;
        }
        y += th + 16.f;
    }

    // option rows
    auto& opts = Options::Get().All();
    const float rowH = body * 1.5f;
    const float helpTop = H - 214.f;
    const float listTop = y, listBottom = helpTop - 18.f;
    const int visible = (std::max)(1, (int)((listBottom - listTop) / rowH));
    const int n = (int)fs.items.size();
    const int first = (std::max)(0, (std::min)(fs.sel - visible / 2, n - visible));
    for (int r = first; r < n && r < first + visible; ++r) {
        const Option& o = opts[fs.items[r]];
        const float ry = listTop + (r - first) * rowH;
        const bool sel = r == fs.sel;
        const float cy = ry + rowH * 0.5f;
        if (sel) Selected(dl, pad - 24.f, W - pad + 24.f, ry + 2.f, ry + rowH - 2.f);
        else if (r + 1 < first + visible && r + 1 < n) Rule(dl, pad + 50.f, W - pad - 50.f, ry + rowH - 1.f, IM_COL32(72, 150, 128, 70), 1.f);
        Swirl(dl, ImVec2(pad + 14.f, cy), 9.f, sel ? kTeal : IM_COL32(52, 100, 92, 255), sel);
        const float ty = ry + (rowH - Sz(g_f.body)) * 0.5f;
        if (sel) GlowText(dl, g_f.body, ImVec2(pad + 40.f, ty), kText, kGlow, o.label.c_str());
        else Text(dl, g_f.body, ImVec2(pad + 40.f, ty), kRowText, o.label.c_str());
        std::string v = o.type == OptType::Action ? "Run" : Options::Get().DisplayText(o);
        const ImVec2 vsz = TextSize(g_f.body, v.c_str());
        float vx = W - pad - 14.f - vsz.x;
        const bool adjustable = o.type != OptType::Action;
        if (sel && adjustable) {
            Arrow(dl, ImVec2(W - pad - 4.f, cy), 9.f, true, kTeal);
            vx -= 26.f;
            Arrow(dl, ImVec2(vx - 26.f, cy), 9.f, false, kTeal);
        }
        Text(dl, g_f.body, ImVec2(vx, ty), sel ? kGoldBright : kGold, v.c_str());
        if (o.needsRestart) {
            const char* rs = "restart";
            const ImVec2 rsz = TextSize(g_f.small, rs);
            Text(dl, g_f.small, ImVec2(vx - rsz.x - (sel && adjustable ? 60.f : 26.f), ry + (rowH - Sz(g_f.small)) * 0.5f), kWarn, rs);
        }
    }
    if (n == 0) Text(dl, g_f.body, ImVec2(pad + 40.f, listTop), kTextDim, "Nothing on this page");
    if (first > 0) dl->AddTriangleFilled(ImVec2(W * 0.5f, listTop - 10.f), ImVec2(W * 0.5f + 8.f, listTop), ImVec2(W * 0.5f - 8.f, listTop), kJade);
    if (first + visible < n) dl->AddTriangleFilled(ImVec2(W * 0.5f - 8.f, listBottom), ImVec2(W * 0.5f + 8.f, listBottom), ImVec2(W * 0.5f, listBottom + 10.f), kJade);

    // help box: the selected option's explanation, framed like the game's jade info panels
    const float bx0 = pad, bx1 = W - pad, by0 = helpTop, by1 = H - 86.f;
    dl->AddRectFilled(ImVec2(bx0, by0), ImVec2(bx1, by1), kBoxBg, 6.f);
    dl->AddRect(ImVec2(bx0, by0), ImVec2(bx1, by1), kJadeDim, 6.f, 0, 1.5f);
    Rule(dl, bx0 + 30.f, bx1 - 30.f, by0, kJade, 2.f);
    if (!status.empty()) {   // live status (fps, eye size, GPU) at the top right of the help box
        const ImVec2 ss = TextSize(g_f.small, status.c_str());
        Text(dl, g_f.small, ImVec2(bx1 - 20.f - ss.x, by0 + 14.f), IM_COL32(120, 150, 170, 255), status.c_str());
    }
    if (n > 0) {
        const Option& o = opts[fs.items[fs.sel]];
        Text(dl, g_f.heading, ImVec2(bx0 + 22.f, by0 + 10.f), kGold, o.label.c_str());
        ImGui::PushFont(F(g_f.small));
        ImGui::SetCursorScreenPos(ImVec2(bx0 + 22.f, by0 + 16.f + Sz(g_f.heading)));
        ImGui::PushTextWrapPos(bx1 - 22.f);
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(IM_COL32(190, 198, 214, 255)));
        ImGui::TextWrapped("%s", o.help.empty() ? " " : o.help.c_str());
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
        ImGui::PopFont();
    }

    // controller prompts
    struct P { const char* k; const char* w; } prompts[] = {{"A", "Change"}, {"Y", "Default"}, {"LB / RB", "Page"}, {"B", "Close"}};
    float total = 0;
    for (auto& p : prompts) total += TextSize(g_f.small, p.k).x + 32.f + TextSize(g_f.small, p.w).x + 44.f;
    float x = W * 0.5f - (total - 44.f) * 0.5f;
    for (auto& p : prompts) x += Prompt(dl, x, H - 68.f, p.k, p.w) + 44.f;
}

}  // namespace xs_theme
