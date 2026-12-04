#include "text.h"

#include <windows.h>

std::wstring Utf8ToWide(std::string_view s)
{
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

std::string WideToUtf8(std::wstring_view s)
{
    if (s.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring Trim(std::wstring_view s)
{
    auto isSpace = [](wchar_t c) { return c == L' ' || (c >= L'\t' && c <= L'\r'); };
    size_t b = 0, e = s.size();
    while (b < e && isSpace(s[b])) ++b;
    while (e > b && isSpace(s[e - 1])) --e;
    return std::wstring(s.substr(b, e - b));
}

static int Compare(std::wstring_view a, std::wstring_view b, DWORD flags)
{
    int r = CompareStringEx(LOCALE_NAME_INVARIANT, flags, a.data(), static_cast<int>(a.size()),
                            b.data(), static_cast<int>(b.size()), nullptr, nullptr, 0);
    return r == 0 ? 0 : r - CSTR_EQUAL;
}

bool IEquals(std::wstring_view a, std::wstring_view b)
{
    return Compare(a, b, LINGUISTIC_IGNORECASE) == 0;
}

bool IContains(std::wstring_view haystack, std::wstring_view needle)
{
    if (needle.empty()) return true;
    int r = FindNLSStringEx(LOCALE_NAME_INVARIANT, FIND_FROMSTART | LINGUISTIC_IGNORECASE,
                            haystack.data(), static_cast<int>(haystack.size()),
                            needle.data(), static_cast<int>(needle.size()), nullptr, nullptr, nullptr, 0);
    return r >= 0;
}

int NaturalCompare(std::wstring_view a, std::wstring_view b)
{
    return Compare(a, b, SORT_DIGITSASNUMBERS | LINGUISTIC_IGNORECASE);
}
