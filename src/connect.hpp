#pragma once
#include <windows.h>
#include <optional>
#include "remote.hpp"
#include "themes.hpp"

std::optional<Remote> connectDialog(HWND parent,const Theme& theme,const std::vector<Remote>& profiles,bool sftp);
