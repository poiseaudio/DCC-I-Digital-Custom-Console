"""Check Windows clipping against bundled JUCE, idempotency and anchor safety."""
from pathlib import Path
import subprocess
import tarfile
import tempfile
import unittest

PROJECT = Path(__file__).resolve().parents[1]
RELATIVE = 'modules/juce_gui_extra/native/juce_HWNDComponent_windows.cpp'

def stock(root):
    target = root / RELATIVE
    target.parent.mkdir(parents=True)
    with tarfile.open(PROJECT / 'vendor/JUCE-9.0.2.tar.gz') as archive:
        member = next(m for m in archive.getmembers() if m.name.endswith('/' + RELATIVE))
        target.write_bytes(archive.extractfile(member).read())
    return target

def patch(root):
    return subprocess.run(['cmake', '-DDCCI_JUCE_SOURCE=' + str(root), '-P',
                           str(PROJECT / 'Source/PatchJUCEWindowsClipping.cmake')], text=True, capture_output=True)

class WindowsClippingTests(unittest.TestCase):
    def test_stock_and_repeat(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder); target = stock(root)
            result = patch(root); self.assertEqual(result.returncode, 0, result.stderr)
            modified = target.read_bytes()
            result = patch(root); self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(target.read_bytes(), modified)
            source = target.read_text()
            self.assertIn('visible.getIntersection (peer->getAreaCoveredBy (*parent))', source)
            self.assertIn('getLargestIntegerWithin()', source)
            self.assertIn('physical.translated (-area.getX(), -area.getY())', source)
            self.assertIn('SetWindowRgn (hwnd, region, FALSE)', source)
            self.assertIn('else DeleteObject (region)', source)
            self.assertIn('if (&comp != &owner && resized)', source)
            self.assertIn('DCCI native redraw batching v1', source)
            self.assertIn('if (dcciHosted) flagsToSend |= SWP_NOREDRAW;', source)
            self.assertIn('RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_NOERASE', source)
            self.assertIn('if (changed || wasMoved || wasResized)', source)
            # Keep the original window size/attachment/lifetime operations.
            self.assertIn('SetWindowPos (hwnd, nullptr, area.getX(), area.getY(), area.getWidth(), area.getHeight(), flagsToSend)', source)
            self.assertEqual(source.count('DestroyWindow (hwnd)'), 1)

    def test_upgrade_previous_private_build_copy(self):
        import re
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder); target = stock(root)
            script = (PROJECT / 'Source/PatchJUCEWindowsClipping.cmake').read_text()
            legacy = re.search(r'set\(legacy_bounds \[=\[(.*?)\]=\]\)', script, re.S).group(1)
            original = re.search(r'set\(stock_bounds \[=\[(.*?)\]=\]\)', script, re.S).group(1)
            watcher = re.search(r'set\(legacy_watcher \[=\[(.*?)\]=\]\)', script, re.S).group(1)
            source = target.read_text().replace(original, legacy).replace('    using ComponentMovementWatcher::componentMovedOrResized;', watcher)
            source = source.replace('    Component& owner;', '    Rectangle<int> lastClip;\n    bool haveClip = false;\n    Component& owner;')
            self.assertIn('SetWindowRgn (hwnd, region, TRUE)', source)
            target.write_text(source)
            result = patch(root); self.assertEqual(result.returncode, 0, result.stderr)
            updated = target.read_text()
            self.assertNotIn('SetWindowRgn (hwnd, region, TRUE)', updated)
            self.assertEqual(updated.count('Rectangle<int> lastClip;'), 1)
            self.assertEqual(updated.count('DCCI native redraw batching v1'), 1)
            result = patch(root); self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(target.read_text(), updated)

    def test_bad_anchor_leaves_source_unchanged(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder); target = stock(root)
            bad = target.read_text().replace('    using ComponentMovementWatcher::componentMovedOrResized;', '    changed_anchor();')
            target.write_text(bad)
            result = patch(root)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn('no clipping changes written', ' '.join(result.stderr.split()))
            self.assertEqual(target.read_text(), bad)

    def test_script_applies_patch_and_detects_moved_source(self):
        source = (PROJECT / 'Build-DCC-I-Windows.ps1').read_text()
        self.assertLess(source.index('Source\\PatchJUCEWindowsClipping.cmake'), source.index("'-G', $generator"))
        self.assertIn('CMAKE_HOME_DIRECTORY:INTERNAL=', source)
        self.assertIn('$sourceMoved = $oldSource -ine $newSource', source)
        self.assertIn('Move-Item -LiteralPath $buildDir -Destination $backup', source)

if __name__ == '__main__': unittest.main()
