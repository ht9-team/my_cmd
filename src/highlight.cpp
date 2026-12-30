#include "document.hpp"
#include <algorithm>
#include <cwctype>
#include <string_view>

namespace {
using View=std::wstring_view;
bool hasWord(View words,View word) {
    if (word.empty() || word.size()>32) return false;
    while (!words.empty()) {
        auto space=words.find(L' ');
        if (words.substr(0,space)==word) return true;
        if (space==View::npos) break;
        words.remove_prefix(space+1);
    }
    return false;
}
constexpr View keywords=
    L"alignas auto break case catch char class const constexpr continue default delete do double else enum "
    L"explicit false float for friend if inline int long namespace new nullptr operator override private "
    L"protected public return short signed sizeof static struct switch template this throw true try typedef "
    L"typename union unsigned using virtual void while bool consteval noexcept requires co_return "
    L"and as assert async await def del elif except finally from global import in is lambda None not or pass "
    L"raise True False with yield function then fi done esac end local echo export let var null undefined "
    L"interface extends implements package type func map range defer go chan select match impl fn mut pub use "
    L"param foreach begin process filter exit read only yes no on off";
enum class Mode { none,program,script,data,markup };
Mode classify(std::wstring name) {
    std::transform(name.begin(),name.end(),name.begin(),[](wchar_t c){return wchar_t(std::towlower(c));});
    if (name.starts_with(L'.')) name.erase(0,1);
    if (hasWord(L"c h cc cpp cxx c++ hpp hxx inc cs java js jsx javascript ts tsx typescript go rs rust json jsonc",name)) return Mode::program;
    if (hasWord(L"bat cmd py pyw python ps1 psm1 powershell bash sh shell zsh cmake rb",name)) return Mode::script;
    if (hasWord(L"ini toml conf cfg yaml yml",name)) return Mode::data;
    if (hasWord(L"xml svg htm html xhtml",name)) return Mode::markup;
    return Mode::none;
}
// Coloring is intentionally lexical. Bound the total number of DirectWrite
// ranges even for generated files with thousands of tokens on one line.
void line(RichText& part,Mode mode,bool& inComment,size_t& left) {
    if (mode==Mode::none || !left) return;
    View text=part.text;
    bool xml=mode==Mode::markup,hash=mode==Mode::script || mode==Mode::data;
    View endComment=xml?L"-->":L"*/";
    auto mark=[&](Span::Style style,size_t a,size_t b) {
        if (b>a && left) { part.spans.push_back({style,unsigned(a),unsigned(b-a)}); --left; }
    };
    for (size_t i=0;i<text.size() && left;) {
        size_t a=i;
        auto tail=text.substr(i);
        auto c=text[i];
        if (inComment || (xml && tail.starts_with(L"<!--")) ||
            (mode==Mode::program && tail.starts_with(L"/*"))) {
            size_t end=text.find(endComment,i+(inComment?0:xml?4:2));
            inComment=end==View::npos;
            i=inComment?text.size():end+endComment.size();
            mark(Span::comment,a,i);
        } else if ((hash && c==L'#') || (mode==Mode::program && tail.starts_with(L"//")) ||
                   (mode==Mode::data && c==L';')) {
            i=text.find(L'\n',i);
            if (i==View::npos) i=text.size();
            mark(Span::comment,a,i);
        } else if (c==L'"' || c==L'\'' || c==L'`') {
            ++i;
            while (i<text.size() && text[i]!=L'\n') {
                auto ch=text[i++];
                if (ch==c) break;
                if (ch==L'\\' && i<text.size()) ++i;
            }
            auto next=text.find_first_not_of(L" \t",i);
            mark(next<text.size() && text[next]==L':'?Span::property:Span::literal,a,i);
        } else if (std::iswdigit(c)) {
            while (i<text.size() && (std::iswalnum(text[i]) || text[i]==L'.' || text[i]==L'_')) ++i;
            mark(Span::number,a,i);
        } else if (std::iswalpha(c) || c==L'_' || c==L'$') {
            while (i<text.size() && (std::iswalnum(text[i]) || text[i]==L'_' || text[i]==L'$')) ++i;
            auto next=text.find_first_not_of(L" \t",i);
            if ((xml && a && (text[a-1]==L'<' || text[a-1]==L'/')) ||
                hasWord(keywords,text.substr(a,i-a))) mark(Span::keyword,a,i);
            else if (c==L'$' || (next<text.size() && (text[next]==L':' || ((xml || mode==Mode::data) && text[next]==L'='))))
                mark(Span::property,a,i);
        } else ++i;
    }
}
}
void Document::highlight() {
    size_t left=24000;
    bool inComment=false;
    auto mode=classify(language);
    for (auto& b:blocks) {
        if (!left) break;
        if (b.kind==Block::text) line(b.cells.front(),mode,inComment,left);
        if (b.kind==Block::code && !b.cells.empty()) {
            bool local=false;
            line(b.cells.front(),classify(b.language),local,left);
        }
    }
}
