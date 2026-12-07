#pragma once
#include <windows.h>

#include <optional>
#include <string>

std::optional<std::wstring> PromptWindowTitle(HWND owner, const std::wstring& title);
