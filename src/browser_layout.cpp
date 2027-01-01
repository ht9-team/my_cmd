#include "browser_layout.hpp"
#include "local_state.hpp"
#include "locations.hpp"
#include "resources.hpp"
#include <toml++/toml.hpp>
#include <algorithm>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace {
constexpr std::string_view names[]={"name","reverse_name","newest","oldest","largest","smallest"};
static_assert(std::size(names)==std::size(orderNames));
bool validWidth(int64_t width) { return width==0 || (width>=110 && width<=560); }
BrowserLayout readLayout(const std::filesystem::path& path) {
    if (!std::filesystem::exists(path)) return {};
    if (std::filesystem::file_size(path)>4096) throw std::runtime_error("文件浏览布局过大");
    std::ifstream stream(path,std::ios::binary);
    if (!stream) throw std::runtime_error("无法读取文件浏览布局");
    auto data=toml::parse(stream);
    auto width=data["width"].value_exact<int64_t>();
    auto hidden=data["hidden"].value_exact<bool>();
    auto name=data["order"].value_exact<std::string>();
    if (data["version"].value_exact<int64_t>()!=1 || !width || !validWidth(*width) || !hidden || !name)
        throw std::runtime_error("文件浏览布局格式无效");
    auto it=std::find(std::begin(names),std::end(names),*name);
    if (it==std::end(names)) throw std::runtime_error("无效的文件排序模式");
    return {FileOrder(it-std::begin(names)),int(*width),*hidden};
}
}

BrowserLayout readBrowserLayout() {
    return readLayout(localRoot()/L"FileBrowser.toml");
}
void writeBrowserLayout(const BrowserLayout& before,const BrowserLayout& after,bool reset) {
    if (!reset && before==after) return;
    auto root=localRoot();
    std::filesystem::create_directories(root);
    LocalWriteLock lock(root/L"FileBrowser.lock");
    auto path=root/L"FileBrowser.toml";
    // A second window may have changed the other fields since we opened.
    // Refuse to overwrite an invalid or newer format, even on reset.
    auto latest=readLayout(path);
    if (reset) latest={};
    else {
        if (before.order!=after.order) latest.order=after.order;
        if (before.width!=after.width) latest.width=after.width;
        if (before.hidden!=after.hidden) latest.hidden=after.hidden;
    }
    if (!validWidth(latest.width) || size_t(latest.order)>=std::size(names))
        throw std::runtime_error("文件浏览布局超出范围");
    std::ostringstream bytes;
    bytes<<toml::table{{"version",1},{"width",latest.width},{"hidden",latest.hidden},{"order",names[size_t(latest.order)]}};
    writeAtomic(path,bytes.str(),true,true);
}
