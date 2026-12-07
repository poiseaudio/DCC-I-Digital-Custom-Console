"""Execute the read-only installation collector in a marked filesystem."""
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

PROJECT = Path(__file__).resolve().parents[1]


class InstallDiagnosticsTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="DCCI-install-diag-")
        self.root = Path(self.temporary.name)
        (self.root / ".dcci-install-diagnostics-fixture").touch()
        self.tools = self.root / "usr/bin"
        self.tools.mkdir(parents=True)
        self.tool("sw_vers", 'echo "ProductName: macOS"; echo "ProductVersion: 14.7"')
        self.tool("sysctl", 'echo 1')
        self.tool("file", 'echo "Mach-O 64-bit executable arm64"')
        self.tool("xcode-select", 'exit 1')
        self.tool("otool", 'echo unexpected > "$DCCI_INSTALL_DIAG_TEST_ROOT/otool-called"')
        self.tool("lipo", 'echo unexpected > "$DCCI_INSTALL_DIAG_TEST_ROOT/lipo-called"')
        self.write("Applications/DCC-I.app/Contents/MacOS/DCC-I", "installed executable")
        self.write("Users/test/Library/Application Support/Poise Audio/DCC-I/ui-preferences.xml", "preserve prefs")
        self.write("Users/test/session.rpp", "preserve project")
        self.write("var/log/install.log", "unrelated earlier log\nDCC-I postinstall failed at line 16 (exit 37).\ndyld: requires newer macOS 26.0\n")

    def tearDown(self):
        self.temporary.cleanup()

    def write(self, relative, text):
        path = self.root / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)
        return path

    def tool(self, name, body):
        self.write("usr/bin/" + name, "#!/bin/bash\n" + body + "\n").chmod(0o755)

    def run_collector(self, expected=0):
        before = {p.relative_to(self.root): hashlib.sha256(p.read_bytes()).hexdigest()
                  for p in self.root.rglob("*") if p.is_file() and "Desktop" not in p.parts}
        result = subprocess.run(["bash", str(PROJECT / "Diagnose-DCC-I-Install.command")],
                                env={**os.environ, "DCCI_INSTALL_DIAG_TEST_ROOT": str(self.root)},
                                capture_output=True, text=True, timeout=15)
        self.assertEqual(result.returncode, expected, result.stdout + result.stderr)
        after = {p.relative_to(self.root): hashlib.sha256(p.read_bytes()).hexdigest()
                 for p in self.root.rglob("*") if p.is_file() and "Desktop" not in p.parts}
        self.assertEqual(before, after)
        reports = list((self.root / "Users/test/Desktop").glob("DCC-I-Install-Diagnostics-*/Report.txt"))
        return reports

    def test_collects_exact_error_without_developer_tools_or_changes(self):
        reports = self.run_collector()
        self.assertEqual(len(reports), 1)
        text = reports[0].read_text()
        self.assertIn("ProductVersion: 14.7", text)
        self.assertIn("Mach-O 64-bit executable arm64", text)
        self.assertIn("exit 37", text)
        self.assertIn("requires newer macOS 26.0", text)
        self.assertIn("Not installed", text)

    def test_collector_uses_available_tools_and_retains_both_targets(self):
        self.tool("xcode-select", 'echo /fixture/tools')
        self.tool("lipo", 'echo "x86_64 arm64"')
        self.tool("otool", 'echo "(architecture x86_64):"; echo "cmd LC_VERSION_MIN_MACOSX"; echo "version 10.12"; echo "(architecture arm64):"; echo "cmd LC_BUILD_VERSION"; echo "minos 11.0"')
        report = self.run_collector()[0].read_text()
        self.assertIn("version 10.12", report)
        self.assertIn("minos 11.0", report)

    def test_missing_log_and_repeated_collection_are_supported(self):
        (self.root / "var/log/install.log").unlink()
        first = self.run_collector()
        self.assertIn("install.log could not be read", first[0].read_text())
        self.assertEqual(len(self.run_collector()), 2)

    def test_unmarked_fixture_is_rejected_before_creating_a_report(self):
        (self.root / ".dcci-install-diagnostics-fixture").unlink()
        self.assertEqual(self.run_collector(2), [])

    def test_log_collection_is_bounded(self):
        self.write("var/log/install.log", "DCC-I earlier error that must be outside the tail\n" + "DCC-I latest record\n" * 2300)
        report = self.run_collector()[0].read_text()
        self.assertNotIn("earlier error", report)
        self.assertLessEqual(report.count("latest record"), 320)


if __name__ == "__main__":
    unittest.main(verbosity=2)
