// BeniMD Viewer（旧名 mdview）- タブで開ける軽量 Markdown ビューア（Win32 API + GDI、外部ライブラリなし）
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <commdlg.h>
#include <objbase.h>
#include <shlwapi.h>
#include <uxtheme.h>
#include <algorithm>
#include <cwchar>
#include <memory>
#include <string>
#include <vector>
#include "markdown.h"
#include "settings.h"
#include "gfx.h"
#include "lang.h"
#include "print.h"
#include "theme.h"
#include "view.h"

namespace {

const wchar_t kMainClass[] = L"MdViewMainWindow";
const wchar_t kViewClass[] = L"MdViewContentView";
const wchar_t kFindClass[] = L"MdViewFindBar";   // 下に出す検索欄
const wchar_t kAppName[]   = L"BeniMD Viewer";   // 画面に出す名前（ウィンドウクラス名などの内部の名前は MdView のまま）
const int kDefaultFontPx = 16;
const int kMinFontPx = 9;
const int kMaxFontPx = 40;
const UINT_PTR kAutoScrollTimer = 1;
const UINT_PTR kCopiedTimer = 2;   // 「コピーしました」表示を消すタイマー
const UINT_PTR kWatchTimer = 3;    // 表示中のファイルが更新されたかを確かめるタイマー（メインウィンドウ）
const UINT kWatchInterval = 1000;
const UINT_PTR kTabEdgeTimer = 5;  // タブをタブ列の端へドラッグしたときの自動スクロール
const UINT_PTR kTipTimer = 6;      // タブのツールチップを出すまでの待ち

// 単一インスタンス化：2回目以降の起動は、既存プロセスへパスを WM_COPYDATA で渡して終わる
const wchar_t kInstanceMutex[] = L"Local\\mdview-single-instance";
const ULONG_PTR kCopyDataOpen = 0x4D445631;   // 'MDV1'：絶対パスを \0 区切りで並べたもの（空なら前面に出すだけ）
const UINT WM_APP_OPEN_PENDING = WM_APP + 1;  // 受け取ったパスを、メッセージ処理の外で開く

enum : UINT {
    IDM_OPEN = 100, IDM_NEW_WINDOW, IDM_RELOAD, IDM_REOPEN_TAB, IDM_CLOSE_TAB, IDM_CLOSE_WINDOW,
    IDM_EXIT, IDM_COPY, IDM_SELECT_ALL, IDM_ZOOM_IN, IDM_ZOOM_OUT, IDM_ZOOM_RESET,
    IDM_NEXT_TAB, IDM_PREV_TAB, IDM_ABOUT, IDM_FIND, IDM_FIND_NEXT, IDM_FIND_PREV,
    IDM_SET_THEME, IDM_SET_FONT, IDM_SET_CODE_FONT, IDM_SET_COLOR, IDM_SET_LANGUAGE, IDM_SET_RESET,
    IDM_THEME_LIGHT, IDM_THEME_DARK, IDM_THEME_SYSTEM,   // ThemeMode の順に並べる
    IDM_LANG_SYSTEM, IDM_LANG_FIRST,                      // IDM_LANG_FIRST + Lang（kLangCount 個）
    IDM_LANG_LAST = IDM_LANG_FIRST + kLangCount - 1,
    IDM_PRINT, IDM_RECENT_CLEAR, IDM_SET_RESTORE, IDM_CHECK_UPDATE,
    IDM_TAB_FIRST = 200,   // Alt+1 ～ Alt+9
    IDM_RECENT_FIRST = 300,   // 最近使ったファイル（IDM_RECENT_FIRST + 番号、kMaxRecent 個）
};

// 配色は theme.h の g_col

struct MainWindow {
    HWND hwnd = nullptr;
    HWND view = nullptr;
    Fonts fonts;
    std::vector<std::unique_ptr<Document>> tabs;
    int active = -1;

    // タブ列
    // tabRects：タブを描く位置（端で切れるタブは本来の幅のまま）。縦線のタブは縦線の位置
    // tabVis：実際に見えている範囲（クリックの判定と描画の切り抜きに使う）
    std::vector<RECT> tabRects, closeRects, tabVis;
    std::vector<char> tabMarker;   // 隠れているタブ（端に細い縦線で1本ずつ描く）
    int hoverTab = -1;
    bool hoverClose = false;
    bool trackingLeave = false;
    int pressTab = -1;
    bool pressClose = false;
    // タブのドラッグ（pressTab がつかんでいるタブ。並べ替えると番号も追いかける）
    bool tabDragging = false;
    POINT tabPressPt{};
    int tabGrabDx = 0;      // つかんだ位置とタブ左端の差
    int tabDragX = 0;       // ドラッグ中のタブを描く左端
    bool tabDetached = false;   // タブ列から離れて、半透明のタブを出している
    int tabDragLastX = 0;       // ドラッグ中の最後のカーソル x（端での自動スクロール用）
    int tabEdgeDir = 0;         // 端での自動スクロールの向き（-1 左 / 0 なし / 1 右）
    // タブ列の横スクロール（タブ1枚単位）。tabFirst より前のタブは左端に、
    // tabVisLast より後のタブは右端に、細い縦線で1本ずつ並べる（開いている数がいつも分かるように）
    int tabFirst = 0, tabMaxFirst = 0, tabVisLast = -1;
    int tabW = 0;            // タブ1枚の幅
    int tabWheelAcc = 0;     // ホイールの端数（タッチパッド用）
    int tabAreaL = 0, tabAreaR = 0;   // タブを描く範囲（左端の ◀▶ の右から）
    RECT arrowRects[2] = {};          // ◀ ▶：前・次のタブへ（常に出す。タブが1つなら薄く描く）
    int hoverArrow = -1, pressArrow = -1;

    // 本文の選択操作
    bool selecting = false;
    int selBox = -1;   // 選択をこのコードブロックの中で始めた（左右の外へ出たら横に自動スクロール）
    bool autoScrollOn = false;   // 自動スクロールのタイマーが動いている
    int pressLink = -1;
    POINT pressPt{};
    int zoomRemainder = 0;
    bool viewTracking = false;   // 本文から出たことを検知する設定済みか

    // コードブロックの横スクロールバーのドラッグ
    int dragBox = -1;
    int dragStartX = 0;
    int dragStartScroll = 0;

    // 検索欄（Ctrl+F。ウィンドウの下に出す）
    HWND findBar = nullptr;
    HWND findEdit = nullptr;
    bool findOpen = false;
    int findHot = 0;   // マウスが乗っているボタン（0 なし / 1 前へ / 2 次へ / 3 ×）
    bool findTracking = false;

    int TabBarH() const { return fonts.S(36); }
    int FindBarH() const { return findOpen ? fonts.S(40) : 0; }
    Document* Active() const { return active >= 0 ? tabs[active].get() : nullptr; }
};

HINSTANCE g_inst = nullptr;
HACCEL g_accel = nullptr;
std::vector<MainWindow*> g_windows;
MainWindow* g_lastActive = nullptr;     // 最後にアクティブだったウィンドウ
std::vector<std::wstring> g_pendingOpen; // 別プロセスから受け取って、まだ開いていないパス
std::vector<std::wstring> g_closed;     // 閉じたタブ（Ctrl+Shift+T 用）
std::vector<std::wstring> g_recent;     // 最近使ったファイル（新しい順。settings.ini の [Recent]）
bool g_sessionSaved = false;            // 終了するときに開いていたファイルを保存したか（二重に書かない）
Settings g_settings;   // settings.ini の内容（fontPx がふだんの文字の大きさ）

MainWindow* CreateMainWindow();
bool OpenFileIn(MainWindow* w, const std::wstring& path);
void BringToFront(MainWindow* w);

// ----------------------------------------------------------------------
// 小物
// ----------------------------------------------------------------------

MainWindow* FromHwnd(HWND h) {
    return (MainWindow*)GetWindowLongPtrW(h, GWLP_USERDATA);
}

// メッセージボックスなど他のウィンドウと区別する
MainWindow* MainFromRoot(HWND root) {
    wchar_t cls[64];
    if (!root || !GetClassNameW(root, cls, ARRAYSIZE(cls)) || wcscmp(cls, kMainClass) != 0)
        return nullptr;
    return FromHwnd(root);
}

void Fill(HDC hdc, const RECT& r, COLORREF c) {
    SetDCBrushColor(hdc, c);
    FillRect(hdc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
}

bool SamePath(const std::wstring& a, const std::wstring& b) {
    return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_EQUAL;
}

bool StartsWithI(const std::wstring& s, const wchar_t* pre) {
    return _wcsnicmp(s.c_str(), pre, wcslen(pre)) == 0;
}

// ----------------------------------------------------------------------
// 本文ビュー（スクロール・再描画）
// ----------------------------------------------------------------------

int ViewHeight(MainWindow* w) {
    RECT rc;
    GetClientRect(w->view, &rc);
    return rc.bottom;
}

int LineStep(MainWindow* w) {
    return MulDiv(w->fonts.S(w->fonts.basePx), 18, 10);
}

// そのタブの文字の大きさ（拡大していなければ、ふだんの大きさ）
int TabFontPx(const Document* d) {
    int px = (d && d->zoomPx) ? d->zoomPx : g_settings.fontPx;
    return std::min(std::max(px, kMinFontPx), kMaxFontPx);
}

// ウィンドウのフォントを、今のタブの大きさと設定の書体に合わせる（同じなら何もしない）
void SyncFonts(MainWindow* w) {
    int px = TabFontPx(w->Active());
    if (w->fonts.basePx == px && w->fonts.face == g_settings.fontFace &&
        w->fonts.codeFace == g_settings.codeFace) return;
    w->fonts.Create(w->fonts.dpi, px, g_settings.fontFace, g_settings.codeFace);
    SendMessageW(w->findEdit, WM_SETFONT, (WPARAM)w->fonts.ui, TRUE);   // 古いフォントは消えたため
}

void UpdateScrollBar(MainWindow* w) {
    Document* d = w->Active();
    SCROLLINFO si = { sizeof(si) };
    si.fMask = SIF_ALL | SIF_DISABLENOSCROLL;
    si.nMin = 0;
    si.nMax = d ? std::max(0, d->contentHeight - 1) : 0;
    si.nPage = (UINT)ViewHeight(w);
    si.nPos = d ? d->scrollY : 0;
    SetScrollInfo(w->view, SB_VERT, &si, TRUE);
}

void ClampScroll(MainWindow* w) {
    Document* d = w->Active();
    if (!d) return;
    int maxY = std::max(0, d->contentHeight - ViewHeight(w));
    d->scrollY = std::min(std::max(d->scrollY, 0), maxY);
}

// 必要ならレイアウトし直して、スクロールバーと表示を更新する
void RefreshView(MainWindow* w) {
    if (Document* d = w->Active()) {
        RECT rc;
        GetClientRect(w->view, &rc);
        if (rc.right > 0) {
            HDC hdc = GetDC(w->view);
            d->EnsureLayout(hdc, w->fonts, rc.right);
            ReleaseDC(w->view, hdc);
        }
        ClampScroll(w);
    }
    UpdateScrollBar(w);
    InvalidateRect(w->view, nullptr, FALSE);
}

void ScrollTo(MainWindow* w, int y) {
    Document* d = w->Active();
    if (!d) return;
    int old = d->scrollY;
    d->scrollY = y;
    ClampScroll(w);
    if (d->scrollY != old) {
        UpdateScrollBar(w);
        InvalidateRect(w->view, nullptr, FALSE);
    }
}

// ----------------------------------------------------------------------
// タブ
// ----------------------------------------------------------------------

// ----------------------------------------------------------------------
// 検索欄（Ctrl+F）：ウィンドウの下に出す（Sublime Text 風）。閉じるのは Esc と ×
// ----------------------------------------------------------------------

WNDPROC g_editProc = nullptr;                          // 入力欄（EDIT）の元のウィンドウ手続き

// 本文・検索欄の位置をウィンドウの大きさに合わせる
void LayoutMain(MainWindow* w) {
    RECT rc;
    GetClientRect(w->hwnd, &rc);
    int bh = w->TabBarH(), fh = w->FindBarH();
    MoveWindow(w->view, 0, bh, rc.right, std::max(0L, rc.bottom - bh - fh), TRUE);
    if (w->findBar) {
        if (w->findOpen) MoveWindow(w->findBar, 0, rc.bottom - fh, rc.right, fh, TRUE);
        ShowWindow(w->findBar, w->findOpen ? SW_SHOWNA : SW_HIDE);
    }
}

// ×（タブと検索欄の閉じるボタン）。(cx, cy) を中心に、半分の長さ a の斜め線2本をなめらかに描く
void DrawCross(HDC hdc, const Fonts& f, int cx, int cy, int a, COLORREF c) {
    const float x = cx + 0.5f, y = cy + 0.5f;   // ピクセルの中心を通す
    const float wdt = std::max(1.0f, f.S(4) / 3.0f);   // GDI の 1px より少し太く（斜めの線は細く見えるため）
    AaLine(hdc, x - a, y - a, x + a, y + a, wdt, c);
    AaLine(hdc, x + a, y - a, x - a, y + a, wdt, c);
}

// 検索欄の中の配置（入力欄の枠・虫眼鏡・▼▲・件数・×）
// [🔍 入力欄 ………… 2 / 12][▼][▲]  [×]。枠は ▼▲・× を除いた残りの幅いっぱいで、件数は枠の中の右端（Chrome と同じ）
struct FindLayout { RECT box, icon, edit, prev, next, count, close; };
FindLayout GetFindLayout(MainWindow* w) {
    RECT rc;
    GetClientRect(w->findBar, &rc);
    const Fonts& f = w->fonts;
    FindLayout L{};
    int m = f.S(7);
    int cs = f.S(26);
    L.close = { rc.right - f.S(10) - cs, (rc.bottom - cs) / 2, rc.right - f.S(10), (rc.bottom + cs) / 2 };
    // ▼▲ はタブ列の ◀▶ と同じ大きさ（幅 22・すき間なしで並べる）
    const int aw = f.S(22), ah = f.S(24), ay = (rc.bottom - ah) / 2;
    L.prev = { L.close.left - f.S(12) - aw, ay, L.close.left - f.S(12), ay + ah };
    L.next = { L.prev.left - aw, ay, L.prev.left, ay + ah };
    L.box = { f.S(10), m, std::max(f.S(10) + f.S(80), (int)L.next.left - f.S(6)), rc.bottom - m };
    L.icon = { L.box.left, L.box.top, L.box.left + f.S(28), L.box.bottom };   // 虫眼鏡
    // 入力欄は文字の高さで、枠の縦中央に置く
    HDC hdc = GetDC(w->findBar);
    HGDIOBJ old = SelectObject(hdc, f.ui);
    TEXTMETRICW tm;
    GetTextMetricsW(hdc, &tm);
    SelectObject(hdc, old);
    ReleaseDC(w->findBar, hdc);
    int eh = tm.tmHeight;
    int ey = (L.box.top + L.box.bottom - eh) / 2;
    // 件数は右寄せで描く。幅は "999 / 999" が入る分を空けておく（件数が変わるたびに入力欄の幅が変わらないように）
    HDC mdc = GetDC(w->findBar);
    HGDIOBJ mo = SelectObject(mdc, f.ui);
    SIZE cw = {};
    GetTextExtentPoint32W(mdc, L"999 / 999", 9, &cw);
    SelectObject(mdc, mo);
    ReleaseDC(w->findBar, mdc);
    L.count = { L.box.right - f.S(10) - cw.cx, L.box.top, L.box.right - f.S(10), L.box.bottom };
    L.edit = { L.icon.right, ey, std::max((int)L.icon.right + f.S(40), (int)L.count.left - f.S(8)), ey + eh };
    return L;
}

// 検索欄のどのボタンの上か（0 なし / 1 前へ / 2 次へ / 3 ×）
int FindHitTest(MainWindow* w, POINT pt) {
    FindLayout L = GetFindLayout(w);
    if (PtInRect(&L.prev, pt)) return 1;
    if (PtInRect(&L.next, pt)) return 2;
    if (PtInRect(&L.close, pt)) return 3;
    return 0;
}

// 今の一致が見えるようにスクロールする。
// 今の一致が閉じた <details> の中なら、開いて組み直す（back なら、その中の最後の一致へ）
void RevealFind(MainWindow* w, bool back = false) {
    Document* d = w->Active();
    if (!d) return;
    for (int guard = 0; guard < 64; ++guard) {
        int idx = d->findCur, oldN = (int)d->findMatches.size();
        if (!d->OpenFindDetails()) break;
        RefreshView(w);
        if (back && d->findCur == idx)
            d->findCur = std::min(idx + (int)d->findMatches.size() - oldN, (int)d->findMatches.size() - 1);
    }
    HDC hdc = GetDC(w->view);
    int y = d->RevealFind(hdc, ViewHeight(w));
    ReleaseDC(w->view, hdc);
    ScrollTo(w, y);
    InvalidateRect(w->view, nullptr, FALSE);
    InvalidateRect(w->findBar, nullptr, FALSE);
}

std::wstring FindText(MainWindow* w) {
    int n = GetWindowTextLengthW(w->findEdit);
    std::wstring t(n, L'\0');
    if (n > 0) GetWindowTextW(w->findEdit, &t[0], n + 1);
    return t;
}

// 入力が変わったら探し直す
void OnFindChanged(MainWindow* w) {
    Document* d = w->Active();
    if (!d) { InvalidateRect(w->findBar, nullptr, FALSE); return; }
    std::wstring q = FindText(w);
    if (q.empty()) d->ClearFind();
    else d->SetFind(q);
    RevealFind(w);
}

// タブを切り替えたとき：検索欄が開いていれば同じ語で探す（スクロールはしない）。閉じていれば消す
void ApplyFindToActive(MainWindow* w) {
    Document* d = w->Active();
    if (!d) return;
    if (!w->findOpen) {
        if (!d->findQuery.empty()) d->ClearFind();
        return;
    }
    std::wstring q = FindText(w);
    if (q != d->findQuery) {
        if (q.empty()) d->ClearFind();
        else d->SetFind(q);
    }
    InvalidateRect(w->findBar, nullptr, FALSE);
}

void OpenFind(MainWindow* w) {
    bool wasOpen = w->findOpen;
    w->findOpen = true;
    LayoutMain(w);
    // 選択中の短い文字（1行）があれば、それを検索語にする
    Document* d = w->Active();
    std::wstring sel = d ? d->SelectedText() : L"";
    if (!sel.empty() && sel.size() <= 200 && sel.find_first_of(L"\r\n") == std::wstring::npos) {
        SetWindowTextW(w->findEdit, sel.c_str());   // EN_CHANGE で探す
    } else if (!wasOpen) {
        OnFindChanged(w);   // 前回の語が残っていれば探し直す
    }
    SetFocus(w->findEdit);
    SendMessageW(w->findEdit, EM_SETSEL, 0, -1);
    InvalidateRect(w->findBar, nullptr, FALSE);
}

void CloseFind(MainWindow* w) {
    if (!w->findOpen) return;
    w->findOpen = false;
    if (Document* d = w->Active()) d->SelectCurrentFind();   // 閉じたら今の一致を選択（Ctrl+C できる）
    for (auto& t : w->tabs) t->ClearFind();
    LayoutMain(w);
    SetFocus(w->view);
    InvalidateRect(w->view, nullptr, FALSE);
}

void StepFind(MainWindow* w, int dir) {
    if (!w->findOpen) { OpenFind(w); return; }
    Document* d = w->Active();
    if (!d || d->findMatches.empty()) return;
    d->StepFind(dir);
    RevealFind(w, dir < 0);
}

// 入力欄：Enter / Shift+Enter で次・前、Esc で閉じる、Ctrl+A で全選択
LRESULT CALLBACK FindEditProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    MainWindow* w = FromHwnd(GetAncestor(hwnd, GA_ROOT));
    if (w) {
        if (msg == WM_KEYDOWN) {
            if (wp == VK_RETURN) { StepFind(w, GetKeyState(VK_SHIFT) < 0 ? -1 : 1); return 0; }
            if (wp == VK_ESCAPE) { CloseFind(w); return 0; }
            if (wp == 'A' && GetKeyState(VK_CONTROL) < 0) { SendMessageW(hwnd, EM_SETSEL, 0, -1); return 0; }
        }
        if (msg == WM_CHAR && (wp == L'\r' || wp == 27 || wp == 1)) return 0;   // ビープ音を鳴らさない
    }
    return CallWindowProcW(g_editProc, hwnd, msg, wp, lp);
}

LRESULT CALLBACK FindBarProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    MainWindow* w = FromHwnd(GetParent(hwnd));
    switch (msg) {
    case WM_CREATE: {
        HWND e = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                 0, 0, 0, 0, hwnd, nullptr, g_inst, nullptr);
        g_editProc = (WNDPROC)SetWindowLongPtrW(e, GWLP_WNDPROC, (LONG_PTR)FindEditProc);
        if (w) w->findEdit = e;
        return 0;
    }
    case WM_SIZE:
        if (w && w->findEdit) {
            SendMessageW(w->findEdit, WM_SETFONT, (WPARAM)w->fonts.ui, FALSE);
            FindLayout L = GetFindLayout(w);
            MoveWindow(w->findEdit, L.edit.left, L.edit.top, L.edit.right - L.edit.left,
                       L.edit.bottom - L.edit.top, TRUE);
        }
        return 0;

    case WM_COMMAND:
        if (w && HIWORD(wp) == EN_CHANGE) OnFindChanged(w);
        if (w && (HIWORD(wp) == EN_SETFOCUS || HIWORD(wp) == EN_KILLFOCUS))
            InvalidateRect(hwnd, nullptr, FALSE);   // 枠の色を変える
        return 0;

    case WM_CTLCOLOREDIT:
        SetBkColor((HDC)wp, g_col.editBg);
        SetTextColor((HDC)wp, g_col.tabTextAct);
        SetDCBrushColor((HDC)wp, g_col.editBg);
        return (LRESULT)GetStockObject(DC_BRUSH);

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        if (w) {
            const Fonts& f = w->fonts;
            RECT rc;
            GetClientRect(hwnd, &rc);
            FindLayout L = GetFindLayout(w);
            auto fill = [&](RECT r, COLORREF c) {
                SetDCBrushColor(hdc, c);
                FillRect(hdc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
            };
            fill(rc, g_col.barBg);
            fill({ 0, 0, rc.right, std::max(1, f.S(1)) }, g_col.barLine);

            // 入力欄の枠（入力中はピンク）
            bool focus = GetFocus() == w->findEdit;
            int t = std::max(1, f.S(1));
            fill(L.box, focus ? g_col.findAccent : g_col.barLine);
            fill({ L.box.left + t, L.box.top + t, L.box.right - t, L.box.bottom - t }, g_col.editBg);

            // 件数
            SetBkMode(hdc, TRANSPARENT);
            HGDIOBJ oldFont = SelectObject(hdc, f.ui);
            Document* d = w->Active();
            std::wstring msgText;
            COLORREF col = g_col.tabText;
            if (d && !d->findQuery.empty()) {
                if (d->findMatches.empty()) { msgText = L"0 / 0"; col = g_col.findAccent; }   // 見つからないときはピンク
                else msgText = std::to_wstring(d->findCur + 1) + L" / " +
                               std::to_wstring(d->findMatches.size());
            }
            SetTextColor(hdc, col);
            RECT cr = L.count;
            DrawTextW(hdc, msgText.c_str(), -1, &cr, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_END_ELLIPSIS);

            // 虫眼鏡（入力欄の頭。アイコン SVG の search.svg。読めないときは GDI で丸と柄を描く）
            const int iconN = f.S(16);
            if (!DrawSvgIcon(hdc, kIconSearch, L.icon.left + (L.icon.right - L.icon.left - iconN) / 2 + f.S(1),
                             (L.icon.top + L.icon.bottom - iconN) / 2, iconN, g_col.tabText, g_col.tabText)) {
                int r = f.S(5);
                int cx = L.icon.left + f.S(13), cy = (L.icon.top + L.icon.bottom) / 2 - f.S(1);
                HPEN pen = CreatePen(PS_SOLID, std::max(1, f.S(3) / 2), g_col.tabText);
                HGDIOBJ op = SelectObject(hdc, pen);
                HGDIOBJ ob = SelectObject(hdc, GetStockObject(NULL_BRUSH));
                Ellipse(hdc, cx - r, cy - r, cx + r + 1, cy + r + 1);
                int d0 = r * 7 / 10;   // 丸の右下（45°）から柄を出す
                MoveToEx(hdc, cx + d0 + 1, cy + d0 + 1, nullptr);
                LineTo(hdc, cx + d0 + f.S(5), cy + d0 + f.S(5));
                SelectObject(hdc, ob);
                SelectObject(hdc, op);
                DeleteObject(pen);
            }

            // ▼（次へ）▲（前へ）：言語に関係なく同じ形（Chrome などと同じ）。
            // 描き方はタブ列の ◀▶ と同じ（ふだんは背景なし、乗ると角丸の背景。一致が無いときは三角を薄く）
            bool can = d && !d->findMatches.empty();
            auto button = [&](RECT r, bool down, int id) {
                if (can && w->findHot == id) AaRoundRect(hdc, r, (float)f.S(3), g_col.tabHover);
                int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
                int hw = f.S(5), hh = f.S(4);
                int tip = down ? cy + hh : cy - hh, base = down ? cy - hh : cy + hh;
                POINT tri[3] = { { cx, tip }, { cx - hw, base }, { cx + hw, base } };
                AaPolygon(hdc, tri, 3, can ? g_col.tabText : g_col.arrowOff);
            };
            button(L.next, true, 2);
            button(L.prev, false, 1);

            // ×（タブの × と同じ描き方）
            if (w->findHot == 3) fill(L.close, g_col.closeHover);
            int cx = (L.close.left + L.close.right) / 2, cy = (L.close.top + L.close.bottom) / 2;
            DrawCross(hdc, f, cx, cy, f.S(5), g_col.tabText);
            SelectObject(hdc, oldFont);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_MOUSEMOVE:
        if (w) {
            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            int hot = FindHitTest(w, pt);
            if (hot != w->findHot) {
                w->findHot = hot;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            if (!w->findTracking) {
                TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
                TrackMouseEvent(&tme);
                w->findTracking = true;
            }
        }
        return 0;

    case WM_MOUSELEAVE:
        if (w) {
            w->findTracking = false;
            if (w->findHot) { w->findHot = 0; InvalidateRect(hwnd, nullptr, FALSE); }
        }
        return 0;

    case WM_LBUTTONDOWN:
        if (w) {
            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            switch (FindHitTest(w, pt)) {
            case 1: StepFind(w, -1); SetFocus(w->findEdit); break;
            case 2: StepFind(w, 1); SetFocus(w->findEdit); break;
            case 3: w->findHot = 0; CloseFind(w); break;
            default: SetFocus(w->findEdit); break;   // 欄のどこを押しても入力できるように
            }
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void UpdateTitle(MainWindow* w) {
    Document* d = w->Active();
    // Sublime Text と同じく、フルパスを出す（同じ名前のファイルでも場所が分かるように）
    std::wstring t = d ? d->path + L" - " + kAppName : std::wstring(kAppName);
    SetWindowTextW(w->hwnd, t.c_str());
}

void LayoutTabs(MainWindow* w) {
    RECT rc;
    GetClientRect(w->hwnd, &rc);
    const Fonts& f = w->fonts;
    int n = (int)w->tabs.size();
    w->tabRects.assign(n, RECT{});
    w->closeRects.assign(n, RECT{});
    w->tabVis.assign(n, RECT{});
    w->tabMarker.assign(n, 0);
    int top = f.S(6), bottom = w->TabBarH();

    // 左端に ◀▶（Sublime Text と同じ）。いつも同じ場所にあるよう、常に出す
    int aw = f.S(22), ax = f.S(4);
    w->arrowRects[0] = { ax, top + f.S(3), ax + aw, bottom - f.S(5) };
    w->arrowRects[1] = { ax + aw, top + f.S(3), ax + 2 * aw, bottom - f.S(5) };
    w->tabAreaL = ax + 2 * aw + f.S(8);
    w->tabAreaR = std::max(w->tabAreaL, (int)rc.right - f.S(6));
    if (n == 0) {
        w->tabFirst = w->tabMaxFirst = 0;
        w->tabVisLast = -1;
        return;
    }

    // 入るなら最大 220 まで広げ、入らなければ 120 まで縮める。
    // それでも入らなければ、隠れたタブを端に細い縦線（1枚に1本）で並べる
    const int m = f.S(5);   // 縦線1本分の幅
    int avail = w->tabAreaR - w->tabAreaL;
    int tw = std::min(f.S(220), std::max(f.S(120), avail / n));
    w->tabW = tw;
    w->tabMaxFirst = 0;
    while (w->tabMaxFirst < n - 1 && (n - w->tabMaxFirst) * tw > avail - w->tabMaxFirst * m)
        w->tabMaxFirst++;
    w->tabFirst = std::min(std::max(w->tabFirst, 0), w->tabMaxFirst);
    const int first = w->tabFirst;

    auto marker = [&](int i, int x) {
        w->tabRects[i] = w->tabVis[i] = { x, top, x + m, bottom };
        w->tabMarker[i] = 1;
    };
    auto full = [&](int i, int x, int visRight) {
        RECT r = { x, top, x + tw, bottom };
        w->tabRects[i] = r;
        w->tabVis[i] = { x, top, std::min(x + tw, visRight), bottom };
        int cs = f.S(18);
        int cx = r.right - f.S(8) - cs;
        int cy = (r.top + r.bottom - cs) / 2;
        if (cx + cs <= visRight) w->closeRects[i] = { cx, cy, cx + cs, cy + cs };   // 切れたタブには × を付けない
    };

    int x = w->tabAreaL;
    for (int i = 0; i < first; ++i, x += m) marker(i, x);   // 左に隠れたタブ

    // 全部見えるタブの数 k（残りは右端の縦線にする）
    int rest = n - first;
    int k = rest;
    while (k > 1 && k * tw + (rest - k) * m > w->tabAreaR - x) k--;
    for (int i = first; i < first + k; ++i, x += tw) full(i, x, w->tabAreaR);
    w->tabVisLast = first + k - 1;

    int j = first + k;
    if (j < n) {
        // 縦線の手前に余りがあれば、次のタブを途中で切れた形で見せる（縦線1本分の場所も使う）
        int leftover = w->tabAreaR - x - (n - j) * m;
        if (leftover > f.S(24)) {
            int visRight = x + leftover + m;
            full(j, x, visRight);
            x = visRight;
            ++j;
        } else {
            x = w->tabAreaR - (n - j) * m;   // 縦線は右端にそろえる
        }
        for (; j < n; ++j, x += m) marker(j, x);
    }
}

void InvalidateTabBar(MainWindow* w) {
    RECT rc;
    GetClientRect(w->hwnd, &rc);
    rc.bottom = w->TabBarH();
    InvalidateRect(w->hwnd, &rc, FALSE);
}

int HitTab(MainWindow* w, POINT pt, bool* onClose) {
    *onClose = false;
    if (pt.x < w->tabAreaL || pt.x >= w->tabAreaR) return -1;   // 端で切れて見えない部分は対象外
    for (int i = 0; i < (int)w->tabVis.size(); ++i) {
        if (PtInRect(&w->tabVis[i], pt)) {   // 縦線のタブも押せる（そのタブに切り替わる）
            *onClose = PtInRect(&w->closeRects[i], pt) != FALSE;
            return i;
        }
    }
    return -1;
}

// ◀ (0) / ▶ (1) のどちらの上か（なければ -1）
int HitArrow(MainWindow* w, POINT pt) {
    for (int k = 0; k < 2; ++k)
        if (PtInRect(&w->arrowRects[k], pt)) return k;
    return -1;
}

// ◀▶ は前・次のタブへの切り替え（Ctrl+Shift+Tab / Ctrl+Tab と同じ）。タブが1つなら押せない
bool ArrowEnabled(MainWindow* w, int) {
    return w->tabs.size() > 1;
}

// ----------------------------------------------------------------------
// タブのツールチップ（フルパス）。見た目をそろえるため自前で描く
// ----------------------------------------------------------------------

const wchar_t kTipClass[] = L"MdViewTabTip";
HWND g_tip = nullptr;
MainWindow* g_tipOwner = nullptr;
std::wstring g_tipText;

LRESULT CALLBACK TipProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCHITTEST) return HTTRANSPARENT;
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        Fill(hdc, rc, g_col.tipBorder);
        RECT in = { rc.left + 1, rc.top + 1, rc.right - 1, rc.bottom - 1 };
        Fill(hdc, in, g_col.tabActive);
        if (MainWindow* o = g_tipOwner) {
            HGDIOBJ old = SelectObject(hdc, o->fonts.ui);
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, g_col.tabTextAct);
            RECT tr = { in.left + o->fonts.S(8), in.top, in.right - o->fonts.S(8), in.bottom };
            DrawTextW(hdc, g_tipText.c_str(), -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
            SelectObject(hdc, old);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void HideTip(MainWindow* w) {
    KillTimer(w->hwnd, kTipTimer);
    if (g_tip && IsWindowVisible(g_tip)) ShowWindow(g_tip, SW_HIDE);
    g_tipOwner = nullptr;
}

// マウスが乗っているタブのフルパスを、タブのすぐ下に出す
void ShowTip(MainWindow* w, int i) {
    if (i < 0 || i >= (int)w->tabs.size()) return;
    if (!g_tip) {
        g_tip = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, kTipClass, L"",
                                WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, g_inst, nullptr);
        if (!g_tip) return;
    }
    g_tipOwner = w;
    g_tipText = w->tabs[i]->path;
    const Fonts& f = w->fonts;

    HDC hdc = GetDC(g_tip);
    HGDIOBJ old = SelectObject(hdc, f.ui);
    SIZE sz{};
    GetTextExtentPoint32W(hdc, g_tipText.c_str(), (int)g_tipText.size(), &sz);
    SelectObject(hdc, old);
    ReleaseDC(g_tip, hdc);
    int tw = sz.cx + f.S(16) + 2, th = sz.cy + f.S(10);

    POINT cur;
    GetCursorPos(&cur);
    POINT below = { 0, w->tabRects[i].bottom + f.S(4) };
    ClientToScreen(w->hwnd, &below);
    int x = cur.x, y = below.y;
    MONITORINFO mi = { sizeof(mi) };
    if (GetMonitorInfoW(MonitorFromPoint(cur, MONITOR_DEFAULTTONEAREST), &mi)) {
        x = std::max((int)mi.rcWork.left, std::min(x, (int)mi.rcWork.right - tw));
        y = std::min(y, (int)mi.rcWork.bottom - th);
    }
    SetWindowPos(g_tip, HWND_TOPMOST, x, y, tw, th, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(g_tip, nullptr, FALSE);
}

// マウスが乗っているタブが変わったら、ツールチップを消して出し直しを待つ
void ResetTip(MainWindow* w) {
    HideTip(w);
    if (w->hoverTab >= 0 && !w->tabDragging && w->pressArrow < 0) {
        UINT ms = 500;
        SystemParametersInfoW(SPI_GETMOUSEHOVERTIME, 0, &ms, 0);
        SetTimer(w->hwnd, kTipTimer, std::max(ms, 400u), nullptr);
    }
}

// スクロールなどでタブが動いたあと、カーソルの下のタブを数え直す
void UpdateTabHover(MainWindow* w) {
    POINT pt;
    GetCursorPos(&pt);
    ScreenToClient(w->hwnd, &pt);
    RECT rc;
    GetClientRect(w->hwnd, &rc);
    bool onClose = false;
    int i = (pt.y >= 0 && pt.y < w->TabBarH() && pt.x >= 0 && pt.x < rc.right)
                ? HitTab(w, pt, &onClose) : -1;
    if (w->tabDragging) i = -1;
    if (i != w->hoverTab || onClose != w->hoverClose) {
        w->hoverTab = i;
        w->hoverClose = onClose;
        ResetTip(w);
    }
}

// 全部見える最初のタブを first にする（範囲外は収める）
void ScrollTabsTo(MainWindow* w, int first) {
    int old = w->tabFirst;
    w->tabFirst = first;
    LayoutTabs(w);   // 範囲に収める
    if (w->tabFirst == old) return;
    HideTip(w);
    UpdateTabHover(w);
    InvalidateTabBar(w);
}

// タブ i が縦線や途中で切れた形でなく、全部見えるようにする
void EnsureTabVisible(MainWindow* w, int i) {
    if (i < 0 || i >= (int)w->tabs.size()) return;
    if (i < w->tabFirst) {
        ScrollTabsTo(w, i);
        return;
    }
    int first = w->tabFirst;
    while (i > w->tabVisLast && w->tabFirst < w->tabMaxFirst) {
        w->tabFirst++;
        LayoutTabs(w);
    }
    if (w->tabFirst != first) {
        HideTip(w);
        UpdateTabHover(w);
        InvalidateTabBar(w);
    }
}

int TabWidth(MainWindow* w) {
    return w->tabW > 0 ? w->tabW : w->fonts.S(120);
}

// タブ列の上でホイールを回したら横にスクロールする（下に回すと右へ）。タブ列の上なら true
bool TabBarWheel(MainWindow* w, POINT spt, int delta, bool horizontal) {
    POINT pt = spt;
    ScreenToClient(w->hwnd, &pt);
    RECT rc;
    GetClientRect(w->hwnd, &rc);
    if (pt.y < 0 || pt.y >= w->TabBarH() || pt.x < 0 || pt.x >= rc.right) return false;
    // 1目盛りでタブ1枚分。タッチパッドの細かい量はためておく
    w->tabWheelAcc += horizontal ? delta : -delta;
    int steps = w->tabWheelAcc / WHEEL_DELTA;
    w->tabWheelAcc -= steps * WHEEL_DELTA;
    if (steps) ScrollTabsTo(w, w->tabFirst + steps);
    return true;
}

// 表示中のタブのファイルが更新されていたら、黙って読み直す（スクロール位置はそのまま）。
// 裏のタブは、表に出たとき（ActivateTab）に確かめる。
// 保存の途中などで読めなかったときは、何も出さずに次の機会に読み直す
bool ReloadIfChanged(MainWindow* w) {
    Document* d = w->Active();
    if (!d || !d->ChangedOnDisk()) return false;
    if (!d->Reload()) return false;
    RefreshView(w);
    return true;
}

void ActivateTab(MainWindow* w, int i) {
    if (i < 0 || i >= (int)w->tabs.size()) return;
    w->active = i;
    if (w->tabs[i]->ChangedOnDisk()) w->tabs[i]->Reload();
    LayoutTabs(w);
    if (!w->tabDragging) EnsureTabVisible(w, i);   // 選んだタブは見える位置へ
    InvalidateTabBar(w);
    UpdateTitle(w);
    SyncFonts(w);   // タブごとの拡大に合わせる
    RefreshView(w);
    ApplyFindToActive(w);
}

void CloseTab(MainWindow* w, int i) {
    if (i < 0 || i >= (int)w->tabs.size()) return;
    if (w->pressTab >= 0) {   // ドラッグ中に閉じられた（Ctrl+W など）場合はドラッグをやめる
        w->pressTab = -1;
        w->pressClose = false;
        w->tabDragging = false;
        if (GetCapture() == w->hwnd) ReleaseCapture();
    }
    HideTip(w);
    g_closed.push_back(w->tabs[i]->path);
    w->tabs.erase(w->tabs.begin() + i);
    if (w->tabs.empty()) w->active = -1;
    else if (i < w->active) w->active--;
    else if (w->active >= (int)w->tabs.size()) w->active = (int)w->tabs.size() - 1;
    w->hoverTab = -1;
    LayoutTabs(w);
    EnsureTabVisible(w, w->active);
    InvalidateTabBar(w);
    UpdateTitle(w);
    SyncFonts(w);   // 隣のタブの拡大に合わせる
    RefreshView(w);
}

// ドラッグ中のタブをカーソルについて動かし、中央が隣のタブの位置に入ったら並べ替える
void DragTabTo(MainWindow* w, int x) {
    int i = w->pressTab;
    int n = (int)w->tabs.size();
    if (i < 0 || i >= n) return;
    int tw = std::max(TabWidth(w), 1);
    // 動かせるのは、全部見えているタブの範囲だけ
    int vf = w->tabFirst, vl = std::max(w->tabVisLast, vf);
    int minX = w->tabRects[vf].left;
    int maxX = w->tabRects[vl].left;
    int want = x - w->tabGrabDx;
    w->tabDragLastX = x;
    w->tabDragX = std::min(std::max(want, minX), maxX);
    // 端の縦線のほうまで運んだら、タブ1枚ずつ自動でスクロールする
    int dir = 0;
    if (want < minX - tw / 3 && w->tabFirst > 0) dir = -1;
    else if (want > maxX + tw / 3 && w->tabFirst < w->tabMaxFirst) dir = 1;
    if (dir != w->tabEdgeDir) {
        w->tabEdgeDir = dir;
        if (dir) SetTimer(w->hwnd, kTabEdgeTimer, 250, nullptr);
        else KillTimer(w->hwnd, kTabEdgeTimer);
    }

    int to = std::min(std::max(vf + (w->tabDragX + tw / 2 - minX) / tw, vf), vl);
    if (to != i) {
        Document* act = w->Active();
        auto doc = std::move(w->tabs[i]);
        w->tabs.erase(w->tabs.begin() + i);
        w->tabs.insert(w->tabs.begin() + to, std::move(doc));
        for (int k = 0; k < n; ++k)
            if (w->tabs[k].get() == act) w->active = k;
        w->pressTab = to;
        LayoutTabs(w);
    }
    InvalidateTabBar(w);
}

// ----------------------------------------------------------------------
// タブをタブ列の外へドラッグしたときの半透明のタブ（ゴースト）
// ----------------------------------------------------------------------

const wchar_t kGhostClass[] = L"MdViewDragGhost";
const BYTE kGhostAlpha = 200;
HWND g_ghost = nullptr;
MainWindow* g_ghostOwner = nullptr;   // ゴーストの見た目（フォント・題名）の出どころ

LRESULT CALLBACK GhostProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCHITTEST) return HTTRANSPARENT;
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        Fill(hdc, rc, g_col.barLine);   // 1px の枠
        RECT in = { rc.left + 1, rc.top + 1, rc.right - 1, rc.bottom - 1 };
        Fill(hdc, in, g_col.tabActive);
        MainWindow* o = g_ghostOwner;
        Document* d = (o && o->pressTab >= 0 && o->pressTab < (int)o->tabs.size())
                          ? o->tabs[o->pressTab].get() : nullptr;
        if (o && d) {
            HGDIOBJ old = SelectObject(hdc, o->fonts.ui);
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, g_col.tabTextAct);
            RECT tr = { in.left + o->fonts.S(12), in.top, in.right - o->fonts.S(8), in.bottom };
            DrawTextW(hdc, d->title.c_str(), -1, &tr,
                      DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
            SelectObject(hdc, old);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ゴーストを、つかんだ位置がカーソルに来るように出す
void ShowGhost(MainWindow* w, POINT spt) {
    if (!g_ghost) {
        g_ghost = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW |
                                  WS_EX_TOPMOST | WS_EX_NOACTIVATE,
                                  kGhostClass, L"", WS_POPUP, 0, 0, 0, 0,
                                  nullptr, nullptr, g_inst, nullptr);
        if (!g_ghost) return;
        SetLayeredWindowAttributes(g_ghost, 0, kGhostAlpha, LWA_ALPHA);
    }
    const RECT& r = w->tabRects[w->pressTab];
    int gw = r.right - r.left, gh = r.bottom - r.top;
    int x = spt.x - w->tabGrabDx;
    int y = spt.y - (w->tabPressPt.y - r.top);
    bool first = (g_ghostOwner != w) || !IsWindowVisible(g_ghost);
    g_ghostOwner = w;
    SetWindowPos(g_ghost, HWND_TOPMOST, x, y, gw, gh,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    if (first) InvalidateRect(g_ghost, nullptr, FALSE);
}

void HideGhost() {
    if (g_ghost && IsWindowVisible(g_ghost)) ShowWindow(g_ghost, SW_HIDE);
    g_ghostOwner = nullptr;
}

void EndTabDrag(MainWindow* w) {
    bool was = w->tabDragging;
    w->tabDragging = false;
    w->tabDetached = false;
    w->pressTab = -1;
    w->tabEdgeDir = 0;
    KillTimer(w->hwnd, kTabEdgeTimer);
    HideGhost();
    if (was) InvalidateTabBar(w);
}

// ドラッグ中のカーソルが、元のウィンドウのタブ列のあたりにあるか（あれば並べ替え、なければ外へ出す）
bool NearOwnTabBar(MainWindow* w, POINT spt) {
    POINT pt = spt;
    ScreenToClient(w->hwnd, &pt);
    RECT rc;
    GetClientRect(w->hwnd, &rc);
    int m = w->fonts.S(24);
    return pt.x >= -m && pt.x < rc.right + m && pt.y >= -m && pt.y < w->TabBarH() + m;
}

// タブを1枚取り出す（閉じたタブの履歴には入れない）
std::unique_ptr<Document> TakeTab(MainWindow* w, int i) {
    auto doc = std::move(w->tabs[i]);
    w->tabs.erase(w->tabs.begin() + i);
    if (w->tabs.empty()) w->active = -1;
    else if (i < w->active) w->active--;
    else if (w->active >= (int)w->tabs.size()) w->active = (int)w->tabs.size() - 1;
    w->hoverTab = -1;
    LayoutTabs(w);
    InvalidateTabBar(w);
    UpdateTitle(w);
    SyncFonts(w);
    RefreshView(w);
    return doc;
}

void InsertTab(MainWindow* w, int at, std::unique_ptr<Document> doc) {
    at = std::min(std::max(at, 0), (int)w->tabs.size());
    w->tabs.insert(w->tabs.begin() + at, std::move(doc));
    ActivateTab(w, at);
}

// タブ列の外で離したとき：他の mdview ウィンドウの上ならそこへ移し、それ以外なら新しいウィンドウにする
void DropTabOutside(MainWindow* w, int i, POINT spt) {
    if (i < 0 || i >= (int)w->tabs.size()) return;

    MainWindow* target = MainFromRoot(GetAncestor(WindowFromPoint(spt), GA_ROOT));

    if (target && target != w) {
        // 他のウィンドウへ。タブ列の上ならその位置、本文の上なら末尾に入れる
        POINT pt = spt;
        ScreenToClient(target->hwnd, &pt);
        int at = (int)target->tabs.size();
        if (pt.y < target->TabBarH()) {
            at = 0;
            for (const RECT& r : target->tabRects)
                if (pt.x > (r.left + r.right) / 2) ++at;
        }
        InsertTab(target, at, TakeTab(w, i));
        BringToFront(target);
        SetFocus(target->view);
        if (w->tabs.empty()) PostMessageW(w->hwnd, WM_CLOSE, 0, 0);
        return;
    }
    if (target == w) return;   // 自分の本文の上で離した：何もしない

    // つかんだタブの位置がカーソルに来るように、ウィンドウの左上を決める
    UINT dpi = GetDpiForWindow(w->hwnd);
    RECT adj = {};
    AdjustWindowRectExForDpi(&adj, WS_OVERLAPPEDWINDOW, TRUE, WS_EX_ACCEPTFILES, dpi);
    int x = spt.x - (w->tabAreaL + w->tabGrabDx) + adj.left;
    int y = spt.y - w->tabPressPt.y + adj.top;
    HMONITOR mon = MonitorFromPoint(spt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = { sizeof(mi) };
    if (GetMonitorInfoW(mon, &mi)) y = std::max(y, (int)mi.rcWork.top);   // タイトルバーが画面外に出ないように

    if (w->tabs.size() == 1) {
        // 1枚だけなら、新しく作らずにウィンドウごと動かす
        if (IsZoomed(w->hwnd)) ShowWindow(w->hwnd, SW_RESTORE);
        SetWindowPos(w->hwnd, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
        BringToFront(w);
        return;
    }

    WINDOWPLACEMENT wpl = { sizeof(wpl) };
    GetWindowPlacement(w->hwnd, &wpl);   // 最大化中でも、元に戻したときの大きさを使う
    int cw = wpl.rcNormalPosition.right - wpl.rcNormalPosition.left;
    int ch = wpl.rcNormalPosition.bottom - wpl.rcNormalPosition.top;

    MainWindow* nw = CreateMainWindow();
    if (!nw) return;
    SetWindowPos(nw->hwnd, nullptr, x, y, cw, ch, SWP_NOZORDER | SWP_NOACTIVATE);
    InsertTab(nw, 0, TakeTab(w, i));
    ShowWindow(nw->hwnd, SW_SHOWNORMAL);
    BringToFront(nw);
    SetFocus(nw->view);
}

void PaintTabBar(MainWindow* w, HDC hdc) {
    RECT rc;
    GetClientRect(w->hwnd, &rc);
    const Fonts& f = w->fonts;
    int W = rc.right, H = w->TabBarH();
    if (W <= 0 || H <= 0) return;

    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, W, H);
    HGDIOBJ oldBmp = SelectObject(mem, bmp);
    HGDIOBJ oldFont = SelectObject(mem, f.ui);
    SetBkMode(mem, TRANSPARENT);

    Fill(mem, { 0, 0, W, H }, g_col.barBg);
    Fill(mem, { 0, H - 1, W, H }, g_col.barLine);

    // ◀▶（区切り線は付けない。隠れたタブの縦線と見分けがつかなくなるため）
    for (int k = 0; k < 2; ++k) {
        const RECT& a = w->arrowRects[k];
        bool on = ArrowEnabled(w, k);
        if (on && (k == w->hoverArrow || k == w->pressArrow))
            AaRoundRect(mem, a, (float)f.S(3), k == w->pressArrow ? g_col.closeHover : g_col.tabHover);
        int cx = (a.left + a.right) / 2, cy = (a.top + a.bottom) / 2;
        int hw = f.S(4), hh = f.S(5);
        int tip = (k == 0) ? cx - hw : cx + hw, base = (k == 0) ? cx + hw : cx - hw;
        POINT tri[3] = { { tip, cy }, { base, cy - hh }, { base, cy + hh } };
        AaPolygon(mem, tri, 3, on ? g_col.tabText : g_col.arrowOff);
    }
    // タブは範囲の中だけに描く（入りきらないタブは端で切れる）
    IntersectClipRect(mem, w->tabAreaL, 0, w->tabAreaR, H);

    // ドラッグ中のタブは他のタブの上に重ねて、カーソル位置に描く
    int dragged = w->tabDragging ? w->pressTab : -1;
    int n = (int)w->tabs.size();
    for (int k = 0; k <= n; ++k) {
        int i = (k < n) ? k : dragged;
        if (i < 0 || (k < n && i == dragged)) continue;
        if (w->tabMarker[i] && i != dragged) {
            // 隠れているタブ：細い縦線1本（開いているタブの数がいつも分かるように）
            const RECT& m = w->tabRects[i];
            int lx = (m.left + m.right) / 2;
            COLORREF c = (i == w->active || i == w->hoverTab) ? g_col.tabText : g_col.marker;
            Fill(mem, { lx, m.top + f.S(5), lx + std::max(1, f.S(1)), m.bottom - f.S(7) }, c);
            continue;
        }
        RECT r = w->tabRects[i];
        RECT cr = w->closeRects[i];
        int saved = SaveDC(mem);
        if (i != dragged) {   // 途中で切れるタブは見えている範囲だけ描く
            const RECT& v = w->tabVis[i];
            IntersectClipRect(mem, v.left, v.top, v.right, v.bottom + f.S(10));
        }
        if (i == dragged) {
            int dx = w->tabDragX - r.left;
            OffsetRect(&r, dx, 0);
            OffsetRect(&cr, dx, 0);
        }
        bool act = (i == w->active);
        bool hov = (i == w->hoverTab);

        if (act) {
            // 上の角を丸めたタブ（下端は本文とつながる）
            SelectObject(mem, GetStockObject(NULL_PEN));
            SelectObject(mem, GetStockObject(DC_BRUSH));
            SetDCBrushColor(mem, g_col.tabActive);
            RoundRect(mem, r.left, r.top, r.right + 1, r.bottom + f.S(10), f.S(10), f.S(10));
        } else {
            if (hov) {
                RECT hr = { r.left + f.S(2), r.top + f.S(2), r.right - f.S(2), r.bottom - f.S(4) };
                SelectObject(mem, GetStockObject(NULL_PEN));
                SelectObject(mem, GetStockObject(DC_BRUSH));
                SetDCBrushColor(mem, g_col.tabHover);
                RoundRect(mem, hr.left, hr.top, hr.right, hr.bottom, f.S(8), f.S(8));
            }
            // 隣り合う非アクティブなタブの間の区切り線
            bool nextActive = (i + 1 == w->active);
            if (!hov && !nextActive && i + 1 < (int)w->tabs.size() && i + 1 != w->hoverTab)
                Fill(mem, { r.right - 1, r.top + f.S(8), r.right, r.bottom - f.S(8) }, g_col.barLine);
        }

        // 文字は × の手前まで（× を付けない切れたタブも同じ位置で切る）
        RECT tr = { r.left + f.S(12), r.top, r.right - f.S(8) - f.S(18) - f.S(4), r.bottom };
        SetTextColor(mem, act ? g_col.tabTextAct : g_col.tabText);
        DrawTextW(mem, w->tabs[i]->title.c_str(), -1, &tr,
                  DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);

        if ((act || hov) && !IsRectEmpty(&cr)) {
            RECT c = cr;
            if (hov && w->hoverClose) AaEllipse(mem, c, g_col.closeHover);
            int cx = (c.left + c.right) / 2, cy = (c.top + c.bottom) / 2;
            DrawCross(mem, f, cx, cy, f.S(4), g_col.tabText);
        }
        RestoreDC(mem, saved);
    }

    SelectClipRgn(mem, nullptr);
    BitBlt(hdc, 0, 0, W, H, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldFont);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

// ----------------------------------------------------------------------
// ファイルを開く
// ----------------------------------------------------------------------

bool FindOpen(const std::wstring& path, MainWindow** ow, int* oi) {
    for (MainWindow* w : g_windows) {
        for (int i = 0; i < (int)w->tabs.size(); ++i) {
            if (SamePath(w->tabs[i]->path, path)) {
                *ow = w;
                *oi = i;
                return true;
            }
        }
    }
    return false;
}

void BringToFront(MainWindow* w) {
    if (IsIconic(w->hwnd)) ShowWindow(w->hwnd, SW_RESTORE);
    SetForegroundWindow(w->hwnd);
}

// 最近使ったファイルの先頭に入れる（同じファイルは前のほうを消す）。保存できなくても黙って続ける
void AddRecent(const std::wstring& path) {
    for (size_t i = 0; i < g_recent.size(); ++i) {
        if (SamePath(g_recent[i], path)) {
            if (i == 0) return;   // すでに先頭なら書き込みもしない
            g_recent.erase(g_recent.begin() + i);
            break;
        }
    }
    g_recent.insert(g_recent.begin(), path);
    if ((int)g_recent.size() > kMaxRecent) g_recent.resize(kMaxRecent);
    SaveRecent(g_recent);
}

bool OpenFileIn(MainWindow* w, const std::wstring& raw) {
    std::wstring path = FullPath(raw);

    // すでにどこかで開いていれば、そのタブを前に出すだけ
    MainWindow* ow = nullptr;
    int oi = -1;
    if (FindOpen(path, &ow, &oi)) {
        ActivateTab(ow, oi);
        if (ow != w) BringToFront(ow);
        AddRecent(path);
        return true;
    }

    auto doc = std::make_unique<Document>();
    if (!doc->Load(path)) {
        std::wstring msg = std::wstring(T(S_OPEN_FAILED)) + L"\n" + path;
        MessageBoxW(w->hwnd, msg.c_str(), kAppName, MB_OK | MB_ICONWARNING);
        return false;
    }
    w->tabs.push_back(std::move(doc));
    ActivateTab(w, (int)w->tabs.size() - 1);
    AddRecent(path);
    return true;
}

// 最近使ったファイルのメニューの中身を作り直す（開くたびに WM_INITMENUPOPUP から呼ぶ）。
// いちばん下は必ず「一覧を消去」にする（それでこのメニューだと見分ける）
void FillRecentMenu(HMENU m) {
    while (GetMenuItemCount(m) > 0) DeleteMenu(m, 0, MF_BYPOSITION);
    for (int i = 0; i < (int)g_recent.size(); ++i) {
        std::wstring label;   // 番号は付けない（Sublime と同じく場所だけ）
        for (wchar_t c : g_recent[i]) {
            if (c == L'&') label += L'&';   // & はそのまま見せる
            label += c;
        }
        AppendMenuW(m, MF_STRING, IDM_RECENT_FIRST + i, label.c_str());
    }
    if (g_recent.empty()) AppendMenuW(m, MF_STRING | MF_GRAYED, 0, T(S_M_RECENT_EMPTY));
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING | (g_recent.empty() ? MF_GRAYED : 0), IDM_RECENT_CLEAR,
                T(S_M_RECENT_CLEAR));
}

// 終了するときに開いていたファイルを保存する（「前回のファイルを開き直す」がオンのときだけ）。
// 前に出ていたのは、最後に使ったウィンドウの前に出ていたタブ
void SaveSessionFrom(const std::vector<MainWindow*>& wins) {
    if (g_sessionSaved || !g_settings.restoreTabs) return;
    g_sessionSaved = true;
    std::vector<std::wstring> list;
    int active = 0;
    for (MainWindow* x : wins) {
        if (x == g_lastActive && x->active >= 0) active = (int)list.size() + x->active;
        for (auto& d : x->tabs) list.push_back(d->path);
    }
    SaveSession(list, active);
}

// 起動したときに、前回開いていたファイルを開き直す。消えたファイルは黙って飛ばす。
// 最近使ったファイルの順は変えない
void RestoreSession(MainWindow* w) {
    if (!g_settings.restoreTabs) return;
    std::vector<std::wstring> list;
    int active = 0;
    LoadSession(&list, &active);
    if (list.empty()) return;
    std::vector<std::wstring> recent = g_recent;
    for (const std::wstring& p : list)
        if (GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES) OpenFileIn(w, p);
    if (g_recent != recent) {
        g_recent = recent;
        SaveRecent(g_recent);
    }
    // 消えたファイルを飛ばした分だけ番号がずれるので、場所で探す
    if (active >= 0 && active < (int)list.size()) {
        for (int i = 0; i < (int)w->tabs.size(); ++i) {
            if (SamePath(w->tabs[i]->path, FullPath(list[active]))) {
                ActivateTab(w, i);
                break;
            }
        }
    }
}

void OpenRecent(MainWindow* w, int i) {
    if (i < 0 || i >= (int)g_recent.size()) return;
    std::wstring p = g_recent[i];
    if (!OpenFileIn(w, p)) {
        // 開けなかった（消された・移された）ものは一覧から外す
        for (size_t k = 0; k < g_recent.size(); ++k) {
            if (SamePath(g_recent[k], p)) {
                g_recent.erase(g_recent.begin() + k);
                break;
            }
        }
        SaveRecent(g_recent);
    }
}

void OpenDialog(MainWindow* w) {
    std::vector<wchar_t> buf(32768, 0);
    OPENFILENAMEW ofn = { sizeof(ofn) };
    ofn.hwndOwner = w->hwnd;
    // 種類の欄（"名前\0拡張子\0" の並び。最後は \0 が2つ）
    std::wstring filter = std::wstring(L"Markdown (*.md;*.markdown;*.txt)") + L'\0' +
                          L"*.md;*.markdown;*.mdown;*.txt" + L'\0' +
                          T(S_FILTER_ALL) + L" (*.*)" + L'\0' + L"*.*" + L'\0';
    ofn.lpstrFilter = filter.c_str();
    ofn.lpstrFile = buf.data();
    ofn.nMaxFile = (DWORD)buf.size();
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_ALLOWMULTISELECT | OFN_EXPLORER;
    if (!GetOpenFileNameW(&ofn)) return;

    // 複数選択時は「フォルダ\0ファイル1\0ファイル2\0\0」の形で返る
    std::wstring first = buf.data();
    const wchar_t* p = buf.data() + first.size() + 1;
    if (!*p) {
        OpenFileIn(w, first);
        return;
    }
    for (; *p; p += wcslen(p) + 1) OpenFileIn(w, first + L"\\" + p);
}

void ReopenClosedTab(MainWindow* w) {
    while (!g_closed.empty()) {
        std::wstring p = g_closed.back();
        g_closed.pop_back();
        if (GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES) {
            OpenFileIn(w, p);
            return;
        }
    }
}

void ReloadActive(MainWindow* w) {
    Document* d = w->Active();
    if (!d) return;
    if (!d->Reload()) {
        MessageBoxW(w->hwnd, T(S_RELOAD_FAILED), kAppName, MB_OK | MB_ICONWARNING);
        return;
    }
    RefreshView(w);
}

// リンクを開く。Web はブラウザ、.md はタブ、その他のファイルはエクスプローラーで場所を表示
void OpenLink(MainWindow* w, std::wstring url) {
    Document* d = w->Active();
    if (!d || url.empty()) return;

    // ページ内リンク：その見出しが画面の上に来るようにスクロールする
    if (url[0] == L'#') {
        RefreshView(w);   // 見出しの位置を確実に持っておく
        int y = d->AnchorY(PercentDecode(url.substr(1)));
        if (y < 0) {
            std::wstring msg = std::wstring(T(S_ANCHOR_NOT_FOUND)) + L"\n" + url;
            MessageBoxW(w->hwnd, msg.c_str(), kAppName, MB_OK | MB_ICONINFORMATION);
            return;
        }
        ScrollTo(w, y - w->fonts.S(12));
        return;
    }

    if (StartsWithI(url, L"http://") || StartsWithI(url, L"https://") || StartsWithI(url, L"mailto:")) {
        ShellExecuteW(w->hwnd, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return;
    }

    size_t cut = url.find_first_of(L"#?");
    if (cut != std::wstring::npos) url.erase(cut);
    if (StartsWithI(url, L"file:///")) url = url.substr(8);
    url = PercentDecode(url);
    std::replace(url.begin(), url.end(), L'/', L'\\');
    if (url.empty()) return;

    bool absolute = url.size() >= 2 && (url[1] == L':' || (url[0] == L'\\' && url[1] == L'\\'));
    std::wstring target = url;
    if (!absolute) {
        size_t slash = d->path.find_last_of(L"\\/");
        std::wstring dir = (slash == std::wstring::npos) ? L"." : d->path.substr(0, slash);
        target = FullPath(dir + L"\\" + url);
    }

    DWORD attr = GetFileAttributesW(target.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) {
        std::wstring msg = std::wstring(T(S_LINK_NOT_FOUND)) + L"\n" + target;
        MessageBoxW(w->hwnd, msg.c_str(), kAppName, MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (attr & FILE_ATTRIBUTE_DIRECTORY) {
        ShellExecuteW(w->hwnd, L"open", target.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return;
    }
    size_t dot = target.find_last_of(L'.');
    std::wstring ext = (dot == std::wstring::npos) ? L"" : target.substr(dot);
    if (_wcsicmp(ext.c_str(), L".md") == 0 || _wcsicmp(ext.c_str(), L".markdown") == 0 ||
        _wcsicmp(ext.c_str(), L".mdown") == 0 || _wcsicmp(ext.c_str(), L".txt") == 0) {
        OpenFileIn(w, target);
        return;
    }
    // 画像は既定のブラウザで開く（SVG など mdview で表示できない画像も、ブラウザなら見られる）
    static const wchar_t* kImageExts[] = { L".png", L".jpg", L".jpeg", L".gif", L".bmp", L".webp",
                                           L".svg", L".ico", L".tif", L".tiff", L".avif", L".heic" };
    for (const wchar_t* e : kImageExts) {
        if (_wcsicmp(ext.c_str(), e) != 0) continue;
        wchar_t exe[MAX_PATH];
        DWORD n = ARRAYSIZE(exe);
        if (SUCCEEDED(AssocQueryStringW(ASSOCF_IS_PROTOCOL, ASSOCSTR_EXECUTABLE, L"https", L"open", exe, &n))) {
            std::wstring arg = L"\"" + target + L"\"";
            ShellExecuteW(w->hwnd, L"open", exe, arg.c_str(), nullptr, SW_SHOWNORMAL);
            return;
        }
        break;
    }
    // 実行ファイルなどを勝手に起動しないよう、場所を表示するだけにする
    std::wstring args = L"/select,\"" + target + L"\"";
    ShellExecuteW(w->hwnd, nullptr, L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
}

// ----------------------------------------------------------------------
// 拡大縮小・コピー
// ----------------------------------------------------------------------

// 拡大（Ctrl+ホイール・Ctrl++ / Ctrl+-）は、そのタブだけに効く。保存はしない
// （ふだんの大きさは設定画面で決めて保存する）。Ctrl+0 でふだんの大きさに戻る
void ApplyZoom(MainWindow* w, int px) {
    Document* d = w->Active();
    if (!d) return;
    px = std::min(std::max(px, kMinFontPx), kMaxFontPx);
    if (px == TabFontPx(d)) return;
    d->zoomPx = (px == g_settings.fontPx) ? 0 : px;
    SyncFonts(w);
    RefreshView(w);
}

// ----------------------------------------------------------------------
// 設定（「設定」メニュー）
// ----------------------------------------------------------------------

// 設定を変えたあと、すべてのウィンドウに反映する
// ウィンドウの、自前で描かない部分（タイトルバー・本文のスクロールバー）をテーマに合わせる
void ApplyWindowTheme(MainWindow* w) {
    ApplyTitleBarTheme(w->hwnd);
    // スクロールバーのダーク表示。Windows のエクスプローラーと同じ見た目を借りる（公開されていない
    // 名前だが Windows 10 1809 以降で使える。使えない Windows ではいつもの見た目のまま）
    SetWindowTheme(w->view, g_col.dark ? L"DarkMode_Explorer" : nullptr, nullptr);
    DrawMenuBar(w->hwnd);
    SetWindowPos(w->hwnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

// テーマと基準の色を作り直して、すべてのウィンドウを描き直す
void ApplyThemeToAll() {
    const bool wasDark = g_col.dark;
    const COLORREF oldBg = g_col.bg;
    ApplyColors(g_settings.theme, g_settings.accent);
    if (g_col.dark != wasDark) ApplyMenuTheme();
    for (MainWindow* w : g_windows) {
        if (g_col.dark != wasDark) ApplyWindowTheme(w);
        // 画像は透明な部分を背景色に重ねて持っているので、背景が変わったら読み直す
        if (g_col.bg != oldBg)
            for (auto& d : w->tabs) d->LoadImages();
        InvalidateRect(w->hwnd, nullptr, FALSE);
        InvalidateRect(w->view, nullptr, FALSE);
        if (w->findBar) RedrawWindow(w->findBar, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
    }
}

void ApplyLanguageToAll();

void ApplySettingsToAll() {
    ApplyThemeToAll();
    ApplyLanguageToAll();
    for (MainWindow* w : g_windows) {
        SyncFonts(w);
        RefreshView(w);
    }
}

// settings.ini に保存する。書き込めない場所なら、そのことと移し方を知らせる
// （管理者で実行を勧めないのは、ドラッグ＆ドロップなどが効かなくなるため）
void SaveSettingsOrWarn(HWND owner) {
    if (SaveSettings(g_settings)) return;
    std::wstring dir = SettingsPath();
    size_t slash = dir.find_last_of(L"\\/");
    if (slash != std::wstring::npos) dir.erase(slash);
    std::wstring msg = Tf(S_SAVE_FAILED, L"{app}", kAppName, L"{dir}", dir);
    MessageBoxW(owner, msg.c_str(), kAppName, MB_OK | MB_ICONWARNING);
}

// 「フォント...」：Windows 標準のフォントの画面で、本文の書体と大きさを選ぶ
void ChooseBodyFont(MainWindow* w) {
    HDC screen = GetDC(nullptr);
    const int sysDpi = GetDeviceCaps(screen, LOGPIXELSY);
    ReleaseDC(nullptr, screen);

    LOGFONTW lf = {};
    if (!g_settings.fontFace.empty()) {
        lstrcpynW(lf.lfFaceName, g_settings.fontFace.c_str(), LF_FACESIZE);
    } else {
        NONCLIENTMETRICSW ncm = { sizeof(ncm) };
        SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
        lstrcpynW(lf.lfFaceName, ncm.lfMessageFont.lfFaceName, LF_FACESIZE);
    }
    lf.lfHeight = -MulDiv(g_settings.fontPx, sysDpi, 96);   // 大きさは 96 DPI での px で持っている
    lf.lfWeight = FW_NORMAL;
    lf.lfCharSet = DEFAULT_CHARSET;

    CHOOSEFONTW cf = { sizeof(cf) };
    cf.hwndOwner = w->hwnd;
    cf.lpLogFont = &lf;
    // 使うのは書体と大きさだけ（スタイルの欄で太字などを選んでも本文には使わない。
    // CF_NOSTYLESEL にするとサンプルが表示されなくなるので付けない）。大きさは 9〜40px（7〜30pt）
    cf.Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT | CF_NOVERTFONTS |
               CF_NOSCRIPTSEL | CF_LIMITSIZE;
    cf.nSizeMin = 7;
    cf.nSizeMax = 30;
    if (!ChooseFontW(&cf)) return;   // キャンセル

    // ポイント（10 倍の値）を 96 DPI での px にする（12pt = 16px）
    int px = (cf.iPointSize * 96 + 360) / 720;
    g_settings.fontPx = std::min(std::max(px, kMinFontPx), kMaxFontPx);
    g_settings.fontFace = lf.lfFaceName;
    ApplySettingsToAll();
    SaveSettingsOrWarn(w->hwnd);
}

// 「コードのフォント...」：コードブロックとインラインコードの書体を選ぶ。
// 字下げや縦の並びが崩れないよう、等幅の書体だけを出す。大きさは本文に合わせるので選ばない
void ChooseCodeFont(MainWindow* w) {
    LOGFONTW lf = {};
    lstrcpynW(lf.lfFaceName, g_settings.codeFace.empty() ? L"Consolas" : g_settings.codeFace.c_str(),
              LF_FACESIZE);
    lf.lfHeight = -MulDiv(g_settings.fontPx, 90, 100);
    lf.lfWeight = FW_NORMAL;
    lf.lfCharSet = DEFAULT_CHARSET;

    CHOOSEFONTW cf = { sizeof(cf) };
    cf.hwndOwner = w->hwnd;
    cf.lpLogFont = &lf;
    cf.Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT | CF_NOVERTFONTS | CF_NOSCRIPTSEL |
               CF_FIXEDPITCHONLY | CF_NOSIZESEL;
    if (!ChooseFontW(&cf)) return;   // キャンセル

    // Consolas を選んだら空（＝最初の状態）として保存する
    g_settings.codeFace = (lstrcmpiW(lf.lfFaceName, L"Consolas") == 0) ? L"" : lf.lfFaceName;
    ApplySettingsToAll();
    SaveSettingsOrWarn(w->hwnd);
}

// 「デフォルトに戻す」：設定をすべて最初の状態にする（タブごとの拡大はそのまま）
// ふつうのウィンドウの大きさ。横 960、縦 820（96 DPI での px）。
// 縦は画面の作業領域の 9 割まで（ノートパソコンで上下いっぱいにならないように）。横も画面に収める
void DefaultWindowSize(UINT dpi, const RECT& work, int* cw, int* ch) {
    *cw = MulDiv(960, dpi, 96);
    *ch = MulDiv(820, dpi, 96);
    if (work.right > work.left && work.bottom > work.top) {
        *cw = std::min(*cw, (int)(work.right - work.left));
        *ch = std::min(*ch, (int)(work.bottom - work.top) * 9 / 10);
    }
}

// ウィンドウをふつうの大きさに戻す（「デフォルトに戻す」）。最大化していたら元に戻してから。位置はそのまま
void ResetWindowSize(MainWindow* w) {
    if (IsZoomed(w->hwnd) || IsIconic(w->hwnd)) ShowWindow(w->hwnd, SW_RESTORE);
    int cw = 0, ch = 0;
    MONITORINFO mi = { sizeof(mi) };
    RECT work = {};
    if (GetMonitorInfoW(MonitorFromWindow(w->hwnd, MONITOR_DEFAULTTONEAREST), &mi)) work = mi.rcWork;
    DefaultWindowSize(GetDpiForWindow(w->hwnd), work, &cw, &ch);
    SetWindowPos(w->hwnd, nullptr, 0, 0, cw, ch, SWP_NOMOVE | SWP_NOZORDER);
}

void ResetSettings(MainWindow* w) {
    int r = MessageBoxW(w->hwnd, T(S_RESET_CONFIRM), kAppName,
                        MB_OKCANCEL | MB_ICONQUESTION | MB_DEFBUTTON2);
    if (r != IDOK) return;
    g_settings = Settings();   // ウィンドウの大きさも含めて、全部最初の状態に戻す
    for (MainWindow* x : g_windows) ResetWindowSize(x);
    ApplySettingsToAll();
    SaveSettingsOrWarn(w->hwnd);
}

HMENU BuildMenu();

// 言語を変えたあと、メニュー・画面の文字・書体・文書（"[画像: …]" などの文字）を作り直す
void ApplyLanguageToAll() {
    const int before = CurrentLanguage();
    SetLanguage(g_settings.language);
    if (CurrentLanguage() == before) return;
    for (MainWindow* w : g_windows) {
        HMENU old = GetMenu(w->hwnd);
        SetMenu(w->hwnd, BuildMenu());
        if (old) DestroyMenu(old);
        // 画面の文字の書体は言語で変わる（中国語は Microsoft YaHei UI など）
        w->fonts.Create(w->fonts.dpi, w->fonts.basePx, w->fonts.face, w->fonts.codeFace);
        SendMessageW(w->findEdit, WM_SETFONT, (WPARAM)w->fonts.ui, FALSE);
        for (auto& d : w->tabs) d->Reload();   // 文書の中の "[画像: …]" などを今の言語で作り直す
        LayoutTabs(w);
        LayoutMain(w);
        InvalidateRect(w->hwnd, nullptr, FALSE);
        if (w->findBar) RedrawWindow(w->findBar, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
        RefreshView(w);
        InvalidateRect(w->view, nullptr, FALSE);
    }
}

// 「言語」：Windows に合わせる / 日本語 / English …
void SetLang(MainWindow* w, int lang) {
    if (g_settings.language == lang) return;
    g_settings.language = lang;
    ApplyLanguageToAll();
    SaveSettingsOrWarn(w->hwnd);
}

// 「テーマ」：ライト / ダーク / Windows に合わせる
void SetTheme(MainWindow* w, int mode) {
    if (g_settings.theme == mode) return;
    g_settings.theme = mode;
    ApplyThemeToAll();
    SaveSettingsOrWarn(w->hwnd);
}

// 「基準の色...」：Windows 標準の色の画面で選ぶ。リンク・選択・表の見出しなどはこの色から計算する
void ChooseAccent(MainWindow* w) {
    // 「作成した色」の欄。こちらからは何も入れない（白のまま）。起動中だけ覚えておく
    static COLORREF custom[16] = {
        RGB(255,255,255), RGB(255,255,255), RGB(255,255,255), RGB(255,255,255),
        RGB(255,255,255), RGB(255,255,255), RGB(255,255,255), RGB(255,255,255),
        RGB(255,255,255), RGB(255,255,255), RGB(255,255,255), RGB(255,255,255),
        RGB(255,255,255), RGB(255,255,255), RGB(255,255,255), RGB(255,255,255) };
    CHOOSECOLORW cc = { sizeof(cc) };
    cc.hwndOwner = w->hwnd;
    cc.rgbResult = g_settings.accent;
    cc.lpCustColors = custom;
    cc.Flags = CC_RGBINIT | CC_ANYCOLOR;
    if (!ChooseColorW(&cc)) return;   // キャンセル
    if (cc.rgbResult == g_settings.accent) return;
    g_settings.accent = cc.rgbResult;
    ApplyThemeToAll();
    SaveSettingsOrWarn(w->hwnd);
}

void SetClipboardText(HWND owner, const std::wstring& t) {
    if (!OpenClipboard(owner)) return;
    EmptyClipboard();
    size_t bytes = (t.size() + 1) * sizeof(wchar_t);
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (h) {
        memcpy(GlobalLock(h), t.c_str(), bytes);
        GlobalUnlock(h);
        if (!SetClipboardData(CF_UNICODETEXT, h)) GlobalFree(h);
    }
    CloseClipboard();
}

void CopySelection(MainWindow* w) {
    Document* d = w->Active();
    if (d && d->HasSelection()) SetClipboardText(w->hwnd, d->SelectedText());
}

// 横スクロール（Shift+ホイール・横ホイール）。コードブロックの上でなければ false
bool ScrollCodeAtCursor(MainWindow* w, int dx) {
    Document* d = w->Active();
    if (!d) return false;
    POINT pt;
    GetCursorPos(&pt);
    ScreenToClient(w->view, &pt);
    int bi = d->CodeBoxAt(pt.x, pt.y + d->scrollY);
    if (bi < 0) return false;
    if (d->ScrollCodeBox(bi, d->codeBoxes[bi].scrollX + dx))
        InvalidateRect(w->view, nullptr, FALSE);
    return true;
}

// ----------------------------------------------------------------------
// メニュー・ショートカット
// ----------------------------------------------------------------------

HMENU BuildMenu() {
    HMENU bar = CreateMenu();

    HMENU file = CreatePopupMenu();
    AppendMenuW(file, MF_STRING, IDM_OPEN, T(S_M_OPEN));
    HMENU recent = CreatePopupMenu();   // 中身は WM_INITMENUPOPUP で作る
    AppendMenuW(recent, MF_STRING, IDM_RECENT_CLEAR, T(S_M_RECENT_CLEAR));
    AppendMenuW(file, MF_POPUP, (UINT_PTR)recent, T(S_M_RECENT));
    AppendMenuW(file, MF_STRING, IDM_NEW_WINDOW, T(S_M_NEW_WINDOW));
    AppendMenuW(file, MF_STRING, IDM_RELOAD, T(S_M_RELOAD));
    AppendMenuW(file, MF_STRING, IDM_REOPEN_TAB, T(S_M_REOPEN_TAB));
    AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(file, MF_STRING, IDM_CLOSE_TAB, T(S_M_CLOSE_TAB));
    AppendMenuW(file, MF_STRING, IDM_CLOSE_WINDOW, T(S_M_CLOSE_WINDOW));
    AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(file, MF_STRING, IDM_PRINT, T(S_M_PRINT));
    AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(file, MF_STRING, IDM_EXIT, T(S_M_EXIT));
    AppendMenuW(bar, MF_POPUP, (UINT_PTR)file, T(S_M_FILE));

    HMENU edit = CreatePopupMenu();
    AppendMenuW(edit, MF_STRING, IDM_COPY, T(S_M_COPY));
    AppendMenuW(edit, MF_STRING, IDM_SELECT_ALL, T(S_M_SELECT_ALL));
    AppendMenuW(edit, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(edit, MF_STRING, IDM_FIND, T(S_M_FIND));
    AppendMenuW(edit, MF_STRING, IDM_FIND_NEXT, T(S_M_FIND_NEXT));
    AppendMenuW(edit, MF_STRING, IDM_FIND_PREV, T(S_M_FIND_PREV));
    AppendMenuW(bar, MF_POPUP, (UINT_PTR)edit, T(S_M_EDIT));

    HMENU view = CreatePopupMenu();
    AppendMenuW(view, MF_STRING, IDM_ZOOM_IN, T(S_M_ZOOM_IN));
    AppendMenuW(view, MF_STRING, IDM_ZOOM_OUT, T(S_M_ZOOM_OUT));
    AppendMenuW(view, MF_STRING, IDM_ZOOM_RESET, T(S_M_ZOOM_RESET));
    AppendMenuW(view, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(view, MF_STRING, IDM_NEXT_TAB, T(S_M_NEXT_TAB));
    AppendMenuW(view, MF_STRING, IDM_PREV_TAB, T(S_M_PREV_TAB));
    AppendMenuW(bar, MF_POPUP, (UINT_PTR)view, T(S_M_VIEW));

    // 設定（自前の設定画面は作らず、Windows 標準の画面とメニューで選ぶ）。
    HMENU set = CreatePopupMenu();
    HMENU theme = CreatePopupMenu();   // 選んでいるものには WM_INITMENUPOPUP で印を付ける
    AppendMenuW(theme, MF_STRING, IDM_THEME_LIGHT, T(S_M_THEME_LIGHT));
    AppendMenuW(theme, MF_STRING, IDM_THEME_DARK, T(S_M_THEME_DARK));
    AppendMenuW(theme, MF_STRING, IDM_THEME_SYSTEM, T(S_M_FOLLOW_WINDOWS));
    AppendMenuW(set, MF_POPUP, (UINT_PTR)theme, T(S_M_THEME));
    AppendMenuW(set, MF_STRING, IDM_SET_FONT, T(S_M_FONT));
    AppendMenuW(set, MF_STRING, IDM_SET_CODE_FONT, T(S_M_CODE_FONT));
    AppendMenuW(set, MF_STRING, IDM_SET_COLOR, T(S_M_ACCENT));
    HMENU lang = CreatePopupMenu();   // 選んでいるものには WM_INITMENUPOPUP で印を付ける
    AppendMenuW(lang, MF_STRING, IDM_LANG_SYSTEM, T(S_M_FOLLOW_WINDOWS));
    AppendMenuW(lang, MF_SEPARATOR, 0, nullptr);
    for (int i = 0; i < kLangCount; ++i)   // 言語の名前は、その言語自身の書き方
        AppendMenuW(lang, MF_STRING, IDM_LANG_FIRST + i, LanguageName(i));
    AppendMenuW(set, MF_POPUP, (UINT_PTR)lang, T(S_M_LANGUAGE));
    AppendMenuW(set, MF_STRING, IDM_SET_RESTORE, T(S_M_RESTORE_TABS));   // 印は WM_INITMENUPOPUP で付ける
    AppendMenuW(set, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(set, MF_STRING, IDM_SET_RESET, T(S_M_RESET));
    AppendMenuW(bar, MF_POPUP, (UINT_PTR)set, T(S_M_SETTINGS));

    HMENU help = CreatePopupMenu();
    AppendMenuW(help, MF_STRING, IDM_CHECK_UPDATE, T(S_M_CHECK_UPDATE));
    AppendMenuW(help, MF_STRING, IDM_ABOUT, Tf(S_M_ABOUT, L"{app}", kAppName).c_str());
    AppendMenuW(bar, MF_POPUP, (UINT_PTR)help, T(S_M_HELP));
    return bar;
}

HACCEL BuildAccelerators() {
    std::vector<ACCEL> a = {
        { FCONTROL | FVIRTKEY, 'O', IDM_OPEN },
        { FCONTROL | FVIRTKEY, 'P', IDM_PRINT },
        { FCONTROL | FVIRTKEY, 'N', IDM_NEW_WINDOW },
        { FVIRTKEY, VK_F5, IDM_RELOAD },
        { FCONTROL | FSHIFT | FVIRTKEY, 'T', IDM_REOPEN_TAB },
        { FCONTROL | FVIRTKEY, 'W', IDM_CLOSE_TAB },
        { FCONTROL | FVIRTKEY, VK_F4, IDM_CLOSE_TAB },
        { FCONTROL | FSHIFT | FVIRTKEY, 'W', IDM_CLOSE_WINDOW },
        { FCONTROL | FVIRTKEY, 'C', IDM_COPY },
        { FCONTROL | FVIRTKEY, VK_INSERT, IDM_COPY },
        { FCONTROL | FVIRTKEY, 'A', IDM_SELECT_ALL },
        { FCONTROL | FVIRTKEY, 'F', IDM_FIND },
        { FVIRTKEY, VK_F3, IDM_FIND_NEXT },
        { FSHIFT | FVIRTKEY, VK_F3, IDM_FIND_PREV },
        { FCONTROL | FVIRTKEY, VK_TAB, IDM_NEXT_TAB },
        { FCONTROL | FSHIFT | FVIRTKEY, VK_TAB, IDM_PREV_TAB },
        { FCONTROL | FVIRTKEY, VK_NEXT, IDM_NEXT_TAB },
        { FCONTROL | FVIRTKEY, VK_PRIOR, IDM_PREV_TAB },
        { FCONTROL | FVIRTKEY, VK_OEM_PLUS, IDM_ZOOM_IN },
        { FCONTROL | FSHIFT | FVIRTKEY, VK_OEM_PLUS, IDM_ZOOM_IN },
        { FCONTROL | FVIRTKEY, VK_ADD, IDM_ZOOM_IN },
        { FCONTROL | FVIRTKEY, VK_OEM_MINUS, IDM_ZOOM_OUT },
        { FCONTROL | FVIRTKEY, VK_SUBTRACT, IDM_ZOOM_OUT },
        { FCONTROL | FVIRTKEY, '0', IDM_ZOOM_RESET },
        { FCONTROL | FVIRTKEY, VK_NUMPAD0, IDM_ZOOM_RESET },
    };
    for (WORD k = 0; k < 9; ++k)
        a.push_back({ FALT | FVIRTKEY, (WORD)('1' + k), (WORD)(IDM_TAB_FIRST + k) });
    return CreateAcceleratorTableW(a.data(), (int)a.size());
}

void OnCommand(MainWindow* w, UINT id) {
    int n = (int)w->tabs.size();
    switch (id) {
    case IDM_OPEN:         OpenDialog(w); break;
    case IDM_NEW_WINDOW:   if (MainWindow* nw = CreateMainWindow()) ShowWindow(nw->hwnd, SW_SHOWNORMAL); break;
    case IDM_RELOAD:       ReloadActive(w); break;
    case IDM_REOPEN_TAB:   ReopenClosedTab(w); break;
    case IDM_CLOSE_TAB:    CloseTab(w, w->active); break;
    case IDM_CLOSE_WINDOW: DestroyWindow(w->hwnd); break;
    case IDM_EXIT: {
        std::vector<MainWindow*> all = g_windows;
        SaveSessionFrom(all);
        for (MainWindow* x : all) DestroyWindow(x->hwnd);
        break;
    }
    case IDM_COPY:         CopySelection(w); break;
    case IDM_FIND:         OpenFind(w); break;
    case IDM_FIND_NEXT:    StepFind(w, 1); break;
    case IDM_FIND_PREV:    StepFind(w, -1); break;
    case IDM_SELECT_ALL:
        if (Document* d = w->Active()) { d->SelectAll(); InvalidateRect(w->view, nullptr, FALSE); }
        break;
    case IDM_ZOOM_IN:      ApplyZoom(w, TabFontPx(w->Active()) + 1); break;
    case IDM_ZOOM_OUT:     ApplyZoom(w, TabFontPx(w->Active()) - 1); break;
    case IDM_ZOOM_RESET:   ApplyZoom(w, g_settings.fontPx); break;   // 設定画面で決めた大きさに戻す
    case IDM_NEXT_TAB:     if (n > 1) ActivateTab(w, (w->active + 1) % n); break;
    case IDM_PREV_TAB:     if (n > 1) ActivateTab(w, (w->active + n - 1) % n); break;
    case IDM_SET_FONT:     ChooseBodyFont(w); break;
    case IDM_SET_CODE_FONT: ChooseCodeFont(w); break;
    case IDM_PRINT:
        if (Document* d = w->Active())
            PrintDocument(w->hwnd, *d, g_settings.fontPx, g_settings.fontFace, g_settings.codeFace,
                          g_settings.theme, g_settings.accent);
        break;
    case IDM_SET_COLOR:    ChooseAccent(w); break;
    case IDM_THEME_LIGHT:
    case IDM_THEME_DARK:
    case IDM_THEME_SYSTEM: SetTheme(w, (int)(id - IDM_THEME_LIGHT)); break;
    case IDM_LANG_SYSTEM:  SetLang(w, kLangSystem); break;
    case IDM_SET_RESET:    ResetSettings(w); break;
    case IDM_CHECK_UPDATE:
        // アプリ自身は通信しない。リリースのページをブラウザで開くだけ
        ShellExecuteW(w->hwnd, L"open", L"https://github.com/benyred/BeniMDViewer/releases",
                      nullptr, nullptr, SW_SHOWNORMAL);
        break;
    case IDM_SET_RESTORE:
        g_settings.restoreTabs = !g_settings.restoreTabs;
        if (!g_settings.restoreTabs) SaveSession({}, 0);   // オフにしたら残っている一覧も消す
        SaveSettingsOrWarn(w->hwnd);
        break;
    case IDM_RECENT_CLEAR:
        g_recent.clear();
        SaveRecent(g_recent);
        break;
    case IDM_ABOUT: {
        // 使い方（ショートカットキー）は各メニューに書いてあるので、ここは名前とバージョンだけ
        std::wstring text = std::wstring(kAppName) + L"\n" + T(S_ABOUT_VERSION) + L" 1.2.0\n\n" +
                            T(S_ABOUT_DESC);
        std::wstring title = StripMenuText(Tf(S_M_ABOUT, L"{app}", kAppName));
        MessageBoxW(w->hwnd, text.c_str(), title.c_str(), MB_OK | MB_ICONINFORMATION);
        break;
    }
    default:
        if (id >= IDM_LANG_FIRST && id <= IDM_LANG_LAST) {
            SetLang(w, (int)(id - IDM_LANG_FIRST));
            break;
        }
        if (id >= IDM_RECENT_FIRST && id < IDM_RECENT_FIRST + kMaxRecent) {
            OpenRecent(w, (int)(id - IDM_RECENT_FIRST));
            break;
        }
        if (id >= IDM_TAB_FIRST && id < IDM_TAB_FIRST + 9 && n > 0) {
            int k = (int)(id - IDM_TAB_FIRST);
            ActivateTab(w, k == 8 ? n - 1 : std::min(k, n - 1));   // Alt+9 は最後のタブ
        }
        break;
    }
}

// ----------------------------------------------------------------------
// 本文ビューのウィンドウプロシージャ
// ----------------------------------------------------------------------

// 選択中のコードブロックの左右の外へどれだけ出ているか（その向きにもう動けなければ 0）
// 自動スクロールのタイマー。マウスが動くたびに最初からやり直すと、
// 動かしている間はずっと発火しないので、動いていないときだけ始める
void StartAutoScroll(MainWindow* w, HWND hwnd) {
    if (w->autoScrollOn) return;
    SetTimer(hwnd, kAutoScrollTimer, 30, nullptr);
    w->autoScrollOn = true;
}

void StopAutoScroll(MainWindow* w, HWND hwnd) {
    KillTimer(hwnd, kAutoScrollTimer);
    w->autoScrollOn = false;
}

int CodeAutoScrollDx(MainWindow* w, int x) {
    Document* d = w->Active();
    if (!d || !w->selecting || w->selBox < 0 || w->selBox >= (int)d->codeBoxes.size()) return 0;
    const CodeBox& cb = d->codeBoxes[w->selBox];
    if (x < cb.x0 && cb.scrollX > 0) return x - cb.x0;
    if (x >= cb.x1 && cb.scrollX < cb.MaxScroll()) return x - cb.x1 + 1;
    return 0;
}

void UpdateCaretFromPoint(MainWindow* w, int x, int y) {
    Document* d = w->Active();
    if (!d) return;
    HDC hdc = GetDC(w->view);
    TextPos p;
    // コードブロックの中で選び始めたときは、そのブロックの高さにいる間、
    // 選択の端をブロックの見えている端までにする（外は横の自動スクロールで見せていく）
    if (w->selBox >= 0 && w->selBox < (int)d->codeBoxes.size()) {
        const CodeBox& cb = d->codeBoxes[w->selBox];
        int docY = y + d->scrollY;
        if (docY >= cb.y0 && docY < cb.y1) x = std::min(std::max(x, cb.x0), cb.x1 - 1);
    }
    if (d->HitTest(hdc, x, y + d->scrollY, &p)) {
        d->selCaret = p;
        d->hasSel = true;
    }
    ReleaseDC(w->view, hdc);
    InvalidateRect(w->view, nullptr, FALSE);
}

void PaintView(MainWindow* w, HWND hwnd) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc;
    GetClientRect(hwnd, &rc);
    int W = rc.right, H = rc.bottom;
    if (W > 0 && H > 0) {
        HDC mem = CreateCompatibleDC(hdc);
        HBITMAP bmp = CreateCompatibleBitmap(hdc, W, H);
        HGDIOBJ oldBmp = SelectObject(mem, bmp);

        if (Document* d = w->Active()) {
            if (d->EnsureLayout(mem, w->fonts, W)) {
                ClampScroll(w);
                UpdateScrollBar(w);
            }
            d->Paint(mem, w->fonts, W, H);
        } else {
            Fill(mem, rc, g_col.bg);
            HGDIOBJ of = SelectObject(mem, w->fonts.ui);
            SetBkMode(mem, TRANSPARENT);
            SetTextColor(mem, g_col.hint);
            const wchar_t* hint = T(S_DROP_HINT);
            RECT tr = rc;
            DrawTextW(mem, hint, -1, &tr, DT_CENTER | DT_CALCRECT | DT_NOPREFIX);
            int th = tr.bottom - tr.top;
            tr = { 0, (H - th) / 2, W, (H - th) / 2 + th };
            DrawTextW(mem, hint, -1, &tr, DT_CENTER | DT_NOPREFIX);
            SelectObject(mem, of);
        }

        BitBlt(hdc, 0, 0, W, H, mem, 0, 0, SRCCOPY);
        SelectObject(mem, oldBmp);
        DeleteObject(bmp);
        DeleteDC(mem);
    }
    EndPaint(hwnd, &ps);
}

LRESULT CALLBACK ViewProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    MainWindow* w = FromHwnd(GetParent(hwnd));
    if (!w) return DefWindowProcW(hwnd, msg, wp, lp);
    Document* d = w->Active();

    switch (msg) {
    case WM_PAINT:
        PaintView(w, hwnd);
        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_SIZE:
        RefreshView(w);
        return 0;

    case WM_VSCROLL: {
        if (!d) return 0;
        SCROLLINFO si = { sizeof(si) };
        si.fMask = SIF_ALL;
        GetScrollInfo(hwnd, SB_VERT, &si);
        int y = d->scrollY;
        int page = ViewHeight(w);
        switch (LOWORD(wp)) {
        case SB_LINEUP:        y -= LineStep(w); break;
        case SB_LINEDOWN:      y += LineStep(w); break;
        case SB_PAGEUP:        y -= page - LineStep(w); break;
        case SB_PAGEDOWN:      y += page - LineStep(w); break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION: y = si.nTrackPos; break;
        case SB_TOP:           y = 0; break;
        case SB_BOTTOM:        y = d->contentHeight; break;
        }
        ScrollTo(w, y);
        return 0;
    }

    case WM_MOUSEWHEEL: {
        int delta = GET_WHEEL_DELTA_WPARAM(wp);
        if (!(GET_KEYSTATE_WPARAM(wp) & MK_CONTROL)) {
            // 設定によってはフォーカスのある本文に届くので、カーソルがタブ列の上ならそちらを動かす
            POINT spt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            if (TabBarWheel(w, spt, delta, false)) return 0;
        }
        if (GET_KEYSTATE_WPARAM(wp) & MK_CONTROL) {
            w->zoomRemainder += delta;
            while (w->zoomRemainder >= WHEEL_DELTA) {
                ApplyZoom(w, TabFontPx(w->Active()) + 1);
                w->zoomRemainder -= WHEEL_DELTA;
            }
            while (w->zoomRemainder <= -WHEEL_DELTA) {
                ApplyZoom(w, TabFontPx(w->Active()) - 1);
                w->zoomRemainder += WHEEL_DELTA;
            }
            return 0;
        }
        if (!d) return 0;
        if (GET_KEYSTATE_WPARAM(wp) & MK_SHIFT) {   // Shift+ホイールはコードの横スクロール
            if (ScrollCodeAtCursor(w, -MulDiv(LineStep(w) * 3, delta, WHEEL_DELTA))) return 0;
        }
        UINT lines = 3;
        SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
        int px = (lines == WHEEL_PAGESCROLL)
            ? MulDiv(ViewHeight(w), delta, WHEEL_DELTA)
            : MulDiv(LineStep(w) * (int)lines, delta, WHEEL_DELTA);
        ScrollTo(w, d->scrollY - px);
        if (w->selecting) {
            POINT pt;
            GetCursorPos(&pt);
            ScreenToClient(hwnd, &pt);
            UpdateCaretFromPoint(w, pt.x, pt.y);
        }
        return 0;
    }

    case WM_MOUSEHWHEEL:   // 横ホイール・タッチパッドの横スワイプ
        if (TabBarWheel(w, { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) }, GET_WHEEL_DELTA_WPARAM(wp), true))
            return 0;
        ScrollCodeAtCursor(w, MulDiv(LineStep(w) * 3, GET_WHEEL_DELTA_WPARAM(wp), WHEEL_DELTA));
        return 0;

    case WM_KEYDOWN: {
        if (!d) break;
        int page = ViewHeight(w) - LineStep(w);
        bool shift = GetKeyState(VK_SHIFT) < 0;
        switch (wp) {
        case VK_UP:     ScrollTo(w, d->scrollY - LineStep(w)); return 0;
        case VK_DOWN:   ScrollTo(w, d->scrollY + LineStep(w)); return 0;
        case VK_PRIOR:  ScrollTo(w, d->scrollY - page); return 0;
        case VK_NEXT:   ScrollTo(w, d->scrollY + page); return 0;
        case VK_SPACE:  ScrollTo(w, d->scrollY + (shift ? -page : page)); return 0;
        case VK_HOME:   ScrollTo(w, 0); return 0;
        case VK_END:    ScrollTo(w, d->contentHeight); return 0;
        case VK_ESCAPE: d->ClearSelection(); InvalidateRect(hwnd, nullptr, FALSE); return 0;
        }
        break;
    }

    case WM_LBUTTONDOWN: {
        SetFocus(hwnd);
        if (!d) return 0;
        int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);

        // コードブロックのコピーボタン・横スクロールバー
        POINT dp = { x, y + d->scrollY };
        int bi = d->CodeBoxAt(dp.x, dp.y);
        if (bi >= 0) {
            const CodeBox& cb = d->codeBoxes[bi];
            if (PtInRect(&cb.copyBtn, dp)) {
                SetClipboardText(w->hwnd, cb.text);
                d->copiedBox = bi;
                SetTimer(hwnd, kCopiedTimer, 1500, nullptr);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (cb.Scrollable() && PtInRect(&cb.track, dp)) {
                RECT th = d->ThumbRect(bi);
                if (PtInRect(&th, dp)) {
                    w->dragBox = bi;
                    w->dragStartX = x;
                    w->dragStartScroll = cb.scrollX;
                    SetCapture(hwnd);
                } else {   // 溝をクリックしたら1画面分ずらす
                    int dir = dp.x < th.left ? -1 : 1;
                    d->ScrollCodeBox(bi, cb.scrollX + dir * cb.ViewW() * 9 / 10);
                }
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
        }

        w->pressLink = d->LinkAt(x, y + d->scrollY);
        w->pressPt = { x, y };
        HDC hdc = GetDC(hwnd);
        TextPos p;
        bool hit = d->HitTest(hdc, x, y + d->scrollY, &p);
        ReleaseDC(hwnd, hdc);
        if (hit) {
            if ((wp & MK_SHIFT) && d->hasSel) {
                d->selCaret = p;
            } else {
                d->selAnchor = d->selCaret = p;
                d->hasSel = true;
            }
        }
        w->selecting = true;
        w->selBox = (bi >= 0 && d->codeBoxes[bi].Scrollable()) ? bi : -1;
        SetCapture(hwnd);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }

    case WM_LBUTTONDBLCLK: {
        if (!d) return 0;
        int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
        HDC hdc = GetDC(hwnd);
        TextPos p;
        bool hit = d->HitTest(hdc, x, y + d->scrollY, &p);
        ReleaseDC(hwnd, hdc);
        if (hit) d->SelectWordAt(p);
        w->pressLink = -1;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }

    case WM_MOUSEMOVE: {
        int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);

        // スクロールバーのつまみをドラッグ中
        if (w->dragBox >= 0 && d && w->dragBox < (int)d->codeBoxes.size()) {
            const CodeBox& cb = d->codeBoxes[w->dragBox];
            RECT th = d->ThumbRect(w->dragBox);
            int range = (cb.track.right - cb.track.left) - (th.right - th.left);
            if (range > 0 &&
                d->ScrollCodeBox(w->dragBox, w->dragStartScroll +
                                 (int)((long long)(x - w->dragStartX) * cb.MaxScroll() / range)))
                InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }

        if (!w->selecting || GetCapture() != hwnd) {
            // どのコードブロックの上にいるか（コピーボタンを出す）
            if (d) {
                int bi = d->CodeBoxAt(x, y + d->scrollY);
                if (bi != d->hoverBox) {
                    d->hoverBox = bi;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            if (!w->viewTracking) {
                TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
                TrackMouseEvent(&tme);
                w->viewTracking = true;
            }
            return 0;
        }
        if (abs(x - w->pressPt.x) > GetSystemMetrics(SM_CXDRAG) ||
            abs(y - w->pressPt.y) > GetSystemMetrics(SM_CYDRAG))
            w->pressLink = -1;   // ドラッグしたらリンクは開かない
        UpdateCaretFromPoint(w, x, y);
        if (y < 0 || y > ViewHeight(w) || CodeAutoScrollDx(w, x) != 0)
            StartAutoScroll(w, hwnd);
        else
            StopAutoScroll(w, hwnd);
        return 0;
    }

    case WM_TIMER: {
        if (wp == kCopiedTimer) {
            KillTimer(hwnd, kCopiedTimer);
            for (auto& t : w->tabs) t->copiedBox = -1;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (wp != kAutoScrollTimer) break;
        // 選択中にウィンドウの外へ出たら自動でスクロール
        POINT pt;
        GetCursorPos(&pt);
        ScreenToClient(hwnd, &pt);
        int h = ViewHeight(w);
        int dy = pt.y < 0 ? pt.y : (pt.y > h ? pt.y - h : 0);
        int dx = CodeAutoScrollDx(w, pt.x);
        if (!w->selecting || (dy == 0 && dx == 0) || !d) {
            StopAutoScroll(w, hwnd);
            return 0;
        }
        // 外へ出た距離が大きいほど速く動かす
        if (dy) ScrollTo(w, d->scrollY + (dy > 0 ? std::max(1, dy / 2) : std::min(-1, dy / 2)));
        if (dx) {
            const CodeBox& cb = d->codeBoxes[w->selBox];
            d->ScrollCodeBox(w->selBox, cb.scrollX + (dx > 0 ? std::max(1, dx / 2) : std::min(-1, dx / 2)));
        }
        UpdateCaretFromPoint(w, pt.x, pt.y);
        return 0;
    }

    case WM_MOUSELEAVE:
        w->viewTracking = false;
        if (d && d->hoverBox != -1) {
            d->hoverBox = -1;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;

    case WM_LBUTTONUP: {
        if (w->dragBox >= 0) {
            w->dragBox = -1;
            ReleaseCapture();
            return 0;
        }
        if (!w->selecting) return 0;
        w->selecting = false;
        w->selBox = -1;
        StopAutoScroll(w, hwnd);
        ReleaseCapture();
        if (d && w->pressLink >= 0 && !d->HasSelection() &&
            w->pressLink < (int)d->links.size()) {
            std::wstring url = d->links[w->pressLink];
            w->pressLink = -1;
            int det = Document::DetailsOfLink(url);
            if (det >= 0) {   // <details> の見出し：開閉する
                if (det < (int)d->details.size()) {
                    d->SetDetailsOpen(det, !d->details[det].open);
                    RefreshView(w);
                    InvalidateRect(w->findBar, nullptr, FALSE);
                }
                return 0;
            }
            OpenLink(w, url);
        }
        return 0;
    }

    case WM_CAPTURECHANGED:
        w->selecting = false;
        w->selBox = -1;
        w->dragBox = -1;
        StopAutoScroll(w, hwnd);
        return 0;

    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            LPCWSTR cur = IDC_ARROW;
            if (d) {
                POINT pt;
                GetCursorPos(&pt);
                ScreenToClient(hwnd, &pt);
                POINT dp = { pt.x, pt.y + d->scrollY };
                int bi = d->CodeBoxAt(dp.x, dp.y);
                if (bi >= 0 && PtInRect(&d->codeBoxes[bi].copyBtn, dp)) cur = IDC_HAND;
                else if (bi >= 0 && PtInRect(&d->codeBoxes[bi].track, dp)) cur = IDC_ARROW;
                else cur = d->LinkAt(dp.x, dp.y) >= 0 ? IDC_HAND : IDC_IBEAM;
            }
            SetCursor(LoadCursorW(nullptr, cur));
            return TRUE;
        }
        break;

    case WM_CONTEXTMENU: {
        if (!d) return 0;
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        if (pt.x == -1 && pt.y == -1) {   // キーボードから開いたとき
            pt = { 0, 0 };
            ClientToScreen(hwnd, &pt);
        }
        HMENU m = CreatePopupMenu();
        AppendMenuW(m, MF_STRING | (d->HasSelection() ? 0 : MF_GRAYED), IDM_COPY, T(S_M_COPY));
        AppendMenuW(m, MF_STRING, IDM_SELECT_ALL, T(S_M_SELECT_ALL));
        UINT cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
        DestroyMenu(m);
        if (cmd) OnCommand(w, cmd);
        return 0;
    }

    case WM_DROPFILES:
        return SendMessageW(w->hwnd, msg, wp, lp);
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ----------------------------------------------------------------------
// メインウィンドウのウィンドウプロシージャ
// ----------------------------------------------------------------------

LRESULT CALLBACK MainProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        auto* cs = (CREATESTRUCTW*)lp;
        auto* nw = (MainWindow*)cs->lpCreateParams;
        nw->hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)nw);
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    MainWindow* w = FromHwnd(hwnd);
    if (!w) return DefWindowProcW(hwnd, msg, wp, lp);

    LRESULT menuResult = 0;   // ダークのときはメニューバーを自前で描く
    if (HandleMenuBarMessage(hwnd, msg, wp, lp, &menuResult)) return menuResult;

    switch (msg) {
    case WM_CREATE:
        w->fonts.Create((int)GetDpiForWindow(hwnd), g_settings.fontPx, g_settings.fontFace, g_settings.codeFace);   // タブを開いたら SyncFonts で合わせる
        w->view = CreateWindowExW(WS_EX_ACCEPTFILES, kViewClass, L"",
                                  WS_CHILD | WS_VISIBLE | WS_VSCROLL,
                                  0, 0, 0, 0, hwnd, nullptr, g_inst, nullptr);
        w->findBar = CreateWindowExW(0, kFindClass, L"", WS_CHILD | WS_CLIPCHILDREN,
                                     0, 0, 0, 0, hwnd, nullptr, g_inst, nullptr);
        DragAcceptFiles(hwnd, TRUE);
        if (g_col.dark) ApplyWindowTheme(w);
        g_windows.push_back(w);
        if (!g_lastActive) g_lastActive = w;
        SetTimer(hwnd, kWatchTimer, kWatchInterval, nullptr);
        return 0;

    case WM_TIMER:
        if (wp == kWatchTimer) {
            if (!IsIconic(hwnd)) ReloadIfChanged(w);   // 最小化中は表に出たときに確かめる
            return 0;
        }
        if (wp == kTipTimer) {
            KillTimer(hwnd, kTipTimer);
            if (w->hoverTab >= 0 && !w->tabDragging && !IsIconic(hwnd))
                ShowTip(w, w->hoverTab);
            return 0;
        }
        if (wp == kTabEdgeTimer) {
            // タブをタブ列の端までドラッグしている間、少しずつスクロールする
            if (!w->tabDragging || w->tabDetached || !w->tabEdgeDir) {
                w->tabEdgeDir = 0;
                KillTimer(hwnd, kTabEdgeTimer);
                return 0;
            }
            w->tabFirst += w->tabEdgeDir;   // タブ1枚ずつ
            LayoutTabs(w);
            DragTabTo(w, w->tabDragLastX);
            return 0;
        }
        break;

    case WM_SIZE: {
        LayoutMain(w);
        LayoutTabs(w);
        EnsureTabVisible(w, w->active);
        InvalidateTabBar(w);
        return 0;
    }

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        PaintTabBar(w, hdc);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_ERASEBKGND:
        return 1;

    case WM_INITMENUPOPUP: {
        HMENU m = (HMENU)wp;
        int count = GetMenuItemCount(m);
        if (count > 0 && GetMenuItemID(m, count - 1) == IDM_RECENT_CLEAR) {
            FillRecentMenu(m);
            return 0;
        }
        // テーマのサブメニューなら、選んでいるものに丸印を付ける（他のメニューでは何も起きない）
        CheckMenuRadioItem((HMENU)wp, IDM_THEME_LIGHT, IDM_THEME_SYSTEM,
                           IDM_THEME_LIGHT + g_settings.theme, MF_BYCOMMAND);
        CheckMenuRadioItem((HMENU)wp, IDM_LANG_SYSTEM, IDM_LANG_LAST,
                           g_settings.language == kLangSystem ? IDM_LANG_SYSTEM
                                                              : IDM_LANG_FIRST + g_settings.language,
                           MF_BYCOMMAND);
        CheckMenuItem(m, IDM_SET_RESTORE, MF_BYCOMMAND | (g_settings.restoreTabs ? MF_CHECKED : MF_UNCHECKED));
        return 0;
    }

    case WM_SETTINGCHANGE:
        // Windows のライト / ダークが切り替わった（「Windows に合わせる」のときだけ追う）
        if (lp && lstrcmpW((const wchar_t*)lp, L"ImmersiveColorSet") == 0 &&
            g_settings.theme == kThemeSystem && SystemIsDark() != g_col.dark)
            ApplyThemeToAll();
        break;

    case WM_ACTIVATE:
        if (LOWORD(wp) != WA_INACTIVE) {
            g_lastActive = w;
            SetFocus(w->view);
            ReloadIfChanged(w);   // ほかのエディタで保存して戻ってきたとき、すぐ反映する
            return 0;
        }
        HideTip(w);
        break;

    case WM_MOUSEMOVE: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        if (w->pressTab >= 0 && !w->pressClose && (wp & MK_LBUTTON)) {
            if (!w->tabDragging &&
                (abs(pt.x - w->tabPressPt.x) > GetSystemMetrics(SM_CXDRAG) ||
                 abs(pt.y - w->tabPressPt.y) > GetSystemMetrics(SM_CYDRAG))) {
                w->tabDragging = true;
                w->hoverTab = -1;
                w->hoverClose = false;
                HideTip(w);
            }
            if (w->tabDragging) {
                POINT spt = pt;
                ClientToScreen(hwnd, &spt);
                if (NearOwnTabBar(w, spt)) {
                    if (w->tabDetached) {
                        w->tabDetached = false;
                        HideGhost();
                    }
                    DragTabTo(w, pt.x);
                } else {
                    if (!w->tabDetached) {
                        // 外に出ている間は、元のタブは元の位置に描いておく
                        w->tabDetached = true;
                        w->tabEdgeDir = 0;
                        KillTimer(hwnd, kTabEdgeTimer);
                        w->tabDragX = w->tabRects[w->pressTab].left;
                        InvalidateTabBar(w);
                    }
                    ShowGhost(w, spt);
                }
            }
            return 0;
        }
        if (w->pressArrow >= 0) return 0;   // ◀▶ を押している間
        bool onClose = false;
        int i = HitTab(w, pt, &onClose);
        int ar = HitArrow(w, pt);
        if (i != w->hoverTab || onClose != w->hoverClose || ar != w->hoverArrow) {
            if (i != w->hoverTab) {
                w->hoverTab = i;
                ResetTip(w);
            }
            w->hoverClose = onClose;
            w->hoverArrow = ar;
            InvalidateTabBar(w);
        }
        if (!w->trackingLeave) {
            TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tme);
            w->trackingLeave = true;
        }
        return 0;
    }

    case WM_MOUSELEAVE:
        w->trackingLeave = false;
        HideTip(w);
        if (w->hoverTab != -1 || w->hoverArrow != -1) {
            w->hoverTab = -1;
            w->hoverClose = false;
            w->hoverArrow = -1;
            InvalidateTabBar(w);
        }
        return 0;

    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        HideTip(w);
        int ar = HitArrow(w, pt);
        if (ar >= 0) {
            // ◀▶ はふつうのボタンと同じく、離したときに切り替える
            if (ArrowEnabled(w, ar)) {
                w->pressArrow = ar;
                SetCapture(hwnd);
                InvalidateTabBar(w);
            }
            return 0;
        }
        bool onClose = false;
        int i = HitTab(w, pt, &onClose);
        if (i >= 0 && onClose) {
            w->pressTab = i;
            w->pressClose = true;
            SetCapture(hwnd);
        } else if (i >= 0) {
            ActivateTab(w, i);
            SetFocus(w->view);
            // ドラッグで並べ替えられるように、つかんだ位置を覚えておく
            w->pressTab = i;
            w->pressClose = false;
            w->tabDragging = false;
            w->tabPressPt = pt;
            // 端で切れていたタブは ActivateTab で動いているので、つかむ位置はタブの中に収める
            w->tabGrabDx = std::min(std::max((int)(pt.x - w->tabRects[i].left), 0),
                                    (int)(w->tabRects[i].right - w->tabRects[i].left - 1));
            w->tabDragX = w->tabRects[i].left;
            SetCapture(hwnd);
        } else if (msg == WM_LBUTTONDBLCLK) {
            OpenDialog(w);   // タブ列の空き部分をダブルクリックで開く
        }
        return 0;
    }

    case WM_LBUTTONUP: {
        if (w->pressArrow >= 0) {
            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            int ar = w->pressArrow;
            w->pressArrow = -1;
            ReleaseCapture();
            w->hoverArrow = HitArrow(w, pt);
            InvalidateTabBar(w);
            if (w->hoverArrow == ar) OnCommand(w, ar == 0 ? IDM_PREV_TAB : IDM_NEXT_TAB);
            return 0;
        }
        if (w->pressTab >= 0 && !w->pressClose) {
            bool detached = w->tabDragging && w->tabDetached;
            POINT spt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            ClientToScreen(hwnd, &spt);
            int i = w->pressTab;
            ReleaseCapture();   // WM_CAPTURECHANGED でドラッグの状態は片付く
            EndTabDrag(w);
            if (detached) DropTabOutside(w, i, spt);
            return 0;
        }
        if (!w->pressClose) return 0;
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        bool onClose = false;
        int i = HitTab(w, pt, &onClose);
        int pressed = w->pressTab;
        w->pressClose = false;
        w->pressTab = -1;
        ReleaseCapture();
        if (i == pressed && onClose) CloseTab(w, i);
        return 0;
    }

    case WM_CAPTURECHANGED:
        // Alt+Tab などでマウスを取られたら、ドラッグはその場で終わり（並べ替えた順番はそのまま）
        if ((HWND)lp != hwnd) {
            w->pressClose = false;
            if (w->pressArrow >= 0) {
                w->pressArrow = -1;
                InvalidateTabBar(w);
            }
            EndTabDrag(w);
        }
        return 0;

    case WM_MBUTTONUP: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        bool onClose = false;
        int i = HitTab(w, pt, &onClose);
        if (i >= 0) CloseTab(w, i);   // 中クリックでタブを閉じる
        return 0;
    }

    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL: {
        // タブ列の上ならタブ列を横にスクロール（Ctrl+ホイールの拡大縮小は本文へ）
        POINT spt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        if (!(GET_KEYSTATE_WPARAM(wp) & MK_CONTROL) &&
            TabBarWheel(w, spt, GET_WHEEL_DELTA_WPARAM(wp), msg == WM_MOUSEHWHEEL))
            return 0;
        return SendMessageW(w->view, msg, wp, lp);
    }

    case WM_DROPFILES: {
        HDROP drop = (HDROP)wp;
        UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
        for (UINT k = 0; k < count; ++k) {
            UINT len = DragQueryFileW(drop, k, nullptr, 0);
            std::wstring p(len, L'\0');
            DragQueryFileW(drop, k, &p[0], len + 1);
            OpenFileIn(w, p);
        }
        DragFinish(drop);
        return 0;
    }

    case WM_COMMAND:
        OnCommand(w, LOWORD(wp));
        return 0;

    case WM_COPYDATA: {
        // 2回目以降に起動されたプロセスからのパス。送り手は SendMessageTimeout で待っているので、
        // ここではパスを控えて前面に出すだけにし、開く処理（失敗時のメッセージボックス）は後で行う。
        const COPYDATASTRUCT* cds = (const COPYDATASTRUCT*)lp;
        if (!cds || cds->dwData != kCopyDataOpen || cds->cbData % sizeof(wchar_t) != 0) return FALSE;
        const wchar_t* s = (const wchar_t*)cds->lpData;
        size_t n = cds->cbData / sizeof(wchar_t);
        for (size_t i = 0; i < n;) {
            size_t len = 0;
            while (i + len < n && s[i + len]) ++len;
            if (len) g_pendingOpen.emplace_back(s + i, len);
            i += len + 1;
        }
        MainWindow* target = g_lastActive ? g_lastActive : w;
        BringToFront(target);   // 送り手が AllowSetForegroundWindow 済みのうちに前面へ
        if (!g_pendingOpen.empty()) PostMessageW(target->hwnd, WM_APP_OPEN_PENDING, 0, 0);
        return TRUE;
    }

    case WM_APP_OPEN_PENDING: {
        std::vector<std::wstring> paths;
        paths.swap(g_pendingOpen);
        MainWindow* target = g_lastActive ? g_lastActive : w;
        std::wstring last;
        for (const std::wstring& p : paths)
            if (OpenFileIn(target, p)) last = FullPath(p);
        // 最後に開いたファイルが別のウィンドウで開いていた場合は、そちらを前に出す
        MainWindow* front = target;
        int oi = -1;
        if (!last.empty()) FindOpen(last, &front, &oi);
        BringToFront(front);
        return 0;
    }

    case WM_DPICHANGED: {
        w->fonts.Create(HIWORD(wp), w->fonts.basePx, w->fonts.face, w->fonts.codeFace);
        SendMessageW(w->findEdit, WM_SETFONT, (WPARAM)w->fonts.ui, FALSE);
        const RECT* r = (const RECT*)lp;
        SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        LayoutTabs(w);
        EnsureTabVisible(w, w->active);
        InvalidateRect(hwnd, nullptr, FALSE);
        RefreshView(w);
        return 0;
    }

    case WM_ENDSESSION:
        // Windows の終了・サインアウト。ウィンドウは閉じられずにプロセスが終わるので、ここで保存する
        if (wp) SaveSessionFrom(g_windows);
        return 0;

    case WM_DESTROY: {
        if (g_tipOwner == w) HideTip(w);
        if (g_windows.size() == 1 && g_windows[0] == w) SaveSessionFrom(g_windows);   // 最後のウィンドウ
        // 閉じたウィンドウのタブも Ctrl+Shift+T で戻せるようにする（後ろのタブから戻る）
        for (auto& d : w->tabs) g_closed.push_back(d->path);
        {
            // 大きさを覚える。最大化・最小化していても、ふつうの状態の大きさを使う
            WINDOWPLACEMENT wpl = { sizeof(wpl) };
            UINT wdpi = GetDpiForWindow(hwnd);
            if (GetWindowPlacement(hwnd, &wpl) && wdpi) {
                const RECT& r = wpl.rcNormalPosition;
                int sw = MulDiv(r.right - r.left, 96, wdpi), sh = MulDiv(r.bottom - r.top, 96, wdpi);
                if (sw != g_settings.winW || sh != g_settings.winH) {
                    g_settings.winW = sw;
                    g_settings.winH = sh;
                    SaveWindowSize(sw, sh);
                }
            }
        }
        g_windows.erase(std::remove(g_windows.begin(), g_windows.end(), w), g_windows.end());
        if (g_lastActive == w) g_lastActive = g_windows.empty() ? nullptr : g_windows.back();
        if (g_windows.empty()) PostQuitMessage(0);
        return 0;
    }

    case WM_NCDESTROY:
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        delete w;
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

MainWindow* CreateMainWindow() {
    auto* w = new MainWindow;
    UINT dpi = GetDpiForSystem();
    // 大きさは最後に閉じたウィンドウに合わせる（位置は Windows に任せる。最大化は覚えない）。
    // 覚えていなければふつうの大きさ。画面より大きければ画面の作業領域に収める
    RECT work = {};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int cw = 0, ch = 0;
    if (g_settings.winW && g_settings.winH) {
        cw = MulDiv(g_settings.winW, dpi, 96);
        ch = MulDiv(g_settings.winH, dpi, 96);
        if (work.right > work.left) {
            cw = std::min(cw, (int)(work.right - work.left));
            ch = std::min(ch, (int)(work.bottom - work.top));
        }
    } else {
        DefaultWindowSize(dpi, work, &cw, &ch);
    }
    HWND h = CreateWindowExW(WS_EX_ACCEPTFILES, kMainClass, kAppName,
                             WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                             CW_USEDEFAULT, CW_USEDEFAULT, cw, ch,
                             nullptr, BuildMenu(), g_inst, w);
    return h ? w : nullptr;
}

// 既存の mdview プロセスへ引数のパスを渡す。渡せたら true（このプロセスは終了してよい）。
// 既存プロセスがウィンドウを作る前だった場合に備え、少し待ってから探し直す。
bool ForwardToExistingInstance() {
    HWND target = nullptr;
    for (int i = 0; i < 100 && !target; ++i) {   // 最大およそ5秒
        target = FindWindowW(kMainClass, nullptr);
        if (!target) Sleep(50);
    }
    if (!target) return false;

    std::wstring data;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; argv && i < argc; ++i) {
        data += FullPath(argv[i]);   // 相手とはカレントフォルダが違うので絶対パスにする
        data += L'\0';
    }
    if (argv) LocalFree(argv);

    DWORD pid = 0;
    GetWindowThreadProcessId(target, &pid);
    AllowSetForegroundWindow(pid);   // 相手が SetForegroundWindow で前面に出られるようにする

    COPYDATASTRUCT cds = {};
    cds.dwData = kCopyDataOpen;
    cds.cbData = (DWORD)(data.size() * sizeof(wchar_t));
    cds.lpData = data.empty() ? nullptr : &data[0];
    DWORD_PTR result = 0;
    return SendMessageTimeoutW(target, WM_COPYDATA, 0, (LPARAM)&cds,
                               SMTO_ABORTIFHUNG, 5000, &result) && result;
}

} // namespace

// ----------------------------------------------------------------------
// エントリポイント
// ----------------------------------------------------------------------

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int nCmdShow) {
    g_inst = hInst;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);   // 画像の読み込み（WIC）に使う

    // すでに mdview が動いていれば、そちらに開いてもらって終わる。
    // ミューテックスのハンドルはプロセスが終わるまで持ち続ける（閉じると次の起動が単独扱いになる）。
    HANDLE instanceMutex = CreateMutexW(nullptr, FALSE, kInstanceMutex);
    if (instanceMutex && GetLastError() == ERROR_ALREADY_EXISTS && ForwardToExistingInstance()) {
        CloseHandle(instanceMutex);
        return 0;
    }

    // settings.ini を読む（無ければ初期値のまま。ファイルは何か変えたときに作る）
    LoadSettings(&g_settings);
    LoadRecent(&g_recent);
    g_settings.fontPx = std::min(std::max(g_settings.fontPx, kMinFontPx), kMaxFontPx);
    ApplyColors(g_settings.theme, g_settings.accent);
    if (g_col.dark) ApplyMenuTheme();
    SetLanguage(g_settings.language);

    WNDCLASSEXW wc = { sizeof(wc) };
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = MainProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    // アプリアイコン（res\mdview.rc の ID 1）。大きい方と小さい方をそれぞれのサイズで読む
    wc.hIcon = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                 GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0);
    wc.hIconSm = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                   GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    wc.lpszClassName = kMainClass;
    RegisterClassExW(&wc);

    WNDCLASSEXW vc = { sizeof(vc) };
    vc.style = CS_DBLCLKS;
    vc.lpfnWndProc = ViewProc;
    vc.hInstance = hInst;
    vc.hCursor = LoadCursorW(nullptr, IDC_IBEAM);
    vc.lpszClassName = kViewClass;
    RegisterClassExW(&vc);

    WNDCLASSEXW gc = { sizeof(gc) };
    gc.lpfnWndProc = GhostProc;
    gc.hInstance = hInst;
    gc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    gc.lpszClassName = kGhostClass;
    RegisterClassExW(&gc);

    WNDCLASSEXW tc = { sizeof(tc) };
    tc.lpfnWndProc = TipProc;
    tc.hInstance = hInst;
    tc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    tc.lpszClassName = kTipClass;
    RegisterClassExW(&tc);

    WNDCLASSEXW fc = { sizeof(fc) };
    fc.lpfnWndProc = FindBarProc;
    fc.hInstance = hInst;
    fc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    fc.lpszClassName = kFindClass;
    RegisterClassExW(&fc);

    g_accel = BuildAccelerators();

    MainWindow* w = CreateMainWindow();
    if (!w) return 1;
    ShowWindow(w->hwnd, nCmdShow);
    UpdateWindow(w->hwnd);

    RestoreSession(w);   // ダブルクリックしたファイルは、前回のタブのあとに足して前に出す
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; argv && i < argc; ++i) OpenFileIn(w, argv[i]);
    if (argv) LocalFree(argv);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        HWND root = msg.hwnd ? GetAncestor(msg.hwnd, GA_ROOT) : nullptr;
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
            // タブのドラッグ中の Esc はドラッグをやめる（WM_CAPTURECHANGED で片付く）
            MainWindow* cw = MainFromRoot(GetCapture());
            if (cw && cw->tabDragging) {
                ReleaseCapture();
                continue;
            }
        }
        // 検索の入力欄では、編集のキー（Ctrl+C / V / X / A / Z など）を入力欄に渡す
        bool editKey = false;
        if (msg.message == WM_KEYDOWN) {
            MainWindow* mw = MainFromRoot(root);
            if (mw && msg.hwnd == mw->findEdit) {
                bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
                WPARAM k = msg.wParam;
                editKey = (ctrl && (k == 'C' || k == 'V' || k == 'X' || k == 'A' || k == 'Z' ||
                                    k == VK_INSERT || k == VK_LEFT || k == VK_RIGHT ||
                                    k == VK_BACK || k == VK_DELETE)) ||
                          (shift && (k == VK_INSERT || k == VK_DELETE));
            }
        }
        if (!editKey && MainFromRoot(root) && TranslateAcceleratorW(root, g_accel, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    DestroyAcceleratorTable(g_accel);
    if (instanceMutex) CloseHandle(instanceMutex);
    return (int)msg.wParam;
}
