#include "settings.h"
#include "test.h"

TEST(Settings_PickerAppsRoundTrip) {
    Settings s;
    s.pickerApps = {L"OktaVerify.exe"};
    Settings back = SettingsFromJson(SettingsToJson(s));
    CHECK(back.pickerApps == s.pickerApps);
    CHECK(SettingsFromJson(json::Value::Object()).pickerApps.empty());
}

TEST(Settings_IsPickerAppCaseInsensitive) {
    Settings s;
    s.pickerApps = {L"OktaVerify.exe"};
    CHECK(IsPickerApp(s, L"oktaverify.EXE"));
    CHECK(!IsPickerApp(s, L""));
}
