// 設定の保存と読み込み（exe と同じフォルダの settings.ini）
#pragma once
#include <string>

struct Settings {
    int fontPx = 16;   // ふだんの本文の文字の大きさ（設定画面で変える。Ctrl+ホイールの拡大は保存しない）
};

// settings.ini の場所（exe と同じフォルダ）
std::wstring SettingsPath();
// 読み込む。ファイルが無い・値が壊れているときは初期値のまま
void LoadSettings(Settings* s);
// 書き込む。書き込めなかったら false（Program Files の中など）
bool SaveSettings(const Settings& s);
