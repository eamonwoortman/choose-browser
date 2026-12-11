# Choose Browser

**Pick where each link opens.** Choose Browser sends each link to the browser or profile you choose. Use it to open a Slack link in your work profile, a Twingate link in Firefox, or a personal link in your everyday profile.

It comes as two native apps:

- **macOS 13 or later:** a menu bar app for Google Chrome profiles and Firefox, written in Swift. See [Choose Browser for macOS](#choose-browser-for-macos).
- **Windows 10 or 11:** a tray app for Chrome, Edge, Firefox, Brave, Vivaldi, Opera, Chromium and other installed browsers, written in C++. It adds redirect rules, Always sub menus, a popup for automatic links and a link History. See [Choose Browser for Windows](#choose-browser-for-windows).

# Choose Browser for macOS

## What it does

- Shows the picker whenever an app sends an HTTP or HTTPS link to the macOS default browser.
- Discovers your Chrome profiles and lists them by name alongside Firefox.
- Remembers your last choice across launches and assigns it the **1** shortcut. Every link still prompts you to choose.
- Offers an optional **Ctrl-click** shortcut and a **Choose Browser for Copied Link…** command.

## Screenshots

| Link picker | Setup window |
| :---: | :---: |
| <img src="docs/screenshots/picker.png" width="208" alt="Link picker for example.com with Work and Personal Chrome profiles, Firefox, and Discard"> | <img src="docs/screenshots/setup.png" width="390" alt="Choose Browser setup window with default browser and Ctrl-click controls"> |
| **Remembered Discard** | **Menu bar shortcuts** |
| <img src="docs/screenshots/discard.png" width="208" alt="Link picker with Discard checked and assigned the 1 shortcut"> | <img src="docs/screenshots/menu-bar.png" width="323" alt="Menu bar popup with setup, copied-link picker, and quit commands"> |

## Build and install

Requires **macOS 13 or later** on Apple silicon or Intel, with Google Chrome or Firefox installed. Building from source requires Xcode or the Xcode Command Line Tools.

1. Build from the project directory.

   ```sh
   bash build.sh
   ```

2. Copy `build/Choose Browser.app` to **Applications** and open the installed copy.
3. Click **Make Default Browser…** in the setup window and confirm the macOS prompt.

macOS launches Choose Browser the next time an app opens a web link, including after a reboot. Click the square-and-arrow icon in the menu bar to reopen setup, or right-click it for shortcuts. To switch back, pick another browser under **System Settings → Desktop & Dock → Default web browser**.

## Use the picker

Click a Chrome profile or Firefox, or press the number next to it. A remembered browser appears at the top with a checkmark. Select **Discard** below the separator to close the picker without opening the link and remember **Discard** as your next **1** shortcut. Press **Esc** to dismiss the picker and keep your previous choice.

For links already inside a browser or another app, select **Enable Ctrl-Click…** in setup and grant access under **System Settings → Privacy & Security → Accessibility**. Then hold **Control** and left-click a link. This shortcut depends on the app exposing the link address through macOS Accessibility. If you see the app's usual menu, copy the link address and select **Choose Browser for Copied Link…** from setup or the menu bar.

## Privacy

Choose Browser reads Chrome's profile names and stores your last choice locally. It keeps no link history and sends no telemetry. Accessibility access is used for the optional Ctrl-click shortcut. Web links received as the default browser work without that permission.

Built with Swift and AppKit.

---

# Choose Browser for Windows

**The same picker on Windows.** `ChooseBrowser.exe` is a small native Win32 tray app, written in C++ with no runtime or UI framework dependency. It registers itself as a web browser for the current user, shows a menu at the cursor whenever an app opens a link, and opens that link in the browser and profile of your choice: Chrome, Edge, Firefox, Brave, Vivaldi, Opera, Chromium or any other installed browser.

## Requirements

- Windows 10 or 11, x64. Nothing needs installing: the C runtime is linked statically.
- At least one web browser. Chrome, Edge, Firefox, Brave (also Beta and Nightly), Vivaldi, Opera, Opera GX, Chromium and Chrome Beta, Dev and Canary get profile support. Any other browser that registers itself under `StartMenuInternet` is listed without profiles.
- To build: Visual Studio 2022 (the C++ desktop workload) and CMake 3.20 or later.

## Build

```sh
cmake -S windows -B windows/build -A x64
cmake --build windows/build --config Release
```

This produces `windows/build/Release/ChooseBrowser.exe`. Run the unit tests with `ctest --test-dir windows/build -C Release`.

## Install

1. Copy `ChooseBrowser.exe` to a permanent folder of your choice and run it. No administrator rights are needed.
2. On first run it registers itself for your user (under `HKCU`), adds a sign-in entry, shows a tray icon, and opens **Settings**.
3. Click **Make Default Browser…** and choose **Choose Browser** in Windows Settings → Default apps.

If you move the exe, start it once from the new location and it updates its registration. Use **Unregister** on the General tab, or run `ChooseBrowser.exe --unregister`, to remove every registry entry it wrote. Windows then asks which browser to use at the next link.

## Use

- Click a link in any app. The picker opens at the cursor, with your profiles grouped by browser: Chrome, Edge and Firefox first, then the other installed browsers by name. Browsers without profile support appear as a single row. Click a profile or press **1**–**9**.
- The last browser you chose is moved to the top with a checkmark and the **1** shortcut. Every unmatched link still asks you, at the cursor or, for [automatic links](#automatic-links), in a popup.
- **Discard** closes the picker without opening the link and becomes your remembered **1** choice. **Esc** or a click outside dismisses the picker and keeps your previous choice.
- Press and release a digit (or click the row) to open the link once. **Hold** a digit for about 0.4 seconds to open that row's **Always** sub menu instead. Rows that have a sub menu show a ▸ arrow next to the digit; Discard has none. The numpad digits work too.
- Hold **Shift** while clicking a link to skip redirect rules and always show the picker. Shift does not apply to automatic links.
- Click the tray icon for **Settings**; right-click it for the shortcuts, **Choose Browser for Copied Link…** and **Quit**. The Profiles tab hides profiles from the picker.
- Starting `ChooseBrowser.exe` again while it runs opens Settings in the running copy.

## Automatic links

Rules are checked first, as for any link. An unmatched link that an app opens without a click waits in a popup at the bottom right of the primary screen instead of the picker. The popup shows the app and URL, with **Open in** your remembered choice (or **Discard** when that is remembered), **Other…** (the full picker, opened at the popup), **Discard** and ✕ to dismiss. It never takes focus and stays until you act on it. Up to three show at once; more wait their turn. A failed automatic launch is recorded in History instead of a message box.

A link counts as automatic when any of these holds:

- It comes from a Claude Code shell (`CLAUDECODE` or `CLAUDE_CODE_ENTRYPOINT` is set).
- The app that opened it had already exited.
- That app wasn't allowed to bring a window to the front.
- You have been idle at least the Windows foreground-lock timeout.

Shift is ignored for automatic links. To get the cursor picker for an app anyway, add its exe name (such as `OktaVerify.exe`) to **Always use the cursor picker for links from** on the General tab, comma-separated, or use **Pick…** to choose from running apps.

## Redirect rules

The Rules tab sends matching links straight to a browser profile (or discards them) without showing the picker. Rules are checked in list order and the first match wins. A matching rule does not change your remembered choice.

A rule can combine these conditions, and all enabled ones must match:

- **URL**: an exact host, a wildcard such as `*.google.com/*`, or a regular expression.
- **Source app**: the program that opened the link, such as `slack.exe`.
- **Window title**: a substring of the opening app's window title, such as a Slack workspace name.

If a rule's target is missing or hidden, the picker is shown (automatic links get the popup) and the rule is flagged in Settings.

The **History** tab lists the last 15 links with time, app, window title, host (hover for the full URL), how it was opened (Clicked or Automatic) and the result. Select a link and click **Add rule…** (or double-click it) to see the Always options for that link and open the rule editor, so similar links go elsewhere in future. It never reopens the past link. History is kept in memory only.

## Always sub menus

Each profile row (including the remembered row 1) has a sub menu that saves a redirect rule and opens the link in that profile. Open it by holding the row's digit, pressing **Right arrow** on the row, clicking the ▸ arrow at the right edge of the row, or hovering over the row. Pressing **Enter** or clicking the rest of the row opens the link once and saves nothing.

Inside the sub menu, press the letter shown on a row (case-insensitive) or use the arrow keys and Enter. **Left** or **Esc** closes it. Digits still act on the main rows. For a link to `https://www.mydomain.com/x` opened by `outlook.exe`:

| Key | Option | Rule |
|---|---|---|
| **D** | Always for www.mydomain.com | URL host |
| **S** | Always for \*.mydomain.com | URL wildcard `*.mydomain.com/*` |
| **A** | Always for outlook.exe | Source app |
| **W** | Always for this window | App and window title |
| **E**, **R** | The host or subdomain, from this app | URL and app |
| **Q**, **F** | The host or subdomain, in this window | URL, app and window title |
| **T** | Always for the first part of the window title | App and window title |

Options that cannot apply are left out or greyed: the host and subdomain rows are left out for IPv6 addresses, and the subdomain rows also when the host has fewer than three labels or is an IP address. App rows are greyed ("this app (unknown)") when the source app is unknown, and window rows when the window title is unknown as well.

The window options first ask which part of the title to match. When the title has three or more parts separated by " - ", such as `my-channel-name (Channel) - MyWorkspace - Slack`, the prompt (and the **W** row) uses the second part, `MyWorkspace`, and **T** offers the first part. Shorter titles are pre-filled with the full title and have no **T** row. Edit the text down to the stable part if needed. The text is matched as a substring and cannot be empty. Cancel opens the link once and saves no rule.

The new rule is placed at the **top** of the Rules list, so it wins over older rules, and an open Rules tab is refreshed. If a rule with the same conditions already exists, only its target is changed and it keeps its place. Choosing an option also makes that profile your remembered choice.

## Ctrl-click

Select **Enable Ctrl-Click** on the General tab, then hold **Ctrl** and left-click a link in a browser or another app to pick where it opens. The feature reads the link through Windows UI Automation, so it only works where the app exposes the link address. It installs a low-level mouse hook, and only while enabled; nothing runs when it is off. If you get the app's own menu or a normal Ctrl-click, copy the link address and use **Choose Browser for Copied Link…**.

## Privacy

Choose Browser reads profile names from the user-data folders of Chrome, Edge, Brave, Vivaldi, Chromium and the Chrome channels, Firefox's `profiles.ini`, and the `StartMenuInternet` registry keys to find other installed browsers, and stores its settings and your last choice in `%APPDATA%\Choose Browser\settings.json`. It sends no telemetry. The History tab keeps the last 15 links in memory only, and the link's source app and title are never written to disk. The Ctrl-click mouse hook looks at a click only to decide whether it landed on a link.

## Limitations

- **Source app and title detection is best effort.** It uses the program that launched Choose Browser. Links routed through a broker (Store apps), through `explorer.exe`, or from an app that exits at once can have an unknown source, and app and title rules never match an unknown source. Links from **Choose Browser for Copied Link…** chosen from the tray usually have an unknown source.
- **Ctrl-click** does nothing over windows running as administrator. A Ctrl-click that is not on a link is delayed by up to 200 ms. The first Ctrl-click in a Chromium browser after it starts may miss the link while the browser builds its accessibility tree; use the copied-link command in that case.
- **Wildcard rules made from the sub menu** (`*.mydomain.com/*`) match a URL with no path (`https://www.mydomain.com` or `https://www.mydomain.com?x=1`). A URL with an explicit port, such as `www.mydomain.com:8080/…`, does not match. Because `*` also matches `/`, a link whose path contains `.mydomain.com/` matches too, and opens in the chosen profile instead of showing the picker.
- **Holding a digit** opens the sub menu, so top-row digits now work without Shift on layouts such as AZERTY.
- **Opera and Opera GX** are launched without a profile choice: they keep their data outside a standard Chromium user-data folder, so they appear as one row each.
- **Other browsers found through `StartMenuInternet`** are shown as a single no-profile row and opened with the link as the only argument. Their own default profile is used.
- Only Firefox profiles listed in `profiles.ini` are found. Profiles made only with Firefox's newer profile manager may not appear.
- The picker follows the system dark theme through an undocumented Windows call; if that is unavailable the menu stays light. Settings controls always use the light theme.
- Unverified on this build: Make Default Browser on Windows 10, Slack, Teams, Outlook and Windows Terminal source detection, Firefox profile launch when other profiles are running, and Ctrl-click in each browser. See the QA checklist in the project spec.
