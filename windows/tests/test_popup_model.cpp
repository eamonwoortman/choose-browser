#include <string>
#include <vector>

#include "picker_model.h"
#include "popup_model.h"
#include "test.h"

namespace {

Destination Make(const wchar_t* browserId, const wchar_t* browserName, const wchar_t* id, const wchar_t* label,
                 bool hasProfile)
{
    Destination d;
    d.browserId = browserId;
    d.browserName = browserName;
    d.id = id;
    d.name = label;
    d.label = label;
    d.hasProfile = hasProfile;
    return d;
}

std::vector<Destination> Dests()
{
    return {
        Make(L"chrome", L"Google Chrome", L"chrome:Work", L"Work", true),
        Make(L"chrome", L"Google Chrome", L"chrome:Personal", L"Personal", true),
        Make(L"firefox", L"Firefox", L"firefox", L"Firefox", false),
    };
}

}  // namespace

TEST(PopupModel_Remembered) {
    auto dests = Dests();
    auto rows = BuildPickerModel(L"example.com", dests, {}, dests[1].id);
    PopupModel m = BuildPopupModel(rows, dests, L"claude.exe");
    CHECK(m.main == PopupMain::Open);
    CHECK_EQ(m.mainDestId, dests[1].id);
    CHECK_EQ(m.mainText, std::wstring(L"Open in Google Chrome — Personal"));
    CHECK(m.showDiscard);
}

TEST(PopupModel_DiscardRemembered) {
    auto dests = Dests();
    auto rows = BuildPickerModel(L"example.com", dests, {}, kDiscardId);
    PopupModel m = BuildPopupModel(rows, dests, L"claude.exe");
    CHECK(m.main == PopupMain::Discard);
    CHECK_EQ(m.mainText, std::wstring(L"Discard"));
    CHECK(m.mainDestId.empty());
    CHECK(!m.showDiscard);
}

TEST(PopupModel_SkipsGroupHeader) {
    auto dests = Dests();
    std::vector<PickerRow> rows(4);
    rows[0].kind = PickerRowKind::Heading;
    rows[1].kind = PickerRowKind::GroupHeader;
    rows[1].destIndex = 2;
    rows[2].kind = PickerRowKind::Destination;
    rows[2].destIndex = 0;
    rows[3].kind = PickerRowKind::Discard;
    PopupModel m = BuildPopupModel(rows, dests, L"claude.exe");
    CHECK(m.main == PopupMain::Open);
    CHECK_EQ(m.mainDestId, dests[0].id);
}

TEST(PopupModel_AllHidden) {
    auto dests = Dests();
    std::vector<std::wstring> hidden;
    for (const auto& d : dests) hidden.push_back(d.id);
    auto rows = BuildPickerModel(L"example.com", dests, hidden, L"");
    PopupModel m = BuildPopupModel(rows, dests, L"claude.exe");
    CHECK(m.main == PopupMain::None);
    CHECK(m.showDiscard);
}

TEST(PopupModel_Header) {
    auto dests = Dests();
    std::vector<PickerRow> rows;
    CHECK_EQ(BuildPopupModel(rows, dests, L"claude.exe").header, std::wstring(L"claude.exe wants to open"));
    CHECK_EQ(BuildPopupModel(rows, dests, L"").header, std::wstring(L"An app wants to open"));
}
