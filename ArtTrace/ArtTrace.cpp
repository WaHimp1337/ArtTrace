#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#define NOMINMAX

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <gdiplus.h>
#include <shellapi.h>
#include <commdlg.h>
#include <ole2.h>
#include <wininet.h>
#include <shlwapi.h>
#include <wincrypt.h>
#include <vector>
#include <string>
#include <algorithm>

#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "wininet.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "crypt32.lib")
#pragma comment(linker, "/SUBSYSTEM:WINDOWS /ENTRY:wWinMainCRTStartup")

template <typename T>
constexpr T Clamp(T val, T minVal, T maxVal) {
    return (val < minVal) ? minVal : ((val > maxVal) ? maxVal : val);
}

const int HEADER_HEIGHT = 32;
const int BTN_WIDTH = 46;
const int BORDER_THICKNESS = 6;

enum HotkeyIDs {
    HOTKEY_PANIC = 1,
    HOTKEY_GHOST = 2,
    HOTKEY_FLIP_H = 3,
    HOTKEY_FLIP_V = 4
};

enum TitleButton {
    BTN_NONE = 0,
    BTN_MINIMIZE,
    BTN_MAXIMIZE,
    BTN_CLOSE
};

HWND g_hwndFrame = NULL;
HWND g_hwndImage = NULL;
HWND g_hwndControl = NULL;

HWND g_hBtnOpen = NULL;
HWND g_hBtnFlipH = NULL;
HWND g_hBtnFlipV = NULL;
HWND g_hTrackOpacity = NULL;
HWND g_hTrackBlur = NULL;
HWND g_hLblOpacity = NULL;
HWND g_hLblBlur = NULL;

HICON g_hAppIcon = NULL;
HICON g_hAppIconSm = NULL;

ULONG_PTR g_gdiplusToken = 0;
Gdiplus::Bitmap* g_pOriginalBitmap = nullptr;
Gdiplus::Bitmap* g_pBlurredBitmap = nullptr;

int g_opacityPercent = 70;
int g_blurPercent = 0;
TitleButton g_hoverBtn = BTN_NONE;

bool g_isPanicHidden = false;
bool g_isGhostMode = false;

void ProcessBoxBlur(Gdiplus::Bitmap* src, Gdiplus::Bitmap* dst, int radius) {
    if (!src || !dst) return;
    int w = src->GetWidth();
    int h = src->GetHeight();
    if (w <= 0 || h <= 0) return;

    if (radius <= 0) {
        Gdiplus::Graphics g(dst);
        g.SetCompositingMode(Gdiplus::CompositingModeSourceCopy);
        g.DrawImage(src, 0, 0, w, h);
        return;
    }

    Gdiplus::Rect rect(0, 0, w, h);
    Gdiplus::BitmapData srcData, dstData;
    src->LockBits(&rect, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &srcData);
    dst->LockBits(&rect, Gdiplus::ImageLockModeWrite, PixelFormat32bppARGB, &dstData);

    const UINT32* srcPx = (const UINT32*)srcData.Scan0;
    UINT32* dstPx = (UINT32*)dstData.Scan0;
    std::vector<UINT32> temp(w * h);
    int stride = srcData.Stride / 4;

    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            int a = 0, r = 0, g = 0, b = 0, count = 0;
            for (int k = -radius; k <= radius; ++k) {
                int nx = Clamp(x + k, 0, w - 1);
                UINT32 pixel = srcPx[y * stride + nx];
                a += (pixel >> 24) & 0xFF;
                r += (pixel >> 16) & 0xFF;
                g += (pixel >> 8) & 0xFF;
                b += (pixel) & 0xFF;
                count++;
            }
            temp[y * w + x] = ((a / count) << 24) | ((r / count) << 16) | ((g / count) << 8) | (b / count);
        }
    }

    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            int a = 0, r = 0, g = 0, b = 0, count = 0;
            for (int k = -radius; k <= radius; ++k) {
                int ny = Clamp(y + k, 0, h - 1);
                UINT32 pixel = temp[ny * w + x];
                a += (pixel >> 24) & 0xFF;
                r += (pixel >> 16) & 0xFF;
                g += (pixel >> 8) & 0xFF;
                b += (pixel) & 0xFF;
                count++;
            }
            dstPx[y * stride + x] = ((a / count) << 24) | ((r / count) << 16) | ((g / count) << 8) | (b / count);
        }
    }

    src->UnlockBits(&srcData);
    dst->UnlockBits(&dstData);
}

void UpdateBlurEffect() {
    if (!g_pOriginalBitmap) return;
    int w = g_pOriginalBitmap->GetWidth();
    int h = g_pOriginalBitmap->GetHeight();

    if (!g_pBlurredBitmap || g_pBlurredBitmap->GetWidth() != (UINT)w || g_pBlurredBitmap->GetHeight() != (UINT)h) {
        delete g_pBlurredBitmap;
        g_pBlurredBitmap = new Gdiplus::Bitmap(w, h, PixelFormat32bppARGB);
    }
    int radius = (g_blurPercent * 30) / 100;
    ProcessBoxBlur(g_pOriginalBitmap, g_pBlurredBitmap, radius);
}

void SetOverlayOpacity(int percent) {
    g_opacityPercent = Clamp(percent, 10, 100);
    BYTE alpha = (BYTE)((g_opacityPercent * 255) / 100);
    SetLayeredWindowAttributes(g_hwndImage, 0, alpha, LWA_ALPHA);
}

void SyncOverlayGeometry() {
    if (!g_hwndFrame || !g_hwndImage) return;

    RECT rc;
    GetWindowRect(g_hwndFrame, &rc);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;

    HRGN hOuter = CreateRectRgn(0, 0, w, h);
    int innerX = BORDER_THICKNESS;
    int innerY = HEADER_HEIGHT;
    int innerW = (std::max)(1, w - 2 * BORDER_THICKNESS);
    int innerH = (std::max)(1, h - HEADER_HEIGHT - BORDER_THICKNESS);
    HRGN hInner = CreateRectRgn(innerX, innerY, innerX + innerW, innerY + innerH);
    HRGN hFrameRgn = CreateRectRgn(0, 0, 0, 0);

    CombineRgn(hFrameRgn, hOuter, hInner, RGN_DIFF);
    SetWindowRgn(g_hwndFrame, hFrameRgn, TRUE);

    DeleteObject(hOuter);
    DeleteObject(hInner);

    SetWindowPos(g_hwndImage, g_hwndFrame,
        rc.left + innerX, rc.top + innerY,
        innerW, innerH,
        SWP_NOACTIVATE | SWP_SHOWWINDOW);

    InvalidateRect(g_hwndImage, NULL, FALSE);
    UpdateWindow(g_hwndImage);
}

void FlipImage(bool horizontal) {
    if (!g_pOriginalBitmap) return;
    g_pOriginalBitmap->RotateFlip(horizontal ? Gdiplus::RotateNoneFlipX : Gdiplus::RotateNoneFlipY);
    UpdateBlurEffect();
    InvalidateRect(g_hwndImage, NULL, FALSE);
}

void TogglePanic() {
    g_isPanicHidden = !g_isPanicHidden;
    if (g_isPanicHidden) {
        ShowWindow(g_hwndFrame, SW_HIDE);
        ShowWindow(g_hwndImage, SW_HIDE);
    }
    else {
        if (!g_isGhostMode) {
            ShowWindow(g_hwndFrame, SW_SHOWNOACTIVATE);
        }
        ShowWindow(g_hwndImage, SW_SHOWNOACTIVATE);
    }
}

void ToggleGhost() {
    if (g_isPanicHidden) return;
    g_isGhostMode = !g_isGhostMode;
    if (g_isGhostMode) {
        ShowWindow(g_hwndFrame, SW_HIDE);
    }
    else {
        ShowWindow(g_hwndFrame, SW_SHOWNOACTIVATE);
        SyncOverlayGeometry();
    }
}

void SetNewBitmap(Gdiplus::Bitmap* newBmp) {
    if (newBmp && newBmp->GetLastStatus() == Gdiplus::Ok) {
        delete g_pOriginalBitmap;
        delete g_pBlurredBitmap;
        g_pOriginalBitmap = newBmp;
        g_pBlurredBitmap = nullptr;

        UpdateBlurEffect();

        int imgW = g_pOriginalBitmap->GetWidth();
        int imgH = g_pOriginalBitmap->GetHeight();
        int screenW = GetSystemMetrics(SM_CXSCREEN);
        int screenH = GetSystemMetrics(SM_CYSCREEN);

        float fit = (std::min)(1.0f, (std::min)((screenW * 0.5f) / (float)imgW, (screenH * 0.5f) / (float)imgH));
        int targetW = (int)(imgW * fit) + 2 * BORDER_THICKNESS;
        int targetH = (int)(imgH * fit) + HEADER_HEIGHT + BORDER_THICKNESS;

        SetWindowPos(g_hwndFrame, HWND_TOPMOST, 150, 150, targetW, targetH, SWP_SHOWWINDOW);
        SyncOverlayGeometry();
        InvalidateRect(g_hwndFrame, NULL, FALSE);
    }
    else {
        delete newBmp;
        MessageBox(g_hwndControl, L"Не удалось загрузить изображение!", L"Ошибка", MB_OK | MB_ICONERROR);
    }
}

Gdiplus::Bitmap* CreateBitmapFromMemory(const BYTE* data, DWORD size) {
    if (!data || size == 0) return nullptr;
    IStream* pStream = SHCreateMemStream(data, size);
    if (!pStream) return nullptr;

    Gdiplus::Bitmap* bmp = Gdiplus::Bitmap::FromStream(pStream);
    pStream->Release();

    if (bmp && bmp->GetLastStatus() == Gdiplus::Ok) return bmp;
    delete bmp;
    return nullptr;
}

Gdiplus::Bitmap* LoadBitmapFromUrlOrBase64(const wchar_t* url) {
    if (!url) return nullptr;

    if (wcsstr(url, L"data:image/") == url) {
        const wchar_t* pBase64 = wcsstr(url, L";base64,");
        if (pBase64) {
            pBase64 += 8;
            DWORD binarySize = 0;
            if (CryptStringToBinaryW(pBase64, 0, CRYPT_STRING_BASE64, NULL, &binarySize, NULL, NULL)) {
                std::vector<BYTE> buf(binarySize);
                if (CryptStringToBinaryW(pBase64, 0, CRYPT_STRING_BASE64, buf.data(), &binarySize, NULL, NULL)) {
                    return CreateBitmapFromMemory(buf.data(), binarySize);
                }
            }
        }
        return nullptr;
    }

    HINTERNET hInternet = InternetOpenW(L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36",
        INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
    if (!hInternet) return nullptr;

    HINTERNET hUrl = InternetOpenUrlW(hInternet, url, NULL, 0, INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_SECURE, 0);
    if (!hUrl) {
        hUrl = InternetOpenUrlW(hInternet, url, NULL, 0, INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE, 0);
    }

    if (!hUrl) {
        InternetCloseHandle(hInternet);
        return nullptr;
    }

    std::vector<BYTE> buffer;
    BYTE chunk[16384];
    DWORD bytesRead = 0;
    while (InternetReadFile(hUrl, chunk, sizeof(chunk), &bytesRead) && bytesRead > 0) {
        buffer.insert(buffer.end(), chunk, chunk + bytesRead);
    }

    InternetCloseHandle(hUrl);
    InternetCloseHandle(hInternet);

    if (buffer.empty()) return nullptr;
    return CreateBitmapFromMemory(buffer.data(), (DWORD)buffer.size());
}

void LoadImageFromFile(const wchar_t* path) {
    Gdiplus::Bitmap* newBmp = Gdiplus::Bitmap::FromFile(path);
    SetNewBitmap(newBmp);
}

class ArtDropTarget : public IDropTarget {
    LONG m_refCount;
public:
    ArtDropTarget() : m_refCount(1) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (riid == IID_IUnknown || riid == IID_IDropTarget) {
            *ppv = static_cast<IDropTarget*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = NULL;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override {
        return InterlockedIncrement(&m_refCount);
    }

    ULONG STDMETHODCALLTYPE Release() override {
        LONG count = InterlockedDecrement(&m_refCount);
        if (count == 0) {
            delete this;
            return 0;
        }
        return count;
    }

    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* pDataObj, DWORD grfKeyState, POINTL pt, DWORD* pdwEffect) override {
        *pdwEffect = DROPEFFECT_COPY;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE DragOver(DWORD grfKeyState, POINTL pt, DWORD* pdwEffect) override {
        *pdwEffect = DROPEFFECT_COPY;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE DragLeave() override {
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Drop(IDataObject* pDataObj, DWORD grfKeyState, POINTL pt, DWORD* pdwEffect) override {
        *pdwEffect = DROPEFFECT_COPY;
        if (!pDataObj) return E_INVALIDARG;

        FORMATETC fmtDrop = { CF_HDROP, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
        STGMEDIUM stgDrop;
        if (pDataObj->GetData(&fmtDrop, &stgDrop) == S_OK) {
            HDROP hDrop = (HDROP)GlobalLock(stgDrop.hGlobal);
            if (hDrop) {
                wchar_t filePath[MAX_PATH];
                if (DragQueryFileW(hDrop, 0, filePath, MAX_PATH)) {
                    LoadImageFromFile(filePath);
                }
                GlobalUnlock(stgDrop.hGlobal);
            }
            ReleaseStgMedium(&stgDrop);
            return S_OK;
        }

        UINT cfHTML = RegisterClipboardFormat(L"HTML Format");
        FORMATETC fmtHTML = { (CLIPFORMAT)cfHTML, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
        STGMEDIUM stgHTML;
        if (pDataObj->GetData(&fmtHTML, &stgHTML) == S_OK) {
            const char* pHtml = (const char*)GlobalLock(stgHTML.hGlobal);
            if (pHtml) {
                std::string htmlStr(pHtml);
                size_t srcPos = htmlStr.find("src=\"");
                if (srcPos == std::string::npos) srcPos = htmlStr.find("src=\'");
                if (srcPos != std::string::npos) {
                    char quote = htmlStr[srcPos + 4];
                    size_t start = srcPos + 5;
                    size_t end = htmlStr.find(quote, start);
                    if (end != std::string::npos) {
                        std::string imgUrl = htmlStr.substr(start, end - start);
                        int lenW = MultiByteToWideChar(CP_UTF8, 0, imgUrl.c_str(), -1, NULL, 0);
                        std::wstring wUrl(lenW, 0);
                        MultiByteToWideChar(CP_UTF8, 0, imgUrl.c_str(), -1, &wUrl[0], lenW);

                        Gdiplus::Bitmap* bmp = LoadBitmapFromUrlOrBase64(wUrl.c_str());
                        if (bmp) {
                            GlobalUnlock(stgHTML.hGlobal);
                            ReleaseStgMedium(&stgHTML);
                            SetNewBitmap(bmp);
                            return S_OK;
                        }
                    }
                }
                GlobalUnlock(stgHTML.hGlobal);
            }
            ReleaseStgMedium(&stgHTML);
        }

        FORMATETC fmtDIB = { CF_DIB, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
        STGMEDIUM stgDIB;
        if (pDataObj->GetData(&fmtDIB, &stgDIB) == S_OK) {
            void* pDIB = GlobalLock(stgDIB.hGlobal);
            if (pDIB) {
                BITMAPINFOHEADER* bih = (BITMAPINFOHEADER*)pDIB;
                BITMAPFILEHEADER bfh = {};
                bfh.bfType = 0x4D42;
                bfh.bfSize = (DWORD)(sizeof(BITMAPFILEHEADER) + GlobalSize(stgDIB.hGlobal));
                const DWORD paletteBytes = (bih->biBitCount <= 8)
                    ? static_cast<DWORD>((static_cast<DWORD>(1) << bih->biBitCount) * static_cast<DWORD>(sizeof(RGBQUAD)))
                    : 0;
                bfh.bfOffBits = static_cast<DWORD>(sizeof(BITMAPFILEHEADER)) + bih->biSize
                    + (bih->biClrUsed ? static_cast<DWORD>(bih->biClrUsed * sizeof(RGBQUAD)) : paletteBytes);

                std::vector<BYTE> bmpBytes(bfh.bfSize);
                memcpy(bmpBytes.data(), &bfh, sizeof(BITMAPFILEHEADER));
                memcpy(bmpBytes.data() + sizeof(BITMAPFILEHEADER), pDIB, GlobalSize(stgDIB.hGlobal));

                Gdiplus::Bitmap* bmp = CreateBitmapFromMemory(bmpBytes.data(), (DWORD)bmpBytes.size());
                GlobalUnlock(stgDIB.hGlobal);
                ReleaseStgMedium(&stgDIB);
                if (bmp) {
                    SetNewBitmap(bmp);
                    return S_OK;
                }
            }
            else {
                ReleaseStgMedium(&stgDIB);
            }
        }

        UINT cfURLW = RegisterClipboardFormat(L"UniformResourceLocatorW");
        FORMATETC fmtURLW = { (CLIPFORMAT)cfURLW, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
        STGMEDIUM stgURLW;
        if (pDataObj->GetData(&fmtURLW, &stgURLW) == S_OK) {
            const wchar_t* url = (const wchar_t*)GlobalLock(stgURLW.hGlobal);
            if (url) {
                Gdiplus::Bitmap* bmp = LoadBitmapFromUrlOrBase64(url);
                GlobalUnlock(stgURLW.hGlobal);
                ReleaseStgMedium(&stgURLW);
                if (bmp) {
                    SetNewBitmap(bmp);
                    return S_OK;
                }
            }
            else {
                ReleaseStgMedium(&stgURLW);
            }
        }

        FORMATETC fmtText = { CF_UNICODETEXT, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
        STGMEDIUM stgText;
        if (pDataObj->GetData(&fmtText, &stgText) == S_OK) {
            const wchar_t* text = (const wchar_t*)GlobalLock(stgText.hGlobal);
            if (text) {
                std::wstring str(text);
                size_t first = str.find_first_not_of(L" \t\r\n");
                if (first != std::wstring::npos) {
                    str = str.substr(first);
                    size_t last = str.find_first_of(L"\r\n");
                    if (last != std::wstring::npos) str = str.substr(0, last);
                    Gdiplus::Bitmap* bmp = LoadBitmapFromUrlOrBase64(str.c_str());
                    if (bmp) {
                        GlobalUnlock(stgText.hGlobal);
                        ReleaseStgMedium(&stgText);
                        SetNewBitmap(bmp);
                        return S_OK;
                    }
                }
                GlobalUnlock(stgText.hGlobal);
            }
            ReleaseStgMedium(&stgText);
        }

        MessageBox(g_hwndControl, L"Не удалось распознать формат картинки из браузера.", L"Ошибка", MB_OK | MB_ICONWARNING);
        return S_OK;
    }
};

TitleButton GetTitleButtonAt(int x, int windowWidth) {
    if (x >= windowWidth - BTN_WIDTH) return BTN_CLOSE;
    if (x >= windowWidth - BTN_WIDTH * 2) return BTN_MAXIMIZE;
    if (x >= windowWidth - BTN_WIDTH * 3) return BTN_MINIMIZE;
    return BTN_NONE;
}

LRESULT CALLBACK FrameWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;

    case WM_WINDOWPOSCHANGED: {
        SyncOverlayGeometry();
        break;
    }

    case WM_NCHITTEST: {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        RECT rc;
        GetWindowRect(hwnd, &rc);

        int x = pt.x - rc.left;
        int y = pt.y - rc.top;
        int w = rc.right - rc.left;
        int h = rc.bottom - rc.top;

        if (y < BORDER_THICKNESS && x < BORDER_THICKNESS) return HTTOPLEFT;
        if (y < BORDER_THICKNESS && x >= w - BORDER_THICKNESS) return HTTOPRIGHT;
        if (y >= h - BORDER_THICKNESS && x < BORDER_THICKNESS) return HTBOTTOMLEFT;
        if (y >= h - BORDER_THICKNESS && x >= w - BORDER_THICKNESS) return HTBOTTOMRIGHT;

        if (y < BORDER_THICKNESS) return HTTOP;
        if (y >= h - BORDER_THICKNESS) return HTBOTTOM;
        if (x < BORDER_THICKNESS) return HTLEFT;
        if (x >= w - BORDER_THICKNESS) return HTRIGHT;

        if (y < HEADER_HEIGHT) {
            if (x >= w - BTN_WIDTH * 3) return HTCLIENT;
            return HTCAPTION;
        }

        return HTCLIENT;
    }

    case WM_MOUSEMOVE: {
        int x = GET_X_LPARAM(lParam);
        RECT rc;
        GetClientRect(hwnd, &rc);
        TitleButton btn = GetTitleButtonAt(x, rc.right);
        if (btn != g_hoverBtn) {
            g_hoverBtn = btn;
            InvalidateRect(hwnd, NULL, FALSE);

            TRACKMOUSEEVENT tme = { sizeof(TRACKMOUSEEVENT), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tme);
        }
        break;
    }

    case WM_MOUSELEAVE: {
        g_hoverBtn = BTN_NONE;
        InvalidateRect(hwnd, NULL, FALSE);
        break;
    }

    case WM_LBUTTONUP: {
        int x = GET_X_LPARAM(lParam);
        int y = GET_Y_LPARAM(lParam);
        RECT rc;
        GetClientRect(hwnd, &rc);

        if (y < HEADER_HEIGHT) {
            TitleButton btn = GetTitleButtonAt(x, rc.right);
            if (btn == BTN_CLOSE) {
                DestroyWindow(hwnd);
            }
            else if (btn == BTN_MINIMIZE) {
                ShowWindow(hwnd, SW_MINIMIZE);
                ShowWindow(g_hwndImage, SW_HIDE);
            }
            else if (btn == BTN_MAXIMIZE) {
                if (IsZoomed(hwnd)) ShowWindow(hwnd, SW_RESTORE);
                else ShowWindow(hwnd, SW_MAXIMIZE);
            }
        }
        break;
    }

    case WM_SYSCOMMAND: {
        if ((wParam & 0xFFF0) == SC_RESTORE) {
            ShowWindow(g_hwndImage, SW_SHOWNA);
        }
        return DefWindowProc(hwnd, msg, wParam, lParam);
    }

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);

        RECT rc;
        GetClientRect(hwnd, &rc);
        int w = rc.right - rc.left;
        int h = rc.bottom - rc.top;

        HDC memDC = CreateCompatibleDC(hdc);
        HBITMAP memBmp = CreateCompatibleBitmap(hdc, w, h);
        HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

        Gdiplus::Graphics g(memDC);
        g.SetSmoothingMode(Gdiplus::SmoothingModeHighQuality);

        Gdiplus::SolidBrush frameBrush(Gdiplus::Color(255, 30, 30, 30));
        g.FillRectangle(&frameBrush, 0, 0, w, h);

        if (g_hAppIconSm) {
            DrawIconEx(memDC, 9, 8, g_hAppIconSm, 16, 16, 0, NULL, DI_NORMAL);
        }

        Gdiplus::SolidBrush titleBrush(Gdiplus::Color(190, 190, 190));
        Gdiplus::Font titleFont(L"Segoe UI", 9, Gdiplus::FontStyleRegular, Gdiplus::UnitPoint);
        g.DrawString(L"Art Trace Reference", -1, &titleFont, Gdiplus::PointF(30, 7), &titleBrush);

        int minX = w - BTN_WIDTH * 3;
        int maxX = w - BTN_WIDTH * 2;
        int clsX = w - BTN_WIDTH;

        if (g_hoverBtn == BTN_MINIMIZE) {
            Gdiplus::SolidBrush hoverBrush(Gdiplus::Color(255, 55, 55, 55));
            g.FillRectangle(&hoverBrush, minX, 0, BTN_WIDTH, HEADER_HEIGHT);
        }
        else if (g_hoverBtn == BTN_MAXIMIZE) {
            Gdiplus::SolidBrush hoverBrush(Gdiplus::Color(255, 55, 55, 55));
            g.FillRectangle(&hoverBrush, maxX, 0, BTN_WIDTH, HEADER_HEIGHT);
        }
        else if (g_hoverBtn == BTN_CLOSE) {
            Gdiplus::SolidBrush closeBrush(Gdiplus::Color(255, 232, 17, 35));
            g.FillRectangle(&closeBrush, clsX, 0, BTN_WIDTH, HEADER_HEIGHT);
        }

        Gdiplus::Pen iconPen(Gdiplus::Color(230, 230, 230), 1.2f);
        g.DrawLine(&iconPen, minX + 18, 16, minX + 28, 16);
        g.DrawRectangle(&iconPen, maxX + 18, 11, 10, 10);
        g.DrawLine(&iconPen, clsX + 18, 11, clsX + 28, 21);
        g.DrawLine(&iconPen, clsX + 28, 11, clsX + 18, 21);

        BitBlt(hdc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
        SelectObject(memDC, oldBmp);
        DeleteObject(memBmp);
        DeleteDC(memDC);

        EndPaint(hwnd, &ps);
        break;
    }

    case WM_DESTROY: {
        RevokeDragDrop(hwnd);
        delete g_pOriginalBitmap;
        delete g_pBlurredBitmap;
        PostQuitMessage(0);
        break;
    }

    default:
        return DefWindowProc(hwnd, msg, wParam, lParam);
    }
    return 0;
}

LRESULT CALLBACK ImageWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);

        RECT rc;
        GetClientRect(hwnd, &rc);
        int w = rc.right - rc.left;
        int h = rc.bottom - rc.top;

        if (w > 0 && h > 0) {
            HDC memDC = CreateCompatibleDC(hdc);
            HBITMAP memBmp = CreateCompatibleBitmap(hdc, w, h);
            HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

            Gdiplus::Graphics g(memDC);
            g.SetInterpolationMode(Gdiplus::InterpolationModeNearestNeighbor);

            if (g_pBlurredBitmap) {
                g.DrawImage(g_pBlurredBitmap, 0, 0, w, h);
            }
            else {
                g.Clear(Gdiplus::Color(255, 38, 38, 38));
                Gdiplus::SolidBrush textBrush(Gdiplus::Color(220, 220, 220));
                Gdiplus::Font font(L"Segoe UI", 11, Gdiplus::FontStyleRegular, Gdiplus::UnitPoint);
                Gdiplus::StringFormat fmt;
                fmt.SetAlignment(Gdiplus::StringAlignmentCenter);
                fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);

                Gdiplus::RectF layoutRect(0, 0, (Gdiplus::REAL)w, (Gdiplus::REAL)h);
                g.DrawString(L"Перетащите изображение сюда\nили из браузера на панель", -1, &font, layoutRect, &fmt, &textBrush);
            }

            BitBlt(hdc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
            SelectObject(memDC, oldBmp);
            DeleteObject(memBmp);
            DeleteDC(memDC);
        }

        EndPaint(hwnd, &ps);
        break;
    }

    default:
        return DefWindowProc(hwnd, msg, wParam, lParam);
    }
    return 0;
}

void UpdateControlLabels() {
    wchar_t buf[64];
    wsprintf(buf, L"Непрозрачность: %d%%", g_opacityPercent);
    SetWindowText(g_hLblOpacity, buf);

    wsprintf(buf, L"Размытие: %d%%", g_blurPercent);
    SetWindowText(g_hLblBlur, buf);
}

void ChooseImageDialog(HWND hwnd) {
    wchar_t filename[MAX_PATH] = L"";
    OPENFILENAME ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = L"Изображения (*.png;*.jpg;*.jpeg;*.bmp;*.webp)\0*.png;*.jpg;*.jpeg;*.bmp;*.webp\0Все файлы (*.*)\0*.*\0";
    ofn.lpstrFile = filename;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;

    if (GetOpenFileName(&ofn)) {
        LoadImageFromFile(filename);
    }
}

LRESULT CALLBACK ControlWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        HFONT hFont = (HFONT)GetStockObject(DEFAULT_GUI_FONT);

        g_hBtnOpen = CreateWindow(L"BUTTON", L"📁 Выбрать или перетащить фото...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            20, 12, 260, 34, hwnd, (HMENU)101, NULL, NULL);
        SendMessage(g_hBtnOpen, WM_SETFONT, (WPARAM)hFont, TRUE);

        g_hBtnFlipH = CreateWindow(L"BUTTON", L"⇄ Отразить (X)", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            20, 52, 125, 28, hwnd, (HMENU)102, NULL, NULL);
        SendMessage(g_hBtnFlipH, WM_SETFONT, (WPARAM)hFont, TRUE);

        g_hBtnFlipV = CreateWindow(L"BUTTON", L"⇅ Отразить (Y)", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            155, 52, 125, 28, hwnd, (HMENU)103, NULL, NULL);
        SendMessage(g_hBtnFlipV, WM_SETFONT, (WPARAM)hFont, TRUE);

        ArtDropTarget* pBtnTarget = new ArtDropTarget();
        RegisterDragDrop(g_hBtnOpen, pBtnTarget);
        pBtnTarget->Release();

        g_hLblOpacity = CreateWindow(L"STATIC", L"Непрозрачность: 70%", WS_CHILD | WS_VISIBLE,
            20, 88, 260, 18, hwnd, NULL, NULL, NULL);
        SendMessage(g_hLblOpacity, WM_SETFONT, (WPARAM)hFont, TRUE);

        g_hTrackOpacity = CreateWindow(TRACKBAR_CLASS, L"", WS_CHILD | WS_VISIBLE | TBS_AUTOTICKS,
            15, 106, 270, 28, hwnd, (HMENU)201, NULL, NULL);
        SendMessage(g_hTrackOpacity, TBM_SETRANGE, TRUE, MAKELPARAM(10, 100));
        SendMessage(g_hTrackOpacity, TBM_SETPOS, TRUE, g_opacityPercent);

        g_hLblBlur = CreateWindow(L"STATIC", L"Размытие: 0%", WS_CHILD | WS_VISIBLE,
            20, 138, 260, 18, hwnd, NULL, NULL, NULL);
        SendMessage(g_hLblBlur, WM_SETFONT, (WPARAM)hFont, TRUE);

        g_hTrackBlur = CreateWindow(TRACKBAR_CLASS, L"", WS_CHILD | WS_VISIBLE | TBS_AUTOTICKS,
            15, 156, 270, 28, hwnd, (HMENU)202, NULL, NULL);
        SendMessage(g_hTrackBlur, TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));
        SendMessage(g_hTrackBlur, TBM_SETPOS, TRUE, g_blurPercent);

        HWND hHint = CreateWindow(L"STATIC",
            L"Горячие клавиши (глобально):\n"
            L"• F1 — Скрыть / Показать\n"
            L"• F2 — Скрыть рамку\n"
            L"• F3 / F4 — Отразить по X / Y\n",
            WS_CHILD | WS_VISIBLE,
            20, 192, 260, 85, hwnd, NULL, NULL, NULL);
        SendMessage(hHint, WM_SETFONT, (WPARAM)hFont, TRUE);

        RegisterHotKey(hwnd, HOTKEY_PANIC, 0, VK_F1);
        RegisterHotKey(hwnd, HOTKEY_GHOST, 0, VK_F2);
        RegisterHotKey(hwnd, HOTKEY_FLIP_H, 0, VK_F3);
        RegisterHotKey(hwnd, HOTKEY_FLIP_V, 0, VK_F4);

        UpdateControlLabels();
        break;
    }

    case WM_HOTKEY: {
        switch (wParam) {
        case HOTKEY_PANIC:
            TogglePanic();
            break;
        case HOTKEY_GHOST:
            ToggleGhost();
            break;
        case HOTKEY_FLIP_H:
            FlipImage(true);
            break;
        case HOTKEY_FLIP_V:
            FlipImage(false);
            break;
        }
        break;
    }

    case WM_COMMAND: {
        switch (LOWORD(wParam)) {
        case 101:
            ChooseImageDialog(hwnd);
            break;
        case 102:
            FlipImage(true);
            break;
        case 103:
            FlipImage(false);
            break;
        }
        break;
    }

    case WM_HSCROLL: {
        if ((HWND)lParam == g_hTrackOpacity) {
            g_opacityPercent = (int)SendMessage(g_hTrackOpacity, TBM_GETPOS, 0, 0);
            SetOverlayOpacity(g_opacityPercent);
            UpdateControlLabels();
        }
        else if ((HWND)lParam == g_hTrackBlur) {
            g_blurPercent = (int)SendMessage(g_hTrackBlur, TBM_GETPOS, 0, 0);
            UpdateBlurEffect();
            UpdateControlLabels();
            InvalidateRect(g_hwndImage, NULL, FALSE);
        }
        break;
    }

    case WM_DESTROY: {
        UnregisterHotKey(hwnd, HOTKEY_PANIC);
        UnregisterHotKey(hwnd, HOTKEY_GHOST);
        UnregisterHotKey(hwnd, HOTKEY_FLIP_H);
        UnregisterHotKey(hwnd, HOTKEY_FLIP_V);

        RevokeDragDrop(g_hBtnOpen);
        RevokeDragDrop(hwnd);
        PostQuitMessage(0);
        break;
    }

    default:
        return DefWindowProc(hwnd, msg, wParam, lParam);
    }
    return 0;
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow) {
    OleInitialize(NULL);

    INITCOMMONCONTROLSEX icex = { sizeof(INITCOMMONCONTROLSEX), ICC_BAR_CLASSES };
    InitCommonControlsEx(&icex);

    Gdiplus::GdiplusStartupInput gdiplusStartupInput;
    Gdiplus::GdiplusStartup(&g_gdiplusToken, &gdiplusStartupInput, NULL);

    g_hAppIconSm = (HICON)LoadImage(hInstance, MAKEINTRESOURCE(101), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR);
    if (!g_hAppIconSm) g_hAppIconSm = (HICON)LoadImage(hInstance, MAKEINTRESOURCE(1), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR);

    g_hAppIcon = (HICON)LoadImage(hInstance, MAKEINTRESOURCE(101), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR);
    if (!g_hAppIcon) g_hAppIcon = (HICON)LoadImage(hInstance, MAKEINTRESOURCE(1), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR);

    WNDCLASS wcFrame = {};
    wcFrame.style = CS_HREDRAW | CS_VREDRAW;
    wcFrame.lpfnWndProc = FrameWndProc;
    wcFrame.hInstance = hInstance;
    wcFrame.lpszClassName = L"ArtTraceFrameClass";
    wcFrame.hCursor = LoadCursor(NULL, IDC_ARROW);
    wcFrame.hIcon = g_hAppIcon;
    RegisterClass(&wcFrame);

    WNDCLASS wcImage = {};
    wcImage.style = CS_HREDRAW | CS_VREDRAW;
    wcImage.lpfnWndProc = ImageWndProc;
    wcImage.hInstance = hInstance;
    wcImage.lpszClassName = L"ArtTraceImageClass";
    wcImage.hCursor = LoadCursor(NULL, IDC_ARROW);
    RegisterClass(&wcImage);

    WNDCLASS wcControl = {};
    wcControl.lpfnWndProc = ControlWndProc;
    wcControl.hInstance = hInstance;
    wcControl.lpszClassName = L"ArtTraceControlClass";
    wcControl.hCursor = LoadCursor(NULL, IDC_ARROW);
    wcControl.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wcControl.hIcon = g_hAppIcon;
    RegisterClass(&wcControl);

    g_hwndFrame = CreateWindowEx(
        WS_EX_TOPMOST,
        L"ArtTraceFrameClass",
        L"Art Trace Overlay",
        WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN,
        150, 150, 500, 400,
        NULL, NULL, hInstance, NULL
    );

    ArtDropTarget* pFrameTarget = new ArtDropTarget();
    RegisterDragDrop(g_hwndFrame, pFrameTarget);
    pFrameTarget->Release();

    g_hwndImage = CreateWindowEx(
        WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        L"ArtTraceImageClass",
        NULL,
        WS_POPUP | WS_VISIBLE,
        156, 182, 488, 362,
        NULL, NULL, hInstance, NULL
    );

    SetOverlayOpacity(g_opacityPercent);
    SyncOverlayGeometry();

    g_hwndControl = CreateWindowEx(
        WS_EX_TOPMOST,
        L"ArtTraceControlClass",
        L"Art Trace Controls",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_VISIBLE,
        700, 150, 315, 325,
        NULL, NULL, hInstance, NULL
    );

    if (g_hAppIconSm) SendMessage(g_hwndControl, WM_SETICON, ICON_SMALL, (LPARAM)g_hAppIconSm);
    if (g_hAppIcon)   SendMessage(g_hwndControl, WM_SETICON, ICON_BIG, (LPARAM)g_hAppIcon);

    ArtDropTarget* pControlTarget = new ArtDropTarget();
    RegisterDragDrop(g_hwndControl, pControlTarget);
    pControlTarget->Release();

    ShowWindow(g_hwndFrame, nCmdShow);
    UpdateWindow(g_hwndFrame);
    ShowWindow(g_hwndControl, nCmdShow);
    UpdateWindow(g_hwndControl);

    MSG msg = {};
    while (GetMessage(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    Gdiplus::GdiplusShutdown(g_gdiplusToken);
    OleUninitialize();
    return 0;
}
