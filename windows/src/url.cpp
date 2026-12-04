#include "url.h"
#include "text.h"

namespace {

constexpr size_t kMaxLength = 32 * 1024;

wchar_t AsciiLower(wchar_t c) { return c >= L'A' && c <= L'Z' ? c + (L'a' - L'A') : c; }

std::wstring AsciiLower(std::wstring_view s)
{
    std::wstring out(s);
    for (auto& c : out) c = AsciiLower(c);
    return out;
}

bool HasForbiddenChar(std::wstring_view s)
{
    for (wchar_t c : s)
        if (c < 0x20 || c == 0x7F || c == L' ' || c == L'"' || c == L'<' || c == L'>') return true;
    return false;
}

bool AllDigits(std::wstring_view s)
{
    for (wchar_t c : s)
        if (c < L'0' || c > L'9') return false;
    return true;
}

bool ConsumeScheme(std::wstring_view& s, std::wstring& scheme)
{
    for (std::wstring_view name : { std::wstring_view(L"https"), std::wstring_view(L"http") }) {
        if (s.size() < name.size() + 3) continue;
        if (!IEquals(s.substr(0, name.size()), name)) continue;
        if (s.substr(name.size(), 3) != L"://") continue;
        scheme = name;
        s.remove_prefix(name.size() + 3);
        return true;
    }
    return false;
}

}

std::optional<WebUrl> ParseWebUrl(std::wstring_view text)
{
    std::wstring full = Trim(text);
    if (full.size() > kMaxLength || HasForbiddenChar(full)) return std::nullopt;

    std::wstring_view rest = full;
    std::wstring scheme;
    if (!ConsumeScheme(rest, scheme)) return std::nullopt;

    size_t authEnd = rest.find_first_of(L"/?#");
    std::wstring_view authority = rest.substr(0, authEnd);
    std::wstring_view tail = authEnd == std::wstring_view::npos ? std::wstring_view() : rest.substr(authEnd);

    size_t at = authority.rfind(L'@');
    if (at != std::wstring_view::npos) authority.remove_prefix(at + 1);

    std::wstring_view host;
    if (!authority.empty() && authority[0] == L'[') {
        size_t close = authority.find(L']');
        if (close == std::wstring_view::npos) return std::nullopt;
        host = authority.substr(0, close + 1);
        std::wstring_view after = authority.substr(close + 1);
        if (host.size() <= 2) return std::nullopt;
        if (!after.empty() && (after[0] != L':' || !AllDigits(after.substr(1)))) return std::nullopt;
    } else {
        size_t colon = authority.find(L':');
        host = authority.substr(0, colon);
        if (colon != std::wstring_view::npos && !AllDigits(authority.substr(colon + 1))) return std::nullopt;
    }

    std::wstring lowered = AsciiLower(host);
    if (!lowered.empty() && lowered.back() == L'.') lowered.pop_back();
    if (lowered.empty()) return std::nullopt;

    return WebUrl{ std::move(full), std::move(scheme), std::move(lowered), std::wstring(tail) };
}
