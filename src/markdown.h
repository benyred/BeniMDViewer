// Markdown の読み込みと解析（ブロック・インライン）
#pragma once
#include <string>
#include <vector>

enum class BlockType {
    Heading, Paragraph, CodeBlock, BulletItem, OrderedItem, Quote, HRule, Blank, Table
};

struct InlineRun {
    std::wstring text;
    bool bold = false;
    bool italic = false;
    bool code = false;
    bool strike = false;
    bool link = false;
    bool brk = false;      // <br> の改行（text は空）
    std::wstring url;
    // 画像 ![alt](src)。text は表などで文字として出すときの "[画像: alt]"。
    // url は、リンクで囲まれていればそのリンク先、そうでなければ src と同じ
    bool image = false;
    std::wstring src, alt;
    // <img width height> で指定された大きさ（0 は指定なし）。imgPct なら imgW は本文の幅の %
    int imgW = 0, imgH = 0;
    bool imgPct = false;
};

struct Block {
    BlockType type = BlockType::Paragraph;
    int level = 0;                       // 見出しレベル (1-6)
    int indentLevel = 0;                 // リストの入れ子の深さ
    int align = 0;                       // <p align> などの寄せ（0 左 / 1 中央 / 2 右）
    int det = -1;                        // 中にいる <details> の番号（いちばん内側。外なら -1）
    int summary = -1;                    // <details> の見出し（<summary>）の行なら、その <details> の番号
    std::wstring marker;                 // 番号付きリストの "1." やタスクの ☐/☑
    std::wstring lang;                   // コードブロックの言語名
    std::vector<InlineRun> runs;         // インライン要素（コードブロック以外）
    std::vector<std::wstring> codeLines; // コードブロックの各行
    std::wstring copyText;               // コピーボタンで写す文字（数式ブロックは元の TeX）
    // 表：rows[0] が見出し行。各セルはインライン要素の並び
    std::vector<std::vector<std::vector<InlineRun>>> rows;
    std::vector<int> aligns;             // 列ごとの寄せ（0 左 / 1 中央 / 2 右）
};

// ファイルを UTF-16 文字列として読む（UTF-8 / BOM 付き / UTF-16 / Shift_JIS を判別）
std::wstring ReadTextFile(const std::wstring& path, bool* ok);

// <details> 1つ分
struct DetailsInfo {
    int parent = -1;     // 外側の <details> の番号（なければ -1）
    bool open = false;   // <details open> なら最初から開いている
};

std::vector<Block> ParseMarkdown(const std::wstring& text, std::vector<DetailsInfo>* details = nullptr);
std::vector<InlineRun> ParseInline(const std::wstring& line);
// 数式（TeX）を読みやすい文字に置き換える（\alpha → α、x^2 → x² など）
std::wstring TexToText(const std::wstring& tex);
