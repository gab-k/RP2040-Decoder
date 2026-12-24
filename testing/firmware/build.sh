#!/usr/bin/env bash
# Build both decoder variants with a pinned Pico SDK and Arm toolchain.
# Usage: testing/firmware/build.sh [output directory]   (default build/decoder)
set -euo pipefail

repo=$(cd "$(dirname "$0")/../.." && pwd)
build="$repo/build"
out=$(realpath -m "${1:-$build/decoder}")
sdk_revision=95ea6acad131124694cda1c162c52cd30e0aece0  # pico-sdk 2.1.0
toolchain_name=arm-gnu-toolchain-13.3.rel1-x86_64-arm-none-eabi
toolchain_sha256=95c011cee430e64dd6087c75c800f04b9c49832cc1000127a92a97f9c8d83af4
toolchain_url=https://developer.arm.com/-/media/Files/downloads/gnu/13.3.rel1/binrel/$toolchain_name.tar.xz
toolchain="$build/toolchain/$toolchain_name"
sdk="$build/pico-sdk"
picotool_revision=df21059f7ca6f1babc7f1f3b92122cacffc85951  # picotool 2.1.0
picotool="$build/picotool"

[[ $(uname -sm) == "Linux x86_64" ]] || { echo "Only Linux x86_64 is supported" >&2; exit 1; }
for tool in git cmake ninja curl sha256sum; do
    command -v "$tool" >/dev/null || { echo "Missing $tool" >&2; exit 1; }
done

if [[ ! -x "$toolchain/bin/arm-none-eabi-gcc" ]]; then
    mkdir -p "$build/toolchain"
    archive="$build/toolchain/$toolchain_name.tar.xz"
    [[ -f "$archive" ]] || curl -fsSL --retry 3 -o "$archive.part" "$toolchain_url"
    [[ -f "$archive.part" ]] && mv "$archive.part" "$archive"
    echo "$toolchain_sha256  $archive" | sha256sum -c --quiet
    tar -xJf "$archive" -C "$build/toolchain"
fi

fetch() {  # fetch <directory> <repository> <commit>
    if [[ ! -d "$1/.git" ]]; then
        git init -q "$1"
        git -C "$1" remote add origin "$2"
    fi
    if [[ $(git -C "$1" rev-parse --verify -q HEAD) != "$3" ]]; then
        git -C "$1" fetch -q --depth 1 origin "$3"
        git -C "$1" checkout -q --detach "$3"
    fi
    [[ -z $(git -C "$1" status --porcelain) ]] || { echo "Local changes in $1" >&2; exit 1; }
}

fetch "$sdk" https://github.com/raspberrypi/pico-sdk.git "$sdk_revision"
fetch "$picotool/source" https://github.com/raspberrypi/picotool.git "$picotool_revision"

# The SDK would otherwise fetch picotool's develop branch into each build.
# Only UF2 conversion uses it. USB support is not needed.
if [[ ! -f "$picotool/install/picotool/picotoolConfig.cmake" ]]; then
    cmake -S "$picotool/source" -B "$picotool/build" -G Ninja -Wno-dev \
        -DCMAKE_BUILD_TYPE=Release -DPICO_SDK_PATH="$sdk" -DPICOTOOL_NO_LIBUSB=1 \
        -DCMAKE_INSTALL_PREFIX="$picotool/install" -DPICOTOOL_FLAT_INSTALL=1 >"$picotool/build.log"
    cmake --build "$picotool/build" --target install >>"$picotool/build.log"
fi

gcc="$toolchain/bin/arm-none-eabi-gcc"
mkdir -p "$out"
for board in Legacy USB; do
    dir="$out/$board"
    cmake -S "$repo/Software" -B "$dir" -G Ninja -Wno-dev \
        -DCMAKE_BUILD_TYPE=Release \
        -DPICO_BOARD="RP2040-Decoder-board-$board" \
        -DPICO_SDK_PATH="$sdk" \
        -DPICO_TOOLCHAIN_PATH="$toolchain/bin" \
        -Dpicotool_DIR="$picotool/install/picotool" >"$out/$board-configure.log"
    cmake --build "$dir" >"$out/$board-build.log"
    # CVs live in the final 4 KiB sector of the 8 MiB flash.
    elf="$dir/RP2040-Decoder.elf"
    address=$("$toolchain/bin/arm-none-eabi-nm" "$elf" | awk '$3 == "CV_ARRAY_FLASH" {print $1}')
    pointer=$("$toolchain/bin/arm-none-eabi-objdump" -s --start-address=0x$address \
        --stop-address=$((0x$address + 4)) "$elf" | awk 'NF > 1 && $1 ~ /^[0-9a-f]+$/ {print $2; exit}')
    [[ $pointer == 00f07f10 ]] || { echo "$board: CV pointer is $pointer, expected 0x107ff000" >&2; exit 1; }
done

{
    echo "source $(git -C "$repo" rev-parse HEAD)$(git -C "$repo" diff --quiet HEAD -- Software || echo -dirty)"
    echo "pico-sdk $sdk_revision"
    echo "picotool $picotool_revision"
    echo "toolchain $("$gcc" --version | head -1)"
    for board in Legacy USB; do
        (cd "$out/$board" && sha256sum RP2040-Decoder.bin RP2040-Decoder.elf RP2040-Decoder.uf2 |
            sed "s|  |  $board/|")
    done
} >"$out/MANIFEST"
cat "$out/MANIFEST"
