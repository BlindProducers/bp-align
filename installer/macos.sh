#!/bin/bash
set -euo pipefail

build=${1:-build}
out=${2:-dist}
bundle="$build/BPAlign_artefacts/Release/VST3/BP Align.vst3"
version=$(plutil -extract CFBundleVersion raw "$bundle/Contents/Info.plist")
work=$(mktemp -d)
trap 'rm -r "$work"' EXIT
mkdir -p "$work/root" "$out"
ditto --noextattr --noqtn "$bundle" "$work/root/BP Align.vst3"
cp -X README.md "$work/root/BP Align README.md"
codesign --verify --strict "$work/root/BP Align.vst3"
[[ $(lipo -archs "$work/root/BP Align.vst3/Contents/MacOS/BP Align") == arm64 ]]

# Always upgrade the installed copy, even if a build folder contains the same bundle.
pkgbuild --analyze --root "$work/root" "$work/components.plist"
plutil -replace 0.BundleIsRelocatable -bool NO "$work/components.plist"
pkgbuild --root "$work/root" --identifier com.blindproducers.bpalign.vst3 \
    --version "$version" --install-location /Library/Audio/Plug-Ins/VST3 \
    --component-plist "$work/components.plist" --ownership preserve "$work/vst3.pkg"
sed "s/@VERSION@/$version/g" installer/distribution.xml >"$work/distribution.xml"
productbuild --distribution "$work/distribution.xml" --package-path "$work" \
    "$out/BP-Align-macOS-arm64.pkg"
