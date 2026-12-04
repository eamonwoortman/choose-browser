#pragma once
#include <optional>
#include <string>
#include <string_view>

struct WebUrl {
    std::wstring full;
    std::wstring scheme;
    std::wstring host;
    std::wstring rest;
};

std::optional<WebUrl> ParseWebUrl(std::wstring_view text);
