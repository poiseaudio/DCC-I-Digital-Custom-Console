# DCC-I 2.0.3 compact source kit

This is the complete 2.0.3 project, with the preceding source, assets, tests, integration files and platform builders retained alongside the changes described in README.md. Historical previews and quick starts remain for reference.

The bundled JUCE 9.0.2 archive is unchanged from the 2.0.2 compact kit: it contains the full modules, build tools, Projucer and retained notices, and omits only upstream examples plus optional AudioPluginHost, NetworkGraphicsDemo, UnitTestRunner, AudioPerformanceTest and WindowsDLL demos. Native builds extract and patch this local archive through the existing entry scripts. No network download of JUCE is needed for that path.

The Cockos meter source and LGPL/GPL texts are included under vendor/Cockos. New native icon resources, meter/folding/scanning code, regression fixtures and usage notes are included. The final archive has a regenerated SHA-256 manifest, checked extraction integrity and a size below 25,000,000 bytes.

The package is a source kit with Mac/Windows installer builders, not a claim that native Mac/Windows binaries or installed commercial plugins were tested here. See VALIDATION.md for the checks performed on this revision.
