#pragma once
#include "preview.hpp"

// Flat preorder keeps scroll, selection and removal of a subtree inexpensive.
// An expansion reads a single level on a separate cancellable worker.
class FolderTree {
    PreviewLoader reader;
    int loading=-1;
    void append(int parent,const std::vector<FileItem>& items,bool truncated);
public:
    struct Entry {
        std::filesystem::path path;
        int depth=0;
        bool expanded=false,leaf=false;
    };
    std::vector<Entry> nodes;
    int cursor=0,first=0;
    std::wstring info;
    bool open() const { return !nodes.empty(); }
    const std::filesystem::path& current() const { return nodes[cursor].path; }
    bool pending(int row) const { return loading==row; }
    void start(const std::filesystem::path& folder,const std::vector<FileItem>& items,bool truncated);
    void clear();
    void reveal(int visible);
    void toggle(HWND owner);
    void receive();
};
