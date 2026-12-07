#!/usr/bin/env python3
"""Run cleanup against marked temporary filesystems; never uninstall the host."""
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
import xml.etree.ElementTree as ET

PROJECT = Path(__file__).resolve().parents[1]
UNINSTALLER = PROJECT / "Uninstall-DCC-I.command"


class CleanupTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="DCCI-cleanup-tests-")
        self.root = Path(self.temporary.name)
        (self.root / ".dcci-uninstall-fixture").touch()

    def tearDown(self):
        self.temporary.cleanup()

    def write(self, relative, value="owned"):
        path = self.root / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(value)
        return path

    def run_cleanup(self, *options, expected=0):
        env = {**os.environ, "DCCI_UNINSTALL_TEST_ROOT": str(self.root)}
        result = subprocess.run(["bash", str(UNINSTALLER), *options], env=env,
                                text=True, capture_output=True, timeout=8)
        self.assertEqual(result.returncode, expected, result.stdout + result.stderr)
        return result.stdout

    def seed(self):
        owned = []
        preserved = []
        for base, applications in [("Library", "Applications"),
                                   ("Users/first/Library", "Users/first/Applications"),
                                   ("Users/second user/Library", "Users/second user/Applications")]:
            for path in [f"{base}/Audio/Plug-Ins/VST3/DCC-I.vst3/Contents/MacOS/DCC-I",
                         f"{base}/Audio/Plug-Ins/Components/DCC-I.component/Contents/MacOS/DCC-I",
                         f"{applications}/DCC-I.app/Contents/MacOS/DCC-I",
                         f"{base}/Application Support/Poise Audio/DCC-I/DCCIScanWorker",
                         f"{base}/Application Support/Poise Audio/DCC-I/known-plugins.xml",
                         f"{base}/Application Support/Poise Audio/DCC-I/ScanTemp/scan.xml",
                         f"{base}/Application Support/Poise Audio/DCC-I/shutdown-3.0.13-old.log",
                         f"{base}/Application Support/Poise Audio/DCC-I.settings",
                         f"{base}/DCC-I/known-plugins.xml",
                         f"{base}/Application Support/REAPER/UserPlugins/reaper_dcci.dylib",
                         f"{base}/Application Support/REAPER/Scripts/DCCI-Reaper-Bridge.lua",
                         f"{base}/Preferences/audio.poise.dcci.plugin.plist",
                         f"{base}/Caches/audio.poise.dcci.plugin/cache.data",
                         f"{base}/Saved Application State/audio.poise.dcci.plugin.savedState/data",
                         f"{base}/Logs/DiagnosticReports/DCC-I-old.ips"]:
                owned.append(self.write(path))
            for path in [f"{base}/Audio/Plug-Ins/VST3/OtherEffect.vst3/keep",
                         f"{base}/Application Support/REAPER/reaper.ini",
                         f"{base}/Application Support/OtherApp/keep",
                         f"{base}/Preferences/audio.other.plugin.plist"]:
                preserved.append(self.write(path, "keep"))
        owned.append(self.write("Applications/Uninstall DCC-I.command"))
        owned.append(self.write("private/var/folders/aa/bb/C/audio.poise.dcci.plugin/temp"))
        preserved.append(self.write("Users/first/Documents/My session.rpp", "keep"))
        return owned, preserved

    def test_all_users_cleanup_preserves_other_software_and_projects(self):
        owned, preserved = self.seed()
        self.run_cleanup()
        self.assertTrue(all(not p.exists() for p in owned))
        self.assertTrue(all(p.read_text() == "keep" for p in preserved))
        self.run_cleanup()  # Repeat uninstall is harmless.

    def test_upgrade_removes_only_old_account_binaries(self):
        self.seed()
        self.run_cleanup("--remove-legacy-binaries-only")
        self.assertFalse((self.root / "Users/first/Applications/DCC-I.app").exists())
        self.assertFalse((self.root / "Users/second user/Library/Audio/Plug-Ins/VST3/DCC-I.vst3").exists())
        self.assertTrue((self.root / "Applications/DCC-I.app").exists())
        self.assertTrue((self.root / "Users/first/Library/Application Support/Poise Audio/DCC-I/known-plugins.xml").exists())
        self.assertTrue((self.root / "Users/first/Library/DCC-I/known-plugins.xml").exists())

    def test_check_mode_never_deletes_files(self):
        owned, _ = self.seed()
        self.run_cleanup("--check-running-only")
        self.assertTrue(all(p.exists() for p in owned))

    def test_upgrade_normalizes_the_mac_system_var_alias(self):
        self.seed()
        legacy = self.write("private/var/root/Library/Application Support/REAPER/UserPlugins/reaper_dcci.dylib")
        preserved = self.write("private/var/root/Library/Application Support/REAPER/reaper.ini", "keep")
        (self.root / "var").symlink_to("private/var", target_is_directory=True)
        output = self.run_cleanup("--remove-legacy-binaries-only")
        self.assertFalse(legacy.exists())
        self.assertEqual(preserved.read_text(), "keep")
        self.assertTrue((self.root / "Library/Application Support/REAPER/UserPlugins/reaper_dcci.dylib").exists())
        self.assertNotIn("Skipped symlinked parent", output)
        self.run_cleanup("--remove-legacy-binaries-only")

    def test_uninstall_cleans_the_canonical_root_profile(self):
        legacy = self.write("private/var/root/Library/Application Support/REAPER/UserPlugins/reaper_dcci.dylib")
        cache = self.write("private/var/root/Library/Application Support/Poise Audio/DCC-I/known-plugins.xml")
        preserved = self.write("private/var/root/Library/Application Support/REAPER/reaper.ini", "keep")
        (self.root / "var").symlink_to("private/var", target_is_directory=True)
        self.run_cleanup()
        self.assertFalse(legacy.exists() or cache.exists())
        self.assertTrue((self.root / "var").is_symlink())
        self.assertEqual(preserved.read_text(), "keep")

    def test_foreign_var_alias_is_still_rejected(self):
        protected = self.write("external/var/root/Library/Application Support/REAPER/UserPlugins/reaper_dcci.dylib", "keep")
        (self.root / "private/var/root").mkdir(parents=True)
        (self.root / "var").symlink_to("external/var", target_is_directory=True)
        output = self.run_cleanup("--remove-legacy-binaries-only", expected=1)
        self.assertIn("Skipped symlinked parent", output)
        self.assertEqual(protected.read_text(), "keep")

    def test_optional_download_cleanup_is_scoped(self):
        kit = self.write("Users/first/Downloads/DCC-I-2.0.3-SourceKit.zip")
        project = self.write("Users/first/Downloads/DCC-I-2.0.3/CMakeLists.txt", "project(DCCI VERSION 2.0.3 LANGUAGES C CXX)\n")
        keep = self.write("Users/first/Desktop/DCC-I-2.0.3/CMakeLists.txt", "project(OtherApp VERSION 1.0)\n")
        self.run_cleanup()
        self.assertTrue(kit.exists() and project.exists())
        self.run_cleanup("--include-downloads")
        self.assertFalse(kit.exists() or project.exists())
        self.assertTrue(keep.exists())

    def test_parent_symlink_cannot_delete_outside_the_profile(self):
        outside = self.root / "external"
        protected = self.write("external/Audio/Plug-Ins/VST3/DCC-I.vst3/keep", "keep")
        home = self.root / "Users/linked"
        home.mkdir(parents=True)
        (home / "Library").symlink_to(outside, target_is_directory=True)
        output = self.run_cleanup(expected=1)
        self.assertIn("Skipped symlinked parent", output)
        self.assertEqual(protected.read_text(), "keep")

    def test_named_bundle_symlink_is_removed_without_deleting_its_target(self):
        target = self.write("external/keep", "keep")
        bundle = self.root / "Library/Audio/Plug-Ins/VST3/DCC-I.vst3"
        bundle.parent.mkdir(parents=True)
        bundle.symlink_to(target.parent, target_is_directory=True)
        self.run_cleanup()
        self.assertFalse(bundle.is_symlink())
        self.assertEqual(target.read_text(), "keep")

    def test_unmarked_test_filesystem_is_rejected(self):
        (self.root / ".dcci-uninstall-fixture").unlink()
        keep = self.write("Applications/DCC-I.app/keep", "keep")
        self.run_cleanup(expected=2)
        self.assertTrue(keep.exists())

    def test_system_payload_and_domain(self):
        source = (PROJECT / "Create-DCC-I-Installer.command").read_text()
        self.assertNotIn("payload_home", source)
        self.assertNotIn("$HOME/Library", source)
        self.assertIn('"$staging/Applications/DCC-I.app"', source)
        self.assertIn('"$staging/Library/Audio/Plug-Ins/VST3/DCC-I.vst3"', source)
        self.assertIn('"$staging/Library/Audio/Plug-Ins/Components/DCC-I.component"', source)
        self.assertIn('"$staging/Applications/Uninstall DCC-I.command"', source)
        xml = source.split("<<'XML'\n", 1)[1].split("\nXML", 1)[0]
        distribution = ET.fromstring(xml)
        self.assertEqual(distribution.find("domains").get("enable_currentUserHome"), "false")
        self.assertEqual(distribution.find("domains").get("enable_localSystem"), "true")
        self.assertEqual(distribution.find("options").get("rootVolumeOnly"), "true")
        self.assertEqual(distribution.find("volume-check/allowed-os-versions/os-version").get("min"), "10.12")


class PackageHookTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="DCCI-package-hooks-")
        self.root = Path(self.temporary.name)
        (self.root / ".dcci-uninstall-fixture").touch()
        self.scripts = self.root / "package-scripts"
        self.scripts.mkdir()
        for name in ("preinstall", "postinstall"):
            shutil.copyfile(PROJECT / "InstallerScripts" / name, self.scripts / name)
        shutil.copyfile(UNINSTALLER, self.scripts / UNINSTALLER.name)

    def tearDown(self):
        self.temporary.cleanup()

    def write(self, relative, contents="owned"):
        path = self.root / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(contents)
        return path

    def seed_payload(self, scanner_exit=0):
        self.write("Library/Application Support/REAPER/UserPlugins/reaper_dcci.dylib", "shared bridge")
        worker = self.write("Library/Application Support/Poise Audio/DCC-I/DCCIScanWorker",
                            '#!/bin/bash\n[[ "${1:-}" == --self-test ]] || exit 99\n'
                            'echo checked > "$DCCI_UNINSTALL_TEST_ROOT/scanner-checked"\n'
                            f'exit {scanner_exit}\n')
        worker.chmod(0o755)

    def run_hook(self, name, expected=0, target="/"):
        result = subprocess.run(["bash", str(self.scripts / name), "package.pkg", "/", target],
                                env={**os.environ, "DCCI_UNINSTALL_TEST_ROOT": str(self.root)},
                                text=True, capture_output=True, timeout=8)
        self.assertEqual(result.returncode, expected, result.stdout + result.stderr)
        return result

    def test_preinstall_checks_without_removing_the_payload(self):
        self.seed_payload()
        self.run_hook("preinstall")
        self.assertTrue((self.root / "Library/Application Support/REAPER/UserPlugins/reaper_dcci.dylib").exists())
        self.assertFalse((self.root / "scanner-checked").exists())

    def test_preinstall_rejects_an_inactive_target_volume(self):
        result = self.run_hook("preinstall", expected=1, target="/Volumes/Other")
        self.assertIn("active macOS system volume", result.stdout)

    def test_postinstall_upgrades_the_root_alias_and_existing_accounts(self):
        self.seed_payload()
        preferences = self.write("Users/first user/Library/Application Support/REAPER/reaper.ini", "keep")
        legacy = self.write("private/var/root/Library/Application Support/REAPER/UserPlugins/reaper_dcci.dylib", "legacy bridge")
        (self.root / "var").symlink_to("private/var", target_is_directory=True)
        (self.root / "Users/new user/Library").mkdir(parents=True)
        result = self.run_hook("postinstall")
        bridge = self.root / "Users/first user/Library/Application Support/REAPER/UserPlugins/reaper_dcci.dylib"
        self.assertTrue(bridge.is_symlink())
        self.assertEqual(bridge.resolve().read_text(), "shared bridge")
        self.assertEqual(preferences.read_text(), "keep")
        self.assertFalse(legacy.exists() or legacy.is_symlink())
        self.assertFalse((self.root / "Users/new user/Library/Application Support/REAPER").exists())
        self.assertTrue((self.root / "scanner-checked").exists())
        self.assertIn("installation scripts completed", result.stdout)

    def test_an_unwritable_optional_profile_does_not_fail_the_package(self):
        self.seed_payload()
        blocked = self.write("Users/blocked/Library/Application Support/REAPER/UserPlugins", "keep")
        result = self.run_hook("postinstall")
        self.assertIn("could not add the REAPER bridge", result.stderr)
        self.assertEqual(blocked.read_text(), "keep")
        self.assertTrue((self.root / "scanner-checked").exists())

    def test_scanner_failure_is_reported_with_its_exit_code(self):
        self.seed_payload(scanner_exit=37)
        result = self.run_hook("postinstall", expected=37)
        self.assertIn("checking the installed scanner", result.stdout)
        self.assertIn("DCC-I postinstall failed at line", result.stderr)
        self.assertIn("exit 37", result.stderr)


class NativePatchTests(unittest.TestCase):
    @unittest.skipUnless(shutil.which("cmake") and os.environ.get("DCCI_JUCE_TEST_SOURCE"),
                         "Set DCCI_JUCE_TEST_SOURCE to the JUCE 9.0.2 source to check its patches")
    def test_patch_anchors_and_idempotence(self):
        files = ["modules/juce_gui_extra/native/juce_NSViewComponent_mac.mm",
                 "modules/juce_audio_processors/utilities/juce_NSViewComponentWithParent.h"]
        with tempfile.TemporaryDirectory(prefix="DCCI-native-patch-") as folder:
            destination = Path(folder)
            for relative in files:
                target = destination / relative
                target.parent.mkdir(parents=True)
                shutil.copyfile(Path(os.environ["DCCI_JUCE_TEST_SOURCE"]) / relative, target)
            command = ["cmake", f"-DDCCI_JUCE_SOURCE={destination}", "-P",
                       str(PROJECT / "Source/PatchJUCENativeClipping.cmake")]
            subprocess.run(command, check=True, capture_output=True)
            before = [hashlib.sha256((destination / f).read_bytes()).digest() for f in files]
            subprocess.run(command, check=True, capture_output=True)
            self.assertEqual(before, [hashlib.sha256((destination / f).read_bytes()).digest() for f in files])
            attachment = (destination / files[0]).read_text()
            self.assertIn("[peerView addSubview: clipView]", attachment)
            self.assertNotIn("[peerView addSubview: view]", attachment)
            self.assertIn("visibleArea.getIntersection", attachment)
            self.assertIn("[clipView release]", attachment)


if __name__ == "__main__":
    unittest.main(verbosity=2)
