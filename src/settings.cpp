// 設定の保存と読み込み（exe と同じフォルダの settings.ini）
#include "settings.h"
#include <windows.h>
#include <cwchar>

namespace {

const wchar_t kSection[] = L"View";
const wchar_t* const kThemeNames[] = { L"light", L"dark", L"system" };   // ThemeMode の順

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
}

bool SaveSettings(const Settings& s) {
    const std::wstring path = SettingsPath();
    // 初めて作るときは UTF-16 の BOM を書いておく（あとでフォント名などの日本語を保存するため。
    // BOM が無いと Windows は ANSI のファイルとして書き込む）
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        const unsigned char bom[2] = { 0xFF, 0xFE };
        DWORD written = 0;
        BOOL ok = WriteFile(h, bom, 2, &written, nullptr);
        CloseHandle(h);
        if (!ok) return false;
    }
    wchar_t v[16], accent[16];
    wsprintfW(v, L"%d", s.fontPx);
    wsprintfW(accent, L"#%02x%02x%02x", GetRValue(s.accent), GetGValue(s.accent), GetBValue(s.accent));
    const int theme = (s.theme >= 0 && s.theme < 3) ? s.theme : kThemeSystem;
    return WritePrivateProfileStringW(kSection, L"FontPx", v, path.c_str()) &&
           WritePrivateProfileStringW(kSection, L"FontFace", s.fontFace.c_str(), path.c_str()) &&
           WritePrivateProfileStringW(kSection, L"CodeFont", s.codeFace.c_str(), path.c_str()) &&
           WritePrivateProfileStringW(kSection, L"Theme", kThemeNames[theme], path.c_str()) &&
           WritePrivateProfileStringW(kSection, L"Accent", accent, path.c_str()) &&
           WritePrivateProfileStringW(kSection, L"Language", LanguageCode(s.language), path.c_str());
}
