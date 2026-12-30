#include "screen.hpp"
#include <windows.h>
#include <cwctype>
#include <utility>

int Row::used() const {
    int n=int(size());
    while (n && (*this)[n-1].width==1 && (*this)[n-1].text.empty() &&
           (*this)[n-1].style.bg==Default && !(*this)[n-1].style.inverse &&
           !(*this)[n-1].style.underline && !(*this)[n-1].style.strike && !(*this)[n-1].style.overline) --n;
    return n;
}
void Row::compact() {
    // Omit unused right padding only in scrollback. A live grid must retain
    // its full column count for addressing and wide-character repairs.
    size_t length=size_t(used());
    resize(length);
    if (capacity()>length+16 && length*4<capacity()*3) shrink_to_fit();
}
size_t Screen::historyCapacity() const {
    size_t cells=0;
    for (const auto& line:history) cells+=line.capacity();
    return cells;
}
void Screen::setHistoryLimit(int lines) {
    limit=std::max(0,lines);
    while (int(history.size())>limit) history.pop_front();
    view=std::min(view,historySize());
}

// Rewrap the ordinary console only. Full-screen applications own the layout of the alternate grid.
void Screen::reflow(int columns,int lines) {
    const int oldHistory=int(history.size());
    std::deque<Row> result;
    Row current;
    Point cursor{};
    int savedView=-1;
    bool pending=false;
    int last=height-1;
    while (last>normal.at.y && !normal.rows[last].used()) --last;
    for (int y=-oldHistory;y<=last;++y) {
        Row& source=y<0?history[oldHistory+y]:normal.rows[y];
        if (y==-view) savedView=int(result.size());
        bool hasCursor=y==normal.at.y;
        int used=source.used();
        if (current.empty() && !source.wrapped && !hasCursor && used<=columns) {
            if (int(source.size())>columns) source.resize(columns);
            result.push_back(std::move(source));
            continue;
        }
        int at=normal.at.x+(normal.pending?1:0);
        if (hasCursor) used=std::max(used,at);
        for (int i=0;i<used;++i) {
            auto& c=source[i];
            if (c.width==0) continue;
            if (int(current.size())+c.width>columns) {
                current.wrapped=true;
                result.push_back(std::move(current));
                current=Row{};
            }
            if (hasCursor && (at==i || (c.width==2 && at==i+1))) {
                cursor={int(current.size())+at-i,int(result.size())};
            }
            int width=c.width;
            current.push_back(std::move(c));
            if (width==2) current.push_back(std::move(source[i+1]));
        }
        if (hasCursor && at>=used) {
            pending=int(current.size())==columns;
            cursor={std::min(columns-1,int(current.size())),int(result.size())};
        }
        if (!source.wrapped || y==last) {
            result.push_back(std::move(current));
            current=Row{};
        }
    }
    int first=std::clamp(int(result.size())-lines,0,cursor.y);
    history.clear();
    for (int i=std::max(0,first-limit);i<first;++i) {
        result[i].compact();
        history.push_back(std::move(result[i]));
    }
    normal.rows.clear();
    for (int i=first;i<std::min(int(result.size()),first+lines);++i)
        normal.rows.push_back(std::move(result[i]));
    normal.at={cursor.x,cursor.y-first};
    normal.pending=pending;
    if (view) view=std::clamp(first-savedView,0,int(history.size()));
}
std::vector<Match> Screen::find(std::wstring_view query,bool caseSensitive) const {
    std::vector<Match> hits;
    if (query.empty()) return hits;
    std::wstring text;
    std::vector<Point> coords;
    for (int y=-historySize();y<height;++y) {
        const Row& line=y<0?history[history.size()+y]:active().rows[y];
        int used=line.used();
        for (int x=0;x<used;++x) {
            if (!line[x].width) continue;
            auto& str=line[x].text;
            if (str.empty()) text+=L' '; else text+=str;
            coords.insert(coords.end(),std::max<size_t>(1,str.size()),Point{x,y});
        }
        if (line.wrapped && y+1<height) continue;
        for (size_t pos=0;pos+query.size()<=text.size();) {
            int offset=FindStringOrdinal(FIND_FROMSTART,text.data()+pos,int(text.size()-pos),
                                         query.data(),int(query.size()),!caseSensitive);
            if (offset<0) break;
            pos+=offset;
            hits.push_back({coords[pos],coords[pos+query.size()-1]});
            pos+=query.size();
        }
        text.clear();
        coords.clear();
    }
    return hits;
}
Match Screen::reveal(Match match) {
    if (match.start.y+view<0 || match.end.y+view>=height)
        view=std::clamp(height/2-match.start.y,0,historySize());
    match.start.y+=view;
    match.end.y+=view;
    return match;
}
Match Screen::word(Point pos) const {
    const auto& line=row(pos.y);
    int n=int(line.size());
    if (pos.x>=n) return {pos,pos};
    if (!line[pos.x].width && pos.x>0) --pos.x;
    auto category=[&](int x) {
        if (!line[x].width && x>0) --x;
        auto& s=line[x].text;
        if (s.empty() || std::iswspace(s.front())) return 0;
        return std::wstring_view(L"(){}[]<>\"'\x60,;|").find(s[0])!=std::wstring::npos ? 1 : 2;
    };
    int kind=category(pos.x);
    int left=pos.x,right=pos.x;
    while (left && category(left-1)==kind) --left;
    while (right+1<n && category(right+1)==kind) ++right;
    return {{left,pos.y},{right,pos.y}};
}
