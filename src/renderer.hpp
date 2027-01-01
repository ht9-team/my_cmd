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
enum class Icon { Terminal, Link, Plus, Down, Up, Close, Split, Search, Folder, Palette, Dots, Pin, Tabs, Back, Forward, Sidebar, Sort, Star, Bookmarks };
struct Selection {
    Point start, end;
    bool contains(int x,int y) const;
};
class Renderer {
    friend class Browser;
    template<class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    size_t generation=0;
    Ptr<ID2D1Factory> factory;
    Ptr<IDWriteFactory> fonts;
    Ptr<ID2D1HwndRenderTarget> windowTarget;
    Ptr<ID2D1DCRenderTarget> printTarget;
    ID2D1RenderTarget* target=nullptr;
    Ptr<ID2D1SolidColorBrush> brush;
    Ptr<IDWriteTextFormat> regular, bold, italic, boldItalic, label, heading, mini, subtitle, pathLabel;
    bool fixedPitch=true;
    Ptr<IDWriteTextFormat> format(const wchar_t* name, float size, bool strong,bool slanted=false);
    void draw(std::wstring_view text, Rect rect, uint32_t color, IDWriteTextFormat* font, float opacity=1,bool colorFont=false);
    bool boxGlyph(std::wstring_view text,Rect rect,uint32_t color,float opacity);
    void underline(Rect rect,uint32_t color,unsigned kind);
public:
    Renderer();
    float cell=10, line=20, scale=1, gutter=12, bar=44, status=26;
    bool fontFallback=false;
    void configure(const Settings& settings, UINT dpi);
    void begin(HWND window, uint32_t background,HDC print=nullptr,const SIZE* extent=nullptr);
    void rounded(Rect rect,float radius,uint32_t color,float alpha=1);
    void icon(Icon glyph,Rect rect,uint32_t color);
    void dot(float x,float y,float radius,uint32_t color);
    void end(HWND window);
    void fill(Rect rect, uint32_t color, float alpha=1);
    void text(std::wstring_view s, Rect rect, uint32_t color) { draw(s,rect,color,label.Get()); }
    void title(std::wstring_view s,Rect rect,uint32_t color) { draw(s,rect,color,heading.Get()); }
    void code(std::wstring_view s,Rect rect,uint32_t color) { draw(s,rect,color,mini.Get()); }
    void strong(std::wstring_view s,Rect rect,uint32_t color) { draw(s,rect,color,subtitle.Get()); }
    void paint(const Screen& screen, Rect area, const Settings& settings,
               bool focus, const std::optional<Selection>& selection,bool exporting=false,bool blinkOff=false);
};
