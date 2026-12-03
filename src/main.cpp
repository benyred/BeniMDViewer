// mdview - タブで開ける軽量 Markdown ビューア（Win32 API + GDI、外部ライブラリなし）
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <commdlg.h>
#include <algorithm>
#include <cwchar>
#include <memory>
#include <string>
#include <vector>
#include "markdown.h"
#include "view.h"

namespace {

const wchar_t kMainClass[] = L"MdViewMainWindow";
const wchar_t kViewClass[] = L"MdViewContentView";
const wchar_t kFindClass[] = L"MdViewFindBar";   // 下に出す検索欄
const wchar_t kAppName[]   = L"mdview";
const int kDefaultFontPx = 16;
const int kMinFontPx = 9;
const int kMaxFontPx = 40;
const UINT_PTR kAutoScrollTimer = 1;
const UINT_PTR kCopiedTimer = 2;   // 「コピーしました」表示を消すタイマー
const UINT_PTR kWatchTimer = 3;    // 表示中のファイルが更新されたかを確かめるタイマー（メインウィンドウ）
const UINT kWatchInterval = 1000;

// 単一インスタンス化：2回目以降の起動は、既存プロセスへパスを WM_COPYDATA で渡して終わる
const wchar_t kInstanceMutex[] = L"Local\\mdview-single-instance";
const ULONG_PTR kCopyDataOpen = 0x4D445631;   // 'MDV1'：絶対パスを \0 区切りで並べたもの（空なら前面に出すだけ）
const UINT WM_APP_OPEN_PENDING = WM_APP + 1;  // 受け取ったパスを、メッセージ処理の外で開く

enum : UINT {
    IDM_OPEN = 100, IDM_NEW_WINDOW, IDM_RELOAD, IDM_REOPEN_TAB, IDM_CLOSE_TAB, IDM_CLOSE_WINDOW,
    IDM_EXIT, IDM_COPY, IDM_SELECT_ALL, IDM_ZOOM_IN, IDM_ZOOM_OUT, IDM_ZOOM_RESET,
    IDM_NEXT_TAB, IDM_PREV_TAB, IDM_ABOUT, IDM_FIND, IDM_FIND_NEXT, IDM_FIND_PREV,
    IDM_TAB_FIRST = 200,   // Alt+1 ～ Alt+9
};

// タブ列の配色
const COLORREF kBarBg        = RGB(223, 227, 232);
const COLORREF kBarLine      = RGB(200, 206, 213);
const COLORREF kTabHover     = RGB(235, 238, 242);
const COLORREF kTabActive    = RGB(255, 255, 255);
const COLORREF kTabText      = RGB(80, 86, 94);
const COLORREF kTabTextAct   = RGB(20, 24, 28);
const COLORREF kCloseHover   = RGB(208, 213, 219);
const COLORREF kHint         = RGB(140, 148, 158);

struct MainWindow {
    HWND hwnd = nullptr;
    HWND view = nullptr;
    Fonts fonts;
    std::vector<std::unique_ptr<Document>> tabs;
    int active = -1;

    // タブ列
    std::vector<RECT> tabRects, closeRects;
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

    // 本文の選択操作
    bool selecting = false;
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
int g_fontPx = kDefaultFontPx;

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

std::wstring FullPath(const std::wstring& p) {
    wchar_t buf[4096];
    DWORD n = GetFullPathNameW(p.c_str(), ARRAYSIZE(buf), buf, nullptr);
    return (n > 0 && n < ARRAYSIZE(buf)) ? std::wstring(buf) : p;
}

bool SamePath(const std::wstring& a, const std::wstring& b) {
    return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_EQUAL;
}

bool StartsWithI(const std::wstring& s, const wchar_t* pre) {
    return _wcsnicmp(s.c_str(), pre, wcslen(pre)) == 0;
}

// %E3%81%82 のような URL エンコードを戻す
std::wstring PercentDecode(const std::wstring& s) {
    if (s.find(L'%') == std::wstring::npos) return s;
    int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    std::string u(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), &u[0], n, nullptr, nullptr);
    std::string d;
    for (size_t i = 0; i < u.size(); ++i) {
        if (u[i] == '%' && i + 2 < u.size() && isxdigit((unsigned char)u[i + 1]) &&
            isxdigit((unsigned char)u[i + 2])) {
            d += (char)strtol(u.substr(i + 1, 2).c_str(), nullptr, 16);
            i += 2;
        } else {
            d += u[i];
        }
    }
    int wn = MultiByteToWideChar(CP_UTF8, 0, d.c_str(), (int)d.size(), nullptr, 0);
    std::wstring w(wn, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, d.c_str(), (int)d.size(), &w[0], wn);
    return w;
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
    return MulDiv(w->fonts.S(g_fontPx), 18, 10);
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

const COLORREF kFindAccent = RGB(0xE5, 0x0B, 0x60);   // 入力欄の枠（入力中）と「見つかりません」
const COLORREF kFindBtn    = RGB(236, 239, 243);       // Find / Find Prev ボタン
const COLORREF kFindBtnHot = RGB(248, 249, 251);       // マウスが乗ったとき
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

// 検索欄の中の配置（入力欄の枠・件数・×）
struct FindLayout { RECT box, edit, prev, next, count, close; };
FindLayout GetFindLayout(MainWindow* w) {
    RECT rc;
    GetClientRect(w->findBar, &rc);
    const Fonts& f = w->fonts;
    FindLayout L{};
    int m = f.S(7);
    L.box = { f.S(10), m, f.S(10) + f.S(340), rc.bottom - m };
    if (L.box.right > rc.right - f.S(360)) L.box.right = std::max(L.box.left + f.S(80), (LONG)rc.right - f.S(360));
    // 入力欄は文字の高さで、枠の縦中央に置く
    HDC hdc = GetDC(w->findBar);
    HGDIOBJ old = SelectObject(hdc, f.ui);
    TEXTMETRICW tm;
    GetTextMetricsW(hdc, &tm);
    SelectObject(hdc, old);
    ReleaseDC(w->findBar, hdc);
    int eh = tm.tmHeight;
    int ey = (L.box.top + L.box.bottom - eh) / 2;
    L.edit = { L.box.left + f.S(8), ey, L.box.right - f.S(8), ey + eh };
    int cs = f.S(26);
    L.close = { rc.right - f.S(10) - cs, (rc.bottom - cs) / 2, rc.right - f.S(10), (rc.bottom + cs) / 2 };
    // 「Find」「Find Prev」ボタン（平らなボタン。入力欄のすぐ右。Sublime Text と同じ並び）
    L.next = { L.box.right + f.S(8), L.box.top, L.box.right + f.S(8) + f.S(80), L.box.bottom };
    L.prev = { L.next.right + f.S(6), L.box.top, L.next.right + f.S(6) + f.S(96), L.box.bottom };
    L.count = { L.prev.right + f.S(14), 0, L.close.left - f.S(8), rc.bottom };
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

// 今の一致が見えるようにスクロールする
void RevealFind(MainWindow* w) {
    Document* d = w->Active();
    if (!d) return;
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
    RevealFind(w);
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
        SetBkColor((HDC)wp, RGB(255, 255, 255));
        return (LRESULT)GetStockObject(WHITE_BRUSH);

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
            fill(rc, kBarBg);
            fill({ 0, 0, rc.right, std::max(1, f.S(1)) }, kBarLine);

            // 入力欄の枠（入力中はピンク）
            bool focus = GetFocus() == w->findEdit;
            int t = std::max(1, f.S(1));
            fill(L.box, focus ? kFindAccent : kBarLine);
            fill({ L.box.left + t, L.box.top + t, L.box.right - t, L.box.bottom - t }, RGB(255, 255, 255));

            // 件数
            SetBkMode(hdc, TRANSPARENT);
            HGDIOBJ oldFont = SelectObject(hdc, f.ui);
            Document* d = w->Active();
            std::wstring msgText;
            COLORREF col = kTabText;
            if (d && !d->findQuery.empty()) {
                if (d->findMatches.empty()) { msgText = L"0 / 0"; col = kFindAccent; }   // 見つからないときはピンク
                else msgText = std::to_wstring(d->findCur + 1) + L" / " +
                               std::to_wstring(d->findMatches.size());
            }
            SetTextColor(hdc, col);
            RECT cr = L.count;
            DrawTextW(hdc, msgText.c_str(), -1, &cr, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);

            // 「Find」「Find Prev」：文字だけの平らなボタン。乗ると明るくなる。一致が無いときは文字を薄く
            bool can = d && !d->findMatches.empty();
            auto button = [&](RECT r, const wchar_t* label, int id) {
                fill(r, can && w->findHot == id ? kFindBtnHot : kFindBtn);
                SelectObject(hdc, f.ui);
                SetTextColor(hdc, can ? kTabTextAct : kHint);
                DrawTextW(hdc, label, -1, &r, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
            };
            button(L.next, L"Find", 2);
            button(L.prev, L"Find Prev", 1);

            // ×（タブの × と同じ描き方）
            if (w->findHot == 3) fill(L.close, kCloseHover);
            int cx = (L.close.left + L.close.right) / 2, cy = (L.close.top + L.close.bottom) / 2;
            int a = f.S(5);
            HPEN pen = CreatePen(PS_SOLID, std::max(1, f.S(1)), kTabText);
            HGDIOBJ op = SelectObject(hdc, pen);
            MoveToEx(hdc, cx - a, cy - a, nullptr); LineTo(hdc, cx + a + 1, cy + a + 1);
            MoveToEx(hdc, cx + a, cy - a, nullptr); LineTo(hdc, cx - a - 1, cy + a + 1);
            SelectObject(hdc, op);
            DeleteObject(pen);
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
    std::wstring t = d ? d->title + L" - " + kAppName : std::wstring(kAppName);
    SetWindowTextW(w->hwnd, t.c_str());
}

void LayoutTabs(MainWindow* w) {
    RECT rc;
    GetClientRect(w->hwnd, &rc);
    const Fonts& f = w->fonts;
    int n = (int)w->tabs.size();
    w->tabRects.assign(n, RECT{});
    w->closeRects.assign(n, RECT{});
    if (n == 0) return;
    int left = f.S(6);
    int avail = rc.right - left - f.S(6);
    int tw = std::min(f.S(220), std::max(f.S(72), avail / n));
    int top = f.S(6), bottom = w->TabBarH();
    for (int i = 0; i < n; ++i) {
        RECT r = { left + i * tw, top, left + (i + 1) * tw, bottom };
        w->tabRects[i] = r;
        int cs = f.S(18);
        int cx = r.right - f.S(8) - cs;
        int cy = (r.top + r.bottom - cs) / 2;
        w->closeRects[i] = { cx, cy, cx + cs, cy + cs };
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
    for (int i = 0; i < (int)w->tabRects.size(); ++i) {
        if (PtInRect(&w->tabRects[i], pt)) {
            *onClose = PtInRect(&w->closeRects[i], pt) != FALSE;
            return i;
        }
    }
    return -1;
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
    InvalidateTabBar(w);
    UpdateTitle(w);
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
    g_closed.push_back(w->tabs[i]->path);
    w->tabs.erase(w->tabs.begin() + i);
    if (w->tabs.empty()) w->active = -1;
    else if (i < w->active) w->active--;
    else if (w->active >= (int)w->tabs.size()) w->active = (int)w->tabs.size() - 1;
    w->hoverTab = -1;
    LayoutTabs(w);
    InvalidateTabBar(w);
    UpdateTitle(w);
    RefreshView(w);
}

// ドラッグ中のタブをカーソルについて動かし、中央が隣のタブの位置に入ったら並べ替える
void DragTabTo(MainWindow* w, int x) {
    int i = w->pressTab;
    int n = (int)w->tabs.size();
    if (i < 0 || i >= n) return;
    int tw = w->tabRects[i].right - w->tabRects[i].left;
    int minX = w->tabRects[0].left;
    int maxX = w->tabRects[n - 1].left;
    w->tabDragX = std::min(std::max(x - w->tabGrabDx, minX), maxX);

    int to = std::min(std::max((w->tabDragX + tw / 2 - minX) / std::max(tw, 1), 0), n - 1);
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
        Fill(hdc, rc, kBarLine);   // 1px の枠
        RECT in = { rc.left + 1, rc.top + 1, rc.right - 1, rc.bottom - 1 };
        Fill(hdc, in, kTabActive);
        MainWindow* o = g_ghostOwner;
        Document* d = (o && o->pressTab >= 0 && o->pressTab < (int)o->tabs.size())
                          ? o->tabs[o->pressTab].get() : nullptr;
        if (o && d) {
            HGDIOBJ old = SelectObject(hdc, o->fonts.ui);
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, kTabTextAct);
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
    int x = spt.x - (w->fonts.S(6) + w->tabGrabDx) + adj.left;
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

    Fill(mem, { 0, 0, W, H }, kBarBg);
    Fill(mem, { 0, H - 1, W, H }, kBarLine);

    // ドラッグ中のタブは他のタブの上に重ねて、カーソル位置に描く
    int dragged = w->tabDragging ? w->pressTab : -1;
    int n = (int)w->tabs.size();
    for (int k = 0; k <= n; ++k) {
        int i = (k < n) ? k : dragged;
        if (i < 0 || (k < n && i == dragged)) continue;
        RECT r = w->tabRects[i];
        RECT cr = w->closeRects[i];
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
            SetDCBrushColor(mem, kTabActive);
            RoundRect(mem, r.left, r.top, r.right + 1, r.bottom + f.S(10), f.S(10), f.S(10));
        } else {
            if (hov) {
                RECT hr = { r.left + f.S(2), r.top + f.S(2), r.right - f.S(2), r.bottom - f.S(4) };
                SelectObject(mem, GetStockObject(NULL_PEN));
                SelectObject(mem, GetStockObject(DC_BRUSH));
                SetDCBrushColor(mem, kTabHover);
                RoundRect(mem, hr.left, hr.top, hr.right, hr.bottom, f.S(8), f.S(8));
            }
            // 隣り合う非アクティブなタブの間の区切り線
            bool nextActive = (i + 1 == w->active);
            if (!hov && !nextActive && i + 1 < (int)w->tabs.size() && i + 1 != w->hoverTab)
                Fill(mem, { r.right - 1, r.top + f.S(8), r.right, r.bottom - f.S(8) }, kBarLine);
        }

        RECT tr = { r.left + f.S(12), r.top, cr.left - f.S(4), r.bottom };
        SetTextColor(mem, act ? kTabTextAct : kTabText);
        DrawTextW(mem, w->tabs[i]->title.c_str(), -1, &tr,
                  DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);

        if (act || hov) {
            RECT c = cr;
            if (hov && w->hoverClose) {
                SelectObject(mem, GetStockObject(NULL_PEN));
                SelectObject(mem, GetStockObject(DC_BRUSH));
                SetDCBrushColor(mem, kCloseHover);
                Ellipse(mem, c.left, c.top, c.right + 1, c.bottom + 1);
            }
            int cx = (c.left + c.right) / 2, cy = (c.top + c.bottom) / 2, k = f.S(4);
            HPEN pen = CreatePen(PS_SOLID, std::max(1, f.S(1)), kTabText);
            HGDIOBJ op = SelectObject(mem, pen);
            MoveToEx(mem, cx - k, cy - k, nullptr);
            LineTo(mem, cx + k + 1, cy + k + 1);
            MoveToEx(mem, cx + k, cy - k, nullptr);
            LineTo(mem, cx - k - 1, cy + k + 1);
            SelectObject(mem, op);
            DeleteObject(pen);
        }
    }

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

bool OpenFileIn(MainWindow* w, const std::wstring& raw) {
    std::wstring path = FullPath(raw);

    // すでにどこかで開いていれば、そのタブを前に出すだけ
    MainWindow* ow = nullptr;
    int oi = -1;
    if (FindOpen(path, &ow, &oi)) {
        ActivateTab(ow, oi);
        if (ow != w) BringToFront(ow);
        return true;
    }

    auto doc = std::make_unique<Document>();
    if (!doc->Load(path)) {
        std::wstring msg = L"ファイルを開けませんでした。\n" + path;
        MessageBoxW(w->hwnd, msg.c_str(), kAppName, MB_OK | MB_ICONWARNING);
        return false;
    }
    w->tabs.push_back(std::move(doc));
    ActivateTab(w, (int)w->tabs.size() - 1);
    return true;
}

void OpenDialog(MainWindow* w) {
    std::vector<wchar_t> buf(32768, 0);
    OPENFILENAMEW ofn = { sizeof(ofn) };
    ofn.hwndOwner = w->hwnd;
    ofn.lpstrFilter = L"Markdown (*.md;*.markdown;*.txt)\0*.md;*.markdown;*.mdown;*.txt\0"
                      L"すべてのファイル (*.*)\0*.*\0";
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
        MessageBoxW(w->hwnd, L"ファイルを読み直せませんでした。", kAppName, MB_OK | MB_ICONWARNING);
        return;
    }
    RefreshView(w);
}

// リンクを開く。Web はブラウザ、.md はタブ、その他のファイルはエクスプローラーで場所を表示
void OpenLink(MainWindow* w, std::wstring url) {
    Document* d = w->Active();
    if (!d || url.empty() || url[0] == L'#') return;   // ページ内リンクは今後対応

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
        std::wstring msg = L"リンク先が見つかりませんでした。\n" + target;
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
    // 実行ファイルなどを勝手に起動しないよう、場所を表示するだけにする
    std::wstring args = L"/select,\"" + target + L"\"";
    ShellExecuteW(w->hwnd, nullptr, L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
}

// ----------------------------------------------------------------------
// 拡大縮小・コピー
// ----------------------------------------------------------------------

void ApplyZoom(int px) {
    px = std::min(std::max(px, kMinFontPx), kMaxFontPx);
    if (px == g_fontPx) return;
    g_fontPx = px;
    for (MainWindow* w : g_windows) {
        w->fonts.Create(w->fonts.dpi, g_fontPx);
        SendMessageW(w->findEdit, WM_SETFONT, (WPARAM)w->fonts.ui, TRUE);   // 古いフォントは消えたため
        RefreshView(w);
    }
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
    AppendMenuW(file, MF_STRING, IDM_OPEN, L"開く(&O)...\tCtrl+O");
    AppendMenuW(file, MF_STRING, IDM_NEW_WINDOW, L"新しいウィンドウ(&N)\tCtrl+N");
    AppendMenuW(file, MF_STRING, IDM_RELOAD, L"再読み込み(&R)\tF5");
    AppendMenuW(file, MF_STRING, IDM_REOPEN_TAB, L"閉じたタブを開き直す(&T)\tCtrl+Shift+T");
    AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(file, MF_STRING, IDM_CLOSE_TAB, L"タブを閉じる(&W)\tCtrl+W");
    AppendMenuW(file, MF_STRING, IDM_CLOSE_WINDOW, L"ウィンドウを閉じる\tCtrl+Shift+W");
    AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(file, MF_STRING, IDM_EXIT, L"終了(&X)");
    AppendMenuW(bar, MF_POPUP, (UINT_PTR)file, L"ファイル(&F)");

    HMENU edit = CreatePopupMenu();
    AppendMenuW(edit, MF_STRING, IDM_COPY, L"コピー(&C)\tCtrl+C");
    AppendMenuW(edit, MF_STRING, IDM_SELECT_ALL, L"すべて選択(&A)\tCtrl+A");
    AppendMenuW(edit, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(edit, MF_STRING, IDM_FIND, L"検索(&F)\tCtrl+F");
    AppendMenuW(edit, MF_STRING, IDM_FIND_NEXT, L"次を検索(&N)\tF3");
    AppendMenuW(edit, MF_STRING, IDM_FIND_PREV, L"前を検索(&P)\tShift+F3");
    AppendMenuW(bar, MF_POPUP, (UINT_PTR)edit, L"編集(&E)");

    HMENU view = CreatePopupMenu();
    AppendMenuW(view, MF_STRING, IDM_ZOOM_IN, L"拡大(&I)\tCtrl++");
    AppendMenuW(view, MF_STRING, IDM_ZOOM_OUT, L"縮小(&O)\tCtrl+-");
    AppendMenuW(view, MF_STRING, IDM_ZOOM_RESET, L"元の大きさ(&R)\tCtrl+0");
    AppendMenuW(view, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(view, MF_STRING, IDM_NEXT_TAB, L"次のタブ\tCtrl+Tab");
    AppendMenuW(view, MF_STRING, IDM_PREV_TAB, L"前のタブ\tCtrl+Shift+Tab");
    AppendMenuW(bar, MF_POPUP, (UINT_PTR)view, L"表示(&V)");

    HMENU help = CreatePopupMenu();
    AppendMenuW(help, MF_STRING, IDM_ABOUT, L"mdview について(&A)");
    AppendMenuW(bar, MF_POPUP, (UINT_PTR)help, L"ヘルプ(&H)");
    return bar;
}

HACCEL BuildAccelerators() {
    std::vector<ACCEL> a = {
        { FCONTROL | FVIRTKEY, 'O', IDM_OPEN },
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
    case IDM_ZOOM_IN:      ApplyZoom(g_fontPx + 1); break;
    case IDM_ZOOM_OUT:     ApplyZoom(g_fontPx - 1); break;
    case IDM_ZOOM_RESET:   ApplyZoom(kDefaultFontPx); break;
    case IDM_NEXT_TAB:     if (n > 1) ActivateTab(w, (w->active + 1) % n); break;
    case IDM_PREV_TAB:     if (n > 1) ActivateTab(w, (w->active + n - 1) % n); break;
    case IDM_ABOUT:
        MessageBoxW(w->hwnd,
            L"mdview - タブで開ける軽量 Markdown ビューア\n\n"
            L"Ctrl+O : 開く　　　　　Ctrl+W : タブを閉じる\n"
            L"Ctrl+Tab : 次のタブ　　Ctrl+Shift+T : 閉じたタブを開き直す\n"
            L"Alt+1～9 : タブを選ぶ　F5 : 再読み込み\n"
            L"Ctrl+C : コピー　　　　Ctrl+A : すべて選択\n"
            L"Ctrl+F : 検索　　　　　F3 / Shift+F3 : 次・前を検索\n"
            L"Ctrl+ホイール / Ctrl++ / Ctrl+- : 拡大・縮小\n\n"
            L"ファイルをウィンドウにドロップしても開けます。",
            L"mdview について", MB_OK | MB_ICONINFORMATION);
        break;
    default:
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

void UpdateCaretFromPoint(MainWindow* w, int x, int y) {
    Document* d = w->Active();
    if (!d) return;
    HDC hdc = GetDC(w->view);
    TextPos p;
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
            Fill(mem, rc, RGB(255, 255, 255));
            HGDIOBJ of = SelectObject(mem, w->fonts.ui);
            SetBkMode(mem, TRANSPARENT);
            SetTextColor(mem, kHint);
            const wchar_t* hint = L"Markdown ファイルをここにドロップしてください\nCtrl+O でも開けます";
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
        if (GET_KEYSTATE_WPARAM(wp) & MK_CONTROL) {
            w->zoomRemainder += delta;
            while (w->zoomRemainder >= WHEEL_DELTA) { ApplyZoom(g_fontPx + 1); w->zoomRemainder -= WHEEL_DELTA; }
            while (w->zoomRemainder <= -WHEEL_DELTA) { ApplyZoom(g_fontPx - 1); w->zoomRemainder += WHEEL_DELTA; }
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
        if (y < 0 || y > ViewHeight(w)) SetTimer(hwnd, kAutoScrollTimer, 30, nullptr);
        else KillTimer(hwnd, kAutoScrollTimer);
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
        if (!w->selecting || dy == 0 || !d) {
            KillTimer(hwnd, kAutoScrollTimer);
            return 0;
        }
        ScrollTo(w, d->scrollY + (dy > 0 ? std::max(1, dy / 2) : std::min(-1, dy / 2)));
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
        KillTimer(hwnd, kAutoScrollTimer);
        ReleaseCapture();
        if (d && w->pressLink >= 0 && !d->HasSelection() &&
            w->pressLink < (int)d->links.size()) {
            std::wstring url = d->links[w->pressLink];
            w->pressLink = -1;
            OpenLink(w, url);
        }
        return 0;
    }

    case WM_CAPTURECHANGED:
        w->selecting = false;
        w->dragBox = -1;
        KillTimer(hwnd, kAutoScrollTimer);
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
        AppendMenuW(m, MF_STRING | (d->HasSelection() ? 0 : MF_GRAYED), IDM_COPY, L"コピー(&C)\tCtrl+C");
        AppendMenuW(m, MF_STRING, IDM_SELECT_ALL, L"すべて選択(&A)\tCtrl+A");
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

    switch (msg) {
    case WM_CREATE:
        w->fonts.Create((int)GetDpiForWindow(hwnd), g_fontPx);
        w->view = CreateWindowExW(WS_EX_ACCEPTFILES, kViewClass, L"",
                                  WS_CHILD | WS_VISIBLE | WS_VSCROLL,
                                  0, 0, 0, 0, hwnd, nullptr, g_inst, nullptr);
        w->findBar = CreateWindowExW(0, kFindClass, L"", WS_CHILD | WS_CLIPCHILDREN,
                                     0, 0, 0, 0, hwnd, nullptr, g_inst, nullptr);
        DragAcceptFiles(hwnd, TRUE);
        g_windows.push_back(w);
        if (!g_lastActive) g_lastActive = w;
        SetTimer(hwnd, kWatchTimer, kWatchInterval, nullptr);
        return 0;

    case WM_TIMER:
        if (wp != kWatchTimer) break;
        if (!IsIconic(hwnd)) ReloadIfChanged(w);   // 最小化中は表に出たときに確かめる
        return 0;

    case WM_SIZE: {
        LayoutMain(w);
        LayoutTabs(w);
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

    case WM_ACTIVATE:
        if (LOWORD(wp) != WA_INACTIVE) {
            g_lastActive = w;
            SetFocus(w->view);
            ReloadIfChanged(w);   // ほかのエディタで保存して戻ってきたとき、すぐ反映する
            return 0;
        }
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
                        w->tabDragX = w->tabRects[w->pressTab].left;
                        InvalidateTabBar(w);
                    }
                    ShowGhost(w, spt);
                }
            }
            return 0;
        }
        bool onClose = false;
        int i = HitTab(w, pt, &onClose);
        if (i != w->hoverTab || onClose != w->hoverClose) {
            w->hoverTab = i;
            w->hoverClose = onClose;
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
        if (w->hoverTab != -1) {
            w->hoverTab = -1;
            w->hoverClose = false;
            InvalidateTabBar(w);
        }
        return 0;

    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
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
            w->tabGrabDx = pt.x - w->tabRects[i].left;
            w->tabDragX = w->tabRects[i].left;
            SetCapture(hwnd);
        } else if (msg == WM_LBUTTONDBLCLK) {
            OpenDialog(w);   // タブ列の空き部分をダブルクリックで開く
        }
        return 0;
    }

    case WM_LBUTTONUP: {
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
    case WM_MOUSEHWHEEL:
        return SendMessageW(w->view, msg, wp, lp);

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
        w->fonts.Create(HIWORD(wp), g_fontPx);
        SendMessageW(w->findEdit, WM_SETFONT, (WPARAM)w->fonts.ui, FALSE);
        const RECT* r = (const RECT*)lp;
        SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        LayoutTabs(w);
        InvalidateRect(hwnd, nullptr, FALSE);
        RefreshView(w);
        return 0;
    }

    case WM_DESTROY: {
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
    HWND h = CreateWindowExW(WS_EX_ACCEPTFILES, kMainClass, kAppName,
                             WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                             CW_USEDEFAULT, CW_USEDEFAULT, MulDiv(960, dpi, 96), MulDiv(820, dpi, 96),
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

    // すでに mdview が動いていれば、そちらに開いてもらって終わる。
    // ミューテックスのハンドルはプロセスが終わるまで持ち続ける（閉じると次の起動が単独扱いになる）。
    HANDLE instanceMutex = CreateMutexW(nullptr, FALSE, kInstanceMutex);
    if (instanceMutex && GetLastError() == ERROR_ALREADY_EXISTS && ForwardToExistingInstance()) {
        CloseHandle(instanceMutex);
        return 0;
    }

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
