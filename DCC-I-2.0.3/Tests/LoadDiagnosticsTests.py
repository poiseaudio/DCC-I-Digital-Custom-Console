#!/usr/bin/env python3
"""Run the collector with tool fixtures; never inspect this machine's DAWs."""
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
import zipfile

PROJECT = Path(__file__).resolve().parents[1]
COLLECTOR = PROJECT / "Diagnose-DCC-I-Loading.command"


class LoadDiagnosticsTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="DCCI-load-test-")
        self.root = Path(self.temp.name)
        (self.root / ".dcci-load-diagnostics-fixture").touch()
        self.user = self.root / "Users/test"
        self.tools = self.root / "usr/bin"
        self.tools.mkdir(parents=True)
        (self.tools / "perl").symlink_to("/usr/bin/perl")
        self.tool("true", "exit 0\n")
        self.tool("sw_vers", "printf 'ProductVersion: fixture\\n'\n")
        self.tool("sysctl", "printf '1\\n'\n")
        self.tool("pgrep", "printf '123\\n'\n")
        self.tool("sample", 'printf "Process: REAPER [123]\\nCode Type: X86-64 (Translated)\\nThread 0: private session.rpp\\n" > "$5"\n')
        self.tool("arch", 'cpu="$1"; shift\n'
                          'if [[ "$cpu" == -x86_64 && "${DCCI_FIXTURE_INTEL:-yes}" == no ]]; then echo "Bad CPU type in executable" >&2; exit 1; fi\n'
                          'printf "%s\\n" "$cpu $*" >> "${DCCI_LOAD_DIAG_TEST_ROOT}/calls.txt"\nexec "$@"\n')
        self.tool("auval", 'if [[ "$1" == -a ]]; then echo "aumf DccI PsAu Poise Audio: DCC-I"; exit 0; fi\n'
                           'if [[ "${DCCI_FIXTURE_AU_FAIL:-no}" == yes ]]; then echo "FATAL ERROR: Initialize failed"; exit 1; fi\n'
                           'echo "AU VALIDATION SUCCEEDED"\n')
        self.tool("PlistBuddy", 'case "$2" in\n'
                               ' *CFBundleExecutable) echo DCC-I ;;\n'
                               ' *:type) echo aumf ;; *:subtype) echo DccI ;; *:manufacturer) echo PsAu ;;\n'
                               ' *AudioComponents) echo "type=aumf subtype=DccI manufacturer=PsAu" ;;\n'
                               ' *) echo "fixture value" ;; esac\n')
        for name, output in [("file", "Mach-O universal binary"), ("lipo", "arm64 x86_64"),
                             ("otool", "/System/Library/Frameworks/Cocoa.framework/Cocoa"),
                             ("codesign", "valid on disk"), ("xattr", "no quarantine"),
                             ("shasum", "checksum fixture")]:
            self.tool(name, f"printf '%s\\n' '{output}'\n")
        self.tool("xcrun", '''if [[ "${DCCI_FIXTURE_COMPILE_FAIL:-no}" == yes ]]; then echo "xcrun: error: no active developer directory" >&2; exit 1; fi
while [[ $# -gt 0 ]]; do if [[ "$1" == -o ]]; then shift; target="$1"; break; fi; shift; done
cat > "$target" <<'PROBE'
#!/bin/bash
echo 'STAGE: load Mach-O bundle'
if [[ "$1" == --vst3 ]]; then
  if [[ "${DCCI_FIXTURE_PROBE_HANG:-no}" == yes ]]; then exec sleep 10; fi
  if [[ "${DCCI_FIXTURE_VST_FAIL:-no}" == yes ]]; then echo 'FAIL: Library not loaded: missing.dylib'; exit 21; fi
  echo 'STAGE: create audio processor'
  echo 'initialize result: 0'
fi
echo 'Probe result: PASS (0)'
PROBE
chmod 755 "$target"
''')
        self.tool("ditto", '''exec python3 - "$@" <<'PY'
import pathlib, sys, zipfile
source=pathlib.Path(sys.argv[-2])
with zipfile.ZipFile(sys.argv[-1], 'w') as z:
    for file in source.rglob('*'):
        if file.is_file(): z.write(file, file.relative_to(source.parent))
PY
''')
        self.originals = []
        for relative in ["Library/Audio/Plug-Ins/Components/DCC-I.component/Contents/MacOS/DCC-I",
                         "Library/Audio/Plug-Ins/Components/DCC-I.component/Contents/Info.plist",
                         "Library/Audio/Plug-Ins/VST3/DCC-I.vst3/Contents/MacOS/DCC-I",
                         "Library/Audio/Plug-Ins/VST3/DCC-I.vst3/Contents/Info.plist",
                         "Applications/REAPER.app/Contents/MacOS/REAPER",
                         "Applications/REAPER.app/Contents/Info.plist",
                         "Users/test/Documents/session.rpp",
                         "Users/test/Library/Application Support/REAPER/reaper.ini"]:
            file = self.root / relative
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_text("fixture binary/preferences/project: retain bytes\n")
            self.originals.append(file)
        cache = self.user / "Library/Application Support/REAPER/reaper-vstplugins64.ini"
        cache.write_text("DCC-I.vst3=load failed\nOpenConsole.vst3=previous entry\nUnrelated.vst3=private cache\n")
        self.originals.append(cache)
        self.before = {p: hashlib.sha256(p.read_bytes()).hexdigest() for p in self.originals}

    def tearDown(self):
        self.temp.cleanup()

    def tool(self, name, body):
        path = self.tools / name
        path.write_text("#!/bin/bash\n" + body)
        path.chmod(0o755)

    def run_collector(self, expected=0, **extra):
        result = subprocess.run(["bash", str(COLLECTOR), str(PROJECT)],
                                env={**os.environ, "DCCI_LOAD_DIAG_TEST_ROOT": str(self.root), **extra},
                                capture_output=True, text=True, timeout=15)
        self.assertEqual(result.returncode, expected, result.stdout + result.stderr)
        for path, digest in self.before.items():
            self.assertEqual(hashlib.sha256(path.read_bytes()).hexdigest(), digest)
        return result

    def contents(self):
        archives = list((self.user / "Desktop").glob("*.zip"))
        self.assertEqual(len(archives), 1)
        with zipfile.ZipFile(archives[0]) as z:
            self.assertIsNone(z.testzip())
            return {str(Path(n).relative_to(Path(n).parts[0])): z.read(n).decode() for n in z.namelist()}

    def test_both_architectures_and_actual_host_code_type(self):
        self.run_collector()
        files = self.contents()
        self.assertIn("X86-64 (Translated)", files["Process-123.txt"])
        self.assertNotIn("private session", files["Process-123.txt"])
        self.assertIn("initialize result: 0", files["Probes/VST3-factory-system-arm64.txt"])
        self.assertIn("initialize result: 0", files["Probes/VST3-factory-system-x86_64.txt"])
        self.assertIn("AU VALIDATION SUCCEEDED", files["Probes/AU-validation-system-arm64.txt"])
        calls = (self.root / "calls.txt").read_text()
        self.assertIn("-v aumf DccI PsAu", calls)
        self.assertIn("DCC-I.vst3=load failed", files["REAPER-registration.txt"])
        self.assertNotIn("private cache", files["REAPER-registration.txt"])
        self.assertFalse(any(n.endswith((".rpp", ".ini", ".cpp")) for n in files))
        self.assertFalse(any(Path(n).name == "dcci-load-probe" for n in files))

    def test_au_and_vst3_failures_are_preserved_separately(self):
        self.run_collector(DCCI_FIXTURE_AU_FAIL="yes", DCCI_FIXTURE_VST_FAIL="yes")
        files = self.contents()
        self.assertIn("Initialize failed", files["Probes/AU-validation-system-arm64.txt"])
        self.assertIn("missing.dylib", files["Probes/VST3-factory-system-arm64.txt"])
        self.assertIn("exit 21", files["Report.txt"])

    def test_missing_rosetta_skips_unexecutable_architecture(self):
        self.run_collector(DCCI_FIXTURE_INTEL="no")
        files = self.contents()
        self.assertIn("Bad CPU type", files["Probes/CPU-x86_64.txt"])
        self.assertNotIn("Probes/VST3-factory-system-x86_64.txt", files)
        self.assertIn("Test architecture unavailable: x86_64", files["Report.txt"])

    def test_missing_compiler_still_collects_au_validation_and_inventory(self):
        self.run_collector(DCCI_FIXTURE_COMPILE_FAIL="yes")
        files = self.contents()
        self.assertIn("no active developer directory", files["Probes/Build-probe.txt"])
        self.assertIn("AU VALIDATION SUCCEEDED", files["Probes/AU-validation-system-arm64.txt"])
        self.assertIn("Mach-O universal", files["Binary-inventory.txt"])
        self.assertFalse(any("VST3-factory" in n for n in files))

    def test_hanging_test_is_bounded_without_quitting_daw(self):
        self.run_collector(DCCI_FIXTURE_INTEL="no", DCCI_FIXTURE_PROBE_HANG="yes")
        files = self.contents()
        self.assertIn("DCCI_DIAG_TIMEOUT", files["Probes/VST3-factory-system-arm64.txt"])
        self.assertIn("Exit status: 124", files["Probes/VST3-factory-system-arm64.txt"])

    def test_unmarked_fixture_is_rejected_without_writes(self):
        (self.root / ".dcci-load-diagnostics-fixture").unlink()
        self.run_collector(expected=2)
        self.assertFalse((self.user / "Desktop").exists())

    def test_embedded_probe_matches_the_reviewed_source(self):
        script = COLLECTOR.read_text()
        embedded = script.split("<<'DCCI_LOAD_PROBE_SOURCE'\n", 1)[1].split("DCCI_LOAD_PROBE_SOURCE\n", 1)[0]
        self.assertEqual(embedded, (PROJECT / "Source/MacPluginLoadProbe.cpp").read_text())


if __name__ == "__main__":
    unittest.main(verbosity=2)
