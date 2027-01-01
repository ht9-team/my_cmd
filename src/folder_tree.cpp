#include "folder_tree.hpp"
#include <algorithm>
#include <iterator>
#include <utility>

void FolderTree::clear() {
    if (loading>=0) reader.cancel();
    nodes.clear();
    info.clear();
    cursor=first=0;
    loading=-1;
}
void FolderTree::start(const std::filesystem::path& folder,const std::vector<FileItem>& items,bool truncated) {
    clear();
    nodes.push_back({folder});
    append(0,items,truncated);
}
void FolderTree::append(int parent,const std::vector<FileItem>& items,bool truncated) {
    std::vector<Entry> children;
    for (const auto& item:items) if (item.directory) {
        if (nodes.size()+children.size()>=MaxEntries) { truncated=true; break; }
        children.push_back({item.path,nodes[parent].depth+1});
    }
    info=truncated?L"目录树已截断，可进入子目录继续查看":children.empty()?L"没有子目录":L"";
    nodes[parent].expanded=!children.empty();
    nodes[parent].leaf=children.empty() && !truncated;
    nodes.insert(nodes.begin()+parent+1,std::make_move_iterator(children.begin()),std::make_move_iterator(children.end()));
    if (cursor>parent) cursor+=int(children.size());
}
void FolderTree::reveal(int visible) {
    first=std::clamp(first,std::max(0,cursor-visible+1),cursor);
    first=std::min(first,std::max(0,int(nodes.size())-visible));
}
void FolderTree::toggle(HWND owner) {
    if (loading>=0) {
        reader.cancel();
        if (std::exchange(loading,-1)==cursor) { info.clear(); return; }
    }
    auto& node=nodes[cursor];
    info.clear();
    if (node.leaf) { info=L"没有子目录，按 F5 刷新"; return; }
    if (node.expanded) {
        int end=cursor+1;
        while (end<int(nodes.size()) && nodes[end].depth>node.depth) ++end;
        node.expanded=false;
        nodes.erase(nodes.begin()+cursor+1,nodes.begin()+end);
        return;
    }
    if (node.depth>=32) { info=L"请先进入此目录再展开"; return; }
    reader.submit(owner,{PreviewRequest::list,node.path,{}});
    loading=cursor;
    info=L"正在读取子目录…";
}
void FolderTree::receive() {
    auto result=reader.take();
    if (!result || loading<0) return;
    auto row=std::exchange(loading,-1);
    if (!result->error.empty()) { info=result->error; return; }
    append(row,result->contents.items,result->contents.truncated);
}
