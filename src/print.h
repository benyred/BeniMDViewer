// 印刷（Windows 標準の印刷画面。Microsoft Print to PDF を選べば PDF も作れる）
#pragma once
#include <windows.h>
#include <string>

class Document;

// doc を印刷する。色はいつもライト（カラーかモノクロかは印刷画面で選ぶ。Windows 11 の新しい
// 印刷画面はアプリが渡した色の設定を使わないので、モノクロの初期値は付けない。ユーザー決定）。
// コードの長い行は折り返し、各ページの下にファイル名とページ番号を入れる。
// bodyFace / codeFace / fontPx は設定の書体と大きさ（タブごとの拡大は使わない）。
// 印刷のあいだだけ色をライトにするので、終わったら theme と accent の色に戻す
void PrintDocument(HWND owner, const Document& doc, int fontPx, const std::wstring& bodyFace,
                   const std::wstring& codeFace, int theme, COLORREF accent);

// 印刷画面を出さずに、プリンターの DC に first〜last ページを印刷する（PrintDocument の中身。
// 動作確認にも使う）。outputFile は DOCINFO の出力先（普段は nullptr）。成功したら true。
// プリンターでない DC（画像）なら、DC の大きさを用紙とみなして描くだけ（1ページずつ呼ぶ）。
// pageCount があれば全体のページ数を入れる
bool PrintToDC(HDC dc, const Document& doc, int fontPx, const std::wstring& bodyFace,
               const std::wstring& codeFace, int theme, COLORREF accent, int first, int last,
               const wchar_t* outputFile, int* pageCount = nullptr);
