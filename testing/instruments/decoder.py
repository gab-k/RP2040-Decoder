"""RP2040-specific commands for the stationary decoder bench."""

# Flipper Black Magic 1cdc914 can leave QSPI CS forced high after SFDP
# discovery. Restore automatic CS only in that state, then flush stale XIP data.
INSPECT = r"""
define inspect
  attach $arg0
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
  set mem inaccessible-by-default on
  set $boot = *(unsigned int*)0x10000000
  set $stack = *(unsigned int*)0x10000100
  set $entry = *(unsigned int*)0x10000104
  printf "RP2040 %u %#x %#x %#x %#x %#x %#x\n", $arg0, $pc, $sp, $cs, $boot, $stack, $entry
  detach
  printf "DETACHED %u\n", $arg0
end
inspect 1
inspect 2
"""
