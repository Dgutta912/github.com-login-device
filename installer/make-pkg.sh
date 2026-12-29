#!/bin/bash
# NO_TOUCH: Rule 1 NO REPAINTING. Rule 2 NO PAINTING ALLOWED. Rule 3 DO NOT PAINT MY SHIT.
# Do not touch anything Gutta sent. Wire the functions only. Blueprint only, nothing else.
# Touching, painting and drawing are purge unless strictly required by the blueprint.
# Connect functions only.
set -euo pipefail
BUILD="${1:-build}"
VERSION="1.0.19"
VST3=$(find "$BUILD" -name "GUTTA SLICER.vst3" | head -1)
test -n "$VST3"
# Exactly 1 VST3 only, no AU/VST2/AAX anywhere in the build.
test "$(find "$BUILD" -name "*.vst3" | wc -l | tr -d ' ')" = "1"
test "$(find "$BUILD" -name "*.component" | wc -l | tr -d ' ')" = "0"
test "$(find "$BUILD" -name "*.vst" | wc -l | tr -d ' ')" = "0"
test "$(find "$BUILD" -name "*.aaxplugin" | wc -l | tr -d ' ')" = "0"
ROOT=$(mktemp -d); SCRIPTS=$(mktemp -d)
mkdir -p "$ROOT/Library/Audio/Plug-Ins/VST3"
cp -R "$VST3" "$ROOT/Library/Audio/Plug-Ins/VST3/"
# preinstall wipes old copies, postinstall keeps exactly the new one.
cp installer/preinstall "$SCRIPTS/preinstall"; chmod +x "$SCRIPTS/preinstall"
cp installer/postinstall "$SCRIPTS/postinstall"; chmod +x "$SCRIPTS/postinstall"
codesign --force --deep --sign - "$ROOT/Library/Audio/Plug-Ins/VST3/GUTTA SLICER.vst3"
codesign --verify --deep --strict "$ROOT/Library/Audio/Plug-Ins/VST3/GUTTA SLICER.vst3"
pkgbuild --root "$ROOT" --scripts "$SCRIPTS" --identifier com.dgutta912.slicer \
  --version "$VERSION" --install-location / "installer/GUTTA SLICER v$VERSION Installer.pkg"
SIZE=$(stat -f%z "installer/GUTTA SLICER v$VERSION Installer.pkg"); echo "pkg bytes=$SIZE"; test "$SIZE" -lt 104857600
ls -lh "installer/GUTTA SLICER v$VERSION Installer.pkg"
# DO NOT TOUCH
