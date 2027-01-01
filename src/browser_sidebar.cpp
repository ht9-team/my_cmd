#include "browser.hpp"
#include <algorithm>
#include <cmath>

namespace {
std::wstring metadata(const FileItem& item,FileOrder sort) {
    if (sort==FileOrder::oldest || sort==FileOrder::newest) return modifiedText(item.modified,true);
    return item.directory?L"":fileSizeText(item.bytes);
}
}
void Browser::drawNavigation(Renderer& r,const Settings& t,float top,float bar,float foot) {
    float s=scale,w=area.w,h=area.h;
    bool narrow=w<660*s,compact=w<510*s,tiny=w<410*s;
    float adaptive=narrow?std::min(166*s,w*0.34f):std::clamp(w*0.24f,214*s,300*s);
    float side=view.width?std::clamp(view.width*s,110*s,std::max(110*s,w*0.58f)):adaptive;
    side=view.hidden?0.f:std::round(side);
    auto ink=t.foreground,muted=t.surface(67),line=t.surface(14),accent=t.accent;
    list={0,top+bar,side,std::max(1.f,h-top-bar-foot)};
    float offset=view.hidden?0.f:side+s;
    body={offset,top+bar,std::max(1.f,w-offset),list.h};
    int capacity=std::max(1,int(list.h/(32*s)));
    if (visible!=capacity) { visible=capacity; reveal(); if (tree.open()) tree.reveal(visible); }
    r.fill(area,t.background);
    r.fill({0,0,w,top},t.surface(5));
    r.fill({0,top-s,w,s},line);
    divider=view.hidden?Rect{}:Rect{side-4*s,top,8*s,h-top-foot};
    if (view.hidden) sortButton=fileSearch=treeButton=filterButton={};
    else {
        r.fill({0,top,side,h-top},t.surface(3));
        drawSidebar(r,t,top,bar);
        bool active=resizing || hovered==&divider;
        r.fill({side-(active?s:0),top,active?3*s:s,h-top},active?accent:line);
    }

    sidebarButton={7*s,9*s,32*s,32*s};
    back={41*s,9*s,32*s,32*s};
    forward=tiny?Rect{}:Rect{75*s,9*s,32*s,32*s};
    up=compact?Rect{}:Rect{109*s,9*s,32*s,32*s};
    close={w-40*s,9*s,32*s,32*s};
    launch=narrow?Rect{}:Rect{w-180*s,9*s,130*s,32*s};
    float right=launch.w?launch.x:close.x;
    choose={right-(compact?40:90)*s,9*s,(compact?32:80)*s,32*s};
    bookmarks={choose.x-(narrow?40:80)*s,9*s,(narrow?32:72)*s,32*s};
    float left=(tiny?79:compact?112:147)*s;
    address={left,9*s,std::max(0.f,bookmarks.x-left-8*s),32*s};
    auto nav=[&](const Rect& rect,Icon icon,bool enabled,bool marked=false) {
        if (!rect.w) return;
        if (enabled && hovered==&rect) r.rounded(rect,6*s,t.surface(15));
        else if (marked) r.rounded(rect,6*s,accent,0.11f);
        r.icon(icon,rect,!enabled?t.surface(38):marked?accent:ink);
    };
    nav(sidebarButton,Icon::Sidebar,true,!view.hidden);
    nav(back,Icon::Back,!listing && trail.target(Travel::back));
    nav(forward,Icon::Forward,!listing && trail.target(Travel::forward));
    nav(up,Icon::Up,!listing && !folder.empty() && folder!=folder.root_path());
    r.rounded(address,6*s,t.surface(hovered==&address?15:9));
    star=address.w>=112*s?Rect{address.x+address.w-31*s,10*s,30*s,30*s}:Rect{};
    nav(star,Icon::Star,!listing && !folder.empty(),favorite);
    auto path=folder.empty()?std::wstring(L"转到路径"):folder.wstring();
    float inset=10*s;
    if (address.w>210*s) {
        r.icon(Icon::Folder,{address.x+2*s,9*s,32*s,32*s},accent);
        inset=36*s;
    } else if (!folder.filename().empty()) path=folder.filename().wstring();
    r.draw(path,{address.x+inset,address.y,std::max(0.f,address.w-inset-star.w-7*s),address.h},ink,r.pathLabel.Get());

    r.rounded(bookmarks,6*s,t.surface(hovered==&bookmarks?19:10));
    r.icon(Icon::Bookmarks,{bookmarks.x+(!narrow?3:0)*s,bookmarks.y,32*s,32*s},listing?muted:ink);
    if (!narrow) r.strong(L"收藏",{bookmarks.x+34*s,bookmarks.y,36*s,32*s},listing?muted:ink);
    r.rounded(choose,6*s,t.surface(hovered==&choose?19:12));
    if (compact) r.icon(Icon::Folder,choose,ink);
    else r.strong(L"打开文件",{choose.x+12*s,choose.y,68*s,choose.h},ink);
    if (launch.w) {
        bool enabled=!listing && !folder.empty();
        r.rounded(launch,6*s,enabled?accent:t.surface(12));
        if (hovered==&launch) r.rounded(launch,6*s,ink,0.18f);
        r.icon(Icon::Terminal,{launch.x+5*s,launch.y,28*s,launch.h},enabled?t.background:muted);
        r.strong(L"在此打开终端",{launch.x+35*s,launch.y,93*s,launch.h},enabled?t.background:muted);
    }
    nav(close,Icon::Close,true);
}
void Browser::drawSidebar(Renderer& r,const Settings& t,float top,float bar) {
    float s=scale,side=list.w;
    auto ink=t.foreground,muted=t.surface(67),accent=t.accent;
    fileSearch={side-37*s,top+6*s,30*s,30*s};
    treeButton={side-69*s,top+6*s,30*s,30*s};
    filterButton={side-101*s,top+6*s,30*s,30*s};
    sortButton={5*s,top+6*s,std::max(0.f,side-108*s),30*s};
    if (side<143*s) {
        sortButton={4*s,top+6*s,25*s,30*s};
        filterButton={side*0.25f,top+6*s,25*s,30*s};
        treeButton={side*0.5f,top+6*s,25*s,30*s};
        fileSearch={side*0.75f-3*s,top+6*s,25*s,30*s};
    }
    for (auto button:{&sortButton,&filterButton,&treeButton,&fileSearch}) {
        bool marked=(button==&treeButton && tree.open()) || (button==&filterButton && filter!=FileFilter::all);
        if (marked || hovered==button) r.rounded(*button,5*s,marked?accent:t.surface(14),marked?0.18f:1.f);
    }
    r.icon(Icon::Search,fileSearch,listing?muted:ink);
    r.icon(Icon::Folder,treeButton,tree.open()?accent:ink);
    auto fx=filterButton.x+filterButton.w/2,fy=filterButton.y+filterButton.h/2;
    for (int i=0;i<3;++i) {
        float half=(8-3*i)*s;
        r.rounded({fx-half,fy+(5*i-6)*s,2*half,2*s},s,filter==FileFilter::all?ink:accent);
    }
    r.icon(Icon::Sort,{sortButton.x,sortButton.y,26*s,30*s},listing?muted:accent);
    if (side>=176*s) {
        auto label=side>=204*s?orderNames[size_t(view.order)]:L"排序";
        r.text(label,{35*s,top,sortButton.w-31*s,bar},ink);
        if (side>=265*s && !tree.open()) {
            auto count=std::to_wstring(items.size())+(truncated?L"+":L"")+L" 项";
            r.text(count,{112*s,top,side-219*s,bar},muted);
        }
    }
    r.fill({0,top+bar-s,side,s},t.surface(14));
    if (tree.open()) { drawTree(r,t); return; }
    if (items.empty() && !excluded.empty()) r.text(L"没有匹配项",{12*s,list.y+4*s,side-24*s,30*s},muted);
    r.target->PushAxisAlignedClip(list.bounds(),D2D1_ANTIALIAS_MODE_ALIASED);
    for (int i=first;i<std::min(first+visible+1,int(items.size()));++i) {
        const auto& item=items[i];
        float y=list.y+(i-first)*32*s;
        if (i==index || i==hover) r.rounded({7*s,y,side-14*s,30*s},5*s,i==index?accent:ink,i==index?0.15f:0.07f);
        if (i==index) r.rounded({7*s,y+6*s,3*s,18*s},1.5f*s,accent);
        if (item.directory) r.icon(Icon::Folder,{12*s,y,30*s,30*s},t.light()?0x936100:0xEEC579);
        else {
            bool md=isMarkdown(item.path);
            bool picture=isPicture(item.path);
            r.code(md?L"M↓":picture?L"▧":L"≡",{20*s,y,22*s,30*s},md?accent:picture?t.ansi[4]:muted);
        }
        auto detail=side>=226*s?metadata(item,view.order):std::wstring{};
        float reserved=detail.empty()?0:68*s;
        r.text(item.path.filename().wstring(),{44*s,y,side-55*s-reserved,30*s},i==index?accent:ink);
        if (reserved) r.code(detail,{side-(17+7.2f*detail.size())*s,y,reserved,30*s},muted);
    }
    if (int(items.size())>visible) {
        auto thumb=std::max(14*s,list.h*visible/items.size());
        r.rounded({side-5*s,list.y+(list.h-thumb)*first/(items.size()-visible),3*s,thumb},s,t.surface(23));
    }
    r.target->PopAxisAlignedClip();
}
std::wstring Browser::statusText() const {
    if (loading) return L"正在加载…";
    if (resizing || hovered==&divider) return L"拖动分隔线调整宽度，双击恢复默认";
    if (hovered==&sidebarButton) return view.hidden?L"显示文件列表    F9    ·    重置布局    Ctrl+F9":L"隐藏文件列表    F9    ·    重置布局    Ctrl+F9";
    if (hovered==&treeButton) return tree.open()?L"返回文件列表    F6":L"目录树    F6";
    if (hovered==&filterButton) return std::wstring(L"筛选文件类型    Ctrl+T    ·    ")+filterNames[size_t(filter)];
    if (hovered==&sortButton) return L"按名称、大小或修改时间排序    Ctrl+S";
    if (hovered==&star) return favorite?L"取消收藏当前目录    Ctrl+D":L"收藏当前目录    Ctrl+D";
    if (hovered==&bookmarks) return L"打开或管理收藏目录    Ctrl+G";
    if (hovered==&back) return L"后退    Alt+←";
    if (hovered==&forward) return L"前进    Alt+→";
    if (hovered==&up) return L"上级目录    Alt+↑";
    if (hovered==&address) return L"转到路径    Ctrl+L";
    if (hovered==&fileSearch) return L"定位文件    Ctrl+P";
    if (hovered==&lineButton) return L"转到本页指定行    Ctrl+J";
    if (hovered==&textSearch) return L"查找本页文字    Ctrl+F";
    if (hovered==&close) return L"返回终端    Esc";
    if (hovered==&choose) return L"打开文件    Ctrl+O";
    if (hovered==&launch) return L"在此打开终端    Ctrl+Enter";
    if (tree.open()) {
        if (!tree.info.empty()) return tree.info;
        if (hover>=0 && hover<rowCount()) return tree.nodes[hover].path.wstring();
        return L"← → 折叠或展开    Enter 进入    F6 返回列表";
    }
    if (hover>=0 && hover<int(items.size())) {
        const auto& item=items[hover];
        return item.path.filename().wstring()+L"    ·    "+(item.directory?L"文件夹":fileSizeText(item.bytes))+
               L"    ·    "+modifiedText(item.modified);
    }
    if (!hint.empty()) return hint;
    if (filter!=FileFilter::all)
        return std::wstring(filterNames[size_t(filter)])+L"    ·    "+std::to_wstring(items.size())+
            L" / "+std::to_wstring(items.size()+excluded.size())+L" 项    Ctrl+T 更改筛选";
    return info.empty()?L"↑ ↓ 选择文件    Enter 打开目录":info;
}
