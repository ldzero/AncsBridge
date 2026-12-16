// Shared visual theme: colors, DPI scaling, GDI+ drawing helpers, font cache.
#pragma once
#include <windows.h>
#include <objbase.h>
#include <propidl.h>
#include <gdiplus.h>
#include <map>
#include <string>
#include <utility>

struct UiColors {
    bool dark = false;
    COLORREF windowBg, sidebarBg, sidebarHover, sidebarActive, sidebarActiveText;
    COLORREF cardBg, cardBorder, divider;
    COLORREF text, textSecondary, textMuted;
    COLORREF accent, accentHover, onAccent, accentSoft;
    COLORREF inputBg, inputBorder, toggleOff;
    COLORREF danger;
    COLORREF popupBg, popupBorder, popupTitle, popupBody;
};

inline UiColors make_colors(bool dark) {
    UiColors c{};
    c.dark = dark;
    if (!dark) {
        c.windowBg = RGB(244, 246, 250);
        c.sidebarBg = RGB(236, 239, 245);
        c.sidebarHover = RGB(226, 231, 240);
        c.sidebarActive = RGB(255, 255, 255);
        c.sidebarActiveText = RGB(17, 24, 39);
        c.cardBg = RGB(255, 255, 255);
        c.cardBorder = RGB(228, 231, 238);
        c.divider = RGB(237, 239, 243);
        c.text = RGB(17, 24, 39);
        c.textSecondary = RGB(91, 100, 114);
        c.textMuted = RGB(152, 161, 176);
        c.accent = RGB(43, 108, 246);
        c.accentHover = RGB(31, 94, 232);
        c.onAccent = RGB(255, 255, 255);
        c.accentSoft = RGB(224, 234, 255);
        c.inputBg = RGB(246, 247, 250);
        c.inputBorder = RGB(217, 222, 232);
        c.toggleOff = RGB(203, 210, 222);
        c.danger = RGB(229, 72, 77);
        c.popupBg = RGB(255, 255, 255);
        c.popupBorder = RGB(226, 230, 238);
        c.popupTitle = RGB(17, 24, 39);
        c.popupBody = RGB(75, 85, 99);
    } else {
        c.windowBg = RGB(21, 23, 26);
        c.sidebarBg = RGB(27, 29, 33);
        c.sidebarHover = RGB(38, 42, 49);
        c.sidebarActive = RGB(42, 47, 56);
        c.sidebarActiveText = RGB(242, 244, 248);
        c.cardBg = RGB(31, 34, 38);
        c.cardBorder = RGB(45, 50, 58);
        c.divider = RGB(42, 46, 53);
        c.text = RGB(242, 244, 248);
        c.textSecondary = RGB(166, 174, 187);
        c.textMuted = RGB(110, 119, 134);
        c.accent = RGB(76, 141, 255);
        c.accentHover = RGB(63, 127, 240);
        c.onAccent = RGB(255, 255, 255);
        c.accentSoft = RGB(38, 54, 86);
        c.inputBg = RGB(23, 25, 29);
        c.inputBorder = RGB(58, 64, 74);
        c.toggleOff = RGB(61, 67, 77);
        c.danger = RGB(240, 96, 100);
        c.popupBg = RGB(35, 38, 43);
        c.popupBorder = RGB(52, 58, 67);
        c.popupTitle = RGB(245, 247, 250);
        c.popupBody = RGB(185, 192, 204);
    }
    return c;
}

// ---- global UI state (single UI thread) ----
inline UiColors g_ui = make_colors(false);
inline int g_dpi = 96;
inline int g_darkPref = -1; // -1 = follow system, 0 = light, 1 = dark

inline int S(int px) { return MulDiv(px, g_dpi, 96); }

inline void refresh_theme(int darkPref) {
    g_darkPref = darkPref;
    bool dark = darkPref == 1;
    if (darkPref < 0) {
        HKEY key = nullptr;
        DWORD light = 1, sz = sizeof(light), type = 0;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0,
                          KEY_QUERY_VALUE, &key) == ERROR_SUCCESS) {
            RegQueryValueExW(key, L"AppsUseLightTheme", nullptr, &type, (LPBYTE)&light, &sz);
            RegCloseKey(key);
            dark = (light == 0);
        }
    }
    g_ui = make_colors(dark);
}

inline Gdiplus::Color gc(COLORREF c, BYTE a = 255) {
    return Gdiplus::Color(a, GetRValue(c), GetGValue(c), GetBValue(c));
}

// ---- GDI+ font cache ----
struct FontEntry {
    Gdiplus::FontFamily* family = nullptr;
    Gdiplus::Font* font = nullptr;
};

inline std::map<int, FontEntry>& font_cache() {
    static std::map<int, FontEntry> c;
    return c;
}

inline Gdiplus::Font* ui_font_px(int px, bool bold) {
    int key = px * 2 + (bold ? 1 : 0);
    auto& cache = font_cache();
    auto it = cache.find(key);
    if (it != cache.end()) return it->second.font;
    FontEntry e;
    e.family = new Gdiplus::FontFamily(L"Microsoft YaHei UI");
    if (e.family->GetLastStatus() != Gdiplus::Ok) {
        delete e.family;
        e.family = new Gdiplus::FontFamily(L"Segoe UI");
    }
    Gdiplus::FontStyle style = bold ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular;
    e.font = new Gdiplus::Font(e.family, (Gdiplus::REAL)px, style, Gdiplus::UnitPixel);
    cache[key] = e;
    return e.font;
}

inline void ui_fonts_clear() {
    for (auto& kv : font_cache()) {
        delete kv.second.font;
        delete kv.second.family;
    }
    font_cache().clear();
}

// ---- shapes ----
inline Gdiplus::RectF rectf(int x, int y, int w, int h) {
    return Gdiplus::RectF((Gdiplus::REAL)x, (Gdiplus::REAL)y, (Gdiplus::REAL)w, (Gdiplus::REAL)h);
}

inline Gdiplus::GraphicsPath* make_round_rect(const Gdiplus::RectF& r, float radius) {
    auto* path = new Gdiplus::GraphicsPath();
    float d = radius * 2.0f;
    if (d > r.Width) d = r.Width;
    if (d > r.Height) d = r.Height;
    if (d <= 0.5f) {
        path->AddRectangle(r);
        return path;
    }
    path->AddArc(r.X, r.Y, d, d, 180, 90);
    path->AddArc(r.X + r.Width - d, r.Y, d, d, 270, 90);
    path->AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0, 90);
    path->AddArc(r.X, r.Y + r.Height - d, d, d, 90, 90);
    path->CloseFigure();
    return path;
}

inline void fill_round(Gdiplus::Graphics& g, const Gdiplus::RectF& r, float radius, const Gdiplus::Color& c) {
    Gdiplus::GraphicsPath* p = make_round_rect(r, radius);
    Gdiplus::SolidBrush b(c);
    g.FillPath(&b, p);
    delete p;
}

inline void stroke_round(Gdiplus::Graphics& g, const Gdiplus::RectF& r, float radius, const Gdiplus::Color& c,
                         float width = 1.0f) {
    Gdiplus::GraphicsPath* p = make_round_rect(r, radius);
    Gdiplus::Pen pen(c, width);
    g.DrawPath(&pen, p);
    delete p;
}

// horizontal align: 0 left, 1 center, 2 right ; vertical: 0 top, 1 middle, 2 bottom
enum TextOpt : unsigned {
    TEXT_NONE = 0,
    TEXT_WRAP = 1,        // wrap inside rect
    TEXT_ELLIPSIS = 2,    // trim with ellipsis at end
    TEXT_SINGLE = 4,      // single line (no wrap)
};

inline Gdiplus::StringAlignment align_h(int a) {
    return a == 1 ? Gdiplus::StringAlignmentCenter : (a == 2 ? Gdiplus::StringAlignmentFar : Gdiplus::StringAlignmentNear);
}
inline Gdiplus::StringAlignment align_v(int a) {
    return a == 1 ? Gdiplus::StringAlignmentCenter : (a == 2 ? Gdiplus::StringAlignmentFar : Gdiplus::StringAlignmentNear);
}

inline Gdiplus::RectF draw_text(Gdiplus::Graphics& g, const std::wstring& text, const Gdiplus::RectF& r, int px, bool bold,
                                COLORREF color, int hAlign = 0, int vAlign = 0, unsigned opt = TEXT_SINGLE | TEXT_ELLIPSIS,
                                BYTE alpha = 255) {
    Gdiplus::Font* font = ui_font_px(px, bold);
    Gdiplus::StringFormat fmt;
    fmt.SetAlignment(align_h(hAlign));
    fmt.SetLineAlignment(align_v(vAlign));
    fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoClip);
    fmt.SetTrimming(Gdiplus::StringTrimmingNone);
    if (opt & TEXT_SINGLE) {
        fmt.SetFormatFlags((Gdiplus::StringFormatFlags)(fmt.GetFormatFlags() | Gdiplus::StringFormatFlagsNoWrap));
        if (opt & TEXT_ELLIPSIS) fmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    } else if (opt & TEXT_WRAP) {
        if (opt & TEXT_ELLIPSIS) {
            fmt.SetFormatFlags((Gdiplus::StringFormatFlags)(fmt.GetFormatFlags() | Gdiplus::StringFormatFlagsLineLimit));
            fmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        }
    }
    Gdiplus::SolidBrush brush(gc(color, alpha));
    g.DrawString(text.c_str(), (INT)text.size(), font, r, &fmt, &brush);
    return r;
}

// measure text height when wrapped to width
inline float measure_text_h(Gdiplus::Graphics& g, const std::wstring& text, float width, int px, bool bold) {
    Gdiplus::Font* font = ui_font_px(px, bold);
    Gdiplus::StringFormat fmt;
    fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoClip);
    Gdiplus::RectF layout(0, 0, width, 10000);
    Gdiplus::RectF bound;
    g.MeasureString(text.c_str(), (INT)text.size(), font, layout, &fmt, &bound);
    return bound.Height;
}

inline float measure_text_w(Gdiplus::Graphics& g, const std::wstring& text, int px, bool bold) {
    Gdiplus::Font* font = ui_font_px(px, bold);
    Gdiplus::RectF layout(0, 0, 10000, 10000);
    Gdiplus::RectF bound;
    Gdiplus::StringFormat fmt;
    fmt.SetFormatFlags((Gdiplus::StringFormatFlags)(Gdiplus::StringFormatFlagsNoWrap | Gdiplus::StringFormatFlagsNoClip));
    g.MeasureString(text.c_str(), (INT)text.size(), font, layout, &fmt, &bound);
    return bound.Width;
}

// Enable Win11 rounded corners / dark mode on a window (best effort; silently ignored on older builds).
inline void apply_window_chrome(HWND hwnd, bool dark, bool rounded) {
    typedef HRESULT(WINAPI * PFN_DwmSetWindowAttribute)(HWND, DWORD, LPCVOID, DWORD);
    static PFN_DwmSetWindowAttribute fn = nullptr;
    static bool tried = false;
    if (!tried) {
        tried = true;
        HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
        if (dwm) fn = (PFN_DwmSetWindowAttribute)(void*)GetProcAddress(dwm, "DwmSetWindowAttribute");
    }
    if (!fn) return;
    BOOL val = dark ? TRUE : FALSE;
    fn(hwnd, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &val, sizeof(val));
    if (rounded) {
        int pref = 2; // DWMWCP_ROUND
        fn(hwnd, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &pref, sizeof(pref));
    }
}
