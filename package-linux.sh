#!/usr/bin/env bash
# Package the current Linux x86 build for release.

set -euo pipefail

VERSION="${1:-$(tr -d '[:space:]' < VERSION)}"
BUILD_DIR="${BUILD_DIR:-build}"
DIST_DIR="${DIST_DIR:-dist}"
PACKAGE_NAME="ctr-native-${VERSION}-linux-x86"
PACKAGE_DIR="${DIST_DIR}/${PACKAGE_NAME}"
BINARY_PATH="${BUILD_DIR}/ctr_native"

if [[ ! -x "${BINARY_PATH}" ]]; then
    echo "ERROR: missing executable: ${BINARY_PATH}" >&2
    echo "Run ./build.sh first." >&2
    exit 1
fi

rm -rf "${PACKAGE_DIR}"
mkdir -p "${PACKAGE_DIR}/assets"

cp "${BINARY_PATH}" "${PACKAGE_DIR}/"
# SDL3 is built as a shared library; the executable has RPATH=$ORIGIN.
cp -P "${BUILD_DIR}"/libSDL3.so* "${PACKAGE_DIR}/"
strip --strip-debug "${PACKAGE_DIR}/ctr_native" "${PACKAGE_DIR}"/libSDL3.so.*.* || true
cp LICENSE "${PACKAGE_DIR}/"
cp THIRD_PARTY_NOTICES.md "${PACKAGE_DIR}/"

cat >"${PACKAGE_DIR}/README.txt" <<EOF
CTR Native Linux x86 ${VERSION} build

Game data is NOT included. You need your own legally obtained
Crash Team Racing (NTSC-U, SCUS-94426) disc image.

Setup:
- Run:

./ctr_native

- On first run, if no disc image is found, the game asks for it in a file
  dialog. Pick a raw .bin (MODE2/2352), a .cue (its .bin must sit next to it),
  a .chd, or a raw-sector .iso/.img. The file is checked (boot file
  SCUS_944.26), then copied or converted to assets/ctr-u.bin next to the
  executable (or, when that folder is read-only, to
  ~/.local/share/gusdslara/ctr-native/assets/ctr-u.bin). Your original file
  is not changed; the copy is what the game streams from.
  The file dialog needs xdg-desktop-portal or zenity.

- Or place the image yourself before running:

assets/
  ctr-u.bin

The disc image must be the common single-track raw PSX BIN layout:
MODE2/2352 sectors, with the data track starting at byte 0.
A cooked 2048-byte ISO does not preserve the XA/STR sector data needed for
audio and video playback.

Extracted asset override:

Extracted files are optional and mostly useful for development, modding, and
debugging. If present, they override files from ctr-u.bin.

assets/
  BIGFILE.BIG
  SOUNDS/KART.HWL
  TEST.STR
  XA/
    ENG.XNF
    ENG/EXTRA/S00.XA ... S05.XA
    ENG/GAME/S00.XA ... S20.XA
    MUSIC/S00.XA ... S01.XA

XA files must preserve CD-XA sector data. Use 2336-byte Mode2/Form2 sector data
or 2352-byte raw sectors. 2048-byte cooked XA extractions are not suitable.

Linux requirements:
- x86_64 Linux capable of running 32-bit/i386 binaries
- 32-bit glibc runtime
- 32-bit OpenGL/Mesa or vendor OpenGL driver
- OpenGL 3.3 capable GPU/driver
- 32-bit X11 or Wayland runtime libraries
- 32-bit ALSA/PulseAudio/PipeWire runtime libraries

If the game does not launch, run it from a terminal and include:
- distro/version
- GPU/driver
- terminal output
- output of: ldd ./ctr_native
EOF

chmod +x "${PACKAGE_DIR}/ctr_native"

(
    cd "${DIST_DIR}"
    tar -czf "${PACKAGE_NAME}.tar.gz" "${PACKAGE_NAME}"
    sha256sum "${PACKAGE_NAME}.tar.gz" >"${PACKAGE_NAME}.tar.gz.sha256"
)

echo "Wrote ${DIST_DIR}/${PACKAGE_NAME}.tar.gz"
echo "Wrote ${DIST_DIR}/${PACKAGE_NAME}.tar.gz.sha256"
