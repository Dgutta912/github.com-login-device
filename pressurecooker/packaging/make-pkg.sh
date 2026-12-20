#!/bin/bash
# GUTTA DA PRESSURE COOKER .pkg. Usage: make-pkg.sh <artefacts> <version> <packaging>
set -euo pipefail
ARTEFACTS="$1"; VERSION="$2"; PACKAGING="$3"
AU_SRC="$ARTEFACTS/AU/GUTTA DA PRESSURE COOKER.component"
VST3_SRC="$ARTEFACTS/VST3/GUTTA DA PRESSURE COOKER.vst3"
OUT="$ARTEFACTS/AU/GUTTA DA PRESSURE COOKER Installer.pkg"
[ -d "$AU_SRC" ] || { echo "FAILED: AU missing $AU_SRC"; exit 1; }
[ -d "$VST3_SRC" ] || { echo "FAILED: VST3 missing $VST3_SRC"; exit 1; }
STAGE="$(mktemp -d)"; trap 'rm -rf "$STAGE"' EXIT
mkdir -p "$STAGE/root/Library/Audio/Plug-Ins/Components" "$STAGE/root/Library/Audio/Plug-Ins/VST3"
ditto "$AU_SRC" "$STAGE/root/Library/Audio/Plug-Ins/Components/GUTTA DA PRESSURE COOKER.component"
ditto "$VST3_SRC" "$STAGE/root/Library/Audio/Plug-Ins/VST3/GUTTA DA PRESSURE COOKER.vst3"
cat > "$STAGE/components.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><array>
<dict><key>BundleHasStrictIdentifier</key><true/><key>BundleIsRelocatable</key><false/>
<key>BundleIsVersionChecked</key><false/><key>BundleOverwriteAction</key><string>update</string>
<key>RootRelativeBundlePath</key><string>Library/Audio/Plug-Ins/Components/GUTTA DA PRESSURE COOKER.component</string></dict>
<dict><key>BundleHasStrictIdentifier</key><true/><key>BundleIsRelocatable</key><false/>
<key>BundleIsVersionChecked</key><false/><key>BundleOverwriteAction</key><string>update</string>
<key>RootRelativeBundlePath</key><string>Library/Audio/Plug-Ins/VST3/GUTTA DA PRESSURE COOKER.vst3</string></dict>
</array></plist>
PLIST
chmod +x "$PACKAGING/scripts/preinstall" "$PACKAGING/scripts/postinstall"
pkgbuild --ownership recommended --root "$STAGE/root" \
  --identifier "com.dgutta912.guttadapressurecooker.pkg" --version "$VERSION" \
  --install-location "/" --component-plist "$STAGE/components.plist" \
  --scripts "$PACKAGING/scripts" "$OUT"
echo "PKG BUILT: $OUT"
# Payload gate (2026-12-20, mirrors Boss): both formats at exact
# system paths with real binaries, or the build fails loud.
PAYLOAD="$(pkgutil --payload-files "$OUT")"
echo "$PAYLOAD"
echo "$PAYLOAD" | grep -qx "./Library/Audio/Plug-Ins/Components/GUTTA DA PRESSURE COOKER.component" \
  || { echo "FAILED: AU payload path missing"; exit 1; }
echo "$PAYLOAD" | grep -qx "./Library/Audio/Plug-Ins/VST3/GUTTA DA PRESSURE COOKER.vst3" \
  || { echo "FAILED: VST3 payload path missing"; exit 1; }
echo "$PAYLOAD" | grep -q "Components/GUTTA DA PRESSURE COOKER.component/Contents/MacOS/" \
  || { echo "FAILED: AU binary missing from payload"; exit 1; }
echo "$PAYLOAD" | grep -q "VST3/GUTTA DA PRESSURE COOKER.vst3/Contents/MacOS/" \
  || { echo "FAILED: VST3 binary missing from payload"; exit 1; }
PKG_BYTES="$(stat -f %z "$OUT")"
echo "PKG SIZE: $PKG_BYTES bytes"
[ "$PKG_BYTES" -gt 1000000 ] || { echo "FAILED: pkg suspiciously small ($PKG_BYTES bytes)"; exit 1; }
shasum -a 256 "$OUT"
echo "PAYLOAD + SIZE GATES PASS"
