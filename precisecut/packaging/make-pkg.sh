#!/bin/bash
# GUTTA PRECISE CUT .pkg installer (owner only).
# Usage: make-pkg.sh <owner-artefacts> <version> <packaging>
set -euo pipefail
ARTEFACTS="$1"; VERSION="$2"; PACKAGING="$3"
chmod +x "$PACKAGING/scripts/preinstall" "$PACKAGING/scripts/postinstall"

build_pkg() { # $1 artefacts  $2 pkg-id  $3 out-pkg
  local ART="$1" PKGID="$2" OUT="$3"
  local AU_SRC="$ART/AU/GUTTA PRECISE CUT.component"
  local VST3_SRC="$ART/VST3/GUTTA PRECISE CUT.vst3"
  [ -d "$AU_SRC" ] || { echo "FAILED: AU missing $AU_SRC"; exit 1; }
  [ -d "$VST3_SRC" ] || { echo "FAILED: VST3 missing $VST3_SRC"; exit 1; }
  local STAGE; STAGE="$(mktemp -d)"
  mkdir -p "$STAGE/root/Library/Audio/Plug-Ins/Components" "$STAGE/root/Library/Audio/Plug-Ins/VST3"
  ditto "$AU_SRC" "$STAGE/root/Library/Audio/Plug-Ins/Components/GUTTA PRECISE CUT.component"
  ditto "$VST3_SRC" "$STAGE/root/Library/Audio/Plug-Ins/VST3/GUTTA PRECISE CUT.vst3"
  cat > "$STAGE/components.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><array>
<dict><key>BundleHasStrictIdentifier</key><true/><key>BundleIsRelocatable</key><false/>
<key>BundleIsVersionChecked</key><false/><key>BundleOverwriteAction</key><string>update</string>
<key>RootRelativeBundlePath</key><string>Library/Audio/Plug-Ins/Components/GUTTA PRECISE CUT.component</string></dict>
<dict><key>BundleHasStrictIdentifier</key><true/><key>BundleIsRelocatable</key><false/>
<key>BundleIsVersionChecked</key><false/><key>BundleOverwriteAction</key><string>update</string>
<key>RootRelativeBundlePath</key><string>Library/Audio/Plug-Ins/VST3/GUTTA PRECISE CUT.vst3</string></dict>
</array></plist>
PLIST
  pkgbuild --ownership recommended --root "$STAGE/root" \
    --identifier "$PKGID" --version "$VERSION" \
    --install-location "/" --component-plist "$STAGE/components.plist" \
    --scripts "$PACKAGING/scripts" "$OUT"
  rm -rf "$STAGE"
  echo "PKG BUILT: $OUT"
  # Bom/Payload/PackageInfo gate (MIXTAPE missing-Bom lesson): a pkg
  # without Bom will not open in macOS Installer at all.
  if command -v xar >/dev/null 2>&1; then
    local TOC; TOC="$(xar -tf "$OUT")"
    echo "$TOC"
    for f in Bom Payload PackageInfo; do
      echo "$TOC" | grep -qx "$f" || { echo "FAILED: $OUT missing $f"; exit 1; }
    done
    echo "PKG TOC OK (Bom/Payload/PackageInfo): $OUT"
  fi
  pkgutil --payload-files "$OUT" | head -20
}

OWNER_PKG="$ARTEFACTS/AU/GUTTA PRECISE CUT Installer.pkg"
build_pkg "$ARTEFACTS" "com.dgutta912.guttaprecisecut.pkg" "$OWNER_PKG"

shasum -a 256 "$OWNER_PKG"
