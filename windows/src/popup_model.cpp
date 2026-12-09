#include "popup_model.h"

std::wstring DestinationDisplayText(const Destination& d)
{
    return d.hasProfile ? d.browserName + L" — " + d.label : d.browserName;
}

namespace {

bool UsableDestination(const PickerRow& row, const std::vector<Destination>& dests)
{
    return row.destIndex >= 0 && static_cast<size_t>(row.destIndex) < dests.size();
}

}  // namespace

PopupModel BuildPopupModel(const std::vector<PickerRow>& rows, const std::vector<Destination>& dests,
                           std::wstring_view sourceExe)
{
    PopupModel model;
    model.header = (sourceExe.empty() ? std::wstring(L"An app") : std::wstring(sourceExe)) + L" wants to open";

    for (const PickerRow& row : rows)
        if (row.kind == PickerRowKind::Discard && row.checked) {
            model.main = PopupMain::Discard;
            model.mainText = L"Discard";
            model.showDiscard = false;
            return model;
        }

    const PickerRow* chosen = nullptr;
    for (const PickerRow& row : rows)
        if (row.kind == PickerRowKind::Remembered && UsableDestination(row, dests)) { chosen = &row; break; }
    if (!chosen)
        for (const PickerRow& row : rows)
            if (row.kind == PickerRowKind::Destination && UsableDestination(row, dests)) { chosen = &row; break; }

    if (chosen) {
        const Destination& d = dests[chosen->destIndex];
        model.main = PopupMain::Open;
        model.mainDestId = d.id;
        model.mainText = L"Open in " + DestinationDisplayText(d);
    }
    return model;
}
