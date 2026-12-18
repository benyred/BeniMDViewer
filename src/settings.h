// 設定の保存と読み込み（exe と同じフォルダの settings.ini）
#pragma once
#include <string>
#include <vector>
#include "theme.h"
#include "lang.h"

struct Settings {
    int fontPx = 16;        // ふだんの本文の文字の大きさ（設定の「フォント...」で変える。Ctrl+ホイールの拡大は保存しない）
    std::wstring fontFace;  // 本文の書体。空なら Windows の UI と同じ書体（Yu Gothic UI など）
    std::wstring codeFace;  // コードの書体（等幅だけ選べる）。空なら Consolas。大きさは本文に合わせる
    int theme = kThemeSystem;           // テーマ（kThemeLight / kThemeDark / kThemeSystem）。初めは Windows に合わせる
    COLORREF accent = kDefaultAccent;   // 基準の色
    int language = kLangSystem;         // 表示言語（Lang の番号。kLangSystem なら Windows に合わせる）
    bool restoreTabs = false;           // 起動したとき、前回終了したときに開いていたファイルを開き直す
    int winW = 0, winH = 0;             // 最後に閉じたウィンドウの大きさ（96 DPI での px）。0 ならふつうの大きさ
};

// settings.ini の場所（exe と同じフォルダ）
std::wstring SettingsPath();
// 読み込む。ファイルが無い・値が壊れているときは初期値のまま
void LoadSettings(Settings* s);
// 書き込む。書き込めなかったら false（Program Files の中など）
bool SaveSettings(const Settings& s);
// ウィンドウの大きさだけ書き込む（ウィンドウを閉じるたびに呼ぶ。書けなくても黙って続ける）
bool SaveWindowSize(int w, int h);

// 最近使ったファイル（[Recent] の File1〜）。「初期設定に戻す」では消さないので Settings とは分ける
const int kMaxRecent = 10;
void LoadRecent(std::vector<std::wstring>* list);
bool SaveRecent(const std::vector<std::wstring>& list);

// 前回終了したときに開いていたファイル（[Session] の File1〜 と、前に出ていたタブの番号 Active）
void LoadSession(std::vector<std::wstring>* list, int* active);
bool SaveSession(const std::vector<std::wstring>& list, int active);
