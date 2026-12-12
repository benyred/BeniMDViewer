// 文書（タブ1枚分）のレイアウトと描画
#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include "markdown.h"

// ウィンドウごとのフォント一式（DPI と拡大率に合わせて作る）
struct Fonts {
    int dpi = 96;
    int basePx = 16;
    int gen = 0;            // 作り直すたびに変わる番号（レイアウトの作り直し判定用）
    HFONT normal = nullptr, bold = nullptr, italic = nullptr, boldItalic = nullptr;
    HFONT code = nullptr;     // コードの英数字（Consolas）
    HFONT codeJa = nullptr;   // コード中の日本語（BIZ UDゴシック など）
    HFONT ui = nullptr;
    HFONT heading[6] = {};
    mutable std::vector<std::pair<HFONT, HFONT>> latin;   // Latin() の作成済み（元 → 英字用）

    Fonts() = default;
    Fonts(const Fonts&) = delete;
    Fonts& operator=(const Fonts&) = delete;
    ~Fonts() { Destroy(); }

    std::wstring face;      // 本文の書体（空なら Windows の UI と同じ書体）
    std::wstring codeFace;  // コードの書体（空なら Consolas）
    // face が空なら Windows の UI の書体を使う
    void Create(int dpi, int basePx, const std::wstring& face = L"", const std::wstring& codeFace = L"");
    void Destroy();
    // base と同じ大きさ・太さの英字用フォント（Segoe UI）。日本語の書体は \ を ¥ の形で描くので、
    // 本文の \ だけはこれで描く。作ったものは覚えておき、Destroy で消す
    HFONT Latin(HFONT base) const;
    int S(int v) const { return MulDiv(v, dpi, 96); }
    HFONT Get(bool b, bool i) const {
        return b ? (i ? boldItalic : bold) : (i ? italic : normal);
    }
};

std::wstring FullPath(const std::wstring& p);
std::wstring PercentDecode(const std::wstring& s);   // %E3%81%82 のような URL エンコードを戻す

enum class LineKind { Text, Code, CodePad, HRule, ThinRule, TableRow, Image };

enum ItemFlags : unsigned {
    IF_CODE = 1, IF_LINK = 2, IF_STRIKE = 4, IF_MUTED = 8, IF_PREFIX = 16,
    IF_TASK = 32,      // タスクのチェックボックス（文字は描かず図形で描く。text はコピー用）
    IF_CHECKED = 64,   // チェック済み（<details> の印なら開いている）
    IF_DETAILS = 128   // <details> の開閉の印（文字は描かずアイコンを描く）
};

struct LayoutItem {
    int x = 0, w = 0;
    int pad = 0;     // 塊の左端から文字の左端まで（インラインコードの余白）
    int dy = 0;      // 行の上端から文字の上端まで
    int asc = 0;     // フォントのアセント
    int h = 0;       // フォントの高さ
    std::wstring text;
    HFONT font = nullptr;
    unsigned flags = 0;
    int link = -1;   // Document::links の添字
    bool spaceBefore = false;  // 元の文章で直前に空白があったか（コピー時に復元）
    int cell = -1;   // 表の行なら列の番号（コピー時にタブで区切る）
    unsigned char syn = 0;   // コードブロックの色分け（syntax.h の SynClass。0 はふつうの文字色）
};

struct LayoutLine {
    int y = 0, h = 0;
    LineKind kind = LineKind::Text;
    int x0 = 0, x1 = 0;   // 背景や罫線の左右
    int quoteX = -1;      // 引用の縦線の位置
    int box = -1;            // コードブロックの行なら Document::codeBoxes の添字
    bool softWrap = false;   // 折り返しで続いている行（コピー時に改行しない）
    bool gapBefore = false;  // 直前に空行があった（コピー時に空行を入れる）
    std::vector<LayoutItem> items;
    // 表の行（LineKind::TableRow）：1行を1つの LayoutLine にまとめ、セル内の折り返しは item.dy で表す
    std::vector<int> colX;   // 列の境目（列数 + 1 個）
    bool header = false;     // 見出し行
    int tableRow = 0;        // 表の何行目か（0 が見出し、1 からが本文の行）
    std::vector<int> cellDy; // 列ごとに、文字を下げた量（見出しの上下中央そろえ。item.dy に含まれている）
    int CellDy(int cell) const {
        return (cell >= 0 && cell < (int)cellDy.size()) ? cellDy[cell] : 0;
    }
    int subH = 0;            // セル内の1行の高さ（外部画像の枠の行では、行の上端からアイコンの上端まで）
    int padY = 0;            // セルの上の余白
    // 画像の行（LineKind::Image）：x0〜x1 と y〜y+h が画像（または外部画像の枠）の範囲
    int image = -1;          // Document::images の添字
    int link = -1;           // クリックで開く Document::links の添字（なければ -1）
};

// 文書に出てくる画像1つ分
struct DocImage {
    enum State { Shown, External, Missing };
    std::wstring src;        // md に書かれたままのパス・URL
    std::wstring file;       // パソコン内のファイルなら絶対パス（ネットの画像は空）
    State state = External;  // 表示する／外部画像の枠（ネット・読めない形式）／見つからない
    int w = 0, h = 0;        // 画像のピクセル数
    std::vector<unsigned int> px;   // 白い背景に重ねた BGRA
    FILETIME mtime{};        // 読み込んだときの更新日時（書き換えたら読み直す）
};

// コードブロック1つ分の情報（座標は文書の上端基準）
struct CodeBox {
    int x0 = 0, x1 = 0, y0 = 0, y1 = 0;
    int contentW = 0;       // 中身の幅（左右の余白込み）
    int scrollX = 0;        // 横スクロール量
    RECT copyBtn{};         // コピーボタン
    RECT track{};           // 横スクロールバーの溝（スクロール不要なら空）
    std::wstring text;      // コピー用の元テキスト
    int ViewW() const { return x1 - x0; }
    int MaxScroll() const { return contentW > ViewW() ? contentW - ViewW() : 0; }
    bool Scrollable() const { return MaxScroll() > 0; }
};

// 文書中の文字位置（行・塊・文字）
struct TextPos {
    int line = 0, item = 0, ch = 0;
    bool operator<(const TextPos& o) const {
        if (line != o.line) return line < o.line;
        if (item != o.item) return item < o.item;
        return ch < o.ch;
    }
    bool operator==(const TextPos& o) const {
        return line == o.line && item == o.item && ch == o.ch;
    }
};

class Document {
public:
    std::wstring path;
    std::wstring title;
    std::vector<Block> blocks;
    std::vector<std::wstring> links;
    std::vector<LayoutLine> lines;
    std::vector<CodeBox> codeBoxes;
    std::vector<DocImage> images;   // 文書に出てくる画像（同じ src は1つにまとめる）
    std::vector<DetailsInfo> details;   // <details>（open は今開いているか）
    std::vector<int> detLine;           // <details> の見出しの行（lines の添字。表示していなければ -1）
    struct DetBox { int det = -1; int x0 = 0, x1 = 0, y0 = 0, y1 = 0; bool open = false; };
    std::vector<DetBox> detBoxes;       // <details> の枠（文書座標。外側から順）
    // <details> の中身が表示されているか（自分と外側がすべて開いている）
    bool DetailsShown(int det) const;
    // <details> を開く・閉じる。スクロール位置はそのままにして組み直す
    void SetDetailsOpen(int det, bool open);
    // 開閉用のリンク（links に入れる、URL ではない印）なら、その <details> の番号。違えば -1
    static int DetailsOfLink(const std::wstring& url);
    // 今の一致が閉じた <details> の中なら、それを開いて true（呼んだあと組み直す）
    bool OpenFindDetails();
    int hoverBox = -1;     // マウスが乗っているコードブロック（コピーボタンを出す）
    int copiedBox = -1;     // 「コピーしました」を表示中のコードブロック
    int contentHeight = 0;
    int scrollY = 0;
    FILETIME mtime{};
    int zoomPx = 0;   // このタブだけの文字の大きさ（Ctrl+ホイール。0 ならふだんの大きさ。保存しない）
    bool wrapCode = false;   // コードの長い行を折り返す（印刷用。画面では横スクロール）
    std::vector<std::wstring> headingIds;   // 見出しのページ内リンク名（文書の順）
    std::vector<int> headingY;              // 見出しの上端（文書座標）。レイアウトのたびに作り直す
    // ページ内リンク（# の後ろ）に当たる見出しの y。見つからなければ -1
    int AnchorY(const std::wstring& id) const;

    bool Load(const std::wstring& path);
    bool Reload();
    // ファイルの更新日時が、読み込んだときから変わっているか（消えた・読めない場合は false）
    bool ChangedOnDisk() const;
    void InvalidateLayout() { layoutWidth_ = -1; }
    // 幅かフォントが変わっていればレイアウトし直す。作り直したら true
    bool EnsureLayout(HDC hdc, const Fonts& f, int width);
    void Paint(HDC hdc, const Fonts& f, int width, int height) const;

    // ---- 選択 ----
    bool hasSel = false;
    TextPos selAnchor, selCaret;
    bool HasSelection() const { return hasSel && !(selAnchor == selCaret); }
    void ClearSelection() { hasSel = false; }
    // 表示座標（文書の上端からの y）を文字位置に変換
    bool HitTest(HDC hdc, int x, int docY, TextPos* out) const;
    int LinkAt(int x, int docY) const;     // その位置のリンク番号（なければ -1）
    void SelectAll();
    void SelectWordAt(const TextPos& p);
    std::wstring SelectedText() const;

    // ---- 検索（Ctrl+F） ----
    // e は最後の文字の次。det >= 0 は閉じた <details> の中の一致（見出しの行の位置に置く）
    struct FindMatch { TextPos s, e; int det = -1; };
    std::wstring findQuery;               // 空なら検索していない
    std::vector<FindMatch> findMatches;   // 文書の順に並ぶ
    int findCur = -1;                     // 今の一致（強く強調する）
    // 検索語を変える。今の一致は、表示中の位置（scrollY）以降で最初のもの
    void SetFind(const std::wstring& query);
    void ClearFind() { findQuery.clear(); findMatches.clear(); findCur = -1; }
    void StepFind(int dir);               // 次 (+1) / 前 (-1)。端まで行ったら反対の端へ
    // 今の一致が見えるようにする。コードブロックは横スクロールも合わせる。
    // 望ましい scrollY を返す（見えていれば今のまま）
    int RevealFind(HDC hdc, int viewH);
    void SelectCurrentFind();             // 今の一致を選択状態にする（検索を閉じたとき用）

    // ---- コードブロック ----
    int CodeBoxAt(int x, int docY) const;          // その位置のブロック番号（なければ -1）
    RECT ThumbRect(int box) const;                 // 横スクロールバーのつまみ（文書座標）
    bool ScrollCodeBox(int box, int newScrollX);   // 変化したら true
    void LoadImages();   // blocks に出てくる画像を読む（テーマで背景色が変わったときも呼ぶ）

private:
    int XOf(HDC hdc, const TextPos& p) const;
    int LineAtY(int docY) const;
    int layoutWidth_ = -1;
    bool keepScroll_ = false;   // 次の組み直しでスクロール位置を比例で動かさない
    int layoutGen_ = -1;
    void Build(HDC hdc, const Fonts& f, int width);
    int ImageIndex(const std::wstring& src) const;      // images の添字（なければ -1）
    void RunFind();   // findQuery で findMatches を作り直す（findCur は範囲内に収める）
    void PaintRange(HDC hdc, const Fonts& f, int li, int top, const TextPos& s, const TextPos& e,
                    bool fill) const;
};
