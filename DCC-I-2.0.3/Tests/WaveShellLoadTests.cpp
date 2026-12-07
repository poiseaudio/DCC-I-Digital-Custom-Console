#include "../Source/WaveShellLoadRecovery.h"
#include "../Source/PluginHost.h"
#include "../Source/PluginRegistry.h"
#include <cstring>
#include <iostream>
#include <stdexcept>

namespace
{
void check (bool ok, const char* why) { if (! ok) throw std::runtime_error (why); }
void pump() { juce::MessageManager::getInstance()->runDispatchLoopUntil (10); }
juce::PluginDescription description (const juce::File& file)
{
    juce::PluginDescription d;
    d.name = "C6 Stereo"; d.manufacturerName = "Waves"; d.pluginFormatName = "VST3";
    d.uniqueId = 0x12345; d.deprecatedUid = 0x54321; d.version = "17.4";
    d.fileOrIdentifier = file.getFullPathName(); d.numInputChannels = d.numOutputChannels = 2;
    return d;
}
void resolutionChecks (const juce::File& root)
{
    const auto old = description (root.getChildFile ("WaveShell1-VST3 16.0.vst3"));
    const auto currentFile = root.getChildFile (juce::String::fromUTF8 ("Waves 测试/WaveShell1-VST3 17.4.vst3"));
    check (currentFile.createDirectory().wasOk(), "fixture folder");
    auto current = description (currentFile);
    juce::VST3PluginFormat format;
    const auto accepts = [&] (const juce::String& file) { return format.fileMightContainThisPluginType (file); };
    const auto resolve = [&] (const juce::PluginDescription& d, juce::Array<juce::PluginDescription> list)
    { return WaveShellLoadRecovery::resolve (d, list, accepts); };

    juce::AudioPluginFormatManager manager; manager.addFormat (std::make_unique<juce::VST3PluginFormat>());
    juce::String error;
    check (manager.createPluginInstance (old, 48000, 512, error) == nullptr
           && error == "No compatible plug-in format exists for this plug-in", "could not reproduce reported preflight error");
    auto result = resolve (old, { current });
    check (result.error.isEmpty() && result.description.fileOrIdentifier == current.fileOrIdentifier
           && result.description.uniqueId == old.uniqueId, "exact Waves replacement not recovered");
    auto wrong = current; wrong.uniqueId += 1;
    check (resolve (old, { wrong }).error.isNotEmpty(), "different current UID selected through matching legacy UID");
    wrong = current; wrong.name = "C6 Mono";
    check (resolve (old, { wrong }).error.isNotEmpty(), "mono variant substituted");
    wrong = current; wrong.manufacturerName = "Other vendor";
    check (resolve (old, { wrong }).error.isNotEmpty(), "different vendor substituted");
    auto zero = old; zero.uniqueId = zero.deprecatedUid = 0; wrong = current; wrong.uniqueId = wrong.deprecatedUid = 0;
    check (resolve (zero, { wrong }).error.isNotEmpty(), "name-only recovery accepted");
    auto legacy = old; legacy.uniqueId = 0;
    check (resolve (legacy, { current }).error.isEmpty(), "nonzero legacy UID compatibility lost");
    auto ordinary = old; ordinary.fileOrIdentifier = root.getChildFile ("Ordinary.vst3").getFullPathName();
    check (resolve (ordinary, { current }).description.fileOrIdentifier == ordinary.fileOrIdentifier
           && resolve (ordinary, { current }).error.isEmpty(), "ordinary VST3 recovery behavior changed");
    auto au = old; au.pluginFormatName = "AudioUnit"; au.fileOrIdentifier = "AudioUnit:aufx/C6xx/Wave";
    check (resolve (au, { current }).description.fileOrIdentifier == au.fileOrIdentifier
           && resolve (au, { current }).error.isEmpty(), "AU recovery behavior changed");
    check (resolve (current, { old }).description.fileOrIdentifier == current.fileOrIdentifier, "working shell was redirected");
    auto internal = current; internal.fileOrIdentifier = currentFile.getChildFile ("Contents/MacOS/WaveShell1-VST3").getFullPathName();
    check (resolve (internal, {}).description.fileOrIdentifier == current.fileOrIdentifier, "old internal executable path not normalized");

    auto another = current; const auto anotherFile = root.getChildFile ("WaveShell1-VST3 18.0.vst3");
    anotherFile.createDirectory(); another.fileOrIdentifier = anotherFile.getFullPathName();
    check (resolve (old, { current, another }).error.isNotEmpty(), "ambiguous same-version shells guessed");
    another.version = "18.0";
    check (resolve (old, { current, another }).description.fileOrIdentifier == current.fileOrIdentifier, "unique matching version not selected");
    result = resolve (old, {});
    check (result.error.contains (old.fileOrIdentifier) && result.error.contains ("Rescan"), "missing shell diagnostic omitted path/action");
    juce::KnownPluginList known; known.addType (old); known.addType (current); known.addType (ordinary); known.addType (au);
    wrong = old; wrong.name = "Other Waves Effect"; wrong.uniqueId = 777; known.addType (wrong);
    WaveShellLoadRecovery::removeSupersededMissingEntries (known);
    check (known.getTypes().size() == 4, "pruning removed unrelated or unreplaced entries");
    for (const auto& d : known.getTypes()) check (! d.isDuplicateOf (old), "obsolete shell duplicate remained");
}

#if JUCE_LINUX
void nativeLoadCheck (const juce::File& root, const juce::File& builtModule)
{
    // Real VST3 factory, independent of the resolver's test data. Rename a
    // copy of DCC-I to a shell-style container to exercise the whole host path.
    const auto bundle = root.getChildFile ("WaveShell-Load-Fixture.vst3");
    const auto module = bundle.getChildFile ("Contents/x86_64-linux/WaveShell-Load-Fixture.so");
    module.getParentDirectory().createDirectory();
    check (builtModule.copyFileTo (module), "native fixture binary copy");
    juce::VST3PluginFormat format; juce::OwnedArray<juce::PluginDescription> types;
    format.findAllTypesForFile (types, bundle.getFullPathName());
    check (types.size() == 1, "real VST3 fixture scan");
    auto requested = *types[0]; requested.fileOrIdentifier = root.getChildFile ("WaveShell-Removed.vst3").getFullPathName();
    auto host = PluginHost::createShared(); host->prepareToPlay (96000, 512, juce::AudioChannelSet::stereo(), true);
    host->getKnownPluginList().addType (*types[0]);
    bool done = false, ok = false; juce::String error;
    host->addPluginAsync (requested, [&] (bool success, const juce::String& message) { done = true; ok = success; error = message; });
    for (int i = 0; ! done && i < 200; ++i) pump();
    if (! ok) std::cerr << error << '\n';
    check (done && ok && host->getNumPlugins() == 1, "real VST3 not loaded through repaired shell path");
    juce::AudioBuffer<double> audio (2, 512); juce::MidiBuffer midi;
    constexpr double value = .123456789012345;
    for (int block = 0; block < 8; ++block)
    {
        for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < 512; ++i) audio.setSample (ch, i, value);
        host->processBlock (audio, midi, nullptr);
        for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < 512; ++i)
            check (audio.getSample (ch, i) == value, "native VST3 audio changed after shell recovery");
    }
    host->shutdown(); host.reset(); for (int i = 0; i < 30; ++i) pump();
}
#endif
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("DCCI-waves-load", "");
    root.createDirectory(); DCCIFiles::testRoot() = root;
   #if JUCE_WINDOWS
    _putenv_s ("DCCI_TEST_ROOT", root.getFullPathName().toRawUTF8());
   #else
    setenv ("DCCI_TEST_ROOT", root.getFullPathName().toRawUTF8(), 1);
   #endif
    const auto cleanup = juce::ScopeGuard ([root] { root.deleteRecursively(); });
    try
    {
        resolutionChecks (root);
       #if JUCE_LINUX
        if (argc > 1) nativeLoadCheck (root, juce::File (argv[1]));
       #else
        juce::ignoreUnused (argc, argv);
       #endif
        std::cout << "WaveShell stale-path recovery, identity/variant guards, ambiguity, cache pruning and ordinary VST3/AU isolation passed.\n";
        return 0;
    }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
