# 1.0.3 theme update — Dark, Bright, Gold

- Theme choices now appear in this order: **Dark, Bright, Gold**. Gold uses warm charcoal surfaces with gold highlights and ivory text. Bright is the white theme, renamed from Light.
- A fresh installation defaults to Bright. Existing saved Dark/Light/Gold choices are preserved; an older preferences file with no theme also adopts Bright. Choose Bright once in Settings if you already saved Dark.
- Theme changes apply across DCC-I windows. Numeric readouts and editors, popup menus, selected buttons and secondary labels use the active palette. Meter warning colors retain their signal meaning. Hosted effects retain their own native interfaces.
- Remains version **1.0.3**. Rebuild/install the complete extracted folder as usual. This source kit includes the previous Logic/Live preview bridges for testing, with their setup instructions and performance limitation retained in DAW-LINKS.md. No bridge behavior or DSP has been changed for this theme update.

---

> **Preview checkpoint — release paused for performance work.** The new bridges are not verified in native Logic/Live sessions. A 256-track Live API simulation showed significant control-thread overhead; do not replace a working release with this checkpoint for production. See DAW-LINKS.md and VALIDATION.md.

# Logic and Ableton Live bridges — preview

This revision includes new Logic Pro and Ableton Live 10–12 control bridges, setup controls, native fader feedback and reconnect safeguards. **Read [DAW-LINKS.md](DAW-LINKS.md) before use.** These integrations require host testing; no precompiled native installer is included. Existing REAPER support is retained.

# DCC-I 1.0.3 — selectable DeEsser ratios

Publisher: Poise Audio. AU, VST3 and standalone retain their existing plugin identity.

## DeEsser ratio and knee

New instances start at **4:1**, with a **3 dB rounded knee**. Pre-Space and its processors still begin offline. Existing saved Pre-Space settings from 1.0.2 recall **INF:1 with the original 6 dB knee**, preserving their preceding sound.

The six **Ratio** buttons choose these paired defaults:

| Ratio | Default knee width |
| --- | ---: |
| 2:1 | 1.5 dB |
| 3:1 | 2.25 dB |
| 4:1 | 3 dB |
| 8:1 | 4.5 dB |
| 10:1 | 5 dB |
| INF:1 | 6 dB, matching the preceding curve |

Every knee is rounded. Higher preset ratios have a broader, softer transition. The DeEsser's **Fine tune** button reveals **Ratio** and **Knee** sliders using the existing console fader style. Drag, type a value, or hold **Cmd / Ctrl** for finer movement. Ratio supports intermediate values and an **INF:1** endpoint. Knee adjusts from **0.5–6 dB**, so it always remains rounded.

Fine ratio movement follows the knee progression while retaining your manual knee offset within its allowed range. Selecting a ratio button restores that preset's ratio and knee together. A custom ratio appears in the Ratio heading when no preset exactly matches. Fine values persist even when the fine controls are hidden. The pair participates in Undo/Redo, project recall, channel Copy/Paste and connected-app control. Update the DAW plugin and app together for these new settings.

The existing shelf processing, adaptive attack/release and uncapped reduction remain. This update adds no audio buffering or lookahead.

## Jump to an effect

Use **Jump to** above the processing area, or the small triangle beside a channel in the track list. Choose an effect to bring its wrapper into view. The rest of the chain stays loaded and its native interfaces remain present.

## Choose a layout for one chain

The layout selector above each chain offers **Follow global layout**, **Vertical** and **Horizontal**. New chains follow the existing global button. An explicit choice affects that chain only and is saved in the DAW project or standalone session. Select Follow global layout to rejoin the shared preference. Arrow reordering, header dragging and wheel scrolling follow the chain's chosen direction.

## Link two controls

Each hosted effect has four numbered slots and a **K** keyboard-target button.

1. Click an empty slot to open **Link Controls**. Double-click any slot to edit its assignment.
2. Choose **Assign Lead** and **Assign Follow** from the plugin's exposed controllable parameters.
3. Choose **Same direction** or **Opposite direction**. Completing the first assignment enables that slot.
4. Click a configured number to enable or disable it. Right-click a number and choose **Clear** to remove that slot's assignment.
5. Click **K** to make that hosted effect the keyboard target. Arming another effect disarms the previous target. With the DCC-I window receiving keyboard input, keys **1–4** operate its slots. Text-entry controls keep their numeric input.

Moving Lead changes Follow by the same **proportion of its normalized range**. Moving Follow leaves Lead alone. For example, a lead movement of 10% moves Follow by 10%, inverted when requested. Different plugins can use different nonlinear or stepped parameter scales; this is not a universal equal-dB link. Follow clamps at its endpoints without storing extra movement. Circular links are rejected. All four assignments and their enabled states are saved with the hosted effect. Keyboard targeting is a temporary UI choice.

## Pre-Space FX

Click **Pre-Space FX** to expand the built-in section before the hosted chain. Opening it does not automatically turn its processors on. Use separate **DeEsser** and **Filters** power buttons.

The fixed order is **de-esser → HPF → LPF → hosted effects**. The de-esser uses linked high-shelf reduction, selectable ratios with rounded knees, adaptive attack/release and no separate gain-reduction range cap. Frequency defaults to **5000 Hz**, adjustable from **2000–16000 Hz**. Drag the sliders or type values. Hold **Cmd on Mac / Ctrl on Windows** for fine dragging or fine wheel adjustment.

The **GR** meter under Threshold shows the DeEsser's current gain reduction, not its input level. Its bar has a **0–24+ dB** scale; the numeric value continues beyond 24 dB. It clears when DeEsser is disabled, Pre-Space is collapsed or the chain is master-bypassed. In the connected app it reads the source DAW instance, without requiring live native analyzer processing. Use matching app/plugin builds for this telemetry. Numeric readouts and value-entry text use black in Light mode and the console's light text in Dark mode.

| Control | Quick choices |
| --- | --- |
| HPF buttons | Off, 100, 150, 200, 300, 400, 500, 600, 1k |
| LPF buttons | Off, 20k, 18k, 16k, 15k, 12k, 10k, 8k, 6k, 5k, 4k, 3k |
| Slopes | 6, 12, 24, 48 dB/Oct |

Use the **left/right triangle buttons** beside either slope dropdown to step down/up through its four choices. The dropdown remains available for direct selection. Arrows stop and dim at the lowest/highest slope; changing the slope preserves the frequency and participates in Undo/Redo.

**Fine tune** reveals each filter's frequency and slope sliders. Selecting a quick frequency resets that frequency to its nominal value while preserving the chosen slope. Selecting a slope resets its slope fine value while preserving the frequency. Interior frequency presets sit in the slider's middle: **200 Hz** spans **151–299 Hz**. Endpoint examples are **100–149 Hz** and **18001–20000 Hz**. Fine slopes morph between neighboring responses; exact quick slopes use their corresponding Butterworth orders.

Click Pre-Space FX again to collapse it and take its processing offline after a short click-prevention fade. Reopen it to recover its previous values and power-button states. Its settings, layout, and control links participate in DCC-I's history and project saving. The built-in DSP adds no buffering latency. A rapidly changing gain processor cannot guarantee mathematically zero harmonics for every signal.

## Appearance

The top-right global power icon dims gray when its chain is bypassed and returns to normal contrast when processing is active. It stays clickable in either state.

**Settings → Theme → Dark / Light** selects the shared DCC-I appearance. Light uses white surfaces with the console’s blue accents and black text. The preference is saved and propagates to other DCC-I windows; it does not edit the DAW project. Native third-party plugin interfaces retain their own appearance. Console controls share one font family per platform and the existing larger Asian-character sizing. The Pre-Space sliders use miniature rectangular console fader caps with live editable numeric readouts.

Console tooltips use a separate temporary window so embedded plugin views can no longer cover their text. Track switching gives selection a redraw interval before opening native interfaces and waits for an open jump menu to close. Plugin startup itself still depends on the hosted effect.

## Memory and connected-app analyzers

Removed or replaced effects retain **settings only** for Undo. Their native processors, including multichannel copies, retire through the existing cleanup queue. Undo reloads the effect when needed; ordinary parameter and output-fader Undo keep the active processors intact. The combined settings/history budget is 64 MiB per chain with up to 64 actions.

In the connected standalone app, **Settings → Application → Live DAW plugin analyzers** enables the extra silent processing copy needed for native EQ spectra and compressor meters. It defaults off to avoid this extra CPU work. DCC-I's own remote signal meters and editing still work. Copies whose interfaces are no longer owned by an open view are unloaded after a short grace period; returning to them reloads from the DAW. A currently owned native interface is preserved.

Third-party effects and multichannel replication still have their own CPU/RAM costs. No minimum-memory lockout or artificial instance limit is added.

## Build and install

This is a source kit, not a precompiled installer. Build the complete folder as before:

- **macOS:** run `bash Build-DCC-I.command`. It builds AU, VST3, app, scanner and REAPER bridge, then creates the 1.0.3 package.
- **Windows:** double-click `Build-DCC-I-Windows.cmd`, then run the generated 1.0.3 Setup executable. Existing C++/CMake/Inno Setup requirements still apply.

Quit the DAW and DCC-I before installing. Update the app and DAW plugin together for matching remote features. Existing sessions load with the new Pre-Space section offline. REAPER remains the implemented DAW fader/order bridge; this release does not add Logic/FL bridges or AAX.
