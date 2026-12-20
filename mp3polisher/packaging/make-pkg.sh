#!/bin/bash
# GUTTA MP3 POLISHER .pkg. Usage: make-pkg.sh <artefacts> <version> <packaging>
set -euo pipefail
ARTEFACTS="$1"; VERSION="$2"; PACKAGING="$3"
AU_SRC="$ARTEFACTS/AU/GUTTA MP3 POLISHER.component"
VST3_SRC="$ARTEFACTS/VST3/GUTTA MP3 POLISHER.vst3"
OUT="$ARTEFACTS/AU/GUTTA MP3 POLISHER Installer.pkg"
[ -d "$AU_SRC" ] || { echo "FAILED: AU missing $AU_SRC"; exit 1; }
[ -d "$VST3_SRC" ] || { echo "FAILED: VST3 missing $VST3_SRC"; exit 1; }
chmod +x "$PACKAGING/scripts/preinstall" "$PACKAGING/scripts/postinstall"
STAGE="$(mktemp -d)"; trap 'rm -rf "$STAGE"' EXIT
mkdir -p "$STAGE/root/Library/Audio/Plug-Ins/Components" "$STAGE/root/Library/Audio/Plug-Ins/VST3"
ditto "$AU_SRC" "$STAGE/root/Library/Audio/Plug-Ins/Components/GUTTA MP3 POLISHER.component"
ditto "$VST3_SRC" "$STAGE/root/Library/Audio/Plug-Ins/VST3/GUTTA MP3 POLISHER.vst3"
cat > "$STAGE/components.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><array>
<dict><key>BundleHasStrictIdentifier</key><true/><key>BundleIsRelocatable</key><false/>
<key>BundleIsVersionChecked</key><false/><key>BundleOverwriteAction</key><string>update</string>
<key>RootRelativeBundlePath</key><string>Library/Audio/Plug-Ins/Components/GUTTA MP3 POLISHER.component</string></dict>
<dict><key>BundleHasStrictIdentifier</key><true/><key>BundleIsRelocatable</key><false/>
<key>BundleIsVersionChecked</key><false/><key>BundleOverwriteAction</key><string>update</string>
<key>RootRelativeBundlePath</key><string>Library/Audio/Plug-Ins/VST3/GUTTA MP3 POLISHER.vst3</string></dict>
</array></plist>
PLIST
codesign --force --deep -s - "$STAGE/root/Library/Audio/Plug-Ins/Components/GUTTA MP3 POLISHER.component"
codesign --force --deep -s - "$STAGE/root/Library/Audio/Plug-Ins/VST3/GUTTA MP3 POLISHER.vst3"
codesign --verify --deep --strict "$STAGE/root/Library/Audio/Plug-Ins/Components/GUTTA MP3 POLISHER.component"
codesign --verify --deep --strict "$STAGE/root/Library/Audio/Plug-Ins/VST3/GUTTA MP3 POLISHER.vst3"
pkgbuild --ownership recommended --root "$STAGE/root" \
  --identifier "com.dgutta912.guttamp3polisher.pkg" --version "$VERSION" \
  --install-location "/" --component-plist "$STAGE/components.plist" \
  --scripts "$PACKAGING/scripts" "$OUT"
echo "PKG BUILT: $OUT"
if command -v xar >/dev/null 2>&1; then
  TOC="$(xar -tf "$OUT")"; echo "$TOC"
  for f in Bom Payload PackageInfo; do
    echo "$TOC" | grep -qx "$f" || { echo "FAILED: $OUT missing $f"; exit 1; }
  done
  echo "PKG TOC OK: $OUT"
fi
PAYLOAD="$(pkgutil --payload-files "$OUT")"
echo "$PAYLOAD" | head -20
# Both formats, exact LUNA scan paths, executables inside: hard gate.
echo "$PAYLOAD" | grep -qx "./Library/Audio/Plug-Ins/Components/GUTTA MP3 POLISHER.component" || { echo "FAILED: AU payload path missing"; exit 1; }
echo "$PAYLOAD" | grep -qx "./Library/Audio/Plug-Ins/VST3/GUTTA MP3 POLISHER.vst3" || { echo "FAILED: VST3 payload path missing"; exit 1; }
echo "$PAYLOAD" | grep -q "Components/GUTTA MP3 POLISHER.component/Contents/MacOS/" || { echo "FAILED: AU executable missing"; exit 1; }
echo "$PAYLOAD" | grep -q "VST3/GUTTA MP3 POLISHER.vst3/Contents/MacOS/" || { echo "FAILED: VST3 executable missing"; exit 1; }
echo "PKG PAYLOAD AU+VST3 OK: $OUT"
