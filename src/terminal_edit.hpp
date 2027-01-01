#pragma once
#include "panes.hpp"

enum class CopyMode { normal,cursorLine,automatic };
std::wstring copyTerminalText(HWND owner,Pane& pane,CopyMode mode);
std::wstring exportTranscript(HWND owner,const Screen& screen,bool save);

struct PendingPaste {
    std::wstring text,feedback;
};
// This can open a confirmation dialog. The caller must recheck the destination
// after it returns, before sending any bytes.
PendingPaste preparePaste(HWND owner,bool remote,bool image,bool singleLine);
