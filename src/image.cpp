// 画像ファイルの読み込み（Windows の WIC を使う）
#include "image.h"
#include <wincodec.h>

namespace {

IWICImagingFactory* Factory() {
    static IWICImagingFactory* factory = nullptr;
    static bool tried = false;
    if (!tried) {
        tried = true;
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                         IID_PPV_ARGS(&factory));
    }
    return factory;
}

template <class T> void Release(T*& p) {
    if (p) { p->Release(); p = nullptr; }
}

} // namespace

bool LoadImagePixels(const std::wstring& path, int* width, int* height,
                     std::vector<unsigned int>* pixels, COLORREF background) {
    IWICImagingFactory* f = Factory();
    if (!f) return false;

    IWICBitmapDecoder* dec = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* conv = nullptr;
    bool ok = false;
    UINT w = 0, h = 0;

    if (SUCCEEDED(f->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                WICDecodeMetadataCacheOnDemand, &dec)) &&
        SUCCEEDED(dec->GetFrame(0, &frame)) &&
        SUCCEEDED(frame->GetSize(&w, &h)) &&
        w > 0 && h > 0 && (unsigned long long)w * h <= 64ull * 1024 * 1024 &&   // 6400万画素まで
        SUCCEEDED(f->CreateFormatConverter(&conv)) &&
        SUCCEEDED(conv->Initialize(frame, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
                                   nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
        pixels->assign((size_t)w * h, 0);
        if (SUCCEEDED(conv->CopyPixels(nullptr, w * 4, w * h * 4, (BYTE*)pixels->data()))) {
            // 透明な部分を背景色に重ねる（乗算済みアルファなので 色 + 背景 × (1 − α)）
            const unsigned br = GetRValue(background), bg = GetGValue(background), bb = GetBValue(background);
            for (unsigned int& p : *pixels) {
                unsigned a = p >> 24;
                if (a == 255) continue;
                unsigned inv = 255 - a;
                unsigned b = (p & 0xFF) + (bb * inv + 127) / 255;
                unsigned g = ((p >> 8) & 0xFF) + (bg * inv + 127) / 255;
                unsigned r = ((p >> 16) & 0xFF) + (br * inv + 127) / 255;
                if (b > 255) b = 255;
                if (g > 255) g = 255;
                if (r > 255) r = 255;
                p = 0xFF000000u | (r << 16) | (g << 8) | b;
            }
            *width = (int)w;
            *height = (int)h;
            ok = true;
        } else {
            pixels->clear();
        }
    }
    Release(conv);
    Release(frame);
    Release(dec);
    return ok;
}
