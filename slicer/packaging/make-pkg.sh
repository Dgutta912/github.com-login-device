#!/usr/bin/env bash
# GUTTA SLICER v1.0.11 — build the one-box Mac installer (.pkg).
# Usage: packaging/make-pkg.sh [build-dir] [output-dir]
# Expects a finished CMake build containing "GUTTA SLICER.component" and
# "GUTTA SLICER.vst3". Produces dist/GUTTA-SLICER-1.0.11.pkg
set -euo pipefail

VERSION="1.0.11"
IDENTIFIER="com.dgutta912.guttaslicer"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SLICER_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
BUILD_DIR="${1:-${SLICER_DIR}/build}"
OUT_DIR="${2:-${SLICER_DIR}/dist}"

COMPONENT="$(find "${BUILD_DIR}" -name "GUTTA SLICER.component" -type d | head -n 1)"
VST3="$(find "${BUILD_DIR}" -name "GUTTA SLICER.vst3" -type d | head -n 1)"

if [ -z "${COMPONENT}" ] || [ -z "${VST3}" ]; then
    echo "ERROR: could not find GUTTA SLICER .component and .vst3 under ${BUILD_DIR}" >&2
    exit 1
fi

echo "AU:   ${COMPONENT}"
echo "VST3: ${VST3}"

STAGE="$(mktemp -d)"
trap 'rm -rf "${STAGE}"' EXIT

mkdir -p "${STAGE}/Library/Audio/Plug-Ins/Components"
mkdir -p "${STAGE}/Library/Audio/Plug-Ins/VST3"
mkdir -p "${STAGE}/Library/Application Support/DGUTTA912/GUTTA SLICER"

cp -R "${COMPONENT}" "${STAGE}/Library/Audio/Plug-Ins/Components/"
cp -R "${VST3}" "${STAGE}/Library/Audio/Plug-Ins/VST3/"

if [ -f "${SLICER_DIR}/GUTTA-SLICER-MANUAL.md" ]; then
    cp "${SLICER_DIR}/GUTTA-SLICER-MANUAL.md" \
       "${STAGE}/Library/Application Support/DGUTTA912/GUTTA SLICER/"
fi

# No quarantine flags ride inside the package.
xattr -dr com.apple.quarantine "${STAGE}" 2>/dev/null || true

mkdir -p "${OUT_DIR}"
PKG="${OUT_DIR}/GUTTA SLICER Installer.pkg"
rm -f "${PKG}"

# INSTALLER FIX v1.0.4: v1.0.3 pkg shipped preinstall/postinstall mode 0644
# (connector push strips +x, old workflow never chmods), so macOS Installer
# failed running them. Stage scripts fresh and force executable here,
# inside make-pkg itself, so no workflow step is needed.
SCRIPTS_STAGE="$(mktemp -d)"
trap 'rm -rf "${STAGE}" "${SCRIPTS_STAGE}"' EXIT
cp "${SCRIPT_DIR}/scripts/preinstall" "${SCRIPT_DIR}/scripts/postinstall" "${SCRIPTS_STAGE}/"
chmod 755 "${SCRIPTS_STAGE}/preinstall" "${SCRIPTS_STAGE}/postinstall"
ls -l "${SCRIPTS_STAGE}"

pkgbuild \
    --root "${STAGE}" \
    --scripts "${SCRIPTS_STAGE}" \
    --identifier "${IDENTIFIER}" \
    --version "${VERSION}" \
    --install-location "/" \
    "${PKG}"

echo "Built: ${PKG}"
