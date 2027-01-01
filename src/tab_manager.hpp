#pragma once
#include "panes.hpp"
#include "commands.hpp"

struct TabManager {
    std::vector<Tab> tabs;
    size_t current=0;
    ClosedTabs closed;
    size_t paneCount() const;
    size_t pinnedCount() const;
    void focus(size_t index,Pane* pane);
    void moveCurrent(size_t target);
    bool togglePinned();
    void describe(CommandState& state) const;
    std::optional<size_t> previous() const;
    std::optional<size_t> nextInGroup() const;
    bool moveOne(bool right);
    void rename(HWND owner,const Settings& settings);
    void remove(size_t index,bool remember);
    // nullopt indicates the confirmed target set became stale.
    std::optional<size_t> closeGroup(HWND owner,unsigned action);
    void resetDividers();
private:
    uint64_t visits=0;
    bool canMove(bool right) const;
};
