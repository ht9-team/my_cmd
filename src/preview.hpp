#pragma once
#include "document.hpp"
#include "file_list.hpp"
#include <windows.h>
#include <memory>
#include <map>
#include <optional>

constexpr UINT PreviewReady=WM_APP+3;
struct Raster {
    UINT width=0,height=0;
    std::vector<BYTE> pixels;
};
using Picture=std::shared_ptr<const Raster>;
struct PreviewRequest {
    enum Kind { list, file, clear } kind;
    std::filesystem::path path,focus;
    uintmax_t page=0;
    bool source=false,refresh=false;
    FileOrder order=FileOrder::name;
};
struct PreviewResult {
    bool listing=false,favorite=false;
    FolderContents contents;
    Document document;
    Picture image;
    std::map<size_t,Picture> illustrations;
    std::wstring info,error;
};
bool isPicture(const std::filesystem::path& file);
class PreviewLoader {
    struct State;
    std::shared_ptr<State> state;
public:
    PreviewLoader()=default;
    PreviewLoader(const PreviewLoader&)=delete;
    ~PreviewLoader();
    void submit(HWND window,PreviewRequest request);
    void cancel();
    std::optional<PreviewResult> take();
};
