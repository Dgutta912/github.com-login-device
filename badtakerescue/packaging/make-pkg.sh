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
STAGE_MB=$(du -sm "$STAGE/root" | cut -f1)
echo "Stage size: ${STAGE_MB}MB (law: under 100MB)"
[ "$STAGE_MB" -lt 100 ] || { echo "FAILED: stage ${STAGE_MB}MB >= 100MB"; exit 1; }
# Non-relocatable + upgrade for EVERY bundle: 'update' let the
# installer skip/relocate the AU when a same-version copy was
# found elsewhere (flaky missing-AU installs). Upgrade always
# installs AU+VST3 at the payload paths; preinstall wipes old.
pkgbuild --analyze --root "$STAGE/root" "$STAGE/component.plist"
python3 - "$STAGE/component.plist" <<'PY'
import plistlib, sys
p = sys.argv[1]
with open(p, 'rb') as f:
    data = plistlib.load(f)
for b in data:
    b['BundleIsRelocatable'] = False
    b['BundleOverwriteAction'] = 'upgrade'
with open(p, 'wb') as f:
    plistlib.dump(data, f)
print(data)
PY
pkgbuild --root "$STAGE/root" --component-plist "$STAGE/component.plist" \
  --identifier com.GuttaMusic.GuttaBadTakeRescue \
  --version "$VERSION" --install-location / \
  --scripts "$PACKAGING/scripts" "$OUT"
ls -lh "$OUT"
