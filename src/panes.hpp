#pragma once
#include "renderer.hpp"
#include "session.hpp"
#include "workspace.hpp"
#include <algorithm>
#include <deque>

ShellKind shellKind(const std::wstring& name);
struct Pane {
    UINT_PTR id;
    Rect box;
    std::wstring label;
    Screen screen;
    std::unique_ptr<Session> session;
    std::optional<Selection> selection;
    bool remote=false;
    int wheelRemainder=0;
    ShellKind kind;
    std::filesystem::path directory,pendingDirectory;
    const std::filesystem::path& cwd() {
        if (!remote && session && kind!=ShellKind::fallback && kind!=ShellKind::wsl) {
            auto live=session->workingDirectory();
            if (!live.empty() && std::filesystem::path(live).is_absolute()) directory=live;
        }
        return directory;
    }

    Pane(HWND hwnd,UINT_PTR key,const std::wstring& command,int width,int height,int limit,const std::filesystem::path& start);
    const std::wstring& title() const { return screen.title.empty() ? label : screen.title; }
    std::wstring_view tabTitle() const {
        if (remote || screen.title.empty()) return label;
        std::wstring_view value=screen.title;
        for (std::wstring_view prefix:{L"Administrator: ",L"管理员: ",L"管理员： "})
            if (value.starts_with(prefix)) { value.remove_prefix(prefix.size()); break; }
        if (value.size()>3 && value[1]==L':' && value.ends_with(L".exe")) return label;
        return value;
    }
    void send(std::string bytes) {
        if (!session) return;
        screen.scrollView(-screen.offset());
        selection.reset();
        session->send(std::move(bytes));
    }
};
struct Node {
    std::unique_ptr<Pane> pane;
    std::unique_ptr<Node> first, second;
    bool stacked = false;
    float ratio=0.5f;
    Rect bounds,divider;
    Pane* findPane(UINT_PTR key) const {
        if (pane) return pane->id==key?pane.get():nullptr;
        if (auto match=first->findPane(key)) return match;
        return second->findPane(key);
    }
    Pane* paneAt(float x,float y) const {
        // A zoomed pane fills the content area outside its normal split bounds.
        if (pane) return pane->box.contains(x,y)?pane.get():nullptr;
        if (auto match=first->paneAt(x,y)) return match;
        return second->paneAt(x,y);
    }
    Node* barAt(float x,float y) {
        if (pane || !bounds.contains(x,y)) return nullptr;
        if (divider.contains(x,y)) return this;
        if (auto node=first->barAt(x,y)) return node;
        return second->barAt(x,y);
    }
    Node* ancestor(Pane* child,bool vertical) {
        if (pane) return nullptr;
        std::vector<Pane*> list;
        first->leaves(list);
        auto& branch=std::find(list.begin(),list.end(),child)!=list.end()?first:second;
        if (auto node=branch->ancestor(child,vertical)) return node;
        return stacked==vertical?this:nullptr;
    }
    explicit Node(std::unique_ptr<Pane> p) : pane(std::move(p)) {}
    Node(std::unique_ptr<Node> a,std::unique_ptr<Node> b,bool vertical)
        : first(std::move(a)),second(std::move(b)),stacked(vertical) {}
    void leaves(std::vector<Pane*>& list) const {
        if (pane) list.push_back(pane.get());
        else { first->leaves(list); second->leaves(list); }
    }
};
using Tree = std::unique_ptr<Node>;
Tree* locate(Tree& root,Pane* pane);
bool removeLeaf(Tree& root,Pane* pane);
struct Tab {
    Tree root;
    Pane* focus;
    TabOptions options;
    bool unread=false;
    uint64_t visited=0;
    std::wstring_view title() const {
        return options.name.empty()?focus->tabTitle():std::wstring_view(options.name);
    }
    Node* dividerAt(float x,float y) const {
        return options.zoomed?nullptr:root->barAt(x,y);
    }
    std::vector<Pane*> panes() const {
        std::vector<Pane*> out;
        root->leaves(out);
        return out;
    }
};

SavedTab snapshotTab(const Tab& tab);
UINT_PTR choosePane(HWND owner,const Theme& theme,const std::vector<Tab>& tabs,const Pane& active);

class ClosedTabs {
    struct Entry { UINT_PTR id; std::wstring title; SavedTab tab; };
    std::deque<Entry> items;
public:
    bool empty() const { return items.empty(); }
    UINT_PTR latest() const { return empty()?0:items.front().id; }
    void remember(const Tab& tab);
    UINT_PTR choose(HWND owner,const Theme& theme) const;
    const SavedTab* find(UINT_PTR id) const;
    void forget(UINT_PTR id);
};
