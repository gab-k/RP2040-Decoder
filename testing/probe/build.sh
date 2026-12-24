#!/usr/bin/env bash
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
build=$(cd "$here/../.." && pwd)/build
revision=9447ee92605c7373d93fe710f6f7e5cc37a7862d
core_revision=1cdc9147dfb614596a9a2f10801921d51583383c
work="$build/probe"
src="$work/source"
core="$src/components/blackmagic/blackmagic-fw"

if [[ -z "${IDF_PATH:-}" && -f "$build/probe-env.sh" ]]; then
    source "$build/probe-env.sh"
fi
if [[ -z "${IDF_PATH:-}" ]] || ! command -v idf.py >/dev/null ||
   [[ $(git -C "$IDF_PATH" rev-parse HEAD) != e499576efdb086551abe309a72899302f82077b7 ]]; then
    echo "Activate ESP-IDF v4.4.8 as described in testing/probe/README.md" >&2
    exit 1
fi
export IDF_COMPONENT_MANAGER=0 IDF_TARGET=esp32s2
mkdir -p "$work"
if [[ ! -d "$src/.git" ]]; then
    git init -q "$src"
    git -C "$src" remote add origin https://github.com/flipperdevices/blackmagic-esp32-s2.git
fi
if ! git -C "$src" rev-parse --verify HEAD >/dev/null 2>&1; then
    git -C "$src" fetch --depth 1 origin "$revision"
    git -C "$src" checkout --detach "$revision"
fi
[[ $(git -C "$src" rev-parse HEAD) == "$revision" ]] || { echo "Unexpected probe revision" >&2; exit 1; }
# TinyUSB's nested board SDKs are unnecessary for ESP-IDF.
git -C "$src" submodule update --init --depth 1 --jobs 4
git -C "$core" submodule update --init --depth 1 libopencm3
[[ $(git -C "$core" rev-parse HEAD) == "$core_revision" ]] || { echo "Unexpected Black Magic revision" >&2; exit 1; }

apply_patch_once() {
    if ! git -C "$1" apply --reverse --check "$2" 2>/dev/null; then
        git -C "$1" apply "$2"
    fi
}
apply_patch_once "$core" "$here/patches/0001-rp2040-chip-select.patch"
apply_patch_once "$src" "$here/patches/0002-esp32-s2-solo-u.patch"

cd "$src/components/svelte-portal"
export npm_config_cache="$build/npm-cache"
npm ci --ignore-scripts --no-audit --no-fund
npm run build
cd "$src"
cp sdkconfig "$work/sdkconfig"
idf.py -B "$work/out" -D "SDKCONFIG=$work/sdkconfig" build
