#include "shortcuts.hpp"
#include <stdexcept>

std::optional<size_t> Shortcuts::assign(size_t index,wchar_t letter) {
    if (index>=letters.size() || (letter && (letter<L'A' || letter>L'Z')))
        throw std::invalid_argument("无效的快捷键");
    if (letters[index]==letter) return {};
    std::optional<size_t> previous;
    if (letter) for (size_t i=0;i<letters.size();++i) {
        if (bindings[index].alt==bindings[i].alt && letters[i]==letter) {
            previous=i;
            letters[i]=letters[index];
            break;
        }
    }
    letters[index]=letter;
    return previous;
}
void Shortcuts::validate() const {
    bool used[2][26]{};
    for (size_t i=0;i<letters.size();++i) {
        auto c=letters[i];
        if (!c) continue;
        auto& group=used[bindings[i].alt?1:0];
        if (c<L'A' || c>L'Z' || group[c-L'A'])
            throw std::runtime_error("同一组快捷键需要使用不同的 A 到 Z 字母，留空可取消绑定");
        group[c-L'A']=true;
    }
}
