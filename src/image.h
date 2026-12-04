// 画像ファイルの読み込み（Windows の WIC を使う）
#pragma once
#include <windows.h>
#include <string>
#include <vector>

// 画像を読み、白い背景に重ねた 32bit BGRA（上から下の順）にする。
// GIF などは1枚目だけ。読めない形式（SVG など）や大きすぎる画像は false
bool LoadImagePixels(const std::wstring& path, int* width, int* height,
                     std::vector<unsigned int>* pixels, COLORREF background);
