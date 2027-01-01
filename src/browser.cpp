#include "browser.hpp"
#include "clipboard.hpp"
#include "picker.hpp"
#include <commdlg.h>
#include <algorithm>
#include <cmath>
#include <cwctype>
#include <stdexcept>
#include <utility>

namespace fs=std::filesystem;
namespace {
std::wstring extension(const fs::path& path) {
    auto ext=path.extension().wstring();
    for (auto& c:ext) c=wchar_t(std::towlower(c));
    return ext;
}
HRESULT upload(ID2D1RenderTarget* target,const Raster& image,ID2D1Bitmap** out) {
    auto props=D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED));
    return target->CreateBitmap(D2D1::SizeU(image.width,image.height),image.pixels.data(),image.width*4,props,out);
}
void check(HRESULT result) {
    if (FAILED(result)) throw std::runtime_error("无法解码图片或格式不受支持");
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
    o.lpstrFilter=L"文本、源码、Markdown 和图片\0*.txt;*.md;*.markdown;*.log;*.cpp;*.h;*.hpp;*.c;*.py;*.ps1;*.js;*.ts;*.xml;*.json;*.toml;*.yaml;*.yml;*.ini;*.sh;*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff;*.webp;*.ico\0所有文件\0*.*\0";
    o.Flags=OFN_EXPLORER|OFN_FILEMUSTEXIST|OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&o)) browse(buffer.c_str());
}
void Browser::browse(const Path& requested,const Path& focus,bool refresh) {
    ++revision;
    loader.submit(owner,{PreviewRequest::list,requested,focus,0,false,refresh});
    interrupted=interrupted || (loading && !listing);
    pending=refresh?Travel::refresh:Travel::open;
    open=listing=loading=true;
    hint.clear();
}
void Browser::navigate(Travel move) {
    if (listing) return;
    if (auto target=trail.target(move)) {
        browse(target->folder,target->selected);
        pending=move;
    } else hint=move==Travel::back?L"已经是最早的目录":L"已经是最新的目录";
}
void Browser::location() try {
    if (listing) return;
    auto stamp=revision;
    auto current=folder;
    std::vector<Path> destinations;
    auto id=showPicker(owner,*theme,L"转到路径",L"输入文件或文件夹路径，或选择上级目录",
        [&](std::wstring_view value,bool) {
            destinations.clear();
            PickerRows result;
            if (value.size()>1 && value.front()==L'"' && value.back()==L'"') {
                value.remove_prefix(1);
                value.remove_suffix(1);
            }
            if (!value.empty()) {
                Path path(value);
                if (!path.has_root_name() || path.is_absolute()) {
                    auto destination=(current/path).lexically_normal();
                    destinations.push_back(destination);
                    result.push_back({1,destination.wstring(),L"打开",{}});
                }
            }
            if (value.empty() || value==current.native()) {
                for (auto at=current;at.has_parent_path() && at!=at.parent_path() && destinations.size()<32;) {
                    at=at.parent_path();
                    destinations.push_back(at);
                    result.push_back({unsigned(destinations.size()),at.wstring(),L"上级",{}});
                }
            }
            return result;
        },current.native(),nullptr,L"打开",32767);
    if (open && revision==stamp && id && id<=destinations.size() && destinations[id-1]!=folder)
        browse(destinations[id-1]);
} catch (const std::exception& e) { hint=wide(e.what()); }
void Browser::parent() {
    if (!folder.empty() && folder!=folder.root_path()) browse(folder.parent_path(),folder);
}
void Browser::dismiss() {
    loader.cancel();
    requestedPage=0;
    pageCount=1;
    open=listing=loading=interrupted=false;
    trail={};
    hovered=nullptr;
    items.clear();
    selected.clear();
    folder.clear();
    index=hover=-1;
    first=0;
    resetPreview();
}
std::wstring Browser::title() const {
    if (loading) return L"正在加载…";
    auto name=(selected.empty()?folder:selected).filename().wstring();
    if (name.empty()) name=folder.wstring();
    if (pageCount>1) name+=L" ["+std::to_wstring(requestedPage+1)+L"/"+std::to_wstring(pageCount)+L"]";
    if (source) name+=L" · 源码";
    if (!matches.empty()) name+=L" · 匹配 "+std::to_wstring(currentHit+1)+L"/"+std::to_wstring(matches.size());
    if (image && zoom==1) name+=L" · 100%";
    return name+L"  ·  文件预览";
}
void Browser::receive() {
    auto out=loader.take();
    if (!open || !out) return;
    loading=listing=false;
    if (out->listing) {
        bool resume=std::exchange(interrupted,false);
        auto move=std::exchange(pending,Travel::open);
        auto target=trail.target(move);
        if (!out->error.empty() || (target && target->folder!=out->folder)) {
            if (resume) requestFile(requestedPage,source);
            hint=L"访问失败，请检查路径或权限";
            if (folder.empty()) error=hint;
            return;
        }
        auto previous=visit();
        auto restore=target?*target:move==Travel::refresh?previous:Visit{};
        trail.commit(previous,out->folder,move);
        folder=std::move(out->folder);
        items=std::move(out->items);
        first=0;
        hover=-1;
        select(out->index,&restore);
        return;
    }
    document=std::move(out->document);
    requestedPage=document.page;
    pageCount=document.pages;
    image=std::move(out->image);
    if (image) { width=image->width; height=image->height; }
    illustrations=std::move(out->illustrations);
    error=std::move(out->error);
    info=std::move(out->info);
    hint.clear();
}
void Browser::reveal() {
    if (index>=0) first=std::clamp(first,std::max(0,index-visible+1),index);
    first=std::clamp(first,0,std::max(0,int(items.size())-visible));
}
void Browser::select(int i,const Visit* restore) {
    index=i;
    reveal();
    selected=i<0?Path{}:items[i].path;
    requestedPage=0;
    pageCount=1;
    if (index<0 || items[index].directory) {
        loader.cancel();
        resetPreview();
        listing=loading=false;
    } else if (restore && restore->selected==selected) requestFile(restore->page,restore->source);
    else requestFile(0,false);
}
void Browser::step(int by) {
    if (!items.empty()) select(std::clamp(index+by,0,int(items.size())-1));
}
void Browser::resetPreview() {
    ++revision;
    matches.clear();
    query.clear();
    seekHit=false;
    source=dragging=false;
    width=height=0;
    measured=extent=scroll=limit=panX=panY=0;
    zoom=0;
    rows.clear();
    image.reset();
    illustrations.clear();
    bitmap.Reset();
    document={};
    error.clear();
    hint.clear();
    info.clear();
}
void Browser::requestFile(uintmax_t page,bool asSource) {
    resetPreview();
    loading=true;
    source=asSource;
    requestedPage=page;
    loader.submit(owner,{PreviewRequest::file,selected,{},page,asSource});
}
float Browser::imageScale() const {
    if (zoom>0) return zoom;
    return std::max(0.001f,std::min({1.f,(body.w-32*scale)/width,(body.h-32*scale)/height}));
}
void Browser::magnify(float factor) {
    if (!factor) { zoom=panX=panY=0; return; }
    float old=imageScale();
    zoom=std::clamp(old*factor,0.001f,16.f);
    panX*=zoom/old;
    panY*=zoom/old;
}
void Browser::format() {
    if (!document.markdown) return;
    requestFile(0,!source);
}
void Browser::jump(size_t which) {
    currentHit=which;
    seekHit=true;
    hint=L"匹配 "+std::to_wstring(which+1)+L" / "+std::to_wstring(matches.size())+
        (matches.size()==10000?L"+":L"")+L"    F3 下一处    Shift+F3 上一处    Esc 清除";
}
void Browser::locate(bool files) try {
    if (listing || (!files && loading)) return;
    if (!files && document.blocks.empty()) { hint=L"请先打开文本、源码或 Markdown"; return; }
    // The picker pumps window messages. Discard a choice if the underlying
    // file or folder was replaced while the dialog was open.
    auto stamp=revision;
    if (files) {
        auto id=showPicker(owner,*theme,L"定位文件",L"按名称筛选当前目录，显示前 200 项",
            [&](std::wstring_view keyword,bool) {
                PickerRows choices;
                for (size_t i=0;i<items.size() && choices.size()<200;++i) {
                    auto name=items[i].path.filename().wstring();
                    if (!matchesTerms(name,keyword)) continue;
                    auto group=items[i].directory?L"目录":isPicture(items[i].path)?L"图片":L"文件";
                    choices.push_back({unsigned(i+1),std::move(name),group,{}});
                }
                return choices;
            });
        if (open && revision==stamp && id && id<=items.size()) {
            if (items[id-1].directory) browse(items[id-1].path);
            else select(int(id-1));
        }
        return;
    }
    std::wstring keyword;
    std::vector<TextHit> found;
    bool matchCase=sensitive;
    auto id=showPicker(owner,*theme,L"查找本页文字",L"显示前 200 处，F3 继续查找",
        [&](std::wstring_view input,bool exact) {
            keyword=input;
            found=document.findText(input,exact);
            std::erase_if(found,[&](auto& hit){ return illustrations.contains(hit.block); });
            PickerRows choices;
            for (size_t i=0;i<std::min<size_t>(found.size(),200);++i) {
                auto hit=found[i];
                const auto& block=document.blocks[hit.block];
                const auto& text=block.cells[hit.cell].text;
                size_t start=hit.start>12?hit.start-12:0;
                if (start && text[start]>=0xdc00 && text[start]<=0xdfff) --start;
                auto snippet=text.substr(start,96);
                if (!snippet.empty() && snippet.back()>=0xd800 && snippet.back()<=0xdbff) snippet.pop_back();
                for (auto& ch:snippet) if (ch<L' ') ch=L' ';
                if (start) snippet.insert(0,L"…");
                std::wstring label=block.kind==Block::text?L"行 ":L"段 ";
                label+=std::to_wstring(hit.block+1);
                choices.push_back({unsigned(i+1),std::move(snippet),std::move(label),{}});
            }
            return choices;
        },query,&matchCase);
    if (open && revision==stamp && id && id<=found.size()) {
        query=std::move(keyword);
        matches=std::move(found);
        sensitive=matchCase;
        jump(id-1);
    }
} catch (const std::exception& e) { hint=wide(e.what()); }
void Browser::copy(HWND window,bool path) try {
    if (path) {
        if (!clipboard::writeText(window,(selected.empty()?folder:selected).wstring())) throw std::runtime_error("无法复制路径");
        hint=L"已复制路径";
    } else if (image) {
        Ptr<IWICImagingFactory> factory;
        Ptr<IWICBitmap> copy;
        check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)));
        check(factory->CreateBitmapFromMemory(width,height,GUID_WICPixelFormat32bppPBGRA,width*4,
            UINT(image->pixels.size()),const_cast<BYTE*>(image->pixels.data()),&copy));
        clipboard::copyBitmap(window,copy.Get());
        hint=L"已复制图片";
    } else if (!document.source.empty()) {
        if (!clipboard::writeText(window,document.source)) throw std::runtime_error("无法复制文字");
        hint=pageCount>1?L"已复制本页原文":L"已复制原文";
    }
} catch (const std::exception& e) { hint=wide(e.what()); }
Browser::Result Browser::key(HWND window,unsigned vk,bool ctrl,bool shift,bool alt) {
    if (vk==VK_ESCAPE && !matches.empty()) {
        matches.clear();
        seekHit=false;
        hint.clear();
        return Result::stay;
    }
    if (vk==VK_ESCAPE) return Result::exit;
    if (ctrl && vk=='O') return Result::pick;
    if (listing) return Result::unchanged;
    if (alt && !ctrl && (vk==VK_LEFT || vk==VK_RIGHT || vk==VK_UP)) {
        if (vk==VK_UP) parent();
        else navigate(vk==VK_LEFT?Travel::back:Travel::forward);
        return Result::stay;
    }
    if (ctrl && vk=='L') { location(); return Result::stay; }
    if (ctrl && (vk=='P' || vk=='F')) { locate(vk=='P'); return Result::stay; }
    if (vk==VK_F3) {
        if (matches.empty()) locate(false);
        else jump((currentHit+(shift?matches.size()-1:1))%matches.size());
        return Result::stay;
    }
    if (pageCount>1 && (vk==VK_F7 || vk==VK_F8)) {
        vk=vk==VK_F7?VK_PRIOR:VK_NEXT;
        ctrl=true;
    }
    if (ctrl && pageCount>1 && (vk==VK_HOME || vk==VK_END || vk==VK_NEXT || vk==VK_PRIOR)) {
        auto page=vk==VK_HOME?uintmax_t(0):vk==VK_END?pageCount-1:
            vk==VK_NEXT?std::min(requestedPage+1,pageCount-1):requestedPage?requestedPage-1:0;
        if (page!=requestedPage) requestFile(page,false);
        return Result::stay;
    }
    if (ctrl && vk=='C') copy(window,shift);
    else if (vk==VK_BACK) parent();
    else if (vk==VK_F5 && !folder.empty()) browse(folder,selected,true);
    else if (vk==VK_F4) format();
    else if (vk==VK_RETURN) {
        if (ctrl && !folder.empty()) return Result::terminal;
        if (index>=0 && items[index].directory) browse(selected);
    } else if (vk==VK_DOWN) step(1);
    else if (vk==VK_UP) step(-1);
    else if (image) {
        if (vk==VK_OEM_PLUS || vk==VK_ADD) magnify(1.25f);
        if (vk==VK_OEM_MINUS || vk==VK_SUBTRACT) magnify(0.8f);
        if (vk=='0' || vk==VK_NUMPAD0) magnify(0);
        if (vk=='1' || vk==VK_NUMPAD1) { zoom=1; panX=panY=0; }
        if (vk==VK_LEFT || vk==VK_RIGHT) step(vk==VK_LEFT?-1:1);
    } else {
        if (vk==VK_HOME) scroll=0;
        if (vk==VK_END) scroll=1e9f;
        if (vk==VK_PRIOR || vk==VK_NEXT) scroll=std::max(0.f,scroll+(vk==VK_PRIOR?-1.f:1.f)*body.h*0.85f);
    }
    return Result::stay;
}
const Rect* Browser::control(float x,float y) const {
    if (close.contains(x,y)) return &close;
    if (choose.contains(x,y)) return &choose;
    if (listing) return nullptr;
    if (back.contains(x,y) && trail.target(Travel::back)) return &back;
    if (forward.contains(x,y) && trail.target(Travel::forward)) return &forward;
    if (up.contains(x,y) && !folder.empty() && folder!=folder.root_path()) return &up;
    if (launch.contains(x,y) && !folder.empty()) return &launch;
    for (auto rect:{&address,&fileSearch,&textSearch,&mode,&minus,&plus})
        if (rect->contains(x,y)) return rect;
    return nullptr;
}
bool Browser::clickable(float x,float y) const {
    return control(x,y) || (!listing && list.contains(x,y) &&
        first+int((y-list.y)/(32*scale))<int(items.size()));
}
Browser::Result Browser::mouse(HWND window,UINT msg,float x,float y) {
    auto hit=list.contains(x,y)?first+int((y-list.y)/(32*scale)):-1;
    int next=hit>=int(items.size())?-1:hit;
    auto button=control(x,y);
    if (msg==WM_MOUSEMOVE && !dragging && hover==next && hovered==button) return Result::unchanged;
    hovered=button;
    hover=next;
    if (msg==WM_LBUTTONUP && dragging) { dragging=false; ReleaseCapture(); }
    if (msg==WM_MOUSEMOVE && dragging) { panX+=x-prevX; panY+=y-prevY; prevX=x; prevY=y; }
    if (msg!=WM_LBUTTONDOWN && msg!=WM_LBUTTONDBLCLK) return Result::stay;
    if (close.contains(x,y)) return Result::exit;
    if (choose.contains(x,y)) return Result::pick;
    if (listing) return Result::unchanged;
    if (!folder.empty() && launch.contains(x,y)) return Result::terminal;
    if (button==&back) navigate(Travel::back);
    else if (button==&forward) navigate(Travel::forward);
    else if (button==&address) location();
    else if (fileSearch.contains(x,y)) locate(true);
    else if (textSearch.contains(x,y)) locate(false);
    else if (up.contains(x,y)) parent();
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
void Browser::wheel(float x,float y,int steps,bool ctrl) {
    if (x<list.w && !ctrl) first=std::clamp(first-3*steps,0,std::max(0,int(items.size())-visible));
    else if (image) {
        auto old=imageScale();
        magnify(std::pow(1.15f,float(steps)));
        if (body.contains(x,y)) {
            float adjustment=1-zoom/old;
            panX+=(x-body.x-body.w/2)*adjustment;
            panY+=(y-body.y-body.h/2)*adjustment;
        }
    }
    else scroll=std::max(0.f,scroll-steps*64.f*scale);
}

void Browser::measure(Renderer& r,float available,float until) {
    if (available!=measured) { rows.clear(); measured=available; extent=0; }
    float s=scale;
    auto stop=rows.size()+128;
    while (extent<=until && rows.size()<document.blocks.size() && rows.size()<stop) {
        auto& b=document.blocks[rows.size()];
        RowLayout row;
        bool table=b.kind==Block::table,plain=b.kind==Block::text,code=b.kind==Block::code;
        bool heading=b.kind==Block::heading;
        float size=heading?(b.level==1?28.f:b.level==2?22.f:18.f):plain || code?14.f:15.f;
        row.offset=plain?47*s:(b.indent*22+(b.quote?18:0))*s;
        if (heading && !rows.empty()) extent+=9*s;
        row.y=extent;
        if (auto it=illustrations.find(rows.size());it!=illustrations.end()) {
            row.illustration=it->second;
            row.imageWidth=std::min(float(it->second->width),std::max(1.f,available-row.offset));
            row.h=row.imageWidth*it->second->height/it->second->width;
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
                    case Span::keyword: case Span::number: case Span::comment: case Span::literal: case Span::property: break;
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
void Browser::highlight(Renderer& r,const Settings& t,IDWriteTextLayout* layout,float x,float y) {
    // A hit may wrap over several visual lines or cross a styled text run.
    std::vector<DWRITE_HIT_TEST_METRICS> regions(8);
    UINT32 count=0;
    auto get=[&]{
        return layout->HitTestTextRange(matches[currentHit].start,UINT32(query.size()),x,y,
                                        regions.data(),UINT32(regions.size()),&count);
    };
    if (FAILED(get())) {
        if (count<=regions.size()) return;
        regions.resize(count);
        if (FAILED(get())) return;
    }
    for (UINT32 i=0;i<count;++i) {
        auto& region=regions[i];
        r.fill({region.left,region.top,region.width,region.height},t.accent,0.35f);
    }
}
void Browser::drawDocument(Renderer& r,const Settings& t) {
    float s=scale;
    float margin=(document.markdown && !source?28:12)*s;
    float w=std::min(900*s,std::max(40*s,body.w-margin*2));
    float left=body.x+(body.w-w)/2;
    if (w!=measured && !matches.empty()) seekHit=true;
    bool distant=seekHit && !matches.empty() && (w!=measured || matches[currentHit].block>=rows.size());
    measure(r,w,distant?1e9f:scroll+body.h*1.5f);
    if (seekHit && !matches.empty()) {
        auto hit=matches[currentHit];
        if (hit.block>=rows.size()) InvalidateRect(owner,nullptr,FALSE);
        else {
            const auto& row=rows[hit.block];
            float x=0,y=0;
            DWRITE_HIT_TEST_METRICS metrics{};
            if (hit.cell<row.cells.size())
                row.cells[hit.cell]->HitTestTextPosition(hit.start,FALSE,&x,&y,&metrics);
            scroll=std::max(0.f,row.y+y+18*s-body.h*0.35f);
            seekHit=false;
            if (rows.size()<document.blocks.size() && scroll+body.h>extent) InvalidateRect(owner,nullptr,FALSE);
        }
    }
    limit=std::max(0.f,extent+38*s-body.h);
    // Keep the requested position across frames while measuring a distant End.
    float displayed=std::clamp(scroll,0.f,limit);
    if (scroll>limit && rows.size()<document.blocks.size()) InvalidateRect(owner,nullptr,FALSE);
    else scroll=displayed;
    float top=body.y+18*s-displayed;
    Ptr<ID2D1SolidColorBrush> brushes[Span::property+1];
    auto brush=[&](Span::Style style) -> ID2D1SolidColorBrush* {
        auto& item=brushes[style];
        if (item) return item.Get();
        uint32_t color=t.accent;
        switch (style) {
            case Span::keyword: color=t.light()?0xA626A4:0xD2A8FF; break;
            case Span::comment: color=t.surface(65); break;
            case Span::literal: color=t.light()?0x116329:0xA5D6A7; break;
            case Span::number: color=t.light()?0x953800:0xFFB86C; break;
            case Span::link: case Span::property: color=t.light()?0x0969DA:0x79C0FF; break;
            default: break;
        }
        r.target->CreateSolidColorBrush(D2D1::ColorF(color),&item);
        return item.Get();
    };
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
            if (art || SUCCEEDED(upload(r.target,*row.illustration,&art)))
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
            if (!matches.empty() && matches[currentHit].block==size_t(it-rows.begin()) &&
                matches[currentHit].cell==i) highlight(r,t,layout,tx,ty);
            for (auto& style:part.spans) {
                if (style.style==Span::link || style.style==Span::code || style.style>=Span::keyword)
                    layout->SetDrawingEffect(brush(style.style),{style.start,style.length});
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
        float fraction=displayed/std::max(1.f,length+38*s-body.h);
        r.rounded({body.x+body.w-5*s,body.y+(body.h-h)*fraction,4*s,h},2*s,t.surface(40));
    }
}
void Browser::drawImage(Renderer& r,const Settings& t) {
    float k=imageScale();
    float w=k*width,h=k*height;
    auto bound=[](float v,float a) {return std::clamp(v,-std::max(a,0.f),std::max(a,0.f));};
    panX=bound(panX,(w-body.w)/2+16*scale);
    panY=bound(panY,(h-body.h)/2+16*scale);
    Rect target{body.x+(body.w-w)/2+panX,body.y+(body.h-h)/2+panY,w,h};
    if (k==1) { target.x=std::round(target.x); target.y=std::round(target.y); }
    Ptr<ID2D1Bitmap> printed;
    auto& pixels=r.printTarget?printed:bitmap;
    if (!pixels) {
        if (FAILED(upload(r.target,*image,&pixels))) {
            r.text(L"当前设备无法显示此尺寸的图片",body,t.foreground);
            return;
        }
    }
    r.fill(target,t.surface(9));
    r.target->DrawBitmap(pixels.Get(),target.bounds(),1,k==1 || k>=3?D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR:
                         D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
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
    back={8*s,9*s,32*s,32*s};
    forward={42*s,9*s,32*s,32*s};
    up={76*s,9*s,32*s,32*s};
    close={w-40*s,9*s,32*s,32*s};
    launch=w>=565*s?Rect{w-180*s,9*s,130*s,32*s}:Rect{};
    choose={w-(launch.w?270:128)*s,9*s,80*s,32*s};
    address={115*s,9*s,std::max(0.f,choose.x-125*s),32*s};
    auto nav=[&](const Rect& rect,Icon icon,bool enabled) {
        if (enabled && hovered==&rect) r.rounded(rect,6*s,t.surface(14));
        r.icon(icon,rect,enabled?ink:t.surface(38));
    };
    nav(back,Icon::Back,!listing && trail.target(Travel::back));
    nav(forward,Icon::Forward,!listing && trail.target(Travel::forward));
    nav(up,Icon::Up,!listing && !folder.empty() && folder!=folder.root_path());
    r.rounded(address,6*s,t.surface(hovered==&address?15:9));
    auto path=folder.empty()?std::wstring(L"转到路径"):folder.wstring();
    float inset=9*s;
    if (address.w>155*s) {
        r.icon(Icon::Folder,{address.x+2*s,9*s,32*s,32*s},accent);
        inset=36*s;
    } else if (!folder.filename().empty()) path=folder.filename().wstring();
    r.draw(path,{address.x+inset,address.y,address.w-inset-8*s,address.h},ink,r.pathLabel.Get());
    r.rounded(choose,6*s,t.surface(hovered==&choose?19:12));
    r.strong(L"打开文件",{choose.x+12*s,choose.y,68*s,choose.h},ink);
    if (launch.w) {
        bool enabled=!listing && !folder.empty();
        r.rounded(launch,6*s,enabled?accent:t.surface(12));
        if (hovered==&launch) r.rounded(launch,6*s,ink,0.18f);
        r.icon(Icon::Terminal,{launch.x+5*s,launch.y,28*s,launch.h},enabled?t.background:muted);
        r.strong(L"在此打开终端",{launch.x+35*s,launch.y,93*s,launch.h},enabled?t.background:muted);
    }
    nav(close,Icon::Close,true);
    r.strong(L"文件",{16*s,top,48*s,bar},ink);
    fileSearch={sidebar-37*s,top+6*s,30*s,30*s};
    nav(fileSearch,Icon::Search,!listing);
    r.code(std::to_wstring(items.size())+(items.size()==20000?L"+":L""),{57*s,top,sidebar-96*s,bar},muted);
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
            auto stamp=md?L"M↓":isPicture(item.path)?L"▧":L"≡";
            r.code(stamp,{20*s,y,22*s,30*s},md?accent:isPicture(item.path)?t.ansi[4]:muted);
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
    textSearch={};
    if (!loading && !document.blocks.empty()) {
        textSearch={w-(controls?163:41)*s,top+6*s,30*s,30*s};
        nav(textSearch,Icon::Search,true);
    }
    float available=body.w-(controls?180:30)*s-(textSearch.w?30*s:0);
    r.text(name,{body.x+18*s,top,available,bar},ink);
    r.fill({body.x,top+bar-s,body.w,s},line);
    mode=minus=plus={};
    r.target->PushAxisAlignedClip(body.bounds(),D2D1_ANTIALIAS_MODE_ALIASED);
    try {
        if (loading) r.text(L"正在加载…",{body.x+24*s,body.y+24*s,body.w-48*s,40*s},muted);
        else if (!error.empty() || index<0 || items[index].directory || (!image && document.blocks.empty())) {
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
            for (auto rect:{&minus,&mode,&plus}) r.rounded(*rect,5*s,t.surface(hovered==rect?17:9));
            r.strong(L"−",{minus.x+10*s,minus.y,20*s,minus.h},ink);
            r.icon(Icon::Plus,plus,ink);
            r.code(std::to_wstring(percent)+L"%",{mode.x+13*s,mode.y,mode.w-14*s,mode.h},ink);
        } else {
            mode={w-125*s,top+7*s,112*s,28*s};
            r.rounded(mode,5*s,t.surface(hovered==&mode?17:9));
            r.text(source?L"查看预览    F4":L"查看源码    F4",{mode.x+14*s,mode.y,97*s,mode.h},ink);
        }
    }
    r.fill({0,h-foot,w,foot},t.surface(5));
    r.fill({0,h-foot,w,s},line);
    const wchar_t* help=hovered==&back?L"后退    Alt+←":hovered==&forward?L"前进    Alt+→":
        hovered==&up?L"上级目录    Alt+↑":hovered==&address?L"转到路径    Ctrl+L":
        hovered==&fileSearch?L"定位文件    Ctrl+P":hovered==&textSearch?L"查找本页文字    Ctrl+F":
        hovered==&close?L"返回终端    Esc":hovered==&choose?L"打开文件    Ctrl+O":
        hovered==&launch?L"在此打开终端    Ctrl+Enter":nullptr;
    auto status=loading?L"正在加载…":!hint.empty()?hint:help?help:info.empty()?L"↑ ↓ 选择文件    Enter 打开目录":info;
    r.text(status,{16*s,h-foot,(narrow?w-24*s:w-376*s),foot},muted);
    if (!narrow) {
        auto keys=pageCount>1?L"Ctrl+F 查找本页    F7 / F8 翻页    Ctrl+C 复制本页":
                  image?L"滚轮缩放    1 原始尺寸    0 适应窗口    Ctrl+C 复制":
                        L"Ctrl+P 定位文件    Ctrl+F 查找    Esc 返回终端";
        r.text(keys,{w-338*s,h-foot,326*s,foot},muted);
    }
}
