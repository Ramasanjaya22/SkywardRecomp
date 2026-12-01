"""Game-free checks for tools/arm64_pe_audit.py: real local artifacts when present, synthetic PE otherwise."""
import importlib.util
import os
import struct
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SPEC = importlib.util.spec_from_file_location("audit", os.path.join(ROOT, "tools", "arm64_pe_audit.py"))
assert SPEC is not None and SPEC.loader is not None
audit = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(audit)


class PeAuditTest(unittest.TestCase):
    def test_synthetic_pe(self):
        for machine, expected in ((0xaa64, "ARM64"), (0x8664, "x64"), (0xa641, "ARM64EC"), (0x014c, "x86")):
            with tempfile.NamedTemporaryFile(suffix=".dll", delete=False) as f:
                f.write(b"MZ" + b"\0" * 58)
                f.write(struct.pack("<I", 64))
                f.write(b"PE\0\0" + struct.pack("<H", machine) + b"\0" * 18)
                f.write(struct.pack("<H", 0x20b))
                p = f.name
            try:
                self.assertEqual(audit.pe_machine(p)[0], expected)
            finally:
                os.unlink(p)

    def test_invalid(self):
        with tempfile.NamedTemporaryFile(suffix=".exe", delete=False) as f:
            f.write(b"not a PE")
            p = f.name
        try:
            self.assertEqual(audit.pe_machine(p)[0], "invalid")
        finally:
            os.unlink(p)

    def test_real_artifacts(self):
        pairs = (("build/aarch64/skywardrecomp.exe", "ARM64"),
                 ("build/skywardrecomp.exe", "x64"),
                 ("build/deps-win-aarch64/bin/avcodec-63.dll", "ARM64"))
        for rel, expected in pairs:
            path = os.path.join(ROOT, rel.replace("/", os.sep))
            if not os.path.exists(path):
                continue
            self.assertEqual(audit.pe_machine(path)[0], expected, rel)


if __name__ == "__main__":
    unittest.main()
