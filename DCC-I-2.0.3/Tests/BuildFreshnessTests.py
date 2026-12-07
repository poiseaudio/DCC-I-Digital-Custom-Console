#!/usr/bin/env python3
"""Exercise stale-output guards without installing or changing any real plugin."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import tarfile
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
CURRENT_UI = b"fixture\0Link group\0OUTPUT GAIN\0DAW CONTROLS LINKED\0All channels processed: \0Live plugin analyzer preview\0Hosted latency compensation: \0Put channel before\0Put channel after\0ui-preferences.xml\0Language changes apply to every DCC-I window.\0Pre-Space FX\0Link Controls\0Follow global layout\0Theme changes apply to every DCC-I window.\0DeEsser\0Jump to\0deesserFineRatio\0deesserFineKnee\0themeGold\0"
OLDER_UI = b"fixture\0Link group\0INDEPENDENT OUTPUT\0DAW CONTROLS LINKED\0"


@unittest.skipUnless(CMAKE, "CMake is required")
class BuildFreshnessTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="DCCI-freshness-")
        self.root = Path(self.temporary.name)
        self.source = self.root / "source kit"
        self.build = self.source / "build-mac-dcci"
        for relative in ("Source", "vendor"):
            (self.source / relative).mkdir(parents=True)
        shutil.copyfile(PROJECT / "Build-DCC-I.command", self.source / "Build-DCC-I.command")
        shutil.copyfile(PROJECT / "Source/VerifyDCCIBuild.cmake", self.source / "Source/VerifyDCCIBuild.cmake")
        (self.source / "CMakeLists.txt").write_text("project(DCCI VERSION 2.0.3 LANGUAGES C CXX)\n")
        (self.source / "Source/PluginProcessor.cpp").write_text("// fixture revision one\n")
        (self.source / "vendor/JUCE-9.0.2.tar.gz").write_bytes(b"fixture dependency fingerprint")
        for index, relative in enumerate(OUTPUTS):
            target = self.build / relative
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(CURRENT_UI if index < 3 else b"fixture helper")
        self.receipt = self.build / "DCCI-build.sha256"

    def tearDown(self):
        self.temporary.cleanup()

    def verify(self, mode, expected=0, source_signature=None):
        arguments = [CMAKE, f"-DDCCI_PROJECT_DIR={self.source}", f"-DDCCI_BUILD_DIR={self.build}",
                     f"-DDCCI_MODE={mode}"]
        if source_signature is not None:
            arguments.append(f"-DDCCI_EXPECTED_SOURCE={source_signature}")
        arguments += ["-P", str(self.source / "Source/VerifyDCCIBuild.cmake")]
        result = subprocess.run(arguments, text=True, capture_output=True, timeout=15)
        self.assertEqual(result.returncode == 0, expected == 0, result.stdout + result.stderr)
        return result

    def test_record_then_check_unchanged_source_and_outputs(self):
        self.verify("record")
        result = self.verify("check")
        self.assertIn("Verified current-source DCC-I build", result.stdout)
        self.assertEqual(len(self.receipt.read_text().splitlines()), 6)

    def test_missing_gold_theme_is_rejected(self):
        target = self.build / OUTPUTS[0]
        target.write_bytes(CURRENT_UI.replace(b"themeGold\0", b""))
        result = self.verify("record", expected=1)
        self.assertIn("still contains older UI code", result.stderr)

    def use_retained_identities(self):
        (self.source / "Source/UiBuildIdentity.h").write_text("// retained identity fixture\n")
        signature = self.verify("signature").stdout.strip()
        stamps = b"\0".join(("dcci-ui-v1:" + unit + ":" + signature).encode() for unit in ("editor", "settings", "prespace"))
        for relative in OUTPUTS[:3]:
            (self.build / relative).write_bytes(stamps)
        return stamps

    def test_retained_identities_accept_current_code_without_ui_label_strings(self):
        self.use_retained_identities()
        self.verify("record")
        self.verify("check")

    def test_missing_retained_identity_names_the_actual_component(self):
        stamps = self.use_retained_identities()
        for relative in OUTPUTS[:3]:
            with self.subTest(output=relative):
                target = self.build / relative
                target.write_bytes(stamps.replace(b"dcci-ui-v1:settings:", b"wrong:"))
                result = self.verify("record", expected=1)
                self.assertIn("compiled build identity for: settings", result.stderr)
                target.write_bytes(stamps)

    def test_retained_identity_from_different_source_is_rejected(self):
        self.use_retained_identities()
        (self.source / "Source/PluginProcessor.cpp").write_text("// changed source\n")
        result = self.verify("record", expected=1)
        self.assertIn("current compiled build identity", result.stderr)

    @unittest.skipUnless(shutil.which("g++") and shutil.which("strip") and sys.platform.startswith("linux"), "ELF optimizing toolchain required")
    def test_compiled_identity_survives_optimization_lto_and_stripping(self):
        identity = "a" * 64
        cpp = self.root / "identity.cpp"
        cpp.write_text('#include "' + str(PROJECT / "Source/UiBuildIdentity.h") + '"\n'
                       'DCCI_UI_BUILD_IDENTITY(editor)\nDCCI_UI_BUILD_IDENTITY(settings)\n'
                       'DCCI_UI_BUILD_IDENTITY(prespace)\nint main() { return 0; }\n')
        binary = self.root / "identity"
        result = subprocess.run([shutil.which("g++"), "-O3", "-flto", "-ffunction-sections", "-fdata-sections",
            '-DDCCI_UI_BUILD_HASH="' + identity + '"', str(cpp), "-Wl,--gc-sections", "-o", str(binary)],
            capture_output=True, text=True, timeout=60)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        subprocess.run([shutil.which("strip"), "--strip-all", str(binary)], check=True)
        for unit in ("editor", "settings", "prespace"):
            self.assertIn(("dcci-ui-v1:" + unit + ":" + identity).encode(), binary.read_bytes())

    def test_existing_outputs_without_a_receipt_are_rejected(self):
        result = self.verify("check", expected=1)
        self.assertIn("No verified DCC-I build receipt", result.stderr)

    def test_changed_source_is_rejected_even_with_an_older_timestamp(self):
        self.verify("record")
        changed = self.source / "Source/PluginProcessor.cpp"
        old_date = changed.stat().st_mtime - 86400
        changed.write_text("// fixture revision two\n")
        os.utime(changed, (old_date, old_date))
        result = self.verify("check", expected=1)
        self.assertIn("does not match the current source contents", result.stderr)

    def test_timestamp_only_changes_do_not_invalidate_a_current_build(self):
        self.verify("record")
        changed = self.source / "Source/PluginProcessor.cpp"
        os.utime(changed, (1000000000, 1000000000))
        self.verify("check")

    def test_old_ui_cannot_be_recorded_in_any_plugin_format(self):
        for relative in OUTPUTS[:3]:
            with self.subTest(output=relative):
                target = self.build / relative
                target.write_bytes(OLDER_UI)
                result = self.verify("record", expected=1)
                self.assertIn("still contains older UI code", result.stderr)
                self.assertFalse(self.receipt.exists())
                target.write_bytes(CURRENT_UI)

    def test_pre_adaptation_outputs_are_rejected_in_all_formats(self):
        for relative in OUTPUTS[:3]:
            with self.subTest(output=relative):
                target = self.build / relative
                target.write_bytes(CURRENT_UI.replace(b"All channels processed: \0", b""))
                result = self.verify("record", expected=1)
                self.assertIn("still contains older UI code", result.stderr)
                self.assertFalse(self.receipt.exists())
                target.write_bytes(CURRENT_UI)

    def test_pre_preview_outputs_are_rejected_in_all_formats(self):
        for relative in OUTPUTS[:3]:
            with self.subTest(output=relative):
                target = self.build / relative
                target.write_bytes(CURRENT_UI.replace(b"Live plugin analyzer preview\0", b""))
                result = self.verify("record", expected=1)
                self.assertIn("still contains older UI code", result.stderr)
                self.assertFalse(self.receipt.exists())
                target.write_bytes(CURRENT_UI)

    def test_linker_merged_label_suffixes_are_accepted(self):
        for relative in OUTPUTS[:3]:
            (self.build / relative).write_bytes(
                CURRENT_UI.replace(b"\0Link group\0", b"\0Solo this channel when Solo is enabled in Link group\0"))
        self.verify("record")
        self.verify("check")

    def test_pre_latency_outputs_are_rejected_in_all_formats(self):
        for relative in OUTPUTS[:3]:
            with self.subTest(output=relative):
                target = self.build / relative
                target.write_bytes(CURRENT_UI.replace(b"Hosted latency compensation: \0", b""))
                result = self.verify("record", expected=1)
                self.assertIn("still contains older UI code", result.stderr)
                self.assertFalse(self.receipt.exists())
                target.write_bytes(CURRENT_UI)

    def test_incomplete_order_and_settings_markers_are_rejected_in_all_formats(self):
        for relative in OUTPUTS[:3]:
            for marker in (b"Put channel before\0", b"Put channel after\0", b"ui-preferences.xml\0",
                           b"Language changes apply to every DCC-I window.\0", b"Pre-Space FX\0", b"Link Controls\0", b"Follow global layout\0",
                           b"Theme changes apply to every DCC-I window.\0", b"DeEsser\0", b"Jump to\0", b"deesserFineRatio\0", b"deesserFineKnee\0themeGold\0"):
                with self.subTest(output=relative, marker=marker):
                    target = self.build / relative
                    target.write_bytes(CURRENT_UI.replace(marker, b""))
                    result = self.verify("record", expected=1)
                    self.assertIn("still contains older UI code", result.stderr)
                    self.assertFalse(self.receipt.exists())
                    target.write_bytes(CURRENT_UI)

    def test_changed_outputs_cannot_reuse_a_receipt(self):
        for relative in OUTPUTS:
            with self.subTest(output=relative):
                self.verify("record")
                target = self.build / relative
                original = target.read_bytes()
                target.write_bytes(original + b"\0changed output\0")
                result = self.verify("check", expected=1)
                self.assertIn("changed since the verified build", result.stderr)
                target.write_bytes(original)

    def test_source_changes_during_the_build_do_not_overwrite_the_receipt(self):
        self.verify("record")
        previous = self.receipt.read_bytes()
        signature = self.verify("signature").stdout.strip()
        (self.source / "Source/PluginProcessor.cpp").write_text("// changed during compilation\n")
        result = self.verify("record", expected=1, source_signature=signature)
        self.assertIn("source changed during the build", result.stderr)
        self.assertEqual(previous, self.receipt.read_bytes())

    def test_installation_check_reports_latency_and_order_revision_without_writes(self):
        installed = self.root / "installed fixture"
        paths = ("Library/Audio/Plug-Ins/Components/DCC-I.component",
                 "Library/Audio/Plug-Ins/VST3/DCC-I.vst3", "Applications/DCC-I.app")
        for text, latency, order in ((CURRENT_UI, "PRESENT", "PRESENT"),
                (CURRENT_UI.replace(b"Hosted latency compensation: \0", b"").replace(b"Put channel after\0ui-preferences.xml\0Language changes apply to every DCC-I window.\0", b""),
                 "NOT FOUND", "NOT BOTH FOUND")):
            for relative in paths:
                binary = installed / relative / "Contents/MacOS/DCC-I"
                binary.parent.mkdir(parents=True, exist_ok=True)
                binary.write_bytes(text)
            before = {str(p.relative_to(installed)): p.read_bytes() for p in installed.rglob("*") if p.is_file()}
            result = subprocess.run(["bash", str(PROJECT / "Check-DCC-I.command"), str(self.source), str(installed)],
                                    capture_output=True, text=True, timeout=15)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertEqual(result.stdout.count("Hosted latency compensation revision: " + latency), 3)
            self.assertEqual(result.stdout.count("Manual before/after channel submenus: " + order), 3)
            settings = "PRESENT" if text == CURRENT_UI else "NOT BOTH FOUND"
            self.assertEqual(result.stdout.count("2.0.3 Settings / languages / shared layout: " + settings), 3)
            after = {str(p.relative_to(installed)): p.read_bytes() for p in installed.rglob("*") if p.is_file()}
            self.assertEqual(before, after)

    def make_fake_toolchain(self, native_configure=False):
        tools = self.root / "fake tools"
        tools.mkdir()
        log = self.root / "build-calls.jsonl"
        cmake_script = f'''#!{sys.executable}
import json, pathlib, subprocess, sys
args = sys.argv[1:]
if "-P" in args and args[-1].endswith("VerifyDCCIBuild.cmake"):
    sys.exit(subprocess.run([{CMAKE!r}] + args).returncode)
if {native_configure!r} and args and args[0] == "-S":
    sys.exit(subprocess.run([{CMAKE!r}] + args).returncode)
if args and args[0] == "--build":
    with open({str(log)!r}, "a") as stream:
        stream.write(json.dumps(args) + "\\n")
    if "--clean-first" in args:
        for relative in {OUTPUTS[:3]!r}:
            target = pathlib.Path(args[1], relative)
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes({CURRENT_UI!r})
        for relative in {OUTPUTS[3:]!r}:
            target = pathlib.Path(args[1], relative)
            if not target.exists():
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_text('#!/bin/sh\\n[ "$1" = --self-test ]\\n')
                target.chmod(0o755)
sys.exit(0)
'''
        for name, contents in (("cmake", cmake_script), ("uname", "#!/bin/sh\necho Darwin\n"),
                               ("xcrun", "#!/bin/sh\nexit 0\n"), ("id", "#!/bin/sh\necho 501\n")):
            executable = tools / name
            executable.write_text(contents)
            executable.chmod(0o755)
        header = self.build / "juce-dcci-src/modules/juce_core/juce_core.h"
        header.parent.mkdir(parents=True)
        header.write_text("// already extracted fixture\n")
        worker = self.build / OUTPUTS[3]
        worker.write_text('#!/bin/sh\n[ "$1" = --self-test ]\n')
        worker.chmod(0o755)
        return tools, log, {**os.environ, "PATH": str(tools) + os.pathsep + os.environ["PATH"]}

    def prepare_native_cache_fixture(self):
        # Use real CMake caches/configuration, with no Mac SDK or JUCE compiler
        # required. Only native effect building is stubbed by the toolchain.
        (self.source / "CMakeLists.txt").write_text(
            "cmake_minimum_required(VERSION 3.22)\nproject(DCCI VERSION 2.0.3 LANGUAGES NONE)\n")
        tools, log, environment = self.make_fake_toolchain(native_configure=True)
        header = self.build / "juce-dcci-src/modules/juce_core/juce_core.h"
        with tarfile.open(self.source / "vendor/JUCE-9.0.2.tar.gz", "w:gz") as archive:
            archive.add(header, arcname="JUCE-9.0.2/modules/juce_core/juce_core.h")
        subprocess.run([CMAKE, "-S", str(self.source), "-B", str(self.build)],
                       check=True, capture_output=True, text=True, timeout=15)
        nested = self.build / "_deps/juce-build/tools/CMakeCache.txt"
        nested.parent.mkdir(parents=True, exist_ok=True)
        nested.write_text("old absolute helper paths\n")
        (self.build / "old-object.o").write_bytes(b"preserve previous object bytes")
        self.verify("record")
        return tools, log, environment

    def run_mac_fixture(self, environment, source=None):
        return subprocess.run(["bash", str((source or self.source) / "Build-DCC-I.command"),
                               "--build-only"], env=environment, cwd=self.root,
                              capture_output=True, text=True, timeout=20)

    def test_mac_launcher_overrides_machine_only_and_newer_os_cache(self):
        tools, log, environment = self.prepare_native_cache_fixture()
        subprocess.run([CMAKE, "-S", str(self.source), "-B", str(self.build),
                        "-DCMAKE_OSX_DEPLOYMENT_TARGET=26.0", "-DCMAKE_OSX_ARCHITECTURES=arm64"],
                       check=True, capture_output=True, text=True, timeout=15)
        result = self.run_mac_fixture(environment)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        cache = (self.build / "CMakeCache.txt").read_text()
        self.assertIn("CMAKE_OSX_DEPLOYMENT_TARGET:UNINITIALIZED=10.12", cache)
        self.assertIn("CMAKE_OSX_ARCHITECTURES:UNINITIALIZED=arm64;x86_64", cache)
        self.assertIn("Intel macOS Sierra 10.12+", result.stdout)

    def test_renamed_source_preserves_entire_build_and_configures_fresh(self):
        tools, log, environment = self.prepare_native_cache_fixture()
        before = {p.relative_to(self.build): p.read_bytes() for p in self.build.rglob("*") if p.is_file()}
        destination = self.root / "DCC-I 2.0.3 General"
        self.source.rename(destination)
        self.source = destination
        self.build = destination / "build-mac-dcci"
        self.receipt = self.build / "DCCI-build.sha256"
        result = self.run_mac_fixture(environment)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("Source or build folder moved/renamed", result.stdout)
        backups = list(destination.glob("build-mac-dcci.previous-*"))
        self.assertEqual(len(backups), 1)
        self.assertEqual(before, {p.relative_to(backups[0]): p.read_bytes()
                                 for p in backups[0].rglob("*") if p.is_file()})
        self.assertFalse((self.build / "old-object.o").exists())
        self.assertFalse((self.build / "_deps/juce-build/tools/CMakeCache.txt").exists())
        cache = (self.build / "CMakeCache.txt").read_text()
        self.assertIn("CMAKE_HOME_DIRECTORY:INTERNAL=" + str(destination), cache)
        self.assertIn("CMAKE_CACHEFILE_DIR:INTERNAL=" + str(self.build), cache)
        self.verify("check")
        again = self.run_mac_fixture(environment)
        self.assertEqual(again.returncode, 0, again.stdout + again.stderr)
        self.assertIn("verified incremental build", again.stdout)
        self.assertEqual(len(list(destination.glob("build-mac-dcci.previous-*"))), 1)
        calls = [json.loads(line) for line in log.read_text().splitlines()]
        self.assertEqual(["--clean-first" in call for call in calls], [True, False])

    def test_moved_build_directory_is_detected_when_source_still_matches(self):
        tools, log, environment = self.prepare_native_cache_fixture()
        cache = self.build / "CMakeCache.txt"
        contents = cache.read_text().replace("CMAKE_CACHEFILE_DIR:INTERNAL=" + str(self.build),
                                           "CMAKE_CACHEFILE_DIR:INTERNAL=" + str(self.root / "old build"))
        cache.write_text(contents)
        result = self.run_mac_fixture(environment)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        backups = list(self.source.glob("build-mac-dcci.previous-*"))
        self.assertEqual(len(backups), 1)
        self.assertEqual((backups[0] / "CMakeCache.txt").read_text(), contents)
        self.verify("check")

    def test_matching_real_cache_keeps_verified_incremental_build(self):
        tools, log, environment = self.prepare_native_cache_fixture()
        result = self.run_mac_fixture(environment)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("verified incremental build", result.stdout)
        self.assertEqual(list(self.source.glob("build-mac-dcci.previous-*")), [])
        self.assertTrue((self.build / "old-object.o").exists())
        calls = [json.loads(line) for line in log.read_text().splitlines()]
        self.assertEqual(len(calls), 1)
        self.assertNotIn("--clean-first", calls[0])

    def test_source_symlink_does_not_trigger_a_false_relocation(self):
        tools, log, environment = self.prepare_native_cache_fixture()
        alias = self.root / "DCC-I MAC shortcut"
        alias.symlink_to(self.source, target_is_directory=True)
        result = self.run_mac_fixture(environment, alias)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("verified incremental build", result.stdout)
        self.assertEqual(list(self.source.glob("build-mac-dcci.previous-*")), [])
        self.verify("check")

    def test_relocation_backups_do_not_overwrite_existing_entries(self):
        tools, log, environment = self.prepare_native_cache_fixture()
        cache = self.build / "CMakeCache.txt"
        cache.write_text(cache.read_text().replace("CMAKE_HOME_DIRECTORY:INTERNAL=" + str(self.source),
                                                  "CMAKE_HOME_DIRECTORY:INTERNAL=" + str(self.root / "old source")))
        date = tools / "date"
        date.write_text("#!/bin/sh\nprintf '20261010-235112\\n'\n")
        date.chmod(0o755)
        first = self.source / "build-mac-dcci.previous-20261010-235112"
        first.mkdir()
        (first / "keep.txt").write_text("keep existing backup")
        second = Path(str(first) + "-1")
        second.symlink_to(self.root / "missing backup target", target_is_directory=True)
        result = self.run_mac_fixture(environment)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual((first / "keep.txt").read_text(), "keep existing backup")
        self.assertTrue(second.is_symlink())
        self.assertTrue((Path(str(first) + "-2") / "old-object.o").is_file())
        self.verify("check")

    def test_incomplete_cache_is_preserved_before_fresh_configuration(self):
        tools, log, environment = self.prepare_native_cache_fixture()
        (self.build / "CMakeCache.txt").write_text("# interrupted old configuration\n")
        result = self.run_mac_fixture(environment)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        backups = list(self.source.glob("build-mac-dcci.previous-*"))
        self.assertEqual(len(backups), 1)
        self.assertEqual((backups[0] / "CMakeCache.txt").read_text(), "# interrupted old configuration\n")
        self.verify("check")

    def test_build_script_cleans_stale_outputs_then_keeps_verified_incremental_builds(self):
        tools, log, environment = self.make_fake_toolchain()
        for relative in OUTPUTS[:3]:
            (self.build / relative).write_bytes(OLDER_UI)
        command = ["bash", str(self.source / "Build-DCC-I.command"), "--build-only"]
        result = subprocess.run(command, env=environment, text=True, capture_output=True, timeout=20)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("cleaning compiled targets", result.stdout)
        self.verify("check")
        result = subprocess.run(command, env=environment, text=True, capture_output=True, timeout=20)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("verified incremental build", result.stdout)
        changed = self.source / "Source/PluginProcessor.cpp"
        changed.write_text("// new archive with an old modification date\n")
        os.utime(changed, (1000000000, 1000000000))
        result = subprocess.run(command, env=environment, text=True, capture_output=True, timeout=20)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        calls = [json.loads(line) for line in log.read_text().splitlines()]
        self.assertEqual(["--clean-first" in call for call in calls], [True, False, True])

    def test_use_build_installer_rejects_unverified_outputs_before_staging(self):
        tools, log, environment = self.make_fake_toolchain()
        plist_buddy = tools / "PlistBuddy"
        plist_buddy.write_text("#!/bin/sh\nexit 0\n")
        plist_buddy.chmod(0o755)
        packaging_log = self.root / "packaging-called"
        for name in ("pkgbuild", "productbuild", "ditto"):
            tool = tools / name
            tool.write_text(f'#!/bin/sh\necho invoked >> "{packaging_log}"\nexit 0\n')
            tool.chmod(0o755)
        script = (PROJECT / "Create-DCC-I-Installer.command").read_text().replace(
            "/usr/libexec/PlistBuddy", '"' + str(plist_buddy) + '"')
        installer = self.source / "Create-DCC-I-Installer.command"
        installer.write_text(script)
        result = subprocess.run(["bash", str(installer), "--use-build"], env=environment,
                                text=True, capture_output=True, timeout=20)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("No verified DCC-I build receipt", result.stderr)
        self.assertFalse(packaging_log.exists())

    def test_current_source_scanner_without_intel_slice_is_rejected_before_staging(self):
        tools, log, environment = self.make_fake_toolchain()
        shutil.copyfile(PROJECT / "Source/VerifyDCCIMacCompatibility.cmake",
                        self.source / "Source/VerifyDCCIMacCompatibility.cmake")
        # Run both real verification scripts, while retaining synthetic builds.
        cmake_tool = tools / "cmake"
        text = cmake_tool.read_text().replace('if "-P" in args and args[-1].endswith("VerifyDCCIBuild.cmake"):',
                                             'if "-P" in args and args[-1].endswith(("VerifyDCCIBuild.cmake", "VerifyDCCIMacCompatibility.cmake")):')
        cmake_tool.write_text(text)
        self.verify("record")
        for name, body in (("lipo", 'case "$2" in *DCCIScanWorker) echo arm64;; *) echo "x86_64 arm64";; esac'),
                           ("otool", 'echo "cmd LC_BUILD_VERSION"; echo "platform 1"; if [[ "$2" == x86_64 ]]; then echo "minos 10.12"; else echo "minos 11.0"; fi')):
            tool = tools / name
            tool.write_text("#!/bin/bash\n" + body + "\n")
            tool.chmod(0o755)
        plist_buddy = tools / "PlistBuddy"
        plist_buddy.write_text("#!/bin/sh\nexit 0\n")
        plist_buddy.chmod(0o755)
        packaging_log = self.root / "packaging-called"
        for name in ("pkgbuild", "productbuild", "ditto"):
            tool = tools / name
            tool.write_text(f'#!/bin/sh\necho invoked >> "{packaging_log}"\nexit 0\n')
            tool.chmod(0o755)
        script = (PROJECT / "Create-DCC-I-Installer.command").read_text().replace(
            "/usr/libexec/PlistBuddy", '"' + str(plist_buddy) + '"')
        installer = self.source / "Create-DCC-I-Installer.command"
        installer.write_text(script)
        result = subprocess.run(["bash", str(installer), "--use-build"], env=environment,
                                capture_output=True, text=True, timeout=20)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("DCCIScanWorker", result.stderr)
        self.assertIn("missing x86_64", result.stderr)
        self.assertFalse(packaging_log.exists())

    def test_current_legacy_intel_bridge_passes_packaging_gate(self):
        tools, log, environment = self.make_fake_toolchain()
        shutil.copyfile(PROJECT / "Source/VerifyDCCIMacCompatibility.cmake",
                        self.source / "Source/VerifyDCCIMacCompatibility.cmake")
        cmake_tool = tools / "cmake"
        cmake_tool.write_text(cmake_tool.read_text().replace(
            'if "-P" in args and args[-1].endswith("VerifyDCCIBuild.cmake"):',
            'if "-P" in args and args[-1].endswith(("VerifyDCCIBuild.cmake", "VerifyDCCIMacCompatibility.cmake")):'))
        self.verify("record")
        otool = f'''#!{sys.executable}
import sys
architecture = sys.argv[sys.argv.index("-arch") + 1]
if architecture == "x86_64" and sys.argv[-1].endswith("reaper_dcci.dylib"):
    print("Load command 0\\ncmd LC_ID_DYLIB\\ncurrent version 0.0.0\\ncompatibility version 0.0.0")
    print("Load command 1\\ncmd LC_VERSION_MIN_MACOSX\\nversion 10.12\\nsdk 26.0")
else:
    print("cmd LC_BUILD_VERSION\\nplatform 1\\nminos " + ("10.12" if architecture == "x86_64" else "11.0") + "\\nsdk 26.0")
'''
        packaging_log = self.root / "staging-called"
        tool_contents = (
            ("lipo", '#!/bin/sh\necho "x86_64 arm64"\n'),
            ("otool", otool),
            ("nm", '#!/bin/sh\necho "0000 T _ReaperPluginEntry"\n'),
            ("PlistBuddy", '#!/bin/sh\nexit 0\n'),
            ("pkgbuild", '#!/bin/sh\nexit 87\n'),
            ("productbuild", '#!/bin/sh\nexit 87\n'),
            # Stop at the first staging operation. No package or installation is made.
            ("ditto", f'#!/bin/sh\necho invoked > "{packaging_log}"\nexit 86\n'))
        for name, body in tool_contents:
            tool = tools / name
            tool.write_text(body)
            tool.chmod(0o755)
        script = (PROJECT / "Create-DCC-I-Installer.command").read_text().replace(
            "/usr/libexec/PlistBuddy", '"' + str(tools / "PlistBuddy") + '"')
        installer = self.source / "Create-DCC-I-Installer.command"
        installer.write_text(script)
        before = {name: (self.build / name).read_bytes() for name in OUTPUTS}
        result = subprocess.run(["bash", str(installer), "--use-build"], env=environment,
                                capture_output=True, text=True, timeout=20)
        self.assertEqual(result.returncode, 86, result.stdout + result.stderr)
        self.assertEqual(result.stdout.count("Mac compatibility:"), 10)
        self.assertIn("All five Mac executables", result.stdout)
        self.assertTrue(packaging_log.is_file())
        self.assertEqual(before, {name: (self.build / name).read_bytes() for name in OUTPUTS})


@unittest.skipUnless(CMAKE and shutil.which("cc"), "CMake and a C compiler are required")
class CompilerTimestampTests(unittest.TestCase):
    def test_clean_first_rebuilds_code_from_an_archive_with_older_dates(self):
        with tempfile.TemporaryDirectory(prefix="DCCI-compiler-dates-") as directory:
            root = Path(directory)
            source = root / "main.c"
            source.write_text('#include <stdio.h>\nint main(void) { puts("Link groups"); return 0; }\n')
            (root / "CMakeLists.txt").write_text(
                'cmake_minimum_required(VERSION 3.22)\nproject(TimestampFixture LANGUAGES C)\n'
                'add_executable(TimestampFixture main.c)\n')
            build = root / "build"
            def run(arguments):
                return subprocess.run(arguments, check=True, capture_output=True, text=True, timeout=30)
            run([CMAKE, "-S", str(root), "-B", str(build)])
            run([CMAKE, "--build", str(build)])
            executable = build / ("TimestampFixture.exe" if os.name == "nt" else "TimestampFixture")
            self.assertEqual(run([str(executable)]).stdout.strip(), "Link groups")
            old_date = source.stat().st_mtime - 86400
            source.write_text('#include <stdio.h>\nint main(void) { puts("Link group"); return 0; }\n')
            os.utime(source, (old_date, old_date))
            run([CMAKE, "--build", str(build)])
            self.assertEqual(run([str(executable)]).stdout.strip(), "Link groups")
            run([CMAKE, "--build", str(build), "--clean-first"])
            self.assertEqual(run([str(executable)]).stdout.strip(), "Link group")


if __name__ == "__main__":
    unittest.main(verbosity=2)
