#!/bin/bash
set -euo pipefail

cd "$(dirname "$0")"
app="build/Choose Browser.app"
mkdir -p "$app/Contents/MacOS"
cp Resources/Info.plist "$app/Contents/Info.plist"

target="$(uname -m)-apple-macos13.0"
xcrun swiftc -target "$target" -module-cache-path build/ModuleCache -O Sources/*.swift -o "$app/Contents/MacOS/ChooseBrowser"
/usr/bin/codesign --force --sign - "$app"
printf '%s\n' "$PWD/$app"
