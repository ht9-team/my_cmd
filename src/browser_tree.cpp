#include "browser.hpp"
#include <algorithm>

void Browser::toggleTree() {
    if (listing || folder.empty()) return;
    if (view.hidden) toggleSidebar();
    leave();
    if (tree.open()) tree.clear();
    else tree.start(folder,items,truncated);
}

bool Browser::treeKey(unsigned vk) {
    auto& row=tree.cursor;
    const auto& node=tree.nodes[row];
    int last=int(tree.nodes.size())-1;
    if (!tree.pending(row)) tree.info.clear();
    switch (vk) {
    case VK_ESCAPE: toggleTree(); break;
    case VK_UP: row=std::max(0,row-1); break;
    case VK_DOWN: row=std::min(last,row+1); break;
    case VK_HOME: row=0; break;
    case VK_END: row=last; break;
    case VK_PRIOR: row=std::max(0,row-visible); break;
    case VK_NEXT: row=std::min(last,row+visible); break;
    case VK_SPACE: tree.toggle(owner); break;
    case VK_RIGHT:
        if (node.expanded) ++row;
        else if (!tree.pending(row)) tree.toggle(owner);
        break;
    case VK_LEFT:
        if (node.expanded || tree.pending(row)) tree.toggle(owner);
        else while (row>0 && tree.nodes[--row].depth>=node.depth) {}
        break;
    case VK_RETURN:
        if (tree.current()==folder) toggleTree();
        else browse(tree.current());
        break;
    default: return false;
    }
    if (tree.open()) tree.reveal(visible);
    hover=-1;
    return true;
}

void Browser::drawTree(Renderer& r,const Settings& t) {
    float s=scale;
    r.target->PushAxisAlignedClip(list.bounds(),D2D1_ANTIALIAS_MODE_ALIASED);
    for (int i=tree.first;i<std::min(tree.first+visible+1,rowCount());++i) {
        const auto& node=tree.nodes[i];
        float y=list.y+(i-tree.first)*32*s;
        float x=8*s+std::min(node.depth*14*s,std::max(0.f,list.w-106*s));
        bool focused=i==tree.cursor;
        if (focused || i==hover) r.rounded({6*s,y,list.w-12*s,30*s},5*s,focused?t.accent:t.foreground,focused?0.16f:0.07f);
        r.code(tree.pending(i)?L"…":node.leaf?L"·":node.expanded?L"−":L"+",{x+4*s,y,19*s,30*s},t.surface(78));
        r.icon(Icon::Folder,{x+18*s,y,26*s,30*s},t.light()?0x936100:0xEEC579);
        auto name=node.path.filename().wstring();
        r.text(name.empty()?node.path.wstring():name,{x+46*s,y,list.w-x-54*s,30*s},focused?t.accent:t.foreground);
    }
    if (rowCount()>visible) {
        float thumb=std::max(14*s,list.h*visible/rowCount());
        r.rounded({list.w-5*s,list.y+(list.h-thumb)*tree.first/(rowCount()-visible),3*s,thumb},s,t.surface(25));
    }
    r.target->PopAxisAlignedClip();
}
