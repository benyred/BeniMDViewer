// なめらかな図形とアイコン（Direct2D）。GDI の絵の上に、ふちをなめらかにした図形を重ねて描く。
// Direct2D が使えない Windows では GDI で描く（ギザギザになるだけで、見た目は同じ）
#pragma once
#include <windows.h>

// 塗りつぶした多角形（▼▲◀▶ など）。座標はピクセル
void AaPolygon(HDC hdc, const POINT* pts, int n, COLORREF c);
// 線（× など）。太さはピクセル
void AaLine(HDC hdc, float x1, float y1, float x2, float y2, float width, COLORREF c);
// 塗りつぶした角丸四角（radius は角の半径。ホバーの背景など）と丸
void AaRoundRect(HDC hdc, RECT r, float radius, COLORREF c);
void AaEllipse(HDC hdc, RECT r, COLORREF c);

// Direct2D を一時的に使わず GDI で描く（印刷中。プリンターの DC には Direct2D をつながない）
void PauseSmoothDrawing(bool pause);

// SVG のアイコン（exe に入れたもの。res\mdview.rc の RCDATA）
enum SvgIcon {
    kIconCopy = 0,     // コピー
    kIconCopied,       // コピーしたあとのチェック
    kIconCheck,        // タスクのチェックボックス（空）
    kIconChecked,      // タスクのチェックボックス（チェックあり）
    kIconImage,        // 画像の枠のアイコン
    kIconSearch,       // 検索欄の虫眼鏡
    kIconDetails,      // <details> の開閉（下向き。開いたときは上下逆さに描く）
    kIconCount
};
// SVG の中で色を書いていない部分（黒）を fill で、"#ccc" の部分を gray で塗って、
// (x, y) から一辺 size の正方形に描く。描けなかったら false（呼び出し側で GDI で描く）
// flipV なら上下逆さに描く
bool DrawSvgIcon(HDC hdc, SvgIcon icon, int x, int y, int size, COLORREF fill, COLORREF gray,
                 bool flipV = false);
