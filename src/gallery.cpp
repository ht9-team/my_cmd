#include "gallery.hpp"
#include <cwchar>

void Gallery::layout(const Renderer& r,Rect client) {
    float s=r.scale,w=client.w,h=client.h;
    boxes.fill(Rect{});
    float margin=16*s,gap=9*s,top=58*s;
    columns=std::clamp(int((w-2*margin+gap)/(166*s)),1,5);
    rows=std::clamp(int((h-top-50*s+gap)/(80*s)),1,(themeCount+columns-1)/columns);
    int start=first/columns;
    start=std::clamp(start,std::max(0,index/columns-rows+1),index/columns);
    first=std::min(start,std::max(0,(themeCount+columns-1)/columns-rows))*columns;
    float cw=(w-margin*2-gap*(columns-1))/columns;
    float ch=(h-top-50*s-gap*(rows-1))/rows;
    for (int j=0;j<rows*columns && first+j<themeCount;++j)
        boxes[first+j]={margin+(j%columns)*(cw+gap),top+(j/columns)*(ch+gap),cw,ch};
    float actionY=preview?(r.bar-32*s)/2:13*s;
    boxes[cancel]={w-46*s,actionY,32*s,32*s};
    boxes[apply]={w-134*s,actionY,80*s,32*s};
    boxes[inspect]=preview?Rect{w-120*s,h-r.status+2*s,104*s,r.status-4*s}
                          :Rect{w-120*s,h-40*s,104*s,30*s};
}
int Gallery::hit(float x,float y) const {
    for (int i=0;i<int(boxes.size());++i)
        if (boxes[i].w>0 && boxes[i].contains(x,y)) return i;
    return -1;
}
void Gallery::draw(Renderer& r,Rect client) const {
    float s=r.scale,w=client.w,h=client.h;
    constexpr uint32_t panel=0x111823,ink=0xEDF3FC,muted=0xACBBD1,mint=0x72E2CA;
    if (!preview) {
        r.fill(client,panel);
        r.icon(Icon::Palette,{15*s,13*s,26*s,32*s},mint);
        r.title(L"配色方案",{48*s,10*s,98*s,38*s},ink);
        if (w>470*s) {
            r.rounded({145*s,18*s,41*s,22*s},10*s,0x293448);
            r.code(L"25",{158*s,18*s,28*s,22*s},ink);
        }
        if (w>790*s)
            r.text(L"方向键选择     空格预览     Enter 应用     Esc 取消",{213*s,12*s,w-360*s,34*s},muted);
        for (int i=first;i<std::min(themeCount,first+rows*columns);++i) {
            const auto& t=themes[i];
            auto b=boxes[i];
            bool selected=index==i;
            float edge=selected?2*s:1*s;
            r.rounded(b,9*s,selected?mint:hover==i?0xAEC2DF:0x384457);
            r.rounded({b.x+edge,b.y+edge,b.w-2*edge,b.h-2*edge},8*s,t.background);
            float left=b.x+13*s,inner=b.w-26*s;
            r.strong(t.name,{left,b.y+6*s,inner-(selected?18*s:0.f),22*s},t.foreground);
            if (selected) {
                r.dot(b.x+b.w-17*s,b.y+17*s,6*s,t.accent);
                r.dot(b.x+b.w-17*s,b.y+17*s,2.5f*s,t.background);
            }
            if (b.h>=67*s) {
                float y=b.y+b.h/2-7*s;
                r.code(L"$",{left,y,13*s,18*s},t.accent);
                r.code(L"git",{left+16*s,y,28*s,18*s},t.ansi[6]);
                r.code(L"status",{left+47*s,y,53*s,18*s},t.foreground);
                if (b.w>170*s) {
                    r.code(L"+8",{left+105*s,y,20*s,18*s},t.ansi[2]);
                    r.code(L"-2",{left+128*s,y,20*s,18*s},t.ansi[1]);
                }
            }
            for (int j=0;j<8;++j)
                r.rounded({left+j*inner/8,b.y+b.h-16*s,inner/8-3*s,6*s},2*s,t.ansi[j+1]);
        }
    } else {
        // Keep the entire terminal visible without resizing the running shells.
        r.fill({0,0,w,r.bar},panel);
        r.strong(themes[index].name,{16*s,0,w-158*s,r.bar},ink);
        if (w>610*s) r.text(L"方向键切换配色     空格返回色卡",{204*s,0,w-350*s,r.bar},muted);
    }
    auto button=boxes[apply];
    r.rounded(button,7*s,hover==apply?0x99F5DD:mint);
    r.strong(L"应用",{button.x+25*s,button.y,54*s,button.h},0x10251F);
    if (hover==cancel) r.rounded(boxes[cancel],6*s,0x344256);
    r.icon(Icon::Close,boxes[cancel],muted);
    float footer=preview?r.status:47*s;
    float bottom=h-footer;
    r.fill({0,bottom,w,footer},panel);
    auto& item=themes[index];
    auto label=std::to_wstring(index+1)+L" / 25     "+item.name;
    r.strong(label,{17*s,bottom,std::min(w-155*s,255*s),footer},ink);
    if (w>660*s) {
        float x=271*s;
        for (auto shade:{item.background,item.foreground,item.accent}) {
            wchar_t hex[10]{};
            swprintf_s(hex,L"#%06X",shade);
            r.dot(x,bottom+footer/2,5*s,shade);
            r.code(hex,{x+12*s,bottom,68*s,footer},muted);
            x+=90*s;
        }
    }
    auto a=boxes[inspect];
    r.rounded(a,6*s,hover==inspect?0x36465D:0x233146);
    r.text(preview?L"返回色卡":L"预览当前窗格",{a.x+(preview?24:12)*s,a.y,a.w-15*s,a.h},ink);
}
