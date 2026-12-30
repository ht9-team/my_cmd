#pragma once
#include "actions.hpp"
#include <string>
#include <array>

struct Binding {
    unsigned action;
    const char* key;
    const wchar_t* title;
    wchar_t letter;
};
inline constexpr Binding bindings[]={
    {CommandPalette,"palette",L"命令面板",L'J'},
    {NewTab,"new_tab",L"新建标签页",L'T'},
    {ClosePane,"close_pane",L"关闭当前窗格",L'W'},
    {Right,"split_right",L"向右分屏",L'D'},
    {Below,"split_down",L"向下分屏",L'E'},
    {NextPane,"next_pane",L"切换窗格",L'P'},
    {Browse,"browse",L"浏览当前目录",L'B'},
    {ShowThemes,"themes",L"配色方案",L'K'},
    {SearchBuffer,"search",L"搜索历史",L'F'},
    {Ssh,"ssh",L"SSH 连接",L'S'},
    {ReloadSettings,"reload",L"重新加载设置",L'R'},
    {SelectScreen,"select",L"选择当前屏幕",L'A'},
    {Copy,"copy",L"复制文字",L'C'},
    {Paste,"paste",L"粘贴文字或图片",L'V'}
};
struct Shortcuts {
    std::array<wchar_t,std::size(bindings)> letters{};
    Shortcuts() {
        for (size_t i=0;i<letters.size();++i) letters[i]=bindings[i].letter;
    }
    unsigned action(unsigned vk) const {
        for (size_t i=0;i<letters.size();++i)
            if (letters[i] && letters[i]==vk) return bindings[i].action;
        return 0;
    }
    std::wstring label(unsigned id,const wchar_t* separator=L"\t") const {
        for (size_t i=0;i<letters.size();++i)
            if (bindings[i].action==id && letters[i]) return std::wstring(separator)+L"Ctrl+Shift+"+letters[i];
        return {};
    }
    void validate() const;
};
