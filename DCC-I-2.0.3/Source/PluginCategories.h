#pragma once
#include <JuceHeader.h>
#include <map>

namespace DCCICategories
{
inline juce::StringArray fromDescription (const juce::PluginDescription& plugin)
{
    juce::StringArray result;
    for (auto token : juce::StringArray::fromTokens (plugin.category, "|,;/", ""))
    {
        token = token.trim();
        const auto key = token.toLowerCase().retainCharacters ("abcdefghijklmnopqrstuvwxyz0123456789");
        if (key.isEmpty() || key == "fx" || key == "effect" || key == "effects" || key == "musiceffect")
            continue;
        juce::String category = token;
        if (key == "eq" || key.contains ("equaliz") || key.contains ("filter")) category = "EQ & filters";
        else if (key.contains ("dynamic") || key.contains ("compress") || key.contains ("limit")
                 || key == "gate" || key.contains ("expand")) category = "Dynamics";
        else if (key.contains ("reverb")) category = "Reverb";
        else if (key.contains ("delay") || key == "echo") category = "Delay";
        else if (key.contains ("modulat") || key.contains ("chorus") || key.contains ("flang")
                 || key.contains ("phaser")) category = "Modulation";
        else if (key.contains ("distort") || key.contains ("saturat") || key == "amp") category = "Distortion";
        else if (key.contains ("pitch")) category = "Pitch";
        else if (key.contains ("spatial") || key.contains ("stereo") || key.contains ("surround")) category = "Stereo & spatial";
        else if (key.contains ("restor") || key.contains ("noisereduct")) category = "Restoration";
        else if (key.contains ("analy") || key.contains ("meter")) category = "Analysis";
        else if (key.contains ("utilit") || key == "tools") category = "Utility";
        result.addIfNotAlreadyThere (category);
    }
    return result;
}

inline juce::Array<juce::StringArray> forCatalogue (const juce::Array<juce::PluginDescription>& catalogue)
{
    std::map<juce::String, juce::StringArray> shared;
    const auto key = [] (const auto& p) { return (p.manufacturerName + "\n" + p.name).toLowerCase(); };
    for (const auto& p : catalogue)
        if (p.manufacturerName.isNotEmpty()) shared[key (p)].addArray (fromDescription (p));
    juce::Array<juce::StringArray> result;
    for (const auto& p : catalogue)
    {
        auto categories = fromDescription (p);
        if (categories.isEmpty() && p.manufacturerName.isNotEmpty()) categories = shared[key (p)];
        categories.removeDuplicates (true);
        if (categories.isEmpty()) categories.add ("Uncategorized");
        result.add (std::move (categories));
    }
    return result;
}
}
