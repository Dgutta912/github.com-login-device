#!/bin/bash
set -euo pipefail
BUILD="${1:-build}"
test "$(find "$BUILD" -name '*.vst3' | wc -l | tr -d ' ')" = "1"
test "$(find "$BUILD" -name '*.component' | wc -l | tr -d ' ')" = "0"
test "$(find "$BUILD" -name '*.aaxplugin' | wc -l | tr -d ' ')" = "0"
VST3=$(find "$BUILD" -name "MASTER AI.vst3" | head -1); test -n "$VST3"
ROOT=$(mktemp -d); SCRIPTS=$(mktemp -d)
mkdir -p "$ROOT/Library/Audio/Plug-Ins/VST3"
cp -R "$VST3" "$ROOT/Library/Audio/Plug-Ins/VST3/"
cp installer/preinstall "$SCRIPTS/preinstall"
cp installer/postinstall "$SCRIPTS/postinstall"
chmod +x "$SCRIPTS/preinstall" "$SCRIPTS/postinstall"
codesign --force --deep --sign - "$ROOT/Library/Audio/Plug-Ins/VST3/MASTER AI.vst3"
codesign --verify --deep --strict "$ROOT/Library/Audio/Plug-Ins/VST3/MASTER AI.vst3"
OUT="installer/MASTER_AI_v3.8.0_Installer.pkg"
pkgbuild --root "$ROOT" --scripts "$SCRIPTS" --identifier com.dgutta912.masterai.native --version 3.8.0 --install-location / "$OUT"
SIZE=$(stat -f%z "$OUT"); echo "pkg bytes=$SIZE"; test "$SIZE" -lt 104857600
ls -lh "$OUT"
