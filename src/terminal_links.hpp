#pragma once
#include "screen.hpp"

struct TerminalLink {
    std::wstring text;
    bool web=false;
    Point first,last;
    unsigned line=0;
    bool operator==(const TerminalLink&) const=default;
};
// Hit testing reads display cells only. No file access or network activity.
std::optional<TerminalLink> terminalLink(const Screen& screen,Point hit,bool allowFiles);
