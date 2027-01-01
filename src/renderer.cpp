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
Renderer::Ptr<IDWriteTextFormat> Renderer::format(const wchar_t* name, float size, bool strong,bool slanted) {
    Ptr<IDWriteTextFormat> result;
    check(fonts->CreateTextFormat(name,nullptr,strong ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
        slanted?DWRITE_FONT_STYLE_ITALIC:DWRITE_FONT_STYLE_NORMAL,DWRITE_FONT_STRETCH_NORMAL,size,L"",result.GetAddressOf()));
    result->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    result->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    return result;
}
void Renderer::configure(const Settings& settings, UINT dpi) {
    scale = dpi/96.f;
    gutter = std::ceil(settings.padding*scale);
    bar = std::ceil(44*scale);
    status = std::ceil(26*scale);
    float size = settings.size*scale;
    Ptr<IDWriteFontCollection> collection;
    check(fonts->GetSystemFontCollection(collection.GetAddressOf()));
    UINT32 index;
    BOOL found;
    check(collection->FindFamilyName(settings.font.c_str(),&index,&found));
    fontFallback=!found;
    auto name = found ? settings.font.c_str() : L"Consolas";
    regular = format(name,size,false);
    bold = format(name,size,true);
    italic = format(name,size,false,true);
    boldItalic = format(name,size,true,true);
    label = format(L"Segoe UI",13*scale,false);
    heading = format(L"Segoe UI",19*scale,true);
    mini = format(L"Consolas",13*scale,false);
    subtitle = format(L"Segoe UI",14*scale,true);
    Ptr<IDWriteInlineObject> ellipsis;
    DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER,0,0};
    if (SUCCEEDED(fonts->CreateEllipsisTrimmingSign(label.Get(),ellipsis.GetAddressOf())))
        label->SetTrimming(&trim,ellipsis.Get());
    pathLabel=format(L"Segoe UI",13*scale,false);
    trim.delimiter=L'\\';
    trim.delimiterCount=1;
    if (ellipsis) pathLabel->SetTrimming(&trim,ellipsis.Get());
    auto measure=[&](const wchar_t* sample) {
        Ptr<IDWriteTextLayout> layout;
        check(fonts->CreateTextLayout(sample,1,regular.Get(),200,200,layout.GetAddressOf()));
        DWRITE_TEXT_METRICS metrics{};
        check(layout->GetMetrics(&metrics));
        return metrics;
    };
    auto digit=measure(L"0");
    float narrow=measure(L"i").width,wide=measure(L"W").width;
    fixedPitch=std::abs(narrow-wide)<0.01f && std::abs(digit.width-wide)<0.01f;
    cell=std::max({1.f,digit.width,wide});
    line=std::ceil(std::max(digit.height,size*(settings.lineHeight/100.f)));
}
void Renderer::begin(HWND window,uint32_t background,HDC print,const SIZE* extent) {
    RECT rc{};
    if (extent) rc={0,0,extent->cx,extent->cy};
    else GetClientRect(window,&rc);
    auto size=D2D1::SizeU(std::max(1L,rc.right),std::max(1L,rc.bottom));
    if (print) {
        auto props=D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_IGNORE));
        check(factory->CreateDCRenderTarget(&props,printTarget.ReleaseAndGetAddressOf()));
        check(printTarget->BindDC(print,&rc));
        target=printTarget.Get();
        brush.Reset();
    } else {
        if (windowTarget) {
            auto previous=windowTarget->GetPixelSize();
            if ((previous.width!=size.width || previous.height!=size.height) && FAILED(windowTarget->Resize(size))) {
                brush.Reset();
                windowTarget.Reset();
            }
        }
        if (!windowTarget) {
            ++generation;
            check(factory->CreateHwndRenderTarget(D2D1::RenderTargetProperties(),
                D2D1::HwndRenderTargetProperties(window,size),windowTarget.GetAddressOf()));
        }
        target=windowTarget.Get();
    }
    if (!brush) {
        target->SetDpi(96,96);
        target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
        check(target->CreateSolidColorBrush(D2D1::ColorF(0xFFFFFF),brush.GetAddressOf()));
    }
    target->BeginDraw();
    target->Clear(D2D1::ColorF(background));
}
void Renderer::end(HWND window) {
    auto result=target->EndDraw();
    if (printTarget) {
        brush.Reset();
        printTarget.Reset();
    } else if (result==D2DERR_RECREATE_TARGET) {
        brush.Reset();
        windowTarget.Reset();
        InvalidateRect(window,nullptr,FALSE);
    }
    target=nullptr;
}
void Renderer::rounded(Rect rect,float radius,uint32_t color,float alpha) {
    brush->SetColor(D2D1::ColorF(color,alpha));
    target->FillRoundedRectangle(D2D1::RoundedRect(rect.bounds(),radius,radius),brush.Get());
}
void Renderer::dot(float x,float y,float radius,uint32_t color) {
    brush->SetColor(D2D1::ColorF(color));
    target->FillEllipse(D2D1::Ellipse({x,y},radius,radius),brush.Get());
}
void Renderer::icon(Icon glyph,Rect rect,uint32_t color) {
    float x=rect.x+rect.w/2,y=rect.y+rect.h/2,s=scale;
    brush->SetColor(D2D1::ColorF(color));
    auto stroke=[&](float a,float b,float c,float d) {
        target->DrawLine({x+a*s,y+b*s},{x+c*s,y+d*s},brush.Get(),1.5f*s);
    };
    auto box=[&](float a,float b,float w,float h) {
        target->DrawRoundedRectangle(D2D1::RoundedRect({x+a*s,y+b*s,x+(a+w)*s,y+(b+h)*s},1.7f*s,1.7f*s),
                                     brush.Get(),1.45f*s);
    };
    switch (glyph) {
    case Icon::Sidebar:
        box(-8,-6,16,12);
        stroke(-2,-6,-2,6);
        stroke(-6,-2,-4,-2);
        stroke(-6,1,-4,1);
        break;
    case Icon::Sort:
        stroke(-7,-5,2,-5); stroke(-7,0,-1,0); stroke(-7,5,-4,5);
        stroke(5,-5,5,6); stroke(2,3,5,6); stroke(5,6,8,3);
        break;
    case Icon::Star: {
        constexpr float vertices[][2]={{0,-8},{2.4f,-2.6f},{8,-2},{4,2},{5,7},{0,4.5f},
                                       {-5,7},{-4,2},{-8,-2},{-2.4f,-2.6f},{0,-8}};
        for (int i=0;i<10;++i) stroke(vertices[i][0],vertices[i][1],vertices[i+1][0],vertices[i+1][1]);
        break;
    }
    case Icon::Bookmarks:
        stroke(-6,-7,6,-7); stroke(-6,-7,-6,7); stroke(6,-7,6,7);
        stroke(-6,7,0,3); stroke(0,3,6,7); stroke(-3,-3,3,-3); stroke(-3,0,1,0);
        break;
    case Icon::Terminal: stroke(-6,-5,-1,0); stroke(-1,0,-6,5); stroke(0,5,7,5); break;
    case Icon::Link: box(-7,-6,14,10); stroke(0,4,0,7); stroke(-4,7,4,7); break;
    case Icon::Plus: stroke(0,-6,0,6); stroke(-6,0,6,0); break;
    case Icon::Back: stroke(6,0,-6,0); stroke(-6,0,-1,-5); stroke(-6,0,-1,5); break;
    case Icon::Forward: stroke(-6,0,6,0); stroke(6,0,1,-5); stroke(6,0,1,5); break;
    case Icon::Down: stroke(-4,-2,0,2); stroke(0,2,4,-2); break;
    case Icon::Up: stroke(-4,2,0,-2); stroke(0,-2,4,2); break;
    case Icon::Close: stroke(-4,-4,4,4); stroke(-4,4,4,-4); break;
    case Icon::Split: box(-7,-6,14,12); stroke(0,-6,0,6); break;
    case Icon::Search:
        target->DrawEllipse(D2D1::Ellipse({x-1.5f*s,y-1.5f*s},5*s,5*s),brush.Get(),1.5f*s);
        stroke(2,2,7,7); break;
    case Icon::Folder: box(-7,-4,14,10); stroke(-6,-6,-1,-6); break;
    case Icon::Palette:
        target->DrawEllipse(D2D1::Ellipse({x,y},7*s,7*s),brush.Get(),1.4f*s);
        for (auto p:{D2D1::Point2F(-3,-2),D2D1::Point2F(1,-3),D2D1::Point2F(3,1),D2D1::Point2F(-2,3)})
            dot(x+p.x*s,y+p.y*s,1.2f*s,color);
        break;
    case Icon::Dots: for (int i=-1;i<=1;++i) dot(x+5*i*s,y,1.3f*s,color); break;
    case Icon::Pin:
        stroke(-4,-6,4,-6); stroke(-3,-6,-3,0); stroke(3,-6,3,0);
        stroke(-3,0,-5,3); stroke(3,0,5,3); stroke(-5,3,5,3); stroke(0,3,0,8);
        break;
    case Icon::Tabs:
        box(-7,-4,11,10); stroke(-4,-7,7,-7); stroke(7,-7,7,3);
        break;
    }
}
void Renderer::fill(Rect rect, uint32_t color, float alpha) {
    brush->SetColor(D2D1::ColorF(color,alpha));
    target->FillRectangle(rect.bounds(),brush.Get());
}
void Renderer::draw(std::wstring_view text, Rect rect, uint32_t color, IDWriteTextFormat* font, float opacity,bool colorFont) {
    if (text.empty() || rect.w<=0) return;
    brush->SetColor(D2D1::ColorF(color,opacity));
    auto options=D2D1_DRAW_TEXT_OPTIONS_CLIP;
    if (colorFont) options=static_cast<D2D1_DRAW_TEXT_OPTIONS>(options|D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
    target->DrawText(text.data(),UINT32(text.size()),font,rect.bounds(),brush.Get(),options);
}
bool Renderer::boxGlyph(std::wstring_view text,Rect rect,uint32_t color,float opacity) {
    if (text.size()!=1 || text[0]<0x2500 || text[0]>0x253c) return false;
    constexpr std::wstring_view characters=L"─│┌┐└┘├┤┬┴┼";
    constexpr int left=1,right=2,up=4,down=8;
    constexpr int masks[]={left|right,up|down,right|down,left|down,right|up,left|up,
                           right|up|down,left|up|down,left|right|down,left|right|up,15};
    auto pos=characters.find(text[0]);
    if (pos==characters.npos) return false;
    int mask=masks[pos];
    float stroke=std::max(1.f,std::round(scale));
    float x=rect.x+std::floor((rect.w-stroke)/2);
    float y=rect.y+std::floor((rect.h-stroke)/2);
    if (mask&(left|right)) {
        float a=(mask&left)?rect.x:x,b=(mask&right)?rect.x+rect.w:x+stroke;
        fill({a,y,b-a,stroke},color,opacity);
    }
    if (mask&(up|down)) {
        float a=(mask&up)?rect.y:y,b=(mask&down)?rect.y+rect.h:y+stroke;
        fill({x,a,stroke,b-a},color,opacity);
    }
    return true;
}
void Renderer::underline(Rect rect,uint32_t color,unsigned kind) {
    float stroke=std::max(1.f,std::round(scale));
    float y=rect.y+rect.h-2*stroke;
    if (kind<=2) {
        fill({rect.x,y,rect.w,stroke},color);
        if (kind==2) fill({rect.x,y-2*stroke,rect.w,stroke},color);
        return;
    }
    float end=rect.x+rect.w;
    if (kind==3) {
        brush->SetColor(D2D1::ColorF(color));
        for (float start=rect.x;start<end;start+=4*stroke) {
            float mid=std::min(end,start+2*stroke);
            target->DrawLine({start,y},{mid,y-2*stroke},brush.Get(),stroke);
            if (mid<end) target->DrawLine({mid,y-2*stroke},{std::min(end,mid+2*stroke),y},brush.Get(),stroke);
        }
    } else {
        float length=kind==4?stroke:3*stroke;
        for (float x=rect.x;x<end;x+=length+stroke)
            fill({x,y,std::min(end-x,length),stroke},color);
    }
}
void Renderer::paint(const Screen& screen, Rect area, const Settings& settings,
                     bool focus, const std::optional<Selection>& selection,bool exporting,bool blinkOff) {
    target->PushAxisAlignedClip(area.bounds(),D2D1_ANTIALIAS_MODE_ALIASED);
    std::wstring run;
    for (int y=0; y<screen.lines(); ++y) {
        const Row& row = screen.row(y);
        int endCol = std::min(screen.columns(),int(row.size()));
        for (int x=0; x<endCol;) {
            const Cell& first = row[x];
            if (!first.width) { ++x; continue; }
            auto st = first.style;
            uint32_t fg = settings.resolve(st.fg,settings.foreground);
            uint32_t bg = settings.resolve(st.bg,settings.background);
            if (st.inverse) std::swap(fg,bg);
            auto selected = [&](int i) {
                return selection && (selection->contains(i,y) ||
                   (row[i].width == 2 && selection->contains(i+1,y)));
            };
            bool highlight = selected(x);
            auto simple = [this](const Cell& c) {
                return c.width == 1 && (c.text.empty() || (fixedPitch && c.text.size()==1 && c.text[0]<128));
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
            if (exporting && selection && !highlight) continue;
            Rect span{area.x+gutter+cell*start,area.y+gutter+line*y,cell*(x-start),line};
            Rect pixels{std::round(span.x),std::round(span.y),0,line};
            pixels.w=std::round(area.x+gutter+cell*x)-pixels.x;
            // A half-block is two solid pixels. Avoid font fallback and seams
            // when rendering ANSI thumbnails at fractional DPI settings.
            if (run==L"▀" && !highlight && !st.strike && !st.underline && !st.faint && !st.overline) {
                fill(pixels,bg);
                fill({pixels.x,pixels.y,pixels.w,std::ceil(pixels.h/2)},fg);
                continue;
            }
            if (bg != settings.background) fill(pixels,bg);
            if (highlight && !exporting) fill(pixels,settings.accent,0.32f);
            float opacity=st.faint?0.55f:1.f;
            if (run.find_first_not_of(L' ')!=std::wstring::npos && !boxGlyph(run,pixels,fg,opacity)) {
                auto font=st.italic?(st.bold?boldItalic.Get():italic.Get()):(st.bold?bold.Get():regular.Get());
                draw(run,span,fg,font,opacity,settings.colorEmoji && !simple(first));
            }
            if (st.underline) underline(pixels,settings.resolve(st.underlineColor,fg),st.underline);
            if (st.overline) fill({pixels.x,pixels.y,pixels.w,1},fg);
            if (st.strike) fill({pixels.x,pixels.y+std::floor(line/2),pixels.w,1},fg);
        }
    }
    if (!exporting && screen.cursorVisible && screen.offset()==0 && !(focus && blinkOff)) {
        auto [x,y]=screen.cursor();
        auto& row=screen.row(y);
        if (x>0 && !row[x].width) --x;
        float stroke=std::round(2*scale);
        Rect cursor{std::round(area.x+gutter+cell*x),std::round(area.y+gutter+line*y),
                    std::round(cell*row[x].width),line};
        auto code=screen.cursorStyle;
        auto shape=!code?settings.cursorShape:code<=2?CursorShape::block:
                   code<=4?CursorShape::underline:CursorShape::bar;
        if (focus && shape==CursorShape::bar) cursor.w=stroke;
        if (focus && shape==CursorShape::underline) { cursor.y+=line-stroke; cursor.h=stroke; }
        fill(cursor,settings.accent,!focus?0.25f:shape==CursorShape::block?0.55f:1.f);
    }
    if (!exporting && screen.offset()) {
        float h = std::max(15.f,area.h*screen.lines()/(screen.historySize()+screen.lines()));
        float progress = 1.f-float(screen.offset())/screen.historySize();
        fill({area.x+area.w-4*scale,area.y+progress*(area.h-h),3*scale,h},settings.accent,0.65f);
    }
    target->PopAxisAlignedClip();
}
