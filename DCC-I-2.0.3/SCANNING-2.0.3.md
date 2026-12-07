# Plugin discovery and recovery

After installing the matching 2.0.3 app, plugin and scanner helper, click **Scan**. An older scan-cache revision automatically receives a complete retry, including previously failed entries. **Rescan** is available whenever scanning is idle and rechecks everything without deleting the cache first.

Changes:

- Discovery runs after native application startup, on the main message loop. The helper's headless self-test still avoids GUI initialization for installer checks. Windows paths are taken from the Unicode command line.
- VST3 discovery supplies the host context before counting factory classes, matching the existing loading path. Waves shells bypass potentially stale moduleinfo.json catalogs and enumerate their live factory.
- Waves shared shells are enumerated for their individual effects. They receive up to five minutes rather than the ordinary 90 seconds. WaveShell backup folders are checked for shell generations absent from the standard VST3 folders, without adding another copy of the same shell filename.
- Ordinary scans recheck WaveShells even when cached because their contained plugin catalog can change independently. Empty/failed responses retain working descriptions and record diagnostics instead of silently erasing them.
- Three unrelated failures trigger a separate helper-health check. Discovery continues if the helper is healthy, so later plugins remain discoverable.
- DCC-I's explicit exclusions are removed from the scanner, worker and browser. It can be selected as a hosted insert. Normal non-instrument browser filters remain applicable.
- Loading a Waves VST3 entry first keeps any working saved shell path. If that path is unavailable, an internal executable path can be corrected to its shell bundle, or a current scanned shell can be used only when the VST3 name, vendor and nonzero plugin UID match. Mono/stereo variants are never substituted. Several ambiguous replacements produce a clear error instead of guessing. This recovery does not apply to AU or ordinary VST3 entries.
- Successful WaveShell scans retain the scanned container path and remove a missing old-shell entry only when a physically present, identity-matching replacement has been found. Failed/empty scans still preserve previous descriptions; unrelated entries are retained.
- A missing Waves shell reports its saved path and asks for Rescan instead of the generic “No compatible plug-in format exists” error. This message occurs before the plugin is instantiated; an installed C6 can still have a stale saved shell path. The recovery performs no additional audio processing or runtime scan during playback.
- Cache revision 203 is committed only when discovery completes. Interrupted migrations are retried on the next scan.

Use **Rescan** if Waves effects or an existing AU/VST3 effect is missing. Inspect scan-report.txt for a bundle timeout/crash, an empty result and the helper's architecture. Compare the installed plugin format, architecture and authorization with the DAW being used. The shared installers install binaries for all users; every user retains an independent plugin registry and report.

The supported formats remain macOS AU/VST3 and Windows x64 VST3. This update does not add a VST2 or 32-bit bridge, or a cross-architecture process bridge. An Intel-only plugin cannot be loaded by an arm64 host process; use compatible native formats/architecture. No claim is made that every vendor's native plugin/version has been tested on every system. The supplied synthetic shell and recovery fixtures cover the new discovery paths; installed Waves/dearVR verification remains a native follow-up.
