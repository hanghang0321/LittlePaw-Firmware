# SPDX-License-Identifier: MIT
"""All serial transports in these tests are in memory."""
import io
import secrets
import sys
import types
import unittest
from pathlib import Path
from unittest.mock import MagicMock, patch

base = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(base / "tools"))
import pair_usb


class TestUSB(unittest.TestCase):
    def test_usb(self):
        for model in ("Mini", "Full"):
            name = "LittlePaw-" + model + "-" + secrets.token_hex(3)
            code = "".join(secrets.choice("ABCDEFGHJKLMNPQRSTUVWXYZ23456789") for _ in range(12))
            line = f"LPSETUP {name} {code}\r\n".encode()
            device = MagicMock()
            device.read.side_effect = [b"booting\n" + b"x"*600, b"\n" + line[:1], line[1:6], line[6:-1], line[-1:]]
            serial = types.SimpleNamespace(Serial=MagicMock())
            serial.Serial.return_value.__enter__.return_value = device
            with patch.dict(sys.modules, serial=serial), patch.object(pair_usb, "native_ports", return_value=["demo"]):
                self.assertEqual(pair_usb.read("demo"), (name, code))
                self.assertFalse(device.dtr)
                self.assertFalse(device.rts)
                device.open.assert_called_once()
                device.write.assert_called_once_with(b"\nLP-PAIR?\n")
                with self.assertRaises(ValueError):
                    pair_usb.read("absent")
                serial.Serial.assert_called_once()
            for bad in [b"prefix " + line, line[:-3], line[:16]+b"/"+line[17:], line.rstrip()+b"!",
                        line.replace(code.encode(), b"O"*12), line.replace(model.encode(), b"Test")]:
                self.assertIsNone(pair_usb.parse(bad))

    def test_silence(self):
        with self.assertRaises(TimeoutError):
            pair_usb.query(io.BytesIO(), seconds=0)


if __name__ == "__main__":
    unittest.main()
