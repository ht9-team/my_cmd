#include "renderer.hpp"
#include <cmath>
#include <system_error>
#include <tuple>

namespace {
void check(HRESULT hr) {
    if (FAILED(hr)) throw std::system_error(int(hr),std::system_category(),"Direct2D / DirectWrite");
}
}
bool Selection::contains(int x,int y) const {
    auto a=std::tie(start.y,start.x), b=std::tie(end.y,end.x);
    auto p=std::tie(y,x);
    return (a<=p && p<=b) || (b<=p && p<=a);
}
Renderer::Renderer() {
    check(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,factory.GetAddressOf()));
    check(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,__uuidof(IDWriteFactory),
                              reinterpret_cast<IUnknown**>(fonts.GetAddressOf())));
}
Renderer::Ptr<IDWriteTextFormat> Renderer::format(const wchar_t* name, float size, bool strong) {
    Ptr<IDWriteTextFormat> result;
    check(fonts->CreateTextFormat(name,nullptr,strong ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STYLE_NORMAL,DWRITE_FONT_STRETCH_NORMAL,size,L"",result.GetAddressOf()));
    result->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    result->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    return result;
}
void Renderer::configure(const Settings& settings, UINT dpi) {
    scale = dpi/96.f;
    gutter = std::ceil(10*scale);
    bar = std::ceil(40*scale);
    float size = settings.size*scale;
    Ptr<IDWriteFontCollection> collection;
    check(fonts->GetSystemFontCollection(collection.GetAddressOf()));
    UINT32 index;
    BOOL found;
    check(collection->FindFamilyName(settings.font.c_str(),&index,&found));
    auto name = found ? settings.font.c_str() : L"Consolas";
    regular = format(name,size,false);
    bold = format(name,size,true);
    label = format(L"Segoe UI",13*scale,false);
    Ptr<IDWriteTextLayout> layout;
    check(fonts->CreateTextLayout(L"0",1,regular.Get(),200,200,layout.GetAddressOf()));
    DWRITE_TEXT_METRICS metrics{};
    check(layout->GetMetrics(&metrics));
    cell = std::max(1.f,metrics.widthIncludingTrailingWhitespace);
    line = std::ceil(std::max(metrics.height,size*1.32f));
}
void Renderer::begin(HWND window, uint32_t background) {
    RECT rc{};
    GetClientRect(window,&rc);
    auto size = D2D1::SizeU(std::max(1L,rc.right),std::max(1L,rc.bottom));
    if (target) {
        auto previous = target->GetPixelSize();
        if ((previous.width!=size.width || previous.height!=size.height) && FAILED(target->Resize(size))) {
            brush.Reset();
            target.Reset();
        }
    }
    if (!target) {
        check(factory->CreateHwndRenderTarget(D2D1::RenderTargetProperties(),
            D2D1::HwndRenderTargetProperties(window,size),target.GetAddressOf()));
        target->SetDpi(96,96);
        target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
        check(target->CreateSolidColorBrush(D2D1::ColorF(0xFFFFFF),brush.GetAddressOf()));
    }
    target->BeginDraw();
    target->Clear(D2D1::ColorF(background));
}
void Renderer::end(HWND window) {
    if (target->EndDraw() == D2DERR_RECREATE_TARGET) {
        brush.Reset();
        target.Reset();
        InvalidateRect(window,nullptr,FALSE);
    }
}
void Renderer::fill(Rect rect, uint32_t color, float alpha) {
    brush->SetColor(D2D1::ColorF(color,alpha));
    target->FillRectangle(rect.bounds(),brush.Get());
}
void Renderer::draw(std::wstring_view text, Rect rect, uint32_t color, IDWriteTextFormat* font, float opacity) {
    if (text.empty() || rect.w<=0) return;
    brush->SetColor(D2D1::ColorF(color,opacity));
    target->DrawText(text.data(),UINT32(text.size()),font,rect.bounds(),brush.Get(),D2D1_DRAW_TEXT_OPTIONS_CLIP);
}
void Renderer::paint(const Screen& screen, Rect area, const Settings& settings,
                     bool focus, const std::optional<Selection>& selection) {
    target->PushAxisAlignedClip(area.bounds(),D2D1_ANTIALIAS_MODE_ALIASED);
    std::wstring run;
    for (int y=0; y<screen.lines(); ++y) {
        const Row& row = screen.row(y);
        int endCol = std::min(screen.columns(),int(row.size()));
        for (int x=0; x<endCol;) {
            const Cell& first = row[x];
            if (!first.width) { ++x; continue; }
            auto st = first.style;
            uint32_t fg = st.fg==Default ? settings.foreground : st.fg;
            uint32_t bg = st.bg==Default ? settings.background : st.bg;
            if (st.inverse) std::swap(fg,bg);
            auto selected = [&](int i) {
                return selection && (selection->contains(i,y) ||
                   (row[i].width == 2 && selection->contains(i+1,y)));
            };
            bool highlight = selected(x);
            auto simple = [](const Cell& c) {
                return c.width == 1 && (c.text.empty() || (c.text.size()==1 && c.text[0]<128));
            };
            int start=x;
            run.clear();
            if (!simple(first)) {
                run = first.text;
                x += first.width;
            } else {
                do {
                    run += row[x].text.empty() ? L' ' : row[x].text[0];
                    ++x;
                } while (x<endCol && row[x].style==st && simple(row[x]) && selected(x)==highlight);
            }
            Rect span{area.x+gutter+cell*start,area.y+gutter+line*y,cell*(x-start),line};
            if (bg != settings.background) fill(span,bg);
            if (highlight) fill(span,settings.accent,0.32f);
            if (run.find_first_not_of(L' ')!=std::wstring::npos)
                draw(run,span,fg,st.bold?bold.Get():regular.Get(),st.faint?0.55f:1.f);
            if (st.underline) fill({span.x,span.y+line-2,span.w,1},fg);
            if (st.strike) fill({span.x,span.y+line/2,span.w,1},fg);
        }
    }
    if (screen.cursorVisible && screen.offset()==0) {
        auto [x,y]=screen.cursor();
        Rect cursor{area.x+gutter+cell*x,area.y+gutter+line*y,focus?2*scale:cell,line};
        fill(cursor,settings.accent,focus?1.f:0.25f);
    }
    if (screen.offset()) {
        float h = std::max(15.f,area.h*screen.lines()/(screen.historySize()+screen.lines()));
        float progress = 1.f-float(screen.offset())/screen.historySize();
        fill({area.x+area.w-4*scale,area.y+progress*(area.h-h),3*scale,h},settings.accent,0.65f);
    }
    target->PopAxisAlignedClip();
}
