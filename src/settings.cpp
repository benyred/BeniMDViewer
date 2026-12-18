// 設定の保存と読み込み（exe と同じフォルダの settings.ini）
#include "settings.h"
#include <windows.h>
#include <cwchar>

namespace {

const wchar_t kSection[] = L"View";
const wchar_t* const kThemeNames[] = { L"light", L"dark", L"system" };   // ThemeMode の順

// 初めて作るときは UTF-16 の BOM を書いておく（フォント名やファイルの場所などの日本語を保存するため。
// BOM が無いと Windows は ANSI のファイルとして書き込む）
bool EnsureIniFile(const std::wstring& path) {
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) return true;
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    const unsigned char bom[2] = { 0xFF, 0xFE };
    DWORD written = 0;
    BOOL ok = WriteFile(h, bom, 2, &written, nullptr);
    CloseHandle(h);
    return ok != FALSE;
}

} // namespace

std::wstring SettingsPath() {
    wchar_t buf[MAX_PATH * 2];
    DWORD n = GetModuleFileNameW(nullptr, buf, ARRAYSIZE(buf));
    std::wstring p(buf, (n > 0 && n < ARRAYSIZE(buf)) ? n : 0);
    size_t slash = p.find_last_of(L"\\/");
    p = (slash == std::wstring::npos) ? L"." : p.substr(0, slash);
    return p + L"\\settings.ini";
}

void LoadSettings(Settings* s) {
    const std::wstring path = SettingsPath();
    int px = (int)GetPrivateProfileIntW(kSection, L"FontPx", s->fontPx, path.c_str());
    if (px >= 9 && px <= 40) s->fontPx = px;   // main.cpp の kMinFontPx〜kMaxFontPx
    wchar_t face[LF_FACESIZE] = {};
    GetPrivateProfileStringW(kSection, L"FontFace", L"", face, LF_FACESIZE, path.c_str());
    s->fontFace = face;
    wchar_t codeFace[LF_FACESIZE] = {};
    GetPrivateProfileStringW(kSection, L"CodeFont", L"", codeFace, LF_FACESIZE, path.c_str());
    s->codeFace = codeFace;

    wchar_t v[32] = {};
    GetPrivateProfileStringW(kSection, L"Theme", L"", v, ARRAYSIZE(v), path.c_str());
    for (int i = 0; i < 3; ++i)
        if (lstrcmpiW(v, kThemeNames[i]) == 0) s->theme = i;
    // 基準の色は "#e50b60" の形
    GetPrivateProfileStringW(kSection, L"Accent", L"", v, ARRAYSIZE(v), path.c_str());
    if (v[0] == L'#' && lstrlenW(v) == 7) {
        wchar_t* end = nullptr;
        unsigned long rgb = wcstoul(v + 1, &end, 16);
        if (end && *end == 0) s->accent = RGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
    }
    GetPrivateProfileStringW(kSection, L"Language", L"system", v, ARRAYSIZE(v), path.c_str());
    s->language = LanguageFromCode(v);
    s->restoreTabs = GetPrivateProfileIntW(kSection, L"RestoreTabs", 0, path.c_str()) != 0;
    int ww = (int)GetPrivateProfileIntW(kSection, L"WindowWidth", 0, path.c_str());
    int wh = (int)GetPrivateProfileIntW(kSection, L"WindowHeight", 0, path.c_str());
    if (ww >= 200 && ww <= 20000 && wh >= 150 && wh <= 20000) {   // 壊れた値なら、ふつうの大きさのまま
        s->winW = ww;
        s->winH = wh;
    }
}

bool SaveWindowSize(int w, int h) {
    const std::wstring path = SettingsPath();
    if (!EnsureIniFile(path)) return false;
    wchar_t v[16];
    wsprintfW(v, L"%d", w);
    bool ok = WritePrivateProfileStringW(kSection, L"WindowWidth", v, path.c_str()) != FALSE;
    wsprintfW(v, L"%d", h);
    return WritePrivateProfileStringW(kSection, L"WindowHeight", v, path.c_str()) && ok;
}

bool SaveSettings(const Settings& s) {
    const std::wstring path = SettingsPath();
    if (!EnsureIniFile(path)) return false;
    wchar_t v[16], accent[16];
    wsprintfW(v, L"%d", s.fontPx);
    wsprintfW(accent, L"#%02x%02x%02x", GetRValue(s.accent), GetGValue(s.accent), GetBValue(s.accent));
    const int theme = (s.theme >= 0 && s.theme < 3) ? s.theme : kThemeSystem;
    return WritePrivateProfileStringW(kSection, L"FontPx", v, path.c_str()) &&
           WritePrivateProfileStringW(kSection, L"FontFace", s.fontFace.c_str(), path.c_str()) &&
           WritePrivateProfileStringW(kSection, L"CodeFont", s.codeFace.c_str(), path.c_str()) &&
           WritePrivateProfileStringW(kSection, L"Theme", kThemeNames[theme], path.c_str()) &&
           WritePrivateProfileStringW(kSection, L"Accent", accent, path.c_str()) &&
           WritePrivateProfileStringW(kSection, L"Language", LanguageCode(s.language), path.c_str()) &&
           WritePrivateProfileStringW(kSection, L"RestoreTabs", s.restoreTabs ? L"1" : L"0", path.c_str()) &&
           SaveWindowSize(s.winW, s.winH);
}

namespace {

// [section] の File1〜File{max} を読む（空のキーは飛ばす）
void LoadList(const wchar_t* section, int max, std::vector<std::wstring>* list) {
    const std::wstring path = SettingsPath();
    list->clear();
    for (int i = 1; i <= max; ++i) {
        wchar_t key[16], v[MAX_PATH * 2] = {};
        wsprintfW(key, L"File%d", i);
        GetPrivateProfileStringW(section, key, L"", v, ARRAYSIZE(v), path.c_str());
        if (v[0]) list->push_back(v);
    }
}

// [section] をいったん消して File1〜 を書き直す
bool SaveList(const wchar_t* section, const std::vector<std::wstring>& list, int max) {
    const std::wstring path = SettingsPath();
    if (!EnsureIniFile(path)) return false;
    WritePrivateProfileStringW(section, nullptr, nullptr, path.c_str());
    bool ok = true;
    for (int i = 0; i < (int)list.size() && i < max; ++i) {
        wchar_t key[16];
        wsprintfW(key, L"File%d", i + 1);
        ok = WritePrivateProfileStringW(section, key, list[i].c_str(), path.c_str()) && ok;
    }
    return ok;
}

const int kMaxSession = 500;   // 開き直すタブの上限（ini が際限なく大きくならないように）

} // namespace

void LoadRecent(std::vector<std::wstring>* list) { LoadList(L"Recent", kMaxRecent, list); }
bool SaveRecent(const std::vector<std::wstring>& list) { return SaveList(L"Recent", list, kMaxRecent); }

void LoadSession(std::vector<std::wstring>* list, int* active) {
    LoadList(L"Session", kMaxSession, list);
    *active = (int)GetPrivateProfileIntW(L"Session", L"Active", 0, SettingsPath().c_str());
}

bool SaveSession(const std::vector<std::wstring>& list, int active) {
    if (!SaveList(L"Session", list, kMaxSession)) return false;
    if (list.empty()) return true;
    wchar_t v[16];
    wsprintfW(v, L"%d", active);
    return WritePrivateProfileStringW(L"Session", L"Active", v, SettingsPath().c_str()) != FALSE;
}
