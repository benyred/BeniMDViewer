#include "markdown.h"
#include "lang.h"
#include <windows.h>
#include <cwctype>
#include <cwchar>
#include <algorithm>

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

// ----------------------------------------------------------------------
// 数式（TeX）を読みやすい文字に置き換える
// 組版はしない。よく使う記号を文字に、簡単な上付き・下付きを ² ₁ などに、
// \frac{a}{b} を a/b に、\sqrt{x} を √x にする。知らない命令は元の書き方のまま残す
// ----------------------------------------------------------------------

namespace {

struct TexSym { const wchar_t* name; const wchar_t* text; };

const TexSym kTexSyms[] = {
    // ギリシャ文字
    { L"alpha", L"α" }, { L"beta", L"β" }, { L"gamma", L"γ" }, { L"delta", L"δ" },
    { L"epsilon", L"ϵ" }, { L"varepsilon", L"ε" }, { L"zeta", L"ζ" }, { L"eta", L"η" },
    { L"theta", L"θ" }, { L"vartheta", L"ϑ" }, { L"iota", L"ι" }, { L"kappa", L"κ" },
    { L"lambda", L"λ" }, { L"mu", L"μ" }, { L"nu", L"ν" }, { L"xi", L"ξ" }, { L"omicron", L"ο" },
    { L"pi", L"π" }, { L"varpi", L"ϖ" }, { L"rho", L"ρ" }, { L"varrho", L"ϱ" },
    { L"sigma", L"σ" }, { L"varsigma", L"ς" }, { L"tau", L"τ" }, { L"upsilon", L"υ" },
    { L"phi", L"ϕ" }, { L"varphi", L"φ" }, { L"chi", L"χ" }, { L"psi", L"ψ" }, { L"omega", L"ω" },
    { L"Gamma", L"Γ" }, { L"Delta", L"Δ" }, { L"Theta", L"Θ" }, { L"Lambda", L"Λ" },
    { L"Xi", L"Ξ" }, { L"Pi", L"Π" }, { L"Sigma", L"Σ" }, { L"Upsilon", L"Υ" },
    { L"Phi", L"Φ" }, { L"Psi", L"Ψ" }, { L"Omega", L"Ω" },
    // 演算子
    { L"pm", L"±" }, { L"mp", L"∓" }, { L"times", L"×" }, { L"div", L"÷" }, { L"cdot", L"·" },
    { L"ast", L"∗" }, { L"star", L"⋆" }, { L"circ", L"∘" }, { L"bullet", L"∙" },
    { L"oplus", L"⊕" }, { L"ominus", L"⊖" }, { L"otimes", L"⊗" }, { L"odot", L"⊙" },
    { L"cap", L"∩" }, { L"cup", L"∪" }, { L"wedge", L"∧" }, { L"land", L"∧" },
    { L"vee", L"∨" }, { L"lor", L"∨" }, { L"setminus", L"∖" },
    // 大きな演算子
    { L"sum", L"∑" }, { L"prod", L"∏" }, { L"coprod", L"∐" }, { L"int", L"∫" },
    { L"iint", L"∬" }, { L"iiint", L"∭" }, { L"oint", L"∮" },
    { L"bigcup", L"⋃" }, { L"bigcap", L"⋂" }, { L"bigoplus", L"⨁" }, { L"bigotimes", L"⨂" },
    // 関係
    { L"leq", L"≤" }, { L"le", L"≤" }, { L"geq", L"≥" }, { L"ge", L"≥" },
    { L"neq", L"≠" }, { L"ne", L"≠" }, { L"approx", L"≈" }, { L"equiv", L"≡" },
    { L"sim", L"∼" }, { L"simeq", L"≃" }, { L"cong", L"≅" }, { L"propto", L"∝" },
    { L"ll", L"≪" }, { L"gg", L"≫" }, { L"prec", L"≺" }, { L"succ", L"≻" },
    { L"in", L"∈" }, { L"notin", L"∉" }, { L"ni", L"∋" },
    { L"subset", L"⊂" }, { L"supset", L"⊃" }, { L"subseteq", L"⊆" }, { L"supseteq", L"⊇" },
    { L"perp", L"⊥" }, { L"parallel", L"∥" }, { L"mid", L"∣" }, { L"models", L"⊨" },
    { L"vdash", L"⊢" }, { L"coloneqq", L"≔" }, { L"doteq", L"≐" },
    // 矢印
    { L"to", L"→" }, { L"rightarrow", L"→" }, { L"leftarrow", L"←" }, { L"gets", L"←" },
    { L"leftrightarrow", L"↔" }, { L"Rightarrow", L"⇒" }, { L"Leftarrow", L"⇐" },
    { L"Leftrightarrow", L"⇔" }, { L"iff", L"⇔" }, { L"implies", L"⇒" },
    { L"longrightarrow", L"⟶" }, { L"longleftarrow", L"⟵" }, { L"Longrightarrow", L"⟹" },
    { L"mapsto", L"↦" }, { L"uparrow", L"↑" }, { L"downarrow", L"↓" },
    { L"Uparrow", L"⇑" }, { L"Downarrow", L"⇓" }, { L"nearrow", L"↗" }, { L"searrow", L"↘" },
    // その他
    { L"infty", L"∞" }, { L"partial", L"∂" }, { L"nabla", L"∇" }, { L"forall", L"∀" },
    { L"exists", L"∃" }, { L"nexists", L"∄" }, { L"emptyset", L"∅" }, { L"varnothing", L"∅" },
    { L"neg", L"¬" }, { L"lnot", L"¬" }, { L"angle", L"∠" }, { L"triangle", L"△" },
    { L"degree", L"°" }, { L"prime", L"′" }, { L"hbar", L"ℏ" }, { L"ell", L"ℓ" },
    { L"Re", L"ℜ" }, { L"Im", L"ℑ" }, { L"aleph", L"ℵ" }, { L"therefore", L"∴" },
    { L"because", L"∵" }, { L"dots", L"…" }, { L"ldots", L"…" }, { L"cdots", L"⋯" },
    { L"vdots", L"⋮" }, { L"ddots", L"⋱" }, { L"top", L"⊤" }, { L"bot", L"⊥" },
    { L"langle", L"⟨" }, { L"rangle", L"⟩" }, { L"lceil", L"⌈" }, { L"rceil", L"⌉" },
    { L"lfloor", L"⌊" }, { L"rfloor", L"⌋" }, { L"lvert", L"|" }, { L"rvert", L"|" },
    { L"vert", L"|" }, { L"Vert", L"‖" }, { L"lVert", L"‖" }, { L"rVert", L"‖" },
    { L"backslash", L"\\" },
    // 関数名（そのまま文字で出す）
    { L"sin", L"sin" }, { L"cos", L"cos" }, { L"tan", L"tan" }, { L"log", L"log" },
    { L"ln", L"ln" }, { L"exp", L"exp" }, { L"lim", L"lim" }, { L"max", L"max" },
    { L"min", L"min" }, { L"sup", L"sup" }, { L"inf", L"inf" }, { L"det", L"det" },
    { L"arg", L"arg" }, { L"deg", L"deg" }, { L"dim", L"dim" }, { L"gcd", L"gcd" },
    { L"sinh", L"sinh" }, { L"cosh", L"cosh" }, { L"tanh", L"tanh" }, { L"arcsin", L"arcsin" },
    { L"arccos", L"arccos" }, { L"arctan", L"arctan" }, { L"mod", L"mod" }, { L"bmod", L"mod" },
    // 空白
    { L"quad", L"  " }, { L"qquad", L"    " },
};

// 上付き・下付きにできる文字
// （できない文字なら 0）
wchar_t SupOf(wchar_t c) {
    static const wchar_t d[] = L"⁰¹²³⁴⁵⁶⁷⁸⁹";
    if (c >= L'0' && c <= L'9') return d[c - L'0'];
    switch (c) {
    case L'+': return L'⁺'; case L'-': return L'⁻'; case L'=': return L'⁼';
    case L'(': return L'⁽'; case L')': return L'⁾'; case L'n': return L'ⁿ'; case L'i': return L'ⁱ';
    case L'′': return L'′';
    }
    return 0;
}
wchar_t SubOf(wchar_t c) {
    static const wchar_t d[] = L"₀₁₂₃₄₅₆₇₈₉";
    if (c >= L'0' && c <= L'9') return d[c - L'0'];
    switch (c) {
    case L'+': return L'₊'; case L'-': return L'₋'; case L'=': return L'₌';
    case L'(': return L'₍'; case L')': return L'₎';
    }
    return 0;
}

std::wstring TexConvert(const std::wstring& s, size_t& i, bool oneArg);

// 次の引数を1つ読む：{...}、\命令、または1文字
std::wstring TexArg(const std::wstring& s, size_t& i) {
    while (i < s.size() && s[i] == L' ') i++;
    if (i >= s.size()) return L"";
    return TexConvert(s, i, true);
}

// 引数を [...] で読む（\sqrt[3]{x} の 3）
bool TexOptArg(const std::wstring& s, size_t& i, std::wstring* out) {
    size_t k = i;
    while (k < s.size() && s[k] == L' ') k++;
    if (k >= s.size() || s[k] != L'[') return false;
    size_t e = s.find(L']', k);
    if (e == std::wstring::npos) return false;
    size_t p = 0;
    std::wstring inner = s.substr(k + 1, e - k - 1);
    *out = TexConvert(inner, p, false);
    i = e + 1;
    return true;
}

// 2文字以上で、記号を含むなら括弧でくくる（a/b や √x の見た目を崩さないため）
std::wstring TexWrap(const std::wstring& t) {
    if (t.size() <= 1) return t;
    bool simple = std::all_of(t.begin(), t.end(), [](wchar_t c) {
        return iswalnum(c) || c == L'.' || (c >= 0x370 && c <= 0x3FF);
    });
    return simple ? t : L"(" + t + L")";
}

std::wstring TexScript(const std::wstring& arg, bool sup) {
    std::wstring out;
    for (wchar_t c : arg) {
        wchar_t m = sup ? SupOf(c) : SubOf(c);
        if (!m) {   // 置き換えられない文字があれば ^(...) / _(...) の形で残す
            std::wstring a = arg.size() <= 1 ? arg : L"(" + arg + L")";
            return (sup ? L"^" : L"_") + a;
        }
        out += m;
    }
    return out;
}

// s[i] から変換する。oneArg なら「引数1つ分」（{...} か1要素）だけ読む
// TexConvert の入れ子の深さ。{{{{… を何千重にも書いた数式で落ちないよう、上限を超えたら残りをそのまま出す
int g_texDepth = 0;
const int kMaxTexDepth = 32;

std::wstring TexConvert(const std::wstring& s, size_t& i, bool oneArg) {
    struct DepthGuard {
        DepthGuard() { ++g_texDepth; }
        ~DepthGuard() { --g_texDepth; }
    } guard;
    if (g_texDepth > kMaxTexDepth) {
        std::wstring rest = i < s.size() ? s.substr(i) : L"";
        i = s.size();
        return rest;
    }
    std::wstring out;
    const size_t n = s.size();
    while (i < n) {
        wchar_t c = s[i];
        if (c == L'{') {
            i++;
            int depth = 1;
            size_t start = i;
            while (i < n && depth > 0) {
                if (s[i] == L'\\' && i + 1 < n) { i += 2; continue; }
                if (s[i] == L'{') depth++;
                else if (s[i] == L'}') depth--;
                i++;
            }
            size_t end = depth == 0 ? i - 1 : i;
            std::wstring inner = s.substr(start, end - start);
            size_t p = 0;
            out += TexConvert(inner, p, false);
        } else if (c == L'}') {
            i++;   // 対応しない閉じ括弧は捨てる
        } else if (c == L'\\' && i + 1 < n && iswalpha(s[i + 1])) {
            size_t k = i + 1;
            while (k < n && iswalpha(s[k])) k++;
            std::wstring name = s.substr(i + 1, k - i - 1);
            i = k;
            if (name == L"frac" || name == L"dfrac" || name == L"tfrac") {
                std::wstring a = TexArg(s, i), b = TexArg(s, i);
                out += TexWrap(a) + L"/" + TexWrap(b);
            } else if (name == L"sqrt") {
                std::wstring idx;
                bool hasIdx = TexOptArg(s, i, &idx);
                std::wstring x = TexArg(s, i);
                if (hasIdx) out += TexScript(idx, true);
                out += L"√" + TexWrap(x);
            } else if (name == L"text" || name == L"textrm" || name == L"textbf" || name == L"textit" ||
                       name == L"mathrm" || name == L"mathbf" || name == L"mathit" || name == L"mathsf" ||
                       name == L"mathtt" || name == L"boldsymbol" || name == L"bm" || name == L"mbox" ||
                       name == L"operatorname" || name == L"mathcal" || name == L"mathscr" ||
                       name == L"mathfrak" || name == L"displaystyle" || name == L"textstyle") {
                if (name != L"displaystyle" && name != L"textstyle") out += TexArg(s, i);
            } else if (name == L"mathbb") {
                std::wstring a = TexArg(s, i);
                static const wchar_t* from = L"RNZQCPH";
                static const wchar_t* to = L"ℝℕℤℚℂℙℍ";
                for (wchar_t ch : a) {
                    const wchar_t* p = wcschr(from, ch);
                    out += p ? to[p - from] : ch;
                }
            } else if (name == L"left" || name == L"right" || name == L"bigl" || name == L"bigr" ||
                       name == L"big" || name == L"Big" || name == L"Bigl" || name == L"Bigr" ||
                       name == L"bigg" || name == L"Bigg") {
                // 次の区切り文字だけ出す（\left. は何も出さない）
                if (i < n && s[i] == L'.') i++;
            } else if (name == L"begin" || name == L"end") {
                TexArg(s, i);   // 環境名は出さない
            } else if (name == L"hat" || name == L"bar" || name == L"vec" || name == L"dot" ||
                       name == L"tilde" || name == L"overline" || name == L"underline") {
                // 飾りは結合文字で付ける（1文字のときだけ。長いときは中身だけ）
                std::wstring a = TexArg(s, i);
                wchar_t mark = name == L"hat" ? 0x0302 : name == L"vec" ? 0x20D7 :
                               name == L"dot" ? 0x0307 : name == L"tilde" ? 0x0303 : 0x0305;
                out += a;
                if (a.size() == 1) out += mark;
            } else {
                bool found = false;
                for (const TexSym& sym : kTexSyms) {
                    if (name == sym.name) {
                        // 囲む記号は中身にくっつける（\lVert x - y \rVert → ‖x - y‖）。
                        // ほかの記号のまわりの空白は、書かれたとおり残す（a \times b → a × b）
                        const bool closing = name == L"rVert" || name == L"rangle" || name == L"rceil" ||
                                             name == L"rfloor" || name == L"rvert";
                        const bool opening = name == L"lVert" || name == L"langle" || name == L"lceil" ||
                                             name == L"lfloor" || name == L"lvert";
                        if (closing) while (!out.empty() && out.back() == L' ') out.pop_back();
                        out += sym.text;
                        if (opening) while (i < n && s[i] == L' ') i++;
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    // 知らない命令は、直後の {...} も含めて元の書き方のまま残す
                    out += L"\\" + name;
                    while (i < n && s[i] == L'{') {
                        int depth = 0;
                        size_t k = i;
                        for (; k < n; ++k) {
                            if (s[k] == L'{') depth++;
                            else if (s[k] == L'}' && --depth == 0) break;
                        }
                        size_t p = 0;
                        std::wstring inner = s.substr(i + 1, std::min(k, n) - i - 1);
                        out += L"{" + TexConvert(inner, p, false) + L"}";
                        i = std::min(k + 1, n);
                    }
                }
            }
        } else if (c == L'\\' && i + 1 < n) {
            wchar_t d = s[i + 1];
            i += 2;
            if (d == L',' || d == L';' || d == L':' || d == L' ') out += L' ';
            else if (d == L'!') {}
            else if (d == L'\\') out += L"  ";   // 改行 → 空白
            else if (d == L'|') out += L"‖";
            else out += d;                       // \{ \} \% \$ \# \& \_
        } else if (c == L'^' || c == L'_') {
            i++;
            std::wstring a = TexArg(s, i);
            out += TexScript(a, c == L'^');
        } else if (c == L'&') {
            i++;
            out += L' ';
        } else if (c == L'~') {
            i++;
            out += L' ';
        } else if (c == L'\'') {
            i++;
            out += L"′";
        } else {
            out += c;
            i++;
            if (IS_HIGH_SURROGATE(c) && i < n) out += s[i++];
        }
        if (oneArg) break;
    }
    return out;
}

} // namespace

std::wstring TexToText(const std::wstring& tex) {
    size_t i = 0;
    std::wstring t = TexConvert(tex, i, false);
    // 前後の空白と、連続した空白を詰める
    std::wstring out;
    for (wchar_t c : t) {
        if (c == L' ' && (out.empty() || out.back() == L' ')) continue;
        out += c;
    }
    while (!out.empty() && out.back() == L' ') out.pop_back();
    return out;
}

// 入れ子（リンクの中の太字の中の…）の深さの上限。わざと何千重にも入れ子にした行で
// 落ちないようにするため。これより深い部分は、書かれた文字のまま出す
const int kMaxInlineDepth = 32;

static std::vector<InlineRun> ParseInlineDepth(const std::wstring& s, int depth);

std::vector<InlineRun> ParseInline(const std::wstring& s) {
    return ParseInlineDepth(s, 0);
}

// s[i] の '<' から始まる HTML のタグを読む。対応するタグなら out に中身を入れ、
// 読み終えた次の位置を返す。対応しないタグや閉じタグがないときは 0（文字のまま出す）
// タグの属性の値を読む（name="v" / name='v' / name=v）。なければ false
static bool GetHtmlAttr(const std::wstring& attrs, const wchar_t* name, std::wstring* value) {
    const size_t len = wcslen(name);
    for (size_t p = 0; p + len <= attrs.size(); ++p) {
        if (_wcsnicmp(attrs.c_str() + p, name, len) != 0) continue;
        if (p > 0 && !iswspace(attrs[p - 1])) continue;     // data-src の src などは別の属性
        size_t q = p + len;
        while (q < attrs.size() && iswspace(attrs[q])) q++;
        if (q >= attrs.size() || attrs[q] != L'=') continue;
        q++;
        while (q < attrs.size() && iswspace(attrs[q])) q++;
        if (q < attrs.size() && (attrs[q] == L'"' || attrs[q] == L'\'')) {
            size_t e = attrs.find(attrs[q], q + 1);
            if (e == std::wstring::npos) e = attrs.size();
            *value = attrs.substr(q + 1, e - q - 1);
        } else {
            size_t e = q;
            while (e < attrs.size() && !iswspace(attrs[e]) && attrs[e] != L'/') e++;
            *value = attrs.substr(q, e - q);
        }
        return true;
    }
    return false;
}

static size_t ParseHtmlTag(const std::wstring& s, size_t i, int depth, std::vector<InlineRun>* out) {
    const size_t n = s.size();
    size_t k = i + 1;
    size_t nameStart = k;
    while (k < n && k - nameStart < 10 && iswalnum(s[k]) && s[k] < 0x80) k++;
    if (k == nameStart || k >= n) return 0;
    std::wstring name = s.substr(nameStart, k - nameStart);
    for (wchar_t& ch : name) ch = (wchar_t)towlower(ch);
    if (s[k] != L'>' && s[k] != L' ' && s[k] != L'/' && s[k] != L'\t') return 0;
    size_t gt = s.find(L'>', k);
    if (gt == std::wstring::npos) return 0;

    // <br> <br/> <br />：改行
    if (name == L"br") {
        InlineRun r;
        r.brk = true;
        out->push_back(std::move(r));
        return gt + 1;
    }

    const std::wstring attrs = s.substr(k, gt - k);

    // <img src="..." alt="..." width="300">：![alt](src) と同じ画像にする。大きさの指定も使う
    if (name == L"img") {
        std::wstring src, alt, w, h;
        if (!GetHtmlAttr(attrs, L"src", &src) || Trim(src).empty()) return 0;
        src = Trim(src);
        GetHtmlAttr(attrs, L"alt", &alt);
        InlineRun r;
        r.text = L"[" + std::wstring(T(S_IMAGE)) + L": " + (alt.empty() ? src : alt) + L"]";
        r.link = true;
        r.url = src;
        r.image = true;
        r.src = src;
        r.alt = alt;
        if (GetHtmlAttr(attrs, L"width", &w)) {
            r.imgW = std::max(0, _wtoi(w.c_str()));
            r.imgPct = w.find(L'%') != std::wstring::npos;
            if (r.imgPct) r.imgW = std::min(r.imgW, 100);
        }
        if (GetHtmlAttr(attrs, L"height", &h) && h.find(L'%') == std::wstring::npos)
            r.imgH = std::max(0, _wtoi(h.c_str()));
        out->push_back(std::move(r));
        return gt + 1;
    }

    enum { K_BOLD, K_ITALIC, K_STRIKE, K_CODE, K_SUP, K_SUB, K_PLAIN, K_LINK };
    static const struct { const wchar_t* name; int kind; } kTags[] = {
        { L"b", K_BOLD }, { L"strong", K_BOLD },
        { L"i", K_ITALIC }, { L"em", K_ITALIC },
        { L"s", K_STRIKE }, { L"del", K_STRIKE }, { L"strike", K_STRIKE },
        { L"code", K_CODE }, { L"kbd", K_CODE }, { L"samp", K_CODE },
        { L"sup", K_SUP }, { L"sub", K_SUB },
        // 飾りを出せないものは、タグを外して中身だけ出す
        { L"u", K_PLAIN }, { L"ins", K_PLAIN }, { L"mark", K_PLAIN },
        { L"a", K_LINK },
        { L"span", K_PLAIN }, { L"small", K_PLAIN }, { L"big", K_PLAIN }, { L"font", K_PLAIN },
    };
    int kind = -1;
    for (const auto& t : kTags) if (name == t.name) { kind = t.kind; break; }
    if (kind < 0) return 0;

    // 閉じタグ </name> を探す（大文字・小文字は区別しない）
    size_t e = gt + 1, closeEnd = 0;
    while ((e = s.find(L"</", e)) != std::wstring::npos) {
        size_t p = e + 2;
        if (p + name.size() <= n && _wcsnicmp(s.c_str() + p, name.c_str(), name.size()) == 0) {
            p += name.size();
            while (p < n && s[p] == L' ') p++;
            if (p < n && s[p] == L'>') { closeEnd = p + 1; break; }
        }
        e += 2;
    }
    if (!closeEnd) return 0;
    std::wstring inner = s.substr(gt + 1, e - gt - 1);

    if (kind == K_CODE) {
        InlineRun r;
        r.text = inner;
        r.code = true;
        out->push_back(std::move(r));
    } else if (kind == K_SUP || kind == K_SUB) {
        // ² や ₂ にできる文字だけなら置き換え、できなければそのままの文字で出す
        std::wstring t;
        for (wchar_t ch : inner) {
            wchar_t m = kind == K_SUP ? SupOf(ch) : SubOf(ch);
            if (!m) { t.clear(); break; }
            t += m;
        }
        if (!t.empty()) {
            InlineRun r;
            r.text = t;
            out->push_back(std::move(r));
        } else {
            AppendStyled(*out, ParseInlineDepth(inner, depth + 1), 0, nullptr);
        }
    } else if (kind == K_LINK) {
        // <a href="...">：[文字](url) と同じリンク。href がなければ中身だけ出す
        std::wstring href;
        if (GetHtmlAttr(attrs, L"href", &href) && !Trim(href).empty()) {
            href = Trim(href);
            AppendStyled(*out, ParseInlineDepth(inner, depth + 1), 0, &href);
        } else {
            AppendStyled(*out, ParseInlineDepth(inner, depth + 1), 0, nullptr);
        }
    } else {
        int st = kind == K_BOLD ? ST_BOLD : kind == K_ITALIC ? ST_ITALIC :
                 kind == K_STRIKE ? ST_STRIKE : 0;
        AppendStyled(*out, ParseInlineDepth(inner, depth + 1), st, nullptr);
    }
    return closeEnd;
}

static std::vector<InlineRun> ParseInlineDepth(const std::wstring& s, int depth) {
    std::vector<InlineRun> runs;
    if (depth > kMaxInlineDepth) {
        if (!s.empty()) {
            InlineRun r;
            r.text = s;
            runs.push_back(std::move(r));
        }
        return runs;
    }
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
        if (c == L'\\' && i + 1 < n && wcschr(L"\\`*_{}[]()#+-.!|~<>$", s[i + 1])) {
            buf += s[i + 1];
            i += 2;
            continue;
        }

        // 数式 $...$ / $$...$$（記号を文字に置き換え、コードと同じ見た目で出す）
        // 金額の「$5 と $10」を数式と間違えないよう、$ の内側に空白が接していたら数式にしない
        if (c == L'$') {
            size_t open = (i + 1 < n && s[i + 1] == L'$') ? 2 : 1;
            size_t a = i + open;
            size_t e = std::wstring::npos;
            if (a < n && s[a] != L' ' && s[a] != L'$') {
                for (size_t k = a; k < n; ++k) {
                    if (s[k] == L'\\') { k++; continue; }
                    if (s[k] != L'$') continue;
                    if (open == 2 ? (k + 1 < n && s[k + 1] == L'$') :
                                    (s[k - 1] != L' ' && !(k + 1 < n && iswdigit(s[k + 1])))) {
                        e = k;
                    }
                    break;
                }
            }
            if (e != std::wstring::npos && e > a) {
                flush();
                InlineRun r;
                r.text = TexToText(s.substr(a, e - a));
                r.code = true;
                runs.push_back(std::move(r));
                i = e + open;
                continue;
            }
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
                AppendStyled(runs, ParseInlineDepth(s.substr(i + 2, j - i - 2), depth + 1), ST_STRIKE, nullptr);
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
                    AppendStyled(runs, ParseInlineDepth(s.substr(i + 2, j - i - 2), depth + 1), ST_BOLD, nullptr);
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
                    AppendStyled(runs, ParseInlineDepth(s.substr(i + 1, j - i - 1), depth + 1), ST_ITALIC, nullptr);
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
                        r.text = L"[" + std::wstring(T(S_IMAGE)) + L": " + (label.empty() ? url : label) + L"]";
                        r.link = true;
                        r.url = url;
                        r.image = true;
                        r.src = url;
                        r.alt = label;
                        runs.push_back(std::move(r));
                    } else {
                        AppendStyled(runs, ParseInlineDepth(label, depth + 1), 0, &url);
                    }
                    i = cp + 1;
                    continue;
                }
            }
        }

        // HTML のタグ：<br> と、文字の飾りのタグだけ。知らないタグは文字のまま出す
        if (c == L'<') {
            std::vector<InlineRun> tagRuns;
            size_t used = ParseHtmlTag(s, i, depth, &tagRuns);
            if (used) {
                flush();
                for (auto& r : tagRuns) runs.push_back(std::move(r));
                i = used;
                continue;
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

// 表の1行をセルに分ける。両端の | は省略可。\| と `...` の中の | は区切りにしない
static std::vector<std::wstring> SplitTableRow(const std::wstring& line) {
    std::wstring s = Trim(line);
    if (!s.empty() && s[0] == L'|') s.erase(0, 1);
    if (!s.empty() && s.back() == L'|' && !(s.size() >= 2 && s[s.size() - 2] == L'\\'))
        s.pop_back();
    std::vector<std::wstring> cells;
    std::wstring cur;
    bool inCode = false;
    for (size_t i = 0; i < s.size(); ++i) {
        wchar_t c = s[i];
        if (c == L'\\' && i + 1 < s.size() && s[i + 1] == L'|') {
            cur += L'|';
            i++;
        } else if (c == L'`') {
            inCode = !inCode;
            cur += c;
        } else if (c == L'|' && !inCode) {
            cells.push_back(Trim(cur));
            cur.clear();
        } else {
            cur += c;
        }
    }
    cells.push_back(Trim(cur));
    return cells;
}

// 区切り行（|---|:---:|---:|）なら列ごとの寄せを返す
static bool ParseTableDelimiter(const std::wstring& line, std::vector<int>* aligns) {
    if (line.find(L'-') == std::wstring::npos) return false;
    if (line.find(L'|') == std::wstring::npos && line.find(L':') == std::wstring::npos)
        return false;
    aligns->clear();
    for (const std::wstring& c : SplitTableRow(line)) {
        if (c.empty()) return false;
        bool l = c.front() == L':', r = c.back() == L':';
        size_t a = l ? 1 : 0, e = c.size() - (r ? 1 : 0);
        if (a >= e) return false;
        for (size_t k = a; k < e; ++k) if (c[k] != L'-') return false;
        aligns->push_back(l && r ? 1 : (r ? 2 : 0));
    }
    return true;
}

// ```math のコードブロックは、$$ … $$ と同じく数式として扱う（GitHub と同じ）。
// 記号を文字に置き換えて表示し、コピーボタンでは元の TeX を写す
static void FinishMathFence(Block& code) {
    std::wstring lang = code.lang.substr(0, code.lang.find_first_of(L" \t{"));
    if (_wcsicmp(lang.c_str(), L"math") != 0) return;
    code.copyText.clear();
    for (std::wstring& line : code.codeLines) {
        if (!code.copyText.empty()) code.copyText += L"\r\n";
        code.copyText += line;
        line = TexToText(Trim(line));
    }
}

// <p align="center"> などで開いた箱
struct HtmlBox {
    std::wstring name;   // p / div / center / h1〜h6
    int align = 0;       // 0 指定なし / 1 中央 / 2 右（left は 0 と同じ）
    int heading = 0;     // h1〜h6 なら 1〜6
};

// タグ名が箱のタグ（p div center h1〜h6）か
static bool IsHtmlBoxName(const std::wstring& name, int* heading) {
    *heading = 0;
    if (name == L"p" || name == L"div" || name == L"center") return true;
    if (name.size() == 2 && name[0] == L'h' && name[1] >= L'1' && name[1] <= L'6') {
        *heading = name[1] - L'0';
        return true;
    }
    return false;
}

// s[i] の '<' から始まるタグを読む。名前（小文字）と属性の部分を返し、次の位置を返す（0 は読めない）
static size_t ReadTag(const std::wstring& s, size_t i, bool* closing, std::wstring* name, std::wstring* attrs) {
    const size_t n = s.size();
    if (i >= n || s[i] != L'<') return 0;
    size_t k = i + 1;
    *closing = k < n && s[k] == L'/';
    if (*closing) k++;
    size_t a = k;
    while (k < n && k - a < 10 && s[k] < 0x80 && iswalnum(s[k])) k++;
    if (k == a || k >= n) return 0;
    if (s[k] != L'>' && s[k] != L' ' && s[k] != L'\t' && s[k] != L'/') return 0;
    size_t gt = s.find(L'>', k);
    if (gt == std::wstring::npos) return 0;
    *name = s.substr(a, k - a);
    for (wchar_t& ch : *name) ch = (wchar_t)towlower(ch);
    *attrs = s.substr(k, gt - k);
    return gt + 1;
}

// align="center" / align=right などを読む
static int ReadAlignAttr(const std::wstring& attrs) {
    std::wstring a = attrs;
    for (wchar_t& ch : a) ch = (wchar_t)towlower(ch);
    size_t p = a.find(L"align");
    if (p == std::wstring::npos) return 0;
    p += 5;
    while (p < a.size() && (a[p] == L' ' || a[p] == L'=' || a[p] == L'"' || a[p] == L'\'')) p++;
    if (a.compare(p, 6, L"center") == 0 || a.compare(p, 6, L"middle") == 0) return 1;
    if (a.compare(p, 5, L"right") == 0) return 2;
    return 0;
}

// 行の頭の開きタグ（<p align="center"> など）を外して箱を積み、行の終わりの閉じタグ（</p> など）を外す。
// 閉じタグで外れる箱の数を *closes に返す（積んだ箱から取り除くのは呼び出し側）。
// 箱のタグを1つでも外したら true
static bool StripHtmlBoxTags(std::wstring& content, std::vector<HtmlBox>* stack, int* closes) {
    bool changed = false;
    *closes = 0;
    // 頭の開きタグ・閉じタグ
    for (;;) {
        std::wstring s = Trim(content);
        bool closing;
        std::wstring name, attrs;
        size_t e = ReadTag(s, 0, &closing, &name, &attrs);
        int h;
        if (!e || !IsHtmlBoxName(name, &h)) break;
        if (closing) {
            // 行の頭の閉じタグ（</div> だけの行など）。そのあとの文字は箱の外なので、すぐに外す
            for (int k = (int)stack->size() - 1; k >= 0; --k) {
                if ((*stack)[k].name == name) { stack->resize(k); break; }
            }
        } else if (stack->size() < 64) {
            HtmlBox hb;
            hb.name = name;
            hb.align = name == L"center" ? 1 : ReadAlignAttr(attrs);
            hb.heading = h;
            stack->push_back(hb);
        }
        content = s.substr(e);
        changed = true;
    }
    // 終わりの閉じタグ（<p align="center">文章</p> の </p>）
    for (;;) {
        std::wstring s = Trim(content);
        if (s.empty() || s.back() != L'>') break;
        size_t lt = s.rfind(L"</");
        if (lt == std::wstring::npos) break;
        bool closing;
        std::wstring name, attrs;
        size_t e = ReadTag(s, lt, &closing, &name, &attrs);
        int h;
        if (e != s.size() || !closing || !IsHtmlBoxName(name, &h)) break;
        for (int k = (int)stack->size() - 1 - *closes; k >= 0; --k) {
            if ((*stack)[k].name == name) { *closes = (int)stack->size() - k; break; }
        }
        content = s.substr(0, lt);
        changed = true;
    }
    return changed;
}

std::vector<Block> ParseMarkdown(const std::wstring& text, std::vector<DetailsInfo>* detailsOut) {
    std::vector<Block> blocks;
    std::vector<std::wstring> lines = SplitLines(text);

    bool inCode = false;
    wchar_t fenceCh = 0;
    size_t fenceLen = 0;
    bool inComment = false;
    bool inMath = false;
    Block code, math;

    auto pushBlank = [&]() {
        if (!blocks.empty() && blocks.back().type != BlockType::Blank) {
            Block b;
            b.type = BlockType::Blank;
            blocks.push_back(b);
        }
    };

    // <p align="center"> や <div align="right"> の中にいる間は、その寄せを段落と見出しに付ける。
    // 1行前に作ったブロックへ、その行の時点の寄せをあとから付ける（途中の continue が多いため）
    std::vector<HtmlBox> htmlStack;
    size_t alignedUpTo = 0;
    int lineAlign = 0;
    // <details>：開いている <details> の番号を積む。寄せと同じく、1行前に作ったブロックへあとから付ける
    std::vector<DetailsInfo> details;
    std::vector<int> detStack;
    int lineDet = -1;
    auto applyAlign = [&]() {
        for (size_t k = alignedUpTo; k < blocks.size(); ++k) {
            if (blocks[k].type == BlockType::Paragraph || blocks[k].type == BlockType::Heading)
                blocks[k].align = lineAlign;
            if (blocks[k].summary < 0) blocks[k].det = lineDet;
        }
        alignedUpTo = blocks.size();
    };

    for (size_t li = 0; li < lines.size(); ++li) {
        applyAlign();
        const std::wstring& raw = lines[li];
        std::wstring line = TrimRight(raw);
        size_t col = 0;
        size_t lead = LeadingIndent(line, &col);
        std::wstring content = line.substr(lead);
        // 閉じ忘れた <p> と <h1>〜<h6> は空行で終わりにする（GitHub と同じ）。<div> は </div> まで続く
        if (!inCode && !inComment && !inMath && content.empty()) {
            while (!htmlStack.empty() && (htmlStack.back().name == L"p" || htmlStack.back().heading))
                htmlStack.pop_back();
        }
        lineAlign = 0;
        for (const HtmlBox& hb : htmlStack) if (hb.align) lineAlign = hb.align;
        lineDet = detStack.empty() ? -1 : detStack.back();

        // <details> / <summary>…</summary> / </details>（行の頭に書かれたもの）
        if (!inCode && !inComment && !inMath && col < 4 && !content.empty() && content[0] == L'<') {
            bool used = false;
            for (;;) {
                std::wstring t = Trim(content);
                bool closing;
                std::wstring name, attrs;
                size_t e = ReadTag(t, 0, &closing, &name, &attrs);
                if (!e) break;
                if (name == L"details" && closing) {
                    if (!detStack.empty()) detStack.pop_back();
                } else if (name == L"details" && details.size() < 10000) {
                    DetailsInfo di;
                    di.parent = detStack.empty() ? -1 : detStack.back();
                    std::wstring low = attrs;
                    for (wchar_t& ch : low) ch = (wchar_t)towlower(ch);
                    di.open = low.find(L"open") != std::wstring::npos;
                    // 見出しの行。<summary> がなければ GitHub と同じく "Details" と出す
                    Block sb;
                    sb.type = BlockType::Paragraph;
                    sb.summary = (int)details.size();
                    sb.det = di.parent;
                    sb.align = lineAlign;
                    InlineRun r;
                    r.text = L"Details";
                    sb.runs.push_back(r);
                    applyAlign();
                    blocks.push_back(std::move(sb));
                    alignedUpTo = blocks.size();
                    detStack.push_back((int)details.size());
                    details.push_back(di);
                } else if (name == L"summary" && !closing && !detStack.empty() &&
                           !blocks.empty() && blocks.back().summary == detStack.back()) {
                    // <summary>文字</summary>。閉じタグがなければ行の終わりまでを見出しにする
                    std::wstring rest = t.substr(e);
                    size_t lt = rest.find(L"</summary>");
                    if (lt == std::wstring::npos) lt = rest.find(L"</SUMMARY>");
                    std::wstring label = Trim(lt == std::wstring::npos ? rest : rest.substr(0, lt));
                    if (!label.empty()) blocks.back().runs = ParseInline(label);
                    content = lt == std::wstring::npos ? L"" : rest.substr(lt + 10);
                    used = true;
                    continue;
                } else {
                    break;
                }
                content = t.substr(e);
                used = true;
            }
            if (used) {
                lineDet = detStack.empty() ? -1 : detStack.back();
                if (Trim(content).empty()) continue;
                content = Trim(content);
            }
        }

        // <p> <div> <center> <h1>〜<h6> のタグ（行の頭の開きタグと、行の終わりの閉じタグ）
        if (!inCode && !inComment && !inMath && col < 4 && !content.empty() && content[0] == L'<') {
            int closes = 0;
            if (StripHtmlBoxTags(content, &htmlStack, &closes)) {
                lineAlign = 0;
                int hLevel = 0;
                for (const HtmlBox& hb : htmlStack) {
                    if (hb.align) lineAlign = hb.align;
                    if (hb.heading) hLevel = hb.heading;
                }
                // 閉じタグで外れた箱の寄せと見出しは、この行にはまだ効かせる
                for (int k = 0; k < closes; ++k) {
                    const HtmlBox& hb = htmlStack[htmlStack.size() - 1 - k];
                    if (hb.align) lineAlign = hb.align;
                    if (hb.heading) hLevel = hb.heading;
                }
                htmlStack.resize(htmlStack.size() - closes);
                if (Trim(content).empty()) continue;
                if (hLevel) content = std::wstring(hLevel, L'#') + L" " + Trim(content);
            }
        }

        // フェンス付きコードブロックの中
        if (inCode) {
            size_t k = 0;
            while (k < content.size() && content[k] == fenceCh) k++;
            if (k >= fenceLen && Trim(content.substr(k)).empty()) {
                inCode = false;
                FinishMathFence(code);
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

        // 数式ブロック $$ ... $$（1行でも複数行でもよい）。コードブロックと同じ枠で出す
        if (inMath || content.rfind(L"$$", 0) == 0) {
            std::wstring body = inMath ? content : content.substr(2);
            size_t close = body.find(L"$$");
            if (!inMath && close != std::wstring::npos && Trim(body.substr(close + 2)).size() > 0) {
                // $$a$$ のあとに文章が続く行は段落として扱う（下の段落処理へ）
            } else {
                if (!inMath) {
                    math = Block();
                    math.type = BlockType::CodeBlock;
                    math.lang = L"math";
                    inMath = true;
                }
                std::wstring part = close == std::wstring::npos ? body : body.substr(0, close);
                if (!Trim(part).empty()) {
                    if (!math.copyText.empty()) math.copyText += L"\r\n";
                    math.copyText += Trim(part);
                    math.codeLines.push_back(TexToText(Trim(part)));
                }
                if (close != std::wstring::npos) {
                    inMath = false;
                    if (math.codeLines.empty()) math.codeLines.push_back(L"");
                    blocks.push_back(std::move(math));
                }
                continue;
            }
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

        // 表（| で区切った行の次に |---|:---:| の区切り行）
        if (col < 4 && content.find(L'|') != std::wstring::npos && li + 1 < lines.size()) {
            std::vector<std::wstring> head = SplitTableRow(content);
            std::vector<int> aligns;
            if (ParseTableDelimiter(Trim(lines[li + 1]), &aligns) && aligns.size() == head.size()) {
                Block b;
                b.type = BlockType::Table;
                b.aligns = aligns;
                auto addRow = [&](std::vector<std::wstring> cells) {
                    cells.resize(aligns.size());   // 足りないセルは空、多いセルは捨てる
                    std::vector<std::vector<InlineRun>> row;
                    for (auto& c : cells) row.push_back(ParseInline(c));
                    b.rows.push_back(std::move(row));
                };
                addRow(head);
                li++;
                // 続く行：空行か、| を含まない行で終わる
                while (li + 1 < lines.size()) {
                    std::wstring next = Trim(lines[li + 1]);
                    if (next.empty() || next.find(L'|') == std::wstring::npos) break;
                    addRow(SplitTableRow(next));
                    li++;
                }
                blocks.push_back(std::move(b));
                continue;
            }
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

    applyAlign();
    if (detailsOut) *detailsOut = std::move(details);

    if (inCode) {   // 閉じられていないフェンス
        FinishMathFence(code);
        blocks.push_back(std::move(code));
    }
    if (inMath && !math.codeLines.empty()) blocks.push_back(std::move(math));

    while (!blocks.empty() && blocks.back().type == BlockType::Blank) blocks.pop_back();
    return blocks;
}
