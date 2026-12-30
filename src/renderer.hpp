#pragma once
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>
#include "screen.hpp"
#include "settings.hpp"

struct Rect {
    float x=0, y=0, w=0, h=0;
    bool contains(float px,float py) const { return px>=x && py>=y && px<x+w && py<y+h; }
    D2D1_RECT_F bounds() const { return {x,y,x+w,y+h}; }
};
struct Selection {
    Point start, end;
    bool contains(int x,int y) const;
};
class Renderer {
    template<class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    Ptr<ID2D1Factory> factory;
    Ptr<IDWriteFactory> fonts;
    Ptr<ID2D1HwndRenderTarget> target;
    Ptr<ID2D1SolidColorBrush> brush;
    Ptr<IDWriteTextFormat> regular, bold, label;
    Ptr<IDWriteTextFormat> format(const wchar_t* name, float size, bool strong);
    void draw(std::wstring_view text, Rect rect, uint32_t color, IDWriteTextFormat* font, float opacity=1);
public:
    Renderer();
    float cell=10, line=20, scale=1, gutter=10, bar=40;
    void configure(const Settings& settings, UINT dpi);
    void begin(HWND window, uint32_t background);
    void end(HWND window);
    void fill(Rect rect, uint32_t color, float alpha=1);
    void text(std::wstring_view s, Rect rect, uint32_t color) { draw(s,rect,color,label.Get()); }
    void paint(const Screen& screen, Rect area, const Settings& settings,
               bool focus, const std::optional<Selection>& selection);
};
