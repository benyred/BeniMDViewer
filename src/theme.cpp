// 配色（テーマと基準の色）
#include "theme.h"
#include <dwmapi.h>
#include <algorithm>
#include <cmath>

Colors g_col;

namespace {

// ---- HSL（色相・彩度・明るさ）との変換。基準の色から薄い色・濃い色を作るのに使う ----
struct Hsl { double h, s, l; };   // h は 0〜360、s と l は 0〜1

Hsl ToHsl(COLORREF c) {
    double r = GetRValue(c) / 255.0, g = GetGValue(c) / 255.0, b = GetBValue(c) / 255.0;
    double mx = std::max(r, std::max(g, b)), mn = std::min(r, std::min(g, b));
    double l = (mx + mn) / 2, d = mx - mn;
    Hsl o = { 0, 0, l };
    if (d < 1e-9) return o;
    o.s = d / (1 - std::fabs(2 * l - 1));
    if (mx == r)      o.h = 60 * std::fmod((g - b) / d, 6.0);
    else if (mx == g) o.h = 60 * ((b - r) / d + 2);
    else              o.h = 60 * ((r - g) / d + 4);
    if (o.h < 0) o.h += 360;
    return o;
}

COLORREF FromHsl(Hsl x) {
    double s = std::min(std::max(x.s, 0.0), 1.0), l = std::min(std::max(x.l, 0.0), 1.0);
    double c = (1 - std::fabs(2 * l - 1)) * s;
    double hp = x.h / 60;
    double xx = c * (1 - std::fabs(std::fmod(hp, 2.0) - 1));
    double r = 0, g = 0, b = 0;
    if (hp < 1)      { r = c; g = xx; }
    else if (hp < 2) { r = xx; g = c; }
    else if (hp < 3) { g = c; b = xx; }
    else if (hp < 4) { g = xx; b = c; }
    else if (hp < 5) { r = xx; b = c; }
    else             { r = c; b = xx; }
    double m = l - c / 2;
    auto ch = [&](double v) { return (BYTE)std::lround(std::min(std::max(v + m, 0.0), 1.0) * 255); };
    return RGB(ch(r), ch(g), ch(b));
}

// 明るい色か（文字を黒にすべきか）。人の目の感じ方に合わせた重み（YIQ）で判定する。
// #e50b60 は 86 で白、黄色やオレンジ（150 前後〜）は黒になる
bool IsLight(COLORREF c) {
    int y = (GetRValue(c) * 299 + GetGValue(c) * 587 + GetBValue(c) * 114) / 1000;
    return y >= 128;
}

void SetNeutralLight(Colors& c) {
    c.dark = false;
    c.bg          = RGB(255, 255, 255);
    c.text        = RGB(31, 35, 40);
    c.muted       = RGB(89, 99, 110);
    c.codeBg      = RGB(246, 248, 250);
    c.codeSpan    = RGB(234, 238, 242);
    c.rule        = RGB(216, 222, 228);
    c.quoteBar    = RGB(208, 215, 222);
    c.scrollTrack    = RGB(232, 235, 239);
    c.scrollThumb    = RGB(190, 196, 204);
    c.scrollThumbHot = RGB(150, 158, 168);
    c.btnBg       = RGB(255, 255, 255);
    c.btnBorder   = RGB(208, 215, 222);
    c.findBorder  = RGB(31, 35, 40);        // 検索の候補の枠（黒）
    c.tableEven   = RGB(246, 248, 250);     // 表の偶数行（薄いグレー）
    c.taskBorder  = RGB(0xCC, 0xCC, 0xCC);
    c.taskFill    = RGB(0xFF, 0xFF, 0xFF);
    // コードの色分け（GitHub のライトと同じ系統）
    c.syn[SC_PLAIN]   = c.text;
    c.syn[SC_KEYWORD] = RGB(0xCF, 0x22, 0x2E);
    c.syn[SC_STRING]  = RGB(0x11, 0x63, 0x29);   // 緑
    c.syn[SC_COMMENT] = RGB(0x6E, 0x77, 0x81);
    c.syn[SC_NUMBER]  = RGB(0x05, 0x50, 0xAE);
    c.syn[SC_FUNC]    = RGB(0x82, 0x50, 0xDF);
    c.syn[SC_TYPE]    = RGB(0x95, 0x38, 0x00);
    c.syn[SC_VAR]     = RGB(0x95, 0x38, 0x00);
    c.syn[SC_META]    = RGB(0x05, 0x50, 0xAE);
    c.syn[SC_TAG]     = RGB(0x11, 0x63, 0x29);
    c.syn[SC_ADD]     = RGB(0x11, 0x63, 0x29);
    c.syn[SC_DEL]     = RGB(0x82, 0x07, 0x1E);

    c.barBg       = RGB(223, 227, 232);
    c.barLine     = RGB(200, 206, 213);
    c.tabHover    = RGB(235, 238, 242);
    c.tabActive   = RGB(255, 255, 255);
    c.tabText     = RGB(80, 86, 94);
    c.tabTextAct  = RGB(20, 24, 28);
    c.closeHover  = RGB(208, 213, 219);
    c.hint        = RGB(140, 148, 158);
    c.arrowOff    = RGB(188, 194, 201);     // 動かせないときの ◀▶
    c.marker      = RGB(150, 157, 166);     // 隠れたタブの縦線
    c.editBg      = RGB(255, 255, 255);
    c.tipBorder   = RGB(170, 176, 184);
}

// ダーク：背景 #2b2b30（青みをほぼ持たない中立の灰色）
void SetNeutralDark(Colors& c) {
    c.dark = true;
    c.bg          = RGB(0x2B, 0x2B, 0x30);
    c.text        = RGB(0xD8, 0xD8, 0xDC);
    c.muted       = RGB(0x9A, 0x9A, 0xA2);
    c.codeBg      = RGB(0x23, 0x23, 0x27);
    c.codeSpan    = RGB(0x3A, 0x3A, 0x40);
    c.rule        = RGB(0x45, 0x45, 0x4C);
    c.quoteBar    = RGB(0x4A, 0x4A, 0x52);
    c.scrollTrack    = RGB(0x35, 0x35, 0x3B);
    c.scrollThumb    = RGB(0x55, 0x55, 0x5D);
    c.scrollThumbHot = RGB(0x6E, 0x6E, 0x77);
    c.btnBg       = RGB(0x35, 0x35, 0x3B);
    c.btnBorder   = RGB(0x4A, 0x4A, 0x52);
    c.findBorder  = RGB(0xD8, 0xD8, 0xDC);  // ダークでは明るい枠
    c.tableEven   = RGB(0x32, 0x32, 0x38);
    c.taskBorder  = RGB(0x6A, 0x6A, 0x72);
    c.taskFill    = RGB(0x2B, 0x2B, 0x30);
    // コードの色分け（GitHub のダークと同じ系統）
    c.syn[SC_PLAIN]   = c.text;
    c.syn[SC_KEYWORD] = RGB(0xFF, 0x7B, 0x72);
    c.syn[SC_STRING]  = RGB(0x7E, 0xE7, 0x87);   // 薄い緑
    c.syn[SC_COMMENT] = RGB(0x8B, 0x94, 0x9E);
    c.syn[SC_NUMBER]  = RGB(0x79, 0xC0, 0xFF);
    c.syn[SC_FUNC]    = RGB(0xD2, 0xA8, 0xFF);
    c.syn[SC_TYPE]    = RGB(0xFF, 0xA6, 0x57);
    c.syn[SC_VAR]     = RGB(0xFF, 0xA6, 0x57);
    c.syn[SC_META]    = RGB(0x79, 0xC0, 0xFF);
    c.syn[SC_TAG]     = RGB(0x7E, 0xE7, 0x87);
    c.syn[SC_ADD]     = RGB(0x7E, 0xE7, 0x87);
    c.syn[SC_DEL]     = RGB(0xFF, 0xA1, 0x98);

    c.barBg       = RGB(0x1E, 0x1E, 0x22);  // タブ列は本文より暗く（Sublime と同じ）
    c.barLine     = RGB(0x14, 0x14, 0x17);
    c.tabHover    = RGB(0x26, 0x26, 0x2B);
    c.tabActive   = c.bg;                   // 選んだタブは本文とつながる色
    c.tabText     = RGB(0x9A, 0x9A, 0xA2);
    c.tabTextAct  = RGB(0xE4, 0xE4, 0xE8);
    c.closeHover  = RGB(0x3C, 0x3C, 0x43);
    c.hint        = RGB(0x75, 0x75, 0x7D);
    c.arrowOff    = RGB(0x45, 0x45, 0x4C);
    c.marker      = RGB(0x6A, 0x6A, 0x72);
    c.editBg      = RGB(0x23, 0x23, 0x27);
    c.tipBorder   = RGB(0x55, 0x55, 0x5D);
}

} // namespace

bool SystemIsDark() {
    DWORD v = 1, size = sizeof(v);
    if (RegGetValueW(HKEY_CURRENT_USER,
                     L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &v, &size) != ERROR_SUCCESS)
        return false;
    return v == 0;
}

void ApplyColors(int mode, COLORREF accent) {
    Colors c;
    bool dark = (mode == kThemeDark) || (mode == kThemeSystem && SystemIsDark());
    if (dark) SetNeutralDark(c); else SetNeutralLight(c);

    // ---- 基準の色から計算する色 ----
    const Hsl a = ToHsl(accent);
    if (!dark) {
        c.link  = accent;
        // 選択の背景：同じ色相でとても薄く。#e50b60 から #ffd6e6 になる
        c.selBg = FromHsl({ a.h, std::min(1.0, a.s * 1.1), 0.92 });
    } else {
        // ダークの背景の上では基準の色そのままだと暗くて読みにくいので、明るさだけ上げる
        c.link  = FromHsl({ a.h, a.s, std::max(a.l, 0.62) });
        c.selBg = FromHsl({ a.h, a.s * 0.55, 0.30 });
    }
    c.findCur    = c.selBg;      // 今の一致の塗り（選択と同じ）
    c.detBorder     = c.link;    // <details> の枠：閉じているときは基準の色、開いたら薄く
    c.detOpenBorder = c.selBg;
    c.findAccent = c.link;       // 検索欄の枠（入力中）と「見つかりません」
    // コードのキーワードと HTML のタグ名は基準の色（ダークでは明るくした色）
    c.syn[SC_KEYWORD] = c.link;
    c.syn[SC_TAG]     = c.link;

    // 表の見出し：基準の色で塗り、文字は明るさに合わせて白か黒
    c.tableHead = accent;
    const bool headLight = IsLight(accent);
    c.tableHeadText = headLight ? RGB(0, 0, 0) : RGB(255, 255, 255);
    // 見出しを選択したとき：白い文字なら濃く（#e50b60 → #9e0742 くらい）、黒い文字なら薄く
    c.tableHeadSel = headLight ? FromHsl({ a.h, a.s, a.l + (1 - a.l) * 0.45 })
                               : FromHsl({ a.h, a.s, a.l * 0.69 });
    g_col = c;
}

void ApplyTitleBarTheme(HWND hwnd) {
    BOOL on = g_col.dark ? TRUE : FALSE;
    // 20 = DWMWA_USE_IMMERSIVE_DARK_MODE（Windows 10 20H1 以降）。それより前の版は 19
    if (FAILED(DwmSetWindowAttribute(hwnd, 20, &on, sizeof(on))))
        DwmSetWindowAttribute(hwnd, 19, &on, sizeof(on));
}

// ----------------------------------------------------------------------
// ダークのメニュー
// Windows のメニューバーには暗くする公開された方法がないため、Notepad++ などと同じく
// 公開されていないメッセージ（WM_UAHDRAWMENU など）で帯と項目を自前で描く。
// ----------------------------------------------------------------------

namespace {

const UINT WM_UAHDRAWMENU      = 0x0091;   // メニューバーの帯
const UINT WM_UAHDRAWMENUITEM  = 0x0092;   // メニューバーの項目（ファイル(F) など）

struct UahMenu { HMENU hmenu; HDC hdc; DWORD flags; };
union UahMenuItemMetrics {
    struct { DWORD cx, cy; } bar[2];
    struct { DWORD cx, cy; } popup[4];
};
struct UahMenuPopupMetrics { DWORD cx[4]; DWORD updateMaxWidths : 2; };
struct UahMenuItem { int position; UahMenuItemMetrics metrics; UahMenuPopupMetrics popup; };
struct UahDrawMenuItem { DRAWITEMSTRUCT dis; UahMenu um; UahMenuItem umi; };

// Windows 10 1903（ビルド 18362）以降か。それより前は uxtheme の番号付き関数の意味が違う
bool SupportsDarkMenu() {
    static int cached = -1;
    if (cached < 0) {
        cached = 0;
        typedef LONG (WINAPI *RtlGetVersionFn)(OSVERSIONINFOW*);
        if (HMODULE nt = GetModuleHandleW(L"ntdll.dll")) {
            if (auto fn = (RtlGetVersionFn)GetProcAddress(nt, "RtlGetVersion")) {
                OSVERSIONINFOW v = { sizeof(v) };
                if (fn(&v) == 0 && v.dwMajorVersion >= 10 && v.dwBuildNumber >= 18362) cached = 1;
            }
        }
    }
    return cached == 1;
}

// メニューの文字のフォント（DPI ごとに1つ持つ）
HFONT MenuFont(UINT dpi) {
    static HFONT font = nullptr;
    static UINT fontDpi = 0;
    if (font && fontDpi == dpi) return font;
    NONCLIENTMETRICSW ncm = { sizeof(ncm) };
    if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0, dpi)) return nullptr;
    if (font) DeleteObject(font);
    font = CreateFontIndirectW(&ncm.lfMenuFont);
    fontDpi = dpi;
    return font;
}

void FillSolid(HDC hdc, const RECT& r, COLORREF c) {
    SetDCBrushColor(hdc, c);
    FillRect(hdc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
}

// メニューバーとクライアント領域の間に Windows が引く白い1本線を、帯の色で塗りつぶす
void PaintMenuBarBottomLine(HWND hwnd) {
    MENUBARINFO mbi = { sizeof(mbi) };
    if (!GetMenuBarInfo(hwnd, OBJID_MENU, 0, &mbi)) return;
    RECT client;
    GetClientRect(hwnd, &client);
    MapWindowPoints(hwnd, nullptr, (POINT*)&client, 2);
    RECT win;
    GetWindowRect(hwnd, &win);
    OffsetRect(&client, -win.left, -win.top);
    RECT line = { client.left, client.top - 1, client.right, client.top };
    HDC hdc = GetWindowDC(hwnd);
    FillSolid(hdc, line, g_col.barBg);
    ReleaseDC(hwnd, hdc);
}

} // namespace

void ApplyMenuTheme() {
    if (!SupportsDarkMenu()) return;
    HMODULE ux = GetModuleHandleW(L"uxtheme.dll");
    if (!ux) ux = LoadLibraryW(L"uxtheme.dll");
    if (!ux) return;
    // 135 = SetPreferredAppMode（0 ふつう / 2 いつもダーク）、136 = FlushMenuThemes
    typedef int (WINAPI *SetPreferredAppModeFn)(int);
    typedef void (WINAPI *FlushMenuThemesFn)();
    auto setMode = (SetPreferredAppModeFn)GetProcAddress(ux, MAKEINTRESOURCEA(135));
    auto flush = (FlushMenuThemesFn)GetProcAddress(ux, MAKEINTRESOURCEA(136));
    if (setMode) setMode(g_col.dark ? 2 : 0);
    if (flush) flush();
}

bool HandleMenuBarMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, LRESULT* result) {
    if (!g_col.dark) return false;
    switch (msg) {
    case WM_UAHDRAWMENU: {
        auto* um = (UahMenu*)lp;
        MENUBARINFO mbi = { sizeof(mbi) };
        if (!GetMenuBarInfo(hwnd, OBJID_MENU, 0, &mbi)) return false;
        RECT win;
        GetWindowRect(hwnd, &win);
        RECT r = mbi.rcBar;
        OffsetRect(&r, -win.left, -win.top);
        FillSolid(um->hdc, r, g_col.barBg);
        *result = TRUE;
        return true;
    }
    case WM_UAHDRAWMENUITEM: {
        auto* di = (UahDrawMenuItem*)lp;
        wchar_t text[256] = {};
        MENUITEMINFOW mii = { sizeof(mii), MIIM_STRING };
        mii.dwTypeData = text;
        mii.cch = ARRAYSIZE(text) - 1;
        GetMenuItemInfoW(di->um.hmenu, di->umi.position, TRUE, &mii);

        const UINT st = di->dis.itemState;
        COLORREF bg = g_col.barBg, fg = g_col.tabTextAct;
        if (st & (ODS_SELECTED | ODS_HOTLIGHT)) bg = g_col.closeHover;   // マウスが乗った・開いている
        if (st & (ODS_INACTIVE | ODS_GRAYED | ODS_DISABLED)) fg = g_col.tabText;   // ウィンドウが裏にあるとき
        FillSolid(di->um.hdc, di->dis.rcItem, bg);

        UINT flags = DT_CENTER | DT_SINGLELINE | DT_VCENTER;
        if (st & ODS_NOACCEL) flags |= DT_HIDEPREFIX;   // Alt を押すまで (F) の下線を隠す
        HGDIOBJ old = nullptr;
        if (HFONT f = MenuFont(GetDpiForWindow(hwnd))) old = SelectObject(di->um.hdc, f);
        SetBkMode(di->um.hdc, TRANSPARENT);
        SetTextColor(di->um.hdc, fg);
        RECT r = di->dis.rcItem;
        DrawTextW(di->um.hdc, text, -1, &r, flags);
        if (old) SelectObject(di->um.hdc, old);
        *result = TRUE;
        return true;
    }
    case WM_NCPAINT:
    case WM_NCACTIVATE:
        *result = DefWindowProcW(hwnd, msg, wp, lp);
        PaintMenuBarBottomLine(hwnd);
        return true;
    }
    return false;
}
