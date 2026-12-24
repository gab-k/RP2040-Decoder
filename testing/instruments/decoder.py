"""RP2040-specific commands for the stationary decoder bench."""

# Check the chip on the attached core. Flipper Black Magic 1cdc914 can leave
# QSPI CS forced high after SFDP discovery. Restore automatic CS only in that
# state, then flush stale XIP data. Leaves inaccessible memory readable.
PREPARE = r"""
define prepare
  set mem inaccessible-by-default off
  # RP2040 SYSINFO CHIP_ID, ignoring the silicon revision.
  if (*(unsigned int*)0x40000000 & 0x0fffffff) != 0x2927
    detach
    quit 1
  end
  set $cs = *(unsigned int*)0x4001800c
  if $cs == 0x300
    set {unsigned int}0x4001800c = 0
    set {unsigned int}0x14000004 = 1
    x/wx 0x14000004
  end
end
"""

INSPECT = PREPARE + r"""
define inspect
  attach $arg0
  prepare
  set mem inaccessible-by-default on
  set $boot = *(unsigned int*)0x10000000
  set $stack = *(unsigned int*)0x10000100
  set $entry = *(unsigned int*)0x10000104
  printf "RP2040 %u %#x %#x %#x %#x %#x %#x\n", $arg0, $pc, $sp, $cs, $boot, $stack, $entry
  detach
  printf "DETACHED %u\n", $arg0
end
"""


def inspect(first=1):
    """Inspect both cores, starting with target `first` (1 is core 0).

    Black Magic exits XIP for flash discovery on every attach. The core that
    is not attached can fault if it executes from flash at that moment. PC
    samples from a running decoder are therefore not evidence of its health.
    """
    return INSPECT + "".join(f"inspect {n}\n" for n in (first, 3 - first))


# Uncached, non-allocating XIP alias: reads bypass and leave the XIP cache.
XIP_NOCACHE_NOALLOC = 0x13000000
PSM_FRCE_OFF = 0x40010004
PSM_WDSEL = 0x40010008
WATCHDOG_CTRL = 0x40058000
WATCHDOG_SCRATCH4 = 0x4005801c
NVIC_ICER = 0xe000e180
NVIC_ICPR = 0xe000e280
SYST_CSR = 0xe000e010


def deploy(elf, length, chunk, passes=2):
    """Load an ELF through core 0 with core 1 held off, read it back, then reboot.

    Core 1 is forced off as multicore_reset_core1() does, so it cannot execute
    from flash during programming. The reboot matches watchdog_reboot() with
    scratch4 cleared so the boot ROM starts the flash image normally.
    """
    lines = [PREPARE, "attach 1", "prepare",
             # The probe runs boot ROM flash routines on core 0. In a running
             # decoder its watchdog would reset the chip and its interrupt
             # handlers, which live in flash, would execute during the erase.
             f"set {{unsigned int}}{WATCHDOG_CTRL:#x} = *(unsigned int*){WATCHDOG_CTRL:#x} & ~0x40000000",
             f"set {{unsigned int}}{NVIC_ICER:#x} = 0xffffffff",
             f"set {{unsigned int}}{NVIC_ICPR:#x} = 0xffffffff",
             f"set {{unsigned int}}{SYST_CSR:#x} = 0",
             f"set {{unsigned int}}{PSM_FRCE_OFF:#x} = *(unsigned int*){PSM_FRCE_OFF:#x} | 0x10000",
             f"file {elf}", "load"]
    for n in range(1, passes + 1):
        for offset in range(0, length, chunk):
            start = XIP_NOCACHE_NOALLOC + offset
            end = XIP_NOCACHE_NOALLOC + min(offset + chunk, length)
            lines.append(f"dump binary memory readback-{n}-{offset:06x}.bin {start:#x} {end:#x}")
    # The watchdog resets blocks through the PSM but not the PSM itself, so
    # release core 1 first. It waits in the boot ROM until the reset.
    lines += ['printf "READBACK DONE\\n"',
              f"set {{unsigned int}}{PSM_FRCE_OFF:#x} = *(unsigned int*){PSM_FRCE_OFF:#x} & ~0x10000",
              f"set {{unsigned int}}{WATCHDOG_SCRATCH4:#x} = 0",
              f"set {{unsigned int}}{PSM_WDSEL:#x} = 0x1fffc",
              'printf "RESET ISSUED\\n"',
              f"set {{unsigned int}}{WATCHDOG_CTRL:#x} = 0x80000000",
              # Black Magic otherwise keeps the reset core attached and its GDB
              # server spins on the next connection. This detach may report an error.
              "detach"]
    return "\n".join(lines) + "\n"
