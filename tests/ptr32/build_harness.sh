#!/usr/bin/env bash
# build_harness.sh NDK OUT_DIR: static, headless builds of the game that run on a Linux x86_64 PC:
#   game-i686     the 32-bit reference: the sources as they are, as in the 32-bit APKs. Linked with glibc,
#                 because 32-bit bionic does not run where pid_max is above 65535. Needs gcc-multilib, or
#                 CTR_M32_ROOT = folder with libc6-dev-i386 and lib32gcc-13-dev unpacked (dpkg -x)
#   game-x86_64   32-bit pointers on a 64-bit CPU (tools/ptr32), checked
#   game-aarch64  the same for arm64 (needs qemu-aarch64 to run), checked
set -euo pipefail
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
NDK="$1"; OUT="$2"; shift 2
WANT="${*:-i686 x86_64 aarch64}"
CLANG="$(echo "$NDK"/toolchains/llvm/prebuilt/*/bin/clang)"
mkdir -p "$OUT"
DEFS=(-DCTR_NATIVE -DBUILD=926 -DCTR_INTERNAL '-DCTR_NATIVE_VERSION="harness"' '-DCTR_NATIVE_BUILD_ID="harness"' -w)
SDL=(-I"$REPO/externals/SDL/include")
for arch in $WANT; do
    api=21
    target="$arch-linux-android$api"
    work="$OUT/work-$arch"
    mkdir -p "$work"
    common=(--target="$target" -O2 -g1 -I"$REPO/include" "${SDL[@]}" -w)
    if [[ $arch == i686 ]]; then
        m32="${CTR_M32_ROOT:-}"
        mkdir -p "$work/include"
        cp "$NDK"/toolchains/llvm/prebuilt/*/sysroot/usr/include/jni.h "$work/include/"
        common=(--target=i686-linux-gnu --sysroot=/ -isystem /usr/include/x86_64-linux-gnu -isystem "$m32/usr/include/x86_64-linux-gnu"
                -D__ANDROID__ -D_GNU_SOURCE -msse2 -O2 -g1 -I"$work/include" -I"$REPO/tests/ptr32/fake_android" -I"$REPO/include" "${SDL[@]}" -w)
        "$CLANG" "${common[@]}" -fno-strict-aliasing -I"$REPO" "${DEFS[@]}" -c "$REPO/tests/ptr32/harness_game.c" -o "$work/game.o"
        "$CLANG" "${common[@]}" -c "$REPO/tests/ptr32/fake_sdl.c" -o "$work/fake_sdl.o"
        lib="$m32/usr/lib32"
        gcc="$(dirname "$(find "$m32/usr/lib/gcc/x86_64-linux-gnu" -path '*/32/crtbeginT.o' | sort -V | tail -1)")"
        "$(dirname "$CLANG")/ld.lld" -m elf_i386 -static -o "$OUT/game-$arch" "$lib/crt1.o" "$lib/crti.o" "$gcc/crtbeginT.o" \
            "$work/game.o" "$work/fake_sdl.o" -L"$lib" -L"$gcc" --start-group -lm -lc -lgcc -lgcc_eh --end-group "$gcc/crtend.o" "$lib/crtn.o"
        continue
    else
        python3 "$REPO/tools/ptr32/ptr32_cc.py" --clang "$CLANG" --target "$target" --src "$REPO" --work "$work" \
            --main "$REPO/tests/ptr32/harness_game.c" --checked --out "$work/game.o" -- "${SDL[@]}" "${DEFS[@]}"
        "$CLANG" "${common[@]}" -c "$REPO/platform/native_lowmem.c" -o "$work/lowmem.o"
        "$CLANG" "${common[@]}" -c "$REPO/platform/native_ptr32.c" -o "$work/ptr32.o"
    fi
    "$CLANG" "${common[@]}" -c "$REPO/tests/ptr32/fake_sdl.c" -o "$work/fake_sdl.o"
    "$CLANG" --target="$target" -static "$work/game.o" "$work/fake_sdl.o" "$work/lowmem.o" "$work/ptr32.o" -lm -o "$OUT/game-$arch"
done
