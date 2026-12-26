from hashlib import sha256
from pathlib import Path
import tempfile
import unittest

from experiments.deploy import check_boot, check_image, check_readback, name
from instruments.decoder import deploy

BINARY = bytearray(range(256)) * 40
BINARY[0:4] = (0x4b32b500).to_bytes(4, "little")
BINARY[0x100:0x108] = (0x20042000).to_bytes(4, "little") + (0x100001f7).to_bytes(4, "little")
BINARY = bytes(BINARY)
LOG = """ 1      Raspberry RP2040 M0+
 2      Raspberry RP2040 M0+
RP2040 1 0x10000300 0x20041ff8 0 0x4b32b500 0x20042000 0x100001f7
DETACHED 1
RP2040 2 0x20000100 0x20040e38 0 0x4b32b500 0x20042000 0x100001f7
DETACHED 2
"""


class DeployTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)

    def tearDown(self):
        self.temp.cleanup()

    def build(self, board="Legacy", binary=BINARY):
        image = self.root / "Legacy"
        image.mkdir(exist_ok=True)
        (image / "CMakeCache.txt").write_text(f"X:BOOL=ON\nPICO_BOARD:STRING=RP2040-Decoder-board-{board}\n")
        (image / "RP2040-Decoder.bin").write_bytes(binary)
        (self.root / "MANIFEST").write_text(
            f"source abc\n{sha256(BINARY).hexdigest()}  Legacy/RP2040-Decoder.bin\n")
        return image

    def test_image(self):
        self.assertEqual(check_image(self.build(), "Legacy")[0], BINARY)
        for build in (dict(board="USB"), dict(binary=BINARY[:-1])):
            with self.subTest(build=build), self.assertRaises(ValueError):
                check_image(self.build(**build), "Legacy")

    def test_readback(self):
        for n in (1, 2):
            for offset in range(0, len(BINARY), 4096):
                (self.root / f"readback-{n}-{offset:06x}.bin").write_bytes(
                    BINARY[offset:offset + 4096])
        check_readback(self.root, BINARY)
        self.assertEqual(list(self.root.glob("readback-*")), [])
        (self.root / "readback-1-000000.bin").write_bytes(BINARY[:0x22] + b"\0" + BINARY[0x23:])
        with self.assertRaisesRegex(ValueError, "offset 0x22"):
            check_readback(self.root, BINARY, passes=1)

    def test_boot(self):
        self.assertEqual(len(check_boot(LOG, BINARY)), 2)
        with self.assertRaises(ValueError):
            check_boot(LOG.replace("0x100001f7", "0x100001f9"), BINARY)

    def test_names(self):
        table = [(0x10000100, "_entry_point"), (0x100001c4, "isr_hardfault"),
                 (0x10000200, "main"), (0x20000100, "ram_func")]
        self.assertEqual(name(table, 0x100001c4), "isr_hardfault")
        self.assertEqual(name(table, 0x10000250), "main")
        self.assertEqual(name(table, 0x20000104), "ram_func")
        self.assertIsNone(name(table, 0x000000ea))
        self.assertIsNone(name(table, 0xfffffffe))

    def test_script_order(self):
        script = deploy("RP2040-Decoder.elf", len(BINARY), 4096).splitlines()
        off = script.index("set {unsigned int}0x40010004 = *(unsigned int*)0x40010004 | 0x10000")
        on = script.index("set {unsigned int}0x40010004 = *(unsigned int*)0x40010004 & ~0x10000")
        load, done = script.index("load"), script.index('printf "READBACK DONE\\n"')
        self.assertLess(script.index("prepare", script.index("attach 1")), off)
        watchdog = script.index("set {unsigned int}0x40058000 = *(unsigned int*)0x40058000 & ~0x40000000")
        self.assertLess(watchdog, load)
        self.assertLess(script.index("set {unsigned int}0xe000e180 = 0xffffffff"), load)
        self.assertLess(off, load)
        self.assertLess(load, done)
        self.assertLess(done, on)
        self.assertEqual(script[-2:], ["set {unsigned int}0x40058000 = 0x80000000", "detach"])
        self.assertEqual(sum(line.startswith("dump binary memory readback-") for line in script),
                         2 * 3)
        self.assertIn(f"dump binary memory readback-2-002000.bin 0x13002000 {0x13000000 + len(BINARY):#x}",
                      script)
