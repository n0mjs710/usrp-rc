"""Tests for usrp-rc-mmdvm. Run: python3 -m unittest test_mmdvm"""

import importlib.machinery
import importlib.util
import os
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
_loader = importlib.machinery.SourceFileLoader("mmdvm", os.path.join(HERE, "usrp-rc-mmdvm"))
_spec = importlib.util.spec_from_loader("mmdvm", _loader)
mmdvm = importlib.util.module_from_spec(_spec)
_loader.exec_module(mmdvm)


class SMeter(unittest.TestCase):
    def test_scale(self):
        for dbm, want in ((-150, "S ONE"), (-141, "S ONE"), (-105, "S SEVEN"), (-99, "S EIGHT"),
                          (-94, "S EIGHT"), (-93, "S NINE"), (-84, "S NINE"), (-83, "S NINE PLUS TEN"),
                          (-70, "S NINE PLUS TWENTY"), (-20, "S NINE PLUS SIXTY")):
            self.assertEqual(" ".join(mmdvm.s_meter(dbm)), want, dbm)

    def test_words_are_stock_clips(self):
        with open(os.path.join(HERE, "../../src/words.inc")) as f:
            stock = {line[5:line.index(",")] for line in f if line.startswith("WORD(")}
        spoken = {w for dbm in range(-150, -10) for w in mmdvm.s_meter(dbm)}
        self.assertEqual(spoken - stock, set())


class Messages(unittest.TestCase):
    def test_reading(self):
        self.assertEqual(mmdvm.reading('{"RSSI":{"mode":"FM","timestamp":"x","value":-87}}\n'), -87)

    def test_others(self):
        for line in ('{"RSSI":{"mode":"DMR","slot":1,"value":-87}}', '{"FM":{"state":"relaying_rf"}}',
                     '{"RSSI":{"mode":"FM"}}', '{"RSSI":null}', '[]', 'not JSON', ''):
            self.assertIsNone(mmdvm.reading(line), line)


class Files(unittest.TestCase):
    def test_settings(self):
        with tempfile.NamedTemporaryFile("w", suffix=".ini") as f:
            f.write("[General]\nPort=1\n[MQTT]\n# Host=x\nHost=127.0.0.1\nPort = 1884\nPassword=a=b\n[CW Id]\nName=no\n")
            f.flush()
            self.assertEqual(mmdvm.mqtt_settings(f.name),
                             {"Host": "127.0.0.1", "Port": "1884", "Password": "a=b"})

    def test_write(self):
        with tempfile.TemporaryDirectory() as d:
            mmdvm.write_field(d, "dbm", ["-87"])
            mmdvm.write_field(d, "dbm", ["-88"])
            self.assertEqual(os.listdir(d), ["dbm"])
            with open(os.path.join(d, "dbm")) as f:
                self.assertEqual(f.read(), "-88\n")
            self.assertEqual(os.stat(os.path.join(d, "dbm")).st_mode & 0o777, 0o644)


if __name__ == "__main__":
    unittest.main()
