#!/bin/bash
# Build the real macOS .pkg installer for GUTTA FINAL BOSS.
# .command installers failed on Gutta's Mac ("no application set to
# open this document", 2026-12-13) — delivery is a .pkg that opens
# in Apple's Installer app on double-click. No dragging, no Terminal.
# Usage: make-pkg.sh <artefacts-Release-dir> <version> <packaging-dir>
set -euo pipefail
ARTEFACTS="$1"
VERSION="$2"
PACKAGING="$3"
AU_SRC="$ARTEFACTS/AU/GUTTA FINAL BOSS.component"
VST3_SRC="$ARTEFACTS/VST3/GUTTA FINAL BOSS.vst3"
OUT="$ARTEFACTS/AU/GUTTA FINAL BOSS Installer.pkg"
[ -d "$AU_SRC" ] || { echo "FAILED: AU bundle missing: $AU_SRC"; exit 1; }
[ -d "$VST3_SRC" ] || { echo "FAILED: VST3 bundle missing: $VST3_SRC"; exit 1; }
# Version gate: both bundles must report exactly the pkg version
# (Boss32: 3.3.33) before anything is packaged. No stale bundle
# can ride into the one box.
for BUNDLE in "$AU_SRC" "$VST3_SRC"; do
  BUNDLE_VERSION="$(/usr/libexec/PlistBuddy -c "Print :CFBundleShortVersionString" "$BUNDLE/Contents/Info.plist")"
  [ "$BUNDLE_VERSION" = "$VERSION" ] || { echo "FAILED: $BUNDLE version $BUNDLE_VERSION != $VERSION"; exit 1; }
done
echo "VERSION GATE PASS: AU + VST3 both $VERSION"
STAGE="$(mktemp -d)"
trap 'rm -rf "$STAGE"' EXIT
mkdir -p "$STAGE/root/Library/Audio/Plug-Ins/Components" \
         "$STAGE/root/Library/Audio/Plug-Ins/VST3"
# Bundle names NEVER renamed (renaming a signed AU breaks LUNA validation).
ditto "$AU_SRC" "$STAGE/root/Library/Audio/Plug-Ins/Components/GUTTA FINAL BOSS.component"
ditto "$VST3_SRC" "$STAGE/root/Library/Audio/Plug-Ins/VST3/GUTTA FINAL BOSS.vst3"
# Component plist: relocatable=false so Installer can never drop the
# bundles into a stray user-Library copy instead of /Library.
cat > "$STAGE/components.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<array>
	<dict>
		<key>BundleHasStrictIdentifier</key>
		<true/>
		<key>BundleIsRelocatable</key>
		<false/>
		<key>BundleIsVersionChecked</key>
		<false/>
		<key>BundleOverwriteAction</key>
		<string>upgrade</string>
		<key>RootRelativeBundlePath</key>
		<string>Library/Audio/Plug-Ins/Components/GUTTA FINAL BOSS.component</string>
	</dict>
	<dict>
		<key>BundleHasStrictIdentifier</key>
		<true/>
		<key>BundleIsRelocatable</key>
		<false/>
		<key>BundleIsVersionChecked</key>
		<false/>
		<key>BundleOverwriteAction</key>
		<string>upgrade</string>
		<key>RootRelativeBundlePath</key>
		<string>Library/Audio/Plug-Ins/VST3/GUTTA FINAL BOSS.vst3</string>
	</dict>
</array>
</plist>
PLIST
codesign --force --deep -s - "$STAGE/root/Library/Audio/Plug-Ins/Components/GUTTA FINAL BOSS.component"
codesign --force --deep -s - "$STAGE/root/Library/Audio/Plug-Ins/VST3/GUTTA FINAL BOSS.vst3"
codesign --verify --deep --strict "$STAGE/root/Library/Audio/Plug-Ins/Components/GUTTA FINAL BOSS.component"
codesign --verify --deep --strict "$STAGE/root/Library/Audio/Plug-Ins/VST3/GUTTA FINAL BOSS.vst3"
chmod +x "$PACKAGING/scripts/preinstall" "$PACKAGING/scripts/postinstall"
pkgbuild --ownership recommended --root "$STAGE/root" \
         --identifier "com.dgutta912.finalboss.pkg" \
         --version "$VERSION" \
         --install-location "/" \
         --component-plist "$STAGE/components.plist" \
         --scripts "$PACKAGING/scripts" \
         "$OUT"
echo "PKG BUILT: $OUT"
# Payload gate: the one box must carry BOTH formats at their exact
# system paths, with real binaries inside - nothing else plugin-wise.
PAYLOAD="$(pkgutil --payload-files "$OUT")"
echo "$PAYLOAD"
echo "$PAYLOAD" | grep -qx "./Library/Audio/Plug-Ins/Components/GUTTA FINAL BOSS.component" \
  || { echo "FAILED: AU payload path missing"; exit 1; }
echo "$PAYLOAD" | grep -qx "./Library/Audio/Plug-Ins/VST3/GUTTA FINAL BOSS.vst3" \
  || { echo "FAILED: VST3 payload path missing"; exit 1; }
echo "$PAYLOAD" | grep -q "Components/GUTTA FINAL BOSS.component/Contents/MacOS/" \
  || { echo "FAILED: AU binary missing from payload"; exit 1; }
echo "$PAYLOAD" | grep -q "VST3/GUTTA FINAL BOSS.vst3/Contents/MacOS/" \
  || { echo "FAILED: VST3 binary missing from payload"; exit 1; }
if echo "$PAYLOAD" | grep -qiE "standalone|\.app$|RESCUE|PRECISE|PRESSURE|TIMER|SLICER|MIXTAPE|POLISH"; then
  echo "FAILED: foreign/standalone payload in Boss pkg"; exit 1
fi
# Size/scan gate: a real universal AU+VST3 pkg is megabytes, never a
# stub. Fail loud instead of shipping an empty box.
PKG_BYTES="$(stat -f %z "$OUT")"
echo "PKG SIZE: $PKG_BYTES bytes"
[ "$PKG_BYTES" -gt 1000000 ] || { echo "FAILED: pkg suspiciously small ($PKG_BYTES bytes)"; exit 1; }
shasum -a 256 "$OUT"
echo "PAYLOAD + SIZE GATES PASS"
