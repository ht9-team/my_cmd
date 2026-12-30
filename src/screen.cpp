#include "screen.hpp"
#include "thumbnail.hpp"
#include "settings.hpp"
#include <array>
#include <utility>

namespace {
uint32_t indexed(int i) {
    i = std::clamp(i, 0, 255);
    if (i < 16) return AnsiBase+i;
    if (i > 231) return (8 + (i - 232) * 10) * 0x010101;
    constexpr int v[]{0,95,135,175,215,255};
    i -= 16;
    return (v[i/36] << 16) | (v[(i/6)%6] << 8) | v[i%6];
}
int widthOf(uint32_t c) {
    if ((c >= 0x300 && c <= 0x36f) || (c >= 0x1ab0 && c <= 0x1aff) ||
        (c >= 0xfe00 && c <= 0xfe0f) || (c >= 0x200b && c <= 0x200f) ||
        (c >= 0x1f3fb && c <= 0x1f3ff) || (c >= 0x20d0 && c <= 0x20ff)) return 0;
    return (c >= 0x1100 && c <= 0x115f) || c == 0x2329 || c == 0x232a ||
        (c >= 0x2e80 && c <= 0xa4cf && c != 0x303f) || (c >= 0xac00 && c <= 0xd7a3) ||
        (c >= 0xf900 && c <= 0xfaff) || (c >= 0xfe10 && c <= 0xfe19) ||
        (c >= 0xfe30 && c <= 0xfe6f) || (c >= 0xff01 && c <= 0xff60) ||
        (c >= 0xffe0 && c <= 0xffe6) || (c >= 0x1f300 && c <= 0x1faff) ||
        (c >= 0x20000 && c <= 0x3fffd) ? 2 : 1;
}
void append(std::wstring& s, uint32_t cp) {
    if (cp <= 0xffff) s += wchar_t(cp);
    else {
        cp -= 0x10000;
        s += wchar_t(0xd800 + (cp >> 10));
        s += wchar_t(0xdc00 + (cp & 1023));
    }
}
void repair(Row& line) {
    for (size_t i = 0; i < line.size(); ++i) {
        if (line[i].width == 2 && (i+1 == line.size() || line[i+1].width != 0)) line[i] = {};
        if (line[i].width == 0 && (i == 0 || line[i-1].width != 2)) line[i] = {};
    }
}
}
Screen::Screen(int columns, int lines, int historyLimit) : limit(historyLimit) {
    resize(columns, lines);
}
void Screen::resize(int columns, int lines) {
    columns = std::max(2, columns);
    lines = std::max(1, lines);
    if (columns == cols && lines == height) return;
    if (cols && columns!=cols) reflow(columns,lines);
    for (Buffer* b : {&normal, &other}) {
        while (b->at.y >= lines) {
            if (b == &normal) remember(std::move(b->rows.front()));
            b->rows.pop_front();
            --b->at.y;
        }
        b->rows.resize(lines);
        for (auto& line : b->rows) {
            line.resize(columns);
            repair(line);
        }
        b->at.x = std::min(b->at.x, columns-1);
        if (b==&other || cols==columns) b->pending = false;
    }
    cols = columns;
    height = lines;
    top = 0;
    bottom = height-1;
}
const Row& Screen::row(int y) const {
    return y < view ? history[history.size()-view+y] : active().rows[y-view];
}
static std::wstring rowText(const Row& line,int left,int right) {
    right=std::min(right,int(line.size())-1);
    if (left>0 && left<=right && line[left].width==0) --left;
    std::wstring part;
    for (int x=left;x<=right;++x)
        if (line[x].width) part+=line[x].text.empty()?L" ":line[x].text;
    while (!line.wrapped && !part.empty() && part.back()==L' ') part.pop_back();
    if (line.wrapped && right==int(line.size())-1) {
        int padding=std::max(0,int(line.size())-std::max(left,line.used()));
        if (padding<=int(part.size())) part.resize(part.size()-padding);
    }
    return part;
}
std::wstring Screen::cursorLine() const {
    return rowText(active().rows[cursor().y],0,cols-1);
}
std::wstring Screen::selection(Point a, Point b) const {
    if (a.y > b.y || (a.y == b.y && a.x > b.x)) std::swap(a,b);
    std::wstring text;
    for (int y = std::max(0,a.y); y <= std::min(height-1,b.y); ++y) {
        int left = y == a.y ? std::max(0,a.x) : 0;
        int right = y == b.y ? std::min(cols-1,b.x) : cols-1;
        if (y > std::max(0,a.y) && !row(y-1).wrapped) text += L"\r\n";
        text += rowText(row(y),left,right);
    }
    return text;
}
void Screen::remember(Row&& line) {
    if (limit <= 0) return;
    history.push_back(std::move(line));
    if (int(history.size()) > limit) history.pop_front();
    if (view) scrollView(1);
}
void Screen::up(int first, int last, int n) {
    auto& lines = active().rows;
    n = std::min(n, last-first+1);
    for (int i=0; i<n; ++i) {
        if (!alt && first == 0 && last == height-1) remember(std::move(lines.front()));
        lines.erase(lines.begin()+first);
        lines.insert(lines.begin()+last, Row(cols,blank()));
    }
}
void Screen::down(int first, int last, int n) {
    auto& lines = active().rows;
    n = std::min(n,last-first+1);
    for (int i=0; i<n; ++i) {
        lines.erase(lines.begin()+last);
        lines.insert(lines.begin()+first, Row(cols,blank()));
    }
}
void Screen::index() {
    auto& b = active();
    b.pending = false;
    if (b.at.y == bottom) up(top,bottom,1);
    else b.at.y = std::min(b.at.y+1,height-1);
}
void Screen::erase(int y, int x1, int x2) {
    auto& line = active().rows[y];
    if (x1 >= x2) return;
    if (x2==cols) line.wrapped=false;
    if (x1 && line[x1].width == 0) --x1;
    if (x2 < cols && line[x2].width == 0) ++x2;
    std::fill(line.begin()+x1,line.begin()+x2,blank());
}
void Screen::put(uint32_t cp) {
    auto& b = active();
    auto& [x,y] = b.at;
    int width = widthOf(cp);
    if (!width) {
        int prev = b.pending ? x : x-1;
        auto& line = b.rows[y];
        if (prev >= 0 && !line[prev].width) --prev;
        if (prev >= 0 && line[prev].text.size() < 32) append(line[prev].text,cp);
        return;
    }
    if (wrap && (b.pending || x+width>cols)) { b.rows[y].wrapped=true; x=0; index(); }
    if (x+width > cols) return;
    auto& line = b.rows[y];
    if (insert) {
        std::move_backward(line.begin()+x,line.end()-width,line.end());
        std::fill_n(line.begin()+x,width,blank());
        repair(line);
    }
    if (!line[x].width || line[x].width == 2 || (width == 2 && line[x+1].width == 2))
        erase(y,x,x+width);
    auto& cell = line[x];
    cell.text.clear();
    append(cell.text,cp);
    cell.style = style;
    cell.width = width;
    if (width == 2) line[x+1] = {style,{},0};
    x += width;
    if (x==cols) line.wrapped=false;
    b.pending = x == cols && wrap;
    x = std::min(x,cols-1);
}
void Screen::save() {
    auto& b = active();
    b.saved = b.at;
    b.savedStyle = style;
}
void Screen::restore() {
    auto& b = active();
    b.at = {std::min(b.saved.x,cols-1),std::min(b.saved.y,height-1)};
    style = b.savedStyle;
    b.pending = false;
}
void Screen::mode(int n, bool on) {
    switch (n) {
    case 1: applicationKeys = on; break;
    case 6: origin = on; active().at = {0,on?top:0}; break;
    case 7: wrap = on; active().pending = false; break;
    case 25: cursorVisible = on; break;
    case 1048: if (on) save(); else restore(); break;
    case 47: case 1047: case 1049:
        if (on == alt) break;
        if (on && n == 1049) save();
        alt = on;
        view = top = 0;
        bottom = height-1;
        if (on && n != 47) {
            other = {};
            other.rows.resize(height, Row(cols));
        }
        if (!on && n == 1049) restore();
        break;
    case 1000: case 1002: case 1003: mouseMode = on ? n : 0; break;
    case 1006: mouseSgr = on; break;
    case 2004: bracketed = on; break;
    }
}
void Screen::graphics(const std::vector<int>& args) {
    for (size_t i=0; i<args.size(); ++i) {
        int p = args[i];
        if (p == 0) style = {};
        else if (p == 1) style.bold = true;
        else if (p == 2) style.faint = true;
        else if (p == 4) style.underline = true;
        else if (p == 7) style.inverse = true;
        else if (p == 9) style.strike = true;
        else if (p == 22) style.bold = style.faint = false;
        else if (p == 24) style.underline = false;
        else if (p == 27) style.inverse = false;
        else if (p == 29) style.strike = false;
        else if (p == 39) style.fg = Default;
        else if (p == 49) style.bg = Default;
        else if (p >= 30 && p <= 37) style.fg = indexed(p-30);
        else if (p >= 40 && p <= 47) style.bg = indexed(p-40);
        else if (p >= 90 && p <= 97) style.fg = indexed(p-90+8);
        else if (p >= 100 && p <= 107) style.bg = indexed(p-100+8);
        else if ((p == 38 || p == 48) && i+1 < args.size()) {
            auto& color = p == 38 ? style.fg : style.bg;
            int kind = args[++i];
            if (kind == 5 && i+1 < args.size()) color = indexed(args[++i]);
            else if (kind == 2 && i+3 < args.size()) {
                color = 0;
                for (int k=0; k<3; ++k) color = (color<<8) | std::min(255,args[++i]);
            }
        }
    }
}
void Screen::dispatch(char command) {
    bool priv = seq.starts_with('?');
    std::vector<int> args(1);
    for (size_t i=priv?1:0; i<seq.size(); ++i) {
        char c = seq[i];
        if (c >= '0' && c <= '9') args.back() = std::min(65535,args.back()*10+c-'0');
        else if (c == ';' || c == ':') args.push_back(0);
        else return;
    }
    int p = args[0], n = std::max(1,p), m = args.size()>1 ? std::max(1,args[1]) : 1;
    auto& b = active();
    auto& [x,y] = b.at;
    int low = origin ? top : 0, high = origin ? bottom : height-1;
    if (command == 'm') { graphics(args); return; }
    if (command == 'h' || command == 'l') {
        for (int arg : args) {
            if (priv) mode(arg,command=='h');
            else if (arg == 4) insert = command=='h';
        }
        return;
    }
    if (command == 'n') {
        if (p == 5) replies += "\x1b[0n";
        if (p == 6) replies += std::string(priv ? "\x1b[?" : "\x1b[") +
            std::to_string(y-low+1) + ";" + std::to_string(x+1) + "R";
        return;
    }
    if (command == 'c') { replies += "\x1b[?1;2c"; return; }
    b.pending = false;
    switch (command) {
    case 'A': y = std::max(y-n,low); break;
    case 'B': case 'e': y = std::min(y+n,high); break;
    case 'C': case 'a': x = std::min(x+n,cols-1); break;
    case 'D': x = std::max(x-n,0); break;
    case 'E': y = std::min(y+n,high); x = 0; break;
    case 'F': y = std::max(y-n,low); x = 0; break;
    case 'G': case '\x60': x = std::min(n-1,cols-1); break;
    case 'd': y = std::min(low+n-1,high); break;
    case 'H': case 'f': x = std::min(m-1,cols-1); y = std::min(low+n-1,high); break;
    case 'J':
        if (p == 3 && !alt) clearHistory();
        if (p == 0 || p == 2) {
            erase(y,p == 0 ? x : 0,cols);
            for (int j=y+1; j<height; ++j) erase(j,0,cols);
        }
        if (p == 1 || p == 2) {
            if (p == 1) erase(y,0,x+1);
            for (int j=0; j<y; ++j) erase(j,0,cols);
        }
        break;
    case 'K': if (p <= 2) erase(y,p == 0 ? x : 0,p == 1 ? x+1 : cols); break;
    case 'X': erase(y,x,std::min(x+n,cols)); break;
    case 'S': up(top,bottom,n); break;
    case 'T': down(top,bottom,n); break;
    case 'L': if (y>=top && y<=bottom) down(y,bottom,n); break;
    case 'M': if (y>=top && y<=bottom) up(y,bottom,n); break;
    case '@': case 'P': {
        auto& line = b.rows[y];
        n = std::min(n,cols-x);
        if (command == '@') {
            std::move_backward(line.begin()+x,line.end()-n,line.end());
            std::fill_n(line.begin()+x,n,blank());
        } else {
            std::move(line.begin()+x+n,line.end(),line.begin()+x);
            std::fill(line.end()-n,line.end(),blank());
        }
        repair(line);
        break;
    }
    case 'r': {
        int last = args.size() > 1 && args[1] ? args[1]-1 : height-1;
        if (n-1 < last && last < height) {
            top = n-1;
            bottom = last;
            b.at = {0,origin?top:0};
        }
        break;
    }
    case 's': save(); break;
    case 'u': restore(); break;
    }
}
void Screen::osc() {
    if (seq.starts_with("1337;File=")) {
        auto& buffer=active();
        int left=buffer.at.x;
        auto image=inlineThumbnail(seq,cols-left,height);
        auto savedStyle=style;
        for (int y=0;y<image.rows;++y) {
            buffer.pending=false;
            buffer.at.x=left;
            for (int x=0;x<image.columns;++x) {
                style={image.color(x,y*2),image.color(x,y*2+1)};
                put(0x2580);
            }
            style=savedStyle;
            if (y+1<image.rows) index();
        }
        return;
    }
    if (seq.starts_with("0;") || seq.starts_with("2;")) {
        title = wide(seq.substr(2,512));
        std::erase_if(title,[](wchar_t c) { return c < 32; });
    }
}
void Screen::consume(unsigned char ch) {
    using enum State;
    auto& b = active();
    auto& [x,y] = b.at;
    if (state == text && remaining) {
        if ((ch&0xc0) == 0x80) {
            code = (code<<6) | (ch&63);
            if (--remaining == 0)
                put(code < minimum || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff) ? 0xfffd : code);
            return;
        }
        remaining = 0;
        put(0xfffd);
    }
    if (ch == 0x18 || ch == 0x1a) { state = text; return; }
    if (state == State::captureTitle || state == oscEsc || state == ignore || state == ignoreEsc) {
        bool capture = state == State::captureTitle || state == oscEsc;
        if (ch == 7 || (ch == '\\' && (state == oscEsc || state == ignoreEsc))) {
            if (capture) this->osc();
            if (seq.capacity()>8192) std::string{}.swap(seq);
            state = text;
        } else if (ch == 27) state = capture ? oscEsc : ignoreEsc;
        else {
            if (capture) {
                if (seq.size()<4096 || (seq.size()<MaxInlineSequence && seq.starts_with("1337;File=")))
                    seq+=char(ch);
                else if (seq.starts_with("1337;File=")) {
                    std::string{}.swap(seq);
                    capture=false;
                }
            }
            state = capture ? State::captureTitle : ignore;
        }
        return;
    }
    if (ch == 27) { state = esc; return; }
    if (ch < 32 || ch == 127) {
        switch (ch) {
        case 8: x=std::max(0,x-1); b.pending=false; break;
        case 9: x=std::min(cols-1,(x/8+1)*8); b.pending=false; break;
        case 10: case 11: case 12: index(); break;
        case 13: x=0; b.pending=false; break;
        }
        return;
    }
    if (state == esc) {
        state = text;
        seq.clear();
        switch (ch) {
        case '[': state = csi; break;
        case ']': state = State::captureTitle; break;
        case '_': case 'P': case '^': case 'X': state = ignore; break;
        case '(': case ')': case '*': case '+': case '#': case '%': state = charset; break;
        case '7': save(); break;
        case '8': restore(); break;
        case 'D': index(); break;
        case 'E': x=0; index(); break;
        case 'M': if (y == top) down(top,bottom,1); else y=std::max(0,y-1); break;
        case 'c': *this = Screen(cols,height,limit); break;
        }
        return;
    }
    if (state == charset) { state=text; return; }
    if (state == csi) {
        if (ch >= 0x40 && ch <= 0x7e) {
            if (seq.size() <= 256) dispatch(char(ch));
            state=text;
        } else if (seq.size() <= 256) seq += char(ch);
        return;
    }
    if (ch < 128) put(ch);
    else if (ch >= 0xc2 && ch <= 0xdf) { remaining=1; code=ch&31; minimum=128; }
    else if (ch >= 0xe0 && ch <= 0xef) { remaining=2; code=ch&15; minimum=2048; }
    else if (ch >= 0xf0 && ch <= 0xf4) { remaining=3; code=ch&7; minimum=65536; }
    else put(0xfffd);
}
std::string Screen::feed(std::string_view data) {
    for (unsigned char ch : data) consume(ch);
    return std::exchange(replies, {});
}
