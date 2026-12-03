// Markdown の読み込みと解析（ブロック・インライン）
#pragma once
#include <string>
#include <vector>

enum class BlockType {
    Heading, Paragraph, CodeBlock, BulletItem, OrderedItem, Quote, HRule, Blank
};

struct InlineRun {
    std::wstring text;
    bool bold = false;
    bool italic = false;
    bool code = false;
    bool strike = false;
    bool link = false;
    std::wstring url;
};

struct Block {
    BlockType type = BlockType::Paragraph;
    int level = 0;                       // 見出しレベル (1-6)
    int indentLevel = 0;                 // リストの入れ子の深さ
    std::wstring marker;                 // 番号付きリストの "1." やタスクの ☐/☑
    std::wstring lang;                   // コードブロックの言語名
    std::vector<InlineRun> runs;         // インライン要素（コードブロック以外）
    std::vector<std::wstring> codeLines; // コードブロックの各行
};

// ファイルを UTF-16 文字列として読む（UTF-8 / BOM 付き / UTF-16 / Shift_JIS を判別）
std::wstring ReadTextFile(const std::wstring& path, bool* ok);

std::vector<Block> ParseMarkdown(const std::wstring& text);
std::vector<InlineRun> ParseInline(const std::wstring& line);
