#include "picker_model.h"

#include <algorithm>
#include <cwctype>

#include "text.h"

static std::wstring EscapeAmp(std::wstring_view s)
{
    std::wstring out;
    for (wchar_t c : s) {
        out += c;
        if (c == L'&') out += L'&';
    }
    return out;
}

static bool IsHidden(const std::vector<std::wstring>& hidden, const std::wstring& id)
{
    return std::find(hidden.begin(), hidden.end(), id) != hidden.end();
}

std::vector<PickerRow> BuildPickerModel(std::wstring_view host, const std::vector<Destination>& destinations,
                                        const std::vector<std::wstring>& hiddenIds,
                                        std::wstring_view rememberedId)
{
    std::vector<int> visible;
    for (size_t i = 0; i < destinations.size(); ++i)
        if (!IsHidden(hiddenIds, destinations[i].id)) visible.push_back(static_cast<int>(i));

    int remembered = -1;
    for (int i : visible)
        if (!rememberedId.empty() && destinations[i].id == rememberedId) { remembered = i; break; }
    const bool discardRemembered = rememberedId == kDiscardId;

    std::vector<PickerRow> rows;
    int nextKey = discardRemembered ? 2 : 1;
    auto takeKey = [&] { return nextKey <= 9 ? nextKey++ : 0; };

    PickerRow heading;
    heading.kind = PickerRowKind::Heading;
    heading.text = EscapeAmp(host);
    heading.enabled = false;
    rows.push_back(heading);
    rows.push_back({ PickerRowKind::Separator });

    if (remembered >= 0) {
        const Destination& d = destinations[remembered];
        PickerRow r;
        r.kind = PickerRowKind::Remembered;
        r.text = EscapeAmp(d.hasProfile ? d.label + L" (" + d.browserName + L")" : d.label);
        r.key = takeKey();
        r.checked = true;
        r.destIndex = remembered;
        r.hasSubmenu = true;
        rows.push_back(r);
        rows.push_back({ PickerRowKind::Separator });
    }

    std::vector<std::wstring> groupOrder;
    for (int i : visible)
        if (i != remembered && std::find(groupOrder.begin(), groupOrder.end(), destinations[i].browserId) == groupOrder.end())
            groupOrder.push_back(destinations[i].browserId);

    for (const std::wstring& browserId : groupOrder) {
        std::vector<int> group;
        for (int i : visible)
            if (destinations[i].browserId == browserId && i != remembered) group.push_back(i);
        std::stable_sort(group.begin(), group.end(), [&](int x, int y) {
            if (int c = NaturalCompare(destinations[x].name, destinations[y].name)) return c < 0;
            return NaturalCompare(destinations[x].profileDir, destinations[y].profileDir) < 0;
        });

        PickerRow header;
        header.kind = PickerRowKind::GroupHeader;
        std::wstring title = destinations[group.front()].browserName;
        for (wchar_t& c : title) c = static_cast<wchar_t>(std::towupper(c));
        header.text = EscapeAmp(title);
        header.enabled = false;
        header.destIndex = group.front();  // lets the view pick the browser icon; the header is not selectable
        rows.push_back(header);
        for (int i : group) {
            PickerRow r;
            r.kind = PickerRowKind::Destination;
            r.text = EscapeAmp(destinations[i].label);
            r.key = takeKey();
            r.destIndex = i;
            r.hasSubmenu = true;
            rows.push_back(r);
        }
    }

    if (rows.back().kind != PickerRowKind::Separator) rows.push_back({ PickerRowKind::Separator });
    PickerRow discard;
    discard.kind = PickerRowKind::Discard;
    discard.text = L"Discard";
    discard.checked = discardRemembered;
    if (discardRemembered) discard.key = 1;
    rows.push_back(discard);
    return rows;
}
