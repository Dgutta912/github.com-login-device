#!/bin/bash
# GUTTA SLICER .pkg: AU+VST3, old same-plugin copies out first.
set -euo pipefail
ARTEFACTS="$1"; VERSION="$2"; PACKAGING="$3"
AU_SRC="$ARTEFACTS/AU/GUTTA SLICER.component"
VST3_SRC="$ARTEFACTS/VST3/GUTTA SLICER.vst3"
OUT="$ARTEFACTS/AU/GUTTA SLICER Installer.pkg"
[ -d "$AU_SRC" ] || { echo "FAILED: AU missing"; exit 1; }
[ -d "$VST3_SRC" ] || { echo "FAILED: VST3 missing"; exit 1; }
chmod +x "$PACKAGING/scripts/preinstall" "$PACKAGING/scripts/postinstall"
STAGE="$(mktemp -d)"; trap 'rm -rf "$STAGE"' EXIT
mkdir -p "$STAGE/root/Library/Audio/Plug-Ins/Components" "$STAGE/root/Library/Audio/Plug-Ins/VST3"
ditto "$AU_SRC" "$STAGE/root/Library/Audio/Plug-Ins/Components/GUTTA SLICER.component"
ditto "$VST3_SRC" "$STAGE/root/Library/Audio/Plug-Ins/VST3/GUTTA SLICER.vst3"
pkgbuild --ownership recommended --root "$STAGE/root" \
  --identifier "com.dgutta912.guttaslicer.pkg" --version "$VERSION" \
  --install-location "/" --scripts "$PACKAGING/scripts" "$OUT"
echo "PKG BUILT: $OUT"
command -v xar >/dev/null 2>&1 || { echo "FAILED xar missing - cannot verify pkg TOC"; exit 1; }
TOC="$(xar -tf "$OUT")"; echo "$TOC"
for f in Bom Payload PackageInfo Scripts; do echo "$TOC" | grep -qx "$f" || { echo "FAILED missing $f"; exit 1; }; done
echo "PKG TOC OK Bom Payload PackageInfo Scripts"
