# Choose Browser

**Pick where each link opens on your Mac.** Choose Browser is a native macOS menu bar app that sends links to a specific Google Chrome profile or to Firefox. Use it to open a Slack link in your work profile, a Twingate link in Firefox, or a personal link in your everyday profile.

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
