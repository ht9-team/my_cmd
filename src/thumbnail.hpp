#pragma once
#include <cstdint>
#include <filesystem>
#include <string_view>
#include <vector>

struct Thumbnail {
    int columns=0,rows=0;
    std::vector<uint32_t> pixels;
    uint32_t color(int x,int y) const { return pixels[size_t(y)*columns+x]&0xFFFFFFu; }
};
inline constexpr size_t MaxInlineSequence=2*1024*1024;
Thumbnail inlineThumbnail(std::string_view sequence,int columns,int rows);
int printThumbnail(const std::filesystem::path& file);
