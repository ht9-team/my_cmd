#include "browser.hpp"
#include "locations.hpp"
#include "workspace_ui.hpp"
#include "picker.hpp"
#include <commdlg.h>
#include <algorithm>
#include <utility>
#include <iterator>

void Browser::attach(HWND hwnd,const Settings& settings) {
    owner=hwnd;
    theme=&settings;
    rememberLayout=settings.rememberLayout;
    if (!open && rememberLayout) {
        try { view=readBrowserLayout(); }
        catch (const std::exception&) { view={}; }
    }
}
void Browser::saveView(BrowserLayout before,bool reset) {
    if (!rememberLayout) return;
    try { writeBrowserLayout(before,view,reset); }
    catch (const std::exception&) { hint=L"本次布局未保存，请检查 FileBrowser.toml"; }
}
void Browser::resetView() {
    if (listing) return;
    if (resizing) { resizing=false; ReleaseCapture(); }
    auto before=view;
    view={};
    tree.clear();
    if (filter!=FileFilter::all) applyFilter(FileFilter::all);
    else if (before.order!=view.order) index=orderFiles(items,view.order,selected);
    leave();
    reveal();
    hint=L"已恢复全部类型、默认侧栏和名称升序";
    saveView(before,true);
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
void Browser::browse(const Path& requested,const Path& focus,bool refresh,unsigned line) {
    ++revision;
    loader.submit(owner,{PreviewRequest::list,requested,focus,0,false,refresh,view.order});
    pendingLine=line;
    interrupted=interrupted || (loading && !listing);
    pending=refresh?Travel::refresh:Travel::open;
    open=listing=loading=true;
    leave();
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
    excluded.clear();
    filter=FileFilter::all;
    tree.clear();
    truncated=favorite=resizing=false;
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
    if (focusLine) name+=L" · 第 "+std::to_wstring(focusLine)+L" 行";
    if (image && zoom==1) name+=L" · 100%";
    if (tree.open()) name+=L"  ·  目录树";
    if (filter!=FileFilter::all) name+=L"  ·  "+std::wstring(filterNames[size_t(filter)]);
    return name+L"  ·  文件预览";
}
void Browser::receive() {
    if (tree.open()) {
        tree.receive();
        tree.reveal(visible);
    }
    auto out=loader.take();
    if (!open || !out) return;
    loading=listing=false;
    if (out->listing) {
        bool resume=std::exchange(interrupted,false);
        auto move=std::exchange(pending,Travel::open);
        auto target=trail.target(move);
        if (!out->error.empty() || (target && target->folder!=out->contents.folder)) {
            if (resume) requestFile(requestedPage,source);
            leave();
            hint=L"访问失败，请检查路径或权限";
            if (folder.empty()) error=hint;
            return;
        }
        auto previous=visit();
        auto restore=target?*target:move==Travel::refresh?previous:Visit{};
        trail.commit(previous,out->contents.folder,move);
        folder=std::move(out->contents.folder);
        tree.clear();
        excluded.clear();
        items=std::move(out->contents.items);
        truncated=out->contents.truncated;
        favorite=out->favorite;
        first=0;
        hover=-1;
        select(out->contents.index,&restore,std::exchange(pendingLine,0u));
        if (filter!=FileFilter::all) applyFilter(filter);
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
    if (focusLine) {
        if (!canGoToLine() || pageCount>1 || focusLine>document.blocks.size()) {
            if (pageCount>1) hint=L"此文件已分页，可按 Ctrl+J 跳转本页行号";
            else if (canGoToLine()) hint=L"行号超出文件范围";
            focusLine=0;
        } else {
            seekHit=true;
            hint=L"第 "+std::to_wstring(focusLine)+L" 行    Ctrl+J 转到行    Esc 清除";
        }
    }
}
void Browser::reveal() {
    if (index>=0) first=std::clamp(first,std::max(0,index-visible+1),index);
    first=std::clamp(first,0,std::max(0,int(items.size())-visible));
}
void Browser::select(int i,const Visit* restore,unsigned line) {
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
    else {
        requestFile(0,line && isMarkdown(selected));
        focusLine=line;
    }
}
void Browser::step(int by) {
    if (items.empty()) return;
    auto next=std::clamp(index+by,0,int(items.size())-1);
    if (next!=index) select(next);
    else reveal();
}
void Browser::applyFilter(FileFilter next) {
    filter=next;
    // Keep the document, scroll position and image zoom even if the selected
    // file is temporarily outside the list. Directories always stay reachable.
    if (!excluded.empty()) {
        items.insert(items.end(),std::make_move_iterator(excluded.begin()),std::make_move_iterator(excluded.end()));
        excluded.clear();
        orderFiles(items,view.order,selected);
    }
    if (filter!=FileFilter::all) {
        auto split=std::stable_partition(items.begin(),items.end(),[&](auto& item){ return showFile(item,filter); });
        excluded.assign(std::make_move_iterator(split),std::make_move_iterator(items.end()));
        items.erase(split,items.end());
    }
    index=-1;
    for (int i=0;i<int(items.size());++i) if (items[i].path==selected) { index=i; break; }
    first=0;
    leave();
    reveal();
}
void Browser::chooseFilter() try {
    if (listing) return;
    auto stamp=revision;
    size_t counts[std::size(filterNames)]{};
    for (auto listPtr:{&items,&excluded}) for (const auto& item:*listPtr) {
        auto type=fileType(item);
        if (type!=FileFilter::all) ++counts[size_t(type)];
        ++counts[0];
    }
    auto chosen=showPicker(owner,*theme,L"文件类型",L"保留子目录和当前预览，选择全部类型清除筛选",
        [&](std::wstring_view query,bool) {
            PickerRows rows;
            constexpr const wchar_t* labels[]={L"all",L"images png jpg gif webp",L"md markdown",L"txt log csv",L"code cpp json toml",L"folders"};
            constexpr const wchar_t* details[]={L"",L"PNG、JPG、WebP 等",L"MD、Markdown、MDown",L"TXT、LOG、CSV 等",L"C++、Python、TOML 等",L""};
            for (size_t i=0;i<std::size(filterNames);++i) {
                if (!matchesTerms(std::wstring(filterNames[i])+L" "+labels[i]+L" "+details[i],query)) continue;
                auto name=std::wstring(filterNames[i])+(i==size_t(filter)?L"    ·    当前":L"");
                auto count=std::to_wstring(counts[i])+(truncated?L"+":L"")+(i && i!=size_t(FileFilter::folders)?L" 文件":L" 项");
                rows.push_back({unsigned(i+1),std::move(name),std::move(count),details[i]});
            }
            return rows;
        },{},nullptr,L"筛选",256,unsigned(filter)+1);
    if (!open || revision!=stamp || !chosen || chosen>std::size(filterNames)) return;
    tree.clear();
    if (view.hidden) toggleSidebar();
    applyFilter(FileFilter(chosen-1));
    hint=std::wstring(filterNames[chosen-1])+L"    ·    显示 "+std::to_wstring(items.size())+
        L" / "+std::to_wstring(items.size()+excluded.size())+L" 项    Ctrl+T 更改";
} catch (const std::exception& e) { hint=wide(e.what()); }

void Browser::chooseOrder() try {
    auto stamp=revision;
    auto chosen=showPicker(owner,*theme,L"文件排序",L"文件夹始终排在前面，排序保留当前预览",
        [&](std::wstring_view query,bool) {
            PickerRows rows;
            constexpr const wchar_t* labels[]={L"名称",L"名称",L"时间",L"时间",L"大小",L"大小"};
            constexpr const wchar_t* aliases[]={L"name asc",L"name desc",L"modified newest",L"modified oldest",L"size largest",L"size smallest"};
            for (size_t i=0;i<std::size(orderNames);++i) {
                auto terms=std::wstring(labels[i])+L" "+orderNames[i]+L" "+aliases[i];
                if (matchesTerms(terms,query))
                    rows.push_back({unsigned(i+1),orderNames[i],labels[i],i==size_t(view.order)?L"当前":L""});
            }
            return rows;
        },{},nullptr,L"排序",256,unsigned(view.order)+1);
    if (!open || revision!=stamp || !chosen || chosen>std::size(orderNames)) return;
    if (view.order==FileOrder(chosen-1)) return;
    auto before=view;
    tree.clear();
    view.order=FileOrder(chosen-1);
    index=orderFiles(items,view.order,selected);
    hover=-1;
    hovered=nullptr;
    first=0;
    reveal();
    hint=std::wstring(L"排序    ")+orderNames[size_t(view.order)]+L"    ·    文件夹优先";
    saveView(before);
} catch (const std::exception& e) { hint=wide(e.what()); }

void Browser::favorites(bool toggle) try {
    if (toggle && folder.empty()) return;
    auto stamp=revision;
    auto current=folder;
    if (toggle) setFavorite(current,!favorite);
    else {
        auto destination=chooseFavorite(owner,*theme,current);
        if (!open || stamp!=revision) return;
        if (!destination.empty() && !sameLocation(current,destination)) {
            browse(destination);
            return;
        }
    }
    favorite=containsLocation(favoriteFolders(),current);
    leave();
    if (toggle) hint=favorite?L"已收藏当前目录    Ctrl+G 打开收藏":L"已取消收藏，保留原目录和文件";
} catch (const std::exception& e) { hint=wide(e.what()); }

void Browser::toggleSidebar() {
    auto before=view;
    tree.clear();
    view.hidden=!view.hidden;
    if (resizing) { resizing=false; ReleaseCapture(); }
    leave();
    if (!view.hidden) reveal();
    hint=view.hidden?L"已隐藏文件列表    F9 展开":L"拖动分隔线调整宽度，双击恢复默认";
    saveView(before);
}
