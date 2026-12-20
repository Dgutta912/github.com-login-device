#!/usr/bin/env bash
# GUTTA SLICER v1.0.13 — build the one-box Mac installer (.pkg).
# Usage: packaging/make-pkg.sh [build-dir] [output-dir] [model-file]
# Payload paths (exact):
#   /Library/Audio/Plug-Ins/Components/GUTTA SLICER.component   (AU)
#   /Library/Audio/Plug-Ins/VST3/GUTTA SLICER.vst3              (VST3)
#   /Library/Application Support/DGUTTA912/GUTTA SLICER/ggml-base-q5_1.bin
#     (shared word model, installed once, used by both formats)
#   /Library/Application Support/DGUTTA912/GUTTA SLICER/GUTTA-SLICER-MANUAL.md
#   /Library/Application Support/DGUTTA912/GUTTA SLICER/THIRD-PARTY-LICENSES.md
set -euo pipefail

VERSION="1.0.13"
IDENTIFIER="com.dgutta912.guttaslicer"
MODEL_NAME="ggml-base-q5_1.bin"
MODEL_SHA256="422f1ae452ade6f30a004d7e5c6a43195e4433bc370bf23fac9cc591f01a8898"
MODEL_BYTES="59707625"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SLICER_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
BUILD_DIR="${1:-${SLICER_DIR}/build}"
OUT_DIR="${2:-${SLICER_DIR}/dist}"
MODEL_SRC="${3:-}"

COMPONENT="$(find "${BUILD_DIR}" -name "GUTTA SLICER.component" -type d | head -n 1)"
VST3="$(find "${BUILD_DIR}" -name "GUTTA SLICER.vst3" -type d | head -n 1)"

if [ -z "${COMPONENT}" ] || [ -z "${VST3}" ]; then
    echo "ERROR: could not find GUTTA SLICER .component and .vst3 under ${BUILD_DIR}" >&2
    exit 1
fi

# Find the shared model: explicit arg, CMake marker, build tree, source tree.
if [ -z "${MODEL_SRC}" ] && [ -f "${BUILD_DIR}/slicer-model-path.txt" ]; then
    MODEL_SRC="$(head -n 1 "${BUILD_DIR}/slicer-model-path.txt")"
fi
if [ -z "${MODEL_SRC}" ] || [ ! -f "${MODEL_SRC}" ]; then
    MODEL_SRC="$(find "${BUILD_DIR}" -name "${MODEL_NAME}" -type f | head -n 1)"
fi
if [ -z "${MODEL_SRC}" ] || [ ! -f "${MODEL_SRC}" ]; then
    MODEL_SRC="${SLICER_DIR}/model/${MODEL_NAME}"
fi
if [ ! -f "${MODEL_SRC}" ]; then
    echo "ERROR: word model ${MODEL_NAME} not found (build must download it first)" >&2
    exit 1
fi
MODEL_SIZE="$(stat -f%z "${MODEL_SRC}" 2>/dev/null || stat -c%s "${MODEL_SRC}")"
if [ "${MODEL_SIZE}" != "${MODEL_BYTES}" ]; then
    echo "ERROR: model size ${MODEL_SIZE} != ${MODEL_BYTES}" >&2
    exit 1
fi
MODEL_ACTUAL_SHA="$(shasum -a 256 "${MODEL_SRC}" | awk '{print $1}')"
if [ "${MODEL_ACTUAL_SHA}" != "${MODEL_SHA256}" ]; then
    echo "ERROR: model sha256 ${MODEL_ACTUAL_SHA} != ${MODEL_SHA256}" >&2
    exit 1
fi

echo "AU:    ${COMPONENT}"
echo "VST3:  ${VST3}"
echo "MODEL: ${MODEL_SRC} (${MODEL_SIZE} bytes, sha256 OK)"

STAGE="$(mktemp -d)"
SCRIPTS_STAGE="$(mktemp -d)"
trap 'rm -rf "${STAGE}" "${SCRIPTS_STAGE}"' EXIT

mkdir -p "${STAGE}/Library/Audio/Plug-Ins/Components"
mkdir -p "${STAGE}/Library/Audio/Plug-Ins/VST3"
mkdir -p "${STAGE}/Library/Application Support/DGUTTA912/GUTTA SLICER"

cp -R "${COMPONENT}" "${STAGE}/Library/Audio/Plug-Ins/Components/"
cp -R "${VST3}" "${STAGE}/Library/Audio/Plug-Ins/VST3/"
cp "${MODEL_SRC}" "${STAGE}/Library/Application Support/DGUTTA912/GUTTA SLICER/${MODEL_NAME}"

for doc in GUTTA-SLICER-MANUAL.md THIRD-PARTY-LICENSES.md; do
    if [ -f "${SLICER_DIR}/${doc}" ]; then
        cp "${SLICER_DIR}/${doc}" \
           "${STAGE}/Library/Application Support/DGUTTA912/GUTTA SLICER/"
    else
        echo "ERROR: ${doc} missing from ${SLICER_DIR}" >&2
        exit 1
    fi
done

# No quarantine flags ride inside the package.
xattr -dr com.apple.quarantine "${STAGE}" 2>/dev/null || true

mkdir -p "${OUT_DIR}"
PKG="${OUT_DIR}/GUTTA SLICER Installer.pkg"
rm -f "${PKG}"

# Stage scripts fresh and force executable here, inside make-pkg
# itself, so no workflow step is needed (v1.0.4 installer fix).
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

echo "Built: ${PKG} ($(stat -f%z "${PKG}" 2>/dev/null || stat -c%s "${PKG}") bytes)"
