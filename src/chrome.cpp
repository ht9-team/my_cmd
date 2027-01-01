#include "chrome.hpp"

const Button* Chrome::hit(float x,float y) const {
    for (auto& b:buttons) if (b.area.contains(x,y)) return &b;
    return nullptr;
}
void Chrome::layout(const Renderer& r,float width,size_t current,size_t total,bool search) {
    buttons.clear();
    const float s=r.scale,unit=32*s,y=(r.bar-unit)/2;
    auto button=[&](float x,unsigned action,Icon icon,const wchar_t* hint,float w=0) {
        buttons.push_back({{x,y,w?w:unit,unit},action,icon,hint});
    };
    float right=width-8*s;
    tabStart=8*s;
    if (search) {
        button(right-=unit,DismissSearch,Icon::Close,L"关闭搜索    Esc");
        button(right-=unit,FindNext,Icon::Down,L"下一个    Shift+Enter");
        button(right-=unit,FindPrevious,Icon::Up,L"上一个    Enter");
        button(right-=unit,ToggleCase,Icon::Terminal,L"区分大小写    Alt+C");
        float countWidth=width<460*s?55*s:85*s;
        right-=countWidth+5*s;
        findCount={right,y,countWidth,unit};
        float left=std::max(tabStart,right-300*s);
        if (left<150*s) left=tabStart;
        editor={left+32*s,y+5*s,std::max(30.f,right-left-36*s),unit-10*s};
        right=left-4*s;
    } else {
        button(right-=unit,ShowMenu,Icon::Dots,L"更多操作");
        if (width>=690*s) button(right-=unit,Browse,Icon::Folder,L"浏览当前目录");
        if (width>=650*s) button(right-=unit,ShowThemes,Icon::Palette,L"配色方案");
        if (width>=440*s) button(right-=unit,SearchBuffer,Icon::Search,L"搜索此窗格");
        if (width>=500*s) button(right-=unit,Right,Icon::Split,L"向右分屏");
        if (width>=575*s) button(right-=72*s,Ssh,Icon::Link,L"SSH / SFTP",68*s);
        right-=2*unit+8*s;
    }
    float available=right-tabStart;
    count=available<70*s?0:std::min(total,std::max<size_t>(1,size_t(available/(123*s))));
    if (count) {
        first=std::min(first,total-count);
        if (current<first) first=current;
        if (current>=first+count) first=current-count+1;
        tabWidth=std::min(220*s,available/count);
    } else tabWidth=0;
    if (!search) {
        float x=tabStart+count*tabWidth+3*s;
        button(x,NewTab,Icon::Plus,L"新建标签页");
        if (count<total) button(x+unit,SwitchPane,Icon::Tabs,L"查找标签和窗格");
        else button(x+unit,LaunchMenu,Icon::Down,L"新建终端与连接");
    }
}
void Chrome::draw(Renderer& r,const Settings& colors,bool matchCase,std::wstring_view counter) const {
    float s=r.scale;
    if (!counter.empty()) {
        auto box=Rect{editor.x-32*s,5*s,editor.w+findCount.w+36*s,r.bar-10*s};
        r.rounded(box,6*s,colors.surface(10));
        r.icon(Icon::Search,{box.x,box.y,32*s,box.h},colors.accent);
        r.text(counter,findCount,colors.surface(86));
        r.fill({box.x+5*s,box.y+box.h-2*s,box.w-10*s,2*s},colors.accent);
    }
    for (auto& b:buttons) {
        bool hover=b.area.contains(pointerX,pointerY);
        bool selected=b.action==ToggleCase && matchCase;
        if (b.action==Ssh || hover || selected)
            r.rounded(b.area,6*s,b.action==Ssh || selected?colors.accent:colors.foreground,hover?0.23f:0.12f);
        auto ink=hover?colors.foreground:colors.surface(82);
        if (b.action==ToggleCase) {
            r.text(L"Aa",{b.area.x+7*s,b.area.y,24*s,b.area.h},selected?colors.accent:ink);
        } else if (b.action==Ssh) {
            r.icon(b.icon,{b.area.x,b.area.y,33*s,b.area.h},colors.accent);
            r.text(L"SSH",{b.area.x+32*s,b.area.y,35*s,b.area.h},colors.accent);
        } else r.icon(b.icon,b.area,ink);
    }
}
Rect Chrome::tabClose(const Renderer& r,size_t slot) const {
    float s=r.scale;
    return {tabStart+(slot+1)*tabWidth-32*s,(r.bar-24*s)/2,24*s,24*s};
}
void Chrome::tab(Renderer& r,const Settings& colors,size_t slot,std::wstring_view title,
                 bool active,bool remote,bool unread,bool pinned,uint32_t marker) const {
    float s=r.scale,x=tabStart+slot*tabWidth;
    Rect area{x,5*s,tabWidth-3*s,r.bar-9*s};
    bool over=area.contains(pointerX,pointerY);
    if (active || over) r.rounded(area,7*s,active?colors.surface(14):colors.surface(9));
    if (active) r.rounded({x+12*s,r.bar-4*s,area.w-24*s,2*s},s,colors.accent);
    if (marker) r.rounded({x+2*s,area.y+6*s,3*s,area.h-12*s},1.5f*s,marker);
    r.icon(remote?Icon::Link:Icon::Terminal,{x+4*s,0,29*s,r.bar},active?colors.accent:colors.surface(65));
    r.text(title,{x+35*s,0,tabWidth-68*s,r.bar},active?colors.foreground:colors.surface(80));
    Rect close=tabClose(r,slot);
    if (!pinned && close.contains(pointerX,pointerY)) r.rounded(close,5*s,colors.surface(35),0.65f);
    if (pinned) {
        r.icon(Icon::Pin,close,active?colors.accent:colors.surface(78));
        if (unread && !active) r.dot(x+18*s,r.bar-7*s,2.5f*s,colors.accent);
    } else if (unread && !over && !active) r.dot(close.x+12*s,r.bar/2,3.5f*s,colors.accent);
    else r.icon(Icon::Close,close,over?colors.foreground:colors.surface(70));
}

std::optional<size_t> Chrome::hoveredTab(const Renderer& renderer) const {
    float x=pointerX-tabStart;
    if (pointerY<0 || pointerY>=renderer.bar || x<0 || tabWidth<=0 || x>=count*tabWidth) return {};
    return first+size_t(x/tabWidth);
}
void Chrome::drawStatus(Renderer& r,const Settings& settings,Rect client,std::wstring_view status,
                        float start,int initialSize,const Screen& screen) {
    float s=r.scale,bottom=client.h-r.status;
    bool roomy=client.w>=490*s;
    float right=client.w-(roomy?218:105)*s;
    latest={};
    if (screen.offset()>0) {
        bool showGrid=client.w>=620*s;
        if (!showGrid) right=client.w;
        right-=118*s;
        latest={right,bottom+2*s,110*s,r.status-4*s};
        r.rounded(latest,5*s,settings.accent,latest.contains(pointerX,pointerY)?0.25f:0.12f);
        r.icon(Icon::Down,{latest.x+2*s,bottom,24*s,r.status},settings.accent);
        r.text(L"回到最新输出",{latest.x+25*s,bottom,84*s,r.status},settings.accent);
        if (!showGrid) {
            r.text(status,{start,bottom,right-start-8*s,r.status},settings.surface(85));
            return;
        }
    }
    r.text(status,{start,bottom,right-start-8*s,r.status},settings.surface(85));
    if (roomy) r.text(L"UTF-8",{client.w-218*s,bottom,58*s,r.status},settings.surface(73));
    auto grid=std::to_wstring(screen.columns())+L" × "+std::to_wstring(screen.lines());
    r.text(grid,{client.w-(roomy?150:91)*s,bottom,86*s,r.status},settings.surface(85));
    if (roomy) r.text(std::to_wstring(MulDiv(settings.size,100,initialSize))+L"%",
                      {client.w-60*s,bottom,58*s,r.status},settings.surface(85));
}
