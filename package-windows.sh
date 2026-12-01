#!/usr/bin/env bash
# Package the 32-bit Windows build (MinGW cross build or MSYS2) into a zip.
set -euo pipefail

VERSION="${1:-$(tr -d '[:space:]' < VERSION)}"
BUILD_DIR="${BUILD_DIR:-build-win32}"
DIST_DIR="${DIST_DIR:-dist}"
PACKAGE_NAME="ctr-native-${VERSION}-windows-x86"
PACKAGE_DIR="${DIST_DIR}/${PACKAGE_NAME}"

EXE="$(find "${BUILD_DIR}" -maxdepth 2 -name ctr_native.exe | head -n1)"
DLL="$(find "${BUILD_DIR}" -name SDL3.dll | head -n1)"
if [[ -z "${EXE}" || -z "${DLL}" ]]; then
    echo "ERROR: ctr_native.exe or SDL3.dll not found under ${BUILD_DIR}" >&2
    exit 1
fi

rm -rf "${PACKAGE_DIR}" "${DIST_DIR}/${PACKAGE_NAME}.zip"
mkdir -p "${PACKAGE_DIR}/assets"
cp "${EXE}" "${DLL}" LICENSE THIRD_PARTY_NOTICES.md "${PACKAGE_DIR}/"
# Drop debug info (the build uses -g everywhere).
i686-w64-mingw32-strip --strip-debug "${PACKAGE_DIR}/ctr_native.exe" "${PACKAGE_DIR}/SDL3.dll" || true
# MinGW runtime DLLs, when the toolchain links them dynamically.
for dll in libwinpthread-1.dll libgcc_s_dw2-1.dll libstdc++-6.dll; do
    src="$(i686-w64-mingw32-gcc -print-file-name="${dll}" 2>/dev/null || true)"
    if [[ -f "${src}" ]] && i686-w64-mingw32-objdump -p "${EXE}" | grep -qi "${dll}"; then
        cp "${src}" "${PACKAGE_DIR}/"
    fi
done

cat >"${PACKAGE_DIR}/README.txt" <<TXT
CTR Native ${VERSION} - Windows x86 (32-bit, runs on 64-bit Windows)

Game data is NOT included. You need your own legally obtained
Crash Team Racing (NTSC-U, SCUS-94426) disc image.

1. Run ctr_native.exe
2. On first run it asks for your disc image in a file dialog. Pick a raw
   .bin (MODE2/2352), a .cue (its .bin must sit next to it), a .chd, or a
   raw-sector .iso/.img. It is checked (boot file SCUS_944.26), then copied
   or converted to assets\\ctr-u.bin next to ctr_native.exe (or, when that
   folder is read-only, to %APPDATA%\\gusdslara\\ctr-native\\assets).
   Your original file is not changed.

Or place a raw single-track BIN (MODE2/2352) yourself at
assets\\ctr-u.bin (next to ctr_native.exe) before running.

A cooked 2048-byte ISO does not work (it lacks the XA audio/video sectors).
TXT

(cd "${DIST_DIR}" && zip -qr "${PACKAGE_NAME}.zip" "${PACKAGE_NAME}")
echo "Wrote ${DIST_DIR}/${PACKAGE_NAME}.zip"
