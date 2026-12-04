// 印刷
#include "print.h"
#include "view.h"
#include "theme.h"
#include "lang.h"
#include "gfx.h"
#include <commdlg.h>
#include <algorithm>
#include <climits>
#include <vector>

namespace {

// 印刷画面で選んだプリンターと設定（アプリを閉じるまで覚えておく）
HGLOBAL g_devMode = nullptr;
HGLOBAL g_devNames = nullptr;

// ページの区切り（各ページの先頭の y）。行の途中では切らない。1ページより高い行（大きな画像など）は
// 1ページずつに分けて描く
std::vector<int> Paginate(const Document& d, int pageH) {
    std::vector<int> starts{ 0 };
    for (const LayoutLine& ll : d.lines) {
        int start = starts.back();
        if (ll.y + ll.h <= start + pageH) continue;
        if (ll.y > start) {
            starts.push_back(ll.y);
            start = ll.y;
        }
        while (ll.y + ll.h > start + pageH) {   // 1ページに入らない行
            start += pageH;
            starts.push_back(start);
        }
    }
    // 最後のページが空なら除く
    while (starts.size() > 1 && starts.back() >= d.contentHeight) starts.pop_back();
    return starts;
}

} // namespace

void PrintDocument(HWND owner, const Document& src, int fontPx, const std::wstring& bodyFace,
                   const std::wstring& codeFace, int theme, COLORREF accent) {
    // カラーかモノクロかは、印刷画面（プリンターの設定）に任せる。Windows 11 の新しい印刷画面は
    // アプリが渡した色の設定を使わないため、モノクロを初期値にするのはやめた（ユーザー決定）
    PRINTPAGERANGE range = { 1, 1 };
    PRINTDLGEXW pd = { sizeof(pd) };
    pd.hwndOwner = owner;
    pd.hDevMode = g_devMode;
    pd.hDevNames = g_devNames;
    pd.Flags = PD_RETURNDC | PD_NOSELECTION | PD_NOCURRENTPAGE | PD_USEDEVMODECOPIESANDCOLLATE;
    pd.nMaxPageRanges = 1;
    pd.lpPageRanges = &range;
    pd.nMinPage = 1;
    pd.nMaxPage = 9999;   // ページ数は、プリンターと用紙が決まるまで分からない
    pd.nCopies = 1;
    pd.nStartPage = START_PAGE_GENERAL;
    HRESULT hr = PrintDlgExW(&pd);
    g_devMode = pd.hDevMode;     // 次に印刷するときも同じプリンターと設定で開く
    g_devNames = pd.hDevNames;
    if (FAILED(hr) || pd.dwResultAction != PD_RESULT_PRINT || !pd.hDC) {
        if (pd.hDC) DeleteDC(pd.hDC);
        return;
    }
    HDC dc = pd.hDC;
    HCURSOR oldCursor = SetCursor(LoadCursor(nullptr, IDC_WAIT));
    int first = 1, last = INT_MAX;
    if ((pd.Flags & PD_PAGENUMS) && pd.nPageRanges > 0) {
        first = (int)range.nFromPage;
        last = (int)range.nToPage;
    }
    bool ok = PrintToDC(dc, src, fontPx, bodyFace, codeFace, theme, accent, first, last, nullptr);
    DeleteDC(dc);
    SetCursor(oldCursor);
    if (!ok) MessageBoxW(owner, T(S_PRINT_FAILED), L"BeniMD Viewer", MB_OK | MB_ICONWARNING);
}

bool PrintToDC(HDC dc, const Document& src, int fontPx, const std::wstring& bodyFace,
               const std::wstring& codeFace, int theme, COLORREF accent, int first, int last,
               const wchar_t* outputFile, int* pageCount) {
    // 紙は白いので、色はいつもライト。なめらかな描画（Direct2D）はプリンターにはつながない
    ApplyColors(kThemeLight, accent);
    PauseSmoothDrawing(true);

    // 用紙の端から 12mm の余白（印刷できない縁の分は差し引く）。
    // プリンターでない DC（動作確認で画像に描くとき）は、DC の大きさを用紙とみなし、印刷の手続きは飛ばす
    const bool printer = GetDeviceCaps(dc, TECHNOLOGY) == DT_RASPRINTER;
    const int dpiX = GetDeviceCaps(dc, LOGPIXELSX), dpiY = GetDeviceCaps(dc, LOGPIXELSY);
    BITMAP bmp{};   // 画像の DC なら、その画像の大きさ
    if (!printer) GetObjectW(GetCurrentObject(dc, OBJ_BITMAP), sizeof(bmp), &bmp);
    const int physW = printer ? GetDeviceCaps(dc, PHYSICALWIDTH) : bmp.bmWidth;
    const int physH = printer ? GetDeviceCaps(dc, PHYSICALHEIGHT) : bmp.bmHeight;
    const int offX = printer ? GetDeviceCaps(dc, PHYSICALOFFSETX) : 0;
    const int offY = printer ? GetDeviceCaps(dc, PHYSICALOFFSETY) : 0;
    const int marginX = MulDiv(120, dpiX, 254), marginY = MulDiv(120, dpiY, 254);
    const int left = marginX - offX, top = marginY - offY;
    const int width = physW - 2 * marginX, height = physH - 2 * marginY;

    Fonts fonts;
    fonts.Create(dpiY, fontPx, bodyFace, codeFace);
    const int footerH = fonts.S(28);
    const int pageH = height - footerH;

    // 印刷用に文書を写して組み直す（選択・検索・ホバーなどは印刷しない）
    Document d = src;
    d.wrapCode = true;
    d.ClearSelection();
    d.ClearFind();
    d.hoverBox = d.copiedBox = -1;
    d.LoadImages();   // 透明な部分を白い背景に重ねて読み直す
    d.InvalidateLayout();
    d.EnsureLayout(dc, fonts, width);
    std::vector<int> starts = Paginate(d, pageH);
    const int total = (int)starts.size();

    first = std::max(1, first);
    last = std::min(total, last);

    bool ok = width > 0 && pageH > 0;
    DOCINFOW di = { sizeof(di) };
    di.lpszDocName = d.title.c_str();
    di.lpszOutput = outputFile;
    if (ok && printer) ok = StartDocW(dc, &di) > 0;
    for (int p = first; ok && p <= last; ++p) {
        if (printer && StartPage(dc) <= 0) { ok = false; break; }
        // 本文：ページの範囲だけを切り抜いて描く。下端は次のページの先頭まで
        // （次のページへ送った行が、このページの下に少しだけ描かれないように）
        const int bottom = (p < total) ? std::min(pageH, starts[p] - starts[p - 1]) : pageH;
        int saved = SaveDC(dc);
        SetViewportOrgEx(dc, left, top, nullptr);
        IntersectClipRect(dc, 0, 0, width, bottom);
        d.scrollY = starts[p - 1];
        d.Paint(dc, fonts, width, pageH);
        RestoreDC(dc, saved);

        // ページの下：左にファイル名、右に「3 / 12」
        saved = SaveDC(dc);
        SetViewportOrgEx(dc, left, top, nullptr);
        SelectObject(dc, fonts.ui);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, g_col.muted);
        RECT fr = { 0, height - footerH + fonts.S(8), width, height };
        wchar_t num[32];
        wsprintfW(num, L"%d / %d", p, total);
        DrawTextW(dc, num, -1, &fr, DT_RIGHT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
        SIZE ns{};
        GetTextExtentPoint32W(dc, num, lstrlenW(num), &ns);
        RECT tr = fr;
        tr.right -= ns.cx + fonts.S(16);
        DrawTextW(dc, d.title.c_str(), -1, &tr,
                  DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        RestoreDC(dc, saved);

        if (printer && EndPage(dc) <= 0) ok = false;
    }
    if (printer) {
        if (ok) EndDoc(dc); else AbortDoc(dc);
    }
    if (pageCount) *pageCount = total;

    PauseSmoothDrawing(false);
    ApplyColors(theme, accent);
    return ok;
}
