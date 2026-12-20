#!/usr/bin/env bash
# GUTTA MIXTAPE v1.0.4 one-box Mac installer.
# Usage: make-pkg.sh [build-dir] [output-dir]
set -euo pipefail
VERSION="1.0.4"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SRC_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
BUILD_DIR="${1:-${SRC_DIR}/build}"
OUT_DIR="${2:-${SRC_DIR}/dist}"
COMPONENT="$(find "${BUILD_DIR}" -name "GUTTA MIXTAPE.component" -type d | head -n 1)"
VST3="$(find "${BUILD_DIR}" -name "GUTTA MIXTAPE.vst3" -type d | head -n 1)"
[ -n "${COMPONENT}" ] && [ -n "${VST3}" ] || { echo "ERROR: AU/VST3 not found under ${BUILD_DIR}" >&2; exit 1; }
echo "AU: ${COMPONENT}"
echo "VST3: ${VST3}"
STAGE="$(mktemp -d)"; SCRIPTS="$(mktemp -d)"
trap 'rm -rf "${STAGE}" "${SCRIPTS}"' EXIT
mkdir -p "${STAGE}/Library/Audio/Plug-Ins/Components" \
         "${STAGE}/Library/Audio/Plug-Ins/VST3" \
         "${STAGE}/Library/Application Support/DGUTTA912/GUTTA MIXTAPE"
cp -R "${COMPONENT}" "${STAGE}/Library/Audio/Plug-Ins/Components/"
cp -R "${VST3}" "${STAGE}/Library/Audio/Plug-Ins/VST3/"
cp "${SRC_DIR}/MIXTAPE-MANUAL.md" "${STAGE}/Library/Application Support/DGUTTA912/GUTTA MIXTAPE/"
xattr -dr com.apple.quarantine "${STAGE}" 2>/dev/null || true
cp "${SCRIPT_DIR}/scripts/preinstall" "${SCRIPT_DIR}/scripts/postinstall" "${SCRIPTS}/"
chmod 755 "${SCRIPTS}/preinstall" "${SCRIPTS}/postinstall"
ls -l "${SCRIPTS}"
mkdir -p "${OUT_DIR}"
PKG="${OUT_DIR}/GUTTA MIXTAPE Installer.pkg"
rm -f "${PKG}"
pkgbuild --root "${STAGE}" --scripts "${SCRIPTS}" \
  --identifier "com.dgutta912.mixtape" --version "${VERSION}" \
  --install-location "/" "${PKG}"
echo "Built: ${PKG}"
# Artifact transport: the existing workflow uploads only the
# AU/VST3 bundles, so ride the finished pkg inside VST3
# Resources. The pkg payload above was staged BEFORE this
# copy, so the installed plugin never contains the pkg.
mkdir -p "${VST3}/Contents/Resources"
cp "${PKG}" "${VST3}/Contents/Resources/GUTTA-MIXTAPE-Installer.pkg"
