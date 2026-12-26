# Decoder bench tests

Use Python 3.11 or newer. Run from the repository root. Each experiment saves
a UTC timestamped folder under `testing/results/` with `result.json` and raw
evidence. Results are ignored by Git and may contain local addresses and
firmware bytes. A failed check exits nonzero.

## Offline

Run all offline tests, including the firmware unit tests, without a probe or GDB.

```sh
(cd testing && python3 -m unittest discover -s tests -v)
```

The firmware unit tests (`tests/test_firmware_unit.py`) compile the decoder's `core0.c` and `core1.c` for
this PC with the SDK stubs and C tests in `firmware/unit_tests/`, using address
and undefined-behavior checks. They need GCC or Clang. Only the CV sector
is simulated in flash. Real timing and multicore behavior are not covered.

## Wireless probe

Disconnect the track and motor. Use a stationary, separately powered target
and close other debug clients. The check briefly halts each core and can
disrupt timing. It requires `arm-none-eabi-gdb` and the [ESP32-S2 Black Magic](probe/README.md)
probe. Set the address in `config/instruments.toml` or supply `--host`.

```sh
python3 testing/run.py probe-check --bench
```

The runner records the probe version, scans SWD, attaches to targets 1 and
2 in turn, checks the RP2040 chip ID, samples PC and SP, checks the flash
boot word and vector table for agreement and detaches. It expects a Pico SDK
image with vectors at 0x10000100. A pass establishes debug access only.

With probe firmware 9447ee9 and Black Magic 1cdc914 the flash CS override
can remain forced high after attach. When detected the runner restores
automatic CS and flushes the XIP cache. These are peripheral register writes.
No programming, rescue attach or motion commands are issued. If the link
fails, keep the bench disconnected from track and motor until you can
confirm the debugger has detached or power cycle the target.

## Deploy

Build first with [testing/firmware/build.sh](firmware/README.md). Use the
same bench conditions as the probe check.

```sh
python3 testing/run.py deploy --bench --board <Legacy|USB>
```

The runner takes the build from `build/decoder/<board>`. It can't detect which
board is connected. It refuses a build made for the other board or one whose
`.bin` differs from `MANIFEST`. It attaches to core 0, runs the chip check,
then prepares the chip for the probe's boot ROM flash routines:

- disables the watchdog
- masks all NVIC interrupts and stops SysTick
- forces core 1 off as `multicore_reset_core1()` does

It loads the ELF and reads the programmed range twice through the uncached
XIP alias. Both reads must equal the `.bin`. It then releases core 1, clears
watchdog scratch 4 and triggers a watchdog reboot across all blocks except
the oscillators. It detaches immediately. Two later sessions check the boot
words against the image and record one PC per core without judging it. The
result folder keeps the deployed files and every GDB log.

To recover from an interrupted load, run the same command again. This worked
from the boot ROM after a failed erase.

### Known probe limits

- Attaching to one core can crash the other while it runs from flash. Black
  Magic briefly disables flash execution on every attach to read the flash
  parameters. A fault or a PC of `0xfffffffe` seen over SWD may come from the
  probe. Use UART telemetry to judge a running decoder.
- If the GDB server stops answering, reboot the probe with
  `curl -X POST -d '{}' http://<probe>/api/v1/system/reboot`.

The live check and deploy have been exercised on Legacy and USB hardware. Powered
experiments and the other instruments are still planned.
