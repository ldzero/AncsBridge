#include "popup.h"
#include "ui_theme.h"
#include "winrt_base.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace {

const wchar_t* kPopupClass = L"AncsPopup";

struct Popup {
    HWND hwnd = nullptr;
    int w = 0, h = 0;
    int x = 0, y = 0;
    BYTE opacity = 0;
    int phase = 0; // 0 fade-in, 1 visible, 2 fade-out
    DWORD visibleSince = 0;
    DWORD durationMs = 6000;
    bool closing = false;
    bool hover = false;
    bool closeHover = false;
    int margin = 10; // shadow margin inside the window
    std::wstring app, title, body;
    std::wstring code;      // verification code (primary "copy code" button)
    std::wstring copyText;  // one-click copy payload (popup body, no title line)
    bool copiedCode = false; // briefly true after the user copied the code
    bool copiedText = false; // briefly true after the user copied the whole text
    bool codeHover = false;
    bool copyHover = false;
    COLORREF accent = RGB(43, 108, 246);
    int titleH = 0, bodyH = 0;
    int innerW = 0;
    int codeRowH = 0;        // height of the action button row (0 when no button)
};

// measurement graphics (1x1 dummy)
Gdiplus::Bitmap* g_measureBmp = nullptr;
Gdiplus::Graphics* g_measureG = nullptr;
Gdiplus::Graphics& measure_g() {
    if (!g_measureG) {
        g_measureBmp = new Gdiplus::Bitmap(1, 1, PixelFormat32bppPARGB);
        g_measureG = new Gdiplus::Graphics(g_measureBmp);
    }
    return *g_measureG;
}
void cleanup_measure() {
    delete g_measureG;
    g_measureG = nullptr;
    delete g_measureBmp;
    g_measureBmp = nullptr;
}

int measure_lines_height(const std::wstring& text, int width, int px, bool bold, int maxLines) {
    if (text.empty() || width <= 0) return 0;
    float full = measure_text_h(measure_g(), text, (float)width, px, bold);
    float lineH = measure_text_h(measure_g(), L"国Ag", (float)width, px, bold);
    if (lineH < 1) lineH = px * 1.4f;
    float maxH = lineH * maxLines + 2;
    return (int)std::ceil(std::min(full, maxH));
}


// Write a UTF-8 string to the Windows clipboard as text. Returns true on success.
bool set_clipboard_text_utf8(const std::string& utf8) {
    std::wstring w = utf8_to_wstr(utf8);
    if (!OpenClipboard(nullptr)) return false;
    EmptyClipboard();
    SIZE_T bytes = (w.size() + 1) * sizeof(wchar_t);
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
    bool ok = false;
    if (h) {
        void* dst = GlobalLock(h);
        if (dst) {
            memcpy(dst, w.c_str(), bytes);
            GlobalUnlock(h);
            if (SetClipboardData(CF_UNICODETEXT, h)) {
                ok = true;
                h = nullptr; // ownership transferred to clipboard
            }
        }
        if (h) GlobalFree(h);
    }
    CloseClipboard();
    return ok;
}

} // namespace

// ---------------------------------------------------------------------------
// manager state
// ---------------------------------------------------------------------------
namespace {

COLORREF app_accent(const std::string& appId) {
    uint32_t h = 2166136261u;
    for (unsigned char c : appId) {
        h ^= c;
        h *= 16777619u;
    }
    float hue = (float)(h % 360);
    float s = 0.60f, v = 0.80f;
    float c = v * s;
    float x = c * (1 - std::fabs(std::fmod(hue / 60.0f, 2.0f) - 1));
    float m = v - c;
    float r = 0, g = 0, b = 0;
    int seg = (int)(hue / 60.0f) % 6;
    switch (seg) {
        case 0: r = c; g = x; b = 0; break;
        case 1: r = x; g = c; b = 0; break;
        case 2: r = 0; g = c; b = x; break;
        case 3: r = 0; g = x; b = c; break;
        case 4: r = x; g = 0; b = c; break;
        default: r = c; g = 0; b = x; break;
    }
    return RGB((int)((r + m) * 255), (int)((g + m) * 255), (int)((b + m) * 255));
}

struct ManagerState {
    HINSTANCE hInst = nullptr;
    std::vector<Popup*> popups; // newest first
    int maxVisible = 4;
    int targetWidth = 380;
    std::string position = "bottom-right";
};

ManagerState* g_mgr = nullptr;

void compute_geometry(Popup* p, int width) {
    int margin = S(10);
    int pad = S(14);
    bool showApp = !p->app.empty();
    int dot = showApp ? S(20) : 0;
    int innerW = width - 2 * margin - 2 * pad - (showApp ? dot + S(8) : 0) - S(18);
    int titleMaxLines = 2;
    int bodyMaxLines = 3;
    int titlePx = S(15);
    int bodyPx = S(13);
    int titleH = measure_lines_height(p->title, innerW, titlePx, true, titleMaxLines);
    int bodyH = measure_lines_height(p->body, innerW, bodyPx, false, bodyMaxLines);
    int appRowH = showApp ? std::max(dot, S(20)) : 0;
    int codeRowH = (p->code.empty() && p->copyText.empty()) ? 0 : S(30);
    int h = margin + pad + appRowH + (titleH > 0 ? (showApp ? S(6) : 0) + titleH : 0) +
            (bodyH > 0 ? S(4) + bodyH : 0) + (codeRowH > 0 ? S(10) + codeRowH : 0) + pad + margin;
    h = std::max(h, S(64));
    p->w = width;
    p->h = h;
    p->margin = margin;
    p->titleH = titleH;
    p->bodyH = bodyH;
    p->codeRowH = codeRowH;
    p->innerW = innerW;
}

// The horizontal action row at the bottom of the card (copy code / copy text).
bool action_row_rect(const Popup* p, RECT& out) {
    if (!p || p->codeRowH <= 0) return false;
    int M = p->margin, pad = S(14);
    int x = M + pad;
    int y = p->h - M - pad - p->codeRowH;
    int w = p->w - 2 * (M + pad);
    out = RECT{x, y, x + w, y + p->codeRowH};
    return true;
}

// Geometry of the "copy code" button. Returns false when there is no verification code.
bool code_button_rect(const Popup* p, RECT& out) {
    RECT row{};
    if (!action_row_rect(p, row) || p->code.empty()) return false;
    if (!p->copyText.empty()) row.right -= S(96) + S(8); // leave room for the "复制全文" button
    out = row;
    return true;
}

// Geometry of the notification-text copy button. Returns false when copyContent is disabled.
bool text_button_rect(const Popup* p, RECT& out) {
    RECT row{};
    if (!action_row_rect(p, row) || p->copyText.empty()) return false;
    if (!p->code.empty()) row.left = row.right - S(96);
    out = row;
    return true;
}

bool rect_contains(const RECT& r, POINT pt) {
    return pt.x >= r.left && pt.x < r.right && pt.y >= r.top && pt.y < r.bottom;
}

void paint_and_update(Popup* p) {
    if (!p->hwnd) return;
    int w = p->w, h = p->h;
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dib || !bits) return;

    {
        Gdiplus::Bitmap bmp(w, h, w * 4, PixelFormat32bppPARGB, (BYTE*)bits);
        Gdiplus::Graphics g(&bmp);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        g.Clear(Gdiplus::Color(0, 0, 0, 0));

        int M = p->margin, pad = S(14);
        Gdiplus::RectF card((Gdiplus::REAL)M, (Gdiplus::REAL)M, (Gdiplus::REAL)(w - 2 * M), (Gdiplus::REAL)(h - 2 * M));
        // soft shadow (two translucent layers)
        fill_round(g, rectf(M, M + S(2), w - 2 * M, h - 2 * M + S(2)), S(12), Gdiplus::Color(26, 0, 0, 0));
        fill_round(g, rectf(M + 1, M + S(1), w - 2 * M - 2, h - 2 * M + S(1)), S(12), Gdiplus::Color(30, 0, 0, 0));
        // card
        fill_round(g, card, S(12), gc(g_ui.popupBg, 255));
        stroke_round(g, rectf(M + 0.5f, M + 0.5f, w - 2 * M - 1.0f, h - 2 * M - 1.0f), S(12), gc(g_ui.popupBorder, 255));

        int x0 = M + pad;
        int y0 = M + pad;
        int dot = S(20);
        bool showApp = !p->app.empty();
        int closeSize = S(22);
        int closeX = w - M - pad - closeSize + S(4);
        if (showApp) {
            // app accent dot
            Gdiplus::SolidBrush dotBrush(gc(p->accent, 255));
            g.FillEllipse(&dotBrush, (Gdiplus::REAL)x0, (Gdiplus::REAL)y0, (Gdiplus::REAL)dot, (Gdiplus::REAL)dot);
            // first letter of app name in the dot
            std::wstring initial = p->app.substr(0, 1);
            draw_text(g, initial, rectf(x0, y0 - 1, dot, dot), S(11), true, RGB(255, 255, 255), 1, 1, TEXT_SINGLE);
            Gdiplus::RectF appRect((Gdiplus::REAL)(x0 + dot + S(8)), (Gdiplus::REAL)(y0 - S(1)),
                                   (Gdiplus::REAL)(closeX - x0 - dot - S(12)), (Gdiplus::REAL)(dot + S(2)));
            draw_text(g, p->app, appRect, S(13), true, g_ui.textSecondary, 0, 1, TEXT_SINGLE | TEXT_ELLIPSIS);
        }

        // close button "×"
        Gdiplus::RectF closeRect((Gdiplus::REAL)closeX, (Gdiplus::REAL)(y0 - S(2)), (Gdiplus::REAL)closeSize, (Gdiplus::REAL)closeSize);
        if (p->closeHover) {
            fill_round(g, closeRect, S(6), gc(g_ui.sidebarHover, 255));
        }
        {
            float cx = closeRect.X + closeRect.Width / 2.0f;
            float cy = closeRect.Y + closeRect.Height / 2.0f;
            float r = S(4.5f);
            Gdiplus::Pen pen(gc(g_ui.textMuted, 255), (Gdiplus::REAL)std::max(1.0f, (float)S(2) * 0.75f));
            pen.SetStartCap(Gdiplus::LineCapRound);
            pen.SetEndCap(Gdiplus::LineCapRound);
            g.DrawLine(&pen, cx - r, cy - r, cx + r, cy + r);
            g.DrawLine(&pen, cx + r, cy - r, cx - r, cy + r);
        }

        int textX = showApp ? (x0 + dot + S(8)) : x0;
        int y = y0 + (showApp ? std::max(dot, S(20)) : 0);
        int textW = w - M - pad - textX;
        if (p->titleH > 0) {
            if (showApp) y += S(6);
            Gdiplus::RectF tr((Gdiplus::REAL)textX, (Gdiplus::REAL)y, (Gdiplus::REAL)textW, (Gdiplus::REAL)p->titleH);
            draw_text(g, p->title, tr, S(15), true, g_ui.popupTitle, 0, 0, TEXT_WRAP | TEXT_ELLIPSIS);
            y += p->titleH;
        }
        if (p->bodyH > 0) {
            y += S(4);
            Gdiplus::RectF br((Gdiplus::REAL)textX, (Gdiplus::REAL)y, (Gdiplus::REAL)textW, (Gdiplus::REAL)p->bodyH);
            draw_text(g, p->body, br, S(13), false, g_ui.popupBody, 0, 0, TEXT_WRAP | TEXT_ELLIPSIS);
        }

        // action row: "复制验证码 123456" (primary) and/or "复制全文 / 点击复制通知内容"
        if (p->codeRowH > 0) {
            auto draw_action_btn = [&](const RECT& rb, const std::wstring& label, bool copied, bool hover,
                                       bool primary) {
                Gdiplus::RectF rf((Gdiplus::REAL)rb.left, (Gdiplus::REAL)rb.top, (Gdiplus::REAL)(rb.right - rb.left),
                                  (Gdiplus::REAL)(rb.bottom - rb.top));
                COLORREF fillCol = g_ui.accent;
                COLORREF textCol = g_ui.onAccent;
                COLORREF borderCol = 0;
                bool bordered = false;
                if (copied) {
                    fillCol = g_ui.dark ? RGB(20, 83, 45) : RGB(220, 252, 231);
                    borderCol = g_ui.dark ? RGB(74, 222, 128) : RGB(22, 163, 74);
                    textCol = g_ui.dark ? RGB(134, 239, 172) : RGB(21, 128, 61);
                    bordered = true;
                } else if (primary) {
                    fillCol = hover ? g_ui.accentHover : g_ui.accent;
                } else {
                    fillCol = hover ? g_ui.sidebarHover : (g_ui.dark ? RGB(48, 54, 62) : RGB(241, 245, 249));
                    borderCol = g_ui.popupBorder;
                    textCol = g_ui.text;
                    bordered = true;
                }
                fill_round(g, rf, S(8), gc(fillCol, 255));
                if (bordered) stroke_round(g, rf, S(8), gc(borderCol, 255));
                draw_text(g, label, rf, S(13), true, textCol, 1, 1, TEXT_SINGLE | TEXT_ELLIPSIS);
            };
            RECT rb{};
            if (code_button_rect(p, rb)) {
                std::wstring label = p->copiedCode ? L"\u2713 已复制" : (L"点击复制 " + p->code);
                draw_action_btn(rb, label, p->copiedCode, p->codeHover, true);
            }
            if (text_button_rect(p, rb)) {
                bool both = !p->code.empty();
                std::wstring label = p->copiedText ? L"\u2713 已复制" : (both ? L"复制全文" : L"点击复制通知内容");
                draw_action_btn(rb, label, p->copiedText, p->copyHover, !both);
            }
        }
    }

    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    HGDIOBJ old = SelectObject(mem, dib);
    POINT src{0, 0};
    POINT dst{p->x, p->y};
    SIZE sz{w, h};
    BLENDFUNCTION bf{};
    bf.BlendOp = AC_SRC_OVER;
    bf.SourceConstantAlpha = p->opacity;
    bf.AlphaFormat = AC_SRC_ALPHA;
    UpdateLayeredWindow(p->hwnd, screen, &dst, &sz, mem, &src, 0, &bf, ULW_ALPHA);
    SelectObject(mem, old);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    DeleteObject(dib);
}

void reposition_all() {
    if (!g_mgr) return;
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int edge = S(14);
    int gap = S(10);
    bool right = g_mgr->position.find("right") != std::string::npos;
    bool top = g_mgr->position.find("top") != std::string::npos;
    int curY = top ? (work.top + edge) : (work.bottom - edge);
    for (Popup* p : g_mgr->popups) {
        // Closing popups still occupy their slot until they are destroyed; otherwise a new card
        // would be placed exactly where the fading card still is (visible overlap / ghosting).
        int x = right ? (work.right - edge - p->w) : (work.left + edge);
        int y = top ? curY : (curY - p->h);
        p->x = x;
        p->y = y;
        if (p->hwnd) {
            SetWindowPos(p->hwnd, HWND_TOPMOST, x, y, p->w, p->h, SWP_NOACTIVATE | SWP_NOOWNERZORDER);
        }
        curY = top ? (curY + p->h + gap) : (curY - p->h - gap);
    }
}

void destroy_popup(Popup* p) {
    if (!p) return;
    if (g_mgr) {
        auto& v = g_mgr->popups;
        v.erase(std::remove(v.begin(), v.end(), p), v.end());
    }
    if (p->hwnd) {
        HWND h = p->hwnd;
        p->hwnd = nullptr; // guard against re-entrancy while the window is being destroyed
        KillTimer(h, 1);
        KillTimer(h, 2);
        DestroyWindow(h);
    }
    delete p;
}

void start_closing(Popup* p, bool animated) {
    if (p->closing) return;
    p->closing = true;
    if (!animated) {
        destroy_popup(p);
        reposition_all();
        return;
    }
    p->phase = 2;
    if (p->hwnd) SetTimer(p->hwnd, 1, 15, nullptr);
}

LRESULT CALLBACK popup_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* p = (Popup*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = (CREATESTRUCTW*)lp;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
            return TRUE;
        }
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_TIMER:
            if (p && wp == 2) {
                KillTimer(hwnd, 2);
                if (!p->closing) start_closing(p, true);
                return 0;
            }
            if (p && wp == 1) {
                if (p->phase == 0) {
                    int add = (int)(255 * 0.34f);
                    if (p->opacity + add >= 255) {
                        p->opacity = 255;
                        p->phase = 1;
                        p->visibleSince = GetTickCount();
                        // keep the timer running: phase 1 needs it to check the dwell timeout
                    } else {
                        p->opacity += (BYTE)add;
                    }
                    paint_and_update(p);
                } else if (p->phase == 1) {
                    // paused while hovering
                    if (!p->hover && GetTickCount() - p->visibleSince >= p->durationMs) {
                        p->phase = 2;
                        p->closing = true;
                    }
                } else {
                    int sub = (int)(255 * 0.22f);
                    if ((int)p->opacity <= sub) {
                        p->opacity = 0;
                        paint_and_update(p); // make the window fully transparent before destroying it
                        KillTimer(hwnd, 1);
                        PostMessageW(hwnd, WM_APP + 77, 0, 0); // destroy outside timer callback
                        return 0;
                    }
                    p->opacity -= (BYTE)sub;
                    paint_and_update(p);
                }
            }
            return 0;
        case WM_APP + 77:
            if (p) {
                destroy_popup(p);
                reposition_all();
            }
            return 0;
        case WM_MOUSEMOVE: {
            if (!p) return 0;
            if (!p->hover) {
                p->hover = true;
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
                TrackMouseEvent(&tme);
            }
            POINT pt{(short)LOWORD(lp), (short)HIWORD(lp)};
            // close button hit area
            int closeSize = S(22);
            int closeX = p->w - p->margin - S(14) - closeSize + S(4);
            int closeY = p->margin + S(14) - S(2);
            bool ch = pt.x >= closeX && pt.x <= closeX + closeSize && pt.y >= closeY && pt.y <= closeY + closeSize;
            RECT rb{};
            bool codeHv = code_button_rect(p, rb) && rect_contains(rb, pt);
            bool textHv = text_button_rect(p, rb) && rect_contains(rb, pt);
            if (ch != p->closeHover || codeHv != p->codeHover || textHv != p->copyHover) {
                p->closeHover = ch;
                p->codeHover = codeHv;
                p->copyHover = textHv;
                // layered window: explicit repaint (no WM_PAINT)
                paint_and_update(p);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            if (p) {
                p->hover = false;
                if (p->closeHover || p->codeHover || p->copyHover) {
                    p->closeHover = false;
                    p->codeHover = false;
                    p->copyHover = false;
                    paint_and_update(p);
                }
                if (p->phase == 1) {
                    p->visibleSince = GetTickCount(); // restart dwell timer
                    if (!p->closing) SetTimer(hwnd, 1, 15, nullptr);
                }
            }
            return 0;
        case WM_LBUTTONDOWN: {
            if (!p) return 0;
            POINT pt{(short)LOWORD(lp), (short)HIWORD(lp)};
            int closeSize = S(22);
            int closeX = p->w - p->margin - S(14) - closeSize + S(4);
            int closeY = p->margin + S(14) - S(2);
            bool onClose = pt.x >= closeX && pt.x <= closeX + closeSize && pt.y >= closeY && pt.y <= closeY + closeSize;
            RECT rb{};
            bool onCode = code_button_rect(p, rb) && rect_contains(rb, pt);
            bool onText = text_button_rect(p, rb) && rect_contains(rb, pt);
            auto copy_and_feedback = [&](const std::wstring& text, bool& copiedFlag) {
                bool ok = set_clipboard_text_utf8(wstr_to_utf8(text));
                if (ok) {
                    copiedFlag = true;
                    p->codeHover = false;
                    p->copyHover = false;
                    paint_and_update(p);
                    // brief "已复制" feedback, then close
                    if (p->hwnd) SetTimer(p->hwnd, 2, 700, nullptr);
                }
            };
            if (onCode && !p->copiedCode && p->phase != 2) {
                copy_and_feedback(p->code, p->copiedCode);
                return 0;
            }
            if (onText && !p->copiedText && p->phase != 2) {
                copy_and_feedback(p->copyText, p->copiedText);
                return 0;
            }
            if (onClose || p->phase != 2) start_closing(p, true);
            return 0;
        }
        case WM_SETCURSOR:
            if (p && (p->closeHover || p->codeHover || p->copyHover)) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void register_popup_class(HINSTANCE hInst) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = popup_proc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kPopupClass;
    RegisterClassExW(&wc);
}

} // namespace

// One-click copy text: what the popup shows as the body (subtitle + message), without the title line
// (which is drawn in the bold header). Falls back to the title/subtitle only when there is no body.
std::string build_popup_copy_text(const std::string& title, const std::string& subtitle, const std::string& message) {
    std::string out;
    auto append = [&](const std::string& s) {
        if (s.empty()) return;
        if (!out.empty()) out += "\n";
        out += s;
    };
    if (!title.empty()) {
        // Title is the header line: never copied alongside the body.
        append(subtitle);
        append(message);
        if (out.empty()) out = title; // title-only notification: nothing else to copy
    } else if (!subtitle.empty()) {
        // Without a title, subtitle takes the header line; copy the message only.
        append(message);
        if (out.empty()) out = subtitle;
    } else {
        // Header falls back to the app name; copy the message only.
        out = message;
    }
    return out;
}

// ---------------------------------------------------------------------------
// PopupManager public API
// ---------------------------------------------------------------------------
struct PopupManager::Impl {};

void PopupManager::init(HINSTANCE hInst) {
    if (!g_mgr) {
        g_mgr = new ManagerState();
        g_mgr->hInst = hInst;
        register_popup_class(hInst);
    }
    if (!d_) d_ = new Impl();
}

void PopupManager::shutdown() {
    if (g_mgr) {
        auto list = g_mgr->popups;
        g_mgr->popups.clear();
        for (Popup* p : list) {
            if (p->hwnd) {
                KillTimer(p->hwnd, 1);
                DestroyWindow(p->hwnd);
                p->hwnd = nullptr;
            }
            delete p;
        }
        delete g_mgr;
        g_mgr = nullptr;
    }
    cleanup_measure();
    delete d_;
    d_ = nullptr;
}

void PopupManager::show(const PopupContent& content, const Config& cfg) {
    if (!g_mgr || !g_mgr->hInst) return;
    g_mgr->maxVisible = cfg.popupMaxVisible;
    g_mgr->position = cfg.popupPosition;
    g_mgr->targetWidth = S(cfg.popupWidth);

    // Enforce max visible: close oldest ones first
    while ((int)g_mgr->popups.size() >= cfg.popupMaxVisible && !g_mgr->popups.empty()) {
        Popup* oldest = g_mgr->popups.back();
        // skip closing ones at the back
        bool removed = false;
        for (auto it = g_mgr->popups.rbegin(); it != g_mgr->popups.rend(); ++it) {
            if (!(*it)->closing) {
                oldest = *it;
                removed = true;
                break;
            }
        }
        if (!removed) break;
        start_closing(oldest, false);
    }

    auto* p = new Popup();
    p->app = utf8_to_wstr(content.appName);
    p->title = utf8_to_wstr(content.title);
    p->body = utf8_to_wstr(content.body);
    p->code = utf8_to_wstr(content.code);
    p->copyText = cfg.copyContentEnabled ? utf8_to_wstr(content.copyText) : std::wstring();
    p->accent = app_accent(content.appId);
    p->durationMs = (DWORD)cfg.popupDurationMs;
    compute_geometry(p, g_mgr->targetWidth);

    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    p->x = work.left;
    p->y = work.top;

    g_mgr->popups.insert(g_mgr->popups.begin(), p);
    reposition_all();
    p->hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kPopupClass, L"",
                              WS_POPUP, p->x, p->y, p->w, p->h, nullptr, nullptr, g_mgr->hInst, p);
    if (!p->hwnd) {
        g_mgr->popups.erase(std::remove(g_mgr->popups.begin(), g_mgr->popups.end(), p), g_mgr->popups.end());
        delete p;
        return;
    }
    SetWindowPos(p->hwnd, HWND_TOPMOST, p->x, p->y, p->w, p->h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    p->opacity = 0;
    p->phase = 0;
    paint_and_update(p);
    SetTimer(p->hwnd, 1, 15, nullptr);
}

void PopupManager::dismiss_all(bool animated) {
    if (!g_mgr) return;
    auto list = g_mgr->popups;
    for (Popup* p : list) {
        if (!p->closing) start_closing(p, animated);
    }
}

void PopupManager::reposition_all() { ::reposition_all(); }

int PopupManager::active_count() const { return g_mgr ? (int)g_mgr->popups.size() : 0; }
