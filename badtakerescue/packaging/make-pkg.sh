#!/bin/bash
# Build the real macOS .pkg installer for GUTTA BAD TAKE RESCUE.
# .command installers failed on Gutta's Mac ("no application set to
# open this document", 2026-12-13) — delivery is a .pkg that opens
# in Apple's Installer app on double-click. No dragging, no Terminal.
# Usage: make-pkg.sh <artefacts-Release-dir> <version> <packaging-dir>
set -euo pipefail
ARTEFACTS="$1"
VERSION="$2"
PACKAGING="$3"
AU_SRC="$ARTEFACTS/AU/GUTTA BAD TAKE RESCUE.component"
VST3_SRC="$ARTEFACTS/VST3/GUTTA BAD TAKE RESCUE.vst3"
OUT="$ARTEFACTS/AU/GUTTA BAD TAKE RESCUE Installer.pkg"
[ -d "$AU_SRC" ] || { echo "FAILED: AU bundle missing: $AU_SRC"; exit 1; }
[ -d "$VST3_SRC" ] || { echo "FAILED: VST3 bundle missing: $VST3_SRC"; exit 1; }
STAGE="$(mktemp -d)"
trap 'rm -rf "$STAGE"' EXIT
mkdir -p "$STAGE/root/Library/Audio/Plug-Ins/Components" \
         "$STAGE/root/Library/Audio/Plug-Ins/VST3" \
         "$STAGE/root/Library/Application Support/DGUTTA912"
# Bundle names NEVER renamed (renaming a signed AU breaks LUNA validation).
ditto "$AU_SRC" "$STAGE/root/Library/Audio/Plug-Ins/Components/GUTTA BAD TAKE RESCUE.component"
ditto "$VST3_SRC" "$STAGE/root/Library/Audio/Plug-Ins/VST3/GUTTA BAD TAKE RESCUE.vst3"
# v1.0.31 model backup (system App Support): plugin resolves the
# model from its own bundle first (dladdr), this is belt-and-braces
# so a bundle-path miss can never silently kill the AI stems again.
MODEL_SRC="$AU_SRC/Contents/Resources/scnet.int8.onnx"
[ -f "$MODEL_SRC" ] || { echo "FAILED: model missing in AU bundle: $MODEL_SRC"; exit 1; }
cp "$MODEL_SRC" "$STAGE/root/Library/Application Support/DGUTTA912/scnet.int8.onnx"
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
		<string>update</string>
		<key>RootRelativeBundlePath</key>
		<string>Library/Audio/Plug-Ins/Components/GUTTA BAD TAKE RESCUE.component</string>
	</dict>
	<dict>
		<key>BundleHasStrictIdentifier</key>
		<true/>
		<key>BundleIsRelocatable</key>
		<false/>
		<key>BundleIsVersionChecked</key>
		<false/>
		<key>BundleOverwriteAction</key>
		<string>update</string>
		<key>RootRelativeBundlePath</key>
		<string>Library/Audio/Plug-Ins/VST3/GUTTA BAD TAKE RESCUE.vst3</string>
	</dict>
</array>
</plist>
PLIST
chmod +x "$PACKAGING/scripts/preinstall" "$PACKAGING/scripts/postinstall"
pkgbuild --ownership recommended --root "$STAGE/root" \
         --identifier "com.dgutta912.badtakerescue.pkg" \
         --version "$VERSION" \
         --install-location "/" \
         --component-plist "$STAGE/components.plist" \
         --scripts "$PACKAGING/scripts" \
         "$OUT"
echo "PKG BUILT: $OUT"
pkgutil --payload-files "$OUT" | head -20
