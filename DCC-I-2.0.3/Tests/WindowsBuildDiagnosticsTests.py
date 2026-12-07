"""Run the launcher with isolated native-tool fixtures; no installed files change."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

PROJECT = Path(__file__).resolve().parents[1]
POWERSHELL = shutil.which('pwsh') or shutil.which('powershell.exe')

@unittest.skipUnless(POWERSHELL and os.name != 'nt', 'Native-tool fixtures use POSIX executables; PowerShell is required')
class WindowsBuildDiagnosticsTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='DCCI-windows-logging-')
        self.root = Path(self.temp.name)
        self.project = self.root / 'source kit [fixture]'
        self.project.mkdir()
        # Bypass only the platform check to run the actual Windows launcher on
        # Linux with tool fixtures. Compiler/generator/install tests need Windows.
        source = (PROJECT / 'Build-DCC-I-Windows.ps1').read_text()
        source = source.replace("if ([Environment]::OSVersion.Platform -ne [PlatformID]::Win32NT)", 'if ($false)')
        self.script = self.project / 'Build-DCC-I-Windows.ps1'
        self.script.write_text(source)
        (self.project / 'Source').mkdir()
        (self.project / 'Source/Fixture.cpp').write_text('// fixture source v1\n')
        (self.project / 'CMakeLists.txt').write_text('# fixture project\n')
        (self.project / 'DCC-I-Windows.iss').write_text('; fixture installer\n')
        (self.project / 'vendor').mkdir()
        (self.project / 'vendor/JUCE-9.0.2.tar.gz').write_bytes(b'fixture vendor input')
        original = self.root / 'JUCE'
        (original / 'modules/juce_core').mkdir(parents=True)
        (original / 'CMakeLists.txt').write_text('# fixture\n')
        (original / 'modules/juce_core/juce_core.h').write_text('// fixture\n')
        self.tools = self.root / 'tools'; self.tools.mkdir()
        self.env = dict(os.environ, PATH=str(self.tools) + os.pathsep + os.environ['PATH'])
        self.env['ProgramFiles(x86)'] = str(self.root / 'program files')
        self.env['USERPROFILE'] = str(self.root / 'profile')
        self.calls = self.root / 'native-calls.jsonl'
        self.env['DCCI_FIXTURE_CALLS'] = str(self.calls)
        self.env['_CL_'] = '/DUSER_BUILD_FLAG'
        self.env['CMAKE_BUILD_PARALLEL_LEVEL'] = '9'
        vswhere = Path(self.env['ProgramFiles(x86)']) / 'Microsoft Visual Studio/Installer/vswhere.exe'
        vswhere.parent.mkdir(parents=True)
        vswhere.write_text('#!' + sys.executable + '\nprint(' + repr(json.dumps([{'installationVersion':'18.0.0', 'installationPath':str(self.root / 'VS fixture')}])) + ')\n')
        vswhere.chmod(0o755)
        cmake = self.tools / 'cmake.exe'
        cmake.write_text('#!' + sys.executable + '\n' + r"""
import json, os, pathlib, sys
args = sys.argv[1:]
with open(os.environ['DCCI_FIXTURE_CALLS'], 'a') as f:
    f.write(json.dumps({'args':args, 'compiler_tail':os.environ.get('_CL_'),
                       'parallel':os.environ.get('CMAKE_BUILD_PARALLEL_LEVEL')})+'\n')
if '--help' in args:
    print('Visual Studio 18 2026'); sys.exit(0)
if '-P' in args:
    print('Fixture patch ready'); sys.exit(0)
if '-S' in args:
    if os.environ.get('FAIL_STAGE') == 'configure':
        print('CMake Error at CMakeLists.txt:9 (message):', file=sys.stderr)
        print('  fixture configure failure', file=sys.stderr)
        sys.exit(1)
    print('Fixture configured'); sys.exit(0)
if '--build' in args:
    print('PluginHost.cpp(1567,10): warning C4996: fixture nonfatal warning')
    stage = os.environ.get('FAIL_STAGE', '')
    if stage == 'build':
        print('PluginHost.cpp(101,7): error C2664: fixture compiler failure')
        print('  fixture compiler context')
        print('PluginHost.cpp(1995,14): warning C4996: later unrelated warning')
        sys.exit(1)
    if stage == 'unknown':
        print('fixture unusual failure without compiler error code'); sys.exit(3)
    if stage == 'edit':
        source=pathlib.Path(args[args.index('--build')+1]).parent/'Source/Fixture.cpp'
        source.write_text('// edited during compilation\n')
    b = pathlib.Path(args[args.index('--build')+1])
    for p in ('DCCI_artefacts/Release/VST3/DCC-I.vst3/Contents/x86_64-win/DCC-I.vst3',
              'DCCI_artefacts/Release/Standalone/DCC-I.exe', 'Release/reaper_dcci.dll'):
        f=b/p;f.parent.mkdir(parents=True,exist_ok=True);f.write_text('fixture')
    w=b/'DCCIScanWorker_artefacts/Release/DCCIScanWorker.exe'
    w.parent.mkdir(parents=True,exist_ok=True)
    w.write_text('#!' + sys.executable + '\nprint("Fixture scanner passed")\n')
    w.chmod(0o755)
    sys.exit(0)
raise SystemExit('Unexpected fixture command: '+repr(args))
""")
        cmake.chmod(0o755)

    def tearDown(self): self.temp.cleanup()

    def run_build(self, stage=''):
        env = dict(self.env, FAIL_STAGE=stage)
        result = subprocess.run([POWERSHELL, '-NoProfile', '-NonInteractive', '-File', str(self.script), '-BuildOnly'],
            capture_output=True, text=True, env=env, timeout=20)
        output = result.stdout + result.stderr
        log = self.project / 'DCC-I-Windows-build.log'
        self.assertTrue(log.is_file(), output)
        return result.returncode, output, log.read_text(encoding='utf-8-sig')

    def test_compiler_failure_is_repeated_after_nonfatal_warnings(self):
        code, output, log = self.run_build('build')
        self.assertNotEqual(code, 0, output)
        self.assertIn('FIRST BUILD ERROR:', output)
        summary = output.split('FIRST BUILD ERROR:',1)[1]
        self.assertTrue(summary.lstrip().startswith('PluginHost.cpp(101,7): error C2664:'), summary)
        self.assertIn('fixture compiler context', summary)
        self.assertIn('warning C4996', log)
        self.assertIn('error C2664', log)
        self.assertIn('Full build log:', output)
        self.assertNotIn('Fixture scanner passed', output)

    def test_cmake_stderr_failure_is_logged_and_repeated(self):
        code, output, log = self.run_build('configure')
        self.assertNotEqual(code, 0, output)
        self.assertIn('FIRST BUILD ERROR:', output)
        self.assertIn('CMake Error at CMakeLists.txt:9', output.split('FIRST BUILD ERROR:',1)[1])
        self.assertIn('fixture configure failure', log)
        self.assertNotIn('Building DCC-I VST3', output)

    def test_warnings_alone_succeed_and_close_the_log(self):
        code, output, log = self.run_build()
        self.assertEqual(code, 0, output)
        self.assertIn('Fixture scanner passed', output)
        self.assertIn('Build-only requested', output)
        self.assertNotIn('FIRST BUILD ERROR:', output)
        self.assertIn('warning C4996', log)
        self.assertIn('PowerShell transcript end', log)
        self.assertFalse((self.project/'DCC-I-1.0.3-Windows-x64-Setup.exe').exists())

    def test_unusual_failure_preserves_exit_status_and_log_location(self):
        code, output, log = self.run_build('unknown')
        self.assertNotEqual(code, 0, output)
        self.assertIn('exited with code 3', output)
        self.assertIn('Full build log:', output)
        self.assertNotIn('FIRST BUILD ERROR:', output)
        self.assertIn('fixture unusual failure', log)

    def build_calls(self):
        calls = [json.loads(line) for line in self.calls.read_text().splitlines()]
        return [call for call in calls if '--build' in call['args']]

    def test_source_contents_force_a_rebuild_even_with_older_timestamps(self):
        code, output, _ = self.run_build()
        self.assertEqual(code, 0, output)
        self.assertIn('--clean-first', self.build_calls()[-1]['args'])
        code, output, _ = self.run_build()
        self.assertEqual(code, 0, output)
        self.assertNotIn('--clean-first', self.build_calls()[-1]['args'])
        source = self.project / 'Source/Fixture.cpp'
        source.write_text('// fixture source v2\n')
        os.utime(source, (1000000000, 1000000000))
        code, output, _ = self.run_build()
        self.assertEqual(code, 0, output)
        self.assertIn('--clean-first', self.build_calls()[-1]['args'])
        os.utime(source, None)
        code, output, _ = self.run_build()
        self.assertEqual(code, 0, output)
        self.assertNotIn('--clean-first', self.build_calls()[-1]['args'])

    def test_failed_build_cannot_keep_a_verified_receipt(self):
        code, output, _ = self.run_build()
        self.assertEqual(code, 0, output)
        receipt = self.project / 'build-windows-dcci/DCCI-Windows-build.sha256'
        self.assertTrue(receipt.is_file())
        code, output, _ = self.run_build('build')
        self.assertNotEqual(code, 0, output)
        self.assertFalse(receipt.exists())
        code, output, _ = self.run_build()
        self.assertEqual(code, 0, output)
        self.assertIn('--clean-first', self.build_calls()[-1]['args'])

    def test_source_edit_during_build_stops_before_receipt_and_packaging(self):
        code, output, _ = self.run_build('edit')
        self.assertNotEqual(code, 0, output)
        self.assertIn('source changed during compilation', output)
        self.assertFalse((self.project / 'build-windows-dcci/DCCI-Windows-build.sha256').exists())

    def test_all_native_build_steps_have_bounded_compiler_parallelism(self):
        code, output, _ = self.run_build()
        self.assertEqual(code, 0, output)
        calls = [json.loads(line) for line in self.calls.read_text().splitlines()]
        configure = next(call for call in calls if '-S' in call['args'])
        self.assertEqual(configure['compiler_tail'], '/DUSER_BUILD_FLAG /MP1')
        self.assertEqual(configure['parallel'], '1')
        build = self.build_calls()[-1]
        self.assertEqual(build['args'][build['args'].index('--parallel') + 1], '1')
        self.assertEqual(build['compiler_tail'], configure['compiler_tail'])

    def assert_caller_environment_restored(self, stage):
        caller = self.root / 'caller.ps1'
        caller.write_text("""
$failed = $false
try { & (Join-Path $PSScriptRoot 'source kit [fixture]/Build-DCC-I-Windows.ps1') -BuildOnly }
catch { $failed = $true }
Write-Output "RESTORED_COMPILER=$env:_CL_"
Write-Output "RESTORED_PARALLEL=$env:CMAKE_BUILD_PARALLEL_LEVEL"
if ($failed) { exit 1 }
""")
        result = subprocess.run([POWERSHELL, '-NoProfile', '-NonInteractive', '-File', str(caller)],
                                capture_output=True, text=True, timeout=20,
                                env=dict(self.env, FAIL_STAGE=stage))
        output = result.stdout + result.stderr
        self.assertEqual(result.returncode, 1 if stage else 0, output)
        self.assertIn('RESTORED_COMPILER=/DUSER_BUILD_FLAG', output)
        self.assertIn('RESTORED_PARALLEL=9', output)

    def test_callers_compiler_environment_is_restored_on_success(self):
        self.assert_caller_environment_restored('')

    def test_callers_compiler_environment_is_restored_on_failure(self):
        self.assert_caller_environment_restored('build')

if __name__ == '__main__': unittest.main()
