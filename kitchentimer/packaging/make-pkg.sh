#!/bin/bash
# GUTTA KITCHEN TIMER .pkg. Usage: make-pkg.sh <artefacts> <version> <packaging>
set -euo pipefail
ARTEFACTS="$1"; VERSION="$2"; PACKAGING="$3"
AU_SRC="$ARTEFACTS/AU/GUTTA KITCHEN TIMER.component"
VST3_SRC="$ARTEFACTS/VST3/GUTTA KITCHEN TIMER.vst3"
OUT="$ARTEFACTS/AU/GUTTA KITCHEN TIMER Installer.pkg"
[ -d "$AU_SRC" ] || { echo "FAILED: AU missing $AU_SRC"; exit 1; }
[ -d "$VST3_SRC" ] || { echo "FAILED: VST3 missing $VST3_SRC"; exit 1; }
chmod +x "$PACKAGING/scripts/preinstall" "$PACKAGING/scripts/postinstall"
STAGE="$(mktemp -d)"; trap 'rm -rf "$STAGE"' EXIT
mkdir -p "$STAGE/root/Library/Audio/Plug-Ins/Components" "$STAGE/root/Library/Audio/Plug-Ins/VST3"
ditto "$AU_SRC" "$STAGE/root/Library/Audio/Plug-Ins/Components/GUTTA KITCHEN TIMER.component"
ditto "$VST3_SRC" "$STAGE/root/Library/Audio/Plug-Ins/VST3/GUTTA KITCHEN TIMER.vst3"
cat > "$STAGE/components.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><array>
<dict><key>BundleHasStrictIdentifier</key><true/><key>BundleIsRelocatable</key><false/>
<key>BundleIsVersionChecked</key><false/><key>BundleOverwriteAction</key><string>update</string>
<key>RootRelativeBundlePath</key><string>Library/Audio/Plug-Ins/Components/GUTTA KITCHEN TIMER.component</string></dict>
<dict><key>BundleHasStrictIdentifier</key><true/><key>BundleIsRelocatable</key><false/>
<key>BundleIsVersionChecked</key><false/><key>BundleOverwriteAction</key><string>update</string>
<key>RootRelativeBundlePath</key><string>Library/Audio/Plug-Ins/VST3/GUTTA KITCHEN TIMER.vst3</string></dict>
</array></plist>
PLIST
pkgbuild --ownership recommended --root "$STAGE/root" \
  --identifier "com.dgutta912.guttakitchentimer.pkg" --version "$VERSION" \
  --install-location "/" --component-plist "$STAGE/components.plist" \
  --scripts "$PACKAGING/scripts" "$OUT"
echo "PKG BUILT: $OUT"
# Bom/Payload/PackageInfo gate: a pkg without Bom will not open in
# macOS Installer at all.
if command -v xar >/dev/null 2>&1; then
  TOC="$(xar -tf "$OUT")"
  echo "$TOC"
  for f in Bom Payload PackageInfo; do
    echo "$TOC" | grep -qx "$f" || { echo "FAILED: $OUT missing $f"; exit 1; }
  done
  echo "PKG TOC OK (Bom/Payload/PackageInfo): $OUT"
fi
pkgutil --payload-files "$OUT" | head -20
