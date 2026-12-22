#!/bin/bash
set -euo pipefail
[[ "${GITHUB_ACTIONS:-}" == true ]] || exit 1

folder="$HOME/Library/Audio/Plug-Ins/VST3"
bundle="$folder/BP Align.vst3"
[[ ! -e "$bundle" ]] || { echo "BP Align is already installed" >&2; exit 1; }
/usr/sbin/installer -pkg "$PWD/dist/BP-Align-macOS-arm64.pkg" -target CurrentUserHomeDirectory
codesign --verify --strict "$bundle"
[[ $(plutil -extract CFBundleVersion raw "$bundle/Contents/Info.plist") == "$VERSION" ]]
grep -q 'ARA Main Factory Class' "$bundle/Contents/Resources/moduleinfo.json"
cmp README.md "$folder/BP Align README.md"
build/bin/Release/validator "$bundle"
