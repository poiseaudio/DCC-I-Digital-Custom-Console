#pragma once
#include <JuceHeader.h>
#include "ScanPolicy.h"

// Loading/scanning only. Never called by processBlock. Ordinary VST3/AU
// descriptions keep their existing path and format-selection behavior.
namespace WaveShellLoadRecovery
{
inline juce::File shellBundle (const juce::String& path)
{
    if (! juce::File::isAbsolutePath (path)) return {};
    auto file = juce::File (path);
    for (int depth = 0; depth < 6; ++depth)
    {
        if (PluginScanPolicy::isWaveShell (file.getFullPathName())) return file;
        const auto parent = file.getParentDirectory();
        if (parent == file) break;
        file = parent;
    }
    return {};
}

inline bool applies (const juce::PluginDescription& description)
{
    return description.pluginFormatName == "VST3" && shellBundle (description.fileOrIdentifier) != juce::File();
}

inline bool samePlugin (const juce::PluginDescription& a, const juce::PluginDescription& b)
{
    if (! applies (a) || ! applies (b) || a.name != b.name
        || ! a.manufacturerName.trim().equalsIgnoreCase (b.manufacturerName.trim())) return false;
    // Never select by display name alone, or substitute mono/stereo variants.
    if (a.uniqueId != 0 && b.uniqueId != 0) return a.uniqueId == b.uniqueId;
    return a.deprecatedUid != 0 && a.deprecatedUid == b.deprecatedUid;
}

struct Result
{
    juce::PluginDescription description;
    juce::String error;
};

template <typename Accepts>
Result resolve (const juce::PluginDescription& requested,
                const juce::Array<juce::PluginDescription>& known, Accepts&& accepts)
{
    Result result { requested, {} };
    if (! applies (requested) || accepts (requested.fileOrIdentifier)) return result;

    // Some old caches record the executable within a VST3 bundle instead of
    // the bundle. Keep the requested identity and correct just its container.
    const auto bundle = shellBundle (requested.fileOrIdentifier);
    if (bundle.exists() && accepts (bundle.getFullPathName()))
    {
        result.description.fileOrIdentifier = bundle.getFullPathName();
        return result;
    }

    juce::Array<juce::PluginDescription> matches;
    for (const auto& candidate : known)
    {
        if (! samePlugin (requested, candidate) || ! accepts (candidate.fileOrIdentifier)) continue;
        bool duplicate = false;
        for (const auto& existing : matches) duplicate |= existing.fileOrIdentifier == candidate.fileOrIdentifier;
        if (! duplicate) matches.add (candidate);
    }
    const juce::PluginDescription* replacement = nullptr;
    if (matches.size() == 1) replacement = &matches.getReference (0);
    else if (matches.size() > 1 && requested.version.isNotEmpty())
    {
        for (const auto& candidate : matches)
            if (candidate.version == requested.version)
            {
                if (replacement != nullptr) { replacement = nullptr; break; }
                replacement = &candidate;
            }
    }
    if (replacement != nullptr)
    {
        result.description.fileOrIdentifier = replacement->fileOrIdentifier;
        result.description.lastFileModTime = replacement->lastFileModTime;
        return result;
    }

    result.error = matches.isEmpty() ? "The saved Waves VST3 shell is unavailable for " + requested.name + "."
                                    : "More than one installed Waves VST3 shell matches " + requested.name + ".";
    result.error += "\nSaved shell: " + requested.fileOrIdentifier
                  + "\nUse Rescan in DCC-I's plugin browser to refresh the Waves entries.";
    return result;
}

inline void removeSupersededMissingEntries (juce::KnownPluginList& list)
{
    const auto types = list.getTypes();
    for (const auto& old : types)
    {
        if (! applies (old) || juce::File (old.fileOrIdentifier).exists()) continue;
        for (const auto& current : types)
            if (samePlugin (old, current) && juce::File (current.fileOrIdentifier).exists())
            { list.removeType (old); break; }
    }
}
}
