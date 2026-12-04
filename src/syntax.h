// コードブロックの色分け（14種類：Python・PHP・SQL・PowerShell・cmd・HTML・XML・CSS・
// C/C++/C#/Java・JavaScript/TypeScript・JSON・Bash・YAML・diff）
// 言語は ```python のような書き出しの最初の語で決まる。知らない言語は色を付けない。
#pragma once
#include <string>
#include <vector>

// 色の種類（theme.h の Colors::syn の添字）
enum SynClass : unsigned char {
    SC_PLAIN = 0,
    SC_KEYWORD,    // if・for・SELECT など
    SC_STRING,     // "文字列"
    SC_COMMENT,    // コメント
    SC_NUMBER,     // 数値・true / false / null
    SC_FUNC,       // 関数名・HTML の属性・CSS のプロパティ・JSON / YAML のキー
    SC_TYPE,       // 型・PowerShell の -Parameter
    SC_VAR,        // $変数・%変数%
    SC_META,       // #include・@デコレータ・<?php・diff の @@
    SC_TAG,        // HTML / XML のタグ名・CSS のセレクタ
    SC_ADD,        // diff の追加行
    SC_DEL,        // diff の削除行
    SC_COUNT
};

// 書き出しの言葉（"python" や "ps1 title=..."）から言語の番号を返す。色を付けないなら -1
int SyntaxLang(const std::wstring& info);

// ブロック全体を色分けする。lines はタブを空白に直したあとの各行。
// out[i][j] が lines[i] の j 文字目の色（SynClass）
void Highlight(int lang, const std::vector<std::wstring>& lines,
               std::vector<std::vector<unsigned char>>& out);
