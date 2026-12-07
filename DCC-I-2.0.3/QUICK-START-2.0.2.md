# DCC-I 2.0.2 quick start

Extract the complete kit and build/install with Build-DCC-I.command on Mac or Build-DCC-I-Windows.cmd on Windows. Update the app and DAW plugins together. The Windows build creates the VST3, standalone app, isolated scanner, REAPER extension and installer from the included source.

For grouped plugins, put tracks in the same DCC-I color group and enable **Link group → Plugin insertion, reordering, removal, bypass and parameters**. Add, move, remove or wrapper-bypass a plugin normally, or change an exposed control. The same operation follows only for the exact matching plugin instance and slot; missing or different slots are skipped. Reordering is part of this same option, not a separate switch. Enabling it does not change existing settings or align chains. Undo/Redo remains local to each track.

Use the compact chain-and-pause button beside Link group to temporarily suspend all group links on that channel in both directions. Its active yellow state matches Solo. Group and option selections are preserved, edits made while suspended are not replayed on resume, and this runtime state is not saved in the project. It does not bypass audio processing.

Chinese interface text is 12% larger for comparable visual readability, while Japanese uses a slightly heavier regular style without making every role bold. Platform system sans-serif fonts apply to Japanese, Simplified Chinese and Traditional Chinese. All seven language choices remain available in Settings.

Pre-Space FX is intended before reverb, delay and other spatial effects. For group behavior and CPU limits, see GROUP-PLUGIN-LINKS.md. For automation and the trim, see README.md. For platform build outputs and the Windows validation boundary, see README-Windows.md and VALIDATION.md.
