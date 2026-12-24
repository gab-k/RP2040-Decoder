# Decoder firmware build

From the repository root, run

```sh
./testing/firmware/build.sh
```

This builds the Legacy and USB variants in Release under `build/decoder/`.
Give another output directory as the only argument. It never connects to a
probe or a board. On first use it downloads about 140 MiB and needs network
access. Later runs reuse everything under `build/`.

## Pinned inputs

- [Arm GNU Toolchain 13.3.Rel1](https://developer.arm.com/downloads/-/arm-gnu-toolchain-downloads)
  for Linux x86_64, checked against Arm's published SHA-256. This matches
  `toolchainVersion` in [CMakeLists.txt](../../Software/CMakeLists.txt).
  Distribution packages are not used. Arch's GCC 16 has no newlib.
- [pico-sdk 2.1.0](https://github.com/raspberrypi/pico-sdk/tree/95ea6acad131124694cda1c162c52cd30e0aece0)
  without submodules. USB stdio is disabled and TinyUSB is unused. CMake
  warns that it is missing.
- [picotool 2.1.0](https://github.com/raspberrypi/picotool/tree/df21059f7ca6f1babc7f1f3b92122cacffc85951),
  built once without USB support with the host compiler. The SDK otherwise
  fetches picotool's `develop` branch into every build. Only UF2 conversion
  uses it.

The script needs Git, CMake, Ninja, curl and a host C++ compiler. It refuses
a modified SDK or picotool checkout.

## Outputs and checks

Each variant directory holds `RP2040-Decoder.bin`, `.elf`, `.uf2` and the
map file. Configure and build logs sit beside them. `MANIFEST` records the
decoder source commit (with `-dirty` for uncommitted `Software/` changes),
the pinned revisions, the compiler version and SHA-256 hashes.

After each build the script checks that `CV_ARRAY_FLASH` points to
0x107ff000, the final 4 KiB sector of the 8 MiB flash. The existing
post-build step checks that the program stays below that sector.

Repeated builds, including from another directory, gave identical `.bin`
and `.uf2` files. The `.elf` files differ between directories because their
debug information records the build path. Compare the `.bin`.

At `ac21805` the hashes were

| Variant | `RP2040-Decoder.bin` SHA-256 | Text |
|---|---|---|
| Legacy | `226d68a315f56334bf96d8d8aaff6381cf489108c39edf88297e7208c3273e0f` | 22456 B |
| USB | `76f62386ff8a685a6b585a157f9ecf5d705a86e067a26a370a8f2d9c3dde0cf2` | 22496 B |

CI still clones the latest pico-sdk and uses Debug. See
[build_sw.yml](../../.github/workflows/build_sw.yml).
