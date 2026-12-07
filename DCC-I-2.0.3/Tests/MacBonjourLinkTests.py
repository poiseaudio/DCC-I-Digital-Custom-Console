#!/usr/bin/env python3
"""Exercise the actual platform block; optionally link its API on an Apple SDK."""
import os
from pathlib import Path
import re
import shutil
import sys
import subprocess
import tempfile
import unittest

PROJECT = Path(__file__).resolve().parents[1]
CMAKE = shutil.which('cmake')
XCRUN = shutil.which('xcrun')

class MacBonjourLinkTests(unittest.TestCase):
    @unittest.skipUnless(CMAKE, 'CMake is required')
    def test_platform_link_configuration(self):
        source = (PROJECT / 'CMakeLists.txt').read_text()
        match = re.search(r'if\(APPLE\)\n\s+target_sources\(DCCI PRIVATE Source/LogicBridge/LogicDiscovery_mac\.cpp\).*?\nendif\(\)', source, re.S)
        self.assertIsNotNone(match, 'Actual Logic Bonjour platform block exists')
        block = match.group(0)
        for apple in (True, False):
            with self.subTest(apple=apple), tempfile.TemporaryDirectory() as directory:
                root = Path(directory)
                script = root / 'probe.cmake'
                script.write_text('''cmake_minimum_required(VERSION 3.22)
function(target_sources)
 file(APPEND "${CMAKE_CURRENT_LIST_DIR}/sources.txt" "${ARGV}")
endfunction()
function(target_link_libraries)
 file(APPEND "${CMAKE_CURRENT_LIST_DIR}/links.txt" "${ARGV}")
endfunction()
function(target_compile_definitions)
 file(APPEND "${CMAKE_CURRENT_LIST_DIR}/definitions.txt" "${ARGV}")
endfunction()
''' + 'set(APPLE ' + ('TRUE' if apple else 'FALSE') + ')\n' + block)
                result = subprocess.run([CMAKE, '-P', str(script)], capture_output=True, text=True, timeout=15)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                links = (root / 'links.txt').read_text() if (root / 'links.txt').exists() else ''
                self.assertNotIn('dns_sd', links)
                definitions = (root / 'definitions.txt').read_text()
                self.assertIn('JUCE_PLUGINHOST_AU=' + ('1' if apple else '0'), definitions)
                self.assertEqual((root / 'sources.txt').exists(), apple)
                if apple:
                    self.assertIn('LogicDiscovery_mac.cpp', (root / 'sources.txt').read_text())

    @unittest.skipUnless(sys.platform == 'darwin' and XCRUN, 'Actual Apple SDK required')
    def test_dns_sd_symbols_link_without_a_separate_library(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            source = root / 'bonjour.cpp'
            names = ('DNSServiceCreateConnection', 'DNSServiceRegisterRecord', 'DNSServiceRegister',
                     'DNSServiceRefDeallocate', 'DNSServiceRefSockFD', 'DNSServiceProcessResult')
            source.write_text('#include <dns_sd.h>\nint main() {\n' + ''.join(
                'auto volatile p%d = &%s; if (p%d == nullptr) return 1;\n' % (i, name, i)
                for i, name in enumerate(names)) + 'return 0;\n}\n')
            result = subprocess.run([XCRUN, '--sdk', 'macosx', 'clang++', '-std=c++17',
                                     str(source), '-o', str(root / 'bonjour')], capture_output=True, text=True, timeout=60)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

if __name__ == '__main__':
    unittest.main(verbosity=2)
