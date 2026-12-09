#pragma once
#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "popup_model.h"

enum class PopupAction { Main, Other, Discard, Close };
// The popup never closes itself: the app closes it with PopupClose once the action is resolved.
using PopupHandler = std::function<void(uint64_t linkId, PopupAction action)>;

bool PopupRegisterClass(HINSTANCE instance);
void PopupSetHandler(PopupHandler handler);

constexpr size_t kMaxPopups = 3;
enum class PopupShowResult { Shown, Full, Failed };  // Full: kMaxPopups visible; Failed: window creation failed

// Borderless, topmost, non-activating popup at the bottom right of the primary work area, stacked upward.
PopupShowResult PopupShow(uint64_t linkId, const PopupModel& model, const std::wstring& url);
PopupShowResult PopupShowMessage(uint64_t linkId, const std::wstring& text);  // text and ✕ only; same capacity rule
void PopupSetBusy(uint64_t linkId, bool busy);  // while busy, clicks on the popup are ignored (Other… pending)
void PopupClose(uint64_t linkId);               // destroys it and restacks the rest
size_t PopupCount();
std::optional<POINT> PopupAnchor(uint64_t linkId);  // top-left corner, screen coordinates
