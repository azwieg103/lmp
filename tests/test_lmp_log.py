#!/usr/bin/env python3
"""Unit tests for lmp-log main.log routing."""
import runpy
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
LOG = runpy.run_path(str(ROOT / 'packaging' / 'lmp-log'))
writes_main_log = LOG['writes_main_log']


class LmpLogRoutingTest(unittest.TestCase):
    def test_sync_manifest_and_errors_go_to_main_log(self):
        self.assertTrue(writes_main_log(b'INFO default SYNC start /run/media/user/USB copies 2'))
        self.assertTrue(writes_main_log(b'INFO default SYNC result /run/media/user/USB copied 1 unchanged 0 removed 0 errors 0 cancelled false'))
        self.assertTrue(writes_main_log(b'WARN default SYNC failed /run/media/user/USB Device disconnected or replaced.'))
        self.assertTrue(writes_main_log(b'INFO default MANIFEST committed /run/media/user/USB/.LMPSync.xml'))
        self.assertTrue(writes_main_log(b'INFO default APPLICATION startup 1.2.37'))
        self.assertTrue(writes_main_log(b'INFO default DISCOVERY changed volumes 1 added USB /run/media/user/USB'))
        self.assertTrue(writes_main_log(b'WARN default DISCOVERY failed Device discovery failed'))

    def test_debug_telemetry_and_unrelated_info_stay_out_of_main_log(self):
        self.assertFalse(writes_main_log(b'DEBUG default DISCOVERY requests/hits/processes/ms 12 11 1 4'))
        self.assertFalse(writes_main_log(b'INFO default unrelated heartbeat'))


if __name__ == '__main__':
    unittest.main()
