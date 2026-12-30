#pragma once
#include <windows.h>
#include <optional>
#include "remote.hpp"

std::optional<Remote> connectDialog(HWND parent,const std::vector<Remote>& profiles,bool sftp);
