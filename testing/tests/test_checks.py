import unittest

from experiments.probe_check import analyze


LOG = """ 1      Raspberry RP2040 M0+
 2      Raspberry RP2040 M0+
RP2040 1 0x20000c94 0x20041ff8 0x300 0x4b32b500 0x20042000 0x100001f7
DETACHED 1
RP2040 2 0x200015a0 0x20040e38 0 0x4b32b500 0x20042000 0x100001f7
DETACHED 2
"""


class ProbeTest(unittest.TestCase):
    def test_both_cores(self):
        self.assertEqual([r["cs_restored"] for r in analyze(LOG)], [True, False])

    def test_reject_bad_sessions(self):
        for log in (LOG.replace("DETACHED 2", ""), LOG.replace("0x4b32b500", "0"),
                    LOG.replace("0x100001f7", "0x100001f9", 1),
                    LOG.replace("M0+", "Rescue")):
            with self.subTest(log=log), self.assertRaises(ValueError):
                analyze(log)
