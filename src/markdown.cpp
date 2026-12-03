#include "markdown.h"
#include <windows.h>
#include <cwctype>
#include <cwchar>

// ----------------------------------------------------------------------
// ファイル読み込み
// ----------------------------------------------------------------------

std::wstring ReadTextFile(const std::wstring& path, bool* ok) {
    *ok = false;
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return L"";

    LARGE_INTEGER size{};
    if (!GetFileSizeEx(h, &size) || size.QuadPart > 64LL * 1024 * 1024) {
        CloseHandle(h);
        return L"";
    }
    std::string bytes((size_t)size.QuadPart, '\0');
    DWORD read = 0;
    BOOL r = bytes.empty() ? TRUE : ReadFile(h, &bytes[0], (DWORD)bytes.size(), &read, nullptr);
    CloseHandle(h);
    if (!r) return L"";
    bytes.resize(read);
    *ok = true;

    const unsigned char* p = (const unsigned char*)bytes.data();
    size_t n = bytes.size();

    // UTF-16 (BOM 付き)
    if (n >= 2 && ((p[0] == 0xFF && p[1] == 0xFE) || (p[0] == 0xFE && p[1] == 0xFF))) {
        bool be = p[0] == 0xFE;
        std::wstring w;
        w.reserve(n / 2);
        for (size_t i = 2; i + 1 < n; i += 2)
            w += be ? (wchar_t)((p[i] << 8) | p[i + 1]) : (wchar_t)(p[i] | (p[i + 1] << 8));
        return w;
    }

    size_t offset = 0;
    if (n >= 3 && p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF) offset = 3;
    if (n <= offset) return L"";

    const char* src = bytes.data() + offset;
    int srcLen = (int)(n - offset);

    // まず厳密な UTF-8 として変換し、失敗したら Shift_JIS (CP932) とみなす
    UINT cp = CP_UTF8;
    int wlen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, src, srcLen, nullptr, 0);
    if (wlen <= 0) {
        cp = 932;
        wlen = MultiByteToWideChar(cp, 0, src, srcLen, nullptr, 0);
        if (wlen <= 0) return L"";
    }
    std::wstring w(wlen, L'\0');
    MultiByteToWideChar(cp, 0, src, srcLen, &w[0], wlen);
    return w;
}

// ----------------------------------------------------------------------
// 小物
// ----------------------------------------------------------------------

static std::vector<std::wstring> SplitLines(const std::wstring& text) {
    std::vector<std::wstring> lines;
    size_t start = 0;
    for (size_t i = 0; i <= text.size(); ++i) {
        if (i == text.size() || text[i] == L'\n') {
            size_t end = i;
            if (end > start && text[end - 1] == L'\r') end--;
            lines.push_back(text.substr(start, end - start));
            start = i + 1;
        }
    }
    return lines;
}

static std::wstring TrimRight(const std::wstring& s) {
    size_t end = s.size();
    while (end > 0 && (s[end - 1] == L' ' || s[end - 1] == L'\t')) end--;
    return s.substr(0, end);
}

static std::wstring Trim(const std::wstring& s) {
    size_t b = 0;
    while (b < s.size() && (s[b] == L' ' || s[b] == L'\t')) b++;
    return TrimRight(s.substr(b));
}

// 行頭の空白を桁数（タブ=4）で数え、本文の開始位置を返す
static size_t LeadingIndent(const std::wstring& s, size_t* column) {
    size_t i = 0, col = 0;
    while (i < s.size() && (s[i] == L' ' || s[i] == L'\t')) {
        col += (s[i] == L'\t') ? 4 - (col % 4) : 1;
        i++;
    }
    *column = col;
    return i;
}

static bool IsHRuleLine(const std::wstring& s) {
    wchar_t c0 = 0;
    int count = 0;
    for (wchar_t c : s) {
        if (c == L' ' || c == L'\t') continue;
        if (c0 == 0) {
            if (c != L'-' && c != L'*' && c != L'_') return false;
            c0 = c;
        }
        if (c != c0) return false;
        count++;
    }
    return count >= 3;
}

static bool IsAllChar(const std::wstring& s, wchar_t ch) {
    if (s.empty()) return false;
    for (wchar_t c : s) if (c != ch) return false;
    return true;
}

static bool IsWordChar(wchar_t c) {
    return iswalnum(c) || c >= 0x80;
}

static bool StartsWithUrl(const std::wstring& s, size_t i = 0) {
    return s.compare(i, 7, L"http://") == 0 || s.compare(i, 8, L"https://") == 0;
}

// s[open] にある開き括弧に対応する閉じ括弧の位置
static size_t FindMatching(const std::wstring& s, size_t open, wchar_t o, wchar_t c) {
    int depth = 0;
    for (size_t i = open; i < s.size(); ++i) {
        if (s[i] == L'\\') { i++; continue; }
        if (s[i] == o) depth++;
        else if (s[i] == c && --depth == 0) return i;
    }
    return std::wstring::npos;
}

// ----------------------------------------------------------------------
// インライン解析: **太字** *斜体* ~~取り消し~~ `コード` [リンク](url) ![画像](url) URL
// ----------------------------------------------------------------------

enum { ST_BOLD = 1, ST_ITALIC = 2, ST_STRIKE = 4 };

static void AppendStyled(std::vector<InlineRun>& out, std::vector<InlineRun> inner,
                         int style, const std::wstring* url) {
    for (auto& r : inner) {
        if (style & ST_BOLD) r.bold = true;
        if (style & ST_ITALIC) r.italic = true;
        if (style & ST_STRIKE) r.strike = true;
        if (url) { r.link = true; r.url = *url; }
        out.push_back(std::move(r));
    }
}

std::vector<InlineRun> ParseInline(const std::wstring& s) {
    std::vector<InlineRun> runs;
    std::wstring buf;
    auto flush = [&]() {
        if (!buf.empty()) {
            InlineRun r;
            r.text = buf;
            runs.push_back(std::move(r));
            buf.clear();
        }
    };

    const size_t n = s.size();
    size_t i = 0;
    while (i < n) {
        wchar_t c = s[i];

        // バックスラッシュによるエスケープ
        if (c == L'\\' && i + 1 < n && wcschr(L"\\`*_{}[]()#+-.!|~<>", s[i + 1])) {
            buf += s[i + 1];
            i += 2;
            continue;
        }

        // `コード`（バッククォートの数を合わせる）
        if (c == L'`') {
            size_t k = i;
            while (k < n && s[k] == L'`') k++;
            size_t ticks = k - i;
            size_t j = k;
            bool found = false;
            while (j < n) {
                size_t p = s.find(L'`', j);
                if (p == std::wstring::npos) break;
                size_t q = p;
                while (q < n && s[q] == L'`') q++;
                if (q - p == ticks) {
                    flush();
                    InlineRun r;
                    r.text = s.substr(k, p - k);
                    if (r.text.size() >= 2 && r.text.front() == L' ' && r.text.back() == L' ')
                        r.text = r.text.substr(1, r.text.size() - 2);
                    r.code = true;
                    runs.push_back(std::move(r));
                    i = q;
                    found = true;
                    break;
                }
                j = q;
            }
            if (found) continue;
            buf.append(s, i, ticks);
            i = k;
            continue;
        }

        // ~~取り消し線~~
        if (c == L'~' && i + 1 < n && s[i + 1] == L'~') {
            size_t j = s.find(L"~~", i + 2);
            if (j != std::wstring::npos && j > i + 2) {
                flush();
                AppendStyled(runs, ParseInline(s.substr(i + 2, j - i - 2)), ST_STRIKE, nullptr);
                i = j + 2;
                continue;
            }
        }

        // **太字** / __太字__
        if ((c == L'*' || c == L'_') && i + 1 < n && s[i + 1] == c) {
            bool okOpen = (c == L'*' || i == 0 || !IsWordChar(s[i - 1])) &&
                          i + 2 < n && s[i + 2] != L' ';
            if (okOpen) {
                wchar_t m[3] = { c, c, 0 };
                size_t j = s.find(m, i + 2);
                if (j != std::wstring::npos && j > i + 2) {
                    flush();
                    AppendStyled(runs, ParseInline(s.substr(i + 2, j - i - 2)), ST_BOLD, nullptr);
                    i = j + 2;
                    continue;
                }
            }
        }

        // *斜体* / _斜体_（snake_case の _ は斜体にしない）
        if (c == L'*' || c == L'_') {
            bool okOpen = i + 1 < n && s[i + 1] != L' ' && s[i + 1] != c &&
                          (c == L'*' || i == 0 || !IsWordChar(s[i - 1]));
            if (okOpen) {
                size_t j = i + 1;
                while ((j = s.find(c, j)) != std::wstring::npos) {
                    bool okClose = j > i + 1 && s[j - 1] != L' ' &&
                                   (c == L'*' || j + 1 >= n || !IsWordChar(s[j + 1]));
                    if (okClose) break;
                    j++;
                }
                if (j != std::wstring::npos) {
                    flush();
                    AppendStyled(runs, ParseInline(s.substr(i + 1, j - i - 1)), ST_ITALIC, nullptr);
                    i = j + 1;
                    continue;
                }
            }
        }

        // [リンク](url) / ![画像](url)
        if (c == L'[' || (c == L'!' && i + 1 < n && s[i + 1] == L'[')) {
            bool img = (c == L'!');
            size_t ob = img ? i + 1 : i;
            size_t cb = FindMatching(s, ob, L'[', L']');
            if (cb != std::wstring::npos && cb + 1 < n && s[cb + 1] == L'(') {
                size_t cp = FindMatching(s, cb + 1, L'(', L')');
                if (cp != std::wstring::npos) {
                    std::wstring label = s.substr(ob + 1, cb - ob - 1);
                    std::wstring url = Trim(s.substr(cb + 2, cp - cb - 2));
                    size_t sp = url.find(L' ');            // "url "title"" の title を捨てる
                    if (sp != std::wstring::npos) url = url.substr(0, sp);
                    if (url.size() >= 2 && url.front() == L'<' && url.back() == L'>')
                        url = url.substr(1, url.size() - 2);
                    flush();
                    if (img) {
                        InlineRun r;
                        r.text = L"[画像: " + (label.empty() ? url : label) + L"]";
                        r.link = true;
                        r.url = url;
                        runs.push_back(std::move(r));
                    } else {
                        AppendStyled(runs, ParseInline(label), 0, &url);
                    }
                    i = cp + 1;
                    continue;
                }
            }
        }

        // <https://...>
        if (c == L'<') {
            size_t j = s.find(L'>', i + 1);
            if (j != std::wstring::npos) {
                std::wstring u = s.substr(i + 1, j - i - 1);
                if (StartsWithUrl(u) && u.find(L' ') == std::wstring::npos) {
                    flush();
                    InlineRun r;
                    r.text = u;
                    r.link = true;
                    r.url = u;
                    runs.push_back(std::move(r));
                    i = j + 1;
                    continue;
                }
            }
        }

        // 地の文に書かれた URL
        if (c == L'h' && StartsWithUrl(s, i) && (i == 0 || !iswalnum(s[i - 1]))) {
            size_t j = i;
            while (j < n && !iswspace(s[j]) && s[j] != L'<' && s[j] < 0x2E80) j++;
            while (j > i && wcschr(L".,;:!?)'\"", s[j - 1])) j--;
            flush();
            InlineRun r;
            r.text = s.substr(i, j - i);
            r.link = true;
            r.url = r.text;
            runs.push_back(std::move(r));
            i = j;
            continue;
        }

        buf += c;
        i++;
    }
    flush();
    return runs;
}

// ----------------------------------------------------------------------
// ブロック解析
// ----------------------------------------------------------------------

std::vector<Block> ParseMarkdown(const std::wstring& text) {
    std::vector<Block> blocks;
    std::vector<std::wstring> lines = SplitLines(text);

    bool inCode = false;
    wchar_t fenceCh = 0;
    size_t fenceLen = 0;
    bool inComment = false;
    Block code;

    auto pushBlank = [&]() {
        if (!blocks.empty() && blocks.back().type != BlockType::Blank) {
            Block b;
            b.type = BlockType::Blank;
            blocks.push_back(b);
        }
    };

    for (const std::wstring& raw : lines) {
        std::wstring line = TrimRight(raw);
        size_t col = 0;
        size_t lead = LeadingIndent(line, &col);
        std::wstring content = line.substr(lead);

        // フェンス付きコードブロックの中
        if (inCode) {
            size_t k = 0;
            while (k < content.size() && content[k] == fenceCh) k++;
            if (k >= fenceLen && Trim(content.substr(k)).empty()) {
                inCode = false;
                blocks.push_back(std::move(code));
                continue;
            }
            code.codeLines.push_back(raw);
            continue;
        }

        // HTML コメント <!-- ... --> は表示しない
        if (inComment) {
            if (content.find(L"-->") != std::wstring::npos) inComment = false;
            continue;
        }
        if (content.rfind(L"<!--", 0) == 0) {
            if (content.find(L"-->") == std::wstring::npos) inComment = true;
            continue;
        }

        // フェンスの開始 ``` / ~~~
        if (!content.empty() && (content[0] == L'`' || content[0] == L'~')) {
            size_t k = 0;
            while (k < content.size() && content[k] == content[0]) k++;
            std::wstring info = Trim(content.substr(k));
            if (k >= 3 && !(content[0] == L'`' && info.find(L'`') != std::wstring::npos)) {
                inCode = true;
                fenceCh = content[0];
                fenceLen = k;
                code = Block();
                code.type = BlockType::CodeBlock;
                code.lang = info;
                continue;
            }
        }

        if (content.empty()) {
            pushBlank();
            continue;
        }

        // 下線形式の見出し（テキスト行の次に === / ---）
        if (!blocks.empty() && blocks.back().type == BlockType::Paragraph && col < 4) {
            if (IsAllChar(content, L'=') || IsAllChar(content, L'-')) {
                Block& prev = blocks.back();
                prev.type = BlockType::Heading;
                prev.level = (content[0] == L'=') ? 1 : 2;
                continue;
            }
        }

        if (IsHRuleLine(content)) {
            Block b;
            b.type = BlockType::HRule;
            blocks.push_back(b);
            continue;
        }

        // # 見出し
        if (content[0] == L'#') {
            size_t h = 0;
            while (h < content.size() && content[h] == L'#') h++;
            if (h <= 6 && (h == content.size() || content[h] == L' ')) {
                std::wstring t = h < content.size() ? Trim(content.substr(h + 1)) : L"";
                // 末尾の閉じ # を取り除く
                size_t e = t.size();
                while (e > 0 && t[e - 1] == L'#') e--;
                if (e < t.size() && (e == 0 || t[e - 1] == L' ')) t = TrimRight(t.substr(0, e));
                Block b;
                b.type = BlockType::Heading;
                b.level = (int)h;
                b.runs = ParseInline(t);
                blocks.push_back(std::move(b));
                continue;
            }
        }

        // > 引用
        if (content[0] == L'>') {
            std::wstring q = content;
            while (!q.empty() && q[0] == L'>') {
                q = q.substr(1);
                if (!q.empty() && q[0] == L' ') q = q.substr(1);
            }
            Block b;
            b.type = BlockType::Quote;
            b.runs = ParseInline(q);
            blocks.push_back(std::move(b));
            continue;
        }

        // - * + 箇条書き（タスクリスト [ ] [x] にも対応）
        if ((content[0] == L'-' || content[0] == L'*' || content[0] == L'+') &&
            content.size() > 1 && content[1] == L' ') {
            Block b;
            b.type = BlockType::BulletItem;
            b.indentLevel = (int)(col / 2);
            std::wstring rest = content.substr(2);
            if (rest.size() >= 3 && rest[0] == L'[' && rest[2] == L']' &&
                (rest.size() == 3 || rest[3] == L' ')) {
                if (rest[1] == L' ') b.marker = L"☐";
                else if (rest[1] == L'x' || rest[1] == L'X') b.marker = L"☑";
                if (!b.marker.empty()) rest = rest.size() > 3 ? rest.substr(4) : L"";
            }
            b.runs = ParseInline(rest);
            blocks.push_back(std::move(b));
            continue;
        }

        // 1. 番号付きリスト（1) 形式も可）
        {
            size_t k = 0;
            while (k < content.size() && k < 9 && iswdigit(content[k])) k++;
            if (k > 0 && k < content.size() && (content[k] == L'.' || content[k] == L')') &&
                (k + 1 == content.size() || content[k + 1] == L' ')) {
                Block b;
                b.type = BlockType::OrderedItem;
                b.indentLevel = (int)(col / 2);
                b.marker = content.substr(0, k + 1);
                b.runs = ParseInline(k + 2 <= content.size() ? content.substr(k + 2) : L"");
                blocks.push_back(std::move(b));
                continue;
            }
        }

        // 段落（改行はそのまま行として扱う）
        Block b;
        b.type = BlockType::Paragraph;
        b.runs = ParseInline(content);
        blocks.push_back(std::move(b));
    }

    if (inCode) blocks.push_back(std::move(code)); // 閉じられていないフェンス

    while (!blocks.empty() && blocks.back().type == BlockType::Blank) blocks.pop_back();
    return blocks;
}
