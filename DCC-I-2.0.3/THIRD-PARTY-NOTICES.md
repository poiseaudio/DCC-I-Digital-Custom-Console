# Source provenance and third-party notices

DCC-I 1.0.2 by Poise Audio is derived from the user's supplied OpenConsole 3.0.14 source kit. The original hosting, scanner, history, native resize/clipping patches and lifecycle code are retained and modified for this separate product. This notice records provenance and does not assign ownership of that source to Poise Audio.

The archive includes a compact subset of the JUCE 9.0.2 source distribution at `vendor/JUCE-9.0.2.tar.gz`, including JUCE's `LICENSE.md` and embedded third-party notices. Only the optional examples and demo applications listed in COMPACT-PACK.md are omitted. All retained JUCE files are byte-for-byte unchanged; the complete modules, build tools and Projucer are included. Build scripts apply DCC-I's patches to a private extracted copy. `vendor/JUCE-LICENSE.md` is a convenient copy of the bundled root license.

The JUCE source distribution also contains its VST3 SDK and other dependency notices. Their license files remain within the bundled source. DCC-I's REAPER extension uses the public REAPER API; no REAPER binary is bundled. Third-party audio plugins are discovered locally and are not included in this kit.

## Loudness meter (2.0.3)

`Source/LoudnessMeter.h` adapts Cockos' REAPER 7.86 `analysis/loudness_meter` JSFX. Copyright (C) 2021 and later Cockos Incorporated; C++ adaptation Copyright (C) 2026 Poise Audio, LGPL-3.0-or-later. The original source, release URL and full LGPL/GPL licence texts are supplied in `vendor/Cockos`. No REAPER binary is included. The compact DCC-I UI is separate from the original JSFX drawing code.

CPU timing/classification and native scanner initialization/factory fixtures follow the user's Poise Plugin Load Analyzer 1.2.4 source. The DCC-I implementation fixes the normal reference at 2%, samples one block in eight and controls collection through visible readers; its resource UI is independent of the Analyzer dashboard. The existing source-provenance and JUCE notices above remain applicable.
