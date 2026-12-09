#pragma once
#include <string>
#include <string_view>
#include <vector>

#include "browsers.h"
#include "picker_model.h"

enum class PopupMain { Open, Discard, None };

struct PopupModel {
    std::wstring header;      // L"<exe> wants to open" or L"An app wants to open"
    PopupMain main = PopupMain::None;
    std::wstring mainDestId;  // set only when main == Open
    std::wstring mainText;    // L"Open in <destination text>" or L"Discard"
    bool showDiscard = true;  // false when main == Discard
};

// Chooses the header and main button of the automatic-link popup from the picker rows.
PopupModel BuildPopupModel(const std::vector<PickerRow>& rows, const std::vector<Destination>& dests,
                           std::wstring_view sourceExe);

std::wstring DestinationDisplayText(const Destination& d);
