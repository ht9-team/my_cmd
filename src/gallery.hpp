#pragma once
#include "renderer.hpp"

struct Gallery {
    bool open=false, preview=false;
    int index=0,hover=-1;
    Theme saved=themes[0];
    static constexpr int apply=themeCount, cancel=themeCount+1, inspect=themeCount+2;
    int columns=5,rows=5,first=0;
    std::array<Rect,themeCount+3> boxes{};
    void layout(const Renderer& r,Rect client);
    int hit(float x,float y) const;
    void draw(Renderer& r,Rect client) const;
};
