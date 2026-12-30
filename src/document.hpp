#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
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
struct Document {
    std::wstring source,encoding,language;
    std::vector<Block> blocks;
    bool markdown=false;
    uintmax_t page=0,pages=1;
    void highlight();
    void format(bool render);
    static Document read(const std::filesystem::path& file,bool markdown,uintmax_t page=0,bool sourceOnly=false);
};
