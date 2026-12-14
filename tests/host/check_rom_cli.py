# Copyright (C) 2026  Jonathan Pepin
# SPDX-License-Identifier: GPL-3.0-or-later
"""Exercise the ROM checker with synthetic headers and data only."""
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

CHECKER = Path(__file__).resolve().parents[2] / "scripts/check-rom.py"


def early(version, checksum):
    # Fill unused words to give the header the requested 32-bit sum.
    data = bytearray(256 * 1024)
    struct.pack_into(">I4xH", data, 0, checksum, version)
    count, remainder = divmod(checksum - version, 65535)
    data[10:10 + count * 2] = b"\xff\xff" * count
    struct.pack_into(">H", data, 10 + count * 2, remainder)
    return data


def powerpc(version, name=b"NewWorld"):
    data = bytearray(4 * 1024 * 1024)
    data[0x30D064:0x30D064 + len(name)] = name
    struct.pack_into(">I", data, 0x30D04C, 0x100)
    struct.pack_into(">IH", data, 0x30D100, 0x48000010, version)
    return data


def parcels(data):
    # Literal-only LZSS groups, eight bytes after each flag.
    stream = bytearray(len(data) // 8 * 9)
    stream[::9] = b"\xff" * (len(data) // 8)
    for i in range(8):
        stream[i + 1::9] = data[i::8]
    body = bytearray(64)
    body[:4] = b"prcl"
    struct.pack_into(">I4sI", body, 20, 0, b"rom ", 44)
    body.extend(stream)
    header = f"<CHRP-BOOT> 000080 constant parcels-offset {len(body):06x} constant parcels-size"
    return header.encode().ljust(128) + body


class RomChecker(unittest.TestCase):
    def verify(self, data, status, message):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "test.rom"
            path.write_bytes(data)
            result = subprocess.run([sys.executable, "-I", str(CHECKER), str(path)],
                                    capture_output=True, text=True, timeout=30)
        self.assertEqual(result.returncode, status, result.stdout + result.stderr)
        self.assertIn(message, result.stdout)
        return result.stdout

    def test_early_models(self):
        for version, checksum, pref in [(0x0276, 0xB2E362A8, "romse"), (0x0178, 0x9779D2C4, "romii")]:
            data = early(version, checksum)
            self.verify(data, 0, pref)
            self.verify(data + bytes(len(data)), 1, "expected the 256 KB")
            self.verify(early(version, checksum + 1), 1, "expected the 256 KB")
            data[-1] ^= 1
            self.verify(data, 1, "checksum mismatch")

    def test_clean_rom(self):
        data = early(0x067C, 0x12345678) + bytes(256 * 1024)
        self.verify(data, 0, "usable by Okapia")
        data[-1] ^= 1
        self.verify(data, 1, "checksum mismatch")

    def test_legacy(self):
        self.verify(powerpc(0x0102), 0, "8.1 to 9.0.4")
        self.verify(powerpc(0, b"Boot TNT"), 0, "7.5.2 to 9.0.4")

    def test_trampoline(self):
        self.verify(powerpc(0x0205), 1, "NanoKernel 2.05")
        self.verify(powerpc(0x0221), 0, "System Folder")
        output = self.verify(parcels(powerpc(0x0227)), 0, "NanoKernel 2.27")
        self.assertNotIn("9.0.4", output)

    def test_invalid_entry(self):
        data = powerpc(0x0221, b"unknown")
        data[0x30D100] = 0
        self.verify(data, 1, "no such nanokernel")
        struct.pack_into(">I", data, 0x30D04C, 0xFFFFFFFF)
        self.verify(data, 1, "no such nanokernel")

    def test_malformed_header(self):
        self.verify(b"<CHRP-BOOT> 000080 constant lzss-offset", 1, "missing or truncated")


if __name__ == "__main__":
    unittest.main()
