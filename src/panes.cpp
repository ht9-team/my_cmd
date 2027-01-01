#include "panes.hpp"
#include "picker.hpp"

static std::wstring nameOf(const std::wstring& command) {
    bool quoted = command.front() == '"';
    auto exe = command.substr(quoted,command.find(quoted?L'"':L' ',quoted)-quoted);
    return std::filesystem::path(exe).stem().wstring();
}
ShellKind shellKind(const std::wstring& name) {
    if (!_wcsicmp(name.c_str(),L"cmd")) return ShellKind::cmd;
    if (!_wcsicmp(name.c_str(),L"powershell")) return ShellKind::powershell;
    if (!_wcsicmp(name.c_str(),L"pwsh")) return ShellKind::pwsh;
    if (!_wcsicmp(name.c_str(),L"wsl")) return ShellKind::wsl;
    return ShellKind::fallback;
}

Pane::Pane(HWND hwnd,UINT_PTR key,const std::wstring& command,int width,int height,int limit,const std::filesystem::path& start)
    : id(key), label(nameOf(command)), screen(width,height,limit),
      session(std::make_unique<Session>(hwnd,id,command,width,height,start.wstring())),
      kind(shellKind(label)),directory(start) {}

Tree* locate(Tree& root,Pane* pane) {
    if (root->pane) return root->pane.get()==pane ? &root : nullptr;
    if (auto match = locate(root->first,pane)) return match;
    return locate(root->second,pane);
}
bool removeLeaf(Tree& root,Pane* pane) {
    if (root->pane) {
        if (root->pane.get()!=pane) return false;
        root.reset();
        return true;
    }
    if (!removeLeaf(root->first,pane) && !removeLeaf(root->second,pane)) return false;
    if (!root->first || !root->second) {
        auto sibling = std::move(root->first ? root->first : root->second);
        root = std::move(sibling);
    }
    return true;
}

static void snapshotNode(const Node& node,Pane* selected,std::vector<SavedNode>& out) {
    auto& entry=out.emplace_back();
    if (node.pane) {
        entry.focused=node.pane.get()==selected;
        entry.shell=node.pane->remote?ShellKind::remote:node.pane->kind;
        const auto& live=node.pane->cwd();
        auto& pending=node.pane->pendingDirectory;
        if (!pending.empty() && !_wcsicmp(live.c_str(),pending.c_str())) pending.clear();
        entry.directory=pending.empty()?live:pending;
    } else {
        entry.split=node.stacked?2:1;
        entry.ratio=node.ratio;
        snapshotNode(*node.first,selected,out);
        snapshotNode(*node.second,selected,out);
    }
}
SavedTab snapshotTab(const Tab& tab) {
    SavedTab result;
    result.options=tab.options;
    snapshotNode(*tab.root,tab.focus,result.nodes);
    return result;
}

// Modal dialogs pump output messages. Snapshot display data, then resolve the
// chosen key against the current tree or history after the dialog closes.
namespace {
std::wstring pickerPrefix(const TabOptions& options) {
    auto label=options.group;
    if (options.color) {
        if (!label.empty()) label+=L" · ";
        label+=tabColorNames[options.color];
    }
    return label.empty()?L"":L"["+label+L"]  ";
}
struct Target {
    UINT_PTR key;
    std::wstring title,group,path,extra;
    bool active=false;
};
UINT_PTR pick(HWND owner,const Theme& theme,const std::vector<Target>& targets,bool closed) {
    unsigned preferred=0;
    if (!closed) for (size_t i=0;i<targets.size();++i)
        if (targets[i].active) preferred=unsigned(i+1);
    auto id=showPicker(owner,theme,closed?L"最近关闭的标签":L"标签和窗格",
        closed?L"按分组、名称或目录查找关闭的标签":L"按分组、颜色、标签名、窗口标题或目录筛选",
        [&](std::wstring_view query,bool) {
            PickerRows rows;
            for (size_t i=0;i<targets.size();++i) {
                const auto& t=targets[i];
                if (matchesTerms(t.title+L" "+t.group+L" "+t.path+L" "+t.extra,query))
                    rows.push_back({unsigned(i+1),t.title,t.group,t.path});
            }
            return rows;
        },{},nullptr,closed?L"恢复":L"定位",256,preferred);
    return id && id<=targets.size()?targets[id-1].key:0;
}
}
UINT_PTR choosePane(HWND owner,const Theme& theme,const std::vector<Tab>& tabs,const Pane& active) {
    std::vector<Target> targets;
    for (size_t i=0;i<tabs.size();++i) {
        const auto& tab=tabs[i];
        auto panes=tab.panes();
        for (size_t j=0;j<panes.size();++j) {
            auto& pane=*panes[j];
            std::wstring number=(&pane==&active)?L"●  ":L"";
            number+=std::to_wstring(i+1);
            if (panes.size()>1) number+=L"."+std::to_wstring(j+1);
            std::wstring label=tab.options.pinned?L"[固定]  ":L"";
            label+=pickerPrefix(tab.options);
            if (!tab.options.name.empty()) label+=tab.options.name+L"  ·  ";
            label+=pane.tabTitle();
            targets.push_back({pane.id,std::move(label),std::move(number),
                               pane.remote?L"":pane.cwd().wstring(),pane.label,&pane==&active});
        }
    }
    return pick(owner,theme,targets,false);
}

void ClosedTabs::remember(const Tab& tab) {
    // Each recreated pane receives a fresh, monotonically increasing key.
    items.push_front({tab.focus->id,std::wstring(tab.title()),snapshotTab(tab)});
    if (items.size()>10) items.pop_back();
}
UINT_PTR ClosedTabs::choose(HWND owner,const Theme& theme) const {
    std::vector<Target> targets;
    for (const auto& entry:items) {
        auto& saved=entry.tab;
        Target t{entry.id,pickerPrefix(saved.options)+entry.title,std::to_wstring((saved.nodes.size()+1)/2)+L" 窗格",{},{}};
        if (saved.options.pinned) t.title=L"[固定]  "+t.title;
        for (auto& n:saved.nodes) if (!n.split && n.shell!=ShellKind::remote) {
            if (n.focused) t.path=n.directory.wstring();
            else t.extra+=L" "+n.directory.wstring();
        }
        targets.push_back(std::move(t));
    }
    return pick(owner,theme,targets,true);
}
const SavedTab* ClosedTabs::find(UINT_PTR id) const {
    for (auto& item:items) if (item.id==id) return &item.tab;
    return nullptr;
}
void ClosedTabs::forget(UINT_PTR id) {
    std::erase_if(items,[&](const Entry& item){return item.id==id;});
}
