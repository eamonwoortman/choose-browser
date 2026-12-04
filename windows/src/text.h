#pragma once
#include <string>
#include <string_view>

std::wstring Utf8ToWide(std::string_view s);
std::string WideToUtf8(std::wstring_view s);
std::wstring Trim(std::wstring_view s);
bool IEquals(std::wstring_view a, std::wstring_view b);
bool IContains(std::wstring_view haystack, std::wstring_view needle);
int NaturalCompare(std::wstring_view a, std::wstring_view b);
