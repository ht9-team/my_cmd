#pragma once
#include "renderer.hpp"
#include "actions.hpp"

struct Button {
    Rect area;
    unsigned action;
    Icon icon;
    const wchar_t* hint;
};

struct Chrome {
    std::vector<Button> buttons;
    float tabWidth=0,tabStart=0;
    size_t first=0,count=0;
    Rect editor,findCount,latest;
    float pointerX=-1,pointerY=-1;
    bool tracking=false;
    const Button* hit(float x,float y) const;
    void layout(const Renderer& r,float width,size_t current,size_t total,bool search);
    void draw(Renderer& r,const Settings& colors,bool matchCase,std::wstring_view counter) const;
    std::optional<size_t> hoveredTab(const Renderer& renderer) const;
    void drawStatus(Renderer& renderer,const Settings& settings,Rect client,std::wstring_view status,
                    float start,int initialSize,const Screen& screen);
    Rect tabClose(const Renderer& r,size_t slot) const;
    void tab(Renderer& r,const Settings& colors,size_t slot,std::wstring_view title,
             bool active,bool remote,bool unread,bool pinned,uint32_t marker) const;
};
