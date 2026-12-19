#include "view.h"
#include "image.h"
#include "theme.h"
#include "lang.h"
#include "gfx.h"
#include "syntax.h"
#include <algorithm>
#include <cctype>
#include <climits>
#include <cstdlib>
#include <cmath>
#include <cwchar>
#include <cwctype>

// 配色は theme.h の g_col（テーマと基準の色から計算）

// ----------------------------------------------------------------------
// フォント
// ----------------------------------------------------------------------

static int g_fontGen = 0;

static int CALLBACK FontExistsProc(const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM lp) {
    *(bool*)lp = true;
    return 0;
}

static bool FontExists(const wchar_t* face) {
    LOGFONTW lf = {};
    lf.lfCharSet = DEFAULT_CHARSET;
    wcsncpy_s(lf.lfFaceName, face, _TRUNCATE);
    bool found = false;
    HDC hdc = GetDC(nullptr);
    EnumFontFamiliesExW(hdc, &lf, FontExistsProc, (LPARAM)&found, 0);
    ReleaseDC(nullptr, hdc);
    return found;
}

// その書体が、指定の文字セット（日本語なら SHIFTJIS_CHARSET）を持っているか
static bool FontHasCharset(const wchar_t* face, BYTE charset) {
    LOGFONTW lf = {};
    lf.lfCharSet = charset;
    wcsncpy_s(lf.lfFaceName, face, _TRUNCATE);
    bool found = false;
    HDC hdc = GetDC(nullptr);
    EnumFontFamiliesExW(hdc, &lf, FontExistsProc, (LPARAM)&found, 0);
    ReleaseDC(nullptr, hdc);
    return found;
}

// コード中の日本語用フォント（英数字は ¥ 化を避けるため Consolas のまま）
static const wchar_t* CodeJaFace() {
    static const wchar_t* face = FontExists(L"BIZ UDGothic") ? L"BIZ UDGothic" : L"MS Gothic";
    return face;
}

// Consolas に無い（日本語などの）文字か
static bool NeedsJaFont(wchar_t c) {
    return c >= 0x2E80;
}

static HFONT MakeFont(int px, int weight, bool italic, const wchar_t* face) {
    return CreateFontW(-px, 0, 0, 0, weight, italic, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE, face);
}

// ---- 文字の幅 ----
// GetTextExtentPoint32 は、書体と大きさによっては実際に描く幅より小さい値を返す
// （VL ゴシックの奇数の大きさでは 1 文字 1px 小さい）。色やフォントの変わり目で塊を分けて並べると、
// その差で文字が重なるので、実際の描き方と同じ GetCharacterPlacement で測る。
// dx があれば、先頭から i+1 文字目の右端までの幅を dx[i] に入れる。戻り値は全体の幅
static int CumWidths(HDC hdc, const wchar_t* s, int n, int* dx) {
    if (n <= 0) return 0;
    std::vector<int> adv(n);
    GCP_RESULTSW gr = { sizeof(gr) };
    gr.lpDx = adv.data();
    gr.nGlyphs = (UINT)n;
    if (GetCharacterPlacementW(hdc, s, n, 0, &gr, 0) && gr.nGlyphs == (UINT)n) {
        // 書体に無い文字（簡体字など）は、描くときに別の書体へ置き換えられて幅が変わる。
        // GetCharacterPlacement はその幅を返さないので、その文字だけ1文字ずつ測り直す
        // また書体によっては（VL Pゴシックの簡体字など）、書体にあると答える漢字でも幅 0 が返るので、
        // 幅 0 の CJK の文字も測り直す（é のアクセントのように組み合わせる記号があると、
        // 幅が文字とずれて返るので、記号と組み合わさらない CJK の文字だけにする）
        std::vector<WORD> gi(n, 0);
        if (GetGlyphIndicesW(hdc, s, n, gi.data(), GGI_MARK_NONEXISTING_GLYPHS) == GDI_ERROR)
            std::fill(gi.begin(), gi.end(), (WORD)0);
        // 組み合わせる記号（結合の濁点や異体字セレクタなど）が1つでもあれば、幅が文字とずれるので、
        // 幅 0 の文字の測り直しはしない
        std::vector<WORD> ct(n, 0);
        GetStringTypeW(CT_CTYPE3, s, n, ct.data());
        bool combining = false;
        for (int i = 0; i < n && !combining; ++i)
            combining = (ct[i] & C3_NONSPACING) || (s[i] >= 0xFE00 && s[i] <= 0xFE0F) ||
                        s[i] == 0x200C || s[i] == 0x200D;
        auto redo = [&](int k) {
            if (gi[k] == 0xFFFF) return true;
            return !combining && adv[k] == 0 && NeedsJaFont(s[k]);
        };
        // 連続する測り直す文字をひとまとまりで測る（タイ語の記号やアラビア語の字形は、
        // 前後の文字とつながると幅が変わるので、1文字ずつ測ると大きく出てしまう）
        for (int i = 0; i < n; ) {
            if (!redo(i)) { ++i; continue; }
            int j = i;
            while (j < n && redo(j)) ++j;
            std::vector<int> rdx(j - i);
            int fit = 0;
            SIZE rs{};
            if (GetTextExtentExPointW(hdc, s + i, j - i, INT_MAX, &fit, rdx.data(), &rs) && fit == j - i) {
                int prev = 0;
                for (int k = i; k < j; ++k) { adv[k] = rdx[k - i] - prev; prev = rdx[k - i]; }
            }
            i = j;
        }
        int sum = 0;
        for (int i = 0; i < n; ++i) {
            sum += adv[i];
            if (dx) dx[i] = sum;
        }
        return sum;
    }
    // 文字と字形が1対1にならない文字列（サロゲートペアなど）は従来の測り方
    std::vector<int> tmp;
    if (!dx) { tmp.resize(n); dx = tmp.data(); }
    int fit = 0;
    SIZE sz{};
    GetTextExtentExPointW(hdc, s, n, INT_MAX, &fit, dx, &sz);
    return sz.cx;
}

static int TextWidth(HDC hdc, const wchar_t* s, int n) { return CumWidths(hdc, s, n, nullptr); }

// 幅 maxW に収まる文字数
static int FitChars(HDC hdc, const wchar_t* s, int n, int maxW) {
    if (n <= 0) return 0;
    std::vector<int> dx(n);
    CumWidths(hdc, s, n, dx.data());
    int fit = 0;
    while (fit < n && dx[fit] <= maxW) ++fit;
    return fit;
}

void Fonts::Destroy() {
    HFONT* all[] = { &normal, &bold, &italic, &boldItalic, &code, &codeJa, &ui,
                     &heading[0], &heading[1], &heading[2], &heading[3], &heading[4], &heading[5] };
    for (HFONT* p : all) {
        if (*p) { DeleteObject(*p); *p = nullptr; }
    }
    for (auto& p : latin) DeleteObject(p.second);
    latin.clear();
}

HFONT Fonts::Latin(HFONT base) const {
    for (auto& p : latin) if (p.first == base) return p.second;
    LOGFONTW lf{};
    GetObjectW(base, sizeof(lf), &lf);
    wcscpy_s(lf.lfFaceName, L"Segoe UI");
    HFONT h = CreateFontIndirectW(&lf);
    latin.push_back({ base, h });
    return h;
}

void Fonts::Create(int newDpi, int newBasePx, const std::wstring& newFace,
                   const std::wstring& newCodeFace) {
    Destroy();
    dpi = newDpi;
    basePx = newBasePx;
    this->face = newFace;
    this->codeFace = newCodeFace;
    gen = ++g_fontGen;

    // 書体の指定が無ければ、Windows が UI に使っている書体（日本語環境なら Yu Gothic UI など）を本文にも使う
    NONCLIENTMETRICSW ncm = { sizeof(ncm) };
    SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0, dpi);
    const wchar_t* face = !newFace.empty() ? newFace.c_str()
                        : (ncm.lfMessageFont.lfFaceName[0] ? ncm.lfMessageFont.lfFaceName : L"Segoe UI");
    LOGFONTW uiLf = ncm.lfMessageFont;
    // 画面の文字（タブ列・検索欄など）は言語に合った書体で描く（中国語の簡体字を日本語の書体で描くと □ になる字があるため）
    if (const wchar_t* uiFace = UiFaceForLanguage())
        if (FontExists(uiFace)) wcsncpy_s(uiLf.lfFaceName, uiFace, _TRUNCATE);
    ui = CreateFontIndirectW(&uiLf);

    int px = S(basePx);
    normal     = MakeFont(px, FW_NORMAL, false, face);
    bold       = MakeFont(px, FW_BOLD, false, face);
    italic     = MakeFont(px, FW_NORMAL, true, face);
    boldItalic = MakeFont(px, FW_BOLD, true, face);
    // コードの英数字は設定の書体（無ければ Consolas）。日本語は、選んだ書体が日本語を持っていれば
    // それを、持っていなければ BIZ UDゴシック などを使う
    const wchar_t* cFace = (!newCodeFace.empty() && FontExists(newCodeFace.c_str()))
                           ? newCodeFace.c_str() : L"Consolas";
    const wchar_t* cJaFace = (!newCodeFace.empty() && FontHasCharset(cFace, SHIFTJIS_CHARSET))
                             ? cFace : CodeJaFace();
    code       = MakeFont(MulDiv(px, 90, 100), FW_NORMAL, false, cFace);
    codeJa     = MakeFont(MulDiv(px, 90, 100), FW_NORMAL, false, cJaFace);

    static const int scale[6] = { 200, 150, 125, 110, 100, 90 };
    for (int i = 0; i < 6; ++i)
        heading[i] = MakeFont(MulDiv(px, scale[i], 100), FW_BOLD, false, face);
}

// ----------------------------------------------------------------------
// 文書の読み込み
// ----------------------------------------------------------------------

static FILETIME GetMTime(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA fa{};
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fa)) return fa.ftLastWriteTime;
    return FILETIME{};
}

// 見出しの文字からページ内リンクの名前を作る（GitHub と同じ決まり）。
// 英字は小文字にし、文字・数字・_・- 以外の記号は除き、空白は - にする。日本語はそのまま残す
std::wstring MakeAnchorId(const std::wstring& text) {
    std::wstring low = text;
    if (!low.empty()) {
        LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, text.c_str(), (int)text.size(),
                      &low[0], (int)low.size(), nullptr, nullptr, 0);
    }
    std::wstring out;
    for (wchar_t c : low) {
        if (c == L' ') { out += L'-'; continue; }
        if (c == L'-' || c == L'_') { out += c; continue; }
        if (c >= 0xD800 && c <= 0xDFFF) { out += c; continue; }   // サロゲート（絵文字以外の拡張漢字など）は残す
        WORD t1 = 0, t3 = 0;
        GetStringTypeW(CT_CTYPE1, &c, 1, &t1);
        GetStringTypeW(CT_CTYPE3, &c, 1, &t3);
        if ((t1 & (C1_ALPHA | C1_DIGIT)) || (t3 & (C3_NONSPACING | C3_DIACRITIC | C3_VOWELMARK)))
            out += c;
    }
    return out;
}

static void MakeHeadingIds(const std::vector<Block>& blocks, std::vector<std::wstring>* ids) {
    ids->clear();
    std::vector<std::pair<std::wstring, int>> used;   // 名前 → 使った回数
    for (const Block& b : blocks) {
        if (b.type != BlockType::Heading) continue;
        std::wstring text;
        for (const InlineRun& r : b.runs) text += r.text;
        std::wstring id = MakeAnchorId(text);
        auto it = std::find_if(used.begin(), used.end(), [&](auto& u) { return u.first == id; });
        if (it == used.end()) {
            used.push_back({ id, 1 });
            ids->push_back(id);
        } else {
            // 同じ名前が続いたら -1、-2 … を付ける
            std::wstring alt;
            do {
                alt = id + L"-" + std::to_wstring(it->second++);
            } while (std::any_of(used.begin(), used.end(), [&](auto& u) { return u.first == alt; }));
            used.push_back({ alt, 1 });
            ids->push_back(alt);
        }
    }
}

int Document::AnchorY(const std::wstring& id) const {
    if (id.empty()) return 0;   // 「#」だけなら先頭へ
    // まず書かれたとおりに探し、無ければ同じ決まりで名前に直して探す（#はじめに や #Getting Started も通す）
    const std::wstring alt = MakeAnchorId(id);
    const std::wstring* keys[2] = { &id, &alt };
    for (const std::wstring* key : keys) {
        for (size_t i = 0; i < headingIds.size() && i < headingY.size(); ++i)
            if (headingIds[i] == *key) return headingY[i];
    }
    return -1;
}

std::wstring FullPath(const std::wstring& p) {
    wchar_t buf[4096];
    DWORD n = GetFullPathNameW(p.c_str(), ARRAYSIZE(buf), buf, nullptr);
    return (n > 0 && n < ARRAYSIZE(buf)) ? std::wstring(buf) : p;
}

// %E3%81%82 のような URL エンコードを戻す
std::wstring PercentDecode(const std::wstring& s) {
    if (s.find(L'%') == std::wstring::npos) return s;
    int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    std::string u(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), &u[0], n, nullptr, nullptr);
    std::string d;
    for (size_t i = 0; i < u.size(); ++i) {
        if (u[i] == '%' && i + 2 < u.size() && isxdigit((unsigned char)u[i + 1]) &&
            isxdigit((unsigned char)u[i + 2])) {
            d += (char)strtol(u.substr(i + 1, 2).c_str(), nullptr, 16);
            i += 2;
        } else {
            d += u[i];
        }
    }
    int wn = MultiByteToWideChar(CP_UTF8, 0, d.c_str(), (int)d.size(), nullptr, 0);
    std::wstring w(wn, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, d.c_str(), (int)d.size(), &w[0], wn);
    return w;
}

static bool IsWebUrl(const std::wstring& s) {
    return _wcsnicmp(s.c_str(), L"http://", 7) == 0 || _wcsnicmp(s.c_str(), L"https://", 8) == 0 ||
           _wcsnicmp(s.c_str(), L"//", 2) == 0;
}

// md に書かれた画像のパスを、md ファイルの場所から見た絶対パスにする
static std::wstring ResolveImagePath(const std::wstring& docPath, std::wstring src) {
    size_t cut = src.find_first_of(L"#?");
    if (cut != std::wstring::npos) src.erase(cut);
    if (_wcsnicmp(src.c_str(), L"file:///", 8) == 0) src = src.substr(8);
    src = PercentDecode(src);
    std::replace(src.begin(), src.end(), L'/', L'\\');
    if (src.empty()) return src;
    bool absolute = src.size() >= 2 && (src[1] == L':' || (src[0] == L'\\' && src[1] == L'\\'));
    if (absolute) return src;
    size_t slash = docPath.find_last_of(L"\\/");
    std::wstring dir = (slash == std::wstring::npos) ? L"." : docPath.substr(0, slash);
    return FullPath(dir + L"\\" + src);
}

// ネットワーク上のパス（\\サーバー\共有\…）なら、そのサーバー名（小文字）を返す。
// パソコン内のパス（C:\… や \\?\C:\…）なら空。\\.\ などの特殊なパスは "\\." を返す
static std::wstring NetworkServer(const std::wstring& p) {
    if (p.size() < 2 || p[0] != L'\\' || p[1] != L'\\') return L"";
    size_t start = 2;
    if (_wcsnicmp(p.c_str(), L"\\\\?\\UNC\\", 8) == 0) {
        start = 8;
    } else if (p.size() >= 4 && (p[2] == L'?' || p[2] == L'.') && p[3] == L'\\') {
        // \\?\C:\… はパソコン内のパス。それ以外（\\.\pipe など）は読まない
        if (p[2] == L'?' && p.size() >= 6 && iswalpha(p[4]) && p[5] == L':') return L"";
        return L"\\\\.";
    }
    size_t end = p.find(L'\\', start);
    std::wstring server = p.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start);
    for (wchar_t& c : server) c = (wchar_t)towlower(c);
    return server.empty() ? L"\\\\." : server;
}

int Document::ImageIndex(const std::wstring& src) const {
    for (size_t i = 0; i < images.size(); ++i) if (images[i].src == src) return (int)i;
    return -1;
}

void Document::LoadImages() {
    images.clear();
    for (const Block& b : blocks) {
        for (const InlineRun& r : b.runs) {
            if (!r.image || ImageIndex(r.src) >= 0) continue;
            DocImage im;
            im.src = r.src;
            if (!IsWebUrl(r.src) && !r.src.empty() && _wcsnicmp(r.src.c_str(), L"data:", 5) != 0) {
                im.file = ResolveImagePath(path, r.src);
                // ネットワーク上の画像は、開いただけでは読みに行かない（外部画像の枠で出し、クリックで開く）。
                // 読みに行くと、Windows がそのサーバーにログイン情報を送ってしまうことがあり、
                // つながらないサーバーだと画面が固まるため。md 自身と同じサーバーの画像だけは読む
                std::wstring server = NetworkServer(im.file);
                if (!server.empty() && (server == L"\\\\." || server != NetworkServer(path))) {
                    im.file.clear();
                    images.push_back(std::move(im));
                    continue;
                }
                im.mtime = GetMTime(im.file);
                DWORD attr = GetFileAttributesW(im.file.c_str());
                if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY))
                    im.state = DocImage::Missing;
                else if (LoadImagePixels(im.file, &im.w, &im.h, &im.px, g_col.bg))
                    im.state = DocImage::Shown;
                // 読めない形式（SVG など）は外部画像と同じ扱い（クリックでブラウザで開く）
            }
            images.push_back(std::move(im));
        }
    }
}

bool Document::Load(const std::wstring& p) {
    bool ok = false;
    std::wstring text = ReadTextFile(p, &ok);
    if (!ok) return false;
    path = p;
    size_t slash = p.find_last_of(L"\\/");
    title = (slash == std::wstring::npos) ? p : p.substr(slash + 1);
    blocks = ParseMarkdown(text, &details);
    MakeHeadingIds(blocks, &headingIds);
    headingY.clear();
    mtime = GetMTime(p);
    LoadImages();
    lines.clear();
    links.clear();
    codeBoxes.clear();
    hoverBox = copiedBox = -1;
    findMatches.clear();   // 検索語は残し、組み直したときに探し直す
    contentHeight = 0;
    scrollY = 0;
    layoutWidth_ = -1;
    return true;
}

bool Document::ChangedOnDisk() const {
    if (path.empty()) return false;
    FILETIME now = GetMTime(path);
    if (now.dwLowDateTime == 0 && now.dwHighDateTime == 0) return false;
    if (CompareFileTime(&now, &mtime) != 0) return true;
    // 画像を描き直した・置いた・消したときも読み直す
    for (const DocImage& im : images) {
        if (im.file.empty()) continue;
        FILETIME t = GetMTime(im.file);
        if (CompareFileTime(&t, &im.mtime) != 0) return true;
    }
    return false;
}

bool Document::Reload() {
    int keep = scrollY;
    std::vector<DetailsInfo> oldDetails = details;
    if (!Load(path)) return false;
    // 開いていた <details> は、数が変わっていなければ開いたままにする
    if (oldDetails.size() == details.size())
        for (size_t k = 0; k < details.size(); ++k) details[k].open = oldDetails[k].open;
    scrollY = keep;   // スクロール位置はそのまま（はみ出しは呼び出し側で補正）
    return true;
}

// ----------------------------------------------------------------------
// 折り返し用のトークン分割
// ----------------------------------------------------------------------

namespace {

struct Tok {
    std::wstring text;
    const InlineRun* run = nullptr;
    bool spaceBefore = false;
    // インラインコードを書体ごとに分けたとき、前後の余白を付ける端か
    bool codeHead = true, codeTail = true;
    bool brk = false;   // <br> の改行（text は空）
};

// 1文字ずつ折り返してよい文字（かな・漢字・全角記号など）
bool IsCJK(wchar_t c) {
    return (c >= 0x2E80 && c <= 0x9FFF) || (c >= 0xAC00 && c <= 0xD7AF) ||
           (c >= 0xF900 && c <= 0xFAFF) || (c >= 0xFE30 && c <= 0xFE4F) ||
           (c >= 0xFF00 && c <= 0xFFEF);
}

// 行頭に来てはいけない文字（禁則）
bool NoLineStart(wchar_t c) {
    return wcschr(L"、。，．,.)）]］}｝」』】〕〉》！？!?ー…‥・：；"
                  L"ぁぃぅぇぉっゃゅょゎァィゥェォッャュョヮヵヶ々ゝゞヽヾ", c) != nullptr;
}

std::vector<Tok> Tokenize(const std::vector<InlineRun>& runs) {
    std::vector<Tok> toks;
    bool pendingSpace = false;
    for (const InlineRun& r : runs) {
        if (r.brk) {
            Tok t{ L"", &r, false };
            t.brk = true;
            toks.push_back(std::move(t));
            pendingSpace = false;
            continue;
        }
        if (r.image) {   // 画像は1つの塊（本文では独立した行、表の中では "[画像: …]" の文字）
            toks.push_back({ r.text, &r, pendingSpace });
            pendingSpace = false;
            continue;
        }
        if (r.code) {
            // 日本語とそれ以外で塊を分ける（日本語用の書体だと \ が ¥ に見えるため、英数字は Consolas で描く）
            size_t pos = 0;
            const size_t first = toks.size();
            do {
                bool ja = pos < r.text.size() && NeedsJaFont(r.text[pos]);
                size_t end = pos;
                while (end < r.text.size() && NeedsJaFont(r.text[end]) == ja) end++;
                Tok t{ r.text.substr(pos, end - pos), &r, toks.size() == first && pendingSpace };
                t.codeHead = toks.size() == first;
                t.codeTail = false;
                toks.push_back(std::move(t));
                pos = end;
            } while (pos < r.text.size());
            toks.back().codeTail = true;
            pendingSpace = false;
            continue;
        }
        std::wstring cur;
        bool curSpace = false;
        auto pushCur = [&]() {
            if (!cur.empty()) { toks.push_back({ cur, &r, curSpace }); cur.clear(); }
        };
        for (wchar_t c : r.text) {
            if (c == L' ' || c == L'\t') {
                pushCur();
                pendingSpace = true;
                continue;
            }
            if (c == L'\\') {
                // \ は別の塊にする（日本語の書体だと ¥ に見えるので、英字の書体で描くため）
                pushCur();
                toks.push_back({ std::wstring(1, c), &r, pendingSpace });
                pendingSpace = false;
                continue;
            }
            if (IsCJK(c)) {
                pushCur();
                if (NoLineStart(c) && !pendingSpace && !toks.empty() && toks.back().run == &r) {
                    toks.back().text += c;   // 句読点などは前の文字にくっつける
                } else {
                    toks.push_back({ std::wstring(1, c), &r, pendingSpace });
                }
                pendingSpace = false;
                continue;
            }
            if (cur.empty()) {
                curSpace = pendingSpace;
                pendingSpace = false;
            }
            cur += c;
        }
        pushCur();
    }
    return toks;
}

std::wstring ExpandTabs(const std::wstring& s) {
    std::wstring out;
    int col = 0;
    for (wchar_t c : s) {
        if (c == L'\t') {
            int n = 4 - (col % 4);
            out.append(n, L' ');
            col += n;
        } else {
            out += c;
            col++;
        }
    }
    return out;
}

struct FM { int asc, desc, h; };

} // namespace

// ----------------------------------------------------------------------
// レイアウト
// ----------------------------------------------------------------------

bool Document::EnsureLayout(HDC hdc, const Fonts& f, int width) {
    if (width == layoutWidth_ && f.gen == layoutGen_) return false;
    int oldHeight = contentHeight;
    Build(hdc, f, width);
    // 幅や文字サイズが変わっても、だいたい同じ場所を表示し続ける
    if (oldHeight > 0 && contentHeight > 0 && !keepScroll_)
        scrollY = (int)((long long)scrollY * contentHeight / oldHeight);
    keepScroll_ = false;
    layoutWidth_ = width;
    layoutGen_ = f.gen;
    hasSel = false;   // 行の組み方が変わると選択位置がずれるため解除
    if (!findQuery.empty()) RunFind();   // 検索の一致位置も作り直す
    return true;
}

void Document::Build(HDC hdc, const Fonts& f, int width) {
    lines.clear();
    links.clear();
    headingY.clear();
    // 横スクロール位置は組み直しても引き継ぐ
    std::vector<int> oldScroll;
    for (const CodeBox& cb : codeBoxes) oldScroll.push_back(cb.scrollX);
    codeBoxes.clear();
    hoverBox = -1;

    HGDIOBJ oldFont = SelectObject(hdc, f.normal);
    HFONT selected = f.normal;
    auto select = [&](HFONT h) {
        if (h != selected) { SelectObject(hdc, h); selected = h; }
    };

    // コードの文字を日本語用フォントで描くか。日本語に加え、Consolas に無い記号
    // （数式の ∀ ∈ ⊂ など）も、記号の多い日本語用フォントにまわす
    std::vector<signed char> codeJaCache;
    auto codeJa = [&](wchar_t c) -> bool {
        if (NeedsJaFont(c)) return true;
        if (c < 0x80) return false;
        if (codeJaCache.empty()) codeJaCache.assign(0x2E80, -1);
        signed char& v = codeJaCache[c];
        if (v < 0) {
            HGDIOBJ prev = SelectObject(hdc, f.code);   // 選んでいたフォントは戻す
            WORD g = 0;
            v = (GetGlyphIndicesW(hdc, &c, 1, &g, GGI_MARK_NONEXISTING_GLYPHS) == 1 && g == 0xFFFF) ? 1 : 0;
            SelectObject(hdc, prev);
        }
        return v != 0;
    };

    std::vector<std::pair<HFONT, FM>> fmCache;
    auto fm = [&](HFONT h) -> FM {
        for (auto& p : fmCache) if (p.first == h) return p.second;
        select(h);
        TEXTMETRICW tm;
        GetTextMetricsW(hdc, &tm);
        FM m{ tm.tmAscent, tm.tmDescent, tm.tmHeight };
        fmCache.push_back({ h, m });
        return m;
    };
    // インラインコードの左右の余白（書体ごとに分けた塊は、両端だけに付ける）
    auto CodePad = [&](const Tok& t, bool head) { return (head ? t.codeHead : t.codeTail) ? f.S(4) : 0; };
    auto measure = [&](HFONT h, const std::wstring& s) -> int {
        select(h);
        return TextWidth(hdc, s.c_str(), (int)s.size());
    };
    auto linkIndex = [&](const std::wstring& url) -> int {
        for (size_t i = 0; i < links.size(); ++i) if (links[i] == url) return (int)i;
        links.push_back(url);
        return (int)links.size() - 1;
    };

    // 本文の幅は読みやすい長さで頭打ちにして中央に置く
    int margin = f.S(28);
    int avail = std::min(width - 2 * margin, f.S(920));
    if (avail < f.S(120)) avail = std::max(f.S(60), width - 2 * f.S(8));
    int left = std::max(f.S(8), (width - avail) / 2);
    int right = left + avail;
    int y = f.S(24);

    static const wchar_t* kBullets[3] = { L"•", L"◦", L"▪" };
    bool gap = false;   // コピー時に空行を入れるべき区切りがあったか

    // ---- 表：列幅をウィンドウ幅に収め、はみ出す文章はセルの中で折り返す ----
    auto LayoutTable = [&](const Block& b, bool gapBefore) {
        const int n = (int)b.aligns.size();
        if (n == 0 || b.rows.empty()) return;
        const int padX = f.S(10), padY = f.S(5);
        const int spaceW = measure(f.normal, L" ");

        // 1行の高さは、使うフォントの中でいちばん大きいものにそろえる
        int maxAsc = 0, maxDesc = 0;
        for (HFONT h : { f.normal, f.bold, f.italic, f.boldItalic, f.code, f.codeJa }) {
            FM m = fm(h);
            maxAsc = std::max(maxAsc, m.asc);
            maxDesc = std::max(maxDesc, m.desc);
        }
        const int lineGap = f.S(6);
        const int subH = maxAsc + maxDesc + lineGap;

        struct CellTok { std::wstring text; HFONT font; unsigned flags; int link; int extra; bool space; int padL; bool brk; };
        auto cellToks = [&](const std::vector<InlineRun>& runs, bool header) {
            std::vector<CellTok> out;
            for (const Tok& t : Tokenize(runs)) {
                const InlineRun& r = *t.run;
                if (t.brk) {
                    out.push_back({ L"", f.normal, 0, -1, 0, false, 0, true });
                    continue;
                }
                HFONT font = f.Get(header || r.bold, r.italic);
                if (r.code) {
                    bool ja = std::any_of(t.text.begin(), t.text.end(), codeJa);
                    font = ja ? f.codeJa : f.code;
                } else if (t.text[0] == 0x5C) {
                    font = f.Latin(font);
                }
                unsigned flags = (r.code ? IF_CODE : 0) | (r.link ? IF_LINK : 0) |
                                 (r.strike ? IF_STRIKE : 0);
                out.push_back({ t.text, font, flags, r.link ? linkIndex(r.url) : -1,
                                r.code ? CodePad(t, true) + CodePad(t, false) : 0, t.spaceBefore,
                                r.code ? CodePad(t, true) : 0, false });
            }
            return out;
        };

        // 各セルの語に分け、列ごとの「最小幅（いちばん長い語）」と「1行で書いた幅」を求める
        std::vector<std::vector<std::vector<CellTok>>> toks(b.rows.size());
        std::vector<int> colMin(n, f.S(8)), colMax(n, f.S(8));
        for (size_t r = 0; r < b.rows.size(); ++r) {
            for (int c = 0; c < n; ++c) {
                toks[r].push_back(cellToks(b.rows[r][c], r == 0));
                int total = 0;
                bool first = true;
                for (const CellTok& t : toks[r][c]) {
                    if (t.brk) {   // <br> のところで行を分けて「1行で書いた幅」を測る
                        colMax[c] = std::max(colMax[c], total);
                        total = 0;
                        first = true;
                        continue;
                    }
                    int w = measure(t.font, t.text) + t.extra;
                    colMin[c] = std::max(colMin[c], w);
                    total += w + ((t.space && !first) ? spaceW : 0);
                    first = false;
                }
                colMax[c] = std::max(colMax[c], total);
            }
        }

        // 列幅を決める。収まるなら1行の幅、収まらなければ最小幅に残りを配分する
        const int inner = std::max(n * f.S(16), (right - left) - n * 2 * padX);
        std::vector<int> colW(n);
        long long sumMin = 0, sumMax = 0;
        for (int c = 0; c < n; ++c) {
            colMin[c] = std::min(colMin[c], std::max(f.S(16), inner / n));  // 長すぎる語は文字単位で切る
            colMax[c] = std::max(colMax[c], colMin[c]);
            sumMin += colMin[c];
            sumMax += colMax[c];
        }
        if (sumMax <= inner || sumMin >= inner) {
            for (int c = 0; c < n; ++c) colW[c] = sumMax <= inner ? colMax[c] : colMin[c];
        } else {
            // 短い列（1行の幅が均等割り以下）は折り返さずに確保し、残りを長い列で分ける
            std::vector<bool> fixed(n, false);
            int remain = inner, left_n = n;
            for (bool changed = true; changed && left_n > 0;) {
                changed = false;
                for (int c = 0; c < n; ++c) {
                    if (fixed[c] || colMax[c] > remain / left_n) continue;
                    fixed[c] = true;
                    colW[c] = colMax[c];
                    remain -= colMax[c];
                    left_n--;
                    changed = true;
                }
            }
            // 残りの列：最小幅を確保し、余りを (1行の幅 − 最小幅) の比で配る
            long long rMin = 0, rMax = 0;
            for (int c = 0; c < n; ++c)
                if (!fixed[c]) { rMin += colMin[c]; rMax += colMax[c]; }
            for (int c = 0; c < n; ++c) {
                if (fixed[c]) continue;
                if (rMin >= remain || rMax == rMin) colW[c] = colMin[c];
                else colW[c] = colMin[c] + (int)((remain - rMin) * (colMax[c] - colMin[c]) / (rMax - rMin));
            }
        }
        std::vector<int> colX(n + 1);
        colX[0] = left;
        for (int c = 0; c < n; ++c) colX[c + 1] = colX[c] + colW[c] + 2 * padX;

        y += f.S(6);
        for (size_t r = 0; r < b.rows.size(); ++r) {
            LayoutLine ll;
            ll.kind = LineKind::TableRow;
            ll.y = y;
            ll.x0 = colX[0];
            ll.x1 = colX[n];
            ll.colX = colX;
            ll.header = (r == 0);
            ll.tableRow = (int)r;
            ll.subH = subH;
            ll.padY = padY;
            ll.gapBefore = (r == 0 && gapBefore);
            int rowLines = 1;
            std::vector<int> cellLines(n, 1);   // 各セルの行数（見出しの上下中央そろえに使う）

            for (int c = 0; c < n; ++c) {
                const int width = colW[c];
                const size_t firstItem = ll.items.size();
                std::vector<int> subOf;   // 各 item がセル内の何行目か
                int x = 0, sub = 0;
                bool lineHas = false;
                auto place = [&](const CellTok& t, const std::wstring& s, int w, int sp, bool space) {
                    LayoutItem it;
                    it.x = x + sp;
                    it.w = w;
                    it.pad = t.padL;
                    it.text = s;
                    it.font = t.font;
                    it.flags = t.flags;
                    it.link = t.link;
                    it.spaceBefore = space;
                    it.cell = c;
                    ll.items.push_back(std::move(it));
                    subOf.push_back(sub);
                    x += sp + w;
                    lineHas = true;
                };
                auto newLine = [&]() { sub++; x = 0; lineHas = false; };

                for (const CellTok& t : toks[r][c]) {
                    if (t.brk) { newLine(); continue; }
                    std::wstring text = t.text;
                    bool space = t.space;
                    while (!text.empty()) {
                        // 測るのはセルの1行に入りうる長さまで（本文と同じ。長い語で固まらないように）
                        const size_t limit = (size_t)std::max(1, width) + 1;
                        std::wstring piece = text.size() > limit ? text.substr(0, limit) : text;
                        int w = measure(t.font, piece) + t.extra;
                        int sp = (space && lineHas) ? spaceW : 0;
                        if (lineHas && x + sp + w > width) { newLine(); sp = 0; }
                        if (!lineHas && w > width && piece.size() > 1) {
                            select(t.font);
                            int fit = FitChars(hdc, piece.c_str(), (int)piece.size(),
                                               std::max(0, width - t.extra));
                            fit = std::min(std::max(fit, 1), (int)piece.size() - 1);
                            if (fit > 1 && IS_LOW_SURROGATE(piece[fit])) fit--;
                            std::wstring head = piece.substr(0, fit);
                            place(t, head, measure(t.font, head) + t.extra, 0, space);
                            newLine();
                            text.erase(0, fit);
                            space = false;
                            continue;
                        }
                        place(t, piece, w, sp, space);
                        text.erase(0, piece.size());
                        space = false;
                    }
                }
                rowLines = std::max(rowLines, sub + 1);
                cellLines[c] = sub + 1;

                // 寄せ（行ごとに右端をそろえる／中央に置く）と、セル内の位置の確定
                for (int s = 0; s <= sub; ++s) {
                    int ext = 0;
                    for (size_t k = firstItem; k < ll.items.size(); ++k)
                        if (subOf[k - firstItem] == s) ext = std::max(ext, ll.items[k].x + ll.items[k].w);
                    int shift = b.aligns[c] == 2 ? width - ext : (b.aligns[c] == 1 ? (width - ext) / 2 : 0);
                    for (size_t k = firstItem; k < ll.items.size(); ++k) {
                        if (subOf[k - firstItem] != s) continue;
                        LayoutItem& it = ll.items[k];
                        FM m = fm(it.font);
                        it.x += colX[c] + padX + std::max(0, shift);
                        it.asc = m.asc;
                        it.h = m.h;
                        it.dy = padY + s * subH + lineGap / 2 + maxAsc - m.asc;
                    }
                }
            }
            ll.h = 2 * padY + rowLines * subH;
            // 見出し行は、行数の少ないセルを上下の中央に下げる（本文の行は上詰めのまま）
            ll.cellDy.assign(n, 0);
            if (r == 0) {
                for (int c = 0; c < n; ++c) ll.cellDy[c] = (rowLines - cellLines[c]) * subH / 2;
                for (LayoutItem& it : ll.items)
                    if (it.cell >= 0 && it.cell < n) it.dy += ll.cellDy[it.cell];
            }
            y += ll.h;
            lines.push_back(std::move(ll));
        }
        y += f.S(12);
    };

    detLine.assign(details.size(), -1);
    detBoxes.clear();
    // <details> の枠：見出しの行から中身の終わりまでを囲み、中は左右を detInset ずつ狭める
    const int baseLeft = left, baseRight = right;
    const int detInset = f.S(18);
    std::vector<int> boxStack;   // 開いている枠（detBoxes の添字。外側から順）
    auto closeBox = [&]() {
        y += f.S(8);
        detBoxes[boxStack.back()].y1 = y;
        boxStack.pop_back();
        y += f.S(12);
        gap = true;
    };
    for (const Block& b : blocks) {
        // 閉じた <details> の中は組まない（見出しのページ内リンクは、閉じた所を指す）
        if (b.det >= 0 && !DetailsShown(b.det)) {
            if (b.type == BlockType::Heading) headingY.push_back(y);
            continue;
        }
        // このブロックが入る枠（外側から順）。見出しの行は自分の枠にも入る
        std::vector<int> chain;
        for (int k = b.summary >= 0 ? b.summary : b.det; k >= 0 && k < (int)details.size();
             k = details[k].parent)
            chain.insert(chain.begin(), k);
        // 抜けた枠を閉じる
        while (!boxStack.empty() &&
               std::find(chain.begin(), chain.end(), detBoxes[boxStack.back()].det) == chain.end())
            closeBox();
        if (b.summary >= 0 && b.summary < (int)detLine.size()) {
            const int depth = (int)chain.size() - 1;
            Document::DetBox db;
            db.det = b.summary;
            db.x0 = baseLeft + depth * detInset;
            db.x1 = baseRight - depth * detInset;
            if (!lines.empty()) y += f.S(4);
            db.y0 = y;
            db.open = details[b.summary].open;
            boxStack.push_back((int)detBoxes.size());
            detBoxes.push_back(db);
            y += f.S(6);
            detLine[b.summary] = (int)lines.size();
        }
        left = baseLeft + (int)chain.size() * detInset;
        right = std::max(left + f.S(40), baseRight - (int)chain.size() * detInset);
        switch (b.type) {
        case BlockType::Blank:
            y += f.S(10);
            gap = true;
            continue;

        case BlockType::HRule: {
            gap = true;
            LayoutLine ll;
            ll.kind = LineKind::HRule;
            ll.y = y;
            ll.h = f.S(26);
            ll.x0 = left;
            ll.x1 = right;
            lines.push_back(std::move(ll));
            y += f.S(26);
            continue;
        }

        case BlockType::CodeBlock: {
            FM cm = fm(f.code);
            FM jm = fm(f.codeJa);
            int cAsc = std::max(cm.asc, jm.asc);
            int cDesc = std::max(cm.desc, jm.desc);
            int lh = cAsc + cDesc + f.S(5);
            int pad = f.S(10);
            const int boxIndex = (int)codeBoxes.size();
            CodeBox box;
            box.x0 = left;
            box.x1 = right;
            for (size_t k = 0; k < b.codeLines.size(); ++k) {
                if (k) box.text += L"\r\n";
                box.text += b.codeLines[k];
            }
            if (!b.copyText.empty()) box.text = b.copyText;   // 数式は元の TeX を写す
            int maxRight = left;

            y += f.S(4);
            box.y0 = y;
            LayoutLine top;
            top.kind = LineKind::CodePad;
            top.y = y; top.h = pad; top.x0 = left; top.x1 = right;
            top.box = boxIndex;
            lines.push_back(top);
            y += pad;
            // 色分け（タブを空白に直してから。言語が分からなければ全部ふつうの色）
            std::vector<std::wstring> expanded;
            expanded.reserve(b.codeLines.size());
            for (const std::wstring& cl : b.codeLines) expanded.push_back(ExpandTabs(cl));
            std::vector<std::vector<unsigned char>> syn;
            Highlight(SyntaxLang(b.lang), expanded, syn);
            bool firstCode = true;
            for (size_t li = 0; li < expanded.size(); ++li) {
                LayoutLine ll;
                ll.kind = LineKind::Code;
                ll.y = y; ll.h = lh; ll.x0 = left; ll.x1 = right;
                ll.box = boxIndex;
                ll.gapBefore = firstCode;
                firstCode = false;
                // 英数字と日本語でフォントを分け、色の変わり目でも分けて並べる
                // （空行も1つの塊として残す）
                const std::wstring& text = expanded[li];
                const std::vector<unsigned char>& cls = syn[li];
                const int startX = left + f.S(14);
                const int limitX = right - f.S(14);   // 折り返すとき（印刷）の右端
                int cx = startX;
                size_t pos = 0;
                do {
                    bool ja = pos < text.size() && codeJa(text[pos]);
                    unsigned char sc = pos < cls.size() ? cls[pos] : 0;
                    size_t end = pos;
                    while (end < text.size() && codeJa(text[end]) == ja && cls[end] == sc) end++;
                    // 折り返すとき（印刷）は、1行に入りうる長さまでで区切って測る
                    // （1文字は 1px 以上あるので、残りの幅の px 数より多い文字は入らない。長い行で固まらないように）
                    if (wrapCode) end = std::min(end, pos + (size_t)std::max(1, limitX - cx) + 1);
                    LayoutItem it;
                    it.text = text.substr(pos, end - pos);
                    it.syn = sc;
                    it.font = ja ? f.codeJa : f.code;
                    FM m = ja ? jm : cm;
                    it.w = measure(it.font, it.text);
                    // 印刷では横にスクロールできないので、右端で折り返す
                    if (wrapCode && cx + it.w > limitX && !it.text.empty()) {
                        select(it.font);
                        int fit = FitChars(hdc, it.text.c_str(), (int)it.text.size(), limitX - cx);
                        if (fit > 0 && fit < (int)it.text.size() && IS_LOW_SURROGATE(it.text[fit])) fit--;
                        if (fit <= 0 && cx == startX) fit = 1;   // 1文字も入らない幅でも必ず進める
                        if (fit <= 0) {   // この行には入らない：次の行へ
                            maxRight = std::max(maxRight, cx);
                            lines.push_back(std::move(ll));
                            y += lh;
                            ll = LayoutLine();
                            ll.kind = LineKind::Code;
                            ll.y = y; ll.h = lh; ll.x0 = left; ll.x1 = right;
                            ll.box = boxIndex;
                            ll.softWrap = true;
                            cx = startX;
                            continue;
                        }
                        if (fit < (int)it.text.size()) {
                            end = pos + fit;
                            it.text.resize(fit);
                            it.w = measure(it.font, it.text);
                        }
                    }
                    it.x = cx;
                    it.asc = m.asc;
                    it.h = m.h;
                    it.dy = (lh - cAsc - cDesc) / 2 + cAsc - m.asc;
                    cx += it.w;
                    ll.items.push_back(std::move(it));
                    pos = end;
                } while (pos < text.size());
                maxRight = std::max(maxRight, cx);
                lines.push_back(std::move(ll));
                y += lh;
            }

            // 横にはみ出すなら、下の余白を広げてスクロールバーを置く
            box.contentW = maxRight - left + f.S(14);
            int barH = f.S(6);
            int bottomPad = box.Scrollable() ? pad + barH + f.S(4) : pad;
            LayoutLine bottom = top;
            bottom.y = y;
            bottom.h = bottomPad;
            lines.push_back(bottom);
            y += bottomPad;
            box.y1 = y;
            if (box.Scrollable())
                box.track = { left + f.S(6), y - barH - f.S(4), right - f.S(6), y - f.S(4) };

            int bs = f.S(28);
            box.copyBtn = { right - f.S(6) - bs, box.y0 + f.S(6), right - f.S(6), box.y0 + f.S(6) + bs };
            if (boxIndex < (int)oldScroll.size()) box.scrollX = oldScroll[boxIndex];
            box.scrollX = std::min(std::max(box.scrollX, 0), box.MaxScroll());
            codeBoxes.push_back(std::move(box));

            y += f.S(8);
            gap = true;
            continue;
        }

        case BlockType::Table: {
            LayoutTable(b, gap);
            gap = false;
            continue;
        }

        default:
            break;
        }

        // ---- 文字を含むブロック（見出し・段落・リスト・引用） ----
        const bool heading = b.type == BlockType::Heading;
        const int lvl = std::min(std::max(b.level, 1), 6);
        HFONT baseFont = heading ? f.heading[lvl - 1] : f.normal;
        int indent = left;
        int quoteX = -1;
        unsigned baseFlags = 0;
        int spacing = heading ? f.S(8) : f.S(10);

        if (heading && !lines.empty()) y += (lvl <= 2) ? f.S(18) : f.S(12);
        if (heading) headingY.push_back(y);   // ページ内リンクの飛び先

        LayoutLine cur;
        cur.kind = LineKind::Text;
        cur.gapBefore = gap;
        gap = false;

        if (b.type == BlockType::BulletItem || b.type == BlockType::OrderedItem) {
            indent = left + f.S(26) * (b.indentLevel + 1);
            std::wstring pf;
            if (b.type == BlockType::BulletItem)
                pf = b.marker.empty() ? kBullets[b.indentLevel % 3] : b.marker;
            else
                pf = b.marker;
            LayoutItem it;
            it.text = pf;
            it.font = f.normal;
            it.flags = IF_PREFIX;
            if (pf == L"☐" || pf == L"☑") {
                // チェックボックスは文字の高さに合わせた正方形を描く
                it.w = MulDiv(f.S(f.basePx), 7, 8);
                it.flags |= IF_TASK | (pf == L"☑" ? IF_CHECKED : 0);
            } else {
                it.w = measure(f.normal, pf);
            }
            it.x = indent - it.w - f.S(7);
            cur.items.push_back(std::move(it));
        } else if (b.type == BlockType::Quote) {
            indent = left + f.S(20);
            quoteX = left + f.S(2);
            baseFlags |= IF_MUTED;
        }
        // <details> の見出し：先頭に開閉のアイコン（details.svg）を置き、行全体を開閉のリンクにする
        int detLink = -1;
        if (b.summary >= 0 && b.summary < (int)details.size()) {
            detLink = linkIndex(L"\x01" L"details:" + std::to_wstring(b.summary));
            const int iconN = MulDiv(f.S(26), f.basePx, 16);
            indent = left + iconN + f.S(14);
            spacing = std::max(spacing, iconN - fm(f.normal).h + f.S(10));
            LayoutItem it;
            it.font = f.normal;
            it.flags = IF_PREFIX | IF_DETAILS | (details[b.summary].open ? IF_CHECKED : 0);
            it.w = iconN;
            it.x = left;
            it.link = detLink;
            cur.items.push_back(std::move(it));
        }
        cur.quoteX = quoteX;

        int x = indent;
        bool lineHas = false;
        const int spaceW = measure(f.normal, L" ");

        // <p align="center"> などの寄せ：組み終えた行を、空いている幅の半分（右寄せは全部）だけずらす
        auto alignLine = [&](LayoutLine& l) {
            if (b.align == 0) return;
            int r = indent;
            if (l.kind == LineKind::Image) r = l.x1;
            for (const LayoutItem& it : l.items)
                if (!(it.flags & IF_PREFIX)) r = std::max(r, it.x + it.w);
            const int room = right - r;
            if (room <= 0) return;
            const int dx = b.align == 1 ? room / 2 : room;
            for (LayoutItem& it : l.items) it.x += dx;
            if (l.kind == LineKind::Image) { l.x0 += dx; l.x1 += dx; }
        };

        // 行を確定する。wrapped は「次の行が折り返しの続きか」
        auto finish = [&](bool wrapped) {
            int asc = 0, desc = 0;
            if (cur.items.empty()) {
                FM m = fm(baseFont);
                asc = m.asc;
                desc = m.desc;
            }
            for (auto& it : cur.items) {
                FM m = fm(it.font);
                asc = std::max(asc, m.asc);
                desc = std::max(desc, m.desc);
            }
            cur.y = y;
            cur.h = asc + desc + spacing;
            for (auto& it : cur.items) {
                FM m = fm(it.font);
                it.asc = m.asc;
                it.h = m.h;
                it.dy = spacing / 2 + asc - m.asc;
            }
            y += cur.h;
            alignLine(cur);
            lines.push_back(std::move(cur));
            cur = LayoutLine();
            cur.kind = LineKind::Text;
            cur.quoteX = quoteX;
            cur.softWrap = wrapped;
            x = indent;
            lineHas = false;
        };

        // 画像は独立した行に置く。前に文字があればそこで改行する。
        // 表示できない画像（ネット・読めない形式・見つからない）は、アイコンと説明・URL の枠にする
        auto placeImage = [&](const InlineRun& r) {
            if (lineHas) finish(true);
            const int idx = ImageIndex(r.src);
            const DocImage* im = idx >= 0 ? &images[idx] : nullptr;
            const bool wrapped = r.url != r.src;   // [![説明](画像)](リンク先)
            const int vpad = f.S(4);
            LayoutLine ll;
            ll.kind = LineKind::Image;
            ll.y = y;
            ll.quoteX = quoteX;
            ll.gapBefore = cur.gapBefore;
            ll.items = std::move(cur.items);   // リストの行頭記号（・や 1.）だけが入っている
            ll.image = idx;
            ll.padY = vpad;
            ll.x0 = indent;

            if (im && im->state == DocImage::Shown) {
                // ブラウザと同じく、画面の拡大率と文字の拡大に合わせる。本文の幅より大きければ縮める
                int w = std::max(1, MulDiv(f.S(im->w), f.basePx, 16));
                int h = std::max(1, MulDiv(f.S(im->h), f.basePx, 16));
                const int maxW = std::max(1, right - indent);
                // <img width height> の指定。片方だけなら、もう片方は縦横の比を保つ
                if (r.imgW > 0 || r.imgH > 0) {
                    int sw = r.imgW > 0 ? (r.imgPct ? MulDiv(maxW, r.imgW, 100)
                                                    : MulDiv(f.S(r.imgW), f.basePx, 16)) : 0;
                    int sh = r.imgH > 0 ? MulDiv(f.S(r.imgH), f.basePx, 16) : 0;
                    if (sw > 0 && sh <= 0) sh = MulDiv(sw, im->h, std::max(1, im->w));
                    if (sh > 0 && sw <= 0) sw = MulDiv(sh, im->w, std::max(1, im->h));
                    w = std::max(1, sw);
                    h = std::max(1, sh);
                }
                if (w > maxW) { h = std::max(1, MulDiv(h, maxW, w)); w = maxW; }
                ll.x1 = indent + w;
                ll.h = h + 2 * vpad;
                ll.link = wrapped ? linkIndex(r.url) : -1;
            } else {
                const bool missing = im && im->state == DocImage::Missing;
                const int iconH = f.S(32);   // 32px 固定の正方形（SVG\image.svg の 32x32。文字の拡大には合わせない）
                const int iconW = iconH;
                const int bp = f.S(8);
                const int tx = indent + bp + iconW + f.S(10);
                // 説明と URL は、枠に収まらなければ文字単位で折り返して全部見せる
                // （「…」で切ると URL の後ろが隠れ、怪しい URL に気づけないため）。
                // 1段ごとに1つの塊にし、cell に段の番号を入れる（選択や検索の強調を段ごとに分けるため）
                const int maxW = std::max(f.S(40), right - bp - f.S(4) - tx);
                std::vector<LayoutItem> texts;
                auto addText = [&](std::wstring s, unsigned flags) {
                    bool first = true;
                    while (!s.empty()) {
                        // 測るのは1段に入りうる長さまで（本文と同じ。長い URL で固まらないように）
                        size_t take = std::min(s.size(), (size_t)maxW + 1);
                        if (measure(f.normal, s.substr(0, take)) > maxW && take > 1) {
                            select(f.normal);
                            int fit = FitChars(hdc, s.c_str(), (int)take, maxW);
                            fit = std::min(std::max(fit, 1), (int)take - 1);
                            if (fit > 1 && IS_LOW_SURROGATE(s[fit])) fit--;
                            take = (size_t)fit;
                        }
                        LayoutItem it;
                        it.text = s.substr(0, take);
                        it.font = f.normal;
                        it.flags = flags;
                        it.x = tx;
                        it.w = measure(f.normal, it.text);
                        it.spaceBefore = first && !texts.empty();   // 折り返しの続きは空白なしでつなぐ
                        it.cell = (int)texts.size();
                        texts.push_back(std::move(it));
                        s.erase(0, take);
                        first = false;
                    }
                };
                if (!r.alt.empty()) addText(r.alt, baseFlags);
                addText(missing ? T(S_IMAGE_MISSING) + r.src : r.src, IF_MUTED);
                FM m = fm(f.normal);
                const int rowH = m.h + f.S(2);
                const int textH = rowH * (int)texts.size();
                const int innerH = std::max(iconH, textH);
                ll.h = innerH + 2 * bp + 2 * vpad;
                // アイコンは、文字が2段までなら上下中央、それより多ければ枠の上側にそろえる
                ll.subH = vpad + bp + (textH > iconH ? 0 : (innerH - iconH) / 2);
                int textR = tx;
                for (size_t k = 0; k < texts.size(); ++k) {
                    LayoutItem& it = texts[k];
                    it.asc = m.asc;
                    it.h = m.h;
                    it.dy = vpad + bp + (innerH - textH) / 2 + (int)k * rowH + f.S(1);
                    textR = std::max(textR, it.x + it.w);
                    ll.items.push_back(std::move(it));
                }
                ll.x1 = std::min(right, textR + bp + f.S(4));
                ll.x1 = std::max(ll.x1, std::min(right, tx + bp));
                ll.link = (wrapped || !missing) ? linkIndex(r.url) : -1;
            }
            // 行頭記号は画像の上端の文字の高さにそろえる
            for (LayoutItem& it : ll.items) {
                if (!(it.flags & IF_PREFIX)) continue;
                FM m = fm(it.font);
                it.asc = m.asc;
                it.h = m.h;
                it.dy = vpad;
            }
            y += ll.h;
            alignLine(ll);
            lines.push_back(std::move(ll));
            cur = LayoutLine();
            cur.kind = LineKind::Text;
            cur.quoteX = quoteX;
            x = indent;
            lineHas = false;
        };

        std::vector<Tok> toks = Tokenize(b.runs);
        for (const Tok& t : toks) {
            const InlineRun& r = *t.run;
            if (r.image) { placeImage(r); continue; }
            if (t.brk) { finish(false); continue; }
            HFONT font = heading ? baseFont : f.Get(r.bold, r.italic);
            if (r.code) {
                bool ja = std::any_of(t.text.begin(), t.text.end(), codeJa);
                font = ja ? f.codeJa : f.code;
            } else if (t.text[0] == 0x5C) {
                font = f.Latin(font);   // 本文の \ は英字の書体で描く（¥ に見えないように）
            }
            unsigned flags = baseFlags | (r.code ? IF_CODE : 0) |
                             (r.link ? IF_LINK : 0) | (r.strike ? IF_STRIKE : 0);
            int link = r.link ? linkIndex(r.url) : detLink;
            int extra = r.code ? CodePad(t, true) + CodePad(t, false) : 0;
            const int padL = r.code ? CodePad(t, true) : 0;
            std::wstring text = t.text;
            bool space = t.spaceBefore;

            auto place = [&](const std::wstring& s, int w, int sp) {
                LayoutItem it;
                it.x = x + sp;
                it.w = w;
                it.pad = padL;
                it.text = s;
                it.font = font;
                it.flags = flags;
                it.link = link;
                // 行頭記号（・や 1.）の直後は空白ありとしてコピーする
                it.spaceBefore = space ||
                    (!cur.items.empty() && (cur.items.back().flags & IF_PREFIX));
                cur.items.push_back(std::move(it));
                x += sp + w;
                lineHas = true;
            };

            while (!text.empty()) {
                // 測るのは「1行に入りうる長さ」まで。1文字は 1px 以上あるので、行の幅の px 数より
                // 多い文字は1行に入らない（長い語の残り全部を毎回測ると、何万文字もある語で固まるため）
                const size_t limit = (size_t)std::max(1, right - indent) + 1;
                std::wstring piece = text.size() > limit ? text.substr(0, limit) : text;
                int w = measure(font, piece) + extra;
                int sp = (space && lineHas) ? spaceW : 0;
                if (lineHas && x + sp + w > right) {
                    finish(true);
                    sp = 0;
                }
                // 1語が1行に収まらない（長い URL など）ときは文字単位で切る
                if (!lineHas && x + w > right && piece.size() > 1) {
                    select(font);
                    int fit = FitChars(hdc, piece.c_str(), (int)piece.size(),
                                       std::max(0, right - x - extra));
                    fit = std::min(std::max(fit, 1), (int)piece.size() - 1);
                    if (fit > 1 && IS_LOW_SURROGATE(piece[fit])) fit--;
                    std::wstring head = piece.substr(0, fit);
                    place(head, measure(font, head) + extra, 0);
                    finish(true);
                    text.erase(0, fit);
                    space = false;
                    continue;
                }
                place(piece, w, sp);
                text.erase(0, piece.size());
                space = false;
            }
        }
        if (lineHas || !cur.items.empty() || toks.empty()) finish(false);

        if (heading) {
            if (lvl <= 2) {
                LayoutLine rl;
                rl.kind = LineKind::ThinRule;
                rl.y = y; rl.h = f.S(10); rl.x0 = left; rl.x1 = right;
                lines.push_back(rl);
                y += rl.h;
            }
            y += f.S(4);
        }
    }

    while (!boxStack.empty()) closeBox();
    left = baseLeft;
    right = baseRight;

    contentHeight = y + f.S(48);
    SelectObject(hdc, oldFont);
}

// ----------------------------------------------------------------------
// 描画
// ----------------------------------------------------------------------

// 表のセル内で何行目か（表以外は 0）
static int SubLine(const LayoutLine& ll, const LayoutItem& it) {
    return (ll.kind == LineKind::TableRow && ll.subH > 0)
        ? (it.dy - ll.padY - ll.CellDy(it.cell)) / ll.subH : 0;
}
// 同じセルの同じ行に並んでいるか
static bool SameRow(const LayoutLine& ll, const LayoutItem& a, const LayoutItem& b) {
    return a.cell == b.cell && SubLine(ll, a) == SubLine(ll, b);
}

static void FillColor(HDC hdc, int l, int t, int r, int b, COLORREF c) {
    RECT rc = { l, t, r, b };
    SetDCBrushColor(hdc, c);
    FillRect(hdc, &rc, (HBRUSH)GetStockObject(DC_BRUSH));
}

// コピーアイコン（アイコン SVG の copy.svg。viewBox 32x32 の座標をそのまま使う）
// 長方形だけでできているので、画像にせず、ピクセル境界にそろえて描く（どの拡大率でもぼやけない）
static void DrawCopyIcon(HDC hdc, int x0, int y0, int n, COLORREF c) {
    auto P = [n](double v) { return (int)std::lround(v * n / 32.0); };
    const int t = std::max(1, P(2.37756));   // 線の太さ
    // 手前の四角（枠）：7.22444〜31
    int l = x0 + P(7.22444), tp = y0 + P(7.22444), r = x0 + P(31), b = y0 + P(31);
    FillColor(hdc, l, tp, r, tp + t, c);
    FillColor(hdc, l, b - t, r, b, c);
    FillColor(hdc, l, tp, l + t, b, c);
    FillColor(hdc, r - t, tp, r, b, c);
    // 後ろの L 字：1〜24.77556
    int a = x0 + P(1), e = x0 + P(24.77556), ay = y0 + P(1), ey = y0 + P(24.77556);
    FillColor(hdc, a, ay, e, ay + t, c);
    FillColor(hdc, a, ay, a + t, ey, c);
}

// 「コピーしました」のチェックマーク。コピーアイコンと同じ 32x32 の枠・色で描く
// 線は 45 度ずつ：(3,17) → (12,26) → (29,9)
// 斜めの線は同じ px 数でも縦横の線より細く見える（約 1/√2）ので、太さを √2 倍にしてから丸める
static void DrawCheckIcon(HDC hdc, int x0, int y0, int n, COLORREF c) {
    auto P = [n](double v) { return (int)std::lround(v * n / 32.0); };
    const int t = std::max(1, (int)std::lround(2.37756 * 1.41421356 * n / 32.0));
    POINT pts[3] = { { x0 + P(3), y0 + P(17) }, { x0 + P(12), y0 + P(26) }, { x0 + P(29), y0 + P(9) } };
    LOGBRUSH lb = { BS_SOLID, c, 0 };
    HPEN pen = ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_FLAT | PS_JOIN_MITER, t, &lb, 0, nullptr);
    HGDIOBJ old = SelectObject(hdc, pen);
    Polyline(hdc, pts, 3);
    SelectObject(hdc, old);
    DeleteObject(pen);
}

// 外部画像のアイコン（アイコン SVG の image.svg。viewBox 32x32 の座標をそのまま使う）
// n は一辺（コピーアイコンと同じ正方形の枠）。中の絵は 30x20 の 3:2。
// 山の斜めの線は、登り同士・下り同士が平行になっている
static void DrawImageIcon(HDC hdc, int x0, int y0, int n, COLORREF c) {
    auto P = [n](double v) { return (int)std::lround(v * n / 32.0); };
    // 枠：外 1〜31 × 6〜26、内 3〜29 × 8〜24
    int l = x0 + P(1), t = y0 + P(6), r = x0 + P(31), b = y0 + P(26);
    int il = x0 + P(3), it = y0 + P(8), ir = x0 + P(29), ib = y0 + P(24);
    FillColor(hdc, l, t, r, it, c);
    FillColor(hdc, l, ib, r, b, c);
    FillColor(hdc, l, it, il, ib, c);
    FillColor(hdc, ir, it, r, ib, c);

    HGDIOBJ oldPen = SelectObject(hdc, GetStockObject(NULL_PEN));
    HGDIOBJ oldBrush = SelectObject(hdc, GetStockObject(DC_BRUSH));
    SetDCBrushColor(hdc, c);
    // 太陽：中心 (10.74, 13.51)、半径 3.2（NULL_PEN の図形は右下が 1px 小さくなるので +1）
    Ellipse(hdc, x0 + P(10.74 - 3.2), y0 + P(13.51 - 3.2), x0 + P(10.74 + 3.2) + 1, y0 + P(13.51 + 3.2) + 1);
    // 山
    static const double kMountain[][2] = {
        { 17.45, 24.46 }, { 29.81, 24.46 }, { 29.81, 20.49 }, { 22.09, 15.41 }, { 12.89, 21.46 },
        { 8.79, 18.76 }, { 1.86, 23.33 }, { 1.86, 24.46 }, { 8.33, 24.46 } };
    POINT pts[ARRAYSIZE(kMountain)];
    for (size_t i = 0; i < ARRAYSIZE(kMountain); ++i)
        pts[i] = { x0 + P(kMountain[i][0]), y0 + P(kMountain[i][1]) };
    Polygon(hdc, pts, (int)ARRAYSIZE(pts));
    SelectObject(hdc, oldPen);
    SelectObject(hdc, oldBrush);
}

// タスクリストのチェックボックス（枠 #ccc・中 #fff・チェック #e50b60）
// 角丸の枠は、枠色の角丸を塗ってから内側を白で塗って作る（枠の太さが均一になる）
static void DrawTaskBox(HDC hdc, int x, int y, int side, bool checked) {
    // アイコン SVG（check.svg / checked.svg）。枠の #ccc はテーマの灰色、チェックは基準の色
    if (DrawSvgIcon(hdc, checked ? kIconChecked : kIconCheck, x, y, side, g_col.link, g_col.taskBorder))
        return;
    const int bw = std::max(1, (int)std::lround(side / 8.0));   // 枠の太さ
    const int rad = std::max(2, (int)std::lround(side * 0.45));  // 角丸の直径
    HGDIOBJ oldPen = SelectObject(hdc, GetStockObject(NULL_PEN));
    HGDIOBJ oldBrush = SelectObject(hdc, GetStockObject(DC_BRUSH));
    // NULL_PEN の RoundRect は右下が 1px 小さくなるので +1 する
    SetDCBrushColor(hdc, g_col.taskBorder);
    RoundRect(hdc, x, y, x + side + 1, y + side + 1, rad, rad);
    SetDCBrushColor(hdc, g_col.taskFill);
    int irad = std::max(2, rad - 2 * bw);
    RoundRect(hdc, x + bw, y + bw, x + side - bw + 1, y + side - bw + 1, irad, irad);
    SelectObject(hdc, oldPen);
    SelectObject(hdc, oldBrush);
    if (!checked) return;

    // チェック：(0.20,0.52) → (0.42,0.72) → (0.84,0.30)。斜め線なので太めにとる
    auto P = [side](double v) { return (int)std::lround(v * side); };
    const int t = std::max(2, (int)std::lround(side * 0.17));
    POINT pts[3] = { { x + P(0.20), y + P(0.50) }, { x + P(0.42), y + P(0.72) },
                     { x + P(0.84), y + P(0.30) } };
    LOGBRUSH lb = { BS_SOLID, g_col.link, 0 };
    HPEN pen = ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_FLAT | PS_JOIN_MITER, t, &lb, 0, nullptr);
    HGDIOBJ old = SelectObject(hdc, pen);
    Polyline(hdc, pts, 3);
    SelectObject(hdc, old);
    DeleteObject(pen);
}

// コピーボタン（押す前はコピーアイコン、押したあと 1.5 秒はチェックマーク）
static void DrawCopyButton(HDC hdc, const Fonts& f, RECT r, bool done) {
    HPEN border = CreatePen(PS_SOLID, 1, g_col.btnBorder);
    HGDIOBJ oldPen = SelectObject(hdc, border);
    HGDIOBJ oldBrush = SelectObject(hdc, GetStockObject(DC_BRUSH));
    SetDCBrushColor(hdc, g_col.btnBg);
    RoundRect(hdc, r.left, r.top, r.right, r.bottom, f.S(6), f.S(6));

    int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
    int n = f.S(16);
    // アイコン SVG（読めないときはコードで描く）
    if (!DrawSvgIcon(hdc, done ? kIconCopied : kIconCopy, cx - n / 2, cy - n / 2, n, g_col.link, g_col.link)) {
        if (done) DrawCheckIcon(hdc, cx - n / 2, cy - n / 2, n, g_col.link);
        else DrawCopyIcon(hdc, cx - n / 2, cy - n / 2, n, g_col.link);
    }
    SelectObject(hdc, oldPen);
    SelectObject(hdc, oldBrush);
    DeleteObject(border);
}

void Document::Paint(HDC hdc, const Fonts& f, int width, int height) const {
    FillColor(hdc, 0, 0, width, height, g_col.bg);
    SetBkMode(hdc, TRANSPARENT);
    HGDIOBJ oldFont = SelectObject(hdc, f.normal);

    // 表示範囲の最初の行を二分探索で探す
    auto it = std::lower_bound(lines.begin(), lines.end(), scrollY,
        [](const LayoutLine& l, int sy) { return l.y + l.h < sy; });

    const int thin = std::max(1, f.S(1));

    // <details> の枠（外側から順に描く。中は背景の色で抜く）
    const int detBw = std::max(1, (int)std::lround(f.dpi * 1.5 / 96));
    for (const DetBox& db : detBoxes) {
        int t = db.y0 - scrollY, bt = db.y1 - scrollY;
        if (bt < 0 || t > height) continue;
        RECT o = { db.x0, t, db.x1, bt };
        AaRoundRect(hdc, o, (float)f.S(6), db.open ? g_col.detOpenBorder : g_col.detBorder);
        RECT in = { o.left + detBw, o.top + detBw, o.right - detBw, o.bottom - detBw };
        AaRoundRect(hdc, in, (float)std::max(1, f.S(6) - detBw), g_col.bg);
    }

    const bool sel = HasSelection();
    TextPos selS = std::min(selAnchor, selCaret);
    TextPos selE = std::max(selAnchor, selCaret);
    for (; it != lines.end(); ++it) {
        const LayoutLine& ll = *it;
        int top = ll.y - scrollY;
        if (top > height) break;

        switch (ll.kind) {
        case LineKind::Code:
        case LineKind::CodePad:
            FillColor(hdc, ll.x0, top, ll.x1, top + ll.h, g_col.codeBg);
            break;
        case LineKind::HRule:
            FillColor(hdc, ll.x0, top + ll.h / 2 - thin, ll.x1, top + ll.h / 2 + thin, g_col.rule);
            break;
        case LineKind::ThinRule:
            FillColor(hdc, ll.x0, top + f.S(4), ll.x1, top + f.S(4) + thin, g_col.rule);
            break;
        case LineKind::TableRow: {
            // 見出し行と偶数行（2, 4, … 行目）は背景を塗る。見出しは上の罫線も引く。
            // 各行は下と縦の罫線を引く
            if (ll.header) {
                FillColor(hdc, ll.x0, top, ll.x1, top + ll.h, g_col.tableHead);
                FillColor(hdc, ll.x0, top, ll.x1, top + thin, g_col.rule);
            } else if (ll.tableRow % 2 == 0) {
                FillColor(hdc, ll.x0, top, ll.x1, top + ll.h, g_col.tableEven);
            }
            FillColor(hdc, ll.x0, top + ll.h - thin, ll.x1, top + ll.h, g_col.rule);
            for (size_t k = 0; k < ll.colX.size(); ++k) {
                int vx = (k + 1 == ll.colX.size()) ? ll.colX[k] - thin : ll.colX[k];
                FillColor(hdc, vx, top, vx + thin, top + ll.h, g_col.rule);
            }
            break;
        }
        case LineKind::Image: {
            const DocImage* im = ll.image >= 0 ? &images[ll.image] : nullptr;
            const int t = top + ll.padY, b = top + ll.h - ll.padY;
            if (im && im->state == DocImage::Shown) {
                BITMAPINFO bi{};
                bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
                bi.bmiHeader.biWidth = im->w;
                bi.bmiHeader.biHeight = -im->h;   // 上から下の順
                bi.bmiHeader.biPlanes = 1;
                bi.bmiHeader.biBitCount = 32;
                bi.bmiHeader.biCompression = BI_RGB;
                int oldMode = SetStretchBltMode(hdc, HALFTONE);
                SetBrushOrgEx(hdc, 0, 0, nullptr);
                StretchDIBits(hdc, ll.x0, t, ll.x1 - ll.x0, b - t, 0, 0, im->w, im->h,
                              im->px.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
                SetStretchBltMode(hdc, oldMode);
            } else {
                // 外部画像の枠（見つからない画像はアイコンを薄く）
                FillColor(hdc, ll.x0, t, ll.x1, t + thin, g_col.rule);
                FillColor(hdc, ll.x0, b - thin, ll.x1, b, g_col.rule);
                FillColor(hdc, ll.x0, t, ll.x0 + thin, b, g_col.rule);
                FillColor(hdc, ll.x1 - thin, t, ll.x1, b, g_col.rule);
                const int iconH = f.S(32);
                const bool missing = im && im->state == DocImage::Missing;
                const COLORREF ic = missing ? g_col.scrollThumb : g_col.link;
                if (!DrawSvgIcon(hdc, kIconImage, ll.x0 + f.S(8), top + ll.subH, iconH, ic, ic))
                    DrawImageIcon(hdc, ll.x0 + f.S(8), top + ll.subH, iconH, ic);
            }
            break;
        }
        default:
            break;
        }

        if (ll.quoteX >= 0)
            FillColor(hdc, ll.quoteX, top, ll.quoteX + f.S(4), top + ll.h, g_col.quoteBar);

        // インラインコードの背景（選択の反転より先に塗る）
        // 表の見出しは白抜きなので、コードも灰色の地を付けず白い文字にする（選択したときも読めるように）
        const bool headRow = ll.kind == LineKind::TableRow && ll.header;
        for (const LayoutItem& item : ll.items) {
            if ((item.flags & IF_CODE) && !headRow) {
                int ty = top + item.dy;
                FillColor(hdc, item.x, ty - f.S(1), item.x + item.w, ty + item.h + f.S(1), g_col.codeSpan);
            }
        }

        int li = (int)(it - lines.begin());

        // 検索で見つかった所（今の一致は濃く）
        if (!findMatches.empty() && !ll.items.empty()) {
            auto mi = std::lower_bound(findMatches.begin(), findMatches.end(), li,
                [](const FindMatch& m, int line) { return m.e.line < line; });
            for (; mi != findMatches.end() && mi->s.line <= li; ++mi) {
                bool cur = (int)(mi - findMatches.begin()) == findCur;
                PaintRange(hdc, f, li, top, mi->s, mi->e, cur);
            }
        }

        // 選択範囲の背景
        if (sel && ll.kind == LineKind::TableRow && li >= selS.line && li <= selE.line) {
            // 表はセル内で折り返すので、塊ごとに選ばれた部分だけを塗る
            for (int ii = 0; ii < (int)ll.items.size(); ++ii) {
                const LayoutItem& item = ll.items[ii];
                TextPos from = std::max(TextPos{ li, ii, 0 }, selS);
                TextPos to = std::min(TextPos{ li, ii, (int)item.text.size() }, selE);
                if (!(from < to)) continue;
                int sx = XOf(hdc, from), ex = XOf(hdc, to);
                // 次の塊が同じ行の続きなら、間の空白も塗る
                if (to.ch == (int)item.text.size() && ii + 1 < (int)ll.items.size() &&
                    SameRow(ll, ll.items[ii + 1], item) &&
                    TextPos{ li, ii + 1, 0 } < selE)
                    ex = ll.items[ii + 1].x;
                int by = top + ll.padY + ll.CellDy(item.cell) + SubLine(ll, item) * ll.subH;
                FillColor(hdc, sx, by, ex, by + ll.subH, ll.header ? g_col.tableHeadSel : g_col.selBg);
            }
        } else if (sel && ll.kind == LineKind::Image && li >= selS.line && li <= selE.line) {
            // 外部画像の枠は文字が段に分かれるので、段ごとに選ばれた部分だけを塗る
            for (int ii = 0; ii < (int)ll.items.size(); ++ii) {
                const LayoutItem& item = ll.items[ii];
                TextPos from = std::max(TextPos{ li, ii, 0 }, selS);
                TextPos to = std::min(TextPos{ li, ii, (int)item.text.size() }, selE);
                if (!(from < to)) continue;
                int sx = XOf(hdc, from), ex = XOf(hdc, to);
                FillColor(hdc, sx, top + item.dy - f.S(1), ex, top + item.dy + item.h + f.S(1), g_col.selBg);
            }
        } else if (sel && !ll.items.empty() && li >= selS.line && li <= selE.line) {
            int sx = (li == selS.line) ? XOf(hdc, selS) : ll.items.front().x;
            int ex = (li == selE.line) ? XOf(hdc, selE)
                                       : XOf(hdc, { li, (int)ll.items.size() - 1,
                                                    (int)ll.items.back().text.size() }) + f.S(6);
            if (ll.kind == LineKind::Code) {   // 横スクロールしたブロックの外にはみ出さない
                sx = std::max(sx, ll.x0);
                ex = std::min(ex, ll.x1);
            }
            if (ex > sx) FillColor(hdc, sx, top, ex, top + ll.h, g_col.selBg);
        }

        for (size_t ii = 0; ii < ll.items.size(); ++ii) {
            const LayoutItem& item = ll.items[ii];
            SelectObject(hdc, item.font);
            int ty = top + item.dy;

            if (ll.kind == LineKind::Code) {
                SetTextColor(hdc, item.syn ? g_col.syn[item.syn] : g_col.text);
                RECT clip = { ll.x0, top, ll.x1, top + ll.h };
                int sx = codeBoxes[ll.box].scrollX;
                ExtTextOutW(hdc, item.x - sx, ty, ETO_CLIPPED, &clip,
                            item.text.c_str(), (UINT)item.text.size(), nullptr);
                continue;
            }

            if (item.flags & IF_DETAILS) {
                // 開閉のアイコン。文字の高さの中央にそろえる。開いているときは上下逆さ
                const bool open = (item.flags & IF_CHECKED) != 0;
                const int iy = ty + (item.h - item.w) / 2;
                if (!DrawSvgIcon(hdc, kIconDetails, item.x, iy, item.w, g_col.link, g_col.taskBorder, open)) {
                    // 描けないときは三角（閉じていれば下向き、開いていれば上向き）
                    const int n = item.w, cx = item.x + n / 2, cy = iy + n / 2, a = n / 4;
                    const int d = open ? -1 : 1;
                    POINT tri[3] = { { cx - a, cy - d * a / 2 }, { cx + a, cy - d * a / 2 }, { cx, cy + d * a / 2 } };
                    AaPolygon(hdc, tri, 3, g_col.link);
                }
                continue;
            }
            if (item.flags & IF_TASK) {
                // 文字の高さの中央にそろえる
                DrawTaskBox(hdc, item.x, ty + (item.h - item.w) / 2, item.w,
                            (item.flags & IF_CHECKED) != 0);
                continue;
            }

            int tx = item.x + item.pad;

            COLORREF col = g_col.text;
            if (item.flags & IF_LINK) col = g_col.link;
            else if (item.flags & (IF_MUTED | IF_PREFIX)) col = g_col.muted;
            // 表の見出しは白抜き（インラインコードも含む）
            const bool headWhite = ll.kind == LineKind::TableRow && ll.header;
            if (headWhite) col = g_col.tableHeadText;
            SetTextColor(hdc, col);
            if (ll.kind == LineKind::Image && !(item.flags & IF_PREFIX)) {
                // 外部画像の枠の文字は、枠からはみ出さない（長い URL など）
                RECT clip = { ll.x0, top, ll.x1 - f.S(8), top + ll.h };
                ExtTextOutW(hdc, tx, ty, ETO_CLIPPED, &clip, item.text.c_str(), (UINT)item.text.size(), nullptr);
            } else {
                TextOutW(hdc, tx, ty, item.text.c_str(), (int)item.text.size());
            }

            if (item.flags & IF_LINK) {
                // 同じリンクの次の語まで下線をつなげる
                int ux = item.x + item.w;
                if (ii + 1 < ll.items.size() && ll.items[ii + 1].link == item.link &&
                    SameRow(ll, ll.items[ii + 1], item))
                    ux = ll.items[ii + 1].x;
                FillColor(hdc, item.x, ty + item.asc + thin, ux, ty + item.asc + 2 * thin,
                          headWhite ? g_col.tableHeadText : g_col.link);
            }
            if (item.flags & IF_STRIKE) {
                int sy = ty + item.asc * 6 / 10;
                FillColor(hdc, item.x, sy, item.x + item.w, sy + thin, col);
            }
        }
    }

    // コードブロックの横スクロールバーとコピーボタン
    for (int bi = 0; bi < (int)codeBoxes.size(); ++bi) {
        const CodeBox& cb = codeBoxes[bi];
        if (cb.y1 < scrollY || cb.y0 > scrollY + height) continue;
        if (cb.Scrollable()) {
            RECT t = cb.track;
            OffsetRect(&t, 0, -scrollY);
            FillColor(hdc, t.left, t.top, t.right, t.bottom, g_col.scrollTrack);
            RECT th = ThumbRect(bi);
            OffsetRect(&th, 0, -scrollY);
            FillColor(hdc, th.left, th.top, th.right, th.bottom,
                      bi == hoverBox ? g_col.scrollThumbHot : g_col.scrollThumb);
        }
        if (bi == hoverBox || bi == copiedBox) {
            RECT r = cb.copyBtn;
            OffsetRect(&r, 0, -scrollY);
            DrawCopyButton(hdc, f, r, bi == copiedBox);
        }
    }
    SelectObject(hdc, oldFont);
}

// ----------------------------------------------------------------------
// 選択とコピー
// ----------------------------------------------------------------------

// docY を含む行（無ければその下の最初の行）の番号
int Document::LineAtY(int docY) const {
    auto it = std::lower_bound(lines.begin(), lines.end(), docY,
        [](const LayoutLine& l, int yy) { return l.y + l.h <= yy; });
    return (int)(it - lines.begin());
}

int Document::XOf(HDC hdc, const TextPos& p) const {
    const LayoutLine& ll = lines[p.line];
    const LayoutItem& it = ll.items[p.item];
    int shift = ll.box >= 0 ? codeBoxes[ll.box].scrollX : 0;   // 横スクロール分
    if (p.ch <= 0) return it.x - shift;
    if (p.ch >= (int)it.text.size()) return it.x + it.w - shift;
    SelectObject(hdc, it.font);
    return it.x + it.pad + TextWidth(hdc, it.text.c_str(), p.ch) - shift;
}

int Document::CodeBoxAt(int x, int docY) const {
    for (int i = 0; i < (int)codeBoxes.size(); ++i) {
        const CodeBox& cb = codeBoxes[i];
        if (x >= cb.x0 && x < cb.x1 && docY >= cb.y0 && docY < cb.y1) return i;
    }
    return -1;
}

RECT Document::ThumbRect(int box) const {
    const CodeBox& cb = codeBoxes[box];
    RECT t = cb.track;
    if (!cb.Scrollable()) return t;
    int trackW = t.right - t.left;
    int thumbW = std::max((int)(t.bottom - t.top) * 4,
                          (int)((long long)trackW * cb.ViewW() / cb.contentW));
    int range = trackW - thumbW;
    int x = t.left + (int)((long long)range * cb.scrollX / cb.MaxScroll());
    return { x, t.top, x + thumbW, t.bottom };
}

bool Document::ScrollCodeBox(int box, int newScrollX) {
    if (box < 0 || box >= (int)codeBoxes.size()) return false;
    CodeBox& cb = codeBoxes[box];
    int v = std::min(std::max(newScrollX, 0), cb.MaxScroll());
    if (v == cb.scrollX) return false;
    cb.scrollX = v;
    return true;
}

bool Document::HitTest(HDC hdc, int x, int docY, TextPos* out) const {
    int n = (int)lines.size();
    int li = LineAtY(docY);
    // 文字の無い行（罫線や余白）なら下の行へ、末尾を越えたら最後の行の終わりへ
    while (li < n && lines[li].items.empty()) li++;
    if (li >= n) {
        li = n - 1;
        while (li >= 0 && lines[li].items.empty()) li--;
        if (li < 0) return false;
        const auto& items = lines[li].items;
        *out = { li, (int)items.size() - 1, (int)items.back().text.size() };
        return true;
    }

    const auto& items = lines[li].items;
    if (lines[li].box >= 0) x += codeBoxes[lines[li].box].scrollX;   // 横スクロール分

    // 表の行：x から列を、y からセル内の行を決め、その行の塊だけを対象にする
    int from = 0, to = (int)items.size();
    if (lines[li].kind == LineKind::TableRow) {
        const LayoutLine& ll = lines[li];
        int c = 0;
        while (c + 2 < (int)ll.colX.size() && x >= ll.colX[c + 1]) c++;
        int rel = docY - ll.y - ll.padY - ll.CellDy(c);
        int sub = ll.subH > 0 ? (rel < 0 ? 0 : rel / ll.subH) : 0;   // 中央に下げた文字より上なら1行目
        int lo = -1, hi = -1, lastSub = -1, lastLo = -1, lastHi = -1;
        for (int ii = 0; ii < (int)items.size(); ++ii) {
            if (items[ii].cell != c) continue;
            int s = SubLine(ll, items[ii]);
            if (s != lastSub) { lastSub = s; lastLo = ii; }
            lastHi = ii + 1;
            if (s == sub) { if (lo < 0) lo = ii; hi = ii + 1; }
        }
        if (lo < 0 && lastLo >= 0) { lo = lastLo; hi = lastHi; }   // セル内の行より下 → 最後の行
        if (lo < 0) {
            // 空のセル：次のセルの先頭（なければ前のセルの末尾）
            for (int ii = 0; ii < (int)items.size(); ++ii)
                if (items[ii].cell > c) { *out = { li, ii, 0 }; return true; }
            for (int ii = (int)items.size() - 1; ii >= 0; --ii)
                if (items[ii].cell < c) { *out = { li, ii, (int)items[ii].text.size() }; return true; }
            *out = { li, 0, 0 };
            return true;
        }
        if (sub < 0) { *out = { li, lo, 0 }; return true; }
        from = lo;
        to = hi;
    } else if (lines[li].kind == LineKind::Image) {
        // 外部画像の枠：y から文字の段を決める（上の段より上なら最初の段、下なら最後の段）
        int rel = docY - lines[li].y, pick = -1;
        for (int ii = 0; ii < (int)items.size(); ++ii) {
            if (items[ii].cell < 0) continue;   // 行頭記号
            if (pick < 0 || items[ii].dy <= rel) pick = ii;
        }
        if (pick >= 0) { from = pick; to = pick + 1; }
    }

    for (int ii = from; ii < to; ++ii) {
        const LayoutItem& it = items[ii];
        if (ii == from && x < it.x) { *out = { li, ii, 0 }; return true; }
        if (x >= it.x + it.w) continue;
        if (x <= it.x + it.pad) { *out = { li, ii, 0 }; return true; }
        // 文字ごとの累積幅から、近い方の文字境界を選ぶ
        int len = (int)it.text.size();
        std::vector<int> dx(len);
        SelectObject(hdc, it.font);
        CumWidths(hdc, it.text.c_str(), len, dx.data());
        int rel = x - (it.x + it.pad);
        int ch = len;
        for (int i = 0; i < len; ++i) {
            int prev = i ? dx[i - 1] : 0;
            if (rel < (prev + dx[i]) / 2) { ch = i; break; }
        }
        if (ch > 0 && ch < len && IS_LOW_SURROGATE(it.text[ch])) ch--;
        *out = { li, ii, ch };
        return true;
    }
    *out = { li, to - 1, (int)items[to - 1].text.size() };
    return true;
}

int Document::LinkAt(int x, int docY) const {
    int li = LineAtY(docY);
    if (li >= (int)lines.size() || docY < lines[li].y) return -1;
    const LayoutLine& ll = lines[li];
    if (ll.kind == LineKind::Image) {   // 画像・外部画像の枠は、範囲のどこを押してもリンク
        if (ll.link >= 0 && x >= ll.x0 && x < ll.x1 &&
            docY >= ll.y + ll.padY && docY < ll.y + ll.h - ll.padY)
            return ll.link;
        return -1;
    }
    for (const LayoutItem& it : ll.items) {
        if (it.link < 0 || x < it.x || x >= it.x + it.w) continue;
        if (ll.kind == LineKind::TableRow) {   // 表はセル内の行（高さ）も合っているか見る
            int top = ll.y + ll.padY + ll.CellDy(it.cell) + SubLine(ll, it) * ll.subH;
            if (docY < top || docY >= top + ll.subH) continue;
        }
        return it.link;
    }
    return -1;
}

void Document::SelectAll() {
    int first = -1, last = -1;
    for (int i = 0; i < (int)lines.size(); ++i) {
        if (lines[i].items.empty()) continue;
        if (first < 0) first = i;
        last = i;
    }
    if (first < 0) { hasSel = false; return; }
    selAnchor = { first, 0, 0 };
    const auto& items = lines[last].items;
    selCaret = { last, (int)items.size() - 1, (int)items.back().text.size() };
    hasSel = true;
}

static bool IsWordCh(wchar_t c) {
    return iswalnum(c) || c == L'_' || (c >= 0x80 && !IsCJK(c));
}

void Document::SelectWordAt(const TextPos& p) {
    const auto& items = lines[p.line].items;
    const LayoutItem& it = items[p.item];
    const std::wstring& t = it.text;
    if (t.empty()) return;
    int ch = std::min(p.ch, (int)t.size() - 1);

    if (IsCJK(t[ch]) && !(it.flags & IF_CODE)) {
        // 日本語は、空白で区切られずに続いている文字の塊ごと選ぶ
        int l = p.item, r = p.item;
        while (l > 0 && !items[l].spaceBefore && !(items[l - 1].flags & IF_PREFIX) &&
               items[l - 1].cell == items[l].cell && IsCJK(items[l - 1].text[0]))
            l--;
        while (r + 1 < (int)items.size() && !items[r + 1].spaceBefore &&
               items[r + 1].cell == items[r].cell && IsCJK(items[r + 1].text[0]))
            r++;
        selAnchor = { p.line, l, 0 };
        selCaret = { p.line, r, (int)items[r].text.size() };
    } else {
        // 英数字は単語の範囲（記号なら同じ記号の連続）
        bool word = IsWordCh(t[ch]);
        int l = ch, r = ch + 1;
        while (l > 0 && (word ? IsWordCh(t[l - 1]) : t[l - 1] == t[ch])) l--;
        while (r < (int)t.size() && (word ? IsWordCh(t[r]) : t[r] == t[ch])) r++;
        selAnchor = { p.line, p.item, l };
        selCaret = { p.line, p.item, r };
    }
    hasSel = true;
}

std::wstring Document::SelectedText() const {
    if (!HasSelection()) return L"";
    TextPos s = std::min(selAnchor, selCaret);
    TextPos e = std::max(selAnchor, selCaret);
    std::wstring out;
    for (int li = s.line; li <= e.line && li < (int)lines.size(); ++li) {
        const LayoutLine& ll = lines[li];
        if (ll.items.empty()) continue;
        bool lineStarted = false;
        int prevCell = -1;
        for (int ii = 0; ii < (int)ll.items.size(); ++ii) {
            TextPos p0{ li, ii, 0 };
            TextPos p1{ li, ii, (int)ll.items[ii].text.size() };
            TextPos from = std::max(p0, s);
            TextPos to = std::min(p1, e);
            if (!(from < to)) continue;
            const LayoutItem& it = ll.items[ii];
            if (ll.kind == LineKind::TableRow) {
                // 表はセルをタブで区切る（Excel などにそのまま貼れる）。空のセルの分もタブを入れる
                if (!lineStarted) {
                    if (!out.empty()) {
                        out += L"\r\n";
                        if (ll.gapBefore) out += L"\r\n";
                    }
                    if (s.line < li) out.append(it.cell, L'\t');   // 行の頭から選ばれている
                    lineStarted = true;
                    prevCell = it.cell;
                } else if (it.cell != prevCell) {
                    out.append(it.cell - prevCell, L'\t');
                    prevCell = it.cell;
                } else if (it.spaceBefore) {
                    out += L' ';
                }
                out.append(it.text, from.ch, to.ch - from.ch);
                continue;
            }
            if (!lineStarted) {
                if (!out.empty()) {
                    if (ll.softWrap) {
                        if (it.spaceBefore) out += L' ';
                    } else {
                        out += L"\r\n";
                        if (ll.gapBefore) out += L"\r\n";
                    }
                }
                lineStarted = true;
            } else if (it.spaceBefore) {
                out += L' ';
            }
            out.append(it.text, from.ch, to.ch - from.ch);
        }
    }
    return out;
}

// ----------------------------------------------------------------------
// 検索（Ctrl+F）
// ----------------------------------------------------------------------

// 表示されている文字を1本の文字列につなげて探す。行のつなぎ目は改行、語の間は空白、
// 表のセルの間はタブとして扱う（行頭の・や番号、チェックボックスは探さない）。
// 大文字と小文字は区別しない
void Document::RunFind() {
    findMatches.clear();
    if (findQuery.empty()) { findCur = -1; return; }

    std::wstring flat;
    std::vector<TextPos> pos;     // flat の各文字の位置（区切りは直前の文字の終わり）
    std::vector<bool> real;       // 実際の文字か（区切りなら false）
    TextPos last{ 0, 0, 0 };
    auto sep = [&](wchar_t c) {
        flat += c;
        pos.push_back(last);
        real.push_back(false);
    };
    bool any = false;
    for (int li = 0; li < (int)lines.size(); ++li) {
        const LayoutLine& ll = lines[li];
        bool lineStarted = false;
        int prevCell = -1;
        for (int ii = 0; ii < (int)ll.items.size(); ++ii) {
            const LayoutItem& it = ll.items[ii];
            if (it.flags & IF_PREFIX) continue;
            if (any) {
                if (!lineStarted) {
                    if (ll.kind == LineKind::Text && ll.softWrap) { if (it.spaceBefore) sep(L' '); }
                    else sep(L'\n');
                } else if (ll.kind == LineKind::TableRow && it.cell != prevCell) {
                    sep(L'\t');
                } else if (it.spaceBefore) {
                    sep(L' ');
                }
            }
            lineStarted = true;
            prevCell = it.cell;
            any = true;
            for (int ch = 0; ch < (int)it.text.size(); ++ch) {
                flat += it.text[ch];
                pos.push_back({ li, ii, ch });
                real.push_back(true);
            }
            last = { li, ii, (int)it.text.size() };
        }
    }

    std::wstring q = findQuery;
    if (!flat.empty()) CharLowerBuffW(&flat[0], (DWORD)flat.size());
    CharLowerBuffW(&q[0], (DWORD)q.size());

    for (size_t at = flat.find(q); at != std::wstring::npos; at = flat.find(q, at + q.size())) {
        size_t a = at, b = at + q.size();
        while (a < b && !real[a]) a++;          // 先頭・末尾の区切りは強調しない
        while (b > a && !real[b - 1]) b--;
        if (a >= b) continue;
        TextPos e = pos[b - 1];
        e.ch++;
        findMatches.push_back({ pos[a], e });
    }

    // 閉じた <details> の中も探す。見つかれば、見出しの行の終わりに「中に一致あり」の印を置く
    // （そこへ移ったときに開く）。いちばん外側の閉じた <details> ごとに1つ
    bool addedHidden = false;
    for (int dt = 0; dt < (int)details.size() && dt < (int)detLine.size(); ++dt) {
        if (details[dt].open || detLine[dt] < 0) continue;   // 開いている／見出しも隠れている
        std::wstring hidden;
        for (const Block& b : blocks) {
            bool inside = false;
            for (int k = b.det; k >= 0; k = details[k].parent) if (k == dt) { inside = true; break; }
            if (!inside) continue;
            for (const InlineRun& r : b.runs) hidden += r.text + L" ";
            for (const std::wstring& cl : b.codeLines) hidden += cl + L"\n";
            for (const auto& row : b.rows)
                for (const auto& cell : row)
                    for (const InlineRun& r : cell) hidden += r.text + L" ";
            hidden += L"\n";
        }
        if (hidden.empty()) continue;
        CharLowerBuffW(&hidden[0], (DWORD)hidden.size());
        if (hidden.find(q) == std::wstring::npos) continue;
        const int li = detLine[dt];
        const LayoutLine& ll = lines[li];
        if (ll.items.empty()) continue;
        TextPos p{ li, (int)ll.items.size() - 1, (int)ll.items.back().text.size() };
        FindMatch m{ p, p, dt };
        findMatches.push_back(m);
        addedHidden = true;
    }
    if (addedHidden)
        std::stable_sort(findMatches.begin(), findMatches.end(),
                         [](const FindMatch& a, const FindMatch& b) { return a.s < b.s; });

    if (findMatches.empty()) findCur = -1;
    else findCur = std::min(std::max(findCur, 0), (int)findMatches.size() - 1);
}

bool Document::DetailsShown(int det) const {
    for (int k = det; k >= 0 && k < (int)details.size(); k = details[k].parent)
        if (!details[k].open) return false;
    return true;
}

void Document::SetDetailsOpen(int det, bool open) {
    if (det < 0 || det >= (int)details.size() || details[det].open == open) return;
    details[det].open = open;
    keepScroll_ = true;
    InvalidateLayout();
}

int Document::DetailsOfLink(const std::wstring& url) {
    const wchar_t* pre = L"\x01" L"details:";
    if (url.compare(0, wcslen(pre), pre) != 0) return -1;
    return _wtoi(url.c_str() + wcslen(pre));
}

bool Document::OpenFindDetails() {
    if (findCur < 0 || findCur >= (int)findMatches.size()) return false;
    int dt = findMatches[findCur].det;
    if (dt < 0) return false;
    SetDetailsOpen(dt, true);
    return true;
}

void Document::SetFind(const std::wstring& query) {
    findQuery = query;
    findCur = 0;
    RunFind();
    // 今見ている位置より下で最初の一致から始める
    for (int k = 0; k < (int)findMatches.size(); ++k) {
        const LayoutLine& ll = lines[findMatches[k].s.line];
        if (ll.y + ll.h > scrollY) { findCur = k; return; }
    }
}

void Document::StepFind(int dir) {
    int n = (int)findMatches.size();
    if (n == 0) return;
    findCur = ((findCur < 0 ? 0 : findCur + dir) % n + n) % n;
}

int Document::RevealFind(HDC hdc, int viewH) {
    if (findCur < 0 || findCur >= (int)findMatches.size()) return scrollY;
    const FindMatch& m = findMatches[findCur];
    const LayoutLine& ls = lines[m.s.line];
    const LayoutLine& le = lines[m.e.line];

    // コードブロックの中なら、一致が見える位置まで横にスクロールする
    if (ls.kind == LineKind::Code && ls.box >= 0) {
        CodeBox& cb = codeBoxes[ls.box];
        int x0 = XOf(hdc, m.s) + cb.scrollX;                     // スクロールしていないときの x
        int x1 = (m.e.line == m.s.line ? XOf(hdc, m.e) : x0) + cb.scrollX;
        int pad = (cb.x1 - cb.x0) / 4;
        if (x0 - cb.scrollX < cb.x0 || x1 - cb.scrollX > cb.x1)
            cb.scrollX = std::min(std::max(x0 - cb.x0 - pad, 0), cb.MaxScroll());
    }

    // 見えていなければ、画面の上から 1/3 あたりに来るようにする
    int top = ls.y, bottom = le.y + le.h;
    if (top >= scrollY && bottom <= scrollY + viewH) return scrollY;
    return top - viewH / 3;
}

void Document::SelectCurrentFind() {
    if (findCur < 0 || findCur >= (int)findMatches.size()) return;
    selAnchor = findMatches[findCur].s;
    selCaret = findMatches[findCur].e;
    hasSel = true;
}

// 行 li のうち、s〜e の範囲を強調する（検索用）。同じ行で続いている部分は1つの四角にまとめ、
// fill が true なら塗り、そのあと枠を描く（Sublime Text と同じ見た目）
void Document::PaintRange(HDC hdc, const Fonts& f, int li, int top, const TextPos& s,
                          const TextPos& e, bool fill) const {
    const LayoutLine& ll = lines[li];
    std::vector<RECT> rects;
    int lastSub = -1, lastCell = -2;
    for (int ii = 0; ii < (int)ll.items.size(); ++ii) {
        const LayoutItem& item = ll.items[ii];
        TextPos from = std::max(TextPos{ li, ii, 0 }, s);
        TextPos to = std::min(TextPos{ li, ii, (int)item.text.size() }, e);
        if (!(from < to)) continue;
        int sx = XOf(hdc, from), ex = XOf(hdc, to);
        // 次の塊も一致の中で、同じ行に並んでいれば、間の空白も含める
        if (to.ch == (int)item.text.size() && ii + 1 < (int)ll.items.size() &&
            SameRow(ll, ll.items[ii + 1], item) && TextPos{ li, ii + 1, 0 } < e)
            ex = XOf(hdc, { li, ii + 1, 0 });
        int by = top, bh = ll.h;
        if (ll.kind == LineKind::TableRow) {
            by = top + ll.padY + ll.CellDy(item.cell) + SubLine(ll, item) * ll.subH + f.S(2);
            bh = ll.subH - f.S(4);
        } else if (ll.kind == LineKind::Text || ll.kind == LineKind::Image) {
            // 文字の高さ＋上下少しだけ（行間までは含めない）
            by = top + item.dy - f.S(2);
            bh = item.h + f.S(4);
        } else {
            by = top + f.S(1);
            bh = ll.h - f.S(2);
        }
        if (ll.kind == LineKind::Code) {   // 横スクロールしたブロックの外にはみ出さない
            sx = std::max(sx, ll.x0);
            ex = std::min(ex, ll.x1);
        }
        if (ex <= sx) continue;
        int sub = SubLine(ll, item);
        if (!rects.empty() && sub == lastSub && item.cell == lastCell && rects.back().right >= sx) {
            RECT& r = rects.back();
            r.right = std::max<LONG>(r.right, ex);
            r.top = std::min<LONG>(r.top, by);
            r.bottom = std::max<LONG>(r.bottom, by + bh);
        } else {
            rects.push_back({ sx - f.S(1), by, ex + f.S(1), by + bh });
        }
        lastSub = sub;
        lastCell = item.cell;
    }

    const int radius = f.S(5);
    HPEN pen = CreatePen(PS_SOLID, std::max(1, f.S(1)), g_col.findBorder);
    HGDIOBJ oldPen = SelectObject(hdc, pen);
    HGDIOBJ oldBrush = SelectObject(hdc, fill ? GetStockObject(DC_BRUSH) : GetStockObject(NULL_BRUSH));
    if (fill) SetDCBrushColor(hdc, g_col.findCur);
    for (const RECT& r : rects) RoundRect(hdc, r.left, r.top, r.right, r.bottom, radius, radius);
    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
    DeleteObject(pen);
}
