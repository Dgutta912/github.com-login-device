#!/bin/bash
set -euo pipefail
BUILD="${1:-build}"
VST3=$(find "$BUILD" -name "GUTTA SLICER.vst3" | head -1)
test -n "$VST3"
test "$(find "$BUILD" -name "*.vst3" | wc -l | tr -d ' ')" = "1"
test "$(find "$BUILD" -name "*.component" | wc -l | tr -d ' ')" = "0"
ROOT=$(mktemp -d); SCRIPTS=$(mktemp -d)
mkdir -p "$ROOT/Library/Audio/Plug-Ins/VST3"
cp -R "$VST3" "$ROOT/Library/Audio/Plug-Ins/VST3/"
cp installer/postinstall "$SCRIPTS/postinstall"; chmod +x "$SCRIPTS/postinstall"
codesign --force --deep --sign - "$ROOT/Library/Audio/Plug-Ins/VST3/GUTTA SLICER.vst3"
codesign --verify --deep --strict "$ROOT/Library/Audio/Plug-Ins/VST3/GUTTA SLICER.vst3"
pkgbuild --root "$ROOT" --scripts "$SCRIPTS" --identifier com.dgutta912.slicer \
  --version 1.0.18 --install-location / "installer/GUTTA SLICER v1.0.18 Installer.pkg"
SIZE=$(stat -f%z "installer/GUTTA SLICER v1.0.18 Installer.pkg"); echo "pkg bytes=$SIZE"; test "$SIZE" -lt 104857600
ls -lh "installer/GUTTA SLICER v1.0.18 Installer.pkg"
