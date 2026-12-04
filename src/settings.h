// 設定の保存と読み込み（exe と同じフォルダの settings.ini）
#pragma once
#include <string>
#include "theme.h"
#include "lang.h"

struct Settings {
    int fontPx = 16;        // ふだんの本文の文字の大きさ（設定の「フォント...」で変える。Ctrl+ホイールの拡大は保存しない）
    std::wstring fontFace;  // 本文の書体。空なら Windows の UI と同じ書体（Yu Gothic UI など）
    std::wstring codeFace;  // コードの書体（等幅だけ選べる）。空なら Consolas。大きさは本文に合わせる
    int theme = kThemeSystem;           // テーマ（kThemeLight / kThemeDark / kThemeSystem）。初めは Windows に合わせる（ユーザー決定）
    COLORREF accent = kDefaultAccent;   // 基準の色
    int language = kLangSystem;         // 表示言語（Lang の番号。kLangSystem なら Windows に合わせる）
};

// settings.ini の場所（exe と同じフォルダ）
std::wstring SettingsPath();
// 読み込む。ファイルが無い・値が壊れているときは初期値のまま
void LoadSettings(Settings* s);
// 書き込む。書き込めなかったら false（Program Files の中など）
bool SaveSettings(const Settings& s);
