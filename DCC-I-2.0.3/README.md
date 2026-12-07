# DCC-I 2.0.3 — Digital Custom Console

Poise Audio. AU, VST3 and standalone application. This is the complete source kit; build on the destination platform to create its installer.

**Compact source kit:** all DCC-I project files are retained. The bundled JUCE archive omits only optional upstream examples and demo applications; its complete modules, build tools, Projucer and retained license notices are included. See COMPACT-PACK.md for the packaging changes.

## What changed in 2.0.3

- The main channel's group color mark updates when applying, changing or removing a group, without switching pages. This fixes the stale mark reported on Windows while keeping refresh work limited to group changes on the existing UI update loop.
- Launching the installed standalone app automatically places Logic/Live bridge files for the current account, including detected custom Live libraries. The system-wide app covers other accounts at their first launch. Logic's companion starts with the app when Logic is detected and stays connected while the main app remains open. One-time activation still happens inside each DAW. Live 13 beta folders are recognized; native Live 13 compatibility remains unverified. See DAW-LINKS.md.
- A compact, chamfered gold trim cap follows the supplied console-fader reference, with a slightly darker gold face, a darker frame and a restrained contact shadow matching the depth of the smaller Pre-Space FX sliders. The trim, balance and group controls retain their behavior.
- Each hosted insert has a slim CPU bar. The fixed normal-plugin reference is **2% of one audio-block deadline**. Colors follow Plugin Load Analyzer: green below 1%, green-yellow below 3%, yellow below 7%, orange below 15%, red at 15% and above. The number is not total-machine CPU. See CPU-METER.md. Measurements of DCC-I itself, including the optional loudness engine, are in CPU-PERFORMANCE-2.0.3.md.
- A single **Loudness Meter Off / On** button controls the compact movable meter. It starts Off; On opens the window and fills the button blue (gold in the Gold skin). Off stops analysis and hides the window even when it is behind the console. Closing the meter returns the button to Off; re-enabling presents it in front at its retained position. The meter reads post-trim output. See LOUDNESS-METER.md.
- The outer plugin supports **64-bit audio processing**. Empty/unprocessed unity paths retain incoming sample bits; native double-precision inserts receive doubles. A single-precision-only insert is converted locally around that insert. The meters only read audio. No generated noise or dither is added. This cannot remove processing or quantization produced by a hosted plugin or a host using a 32-bit path.
- Each insert has an independent fold arrow. In the side-by-side **Horizontal** layout, folding makes a narrow vertical strip that fits the visible pane, with a right-pointing arrow, a name rotated 90 degrees left and a vertical CPU bar. Expanded titles stay horizontal. The stacked **Vertical** layout retains its compact horizontal folded headers. **Fold all / Unfold all** work from mixed states, and one insert can always be unfolded independently. Native editors stay alive and audio continues processing.
- The Stereo Balance knob shows an accent-colored pan arc. Pan, active loudness and other accent highlights use blue in Dark/Bright and gold in the Gold skin. The existing balance behavior and double-click reset are retained.
- The standalone icon is flat black and white with a filled black interior; the mark, lettering and arrangement are retained. Native Mac and Windows icon resources are included.
- Discovery now starts inside a native application/message loop, retries older scan caches, searches missing Waves shell generations, gives shells additional time, preserves working entries on empty responses, and continues past independent plugin failures. DCC-I is no longer deliberately hidden. **Rescan** checks every entry and is always available outside an active scan. See SCANNING-2.0.3.md.

The complete Mac/Windows builders retain system-wide installation. This ZIP is a source kit, not a prebuilt macOS or Windows installer.

The latency implementation is retained. The regression suite exercises empty paths, hosted delay reporting, dynamic mode changes, bypass, multichannel lane alignment and compensated wet/dry paths, including continuous simulated timelines. DAW compensation still needs to be enabled, and hosted plugins must report their own latency accurately; see VALIDATION.md for measured scope.

## What changed in 2.0.2

**Link group → Plugin insertion, reordering, removal, bypass and parameters** is one combined option. Plugin reordering now follows the same group link as insertion, removal, per-plugin wrapper bypass and exposed parameters; there is no separate reorder switch. Moves use exact plugin-instance identity and source/destination slot checks. Divergent, missing or mismatched slots are skipped, and consecutive queued edits retain their intended order. Enabling the option does not align existing chains. Local Undo/Redo does not broadcast another group edit. See GROUP-PLUGIN-LINKS.md for examples, scope and limits.

A compact chain-and-pause button now sits beside Link group, using approximately one quarter of the original row width while Link group uses three quarters. The chain is centred slightly left as the primary symbol, with a smaller pause mark at its upper right and a clear contour gap. The complete icon has a compact, balanced scale with visible padding from the button edges. **Temporarily Bypass Group Link** suspends every enabled group link on that channel in both directions without changing group or option settings. Its active icon uses the same yellow as Solo. Suspension is runtime-only: it is not saved, does not mark the project modified and does not replay edits made while suspended when linking resumes.

The channel's suspension flag and icon update immediately. Parameter-baseline maintenance is deferred to the next UI turn so clicking does not synchronously scan every exposed control on a large chain. No audio-thread scan, extra audio buffer, lookahead or DSP pass was added.

Simplified Chinese and Traditional Chinese use a 12% visual-size increase so their glyphs do not read smaller than Japanese. Japanese uses a slightly heavier regular style—W4 on macOS, Semibold on Windows and Medium on Linux—while roles that were already bold retain their heavier style. Platform-appropriate system sans-serif families apply to Asian text, including popup menus, alerts and tooltips. All seven interface languages remain available.

## What changed in 2.0.1

Per-plugin wrapper bypass/re-enable joined the grouped plugin option, with exact instance/slot checks, coalescing, source/target identity guards and normal latency/history updates. The standalone companion supports explicit insertion, removal and bypass intent separately from saved state and local Undo/Redo. A timing issue in the companion's initial ready handoff was also corrected.

The standalone app received the supplied dark-blue DCC-I icon on macOS and Windows, and the Windows installer uses the same artwork. See Assets/README-icons.md for the artwork and native resources.

Pre-Space FX's French, Spanish, German, Japanese, Simplified Chinese and Traditional Chinese labels, tooltips and history wording now describe processing before reverb/delay and other spatial effects. Other existing translations and the Pre-Space DSP are unchanged. The two 2.0.0 fixes—assignment window focus and preserving the current value on automation assignment—are retained.

## What changed in 2.0.0

- The output stage is always an independent **TRIM**. Native DAW mixer fader linking is removed. Existing DAW track-order/navigation bridges remain available.
- The main trim cap is taller, slimmer and gold in Dark, Bright and Gold themes. Its centre marker lights while the channel is audible/unmuted and goes dark when muted or suppressed by another solo. The drawing uses small vector gradients, with no animated texture.
- **TRIM** replaces the former chain-link icon above the balance knob. The old OUTPUT GAIN / DAW CONTROLS LINKED header text is removed. Tooltips read “Output Trim. Double-click to reset.” and “Stereo Balance. Double-click to reset.” (localized).
- Every track has **128 independent Automation Assignments**. Open **Automation** above its chain, or choose a hosted plugin's gear → **Assign automation…**. Select a parameter, then choose the matching DCC-I parameter in the DAW's automation lanes. Names follow **Plugin Name - Parameter**.
- A plugin's gear → **Rename plugin…** sets its instance alias. Leave it empty to restore the original name. Headers, Jump to, assignment menus and automation names follow the alias.
- The DAW Links setup heading is simply **DAW Links**.

## Automation Assignments

The assignment window is a separate, resizable, movable window. Each DCC-I track owns its own slots; neither groups nor another track share them. Each slot has a stable DAW parameter ID (`hostedAutomation001` … `hostedAutomation128`). Renaming or reordering plugins does not move their automation to another slot. Removing a plugin disconnects its assignments; adding the same plugin again does not silently inherit its automation. Clear or reassign the slot explicitly. Slot mappings and aliases are saved with the session and participate in DCC-I Undo/Redo.

To draw automation, select **DCC-I** as the DAW's automation target, then the assigned name/slot. To record knob movements, arm the DAW's appropriate Touch/Write automation mode and move the native plugin's control. DCC-I forwards its control gestures/values. Playback values reach the hosted processor at the block boundary and all multichannel copies receive the same value. DCC-I adds no audio buffers or lookahead. Third-party plugins retain their own latency and smoothing.

Only exposed, automatable plugin controls can be assigned. Meters/read-only and plugin-declared nonautomatable controls are unavailable. Automation lanes use normalized percentages; the native interface retains its own units. Hosts may cache dynamic parameter names; if a lane still shows “Automation 001”, use the slot number shown in the assignment window and refresh/reopen the DAW's parameter list. IDs remain stable. Standalone operation does not create a separate automation timeline; use the DAW's DCC-I instance for curves, including when assignments are edited from the companion app.

When DCC-I is itself inside PatchWork, Metaplugin/Superplugin or StudioVerse, the outer wrapper must expose/map DCC-I slots to its own automation controls for the DAW to see them. Native Pro Tools track-order synchronization through these wrappers is not implemented or verified; see DAW-LINKS.md.

## Build and install

**macOS:** extract the entire folder, quit your DAW and DCC-I, then run `bash Build-DCC-I.command`. This builds AU, VST3, app, isolated scanner and REAPER bridge, verifies matching binaries and creates `DCC-I-2.0.3-macOS.pkg`. Follow the build's install prompt. The package installs into `/Applications` and `/Library/Audio/Plug-Ins` and includes the uninstaller. Intel deployment target is macOS 10.12; Apple Silicon starts at 11.0. Native host/OS testing is still required; deployment metadata alone is not certification of every host and OS.

**Windows:** install Visual Studio C++ desktop tools, CMake and Inno Setup. Fully extract the ZIP first (never run a build from inside Explorer's compressed-folder view). Double-click `Build-DCC-I-Windows.cmd`; run the resulting `DCC-I-2.0.3-Windows-x64-Setup.exe`. This builds the VST3, standalone app, isolated scanner and REAPER extension. See README-Windows.md. The scripts detect supported installed Visual Studio toolsets and handle moved build folders. No precompiled Windows binaries are included in this source kit.

Keep the app and DAW plugins on the same version. Existing plugin/bundle IDs and previous parameter IDs remain in place so old sessions can reopen. The old fader-link parameter is retained only as inactive, nonautomatable compatibility data. A saved link never reconnects or changes the host mixer on load.

## Other features retained

Multichannel hosting, linked mono/stereo copies across speaker channels, hosted plugin interfaces, global/per-chain horizontal/vertical layouts, drag/drop/arrows, Jump to, plugin/chain settings copy/paste, 12 local groups, trim/pan/solo/mute group controls, post-trim meters, Pre-Space FX with DeEsser and fine-tunable filters, history, themes, languages and the standalone companion remain included. Pre-Space filter slope progression includes the corrected 1.0.3 spectral-factor implementation.

For bridge setup see **DAW-LINKS.md**. For development continuation see **HANDOVER.md**. For tests, measured scope and limitations see **VALIDATION.md**. Source licensing and JUCE notices remain in THIRD-PARTY-NOTICES.md.
