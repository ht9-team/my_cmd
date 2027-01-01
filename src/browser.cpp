#include "browser.hpp"
#include "clipboard.hpp"
#include "picker.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace {
HRESULT upload(ID2D1RenderTarget* target,const Raster& image,ID2D1Bitmap** out) {
    auto props=D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED));
    return target->CreateBitmap(D2D1::SizeU(image.width,image.height),image.pixels.data(),image.width*4,props,out);
}
void check(HRESULT result) {
    if (FAILED(result)) throw std::runtime_error("无法解码图片或格式不受支持");
}

}
void Browser::resetPreview() {
    ++revision;
    matches.clear();
    query.clear();
    seekHit=false;
    focusLine=0;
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
    focusLine=0;
    currentHit=which;
    seekHit=true;
    hint=L"匹配 "+std::to_wstring(which+1)+L" / "+std::to_wstring(matches.size())+
        (matches.size()==10000?L"+":L"")+L"    F3 下一处    Shift+F3 上一处    Esc 清除";
}
bool Browser::canGoToLine() const {
    return !loading && !document.blocks.empty() && document.blocks.front().kind==Block::text;
}
void Browser::goToLine() try {
    if (!canGoToLine()) { hint=L"请先打开文本或切到 Markdown 源码"; return; }
    auto stamp=revision;
    auto prompt=L"输入本页行号，范围 1 – "+std::to_wstring(document.blocks.size());
    auto chosen=showPicker(owner,*theme,L"转到行",prompt.c_str(),[&](std::wstring_view input,bool) {
        PickerRows choices;
        if (stamp!=revision || input.empty() || input.size()>9 || input.find_first_not_of(L"0123456789")!=input.npos)
            return choices;
        unsigned line=0;
        for (auto c:input) line=line*10+unsigned(c-L'0');
        if (line && line<=document.blocks.size()) {
            const auto& text=document.blocks[line-1].cells.front().text;
            choices.push_back({line,text.empty()?L"空行":text.substr(0,180),L"行 "+std::to_wstring(line),{}});
        }
        return choices;
    },{},nullptr,L"跳转",9);
    if (!open || stamp!=revision || !chosen || chosen>document.blocks.size()) return;
    matches.clear();
    focusLine=chosen;
    seekHit=true;
    hint=L"第 "+std::to_wstring(chosen)+L" 行    Ctrl+J 转到行    Esc 清除";
} catch (const std::exception& e) { hint=wide(e.what()); }

void Browser::locate(bool files) try {
    if (listing || (!files && loading)) return;
    if (!files && document.blocks.empty()) { hint=L"请先打开文本、源码或 Markdown"; return; }
    // The picker pumps window messages. Discard a choice if the underlying
    // file or folder was replaced while the dialog was open.
    auto stamp=revision;
    if (files) {
        tree.clear();
        auto id=showPicker(owner,*theme,L"定位文件",L"按名称筛选当前目录，显示前 200 项",
            [&](std::wstring_view keyword,bool) {
                PickerRows choices;
                for (size_t i=0;i<items.size() && choices.size()<200;++i) {
                    auto name=items[i].path.filename().wstring();
                    if (!matchesTerms(name,keyword)) continue;
                    auto group=items[i].directory?L"目录":isPicture(items[i].path)?L"图片":L"文件";
                    auto detail=items[i].directory?std::wstring{}:fileSizeText(items[i].bytes);
                    choices.push_back({unsigned(i+1),std::move(name),group,std::move(detail)});
                }
                return choices;
            });
        if (open && revision==stamp && id && id<=items.size()) {
            if (items[id-1].directory) browse(items[id-1].path);
            else if (int(id-1)!=index) select(int(id-1));
            else reveal();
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
        if (!clipboard::writeText(window,(tree.open()?tree.current():selected.empty()?folder:selected).wstring())) throw std::runtime_error("无法复制路径");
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
    if (vk==VK_F10 && shift && !ctrl && !alt)
        return contextMenu({LONG(body.x+24*scale),LONG(body.y+8*scale)});
    if (!listing && vk==VK_F6 && !ctrl && !alt) { toggleTree(); return Result::stay; }
    if (tree.open() && !listing && !alt && !ctrl && treeKey(vk)) return Result::stay;
    if (vk==VK_ESCAPE && (focusLine || !matches.empty())) {
        focusLine=0;
        matches.clear();
        seekHit=false;
        hint.clear();
        return Result::stay;
    }
    if (vk==VK_ESCAPE) return Result::exit;
    if (ctrl && vk=='O') return Result::pick;
    if (vk==VK_F9) { if (ctrl) resetView(); else toggleSidebar(); return Result::stay; }
    if (listing) return Result::unchanged;
    if (alt && !ctrl && (vk==VK_LEFT || vk==VK_RIGHT || vk==VK_UP)) {
        if (vk==VK_UP) parent();
        else navigate(vk==VK_LEFT?Travel::back:Travel::forward);
        return Result::stay;
    }
    if (ctrl && !alt && vk=='J') { goToLine(); return Result::stay; }
    if (ctrl && !alt && vk=='T') { chooseFilter(); return Result::stay; }
    if (ctrl && shift && vk==VK_RETURN) {
        if (tree.open() || (index>=0 && items[index].directory)) return Result::selectedTerminal;
        hint=L"请先在左侧选中一个目录";
        return Result::stay;
    }
    if (ctrl && vk=='S') { chooseOrder(); return Result::stay; }
    if (ctrl && (vk=='D' || vk=='G')) { favorites(vk=='D'); return Result::stay; }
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
    if (sidebarButton.contains(x,y)) return &sidebarButton;
    if (divider.contains(x,y)) return &divider;
    if (close.contains(x,y)) return &close;
    if (choose.contains(x,y)) return &choose;
    if (listing) return nullptr;
    if (back.contains(x,y) && trail.target(Travel::back)) return &back;
    if (forward.contains(x,y) && trail.target(Travel::forward)) return &forward;
    if (up.contains(x,y) && !folder.empty() && folder!=folder.root_path()) return &up;
    if (launch.contains(x,y) && !folder.empty()) return &launch;
    if (!folder.empty() && star.contains(x,y)) return &star;
    for (auto rect:{&sortButton,&filterButton,&treeButton,&bookmarks,&address,&fileSearch,&textSearch,&lineButton,&mode,&minus,&plus})
        if (rect->contains(x,y)) return rect;
    return nullptr;
}
bool Browser::clickable(float x,float y) const {
    return control(x,y) || (!listing && list.contains(x,y) &&
        firstRow()+int((y-list.y)/(32*scale))<rowCount());
}
Browser::Result Browser::mouse(HWND window,UINT msg,float x,float y) {
    if (resizing && (msg==WM_MOUSEMOVE || msg==WM_LBUTTONUP)) {
        view.width=int(std::lround(std::clamp(x/scale,110.f,560.f)));
        if (msg==WM_LBUTTONUP) {
            resizing=false;
            ReleaseCapture();
            saveView({view.order,originalWidth,view.hidden});
        }
        return Result::stay;
    }
    if (msg==WM_RBUTTONDOWN && !dragging && !resizing) return contextMenu({LONG(x),LONG(y)});
    auto hit=list.contains(x,y)?firstRow()+int((y-list.y)/(32*scale)):-1;
    int next=hit>=rowCount()?-1:hit;
    auto button=control(x,y);
    if (msg==WM_MOUSEMOVE && !dragging && hover==next && hovered==button) return Result::unchanged;
    hovered=button;
    hover=next;
    if (msg==WM_LBUTTONUP && dragging) { dragging=false; ReleaseCapture(); }
    if (msg==WM_MOUSEMOVE && dragging) { panX+=x-prevX; panY+=y-prevY; prevX=x; prevY=y; }
    if (msg!=WM_LBUTTONDOWN && msg!=WM_LBUTTONDBLCLK) return Result::stay;
    if (button==&sidebarButton) { toggleSidebar(); return Result::stay; }
    if (button==&divider) {
        if (msg==WM_LBUTTONDBLCLK) {
            auto before=view;
            view.width=0;
            saveView(before);
        } else { originalWidth=view.width; resizing=true; SetCapture(window); }
        return Result::stay;
    }
    if (close.contains(x,y)) return Result::exit;
    if (choose.contains(x,y)) return Result::pick;
    if (listing) return Result::unchanged;
    if (!folder.empty() && launch.contains(x,y)) return Result::terminal;
    if (button==&treeButton) toggleTree();
    else if (button==&filterButton) chooseFilter();
    else if (button==&sortButton) chooseOrder();
    else if (button==&star || button==&bookmarks) favorites(button==&star);
    else if (button==&back) navigate(Travel::back);
    else if (button==&forward) navigate(Travel::forward);
    else if (button==&address) location();
    else if (fileSearch.contains(x,y)) locate(true);
    else if (textSearch.contains(x,y)) locate(false);
    else if (lineButton.contains(x,y)) goToLine();
    else if (up.contains(x,y)) parent();
    else if (tree.open() && hover>=0) {
        tree.cursor=hover;
        auto indent=std::min(tree.nodes[hover].depth*14*scale,std::max(0.f,list.w-106*scale));
        if (x<indent+32*scale) { if (msg==WM_LBUTTONDOWN) treeKey(VK_SPACE); }
        else if (msg==WM_LBUTTONDBLCLK) treeKey(VK_RETURN);
    }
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
    if (x<list.w && !ctrl) {
        auto& top=tree.open()?tree.first:first;
        top=std::clamp(top-3*steps,0,std::max(0,rowCount()-visible));
        hover=-1;
    }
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
    bool marked=focusLine || !matches.empty();
    if (w!=measured && marked) seekHit=true;
    TextHit hit=focusLine?TextHit{focusLine-1,0,0}:matches.empty()?TextHit{}:matches[currentHit];
    bool distant=seekHit && marked && (w!=measured || hit.block>=rows.size());
    measure(r,w,distant?1e9f:scroll+body.h*1.5f);
    if (seekHit && marked) {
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
        if (b.kind==Block::text) {
            bool active=focusLine==unsigned(b.level);
            if (active) {
                r.fill({left-5*s,y,w+10*s,row.h},t.accent,0.15f);
                r.fill({left-8*s,y,3*s,row.h},t.accent);
            }
            r.code(std::to_wstring(b.level),{left,y,43*s,19*s},active?t.accent:t.surface(50));
        }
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
    float top=50*s,foot=30*s,bar=42*s;
    area=client;
    auto ink=t.foreground,muted=t.surface(67),line=t.surface(14),accent=t.accent;
    drawNavigation(r,t,top,bar,foot);
    auto name=selected.empty()?L"文件预览":selected.filename().wstring();
    if (!loading && focusLine) name+=L"    ·    第 "+std::to_wstring(focusLine)+L" 行";
    bool controls=body.w>350*s && (document.markdown || image);
    textSearch=lineButton={};
    if (!loading && !document.blocks.empty()) {
        textSearch={w-(controls?163:41)*s,top+6*s,30*s,30*s};
        if (hovered==&textSearch) r.rounded(textSearch,6*s,line);
        r.icon(Icon::Search,textSearch,ink);
        if (canGoToLine() && body.w>(controls?430:290)*s) {
            lineButton={textSearch.x-71*s,top+7*s,63*s,28*s};
            r.rounded(lineButton,5*s,t.surface(hovered==&lineButton?17:9));
            r.text(L"转到行",{lineButton.x+11*s,lineButton.y,49*s,lineButton.h},ink);
        }
    }
    float available=body.w-(controls?180:30)*s-(textSearch.w?30*s:0)-(lineButton.w?71*s:0);
    r.text(name,{body.x+18*s,top,available,bar},ink);
    r.fill({body.x,top+bar-s,body.w,s},line);
    mode=minus=plus={};
    r.target->PushAxisAlignedClip(body.bounds(),D2D1_ANTIALIAS_MODE_ALIASED);
    try {
        if (loading) r.text(L"正在加载…",{body.x+24*s,body.y+24*s,body.w-48*s,40*s},muted);
        else if (!error.empty() || (!image && document.blocks.empty())) {
            auto message=!error.empty()?error:selected.empty()?(!excluded.empty()?L"没有选中文件，Ctrl+T 更改筛选":items.empty()?L"此目录为空":view.hidden?L"按 F9 展开文件列表":L"选择左侧文件查看内容"):
                index>=0 && items[index].directory?L"双击或按 Enter 进入文件夹":L"空文件";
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
    auto status=statusText();
    r.text(status,{16*s,h-foot,(narrow?w-24*s:w-376*s),foot},muted);
    if (!narrow) {
        auto keys=tree.open()?L"空格 展开或折叠    Ctrl+Shift+Enter 在此新建终端":pageCount>1?L"Ctrl+F 查找本页    F7 / F8 翻页    Ctrl+C 复制本页":
                  image?L"滚轮缩放    1 原始尺寸    0 适应窗口    Ctrl+C 复制":
                        L"Ctrl+P 定位文件    Ctrl+F 查找    Esc 返回终端";
        r.text(keys,{w-338*s,h-foot,326*s,foot},muted);
    }
}
