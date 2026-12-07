#pragma once

#include <juce_audio_processors_headless/juce_audio_processors_headless.h>

namespace PluginScanPolicy
{
inline bool isWaveShell (const juce::String& identifier)
{
    const auto name = identifier.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false);
    return name.startsWithIgnoreCase ("WaveShell") && name.endsWithIgnoreCase (".vst3");
}

inline double timeoutMs (const juce::String& identifier)
{
    // A WaveShell may enumerate hundreds of separately selectable effects.
    return isWaveShell (identifier) ? 300000.0 : 90000.0;
}

inline juce::FileSearchPath backupShellFolders (const juce::Array<juce::File>& roots)
{
    juce::FileSearchPath result;
    for (const auto& root : roots)
        if (root.isDirectory())
            for (const auto& folder : root.findChildFiles (juce::File::findDirectories, false, "WaveShells*"))
                result.addIfNotAlreadyThere (folder);
    return result;
}

inline bool needsWaveShellFallback (const juce::StringArray& identifiers)
{
    for (const auto& identifier : identifiers)
        if (isWaveShell (identifier))
            return false;
    return true;
}

}
