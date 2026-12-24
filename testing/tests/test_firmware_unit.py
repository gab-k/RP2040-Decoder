"""Firmware unit tests: compile the decoder sources for this PC and run them."""

from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

UNIT_TESTS = Path(__file__).resolve().parents[1] / "firmware/unit_tests"
SOFTWARE = UNIT_TESTS.parents[2] / "Software"
CC = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")


@unittest.skipUnless(CC, "needs a C compiler for this PC")
class FirmwareUnitTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(temp.cleanup)
        cls.root = Path(temp.name)
        # Redirect every SDK include in the decoder sources to the stub.
        for source in SOFTWARE.glob("*.[ch]"):
            for header in re.findall(r'#include "((?:pico|hardware)/[\w/]+\.h)"', source.read_text()):
                path = cls.root / header
                path.parent.mkdir(exist_ok=True)
                path.write_text('#include "pico_stub.h"\n')

    def run_binary(self, name):
        binary = self.root / name
        # -O1 drops the unused trigger_hardfault() with its Arm instruction.
        # -w: the target build reports warnings. These sources assume 32-bit pointers.
        built = subprocess.run(
            [CC, "-std=gnu11", "-g", "-O1", "-w", "-fsanitize=address,undefined",
             "-fno-sanitize-recover=all", f"-I{self.root}", f"-I{UNIT_TESTS}", f"-I{SOFTWARE}",
             str(UNIT_TESTS / f"{name}.c"), "-lm", "-o", str(binary)], capture_output=True, text=True)
        self.assertEqual(built.returncode, 0, built.stderr)
        tests = subprocess.run([binary], capture_output=True, text=True, check=True).stdout.split()
        self.assertTrue(tests)
        for test in tests:
            with self.subTest(test):
                result = subprocess.run([binary, test], capture_output=True, text=True, timeout=10)
                self.assertEqual(result.returncode, 0, result.stderr[:600])

    def test_dcc_packets(self):
        self.run_binary("test_core0")

    def test_motor_startup(self):
        self.run_binary("test_core1")
