#pragma once
#include "settings.hpp"
#include <vector>

// Snapshot of the state used to describe commands while a popup is open.
struct CommandState {
    bool pinned=false,zoomed=false,split=false,remote=false,selection=false;
    bool fullscreen=false,closed=false,previewKey=false,retry=false;
};
struct Command {
    unsigned id;
    std::wstring title,group,keys,aliases;
    bool enabled=true;
};
std::vector<Command> commands(const Settings& settings,const CommandState& state);
unsigned fixedShortcut(unsigned vk);
bool matchesTerms(std::wstring_view text,std::wstring_view query);
