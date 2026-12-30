#!/usr/bin/env bash
# Prepares your own Crash Team Racing disc and the APKs on a computer.
# See "Build with your own ROM on a computer" in README.md.

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OUT="$ROOT/personal"
WORK="$OUT/.work"
DISC_OUT="$OUT/ctr-u.bin"
ALL_ABIS="arm64-v8a armeabi-v7a x86"
# The arm64 build also compiles the game with the clang of a newer NDK (tools/ptr32).
NDK64_VERSION="$(sed -n 's/^set(CTR_PTR32_NDK_VERSION "\(.*\)").*/\1/p' "$ROOT/cmake/ptr32.cmake")"
NDK_VERSION="$(sed -n "s/^ *ndkVersion *= *'\(.*\)'.*/\1/p" "$ROOT/android/native.gradle")"
CMAKE_VERSION="3.22.1"

usage() {
    cat <<EOF
usage: ./build-with-rom.sh [--target phone|watch|all] [--abi ${ALL_ABIS// /|}|all]
                           [--rom FILE] [--install SERIAL] [--disc-only]

Put your own Crash Team Racing (NTSC-U, SCUS-94426) disc image in this folder first:
a raw .bin, a .cue with its .bin, a .chd, or a raw-sector .iso/.img.

  --target   which app to build (default: all)
  --abi      which processor to build for (default: all)
  --rom      use this disc image instead of looking for one here
  --install  install on this device (adb serial) and copy the prepared disc to it
  --disc-only  only check and prepare the disc, build nothing

Result: personal/ctr-u.bin (the prepared disc) and personal/*-personal.apk. Do not publish them.
EOF
}

die() { echo "ERROR: $*" >&2; exit 1; }
say() { echo "== $*"; }

TARGET=all; ABI=all; ROM=""; SERIAL=""; DISC_ONLY=0
while [[ $# -gt 0 ]]; do
    case "$1" in
        --target|--abi|--rom|--install)
            [[ $# -ge 2 && -n "$2" ]] || die "$1 needs a value"
            case "$1" in
                --target) TARGET="$2" ;;
                --abi) ABI="$2" ;;
                --rom) ROM="$2" ;;
                --install) SERIAL="$2" ;;
            esac
            shift 2 ;;
        --disc-only) DISC_ONLY=1; shift ;;
        -h|--help) usage; exit 0 ;;
        *) usage >&2; die "unknown option: $1" ;;
    esac
done

case "$TARGET" in phone|watch|all) ;; *) die "--target must be phone, watch or all" ;; esac
if [[ "$ABI" != all && " $ALL_ABIS " != *" $ABI "* ]]; then
    die "--abi must be one of: $ALL_ABIS all"
fi

# --- 1. The disc -----------------------------------------------------------------------------

lower() { printf '%s' "$1" | tr '[:upper:]' '[:lower:]'; }

find_rom() {
    local f track base
    local images=() cues=() rest=()
    while IFS= read -r -d '' f; do
        case "$(lower "$f")" in
            *.cue) cues+=("$f") ;;
            *) images+=("$f") ;;
        esac
    done < <(find "$ROOT" -maxdepth 1 \( -type f -o -type l \) \
        \( -iname '*.bin' -o -iname '*.cue' -o -iname '*.chd' -o -iname '*.iso' -o -iname '*.img' \) -print0 | sort -z)

    # A .cue and the .bin next to it are one disc.
    for f in ${images[@]+"${images[@]}"}; do
        base="$(lower "$(basename "$f")")"
        for track in ${cues[@]+"${cues[@]}"}; do
            if grep -iF -- "$(basename "$f")" "$track" >/dev/null 2>&1; then base=""; fi
        done
        [[ -n "$base" ]] && rest+=("$f")
    done
    rest+=(${cues[@]+"${cues[@]}"})

    if [[ ${#rest[@]} -eq 0 ]]; then
        die "no disc image found. Put your own Crash Team Racing (NTSC-U) .bin, .cue + .bin, .chd or raw .iso in
  $ROOT
and run ./build-with-rom.sh again (or pass --rom FILE)."
    fi
    if [[ ${#rest[@]} -gt 1 ]]; then
        printf '  %s\n' "${rest[@]##*/}" >&2
        die "more than one disc image here (listed above). Keep only one, or choose with --rom FILE."
    fi
    ROM="${rest[0]}"
}

if [[ -z "$ROM" ]]; then find_rom; fi
[[ -f "$ROM" ]] || die "disc image not found: $ROM"
ROM="$(cd "$(dirname "$ROM")" && pwd)/$(basename "$ROM")"

# --- 2. What this computer needs ---------------------------------------------------------------

SDK="${ANDROID_HOME:-${ANDROID_SDK_ROOT:-}}"
if [[ -z "$SDK" && -f "$ROOT/android/local.properties" ]]; then
    SDK="$(sed -n 's/^sdk\.dir=//p' "$ROOT/android/local.properties")"
fi
if [[ -z "$SDK" ]]; then
    for d in "$HOME/Android/Sdk" "$HOME/Library/Android/sdk"; do [[ -d "$d" ]] && SDK="$d" && break; done
fi

missing=()
[[ -f "$ROOT/externals/SDL/CMakeLists.txt" && -f "$ROOT/externals/libchdr/CMakeLists.txt" ]] || missing+=("the bundled libraries: run  git submodule update --init --recursive")
CC_BIN="$(command -v "${CC:-cc}" || command -v gcc || command -v clang || true)"
[[ -n "$CC_BIN" ]] || missing+=("a C compiler (Debian/Ubuntu: sudo apt install build-essential)")
CMAKE="$(command -v cmake || true)"
if [[ -z "$CMAKE" && -x "$SDK/cmake/$CMAKE_VERSION/bin/cmake" ]]; then CMAKE="$SDK/cmake/$CMAKE_VERSION/bin/cmake"; fi
[[ -n "$CMAKE" ]] || missing+=("CMake (sdkmanager \"cmake;$CMAKE_VERSION\")")
if [[ $DISC_ONLY -eq 0 ]]; then
    if [[ -n "${JAVA_HOME:-}" ]]; then JAVA="$JAVA_HOME/bin/java"; else JAVA="$(command -v java || true)"; fi
    java_major=""
    if [[ -n "$JAVA" && -x "$JAVA" ]]; then
        java_major="$("$JAVA" -version 2>&1 | sed -n 's/.*version "\([0-9]*\).*/\1/p' | head -1)"
    fi
    [[ "$java_major" == 17 || "$java_major" == 21 ]] || missing+=("JDK 17 or 21 (found: ${java_major:-none}); set JAVA_HOME")
    if [[ -z "$SDK" || ! -d "$SDK" ]]; then
        missing+=("the Android SDK; set ANDROID_HOME")
    else
        [[ -d "$SDK/platforms/android-34" ]] || missing+=("Android platform 34 (sdkmanager \"platforms;android-34\")")
        [[ -d "$SDK/ndk/$NDK_VERSION" ]] || missing+=("NDK $NDK_VERSION (sdkmanager \"ndk;$NDK_VERSION\")")
        if [[ "$ABI" == all || "$ABI" == arm64-v8a ]]; then
            [[ -d "$SDK/ndk/$NDK64_VERSION" ]] || missing+=("NDK $NDK64_VERSION, for arm64-v8a (sdkmanager \"ndk;$NDK64_VERSION\")")
            command -v python3 > /dev/null || missing+=("python3, for arm64-v8a")
        fi
        [[ -d "$SDK/cmake/$CMAKE_VERSION" ]] || missing+=("CMake $CMAKE_VERSION (sdkmanager \"cmake;$CMAKE_VERSION\")")
    fi
fi
ADB=""
if [[ -n "$SERIAL" ]]; then
    ADB="$(command -v adb || true)"
    if [[ -z "$ADB" && -x "$SDK/platform-tools/adb" ]]; then ADB="$SDK/platform-tools/adb"; fi
    [[ -n "$ADB" ]] || missing+=("adb (sdkmanager \"platform-tools\")")
fi
if [[ ${#missing[@]} -gt 0 ]]; then
    printf '  - %s\n' "${missing[@]}" >&2
    die "this computer is missing what is listed above."
fi
if [[ -n "$SERIAL" ]]; then
    [[ "$("$ADB" -s "$SERIAL" get-state 2>/dev/null || true)" == device ]] || die "device $SERIAL is not connected (see: adb devices)"
fi

# --- 3. Check and prepare the disc --------------------------------------------------------------

mkdir -p "$WORK"
TOOL="$WORK/disc-prepare/ctr_disc_prepare"
(
    export CC="$CC_BIN"
    gen=()
    if ! command -v make >/dev/null && [[ -x "$SDK/cmake/$CMAKE_VERSION/bin/ninja" ]]; then
        gen=(-G Ninja "-DCMAKE_MAKE_PROGRAM=$SDK/cmake/$CMAKE_VERSION/bin/ninja")
    fi
    "$CMAKE" -S "$ROOT/tools/disc-prepare" -B "$WORK/disc-prepare" ${gen[@]+"${gen[@]}"} &&
        "$CMAKE" --build "$WORK/disc-prepare" -j 4
) >"$WORK/disc-prepare.log" 2>&1 || { tail -20 "$WORK/disc-prepare.log" >&2; die "could not build the disc tool (log: $WORK/disc-prepare.log)"; }

SOURCE="$ROM"
if [[ "$(lower "$ROM")" == *.cue ]]; then
    track="$("$TOOL" track "$ROM")" || die "$(basename "$ROM") was refused (reason above)."
    SOURCE="$(dirname "$ROM")/$track"
    if [[ ! -f "$SOURCE" ]]; then
        SOURCE="$(find "$(dirname "$ROM")" -maxdepth 1 -iname "$track" -print 2>/dev/null | head -1)"
    fi
    [[ -n "$SOURCE" && -f "$SOURCE" ]] || die "$(basename "$ROM") needs \"$track\" next to it."
fi

say "Disc: $(basename "$SOURCE")"
stamp="$SOURCE $(wc -c <"$SOURCE" | tr -d ' ') $(date -r "$SOURCE" +%s)"
if [[ -f "$DISC_OUT" && "$(cat "$WORK/disc.stamp" 2>/dev/null || true)" == "$stamp" ]] && "$TOOL" check "$DISC_OUT" 2>/dev/null; then
    say "Already prepared: personal/ctr-u.bin"
else
    rm -f "$WORK/disc.stamp"
    "$TOOL" convert "$SOURCE" "$DISC_OUT" || die "$(basename "$SOURCE") was refused (reason above)."
    printf '%s\n' "$stamp" >"$WORK/disc.stamp"
    say "Prepared: personal/ctr-u.bin"
fi
[[ $DISC_ONLY -eq 1 && -z "$SERIAL" ]] && exit 0

# --- 4. The APKs --------------------------------------------------------------------------------

VERSION="$(tr -d '[:space:]' <"$ROOT/VERSION")"
suffix=""
[[ "$ABI" != all ]] && suffix="-$ABI"
apk_path() { echo "$OUT/ctr-native-$VERSION-$1$suffix-personal.apk"; }

if [[ $DISC_ONLY -eq 0 ]]; then
    tasks=(); kinds=()
    [[ "$TARGET" != watch ]] && { tasks+=(":app:assembleRelease"); kinds+=(phone); }
    [[ "$TARGET" != phone ]] && { tasks+=(":wear:assembleRelease"); kinds+=(watch); }
    props=(-PctrPersonal=true)
    [[ "$ABI" != all ]] && props+=("-PctrAbis=$ABI")
    say "Building: ${kinds[*]} ($ABI). The first build takes several minutes."
    (cd "$ROOT/android" && ANDROID_HOME="$SDK" ./gradlew --console=plain "${tasks[@]}" "${props[@]}") >"$WORK/gradle.log" 2>&1 ||
        { grep -E 'error:|FAILURE|What went wrong|^> ' "$WORK/gradle.log" | tail -20 >&2; die "the build failed (log: $WORK/gradle.log)"; }
    for kind in "${kinds[@]}"; do
        module=app; [[ "$kind" == watch ]] && module=wear
        built="$ROOT/android/$module/build/outputs/apk/release/$module-release.apk"
        [[ -f "$built" ]] || die "Gradle did not write $built"
        cp "$built" "$(apk_path "$kind")"
        say "Built: personal/$(basename "$(apk_path "$kind")")"
    done
fi

# --- 5. Install ---------------------------------------------------------------------------------

if [[ -z "$SERIAL" ]]; then
    say "Done. To install: ./build-with-rom.sh --install SERIAL (serials: adb devices)"
    exit 0
fi

device_kind=phone; pkg=com.ctrnative; launcher=com.ctrnative.CTRNativeLauncherActivity
if "$ADB" -s "$SERIAL" shell getprop ro.build.characteristics | grep -qw watch; then
    device_kind=watch; pkg=com.ctrnative.wear; launcher=com.ctrnative.WearCTRActivity
fi
[[ "$TARGET" == all || "$TARGET" == "$device_kind" ]] || die "$SERIAL is a $device_kind, but --target is $TARGET"

if [[ $DISC_ONLY -eq 0 ]]; then
    say "Installing on $SERIAL ($device_kind)"
    if ! result="$("$ADB" -s "$SERIAL" install -r "$(apk_path "$device_kind")" 2>&1)"; then
        echo "$result" >&2
        case "$result" in
            *UPDATE_INCOMPATIBLE*|*signatures*)
                die "another build of the game is installed, signed with a different key. Uninstall it yourself first
(this deletes its saves and disc):  adb -s $SERIAL uninstall $pkg" ;;
            *NO_MATCHING_ABIS*) die "this device cannot run --abi $ABI" ;;
            *) die "adb install failed" ;;
        esac
    fi
fi

say "Copying the disc to $SERIAL"
remote="/sdcard/Android/data/$pkg/files/assets"
sh_dev() { "$ADB" -s "$SERIAL" shell "$1" | tr -d '\r'; }
size="$(wc -c <"$DISC_OUT" | tr -d ' ')"
if [[ "$(sh_dev "stat -c %s $remote/ctr-u.bin 2>/dev/null")" == "$size" &&
      "$(sh_dev "md5sum $remote/ctr-u.bin" | cut -d' ' -f1)" == "$( (md5sum "$DISC_OUT" 2>/dev/null || md5 -r "$DISC_OUT") | cut -d' ' -f1)" ]]; then
    say "The device already has this disc"
else
    sh_dev "mkdir -p $remote && rm -f $remote/ctr-u.bin.part" >/dev/null
    "$ADB" -s "$SERIAL" push "$DISC_OUT" "$remote/ctr-u.bin.part"
    # Folders created over adb belong to the shell user: open them up or the app cannot read its own disc
    # (Android 11+). Android/data itself stays closed to other apps.
    sh_dev "mv $remote/ctr-u.bin.part $remote/ctr-u.bin; chmod 666 $remote/ctr-u.bin; for d in $remote ${remote%/*} ${remote%/files/*}; do chmod 2777 \$d 2>/dev/null; done; true" >/dev/null
    [[ "$(sh_dev "stat -c %s $remote/ctr-u.bin 2>/dev/null")" == "$size" ]] || die "the disc did not arrive whole on $SERIAL"
fi

say "Done. Open the game on the device (or: adb -s $SERIAL shell am start -n $pkg/$launcher)"
