#include "terminal_links.hpp"
#include <cwchar>
#include <cwctype>

namespace {
using Text=std::wstring_view;
bool digits(Text s) {
    return !s.empty() && s.find_first_not_of(L"0123456789")==s.npos;
}
bool badChar(wchar_t c) {
    return c<32 || c==127 || (c>=0x202a && c<=0x202e) || (c>=0x2066 && c<=0x2069);
}
bool webUrl(Text s) {
    size_t n=s.size()>=8 && !_wcsnicmp(s.data(),L"https://",8)?8:
             s.size()>=7 && !_wcsnicmp(s.data(),L"http://",7)?7:0;
    if (!n || s.find_first_of(L" \\\"<>")!=s.npos) return false;
    auto host=s.substr(n,s.find_first_of(L"/?#",n)-n);
    return !host.empty() && host.front()!=L':' && host.find(L'@')==host.npos;
}
unsigned lineNumber(Text value) {
    if (value.size()>9) return 0;
    unsigned result=0;
    for (auto c:value) result=result*10+unsigned(c-L'0');
    return result;
}
void diagnostic(Text& s,unsigned& line) {
    // GCC/Clang path:line:column and MSVC path(line,column).
    for (int i=0;i<2;++i) {
        auto pos=s.rfind(L':');
        if (pos==s.npos || !digits(s.substr(pos+1))) break;
        line=lineNumber(s.substr(pos+1));
        s=s.substr(0,pos);
    }
    auto paren=s.rfind(L'(');
    if (paren!=s.npos && s.ends_with(L')')) {
        auto numbers=s.substr(paren+1,s.size()-paren-2);
        auto comma=numbers.find(L',');
        if (digits(numbers.substr(0,comma)) && (comma==numbers.npos || digits(numbers.substr(comma+1)))) {
            line=lineNumber(numbers.substr(0,comma));
            s=s.substr(0,paren);
        }
    }
}
bool filePath(Text s) {
    if (s.empty() || s.find_first_of(L"<>\"|?*")!=s.npos || s.starts_with(L'/') || s.starts_with(L'\\')) return false;
    if (s.find(L':')!=s.npos)
        return s.size()>=3 && ((s[0]>=L'A' && s[0]<=L'Z') || (s[0]>=L'a' && s[0]<=L'z')) &&
            s[1]==L':' && (s[2]==L'\\' || s[2]==L'/') && s.find(L':',2)==s.npos;
    auto dot=s.rfind(L'.');
    return s.find_first_of(L"\\/")!=s.npos || (dot!=s.npos && dot+1<s.size() && std::iswalnum(s[dot+1]));
}
}
std::optional<TerminalLink> terminalLink(const Screen& screen,Point hit,bool allowFiles) {
    if (screen.mouseMode || screen.alternate() || hit.y<0 || hit.y>=screen.lines() ||
        hit.x<0 || hit.x>=screen.columns()) return {};
    constexpr size_t limit=8192;
    int top=hit.y;
    while (top>screen.offset()-screen.historySize() && screen.row(top-1).wrapped) {
        if (hit.y-top>=int(limit)/screen.columns()+1) return {};
        --top;
    }
    std::wstring text;
    std::vector<Point> positions;
    size_t at=text.npos;
    for (int y=top;y<screen.lines()+screen.offset();++y) {
        const auto& row=screen.row(y);
        for (int x=0,end=row.used();x<end;++x) {
            const auto& cell=row[x];
            if (!cell.width) continue;
            if (y==hit.y && hit.x>=x && hit.x<x+cell.width) at=text.size();
            if (cell.text.empty()) text+=L' ';
            else text+=cell.text;
            if (text.size()>limit) return {};
            positions.resize(text.size(),Point{x,y});
        }
        if (!row.wrapped) break;
    }
    if (at==text.npos) return {};
    Text line=text;
    size_t begin=0,end=0;
    bool quoted=false;
    for (wchar_t quote:{L'"',L'\''}) {
        auto left=line.rfind(quote,at);
        auto right=line.find(quote,at+1);
        if (left==line.npos || right==line.npos || left==at ||
            std::count(line.begin(),line.begin()+left,quote)%2) continue;
        begin=left+1;
        end=right;
        quoted=true;
        break;
    }
    if (!quoted) {
        constexpr Text separators=L" \t\"'<>|\u0060，。；、";
        if (separators.find(line[at])!=line.npos) return {};
        begin=line.find_last_of(separators,at)+1;
        end=std::min(line.size(),line.find_first_of(separators,at));
        while (begin<end && Text(L"([{").find(line[begin])!=line.npos) ++begin;
        while (end>begin && Text(L".,;!:").find(line[end-1])!=line.npos) --end;
        for (auto pair:{L"()",L"[]",L"{}"}) {
            auto token=line.substr(begin,end-begin);
            if (token.ends_with(pair[1]) &&
                std::count(token.begin(),token.end(),pair[1])>std::count(token.begin(),token.end(),pair[0])) --end;
        }
    }
    Text token=line.substr(begin,end-begin);
    if (token.empty() || std::any_of(token.begin(),token.end(),badChar)) return {};
    bool web=webUrl(token);
    unsigned number=0;
    if (!web) {
        if (!allowFiles) return {};
        if (quoted) {
            // A suffix outside quotes belongs to the diagnostic, not to the filename.
            auto suffix=line.substr(end+1);
            suffix=suffix.substr(0,suffix.find_first_not_of(L":0123456789(),"));
            if (suffix.ends_with(L':')) suffix.remove_suffix(1);
            diagnostic(suffix,number);
            if (!suffix.empty()) number=0;
        } else diagnostic(token,number);
        if (!filePath(token)) return {};
    }
    if (at<begin || at>=begin+token.size()) return {};
    auto last=positions[begin+token.size()-1];
    last.x+=screen.row(last.y)[last.x].width-1;
    return TerminalLink{std::wstring(token),web,positions[begin],last,number};
}
