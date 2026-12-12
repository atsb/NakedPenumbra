#!/usr/bin/env bash
# Builds a self-contained, portable Linux AppImage for NakedPenumbra.
#
# Usage:
#   bash cmake/BuildLinuxAppImage.sh [options]
#
# Options:
#   --bin-dir DIR      Directory containing the built PenumbraOverture binary (default: build/bin/Release)
#   --source-dir DIR   Repository root directory (default: script parent)
#   --appdir DIR       Staging AppDir path (default: build/PenumbraOverture.AppDir)
#   --output FILE      Output AppImage path (default: build/dist/PenumbraOverture-<arch>.AppImage)
#   --arch ARCH        Target architecture (default: $(uname -m))

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SOURCE_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
BIN_DIR="${SOURCE_DIR}/build/bin/Release"
APPDIR="${SOURCE_DIR}/build/PenumbraOverture.AppDir"
ARCH="$(uname -m)"
OUTPUT=""

while [ $# -gt 0 ]; do
    case "$1" in
        --bin-dir)    BIN_DIR="$2"; shift 2 ;;
        --source-dir) SOURCE_DIR="$2"; shift 2 ;;
        --appdir)     APPDIR="$2"; shift 2 ;;
        --output)     OUTPUT="$2"; shift 2 ;;
        --arch)       ARCH="$2"; shift 2 ;;
        *)
            echo "Unknown option: $1" >&2
            exit 1
            ;;
    esac
done

if [ -z "${OUTPUT}" ]; then
    OUTPUT="${SOURCE_DIR}/build/dist/PenumbraOverture-${ARCH}.AppImage"
fi

BINARY="${BIN_DIR}/PenumbraOverture"
if [ ! -x "${BINARY}" ]; then
    echo "Error: executable not found at '${BINARY}'" >&2
    exit 1
fi

CORE_SRC="${BIN_DIR}/core"
if [ ! -d "${CORE_SRC}" ]; then
    CORE_SRC="${SOURCE_DIR}/core"
fi
if [ ! -d "${CORE_SRC}" ]; then
    echo "Error: core/ shader assets directory not found" >&2
    exit 1
fi

echo "==> Staging AppDir at ${APPDIR}"
rm -rf "${APPDIR}"
mkdir -p \
    "${APPDIR}/usr/bin" \
    "${APPDIR}/usr/lib" \
    "${APPDIR}/usr/share/applications" \
    "${APPDIR}/usr/share/doc/penumbra" \
    "${APPDIR}/usr/share/icons/hicolor/256x256/apps" \
    "${APPDIR}/usr/share/penumbra"

cp -f "${BINARY}" "${APPDIR}/usr/bin/PenumbraOverture"
chmod +x "${APPDIR}/usr/bin/PenumbraOverture"

cp -R "${CORE_SRC}" "${APPDIR}/usr/share/penumbra/core"

# Include README / COPYING / LICENSE inside the AppImage.
for doc in README.md README COPYING COPYING.txt LICENSE LICENSE.md LICENSE.txt; do
    if [ -f "${SOURCE_DIR}/${doc}" ]; then
        cp -f "${SOURCE_DIR}/${doc}" "${APPDIR}/usr/share/doc/penumbra/${doc}"
    fi
done

# Desktop entry, icon, and AppRun entrypoint (strip CR in case checked out with CRLF).
tr -d '\r' < "${SOURCE_DIR}/packaging/linux/AppRun" > "${APPDIR}/AppRun"
chmod +x "${APPDIR}/AppRun"

tr -d '\r' < "${SOURCE_DIR}/packaging/linux/penumbra-overture.desktop" > "${APPDIR}/penumbra-overture.desktop"
cp -f "${APPDIR}/penumbra-overture.desktop" "${APPDIR}/usr/share/applications/penumbra-overture.desktop"

cp -f "${SOURCE_DIR}/packaging/linux/penumbra-overture.png" "${APPDIR}/penumbra-overture.png"
cp -f "${SOURCE_DIR}/packaging/linux/penumbra-overture.png" "${APPDIR}/usr/share/icons/hicolor/256x256/apps/penumbra-overture.png"
ln -sf "penumbra-overture.png" "${APPDIR}/.DirIcon"

# Core host libraries that MUST NOT be bundled (AppImage excludelist).
# Everything else (for example libGLU.so.1, which is missing on many modern distros)
# is copied into usr/lib/ so the AppImage stays portable across distributions.
is_excluded_lib() {
    local base="$1"
    case "${base}" in
        linux-vdso.so*|ld-linux*.so*|\
        libc.so*|libm.so*|libdl.so*|libpthread.so*|librt.so*|libresolv.so*|libnsl.so*|libnss_*.so*|libutil.so*|\
        libstdc++.so*|libgcc_s.so*|\
        libGL.so*|libGLX.so*|libGLdispatch.so*|libOpenGL.so*|libEGL.so*|libGLESv*.so*|libdrm*.so*|libgbm.so*|libvulkan.so*|\
        libX11*.so*|libxcb*.so*|libXau.so*|libXdmcp.so*|libXext.so*|libXfixes.so*|libXi.so*|libXrandr.so*|libXrender.so*|libXcursor.so*|libXinerama.so*|libXss.so*|libXtst.so*|libICE.so*|libSM.so*|\
        libwayland-*.so*|libxkbcommon*.so*|\
        libasound.so*|libpulse*.so*|libpipewire-*.so*|libjack*.so*|\
        libudev.so*|libdbus-1.so*|libsystemd.so*|libz.so*|libexpat.so*|libfontconfig.so*|libfreetype.so*|libuuid.so*|libgpg-error.so*|libgcrypt.so*|liblz4.so*|liblzma.so*|libzstd.so*|libcap.so*|libpcre*.so*|libffi.so*|libselinux.so*)
            return 0
            ;;
        *)
            return 1
            ;;
    esac
}

echo "==> Bundling portable non-core shared libraries"
declare -A SEEN_LIBS=()
QUEUE=("${APPDIR}/usr/bin/PenumbraOverture")

while [ ${#QUEUE[@]} -gt 0 ]; do
    CURRENT="${QUEUE[0]}"
    QUEUE=("${QUEUE[@]:1}")

    while IFS= read -r lib_path; do
        [ -n "${lib_path}" ] || continue
        [ -e "${lib_path}" ] || continue
        base="$(basename "${lib_path}")"
        if is_excluded_lib "${base}"; then
            continue
        fi
        if [ -n "${SEEN_LIBS[${base}]:-}" ]; then
            continue
        fi
        SEEN_LIBS["${base}"]=1
        real_lib="$(readlink -f "${lib_path}")"
        echo "  + Bundling ${base} (from ${real_lib})"
        cp -f "${real_lib}" "${APPDIR}/usr/lib/${base}"
        chmod u+w "${APPDIR}/usr/lib/${base}"
        QUEUE+=("${APPDIR}/usr/lib/${base}")
    done < <(ldd "${CURRENT}" 2>/dev/null | awk '/=> \// { print $3 } /^\t\// { print $1 }')
done

if command -v patchelf >/dev/null 2>&1; then
    patchelf --set-rpath '$ORIGIN/../lib' "${APPDIR}/usr/bin/PenumbraOverture"
    for bundled_so in "${APPDIR}/usr/lib/"*.so*; do
        [ -f "${bundled_so}" ] || continue
        patchelf --set-rpath '$ORIGIN' "${bundled_so}" || true
    done
fi

# Locate or download appimagetool.
APPIMAGETOOL="$(command -v appimagetool || true)"
if [ -z "${APPIMAGETOOL}" ]; then
    TOOLS_DIR="${SOURCE_DIR}/build/tools"
    mkdir -p "${TOOLS_DIR}"
    APPIMAGETOOL="${TOOLS_DIR}/appimagetool-${ARCH}.AppImage"
    if [ ! -x "${APPIMAGETOOL}" ]; then
        echo "==> Downloading appimagetool (${ARCH})"
        curl -fSL \
            "https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-${ARCH}.AppImage" \
            -o "${APPIMAGETOOL}"
        chmod +x "${APPIMAGETOOL}"
    fi
fi

mkdir -p "$(dirname "${OUTPUT}")"
rm -f "${OUTPUT}"

echo "==> Packaging ${OUTPUT}"
ARCH="${ARCH}" APPIMAGE_EXTRACT_AND_RUN=1 "${APPIMAGETOOL}" --no-appstream "${APPDIR}" "${OUTPUT}"
chmod +x "${OUTPUT}"

echo "==> Created $(ls -lh "${OUTPUT}")"
