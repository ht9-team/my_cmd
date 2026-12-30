#pragma once
#include <string>
std::string keySequence(unsigned key, bool shift, bool ctrl, bool alt, bool application);
std::string pasteSequence(std::string text, bool bracketed);
std::string mouseSequence(int button, int x, int y, bool release, bool sgr);
std::wstring flattenPaste(const std::wstring& text);
