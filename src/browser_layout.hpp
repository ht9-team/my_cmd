#pragma once
#include "file_list.hpp"

// Persist only presentation settings. No folder names, documents or history.
struct BrowserLayout {
    FileOrder order=FileOrder::name;
    int width=0; // Device-independent pixels. Zero selects the responsive width.
    bool hidden=false;
    bool operator==(const BrowserLayout&) const=default;
};
BrowserLayout readBrowserLayout();
void writeBrowserLayout(const BrowserLayout& before,const BrowserLayout& after,bool reset=false);
