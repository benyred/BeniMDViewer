// 配色（テーマ：ライト / ダーク / Windows に合わせる、と基準の色）
// 色はすべてここの g_col にまとめる。リンク・選択・表の見出しなどは基準の1色から計算する。
#pragma once
#include <windows.h>
#include "syntax.h"

enum ThemeMode { kThemeLight = 0, kThemeDark = 1, kThemeSystem = 2 };

const COLORREF kDefaultAccent = RGB(0xE5, 0x0B, 0x60);   // 基準の色のデフォルト（会社の色）

struct Colors {
    bool dark = false;

    // ---- 本文（view.cpp）----
    COLORREF bg, text, muted;
    COLORREF link;                 // リンク・コピーアイコン・タスクのチェック・画像の枠のアイコン
    COLORREF codeBg, codeSpan, rule, quoteBar;
    COLORREF selBg;                // 選択の背景（基準の色を薄く）
    COLORREF scrollTrack, scrollThumb, scrollThumbHot;
    COLORREF btnBg, btnBorder;     // コードのコピーボタン
    COLORREF findBorder, findCur;  // 検索の候補の枠・今の一致の塗り
    COLORREF tableHead, tableHeadText, tableHeadSel, tableEven;
    COLORREF taskBorder, taskFill;
    COLORREF detBorder, detOpenBorder;   // <details> の枠（閉じているとき・開いているとき）
    COLORREF syn[SC_COUNT];        // コードの色分け（syntax.h の SynClass の順。syn[0] は使わず text）

    // ---- タブ列・検索欄・ツールチップ（main.cpp）----
    COLORREF barBg, barLine, tabHover, tabActive, tabText, tabTextAct;
    COLORREF closeHover, hint, arrowOff, marker;
    COLORREF findAccent, editBg;
    COLORREF tipBorder;
};

extern Colors g_col;

// テーマと基準の色から g_col を作り直す。mode が kThemeSystem なら Windows の設定を見る
void ApplyColors(int mode, COLORREF accent);
// Windows の「アプリのモード」がダークか
bool SystemIsDark();
// ウィンドウのタイトルバーをテーマに合わせる（Windows 10 20H1 以降。古い Windows では何もしない）
void ApplyTitleBarTheme(HWND hwnd);

// ---- ダークのメニュー ----
// メニューの項目の一覧（ドロップダウン・右クリックメニュー）をテーマに合わせる（アプリ全体。
// Windows 10 1903 以降。公開されていない仕組みなので、使えない Windows では白いまま）
void ApplyMenuTheme();
// メニューバーを自前で描く。ダークのときだけ処理して true を返す（*result を返り値にする）。
// メインウィンドウのウィンドウ手続きの最初で呼ぶ
bool HandleMenuBarMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, LRESULT* result);
