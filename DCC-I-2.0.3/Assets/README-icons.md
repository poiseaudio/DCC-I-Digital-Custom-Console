# DCC-I application icon — 2.0.3

The standalone app uses the existing DCC-I mark and lettering on a flat black face. Blue bevels, gloss, embossed edges and texture are removed. The middle is filled black, with transparency confined to the tile exterior. Geometry and layout follow the previous master.

- `DCC-I-AppIcon.png`: runtime/build master, edited with the built-in image tool.
- `DCC-I.icns`: native 512/1024 pixel Mac representations, converted using JUCE 9.0.2 juceaide.
- `DCC-I.ico`: native 16/32/48/256 pixel Windows representations, converted using JUCE 9.0.2 juceaide; also used by Inno Setup.

CMake's `ICON_BIG` embeds matching native app resources during platform configuration. Shared shortcuts and the uninstall entry use the installed application's embedded icon. A platform icon cache can retain the previous artwork until the updated app/shortcut is refreshed.

Edit specification: preserve the existing line, square, wave, D C C - I glyphs, spacing and positions; make the entire tile black and the mark/text white; remove bevel, lighting, texture and gradient; fill interior holes, with a smooth outer silhouette and transparent exterior only.
