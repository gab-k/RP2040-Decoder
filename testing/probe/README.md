# ESP32-S2-SOLO-U wireless probe

From the decoder repository root, run

```sh
./testing/probe/build.sh
```

This builds the probe only. It never opens a serial port or flashes either board.
The application is `build/probe/out/blackmagic.bin`. ESP-IDF also generates
the bootloader, partition table and `flash_args` in that directory.

## Environment

Use Git, Node.js with npm, and an activated ESP-IDF v4.4.8 Git checkout
with the ESP32-S2 tools installed. The script checks the SDK commit.
On the original bench it can also source the existing local
`build/probe-env.sh` if IDF_PATH is unset. That file is optional.

For a separate SDK installation on Linux, use a Python 3.11 environment
with CMake 3.x and Ninja. From a directory outside this repository run

```sh
git clone --branch v4.4.8 --recursive https://github.com/espressif/esp-idf.git
cd esp-idf
./install.sh esp32s2
source export.sh
```

Return to the decoder repository in the same shell. The tested bench uses
Python 3.11, CMake 3.31 and the ESP-IDF Xtensa GCC 8.4 toolchain.

## Source and configuration

The script checks out [Flipper's ESP32-S2 firmware](https://github.com/flipperdevices/blackmagic-esp32-s2/tree/9447ee92605c7373d93fe710f6f7e5cc37a7862d)
and its required submodules under `build/probe/source`. It applies two
patches and rebuilds the portal using the upstream npm lockfile. The
decoder repository has no probe submodule. Keep changes in the patches.
When changing patches, move the generated `build/probe` directory aside
for a clean build. Repeated builds with unchanged patches reuse the checkout.

- **0001** patches [Black Magic's RP2040 driver](https://github.com/flipperdevices/blackmagic/blob/1cdc9147dfb614596a9a2f10801921d51583383c/src/target/rp.c).
  Flash discovery forces QSPI chip-select high. Restore automatic control
  after configuring XIP on every attach, including when the controller
  is already initialized and the driver skips the cache flush.
- **0002** adapts the upstream sdkconfig and application for 4 MiB DIO
  flash at 40 MHz without PSRAM. UART0 carries logs at 115200 baud.
  The target bridge uses UART1 at 230400 baud on GPIO15 (TX) and GPIO16
  (RX). The UART and WebSocket buffers use 8 KiB and 4 KiB respectively.
  SWCLK remains on GPIO1 and SWDIO on GPIO2.

## Hardware acceptance after installation

With the motor and track disconnected, run the [bench check](../README.md)
twice against an already running RP2040. Inspect each run's `result.json`.
Both targets should show matching valid flash words and
`"cs_restored": false`. A passing check with `true` means the GDB
workaround still intervened. Check `gdb.log` for the expected probe build
(`1cdc914-dirty` on this bench, where the patch causes the dirty suffix).
