# DCC-I 2.0.3 group color mark refresh — 7 December 2026

Current product source signature: `6b736e2085a81c825938dd22a577ce570762d8489bf4ec25756a2547645bb004`.

The user reports that this occurs only on Windows: applying or removing a group changes the registry state, but the main channel's color mark stays stale until switching pages. The mark is drawn by the editor parent, while the previous notification handler refreshed child controls without invalidating that part of the parent.

Added a retained-frame regression that uses JUCE's cached component rendering to repaint only invalidated areas. The new check failed against the preceding code in 0.87 seconds with “Group color mark did not refresh without a page switch or full repaint.” A fresh full-editor snapshot would conceal this defect.

PluginEditor now initializes its displayed group when selecting a channel, and the existing timer/change-listener path requests a header repaint when that group changes. Painting uses the same display value. Ungrouping therefore clears the previous pixels, and switching tracks shows the new track's group immediately. There is no new timer, native editor rebuild, registry mutation or audio work in this change.

Rebuilt Linux Release shared code, VST3 and standalone, and checked the retained scanner target. All three matching source-bound UI identities are present in both VST3 and standalone. Two rebuilt CTest suites passed, zero failures, 11.52 seconds total:

- DCCIInterfaceTests: all 12 group colors update in a retained frame in Dark, Bright and Gold; another channel's group does not recolor the selected one; track switches immediately show the correct mark; ungrouping removes it, with the selected header returning pixel-for-pixel to its original ungrouped appearance. The test stays on the console page. Existing localization, layout, native editor identity, drag/history and window persistence checks also pass.
- DCCIPrecisionMeterTests: bit-exact empty float32/double64 audio with loudness offline/online, native double/local float processing, replicas, latency, CPU telemetry, folding, pan and the single loudness-control window lifecycle. Fold/layout/resize stress processed 525,311 blocks with no skipped native calls or recreated editors.

Only Source/PluginEditor.cpp and Source/PluginEditor.h change in product code relative to the preceding delivered kit. Group membership/links, DSP/PDC, scanner/Waves handling, Logic/Live bridges, installers, the gold fader and other UI controls are byte-identical. Existing system-wide installation and plugin/parameter identities are retained. The archive retains every previous file, with regenerated SHA-256 entries, verified CRCs and size below 25 MB.

This demonstrates the missed invalidation and its fix in the component rendering path. Native Windows/DAW/graphics-driver confirmation is still outstanding; native Windows or macOS installers were not executed in this Linux environment. The earlier latency and bridge records below retain their original source signatures and validation scope.

---

# Previous DCC-I 2.0.3 automatic bridges and latency regression audit — 7 December 2026

Previous product source signature: `a0e50a44365241943c11f8f55e6fdceb3ab0a3aa09ce1a36d8f8e32820e29284`.

Rebuilt Linux Release shared code, VST3, standalone and isolated scanner. All three matching source-bound UI identities are present in the VST3 and standalone. Five rebuilt CTest suites passed, zero failures: the precision/native-bridge/latency run took 21.40 seconds; the session-lifecycle/multichannel run took 12.06 seconds. Python: 115 tests, 104 passed, 11 unavailable platform checks skipped, zero failures.

## Automatic setup

NativeBridgeTests checks default library/profile placement, independent fresh accounts, idempotent repeat launches, owned-file backups, cache invalidation only on actual updates, Unicode/custom libraries, direct/nested Library.cfg locations, deduplication across installed versions and Live 13 beta folder recognition. Unavailable external libraries, malformed XML, missing paths and files larger than 2 MB use manual recovery without creating a guessed default library. Configurations are checked byte-for-byte after installation to confirm no DAW preference writes. The app/setup ownership test checks one shared Logic companion and retention until the final owner closes; existing UDP, identity/ambiguity, reconnect and clean-session checks also pass. Reviewed the actual compiled setup page in the Bright skin; Dark/Gold renders are retained in the local validation record.

Automatic placement runs at standalone initialization, before audio startup. Logic's existing companion starts with the app when Logic is detected, and the app retains ownership while its main window remains open. Port settings belong to DCC-I. System-wide application/plugin destinations are retained; bridge files are installed for each account at its first app launch. Live Control Surface selection and Logic's Connect/port confirmation remain one-time DAW steps.

## Latency and phase alignment

LatencyTests passed eight continuous ten-minute simulated audio timelines, totaling 403.2 million stereo frames checked sample for sample:

- Six 96 kHz streams: float32/double64 empty paths at zero delay, a three-insert serial chain at 1,092 samples, and outer bypass preserving that same declared delay. Block sizes vary from 1 to 1,024 samples. Every output sample matches its expected timeline; steady processing does not change declared latency, session revision or native state-call counts.
- Two 48 kHz JUCE compensated-graph streams: hosted delays of 173 and 1,024 samples. The wet branch and an empty DCC-I branch null exactly throughout after graph PDC rebuild, with the correct absolute sample timing.

Existing impulse/regression cases also pass: serial latency sums, background parameter changes, bypass and re-enable, Undo/Redo, saved/restored state, pasted settings, removal, unavailable-layout recovery, 9.1.6 lane alignment and linked native mode changes. Pre-Space ratios retain zero reported buffering latency. These fixtures use synthetic delay processors; they do not certify a vendor's own latency report or a DAW with compensation disabled.

PrecisionMeterTests confirms bit-exact empty float32/double64 paths with loudness offline/online, native double processing, local float-only conversion, replicas and latency history. Its fold/layout/resize stress processed 456,489 blocks without skipped native calls or recreated editors. RealtimeStateTests passed loaded-session close/restore with 24 tracks and 192 effects, including asynchronous native cleanup and no-audio idle state. MultichannelTests passed all 12 layouts and the actual rebuilt VST3 wrapper.

## Retained code and limits

Compared with the preceding delivered ZIP, PluginProcessor.cpp, PluginHost.cpp, LatencyDelay.h, loudness/CPU processing, the gold-fader drawing, LogicServer.cpp, NativeBridgeClient.cpp, the Lua profile, Live adapter scripts and all vendor sources are byte-identical. The update changes installation, standalone ownership, setup text/translations and test coverage. No new DSP pass, sample-rate conversion, audio queue or audio-callback filesystem work is added. The earlier audio-only CPU benchmark remains applicable to that unchanged processing code; it excludes GUI/companion work.

Live 13 status was checked against Ableton's public announcement, beta release notes and Remote Script installation documentation. Live 13 beta folders and the minimum Python 3 contract are covered here, but native Live 13 compatibility is unverified. No proprietary DAW code, licensed plugin binary or authorization material is bundled. Existing upstream licenses and credits are retained.

These are Linux/component and synthetic-host checks, not native macOS/Windows installer or commercial-DAW certification. Native Logic/Live activation, Live 13 APIs, vendor latency reporting, OS window focus and destination installers still need native verification. The archive retains all previous files, its SHA-256 manifest is regenerated, CRCs are checked, and it stays below 25 MB.

---

# Previous DCC-I 2.0.3 folded strips, loudness toggle and pan accents — 7 December 2026

Previous product source signature: `e0234042959a5c7eb7a9c87cb44323aa341169748016ffdd8f5952138ff864fa`.

Rebuilt Linux Release shared code, VST3, standalone and isolated scanner. All three current source-bound UI identities are present in both standalone and VST3 binaries. The affected interface/precision and multichannel tests were rebuilt against this source.

## Behavior and validation

The user confirmed that narrow vertical folded strips apply to the side-by-side Horizontal layout. Folded columns are 56 pixels wide and fit the visible pane, with a right-pointing arrow, plugin name rotated 90 degrees counterclockwise and vertical CPU bar retaining its full tooltip. Expanded titles and adaptive native sizes are retained. Stacked Vertical folding keeps the previous compact horizontal headers. Only name drawing rotates, so drag/hit coordinates remain ordinary. Native editors stay alive.

One translated Loudness Meter Off / On button replaces the two activation controls. It starts Off, enables/opens with one click, turns Off/hides even when the meter is behind the console, and reopens in front at its retained position. Closing the meter updates its button. Active fill is blue in Dark/Bright and gold in Gold; the Stereo Balance arc follows the same theme accent without changing its control or DSP behavior.

Final focused CTest: four suites passed, zero failures, 13.74 seconds:

- DCCIPrecisionMeterTests: mixed individual/all folding in both layouts; global/local layout switching; folded-strip viewport fitting; 490,821 audio blocks during fold/resize/layout stress with no skipped native calls or recreated editors; one activation control; Off/On/close/reopen/foreground/position behavior; all seven button-caption languages; blue/gold fill and left/centre/right pan arc color checks. Existing 32-bit and 64-bit empty paths remain bit-exact with loudness off/on, with native-double, float conversion, latency/replica and telemetry checks retained.
- DCCIResourceMeterTests: fixed-reference CPU sampling/bands, loudness/true-peak calibration and read-only/offline/reset behavior.
- DCCIInterfaceTests: retained themes/localization, layout, drag/history and window persistence.
- DCCIMultichannelTests: all 12 layouts, speaker mapping, controls, auxiliary buses, native editor adaptation and the actual rebuilt VST3 wrapper.

The Python suite ran 115 checks during this update: 102 passed, 13 unavailable native SDK/PowerShell skips, zero failures. The final folded-pane adjustment changes only C++ UI geometry and is covered by the rebuilt focused CTests. Actual compiled JUCE previews cover folded/mixed states and active meter/pan accents in all three skins; native OS chrome is omitted.

## Retained algorithms and limits

Only six product UI source/header files change relative to the preceding kit: CpuMeterBar.h, DCCILookAndFeel.cpp, HostedEditorContainer.cpp, PluginEditor.cpp/.h and Translations.h. The 14 Logic/Live bridge and integration files remain byte-identical, as do audio/CPU/loudness/Pre-Space/scanner/companion algorithms, platform installer builders and the gold fader drawing. No new audio pass, buffer, timer or repaint scheduling is introduced. CPU-PERFORMANCE-2.0.3.md remains an audio-only benchmark, not whole-process or GUI CPU.

These are Linux/software-component and synthetic-plugin checks. Native macOS/Windows vendor editor behavior and OS focus/foreground handling still require destination-platform verification; native installers were not produced here. The source kit retains all-user builders and existing plugin/parameter identities. The ZIP retains every original file, has a regenerated SHA-256 manifest, is CRC-checked and remains below 25 MB.

---

# Previous DCC-I 2.0.3 darker gold frame — 7 December 2026

Previous cosmetic product source signature: `3a509149ada35890971e239b7f4e886418e9f31858508cecbe99171ca9ff4d27`.

Only Source/DCCILookAndFeel.cpp changes in the product code relative to the preceding delivery. The cap keeps its 26 × 38 dimensions, clipped-corner path, white marker, travel, hit area and illumination behavior. Its gold face is moderately darker, with a deep brown-gold one-pixel frame, a restrained inner highlight and two low-opacity shadow shapes for ambient/contact depth. The face uses one gentle diagonal gradient, in the direction of the existing Pre-Space FX caps; broad inset facets are not restored.

The changed drawing compiled against JUCE 9.0.2 and linked ahead of the previously validated shared code into the actual component renderer. Reviewed the all-theme actual-size/detail board beside the real Pre-Space FX slider drawing and the full Dark console. Regenerated Dark/Bright console previews. This is software component rendering, not native Mac/Windows graphics-driver certification. No new timers, animation, textures or repaint scheduling are added. DSP, loading/scanning, installers and plugin/parameter identities are byte-identical to the preceding kit.

No audio benchmark, broad regression suite or full production binary rebuild was repeated for this drawing-only revision. Earlier full-build/test records retain their own source signatures below. The destination-platform builders still require a new matching-source build before packaging/installing. The finished source ZIP retains every original file and is CRC/manifest checked below 25 MB.

---

# Previous DCC-I 2.0.3 slider-depth refinement — 7 December 2026

Previous cosmetic source signature: `5b7b06c6b57991ceffb04c154fb8359198134ebc126a3378ba43c8647d4d56f1`.

This revision changes only Source/DCCILookAndFeel.cpp in the product code. It retains the gold cap's 26 × 38 dimensions, clipped-corner silhouette, white centre marker, movement and illuminated/muted behavior. A single gentle face gradient and a thin highlighted rim replace the broader faceted inset, matching the shallow depth of the existing small console sliders. The light shadow is retained. No texture, animation, timer or additional repaint is introduced.

The changed drawing compiled successfully against JUCE 9.0.2 and was linked ahead of the previously validated shared code into the actual component renderer. Reviewed the all-theme actual-size/detail board and the full Dark console; regenerated Dark and Bright console previews. All other product sources, loading/scanning code, installer builders and DSP match the preceding delivered kit byte for byte. No new audio benchmark or broad regression run was needed for this drawing-only change.

A complete production VST3/standalone rebuild was not repeated for this cosmetic snapshot. The source-bound build verifier requires the current signature when the destination-platform builder compiles/packages it. The preceding full Linux build and test records below apply to their identified source revision. Native Mac/Windows commercial-plugin checks remain outstanding. CPU-PERFORMANCE-2.0.3.md continues to describe audio processing; GUI drawing is excluded from those measurements.

The earlier C6 screenshot reports the saved WaveShell 16.7 path. The user had not yet run Rescan after installing that build; retrying C6 after a completed Rescan is still pending. This cosmetic revision does not alter the Waves recovery implementation or claim a confirmed C6 fix.

The source ZIP retains every preceding file, is CRC/manifest verified and remains below 25 MB.

---

# Previous DCC-I 2.0.3 follow-up validation — 7 December 2026

Previous full-build product source signature: `6e0a4bfe2994745cae5d264f9bb69b70f4b25309f55b5841919ec2d3c8987417`.

Rebuilt Linux Release shared code, VST3, standalone and isolated scanner. All three current source-bound UI identities are present in both VST3 and standalone. The natural-gold drawing also compiled in a targeted JUCE renderer and was visually reviewed at actual size, enlarged detail and in Dark/Bright consoles; all three theme caps are included in Previews. No fader geometry, control behavior or audio callback changed in this follow-up.

## Waves loading regression

The supplied C6 screenshot reads “No compatible plug-in format exists for this plug-in”. Local JUCE source inspection identifies this as format/path preflight, before native processor creation. A missing old WaveShell path reproduces the exact error. Recovery is restricted to Waves VST3 shell references: keep accepted paths, repair old internal executable references, or use an existing scanned entry only with matching name/vendor/nonzero UID. Ambiguous replacements and mono/stereo differences are rejected. No name-only search or AU substitution is used. A successful shell scan removes missing old duplicates only after finding a present identity match. Ordinary VST3 and AU recovery paths bypass this code.

Six focused CTest checks passed, zero failures (4.91 seconds): WaveShell path policy; real VST3 loading through repaired shell path; precision/meter/window/folding; scanner recovery; native scanner application/factory context; resource metering. The latest strengthened WaveShell and scanner test sources were then compiled and run separately: all three runs passed, including end-to-end removal of the stale shell browser entry. The real loading fixture is a copy of the built DCC-I VST3 in a shell-style container, not a Waves C6 binary. It passes 64-bit unity audio after recovery.

Six retained suites were relinked with the updated shared code and passed: latency/PDC, hosted automation, all 12 multichannel layouts plus the ordinary real VST3 wrapper, grouped plugin operations, realtime state/session close, and interface/localization/layout/history. Group stress processed 2,023,102 blocks with zero dry blocks. Loaded session teardown covered 24 tracks / 192 effects. Python: 115 tests, 102 passed, 13 unavailable native SDK/PowerShell skips, zero failures.

## Own processing cost

CPU-PERFORMANCE-2.0.3.md and Tests/WrapperCost-2.0.3-linux.csv retain the local no-hosted-plugin benchmark and method. At 96 kHz / 512 / stereo / 64-bit: default 0.616 µs (0.0116% of one core's block budget); loudness online 40.310 µs (0.756%); Pre-Space active 38.025 µs (0.713%). GUI/hosted DSP/DAW/message work is excluded. The per-insert bar increment is a separate measurement. Audio processing, loudness, Pre-Space, latency and CPU-meter algorithms are byte-identical to the preceding 2.0.3 kit; the follow-up touches drawing and loader/scanner path handling.

## Limits and package

These compiled fixtures do not establish that the user's installed C6 now loads, or certify native macOS/Windows vendor plugins, focus behavior and installer execution. After rebuilding/installing the matching kit, use Rescan once in DCC-I and retest C6 VST3. If its saved path has no verified replacement, the error now includes the shell path and action. Native Windows/MSVC and Mac commercial-plugin checks remain required.

The source kit keeps all original project files, all-user installer destinations, plugin/parameter identities, the existing width behavior and version 2.0.3. The updated ZIP is CRC-checked against a regenerated per-file SHA-256 manifest and remains below 25 MB. Compiled outputs and Python caches are excluded.

---

# Initial DCC-I 2.0.3 validation — 7 December 2026

Initial source signature: `7907cf704fefcaf8587926e5f63cd7630fb9f789c34c0a5e3f43515d129283f9`.

Built the Linux Release shared code, VST3, standalone and isolated scanner from the bundled JUCE source plus the generated VST3 compatibility overlay. All three current source-bound UI identities are present in both the VST3 and standalone executables. Native Mac/Windows binaries and installers were not built in this Linux environment.

## New checks

Four CTest suites passed, zero failures (3.68 seconds in the final focused run):

- DCCIResourceMeterTests: fixed 2% CPU reference and all five band boundaries; 24-block warm-up; exactly one measurement per eight blocks with varied positions covering every phase; stale/reset readings; LUFS calibration at 44.1/48/96/192 kHz; mono/stereo energy; block-size independence; LRA readiness; intersample true peaks; read-only analysis, offline and reset behavior.
- DCCIPrecisionMeterTests: exact bit comparisons through empty 32-bit and 64-bit unity paths with loudness offline/online; native double processing; local conversion for float-only inserts; double-precision multichannel replicas and latency history; CPU telemetry/bypass; hidden/reopened reader state; per-insert and all-insert folding from mixed states; no editor recreation; online/offline, close, movement, retained position and renewed foreground request for the meter window.
- DCCIScannerRecoveryTests: old-cache migration, three failed plugins followed by valid entries, full shell enumeration, DCC-I/dearVR-named fixture visibility, empty shell responses retaining working entries, full-rescan recovery and shell timeouts.
- DCCINativeScannerTests: actual scanner application/main-loop initialization, both classes of a context-dependent VST3 shell, and discovery of the built DCC-I VST3. The shell returned no classes before the host-context compatibility fix and both classes afterward. These are synthetic factories, not vendor Waves binaries.

The final folding/resize stress processed 411,473 audio blocks with no skipped native processing calls or recreated editors. Earlier development runs exceeded 500,000 blocks with the same result. Folding retains native editors and does not acquire the audio chain lock.

## CPU timing measurement

The final local synthetic benchmark used 32 unity-gain inserts at 48 kHz / 512 samples, five runs per condition. Median callback time with CPU collection disabled: 6.07877 microseconds. Enabled: 6.35678 microseconds. Difference: 0.278004 microseconds per callback, about 0.00261% of that audio-block budget. Two-insert difference: 0.0454 microseconds. These are local wall-time observations with synthetic processors, not a promise of zero overhead or a benchmark of installed commercial plugins. Sampling positions vary so periodic FFT work is not always skipped by a fixed phase. No extra audio processing pass or callback allocation is introduced for CPU timing.

## Retained regression checks

Six selected existing regression executables were compiled with the current definitions and linked against the current shared-code build. All passed: latency/PDC; hosted automation; all 12 multichannel layouts and the VST3 wrapper; grouped insertion/removal/reordering/bypass/parameters; realtime state/save/session teardown; and interface/localization/layout/drag/history/window persistence. Grouped-control stress processed 1,841,056 blocks with zero dry blocks. Loaded-session teardown covered 24 tracks / 192 effects.

The Python suite passed 102 of 115 checks, with 13 skips for unavailable native SDK/PowerShell conditions and zero failures. It includes installer cleanup, all-user destinations, source/build freshness, private JUCE patches, platform definitions and compatibility fixtures. Versioned fixtures now target 2.0.3; the POSIX bridge test cleanup accepts its backend path type.

## Packaging and practical limits

Decoded the supplied Windows ICO sizes (16/32/48/256) and Mac ICNS representations (512/1024), and reviewed software-rendered console and loudness previews. The gold cap is vector-drawn. The final ZIP is CRC-checked, every file is listed in the regenerated SHA-256 manifest, and its byte count is below 25,000,000. Compiler output, dependency build trees and Python caches are excluded.

The window assertions use JUCE component state in the Linux harness. Native macOS/Windows DAW focus/dragging, installed plugin editors, installer execution, signing/notarization, and the affected Waves/dearVR installations still require destination-system checks. This update does not add VST2, 32-bit or cross-architecture bridging. No universal no-crash claim is made for third-party plugin code. Earlier validation notes below describe their own revisions.

---

# DCC-I 2.0.2 grouped reordering, temporary link suspension and typography — 10 November 2026

The complete current-source **macOS Universal** build passed for AU, VST3, standalone application, isolated scanner and REAPER bridge through `Build-DCC-I.command --build-only`. The build verifier accepted all five outputs with current-source identity `4df00cfc9214`. No outputs were installed into system plugin directories.

The selected CTest run passed **25 of 25** checks in 100.42 seconds, excluding `DCCIChannelOrderTests`. Passing coverage includes grouped plugins, console behavior, UI/language/theme refinements, cross-process console linking, native bridge fixtures, state, latency, multichannel and lifecycle checks. The native channel-order mouse/submenu fixture was unstable in this environment and is **not** counted as passed. This was a selected regression run, not a claim that every historical or Python test passed.

Grouped-plugin fixtures cover exact-slot insertion, reordering and removal, repeated instances, consecutive moves/removals, in-flight copies, source/target identity guards, parameters, wrapper bypass, companion intent, local Undo/Redo, scope, persistence and unload. The grouped-control stress processed **3,648,124 audio blocks with zero dry blocks**. Temporary-suspension tests exercise immediate button feedback, outgoing and incoming isolation across link categories, runtime-only state and resumed editing without replaying suspended operations.

Actual JUCE previews were regenerated and inspected for the 75%/25% button layout, primary chain symbol, smaller upper-right pause mark and active Solo-yellow state in Dark, Bright and Gold. The complete symbol is scaled down and centered with visible padding from the button edges. The chain and pause contours retain a clear gap. Minimum-window previews were checked across all seven languages. Chinese uses a 12% visual-size increase; Japanese uses Hiragino Sans W4 for regular roles on macOS, with corresponding Semibold/Medium choices on Windows/Linux and retained heavier bold roles. Font tests cover Chinese scale, Japanese style, numeric stability, platform CJK families and popup/alert behavior. These offscreen/component previews do not certify every native DPI, third-party editor or graphics-driver combination.

Windows configuration discovery completed **17 tests with 10 skipped and zero failures**; installer discovery completed **17 tests with 1 skipped and zero failures**. The Windows launcher targets VST3, standalone, isolated scanner and REAPER extension, and the installer is named `DCC-I-2.0.2-Windows-x64-Setup.exe`. **No native Visual Studio/MSVC build, Windows installer execution or Windows DAW test was performed** in this macOS environment. No precompiled Windows binaries are claimed or included.

No additional audio-thread parameter scan, audio buffer, lookahead or DSP pass was introduced. Temporary suspension changes its registry flag immediately and schedules parameter-baseline maintenance on the next UI turn. Group-created plugins still incur their normal per-instance CPU/RAM cost. Native macOS/Windows DAWs and commercial hosted plugins still require destination-platform verification.

Earlier validation follows as history; its Linux results and pass counts describe older snapshots, not this 2.0.2 build.

---

# DCC-I 2.0.1 linked plugin bypass — 3 November 2026

Built the complete Linux shared code, VST3, standalone, scanner, REAPER bridge and regression targets. All three source-bound UI identities in the VST3 and standalone match source signature 55850f46bce34f18cfe96c319e6ca6d6ae372d12e2c2607415253d6c66f85127. Version remains 2.0.1.

Per-plugin wrapper bypass/re-enable shares the existing Plugin insertion, removal, bypass and parameters option and saved option bit. All six caption translations and the new busy-peer status message pass runtime catalogue lookup checks. The expanded group fixture checks bypass/enable in both directions, actual rendered wet/dry audio, exact identity/slot and alias matching, missing/different slots, other banks, disabled/ungrouped members, reordered repeated instances, a moved source, local Undo, 128 rapid toggles, busy-peer coalescing and a native copy still loading. Separate companion and simulated DAW processes verify bypass/enable and local Undo/Redo without loading an unviewed companion chain.

Bypass jobs use the bounded existing UI queue with coalescing, source/target instance IDs, scope and generation checks. Explicit companion bypass intent is separate from saved-state differences. New group copies inherit wrapper bypass and catch up to the current source value when the slot still matches. All normal editor visibility, bypass indication, history and latency-refresh paths are retained. Incoming companion parameter snapshots now refresh latency on bypass changes; an impulse-rendering regression verifies the declared and actual delays on bypass, re-enable and passive mirror updates.

All 26 runnable CTest checks passed, with two desktop-only checks skipped and zero unresolved failures. Group and latency suites passed in the focused run; the other suites passed after building all targets. A damaged local generated DCCIHostTests executable was relinked before its test, without product-source changes. The Python suite passed 104 of 115 checks, with 11 skipped for unavailable native SDK/PowerShell conditions. Grouped-control stress processed 119,660 audio blocks with zero dry blocks. Automation, UI/languages/themes, multichannel adaptation, state/save, populated-host lifecycle and module unload checks passed.

No extra audio buffer, lookahead or DSP processing pass is introduced by linking. Existing icon assets, Pre-Space DSP, filter table, trim maths and latency-delay implementation are byte-identical to the preceding kit. These are Linux and synthetic-host checks; native macOS/Windows builds, installed DAWs and commercial plugins still require native testing. Earlier validation follows.

---

# DCC-I 2.0.1 wording update — 1 November 2026

Shortened the combined Link group caption to Plugin insertion, removal and parameters, with matching wording in all six translations. The English ungrouping option now says Ungrouped / remove color mark. English documentation and diagnostic text use color/colors.

The translation catalogue passed a C++20 syntax check. Compared C++ edits with the previous kit to verify that changes are limited to text literals; grouping, exact-plugin/exact-slot removal, parameter linking, persisted IDs and DSP implementation are unchanged. Checked catalogue keys and the complete ZIP manifest. A full app build and native DAW checks were not repeated for this text-only update. The functional results below belong to the preceding 2.0.1 snapshot. Rebuild and reinstall the current kit to display the updated wording; version remains 2.0.1.

---

# DCC-I 2.0.1 linked removal and wording update — 31 October 2026

Built the complete Linux shared code, VST3, standalone, scanner, REAPER bridge and regression targets. All three retained UI identities in VST3 and standalone match source signature 500c731cfeb0dcd16af25ba630ef52c236a97cba6f3f8b52c2ce8d452e85da07.

The single Link group option was named Plugin insertion, removal and parameter linking in this tested snapshot. The same saved option bit controls all three functions. All six translations and the two new queue-status messages pass runtime catalogue lookup checks. The Link group tooltip now translates these status messages. Existing icon assets, Pre-Space DSP, filter prototype table, console maths and latency-delay source are byte-identical to the preceding icon-enabled 2.0.1 kit.

The expanded group fixture passes exact same-plugin/same-slot removal, different native IDs with identical display names, aliases, missing slots, the same type in a different slot, other session banks, rapid consecutive removals with slot shifts, reordered repeated instances, disabled links and ungrouping. A held native loader verifies removal of a copy that finishes late and that a busy member does not block another group's insertion. Removing a queued copy and then undoing locally does not resurrect that queued copy. Separate companion and simulated DAW processes verify insertion, parameter changes, removal and local Undo/Redo without loading an unviewed companion chain. Explicit structural intent is transported separately from full state; arbitrary state recall and Undo/Redo are not treated as new group insertion/removal commands.

All 26 runnable CTest checks passed; two desktop-only menu/window checks were skipped. The initial full run could not start two local test executables because one generated executable was damaged and another lacked execute permission. The damaged executable was relinked, permissions repaired and both affected tests rerun successfully. No product source changed between those runs. The Python suite passed 104 of 115 checks, with 11 skipped for unavailable native SDK/PowerShell conditions.

Grouped control stress processed 123,948 audio blocks with zero dry blocks. The save stress completed 20 slow UI and 50 worker saves across 49,053 audio blocks with zero dry blocks; 200 control Undo/Redo operations also reported no dry blocks. Hosted latency, all 12 multichannel layouts, parameter automation, settings copy, populated-host lifecycle and module unload checks passed. Removal uses the normal editor retirement, history and latency refresh paths; metadata queues use weak host references, instance IDs and generation checks. No new audio buffer, lookahead or DSP pass is introduced.

These are Linux and synthetic-host checks. Native macOS/Windows builds, installers, installed DAWs and commercial-plugin behavior still require native testing. Earlier validation follows.

---

# DCC-I 2.0.1 standalone icon update — 31 October 2026

Linux standalone configuration and rebuild passed. All three retained UI identities in the linked executable match source signature 6e60b76697c22cb3ba1338bea19597a723e6a3c31846c4f0e92bb2e0e69792b9. The existing build-freshness suite passed all 30 tests.

JUCE 9.0.2 generated the native ICO and ICNS from the transparent PNG master. Decoded every Windows representation (16, 32, 48 and 256 pixels) and both Mac representations (512 and 1024 pixels), checking RGBA data and transparent exterior corners. Reviewed the 48- and 256-pixel Windows renderings. Public ICON_BIG configuration supplies the app/bundle resources; Inno Setup references the supplied ICO. Icon bytes participate in source-content build verification.

This update changes artwork, build/resource configuration and documentation. Other C++/DSP sources are byte-identical to the preceding 2.0.1 kit. Native macOS/Windows builds, installation and OS icon-cache refresh were not exercised here. The full functional validation below belongs to the preceding 2.0.1 source snapshot.

---

# DCC-I 2.0.1 — 31 October 2026

Built the complete Linux shared code, VST3, standalone, scanner, REAPER bridge and regression targets. Verified all three current-source UI identities in the linked VST3 and standalone. Source signature: 8890a51c65dd3db716a14f92ce5b8b24488980c32e973fed9dda23560aa39f98. Native macOS AU/Universal and Windows installers were not built here; their OS/DAW and commercial plugin behavior still require native testing.

Final CTest: 26 passed, two desktop-only menu/window tests skipped, zero failed (92.11 seconds). Passing suites include grouped plugins, hosted automation, UI/language/theme refinements, filter quality, DeEsser state/ratios, hosted latency, multichannel adaptation, console/fader history, settings copy, companion communication, state persistence, populated session teardown and module unload. Python suite: 115 tests, 104 passed and 11 skipped for unavailable native SDK/PowerShell conditions. Mac shell scripts pass bash syntax checks.

The new grouped-plugin fixture checks exact format/identifier/version/parameter/slot matching, missing and wrong slots, identical display names with different plugin IDs, aliases, independently appended divergent chains, disabled links, session/group isolation, writable nonautomatable controls, read-only meter exclusion, hostile native inspection exceptions, 10,000 rapid edits converging without feedback, reorder with pending edits, local Undo without later rebroadcast, worker-thread group configuration, source automation without recipient dirty loops, save/reopen and native processor release. Separate companion and simulated DAW processes verify source-side group additions and subsequent parameter changes without loading the unviewed companion chain. These are synthetic fixtures, not certification of an installed DAW or every commercial plugin.

Grouped control changes during 120,598 audio blocks reported zero dry blocks. The existing save stress (20 slow UI and 50 worker saves across 47,595 blocks) and 200-control Undo/Redo stress also reported zero dry blocks. Group callbacks only set atomic flags; no added audio buffering, lookahead or DSP copies beyond the explicitly requested per-track plugin instances. Extra real effects still incur their own CPU/RAM. Group editing coalesces on UI maintenance ticks and is not sample-accurate cross-track automation distribution.

The companion's initial ready handoff captures revision/parameter baselines before enabling editing. Group setup from a DAW worker is deferred to UI maintenance. Native parameter dispatch protects chain metadata against UI reentrancy without taking the audio lock. Plugin additions use a bounded queue, per-track order, weak host references and scope/generation checks. There is no new static-lifetime timer. Native exceptions are isolated where C++ permits; a plugin crash or a native call that never returns cannot be made safe by these tests.

Reviewed Pre-Space naming, tooltip and history meaning in French, Spanish, German, Japanese, Simplified Chinese and Traditional Chinese. A UI regression opens directly in Japanese, switches through all seven language choices and checks both the button and tooltip; snapshots are included. Reviewed French, Japanese and Traditional Chinese renders for fitting/readability in Bright. Only the three existing Pre-Space translation keys changed; new group and spatial-tooltip keys were added. Other existing translations remain unchanged. Source/PreSpaceFX.h and FilterSlopeTable.h are byte-identical to the 2.0.0 kit, and both 2.0.0 hotfixes are retained.

Earlier validation follows.

---

# DCC-I 2.0.0 — 30 October 2026

Final full Linux build passed for shared code, VST3, standalone, scanner, REAPER bridge and regression targets. All three source-bound UI identities were verified in both linked standalone and VST3 binaries (source signature b0e51296699dd2c517fb8dce2553e092ce5376ae7870d30698d76d81029d9bd5). Final CTest run: 25 passed, 2 desktop-only tests skipped, 0 failed (85.25 seconds). The passing settings API test covers the headless path; skipped desktop menus still need a native display. Passing suites include hosted latency, multichannel adaptation, automation, UI refinements, console/fader history, native bridge, realtime state/save, settings copy, host lifecycle and unload.

New functionality: independent gold output trim; inactive legacy fader linking; 128 per-track hosted automation parameters; separate Automation Assignments window; persistent hosted instance aliases; updated tooltips and DAW Links heading. Existing IDs are retained. New AU parameters use version hint 2 after the old hint-1 parameters. Gain-category controls remain available; read-only meter categories are excluded.

The new automation regression exercises outer-to-native block-boundary playback, native-to-outer gestures/values, separate track banks, alias/history/reorder identity, immediate stopped-state save/reopen, settings-only paste identity, remote snapshot alias transport, missing-plugin disconnection and clear. Trim and assignment panels are rendered in Dark, Bright and Gold; reviewed Bright/Gold trim and Dark/Gold assignment panels. Existing filter DSP and prototype table are byte-identical to the previous source kit.

The pending-work flag avoids opening chain edits on every idle UI tick. Unchanged automation routing no longer takes the audio-chain lock during state publication. Loaded-chain save stress (20 UI saves and 50 worker saves during tens of thousands of audio blocks) reported zero dry blocks. A 200-control Undo/Redo stress also reported zero dry blocks. Native private-preset notification, idle/getter echo suppression, history and settings-copy regressions passed. These are synthetic fixtures, not a promise that every third-party processor is safe or fast.

The automation bank uses fixed slots and no extra audio buffer, lookahead or native processor copies. Only assigned controls are mirrored to the multichannel replicas that already exist. Hosted plugins keep their own latency, and existing wrapper compensation is retained. Native host callbacks/name caching and Touch/Write behavior need platform/DAW testing; names are normalized percentage parameters, with native units still visible in the hosted plugin UI.

Python/build/installer/bridge suite: 115 tests, 104 passed and 11 skipped for unavailable PowerShell/native SDK conditions. Ableton bridge separately passed all 16 tests under the real Python 2.7 interpreter as well as Python 3. Mac shell entry scripts pass bash syntax checks. These are adapter/installer fixtures, not an installed DAW.

Native macOS AU/Universal and Windows builds, installer execution, host reopening/automation and visual flicker checks remain required on those operating systems. No native Mac/Windows installer or AAX signature was produced in this environment. Deployment targets retain Intel macOS 10.12 and arm64 macOS 11.0; this metadata is not certification of every OS/host/plugin combination.

Earlier validation follows.

---

# Complete slope progression correction — 1.0.3, 30 October 2026

Supersedes the previous cutoff-calibrated pole morph. That implementation passed the cutoff/no-ripple tests but could make the knee gentler when increasing slope (reported at HPF 200 Hz, 24 to 27.7 dB/Oct). Those tests were insufficient to establish correct slope progression.

The replacement spectral-factors the ordered low-pass power response 1 / [1 + (1-t)*x^(2*n) + t*x^(2*(n+1))], where nominal order slope/6 = n+t. HPF uses frequency inversion. At x=1 all responses are -3.0103 dB. For increasing order, gain increases toward unity on the passband side and decreases on the stopband side. No ripple, peak or cutoff wandering is introduced. The nominal knee steepness progresses with order. Integer orders are ordinary Butterworth responses; between them the distant stopband asymptote remains the higher adjacent integer order, not an exact fractional order over an unlimited frequency range.

421 stable prototypes use the existing 0.1 dB/Oct UI grid. A development-only Python/NumPy generator solves the spectral factors and validates them against the target; neither dependency is used during build, install or runtime. A shared constexpr table occupies about 44 KB of prototype data per loaded module, not per instance. Runtime reads a row and calculates ordinary first/second-order bilinear sections. No iterative solver, lookahead, additional buffering, allocation or processor replicas are introduced. Existing 5 ms retuning transitions remain.

Validation:

- Built shared plugin code, standalone and Pre-Space, DeEsser ratio/state and hosted-latency targets on Linux; current-source identities checked in the standalone.
- C++ response sweep covers all 421 slope steps, HPF/LPF, five cutoff values (including near the sample-rate limit) and five sample rates (32/44.1/48/96/192 kHz). It checks the entire response against the independent ordered-power target (1e-8 linear tolerance), direction of each adjacent slope step on both sides of the cutoff, no gain peaks/notches and cutoff accuracy below 0.001 dB.
- Actual sample processing checks include the exact HPF 200 Hz, 24 to 27.7 screenshot regression at seven frequencies; rejection strengthens below 200 and the passband flattens above it. Intermediate cutoff tests cover ten slopes for each filter. Fixed slope buttons remain within 1e-9 linear magnitude of the original Butterworth responses. Near-boundary continuity and 2,000 blocks of changing 16-channel filtering also pass.
- Undefined-behavior / floating divide-by-zero sanitizer run passed. Thirty build-freshness tests passed with actual compiler/CMake fixtures enabled.
- Three local optimized microbenchmark pairs: steady stereo used about 0.10–0.16% of one core's realtime budget, steady 16-channel processing 0.84–0.93%; continuous slope changes used 0.22–0.30% stereo and 1.72–1.97% for 16 channels. Compared with the superseded implementation, continuous-change measurements were lower in these paired runs. These are synthetic Linux measurements, not DAW/hardware guarantees.

Updated comparison and knee-detail plots are in Previews. No wrapper UI, themes, bridge protocols, state format or hosted processor implementation changed. Mac/Windows native builds and a fresh Plugindoctor measurement remain user-side validation. Previous historical validation follows.

---

# Filter slope response correction — 1.0.3, 30 October 2026

Replaced phase-mixed partial filter stages with moving poles, plus bounded coefficient-time cutoff calibration. For 6–12 dB/Oct, a first-order denominator transitions continuously into a second-order Butterworth denominator. Between higher button slopes, extra poles enter from outside the audio band while the shared sections transition to the next Butterworth order. Both HPF and LPF retain a -3.0103 dB cutoff at the selected frequency after bilinear warping. Intermediate labels represent shape interpolation, not exact fractional asymptotic orders. Fixed slope settings retain their original transfer functions; intermediate saved values intentionally have a corrected response.

Validation on Linux:

- Built shared plugin code, standalone and Pre-Space DSP test target. Confirmed all three current-source identities in the linked standalone.
- Analytic sweep: all 421 UI slope steps, both HPF/LPF, four low/high cutoff values, five sample rates (32/44.1/48/96/192 kHz); cutoff error below 0.001 dB. Sampled 33 log-spaced frequencies for each case: no positive gain, nonfinite output, reversal or notch.
- Fixed 6/12/24/48 buttons match analytic Butterworth responses within 1e-9 linear magnitude. Near-boundary cases on both sides of 12/24 are continuous within 0.0001 linear magnitude.
- Actual audio processing measurements cover nine intermediate slopes for both filters; cutoff error below 0.002 dB. A 16-channel test changes frequencies/slopes repeatedly for 2,000 blocks and checks finite, bounded output.
- Pre-Space, DeEsser ratio/state and hosted latency suites passed. Thirty build-freshness tests passed with real compiler/CMake fixtures enabled.
- Three paired optimized local microbenchmarks (both filters at 48 kHz, 128 samples): updated code used about 0.11–0.13% of one core's realtime budget for steady stereo and 0.68–1.05% for steady 16-channel processing; continuous slope changes used 0.27–0.33% stereo and 1.85–2.11% for 16 channels. These are synthetic Linux measurements, not host/hardware guarantees. Calibration does no allocations and is shared across channels. No lookahead, buffering, FFT, worker threads or additional delay were introduced.

The response comparison is included in Previews/DCC-I-1.0.3-filter-slope-response.png. Prior visual fixes, fine-tune visibility, themes and bridges are retained. Native Mac/Windows builds and Plugindoctor rechecks remain user-side validation.

---

# Clip indicator / Bright port field polish — 1.0.3, 30 October 2026

Removed the overlapping individual-lane clip rectangles from mono/stereo meters. A single rounded red indicator is aligned to their meter lanes; surround meters retain separate channel indicators. No signal thresholds, latching or clear callbacks changed.

The Logic input port TextEditor now applies the active palette explicitly to existing text runs, selected text, background, outlines and caret, and uses the console font. This fixes a cached white foreground in Bright mode while preserving the entered port number. Dark and Gold retain their palettes. The setup page is exposed only to test builds for cross-platform rendering; no server is started by the visual tests.

Built Linux shared code, standalone, native-bridge and UI refinement test targets. Native-bridge suite passed in 4.35 seconds; UI refinement passed in 11.59 seconds; 30 build-freshness tests passed. New cases simulate left-only, right-only and both-channel clipping and require identical indicator geometry, no pixels extending below its bounds, a clearly red active state, and working click-to-clear. Theme cases deliberately seed cached white port text before switching Dark/Bright/Gold, verify readable text/selection colors, unchanged port value, background and font, and render the full setup page in each theme. Reviewed the Bright page and Gold clipping indicator. Source-bound identities were verified in the linked standalone executable. Native Mac/Windows display testing still remains necessary.

The filter fine-tune fix is retained. Audio DSP, bridge transport/protocol, hosted processors and theme palette are unchanged. Earlier validation follows.

---

# Filter fine-tune visibility fix — 1.0.3

Fixed the filter Fine tune callback so it always applies the panel's current child visibility, even if a parent relayout does not change its bounds. HPF/LPF expansion does not change the panel's preferred height, so relying only on JUCE's resize callback could leave their sliders hidden. DeEsser height expansion retains its existing parent callback.

Built the shared plugin code, standalone and UI refinement suite successfully on Linux. The complete UI refinement suite passed in 11.67 seconds. New regression cases exercise immediate HPF/LPF show/hide/reopen at unchanged bounds in Dark, Bright and Gold, assert both frequency and slope controls fit within the card, and verify the parent callback remains active. Reviewed rendered Bright and Gold panels. Existing 30 build-freshness tests passed. Verified all three source-bound build identities are present in the newly linked standalone executable. Native Mac/Windows visual testing remains necessary.

No DSP settings, parameter values, audio buffering, bridge implementation or theme palette changed.

---

# Build identity verification — 1.0.3, 29 October 2026

Replaced current-kit UI label/short-ID inference with retained build identities in three actual UI translation units. Each identity contains the complete source content signature computed by the same verifier. CMake tracks signature inputs for reconfiguration and supplies the signature to the shared plugin target. Compiler-retained byte arrays are used so UI-label encoding, localization, string pooling and short-string optimization do not determine acceptance. The old label checks remain only for older source snapshots without the identity header. Source/binary receipts remain unchanged.

Validation: build freshness suite passes 30 tests, including acceptance of current compiled identities without any UI-label strings, rejection of stale source identities, named errors for individual missing UI components in every plugin format, and a real GCC -O3/LTO/section-GC/strip executable proving retention of all three markers. Existing stale-output, source relocation, moved archive timestamp, changed binary and source-during-build protections also passed. Native Apple release linking and packaging need the user's Mac rebuild; this Linux test does not establish an actual Mach-O build result.

The affected files outside build configuration are limited to an identity header and identity declarations in editor/settings/Pre-Space translation units. DSP, bridge functionality and theme palette are unchanged.

---

# 1.0.3 Mac Bonjour linker correction — 29 October 2026

Removed the explicit `-ldns_sd` link request from the Apple target. Apple's mDNSResponder Clients/Makefile documents that macOS supplies these APIs through libSystem, which the compiler driver already links. No runtime bridge behavior, theme code, deployment target or Windows link configuration was changed.

The new platform configuration regression exercises the actual APPLE branch from CMakeLists.txt and the non-Apple branch: LogicDiscovery_mac.cpp remains enabled on Apple, AU hosting remains enabled only on Apple, and no separate DNS-SD library is requested. This test passed. The existing 26 build freshness tests passed. An additional native Apple-SDK link probe for all six DNS-SD APIs used by the bridge is included but skipped in this Linux environment. A full native macOS rebuild is still required to verify the resulting AU/VST3/application binaries.

Primary implementation reference: https://github.com/apple-oss-distributions/mDNSResponder/blob/main/Clients/Makefile

Earlier theme/bridge validation follows.

---

# Theme update — 1.0.3, 29 October 2026

Dark / Bright / Gold theme controls, Bright fresh-install default and saved theme migration verified. Existing `light` preference values remain valid and display as Bright. Existing explicit Dark preferences remain Dark; unrelated preference edits do not overwrite the selected theme.

Built Linux JUCE shared code, standalone application, UI refinement tests and native-bridge tests. Both C++ suites passed (UI refinement 11.53 s; native bridge 3.78 s). Build freshness checks passed: 26 Python tests, including rejection of stale binaries without Gold support. Tests exercise fresh/missing-theme preferences, saved legacy Dark/Light, Gold persistence, cross-owner reload, theme order and exclusive selection, no theme-induced project dirtiness, cached numeric editor colors, menu/text colors, minimum window bounds and scaled rendering. Gold normal/secondary/selected text passes the tested 4.5:1 contrast threshold against its main surfaces. Reviewed Bright numeric/GR rendering, Gold console and Chinese settings previews.

Only theme/persistence/settings/localization code and associated build-proof/tests/docs/previews changed from the previous preview checkpoint. Logic/Live bridge implementation and all audio DSP are unchanged. Native macOS/Windows rendering and installation still need user testing; Linux render checks cannot guarantee an absence of platform-specific flashing or native-editor quirks.

The Logic/Live preview bridges remain included for the user's testing. Their previous native-host validation limits and large-session control-thread performance finding remain applicable below. This theme update does not resolve that bridge performance finding.

---

# Logic / Ableton Live preview checkpoint — 29 October 2026

Release work is paused because the large-session control transport needs improvement. No actual macOS/Windows host compatibility certification is claimed.

- Linux JUCE shared plugin code, standalone and all test targets built successfully. Final helper setup changes rebuilt the shared code, standalone and native-bridge test.
- 24 runnable C++ suites passed across the regression run and follow-up. Two existing native desktop suites skipped. One executable was temporarily unavailable while a concurrent build replaced it; its follow-up passed.
- Python 3 regression suite: 108 tests, 98 passed and 10 PowerShell-dependent tests skipped. This includes 16 Live adapter tests. The same 16 adapter tests also passed in real CPython 2.7.18.
- New C++ protocol tests cover bounded OSC messages/bundles, malformed/nonfinite packets, Unicode/dB parsing, unique names, bank identity, and 50,000 malformed packets. Client/backend tests cover native fader units, no initial mixer movement on adoption, no feedback-induced project-state notifications, stale reconnects, groups, host controls, installer backups and mock Logic UDP feedback.
- Existing audio latency, multichannel, DSP quality, preview processing, history and unload regressions passed. The bridges add no audio buffering. Actual host lifecycle/audio stress testing remains necessary.

## Performance finding (reason for pause)

Python 3 fixture model, 30 callbacks at simulated 100 ms intervals, with client heartbeat updates every 500 ms. File I/O and status publication are included in the callback; creation of the client request files is outside its timing. This is a synthetic filesystem/host-API test, not a DAW benchmark or hardware requirement.

| Modeled linked tracks | Mean wall time per callback | Mean CPU time per callback | Largest wall time |
| --- | ---: | ---: | ---: |
| 64 | 3.62 ms | 2.73 ms | 19.09 ms |
| 256 | 16.12 ms | 12.79 ms | 79.80 ms |

The 256-track result is too bursty to call the control-thread integration ready. This does not add reported audio latency, but may cause control/UI stalls. Native DAW behavior, disk timing and real device API cost can differ. Recommended next work: replace repeated per-instance file exchanges with a bounded, lightweight local transport, preserving native feedback and reconnect safeguards. No DSP quality reduction is proposed.

## Remaining native checks

Compile Mac Bonjour adapter against the actual Apple SDK; validate original Logic MIDI Device Script profile acceptance, discovery, feedback, permissions, input port, banking and surface shutdown. Validate Live 10/11/12 installation and API behavior in actual DAWs on Mac/Windows, including paths containing Asian characters, large sessions, automation, session close/reopen and multiple project windows. Check compiled deployment slices and installer behavior on supported native OS versions. Linux fixture tests cannot establish these outcomes.

Earlier release validation follows as history and does not certify these bridges.

---

# DCC-I 1.0.3 validation

Current release revision: **28 October 2026 (Asia/Shanghai)**.

## Selectable ratios and existing projects

New instances default to **4:1 / 3 dB knee**. The six ratio buttons pair 2:1, 3:1, 4:1, 8:1, 10:1 and INF:1 with rounded knee widths of 1.5, 2.25, 3, 4.5, 5 and 6 dB. Fine Ratio and Knee controls support intermediate values, Cmd/Ctrl adjustment, typed input and a 0.5–6 dB knee range. The transition never becomes a hard knee. Fine ratio drags preserve a manual knee offset; small movements are not rounded away. Choosing a preset restores its paired defaults.

Above each knee, the detector gain follows the requested compression ratio. The knee joins unity gain to that law with continuous value and first derivative. Dense curve checks cover preset/fine ratios and knee widths, gain monotonicity, absence of expansion or downward output transfer, endpoint continuity and finite output. Audio checks exercise repeated ratio changes at 32, 44.1, 48, 96 and 192 kHz with sixteen linked channels.

Saved Pre-Space XML without ratio/knee attributes restores **INF:1 / 6 dB**, rather than adopting the new-instance default. The original INF:1 gain function remains unchanged. A private comparison against the preceding 1.0.2 DSP rendered **7,296,000 channel samples** across five sample rates, mono/stereo/sixteen-channel processing, frequency/threshold edits and filter retunes. The maximum absolute output difference was **0** in that Linux double-precision comparison. This is an implementation equivalence check, not native DAW certification.

The state regression checks new defaults, migration, resaving explicit legacy values, fine ratio/knee project recall, Undo/Redo, channel Copy/Paste and remote parameter snapshots. The cross-process console test also checks that ratio and knee edits reach the real source processor. Existing plugin identifiers, exposed DAW parameter IDs and state container identities are retained.

## Interface, bypass and latency

The six ratio choices remain visible. Fine controls use the rectangular console fader style, with live readouts and black values/entry text in Light mode. Card expansion completes in the click's layout pass. Both layouts, all three fine sections, minimum/normal/large windows, Chinese text and 125/150/200 percent component renders are exercised and visually inspected. Native editor dimensions and identities remain intact; larger content remains scrollable.

The global power symbol dims using the inactive-icon opacity when the chain is bypassed in both themes. It remains clickable and restores normal contrast when processing resumes. The regression checks both DSP toggle directions, enabled state and rendered icon opacity. This fixes the supplied Light-theme power-icon case without changing per-effect bypass styling.

Every built-in ratio, including a fine value, reports **zero added buffering samples** and processes the first impulse sample without delaying it. Retained tests cover serial latency, dynamic/background latency changes, bypass, project recall, Undo/Redo, sixteen-channel parallel alignment and a compensated audio graph. Adaptive full-rate detection, shelf updates, frequency smoothing, reduction smoothing and stage order are retained. No lookahead, FFT, oversampling or audio buffering is introduced.

The coherent-tone residual suite covers all six ratios plus a fine ratio at 48/96 kHz and 1000/6000/10000 Hz. It passes its retained bounds relative to the fitted fundamental: below -80 dB for active DeEsser cases and below -115 dB for inactive/filter-only cases. These steady-tone results do not guarantee zero harmonics or artifacts for arbitrary dynamic material.

## Resource measurements

Fixed Pre-Space storage increases from **5984 to 6064 bytes per chain**, an 80-byte increase. Common ratios use exact square-root forms; other ratios use one accurate power shared by all linked channels. Curve constants refresh on setting changes. No extra processing copy, worker or timer is added. Existing GR telemetry and meter polling remain in use.

A paired optimized Linux benchmark used 128-frame blocks, 4000 blocks per measurement and the median of three runs. Values below are processing time as a percentage of one block's duration, including buffer refill, excluding the DAW, hosted effects and native UIs. The previous INF implementation and both new ratio cases ran in the same process/environment. These virtualized measurements are not cross-machine CPU guarantees.

| Rate / channels / filters | Previous INF | New 4:1 | New 3:1 |
| --- | ---: | ---: | ---: |
| 48 kHz / 2 / off | 0.165% | 0.196% | 0.278% |
| 48 kHz / 2 / 48 dB HPF+LPF | 0.424% | 0.463% | 0.514% |
| 48 kHz / 16 / off | 0.696% | 0.729% | 0.781% |
| 48 kHz / 16 / 48 dB HPF+LPF | 1.800% | 1.864% | 1.891% |
| 96 kHz / 2 / off | 0.342% | 0.415% | 0.571% |
| 96 kHz / 2 / 48 dB HPF+LPF | 0.786% | 0.966% | 1.028% |
| 96 kHz / 16 / off | 1.364% | 1.449% | 1.586% |
| 96 kHz / 16 / 48 dB HPF+LPF | 3.633% | 3.722% | 3.832% |

No minimum-RAM lockout or artificial instance limit is added. Hosted third-party effects retain their own memory and processing costs.

## Build and regression results

Shared code, VST3, standalone, scanner, REAPER bridge and test modules compile on Linux x86_64 against JUCE 9.0.2. The scanner self-test and Mac launcher/package-hook Bash syntax checks pass. Product source fingerprints match the completed build. The bundled JUCE archive is unchanged.

**All 22 runnable C++ suites have passing results; two native-desktop popup suites are skipped (24 total).** One local realtime-state executable lost its execute permission before launch; restoring that metadata and running its dedicated follow-up produced a passing result. A previous fixed-70-ms background cache fixture now waits for the published cache value within its existing three-second deadline, leaving the production save cache unchanged.

**All 82 runnable Python checks have passing results; ten PowerShell fixtures are skipped (92 total).** The full run lacked one stock JUCE JSON-parser header in its private test fixture. Restoring that original header from the bundled archive and rerunning the affected legacy-parser case passed. Installer/version checks, content freshness, relocation handling, Mac deployment gates and Windows/Mac native clipping/wheel patch regressions pass. The Windows launcher now explains incomplete/ZIP-contained packages before attempting its companion script.

This is a complete **1.0.3 source/build kit**, not precompiled or notarized native installers. Native macOS/AU, Windows/MSVC, actual DAWs/commercial plugin windows, mixed-monitor DPI and graphics-driver resize behavior still require local verification. Existing Intel macOS 10.12 and Apple silicon macOS 11.0 deployment targets remain. No AAX or Logic/FL mixer bridge is added, and no new claim is made to fix an unrelated native session hang.

The earlier release records follow for context.

---

# DCC-I 1.0.2 validation

Current interface revision: **27 October 2026 (Asia/Shanghai)**.

## Numeric contrast and DeEsser GR follow-up

Pre-Space sliders now refresh the explicit colors on their actual value Labels and numeric text editors, as well as the inherited theme palette. Frequency, threshold and the four fine controls use black readouts, typed text and selected text in Light mode. The regression models a cached white value Label under a Light parent, verifies the repair on appearance refresh, checks actual numeric editor colors and covers freshly constructed controls in Light mode and repeated Dark/Light changes.

The new GR meter below Threshold reads the existing DeEsser gain-reduction measurement. Its blue bar has 0/6/12/18/24+ dB marks and a numeric readout that is not capped at the bar's maximum. DeEsser-off, collapsed Pre-Space and chain master bypass report zero. The connected app receives the source measurement through the existing snapshot telemetry, even with live native analyzer DSP disabled; older snapshots without the optional field default to zero. Update the app and plugin together for source GR telemetry.

Meter updates reuse the editor's existing 15 Hz refresh, repaint only the meter when its value changes, add no processing copy, worker or timer, and do not enter Undo/history or saved-state revisions. The Pre-Space DSP, audio processing callbacks, latency buffers and bundled JUCE archive are unchanged. Actual audio reduction, zero added buffering, meter/history isolation, source GR without preview DSP, disable/bypass reset and uncapped numeric values are exercised.

The updated shared code, Linux VST3 and standalone compile. All seven targeted C++ suites have passing results: UI refinement, interface integration, Pre-Space behavior/quality, latency/PDC, realtime state and console link. The realtime-state suite failed its background save-cache assertion after a fixed 70 ms pump in the combined run and passed its dedicated rerun; neither that fixture nor production save-cache code was changed. All 37 targeted Python checks pass, including build freshness, installation diagnostics and the retained Windows/Mac native clipping and wheel patches. All Mac launcher/package hooks pass Bash syntax checks.

Dark/Light views with actual 22.3 dB reduction, minimum-size layouts, both expanded fine sections and fractional/integer scaled component renders were inspected. Visible controls fit their frames at the tested sizes; native editor sizes remain intact. These are offscreen JUCE checks with fixture effects. Native macOS/Windows DAW testing, including platform rendering and resize flicker, remains necessary. The records below describe earlier revisions and are retained for context.

## Slope arrow follow-up

Both HPF and LPF now have left/right vector triangle buttons beside their existing slope dropdowns. Each click selects the adjacent 6/12/24/48 dB/Oct preset through the same edit path as the dropdown. Arrows disable immediately at the endpoints and do not wrap. The frequency and other filter are preserved, the slope's fine value resets to its nominal preset, and one Undo/Redo restores the entire edit including the previous fine value.

The updated shared code, Linux VST3 and standalone compile. All four targeted C++ suites pass: UI refinement, interface integration, Pre-Space behavior and Pre-Space quality. All 37 targeted Python regressions pass, covering build freshness, Windows native clipping/redraw patches, Mac native clipping/wheel patch integration and installation diagnostics. The UI suite checks both themes and both layouts at 1120×720, 1440×960 and 2000×1100, with both fine sections expanded. The slope controls have separate non-overlapping bounds and a readable value field at the minimum card width. Actual JUCE renders at 125%, 150% and 200% were inspected; native hosted editor dimensions and identities remain intact during the edits.

These are lightweight painted controls with vector arrows, without new native windows, editor recreation or timers. DSP and the Mac/Windows native clipping/redraw patches are unchanged. Fractional offscreen rendering does not certify a native operating-system DPI transition or guarantee freedom from every third-party editor/driver defect; native Mac/Windows DAW testing remains necessary. The full-suite results below record the preceding interface revision and are retained for context.

## Corrected controls, themes and visual layout

The shared code, VST3, standalone, scanner, REAPER bridge and test modules compile against JUCE 9.0.2 on Linux x86_64. All **20 runnable C++ suites** have passing results, including the new UI refinement suite; two native desktop popup suites are skipped without a display. All **82 runnable Python regressions pass**, with ten PowerShell fixtures skipped. Two local Linux test executables lost their executable permission bits during the final run; restoring those bits and rerunning the affected multichannel and console-link suites produced passing results. No product-source change was needed for that test-launch issue.

| User-visible behavior | Evidence in this revision |
| --- | --- |
| Live Pre-Space readouts | Actual child value labels follow frequency, threshold and fine-frequency edits during/after drags and translation refreshes. Slider/ComboBox internals are excluded from static text binding. |
| Immediate layout label | The visible ComboBox label changes to Vertical/Horizontal on the selected track, without switching tracks. |
| Console slider style | Rectangular miniature fader caps, grip lines and slim blue rails replace the generic round Pre-Space thumbs. Values remain directly editable. |
| Preset buttons and wording | All nine HPF and twelve LPF choices are visible buttons; selection highlighting, nominal values and fine reset behavior are checked. English captions are Jump to and DeEsser. |
| Typography | DCC-I controls use one console font family per platform, including values, dropdowns, settings, menus and tooltips. Existing Asian-character enlargement remains active. |
| Dark/Light | Settings contains persistent shared theme choices. Light renders white console surfaces and black text, including numeric fields, menus and selected buttons. Cross-owner synchronization, native-editor continuity and absence of DAW dirty notifications are checked. |
| Track response | Selection state updates synchronously, the browser is reused, and native interface construction coalesces to the last requested track. A short paint interval precedes construction, and a modal-menu fixture verifies that factories wait until the menu closes. |
| Remote jump menus | Lightweight names are available before loading a native mirror and remain available after unused mirror DSP unloads. A selected cached entry is checked against the loaded chain before jumping. Repeated watches avoid redundant full-state exports. |
| Native tooltip overlap | The screenshot's child-tooltip layering is replaced with a separate temporary native tooltip surface, scoped to its console. Owner detachment and screen-edge bounds are checked. JUCE supplies non-activating popup behavior and display scaling. |
| Layout containment | Both orientations are exercised at 1120×720, 1440×960 and 2000×1100 with both fine sections expanded. Visible Pre-Space controls and wrapper buttons fit their frames. Native editor dimensions are preserved inside the wrapper; viewport scrolling still exposes larger content. |

The Dark/Light, Chinese, minimum-size vertical and minimum-size horizontal views were rendered from actual JUCE components and visually inspected. The preview effects are fixtures. These renders check DCC-I geometry and text, not commercial plugin rendering.

The Windows native clipping/redraw-batching patch and Mac AU/native-view clipping patches are retained. Their patch-anchor, repeat-application and compatibility regressions pass. The supplied AIR Jura Chorus screenshot establishes the tooltip-overlap case; the actual AIR plugin and native Cocoa/HWND surfaces are not available here. Windows white flashes, mixed-monitor DPI transitions, macOS native view layering and individual third-party editor behavior still require testing in their target DAWs. This source kit does not claim to eliminate every native plugin or graphics-driver visual defect.

Pre-Space DSP, PluginHost processing, PluginProcessor, the REAPER bridge/runtime and the bundled JUCE archive are unchanged from the preceding 1.0.2 kit. The audio, quality, latency, multichannel, history, save/restore and lifecycle regressions remain passing. The UI changes introduce no extra audio-processing copies. Existing native mirror retirement and settings-only Undo policies remain active.

Build/install instructions remain the same. Use the complete corrected source folder and update the app and DAW plugin together. Build verification now also requires the corrected wording and theme markers. Native macOS/AU and Windows/MSVC binaries must be built on their respective platforms; neither was compiled in this Linux run.

## Earlier 1.0.2 validation — 26 October 2026

The following records describe the original 1.0.2 baseline. Earlier release records are retained afterward.

## Original 1.0.2 build and regression coverage

The Linux x86_64 JUCE 9.0.2 Debug shared code, VST3, standalone application, isolated scanner, REAPER bridge and test modules compile. The product source files and CMake configuration match those used for the complete build; subsequent changes correct test timing and update documentation only. The bundled JUCE archive is unchanged. A private Linux-only pipe notifier substitutes for unavailable local sockets in this test environment; that test dependency is not distributed in this kit.

**All 19 runnable C++ suites have passing results across the final run and its targeted follow-up. Two desktop popup suites are skipped without a display. All 82 runnable Python tests have passing results across the full run and targeted follow-ups; ten PowerShell fixtures are skipped because PowerShell is unavailable.** The headless per-plugin settings API suite runs independently of its skipped native popup suite. Stock JUCE native-clipping and legacy-parser patch/idempotence tests also pass.

Two asynchronous fixtures were corrected to observe completion within their existing bounded waits: final DAW telemetry cannot be assumed to update after 55 ms when its polling period is 100 ms, and cooperative native retirement cannot be assumed to finish within one fixed 70/100 ms message pump. The updated multichannel cleanup suite passes three consecutive runs. One Python compatibility case exceeded its 15-second process deadline during the full run and passed separately without changing the verifier or the deadline. Earlier transient latency, bridge and preview failures also passed their dedicated rerun and subsequent full run. These fixture results are not a native DAW certification.

| Area | Current checks |
| --- | --- |
| Navigation/layout | Jump selectors and track triangles; independent saved chain overrides; return to global layout; axis-correct scrolling/reordering; opening Pre-Space brings it into view; existing native editor identities are preserved. |
| Link Controls | Real UI assignment selectors; same/opposite normalized movement; one-way Follow editing; enable/clear; four saved slots; cycle rejection; exclusive keyboard target and keys 1–4; linked gesture Undo/Redo; project, copy and remote metadata persistence. |
| Pre-Space FX | Defaults offline; frequency/threshold limits; exact quick choices and fine ranges; reset rules; fixed stage order; collapse/reopen state; smoothed power/retunes; impulse/steady-tone response; float/double paths; no added buffering latency. |
| Processor lifetime | Removed/replaced native instances retire while Undo retains settings; a surround fixture with five 1 MiB native banks returns its tracked allocation to zero on removal, reloads on Undo, and returns to zero on Redo. Active parameter history retains processors and editors. Failed reloads preserve the live chain and history cursor. |
| Connected app | Analyzer preview defaults off; enabling streams native analyzer processing; changing tracks retires unused banks; returning restores preview; owned interfaces remain intact; outgoing metadata edits reach the source without reapplying unchanged native presets. |
| Retained behavior | Host latency/PDC, all named layouts, linked mono/stereo adaptation, post-fader meters, output gain history, private/native state saving, idle project cleanliness, nested/worker cleanup, module unload, console sync and both REAPER runtime backends. |
| Build/package | Source-content freshness checks, stale UI marker rejection, relocated build caches, installer hooks, read-only diagnostics, both Mac slices/minimum-version gates, Windows-only definitions and clipping patches, and Bash syntax for all Mac launchers/hooks. |

## DSP quality and resource balance

The de-esser retains sample-by-sample detection, gain and shelf updates. There is no reduced coefficient update rate, FFT, oversampling, lookahead, worker pool or audio buffering. Its fixed six-dB soft knee has continuous value and slope at both boundaries; retuning is smoothed. Static filters use double-precision equivalent biquads, skip unused sections and crossfade retunes. Exact quick slopes use their corresponding Butterworth orders; fine slopes morph adjacent responses.

A full-rate reference comparison over 512,000 random samples at 32, 44.1, 48, 96 and 192 kHz, including filter retunes, measured a maximum absolute difference of **9.12 × 10⁻¹⁴** and RMS difference **6.06 × 10⁻¹⁵** after the static-filter substitution. This checks equivalence to the reference algorithm, not an independent acoustic definition of an ideal de-esser.

The shipped coherent-tone regression uses float audio and double internal processing at 48/96 kHz, tones at 1000/6000/10000 Hz, and one second of settling before capture. Inactive/filter residuals relative to the fitted fundamental are approximately −151 to −166 dB; active de-esser residuals are approximately −100 to −130 dB with up to approximately 15 dB reduction. Dynamic gain processing cannot guarantee zero harmonics or artifacts for every possible input; these are steady-tone measurements.

An isolated optimized Linux benchmark used 128-frame buffers, three runs and no concurrent build. The table reports median elapsed processing time as a proportion of one audio block's duration, not whole-system CPU use. It includes buffer refill and excludes hosted third-party DSP, native UIs and DAW overhead. Cross-machine and cross-rate differences should not be inferred from these virtualized measurements.

| Pre-Space configuration | 48 kHz | 96 kHz |
| --- | ---: | ---: |
| Stereo, de-esser | 0.48% | 1.07% |
| Stereo, de-esser + 12 dB/Oct HPF/LPF | 0.83% | 1.61% |
| Stereo, de-esser + 48 dB/Oct HPF/LPF | 1.51% | 1.81% |
| 16 channels, de-esser + 48 dB/Oct HPF/LPF | 7.95% | 8.71% |

Fixed Pre-Space storage is **5984 bytes per chain**, including capacity for sixteen channels. Offline processing returns without running its DSP after a short power fade. The combined serialized Undo/history archive budget is 64 MiB per chain with up to 64 actions; live third-party processors, their state chunks and multichannel copies have separate resource costs. There is no minimum-RAM lockout or artificial instance limit. These measurements do not guarantee that arbitrary third-party chains fit an 8/16 GB computer.

## Platform limits and release use

This archive is the complete **1.0.2 source/build kit**, not a precompiled or notarized installer. Native AU/macOS, Windows/MSVC, commercial hosted effects, physical audio devices and DAW keyboard/popup behavior cannot be certified in this environment. Build on each destination platform and verify in the target DAW. Existing Intel macOS 10.12 and Apple silicon macOS 11.0 deployment targets and packaging checks are retained; compiling for an older target is not a substitute for testing each OS release. This update adds no Logic/FL mixer bridge or AAX support and makes no new claim to fix a native session hang.

New 1.0.2 previews are offscreen renders of actual JUCE components with fixture effects and edited settings; they illustrate the controls rather than third-party plugin appearance or default control values. See QUICK-START-1.0.2.md for operation and build instructions.

---

# Historical DCC-I 1.0.1 validation

Current revision: 2026-10-16 UTC. The latest shutdown checks are below; previous compatibility/UI/audio validation is retained afterward.

## Populated-session shutdown and saved-state restoration (1.0.1)

The earlier deferred shutdown still performed an entire strip's native editor/resource/processor cleanup inside one message callback. A hosted effect that pumps a nested message loop could enter another closing strip's cleanup before its own call returned. A new 24-track/eight-effects-per-track regression reproduces this on the preceding kit's actual `PluginHost.cpp`: **FAIL: Nested UI dispatch re-entered another native teardown**. This establishes a concrete re-entrancy defect; it is not a native REAPER thread sample or proof that it is the only cause of the user's hang.

Closing a production host now disables new DCC-I processing immediately, invalidates queued release generations and silences outgoing state notifications. One shared fair cleanup queue per loaded DCC-I binary runs native lifecycle steps on the UI thread, yielding between them and refusing nested queued teardown. Logical channel/editor detachment precedes native destruction. Retired editors are stored while their effect IDs still resolve; playheads are detached from visible processors and every multichannel copy. Cleanup separately closes the editor, releases each prepared copy and the visible processor, then destroys copies and the visible processor. Active, Undo-cached and staged effects are drained. The same queue stages ordinary resource release and retired editor deletion that can precede the processor destructor. A stale release cannot deactivate a newer playback generation. A one-millisecond retry timer posts a later message rather than spinning while audio/edit/scan work is still active.

The state format and save/restore implementation are retained. The regression closes 24 populated tracks (192 test effects) on the UI thread, confirms that no native teardown runs on that close stack, models nested event loops in every release/destructor, and reopens all tracks while prior cleanup remains pending. It verifies every effect's exposed gain/tone and opaque private value, the full eight-effect chain, restored processing after the existing output ramp settles, and saved output gain. It then closes the reopened session and verifies that all effects are reclaimed. The fixture uses the parameter's legal 0.01 steps. Existing worker-close tests still return without UI dispatch; the module-unload fixture still drains 18 native instances, including 9.1.6 adaptation copies and Undo-cached processors, after the outer loader/GUI references drop. The throwing-release test now waits for actual native destruction after logical detachment, reflecting the new phased contract.

**The Linux Debug shared code, VST3, standalone, scanner, REAPER bridge and test modules compile. All 16 runnable C++ suites pass; two desktop-dependent popup suites are skipped (18 total).** The suites retain latency, channel adaptation, post-fader metering, independent fader history, interface/state, console-link, bridge and unload coverage. **All 82 runnable Python regressions pass; ten PowerShell-only fixtures are skipped (92 total).** All Mac commands/package hooks pass Bash syntax checks. The DSP/render functions, latency implementation, native chunk save/restore format, plugin identity, Mac compatibility fix and platform installer/build scripts are retained.

This environment has no native macOS/Windows DAW, physical audio device or the user's third-party effects. Its private Linux test JUCE copy uses a pipe instead of the unavailable local-socket notifier; that adapter is not shipped. Native popup/focus behavior is not certified. The rapid-history and populated-reload stress runs can print JUCE's existing message-backlog diagnostic; their assertions and reclamation checks pass. The user's populated REAPER project must still be tested after rebuilding and installing this kit.

**This is cooperative cleanup, not a hard timeout or force-kill of a native call.** A third-party getter/deactivation/destructor that never returns, a hang before the DAW calls DCC-I's close callbacks, or native re-entry outside the queued cleanup path is not guaranteed to be resolved. Force termination of arbitrary plugin code requires process isolation. Reopening recovers the saved DAW project state; this revision does not promise recovery of unsaved/discarded edits or add a stale external cache. If a native hang remains, collect `Diagnose-REAPER-Hang.command` while REAPER is stuck so its thread sample and per-effect lifecycle phases can identify the blocked call.

## Intel REAPER bridge deployment-check correction (1.0.1)

The earlier checker searched the entire `otool -l` output for `version`. An Intel dylib using `LC_VERSION_MIN_MACOSX` can list `LC_ID_DYLIB` first, whose `current version 0.0.0` was incorrectly read as the minimum macOS version. A fixture with this command order reproduces the reported log exactly: nine architecture checks pass, then the Intel REAPER bridge fails with **Invalid macOS deployment version**. Larger library version numbers also produced false too-new-OS failures.

The checker now reads complete numeric fields from their deployment load command only, resets command context at each load-command boundary, and copies regex captures immediately. Library current/compatibility versions and SDK numbers cannot supply missing deployment fields. Modern macOS platform validation, both required architectures, Intel 10.12 and ARM 11.0 checks, and the current-source receipt remain enabled. This is a packaging-check fix; plugin, scanner, bridge, UI and audio C++ files and Windows build/installer files are byte-identical to the preceding kit.

**92 Python regressions completed: 82 pass, and ten PowerShell-only tests are skipped because PowerShell is unavailable.** New regressions cover mixed modern ARM/legacy Intel bridge metadata, library versions from 0.0.0 through 26.0.0, missing/malformed deployment fields, rejection of an actual Intel 10.13 requirement, tabs/CRLF, and the actual packaging entry point with a valid build receipt. The packaging fixture passes all ten slice checks and reaches its first staging operation, where it stops intentionally; no installation is performed. Existing missing-architecture and too-new-OS checks for all five executables continue to pass. All seven Mac commands and both package hooks pass Bash syntax checks.

This correction has been verified against native-tool output fixtures and the packaging script on Linux. No new native macOS build, installation or Sierra-through-Tahoe runtime test was performed here. Update the checker and rerun `Build-DCC-I.command` on the user's Mac; its source receipt includes this file and must be refreshed by the normal build before packaging.

## Sierra-through-Tahoe Mac deployment update (1.0.1)

The Mac release launcher explicitly sets `CMAKE_OSX_DEPLOYMENT_TARGET=10.12` and `CMAKE_OSX_ARCHITECTURES=arm64;x86_64`, replacing an older machine-only/newer-OS cache. Before compiler/JUCE configuration, direct Mac CMake builds get the same defaults unless explicitly overridden. Apple's ARM deployment floor is 11.0; packaging verifies that slice separately. The distribution declares a minimum OS of 10.12 with no upper cutoff, uses the documented `enable_currentUserHome` attribute and distribution schema version 2. Intel and Apple silicon deployment metadata is checked in AU, VST3, app, scanner and bridge before staging, in addition to the existing current-source receipt.

The REAPER protocol's Mac path/parent creation/rename/unlink operations now use POSIX APIs instead of macOS 10.15 libc++ filesystem. Existing 56-byte status/request records, token validation, timing, sequence acknowledgement and off-audio-thread operation are retained. Parent directories take a single `stat` fast path once present. The Windows/Linux filesystem backend and Windows `MoveFileExW` replacement are retained. A private JUCE/Steinberg JSON-header patch selects the SDK's existing `sscanf` integer fallback for Intel deployment targets below 10.15. Exceptions and libc++ availability annotations are retained; Mac builds treat unguarded-availability warnings as errors.

**The Python regression suite discovers 86 tests: 76 pass and ten PowerShell fixtures are skipped because PowerShell is unavailable.** The actual Mac launcher is exercised with real CMake cache/configuration operations, including replacing cached macOS 26.0/ARM-only settings. Native-tool metadata fixtures reject missing slices and newer OS requirements in every shipped executable, distinguish deployment minima from a newer SDK, accept legacy Intel load commands, and reject missing/corrupt/non-Mac metadata. An integration test supplies a valid current-source receipt but an ARM-only scanner and confirms the actual packaging launcher stops before any staging/package tools run. The SDK patch is idempotent, preserves unknown-anchor inputs and its actual preprocessor condition selects the expected Mac/Windows/Linux paths.

GCC 13 compiles and runs the protocol-file and complete REAPER mixer fixture against both filesystem and POSIX backends, with `-Wall -Wextra -Werror`. Checks include Unicode/space-containing paths, nested creation, replacement, blocked parents/destinations, failed-write cleanup, invalid/truncated/extra-byte records, scoped repeat cleanup, fader/Pan/Solo/Mute, ordering, stale leases and idle project cleanliness. A separately linked POSIX bridge imports `mkdir`/`rename` and no filesystem runtime symbols. These are Linux POSIX/runtime checks, not Apple SDK linking or native REAPER runs.

The new installation collector executes against marked filesystem/tool fixtures and preserves all existing binaries, projects, preferences and logs. It captures OS/architecture and exact adjacent failure messages, tolerates unavailable developer tools/logs, supports repeat collection, rejects unmarked fixtures, and bounds logs to 320 lines from the most recent 2,000. All seven Mac commands and both package hooks pass Bash syntax checks. Source-check fingerprints include the new runtime file helper. Both float/double `processBlock` bodies, the hosted processing/latency implementation, fonts/localisation, Windows launchers and Windows installer match the preceding 1.0.1 kit byte for byte.

**Native validation remains required:** this environment has no Apple SDK, Xcode or Sierra/High Sierra/Mojave/Catalina/Big Sur/Monterey/Ventura/Sonoma/Sequoia/Tahoe runtime. It has not compiled the universal Mach-O outputs or installed/launched them on those systems. A lower deployment stamp does not prove that every OS/DAW/third-party effect combination works. Build the new package on a suitable Mac, confirm its compatibility gate passes, then test installation, scanning, hosted processing/editor behaviour, project save/reload and close on representative Intel and ARM systems. If installation still fails on the friend's Sonoma Mac, its diagnostic report is needed to establish the exact cause.

Earlier 1.0.1 validation date: 2026-10-10 UTC. Built from the latest 1.0.0 source kit, with the supplied OpenConsole source and unchanged JUCE 9.0.2 vendor archive. Publisher and plugin/bundle/parameter IDs are retained.

## Asian text readability follow-up

Japanese, Chinese and Asian track-name text now uses a 40% larger font with a 14-unit minimum. The policy covers DCC-I buttons, labels, language names, search placeholders, custom list rows, tooltips, alerts and translated popup menus. The standalone device selector applies the same font policy and larger rows for Asian languages. Label/edit-field sizing starts from the original font, so switching languages or refreshing text does not repeatedly increase it. Native third-party editor labels are excluded from this policy.

The updated shared code, VST3 and standalone app compile with GCC/JUCE. The existing interface/localisation/layout/drag/window-size checks pass, and all 22 current-source build/cache regressions pass. Traditional Chinese Settings and Console, Simplified Chinese Console and Japanese Console previews were inspected at the larger text size. The channel caption and number are rendered separately to preserve readable numbering in the narrow header. Native Mac/Windows font rendering and popup windows remain subject to the platform limits below.

## Current build and regression results

The Linux Debug configuration builds the shared plugin code, native VST3, standalone application, scanner and REAPER extension with GCC 13 and CMake 4.4. All new translation, Settings, preference, layout and editor-state sources compile. MSVC consumers use `/utf-8` for the native language names and translation catalogue. This run does not compile or install a native Apple AU or Windows/MSVC installer.

Of 17 runtime suites, **15 pass and two native popup suites are explicitly skipped because no desktop is connected**. `DCCIChannelOrderTests` still verifies the backend's relative placement, boundaries, session/bank isolation, duplicate identities, no-op edits and saved manual order before reporting its native hover/menu skip. `DCCIPluginSettingsTests` requires a native popup and returns CTest's skip code without opening one. The host history suite's native text-focus check is also skipped. Popup hover placement, native OS mouse capture and third-party resize painting need testing on a real desktop.

`DCCIInterfaceTests` passes all catalogue translations and placeholder checks, seven native language names, actual Settings/Console selection, cache button/page visibility, language updates across windows, unchanged native editor identities, full editor dimensions in both layouts, shared layout switching, ordinary horizontal wheel movement, bypass state, header drag retention during scrolling and layout switching, release-time ordering, one-step Undo/Redo, exact editor size restoration after close/reopen and state import, one debounced resize notification, and clean saved sessions while idle. A second preference owner verifies file-based propagation of language/layout. English, Japanese and Traditional Chinese offscreen previews were rendered and inspected; appropriate CJK fonts were supplied for the Linux test environment only.

The runtime suites also cover hosted latency compensation, 9.1.6 parallel alignment, post-fader meters, independent fader history, preview audio, linked multichannel adaptation, channel link/REAPER bridge behavior, state history, snapshots and unload. Slow state exports and session-close tests continue to pass without dry audio blocks. Processing functions and the previous latency compensation algorithm are unchanged.

This restricted runtime cannot create local sockets or a native display server. Tests use a temporary Linux-only pipe notifier adapter for JUCE's internal message dispatch; it is not part of the product or source kit. The host history stress test passes its assertions but prints JUCE's Linux message-queue backlog diagnostic while it runs 200 rapid Undo/Redo operations. These results establish core behavior and offscreen UI logic, not an OS-native DAW compatibility or flicker certification.

The Python run discovers **70 regressions: 60 pass and ten PowerShell launcher fixtures are skipped because PowerShell is unavailable**. Included checks cover current-source build receipts, cache relocation/recovery, installer scripts, scanner/loading diagnostics, platform definitions, native patch anchor validation and repeat builds. Windows clipping tests cover both stock JUCE and an existing 1.0.0 private patched copy; the new redraw patch applies once and upgrades without duplicate members. The Mac wheel patch is checked for its Horizontal routing, Shift-axis argument and unchanged parameter-hit handling. All six Mac commands and both installer hooks pass Bash syntax checks.

## Release behavior and native verification limits

1.0.1 adds the requested Settings/language page, global Vertical/Horizontal processing layout, blue effect bypass, triangle arrows, gear menus, header drag/drop and per-instance saved window sizes. Language/layout settings are merged atomically under a per-user interprocess lock and polled only while a UI preference resource is active. They do not send DAW edit notifications. Editor dimensions are packed atomically, serialized with the owner instance and notified after resizing settles; a save before the debounce suppresses a redundant modified notification.

Windows HWND clipping uses `SetWindowRgn(..., FALSE)`, adds `SWP_NOREDRAW` only for DCC-I-hosted views and queues repaint without background erasure when bounds/clips change. Dark opaque wrapper canvases fill uncovered regions. Native editors remain attached at full dimensions. Actual Windows resize flicker, third-party native wheel capture and GPU editor behavior are not verified here. The Apple native clipping path is retained; its wheel route adds only the requested Horizontal layout handling. Mac AU/DAW and Windows VST3/DAW installation checks remain necessary on those systems.

The kit contains source and the vendor archive, not precompiled Mac/Windows installers. `CHANGELOG.md`, the Mac/Windows build instructions and current installation fingerprints are included. Historical checks below describe older revisions and are not fresh native-platform results for 1.0.1.

## Historical 1.0.0 validation


Latest validation: 2026-10-10 (UTC). The product is a separate Poise Audio derivative of the supplied OpenConsole 3.0.14 source. Earlier revision results are retained below.

## Mac moved-folder build cache recovery

The supplied Mac output reports both a moved `CMAKE_CACHEFILE_DIR` and a changed `CMAKE_HOME_DIRECTORY`. The previous launcher reproduces these same errors using real CMake 4.4 caches after its fixture folder is renamed to `DCC-I 1.0.0 General`.

The Mac launcher now checks both cached paths before touching its private JUCE copy or configuring CMake. It resolves existing directory aliases, then preserves a mismatched or incomplete generated build in a unique adjacent `build-mac-dcci.previous-…` directory. This keeps all old binaries, nested JUCE helper caches and objects together, and starts with a fresh private source/cache tree. Existing backup directories and dangling symlinks are never overwritten. No product source/header, CMake target, Windows launcher or installer code changed.

Six new regressions execute the actual Mac launcher with real CMake configuration/cache operations and stubbed native builds. They cover renamed source folders with spaces, changed build paths with matching source, unchanged verified incremental builds, source symlink aliases, backup collisions including dangling symlinks, and incomplete caches. The relocation case compares every old generated file byte for byte in the backup and verifies the next run stays incremental. All **22 build-freshness regressions pass**. The six Mac commands and both installer hooks pass Bash syntax checks. These tests do not compile or install a native Mac AU/VST3; prior audio/plugin validations below remain applicable to unchanged C++ code.

The full Python run discovers **69 regressions: 59 pass and 10 PowerShell launcher fixtures are skipped because PowerShell is unavailable in this run**. The previous Windows launcher validations are retained below; its code is unchanged. Installer, native editor patch, loading/diagnostic, platform definition and source-check regressions pass.

## Mac atomic snapshot compatibility repair

The user's Mac compiler log establishes a regression in the earlier Windows warning cleanup: `std::atomic<std::shared_ptr<const ChainStateSnapshot>>` instantiates libc++'s primary atomic template, which requires a trivially copyable type. Enabling C++20 is insufficient when the library does not implement the shared-pointer specialization. A minimal probe reproduces the same assertion against real libc++ 18.1.3 headers; that library does not advertise `__cpp_lib_atomic_shared_ptr`.

`AtomicSharedPtr.h` selects the specialization only when the library's feature macro advertises support, otherwise using the C++11 atomic shared-pointer functions. Existing snapshot publication/reads retain release/acquire ordering and shared ownership. The three `PluginHost.cpp` calls are unchanged. Save-cache access stays outside the audio callback. The supported Microsoft library path avoids deprecated shared-pointer calls without suppressing warnings. The Windows `NOMINMAX` repair, bounded build jobs, source receipts, logging, Mac build scripts and all audio/UI features are retained.

`DCCIAtomicSharedPtrTests` compiles with warnings treated as errors and runs against both real libc++ 18.1.3 (fallback) and GCC 13/libstdc++ (specialization). It checks initially empty storage, const loads, retained snapshot lifetime across replacement, reset/destruction, and concurrent immutable publication by two writers and four readers across 20,000 replacements. All eleven shared-code translation units pass Clang 20/libc++ 18 syntax checking. All fourteen product translation units also pass Windows-target Clang 20 checking with Microsoft 14.44 C++ headers, SDK 10.0.26100, patched track-index support and the retained `NOMINMAX` definition.

All eleven shared-code consumers were rebuilt against JUCE 9.0.2/GCC. `DCCIRealtimeStateTests` passes: twenty slow UI saves and fifty worker saves during 88,463 audio blocks produce zero dry blocks; idle sessions stay clean; worker saves/unload return without UI dispatch; native cleanup drains afterward. `DCCILatencyTests` passes its dynamic/serial/parallel compensation, bypass, Undo/Redo, settings Paste and project restoration checks. These are Linux runtime/library tests and Windows-target compiler checks, not native Apple SDK/AU or MSVC linking/DAW runs. A rebuilt Mac package still needs verification on the user's Mac.

All **63 Python regressions pass**, including both platform configuration and PowerShell build receipts, Mac installer/freshness, scanner/load diagnostics and native editor patches. All six Mac command scripts and both package hooks pass Bash syntax checks. The read-only installation check fingerprints include the new atomic helper and match this kit. All product `.cpp` files and the Mac/Windows build and installer scripts match the previous kit; only the host header, new compatibility helper, CMake/test wiring, source checker and documentation changed.

## Windows-only latency compilation repair

The new latency limit in `PluginHost.cpp` calls `std::numeric_limits<int>::max()`. Windows SDK headers included by `PluginCacheLock.h` reintroduce a function-like `max` macro after JUCE's initial macro cleanup. The later `NOMINMAX` definition in `PluginHost.cpp` is too late to prevent it. Windows-target compilation of the actual source reproduced two errors at this call: too few arguments to the SDK macro and an invalid function-to-integer initialisation. The previous C4996 warning cleanup did not address this error.

That revision added an empty `NOMINMAX` definition before headers on Windows, matching JUCE's own empty definition without adding redefinition warnings. At that stage no product `.cpp` or `.h` file was changed: all 45 shared C++ headers/sources and Mac command/installer files matched its preceding kit byte for byte. That did not validate the preceding atomic change on Mac; the subsequently reported Mac regression is corrected above. CMake configuration probes verify the definition is present for Windows and absent for Darwin/Linux.

Clang 20.1.2 targeting `x86_64-pc-windows-msvc`, with the Microsoft 14.44 C++ headers and Windows SDK 10.0.26100, reproduces the failure without the definition and passes with it. All fourteen product translation units pass Windows-target checking: the eleven shared-code consumers plus standalone entry point, isolated scanner and REAPER bridge. The actual private JUCE track-index and Windows viewport patches also pass Windows-target checking in the core, GUI basics, GUI extra, audio processors and headless audio processors modules. The patched track-index code path is enabled for processor/host checks. These are compiler checks, not native MSVC linking, installer execution or Windows DAW tests; the native compiler could not be executed in this environment.

The Windows launcher keeps Release optimisation and LTO while limiting both outer builds and MSVC's `/MP` compiler concurrency to one. It restores the caller's compiler/build environment on exit. Source-content fingerprints force clean compilation for missing/mismatched receipts, including source changes with older timestamps, and preserve incremental builds when only timestamps change. Failed compilation removes the verification receipt. Source changes during a build stop packaging. The complete log and first-error summary are retained.

Ten PowerShell launcher fixtures cover compiler/CMake failure reporting, successful scanner checks, unrecognised failures, content-driven rebuilding, failed-build receipt invalidation, source edits during compilation, bounded compiler concurrency and caller-environment restoration after success/failure. They run the actual launcher in PowerShell 7.6.6/Linux with only its OS gate bypassed and isolated native-tool stubs; they do not replace Windows PowerShell 5.1 or Visual Studio testing. Three CMake platform probes additionally cover the Windows-only definition and unchanged Mac/Linux configuration. All **63 Python regressions pass**, including the existing Mac installer, freshness, loading, wheel and native clipping checks. The six Mac command scripts and both installer hooks also pass Bash syntax checks.

## Windows build warnings and automatic diagnostics

That revision replaced the three deprecated `std::atomic_load_explicit` / `std::atomic_store_explicit` calls with `std::atomic<std::shared_ptr<const ChainStateSnapshot>>` using the same acquire/release ordering. This removed the API usage named by the user's STL4029 / C4996 warnings, but broke compilation on the reported Apple libc++; the capability-based compatibility repair above supersedes its unconditional specialization. The supplied Windows excerpt contained warnings and the final wrapper exception, so it did not establish the underlying Windows build error. No warning-suppression or warnings-as-errors workaround was added.

The Windows launcher automatically records `DCC-I-Windows-build.log` using PowerShell transcription without changing native stdout/stderr or exit-code handling. It closes the transcript on success/failure and prints the first compiler/linker/CMake error with nearby context at the bottom. Failure still stops before packaging. If logging cannot start, it preserves the actual failure and does not report an old log as the current run.

Four new tests execute the actual launcher in PowerShell 7.6.6/Linux with isolated native-tool fixtures. They verify a compiler error following a nonfatal C4996 warning, CMake failure on stderr, warnings-only success through scanner self-test, an unusual nonzero failure without a recognized diagnostic, exit status and closed full logs. Source paths contain spaces and literal brackets. Only the OS gate is bypassed in the fixture; the product launcher remains Windows-only. All **54 Python regressions pass**, including the existing build-freshness, native clipping, installer and diagnostic checks. All eleven consumers of the changed host class compile against JUCE 9.0.2 on Linux. The realtime-state and latency executables also pass with the new atomic snapshot: twenty slow UI saves and fifty worker saves during 61,464 blocks produce zero dry blocks, idle sessions stay clean, worker save/unload returns without UI dispatch, and native cleanup completes. Existing dynamic, serial and parallel latency/PDC checks pass. The six command scripts and both package hooks pass Bash syntax checks. These results do not substitute for a real Windows MSVC build or Windows PowerShell 5.1 run.

## Hosted latency, resource use and manual ordering

The outer processor previously reported zero latency despite hosting delayed effects. It now publishes serial-chain latency through JUCE's native AU/VST3 interface and responds to hosted latency notifications. Parallel linked copies contribute their maximum latency once; shorter lanes receive an output alignment delay. UI-staged delay storage also preserves the reported delay during the DAW's outer plugin bypass. Empty chains add no delay or delay buffer. Delay-only notifications do not change the project-state revision. Audio-thread notifications set atomics for the existing UI timer instead of posting an OS message or calling native state getters.

`DCCILatencyTests` passes with real delay-line fixtures: zero empty latency, serial addition, mode changes from a worker, genuine delayed impulses, no saved-project dirtiness, outer/effect/master bypass, Undo/Redo, settings Paste, project restore, removal, and unsupported-layout pass-through/recovery. A 9.1.6 chain uses nine parallel stereo processors; intentionally different native delays are aligned across all sixteen speakers. JUCE's host-style AudioProcessorGraph compensates an empty track against the delayed track at both 173 and 1,024 samples after rebuilding its compensation graph.

`DCCIChannelOrderTests` passes against the compiled navigator and real JUCE popup windows. Hovering **Put channel before/after** opens a separate adjacent submenu. It tests first/last placement, all session targets despite search, duplicate-name identities, disabled self-targets, missing/stale targets, unrelated sessions, saved manual ordering and resuming DAW order. The cross-process console-link suite additionally confirms both relative placements reach a separate DAW process. The rendered menu is in `Previews/DCC-I-1.0.0-channel-order.png`.

All **fifteen native test executables passed** in this Linux harness, including all twelve layouts through a freshly linked current-source VST3, native factory initialization/termination, multichannel adaptation, live preview, console controls, independent fader history, per-effect settings, bounded history, REAPER bridge mocks and cross-process app linking. Twenty slow UI saves plus fifty worker saves during 108,927 audio blocks produced zero dry blocks. Two hundred parameter Undo/Redo operations during 2,808,918 blocks produced zero dry blocks. The settings suite processed 347,044 blocks with zero dry blocks during native state calls and 68 around existing short membership/configuration locks. Deferred unload released all eighteen active/cached surround processors without waiting for UI dispatch on the caller's worker. The final host/unload checks report no JUCE leak warnings after the shared registry cache cleanup fix.

All **50 Python regressions pass** with the bundled JUCE source available to the native-patch fixture: 17 installer/native-patch, 16 build-freshness and installation-check, 3 wheel-patch, 4 hang-collector, 7 loading-collector and 3 Windows clipping/cache checks. They reject missing latency or either manual submenu marker in every AU/VST3/app fixture and verify read-only installed-marker reporting. The six command scripts and both package hooks pass Bash syntax checks. The installation check's source fingerprints match this kit.

Output smoothing remains intact. Settled unity gain skips multiplication and settled non-unity gain uses JUCE's vector operations. Empty-chain maintenance changes from 30 Hz to 10 Hz; unchanged discovery XML and periodic disk polling are shared by instances in the same process and released when the last host closes. Inactive analyzer-preview workers wait on an event instead of polling every millisecond, and deselecting a remote channel stops its worker and releases its mapped audio ring. Selecting it again starts a fresh ring; the preview regression verifies continued audio/transport delivery. Active analyzers retain live processing.

The optional `DCCI_BUILD_BENCHMARKS` targets reproduce wrapper and idle-preview measurements. These figures compare the previous source kit with this revision using the same Linux x86_64 harness, 128-frame blocks at 48 kHz, no hosted effects and no app mirror. Product code and JUCE audio primitives use `-O2`; other shared JUCE modules retain Debug builds. Each timing is the best of three 30,000-block runs after warm-up and includes buffer refill and metering. They measure wrapper overhead, not the cost of commercial effects or a complete DAW session.

| Channels / settled gain | Previous µs/block | Updated µs/block | Reduction |
| --- | ---: | ---: | ---: |
| Stereo / 0 dB | 0.439148 | 0.216134 | 50.8% |
| Stereo / −6 dB | 0.433326 | 0.275347 | 36.5% |
| 16 / 0 dB | 3.03251 | 1.41595 | 53.3% |
| 16 / −6 dB | 3.35090 | 2.24654 | 33.0% |

Twelve inactive preview jobs produced about 11,121 voluntary context switches/second before the change and 15/second afterward, measured across the test process's threads over 1.5 seconds. This is a scheduler-wakeup measurement, not a CPU percentage. The application also stops deselected workers entirely. A stopped capture releases approximately 1.1 MB of ring storage per formerly previewed DAW instance. No hardware minimum or artificial instance cap was introduced.

Native macOS/AU, Windows, REAPER/Logic/FL/LUNA and Pro-Q 4 spectral mode have not been run for this revision. The bundled JUCE implementations were inspected for native latency notifications, and current Linux processor/host fixtures verify their input to the wrapper. Actual DAW compensation and third-party latency reporting need a rebuilt plugin on the target system. Delay compensation aligns playback; it cannot remove a native effect's live-input delay. Surround copies and the selected app mirror still add real DSP work and memory. These measurements do not guarantee a particular session size on 8 GB or 192 GB machines or seamless live latency/preset transitions.

## Automatic channel adaptation revision

Native multichannel effects retain their exact named speaker buses. Stereo-only effects now use linked processors for matching front/surround/wide/height pairs and separate dual-mono lanes for centre, LFE and unpaired speakers. Mono-only effects use one processor per speaker. The existing primary native interface stays visible and controls all copies. The wrapper shows the instance count; required auxiliary inputs remain silent and their outputs are discarded. MIDI input reaches every lane independently, with only the visible instance’s MIDI output returned.

`DCCIChannelAdaptationTests` passes on JUCE 9.0.2/Linux across all twelve named formats. It verifies all-speaker audio coverage, 5.1 crossfeed isolation, nine stereo versus sixteen mono instances on 9.1.6, required auxiliary silence, linked controls and private presets, per-effect copy/paste, parameter and settings Undo/Redo, project restore, bypass, nonblocking worker preparation, worker save without native getters, failed-copy rollback and complete resource cleanup. A gesture and parameter Undo/Redo preserve the exact processor bank, protecting live DSP tails. Complete preset changes stage replacement copies outside the audio lock. Ordinary control propagation runs off the audio thread at 30 Hz and is not sample-accurate automation.

The existing host, per-plugin settings, realtime-save, multichannel UI, independent fader history, console and cross-process console-link suites also pass for this revision. The multichannel UI test checks that both loaded native interfaces remain visible and the wrapper displays nine linked stereo instances. The module-unload test now covers eighteen stereo processors across an active and a cached 9.1.6 effect, including native release/destruction calls that depend on the UI dispatcher.

All 43 Python regressions pass: 17 installer/native-patch (one non-applicable platform test skipped), 12 build-freshness, 3 wheel-patch, 4 hang-collector and 7 loading-collector checks. The new build-freshness case rejects pre-adaptation binaries in AU, VST3 and standalone fixtures. Command scripts pass Bash syntax checks, and the installation check fingerprints match this source.

These are compiled Linux fixtures, not native Mac/AU or commercial third-party plugin results. Extra instances require extra CPU/memory and remain subject to plugin instance/licensing limits. Some AUv3 effects require asynchronous-only creation and cannot currently be replicated. Unreported private state changes cannot always be linked. Audio passes through while deferred worker preparation completes on the UI. The existing short configuration/publication locks remain; these checks do not establish artifact-free live preset replacement.

## Fader clearance update

The 32 px fader cap previously had only 14 px reserved at each end, clipping its edge against the Solo/Mute row at minimum gain. The output fader now reserves half the cap height plus 4 px of clearance at both limits. The dB ruler and output-meter lanes share that padding, including the speaker-label space in multichannel formats. Input-meter geometry is unchanged.

The changed look-and-feel compiled against JUCE 9.0.2 on Linux and the updated output strip passed a C++ compilation check. A native JUCE widget renderer checked actual slider positions and rendered the fader, output meter and buttons at −60 dB and +12 dB in Stereo and 9.1.6. `Previews/DCC-I-1.0.0-fader-endpoints.png` shows those controls with the cap fully visible, aligned to its ruler and separated from Solo/Mute. This is an offscreen control render; a native Mac build and DAW check are still required. The installation check's source fingerprints were refreshed to match this kit.

## Output gain label update

The independent-mode plugin header now reads **OUTPUT GAIN**. The existing UI regression expectation, build-verification markers, bundled installation check and usage documentation use the same label. The build-freshness fixtures retain the previous **INDEPENDENT OUTPUT** label as a stale build, requiring a rebuild before packaging.

For this label update, all **eleven build-freshness regressions pass**. The bundled installation check accepts **OUTPUT GAIN** and rejects the old label in fixtures for all three formats, and its Bash syntax check passes. The C++ suites were not rerun for this text-only update; their previous results are recorded below. A native Mac rebuild and installation are still required.

## Completed in the available Linux x86_64 environment

The JUCE 9.0.2 Debug **VST3**, **standalone app**, **isolated scanner** and **REAPER extension** targets compile. The VST3 manifest reports DCC-I 1.0.0, vendor Poise Audio, manufacturer `PsAu` and plugin code `DccI`. The scanner's isolated-process self-test exits successfully.

All **eleven CTest suites passed** for the per-plugin settings revision retained in this kit, covering the per-plugin settings menus as well as the existing multichannel, scrolling, metering, independent fader history, REAPER idle-state, save/unload and factory checks. The console-link suite now verifies per-plugin settings Paste and Undo reaching a separate DAW process. Successful runs report no JUCE assertion or leaked-object warnings. Incomplete local linker outputs were relinked before rerunning the affected checks; no product-source change was needed for those build-output repairs.

| Suite | What it verifies |
| --- | --- |
| DCCIRealtimeStateTests | Pre-fader input and post-fader track/output metering across all sixteen channels; saved gain and smoothing; UI and worker saves during audio without dry blocks; DAW UI/worker callbacks never enter native state getters; private preset and live parameter restoration; no-audio idle sessions with and without hosted effects; unchanged notifications/getter echoes, runtime feedback and navigation leave the project clean; genuine preset/control edits still notify; pending restore, more than 8,192 controls and dynamic controls; eight processors saved/released/unloaded without UI dispatch, followed by native cleanup. |
| DCCIMultichannelTests | All twelve named layouts through the real compiled VST3 wrapper; speaker identity and balance routing; all-channel gain/Mute/Solo; last-channel peak/clip/reset; named standalone layout pinning; mandatory silent auxiliary buses; preset bus renegotiation; incompatible-effect retention on layout changes, saved-project restore and remote mirror load; generic plugin background scrolling with parameter protection. |
| DCCIConsoleTests | Shared dB ruler/inverse; green/yellow/red thresholds; ungrouped defaults; relative group faders/pan; group Solo/Mute; smoothed real DSP; independent Solo; DAW-link adoption and absence of double gain; clip latching/reset; project persistence; browser collapse; processing-area resizing and fixed browser height; name-only AU metadata fallback; unavailable DAW-order/link controls; immediate independent-output status; manual reorder without host indices; resuming DAW order when real host indices arrive. |
| DCCIFaderHistoryTests | The real editor’s fader/toolbar: one action per drag; actual DSP and displayed gain restoration; Redo branching; keyboard/no-op gestures; chronological chain/fader history; saved-state compatibility; exact grouped/clamped peer restoration; unchanged unrelated channels; atomic refusal while an affected channel is DAW-linked; no independent history for linked gestures. |
| DCCIPluginSettingsTests | Actual wrapper popup Copy/Paste actions and disabled mismatches; fresh native/private preset and exposed controls; separate immutable plugin/channel clipboards; copy leaves project revision/history unchanged; preserved slot, bypass and unrelated native editors; one-step exact-instance Undo/Redo, including private state in an immediate DAW save; rejected getter/loader/state rollback; source removal; playback during slow native calls; project persistence; chronological parameter history and branching; delayed-paste shutdown cancellation. |
| DCCILoadProbeTests | The collector’s public VST3 ABI loads the real Linux production module, enumerates its factory, constructs and initializes DCC-I, then terminates/releases it. This validates the factory protocol; the CoreFoundation/AppKit macOS path still requires a Mac. |
| DCCIConsoleLinkTests | A separate DAW subprocess publishes two actual DCC-I processors, including a 9.1.6 instance whose channel-16 peak and clip latch are received by the app. The app discovers them, restores a hosted native editor, changes a parameter and verifies the changed audio, pastes per-plugin settings and undoes the paste while verifying the DAW audio, sends output controls, persists groups, moves relative faders exactly once, links pan/Solo/Mute, saves custom names/manual ordering, resumes DAW order, adopts the host's 0 dB fader, sends chain master bypass and removes channels on disconnect. |
| DCCIBridgeTests | Official REAPER API signatures exercised through a mock: runtime channel identity/order, heartbeat and feedback with zero idle FX parameter writes; fader adoption; genuine fader/pan/Solo/Mute edits; commands acknowledged once and not replayed after a UI stall; selection and moved order; unlinked/stale requests rejected; disconnect cleanup. |
| DCCIHistoryTests | Inherited bounded Undo/Redo history and branch behavior. |
| DCCIHostTests | Inherited transactional Add/Paste; lightweight parameter history; retained editor/processor identity; bypass; selection; resizing; cache isolation/clear; stereo/auxiliary buses; scanner behavior; cancellation; deferred release and reentrant native teardown. |
| DCCIUnloadModuleTests | Deferred native teardown after the caller unloads its module handle; active/cached instance cleanup and retained GUI dispatch infrastructure. |

All **seventeen Python installer regression tests pass**, including all-user cleanup scope, preservation of unrelated files, repeat uninstall, upgrade-only cleanup, process-check mode, download cleanup scope, symlink protections and system-only installer destinations. The added regressions execute the actual preinstall/postinstall hooks in marked temporary filesystems, reproduce macOS's `/var` alias, verify canonical root-profile cleanup without relaxing foreign-symlink protections, preserve unrelated REAPER preferences, avoid creating a root bridge or new root-owned REAPER profiles, tolerate optional profile failures, reject inactive target volumes and report essential scanner failures with their exit codes.

The scanner was rebuilt after moving `--self-test` ahead of native GUI initialization. Its self-test exits successfully as UID 0 with both DISPLAY and WAYLAND_DISPLAY unset. Mac script syntax checks pass. The `/var/root` upgrade bug was reproduced before the fix and its regression passes after it. The user's subsequent native Mac log reports a successful installation of the AU, VST3, standalone app, scanner and REAPER bridge.

The user's read-only check then confirmed that the installed AU, VST3 and app exactly matched their local build outputs, but all three still contained **Link groups** while the source matched the corrected icon and **Link group** revision. This identifies stale build outputs rather than an installer destination mismatch. The build now compares content fingerprints and binary checksums, cleans compiled targets when there is no current verification receipt, and validates the new UI text in all three binaries before recording the build. Packaging with `--use-build` requires that verified receipt.

All **eleven build-freshness regressions pass**, separately from the seventeen installer tests. They cover source content changes with older timestamps, timestamp-only changes, missing receipts, old UI code in each format, labels merged into tooltip suffixes by a linker, changed output binaries, source changes during compilation, the actual build script's clean/incremental/clean sequence, and the actual packaging script rejecting unverified outputs before staging. A real CMake/C compiler fixture reproduces an older-timestamp source edit leaving **Link groups** in a normal incremental build, then confirms `--clean-first` rebuilds it as **Link group**. The binary-text reader was also checked against the actual compiled Linux VST3. The user subsequently confirmed the updated installation worked after completing the build/install process. The new multichannel and audio/save/shutdown revision still requires its own native Mac build and run.

The bundled JUCE archive extracts completely. The three inherited patches apply against its unmodified JUCE 9.0.2 source and are idempotent: track index forwarding, AU host resizing and native hosted viewport clipping. Mac build/install/uninstall scripts and installer hooks pass Bash syntax checks.

## Multichannel and interaction revision

The source accepts Mono, Stereo, LCR, Quad, 5.0, 5.1, 5.1.2, 7.0, 7.1, 7.1.2, 7.1.4 and Atmos-wide 9.1.6 with equal named input/output sets. Faders and mute/solo cover all sixteen channels; balance uses named left/right speaker pairs and leaves centre/LFE unchanged. Meters and cross-process snapshots include all active lanes. Standalone settings add a layout selector and up to sixteen hardware channels; physical device routing has not been exercised here.

The new native wheel patch applies after the inherited clipping patch. **Three wheel-patch tests pass** against source extracted from the bundled archive: first apply plus repeated builds, missing clipping prerequisites without partial writes, and changed VST3 anchors rejected safely. The VST3 proxy's unhandled-wheel fallback compiles in the Linux build. Its AppKit event interception, optional VST3 parameter lookup and AU accessibility lookup have not been compiled or run on Mac in this environment. Opaque native editors retain their wheel behavior unless Shift-scroll explicitly requests chain scrolling.

Track menus target the click's screen position rather than the entire list's lower edge. A connected native display is unavailable, so actual popup placement remains a target-platform UI check. The generic editor test verifies background scrolling and preservation of parameter wheel dispatch. The inherited host stress test completed **200 parameter Undo/Redo operations during 652,973 audio blocks with zero dry blocks**; warning polling does not lock the audio chain and named-layout checks use existing bus references without audio-thread layout copies.

The read-only installation checker now recognizes the current post-fader meter and audio/save/shutdown source, linker-merged labels, the standalone layout marker and the post-fader output marker. Its synthetic AU/VST3/app fixture passes without changing installation files or settings. The 17 installer and 11 build-freshness suites remain passing.

## Audio, state saving and session close revision

The input meter beside Copy/Paste remains pre-fader. Track thumbnails now use the post-fader output lanes and output clip latches, matching the right-hand meter. A downstream DAW mixer stage remains outside the insert's audio measurement. The first sample after preparation or restart uses the saved output gain; live automation retains the 15 ms ramp.

Native state capture no longer holds the audio-chain lock. All DAW save callbacks, including UI-thread callbacks, copy an immutable native-state cache and current exposed parameter values without entering a hosted native getter. UI refreshes happen outside those callbacks, and complete incoming state is retained during asynchronous project restore. Parameter mirrors are preallocated, tagged atomics, grow on the UI thread and cover all exposed controls, including controls beyond the inherited Undo limit. Parameter IDs survive XML serialization and allow reordered controls to restore correctly. Shared snapshots select the C++11 atomic shared-pointer functions for macOS libc++ compatibility when the library does not advertise the C++20 specialization.

The regression completed **20 deliberately slow native UI saves and 50 worker saves during 44,159 audio blocks with zero dry blocks**, while parameter automation continued. Reentrant save/shutdown retained the native effect until its state getter returned. A separate eight-processor test saved, released and destroyed the processors from a worker while the UI did not dispatch; all worker calls returned, and native cleanup completed on later UI dispatch. UI listener removal is deferred with callbacks disabled immediately. A UI-thread DAW-save regression rejects any native state getter entered inside that callback and confirms restoration of the latest exposed controls, notified private preset state and output fader. Explicit Copy still captures fresh native state.

## REAPER idle-state and remaining hang diagnostics

The previous bridge was reproduced making **two FX parameter writes during twelve idle timer ticks** after the mock project was saved. Its hidden heartbeat was updated every half-second. The revised bridge uses per-instance local runtime records for heartbeat, track order, mixer feedback, acknowledgements and selection. Its identity comes from an appended non-automatable parameter's name; the bridge never writes it or the legacy bridge parameters. Existing parameter IDs and project serialization remain compatible. The updated plugin and extension must both be installed, with REAPER quit and restarted to reload the extension.

The bridge regression runs those same idle ticks with **zero FX parameter writes and no mock project edits**, while still exercising genuine mixer edits. It also verifies that an acknowledged edit is not replayed after a temporary lease expiry/UI stall. This checks DCC-I's API usage; it is not a native REAPER project test.

The processor regression creates two idle sessions without calling prepare/process or providing any audio clips: an empty DCC-I and a DCC-I with a hosted effect. After save, repeated unchanged private-state notifications, changing runtime feedback and track navigation produce zero persistent-state or parameter notifications to the outer DAW. A getter that queues an unchanged UI notification is captured once and settles without a capture loop. A changed hidden preset and a real parameter gesture each notify the DAW once. Native state differences are compared before opaque-only notifications advance the project state revision.

**Four diagnostic-collector regression tests pass**, covering the REAPER hang collector alongside installer/build/wheel checks. They run the actual `Diagnose-REAPER-Hang.command` with marked tool fixtures, verify five-second sampling arguments, bound collection to the eight newest logs and 2,500 lines per log, preserve source/project/preferences/runtime files, retain sampling failures and reject unmarked test roots. The script passes Bash syntax checks. Its installation check recognizes the current source fingerprints and runtime/save markers in the rebuilt production binaries under synthetic Mac installation paths. Apple's native sampler and macOS REAPER have not been run here.

The user's remaining native REAPER close hang has not been reproduced in this Linux environment. The kit includes the collector so a thread sample and lifecycle log can identify the exact remaining call if the updated build still hangs. No claim is made that every third-party native shutdown stall is resolved.

## Independent fader history and load diagnostics

The source now places independent output-fader gestures in the same chronological history as effect edits. Replay touches only captured independent output controls, applies group members directly to preserve clamped balances and refuses the entire operation before any change if a surviving target is DAW-linked. Console callbacks retain weak channel identities, are discarded with trimmed/reset history and are copied before reentrant host callbacks. FX snapshot comparison excludes console-action metadata, so a fader record does not create a spurious plugin-settings edit. One drag is one action; unchanged gestures leave Redo intact. Project state still stores the output parameter, not the transient callback history.

**Seven load-collector regressions pass**, bringing the Python total to **42** (17 installer, 11 build verification, 3 wheel patch, 4 hang collector, 7 load collector). They execute the real script against marked Mac-tool fixtures, retain AU/VST3 errors separately, detect executable architectures and translated host Code Type, check installed AU identities, skip unavailable Intel/Rosetta execution, preserve all input files, avoid unrelated cache/project data, survive a missing compiler and terminate a hanging isolated test with exit 124. The embedded probe is byte-identical to its reviewed source. All `.command` files pass Bash syntax checking.

The current source audit identified the native-architecture-only build as a potential compatibility limitation, **not** the proven cause of the user's LUNA/REAPER failure. AU MusicEffect identity, MIDI support and all twelve channel layouts are retained. No speculative architecture, AU-type or DAW-bridge change was made. LUNA format/Ignore/browser-context guidance follows its official documentation. `Diagnose-DCC-I-Loading.command` can be run before rebuilding and provides native evidence; bundle/factory success does not prove editor, render or host-specific compatibility.

## Per-plugin wrapper settings revision

Every effect wrapper includes a compact **Settings** button. Its popup offers **Copy settings** and **Paste settings**; Paste is disabled unless the clipboard contains the same plugin identity and format. The separate clipboard retains a deep copy of the native settings and exposed controls, without taking over Copy Channel. Copy enters only the selected effect's state getter and does not create an Undo action or persistent project edit.

Paste captures the destination's current native state, stages one replacement privately, validates its settings and buses, then replaces only that slot under the existing short chain lock. The destination bypass, channel output and grouping remain intact. Other native editors survive; the replaced effect's native interface is shown again immediately. Loader/settings failures leave the original effect and its history intact. A paste creates one **Paste plugin settings** action. Undo/Redo uses the existing bounded inactive-instance cache, preserving private preset state without native state serialization during replay. Saving immediately after Undo uses the newly captured pre-paste private state.

The real-menu regression passed alongside all ten existing C++ suites. Its unthrottled Debug audio loop processed **76,627 blocks**, with **zero dry blocks during deliberately slow native state getters/setters**. It observed 21 dry blocks around the existing short configuration/membership locks, so this check does not establish artifact-free live replacement. The two-process test confirms that Paste and Undo in the standalone mirror reach the DAW's hosted effect and restore its audio level. All **42 Python regressions** pass (17 installer/native-patch, 11 build-freshness, 3 wheel-patch, 4 hang collector and 7 load collector). The scanner self-test and Bash syntax checks also pass. Mac/AU and real third-party effects still require their native build/run.

## Visual review

The preserved previews below predate the per-plugin **Settings** menu; the new menu is exercised through the actual compiled popup in the settings regression.

`Previews/DCC-I-1.0.0-console-preview.png` is rendered by the **compiled JUCE editor**, using synthetic audio and a test-only hosted gain processor with its real native generic editor. It demonstrates all twelve clockwise group colors plus an ungrouped reference track, pre-fader input and post-fader track/output meter thresholds, red clip latches, active Solo and the output strip. The test effect is not an extra product plugin. The minimum-size preview verifies the compact layout. Images are actual component renders, not browser mockups.

The Undo/Redo icon correction connects each arrowhead directly to its curved shaft, mirrors the complete geometry and uses rounded strokes. `Previews/DCC-I-1.0.0-history-controls.png` is a three-times-scale render of the real toolbar, showing enabled Undo and disabled Redo. The VST3 and standalone targets were rebuilt and all six C++ suites passed after this correction; the default and minimum-size layouts were reviewed again.

The DAW-order toggle now has readable text, consistent internal spacing and a dimmed knob when unavailable. The chain-link symbol uses clean, separated outlines and rounded strokes. `Previews/DCC-I-1.0.0-link-controls.png` renders the actual controls in Off, On and Unavailable states and includes the corrected **Link group** label. After these changes, the Linux VST3 and standalone targets compiled and all six C++ suites passed. The console suite simulates AU name-only updates and verifies the manual-order/independent-output fallback; it also confirms host order can be resumed once positions become available. This is a capability regression test, not a native Logic integration test.

`Previews/DCC-I-1.0.0-multichannel.png` shows the real compiled editor in 9.1.6 with individual speaker meters and a retained incompatible-effect warning. The browser is collapsed and the processing pane expanded; test fixtures are not extra product plugins.

Final source packaging checks include ZIP CRC integrity, exact byte equality between packaged files and the source, inclusion of build scripts/tests/dependency licenses, and exclusion of intermediate build directories and test binaries. A SHA-256 source manifest is included.

## Platform limits

The environment has no connected native desktop, Mac, Windows PC, physical audio interface, installed REAPER session or the user's third-party effects. Therefore:

- Mac AU/VST3/standalone compilation and installation have **not** been executed here; Objective-C patches were checked against their source anchors, not AppKit runtime behavior.
- Windows compilation and Inno Setup installation have **not** been executed here.
- Native REAPER behavior is covered by the API mock and two-process integration test, rather than a running REAPER installation.
- Real third-party native editor, licensing, preset/private-state synchronization and DAW shutdown behavior require testing on the target system. Existing OpenConsole lifecycle and clipping fixes are retained; this report does not claim to have resolved every third-party crash.
- Actual DAW fader, pan, Solo/Mute and track selection use the included REAPER extension. Other hosts retain independent output and whatever names/order their plugin interfaces provide.
- Logic automatic DAW order and fader linking remain unsupported by the current AU implementation. The public AU interface and bundled wrapper were inspected; Apple's separate MIDI control-surface route would require an additional bridge with track pairing. No Logic control-surface bridge has been added or tested.
- FL Studio has no DCC-I mixer bridge in this build. Independent output is available; DAW order depends on the host providing VST3 channel positions. No FL MIDI scripting bridge has been added or tested.

## Reproduce the test build

Extract the bundled dependency to a private folder, configure with `DCCI_BUILD_TESTS=ON`, and build the production targets plus the test targets. This generic example assumes the platform's normal JUCE dependencies/toolchain are installed:

```bash
mkdir -p build-test/juce-source
tar -xzf vendor/JUCE-9.0.2.tar.gz --strip-components=1 -C build-test/juce-source
cmake -S . -B build-test -DCMAKE_BUILD_TYPE=Debug -DDCCI_BUILD_TESTS=ON -DFETCHCONTENT_SOURCE_DIR_JUCE="$PWD/build-test/juce-source"
cmake --build build-test --target DCCI_VST3 DCCI_Standalone DCCIScanWorker DCCIReaperBridge DCCIConsoleTests DCCIFaderHistoryTests DCCILoadProbeTests DCCIConsoleLinkTests DCCIMultichannelTests DCCIRealtimeStateTests DCCIBridgeTests DCCIHistoryTests DCCIHostTests DCCIUnloadModuleTests --parallel 2
ctest --test-dir build-test --output-on-failure
DCCI_JUCE_TEST_SOURCE="$PWD/build-test/juce-source" python3 Tests/InstallerTests.py
python3 Tests/BuildFreshnessTests.py
python3 Tests/HostedWheelPatchTests.py
python3 Tests/ReaperDiagnosticsTests.py
python3 Tests/LoadDiagnosticsTests.py
```

The Mac product build applies the patches automatically. On multi-configuration generators, add `--config Debug` to the build and `-C Debug` to CTest. Set `DCCI_TEST_PREVIEW_DIR` to an absolute directory to regenerate the component renders. Test files and runtime connection data are isolated in temporary folders.
