#!/usr/bin/env python3
"""Exercise native wheel patch order, original JUCE anchors and repeat builds."""
from pathlib import Path
import hashlib
import subprocess
import tarfile
import tempfile
import unittest

PROJECT = Path(__file__).resolve().parents[1]
FILES = ["modules/juce_gui_extra/native/juce_NSViewComponent_mac.mm",
         "modules/juce_audio_processors/utilities/juce_NSViewComponentWithParent.h",
         "modules/juce_audio_processors/format_types/juce_VST3PluginFormat.cpp"]


def stock(destination):
    with tarfile.open(PROJECT / "vendor/JUCE-9.0.2.tar.gz") as archive:
        members = {m.name.split("/", 1)[-1]: m for m in archive.getmembers() if "/" in m.name}
        for relative in FILES:
            file = destination / relative
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_bytes(archive.extractfile(members[relative]).read())


def patch(destination, name):
    return subprocess.run(["cmake", f"-DDCCI_JUCE_SOURCE={destination}", "-P",
                           str(PROJECT / "Source" / f"{name}.cmake")], text=True, capture_output=True)


class WheelPatchTests(unittest.TestCase):
    def test_original_source_and_repeated_build(self):
        with tempfile.TemporaryDirectory(prefix="DCCI-wheel-patch-") as temporary:
            destination = Path(temporary)
            stock(destination)
            self.assertEqual(patch(destination, "PatchJUCENativeClipping").returncode, 0)
            result = patch(destination, "PatchJUCEHostedWheel")
            self.assertEqual(result.returncode, 0, result.stderr)
            hashes = [hashlib.sha256((destination / f).read_bytes()).digest() for f in FILES]
            self.assertEqual(patch(destination, "PatchJUCENativeClipping").returncode, 0)
            self.assertEqual(patch(destination, "PatchJUCEHostedWheel").returncode, 0)
            updated = (destination / FILES[0]).read_text()
            self.assertIn('DCCI horizontal chain wheel', updated)
            self.assertIn('DCCIChainHorizontal', updated)
            self.assertIn('DCCIChainWheel', updated)
            self.assertEqual(hashes, [hashlib.sha256((destination / f).read_bytes()).digest() for f in FILES])
            native = (destination / FILES[0]).read_text()
            self.assertIn("DCCIChainScrollTarget", native)
            self.assertIn("result == 1) return false", native)
            self.assertIn("NSEventModifierFlagShift", native)
            self.assertLess(native.index("[NSEvent removeMonitor:"), native.index("[view release];"))
            vst = (destination / FILES[2]).read_text()
            self.assertIn("IParameterFinder::iid", vst)
            self.assertIn("Component::mouseWheelMove (event, wheel)", vst)

    def test_missing_clipping_prerequisite_does_not_modify_source(self):
        with tempfile.TemporaryDirectory(prefix="DCCI-wheel-order-") as temporary:
            destination = Path(temporary)
            stock(destination)
            hashes = [(destination / f).read_bytes() for f in FILES]
            result = patch(destination, "PatchJUCEHostedWheel")
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("Apply PatchJUCENativeClipping", result.stderr)
            self.assertEqual(hashes, [(destination / f).read_bytes() for f in FILES])

    def test_changed_vst_anchor_is_rejected(self):
        with tempfile.TemporaryDirectory(prefix="DCCI-wheel-anchor-") as temporary:
            destination = Path(temporary)
            stock(destination)
            self.assertEqual(patch(destination, "PatchJUCENativeClipping").returncode, 0)
            vst = destination / FILES[2]
            source = vst.read_text().replace("setResizable (view->canResize() == kResultTrue, false);", "changed_anchor();")
            vst.write_text(source)
            result = patch(destination, "PatchJUCEHostedWheel")
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("Unexpected JUCE 9.0.2 VST3", result.stderr)
            self.assertEqual(source, vst.read_text())


if __name__ == "__main__":
    unittest.main()
