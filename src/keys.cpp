#include "keys.hpp"
#include <windows.h>
#include <algorithm>

std::string keySequence(unsigned key, bool shift, bool ctrl, bool alt, bool application) {
    int mod = 1 + shift + 2*alt + 4*ctrl;
    auto suffix = mod == 1 ? std::string{} : ";" + std::to_string(mod);
    auto final = [&](char c, bool ss3) {
        if (mod != 1) return "\x1b[1"+suffix+c;
        return std::string(ss3 ? "\x1bO" : "\x1b[")+c;
    };
    auto tilde = [&](int id) { return "\x1b[" + std::to_string(id) + suffix + "~"; };
    switch (key) {
    case VK_UP: return final('A',application);
    case VK_DOWN: return final('B',application);
    case VK_RIGHT: return final('C',application);
    case VK_LEFT: return final('D',application);
    case VK_HOME: return final('H',application);
    case VK_END: return final('F',application);
    case VK_INSERT: return tilde(2);
    case VK_DELETE: return tilde(3);
    case VK_PRIOR: return tilde(5);
    case VK_NEXT: return tilde(6);
    case VK_TAB: return shift ? "\x1b[Z" : "\t";
    case VK_ESCAPE: return "\x1b";
    case VK_BACK: return ctrl ? "\x08" : "\x7f";
    case VK_RETURN: return "\r";
    }
    if (key >= VK_F1 && key <= VK_F4) return final(char('P'+key-VK_F1),true);
    constexpr int f[]{15,17,18,19,20,21,23,24};
    if (key >= VK_F5 && key <= VK_F12) return tilde(f[key-VK_F5]);
    if (ctrl && !alt && key >= 'A' && key <= 'Z') return std::string(1,char(key-'A'+1));
    if (ctrl && !alt && key == VK_SPACE) return std::string(1,'\0');
    return {};
}
std::string pasteSequence(std::string text, bool bracketed) {
    std::string out;
    for (size_t i=0;i<text.size();++i) {
        if (text[i] == '\r' && i+1 < text.size() && text[i+1] == '\n') continue;
        auto c=static_cast<unsigned char>(text[i]);
        if ((c>=32 && c!=127) || c=='\t' || c=='\r' || c=='\n')
            out += c=='\n' ? '\r' : char(c);
    }
    return bracketed ? "\x1b[200~"+out+"\x1b[201~" : out;
}
std::string mouseSequence(int button, int x, int y, bool release, bool sgr) {
    if (sgr) return "\x1b[<" + std::to_string(button) + ";" + std::to_string(x+1) + ";" +
        std::to_string(y+1) + (release ? "m" : "M");
    if (x>222 || y>222) return {};
    return std::string("\x1b[M") + char(32 + (release?3:button)) + char(33+x) + char(33+y);
}

std::wstring flattenPaste(const std::wstring& text) {
    std::wstring out;
    bool newline=false;
    for (auto ch:text) {
        if (ch==L'\r' || ch==L'\n' || ch==0x2028 || ch==0x2029) { newline=true; continue; }
        if (newline) {
            if (ch==L' ' || ch==L'\t') continue;
            if (!out.empty() && out.back()!=L' ' && out.back()!=L'\t') out+=L' ';
            newline=false;
        }
        out+=ch;
    }
    return out;
}
