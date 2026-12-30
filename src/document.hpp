#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

struct Span {
    enum Style { bold,italic,link,code,strike,keyword,comment,literal,number,property };
    Style style;
    unsigned start,length;
};
struct RichText {
    std::wstring text;
    std::vector<Span> spans;
};
struct Block {
    enum Kind { paragraph,heading,code,rule,table,text } kind=paragraph;
    int level=0,indent=0;
    bool quote=false,header=false,alternate=false;
    std::wstring marker,imagePath,language;
    size_t imageEnd=0;
    std::vector<RichText> cells;
};
struct TextHit {
    size_t block,cell;
    unsigned start;
};
struct Document {
    std::wstring source,encoding,language;
    std::vector<Block> blocks;
    bool markdown=false;
    uintmax_t page=0,pages=1;
    void highlight();
    void format(bool render);
    std::vector<TextHit> findText(std::wstring_view query,bool sensitive) const;
    static Document read(const std::filesystem::path& file,bool markdown,uintmax_t page=0,bool sourceOnly=false);
};
