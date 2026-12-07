#pragma once
#include <string>
#include <string_view>
#include <vector>

#include "browsers.h"

enum class PickerRowKind { Heading, Separator, Remembered, GroupHeader, Destination, Discard };

struct PickerRow {
    PickerRowKind kind = PickerRowKind::Separator;
    std::wstring text;      // menu-ready: '&' already escaped as "&&"; the view appends "\t<key>"
    int key = 0;            // 1-9, or 0 for none
    bool checked = false;
    bool enabled = true;
    int destIndex = -1;     // index into the destinations passed to BuildPickerModel
    bool hasSubmenu = false;  // Remembered and Destination rows open an always-rule sub menu
};

// Selection ID stored as the remembered choice when the user picks Discard.
inline constexpr wchar_t kDiscardId[] = L"discard";

// Pure layout of the picker (spec 3.3, 7.1).
std::vector<PickerRow> BuildPickerModel(std::wstring_view host, const std::vector<Destination>& destinations,
                                        const std::vector<std::wstring>& hiddenIds,
                                        std::wstring_view rememberedId);
