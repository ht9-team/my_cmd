#include "document.hpp"
#include <md4c.h>
#include <algorithm>
#include <fstream>
#include <stdexcept>
#include <cstring>

namespace {
struct Parser {
    std::vector<Block>& blocks;
    std::vector<unsigned> lists;
    std::vector<Span> spans;
    std::wstring marker;
    bool active=false;
    int quote=0,tableRow=0;
    Block& add(Block::Kind kind) {
        if (blocks.size()>=8192) throw std::runtime_error("Markdown 区块过多，按 F4 查看源码");
        active=true;
        auto& b=blocks.emplace_back();
        b.kind=kind;
        b.indent=int(std::min<size_t>(lists.size(),8));
        b.quote=quote>0;
        b.marker=std::move(marker);
        marker.clear();
        if (kind!=Block::table) b.cells.emplace_back();
        return b;
    }
    RichText& line() {
        if (!active) add(Block::paragraph);
        auto& columns=blocks.back().cells;
        if (columns.empty()) columns.emplace_back();
        return columns.back();
    }
    int begin(MD_BLOCKTYPE type,void* detail) {
        switch (type) {
        case MD_BLOCK_QUOTE: ++quote; active=false; break;
        case MD_BLOCK_UL: lists.push_back(0); break;
        case MD_BLOCK_OL: lists.push_back(static_cast<MD_BLOCK_OL_DETAIL*>(detail)->start); break;
        case MD_BLOCK_LI: {
            active=false;
            auto item=static_cast<MD_BLOCK_LI_DETAIL*>(detail);
            if (item->is_task) marker=item->task_mark==' '?L"☐":L"☑";
            else if (!lists.empty() && lists.back()) marker=std::to_wstring(lists.back()++)+L".";
            else marker=L"•";
            break;
        }
        case MD_BLOCK_H: add(Block::heading).level=int(static_cast<MD_BLOCK_H_DETAIL*>(detail)->level); break;
        case MD_BLOCK_P: add(Block::paragraph); break;
        case MD_BLOCK_HR: add(Block::rule); break;
        case MD_BLOCK_CODE: add(Block::code); break;
        case MD_BLOCK_TABLE:
            if (static_cast<MD_BLOCK_TABLE_DETAIL*>(detail)->col_count>32) return 1;
            tableRow=0;
            break;
        case MD_BLOCK_TR: add(Block::table).alternate=tableRow++%2==0; break;
        case MD_BLOCK_TH: case MD_BLOCK_TD:
            blocks.back().header=type==MD_BLOCK_TH;
            blocks.back().cells.emplace_back();
            break;
        default: break;
        }
        return 0;
    }
    int end(MD_BLOCKTYPE type) {
        switch (type) {
        case MD_BLOCK_UL: case MD_BLOCK_OL: if (!lists.empty()) lists.pop_back(); break;
        case MD_BLOCK_QUOTE: --quote; break;
        case MD_BLOCK_LI: marker.clear(); break;
        case MD_BLOCK_CODE: {
            auto& text=line().text;
            if (!text.empty() && text.back()=='\n') text.pop_back();
            break;
        }
        case MD_BLOCK_TH: case MD_BLOCK_TD: return 0;
        default: break;
        }
        active=false;
        return 0;
    }
    int start(MD_SPANTYPE type,void* detail) {
        auto& part=line();
        Span::Style style=Span::italic;
        if (type==MD_SPAN_STRONG) style=Span::bold;
        if (type==MD_SPAN_A || type==MD_SPAN_IMG) style=Span::link;
        if (type==MD_SPAN_CODE) style=Span::code;
        if (type==MD_SPAN_DEL) style=Span::strike;
        if (type==MD_SPAN_IMG) {
            auto src=static_cast<MD_SPAN_IMG_DETAIL*>(detail)->src;
            if (part.text.empty() && blocks.back().kind==Block::paragraph && src.size>0 && src.size<2048)
                blocks.back().imagePath.assign(src.text,src.size);
            part.text+=L"▧ ";
        }
        spans.push_back({style,unsigned(part.text.size()),0});
        return 0;
    }
    int finish(MD_SPANTYPE type) {
        auto& part=line();
        if (type==MD_SPAN_IMG && !blocks.back().imagePath.empty() && !blocks.back().imageEnd)
            blocks.back().imageEnd=part.text.size();
        if (spans.empty()) return 1;
        auto style=spans.back();
        spans.pop_back();
        style.length=unsigned(part.text.size())-style.start;
        if (style.length) part.spans.push_back(style);
        return 0;
    }
    int append(MD_TEXTTYPE type,const MD_CHAR* s,MD_SIZE length) {
        auto& text=line().text;
        if (type==MD_TEXT_BR) text+=L'\n';
        else if (type==MD_TEXT_SOFTBR) text+=L' ';
        else if (type==MD_TEXT_ENTITY) {
            std::wstring_view entity(s,length);
            if (entity==L"&amp;") text+=L'&';
            else if (entity==L"&lt;") text+=L'<';
            else if (entity==L"&gt;") text+=L'>';
            else if (entity==L"&quot;") text+=L'"';
            else if (entity==L"&nbsp;") text+=L' ';
            else text+=entity;
        } else text.append(s,length);
        return 0;
    }
};
std::wstring convert(std::string_view bytes,UINT cp,DWORD flags) {
    if (bytes.empty()) return {};
    int size=MultiByteToWideChar(cp,flags,bytes.data(),int(bytes.size()),nullptr,0);
    std::wstring text(size,0);
    if (size) MultiByteToWideChar(cp,flags,bytes.data(),int(bytes.size()),text.data(),size);
    return text;
}
}
Document Document::read(const std::filesystem::path& file,bool md) {
    Document doc;
    doc.markdown=md;
    std::ifstream in(file,std::ios::binary);
    if (!in) throw std::runtime_error("无法读取文件");
    std::string bytes(1024*1024+1,0);
    in.read(bytes.data(),std::streamsize(bytes.size()));
    if (in.bad()) throw std::runtime_error("读取文件失败");
    if (in.gcount()>1024*1024) throw std::runtime_error("文本预览上限为 1 MiB");
    bytes.resize(size_t(in.gcount()));
    if (bytes.starts_with("\xff\xfe") || bytes.starts_with("\xfe\xff")) {
        if (bytes.size()%2) throw std::runtime_error("UTF-16 文件不完整");
        bool le=bytes[0]=='\xff';
        doc.encoding=le?L"UTF-16 LE":L"UTF-16 BE";
        for (size_t i=2;i<bytes.size();i+=2) {
            auto lo=static_cast<unsigned char>(bytes[le?i:i+1]);
            auto hi=static_cast<unsigned char>(bytes[le?i+1:i]);
            doc.source+=wchar_t(lo+256*hi);
        }
    } else {
        if (bytes.find('\0')!=bytes.npos) throw std::runtime_error("二进制文件无法作为文本预览");
        if (bytes.starts_with("\xef\xbb\xbf")) bytes.erase(0,3);
        doc.encoding=L"UTF-8";
        doc.source=convert(bytes,CP_UTF8,MB_ERR_INVALID_CHARS);
        if (doc.source.empty() && !bytes.empty()) {
            doc.encoding=L"GB18030";
            doc.source=convert(bytes,54936,MB_ERR_INVALID_CHARS);
            if (doc.source.empty()) { doc.encoding=L"ANSI"; doc.source=convert(bytes,CP_ACP,0); }
        }
    }
    if (doc.source.find(L'\0')!=doc.source.npos) throw std::runtime_error("不是有效的文本文件");
    doc.format(md);
    return doc;
}
void Document::format(bool render) {
    blocks.clear();
    if (!render) {
        size_t start=0;
        while (start<source.size()) {
            auto end=source.find(L'\n',start);
            if (end==source.npos) end=source.size();
            auto& b=blocks.emplace_back();
            b.kind=Block::text;
            b.level=int(blocks.size());
            auto n=end-start;
            if (n && source[end-1]==L'\r') --n;
            b.cells.push_back({source.substr(start,n),{}});
            if (blocks.size()==30000) break;
            start=end+1;
        }
        return;
    }
    Parser parser{blocks};
    // Abort parsing on callback failure. Exceptions must not cross the C ABI.
    MD_PARSER callbacks{};
    callbacks.flags=MD_DIALECT_GITHUB|MD_FLAG_NOHTML;
    callbacks.enter_block=[](MD_BLOCKTYPE t,void* d,void* u) { try {return static_cast<Parser*>(u)->begin(t,d);} catch (...) {return 1;} };
    callbacks.leave_block=[](MD_BLOCKTYPE t,void*,void* u) { try {return static_cast<Parser*>(u)->end(t);} catch (...) {return 1;} };
    callbacks.enter_span=[](MD_SPANTYPE t,void* d,void* u) { try {return static_cast<Parser*>(u)->start(t,d);} catch (...) {return 1;} };
    callbacks.leave_span=[](MD_SPANTYPE t,void*,void* u) { try {return static_cast<Parser*>(u)->finish(t);} catch (...) {return 1;} };
    callbacks.text=[](MD_TEXTTYPE t,const MD_CHAR* text,MD_SIZE n,void* u) {
        try {return static_cast<Parser*>(u)->append(t,text,n);} catch (...) {return 1;}
    };
    if (md_parse(source.data(),unsigned(source.size()),&callbacks,&parser)!=0)
        format(false);
}
