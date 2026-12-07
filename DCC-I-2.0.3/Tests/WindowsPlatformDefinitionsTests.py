"""Execute the actual pre-JUCE CMake configuration for each target platform."""
from pathlib import Path
import subprocess
import tempfile
import unittest

PROJECT = Path(__file__).resolve().parents[1]

class WindowsPlatformDefinitionsTests(unittest.TestCase):
    def definitions(self, system):
        # No compiler/SDK is needed to exercise directory definitions. Keep
        # the actual configuration prefix, substituting only language setup.
        source = (PROJECT / 'CMakeLists.txt').read_text().split('include(FetchContent)', 1)[0]
        source = source.replace('LANGUAGES C CXX', 'LANGUAGES NONE')
        source += '\nget_directory_property(definitions COMPILE_DEFINITIONS)\n'
        source += 'file(WRITE "${CMAKE_BINARY_DIR}/definitions.txt" "${definitions}")\n'
        with tempfile.TemporaryDirectory(prefix='DCCI-platform-definitions-') as folder:
            root = Path(folder)
            (root / 'CMakeLists.txt').write_text(source)
            build = root / 'build'
            result = subprocess.run(['cmake', '-S', str(root), '-B', str(build),
                                     '-DCMAKE_SYSTEM_NAME=' + system], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            return (build / 'definitions.txt').read_text().split(';')

    def test_windows_disables_sdk_min_max_macros_before_headers(self):
        self.assertIn('NOMINMAX=', self.definitions('Windows'))

    def test_mac_configuration_gets_no_windows_definitions(self):
        self.assertEqual(self.definitions('Darwin'), [''])

    def test_linux_configuration_gets_no_windows_definitions(self):
        self.assertEqual(self.definitions('Linux'), [''])

if __name__ == '__main__':
    unittest.main()
