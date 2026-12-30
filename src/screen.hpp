#pragma once
#include <algorithm>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

constexpr uint32_t Default = 0x1000000;
constexpr uint32_t AnsiBase = Default+1; // resolve at paint time, including scrollback
struct Style {
    uint32_t fg = Default, bg = Default;
    bool bold = false, underline = false, inverse = false, strike = false, faint = false;
    bool operator==(const Style&) const = default;
};
struct Cell {
    Style style;
    std::wstring text;
    int width = 1; // 0 denotes the trailing cell of a wide glyph
};
struct Row : std::vector<Cell> {
    using std::vector<Cell>::vector;
    bool wrapped=false; // the next physical row belongs to this logical line
    int used() const;
};
struct Point {
    int x = 0, y = 0;
    bool operator==(const Point&) const = default;
};
struct Match {
    Point start, end; // row numbers relative to the first live row, history is negative
};
struct Buffer {
    std::deque<Row> rows;
    Point at, saved;
    Style savedStyle;
    bool pending = false;
};

// The UI thread owns the parser and the screen. Chunks can end inside UTF-8 or VT sequences.
class Screen {
public:
    Screen(int columns, int lines, int historyLimit);
    void resize(int columns, int lines);
    std::string feed(std::string_view bytes);
    int columns() const { return cols; }
    int lines() const { return height; }
    Point cursor() const { return active().at; }
    int historySize() const { return alt ? 0 : int(history.size()); }
    int offset() const { return view; }
    void scrollView(int amount) { view = std::clamp(view + amount, 0, historySize()); }
    const Row& row(int y) const;
    void clearHistory() { history.clear(); view=0; }
    std::vector<Match> find(std::wstring_view query,bool caseSensitive) const;
    Match reveal(Match match);
    Match word(Point pos) const;
    std::wstring cursorLine() const;
    std::wstring selection(Point start, Point end) const;
    bool alternate() const { return alt; }
    bool cursorVisible = true, applicationKeys = false, bracketed = false;
    bool mouseSgr = false;
    int mouseMode = 0;
    std::wstring title;
private:
    Buffer normal, other;
    std::deque<Row> history;
    int cols = 0, height = 0, limit, view = 0, top = 0, bottom = 0;
    Style style;
    bool alt = false, wrap = true, origin = false, insert = false;
    enum class State { text, esc, charset, csi, captureTitle, oscEsc, ignore, ignoreEsc };
    State state = State::text;
    std::string seq, replies;
    uint32_t code = 0, minimum = 0;
    int remaining = 0;
    Buffer& active() { return alt ? other : normal; }
    const Buffer& active() const { return alt ? other : normal; }
    Cell blank() const { return {style, {}, 1}; }
    void reflow(int columns,int lines);
    void consume(unsigned char ch);
    void put(uint32_t cp);
    void up(int first, int last, int n);
    void down(int first, int last, int n);
    void remember(Row&& line);
    void index();
    void erase(int y, int x1, int x2);
    void dispatch(char command);
    void graphics(const std::vector<int>& args);
    void mode(int number, bool on);
    void osc();
    void save();
    void restore();
};
