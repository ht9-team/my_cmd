#include "browser.hpp"
#include "clipboard.hpp"
#include <commdlg.h>
#include <algorithm>
#include <cmath>
#include <cwctype>
#include <stdexcept>

namespace fs=std::filesystem;
namespace {
std::wstring extension(const fs::path& path) {
    auto ext=path.extension().wstring();
    for (auto& c:ext) c=wchar_t(std::towlower(c));
    return ext;
}
bool picture(const fs::path& path) {
    auto ext=extension(path);
    for (auto s:{L".png",L".jpeg",L".jpg",L".gif",L".bmp",L".tif",L".tiff",L".ico",L".webp",L".jfif"})
        if (ext==s) return true;
    return false;
}
void check(HRESULT result) {
    if (FAILED(result)) throw std::runtime_error("无法解码图片或格式不受支持");
}
std::wstring sizeLabel(uintmax_t n) {
    return n<1024?std::to_wstring(n)+L" B":std::to_wstring((n+1023)/1024)+L" KB";
}
}
void Browser::pick(HWND window,const Path& start) {
    std::wstring buffer(32768,0);
    OPENFILENAMEW o{sizeof(o)};
    o.hwndOwner=window;
    o.lpstrFile=buffer.data();
    o.nMaxFile=DWORD(buffer.size());
    o.lpstrInitialDir=start.c_str();
    o.lpstrTitle=L"打开预览";
    o.lpstrFilter=L"文本、Markdown 和图片\0*.txt;*.md;*.markdown;*.log;*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff;*.webp;*.ico\0所有文件\0*.*\0";
    o.Flags=OFN_EXPLORER|OFN_FILEMUSTEXIST|OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&o)) browse(buffer.c_str());
}
void Browser::browse(const Path& requested) try {
    auto path=fs::absolute(requested).lexically_normal();
    if (path!=path.root_path() && !path.has_filename()) path=path.parent_path();
    bool directory=fs::is_directory(path);
    auto target=directory?path:path.parent_path();
    std::vector<Item> result;
    for (auto& entry:fs::directory_iterator(target)) {
        std::error_code ec;
        bool dir=entry.is_directory(ec);
        if (ec || (!dir && !entry.is_regular_file(ec))) continue;
        result.push_back({entry.path(),dir});
        if (result.size()==20000) break;
    }
    std::sort(result.begin(),result.end(),[](auto& a,auto& b) {
        if (a.directory!=b.directory) return a.directory>b.directory;
        return _wcsicmp(a.path.c_str(),b.path.c_str())<0;
    });
    int match=-1;
    for (int i=0;i<int(result.size());++i) {
        if (!directory && !_wcsicmp(path.c_str(),result[i].path.c_str())) { match=i; break; }
        if (directory && !_wcsicmp(result[i].path.filename().c_str(),L"README.md")) match=i;
    }
    if (!directory && match<0) {
        if (!fs::is_regular_file(path)) throw std::runtime_error("文件不存在或无法访问");
        match=int(result.size());
        result.push_back({path,false});
    }
    folder=target;
    items=std::move(result);
    open=true;
    first=0;
    hover=-1;
    select(match);
} catch (const std::exception&) {
    if (!open) throw std::runtime_error("无法打开目录或文件");
    hint=L"访问失败，请检查路径或权限";
}
void Browser::parent() {
    auto from=folder;
    if (from==from.root_path()) return;
    browse(from.parent_path());
    for (int i=0;i<int(items.size());++i)
        if (items[i].path==from) { select(i); break; }
}
void Browser::reveal() {
    if (index>=0) first=std::clamp(first,std::max(0,index-visible+1),index);
    first=std::clamp(first,0,std::max(0,int(items.size())-visible));
}
void Browser::select(int i) {
    index=i;
    reveal();
    selected=i<0?Path{}:items[i].path;
    reload();
}
void Browser::step(int by) {
    if (!items.empty()) select(std::clamp(index+by,0,int(items.size())-1));
}
void Browser::reload() try {
    source=dragging=false;
    width=height=0;
    measured=extent=scroll=limit=panX=panY=0;
    zoom=1;
    rows.clear();
    image.Reset();
    bitmap.Reset();
    document={};
    error.clear();
    hint.clear();
    info.clear();
    if (index<0 || items[index].directory) return;
    info=sizeLabel(fs::file_size(selected));
    if (picture(selected)) {
        image=decode(selected,width,height,32*1024*1024);
        info=std::to_wstring(width)+L" × "+std::to_wstring(height)+L" px    ·    "+info;
    } else {
        auto ext=extension(selected);
        document=Document::read(selected,ext==L".md" || ext==L".markdown" || ext==L".mdown");
        info=document.encoding+L"    ·    "+info;
        if (document.blocks.size()>=30000) info+=L"    ·    仅前 30000 行";
    }
} catch (const std::exception& e) {
    error=wide(e.what());
}
Microsoft::WRL::ComPtr<IWICBitmap> Browser::decode(const Path& path,UINT& width,UINT& height,size_t pixelLimit) {
    if (fs::file_size(path)>128*1024*1024) throw std::runtime_error("图片文件超过 128 MiB");
    Ptr<IWICImagingFactory> wic;
    check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&wic)));
    Ptr<IWICBitmapDecoder> decoder;
    check(wic->CreateDecoderFromFilename(path.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnDemand,&decoder));
    Ptr<IWICBitmapFrameDecode> frame;
    check(decoder->GetFrame(0,&frame));
    check(frame->GetSize(&width,&height));
    if (!width || !height || width>16384 || height>16384 || size_t(width)*height>pixelLimit)
        throw std::runtime_error("图片尺寸超过预览限制");
    Ptr<IWICFormatConverter> converter;
    check(wic->CreateFormatConverter(&converter));
    check(converter->Initialize(frame.Get(),GUID_WICPixelFormat32bppPBGRA,WICBitmapDitherTypeNone,
                                nullptr,0,WICBitmapPaletteTypeCustom));
    Ptr<IWICBitmap> result;
    check(wic->CreateBitmapFromSource(converter.Get(),WICBitmapCacheOnLoad,&result));
    return result;
}
bool Browser::embed(RowLayout& row,const Block& block,float available) try {
    // Only local, standalone, relative images below this document. No URL fetches,
    // parent traversal, drive overrides, alternate streams or junctions.
    if (block.imagePath.empty() || block.cells.size()!=1 || block.imageEnd!=block.cells.front().text.size()
        || embeddedCount>=16 || block.imagePath.find_first_of(L":?#")!=std::wstring::npos) return false;
    Path relative=block.imagePath;
    if (relative.has_root_path() || !picture(relative) || GetDriveTypeW(folder.root_path().c_str())!=DRIVE_FIXED) return false;
    Path file=folder;
    for (auto& segment:relative) {
        if (segment==L".") continue;
        if (segment.empty() || segment==L".." || segment.native().back()=='.' || segment.native().back()==' ') return false;
        file/=segment;
        auto flags=GetFileAttributesW(file.c_str());
        if (flags==INVALID_FILE_ATTRIBUTES || (flags&FILE_ATTRIBUTE_REPARSE_POINT)) return false;
    }
    UINT w=0,h=0;
    row.illustration=decode(file,w,h,16*1024*1024-embeddedPixels);
    ++embeddedCount;
    embeddedPixels+=size_t(w)*h;
    row.imageWidth=std::min(float(w),std::max(1.f,available-row.offset));
    row.h=row.imageWidth*h/w;
    return true;
} catch (...) { return false; }
void Browser::magnify(float factor) {
    zoom=factor?std::clamp(zoom*factor,0.1f,16.f):1;
    if (!factor) panX=panY=0;
}
void Browser::format() {
    if (!document.markdown) return;
    source=!source;
    document.format(!source);
    rows.clear();
    scroll=measured=extent=0;
}
void Browser::copy(HWND window,bool path) try {
    if (path) {
        if (!clipboard::writeText(window,(selected.empty()?folder:selected).wstring())) throw std::runtime_error("无法复制路径");
        hint=L"已复制路径";
    } else if (image) {
        clipboard::copyBitmap(window,image.Get());
        hint=L"已复制图片";
    } else if (!document.source.empty()) {
        if (!clipboard::writeText(window,document.source)) throw std::runtime_error("无法复制文字");
        hint=L"已复制原文";
    }
} catch (const std::exception& e) { hint=wide(e.what()); }
Browser::Result Browser::key(HWND window,unsigned vk,bool ctrl,bool shift) {
    if (vk==VK_ESCAPE || (ctrl && shift && vk=='B')) return Result::exit;
    if (ctrl && vk=='O') return Result::pick;
    if (ctrl && vk=='C') copy(window,shift);
    else if (vk==VK_BACK) parent();
    else if (vk==VK_F5) browse(selected.empty()?folder:selected);
    else if (vk==VK_F4) format();
    else if (vk==VK_RETURN) {
        if (ctrl) return Result::terminal;
        if (index>=0 && items[index].directory) browse(selected);
    } else if (vk==VK_DOWN) step(1);
    else if (vk==VK_UP) step(-1);
    else if (image) {
        if (vk==VK_OEM_PLUS || vk==VK_ADD) magnify(1.25f);
        if (vk==VK_OEM_MINUS || vk==VK_SUBTRACT) magnify(0.8f);
        if (vk=='0') magnify(0);
        if (vk==VK_LEFT || vk==VK_RIGHT) step(vk==VK_LEFT?-1:1);
    } else {
        if (vk==VK_HOME) scroll=0;
        if (vk==VK_END) scroll=1e9f;
        if (vk==VK_PRIOR || vk==VK_NEXT) scroll=std::max(0.f,scroll+(vk==VK_PRIOR?-1.f:1.f)*body.h*0.85f);
    }
    return Result::stay;
}
Browser::Result Browser::mouse(HWND window,UINT msg,float x,float y) {
    auto hit=list.contains(x,y)?first+int((y-list.y)/(32*scale)):-1;
    int next=hit>=int(items.size())?-1:hit;
    if (msg==WM_MOUSEMOVE && !dragging && hover==next) return Result::unchanged;
    hover=next;
    if (msg==WM_LBUTTONUP && dragging) { dragging=false; ReleaseCapture(); }
    if (msg==WM_MOUSEMOVE && dragging) { panX+=x-prevX; panY+=y-prevY; prevX=x; prevY=y; }
    if (msg!=WM_LBUTTONDOWN && msg!=WM_LBUTTONDBLCLK) return Result::stay;
    if (close.contains(x,y)) return Result::exit;
    if (launch.contains(x,y)) return Result::terminal;
    if (choose.contains(x,y)) return Result::pick;
    if (up.contains(x,y)) parent();
    else if (hover>=0) {
        if (msg==WM_LBUTTONDBLCLK && items[hover].directory) browse(items[hover].path);
        else if (hover!=index) select(hover);
    } else if (mode.contains(x,y)) { if (image) magnify(0); else format(); }
    else if (image && minus.contains(x,y)) magnify(0.8f);
    else if (image && plus.contains(x,y)) magnify(1.25f);
    else if (image && body.contains(x,y)) {
        if (msg==WM_LBUTTONDBLCLK) magnify(0);
        else { dragging=true; prevX=x; prevY=y; SetCapture(window); }
    }
    return Result::stay;
}
void Browser::wheel(float x,int steps,bool ctrl) {
    if (x<list.w && !ctrl) first=std::clamp(first-3*steps,0,std::max(0,int(items.size())-visible));
    else if (image) magnify(std::pow(1.15f,float(steps)));
    else scroll=std::max(0.f,scroll-steps*64.f*scale);
}

void Browser::measure(Renderer& r,float available,float until) {
    if (available!=measured) { rows.clear(); measured=available; extent=0; embeddedPixels=embeddedCount=0; }
    float s=scale;
    while (extent<=until && rows.size()<document.blocks.size()) {
        auto& b=document.blocks[rows.size()];
        RowLayout row;
        bool table=b.kind==Block::table,plain=b.kind==Block::text,code=b.kind==Block::code;
        bool heading=b.kind==Block::heading;
        float size=heading?(b.level==1?28.f:b.level==2?22.f:18.f):plain || code?14.f:15.f;
        row.offset=plain?47*s:(b.indent*22+(b.quote?18:0))*s;
        if (heading && !rows.empty()) extent+=9*s;
        row.y=extent;
        if (embed(row,b,available)) {
            extent+=row.h+14*s;
            rows.push_back(std::move(row));
            continue;
        }
        auto textFormat=r.format(plain || code?L"Consolas":L"Segoe UI",size*s,heading || b.header);
        textFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        textFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        float maxHeight=size*s*1.36f;
        float padding=(table?10:code?14:0)*s;
        float cellWidth=std::max(10*s,(available-row.offset)/std::max(1,int(b.cells.size()))-padding*2);
        for (auto& part:b.cells) {
            Ptr<IDWriteTextLayout> layout;
            if (FAILED(r.fonts->CreateTextLayout(part.text.data(),UINT32(part.text.size()),textFormat.Get(),
                                                 cellWidth,10000000.f,&layout))) {
                throw std::runtime_error("排版失败");
            }
            for (auto& span:part.spans) {
                DWRITE_TEXT_RANGE range{span.start,span.length};
                switch (span.style) {
                    case Span::bold: layout->SetFontWeight(DWRITE_FONT_WEIGHT_BOLD,range); break;
                    case Span::italic: layout->SetFontStyle(DWRITE_FONT_STYLE_ITALIC,range); break;
                    case Span::link: layout->SetUnderline(TRUE,range); break;
                    case Span::strike: layout->SetStrikethrough(TRUE,range); break;
                    case Span::code:
                        layout->SetFontFamilyName(L"Consolas",range);
                        layout->SetFontSize(14*s,range);
                        break;
                }
            }
            DWRITE_TEXT_METRICS metrics{};
            if (SUCCEEDED(layout->GetMetrics(&metrics))) maxHeight=std::max(maxHeight,metrics.height);
            row.cells.push_back(std::move(layout));
        }
        row.h=b.kind==Block::rule?4*s:maxHeight+(table?14:code?24:0)*s;
        extent+=row.h+(table?0:plain?2:b.indent?5:heading?16:12)*s;
        rows.push_back(std::move(row));
    }
}
void Browser::drawDocument(Renderer& r,const Settings& t) {
    float s=scale;
    float margin=(document.markdown && !source?28:12)*s;
    float w=std::min(900*s,std::max(40*s,body.w-margin*2));
    float left=body.x+(body.w-w)/2;
    measure(r,w,scroll+body.h*1.5f);
    limit=std::max(0.f,extent+38*s-body.h);
    scroll=std::clamp(scroll,0.f,limit);
    float top=body.y+18*s-scroll;
    Ptr<ID2D1SolidColorBrush> link,codeBrush;
    r.target->CreateSolidColorBrush(D2D1::ColorF(t.light()?0x0969DA:0x61AAFF),&link);
    r.target->CreateSolidColorBrush(D2D1::ColorF(t.accent),&codeBrush);
    auto it=std::lower_bound(rows.begin(),rows.end(),body.y-top,[](auto& row,float y) {return row.y+row.h<y;});
    for (;it!=rows.end();++it) {
        auto& row=*it;
        auto& b=document.blocks[size_t(it-rows.begin())];
        float y=top+row.y,x=left+row.offset,remaining=w-row.offset;
        if (y>=body.y+body.h) break;
        bool table=b.kind==Block::table,code=b.kind==Block::code;
        if (row.illustration) {
            Ptr<ID2D1Bitmap> printed;
            auto& art=r.printTarget?printed:row.cached;
            if (art || SUCCEEDED(r.target->CreateBitmapFromWicBitmap(row.illustration.Get(),nullptr,&art)))
                r.target->DrawBitmap(art.Get(),D2D1::RectF(x,y,x+row.imageWidth,y+row.h));
            continue;
        }
        if (b.kind==Block::rule) { r.fill({x,y,remaining,2*s},t.surface(20)); continue; }
        if (b.kind==Block::heading && b.level<=2)
            r.fill({x,y+row.h+4*s,remaining,s},t.surface(16));
        if (b.quote) r.rounded({left,y,4*s,row.h},2*s,t.surface(35));
        if (b.kind==Block::text)
            r.code(std::to_wstring(b.level),{left,y,43*s,19*s},t.surface(50));
        if (!b.marker.empty()) r.strong(b.marker,{x-22*s,y,24*s,20*s},t.accent);
        if (code) r.rounded({x,y,remaining,row.h},7*s,t.surface(6));
        if (table) {
            r.fill({x,y,remaining,row.h},t.surface(19));
            r.fill({x+s,y+s,remaining-2*s,row.h-2*s},t.surface(b.header?9:b.alternate?4:0));
        }
        float cw=remaining/std::max(1,int(row.cells.size()));
        for (size_t i=0;i<row.cells.size();++i) {
            auto& part=b.cells[i];
            auto layout=row.cells[i].Get();
            if (table && i) r.fill({x+i*cw,y,s,row.h},t.surface(19));
            float tx=x+i*cw+(table?10:code?14:0)*s,ty=y+(table?7:code?12:0)*s;
            for (auto& style:part.spans) {
                if (style.style==Span::link || style.style==Span::code)
                    layout->SetDrawingEffect(style.style==Span::link?link.Get():codeBrush.Get(),{style.start,style.length});
            }
            r.brush->SetColor(D2D1::ColorF(b.quote?t.surface(72):t.foreground));
            r.target->DrawTextLayout({tx,ty},layout,r.brush.Get());
            if (!part.spans.empty()) layout->SetDrawingEffect(nullptr,{0,UINT32(part.text.size())});
        }
    }
    if (limit>0) {
        float length=extent;
        if (rows.size()<document.blocks.size()) length*=float(document.blocks.size())/std::max(1.f,float(rows.size()));
        float h=std::max(16*s,body.h*body.h/(length+38*s));
        float fraction=scroll/std::max(1.f,length+38*s-body.h);
        r.rounded({body.x+body.w-5*s,body.y+(body.h-h)*fraction,4*s,h},2*s,t.surface(40));
    }
}
void Browser::drawImage(Renderer& r,const Settings& t) {
    float fit=std::min({1.f,(body.w-32*scale)/width,(body.h-32*scale)/height});
    float k=std::max(0.001f,fit)*zoom;
    float w=k*width,h=k*height;
    auto bound=[](float v,float a) {return std::clamp(v,-std::max(a,0.f),std::max(a,0.f));};
    panX=bound(panX,(w-body.w)/2+16*scale);
    panY=bound(panY,(h-body.h)/2+16*scale);
    Rect target{body.x+(body.w-w)/2+panX,body.y+(body.h-h)/2+panY,w,h};
    if (!bitmap || r.printTarget) {
        bitmap.Reset();
        if (FAILED(r.target->CreateBitmapFromWicBitmap(image.Get(),nullptr,&bitmap))) {
            r.text(L"当前设备无法显示此尺寸的图片",body,t.foreground);
            return;
        }
    }
    r.fill(target,t.surface(9));
    r.target->DrawBitmap(bitmap.Get(),target.bounds(),1,k>=3?D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR:
                         D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    if (r.printTarget) bitmap.Reset();
    percent=int(std::round(k*100));
}

void Browser::draw(Renderer& r,Rect client,const Settings& t) {
    if (generation!=r.generation) {
        generation=r.generation;
        bitmap.Reset();
        for (auto& row:rows) row.cached.Reset();
    }
    float s=r.scale,w=client.w,h=client.h;
    if (s!=scale) { scale=s; measured=0; }
    bool narrow=w<660*s;
    float sidebar=narrow?std::min(166*s,w*0.34f):std::clamp(w*0.24f,214*s,300*s);
    float top=50*s,foot=30*s,bar=42*s;
    area=client;
    list={0,top+bar,sidebar,std::max(1.f,h-top-bar-foot)};
    body={sidebar+s,top+bar,std::max(1.f,w-sidebar-s),list.h};
    int capacity=std::max(1,int(list.h/(32*s)));
    if (visible!=capacity) { visible=capacity; reveal(); }
    auto ink=t.foreground,muted=t.surface(67),line=t.surface(14),accent=t.accent;
    r.fill(client,t.background);
    r.fill({0,0,w,top},t.surface(5));
    r.fill({0,top,sidebar,h-top},t.surface(3));
    r.fill({0,top-s,w,s},line);
    r.fill({sidebar,top,s,h-top},line);
    up={10*s,9*s,32*s,32*s};
    close={w-40*s,9*s,32*s,32*s};
    launch=w>485*s?Rect{w-180*s,9*s,130*s,32*s}:Rect{};
    choose={w-(launch.w?270:128)*s,9*s,80*s,32*s};
    r.rounded(up,6*s,t.surface(11));
    r.icon(Icon::Up,up,ink);
    r.icon(Icon::Folder,{48*s,9*s,32*s,32*s},accent);
    auto path=folder.wstring();
    if (narrow && !folder.filename().empty()) path=folder.filename().wstring();
    r.text(path,{84*s,0,choose.x-94*s,top},ink);
    r.rounded(choose,6*s,t.surface(12));
    r.strong(L"打开文件",{choose.x+12*s,choose.y,68*s,choose.h},ink);
    if (launch.w) {
        r.rounded(launch,6*s,accent);
        r.icon(Icon::Terminal,{launch.x+5*s,launch.y,28*s,launch.h},t.background);
        r.strong(L"在此打开终端",{launch.x+35*s,launch.y,93*s,launch.h},t.background);
    }
    r.icon(Icon::Close,close,muted);
    r.strong(L"文件",{16*s,top,48*s,bar},ink);
    r.code(std::to_wstring(items.size())+(items.size()==20000?L"+":L""),{57*s,top,sidebar-62*s,bar},muted);
    r.target->PushAxisAlignedClip(list.bounds(),D2D1_ANTIALIAS_MODE_ALIASED);
    for (int i=first;i<std::min(first+visible+1,int(items.size()));++i) {
        auto& item=items[i];
        float y=list.y+(i-first)*32*s;
        if (i==index || i==hover)
            r.rounded({7*s,y,sidebar-14*s,30*s},5*s,i==index?accent:ink,i==index?0.15f:0.07f);
        if (i==index) r.rounded({7*s,y+6*s,3*s,18*s},1.5f*s,accent);
        auto ext=extension(item.path);
        Rect icon{12*s,y,30*s,30*s};
        if (item.directory) r.icon(Icon::Folder,icon,t.light()?0x936100:0xEEC579);
        else {
            bool md=ext==L".md" || ext==L".markdown";
            auto stamp=md?L"M↓":picture(item.path)?L"▧":L"≡";
            r.code(stamp,{20*s,y,22*s,30*s},md?accent:picture(item.path)?t.ansi[4]:muted);
        }
        r.text(item.path.filename().wstring(),{44*s,y,sidebar-55*s,30*s},i==index?accent:ink);
    }
    if (int(items.size())>visible) {
        auto thumb=std::max(14*s,list.h*visible/items.size());
        r.rounded({sidebar-4*s,list.y+(list.h-thumb)*first/(items.size()-visible),3*s,thumb},s,t.surface(23));
    }
    r.target->PopAxisAlignedClip();
    auto name=selected.empty()?L"文件预览":selected.filename().wstring();
    bool controls=body.w>350*s && (document.markdown || image);
    float available=body.w-(controls?180:30)*s;
    r.text(name,{body.x+18*s,top,available,bar},ink);
    r.fill({body.x,top+bar-s,body.w,s},line);
    mode=minus=plus={};
    r.target->PushAxisAlignedClip(body.bounds(),D2D1_ANTIALIAS_MODE_ALIASED);
    try {
        if (!error.empty() || index<0 || items[index].directory || (!image && document.blocks.empty())) {
            auto message=!error.empty()?error:index<0?L"选择左侧文件查看内容":
                items[index].directory?L"双击或按 Enter 进入文件夹":L"空文件";
            r.icon(Icon::Folder,{body.x+20*s,body.y+24*s,32*s,34*s},accent);
            r.text(message,{body.x+57*s,body.y+24*s,body.w-70*s,34*s},muted);
        } else if (image) drawImage(r,t);
        else drawDocument(r,t);
    } catch (const std::exception& ex) { error=wide(ex.what()); }
    r.target->PopAxisAlignedClip();
    if (controls) {
        if (image) {
            minus={w-148*s,top+7*s,31*s,28*s};
            plus={w-42*s,top+7*s,31*s,28*s};
            mode={w-112*s,top+7*s,65*s,28*s};
            for (auto rect:{minus,mode,plus}) r.rounded(rect,5*s,t.surface(9));
            r.strong(L"−",{minus.x+10*s,minus.y,20*s,minus.h},ink);
            r.icon(Icon::Plus,plus,ink);
            r.code(std::to_wstring(percent)+L"%",{mode.x+13*s,mode.y,mode.w-14*s,mode.h},ink);
        } else {
            mode={w-125*s,top+7*s,112*s,28*s};
            r.rounded(mode,5*s,t.surface(9));
            r.text(source?L"查看预览    F4":L"查看源码    F4",{mode.x+14*s,mode.y,97*s,mode.h},ink);
        }
    }
    r.fill({0,h-foot,w,foot},t.surface(5));
    r.fill({0,h-foot,w,s},line);
    r.text(hint.empty()?(info.empty()?L"↑ ↓ 选择文件    Enter 打开目录":info):hint,
           {16*s,h-foot,(narrow?w-24*s:w-376*s),foot},muted);
    if (!narrow) {
        auto keys=image?L"滚轮缩放     拖动平移     Ctrl+C 复制     Esc 关闭":
                        L"Ctrl+O 打开     Ctrl+C 复制     Esc 返回终端";
        r.text(keys,{w-338*s,h-foot,326*s,foot},muted);
    }
}
