# DCC-I 2.0.3

Extract the entire kit. On macOS, run `bash Build-DCC-I.command` and install the resulting system-wide package. On Windows, run Build-DCC-I-Windows.cmd and then the generated Setup.exe. Keep the app, DAW plugin, scanner and bridge on the same version. Existing native build dependencies are described in README.md and README-Windows.md.

The plugin CPU bars use a fixed 2% normal reference; hover for details. Loudness starts Offline: click Loudness to open it, use Online/Offline to stop it, and click Loudness again to bring it forward. Its reading is post-trim for the selected channel. Click Rescan after updating to recover missing cached plugins and enumerate Waves shells.

Mac destinations: /Applications and /Library/Audio/Plug-Ins. Windows: Program Files and shared Start Menu shortcuts. These are shared installations, with each user's scan data kept independently. No prebuilt native Mac/Windows binary is included in this source kit.
