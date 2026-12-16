#include "widgets.h"
#include "ui_theme.h"
#include <algorithm>
#include <cmath>

namespace {

// ---------------------------------------------------------------------------
// double-buffered paint helper for regular (non-layered) windows
// ---------------------------------------------------------------------------
struct MemCanvas {
    HDC hdc = nullptr;
    HDC mem = nullptr;
    HBITMAP bmp = nullptr;
    HBITMAP old = nullptr;
    int w = 0, h = 0;
    Gdiplus::Graphics* g = nullptr;

    MemCanvas(HDC target, int width, int height) : hdc(target), w(width), h(height) {
        mem = CreateCompatibleDC(hdc);
        bmp = CreateCompatibleBitmap(hdc, w > 0 ? w : 1, h > 0 ? h : 1);
        old = (HBITMAP)SelectObject(mem, bmp);
        g = new Gdiplus::Graphics(mem);
        g->SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g->SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        g->SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
    }
    ~MemCanvas() {
        delete g;
        SelectObject(mem, old);
        DeleteObject(bmp);
        DeleteDC(mem);
    }
    void blit() {
        BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
    }
};

const wchar_t* kToggleClass = L"AncsToggle";
const wchar_t* kSegClass = L"AncsSegmented";
const wchar_t* kBtnClass = L"AncsButton";

struct ToggleData {
    int id = 0;
    bool on = false;
    float pos = 0.0f;   // 0..1 knob animation
    float target = 0.0f;
    bool hover = false;
    bool tracking = false;
    UINT_PTR timer = 0;
};

struct SegData {
    int id = 0;
    std::vector<std::wstring> options;
    int selected = 0;
    int hover = -1;
    bool tracking = false;
};

struct BtnData {
    int id = 0;
    std::wstring text;
    bool primary = false;
    bool hover = false;
    bool down = false;
    bool tracking = false;
};

void request_leave_track(HWND hwnd, bool& tracking) {
    if (!tracking) {
        TRACKMOUSEEVENT tme{};
        tme.cbSize = sizeof(tme);
        tme.dwFlags = TME_LEAVE;
        tme.hwndTrack = hwnd;
        TrackMouseEvent(&tme);
        tracking = true;
    }
}

LRESULT CALLBACK toggle_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* d = (ToggleData*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = (CREATESTRUCTW*)lp;
            d = new ToggleData();
            INT_PTR lpInit = (INT_PTR)cs->lpCreateParams;
            d->id = (int)(lpInit & 0xFFFF);
            d->on = ((lpInit >> 16) & 1) != 0;
            d->pos = d->target = d->on ? 1.0f : 0.0f;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)d);
            return TRUE;
        }
        case WM_NCDESTROY:
            if (d) {
                if (d->timer) KillTimer(hwnd, d->timer);
                delete d;
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            }
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);
            int w = rc.right, h = rc.bottom;
            if (d && w > 0 && h > 0) {
                MemCanvas mc(hdc, w, h);
                Gdiplus::Graphics& g = *mc.g;
                g.Clear(gc(g_ui.cardBg));
                float trackW = (float)S(46), trackH = (float)S(26);
                float tx = ((float)w - trackW) / 2.0f, ty = ((float)h - trackH) / 2.0f;
                auto lerp = [](float a, float b, float t) { return a + (b - a) * t; };
                Gdiplus::Color off = gc(g_ui.toggleOff), on = gc(g_ui.accent);
                if (d->hover) {
                    off = g_ui.dark ? gc(RGB(80, 88, 100)) : gc(RGB(185, 194, 210));
                }
                COLORREF offRef = off.ToCOLORREF(), onRef = on.ToCOLORREF();
                int rr = (int)std::lround(lerp(GetRValue(offRef), GetRValue(onRef), d->pos));
                int gg = (int)std::lround(lerp(GetGValue(offRef), GetGValue(onRef), d->pos));
                int bb = (int)std::lround(lerp(GetBValue(offRef), GetBValue(onRef), d->pos));
                fill_round(g, rectf((int)tx, (int)ty, (int)trackW, (int)trackH), trackH / 2.0f, Gdiplus::Color(255, rr, gg, bb));
                float knob = trackH - 6.0f;
                float kx = tx + 3.0f + (trackW - knob - 6.0f) * d->pos;
                Gdiplus::SolidBrush shadow(Gdiplus::Color(40, 0, 0, 0));
                g.FillEllipse(&shadow, kx - 0.5f, ty + 3.5f, knob + 1.0f, knob + 1.0f);
                Gdiplus::SolidBrush knobBrush(Gdiplus::Color(255, 255, 255, 255));
                g.FillEllipse(&knobBrush, kx, ty + 3.0f, knob, knob);
                mc.blit();
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_MOUSEMOVE:
            if (d) {
                if (!d->hover) {
                    d->hover = true;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                request_leave_track(hwnd, d->tracking);
            }
            return 0;
        case WM_MOUSELEAVE:
            if (d) {
                d->hover = false;
                d->tracking = false;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONDOWN:
            if (d) {
                d->on = !d->on;
                d->target = d->on ? 1.0f : 0.0f;
                if (!d->timer) d->timer = SetTimer(hwnd, 1, 10, nullptr);
                SendMessageW(GetParent(hwnd), WM_APP_WIDGET_CHANGED, (WPARAM)d->id, (LPARAM)(d->on ? 1 : 0));
            }
            return 0;
        case WM_TIMER:
            if (d && wp == 1) {
                float diff = d->target - d->pos;
                float step = 0.22f;
                if (std::fabs(diff) <= step) {
                    d->pos = d->target;
                    KillTimer(hwnd, 1);
                    d->timer = 0;
                } else {
                    d->pos += diff > 0 ? step : -step;
                }
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK seg_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* d = (SegData*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = (CREATESTRUCTW*)lp;
            d = new SegData();
            auto* init = (std::pair<int, std::vector<std::wstring>>*)cs->lpCreateParams;
            d->id = init->first;
            d->options = init->second;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)d);
            delete init;
            return TRUE;
        }
        case WM_NCDESTROY:
            if (d) {
                delete d;
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            }
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);
            int w = rc.right, h = rc.bottom;
            if (d && w > 0 && h > 0) {
                MemCanvas mc(hdc, w, h);
                Gdiplus::Graphics& g = *mc.g;
                g.Clear(gc(g_ui.cardBg));
                Gdiplus::RectF r = rectf(1, 1, w - 2, h - 2);
                fill_round(g, r, S(9), gc(g_ui.inputBg));
                stroke_round(g, rectf(0.5f, 0.5f, (float)w - 1.0f, (float)h - 1.0f), S(9), gc(g_ui.inputBorder));
                int n = (int)d->options.size();
                if (n > 0) {
                    float cellW = (float)(w - 6) / n;
                    for (int i = 0; i < n; i++) {
                        Gdiplus::RectF cell(3.0f + i * cellW, 3.0f, cellW, (float)h - 6.0f);
                        if (i == d->selected) {
                            fill_round(g, cell, S(6), gc(g_ui.accent));
                        } else if (i == d->hover) {
                            fill_round(g, cell, S(6), gc(g_ui.sidebarHover, 140));
                        }
                        COLORREF tc = i == d->selected ? g_ui.onAccent : g_ui.textSecondary;
                        draw_text(g, d->options[i], cell, S(13), i == d->selected, tc, 1, 1, TEXT_SINGLE | TEXT_ELLIPSIS);
                    }
                }
                mc.blit();
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_MOUSEMOVE:
            if (d) {
                RECT rc;
                GetClientRect(hwnd, &rc);
                int n = (int)d->options.size();
                float cellW = (float)(rc.right - 6) / (n > 0 ? n : 1);
                int x = (short)LOWORD(lp);
                int idx = (x >= 3 && x < rc.right - 3) ? (int)((x - 3) / cellW) : -1;
                if (idx < 0 || idx >= n) idx = -1;
                if (idx != d->hover) {
                    d->hover = idx;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                request_leave_track(hwnd, d->tracking);
            }
            return 0;
        case WM_MOUSELEAVE:
            if (d) {
                d->hover = -1;
                d->tracking = false;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONDOWN:
            if (d) {
                RECT rc;
                GetClientRect(hwnd, &rc);
                int n = (int)d->options.size();
                int x = (short)LOWORD(lp);
                float cellW = (float)(rc.right - 6) / (n > 0 ? n : 1);
                int idx = (int)((x - 3) / cellW);
                if (idx >= 0 && idx < n && idx != d->selected) {
                    d->selected = idx;
                    InvalidateRect(hwnd, nullptr, FALSE);
                    SendMessageW(GetParent(hwnd), WM_APP_WIDGET_CHANGED, (WPARAM)d->id, (LPARAM)idx);
                }
            }
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK btn_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* d = (BtnData*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = (CREATESTRUCTW*)lp;
            d = new BtnData();
            auto* init = (std::pair<int, std::wstring>*)cs->lpCreateParams;
            d->id = init->first;
            d->text = init->second;
            d->primary = (init->first >> 16) != 0;
            d->id = init->first & 0xFFFF;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)d);
            delete init;
            return TRUE;
        }
        case WM_NCDESTROY:
            if (d) {
                delete d;
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            }
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);
            int w = rc.right, h = rc.bottom;
            if (d && w > 0 && h > 0) {
                MemCanvas mc(hdc, w, h);
                Gdiplus::Graphics& g = *mc.g;
                g.Clear(gc(g_ui.cardBg));
                Gdiplus::RectF r = rectf(1, 1, w - 2, h - 2);
                float rad = (float)S(8);
                if (d->primary) {
                    COLORREF bg = d->down ? g_ui.accentHover : (d->hover ? g_ui.accentHover : g_ui.accent);
                    fill_round(g, r, rad, gc(bg));
                    draw_text(g, d->text, r, S(13), true, g_ui.onAccent, 1, 1, TEXT_SINGLE | TEXT_ELLIPSIS);
                } else {
                    COLORREF bg = d->down ? g_ui.sidebarHover : (d->hover ? (g_ui.dark ? RGB(44, 49, 58) : RGB(243, 245, 249)) : g_ui.cardBg);
                    fill_round(g, r, rad, gc(bg));
                    stroke_round(g, rectf(0.5f, 0.5f, (float)w - 1.0f, (float)h - 1.0f), rad, gc(g_ui.inputBorder));
                    draw_text(g, d->text, r, S(13), false, g_ui.text, 1, 1, TEXT_SINGLE | TEXT_ELLIPSIS);
                }
                mc.blit();
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_MOUSEMOVE:
            if (d) {
                if (!d->hover) {
                    d->hover = true;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                request_leave_track(hwnd, d->tracking);
            }
            return 0;
        case WM_MOUSELEAVE:
            if (d) {
                d->hover = false;
                d->down = false;
                d->tracking = false;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONDOWN:
            if (d) {
                d->down = true;
                SetCapture(hwnd);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONUP:
            if (d && d->down) {
                d->down = false;
                ReleaseCapture();
                InvalidateRect(hwnd, nullptr, FALSE);
                POINT pt{(short)LOWORD(lp), (short)HIWORD(lp)};
                RECT rc;
                GetClientRect(hwnd, &rc);
                if (PtInRect(&rc, pt)) SendMessageW(GetParent(hwnd), WM_APP_WIDGET_CLICKED, (WPARAM)d->id, 0);
            }
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void register_one(HINSTANCE hi, const wchar_t* cls, WNDPROC proc) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = proc;
    wc.hInstance = hi;
    wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
    wc.lpszClassName = cls;
    RegisterClassExW(&wc);
}

} // namespace

bool widgets_register(HINSTANCE hInst) {
    register_one(hInst, kToggleClass, toggle_proc);
    register_one(hInst, kSegClass, seg_proc);
    register_one(hInst, kBtnClass, btn_proc);
    return true;
}

HWND widget_toggle(HWND parent, int id, bool on, int x, int y, int w, int h) {
    LPARAM lp = (LPARAM)((on ? (id | 0x10000) : id));
    return CreateWindowExW(0, kToggleClass, L"", WS_CHILD | WS_VISIBLE, x, y, w, h, parent, nullptr,
                           GetModuleHandleW(nullptr), (LPVOID)lp);
}

HWND widget_segmented(HWND parent, int id, const std::vector<std::wstring>& options, int selected, int x, int y, int w,
                      int h) {
    auto* init = new std::pair<int, std::vector<std::wstring>>(id, options);
    HWND hw = CreateWindowExW(0, kSegClass, L"", WS_CHILD | WS_VISIBLE, x, y, w, h, parent, nullptr,
                              GetModuleHandleW(nullptr), init);
    if (hw) {
        auto* d = (SegData*)GetWindowLongPtrW(hw, GWLP_USERDATA);
        if (d) {
            d->selected = std::max(0, std::min(selected, (int)d->options.size() - 1));
            InvalidateRect(hw, nullptr, FALSE);
        }
    }
    return hw;
}

HWND widget_button(HWND parent, int id, const std::wstring& text, bool primary, int x, int y, int w, int h) {
    int key = (id & 0xFFFF) | (primary ? 0x10000 : 0);
    auto* init = new std::pair<int, std::wstring>(key, text);
    return CreateWindowExW(0, kBtnClass, L"", WS_CHILD | WS_VISIBLE, x, y, w, h, parent, nullptr,
                           GetModuleHandleW(nullptr), init);
}

void widget_toggle_set(HWND h, bool on) {
    auto* d = (ToggleData*)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (!d) return;
    d->on = on;
    d->target = on ? 1.0f : 0.0f;
    d->pos = d->target;
    InvalidateRect(h, nullptr, FALSE);
}

void widget_segmented_set(HWND h, int selected) {
    auto* d = (SegData*)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (!d) return;
    d->selected = selected;
    InvalidateRect(h, nullptr, FALSE);
}
