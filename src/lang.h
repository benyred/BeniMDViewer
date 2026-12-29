// 表示言語（UI の文字）。文字は外部ファイルにせず、本体の表に持つ
#pragma once
#include <windows.h>
#include <string>

// 言語の並び（settings.ini とメニューの順）。増やすときは lang.cpp の表に列を足す
enum Lang { kLangJa = 0, kLangEn, kLangFr, kLangDe, kLangIt, kLangZh, kLangEs, kLangKo, kLangCount };
const int kLangSystem = -1;   // Windows の表示言語に合わせる

enum StrId {
    // メニュー
    S_M_FILE, S_M_OPEN, S_M_RECENT, S_M_RECENT_EMPTY, S_M_RECENT_CLEAR, S_M_NEW_WINDOW, S_M_RELOAD, S_M_REOPEN_TAB, S_M_CLOSE_TAB,
    S_M_CLOSE_WINDOW, S_M_PRINT, S_M_EXIT,
    S_M_EDIT, S_M_COPY, S_M_SELECT_ALL, S_M_FIND, S_M_FIND_NEXT, S_M_FIND_PREV,
    S_M_VIEW, S_M_ZOOM_IN, S_M_ZOOM_OUT, S_M_ZOOM_RESET, S_M_NEXT_TAB, S_M_PREV_TAB,
    S_M_SETTINGS, S_M_THEME, S_M_THEME_LIGHT, S_M_THEME_DARK, S_M_FOLLOW_WINDOWS,
    S_M_FONT, S_M_CODE_FONT, S_M_ACCENT, S_M_LANGUAGE, S_M_RESTORE_TABS, S_M_RESET,
    S_M_HELP, S_M_CHECK_UPDATE, S_M_ABOUT,
    // メッセージなど
    S_OPEN_FAILED, S_FILTER_ALL, S_RELOAD_FAILED, S_ANCHOR_NOT_FOUND, S_LINK_NOT_FOUND,
    S_SAVE_FAILED, S_RESET_CONFIRM, S_ABOUT_VERSION, S_ABOUT_DESC, S_DROP_HINT,
    S_IMAGE, S_IMAGE_MISSING, S_PRINT_FAILED,
    S_COUNT
};

// 言語を決める（kLangSystem なら Windows の表示言語。8つのどれでもなければ English）
void SetLanguage(int setting);
int CurrentLanguage();
// 言語の名前（その言語自身の書き方。メニュー用）
const wchar_t* LanguageName(int lang);
// settings.ini での名前（"ja" など）と番号の変換。知らない名前なら kLangSystem
const wchar_t* LanguageCode(int lang);
int LanguageFromCode(const std::wstring& code);

// 今の言語の文字
const wchar_t* T(StrId id);
// {app} {dir} などを置き換えた文字
std::wstring Tf(StrId id, const wchar_t* key1, const std::wstring& val1,
                const wchar_t* key2 = nullptr, const std::wstring& val2 = L"");
// メニューの文字から "(&A)" や "&" と、Tab 以降（ショートカット）を取り除く（画面の見出し用）
std::wstring StripMenuText(const std::wstring& s);
// 画面の文字（タブ列・検索欄など）に使う書体。言語に合った書体が要るときだけ返す（なければ nullptr）
const wchar_t* UiFaceForLanguage();
