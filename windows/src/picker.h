#pragma once
#include <windows.h>

#include <functional>
#include <optional>
#include <vector>

#include "always_rules.h"
#include "browsers.h"
#include "picker_model.h"

enum class PickerOutcome { Destination, Discard, Dismissed, NoForeground };

struct PickerResult {
    PickerOutcome outcome = PickerOutcome::Dismissed;
    int destIndex = -1;  // index into the destinations when outcome is Destination
    std::optional<AlwaysKind> always;  // set when a sub menu option was chosen
};

// Renders the model into a popup menu at pt (screen coordinates) and runs it (spec 7.2).
// owner must be a real top-level window whose WndProc forwards WM_MENUCHAR to HandlePickerMenuChar.
// requireForeground: when SetForegroundWindow(owner) fails, returns NoForeground before creating anything;
// otherwise onForeground runs once foreground is held, before the menu opens.
PickerResult ShowPicker(HWND owner, const std::vector<PickerRow>& model, const std::vector<Destination>& destinations,
                        const std::vector<AlwaysOption>& options, POINT pt, bool requireForeground = false,
                        const std::function<void()>& onForeground = nullptr);

// WM_MENUCHAR handler: digits 1-9 execute the row carrying that key. Returns the value for the WndProc to return.
LRESULT HandlePickerMenuChar(WPARAM wParam, LPARAM lParam);

// WM_MENUSELECT handler: tracks the highlighted row so Enter can open the link once.
void HandlePickerMenuSelect(WPARAM wParam, LPARAM lParam);

// WM_MEASUREITEM / WM_DRAWITEM handlers for the owner-drawn picker rows. Return true when handled.
bool HandlePickerMeasureItem(MEASUREITEMSTRUCT* mis);
bool HandlePickerDrawItem(const DRAWITEMSTRUCT* dis);
