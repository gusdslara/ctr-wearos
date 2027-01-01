# CTR Native for Wear OS

[![Latest release](https://img.shields.io/github/v/release/gusdslara/ctr-wearos?include_prereleases&label=download&sort=semver)](https://github.com/gusdslara/ctr-wearos/releases/latest)
[![CI](https://github.com/gusdslara/ctr-wearos/actions/workflows/ci.yml/badge.svg)](https://github.com/gusdslara/ctr-wearos/actions/workflows/ci.yml)
[![License: GPL-3.0](https://img.shields.io/github/license/gusdslara/ctr-wearos)](LICENSE)
![Platforms](https://img.shields.io/badge/platforms-Wear%20OS%20%7C%20Android%20%7C%20Windows%20%7C%20Linux-informational)

**This is a fork of [ctr-native-android](https://github.com/Simon358/ctr-native-android) by Simon358**, the Android port
of [CTR Native](https://github.com/CTR-tools/ctr-native) by the CTR-tools team, which comes from their
[CTR-ModSDK](https://github.com/CTR-tools/CTR-ModSDK) decompilation of **Crash Team Racing** (PS1, 1999). The
decompilation and the engine are theirs: for those, go to the originals. Our version adds:

- a **Wear OS front end**: steering by turning your wrist, and touch buttons around the bezel;
- **64-bit ARM** builds, next to the 32-bit ones that Galaxy Watches need;
- **disc transfer to the watch** by QR code, by the watch's own network, or from a phone companion app;
- `.cue`/`.bin`/`.chd` import with a check of the disc, on the watch, the phone and the desktop.

> **Bring your own disc.** We do not host, include, send or link to disc images or BIOS files. You need your own
> legally obtained copy of Crash Team Racing (NTSC-U). See [Legal](#legal).

**How the game runs:** native code on every platform. The game was decompiled to C and is compiled into each app; there
is no PS1 CPU emulator and nothing is translated on your device. The PlayStation's video, sound and disc functions are
reimplemented by the engine.

**What was tested:** this is a beta. The 64-bit ARM version was compared with the 32-bit one in automatic tests with
synthetic files and opened in emulators; it was **not tested with the real disc or on a physical device**.

<p align="center">
  <img src="watch_ctr_gyro_demo.png" alt="Crash Team Racing running on a Wear OS watch with gyroscope steering and the circular touch overlay" width="800">
</p>

## Download

Grab the files from the [latest release](https://github.com/gusdslara/ctr-wearos/releases/latest):

| File | Device |
| :--- | :--- |
| `ctr-wearos-<version>-watch.apk` | Wear OS watch (Wear OS 2+; 64-bit ARM, 32-bit ARM or x86) |
| `ctr-wearos-<version>-phone-companion.apk` | Optional phone app that sends your disc image to the watch over Bluetooth |
| `ctr-native-<version>-android-phone.apk` | Play on an Android phone or tablet (64-bit ARM, 32-bit ARM or x86) |
| `ctr-native-<version>-windows-x86.zip` | Windows 10/11 (32-bit build, runs on 64-bit Windows) |
| `ctr-native-<version>-linux-x86.tar.gz` | Linux x86_64 with 32-bit (i386) libraries |
| `SHA256SUMS` | Checksums: `sha256sum -c SHA256SUMS --ignore-missing` |

**macOS and iOS are not available.** The engine runs the decompiled PS1 code with 32-bit pointers.
The Android arm64 build has a way around that (*64-bit builds* in [docs/MEMORY_MODEL.md](docs/MEMORY_MODEL.md)), but it
needs memory below 2 GiB, which macOS and iOS do not give to programs.

## Install on a watch

1. Enable **Developer options → ADB debugging → Debug over Wi-Fi** on the watch.
2. Install the APK from a computer:
   ```bash
   adb connect <WATCH_IP>:<PORT>
   adb install ctr-wearos-<version>-watch.apk
   ```
   Or use a phone app that installs APKs on a watch (for example *Wear Installer* or *Bugjaeger*).
3. Optionally install `ctr-wearos-<version>-phone-companion.apk` on the paired phone.

If you installed an older build of this app (signed with a debug key), uninstall it once first:
`adb uninstall com.ctrnative.wear`. Releases are now signed with a permanent release key, so later updates
install over the top.

### Send your disc image to the watch

Open the app on the watch. On first launch it shows the transfer screen. It accepts `.bin` + `.cue`
(send both together), `.chd` (converted on the watch), or a raw-sector `.iso`/`.img`. Plain 2048-byte `.iso`
files are refused because they lack the XA audio sectors. No internet connection is needed.

| Route | How | Speed |
| :--- | :--- | :--- |
| **Wi-Fi** | Phone or PC on the same Wi-Fi as the watch (the router does not need internet): scan the QR code or type the address, then pick the files. | Fastest; use this for a full CD image |
| **Watch network** | No router: long-press the QR code (or tap it when there is no Wi-Fi). Scan QR 1 to join the watch's own network, tap, scan QR 2. Not every watch supports this. | Fast |
| **Bluetooth** | Phone companion app. It switches to Wi-Fi on its own when it can reach the watch. | Slow for a CD image (can take an hour); last resort |

The disc is checked (raw MODE2 sectors, boot file `SCUS_944.26`) and saved as `ctr-u.bin`. You can also push
it from a computer with [`./build-with-rom.sh --install SERIAL`](#build-with-your-own-rom-on-a-computer).

## Watch controls

- **Gyroscope steering**: rotate your wrist like a steering wheel. No on-screen joystick covers the small screen.
- **Bezel buttons**: `✕` bottom (accelerate), `□` left (brake/reverse), `○` right (use item),
  `△` top (camera), `L1`/`R1` upper corners (hop and power slide), D-pad chevrons for menus, and a
  centre `START` banner to pause.
- **Touch guarding**: pressing buttons never resets the steering angle.
- **Haptics**: short vibrations on power slides, items and pause.

## Android phone

Install `ctr-native-<version>-android-phone.apk` and open it. On first launch it asks for your disc image with
the system file picker: a raw `.bin`, a `.chd` (converted on the phone) or a `.cue` together with its `.bin`
(select both). It is checked (boot file `SCUS_944.26`) and kept only as `ctr-u.bin` in the app's storage; temporary
copies are deleted and no storage permission is needed. See [Android notes](README_ANDROID.md).

## Desktop (Windows / Linux)

Unpack the archive and run `ctr_native.exe` or `./ctr_native`. On first run, if no disc image is found, the game
asks for yours in a file dialog: a raw `.bin` (MODE2/2352), a `.cue` (its `.bin` next to it), a `.chd`, or a
raw-sector `.iso`/`.img`. Plain 2048-byte `.iso` files are refused because they lack the XA audio sectors. The disc is
checked (boot file `SCUS_944.26`) and copied or converted to `assets/ctr-u.bin` next to the executable (or, if that
folder is read-only, to the per-user data folder: `~/.local/share/gusdslara/ctr-native/assets/` on Linux,
`%APPDATA%\gusdslara\ctr-native\assets\` on Windows). The game streams from that copy, so it stays; your original
file is not touched and the temporary `ctr-u.bin.importing` is removed. You can also put the raw BIN there yourself
as `assets/ctr-u.bin` before the first run. On Linux the dialog needs `xdg-desktop-portal` or `zenity`. The Linux build needs
the 32-bit runtime libraries (on Debian/Ubuntu: `sudo dpkg --add-architecture i386` and install
`libc6:i386 libgl1:i386 libasound2:i386 libx11-6:i386`). The `README.txt` inside each archive has the details.

## Build with your own ROM on a computer

For a slow watch or phone: the computer does the disc check and conversion, and the device only receives the result.

1. Clone the repository and put your own disc image in its root folder: a raw `.bin`, a `.cue` with its `.bin`, a
   `.chd`, or a raw-sector `.iso`/`.img`.
   ```bash
   git clone --recursive https://github.com/gusdslara/ctr-wearos.git
   cd ctr-wearos
   ```
2. Run the script. It finds the image, checks it (raw 2352-byte sectors, boot file `SCUS_944.26`), writes the
   ready-to-play `personal/ctr-u.bin` and builds the APKs into `personal/`.
   ```bash
   ./build-with-rom.sh                       # phone and watch, every processor
   ./build-with-rom.sh --target watch --abi arm64-v8a      # or armeabi-v7a, x86
   ```
3. Install on the device and copy the prepared disc to it (get the serial from `adb devices`):
   ```bash
   ./build-with-rom.sh --target watch --install SERIAL
   ```

**What this does and does not do here.** The game's code is already compiled in every APK of this project, so there is
no code to translate or recompile from your ROM, neither on the computer nor on the device. What the script saves is
the disc work: a `.chd` is converted and checked on the computer, and the game opens straight away on the device. The
disc is about 600 MB, so it is **not** inside the APK; `--install` copies it next to the app. If you already have a raw
`.bin`, the public APK plus the normal import gives the same game.

Needs: `bash`, a C compiler, JDK 17 or 21, the Android SDK (platform 34, CMake 3.22.1, the two NDKs listed below, `python3`) and, for `--install`,
`adb`. The script lists whatever is missing. `--rom FILE` uses an image from another folder and `--disc-only` skips the
APKs. The personal APKs are signed with your local debug key unless `CTR_KEYSTORE_PROPERTIES` is set (see *Release
signing*), they never update themselves, and they cannot be installed over a copy signed with another key: uninstall
that one first. Everything in `personal/` is for your own use; do not publish it.

## Build from source

```bash
git clone --recursive https://github.com/gusdslara/ctr-wearos.git
cd ctr-wearos
```

| Target | Command | Output |
| :--- | :--- | :--- |
| Wear OS | `cd android && ./gradlew :wear:assembleDebug` | `android/wear/build/outputs/apk/debug/` |
| Phone companion | `cd android && ./gradlew :companion:assembleDebug` | `android/companion/build/outputs/apk/debug/` |
| Android phone | `cd android && ./gradlew :app:assembleDebug` | `android/app/build/outputs/apk/debug/` |
| Linux (i686) | `./build.sh && ./package-linux.sh` | `dist/*.tar.gz` |
| Windows (cross, from Linux) | `cmake -S . -B build-win32 -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-mingw-i686.cmake -DCMAKE_BUILD_TYPE=Release && cmake --build build-win32 && ./package-windows.sh` | `dist/*.zip` |
| Windows (native) | `build.bat` (MSYS2 MinGW32) or `build-msvc.bat` (Visual Studio x86) | `build*/` |

Android needs JDK 17 or 21, the Android SDK, NDK 27.2.12479018 and CMake 3.22.1. The arm64-v8a build also needs
`python3` and NDK 29.0.14206865: its clang compiles the game with 32-bit pointers on a 64-bit CPU
([docs/MEMORY_MODEL.md](docs/MEMORY_MODEL.md), *64-bit builds*). `-PctrAbis=armeabi-v7a,x86` builds without it. Linux needs `gcc-multilib` and the
32-bit X11/GL/ALSA development packages.

**Release signing.** `assembleRelease` signs the APKs when `CTR_KEYSTORE_PROPERTIES` points to a properties
file (`storeFile`, `storePassword`, `keyAlias`, `keyPassword`) or when `CTR_KEYSTORE_FILE`,
`CTR_KEYSTORE_PASSWORD`, `CTR_KEY_ALIAS` and `CTR_KEY_PASSWORD` are set; otherwise it produces unsigned APKs.
The watch app and the phone companion share the package name `com.ctrnative.wear` and must be signed with the
same key, or the Wear OS Data Layer will not connect them.

**Auto-update.** Each APK carries the `gl-updater` module (`android/gl-updater`, a copy of `apps-hub/android/gl-updater`),
which checks `apps.gustavolara.pro` on launch and hourly and installs newer release builds. Publish a signed release with
`../apps-hub/publish.py android ctr-wearos-wear <watch.apk> --channel wearos`,
`../apps-hub/publish.py android ctr-wearos-companion <companion.apk> --channel android` and
`../apps-hub/publish.py android ctr-wearos <phone.apk> --channel android`.

**Releases.** Pushing a `v*` tag runs [`.github/workflows/release.yml`](.github/workflows/release.yml), which
builds the desktop packages, attaches them to the GitHub Release and regenerates `SHA256SUMS`. Run
`./pre-release-audit.sh <previous-tag>` before tagging.

**No game data gate.** No release file may contain game data. The workflow runs
[`scripts/check-no-game-data.sh`](scripts/check-no-game-data.sh) on every package before uploading it and fails on
any `.bin/.cue/.chd/.iso/.img/.BIG/.XA/.STR/.HWL` entry or `SCUS_*` file (the only exception is the Kotlin
`DebugProbesKt.bin` at the root of an APK). Run it on the APKs you sign locally before uploading them:
`scripts/check-no-game-data.sh dist/*.apk dist/*.zip dist/*.tar.gz` (`pre-release-audit.sh` also runs it on `dist/`).

More: [Android notes](README_ANDROID.md), [memory model](docs/MEMORY_MODEL.md),
[data sections](docs/DATA_SECTIONS.md), [overlays](docs/OVERLAYS.md), [replays](docs/REPLAYS.md).

## Credits

- **Naughty Dog** and **Sony Computer Entertainment** for the original game (1999).
- The [CTR-ModSDK](https://github.com/CTR-tools/CTR-ModSDK) team (CTR-tools) for the decompilation that this
  port is built on.
- [CTR Native](https://github.com/CTR-tools/ctr-native) (CTR-tools) for the native PC engine, and
  [Simon358/ctr-native-android](https://github.com/Simon358/ctr-native-android) for the Android port this
  fork started from.
- [SDL3](https://github.com/libsdl-org/SDL) (zlib), [PsyCross](https://github.com/OpenDriver2/PsyCross) (MIT),
  [PSn00bSDK](https://github.com/Lameguy64/PSn00bSDK) headers (MPL-2.0) and
  [libchdr](https://github.com/rtissera/libchdr) (BSD-3-Clause). See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
- Wear OS port, watch input stack and disc transfer: [gusdslara](https://github.com/gusdslara).

## Legal

This is an unofficial fan project. It is **not affiliated with, endorsed by or sponsored by** Sony Interactive
Entertainment, Activision or Naughty Dog. *Crash Team Racing*, *Crash Bandicoot* and *PlayStation* are
trademarks of their respective owners.

The binaries contain code compiled from a community decompilation of the game's executable, but **no game
assets**: no disc image, textures, models, audio or video. To play you need your own legally obtained copy of
Crash Team Racing (NTSC-U) and a disc image you made from it. Do not ask for, or share, game files here.

The source code is released under the [GNU GPL v3](LICENSE); third-party components keep their own licenses.
