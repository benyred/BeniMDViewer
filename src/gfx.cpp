// なめらかな図形とアイコン（Direct2D）
#include "gfx.h"
#include <d2d1_3.h>
#include <shlwapi.h>
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace {

ID2D1Factory* g_factory = nullptr;
ID2D1DCRenderTarget* g_rt = nullptr;    // GDI の DC に描く Direct2D（描くたびに BindDC でつなぐ）
ID2D1DeviceContext5* g_svgDc = nullptr; // SVG を描ける版（Windows 10 1703 以降。無ければ nullptr）
ID2D1SolidColorBrush* g_brush = nullptr;
bool g_failed = false;                  // Direct2D が使えない（GDI で描く）

// 読み込んだ SVG（アイコンと色の組み合わせごと。テーマや基準の色を変えると増えるが、数は知れている）
struct SvgEntry { SvgIcon icon; COLORREF fill, gray; ID2D1SvgDocument* doc; };
std::vector<SvgEntry> g_svgs;

template <class T> void Release(T*& p) { if (p) { p->Release(); p = nullptr; } }

void Reset() {
    for (SvgEntry& e : g_svgs) Release(e.doc);
    g_svgs.clear();
    Release(g_brush);
    Release(g_svgDc);
    Release(g_rt);
}

bool g_paused = false;                  // 印刷中など、一時的に GDI で描く

bool Ensure() {
    if (g_paused) return false;
    if (g_rt) return true;
    if (g_failed) return false;
    if (!g_factory && FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &g_factory))) {
        g_failed = true;
        return false;
    }
    // 1px = 1 単位（96 DPI 扱い）。小さい図形をたくさん描くので、GPU を使わない版の方が速い
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96.0f, 96.0f);
    if (FAILED(g_factory->CreateDCRenderTarget(&props, &g_rt))) {
        g_failed = true;
        return false;
    }
    g_rt->QueryInterface(&g_svgDc);   // 失敗してもよい（SVG のアイコンだけ GDI で描く）
    if (FAILED(g_rt->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0), &g_brush))) {
        Reset();
        g_failed = true;
        return false;
    }
    return true;
}

D2D1_COLOR_F ToColor(COLORREF c) {
    return D2D1::ColorF(GetRValue(c) / 255.0f, GetGValue(c) / 255.0f, GetBValue(c) / 255.0f);
}

// r の範囲の DC につないで描き始める。座標は DC のピクセルのまま使えるようにずらしておく
bool Begin(HDC hdc, RECT r) {
    if (!Ensure()) return false;
    if (FAILED(g_rt->BindDC(hdc, &r))) return false;
    g_rt->BeginDraw();
    g_rt->SetTransform(D2D1::Matrix3x2F::Translation((float)-r.left, (float)-r.top));
    g_rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    return true;
}

void End() {
    if (g_rt->EndDraw() == D2DERR_RECREATE_TARGET) Reset();   // 次に描くときに作り直す
}

std::string HexColor(COLORREF c) {
    char buf[8];
    wsprintfA(buf, "#%02x%02x%02x", GetRValue(c), GetGValue(c), GetBValue(c));
    return buf;
}

// exe の中の SVG を読み、色を置き換えて Direct2D の SVG にする
ID2D1SvgDocument* LoadSvg(SvgIcon icon, COLORREF fill, COLORREF gray) {
    for (SvgEntry& e : g_svgs)
        if (e.icon == icon && e.fill == fill && e.gray == gray) return e.doc;
    if (!g_svgDc) return nullptr;
    HRSRC res = FindResourceW(nullptr, MAKEINTRESOURCEW(101 + icon), RT_RCDATA);
    HGLOBAL h = res ? LoadResource(nullptr, res) : nullptr;
    const char* data = h ? (const char*)LockResource(h) : nullptr;
    if (!data) return nullptr;
    std::string svg(data, SizeofResource(nullptr, res));

    // 色を書いていない図形は、親（<svg>）の fill を受け継ぐ。そこに塗りたい色を書く
    size_t root = svg.find("<svg");
    if (root == std::string::npos) return nullptr;
    svg.insert(root + 4, " fill=\"" + HexColor(fill) + "\"");
    // "#ccc"（チェックボックスの枠）はテーマの灰色に
    const std::string grayHex = HexColor(gray);
    for (const char* key : { "#cccccc", "#ccc" })
        for (size_t p = svg.find(key); p != std::string::npos; p = svg.find(key, p + grayHex.size()))
            svg.replace(p, strlen(key), grayHex);

    IStream* stream = SHCreateMemStream((const BYTE*)svg.data(), (UINT)svg.size());
    if (!stream) return nullptr;
    ID2D1SvgDocument* doc = nullptr;
    HRESULT hr = g_svgDc->CreateSvgDocument(stream, D2D1::SizeF(32, 32), &doc);
    stream->Release();
    if (FAILED(hr)) return nullptr;
    g_svgs.push_back({ icon, fill, gray, doc });
    return doc;
}

} // namespace

void PauseSmoothDrawing(bool pause) { g_paused = pause; }

void AaPolygon(HDC hdc, const POINT* pts, int n, COLORREF c) {
    if (n < 3) return;
    RECT r = { pts[0].x, pts[0].y, pts[0].x, pts[0].y };
    for (int i = 1; i < n; ++i) {
        r.left = std::min(r.left, pts[i].x);
        r.top = std::min(r.top, pts[i].y);
        r.right = std::max(r.right, pts[i].x);
        r.bottom = std::max(r.bottom, pts[i].y);
    }
    InflateRect(&r, 2, 2);
    ID2D1PathGeometry* geo = nullptr;
    ID2D1GeometrySink* sink = nullptr;
    if (Begin(hdc, r)) {
        if (SUCCEEDED(g_factory->CreatePathGeometry(&geo)) && SUCCEEDED(geo->Open(&sink))) {
            sink->BeginFigure(D2D1::Point2F((float)pts[0].x, (float)pts[0].y), D2D1_FIGURE_BEGIN_FILLED);
            for (int i = 1; i < n; ++i) sink->AddLine(D2D1::Point2F((float)pts[i].x, (float)pts[i].y));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            sink->Close();
            g_brush->SetColor(ToColor(c));
            g_rt->FillGeometry(geo, g_brush);
        }
        Release(sink);
        Release(geo);
        End();
        return;
    }
    // Direct2D が使えないときは GDI で
    HGDIOBJ op = SelectObject(hdc, GetStockObject(NULL_PEN));
    HGDIOBJ ob = SelectObject(hdc, GetStockObject(DC_BRUSH));
    SetDCBrushColor(hdc, c);
    Polygon(hdc, pts, n);
    SelectObject(hdc, ob);
    SelectObject(hdc, op);
}

void AaLine(HDC hdc, float x1, float y1, float x2, float y2, float width, COLORREF c) {
    const int pad = (int)width + 2;
    RECT r = { (LONG)std::min(x1, x2) - pad, (LONG)std::min(y1, y2) - pad,
               (LONG)std::max(x1, x2) + pad, (LONG)std::max(y1, y2) + pad };
    if (Begin(hdc, r)) {
        g_brush->SetColor(ToColor(c));
        g_rt->DrawLine(D2D1::Point2F(x1, y1), D2D1::Point2F(x2, y2), g_brush, width);
        End();
        return;
    }
    HPEN pen = CreatePen(PS_SOLID, std::max(1, (int)(width + 0.5f)), c);
    HGDIOBJ op = SelectObject(hdc, pen);
    MoveToEx(hdc, (int)x1, (int)y1, nullptr);
    LineTo(hdc, (int)x2, (int)y2);
    SelectObject(hdc, op);
    DeleteObject(pen);
}

void AaRoundRect(HDC hdc, RECT r, float radius, COLORREF c) {
    RECT b = r;
    InflateRect(&b, 1, 1);
    if (Begin(hdc, b)) {
        g_brush->SetColor(ToColor(c));
        g_rt->FillRoundedRectangle(D2D1::RoundedRect(
            D2D1::RectF((float)r.left, (float)r.top, (float)r.right, (float)r.bottom), radius, radius), g_brush);
        End();
        return;
    }
    HGDIOBJ op = SelectObject(hdc, GetStockObject(NULL_PEN));
    HGDIOBJ ob = SelectObject(hdc, GetStockObject(DC_BRUSH));
    SetDCBrushColor(hdc, c);
    RoundRect(hdc, r.left, r.top, r.right + 1, r.bottom + 1, (int)(radius * 2), (int)(radius * 2));
    SelectObject(hdc, ob);
    SelectObject(hdc, op);
}

void AaEllipse(HDC hdc, RECT r, COLORREF c) {
    RECT b = r;
    InflateRect(&b, 1, 1);
    if (Begin(hdc, b)) {
        g_brush->SetColor(ToColor(c));
        g_rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F((r.left + r.right) / 2.0f, (r.top + r.bottom) / 2.0f),
                                        (r.right - r.left) / 2.0f, (r.bottom - r.top) / 2.0f), g_brush);
        End();
        return;
    }
    HGDIOBJ op = SelectObject(hdc, GetStockObject(NULL_PEN));
    HGDIOBJ ob = SelectObject(hdc, GetStockObject(DC_BRUSH));
    SetDCBrushColor(hdc, c);
    Ellipse(hdc, r.left, r.top, r.right + 1, r.bottom + 1);
    SelectObject(hdc, ob);
    SelectObject(hdc, op);
}

bool DrawSvgIcon(HDC hdc, SvgIcon icon, int x, int y, int size, COLORREF fill, COLORREF gray,
                 bool flipV) {
    if (size <= 0 || !Ensure()) return false;
    ID2D1SvgDocument* doc = LoadSvg(icon, fill, gray);
    if (!doc) return false;
    RECT r = { x, y, x + size, y + size };
    if (!Begin(hdc, r)) return false;
    g_rt->SetTransform(D2D1::Matrix3x2F::Identity());   // SVG は (0,0)〜size に描く（BindDC した範囲の左上が原点）
    doc->SetViewportSize(D2D1::SizeF((float)size, (float)size));   // viewBox 32x32 を一辺 size に合わせる
    if (flipV)
        g_rt->SetTransform(D2D1::Matrix3x2F::Scale(1.0f, -1.0f, D2D1::Point2F(0, size / 2.0f)));
    g_svgDc->DrawSvgDocument(doc);
    g_rt->SetTransform(D2D1::Matrix3x2F::Identity());
    End();
    return true;
}
