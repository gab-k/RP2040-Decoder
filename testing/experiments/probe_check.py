import re

from instruments.blackmagic import run_gdb
from instruments.decoder import inspect


def analyze(log):
    targets = []
    for number in (1, 2):
        if not re.search(rf"^\s*{number}\s+Raspberry RP2040 M0\+", log, re.M):
            raise ValueError(f"Missing RP2040 target {number}")
        rows = re.findall(rf"^RP2040 {number} (.+)$", log, re.M)
        if len(rows) != 1 or f"DETACHED {number}" not in log.splitlines():
            raise ValueError(f"Incomplete session for target {number}")
        pc, sp, cs, boot, stack, entry = (int(x, 0) for x in rows[0].split())
        if boot in (0, 0xffffffff) or not 0x20000000 < stack <= 0x20042000:
            raise ValueError(f"Invalid flash data on target {number}")
        if not (0x10000000 <= entry < 0x10800000 and entry & 1):
            raise ValueError(f"Unexpected reset vector on target {number}")
        targets.append(dict(target=number, pc=hex(pc), sp=hex(sp), cs_restored=cs == 0x300,
                            flash=[hex(boot), hex(stack), hex(entry)]))
    if targets[0]["flash"] != targets[1]["flash"]:
        raise ValueError("Flash reads disagree between targets")
    return targets


def run(config, directory):
    return analyze(run_gdb(config, inspect(), directory))
