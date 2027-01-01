#include "tab_manager.hpp"
#include "preferences.hpp"
#include <stdexcept>
#include <utility>

namespace {
bool candidate(const Tab& tab,size_t index,size_t current,unsigned action) {
    if (index==current || tab.options.pinned) return false;
    return action==CloseOthers || (action==CloseToRight && index>current) || (action==CloseToLeft && index<current);
}
struct Group {
    std::vector<size_t> indices;
    std::vector<UINT_PTR> panes;
    bool operator==(const Group&) const=default;
};
Group targets(const TabManager& model,unsigned action) {
    Group result;
    for (size_t i=0;i<model.tabs.size();++i) {
        const auto& tab=model.tabs[i];
        if (!candidate(tab,i,model.current,action)) continue;
        result.indices.push_back(i);
        for (auto pane:tab.panes()) result.panes.push_back(pane->id);
    }
    return result;
}
void resetNode(Node& node) {
    if (node.pane) return;
    node.ratio=0.5f;
    resetNode(*node.first);
    resetNode(*node.second);
}
}
size_t TabManager::paneCount() const {
    size_t count=0;
    for (auto& tab:tabs) count+=tab.panes().size();
    return count;
}
size_t TabManager::pinnedCount() const {
    return size_t(std::count_if(tabs.begin(),tabs.end(),[](const Tab& t){return t.options.pinned;}));
}
void TabManager::focus(size_t index,Pane* pane) {
    current=index;
    auto& tab=tabs[index];
    tab.unread=false;
    tab.visited=++visits;
    if (pane) tab.focus=pane;
}
std::optional<size_t> TabManager::previous() const {
    std::optional<size_t> best;
    for (size_t i=0;i<tabs.size();++i)
        if (i!=current && tabs[i].visited && (!best || tabs[i].visited>tabs[*best].visited)) best=i;
    return best;
}
std::optional<size_t> TabManager::nextInGroup() const {
    const auto& group=tabs[current].options.group;
    if (!group.empty()) for (size_t n=1;n<tabs.size();++n) {
        auto i=(current+n)%tabs.size();
        if (tabs[i].options.group==group) return i;
    }
    return {};
}
void TabManager::moveCurrent(size_t to) {
    auto begin=tabs.begin();
    if (current<to) std::rotate(begin+current,begin+current+1,begin+to+1);
    else if (current>to) std::rotate(begin+to,begin+current,begin+current+1);
    current=to;
}
bool TabManager::canMove(bool right) const {
    if (right?current+1>=tabs.size():current==0) return false;
    return tabs[right?current+1:current-1].options.pinned==tabs[current].options.pinned;
}
bool TabManager::moveOne(bool right) {
    if (!canMove(right)) return false;
    moveCurrent(right?current+1:current-1);
    return true;
}
bool TabManager::togglePinned() {
    auto boundary=pinnedCount();
    bool pin=!tabs[current].options.pinned;
    tabs[current].options.pinned=pin;
    moveCurrent(pin?boundary:boundary-1);
    return pin;
}
void TabManager::describe(CommandState& state) const {
    const auto& tab=tabs[current];
    state.pinned=tab.options.pinned;
    state.zoomed=tab.options.zoomed;
    state.split=!tab.root->pane;
    state.closed=!closed.empty();
    state.sameGroup=nextInGroup().has_value();
    state.previous=previous().has_value();
    state.moveLeft=canMove(false);
    state.moveRight=canMove(true);
    for (size_t i=0;i<tabs.size();++i) {
        if (candidate(tabs[i],i,current,CloseToLeft)) ++state.leftCount;
        if (candidate(tabs[i],i,current,CloseToRight)) ++state.rightCount;
    }
}
void TabManager::rename(HWND owner,const Settings& settings) {
    auto id=tabs[current].focus->id;
    std::vector<std::wstring> groups;
    for (const auto& tab:tabs) {
        const auto& group=tab.options.group;
        if (!group.empty() && std::find(groups.begin(),groups.end(),group)==groups.end()) groups.push_back(group);
    }
    auto name=editTabName(owner,settings,tabs[current].options,groups);
    if (!name || !IsWindow(owner)) return;
    for (auto& tab:tabs) if (tab.root->findPane(id)) {
        tab.options.name=std::move(name->name);
        tab.options.group=std::move(name->group);
        tab.options.color=name->color;
        return;
    }
}
void TabManager::remove(size_t index,bool remember) {
    if (tabs.size()>1 && remember) closed.remember(tabs[index]);
    tabs.erase(tabs.begin()+index);
    if (!tabs.empty() && (index<current || current==tabs.size())) --current;
}
std::optional<size_t> TabManager::closeGroup(HWND owner,unsigned action) {
    auto anchor=tabs[current].focus->id;
    auto plan=targets(*this,action);
    if (plan.indices.empty()) return 0;
    auto message=L"将关闭 "+std::to_wstring(plan.indices.size())+L" 个标签，共 "+
        std::to_wstring(plan.panes.size())+L" 个窗格。当前标签和固定标签会保留。\r\n\r\n"
        L"运行中的程序将结束，未保存的内容可能丢失。最近关闭列表仅保留最后 10 个标签的布局和目录。";
    if (MessageBoxW(owner,message.c_str(),L"My Cmd · 批量关闭标签",MB_ICONWARNING|MB_YESNO|MB_DEFBUTTON2)!=IDYES)
        return 0;
    // OutputReady may remove a pane or the entire window during MessageBox.
    // Never apply an old selection to a different set of sessions.
    if (!IsWindow(owner) || tabs.empty()) return 0;
    if (tabs[current].focus->id!=anchor || targets(*this,action)!=plan)
        return std::nullopt;
    for (auto it=plan.indices.rbegin();it!=plan.indices.rend();++it) remove(*it,true);
    return plan.indices.size();
}
void TabManager::resetDividers() {
    auto& tab=tabs[current];
    tab.options.zoomed=false;
    resetNode(*tab.root);
}
