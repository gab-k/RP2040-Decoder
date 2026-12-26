"""Deploy a decoder build through core 0, verify the flash and reboot."""

import hashlib
from pathlib import Path
import re
import shutil
import subprocess
import time

from experiments.probe_check import analyze as inspect_cores
from instruments.blackmagic import run_gdb
from instruments.decoder import deploy, inspect

REPO = Path(__file__).resolve().parents[2]
BUILDS = REPO / "build/decoder"
CHUNK = 8 << 10


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def check_image(image, board):
    """Check the build's board and hash, return the flash-resident binary and the manifest."""
    cache = (image / "CMakeCache.txt").read_text()
    if f"PICO_BOARD:STRING=RP2040-Decoder-board-{board}\n" not in cache:
        raise ValueError(f"{image} is not a {board} build")
    binary = (image / "RP2040-Decoder.bin").read_bytes()
    manifest = image.parent / "MANIFEST"
    line = f"{sha256(binary)}  {image.name}/RP2040-Decoder.bin"
    if line not in manifest.read_text().splitlines():
        raise ValueError(f"{image}/RP2040-Decoder.bin does not match {manifest}")
    if not 0x200 < len(binary) < 1 << 20:
        raise ValueError(f"Unexpected image size {len(binary)}")
    return binary, manifest.read_text()


def symbols(elf, toolchain):
    """Function symbols sorted by address, for naming sampled PCs."""
    nm = toolchain / "arm-none-eabi-nm" if toolchain else "arm-none-eabi-nm"
    rows = subprocess.run([str(nm), "-n", str(elf)], capture_output=True, text=True,
                          check=True).stdout.split("\n")
    return [(int(a, 16), name) for a, kind, name in
            (row.split() for row in rows if len(row.split()) == 3) if kind in "TtWw"]


def name(table, pc):
    """Nearest function at or below pc. RAM functions have RAM addresses.

    Addresses outside flash and RAM get None, including the 0xfffffffe that
    the probe sometimes reports.
    """
    if not (0x10000000 <= pc < 0x10800000 or 0x20000000 <= pc < 0x20042000):
        return None
    best = None
    for address, symbol in table:
        if address > pc:
            break
        best = symbol
    return best


def check_readback(directory, binary, passes=2):
    for n in range(1, passes + 1):
        parts = sorted(directory.glob(f"readback-{n}-*.bin"))
        data = b"".join(part.read_bytes() for part in parts)
        if data != binary:
            first = next((i for i, (a, b) in enumerate(zip(data, binary)) if a != b), len(data))
            raise ValueError(f"Readback {n} differs from the image at offset {first:#x}")
        for part in parts:
            part.unlink()


def check_boot(log, binary):
    targets = inspect_cores(log)
    words = [hex(int.from_bytes(binary[o:o + 4], "little")) for o in (0, 0x100, 0x104)]
    if targets[0]["flash"] != words:
        raise ValueError(f"Boot words {targets[0]['flash']} do not match the image {words}")
    return targets


def run(config, directory, board):
    image = BUILDS / board
    binary, manifest = check_image(image, board)
    shutil.copy2(image / "RP2040-Decoder.elf", directory)
    shutil.copy2(image / "RP2040-Decoder.bin", directory)
    (directory / "MANIFEST").write_text(manifest)

    try:
        log = run_gdb(config, deploy("RP2040-Decoder.elf", len(binary), CHUNK), directory,
                      "deploy", config.get("deploy_timeout_s", 300))
    except OSError as error:
        # The watchdog reset can cut the session after the final write.
        log = (directory / "deploy.log").read_text(errors="replace")
        if "RESET ISSUED" not in log.splitlines():
            raise
        reset_error = str(error)
    else:
        reset_error = None
    if "READBACK DONE" not in log.splitlines() or not re.search(r"^Start address 0x", log, re.M):
        raise ValueError("Load did not complete (see deploy.log)")
    check_readback(directory, binary)

    # Each attach makes Black Magic exit XIP for flash discovery, which can
    # fault or lock up whichever core is executing from flash at that moment
    # (see inspect()). Record the PC samples without judging them.
    time.sleep(2)
    first = check_boot(run_gdb(config, inspect(1), directory, "core0"), binary)
    time.sleep(2)
    second = check_boot(run_gdb(config, inspect(2), directory, "core1"), binary)

    toolchain = next((REPO / "build/toolchain").glob("*/bin"), None)
    table = symbols(directory / "RP2040-Decoder.elf", toolchain)
    cores = []
    for core, sample in ((0, first[0]), (1, second[1])):
        pc = int(sample["pc"], 16)
        cores.append(dict(core=core, pc=hex(pc), function=name(table, pc)))
    return dict(board=board, image=str(image), bytes=len(binary), sha256=sha256(binary),
                readback_passes=2, reset_error=reset_error, cores=cores)
