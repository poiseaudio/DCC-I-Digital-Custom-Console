# DCC-I live analyzer update — 8 October 2026

The connected application previously received settings and DCC-I meter values, but no audio for its mirrored effects. Those effects could show their controls and edit the original DAW processors while their own spectra and gain-reduction displays remained idle.

The selected remote track now sends a bounded shared-memory preview of the audio entering DCC-I. The application processes it through its mirrored effects at the DAW sample rate and named channel layout, with input MIDI and transport information. Its processed preview is discarded; it cannot add audio to the mix. Switching tracks pauses the previous preview. Shutdown does not join the native processing worker on the UI thread. Sample-rate/layout preparation waits through UI timer ticks for an active preview callback to finish.

## 1.0.2 behavior

Live DAW plugin analyzers is now an explicit standalone Settings option and defaults off. Enable it for hosted spectra/meters; this avoids extra processing when those displays are not needed. Unviewed native banks are released after a short grace period while currently owned interfaces are preserved. Update both the app and DAW plugin.

## Install

1. Quit the DCC-I application and all DAWs.
2. Extract this source kit and run `bash "$HOME/Downloads/DCC-I-1.0.2/Build-DCC-I.command"` (adjust the folder if you extract elsewhere).
3. Complete the installer step. Both the DAW plugin and standalone application must be updated.
4. Reopen the DAW session, connect the application, enable Settings → Application → Live DAW plugin analyzers and select the desired DCC-I track. Play audio through that track and open its hosted effect interface.

`Check-DCC-I.command` now reports whether the installed binaries contain the live analyzer feature. Build verification rejects older binaries that lack it.

## Scope and limits

This uses additional CPU because the application processes a second, silent chain. Displays represent that chain's processing and may differ from the original processor's private state, history or randomized processing. Required auxiliary sidechains remain silent in the mirror. If the preview cannot keep up, its bounded queue drops preview audio; the original DAW processing does not wait for it. Only the selected remote track is previewed. Settings remain linked across multichannel copies. There is no channel-splitting function in this update.

## Validation

The updated source compiles against JUCE 9.0.2 on Linux. The shared-memory transport test covers all 16 channels, double input conversion, oversized block splitting, MIDI offsets, sample rates, queue overflow/recovery, ownership replacement and stopping. The cross-process application/DAW test verifies nonzero native effect input, 16 channels at 48 kHz, live change to 96 kHz, track switching/resumption, existing settings/control synchronization and clean disconnect. Existing multichannel, settings, Undo/Redo, real-time state, session-close and console regression suites are also run.

Native macOS AU/VST3 builds and commercial EQ/compressor interfaces require verification on macOS; they cannot be exercised in this Linux environment.
