#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "rules.h"
#include "url.h"

enum class AlwaysKind { Host, Subdomains, App, Window, HostApp, SubdomainsApp, HostWindow, SubdomainsWindow, WindowFirst };

struct AlwaysOption {
    AlwaysKind kind = AlwaysKind::Host;
    wchar_t letter = 0;  // L'D', L'S', L'A', L'W', L'E', L'R', L'Q', L'F', L'T'; 0 marks the separator
    std::wstring text;   // menu-ready ('&' escaped); empty for the separator
    std::wstring fullText;  // menu-ready text with the untruncated title; empty when text already shows everything
    bool enabled = true;
    bool needsTitle = false;  // Window, HostWindow, SubdomainsWindow, WindowFirst

    bool IsSeparator() const { return letter == 0; }
};

// Rows in display order D S A W | E R Q F T (T: the first title segment, only for titles with 3+ " - " segments). Unavailable host rows are omitted, rows lacking a known app or
// window are disabled. The separator is kept only when rows remain on both sides.
std::vector<AlwaysOption> BuildAlwaysOptions(const WebUrl& url, const SourceContext& source);

// The title a window option works with: the second " - " segment when the title has 3+ segments, else the whole
// trimmed title. WindowFirst uses the first segment. Empty when there is no title.
std::wstring DefaultWindowTitle(AlwaysKind kind, const SourceContext& source);

// Conditions for the option. A non-empty title overrides source.title and is trimmed. The target is left empty.
Rule MakeAlwaysRule(AlwaysKind kind, const WebUrl& url, const SourceContext& source, std::wstring_view title);

// Index of the rule whose conditions equal rule's; its target is replaced in place. Otherwise rule is inserted at 0.
size_t UpsertRule(std::vector<Rule>& rules, const Rule& rule);

// L"*.mydomain.com" for www.mydomain.com, nullopt unless the host has 3+ labels and is not an IPv4 literal.
std::optional<std::wstring> SubdomainPattern(std::wstring_view host);

// First maxUnits UTF-16 units (never splitting a surrogate pair) plus an ellipsis when cut. Not '&'-escaped.
std::wstring TitlePreview(std::wstring_view title, size_t maxUnits);
