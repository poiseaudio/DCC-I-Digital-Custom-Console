#include "../Source/PluginHost.h"
#include "../Source/PluginRegistry.h"
#include <iostream>
#include <stdexcept>

namespace
{
void check (bool value, const char* message) { if (! value) throw std::runtime_error (message); }
void pump (int ms = 20) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
template <typename Predicate> void wait (Predicate predicate)
{
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + 3000;
    while (! predicate() && juce::Time::getMillisecondCounterHiRes() < deadline) pump();
    check (predicate(), "Asynchronous ratio-state operation timed out");
}
void restore (PluginHost& host, const juce::ValueTree& state)
{ host.restoreStateAsync (state); wait ([&] { return ! host.isBusy(); }); pump (80); }
void history (PluginHost& host, bool undo)
{
    bool done = false, ok = false;
    const auto callback = [&] (bool value, const juce::String&) { done = true; ok = value; };
    if (undo) host.undoAsync (callback); else host.redoAsync (callback);
    wait ([&] { return done; }); check (ok, "Ratio history failed");
}
}
int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("DCCI-ratio-state", "");
    root.createDirectory(); DCCIFiles::testRoot() = root;
    try
    {
        auto source = PluginHost::createShared(), destination = PluginHost::createShared();
        source->prepareToPlay (48000, 128); destination->prepareToPlay (48000, 128);
        const auto initial = source->getPreSpaceSettings();
        check (initial.ratio == 4 && initial.knee == 3, "New host must use the new default pair");
        auto custom = initial; custom.open = custom.deesser = true; custom.ratio = 5.37f; custom.knee = 2.85f;
        custom.frequency = 6123; custom.threshold = -31.5f; source->setPreSpaceSettings (custom);
        history (*source, true); check (source->getPreSpaceSettings() == initial, "Undo lost the preceding ratio or knee");
        history (*source, false); check (source->getPreSpaceSettings() == custom, "Redo lost a fine ratio or knee");
        const auto saved = source->createState();
        check (saved.hasProperty ("preSpace"), "Project state must contain the built-in settings");
        restore (*destination, saved); check (destination->getPreSpaceSettings() == custom, "Project restore lost fine ratio/knee values");
        source->setPreSpaceSettings (initial); source->applyParameterSnapshot (destination->createParameterSnapshot());
        check (source->getPreSpaceSettings() == custom, "Remote parameter snapshot lost ratio/knee metadata");
        bool copied = false; source->setPreSpaceSettings (initial);
        source->pasteEffectsAsync (saved, [&] (bool ok, const juce::String&) { copied = ok; });
        wait ([&] { return copied; }); check (source->getPreSpaceSettings() == custom, "Channel Copy/Paste lost ratio/knee values");
        auto legacy = saved.createCopy(); auto xml = juce::parseXML (legacy.getProperty ("preSpace").toString());
        check (xml != nullptr, "Saved Pre-Space XML missing");
        xml->removeAttribute ("ratio"); xml->removeAttribute ("knee"); legacy.setProperty ("preSpace", xml->toString(), nullptr);
        restore (*destination, legacy);
        auto expected = custom; expected.ratio = 0; expected.knee = 6;
        check (destination->getPreSpaceSettings() == expected, "A 1.0.2 project must recall INF:1 with its original six-dB knee");
        const auto upgraded = juce::parseXML (destination->createState().getProperty ("preSpace").toString());
        check (upgraded && upgraded->hasAttribute ("ratio") && upgraded->getDoubleAttribute ("ratio", -1) == 0
            && upgraded->getDoubleAttribute ("knee") == 6, "Resaving a migrated project did not make its legacy settings explicit");
        source->shutdown(); destination->shutdown(); source.reset(); destination.reset(); pump (100);
        root.deleteRecursively(); std::cout << "New default, legacy migration, project recall, Undo/Redo, channel Copy/Paste and remote ratio/knee state passed.\n";
    }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; root.deleteRecursively(); return 1; }
}
