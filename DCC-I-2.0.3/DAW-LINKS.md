# DAW Links — DCC-I 2.0.3

DCC-I uses an independent output trim, balance, solo and mute. The former native mixer-link control has been removed. The bridges remain useful for track identification, DAW order and supported navigation. They communicate control/track metadata, not an additional audio-processing path. This update changes bridge installation and standalone ownership; track matching, protocols and audio/latency algorithms are retained.

Build and install the complete app and plugins from the same kit first. In DCC-I, Settings → DAW Links → Open DAW Links opens a separate setup window without opening a standalone audio device or scanner. There is no Preview label in that window.

## Automatic installation for each account

Launch the installed standalone DCC-I app once from each account that needs DAW integration. On macOS it installs the Logic profile and Live script; on Windows it installs the Live script. The app and plugin installation remains system-wide. Each existing or future user receives their own bridge files on their first app launch, without writing into another user's profile.

Live's default User Library is supported. The app also reads existing `Library.cfg` files in Live 10–13 version folders, including beta names, to find configured custom libraries. Both direct and Windows-style nested Preferences locations are checked. Windows uses the account's Documents known folder, including a redirected Documents folder. No Live preferences are rewritten. If a configured library is unavailable or its configuration is unreadable, connect its drive and restart DCC-I, or use **Install Live bridge…** to choose the actual library.

Owned files that already match are left untouched, including their Python caches. Differing owned files are backed up as `.previous` and replaced through a temporary file. Other remote scripts and control-surface profiles are preserved. Setup happens before standalone audio startup; plugin audio callbacks do not install files or start a companion.

## Logic Pro (Mac)

1. Quit Logic and launch DCC-I. The app installs Poise Audio's profile at `~/Music/Audio Music Apps/MIDI Device Profiles/Poise Audio/DCC-I Logic Link.device/`. When an installed Logic app or its existing preferences are detected, DCC-I also starts the companion automatically. **Set up Logic Link** remains available to install/start it manually.
2. Open Logic with control-surface Automatic Installation enabled. Allow Local Network access if requested. Accept/connect DCC-I Logic Link and put it in its own surface group, separate from hardware controllers. This one-time activation is still performed in Logic.
3. Check that the surface's actual OSC **Input Port** matches the companion's field (default 7000). This is the OSC port, not a MIDI Input Port menu. If it differs, stop the companion, enter the assigned OSC port and use **Set up Logic Link**. DCC-I remembers that port in its own per-user settings.
4. Keep DCC-I running. If the main standalone window is open, the DAW Links setup window may close without stopping the shared companion. In the setup-only mode opened from a DAW, closing the sole setup window exits the companion. Use one Logic project, unique complete track names matching DCC-I and the first 256 strips with the surface bank at zero. Refresh after changing the surface setup.

Logic uses Bonjour/OSC over this Mac's active IPv4 interface; it needs no Internet account. Restart discovery after the Mac's network address changes. Duplicate names or stale feedback are deliberately not guessed. Track order has worked in the user's Logic testing; source/host registration can take a short time. This bridge does not select Logic's native track when a DCC-I channel is selected.

## Ableton Live setup (Mac/Windows)

1. Quit Live and launch DCC-I once. It automatically installs `Remote Scripts/DCCI_Link` into the detected User Library. If automatic detection cannot reach your custom library, choose **Install Live bridge…** and select the actual **User Library** shown in Live's Library settings.
2. Reopen Live. In Settings/Preferences → Link/MIDI (wording varies), select **DCCI_Link** as a Control Surface, with both Input and Output set to **None**.
3. Add DCC-I to tracks. The setup/companion window can close; Live runs the script internally.

Live 10.1.13 and later support scripts in the User Library. For earlier Live 10 releases, copy `Integration/AbletonLive/DCCI_Link` into that Live application's `MIDI Remote Scripts` directory (or choose that directory in the setup installer). Scripts target Live 10's Python 2.7 and the Python 3 API used by Live 11 and later. They prefer the private DCC-I runtime ID, including racks, and use safe unique-name fallback only in the same Live process. Track ordering/selection and the scripts themselves are retained.

**Live 13 status, checked 7 December 2026:** Ableton lists Live 13 as public beta, with the final release planned for early 2027. The installer recognizes `Live 13.0b…` preference folders and the local Python 3 contract fixtures include version 13. The adapter has not been tested inside native Live 13, so compatibility is expected rather than certified; a beta may change its API. No Live binary, authorization material or third-party plugin is bundled.

Public references: [Ableton's Live 13 announcement](https://www.ableton.com/en/blog/live-13-is-coming), [Live 13 beta notes](https://www.ableton.com/en/release-notes/live-13-beta/) and [third-party Remote Script installation](https://help.ableton.com/hc/en-us/articles/209072009-Installing-third-party-remote-scripts).

## REAPER

The Mac installer installs `reaper_dcci.dylib` into detected standard REAPER user profiles. Quit REAPER before installation and reopen it afterward. Portable/custom profiles may need the bridge copied into their own `UserPlugins` directory. Windows packaging includes the Windows REAPER bridge; see README-Windows.md for install/build paths. The existing bridge wire format is retained for compatibility; its old mixer-control fields are not enabled by DCC-I 2.0.1.

## Other hosts

Cubase can forward VST3 track name/order context without a dedicated bridge. The user also reports automatic behavior in FL Studio; this does not establish every feature or format/version combination. Fender Studio Pro/Studio One and LUNA have no dedicated adapter in this kit. If their track name/order context arrives automatically, those features need no additional bridge. Otherwise use manual DCC-I order. DCC-I 2.0.1 does not expose native mixer linking for any DAW.

Pro Tools/AAX signing and the requested outer-track integrations through PatchWork, Metaplugin/Superplugin and StudioVerse remain separate, unimplemented work. No Pro Tools bridge or signed AAX is included.

## Removal and updates

Quit the host before updating a profile/script. The setup copier backs up differing owned files as `.previous`. To disable Live integration, deselect DCCI_Link. To disable Logic integration, stop the companion and remove its surface in Logic. To remove bridge files, delete only DCC-I's script folder or Poise Audio's DCC-I profile; a later standalone launch restores these owned files. Do not delete project audio or third-party control-surface profiles.

Protocol, simulated-host, reconnect and cross-process tests are documented in VALIDATION.md. User feedback confirms working integrations in their tested environment; native compatibility across all host/OS versions has not been certified here.

## Nested wrappers in Pro Tools

The requested behavior is Pro Tools track order shared across all DCC-I instances even when each is inside Blue Cat PatchWork, DDMF Metaplugin/Superplugin or Waves StudioVerse. This kit does **not** implement or verify that connection. Plugin-format hosting alone does not establish that an outer host forwards Pro Tools track identity and position. Do not advertise manual DCC-I ordering or a wrapper's internal slot order as native Pro Tools order synchronization.

A separate Pro Tools companion using Avid's Scripting SDK is a possible research route. It still requires a reliable association between each nested DCC-I runtime identity and its actual Pro Tools track, including copied wrappers, duplicate names and session reopen. The SDK, native host and wrapper API/testing needed to establish this are not included. No speculative bridge or track-name guessing has been added.

For now, use manual DCC-I channel ordering where valid outer-host context is unavailable. In nested hosting, automation also crosses the outer wrapper: map DCC-I's automation slots to that wrapper's exposed automation controls before selecting those controls in Pro Tools. The number and behavior of available controls depend on the wrapper; the DCC-I assignment window alone cannot make Pro Tools see through it.

Documentation checked 30 October 2026: Blue Cat PatchWork manual (https://www.bluecataudio.com/Doc/Product_PatchWork/), DDMF Metaplugin (https://www.ddmf.eu/metaplugin-chainer-vst-au-rtas-aax-wrapper/) and Superplugin (https://www.ddmf.eu/superplugin/), Waves StudioVerse Audio Effects manual (https://assets.wavescdn.com/pdf/plugins/studioverse-audio-effects.pdf), Avid Scripting SDK (https://developer.avid.com/scripting/). These establish hosting/API entry points, not a verified nested-track identity link.

Grouped plugin editing through the companion is described in GROUP-PLUGIN-LINKS.md. It is independent of native mixer linking or DAW track-order support.
