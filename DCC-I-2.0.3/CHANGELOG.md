# 2.0.3 — 7 December 2026

Fixed the selected channel's group color mark remaining stale until a page switch, reported on Windows. The existing UI update path now invalidates the parent header when the viewed group changes, including ungrouping. Track selection initializes the displayed group immediately. No new timer or audio work is added; cached partial-redraw coverage exercises all 12 colors in all three skins.

Added per-account automatic Logic/Live bridge placement at standalone startup, custom Live User Library discovery through read-only preferences, and Live 13 beta folder recognition. Matching owned files and caches stay untouched; updates retain backups. The app and DAW Links page share one Logic companion, with automatic start when Logic is detected and a remembered OSC port. DAW activation remains one-time manual setup. Existing track matching, wire protocols and DSP/PDC algorithms are retained. Added extended sample-alignment and installation regression fixtures; native Live 13 certification remains outstanding.

Horizontal folding now uses narrow vertical strips with a right-pointing arrow, counterclockwise rotated plugin names and vertical CPU bars; stacked Vertical folding retains its compact horizontal headers. Fold-all/unfold-all and individual mixed states remain independent. Consolidated loudness into one translated Off/On button with blue active fill, gold in Gold skin. Added a theme-aware bipolar pan arc. Native editors stay alive, and audio, scan and DAW-link algorithms are retained.

Reference-shaped gold trim cap with a moderately darker face, dark frame, gentle gradient and light contact shadow; per-insert CPU bars with a fixed 2% normal reference; optional Cockos-derived loudness analysis and movable window; double-precision hosting with local single-precision insert conversion; precision-safe latency history; flat black-and-white app icon; native application scanner startup, Waves shell recovery, cache migration, preserved entries on empty scans, continued scanning after independent failures, and visible DCC-I entries. Existing system-wide Mac/Windows installer destinations and plugin/parameter identities are retained.

Latest frame refinement: preserve the cap shape and marker, darken the gold face and frame, and add restrained ambient/contact shadows to match Pre-Space FX sliders. This is a drawing-only change.

Depth refinement: keep the existing gold silhouette and marker while replacing the broad faceted inset with one gentle gradient and a thin highlighted rim, matching the small console sliders. This change is visual only.

Follow-up: brighter, flatter fader shading and a reproducible benchmark of DCC-I's own audio-processing cost. Waves-only load recovery handles obsolete shell paths through exact scanned identity, normalizes internal shell executable paths, and removes superseded missing duplicates after a successful scan. Ordinary VST3/AU loading paths are retained. See CPU-PERFORMANCE-2.0.3.md and SCANNING-2.0.3.md.

# 2.0.2 — grouped reordering, temporary link suspension and typography

Added plugin reordering to the existing **Plugin insertion, reordering, removal, bypass and parameters** option. It uses exact instance identity and source/destination slots, preserves consecutive queued edit order and skips missing or mismatched chains. The standalone companion transports explicit MOVE intent; local Undo/Redo and arbitrary state recall do not broadcast another group move.

Added **Temporarily Bypass Group Link**, a compact chain-and-pause button beside the narrower Link group button. It suspends every enabled group-link category on its channel in both directions, retains group/option settings and uses Solo's yellow when active. Suspension is runtime-only, does not dirty or save with the project and does not replay old edits on resume. Its flag updates immediately while parameter-baseline maintenance is deferred to the next UI turn. The refined artwork keeps the chain primary and centred slightly left, with a smaller pause at its upper right and no intersecting strokes. The complete symbol is scaled down with visible padding from the button edges.

Selected platform system sans-serif families for Japanese, Simplified Chinese and Traditional Chinese. Chinese receives a 12% visual-size increase; regular Japanese uses a slightly heavier style while already-bold roles retain their weight hierarchy. Popup and alert font selection follows the actual translated language. Dark, Bright and Gold themes and all seven interface languages are retained.

Verified a complete macOS Universal AU/VST3/app/scanner/REAPER build and 25 selected CTest checks. Windows source, launcher and installer configuration are included and their targeted fixtures passed; native Windows/MSVC compilation, installer execution and Windows DAW testing were not performed in this environment.

# 2.0.1 — grouped plugin editing and spatial preprocessing wording

Added per-plugin wrapper bypass/re-enable to the existing Plugin insertion, removal, bypass and parameters option. Exact identity and slot matching, source/target instance guards, coalescing, busy-peer retries, late-copy catch-up and explicit companion intent apply. Incoming companion bypass also refreshes latency/PDC. All six translations are updated; version remains 2.0.1.

The Link group caption is shortened to Plugin insertion, removal, bypass and parameters in English and all six translations. The English interface uses color, including Ungrouped / remove color mark. Version remains 2.0.1.

Added the reference DCC-I artwork as the macOS standalone bundle icon and Windows executable/installer icon. Native resources are generated from one PNG master, and artwork participates in source-content build verification. Version remains 2.0.1.

The combined Link group option is named Plugin insertion, removal, bypass and parameters, with matching wording in all six translations and the setup instructions. Removal requires the exact same plugin in the exact same slot. Repeated instances, queued slot shifts, in-flight group copies and companion edits have explicit identity checks. Companion insertion/removal intent is separate from saved state and local Undo/Redo.

Added the opt-in Plugin insertion, removal, bypass and parameters group link. Additions append independently; removal and parameter updates require exact plugin identity and slot. Mismatched/missing slots, other groups and session scopes are skipped. UI deltas coalesce without extra audio buffering or native editor copies, and queued edits preserve per-track order. Failure/cancellation, disabled links, state/history, aliases, meter exclusion and source automation receive explicit checks.

Companion editing dispatches at the DAW source. The initial remote-ready handoff captures its baseline before enabling editing, preventing immediate post-load edits being swallowed. Pre-Space labels/tooltips/history were reviewed in all six translations for the specific meaning of processing before spatial effects. Other existing translations and DSP are unchanged. Both 2.0.0 hotfixes are retained.

# 2.0.0 — independent trim and hosted automation

Removed native DAW mixer linking; retained track order/navigation bridges and inactive legacy parameter IDs. Added a slim/tall gold trim cap in every theme, mute/solo centre indication, TRIM label and reset tooltips. Removed old header mode text and DAW Links Preview label.

Added per-track Automation Assignments: 128 stable outer DAW parameter slots, bidirectional value/gesture feedback, block-boundary playback including multichannel replicas, movable assignment window, per-plugin gear assignment, persistent identity, missing-target protection, and saved/history metadata. Added per-instance aliases reflected in headers, Jump to, menus and automation names.

See README.md for use and VALIDATION.md for the verified scope. Earlier historical changes follow.

---

# 1.0.3 slope progression correction (supersedes the previous slope fix)

Increasing HPF/LPF slope now consistently steepens the complete transition: stronger rejection on the stopband side and a flatter response on the passband side. The selected cutoff remains at -3.01 dB and passband gain remains unity. This corrects the 200 Hz / 24-to-27.7 dB/Oct regression, where the previous pole morph made the knee gentler despite a larger slope value.

The implementation uses stable spectral factors of ordered power responses at the controls' existing 0.1 dB/Oct steps. No dry/wet stage blend, moving-pole morph or runtime iterative calibration remains. Fixed 6/12/24/48 dB/Oct responses remain Butterworth. Intermediate shapes transition between adjacent integer orders; the distant stopband asymptote is the upper adjacent integer order, rather than a mathematically exact fractional order at all frequencies. The complete shape and nominal knee steepness progress in the correct direction.

The small constant prototype table is shared across instances. No audio buffering, lookahead, allocations or extra channel replicas were added. Python/NumPy are only needed to regenerate the development table, not to build, install or run DCC-I. Saved controls, existing bridges and visual fixes are retained. Intermediate slope settings intentionally have corrected responses. Rebuild and install this complete kit; version remains 1.0.3.

---

# 1.0.3 filter slope response correction

HPF/LPF slope fine tuning now preserves the selected frequency at the -3.01 dB cutoff. Additional filter poles move into range progressively instead of blending a dry signal with a phase-shifted stage. This removes the intermediate-slope cutoff dip and stopband ripple. Fixed 6/12/24/48 dB/Oct settings retain their Butterworth responses. Intermediate settings are smooth filter-shape morphs; their labels are not a guarantee of an exact fractional asymptotic order at every frequency.

No lookahead, audio buffering, allocations or per-channel calibration were added. Calibration is bounded coefficient-time work when filter settings change. Existing 5 ms retuning transitions, saved controls, DeEsser, themes and bridges are retained. Saved intermediate slope settings intentionally sound different because their response is corrected. Rebuild and install as usual; version remains 1.0.3.

---

# 1.0.3 meter and Bright-theme polish

The mono/stereo output clipping indicator is now a single rounded red light aligned to the meter lanes, with no overlapping per-channel rectangles or uneven lower edge. Clipping thresholds, latch timing and click-to-clear behavior are retained. Surround meters retain individual channel clip indicators.

The Logic OSC input port field now refreshes its current text runs, selected text, caret and surrounding colors when the theme changes. Bright displays the existing number in black; Dark and Gold retain their respective palettes. The field uses the console font and its port value is preserved.

Rebuild and install the complete kit as usual. Version remains 1.0.3; the filter fine-tune fix and existing bridges are retained.

---

# 1.0.3 filter fine-tune visibility fix

HPF and LPF Fine tune now reveal their frequency and slope controls immediately, even when the surrounding card keeps the same dimensions. Closing and reopening those controls works without a window resize or another parameter adjustment. The DeEsser expansion, Dark/Bright/Gold themes, source-bound build verification and Logic/Live bridges are retained. No filter DSP, saved parameter values or audio buffering changed.

Rebuild/install the complete extracted kit using the usual build command.

---

# 1.0.3 compiled-build verification fix

The Mac packaging verifier now validates retained, source-hash-bound identities in the editor, settings and Pre-Space UI components. It no longer infers an old build from missing human-readable UI strings in current kits. The source checksum and exact output-binary checks remain active. If an identity is absent, the error names the component and expected source hash.

Use the complete updated source folder and rerun `Build-DCC-I.command`. The first build regenerates the identities and rebuilds the outputs. This update retains the Mac Bonjour linker correction, Dark/Bright/Gold themes and the Logic/Live preview bridges. No processing or bridge behavior changed.

---

# 1.0.3 Mac Bonjour linker fix

Removed the incorrect standalone `-ldns_sd` link flag from the Apple build. macOS provides the DNS-SD C API through its automatically linked libSystem. This fixes the configuration responsible for `ld: library 'dns_sd' not found`; no extra package installation is required. The Logic discovery source, Live bridge, audio DSP and Dark/Bright/Gold themes are retained. Rebuild with `Build-DCC-I.command` after extracting this updated kit.

---

# 1.0.3 theme update — Dark, Bright, Gold

- Theme choices now appear in this order: **Dark, Bright, Gold**. Gold uses warm charcoal surfaces with gold highlights and ivory text. Bright is the white theme, renamed from Light.
- A fresh installation defaults to Bright. Existing saved Dark/Light/Gold choices are preserved; an older preferences file with no theme also adopts Bright. Choose Bright once in Settings if you already saved Dark.
- Theme changes apply across DCC-I windows. Numeric readouts and editors, popup menus, selected buttons and secondary labels use the active palette. Meter warning colors retain their signal meaning. Hosted effects retain their own native interfaces.
- Remains version **1.0.3**. Rebuild/install the complete extracted folder as usual. This source kit includes the previous Logic/Live preview bridges for testing, with their setup instructions and performance limitation retained in DAW-LINKS.md. No bridge behavior or DSP has been changed for this theme update.

---

# Logic and Ableton Live bridges — preview

This revision includes new Logic Pro and Ableton Live 10–12 control bridges, setup controls, native fader feedback and reconnect safeguards. **Read [DAW-LINKS.md](DAW-LINKS.md) before use.** These integrations require host testing; no precompiled native installer is included. Existing REAPER support is retained.

# DCC-I 1.0.3

Publisher: Poise Audio. Existing plugin identifiers, channel layouts, native editor hosting and deployment targets are retained.

- Add six DeEsser ratio choices: 2:1, 3:1, 4:1, 8:1, 10:1 and INF:1. New instances default to 4:1.
- Pair the presets with progressively softer rounded knees: 1.5, 2.25, 3, 4.5, 5 and 6 dB. INF:1 retains its preceding transfer curve.
- Add console-style Ratio/Knee fine controls with Cmd/Ctrl adjustment, live values, readable Light-mode text and immediate card expansion.
- Preserve existing saved Pre-Space settings as INF:1 / 6 dB when ratio/knee fields are absent. Save the new pair through projects, history, channel copy and remote control.
- Keep full-rate adaptive detection, shelf gain updates, linked channels, GR telemetry and zero added buffering. Use exact root forms for common finite ratios and an accurate power for other fine ratios.
- Update Mac/Windows build and installer versions to 1.0.3. The Windows launcher now explains when the package is incomplete or is being run inside its ZIP.
- Dim the global power icon when the chain is bypassed in both themes, matching inactive-icon styling while keeping the button clickable to restore processing.

See QUICK-START-1.0.3.md and VALIDATION.md for controls, migration and tested limits.

# DCC-I 1.0.2

Publisher: Poise Audio. Existing AU/VST3 identities and parameter IDs are retained.

Interface corrections — 27 October 2026:

- Explicitly refresh Pre-Space numeric value and editing colors so cached readouts remain black in Light mode.
- Add a DeEsser GR bar with a 0–24+ dB ruler and an uncapped numeric readout. Reuse the existing UI meter poll and DSP measurement; forward source GR to the connected app even when native analyzer preview is disabled.
- Add previous/next triangle buttons beside both filter slope dropdowns, stepping through 6/12/24/48 dB/Oct. Endpoint arrows disable; frequency, fine adjustment and Undo/Redo behavior are preserved.
- Keep slider values and selected ComboBox labels out of static translation binding so their visible text stays live.
- Replace filter frequency dropdowns with highlighted preset button grids; retain slope selectors and fine controls.
- Use miniature rectangular console fader caps and consistent console fonts throughout owned controls, menus and settings.
- Add a persistent shared Dark/Light theme, including white surfaces, blue accents and black text in Light.
- Shorten Jump to and rename the English de-esser button DeEsser.
- Give console tooltips a separate temporary native window so embedded plugin views cannot cover their text. Scope lookup to the owning console and constrain wrapped tips to the screen.
- Reuse browser controls/catalogues across tracks, coalesce native interface construction to the latest click, and publish lightweight remote plugin menu names independently of mirror loading. Repeated watches avoid redundant state exports.

- Added per-track and per-chain plugin jump selectors.
- Added project-saved chain layout overrides with an option to follow the existing global layout.
- Added four saved one-way Lead/Follow control links per hosted effect, same/opposite direction, clear/edit/toggle gestures and an exclusive 1–4 keyboard target.
- Added offline-by-default Pre-Space FX: linked adaptive high-shelf de-essing, a fixed continuous soft knee, quick HPF/LPF selections and optional frequency/slope fine controls. Collapsing preserves settings and takes the section offline. Built-in DSP introduces no added buffering latency.
- Kept sample-by-sample de-esser control updates. Optimized the static filters with equivalent double-precision equations, skipped unused paths, and smoothed frequency retunes rather than reducing the update rate.
- Removed inactive native Undo retention. Removed/replaced processors and multichannel copies retire through the native cleanup queue; structural Undo reloads their saved settings. Active parameter/fader Undo preserves processors and DSP state.
- Added optional standalone live DAW analyzers, default off, and retirement of unviewed mirrors while preserving owned native editors and forwarding outgoing edits.
- Saved new settings and links with projects, chain/effect copy operations and history. Added a remote metadata-only path that avoids reapplying unchanged native presets.
- Translated the new controls into all existing languages and preserved the larger Asian-character font policy.
- Updated release/build checks to reject binaries without the new feature markers. Existing Mac compatibility targets and Windows build/cache handling are retained.

See QUICK-START-1.0.2.md and VALIDATION.md for behavior and test scope. This source kit does not add AAX or Logic/FL mixer bridges.

# DCC-I 1.0.1

Publisher: Poise Audio. Plugin identity and parameter IDs are unchanged.

- Reworked populated-session shutdown: stop DCC-I processing immediately, then retire editors, processing copies, active effects, Undo-cached effects and staged loads through one cooperative native cleanup queue per loaded DCC-I binary. Nested message loops cannot re-enter another queued teardown.
- Kept complete saved-project chain restoration, including opaque effect state, exposed controls and output gain; closing does not enter fresh native state getters or create recovery files that override the DAW project.
- Updated the header subtitle to Digital Custom Console.
- Added a Settings page, clear-cache button and expandable language selector.
- Enlarged Japanese and Chinese interface text, including language names, menus, tooltips and search fields.
- Added French, Spanish, German, Japanese, Simplified Chinese and Traditional Chinese interface translations with native language names, including context menus.
- Added a shared Vertical/Horizontal effect layout, wheel scrolling and full-size native editor frames.
- Added blue effect bypass indication, triangle reorder arrows and gear settings buttons.
- Added effect header drag/drop with edge/wheel scrolling and one-step Undo/Redo.
- Saved each instance's editor dimensions in host state, with debounced resize notifications.
- Batched Windows native clipping/redraw operations to reduce white resize flashes.
- Added universal Mac release builds with Intel Sierra 10.12 and Apple silicon Big Sur 11.0 deployment targets, and verification of both slices of all five installed executables before packaging.
- Removed the Mac REAPER link's macOS 10.15 filesystem dependency, retained the Windows backend and enabled compile-time API availability checks.
- Added a legacy Mac VST3 integer parser fallback and a read-only installation diagnostic command.
- Corrected the Mac deployment checker to read the REAPER dylib's legacy Intel deployment field instead of its internal library version; all architecture and minimum-OS gates remain enabled.

Audio processing, hosted latency compensation, linked multichannel adaptation, post-fader meters, independent fader history, Copy/Paste and existing build/cache recovery are retained.
