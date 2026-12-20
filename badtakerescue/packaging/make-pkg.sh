#!/bin/bash
# GUTTA BAD TAKE RESCUE v1.0.50 — one-box Mac installer.
# Usage: make-pkg.sh <artefacts-Release-dir> <version> <packaging-dir> <ort-dylib> <model>
# SIZE LAW: ORT and the model ship ONCE, shared under
# /Library/Application Support/DGUTTA912 — never copied into both
# bundles (Rescue49 payload: 189.4MB uncompressed, Drive could not
# virus-scan it). Stage must stay under 100MB uncompressed or the
# build fails here, before anything reaches Gutta.
set -euo pipefail
ARTEFACTS="$1"; VERSION="$2"; PACKAGING="$3"; ORT_SRC="$4"; MODEL_SRC="$5"
AU_SRC="$ARTEFACTS/AU/GUTTA BAD TAKE RESCUE.component"
VST3_SRC="$ARTEFACTS/VST3/GUTTA BAD TAKE RESCUE.vst3"
OUT="$ARTEFACTS/AU/GUTTA BAD TAKE RESCUE Installer.pkg"
for f in "$AU_SRC" "$VST3_SRC" "$ORT_SRC" "$MODEL_SRC"; do
  [ -e "$f" ] || { echo "FAILED: missing $f"; exit 1; }
done
STAGE="$(mktemp -d)"; trap 'rm -rf "$STAGE"' EXIT
mkdir -p "$STAGE/root/Library/Audio/Plug-Ins/Components" \
         "$STAGE/root/Library/Audio/Plug-Ins/VST3" \
         "$STAGE/root/Library/Application Support/DGUTTA912/Frameworks"
# Bundle names never renamed (signed AU validation in LUNA).
ditto "$AU_SRC" "$STAGE/root/Library/Audio/Plug-Ins/Components/GUTTA BAD TAKE RESCUE.component"
ditto "$VST3_SRC" "$STAGE/root/Library/Audio/Plug-Ins/VST3/GUTTA BAD TAKE RESCUE.vst3"
cp "$MODEL_SRC" "$STAGE/root/Library/Application Support/DGUTTA912/scnet.int8.onnx"
cp "$ORT_SRC" "$STAGE/root/Library/Application Support/DGUTTA912/Frameworks/"
# Strip symbols only — code and LEARN numbers untouched.
strip -x "$STAGE/root/Library/Audio/Plug-Ins/Components/GUTTA BAD TAKE RESCUE.component/Contents/MacOS/GUTTA BAD TAKE RESCUE" 2>/dev/null || true
strip -x "$STAGE/root/Library/Audio/Plug-Ins/VST3/GUTTA BAD TAKE RESCUE.vst3/Contents/MacOS/GUTTA BAD TAKE RESCUE" 2>/dev/null || true
strip -x "$STAGE/root/Library/Application Support/DGUTTA912/Frameworks/"libonnxruntime*.dylib 2>/dev/null || true
# Sign AFTER strip (strip breaks any earlier signature): staged
# AU + VST3 + the ONE shared ORT dylib, ad-hoc like the set.
codesign --force --deep -s - "$STAGE/root/Library/Audio/Plug-Ins/Components/GUTTA BAD TAKE RESCUE.component"
codesign --force --deep -s - "$STAGE/root/Library/Audio/Plug-Ins/VST3/GUTTA BAD TAKE RESCUE.vst3"
codesign --force -s - "$STAGE/root/Library/Application Support/DGUTTA912/Frameworks/"libonnxruntime*.dylib
codesign --verify --deep --strict "$STAGE/root/Library/Audio/Plug-Ins/Components/GUTTA BAD TAKE RESCUE.component"
codesign --verify --deep --strict "$STAGE/root/Library/Audio/Plug-Ins/VST3/GUTTA BAD TAKE RESCUE.vst3"
# No duplicate model/ORT may sneak back into a bundle.
find "$STAGE/root/Library/Audio" \( -name '*.onnx' -o -name 'libonnxruntime*' \) | grep . \
  && { echo "FAILED: duplicate model/ORT inside a bundle"; exit 1; } || true
# Exactly ONE shared model + ONE shared ORT in the whole payload.
[ "$(find "$STAGE/root" -name 'scnet.int8.onnx' | wc -l | tr -d ' ')" = "1" ] \
  || { echo "FAILED: shared model count != 1"; exit 1; }
[ "$(find "$STAGE/root" -name 'libonnxruntime*.dylib' | wc -l | tr -d ' ')" = "1" ] \
  || { echo "FAILED: shared ORT count != 1"; exit 1; }
SIZE_KB=$(du -sk "$STAGE/root" | awk '{print $1}')
SIZE_MB=$(awk -v kb="$SIZE_KB" 'BEGIN { printf "%.1f", kb/1024 }')
echo "PAYLOAD UNCOMPRESSED: ${SIZE_MB}MB (${SIZE_KB}KB, limit 100MB)"
[ "$SIZE_KB" -lt 102400 ] || { echo "FAILED: payload ${SIZE_MB}MB >= 100MB Drive-scan limit"; exit 1; }
echo "PAYLOAD GATE PASS: ${SIZE_MB}MB < 100MB, one shared ORT + one shared model"
cat > "$STAGE/components.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<array>
	<dict>
		<key>BundleHasStrictIdentifier</key><true/>
		<key>BundleIsRelocatable</key><false/>
		<key>BundleIsVersionChecked</key><false/>
		<key>BundleOverwriteAction</key><string>upgrade</string>
		<key>RootRelativeBundlePath</key>
		<string>Library/Audio/Plug-Ins/Components/GUTTA BAD TAKE RESCUE.component</string>
	</dict>
	<dict>
		<key>BundleHasStrictIdentifier</key><true/>
		<key>BundleIsRelocatable</key><false/>
		<key>BundleIsVersionChecked</key><false/>
		<key>BundleOverwriteAction</key><string>upgrade</string>
		<key>RootRelativeBundlePath</key>
		<string>Library/Audio/Plug-Ins/VST3/GUTTA BAD TAKE RESCUE.vst3</string>
	</dict>
</array>
</plist>
PLIST
chmod +x "$PACKAGING/scripts/preinstall" "$PACKAGING/scripts/postinstall"
pkgbuild --ownership recommended --root "$STAGE/root" \
         --identifier "com.dgutta912.badtakerescue.pkg" \
         --version "$VERSION" --install-location "/" \
         --component-plist "$STAGE/components.plist" \
         --scripts "$PACKAGING/scripts" "$OUT"
echo "PKG BUILT: $OUT"
pkgutil --payload-files "$OUT" | head -20
