// 設定の保存と読み込み（exe と同じフォルダの settings.ini）
#include "settings.h"
#include <windows.h>

namespace {

const wchar_t kSection[] = L"View";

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
    wchar_t v[16];
    wsprintfW(v, L"%d", s.fontPx);
    return WritePrivateProfileStringW(kSection, L"FontPx", v, path.c_str()) &&
           WritePrivateProfileStringW(kSection, L"FontFace", s.fontFace.c_str(), path.c_str());
}
