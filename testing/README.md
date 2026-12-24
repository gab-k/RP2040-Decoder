# Decoder bench tests

Use Python 3.11 or newer. Run from the repository root. Each experiment saves
a UTC timestamped folder under `testing/results/` with `result.json` and raw
evidence. Results are ignored by Git and may contain local addresses and
firmware bytes. A failed check exits nonzero.

## Offline

Run the host tests without a probe or GDB.

```sh
(cd testing && python3 -m unittest discover -s tests -v)
```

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

The live check has been exercised on Legacy hardware. Powered experiments
and the other instruments are still planned.
