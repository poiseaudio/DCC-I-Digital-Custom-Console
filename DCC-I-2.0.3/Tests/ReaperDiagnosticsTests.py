#!/usr/bin/env python3
"""Exercise the actual macOS collector with bounded, read-only tool fixtures."""
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
import zipfile

PROJECT = Path(__file__).resolve().parents[1]
COLLECTOR = PROJECT / "Diagnose-REAPER-Hang.command"


class DiagnosticsTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="DCCI-diagnostics-")
        self.root = Path(self.temporary.name)
        (self.root / ".dcci-diagnostics-fixture").touch()
        self.user = self.root / "Users/test"
        self.support = self.user / "Library/Application Support/Poise Audio/DCC-I"
        self.support.mkdir(parents=True)
        self.tools = self.root / "usr/bin"
        self.tools.mkdir(parents=True)
        self.tool("pgrep", "printf '101\\n202\\n'\n")
        self.tool("sw_vers", "printf 'ProductName: macOS\\nProductVersion: fixture\\n'\n")
        self.tool("lsof", "printf 'n/Library/Audio/Plug-Ins/VST3/DCC-I.vst3/Contents/MacOS/DCC-I\\nn/private/audio.wav\\n'\n")
        self.tool("stat", "stat -c '%Y' \"$3\"\n")
        self.tool("sample", 'printf "%s\\n" "$*" >> "${DCCI_DIAG_TEST_ROOT}/sample-calls.txt"\nprintf "Thread fixture\\n" > "$5"\n')
        ditto = self.tools / "ditto"
        ditto.write_text("#!/usr/bin/env python3\nimport pathlib, sys, zipfile\n"
                        "source=pathlib.Path(sys.argv[-2])\n"
                        "with zipfile.ZipFile(sys.argv[-1], 'w') as z:\n"
                        "    for file in source.rglob('*'):\n"
                        "        if file.is_file(): z.write(file, file.relative_to(source.parent))\n")
        ditto.chmod(0o755)
        self.originals = []
        for i in range(10):
            log = self.support / f"shutdown-1.0.3-{i:02}.log"
            log.write_text("".join(f"{line}: native call {i}\n" for line in range(3000)))
            os.utime(log, (1000 + i, 1000 + i))
            self.originals.append(log)
        # Neither unrelated files, projects nor runtime commands are copied.
        for relative in ["Users/test/Documents/Test session.rpp",
                         "Users/test/Library/Application Support/REAPER/reaper.ini",
                         "Users/test/Library/Application Support/Poise Audio/DCC-I/ReaperBridge/id.request"]:
            file = self.root / relative
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_bytes(b"preserve exactly")
            self.originals.append(file)
        self.before = {p: hashlib.sha256(p.read_bytes()).hexdigest() for p in self.originals}

    def tearDown(self):
        self.temporary.cleanup()

    def tool(self, name, body):
        path = self.tools / name
        path.write_text("#!/bin/bash\n" + body)
        path.chmod(0o755)

    def run_collector(self, expected=0):
        result = subprocess.run(["bash", str(COLLECTOR), str(PROJECT)],
                                env={**os.environ, "DCCI_DIAG_TEST_ROOT": str(self.root)},
                                capture_output=True, text=True, timeout=10)
        self.assertEqual(result.returncode, expected, result.stdout + result.stderr)
        for path, before in self.before.items():
            self.assertEqual(hashlib.sha256(path.read_bytes()).hexdigest(), before)
        return result

    def contents(self):
        archives = list((self.user / "Desktop").glob("*.zip"))
        self.assertEqual(len(archives), 1)
        with zipfile.ZipFile(archives[0]) as archive:
            self.assertIsNone(archive.testzip())
            return {str(Path(p).relative_to(Path(p).parts[0])): archive.read(p).decode()
                    for p in archive.namelist()}

    def test_hung_process_samples_and_latest_bounded_logs(self):
        self.run_collector()
        contents = self.contents()
        self.assertIn("Thread fixture", contents["REAPER-101-sample.txt"])
        self.assertIn("Thread fixture", contents["REAPER-202-sample.txt"])
        calls = (self.root / "sample-calls.txt").read_text().splitlines()
        self.assertEqual(len(calls), 2)
        self.assertTrue(calls[0].startswith("101 5 1 -file "))
        logs = [name for name in contents if name.startswith("Lifecycle/")]
        self.assertEqual(len(logs), 8)
        self.assertNotIn("Lifecycle/shutdown-1.0.3-00.log", contents)
        self.assertEqual(len(contents[logs[0]].splitlines()), 2500)
        self.assertIn("Updated", contents["Installation-check.txt"])
        self.assertNotIn("audio.wav", contents["REAPER-101-loaded-DCC-I.txt"])
        self.assertFalse(any(name.endswith((".rpp", ".request", ".ini")) for name in contents))

    def test_missing_reaper_still_collects_logs_and_explains_rerun(self):
        self.tool("pgrep", "exit 1\n")
        result = self.run_collector()
        contents = self.contents()
        self.assertIn("No running REAPER", result.stdout)
        self.assertIn("before force-quitting", contents["Report.txt"])
        self.assertFalse((self.root / "sample-calls.txt").exists())

    def test_sample_failure_preserves_error_and_lifecycle_evidence(self):
        self.tool("sample", "printf 'Cannot sample process\\n' >&2\nexit 1\n")
        self.run_collector()
        contents = self.contents()
        self.assertIn("Cannot sample process", contents["REAPER-101-sample-output.txt"])
        self.assertIn("Activity Monitor", contents["Report.txt"])
        self.assertEqual(sum(name.startswith("Lifecycle/") for name in contents), 8)

    def test_unmarked_fixture_is_rejected_before_writes(self):
        (self.root / ".dcci-diagnostics-fixture").unlink()
        self.run_collector(expected=2)
        self.assertFalse((self.user / "Desktop").exists())


if __name__ == "__main__":
    unittest.main(verbosity=2)
