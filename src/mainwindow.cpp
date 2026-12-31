// mainwindow.cpp — Win32 原生主窗口实现（无 Qt 依赖）

#include "mainwindow.h"
#include "compressor.h"

#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <gdiplus.h>

#include <cwchar>
#include <cwctype>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace gp = Gdiplus;

namespace {

enum {
    IDC_DROPZONE = 1001,
    IDC_CHOOSE = 1002,
    IDC_MODE_COMPRESS = 1003,
    IDC_MODE_DECOMPRESS = 1004,
    IDC_START = 1005,
    IDC_PROGRESS = 1006,
    IDC_LOG = 1007,
    IDC_STATS = 1008,
    IDC_FILEINFO = 1009,
    IDC_ENCRYPT_CHECK = 1010,
    IDC_KEY_EDIT = 1011,
    IDM_GEN_KEY = 2001,
    IDM_COPY_KEY = 2002,
    IDM_CLEAR_KEY = 2003,
    IDM_ASSOC_HZIP = 2004,
    IDM_UNASSOC_HZIP = 2005
};

// ---- Material Design 3 dark theme palette (all hex hardcoded) ----
const gp::Color kColorBg(255, 0x1C, 0x1B, 0x1F);          // window / lowest surface
const gp::Color kColorCard(255, 0x2B, 0x29, 0x30);        // card / tonal surface
const gp::Color kColorPrimary(255, 0xA8, 0xC7, 0xFA);     // primary
const gp::Color kColorOnPrimary(255, 0x06, 0x2B, 0x54);   // text on primary
const gp::Color kColorText(255, 0xE6, 0xE1, 0xE5);        // body text
const gp::Color kColorTextSecondary(255, 0xCA, 0xC4, 0xD0); // secondary text
const gp::Color kColorOutline(255, 0x79, 0x74, 0x7F);     // input / outlined border
const gp::Color kStateHover(20, 0xFF, 0xFF, 0xFF);        // 8% white state layer
const gp::Color kStatePressed(30, 0xFF, 0xFF, 0xFF);      // 12% white state layer

// UTF-8 -> 宽字符（用于把核心模块的中文错误信息显示到 UI）
std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return L"(无法解码的消息)";
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &w[0], n);
    return w;
}

std::wstring fileNameOf(const std::wstring& p) {
    size_t pos = p.find_last_of(L"\\/");
    return pos == std::wstring::npos ? p : p.substr(pos + 1);
}

std::wstring defaultOutputPath(const std::wstring& in, const wchar_t* newExt) {
    std::wstring out = in;
    size_t dot = out.find_last_of(L'.');
    size_t slash = out.find_last_of(L"\\/");
    if (dot != std::wstring::npos && (slash == std::wstring::npos || dot > slash)) {
        out = out.substr(0, dot);
    }
    out += newExt;
    return out;
}

// ---- Material / Google 风格自绘控件 ----

int propInt(HWND h, const wchar_t* name) {
    return static_cast<int>(reinterpret_cast<INT_PTR>(GetPropW(h, name)));
}
void setPropInt(HWND h, const wchar_t* name, int v) {
    SetPropW(h, name, reinterpret_cast<HANDLE>(static_cast<INT_PTR>(v)));
}

void addRoundRect(gp::GraphicsPath& path, float x, float y, float w, float h, float r) {
    if (r > w / 2.0f) r = w / 2.0f;
    if (r > h / 2.0f) r = h / 2.0f;
    if (r < 0.0f) r = 0.0f;
    float d = r * 2.0f;
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

// Fill a plain rectangle through a GraphicsPath (keeps all fills on the GDI+ path API).
void fillRectPath(gp::Graphics& g, float x, float y, float w, float h, const gp::Color& c) {
    gp::GraphicsPath p;
    p.AddRectangle(gp::RectF(x, y, w, h));
    gp::SolidBrush b(c);
    g.FillPath(&b, &p);
}

HCURSOR handCursor() {
    return LoadCursorW(nullptr, MAKEINTRESOURCEW(32649)); // IDC_HAND
}

// 通用胶囊按钮：0=主操作 FilledButton，1=描边次级按钮，2=模式分段按钮(active 为主色)
void paintHzipButton(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rc;
    GetClientRect(hwnd, &rc);
    int w = rc.right, h = rc.bottom;
    wchar_t text[128] = { 0 };
    GetWindowTextW(hwnd, text, 128);

    int style = propInt(hwnd, L"hzstyle");
    bool hover = propInt(hwnd, L"hzhover") != 0;
    bool press = propInt(hwnd, L"hzpress") != 0;
    bool active = propInt(hwnd, L"hzactive") != 0;

    gp::Graphics g(dc);
    g.SetSmoothingMode(gp::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(gp::TextRenderingHintAntiAlias);
    g.SetPixelOffsetMode(gp::PixelOffsetModeHighQuality);

    float fw = static_cast<float>(w), fh = static_cast<float>(h);

    // 控件所在卡片底色（深色表面），避免圆角外露底
    fillRectPath(g, 0.0f, 0.0f, fw, fh, kColorCard);

    // 药丸形：圆角半径 = 按钮高度的一半
    gp::GraphicsPath pill;
    addRoundRect(pill, 0.0f, 0.0f, fw, fh, fh / 2.0f);

    bool filled = (style == 0) || (style == 2 && active);
    gp::Color fg = kColorText;
    if (filled) fg = kColorOnPrimary;
    else if (style == 2) fg = kColorTextSecondary;

    gp::SolidBrush baseBrush(filled ? kColorPrimary : kColorCard);
    g.FillPath(&baseBrush, &pill);

    // Material 3 state layer：hover 8% (alpha 20)，pressed 12% (alpha 30)
    if (hover || press) {
        gp::SolidBrush layer(press ? kStatePressed : kStateHover);
        g.FillPath(&layer, &pill);
    }

    // 非填充按钮使用 1px 描边
    if (!filled) {
        gp::Pen outline(kColorOutline, 1.0f);
        g.DrawPath(&outline, &pill);
    }

    gp::Font font(L"Microsoft YaHei UI", 12.0f, gp::FontStyleBold, gp::UnitPixel);
    gp::SolidBrush fgBrush(fg);
    gp::StringFormat fmt;
    fmt.SetAlignment(gp::StringAlignmentCenter);
    fmt.SetLineAlignment(gp::StringAlignmentCenter);
    g.DrawString(text, -1, &font, gp::RectF(0.0f, 0.0f, fw, fh), &fmt, &fgBrush);

    EndPaint(hwnd, &ps);
}

LRESULT CALLBACK hzipButtonProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            SetCursor(handCursor());
            return TRUE;
        }
        break;
    case WM_MOUSEMOVE:
        if (!propInt(hwnd, L"hzhover")) {
            setPropInt(hwnd, L"hzhover", 1);
            TRACKMOUSEEVENT tme;
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hwnd;
            tme.dwHoverTime = 0;
            TrackMouseEvent(&tme);
            InvalidateRect(hwnd, nullptr, TRUE);
        }
        break;
    case WM_MOUSELEAVE:
        setPropInt(hwnd, L"hzhover", 0);
        InvalidateRect(hwnd, nullptr, TRUE);
        break;
    case WM_LBUTTONDOWN:
        setPropInt(hwnd, L"hzpress", 1);
        SetCapture(hwnd);
        InvalidateRect(hwnd, nullptr, TRUE);
        return 0;
    case WM_LBUTTONUP: {
        int press = propInt(hwnd, L"hzpress");
        setPropInt(hwnd, L"hzpress", 0);
        if (GetCapture() == hwnd) ReleaseCapture();
        POINT pt;
        GetCursorPos(&pt);
        ScreenToClient(hwnd, &pt);
        RECT rc;
        GetClientRect(hwnd, &rc);
        if (press && PtInRect(&rc, pt)) {
            HWND parent = GetParent(hwnd);
            int id = GetDlgCtrlID(hwnd);
            SendMessageW(parent, WM_COMMAND, MAKEWPARAM(id, BN_CLICKED), reinterpret_cast<LPARAM>(hwnd));
        }
        InvalidateRect(hwnd, nullptr, TRUE);
        return 0;
    }
    case WM_KEYDOWN:
        if (wp == VK_SPACE || wp == VK_RETURN) {
            HWND parent = GetParent(hwnd);
            int id = GetDlgCtrlID(hwnd);
            SendMessageW(parent, WM_COMMAND, MAKEWPARAM(id, BN_CLICKED), reinterpret_cast<LPARAM>(hwnd));
            return 0;
        }
        break;
    case WM_PAINT:
        paintHzipButton(hwnd);
        return 0;
    case WM_NCDESTROY:
        RemovePropW(hwnd, L"hzstyle");
        RemovePropW(hwnd, L"hzhover");
        RemovePropW(hwnd, L"hzpress");
        RemovePropW(hwnd, L"hzactive");
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// 自绘复选框（同时支持 BM_GETCHECK / BM_SETCHECK）
void paintHzipCheck(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rc;
    GetClientRect(hwnd, &rc);
    int w = rc.right, h = rc.bottom;
    wchar_t text[256] = { 0 };
    GetWindowTextW(hwnd, text, 256);
    bool checked = propInt(hwnd, L"hzchecked") != 0;
    bool hover = propInt(hwnd, L"hzhover") != 0;
    bool press = propInt(hwnd, L"hzpress") != 0;

    gp::Graphics g(dc);
    g.SetSmoothingMode(gp::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(gp::TextRenderingHintAntiAlias);
    fillRectPath(g, 0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h), kColorCard);

    float box = 20.0f;
    float x = 2.0f;
    float y = (h - box) / 2.0f;

    // state layer 圆角底（hover 8% / pressed 12% 白）
    if (hover || press) {
        gp::GraphicsPath sl;
        addRoundRect(sl, x - 4.0f, y - 4.0f, box + 8.0f, box + 8.0f, 8.0f);
        gp::SolidBrush layer(press ? kStatePressed : kStateHover);
        g.FillPath(&layer, &sl);
    }

    gp::GraphicsPath path;
    addRoundRect(path, x, y, box, box, 4.0f);

    if (checked) {
        gp::SolidBrush b(kColorPrimary);
        g.FillPath(&b, &path);
        gp::Pen p(kColorOnPrimary, 2.0f);
        p.SetStartCap(gp::LineCapRound);
        p.SetEndCap(gp::LineCapRound);
        p.SetLineJoin(gp::LineJoinRound);
        g.DrawLine(&p, x + box * 0.24f, y + box * 0.52f, x + box * 0.44f, y + box * 0.72f);
        g.DrawLine(&p, x + box * 0.44f, y + box * 0.72f, x + box * 0.78f, y + box * 0.28f);
    } else {
        gp::Pen p(kColorOutline, 1.6f);
        g.DrawPath(&p, &path);
    }

    gp::Font font(L"Microsoft YaHei UI", 12.0f, gp::FontStyleRegular, gp::UnitPixel);
    gp::SolidBrush tb(kColorText);
    gp::StringFormat fmt;
    fmt.SetAlignment(gp::StringAlignmentNear);
    fmt.SetLineAlignment(gp::StringAlignmentCenter);
    g.DrawString(text, -1, &font, gp::RectF(x + box + 10.0f, 0.0f, w - (x + box + 10.0f), static_cast<float>(h)), &fmt, &tb);

    EndPaint(hwnd, &ps);
}

LRESULT CALLBACK hzipCheckProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case BM_GETCHECK:
        return propInt(hwnd, L"hzchecked") ? BST_CHECKED : BST_UNCHECKED;
    case BM_SETCHECK:
        setPropInt(hwnd, L"hzchecked", (wp == BST_CHECKED) ? 1 : 0);
        InvalidateRect(hwnd, nullptr, TRUE);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            SetCursor(handCursor());
            return TRUE;
        }
        break;
    case WM_MOUSEMOVE:
        if (!propInt(hwnd, L"hzhover")) {
            setPropInt(hwnd, L"hzhover", 1);
            TRACKMOUSEEVENT tme;
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hwnd;
            tme.dwHoverTime = 0;
            TrackMouseEvent(&tme);
            InvalidateRect(hwnd, nullptr, TRUE);
        }
        break;
    case WM_MOUSELEAVE:
        setPropInt(hwnd, L"hzhover", 0);
        setPropInt(hwnd, L"hzpress", 0);
        InvalidateRect(hwnd, nullptr, TRUE);
        break;
    case WM_LBUTTONDOWN:
        setPropInt(hwnd, L"hzpress", 1);
        SetCapture(hwnd);
        InvalidateRect(hwnd, nullptr, TRUE);
        return 0;
    case WM_LBUTTONUP: {
        setPropInt(hwnd, L"hzpress", 0);
        if (GetCapture() == hwnd) ReleaseCapture();
        setPropInt(hwnd, L"hzchecked", propInt(hwnd, L"hzchecked") ? 0 : 1);
        InvalidateRect(hwnd, nullptr, TRUE);
        HWND parent = GetParent(hwnd);
        int id = GetDlgCtrlID(hwnd);
        SendMessageW(parent, WM_COMMAND, MAKEWPARAM(id, BN_CLICKED), reinterpret_cast<LPARAM>(hwnd));
        return 0;
    }
    case WM_PAINT:
        paintHzipCheck(hwnd);
        return 0;
    case WM_NCDESTROY:
        RemovePropW(hwnd, L"hzchecked");
        RemovePropW(hwnd, L"hzhover");
        RemovePropW(hwnd, L"hzpress");
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// 自绘圆角进度条（支持 PBM_SETPOS / PBM_SETRANGE32）
void paintHzipProgress(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rc;
    GetClientRect(hwnd, &rc);
    int w = rc.right, h = rc.bottom;
    int pos = propInt(hwnd, L"hzpos");
    if (pos < 0) pos = 0;
    if (pos > 100) pos = 100;

    gp::Graphics g(dc);
    g.SetSmoothingMode(gp::SmoothingModeAntiAlias);
    fillRectPath(g, 0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h), kColorCard);

    float radius = h / 2.0f;
    gp::GraphicsPath track;
    addRoundRect(track, 0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h), radius);
    gp::SolidBrush trackBrush(kColorBg);
    g.FillPath(&trackBrush, &track);

    if (pos > 0 && w > 0) {
        float fillW = static_cast<float>(w) * pos / 100.0f;
        if (fillW < static_cast<float>(h)) fillW = static_cast<float>(h);
        float fr = h / 2.0f;
        if (fr > fillW / 2.0f) fr = fillW / 2.0f;
        gp::GraphicsPath fill;
        addRoundRect(fill, 0.0f, 0.0f, fillW, static_cast<float>(h), fr);
        gp::SolidBrush fillBrush(kColorPrimary);
        g.FillPath(&fillBrush, &fill);
    }
    EndPaint(hwnd, &ps);
}

LRESULT CALLBACK hzipProgressProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case PBM_SETRANGE32:
        return 0;
    case PBM_SETPOS:
        setPropInt(hwnd, L"hzpos", static_cast<int>(wp));
        InvalidateRect(hwnd, nullptr, TRUE);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        paintHzipProgress(hwnd);
        return 0;
    case WM_NCDESTROY:
        RemovePropW(hwnd, L"hzpos");
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// 自绘拖放区
void paintDropZone(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rc;
    GetClientRect(hwnd, &rc);
    float w = static_cast<float>(rc.right), h = static_cast<float>(rc.bottom);

    gp::Graphics g(dc);
    g.SetSmoothingMode(gp::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(gp::TextRenderingHintAntiAlias);
    fillRectPath(g, 0.0f, 0.0f, w, h, kColorCard);

    float pad = 3.0f;
    gp::GraphicsPath path;
    addRoundRect(path, pad, pad, w - 2 * pad, h - 2 * pad, 16.0f);
    gp::SolidBrush bg(kColorBg);
    g.FillPath(&bg, &path);
    gp::Pen border(kColorOutline, 1.0f);
    border.SetDashStyle(gp::DashStyleDash);
    g.DrawPath(&border, &path);

    float cx = w / 2.0f;
    float cy = h * 0.30f;
    float cr = (h < 150.0f) ? 22.0f : 26.0f;
    gp::SolidBrush circle(kColorPrimary);
    g.FillEllipse(&circle, cx - cr, cy - cr, cr * 2.0f, cr * 2.0f);
    gp::Pen arrow(kColorOnPrimary, 3.0f);
    arrow.SetStartCap(gp::LineCapRound);
    arrow.SetEndCap(gp::LineCapRound);
    g.DrawLine(&arrow, cx, cy - cr * 0.45f, cx, cy + cr * 0.25f);
    g.DrawLine(&arrow, cx - cr * 0.35f, cy + cr * 0.02f, cx, cy + cr * 0.32f);
    g.DrawLine(&arrow, cx + cr * 0.35f, cy + cr * 0.02f, cx, cy + cr * 0.32f);

    gp::StringFormat center;
    center.SetAlignment(gp::StringAlignmentCenter);
    center.SetLineAlignment(gp::StringAlignmentCenter);
    gp::Font titleFont(L"Microsoft YaHei UI", 14.0f, gp::FontStyleBold, gp::UnitPixel);
    gp::SolidBrush dark(kColorText);
    g.DrawString(L"拖放文件到这里", -1, &titleFont, gp::RectF(0.0f, h * 0.50f, w, 30.0f), &center, &dark);
    gp::Font subFont(L"Microsoft YaHei UI", 12.0f, gp::FontStyleRegular, gp::UnitPixel);
    gp::SolidBrush gray(kColorTextSecondary);
    g.DrawString(L"或点击下方按钮选择文件", -1, &subFont, gp::RectF(0.0f, h * 0.68f, w, 24.0f), &center, &gray);

    EndPaint(hwnd, &ps);
}

LRESULT CALLBACK hzipDropZoneProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        paintDropZone(hwnd);
        return 0;
    case WM_DROPFILES: {
        HDROP hd = reinterpret_cast<HDROP>(wp);
        wchar_t path[MAX_PATH * 2] = { 0 };
        if (DragQueryFileW(hd, 0, path, MAX_PATH * 2) > 0) {
            SendMessageW(GetParent(hwnd), WM_APP + 1, 0, reinterpret_cast<LPARAM>(path));
        }
        DragFinish(hd);
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void registerModernClasses(HINSTANCE hinst) {
    static bool done = false;
    if (done) return;
    done = true;
    WNDCLASSEXW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;

    wc.lpfnWndProc = hzipButtonProc;
    wc.hCursor = handCursor();
    wc.lpszClassName = L"HzipButton";
    RegisterClassExW(&wc);

    wc.lpfnWndProc = hzipCheckProc;
    wc.hCursor = handCursor();
    wc.lpszClassName = L"HzipCheck";
    RegisterClassExW(&wc);

    wc.lpfnWndProc = hzipProgressProc;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"HzipProgress";
    RegisterClassExW(&wc);

    wc.lpfnWndProc = hzipDropZoneProc;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"HzipDropZone";
    RegisterClassExW(&wc);
}

// 注册表辅助：写入 HKCU 下的 REG_SZ 值
bool regSetString(HKEY root, const wchar_t* subKey, const wchar_t* valueName, const std::wstring& value) {
    HKEY hKey = nullptr;
    LONG rc = RegCreateKeyExW(root, subKey, 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr);
    if (rc != ERROR_SUCCESS) return false;
    DWORD bytes = static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t));
    rc = RegSetValueExW(hKey, valueName, 0, REG_SZ,
        reinterpret_cast<const BYTE*>(value.c_str()), bytes);
    RegCloseKey(hKey);
    return rc == ERROR_SUCCESS;
}

// ---- “转换完成”大框（自绘模态窗口，无资源文件依赖）----
LRESULT CALLBACK doneBoxProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        HWND btn = CreateWindowExW(0, L"HzipButton", L"好的",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 140, 44,
            hwnd, reinterpret_cast<HMENU>(IDOK), nullptr, nullptr);
        SetFocus(btn);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_SIZE: {
        HWND btn = GetDlgItem(hwnd, IDOK);
        if (btn) {
            RECT rc;
            GetClientRect(hwnd, &rc);
            MoveWindow(btn, (rc.right - 140) / 2, rc.bottom - 60, 140, 44, TRUE);
        }
        InvalidateRect(hwnd, nullptr, TRUE);
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        int w = rc.right, h = rc.bottom;
        {
            gp::Graphics g(dc);
            g.SetSmoothingMode(gp::SmoothingModeAntiAlias);
            g.SetTextRenderingHint(gp::TextRenderingHintAntiAlias);
            fillRectPath(g, 0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h), kColorCard);

            float cx = w / 2.0f;
            float cy = 64.0f;
            float r = 32.0f;
            if (h < 220) { cy = h * 0.26f; r = 24.0f; }
            gp::SolidBrush blue(kColorPrimary);
            g.FillEllipse(&blue, cx - r, cy - r, r * 2.0f, r * 2.0f);
            gp::Pen check(kColorOnPrimary, 5.0f);
            check.SetStartCap(gp::LineCapRound);
            check.SetEndCap(gp::LineCapRound);
            check.SetLineJoin(gp::LineJoinRound);
            g.DrawLine(&check, cx - r * 0.42f, cy + 0.02f * r, cx - r * 0.10f, cy + r * 0.32f);
            g.DrawLine(&check, cx - r * 0.10f, cy + r * 0.32f, cx + r * 0.46f, cy - r * 0.34f);

            gp::StringFormat center;
            center.SetAlignment(gp::StringAlignmentCenter);
            center.SetLineAlignment(gp::StringAlignmentCenter);
            gp::Font titleFont(L"Microsoft YaHei UI", 14.0f, gp::FontStyleBold, gp::UnitPixel);
            gp::SolidBrush dark(kColorText);
            g.DrawString(L"转换完成", -1, &titleFont, gp::RectF(0.0f, 108.0f, static_cast<float>(w), 40.0f), &center, &dark);
            gp::Font subFont(L"Microsoft YaHei UI", 12.0f, gp::FontStyleRegular, gp::UnitPixel);
            gp::SolidBrush gray(kColorTextSecondary);
            g.DrawString(L"文件已成功生成", -1, &subFont, gp::RectF(0.0f, 148.0f, static_cast<float>(w), 24.0f), &center, &gray);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) {
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    case WM_COMMAND:
        if (LOWORD(wp) == IDOK || LOWORD(wp) == IDCANCEL) {
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void showDoneBox(HWND owner, HINSTANCE hinst) {
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc = { 0 };
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = doneBoxProc;
        wc.hInstance = hinst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = reinterpret_cast<HICON>(LoadImageW(hinst, MAKEINTRESOURCEW(1), IMAGE_ICON,
            GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0));
        wc.hIconSm = reinterpret_cast<HICON>(LoadImageW(hinst, MAKEINTRESOURCEW(1), IMAGE_ICON,
            GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
        wc.hbrBackground = nullptr;
        wc.lpszClassName = L"hzipDoneBoxClass";
        RegisterClassExW(&wc);
        registered = true;
    }

    const int DW = 440, DH = 300;
    RECT rc;
    GetWindowRect(owner, &rc);
    int x = (rc.left + rc.right - DW) / 2;
    int y = (rc.top + rc.bottom - DH) / 2;

    EnableWindow(owner, FALSE);
    HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_TOPMOST, L"hzipDoneBoxClass",
        L"转换完成", WS_POPUP | WS_CAPTION | WS_SYSMENU, x, y, DW, DH,
        owner, nullptr, hinst, nullptr);
    if (!dlg) {
        EnableWindow(owner, TRUE);
        return;
    }
    {
        RECT cr;
        GetClientRect(dlg, &cr);
        HWND btn = GetDlgItem(dlg, IDOK);
        if (btn) MoveWindow(btn, (cr.right - 140) / 2, cr.bottom - 60, 140, 44, TRUE);
    }
    ShowWindow(dlg, SW_SHOW);
    UpdateWindow(dlg);
    {
        HICON icBig = reinterpret_cast<HICON>(LoadImageW(hinst, MAKEINTRESOURCEW(1), IMAGE_ICON,
            GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0));
        HICON icSmall = reinterpret_cast<HICON>(LoadImageW(hinst, MAKEINTRESOURCEW(1), IMAGE_ICON,
            GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
        if (icBig) SendMessageW(dlg, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(icBig));
        if (icSmall) SendMessageW(dlg, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(icSmall));
    }

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsWindow(dlg)) break;
        if (IsDialogMessageW(dlg, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
}

} // namespace

MainWindow::~MainWindow() {
    if (font_) DeleteObject(font_);
    if (cardBrush_) DeleteObject(cardBrush_);
    if (keyBrush_) DeleteObject(keyBrush_);
    if (statsBrush_) DeleteObject(statsBrush_);
    if (iconBig_) DestroyIcon(iconBig_);
    if (iconSmall_) DestroyIcon(iconSmall_);
    if (gdiplusReady_) Gdiplus::GdiplusShutdown(gdiplusToken_);
}

bool MainWindow::create(HINSTANCE hInstance, int nCmdShow) {
    hInst_ = hInstance;

    Gdiplus::GdiplusStartupInput gdiplusInput;
    if (Gdiplus::GdiplusStartup(&gdiplusToken_, &gdiplusInput, nullptr) == Gdiplus::Ok) {
        gdiplusReady_ = true;
    } else {
        MessageBoxW(nullptr, L"GDI+ 初始化失败", L"错误", MB_ICONERROR);
        return false;
    }
    registerModernClasses(hInstance);

    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);

    iconBig_ = reinterpret_cast<HICON>(LoadImageW(hInstance, MAKEINTRESOURCEW(1), IMAGE_ICON,
        GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0));
    iconSmall_ = reinterpret_cast<HICON>(LoadImageW(hInstance, MAKEINTRESOURCEW(1), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));

    WNDCLASSEXW wc = { 0 };
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = sWndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = iconBig_;
    wc.hIconSm = iconSmall_;
    wc.hbrBackground = nullptr; // 自绘背景
    wc.lpszClassName = L"hzipMainWindowClass";
    if (!RegisterClassExW(&wc)) return false;

    hwnd_ = CreateWindowExW(
        WS_EX_ACCEPTFILES | WS_EX_COMPOSITED,
        L"hzipMainWindowClass",
        L"hzip — 汉字笔画结构压缩",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, 980, 660,
        nullptr, nullptr, hInstance, this);
    if (!hwnd_) return false;

    // 顶部菜单：密钥
    HMENU keyMenu = CreatePopupMenu();
    AppendMenuW(keyMenu, MF_STRING, IDM_GEN_KEY, L"生成密钥(&G)");
    AppendMenuW(keyMenu, MF_STRING, IDM_COPY_KEY, L"复制密钥(&C)");
    AppendMenuW(keyMenu, MF_STRING, IDM_CLEAR_KEY, L"清空密钥(&L)");
    HMENU menuBar = CreateMenu();
    AppendMenuW(menuBar, MF_POPUP, reinterpret_cast<UINT_PTR>(keyMenu), L"密钥(&K)");

    HMENU toolMenu = CreatePopupMenu();
    AppendMenuW(toolMenu, MF_STRING, IDM_ASSOC_HZIP, L"关联 .hzip 文件(&A)");
    AppendMenuW(toolMenu, MF_STRING, IDM_UNASSOC_HZIP, L"解除 .hzip 关联(&U)");
    AppendMenuW(menuBar, MF_POPUP, reinterpret_cast<UINT_PTR>(toolMenu), L"工具(&T)");
    SetMenu(hwnd_, menuBar);
    DrawMenuBar(hwnd_);
    {
        RECT rc;
        GetClientRect(hwnd_, &rc);
        layout(rc.right, rc.bottom);
    }

    DragAcceptFiles(hwnd_, TRUE);
    ShowWindow(hwnd_, nCmdShow);
    UpdateWindow(hwnd_);
    return true;
}

int MainWindow::run() {
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}

LRESULT CALLBACK MainWindow::sWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    MainWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        CREATESTRUCTW* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = static_cast<MainWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->handleMessage(hwnd, msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT MainWindow::handleMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE:
        onCreate(hwnd);
        return 0;
    case WM_SIZE:
        onSize(LOWORD(lp), HIWORD(lp));
        return 0;
    case WM_COMMAND: {
        int id = LOWORD(wp);
        int code = HIWORD(wp);
        if (id == IDC_KEY_EDIT && (code == EN_SETFOCUS || code == EN_KILLFOCUS)) {
            // 输入框聚焦/失焦时重绘 1px 描边（普通 #79747F，聚焦 #A8C7FA）
            InvalidateRect(hwnd_, nullptr, TRUE);
            return 0;
        }
        onCommand(id);
        return 0;
    }
    case WM_DROPFILES:
        onDrop(reinterpret_cast<HDROP>(wp));
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO* m = reinterpret_cast<MINMAXINFO*>(lp);
        m->ptMinTrackSize.x = 840;
        m->ptMinTrackSize.y = 600;
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        paintMain(dc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_CTLCOLORSTATIC: {
        HDC dc = reinterpret_cast<HDC>(wp);
        HWND child = reinterpret_cast<HWND>(lp);
        SetBkMode(dc, TRANSPARENT);
        if (child == statsLabel_) {
            SetTextColor(dc, RGB(0xE6, 0xE1, 0xE5));
            return reinterpret_cast<LRESULT>(statsBrush_);
        }
        if (child == fileInfo_ || child == logView_) {
            SetTextColor(dc, RGB(0xE6, 0xE1, 0xE5));
            return reinterpret_cast<LRESULT>(statsBrush_);
        }
        SetTextColor(dc, RGB(0xCA, 0xC4, 0xD0));
        return reinterpret_cast<LRESULT>(cardBrush_);
    }
    case WM_CTLCOLOREDIT: {
        HDC dc = reinterpret_cast<HDC>(wp);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(0xE6, 0xE1, 0xE5));
        return reinterpret_cast<LRESULT>(keyBrush_);
    }
    case WM_APP + 1:
        setInputFile(std::wstring(reinterpret_cast<const wchar_t*>(lp)));
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void MainWindow::onCreate(HWND hwnd) {
    hwnd_ = hwnd;

    if (iconBig_) SendMessageW(hwnd_, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(iconBig_));
    if (iconSmall_) SendMessageW(hwnd_, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(iconSmall_));

    HDC dc = GetDC(hwnd);
    int dpiY = GetDeviceCaps(dc, LOGPIXELSY);
    ReleaseDC(hwnd, dc);
    font_ = CreateFontW(-MulDiv(9, dpiY, 72), 0, 0, 0, FW_NORMAL,
        0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");

    cardBrush_ = CreateSolidBrush(RGB(0x2B, 0x29, 0x30));   // #2B2930 card
    keyBrush_ = CreateSolidBrush(RGB(0x1C, 0x1B, 0x1F));    // #1C1B1F input field
    statsBrush_ = CreateSolidBrush(RGB(0x1C, 0x1B, 0x1F));  // #1C1B1F stats/field surface

    // 左侧
    dropZone_ = CreateWindowExW(WS_EX_ACCEPTFILES, L"HzipDropZone", L"",
        WS_CHILD | WS_VISIBLE,
        0, 0, 0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_DROPZONE)), hInst_, nullptr);
    DragAcceptFiles(dropZone_, TRUE);

    chooseBtn_ = CreateWindowExW(0, L"HzipButton", L"选择文件",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP,
        0, 0, 0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CHOOSE)), hInst_, nullptr);
    setPropInt(chooseBtn_, L"hzstyle", 1);

    fileInfoTitle_ = CreateWindowExW(0, L"STATIC", L"文件信息",
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        0, 0, 0, 0, hwnd_, nullptr, hInst_, nullptr);
    fileInfo_ = CreateWindowExW(0, L"EDIT", L"尚未加载文件",
        WS_CHILD | WS_VISIBLE | ES_LEFT | ES_MULTILINE | ES_READONLY | WS_VSCROLL,
        0, 0, 0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_FILEINFO)), hInst_, nullptr);

    // 右侧
    modeTitle_ = CreateWindowExW(0, L"STATIC", L"处理模式",
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        0, 0, 0, 0, hwnd_, nullptr, hInst_, nullptr);
    modeCompress_ = CreateWindowExW(0, L"HzipButton", L"压缩",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP,
        0, 0, 0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_MODE_COMPRESS)), hInst_, nullptr);
    setPropInt(modeCompress_, L"hzstyle", 2);
    modeDecompress_ = CreateWindowExW(0, L"HzipButton", L"解压",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP,
        0, 0, 0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_MODE_DECOMPRESS)), hInst_, nullptr);
    setPropInt(modeDecompress_, L"hzstyle", 2);

    encryptCheck_ = CreateWindowExW(0, L"HzipCheck", L"加密模式（需密钥）",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP,
        0, 0, 0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_ENCRYPT_CHECK)), hInst_, nullptr);
    keyLabel_ = CreateWindowExW(0, L"STATIC", L"密钥",
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        0, 0, 0, 0, hwnd_, nullptr, hInst_, nullptr);
    keyEdit_ = CreateWindowExW(0, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        0, 0, 0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_KEY_EDIT)), hInst_, nullptr);
    SendMessageW(keyEdit_, EM_LIMITTEXT, 256, 0);

    startBtn_ = CreateWindowExW(0, L"HzipButton", L"开始处理",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP,
        0, 0, 0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_START)), hInst_, nullptr);
    progress_ = CreateWindowExW(0, L"HzipProgress", L"",
        WS_CHILD | WS_VISIBLE,
        0, 0, 0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PROGRESS)), hInst_, nullptr);
    SendMessageW(progress_, PBM_SETRANGE32, 0, 100);

    logTitle_ = CreateWindowExW(0, L"STATIC", L"状态日志",
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        0, 0, 0, 0, hwnd_, nullptr, hInst_, nullptr);
    logView_ = CreateWindowExW(0, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | ES_LEFT | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL,
        0, 0, 0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_LOG)), hInst_, nullptr);
    statsLabel_ = CreateWindowExW(0, L"EDIT",
        L"原始大小：—\r\n压缩后大小：—\r\n压缩率：—",
        WS_CHILD | WS_VISIBLE | ES_LEFT | ES_MULTILINE | ES_READONLY,
        0, 0, 0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_STATS)), hInst_, nullptr);

    HWND controls[] = {
        dropZone_, chooseBtn_, fileInfoTitle_, fileInfo_,
        modeTitle_, modeCompress_, modeDecompress_, encryptCheck_, keyLabel_, keyEdit_,
        startBtn_, progress_, logTitle_, logView_, statsLabel_
    };
    for (HWND c : controls) SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);

    // 默认普通压缩模式：密钥输入框收起，勾选“加密模式”才展开
    updateModeButtons();
    updateKeyVisibility();
    log(L"就绪。拖入 .txt（压缩）或 .hzip（解压）文件开始。");
}

void MainWindow::onSize(int w, int h) {
    layout(w, h);
    InvalidateRect(hwnd_, nullptr, TRUE);
}

void MainWindow::updateModeButtons() {
    setPropInt(modeCompress_, L"hzactive", compressMode_ ? 1 : 0);
    setPropInt(modeDecompress_, L"hzactive", compressMode_ ? 0 : 1);
    InvalidateRect(modeCompress_, nullptr, TRUE);
    InvalidateRect(modeDecompress_, nullptr, TRUE);
}

void MainWindow::updateKeyVisibility() {
    // 压缩模式：只有勾选了“加密模式”才显示密钥输入；
    // 解压模式：隐藏加密勾选框，显示密钥输入（加密文件需要它）。
    bool showKey = (!compressMode_) ||
        (SendMessageW(encryptCheck_, BM_GETCHECK, 0, 0) == BST_CHECKED);

    ShowWindow(encryptCheck_, compressMode_ ? SW_SHOW : SW_HIDE);
    ShowWindow(keyLabel_, showKey ? SW_SHOW : SW_HIDE);
    ShowWindow(keyEdit_, showKey ? SW_SHOW : SW_HIDE);

    RECT rc;
    GetClientRect(hwnd_, &rc);
    if (rc.right > 0 && rc.bottom > 0) {
        layout(rc.right, rc.bottom);
    }
}

void MainWindow::layout(int w, int h) {
    const int M = 16;
    const int headerH = 56;
    const int gap = 16;
    int cardTop = headerH;
    int cardBottom = h - M;
    if (cardBottom < cardTop + 100) cardBottom = cardTop + 100;

    int usableW = w - 2 * M;
    if (usableW < 200) usableW = 200;
    int leftW = (usableW - gap) * 3 / 5;
    int rightX = M + leftW + gap;
    int rightW = usableW - leftW - gap;

    leftCard_.left = M;
    leftCard_.top = cardTop;
    leftCard_.right = M + leftW;
    leftCard_.bottom = cardBottom;
    rightCard_.left = rightX;
    rightCard_.top = cardTop;
    rightCard_.right = rightX + rightW;
    rightCard_.bottom = cardBottom;

    // 左侧卡片内
    int lpad = 18;
    int lx = M + lpad;
    int ly = cardTop + lpad;
    int lw = leftW - 2 * lpad;
    if (lw < 100) lw = 100;
    int dropH = 180;
    MoveWindow(dropZone_, lx, ly, lw, dropH, TRUE);
    ly += dropH + 14;
    MoveWindow(chooseBtn_, lx, ly, lw, 42, TRUE);
    ly += 42 + 16;
    MoveWindow(fileInfoTitle_, lx, ly, lw, 20, TRUE);
    ly += 24;
    int infoBottom = cardBottom - lpad;
    int infoH = infoBottom - ly;
    if (infoH < 40) infoH = 40;
    MoveWindow(fileInfo_, lx, ly, lw, infoH, TRUE);

    // 右侧卡片内
    int rpad = 18;
    int rx = rightX + rpad;
    int rw = rightW - 2 * rpad;
    if (rw < 120) rw = 120;
    int ry = cardTop + rpad;
    MoveWindow(modeTitle_, rx, ry, rw, 20, TRUE);
    ry += 24;
    int segGap = 8;
    int segW = (rw - segGap) / 2;
    MoveWindow(modeCompress_, rx, ry, segW, 34, TRUE);
    MoveWindow(modeDecompress_, rx + segW + segGap, ry, segW, 34, TRUE);
    ry += 34 + 14;

    if (compressMode_) {
        MoveWindow(encryptCheck_, rx, ry, rw, 26, TRUE);
        ry += 26 + 10;
    }
    bool showKey = (!compressMode_) ||
        (SendMessageW(encryptCheck_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    if (showKey) {
        MoveWindow(keyLabel_, rx, ry, rw, 18, TRUE);
        ry += 20;
        MoveWindow(keyEdit_, rx, ry, rw, 32, TRUE);
        keyEditRect_.left = rx;
        keyEditRect_.top = ry;
        keyEditRect_.right = rx + rw;
        keyEditRect_.bottom = ry + 32;
        // 输入框圆角 8px（窗口区域裁剪；1px 描边由主窗口在边框外圈绘制）
        HRGN rgn = CreateRoundRectRgn(0, 0, rw + 1, 32 + 1, 16, 16);
        if (rgn) SetWindowRgn(keyEdit_, rgn, TRUE);
        ry += 32 + 14;
    }
    MoveWindow(startBtn_, rx, ry, rw, 48, TRUE);
    ry += 48 + 16;
    MoveWindow(progress_, rx, ry, rw, 10, TRUE);
    ry += 10 + 16;
    MoveWindow(logTitle_, rx, ry, rw, 20, TRUE);
    ry += 24;

    int statsH = 84;
    int bannerTop = cardBottom - rpad - statsH;
    statsBanner_.left = rx;
    statsBanner_.top = bannerTop;
    statsBanner_.right = rx + rw;
    statsBanner_.bottom = bannerTop + statsH;
    int logH = bannerTop - 12 - ry;
    if (logH < 40) logH = 40;
    MoveWindow(logView_, rx, ry, rw, logH, TRUE);
    MoveWindow(statsLabel_, rx + 12, bannerTop + 8, rw - 24, statsH - 16, TRUE);

    InvalidateRect(hwnd_, nullptr, TRUE);
}

void MainWindow::onCommand(int id) {
    switch (id) {
    case IDC_CHOOSE:
        chooseFile();
        break;
    case IDC_START:
        startProcessing();
        break;
    case IDC_MODE_COMPRESS:
        compressMode_ = true;
        updateModeButtons();
        updateKeyVisibility();
        log(L"已切换到【压缩模式】：.txt → .hzip");
        break;
    case IDC_MODE_DECOMPRESS:
        compressMode_ = false;
        updateModeButtons();
        updateKeyVisibility();
        log(L"已切换到【解压模式】：.hzip → .txt");
        break;
    case IDC_ENCRYPT_CHECK:
        updateKeyVisibility();
        if (SendMessageW(encryptCheck_, BM_GETCHECK, 0, 0) == BST_CHECKED) {
            log(L"已勾选【加密模式】：请生成或输入密钥。");
        } else {
            log(L"已取消【加密模式】。");
        }
        break;
    case IDM_GEN_KEY:
        generateKey();
        break;
    case IDM_COPY_KEY:
        copyKey();
        break;
    case IDM_CLEAR_KEY:
        clearKey();
        break;
    case IDM_ASSOC_HZIP:
        associateHzip();
        break;
    case IDM_UNASSOC_HZIP:
        unassociateHzip();
        break;
    }
}

void MainWindow::onDrop(HDROP drop) {
    UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
    if (count == 0) return;
    wchar_t path[MAX_PATH * 2] = { 0 };
    if (DragQueryFileW(drop, 0, path, MAX_PATH * 2)) {
        setInputFile(path);
    }
    DragFinish(drop);
}

void MainWindow::setInputFile(const std::wstring& path) {
    inputPath_ = path;

    std::wstring lower = path;
    for (auto& c : lower) c = static_cast<wchar_t>(towlower(c));
    bool isHzip = lower.size() >= 5 && lower.substr(lower.size() - 5) == L".hzip";

    if (isHzip) {
        compressMode_ = false;
    } else {
        compressMode_ = true;
    }

    updateModeButtons();
    updateKeyVisibility();
    log(L"已加载文件：" + path);

    try {
        std::string data = readFileBytes(path);
        origBytes_ = data.size();
        std::wstring info;
        info += L"文件名：" + fileNameOf(path) + L"\r\n";
        info += L"原始字节数：" + std::to_wstring(origBytes_) + L"\r\n";
        if (!isHzip) {
            hzip::countTextStats(data, hanChars_, nonHanChars_);
            info += L"字符数：汉字 " + std::to_wstring(hanChars_)
                 + L" / 非汉字 " + std::to_wstring(nonHanChars_);
        }
        SetWindowTextW(fileInfo_, info.c_str());
        if (isHzip) {
            std::vector<uint8_t> hv(data.begin(), data.end());
            if (hzip::isEncryptedHzip(hv)) {
                log(L"提示：该 .hzip 文件已加密，请在「密钥」栏输入加密时的密钥。");
            }
        }
    } catch (const std::exception& e) {
        log(L"错误：" + utf8ToWide(e.what()));
    }
}

void MainWindow::openFile(const std::wstring& path) {
    if (!path.empty()) setInputFile(path);
}

void MainWindow::associateHzip() {
    wchar_t exeBuf[MAX_PATH * 2] = { 0 };
    DWORD n = GetModuleFileNameW(nullptr, exeBuf, MAX_PATH * 2);
    if (n == 0 || n >= MAX_PATH * 2) {
        log(L"关联失败：无法获取当前程序路径。");
        return;
    }
    std::wstring exe(exeBuf);

    // 全部写入当前用户（HKCU），无需管理员权限
    bool ok = true;
    ok = regSetString(HKEY_CURRENT_USER, L"Software\\Classes\\.hzip", nullptr, L"hzip.file") && ok;
    ok = regSetString(HKEY_CURRENT_USER, L"Software\\Classes\\hzip.file", nullptr, L"HZIP 压缩文件") && ok;
    // DefaultIcon: 负值表示资源 ID（2 号资源 = 黄金长方形 .hzip 图标）
    ok = regSetString(HKEY_CURRENT_USER, L"Software\\Classes\\hzip.file\\DefaultIcon", nullptr,
                      L"\"" + exe + L"\",-2") && ok;
    ok = regSetString(HKEY_CURRENT_USER, L"Software\\Classes\\hzip.file\\shell\\open\\command", nullptr,
                      L"\"" + exe + L"\" \"%1\"") && ok;

    if (!ok) {
        log(L"关联 .hzip 失败：写入注册表出错。");
        return;
    }
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    log(L"已关联 .hzip 文件：资源管理器将显示黄金长方形图标，双击用本程序打开。");
    log(L"（关联写入当前用户 HKCU\\Software\\Classes，无需管理员权限）");
}

void MainWindow::unassociateHzip() {
    // 从叶子到根逐级删除（只删我们自己创建的键）
    RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\Classes\\hzip.file\\shell\\open\\command");
    RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\Classes\\hzip.file\\shell\\open");
    RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\Classes\\hzip.file\\shell");
    RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\Classes\\hzip.file\\DefaultIcon");
    RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\Classes\\hzip.file");
    RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\Classes\\.hzip");
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    log(L"已解除 .hzip 文件关联。");
}

void MainWindow::chooseFile() {
    wchar_t buf[MAX_PATH * 2] = { 0 };
    OPENFILENAMEW ofn = { 0 };
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = compressMode_
        ? L"文本文件 (*.txt)\0*.txt\0HZIP 文件 (*.hzip)\0*.hzip\0所有文件 (*.*)\0*.*\0\0"
        : L"HZIP 文件 (*.hzip)\0*.hzip\0所有文件 (*.*)\0*.*\0\0";
    ofn.lpstrFile = buf;
    ofn.nMaxFile = MAX_PATH * 2;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (GetOpenFileNameW(&ofn)) setInputFile(buf);
}

void MainWindow::pump() {
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
}

void MainWindow::generateKey() {
    std::string k = hzip::generateKeyHex();
    std::wstring w = utf8ToWide(k);
    SetWindowTextW(keyEdit_, w.c_str());
    log(L"已生成新密钥：" + w);
    log(L"提示：请妥善保存密钥；解压加密文件时需要输入同一个密钥。");
}

void MainWindow::copyKey() {
    int len = GetWindowTextLengthW(keyEdit_);
    if (len <= 0) {
        log(L"当前没有密钥可复制。");
        return;
    }
    std::wstring w(static_cast<size_t>(len) + 1, L'\0');
    GetWindowTextW(keyEdit_, &w[0], len + 1);
    while (!w.empty() && w.back() == L'\0') w.pop_back();

    if (OpenClipboard(hwnd_)) {
        EmptyClipboard();
        size_t bytes = (w.size() + 1) * sizeof(wchar_t);
        HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
        if (h) {
            void* p = GlobalLock(h);
            if (p) {
                memcpy(p, w.c_str(), bytes);
                GlobalUnlock(h);
                SetClipboardData(CF_UNICODETEXT, h);
            } else {
                GlobalFree(h);
            }
        }
        CloseClipboard();
        log(L"密钥已复制到剪贴板。");
    } else {
        log(L"复制密钥失败：无法访问剪贴板。");
    }
}

void MainWindow::clearKey() {
    SetWindowTextW(keyEdit_, L"");
    log(L"已清空密钥。");
}

std::string MainWindow::currentKeyUtf8() {
    int len = GetWindowTextLengthW(keyEdit_);
    if (len <= 0) return std::string();
    std::wstring w(static_cast<size_t>(len) + 1, L'\0');
    GetWindowTextW(keyEdit_, &w[0], len + 1);
    while (!w.empty() && w.back() == L'\0') w.pop_back();
    if (w.empty()) return std::string();

    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return std::string();
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), &s[0], n, nullptr, nullptr);

    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return std::string();
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

void MainWindow::finishSuccess() {
    // 先展示满进度条，再归零，最后弹出“转换完成”大框
    SendMessageW(progress_, PBM_SETPOS, 100, 0);
    pump();
    Sleep(350);
    SendMessageW(progress_, PBM_SETPOS, 0, 0);
    pump();
    log(L"转换完成。");
    showDoneBox(hwnd_, hInst_);
}

void MainWindow::startProcessing() {
    if (inputPath_.empty()) {
        log(L"请先拖入或选择文件。");
        return;
    }
    SendMessageW(progress_, PBM_SETPOS, 0, 0);

    try {
        if (compressMode_) {
            std::string text = readFileBytes(inputPath_);
            hzip::CompressStats st;
            auto cb = [this](uint64_t done, uint64_t total) {
                if (total > 0) {
                    SendMessageW(progress_, PBM_SETPOS, static_cast<WPARAM>(done * 100 / total), 0);
                    pump();
                }
            };
            bool encrypt = SendMessageW(encryptCheck_, BM_GETCHECK, 0, 0) == BST_CHECKED;
            std::string key = currentKeyUtf8();
            std::vector<uint8_t> packed;
            if (encrypt) {
                if (key.empty()) {
                    SendMessageW(progress_, PBM_SETPOS, 0, 0);
                    log(L"已选【加密模式】，但密钥为空。请先在「密钥」菜单生成密钥，或在密钥栏输入。");
                    return;
                }
                packed = hzip::compressTextEncrypted(text, st, key, cb);
            } else {
                packed = hzip::compressText(text, st, cb);
            }
            SendMessageW(progress_, PBM_SETPOS, 100, 0);

            std::wstring out = defaultOutputPath(inputPath_, L".hzip");
            OPENFILENAMEW ofn = { 0 };
            wchar_t outBuf[MAX_PATH * 2] = { 0 };
            lstrcpynW(outBuf, out.c_str(), MAX_PATH * 2);
            ofn.lStructSize = sizeof(ofn);
            ofn.hwndOwner = hwnd_;
            ofn.lpstrFilter = L"HZIP 文件 (*.hzip)\0*.hzip\0\0";
            ofn.lpstrFile = outBuf;
            ofn.nMaxFile = MAX_PATH * 2;
            ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
            if (!GetSaveFileNameW(&ofn)) { SendMessageW(progress_, PBM_SETPOS, 0, 0); log(L"已取消保存。"); return; }
            out = outBuf;

            if (!writeFileBytes(out, std::string(packed.begin(), packed.end()))) {
                SendMessageW(progress_, PBM_SETPOS, 0, 0);
                log(L"写入输出文件失败。");
                return;
            }
            log(L"压缩完成：" + out);
            updateStats(st.originalBytes, st.compressedBytes);
            finishSuccess();
        } else {
            std::string data = readFileBytes(inputPath_);
            std::vector<uint8_t> hd(data.begin(), data.end());
            hzip::CompressStats st;
            auto cb = [this](uint64_t done, uint64_t total) {
                if (total > 0) {
                    SendMessageW(progress_, PBM_SETPOS, static_cast<WPARAM>(done * 100 / total), 0);
                    pump();
                }
            };
            std::string key = currentKeyUtf8();
            std::string text = hzip::decompressTextWithKey(hd, st, key, cb);
            SendMessageW(progress_, PBM_SETPOS, 100, 0);

            std::wstring out = defaultOutputPath(inputPath_, L".txt");
            OPENFILENAMEW ofn = { 0 };
            wchar_t outBuf[MAX_PATH * 2] = { 0 };
            lstrcpynW(outBuf, out.c_str(), MAX_PATH * 2);
            ofn.lStructSize = sizeof(ofn);
            ofn.hwndOwner = hwnd_;
            ofn.lpstrFilter = L"文本文件 (*.txt)\0*.txt\0\0";
            ofn.lpstrFile = outBuf;
            ofn.nMaxFile = MAX_PATH * 2;
            ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
            if (!GetSaveFileNameW(&ofn)) { SendMessageW(progress_, PBM_SETPOS, 0, 0); log(L"已取消保存。"); return; }
            out = outBuf;

            if (!writeFileBytes(out, text)) {
                SendMessageW(progress_, PBM_SETPOS, 0, 0);
                log(L"写入输出文件失败。");
                return;
            }
            log(L"解压完成：" + out);
            updateStats(st.originalBytes, st.compressedBytes);
            finishSuccess();
        }
    } catch (const std::exception& e) {
        SendMessageW(progress_, PBM_SETPOS, 0, 0);
        log(L"错误：" + utf8ToWide(e.what()));
    }
}

void MainWindow::log(const std::wstring& msg) {
    if (logText_.empty()) logText_ = msg;
    else { logText_ += L"\r\n"; logText_ += msg; }
    SetWindowTextW(logView_, logText_.c_str());
    int lines = static_cast<int>(SendMessageW(logView_, EM_GETLINECOUNT, 0, 0));
    SendMessageW(logView_, EM_LINESCROLL, 0, lines);
}

void MainWindow::updateStats(uint64_t orig, uint64_t comp) {
    std::wstring ratio = L"—";
    if (orig > 0) {
        double pct = 100.0 * static_cast<double>(comp) / static_cast<double>(orig);
        wchar_t tmp[64];
        swprintf(tmp, 64, L"%.2f%%", pct);
        ratio = tmp;
    }
    std::wstring s = L"原始大小：" + std::to_wstring(orig) + L" 字节\r\n"
        + L"压缩后大小：" + std::to_wstring(comp) + L" 字节\r\n"
        + L"压缩率：" + ratio;
    SetWindowTextW(statsLabel_, s.c_str());
}

void MainWindow::paintMain(HDC dc) {
    RECT rc;
    GetClientRect(hwnd_, &rc);
    int w = rc.right, h = rc.bottom;
    if (w <= 0 || h <= 0) return;

    {
        gp::Graphics g(dc);
        g.SetSmoothingMode(gp::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(gp::TextRenderingHintAntiAlias);
        g.SetPixelOffsetMode(gp::PixelOffsetModeHighQuality);

        // 窗口背景 #1C1B1F（路径填充，不用 FillRectangle）
        fillRectPath(g, 0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h), kColorBg);

        // 圆角 16 卡片 #2B2930：无边框、无阴影，层级只靠背景色区分
        auto drawCard = [&](const RECT& r) {
            if (r.right <= r.left || r.bottom <= r.top) return;
            gp::GraphicsPath path;
            addRoundRect(path,
                static_cast<float>(r.left), static_cast<float>(r.top),
                static_cast<float>(r.right - r.left), static_cast<float>(r.bottom - r.top), 16.0f);
            gp::SolidBrush brush(kColorCard);
            g.FillPath(&brush, &path);
        };
        drawCard(leftCard_);
        drawCard(rightCard_);

        // 统计横幅：更深一级表面色，圆角 12
        if (statsBanner_.right > statsBanner_.left && statsBanner_.bottom > statsBanner_.top) {
            gp::GraphicsPath sp;
            addRoundRect(sp,
                static_cast<float>(statsBanner_.left), static_cast<float>(statsBanner_.top),
                static_cast<float>(statsBanner_.right - statsBanner_.left),
                static_cast<float>(statsBanner_.bottom - statsBanner_.top), 12.0f);
            gp::SolidBrush sb(kColorBg);
            g.FillPath(&sb, &sp);
        }

        // 密钥输入框 1px 描边，聚焦时变主色（圆角 8px）
        if (IsWindowVisible(keyEdit_) && keyEditRect_.right > keyEditRect_.left) {
            bool focused = (GetFocus() == keyEdit_);
            gp::GraphicsPath ep;
            addRoundRect(ep,
                static_cast<float>(keyEditRect_.left - 1), static_cast<float>(keyEditRect_.top - 1),
                static_cast<float>(keyEditRect_.right - keyEditRect_.left + 2),
                static_cast<float>(keyEditRect_.bottom - keyEditRect_.top + 2), 9.0f);
            gp::Pen pen(focused ? kColorPrimary : kColorOutline, 1.0f);
            g.DrawPath(&pen, &ep);
        }

        // 页眉：标题 14px 半粗 / 副标题 12px
        gp::Font titleFont(L"Microsoft YaHei UI", 14.0f, gp::FontStyleBold, gp::UnitPixel);
        gp::SolidBrush titleBrush(kColorText);
        g.DrawString(L"hzip", -1, &titleFont, gp::PointF(56.0f, 8.0f), &titleBrush);
        gp::Font subFont(L"Microsoft YaHei UI", 12.0f, gp::FontStyleRegular, gp::UnitPixel);
        gp::SolidBrush subBrush(kColorTextSecondary);
        g.DrawString(L"汉字笔画结构压缩 · Huffman 编码", -1, &subFont, gp::PointF(56.0f, 30.0f), &subBrush);
    }

    // 页眉图标
    if (iconBig_) {
        DrawIconEx(dc, 16, 13, iconBig_, 28, 28, 0, nullptr, DI_NORMAL);
    }
}

std::string MainWindow::readFileBytes(const std::wstring& path) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) throw std::runtime_error("无法打开文件（读取）");
    LARGE_INTEGER li;
    if (!GetFileSizeEx(h, &li)) { CloseHandle(h); throw std::runtime_error("无法获取文件大小"); }
    if (li.QuadPart > 0x7FFFFFFF) { CloseHandle(h); throw std::runtime_error("文件过大（>2GB 暂不支持）"); }
    std::string buf;
    buf.resize(static_cast<size_t>(li.QuadPart));
    DWORD total = 0;
    DWORD want = static_cast<DWORD>(li.QuadPart);
    while (total < want) {
        DWORD n = 0;
        if (!ReadFile(h, &buf[0] + total, want - total, &n, nullptr) || n == 0) {
            CloseHandle(h);
            throw std::runtime_error("读取文件失败");
        }
        total += n;
    }
    CloseHandle(h);
    return buf;
}

bool MainWindow::writeFileBytes(const std::wstring& path, const std::string& data) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    size_t remaining = data.size();
    const char* p = data.data();
    bool ok = true;
    while (remaining > 0) {
        DWORD chunk = remaining > 0x40000000 ? 0x40000000 : static_cast<DWORD>(remaining);
        DWORD n = 0;
        if (!WriteFile(h, p, chunk, &n, nullptr) || n != chunk) { ok = false; break; }
        p += n;
        remaining -= n;
    }
    CloseHandle(h);
    return ok;
}
