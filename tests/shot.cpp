// Tiny screenshot helper for manual UI verification (dev tool only).
#include <windows.h>
#include <objbase.h>
#include <propidl.h>
#include <gdiplus.h>
#include <cstdio>

static int GetEncoderClsid(const WCHAR* format, CLSID* pClsid);

int wmain(int argc, wchar_t** argv) {
    SetProcessDPIAware();
    if (argc < 2) return 2;
    if (wcscmp(argv[1], L"--hwnd") == 0 && argc >= 4) {
        HWND hwnd = (HWND)(INT_PTR)_wtoi64(argv[2]);
        const wchar_t* outPath = argv[3];
        RECT r{};
        if (!GetWindowRect(hwnd, &r)) return 3;
        int w = r.right - r.left, h = r.bottom - r.top;
        if (w <= 0 || h <= 0) return 4;
        Gdiplus::GdiplusStartupInput si2;
        ULONG_PTR tok2 = 0;
        Gdiplus::GdiplusStartup(&tok2, &si2, nullptr);
        int rc2 = 1;
        {
            HDC scr = GetDC(nullptr);
            HDC mem = CreateCompatibleDC(scr);
            BITMAPINFO bi{};
            bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bi.bmiHeader.biWidth = w;
            bi.bmiHeader.biHeight = -h;
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32;
            bi.bmiHeader.biCompression = BI_RGB;
            void* bits = nullptr;
            HBITMAP dib = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
            HGDIOBJ old = SelectObject(mem, dib);
            SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
            Sleep(120);
            BOOL ok = BitBlt(mem, 0, 0, w, h, scr, r.left, r.top, SRCCOPY);
            SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            Gdiplus::Bitmap bmp(dib, nullptr);
            CLSID png{};
            GetEncoderClsid(L"image/png", &png);
            rc2 = (ok && bmp.Save(outPath, &png, nullptr) == Gdiplus::Ok) ? 0 : 1;
            SelectObject(mem, old);
            DeleteObject(dib);
            DeleteDC(mem);
            ReleaseDC(nullptr, scr);
        }
        Gdiplus::GdiplusShutdown(tok2);
        return rc2;
    }
    Gdiplus::GdiplusStartupInput si;
    ULONG_PTR tok = 0;
    Gdiplus::GdiplusStartup(&tok, &si, nullptr);
    int rc = 0;
    {
        int x = 0, y = 0, w = GetSystemMetrics(SM_CXSCREEN), h = GetSystemMetrics(SM_CYSCREEN);
        if (argc >= 6) { x = _wtoi(argv[2]); y = _wtoi(argv[3]); w = _wtoi(argv[4]); h = _wtoi(argv[5]); }
        (void)rc;
        HDC screen = GetDC(nullptr);
        HDC mem = CreateCompatibleDC(screen);
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = w;
        bi.bmiHeader.biHeight = -h;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HBITMAP dib = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        HGDIOBJ old = SelectObject(mem, dib);
        BitBlt(mem, 0, 0, w, h, screen, x, y, SRCCOPY);
        BITMAPINFO bi2 = bi;
        bi2.bmiHeader.biHeight = h; // Gdiplus expects bottom-up for FromHBITMAP? use Bitmap from HBITMAP directly
        Gdiplus::Bitmap bmp(dib, nullptr);
        CLSID png{};
        GetEncoderClsid(L"image/png", &png);
        rc = (bmp.Save(argv[1], &png, nullptr) == Gdiplus::Ok) ? 0 : 1;
        SelectObject(mem, old);
        DeleteObject(dib);
        DeleteDC(mem);
        ReleaseDC(nullptr, screen);
    }
    Gdiplus::GdiplusShutdown(tok);
    return rc;
}

static int GetEncoderClsid(const WCHAR* format, CLSID* pClsid) {
    UINT num = 0, size = 0;
    Gdiplus::GetImageEncodersSize(&num, &size);
    if (size == 0) return -1;
    auto* info = (Gdiplus::ImageCodecInfo*)malloc(size);
    Gdiplus::GetImageEncoders(num, size, info);
    UINT r = -1;
    for (UINT j = 0; j < num; ++j) {
        if (wcscmp(info[j].MimeType, format) == 0) {
            *pClsid = info[j].Clsid;
            r = j;
            break;
        }
    }
    free(info);
    return r;
}
