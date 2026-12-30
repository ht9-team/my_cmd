#pragma once
#include <optional>

// Tool invocations must be dispatched before starting the window or reading settings.
std::optional<int> runTool(wchar_t* command);
