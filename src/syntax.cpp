// コードブロックの色分け
// 多くの言語は共通の処理（Generic）で、言語ごとの違いは LangDef の表で表す。
// HTML / XML・CSS・JSON・YAML・cmd・diff は書き方が違うので専用の処理を持つ。
// 正確な構文解析はしない。よく見る書き方がそれらしく色分けされれば十分、という割り切り。
#include "syntax.h"
#include <cwchar>
#include <cwctype>
#include <unordered_set>

namespace {

enum LangId {
    L_PY, L_PHP, L_SQL, L_PS, L_CMD, L_HTML, L_XML, L_CSS, L_C, L_JS, L_JSON, L_BASH, L_YAML, L_DIFF,
    L_COUNT
};

enum Flags : unsigned {
    F_NOCASE    = 1,     // キーワードの大文字小文字を区別しない
    F_DOLLAR    = 2,     // $変数
    F_AT_META   = 4,     // @デコレータ・@アノテーション
    F_PREPROC   = 8,     // 行頭の # はプリプロセッサ（C 系）
    F_TRIPLE    = 16,    // """ と ''' の複数行の文字列（Python）
    F_HASH_WORD = 32,    // # は語の頭のときだけコメント（a#b はコメントにしない）
    F_PS        = 64,    // PowerShell：-eq などの演算子・-Parameter・Verb-Noun・[型]
};

struct LangDef {
    const wchar_t* names;        // ``` のあとに書く名前（空白区切り）
    const wchar_t* line1;        // 1行コメント
    const wchar_t* line2;
    const wchar_t* blockOpen;    // 複数行コメント
    const wchar_t* blockClose;
    const wchar_t* quotes;       // 文字列の引用符
    const wchar_t* multiQuotes;  // 行をまたげる引用符
    wchar_t escape;              // 文字列の中のエスケープ文字（なければ 0）
    unsigned flags;
    const wchar_t* keywords;
    const wchar_t* types;
    const wchar_t* consts;       // true / false / null など（数値の色）
};

const LangDef kLangs[L_COUNT] = {
    // Python
    { L"python py python3 py3 gyp", L"#", nullptr, nullptr, nullptr, L"\"'", L"", L'\\',
      F_AT_META | F_TRIPLE,
      L"and as assert async await break class continue def del elif else except finally for from "
      L"global if import in is lambda nonlocal not or pass raise return try while with yield match case",
      L"int float str bool list dict set tuple bytes object type range Exception self cls",
      L"True False None" },
    // PHP
    { L"php php3 php4 php5 php7 php8", L"//", L"#", L"/*", L"*/", L"\"'", L"\"'", L'\\',
      F_NOCASE | F_DOLLAR,
      L"abstract and array as break callable case catch class clone const continue declare default do "
      L"echo else elseif empty enddeclare endfor endforeach endif endswitch endwhile enum extends final "
      L"finally fn for foreach function global goto if implements include include_once instanceof "
      L"insteadof interface isset list match namespace new or print private protected public readonly "
      L"require require_once return static switch throw trait try unset use var while xor yield",
      L"int float string bool void mixed object iterable self parent never",
      L"true false null" },
    // SQL
    { L"sql mysql postgresql postgres psql pgsql plsql tsql mssql sqlite sqlite3 oracle", L"--",
      nullptr, L"/*", L"*/", L"'\"`", L"'", 0,
      F_NOCASE,
      L"select from where and or not insert into values update set delete create table alter drop "
      L"index view as join inner left right full outer cross on group by order having limit offset "
      L"distinct union all case when then else end is like ilike in between exists primary key "
      L"foreign references default constraint unique check asc desc begin commit rollback "
      L"transaction with recursive returning if replace truncate database schema grant revoke "
      L"procedure function trigger declare return top fetch next rows only over partition add column "
      L"rename to using cascade auto_increment identity go exec execute",
      L"int integer bigint smallint tinyint decimal numeric float real double precision varchar char "
      L"text nvarchar nchar date datetime datetime2 timestamp timestamptz time interval boolean bool "
      L"blob bytea serial bigserial uuid json jsonb money bit",
      L"null true false" },
    // PowerShell
    { L"powershell ps ps1 psm1 psd1 pwsh posh", L"#", nullptr, L"<#", L"#>", L"\"'", L"\"'", L'`',
      F_NOCASE | F_DOLLAR | F_HASH_WORD | F_PS,
      L"begin break catch class continue data define do dynamicparam else elseif end enum exit filter "
      L"finally for foreach from function hidden if in param process return static switch throw trap "
      L"try until using var while workflow",
      L"",
      L"$true $false $null" },
    // cmd（専用の処理）
    { L"cmd bat batch dos winbatch", nullptr, nullptr, nullptr, nullptr, L"\"", L"", 0, F_NOCASE,
      L"if else goto call exit for in do not exist defined errorlevel equ neq lss leq gtr geq "
      L"setlocal endlocal enabledelayedexpansion enableextensions off on nul",
      // コマンド（関数の色）
      L"echo set pause cd chdir pushd popd start shift cls title color copy xcopy robocopy move del "
      L"erase mkdir md rmdir rd ren rename type dir where findstr find choice timeout mklink attrib "
      L"tasklist taskkill ping ipconfig powershell winget",
      L"" },
    // HTML（専用の処理）
    { L"html htm xhtml", nullptr, nullptr, nullptr, nullptr, L"", L"", 0, 0, L"", L"", L"" },
    // XML（専用の処理）
    { L"xml svg xaml xsl xslt rss atom plist csproj vbproj props targets resx", nullptr, nullptr,
      nullptr, nullptr, L"", L"", 0, 0, L"", L"", L"" },
    // CSS（専用の処理）
    { L"css scss less", nullptr, nullptr, nullptr, nullptr, L"", L"", 0, 0,
      L"!important", L"", L"" },
    // C / C++ / C# / Java
    { L"c cpp c++ cc cxx h hpp hxx hh cs csharp c# java arduino ino objc objective-c", L"//", nullptr,
      L"/*", L"*/", L"\"'", L"", L'\\',
      F_PREPROC | F_AT_META,
      L"if else for while do switch case default break continue return goto try catch throw finally "
      L"new delete this class struct union enum namespace using public private protected virtual "
      L"override static const constexpr consteval constinit extern inline friend operator template "
      L"typename typedef sizeof alignof decltype static_cast dynamic_cast reinterpret_cast const_cast "
      L"noexcept explicit mutable volatile register import package extends implements interface "
      L"abstract final synchronized throws instanceof super var ref readonly sealed async "
      L"await yield foreach is as partial checked unchecked fixed unsafe "
      L"delegate co_await co_return co_yield concept requires",
      L"void int char short long float double bool unsigned signed size_t ptrdiff_t wchar_t char8_t "
      L"char16_t char32_t auto string String object Object byte boolean decimal uint ulong ushort "
      L"sbyte dynamic std uint8_t uint16_t uint32_t uint64_t int8_t int16_t int32_t int64_t "
      L"Integer Long Double Float Boolean Character List ArrayList Map HashMap vector map",
      L"true false null nullptr NULL" },
    // JavaScript / TypeScript
    { L"js javascript jsx mjs cjs ts typescript tsx mts cts node", L"//", nullptr, L"/*", L"*/",
      L"\"'`", L"`", L'\\',
      F_AT_META,
      L"break case catch class const continue debugger default delete do else export extends finally "
      L"for function if import in instanceof let new return super switch this throw try typeof var "
      L"void while with yield async await of static get set from as interface type enum implements "
      L"private protected public readonly declare namespace abstract keyof satisfies",
      L"string number boolean any unknown never object symbol bigint Array Promise Map Set Record "
      L"Partial Date Error",
      L"true false null undefined NaN Infinity" },
    // JSON（専用の処理）
    { L"json jsonc json5 geojson webmanifest", nullptr, nullptr, nullptr, nullptr, L"", L"", 0, 0,
      L"", L"", L"true false null" },
    // Bash
    { L"bash sh shell zsh ksh shellscript", L"#", nullptr, nullptr, nullptr, L"\"'", L"\"'", L'\\',
      F_DOLLAR | F_HASH_WORD,
      L"if then else elif fi case esac for while until do done in function return exit break "
      L"continue local export readonly declare unset shift source alias select time",
      L"",
      L"true false" },
    // YAML（専用の処理）
    { L"yaml yml", nullptr, nullptr, nullptr, nullptr, L"", L"", 0, 0, L"", L"",
      L"true false null yes no on off ~ True False Null TRUE FALSE NULL Yes No" },
    // diff（専用の処理）
    { L"diff patch udiff", nullptr, nullptr, nullptr, nullptr, L"", L"", 0, 0, L"", L"", L"" },
};

// ---- 語の表（初めて使うときに作る）----
struct WordSets {
    bool ready = false;
    std::unordered_set<std::wstring> kw, ty, cs;
};
WordSets g_sets[L_COUNT];

std::wstring Lower(std::wstring s) {
    for (wchar_t& c : s) c = (wchar_t)towlower(c);
    return s;
}

void Split(const wchar_t* list, bool lower, std::unordered_set<std::wstring>& out) {
    if (!list) return;
    const wchar_t* p = list;
    while (*p) {
        while (*p == L' ') ++p;
        const wchar_t* b = p;
        while (*p && *p != L' ') ++p;
        if (p > b) {
            std::wstring w(b, p - b);
            out.insert(lower ? Lower(w) : w);
        }
    }
}

const WordSets& Sets(int lang) {
    WordSets& s = g_sets[lang];
    if (!s.ready) {
        bool lower = (kLangs[lang].flags & F_NOCASE) != 0;
        Split(kLangs[lang].keywords, lower, s.kw);
        Split(kLangs[lang].types, lower, s.ty);
        Split(kLangs[lang].consts, lower, s.cs);
        s.ready = true;
    }
    return s;
}

// ---- 文字の種類 ----
bool IsIdStart(wchar_t c) { return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || c == L'_'; }
bool IsDigit(wchar_t c) { return c >= L'0' && c <= L'9'; }
bool IsId(wchar_t c) { return IsIdStart(c) || IsDigit(c); }
bool IsSpace(wchar_t c) { return c == L' ' || c == L'\t'; }

bool StartsAt(const wchar_t* s, int n, int i, const wchar_t* t) {
    if (!t) return false;
    int k = 0;
    for (; t[k]; ++k)
        if (i + k >= n || s[i + k] != t[k]) return false;
    return k > 0;
}
bool StartsAtNoCase(const wchar_t* s, int n, int i, const wchar_t* t) {
    int k = 0;
    for (; t[k]; ++k)
        if (i + k >= n || towlower(s[i + k]) != t[k]) return false;
    return k > 0;
}
int Find(const wchar_t* s, int n, int from, const wchar_t* t) {
    for (int i = from; i < n; ++i)
        if (StartsAt(s, n, i, t)) return i;
    return -1;
}

void Mark(unsigned char* out, int b, int e, SynClass c) {
    for (int i = b; i < e; ++i) out[i] = (unsigned char)c;
}

// 数値の終わり（0x1F・1.5e-3・100px などをまとめて1つに）
int NumberEnd(const wchar_t* s, int n, int i) {
    int j = i;
    while (j < n) {
        wchar_t c = s[j];
        if (IsId(c) || c == L'.') {
            ++j;
        } else if ((c == L'+' || c == L'-') && j > i && (s[j - 1] == L'e' || s[j - 1] == L'E') &&
                   !(s[i] == L'0' && i + 1 < n && (s[i + 1] == L'x' || s[i + 1] == L'X'))) {
            ++j;
        } else {
            break;
        }
    }
    return j;
}

// ======================================================================
// 共通の処理（Python・PHP・SQL・PowerShell・C 系・JS・Bash）
// ======================================================================
struct GState {
    int mode = 0;          // 0 ふつう / 1 複数行コメント / 2 文字列
    wchar_t quote = 0;
    bool triple = false;
    bool multi = false;    // 行をまたげる文字列か
    int decl = 0;          // 直前が def / function（1）・class など（2）なら、次の名前に色を付ける
};

const wchar_t* const kPsOps =
    L" eq ne gt ge lt le like notlike match notmatch contains notcontains in notin replace and or "
    L"not xor is isnot as band bor bxor bnot split join f shl shr ceq cne cgt clt ieq ine "
    L"clike cmatch creplace ";

void Generic(int lang, const wchar_t* s, int n, unsigned char* out, GState& st) {
    const LangDef& d = kLangs[lang];
    const WordSets& ws = Sets(lang);
    const bool nocase = (d.flags & F_NOCASE) != 0;
    int i = 0;
    while (i < n) {
        if (st.mode == 1) {   // 複数行コメントの中
            int p = Find(s, n, i, d.blockClose);
            int e = p < 0 ? n : p + (int)wcslen(d.blockClose);
            Mark(out, i, e, SC_COMMENT);
            i = e;
            if (p >= 0) st.mode = 0;
            continue;
        }
        if (st.mode == 2) {   // 文字列の中
            int j = i;
            int e = -1;
            while (j < n) {
                if (d.escape && s[j] == d.escape) { j += 2; continue; }
                if (s[j] == st.quote) {
                    if (!st.triple) { e = j + 1; break; }
                    if (j + 2 < n && s[j + 1] == st.quote && s[j + 2] == st.quote) { e = j + 3; break; }
                }
                ++j;
            }
            const bool closed = e >= 0;
            if (!closed) e = n;
            Mark(out, i, e, SC_STRING);
            // "..." の中の $変数（Bash・PowerShell・PHP）
            if ((d.flags & F_DOLLAR) && st.quote == L'"') {
                for (int k = i; k < e; ++k) {
                    if (s[k] != L'$' || k + 1 >= e) continue;
                    int m = k + 1;
                    if (s[m] == L'{') {
                        while (m < e && s[m] != L'}') ++m;
                        if (m < e) ++m;
                    } else {
                        while (m < e && (IsId(s[m]) ||
                                         (s[m] == L':' && (d.flags & F_PS) && m + 1 < e && IsIdStart(s[m + 1]))))
                            ++m;
                    }
                    if (m > k + 1 && (s[k + 1] == L'{' || IsIdStart(s[k + 1]))) {
                        Mark(out, k, m, SC_VAR);
                        k = m - 1;
                    }
                }
            }
            i = e;
            if (closed) st.mode = 0;
            continue;
        }

        const wchar_t c = s[i];
        const bool wordStart = i == 0 || !IsId(s[i - 1]);

        // 複数行コメント
        if (d.blockOpen && StartsAt(s, n, i, d.blockOpen)) {
            int len = (int)wcslen(d.blockOpen);
            Mark(out, i, i + len, SC_COMMENT);
            i += len;
            st.mode = 1;
            continue;
        }
        // 1行コメント
        bool lineCmt = StartsAt(s, n, i, d.line1) || StartsAt(s, n, i, d.line2);
        if (lineCmt && c == L'#' && (d.flags & F_HASH_WORD) && i > 0 && !IsSpace(s[i - 1]) &&
            s[i - 1] != L';' && s[i - 1] != L'(')
            lineCmt = false;
        if (lineCmt && c == L'#' && (d.flags & F_PREPROC)) lineCmt = false;
        if (lineCmt) {
            Mark(out, i, n, SC_COMMENT);
            return;
        }
        // プリプロセッサ（行頭の #）
        if (c == L'#' && (d.flags & F_PREPROC)) {
            bool head = true;
            for (int k = 0; k < i; ++k) if (!IsSpace(s[k])) { head = false; break; }
            if (head) {
                int e = Find(s, n, i, L"//");
                int b2 = Find(s, n, i, L"/*");
                if (e < 0 || (b2 >= 0 && b2 < e)) e = b2;
                if (e < 0) e = n;
                // #include の <...> と "..." は文字列の色
                Mark(out, i, e, SC_META);
                for (int k = i; k < e; ++k) {
                    if (s[k] == L'<' || s[k] == L'"') {
                        wchar_t close = s[k] == L'<' ? L'>' : L'"';
                        int m = k + 1;
                        while (m < e && s[m] != close) ++m;
                        if (m < e) { Mark(out, k, m + 1, SC_STRING); k = m; }
                    }
                }
                i = e;
                continue;
            }
        }
        // 文字列
        if (d.quotes && wcschr(d.quotes, c) && c) {
            st.triple = (d.flags & F_TRIPLE) && i + 2 < n && s[i + 1] == c && s[i + 2] == c;
            st.quote = c;
            st.multi = st.triple || (d.multiQuotes && wcschr(d.multiQuotes, c));
            int len = st.triple ? 3 : 1;
            Mark(out, i, i + len, SC_STRING);
            i += len;
            st.mode = 2;
            st.decl = 0;
            continue;
        }
        // $変数
        if (c == L'$' && (d.flags & F_DOLLAR) && i + 1 < n) {
            int j = i + 1;
            if (s[j] == L'{') {
                while (j < n && s[j] != L'}') ++j;
                if (j < n) ++j;
            } else if (IsIdStart(s[j])) {
                while (j < n && (IsId(s[j]) ||
                                 (s[j] == L':' && (d.flags & F_PS) && j + 1 < n && IsIdStart(s[j + 1]))))
                    ++j;
            } else if (wcschr(L"@?#$!*-0123456789_", s[j]) && s[j]) {
                ++j;
            }
            if (j > i + 1) {
                std::wstring w(s + i, j - i);
                if (nocase) w = Lower(w);
                Mark(out, i, j, ws.cs.count(w) ? SC_NUMBER : SC_VAR);
                i = j;
                continue;
            }
        }
        // @デコレータ
        if (c == L'@' && (d.flags & F_AT_META) && i + 1 < n && IsIdStart(s[i + 1])) {
            int j = i + 1;
            while (j < n && (IsId(s[j]) || s[j] == L'.')) ++j;
            Mark(out, i, j, SC_META);
            i = j;
            continue;
        }
        // 数値
        if (wordStart && (IsDigit(c) || (c == L'.' && i + 1 < n && IsDigit(s[i + 1])))) {
            int j = NumberEnd(s, n, i);
            Mark(out, i, j, SC_NUMBER);
            i = j;
            continue;
        }
        // PowerShell の -eq（演算子）と -Path（パラメータ）
        if (c == L'-' && (d.flags & F_PS) && wordStart && i + 1 < n && IsIdStart(s[i + 1])) {
            int j = i + 1;
            while (j < n && IsId(s[j])) ++j;
            std::wstring w = L" " + Lower(std::wstring(s + i + 1, j - i - 1)) + L" ";
            Mark(out, i, j, wcsstr(kPsOps, w.c_str()) ? SC_KEYWORD : SC_TYPE);
            i = j;
            continue;
        }
        // PowerShell の [型]
        if (c == L'[' && (d.flags & F_PS) && i + 1 < n && IsIdStart(s[i + 1]) &&
            (i == 0 || !(IsId(s[i - 1]) || s[i - 1] == L']' || s[i - 1] == L')'))) {
            int j = i + 1;
            while (j < n && (IsId(s[j]) || s[j] == L'.')) ++j;
            if (j < n && (s[j] == L']' || s[j] == L'[')) {
                Mark(out, i + 1, j, SC_TYPE);
                i = j;
                continue;
            }
        }
        // 名前
        if (IsIdStart(c)) {
            int j = i;
            while (j < n && IsId(s[j])) ++j;
            bool cmdlet = false;
            // PowerShell の Get-ChildItem のような名前
            if ((d.flags & F_PS) && j + 1 < n && s[j] == L'-' && IsIdStart(s[j + 1]) &&
                iswupper(s[i])) {
                ++j;
                while (j < n && IsId(s[j])) ++j;
                cmdlet = true;
            }
            std::wstring w(s + i, j - i);
            if (nocase) w = Lower(w);
            SynClass cls = SC_PLAIN;
            int nextDecl = 0;
            if (cmdlet) {
                cls = SC_FUNC;
            } else if (ws.kw.count(w)) {
                cls = SC_KEYWORD;
                if (w == L"def" || w == L"function" || w == L"fn" || w == L"func") nextDecl = 1;
                else if (w == L"class" || w == L"struct" || w == L"interface" || w == L"enum" ||
                         w == L"trait" || w == L"record" || w == L"namespace") nextDecl = 2;
            } else if (ws.cs.count(w)) {
                cls = SC_NUMBER;
            } else if (ws.ty.count(w)) {
                cls = SC_TYPE;
            } else if (st.decl == 1) {
                cls = SC_FUNC;
            } else if (st.decl == 2) {
                cls = SC_TYPE;
            } else if (j < n && s[j] == L'(') {
                cls = SC_FUNC;
            }
            Mark(out, i, j, cls);
            st.decl = nextDecl;
            i = j;
            continue;
        }
        if (!IsSpace(c)) st.decl = 0;
        ++i;
    }
    // 行をまたげない文字列は、行の終わりで閉じる
    if (st.mode == 2 && !st.multi) st.mode = 0;
}

// ======================================================================
// CSS
// ======================================================================
struct CState {
    bool comment = false;
    wchar_t quote = 0;
    int depth = 0;       // { } の深さ
    bool value = false;  // プロパティの値の中（: の後ろ）
};

void Css(const wchar_t* s, int n, unsigned char* out, CState& st) {
    int i = 0;
    while (i < n) {
        if (st.comment) {
            int p = Find(s, n, i, L"*/");
            int e = p < 0 ? n : p + 2;
            Mark(out, i, e, SC_COMMENT);
            i = e;
            if (p >= 0) st.comment = false;
            continue;
        }
        if (st.quote) {
            int j = i;
            while (j < n && s[j] != st.quote) j += (s[j] == L'\\') ? 2 : 1;
            int e = j < n ? j + 1 : n;
            Mark(out, i, e, SC_STRING);
            i = e;
            if (j < n) st.quote = 0;
            continue;
        }
        wchar_t c = s[i];
        if (StartsAt(s, n, i, L"/*")) { Mark(out, i, i + 2, SC_COMMENT); i += 2; st.comment = true; continue; }
        if (c == L'"' || c == L'\'') { Mark(out, i, i + 1, SC_STRING); st.quote = c; ++i; continue; }
        if (c == L'{') { st.depth++; st.value = false; ++i; continue; }
        if (c == L'}') { if (st.depth > 0) st.depth--; st.value = false; ++i; continue; }
        if (c == L';') { st.value = false; ++i; continue; }
        if (c == L'@' && i + 1 < n && IsIdStart(s[i + 1])) {
            int j = i + 1;
            while (j < n && (IsId(s[j]) || s[j] == L'-')) ++j;
            Mark(out, i, j, SC_META);
            i = j;
            continue;
        }
        if (st.depth == 0 || !st.value) {
            if (IsSpace(c) || c == L',') { ++i; continue; }
            if (st.depth > 0 && (IsIdStart(c) || c == L'-')) {
                // プロパティ名か、入れ子のセレクタか（: が続けばプロパティ）
                int j = i;
                while (j < n && (IsId(s[j]) || s[j] == L'-')) ++j;
                int k = j;
                while (k < n && IsSpace(s[k])) ++k;
                if (k < n && s[k] == L':' && !(k + 1 < n && IsIdStart(s[k + 1]) && Find(s, n, k, L"{") >= 0)) {
                    Mark(out, i, j, SC_FUNC);
                    st.value = true;
                    i = k + 1;
                    continue;
                }
            }
            // セレクタ（{ ・ , ・ 空白 まで）
            int j = i;
            while (j < n && !IsSpace(s[j]) && s[j] != L'{' && s[j] != L',' && s[j] != L'}' &&
                   !StartsAt(s, n, j, L"/*"))
                ++j;
            if (j == i) j = i + 1;
            Mark(out, i, j, SC_TAG);
            i = j;
            continue;
        }
        // 値の中
        if (c == L'#' && i + 1 < n && iswxdigit(s[i + 1])) {
            int j = i + 1;
            while (j < n && IsId(s[j])) ++j;
            Mark(out, i, j, SC_NUMBER);
            i = j;
            continue;
        }
        bool prevId = i > 0 && (IsId(s[i - 1]) || s[i - 1] == L'-');
        if (!prevId && (IsDigit(c) || ((c == L'.' || c == L'-') && i + 1 < n && IsDigit(s[i + 1])))) {
            int j = i + 1;
            while (j < n && (IsId(s[j]) || s[j] == L'.' || s[j] == L'%')) ++j;
            Mark(out, i, j, SC_NUMBER);
            i = j;
            continue;
        }
        if (c == L'!' && StartsAtNoCase(s, n, i, L"!important")) {
            Mark(out, i, i + 10, SC_KEYWORD);
            i += 10;
            continue;
        }
        if (IsIdStart(c) || c == L'-') {
            int j = i;
            while (j < n && (IsId(s[j]) || s[j] == L'-')) ++j;
            if (j < n && s[j] == L'(') Mark(out, i, j, SC_FUNC);
            i = j;
            continue;
        }
        ++i;
    }
}

// ======================================================================
// HTML / XML（<script> と <style> の中は JavaScript と CSS で色分け）
// ======================================================================
struct HState {
    int mode = 0;          // 0 本文 / 1 タグの中 / 2 コメント / 3 <script> の中 / 4 <style> の中
    wchar_t quote = 0;     // タグの中の属性の値（行をまたぐこともある）
    std::wstring tag;      // 今のタグ名（小文字）
    bool closing = false;  // </ で始まったタグ
    GState js;
    CState css;
};

void Html(bool xml, const wchar_t* s, int n, unsigned char* out, HState& st) {
    int i = 0;
    while (i < n) {
        if (st.mode == 2) {
            int p = Find(s, n, i, L"-->");
            int e = p < 0 ? n : p + 3;
            Mark(out, i, e, SC_COMMENT);
            i = e;
            if (p >= 0) st.mode = 0;
            continue;
        }
        if (st.mode == 3 || st.mode == 4) {
            const wchar_t* endTag = st.mode == 3 ? L"</script" : L"</style";
            int p = -1;
            for (int k = i; k < n; ++k)
                if (StartsAtNoCase(s, n, k, endTag)) { p = k; break; }
            int e = p < 0 ? n : p;
            if (e > i) {
                if (st.mode == 3) Generic(L_JS, s + i, e - i, out + i, st.js);
                else Css(s + i, e - i, out + i, st.css);
            }
            i = e;
            if (p >= 0) st.mode = 0;
            continue;
        }
        if (st.mode == 1) {   // タグの中
            if (st.quote) {
                int j = i;
                while (j < n && s[j] != st.quote) ++j;
                int e = j < n ? j + 1 : n;
                Mark(out, i, e, SC_STRING);
                i = e;
                if (j < n) st.quote = 0;
                continue;
            }
            wchar_t c = s[i];
            if (c == L'"' || c == L'\'') { Mark(out, i, i + 1, SC_STRING); st.quote = c; ++i; continue; }
            if (c == L'>' || (c == L'/' && i + 1 < n && s[i + 1] == L'>')) {
                bool selfClose = c == L'/';
                i += selfClose ? 2 : 1;
                st.mode = 0;
                if (!xml && !st.closing && !selfClose) {
                    if (st.tag == L"script") { st.mode = 3; st.js = GState(); }
                    else if (st.tag == L"style") { st.mode = 4; st.css = CState(); }
                }
                continue;
            }
            if (c == L'?' && i + 1 < n && s[i + 1] == L'>') {
                Mark(out, i, i + 2, SC_META);
                i += 2;
                st.mode = 0;
                continue;
            }
            if (IsIdStart(c) || c == L':' || c == L'@') {   // 属性名
                int j = i;
                while (j < n && (IsId(s[j]) || s[j] == L'-' || s[j] == L':' || s[j] == L'.' || s[j] == L'@'))
                    ++j;
                Mark(out, i, j, SC_FUNC);
                i = j;
                continue;
            }
            ++i;
            continue;
        }
        // 本文
        wchar_t c = s[i];
        if (StartsAt(s, n, i, L"<!--")) {
            Mark(out, i, i + 4, SC_COMMENT);
            i += 4;
            st.mode = 2;
            continue;
        }
        if (c == L'<' && i + 1 < n && (s[i + 1] == L'!' || s[i + 1] == L'?')) {
            // <!DOCTYPE html> と <?xml ...?>
            int j = i + 2;
            while (j < n && IsId(s[j])) ++j;
            Mark(out, i, j, SC_META);
            i = j;
            st.mode = 1;
            st.tag.clear();
            st.closing = true;   // 中身の切り替えはしない
            continue;
        }
        if (c == L'<' && i + 1 < n && (IsIdStart(s[i + 1]) || s[i + 1] == L'/')) {
            int j = i + 1;
            st.closing = s[j] == L'/';
            if (st.closing) ++j;
            int b = j;
            while (j < n && (IsId(s[j]) || s[j] == L'-' || s[j] == L':' || s[j] == L'.')) ++j;
            if (j > b) {
                Mark(out, b, j, SC_TAG);
                st.tag = Lower(std::wstring(s + b, j - b));
                st.mode = 1;
                i = j;
                continue;
            }
        }
        if (c == L'&') {   // &amp; &#123;
            int j = i + 1;
            while (j < n && (IsId(s[j]) || s[j] == L'#')) ++j;
            if (j < n && s[j] == L';' && j > i + 1) {
                Mark(out, i, j + 1, SC_NUMBER);
                i = j + 1;
                continue;
            }
        }
        ++i;
    }
}

// ======================================================================
// JSON
// ======================================================================
void Json(const wchar_t* s, int n, unsigned char* out, bool& blockCmt) {
    const WordSets& ws = Sets(L_JSON);
    int i = 0;
    while (i < n) {
        if (blockCmt) {
            int p = Find(s, n, i, L"*/");
            int e = p < 0 ? n : p + 2;
            Mark(out, i, e, SC_COMMENT);
            i = e;
            if (p >= 0) blockCmt = false;
            continue;
        }
        wchar_t c = s[i];
        if (StartsAt(s, n, i, L"//")) { Mark(out, i, n, SC_COMMENT); return; }
        if (StartsAt(s, n, i, L"/*")) { Mark(out, i, i + 2, SC_COMMENT); i += 2; blockCmt = true; continue; }
        if (c == L'"' || c == L'\'') {
            int j = i + 1;
            while (j < n && s[j] != c) j += (s[j] == L'\\') ? 2 : 1;
            int e = j < n ? j + 1 : n;
            int k = e;
            while (k < n && IsSpace(s[k])) ++k;
            Mark(out, i, e, (k < n && s[k] == L':') ? SC_FUNC : SC_STRING);   // キーは関数の色
            i = e;
            continue;
        }
        if (IsDigit(c) || (c == L'-' && i + 1 < n && IsDigit(s[i + 1]))) {
            int j = NumberEnd(s, n, i + 1);
            Mark(out, i, j, SC_NUMBER);
            i = j;
            continue;
        }
        if (IsIdStart(c)) {
            int j = i;
            while (j < n && IsId(s[j])) ++j;
            int k = j;
            while (k < n && IsSpace(s[k])) ++k;
            std::wstring w(s + i, j - i);
            if (ws.cs.count(w)) Mark(out, i, j, SC_NUMBER);
            else if (k < n && s[k] == L':') Mark(out, i, j, SC_FUNC);   // JSON5 の引用符なしのキー
            i = j;
            continue;
        }
        ++i;
    }
}

// ======================================================================
// YAML
// ======================================================================
struct YState {
    int blockIndent = -1;   // | や > の後ろの複数行の文字列：この字下げより深い行は文字列
};

int Indent(const wchar_t* s, int n) {
    int i = 0;
    while (i < n && IsSpace(s[i])) ++i;
    return i;
}

// 値（: の後ろ、- の後ろ）を色分けする
void YamlValue(const wchar_t* s, int n, int i, unsigned char* out, YState& st, int lineIndent) {
    const WordSets& ws = Sets(L_YAML);
    while (i < n && IsSpace(s[i])) ++i;
    if (i >= n) return;
    wchar_t c = s[i];
    if (c == L'#') { Mark(out, i, n, SC_COMMENT); return; }
    if (c == L'"' || c == L'\'') {
        int j = i + 1;
        while (j < n && s[j] != c) j += (c == L'"' && s[j] == L'\\') ? 2 : 1;
        int e = j < n ? j + 1 : n;
        Mark(out, i, e, SC_STRING);
        int k = Find(s, n, e, L" #");
        if (k >= 0) Mark(out, k + 1, n, SC_COMMENT);
        return;
    }
    if (c == L'|' || c == L'>') {
        Mark(out, i, n, SC_META);
        st.blockIndent = lineIndent;
        return;
    }
    if (c == L'&' || c == L'*' || c == L'!') {
        int j = i + 1;
        while (j < n && !IsSpace(s[j])) ++j;
        Mark(out, i, j, c == L'!' ? SC_TYPE : SC_VAR);
        YamlValue(s, n, j, out, st, lineIndent);
        return;
    }
    if (c == L'[' || c == L'{') return;   // 1行の配列・表はそのまま
    int e = Find(s, n, i, L" #");
    int end = e < 0 ? n : e;
    int t = end;
    while (t > i && IsSpace(s[t - 1])) --t;
    std::wstring w(s + i, t - i);
    bool num = !w.empty();
    for (wchar_t ch : w)
        if (!(IsDigit(ch) || ch == L'.' || ch == L'-' || ch == L'+' || ch == L'e' || ch == L'E' ||
              ch == L'_' || ch == L'x'))
            num = false;
    if (num && IsDigit(w.back()) ) Mark(out, i, t, SC_NUMBER);
    else if (ws.cs.count(w)) Mark(out, i, t, SC_NUMBER);
    else Mark(out, i, t, SC_STRING);
    if (e >= 0) Mark(out, e + 1, n, SC_COMMENT);
}

void Yaml(const wchar_t* s, int n, unsigned char* out, YState& st) {
    int ind = Indent(s, n);
    if (st.blockIndent >= 0) {
        if (ind >= n || ind > st.blockIndent) {   // 空行か、深く字下げされた行は文字列の続き
            Mark(out, ind, n, SC_STRING);
            return;
        }
        st.blockIndent = -1;
    }
    if (ind >= n) return;
    if (s[ind] == L'#') { Mark(out, ind, n, SC_COMMENT); return; }
    if (StartsAt(s, n, ind, L"---") || StartsAt(s, n, ind, L"...")) { Mark(out, ind, n, SC_META); return; }
    int i = ind;
    // - の並び
    while (i < n && s[i] == L'-' && (i + 1 == n || IsSpace(s[i + 1]))) {
        i += 1;
        while (i < n && IsSpace(s[i])) ++i;
    }
    if (i >= n) return;
    // キー
    int keyEnd = -1;
    if (s[i] == L'"' || s[i] == L'\'') {
        int j = i + 1;
        while (j < n && s[j] != s[i]) ++j;
        if (j + 1 < n && s[j + 1] == L':' && (j + 2 == n || IsSpace(s[j + 2]))) keyEnd = j + 1;
    } else {
        for (int j = i; j < n; ++j) {
            if (s[j] == L'#' && j > i && IsSpace(s[j - 1])) break;
            if (s[j] == L':' && (j + 1 == n || IsSpace(s[j + 1]))) { keyEnd = j; break; }
        }
    }
    if (keyEnd >= 0) {
        Mark(out, i, keyEnd, SC_FUNC);
        YamlValue(s, n, keyEnd + 1, out, st, ind);
    } else {
        YamlValue(s, n, i, out, st, ind);
    }
}

// ======================================================================
// cmd（バッチファイル）
// ======================================================================
void Cmd(const wchar_t* s, int n, unsigned char* out) {
    const WordSets& ws = Sets(L_CMD);
    int i = Indent(s, n);
    if (i < n && s[i] == L'@') { Mark(out, i, i + 1, SC_META); ++i; }
    if (StartsAt(s, n, i, L"::")) { Mark(out, i, n, SC_COMMENT); return; }
    if (StartsAtNoCase(s, n, i, L"rem") && (i + 3 == n || IsSpace(s[i + 3]))) {
        Mark(out, i, n, SC_COMMENT);
        return;
    }
    if (i < n && s[i] == L':') {   // ラベル
        int j = i + 1;
        while (j < n && !IsSpace(s[j])) ++j;
        Mark(out, i, j, SC_META);
        i = j;
    }
    while (i < n) {
        wchar_t c = s[i];
        if (c == L'"') {
            int j = i + 1;
            while (j < n && s[j] != L'"') ++j;
            int e = j < n ? j + 1 : n;
            Mark(out, i, e, SC_STRING);
            // 文字列の中の %変数% は変数の色にする
            for (int k = i + 1; k < e; ++k) {
                if (s[k] != L'%') continue;
                int m = k + 1;
                while (m < e && s[m] != L'%' && s[m] != L'"') ++m;
                if (m < e && s[m] == L'%' && m > k + 1) { Mark(out, k, m + 1, SC_VAR); k = m; }
            }
            i = e;
            continue;
        }
        if (c == L'%') {
            int j = i + 1;
            if (j < n && s[j] == L'%' && j + 1 < n && IsIdStart(s[j + 1])) {        // %%i
                Mark(out, i, j + 2, SC_VAR); i = j + 2; continue;
            }
            if (j < n && s[j] == L'~') {                                           // %~dp0
                while (j < n && (IsId(s[j]) || s[j] == L'~')) ++j;
                Mark(out, i, j, SC_VAR); i = j; continue;
            }
            if (j < n && (IsDigit(s[j]) || s[j] == L'*')) {                         // %1 %*
                Mark(out, i, j + 1, SC_VAR); i = j + 1; continue;
            }
            int k = j;
            while (k < n && s[k] != L'%' && !IsSpace(s[k])) ++k;
            if (k < n && s[k] == L'%' && k > j) { Mark(out, i, k + 1, SC_VAR); i = k + 1; continue; }
            ++i;
            continue;
        }
        if (c == L'!' && i + 1 < n && IsIdStart(s[i + 1])) {   // !変数!（遅延展開）
            int k = i + 1;
            while (k < n && (IsId(s[k]) || s[k] == L':' || s[k] == L'~')) ++k;
            if (k < n && s[k] == L'!') { Mark(out, i, k + 1, SC_VAR); i = k + 1; continue; }
        }
        if (IsDigit(c) && (i == 0 || !IsId(s[i - 1]))) {
            int j = i;
            while (j < n && IsDigit(s[j])) ++j;
            if (j == n || !IsId(s[j])) Mark(out, i, j, SC_NUMBER);
            i = j;
            continue;
        }
        if (IsIdStart(c)) {
            int j = i;
            while (j < n && (IsId(s[j]) || s[j] == L'.')) ++j;
            std::wstring w = Lower(std::wstring(s + i, j - i));
            std::wstring cmd = w;   // robocopy.exe も robocopy と同じに扱う
            if (cmd.size() > 4 && cmd.compare(cmd.size() - 4, 4, L".exe") == 0) cmd.resize(cmd.size() - 4);
            if (ws.kw.count(w)) Mark(out, i, j, SC_KEYWORD);
            else if (ws.ty.count(cmd)) Mark(out, i, j, SC_FUNC);
            i = j;
            continue;
        }
        ++i;
    }
}

// ======================================================================
// diff
// ======================================================================
void Diff(const wchar_t* s, int n, unsigned char* out) {
    if (n == 0) return;
    if (StartsAt(s, n, 0, L"+++") || StartsAt(s, n, 0, L"---") || StartsAt(s, n, 0, L"@@") ||
        StartsAt(s, n, 0, L"diff ") || StartsAt(s, n, 0, L"index ")) {
        Mark(out, 0, n, SC_META);
    } else if (s[0] == L'+' || s[0] == L'>') {
        Mark(out, 0, n, SC_ADD);
    } else if (s[0] == L'-' || s[0] == L'<') {
        Mark(out, 0, n, SC_DEL);
    }
}

} // namespace

int SyntaxLang(const std::wstring& info) {
    size_t b = 0;
    while (b < info.size() && (info[b] == L' ' || info[b] == L'{' || info[b] == L'.')) ++b;
    size_t e = b;
    while (e < info.size() && info[e] != L' ' && info[e] != L'\t' && info[e] != L'{' &&
           info[e] != L'}' && info[e] != L',')
        ++e;
    if (e == b) return -1;
    std::wstring w = L" " + Lower(info.substr(b, e - b)) + L" ";
    for (int i = 0; i < L_COUNT; ++i) {
        std::wstring names = L" " + std::wstring(kLangs[i].names) + L" ";
        if (names.find(w) != std::wstring::npos) return i;
    }
    return -1;
}

void Highlight(int lang, const std::vector<std::wstring>& lines,
               std::vector<std::vector<unsigned char>>& out) {
    out.assign(lines.size(), {});
    for (size_t k = 0; k < lines.size(); ++k) out[k].assign(lines[k].size(), SC_PLAIN);
    if (lang < 0 || lang >= L_COUNT) return;

    GState gs;
    HState hs;
    CState cs;
    YState ys;
    bool jsonCmt = false;
    for (size_t k = 0; k < lines.size(); ++k) {
        const wchar_t* s = lines[k].c_str();
        int n = (int)lines[k].size();
        unsigned char* o = out[k].data();
        switch (lang) {
        case L_HTML: Html(false, s, n, o, hs); break;
        case L_XML:  Html(true, s, n, o, hs); break;
        case L_CSS:  Css(s, n, o, cs); break;
        case L_JSON: Json(s, n, o, jsonCmt); break;
        case L_YAML: Yaml(s, n, o, ys); break;
        case L_CMD:  Cmd(s, n, o); break;
        case L_DIFF: Diff(s, n, o); break;
        default:
            Generic(lang, s, n, o, gs);
            break;
        }
    }
}
