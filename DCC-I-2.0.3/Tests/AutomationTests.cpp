#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "../Source/PluginRegistry.h"
#include "../Source/UiPreferences.h"
#include "ConsoleTestEffect.h"
#include <iostream>
#include <stdexcept>
#include <cstdlib>

namespace
{
void check (bool v, const char* why) { if (! v) throw std::runtime_error (why); }
void near (float a, float b, const char* why) { check (std::abs (a-b) < .0002f, why); }
void pump (int ms = 30) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
template <typename F> void wait (F predicate)
{
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + 5000;
    while (! predicate() && juce::Time::getMillisecondCounterHiRes() < deadline) pump (5);
    check (predicate(), "Timed out waiting for plugin operation");
}
void add (PluginHost& host)
{
    juce::PluginDescription d; ConsoleTestFixture::GainEffect fixture; fixture.fillInPluginDescription (d);
    bool done = false, ok = false;
    host.addPluginAsync (d, [&] (bool success, const juce::String&) { done = true; ok = success; });
    wait ([&] { return done; }); check (ok, "Test effect load failed"); pump();
}
juce::AudioProcessorParameter* outer (DCCIAudioProcessor& p, int slot)
{
    for (auto* parameter : p.getParameters())
        if (auto* identified = dynamic_cast<juce::AudioProcessorParameterWithID*> (parameter))
            if (identified->paramID == "hostedAutomation" + juce::String (slot+1).paddedLeft ('0', 3)) return parameter;
    throw std::runtime_error ("Outer automation parameter missing");
}
float process (DCCIAudioProcessor& p)
{
    juce::AudioBuffer<float> audio (2, 128); juce::MidiBuffer midi;
    for (int c = 0; c < 2; ++c) for (int i = 0; i < 128; ++i) audio.setSample (c, i, .5f);
    p.processBlock (audio, midi); return audio.getSample (0, 127);
}
void render (juce::Component& c, const juce::String& file)
{
    if (const auto* dir = std::getenv ("DCCI_TEST_PREVIEW_DIR"))
    {
        juce::Image image (juce::Image::ARGB, c.getWidth(), c.getHeight(), true); juce::Graphics g (image); c.paintEntireComponent (g, true);
        auto out = juce::File (dir).getChildFile (file).createOutputStream();
        check (out && juce::PNGImageFormat().writeImageToStream (image, *out), "Preview write failed");
    }
}
juce::Component* find (juce::Component& c, const juce::String& id)
{
    if (c.getComponentID() == id) return &c;
    for (auto* child : c.getChildren()) if (auto* hit = find (*child, id)) return hit;
    return nullptr;
}
struct Listener final : juce::AudioProcessorListener
{
    int changes = 0, starts = 0, ends = 0, filter = -1; float lastValue = -1;
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
    void audioProcessorParameterChanged (juce::AudioProcessor*, int index, float value) override
    { if (filter < 0 || index == filter) { ++changes; lastValue = value; } }
    void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int) override { ++starts; }
    void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int) override { ++ends; }
};
}
int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("DCCI-automation", "");
    root.createDirectory(); DCCIFiles::testRoot() = root;
    try
    {
        DCCIAudioProcessor p, other; auto& host = p.getPluginHost();
        host.getFormatManager().addFormat (std::make_unique<ConsoleTestFixture::Format>());
        other.getPluginHost().getFormatManager().addFormat (std::make_unique<ConsoleTestFixture::Format>());
        p.prepareToPlay (48000, 128); other.prepareToPlay (48000, 128);
        add (host); const auto id = host.getPluginId (0); auto controls = host.getPluginControls (id);
        check (controls.size() == 1, "Fixture control count"); juce::String error;
        auto initialEditor = host.createHostedEditor (0);
        auto* initialParameter = initialEditor->getAudioProcessor()->getParameters()[0];
        initialParameter->setValueNotifyingHost (.63f);
        outer (p, 0)->setValueNotifyingHost (0); // cached/unassigned slot value
        Listener initialObserver; initialObserver.filter = outer (p, 0)->getParameterIndex(); p.addListener (&initialObserver);
        check (host.assignAutomation (0, id, controls[0].id, error), "Parameter assignment failed");
        near (outer (p, 0)->getValue(), .63f, "Assignment did not adopt existing native value");
        pump (400); process (p);
        near (initialParameter->getValue(), .63f, "Assignment moved the existing native setting");
        near (initialObserver.lastValue, .63f, "DAW controller kept the old slot value after assignment");
        check (initialObserver.changes > 0 && initialObserver.starts == 0 && initialObserver.ends == 0,
               "Assignment must publish its initial value without recording a knob gesture");
        host.clearAutomation (0);
        initialParameter->setValueNotifyingHost (.37f);
        outer (p, 0)->setValueNotifyingHost (1); // opposite stale extreme on reuse
        initialObserver.changes = 0; initialObserver.lastValue = -1;
        check (host.assignAutomation (0, id, controls[0].id, error), "Slot reassignment failed");
        pump (100); process (p);
        near (initialParameter->getValue(), .37f, "Reassignment applied a stale maximum value");
        near (initialObserver.lastValue, .37f, "Reassigned value was not published to the DAW");
        p.removeListener (&initialObserver);
        initialEditor->getAudioProcessor()->editorBeingDeleted (initialEditor.get()); initialEditor.reset();
        check (outer (p, 0)->getVersionHint() == 2, "New AU parameters can disturb legacy Logic automation order");
        check (outer (p, 0)->getName (256) == "Remote Gain - Gain", "Assigned name was not exposed to DAW");
        check (! host.assignAutomation (1, id, controls[0].id, error), "Duplicate mapping accepted");
        outer (p, 0)->setValueNotifyingHost (.25f);
        near (process (p), .25f, "DAW automation did not reach hosted DSP in the same block");
        near (outer (other, 0)->getValue(), 0, "Automation leaked into another track");
        const auto beforePlayback = host.getStateRevision();
        outer (p, 0)->setValueNotifyingHost (.3f); pump (600);
        check (host.getStateRevision() == beforePlayback, "Stopped DAW automation created a native history/dirty loop");
        auto native = host.createHostedEditor (0); Listener observer; p.addListener (&observer);
        auto* parameter = native->getAudioProcessor()->getParameters()[0];
        parameter->beginChangeGesture(); parameter->setValueNotifyingHost (.75f); parameter->endChangeGesture(); process (p);
        near (outer (p, 0)->getValue(), .75f, "Native knob did not update outer automation slot");
        check (observer.starts == 1 && observer.ends == 1 && observer.changes > 0, "Native gestures not forwarded to DAW");
        p.removeListener (&observer); native->getAudioProcessor()->editorBeingDeleted (native.get()); native.reset();
        check (host.renamePlugin (id, "Vocal Level"), "Rename failed");
        check (host.getPluginName (0) == "Vocal Level" && outer (p, 0)->getName (256) == "Vocal Level - Gain", "Rename did not update automation label");
        bool undone = false;
        host.undoAsync ([&] (bool ok, const juce::String&) { check (ok, "Rename Undo failed"); undone = true; });
        wait ([&] { return undone; });
        check (outer (p, 0)->getName (256) == "Remote Gain - Gain", "Rename Undo lost automation naming");
        bool redone = false;
        host.redoAsync ([&] (bool ok, const juce::String&) { check (ok, "Rename Redo failed"); redone = true; });
        wait ([&] { return redone; });
        check (outer (p, 0)->getName (256) == "Vocal Level - Gain", "Rename Redo lost alias");
        add (host); const auto second = host.getPluginId (1);
        check (host.assignAutomation (1, second, host.getPluginControls (second)[0].id, error), "Second plugin assignment failed");
        host.movePluginToIndexById (id, 1);
        check (host.getAutomationBank()->slots[0].effect.load() == id, "Reorder retargeted automation");
        // Save while audio is stopped, immediately after a host write.
        outer (p, 0)->setValueNotifyingHost (.4f); juce::MemoryBlock state; p.getStateInformation (state);
        other.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
        wait ([&] { return ! other.getPluginHost().isBusy() && other.getPluginHost().getNumPlugins() == 2; }); pump (100);
        check (outer (other, 0)->getName (256) == "Vocal Level - Gain", "Reopen lost assignment or custom name");
        near (outer (other, 0)->getValue(), .4f, "Stopped-state save lost pending automation value");
        // Source/mirror metadata round trip keeps each track's mappings local.
        auto mirror = PluginHost::createShared(); mirror->getFormatManager().addFormat (std::make_unique<ConsoleTestFixture::Format>());
        mirror->restoreStateAsync (host.createState()); wait ([&] { return ! mirror->isBusy() && mirror->getNumPlugins() == 2; });
        mirror->renamePlugin (mirror->getPluginId (1), "Remote Rename"); host.applyParameterSnapshot (mirror->createParameterSnapshot(), true);
        check (host.getPluginName (1) == "Remote Rename", "Companion rename did not reach source");
        const auto copied = host.copyPluginSettings (second, error); check (copied.isValid(), "Settings copy failed");
        bool pasted = false; host.pastePluginSettingsAsync (id, copied, [&] (bool ok, const juce::String&) { check (ok, "Settings paste failed"); pasted = true; });
        wait ([&] { return pasted; });
        const auto replacement = host.getPluginId (1);
        check (host.getAutomationBank()->slots[0].effect.load() == replacement && host.getPluginName (1) == "Remote Rename", "Settings paste broke destination assignment");
        host.removePluginById (replacement); check (host.getAutomationBank()->slots[0].effect.load() == 0, "Removed plugin still receives automation");
        add (host); check (host.getAutomationBank()->slots[0].effect.load() == 0, "New instance silently inherited old automation");
        host.clearAutomation (0); check (host.getAutomationAssignment (0).instance.isEmpty(), "Clear kept a binding");
        // 2.0 trim UI has no native-link control and retains independent gain.
        p.getConsoleState()->bridgeAvailable.store (true);
        check (! ChannelRegistry::get().setLinked (p.getChannelId(), true) && ! p.getConsoleState()->linked.load(), "Legacy link can still engage");
        juce::SharedResourcePointer<DCCIUiPreferences> preferences;
        for (auto mode : { ConsoleTheme::Mode::dark, ConsoleTheme::Mode::bright, ConsoleTheme::Mode::gold })
        {
            preferences->setTheme (mode); auto editor = std::unique_ptr<juce::AudioProcessorEditor> (p.createEditor()); editor->setSize (1440, 820); pump (80);
            check (! find (*editor, "chainLink"), "DAW fader link icon still exists");
            auto* fader = dynamic_cast<juce::Slider*> (find (*editor, "outputFader")); check (fader != nullptr, "Trim fader missing");
            check (fader->getTooltip() == "Output Trim. Double-click to reset.", "Trim tooltip incorrect");
            check (find (*editor, "outputTrimLabel") != nullptr && find (*editor, "automationAssignments") != nullptr, "2.0 controls missing");
            render (*editor, "DCC-I-2.0.0-" + juce::String (static_cast<int> (mode)) + "-trim.png");
            p.getConsoleState()->mute.store (true); pump (60); check (! static_cast<bool> (fader->getProperties()["trimIlluminated"]), "Muted trim remains lit");
            p.getConsoleState()->mute.store (false); p.getConsoleState()->solo.store (true); pump (60); check (static_cast<bool> (fader->getProperties()["trimIlluminated"]), "Unmuted/solo trim is dark");
            DCCIAutomationUI::Panel panel (host); panel.setLookAndFeel (&editor->getLookAndFeel()); panel.setSize (680, 480);
            render (panel, "DCC-I-2.0.0-" + juce::String (static_cast<int> (mode)) + "-automation.png"); panel.setLookAndFeel (nullptr);
            p.editorBeingDeleted (editor.get());
        }
        std::cout << "2.0 hosted automation, isolation, identity, save/reopen, rename, paste, removal and trim UI passed\n";
    }
    catch (const std::exception& error) { std::cerr << "FAIL: " << error.what() << '\n'; return 1; }
    pump (400); root.deleteRecursively();
}
