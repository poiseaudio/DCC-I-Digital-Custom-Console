"""Exercise release metadata gates and the actual legacy bridge file backend."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

PROJECT = Path(__file__).resolve().parents[1]
CMAKE = shutil.which("cmake")
OUTPUTS = (
    "DCCI_artefacts/Release/VST3/DCC-I.vst3/Contents/MacOS/DCC-I",
    "DCCI_artefacts/Release/AU/DCC-I.component/Contents/MacOS/DCC-I",
    "DCCI_artefacts/Release/Standalone/DCC-I.app/Contents/MacOS/DCC-I",
    "DCCIScanWorker_artefacts/Release/DCCIScanWorker",
    "DCCIReaperBridge_artefacts/Release/reaper_dcci.dylib",
)


@unittest.skipUnless(CMAKE, "CMake is required")
class MacCompatibilityTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="DCCI-mac-compat-")
        self.root = Path(self.temporary.name)
        self.build = self.root / "build with spaces"
        self.tools = self.root / "tools"
        self.tools.mkdir()
        self.config = self.root / "mach-metadata.json"
        self.metadata = {name: {"architectures": ["x86_64", "arm64"],
                               "minimum": {"x86_64": "10.12", "arm64": "11.0"}}
                         for name in OUTPUTS}
        for name in OUTPUTS:
            binary = self.build / name
            binary.parent.mkdir(parents=True, exist_ok=True)
            binary.write_bytes(b"Mach-O metadata fixture")
        script = f'''#!{sys.executable}
import json, pathlib, sys
name = str(pathlib.Path(sys.argv[-1]).relative_to({str(self.build)!r}))
data = json.loads(pathlib.Path({str(self.config)!r}).read_text())[name]
if data.get("failure"):
    print("cannot read Mach-O", file=sys.stderr); sys.exit(3)
if pathlib.Path(sys.argv[0]).name == "lipo":
    print(" ".join(data["architectures"])); sys.exit(0)
architecture = sys.argv[sys.argv.index("-arch") + 1]
print(sys.argv[-1] + " (architecture " + architecture + "):")
if architecture in data.get("load_commands", {{}}):
    print(data["load_commands"][architecture]); sys.exit(0)
if data.get("malformed"):
    print("cmd LC_UUID"); sys.exit(0)
if data.get("legacy"):
    print("cmd LC_VERSION_MIN_MACOSX\\ncmdsize 16\\nversion " + data["minimum"][architecture] + "\\nsdk 26.0")
else:
    print("cmd LC_BUILD_VERSION\\ncmdsize 32\\nplatform " + str(data.get("platform", 1)) + "\\nminos " + data["minimum"][architecture] + "\\nsdk 26.0")
'''
        for name in ("lipo", "otool"):
            tool = self.tools / name
            tool.write_text(script)
            tool.chmod(0o755)

    def tearDown(self):
        self.temporary.cleanup()

    def verify(self, success=True):
        self.config.write_text(json.dumps(self.metadata))
        before = {name: (self.build / name).read_bytes() for name in OUTPUTS if (self.build / name).exists()}
        result = subprocess.run([CMAKE, f"-DDCCI_BUILD_DIR={self.build}", "-P",
                                 str(PROJECT / "Source/VerifyDCCIMacCompatibility.cmake")],
                                env={**os.environ, "PATH": str(self.tools) + os.pathsep + os.environ["PATH"]},
                                text=True, capture_output=True, timeout=15)
        self.assertEqual(result.returncode == 0, success, result.stdout + result.stderr)
        self.assertEqual(before, {name: (self.build / name).read_bytes() for name in before})
        return result

    def test_all_five_binaries_pass_with_old_targets_and_new_sdk(self):
        result = self.verify()
        self.assertEqual(result.stdout.count("Mac compatibility:"), 10)

    def test_legacy_intel_version_command_is_supported(self):
        # Legacy commands are still emitted by linkers targeting Sierra.
        for item in self.metadata.values(): item["legacy"] = True
        self.verify()

    def test_bridge_library_versions_are_not_mac_deployment_versions(self):
        # A dylib's identity precedes its Sierra deployment command in otool.
        # The arm64 slice still uses LC_BUILD_VERSION, matching the reported build.
        bridge = self.metadata[OUTPUTS[-1]]
        for library_version in ("0.0.0", "1.0.0", "10.15.0", "26.0.0"):
            with self.subTest(library_version=library_version):
                bridge["load_commands"] = {"x86_64": f"""Load command 2
          cmd LC_ID_DYLIB
      cmdsize 80
         name @rpath/reaper_dcci.dylib (offset 24)
   time stamp 1 Thu Jan  1 00:00:01 1970
      current version {library_version}
compatibility version {library_version}
Load command 3
      cmd LC_VERSION_MIN_MACOSX
  cmdsize 16
  version 10.12
      sdk 26.0
Load command 4
          cmd LC_LOAD_DYLIB
      cmdsize 56
         name /usr/lib/libSystem.B.dylib (offset 24)
      current version 1351.0.0
compatibility version 1.0.0"""}
                result = self.verify()
                self.assertIn(f"{OUTPUTS[-1]} (x86_64), minimum macOS 10.12", result.stdout)

    def test_other_load_commands_cannot_supply_missing_deployment_fields(self):
        bridge = self.metadata[OUTPUTS[-1]]
        for commands in ("""Load command 0
      cmd LC_ID_DYLIB
  current version 10.12
Load command 1
      cmd LC_VERSION_MIN_MACOSX
  cmdsize 16
      sdk 26.0""", """Load command 0
      cmd LC_RPATH
     path @loader_path/minos 10.12 (offset 12)
Load command 1
      cmd LC_BUILD_VERSION
  cmdsize 32
 platform 1
      sdk 26.0"""):
            with self.subTest(commands=commands):
                bridge["load_commands"] = {"x86_64": commands}
                self.assertIn("Invalid macOS deployment version", self.verify(False).stderr)

    def test_dylib_legacy_deployment_too_new_is_still_rejected(self):
        self.metadata[OUTPUTS[-1]]["load_commands"] = {"x86_64": """Load command 0
      cmd LC_ID_DYLIB
  current version 10.12
Load command 1
      cmd LC_VERSION_MIN_MACOSX
  version 10.13
      sdk 26.0"""}
        self.assertRegex(self.verify(False).stderr, r"requires\s+macOS 10\.13")

    def test_deployment_versions_must_be_complete_numeric_fields(self):
        first = self.metadata[OUTPUTS[0]]
        for command, field in (("LC_VERSION_MIN_MACOSX", "version"), ("LC_BUILD_VERSION", "minos")):
            for malformed in ("10.12beta", "10.12.bad", "10.12 26.0"):
                with self.subTest(command=command, malformed=malformed):
                    first["load_commands"] = {"x86_64": f"cmd {command}\nplatform 1\n{field} {malformed}\nsdk 26.0"}
                    self.assertIn("Invalid macOS deployment version", self.verify(False).stderr)

    def test_legacy_command_tolerates_tabs_crlf_and_unrelated_commands(self):
        self.metadata[OUTPUTS[-1]]["load_commands"] = {"x86_64":
            "Load command 1\r\n\tcmd LC_ID_DYLIB\r\n\tcurrent version 0.0.0\r\n"
            "Load command 2\r\n\tcmd LC_VERSION_MIN_MACOSX\r\n\tcmdsize 16\r\n"
            "\tversion\t10.12.0  \r\n\tsdk 26.0\r\n"}
        result = self.verify()
        self.assertIn(f"{OUTPUTS[-1]} (x86_64), minimum macOS 10.12.0", result.stdout)

    def test_missing_architecture_in_every_executable_is_rejected(self):
        for name in OUTPUTS:
            for architecture in ("x86_64", "arm64"):
                with self.subTest(name=name, architecture=architecture):
                    self.metadata[name]["architectures"] = [architecture]
                    self.assertIn("missing", self.verify(False).stderr)
                    self.metadata[name]["architectures"] = ["x86_64", "arm64"]

    def test_newer_os_in_either_slice_of_every_executable_is_rejected(self):
        for name in OUTPUTS:
            for architecture, wrong in (("x86_64", "10.13"), ("arm64", "12.0")):
                with self.subTest(name=name, architecture=architecture):
                    self.metadata[name]["minimum"][architecture] = wrong
                    self.assertIn("required target", self.verify(False).stderr)
                    self.metadata[name]["minimum"][architecture] = "10.12" if architecture == "x86_64" else "11.0"

    def test_missing_malformed_non_mac_and_unreadable_metadata_fail(self):
        first = self.metadata[OUTPUTS[0]]
        for field, value in (("malformed", True), ("platform", 2), ("failure", True)):
            with self.subTest(field=field):
                first[field] = value
                self.verify(False)
                del first[field]
        first["minimum"]["arm64"] = "10.12"
        self.assertIn("pre-Big-Sur", self.verify(False).stderr)
        first["minimum"]["arm64"] = "11.0"
        first["minimum"]["x86_64"] = "unknown"
        self.assertIn("Invalid macOS", self.verify(False).stderr)
        first["minimum"]["x86_64"] = "10.12"
        (self.build / OUTPUTS[0]).unlink()
        self.assertIn("Missing Mac executable", self.verify(False).stderr)

    def test_pre_project_defaults_and_explicit_target_override(self):
        prefix = (PROJECT / "CMakeLists.txt").read_text().split("include(FetchContent)", 1)[0]
        prefix = prefix.replace("LANGUAGES C CXX", "LANGUAGES NONE")
        prefix += '\nfile(WRITE "${CMAKE_BINARY_DIR}/mac-settings.txt" "${CMAKE_OSX_DEPLOYMENT_TARGET}|${CMAKE_OSX_ARCHITECTURES}")\n'
        source = self.root / "prefix"
        source.mkdir()
        (source / "CMakeLists.txt").write_text(prefix)
        for system, override, expected in (("Darwin", [], "10.12|arm64;x86_64"),
                                           ("Darwin", ["-DCMAKE_OSX_DEPLOYMENT_TARGET=14.0", "-DCMAKE_OSX_ARCHITECTURES=x86_64"], "14.0|x86_64"),
                                           ("Linux", [], "|"), ("Windows", [], "|")):
            with self.subTest(system=system, override=override):
                build = self.root / ("probe-" + system + str(len(override)))
                result = subprocess.run([CMAKE, "-S", str(source), "-B", str(build),
                                         "-DCMAKE_SYSTEM_NAME=" + system] + override,
                                        text=True, capture_output=True, timeout=15)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                self.assertEqual((build / "mac-settings.txt").read_text(), expected)


@unittest.skipUnless(shutil.which("c++"), "A C++ compiler is required")
class RuntimeBackendTests(unittest.TestCase):
    def test_protocol_files_and_full_bridge_with_both_backends(self):
        with tempfile.TemporaryDirectory(prefix="DCCI-runtime-backends-") as folder:
            root = Path(folder)
            for posix in (False, True):
                for name, sources in (("files", ["Tests/ReaperRuntimeFilesTests.cpp"]),
                                      ("bridge", ["Tests/ReaperBridgeMock.cpp", "Source/ReaperBridge.cpp"])):
                    with self.subTest(posix=posix, name=name):
                        executable = root / (name + str(posix))
                        flags = ["-DDCCI_TEST_POSIX_RUNTIME_FILES=1"] if posix else []
                        result = subprocess.run(["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-DDCCI_TEST_FILES=1"] + flags
                                                + [str(PROJECT / s) for s in sources] + ["-o", str(executable)],
                                                text=True, capture_output=True, timeout=45)
                        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                        args = [str(root / ("sandbox" + str(posix)))] if name == "files" else []
                        result = subprocess.run([str(executable)] + args, text=True, capture_output=True, timeout=15)
                        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    @unittest.skipUnless(shutil.which("nm") and sys.platform.startswith("linux"), "Linux symbol inspection is required")
    def test_posix_bridge_does_not_import_filesystem_runtime(self):
        with tempfile.TemporaryDirectory(prefix="DCCI-runtime-imports-") as folder:
            library = Path(folder) / "bridge.so"
            result = subprocess.run(["c++", "-std=c++17", "-fPIC", "-shared", "-DDCCI_TEST_POSIX_RUNTIME_FILES=1",
                                     str(PROJECT / "Source/ReaperBridge.cpp"), "-o", str(library)],
                                    text=True, capture_output=True, timeout=45)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            symbols = subprocess.run(["nm", "-u", "-C", str(library)], check=True,
                                     text=True, capture_output=True, timeout=15).stdout
            self.assertNotIn("filesystem", symbols)
            self.assertIn("rename", symbols)
            self.assertIn("mkdir", symbols)


@unittest.skipUnless(CMAKE and os.environ.get("DCCI_JUCE_TEST_SOURCE"), "Set DCCI_JUCE_TEST_SOURCE to JUCE 9.0.2")
class LegacySdkPatchTests(unittest.TestCase):
    def test_patch_is_repeatable_and_only_old_mac_integer_parsing_changes(self):
        relative = "modules/juce_audio_processors_headless/format_types/VST3_SDK/public.sdk/source/vst/moduleinfo/jsoncxx.h"
        with tempfile.TemporaryDirectory(prefix="DCCI-legacy-sdk-") as folder:
            root = Path(folder)
            header = root / relative
            header.parent.mkdir(parents=True)
            shutil.copyfile(Path(os.environ["DCCI_JUCE_TEST_SOURCE"]) / relative, header)
            original = header.read_text()
            command = [CMAKE, "-DDCCI_JUCE_SOURCE=" + str(root), "-P", str(PROJECT / "Source/PatchJUCEMacLegacy.cmake")]
            result = subprocess.run(command, capture_output=True, text=True, timeout=15)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            patched = header.read_bytes()
            result = subprocess.run(command, capture_output=True, text=True, timeout=15)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertEqual(patched, header.read_bytes())
            # Evaluate the actual replacement with a C++ preprocessor, retaining
            # exceptions and the SDK's existing fallback rather than masking API availability.
            condition = next(line for line in header.read_text().splitlines() if line.startswith("#if (defined(_MSC_VER)"))
            probe = root / "probe.cpp"
            probe.write_text(condition + "\nDCCI_CHARCONV\n#else\nDCCI_FALLBACK\n#endif\n")
            for flags, expected in ((["-D__APPLE__", "-D__ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__=101200"], "DCCI_FALLBACK"),
                                    (["-D__APPLE__", "-D__ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__=101400"], "DCCI_FALLBACK"),
                                    (["-D__APPLE__", "-D__ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__=101500"], "DCCI_CHARCONV"),
                                    (["-D__APPLE__", "-D__ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__=110000"], "DCCI_CHARCONV"),
                                    (["-D_MSC_VER=1940"], "DCCI_CHARCONV"), ([], "DCCI_CHARCONV")):
                with self.subTest(flags=flags):
                    result = subprocess.run(["c++", "-std=c++17", "-E", "-P"] + flags + [str(probe)],
                                            capture_output=True, text=True, timeout=15)
                    self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                    self.assertEqual(result.stdout.strip(), expected)
            header.write_text(original.replace("#if defined(_MSC_VER) || __has_include(<charconv>)", "#if ANCHOR_MOVED"))
            before = header.read_bytes()
            result = subprocess.run(command, capture_output=True, text=True, timeout=15)
            self.assertNotEqual(result.returncode, 0)
            self.assertEqual(before, header.read_bytes())


if __name__ == "__main__":
    unittest.main(verbosity=2)
