#pragma once
#include "renderer.hpp"
#include <memory>

struct InvalidField {
    int id;
    const wchar_t* message;
};
int optionNumber(HWND dlg,int id,int minimum,int maximum,const wchar_t* message);

class Appearance {
    Renderer renderer;
    Theme custom;
    bool blinkOff=false;
    struct Frame;
    std::unique_ptr<Frame> frames[2];
public:
    explicit Appearance(const Theme& colors);
    ~Appearance();
    void init(HWND dlg,const Settings& settings);
    void populate(HWND dlg,const Settings& settings) const;
    void read(HWND dlg,Settings& settings) const;
    void update(HWND dlg);
    void tick(HWND dlg);
    void paint(HWND dlg,const DRAWITEMSTRUCT& item,HBRUSH background);
};
