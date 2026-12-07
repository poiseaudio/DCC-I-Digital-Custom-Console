#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "../Source/PluginRegistry.h"
#include "../Source/ConsoleWidgets.h"
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace
{
void check (bool ok, const char* message) { if (! ok) throw std::runtime_error (message); }
void near (float value, float expected, const char* message) { check (std::abs (value - expected) < .002f, message); }
void pump (int ms = 120) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
float outputSample (DCCIAudioProcessor& p)
{
    juce::AudioBuffer<float> audio (2, 1024); juce::MidiBuffer midi;
    for (int c = 0; c < 2; ++c)
        for (int s = 0; s < audio.getNumSamples(); ++s) audio.setSample (c, s, 1.0f);
    p.processBlock (audio, midi);
    return audio.getSample (0, 1023);
}
juce::Component* child (juce::Component& parent, const juce::String& id)
{
    if (parent.getComponentID() == id) return &parent;
    for (auto* c : parent.getChildren()) if (auto* found = child (*c, id)) return found;
    return nullptr;
}
struct View
{
    explicit View (DCCIAudioProcessor& p) : processor (p), editor (p.createEditor())
    {
        fader = dynamic_cast<juce::Slider*> (child (*editor, "outputFader"));
        undo = dynamic_cast<juce::TextButton*> (child (*editor, "undo"));
        redo = dynamic_cast<juce::TextButton*> (child (*editor, "redo"));
        check (fader && undo && redo, "Real output fader and history buttons are present");
    }
    void drag (std::initializer_list<double> values)
    {
        juce::Slider::ScopedDragNotification gesture (*fader);
        for (auto value : values) fader->setValue (value, juce::sendNotificationSync);
        check (! processor.getPluginHost().canUndo(), "Undo waits for the completed fader gesture");
    }
    void history (bool backwards)
    {
        pump();
        auto* button = backwards ? undo : redo;
        check (button->isEnabled(), "The actual toolbar enables the requested history action");
        button->onClick(); pump();
    }
    DCCIAudioProcessor& processor;
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    juce::Slider* fader = nullptr;
    juce::TextButton *undo = nullptr, *redo = nullptr;
};
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    const auto fixture = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("DCCIFaderHistory", {}, false);
    fixture.createDirectory();
    setenv ("DCCI_TEST_ROOT", fixture.getFullPathName().toRawUTF8(), 1);
    try
    {
        {
            DCCIAudioProcessor p; View view (p); auto& host = p.getPluginHost();
            p.prepareToPlay (48000, 1024);
            view.drag ({ -2, -4, -6 }); pump();
            check (host.getUndoDescription() == "Change output trim", "Fader edits enter the existing history");
            near (p.getConsoleState()->outputDb.load(), -6, "The entire drag takes effect");
            near (outputSample (p), std::pow (10.0f, -6.0f / 20.0f), "The recorded fader gain reaches real DSP");
            view.history (true); near (p.getConsoleState()->outputDb.load(), 0, "One Undo restores the pre-drag gain");
            near (static_cast<float> (view.fader->getValue()), 0, "The displayed fader follows Undo");
            near (outputSample (p), 1, "Undo restores the actual audio gain after its smooth ramp");
            check (! host.canUndo(), "A multi-value drag creates only one action");
            view.history (false); near (p.getConsoleState()->outputDb.load(), -6, "Redo restores the final drag gain");
            view.history (true); view.drag ({ -9 }); pump();
            check (! host.canRedo(), "A new fader edit drops the abandoned redo branch");
            check (view.fader->keyPressed (juce::KeyPress (juce::KeyPress::upKey)), "The real slider handles a keyboard step");
            near (p.getConsoleState()->outputDb.load(), -8.9f, "Keyboard fader changes take effect");
            view.history (true); near (p.getConsoleState()->outputDb.load(), -9, "Keyboard changes are undoable too");
            // An unchanged gesture neither dirties history nor destroys Redo.
            view.drag ({ -9 }); pump(); check (host.canRedo(), "No-op fader gestures preserve Redo");
            host.setMasterBypassed (true); pump();
            view.drag ({ -12 }); view.history (true);
            check (host.isMasterBypassed(), "Fader Undo leaves the chain master switch intact");
            view.history (true); check (! host.isMasterBypassed(), "The earlier chain action stays in chronological order");
            near (p.getConsoleState()->outputDb.load(), -9, "Chain Undo does not replay fader gain");
            view.history (false); view.history (false);
            near (p.getConsoleState()->outputDb.load(), -12, "Mixed chain and fader Redo retains order");
            juce::MemoryBlock saved; p.getStateInformation (saved);
            DCCIAudioProcessor restored; restored.setStateInformation (saved.getData(), static_cast<int> (saved.getSize())); pump();
            near (restored.getConsoleState()->outputDb.load(), -12, "Project state still saves output gain");
            check (! restored.getPluginHost().canUndo(), "Live history is not resurrected by project load");
        }
        pump();
        {
            DCCIAudioProcessor a, b, unrelated; View view (a); auto& registry = ChannelRegistry::get();
            const auto ai = a.getChannelId(), bi = b.getChannelId();
            registry.setControl (ai, ConsoleMath::output, 0);
            registry.setControl (bi, ConsoleMath::output, 10);
            registry.setGroup (ai, 1); registry.setGroup (bi, 1);
            registry.setGroupLinks (ai, ConsoleMath::output);
            view.drag ({ 3, 6 }); pump();
            near (b.getConsoleState()->outputDb.load(), 12, "Grouped peers can clamp at their limit during the gesture");
            view.history (true);
            near (a.getConsoleState()->outputDb.load(), 0, "Group Undo restores the initiating fader");
            near (b.getConsoleState()->outputDb.load(), 10, "Group Undo restores the exact clamped peer balance");
            view.history (false);
            near (a.getConsoleState()->outputDb.load(), 6, "Group Redo restores the initiating fader");
            near (b.getConsoleState()->outputDb.load(), 12, "Group Redo does not apply the group delta twice");
            near (unrelated.getConsoleState()->outputDb.load(), 0, "History leaves unrelated channels untouched");
            a.getConsoleState()->bridgeAvailable.store (true); registry.setLinked (ai, true); pump();
            check (! a.getConsoleState()->linked.load(), "Removed linking cannot change trim history domain");
            view.history (true);
            near (b.getConsoleState()->outputDb.load(), 10, "Grouped trim Undo still works with a bridge available");
        }
        pump();
        {
            DCCIAudioProcessor p; p.getConsoleState()->bridgeAvailable.store (true);
            ChannelRegistry::get().setLinked (p.getChannelId(), true); pump(); View view (p);
            view.drag ({ -6 }); pump();
            check (p.getPluginHost().canUndo(), "Trim gestures always retain independent Undo");
        }
        pump(); fixture.deleteRecursively();
        std::cout << "Independent fader history regressions passed\n";
    }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
