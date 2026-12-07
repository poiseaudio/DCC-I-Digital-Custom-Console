# DCC-I 2.0.3 — Windows x64

**Poise Audio • Digital Custom Console**

This kit builds the native VST3, standalone application, isolated scanner and REAPER extension from the same DCC-I source. A Windows installer is created locally; no precompiled Windows binary is included.

## 2.0.3 update

Plugin reordering now shares **Link group → Plugin insertion, reordering, removal, bypass and parameters** with the other four grouped plugin operations. Exact instance and slot checks apply, and there is no separate reorder option. A compact chain-and-pause button temporarily suspends all group links on its channel in both directions while preserving their settings. The chain is the primary symbol and the smaller pause sits clear at its upper right. Its active state uses Solo's yellow.

Chinese text receives a 12% visual-size increase, while Japanese uses Yu Gothic UI Semibold for regular roles and Bold for roles that were already bold. The control layout, translations and Asian-font handling are shared with the macOS version.

See [QUICK-START-2.0.3.md](QUICK-START-2.0.3.md) for operation and [GROUP-PLUGIN-LINKS.md](GROUP-PLUGIN-LINKS.md) for exact matching, temporary suspension and queue behavior. Extract the **whole ZIP** before running the launcher so its companion PowerShell script and source files stay together.

The kit retains per-chain layout overrides, effect jump selectors, four one-way control links per hosted effect, Pre-Space FX, settings-only Undo archives, optional live analyzers and unloading of unviewed mirror banks. The Settings page, seven interface languages, global Vertical/Horizontal layout, blue effect bypass, triangle arrows, header drag/drop reordering, gear settings menus and per-instance saved window dimensions are also included. See [README.md](README.md) for the wider feature set.

The new controls do not add an audio-buffering, lookahead or DSP architecture requirement. Each group-created plugin still consumes its own normal processing CPU/RAM. Temporary link suspension updates its isolation flag immediately and defers parameter-baseline maintenance to the next UI turn.

## Requirements

- Windows x64 with Visual Studio 2022 or 2026's Desktop development with C++ workload and Windows SDK.
- CMake 3.22 or newer on PATH for Visual Studio 2022; **CMake 4.2 or newer for Visual Studio 2026**.
- Windows `tar.exe` (bundled JUCE 9.0.2 is extracted automatically).
- Inno Setup 6.3+ or 7 to create the installer; not needed for BuildOnly.

Extract the ZIP and double-click **Build-DCC-I-Windows.cmd**. It detects Visual Studio 2022/2026 and keeps the window open if an error occurs. If changing Visual Studio versions, it preserves an old build folder and configures a fresh one.

For a clean Windows rebuild, extract the complete current kit into a fresh folder. Double-click the launcher, then run the generated **DCC-I-2.0.3-Windows-x64-Setup.exe**. You may label separate ZIPs/folders `DCC-I-2.0.3-WIN` and `DCC-I-2.0.3-MAC`, keeping internal filenames unchanged.

Earlier Windows compatibility fixes are retained, including `NOMINMAX` before Windows headers, capability-based atomic shared-pointer handling and bounded build concurrency. Release optimisation and LTO remain enabled. A source-content fingerprint forces a clean rebuild on the first run, after any source change or after a failed compilation, so extracted files with older timestamps cannot leave stale objects behind. Unchanged successful builds remain incremental. The scanner self-test and a second source check must pass before the Windows build receipt is written and packaging begins.

Every run automatically saves **DCC-I-Windows-build.log** beside the launcher. On failure, **FIRST BUILD ERROR** repeats the first compiler, linker or CMake error with nearby lines at the bottom of the window. Send that log when troubleshooting; the final `cmake.exe exited with code …` message alone does not identify the cause. Nonfatal warnings do not count as this first error. The log is replaced on each run, so keep a copy before trying another build if needed.

Alternatively, in PowerShell in its `DCC-I-2.0.3` folder, run:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\Build-DCC-I-Windows.ps1
```

The script builds Release targets in `build-windows-dcci`, runs the scanner self-test, and creates `DCC-I-2.0.3-Windows-x64-Setup.exe`. Quit your DAW and DCC-I before running the installer. Rescan VST3 in the DAW and restart REAPER.

To compile without creating the installer:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\Build-DCC-I-Windows.ps1 -BuildOnly
```

## Outputs and installation

| Component | Build output |
| --- | --- |
| VST3 bundle | `build-windows-dcci\DCCI_artefacts\Release\VST3\DCC-I.vst3` |
| Standalone | `build-windows-dcci\DCCI_artefacts\Release\Standalone\DCC-I.exe` |
| Scanner | `build-windows-dcci\DCCIScanWorker_artefacts\Release\DCCIScanWorker.exe` |
| REAPER extension | `build-windows-dcci\Release\reaper_dcci.dll` |

The installer places the app, scanner and extension under Program Files/Poise Audio/DCC-I and installs the complete VST3 bundle in the common VST3 directory. It also copies the extension into the installing account's `%APPDATA%\REAPER\UserPlugins`. For other accounts, launch DCC-I once before restarting REAPER. For a portable REAPER install, copy `reaper_dcci.dll` to that install's resource `UserPlugins` folder.

Launching the app also installs Live's DCCI_Link script for that account. It reads configured Live 10–13 User Library locations, including beta versions and custom paths; otherwise it uses the account's Documents known folder. Select DCCI_Link once in Live's Control Surface settings, with Input and Output set to None. The installer's launch checkbox uses the original user's credentials when Windows provides them. If Setup was started from an already elevated administrator process, launch DCC-I normally from your own account afterward. No Logic bridge is installed on Windows. Live 13's native compatibility is still unverified; see DAW-LINKS.md.

For manual installation, copy the complete `.vst3` bundle to your DAW's VST3 location. Keep `DCC-I.exe`, `DCCIScanWorker.exe` and `reaper_dcci.dll` together in the application directory. Do not copy only the inner `.vst3` module.

Actual DAW fader, pan, Solo/Mute linking uses the REAPER extension. Other DAWs use independent output unless a compatible bridge is added. See [README.md](README.md) for controls, groups, app connection, state and hosting limitations.

Use Windows Apps/Installed apps to uninstall; the installer removes DCC-I's files and the current account's DCC-I settings/cache.

## Hosted editor clipping

The Windows build patches its private JUCE HWND embedding code to restrict each native plugin view to its ancestor/viewport bounds, including DPI scaling, scroll movement and parent resizing. The full editor remains loaded at its native size. Resize/clipping redraws are batched and repeated background erasing is suppressed for DCC-I-hosted Windows views. The patch is tested against bundled source and repeat builds; native third-party interfaces and graphics-driver behavior still require Windows verification.

Moving an extracted source folder (for example Desktop to Downloads) preserves a mismatched old build folder automatically and creates a fresh cache for the new source path.

## Validation boundary for this source kit

The 2.0.3 macOS Universal build and selected functional regressions passed. Windows configuration and installer script fixtures also passed. This run did **not** execute a native Visual Studio/MSVC build, create or run a Windows installer, or test a Windows DAW. Build the complete kit on Windows and verify your target DAWs and hosted commercial plugins before release deployment.
