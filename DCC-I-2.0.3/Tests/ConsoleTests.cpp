#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "../Source/PluginRegistry.h"
#include "../Source/ConsoleWidgets.h"
#include "ConsoleTestEffect.h"
#include "ReaperRuntimeFixture.h"
#include <iostream>
#include <stdexcept>

namespace
{
void check (bool value, const char* message) { if (! value) throw std::runtime_error (message); }
void pump (int ms = 30) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
juce::Component* childWithId (juce::Component& parent, const juce::String& id)
{
    if (parent.getComponentID() == id) return &parent;
    for (auto* child : parent.getChildren()) if (auto* found = childWithId (*child, id)) return found;
    return nullptr;
}
void near (float actual, float expected, const char* message) { check (std::abs (actual - expected) < .002f, message); }
juce::RangedAudioParameter& parameter (DCCIAudioProcessor& processor, const char* name)
{
    for (auto* p : processor.getParameters()) if (p->getName (128) == name) return *dynamic_cast<juce::RangedAudioParameter*> (p);
    throw std::runtime_error (name);
}
void hostSet (DCCIAudioProcessor& processor, const char* name, float value)
{
    auto& p = parameter (processor, name); p.setValueNotifyingHost (p.convertTo0to1 (value)); pump();
}
float process (DCCIAudioProcessor& p, float value = .5f)
{
    juce::AudioBuffer<float> audio (2, 1024); juce::MidiBuffer midi;
    for (int c = 0; c < 2; ++c) for (int s = 0; s < audio.getNumSamples(); ++s) audio.setSample (c, s, value);
    p.processBlock (audio, midi); return audio.getSample (0, 1023);
}
void preview()
{
    const auto* path = std::getenv ("DCCI_TEST_PREVIEW_DIR"); if (path == nullptr) return;
    std::vector<std::unique_ptr<DCCIAudioProcessor>> tracks;
    const char* names[] { "Lead vocal", "Vocal doubles", "Kick", "Snare", "Hi-hat", "Room", "Guitar L", "Guitar R", "Keys", "Synth", "Bass", "Percussion", "Reference" };
    for (int i = 0; i < 13; ++i)
    {
        auto p = std::make_unique<DCCIAudioProcessor>(); p->prepareToPlay (48000, 1024);
        ChannelRegistry::get().setManualName (p->getChannelId(), names[i]);
        if (i < 12) ChannelRegistry::get().setGroup (p->getChannelId(), i + 1);
        process (*p, .12f + static_cast<float> (i) * .045f); p->getConsoleState()->tickMeters();
        tracks.push_back (std::move (p));
    }
    auto& owner = *tracks.front(); ChannelRegistry::get().setGroupLinks (owner.getChannelId(), ConsoleMath::allControls);
    owner.getPluginHost().getFormatManager().addFormat (std::make_unique<ConsoleTestFixture::Format>());
    ConsoleTestFixture::GainEffect effect; juce::PluginDescription description; effect.fillInPluginDescription (description);
    owner.getPluginHost().getKnownPluginList().addType (description);
    bool loaded = false; owner.getPluginHost().addPluginAsync (description, [&] (bool ok, const juce::String&) { loaded = ok; });
    for (int i = 0; i < 100 && ! loaded; ++i) pump (10);
    check (loaded, "Preview fixture loaded into native carrier");
    ChannelRegistry::get().setControl (owner.getChannelId(), ConsoleMath::output, 6);
    // Synthetic audio drives the real input/output peak accumulators.
    process (owner, 1.05f); owner.getConsoleState()->tickMeters();
    process (owner, .75f); owner.getConsoleState()->tickMeters();
    ChannelRegistry::get().setControl (owner.getChannelId(), ConsoleMath::solo, 1);
    std::unique_ptr<juce::AudioProcessorEditor> editor (owner.createEditor()); pump (40);
    process (owner, .75f); owner.getConsoleState()->tickMeters();
    juce::Image image (juce::Image::ARGB, editor->getWidth(), editor->getHeight(), true);
    juce::Graphics g (image); editor->paintEntireComponent (g, true);
    const auto file = juce::File (path).getChildFile ("DCC-I-1.0.3-console-preview.png"); file.deleteFile();
    auto stream = file.createOutputStream(); check (stream && juce::PNGImageFormat().writeImageToStream (image, *stream), "Console preview saved");
    const auto historyBounds = editor->findChildWithID ("undo")->getBounds()
        .getUnion (editor->findChildWithID ("redo")->getBounds()).expanded (7);
    juce::Image historyImage (juce::Image::ARGB, historyBounds.getWidth() * 3, historyBounds.getHeight() * 3, true);
    juce::Graphics historyGraphics (historyImage);
    historyGraphics.addTransform (juce::AffineTransform::translation (-static_cast<float> (historyBounds.getX()),
        -static_cast<float> (historyBounds.getY())).scaled (3));
    editor->paintEntireComponent (historyGraphics, true);
    const auto historyFile = juce::File (path).getChildFile ("DCC-I-1.0.3-history-controls.png"); historyFile.deleteFile();
    auto historyStream = historyFile.createOutputStream();
    check (historyStream && juce::PNGImageFormat().writeImageToStream (historyImage, *historyStream), "History controls preview saved");
    auto* orderButton = dynamic_cast<juce::TextButton*> (childWithId (*editor, "dawOrder"));
    auto* linkButton = dynamic_cast<juce::TextButton*> (childWithId (*editor, "groupLink"));
    auto* groupButton = dynamic_cast<juce::TextButton*> (childWithId (*editor, "groupLink"));
    check (orderButton && linkButton && groupButton, "Link controls exist in the native editor");
    juce::Image controlsImage (juce::Image::ARGB, 720, 438, true); juce::Graphics controlsGraphics (controlsImage);
    controlsGraphics.addTransform (juce::AffineTransform::scale (3)); controlsGraphics.fillAll (ConsoleTheme::panel());
    const auto drawButton = [&] (juce::TextButton& button, float x, float y)
    {
        juce::Graphics::ScopedSaveState scope (controlsGraphics); controlsGraphics.addTransform (juce::AffineTransform::translation (x, y));
        auto& look = button.getLookAndFeel(); look.drawButtonBackground (controlsGraphics, button, {}, false, false);
        look.drawButtonText (controlsGraphics, button, false, false);
    };
    const char* modes[] { "Off", "On", "Unavailable" };
    const bool orderEnabled = orderButton->isEnabled(), orderOn = orderButton->getToggleState();
    const bool linkEnabled = linkButton->isEnabled(), linkOn = linkButton->getToggleState();
    for (int i = 0; i < 3; ++i)
    {
        const float y = 8.0f + static_cast<float> (i) * 35;
        controlsGraphics.setColour (ConsoleTheme::secondary()); controlsGraphics.setFont (juce::FontOptions (11.0f));
        controlsGraphics.drawText (modes[i], 8, static_cast<int> (y), 75, 30, juce::Justification::centredLeft);
        for (auto* button : { orderButton, linkButton })
        { button->setEnabled (i != 2); button->setToggleState (i == 1, juce::dontSendNotification); }
        drawButton (*orderButton, 85, y + 1); drawButton (*linkButton, 200, y);
    }
    orderButton->setEnabled (orderEnabled); orderButton->setToggleState (orderOn, juce::dontSendNotification);
    linkButton->setEnabled (linkEnabled); linkButton->setToggleState (linkOn, juce::dontSendNotification);
    drawButton (*groupButton, 85, 113);
    const auto controlsFile = juce::File (path).getChildFile ("DCC-I-1.0.3-link-controls.png"); controlsFile.deleteFile();
    auto controlsStream = controlsFile.createOutputStream();
    check (controlsStream && juce::PNGImageFormat().writeImageToStream (controlsImage, *controlsStream), "Link controls preview saved");
}
}
int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    const auto fixture = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("DCCI-ConsoleTests", "");
    fixture.createDirectory(); DCCIFiles::testRoot() = fixture;
    try
    {
        for (float db = -60; db <= 12; db += .25f)
        {
            near (ConsoleMath::dbAtPosition (ConsoleMath::position (db)), db, "Shared meter/fader ruler must invert accurately");
            if (db <= 0) near (ConsoleMath::dbAtPosition (ConsoleMath::position (db, 0), 0), db, "Input/tiny meter ruler must invert accurately");
        }
        check (ConsoleTheme::meterColour (-6) == ConsoleTheme::yellow() && ConsoleTheme::meterColour (0) == ConsoleTheme::yellow(), "Meter reaches full yellow at -6 and stays yellow up to 0");
        check (ConsoleTheme::meterColour (.1f) == ConsoleTheme::red() && ConsoleTheme::meterColour (12) == ConsoleTheme::red(), "All signal above 0 is solid red");
        check (ConsoleTheme::meterColour (-12) == ConsoleTheme::green() && ConsoleTheme::meterColour (-9) != ConsoleTheme::yellow(), "Green-yellow gradient is anchored to -12/-6 dB");
        {
            DCCIAudioProcessor a, b, c; for (auto* p : { &a, &b, &c }) p->prepareToPlay (48000, 1024);
            auto& registry = ChannelRegistry::get(); const auto ai = a.getChannelId(), bi = b.getChannelId();
            check (registry.find (ai)->group == 0, "New channels start ungrouped");
            registry.setControl (ai, ConsoleMath::output, -6); registry.setControl (bi, ConsoleMath::output, -12);
            registry.setGroup (ai, 1); registry.setGroup (bi, 1); registry.setGroupLinks (ai, ConsoleMath::allControls);
            registry.setControl (ai, ConsoleMath::output, -3);
            near (a.getConsoleState()->outputDb.load(), -3, "Selected group fader follows gesture");
            near (b.getConsoleState()->outputDb.load(), -9, "Group faders preserve relative balance");
            near (c.getConsoleState()->outputDb.load(), 0, "Ungrouped channel remains independent");
            registry.setControl (ai, ConsoleMath::pan, .25f); near (b.getConsoleState()->pan.load(), .25f, "Linked pan follows relative movement");
            registry.setControl (ai, ConsoleMath::mute, 1); check (b.getConsoleState()->mute.load() && ! c.getConsoleState()->mute.load(), "Mute affects only grouped members");
            near (process (a), 0, "Mute silences after smoothing"); registry.setControl (ai, ConsoleMath::mute, 0);
            registry.setControl (ai, ConsoleMath::solo, 1); check (b.getConsoleState()->solo.load(), "Group Solo follows");
            near (process (c), 0, "Independent Solo suppresses other DCC-I channels");
            registry.setControl (ai, ConsoleMath::solo, 0); near (process (c), .5f, "Clearing Solo restores other channels");
            registry.setGroup (bi, 0); check (registry.find (bi)->group == 0 && registry.find (bi)->linkMask == 0, "Ungrouping removes color and group links");
            check (! registry.setLinked (ai, true), "Unavailable DAW bridge cannot enable fake linking");
            ReaperRuntime::Status bridgeStatus; bridgeStatus.track = bridgeStatus.project = 1;
            ReaperTestFixture::publish (a, bridgeStatus); pump (120);
            check (a.getConsoleState()->bridgeAvailable.load(), "Host heartbeat enables the real link");
            registry.setControl (ai, ConsoleMath::output, -6); registry.setControl (ai, ConsoleMath::pan, 0);
            near (process (a), .5f * std::pow (10.0f, -6.0f / 20), "Independent output attenuation is applied");
            check (! registry.setLinked (ai, true), "2.0 cannot engage the removed DAW fader link");
            near (a.getConsoleState()->displayed (ConsoleMath::output), -6, "Trim stays independent with a bridge available");
            near (process (a), .5f * std::pow (10.0f, -6.0f / 20), "Bridge feedback does not reset trim");
            check ((ReaperTestFixture::request (a).mask & ConsoleMath::output) == 0, "Trim never sends native mixer moves");
            registry.setControl (ai, ConsoleMath::output, 0); process (a);
            process (a, 1.05f); check (a.getConsoleState()->inputClip[0].load() && a.getConsoleState()->outputClip[1].load(), "Input/output clipping is latched on both lanes");
            process (a, .05f); check (a.getConsoleState()->inputClip[0].load(), "Clip warning survives subsequent quiet audio");
            a.getConsoleState()->clearClips(); check (! a.getConsoleState()->inputClip[0].load(), "Click/reset clears clip warning");
            registry.setGroup (ai, 12); registry.setGroupLinks (ai, ConsoleMath::output | ConsoleMath::mute);
            registry.setControl (ai, ConsoleMath::output, -8); registry.setControl (ai, ConsoleMath::mute, 1);
            juce::MemoryBlock saved; a.getStateInformation (saved);
            DCCIAudioProcessor restored; restored.setStateInformation (saved.getData(), static_cast<int> (saved.getSize())); pump (100);
            check (registry.find (restored.getChannelId())->group == 12 && registry.find (restored.getChannelId())->linkMask == (ConsoleMath::output | ConsoleMath::mute), "Group and link choices persist in project state");
            near (restored.getConsoleState()->outputDb.load(), -8, "Output persists in project state"); check (restored.getConsoleState()->mute.load(), "Mute persists in project state");
            std::unique_ptr<juce::AudioProcessorEditor> editor (a.createEditor());
            check (editor->findChildWithID ("settingsTab") != nullptr && editor->findChildWithID ("browserToggle") != nullptr, "Console exposes settings and browser triangle");
            auto* triangle = dynamic_cast<juce::TextButton*> (editor->findChildWithID ("browserToggle"));
            HostedEditorContainer* carrier = nullptr; PluginBrowser* browser = nullptr;
            for (int i = 0; i < editor->getNumChildComponents(); ++i)
            {
                if (auto* component = dynamic_cast<HostedEditorContainer*> (editor->getChildComponent (i))) carrier = component;
                if (auto* component = dynamic_cast<PluginBrowser*> (editor->getChildComponent (i))) browser = component;
            }
            check (carrier && browser, "Inline carrier and browser exist"); const auto before = carrier->getHeight();
            triangle->onClick(); check (! browser->isVisible() && carrier->getHeight() > before && carrier->isVisible(), "Browser collapse enlarges processing and preserves the inline carrier");
            const auto collapsed = carrier->getHeight(); editor->setSize (1600, 950);
            check (carrier->getHeight() > collapsed, "Growing the window grows the processing area"); triangle->onClick();
            check (browser->isVisible() && browser->getHeight() == 240, "Browser size remains fixed when the main window expands");
        }
        pump (100);
        {
            // AU context-name updates do not carry track indices or a mixer-control bridge.
            DCCIAudioProcessor nameOnly, peer; auto& registry = ChannelRegistry::get();
            juce::AudioProcessor::TrackProperties properties; properties.name = "Logic vocal";
            nameOnly.updateTrackProperties (properties); properties.name = "Logic drums"; peer.updateTrackProperties (properties);
            std::unique_ptr<juce::AudioProcessorEditor> editor (nameOnly.createEditor());
            auto* order = dynamic_cast<juce::TextButton*> (childWithId (*editor, "dawOrder"));
            auto* link = dynamic_cast<juce::TextButton*> (childWithId (*editor, "chainLink"));
            auto* mode = dynamic_cast<juce::Label*> (childWithId (*editor, "connectionStatus"));
            check (order && ! link && mode, "2.0 retains order and removes the fader link");
            check (registry.find (nameOnly.getChannelId())->name == "Logic vocal", "Name-only AU metadata still updates the track name");
            check (! order->isEnabled() && ! order->getToggleState(), "Name-only metadata cannot enable automatic DAW order");
            check (order->getTooltip().contains ("Right-click"), "Unavailable order explains the manual fallback");
            check (! nameOnly.getConsoleState()->linked.load(), "A host without a bridge cannot enable DAW fader linking");
            check (mode->getText().isEmpty(), "The initial header reports output gain without claiming a DAW control link");
            const auto bank = registry.find (nameOnly.getChannelId())->bank;
            registry.move (nameOnly.getChannelId(), 1);
            const auto manual = registry.list (bank);
            check (manual.size() == 2 && manual.front().id == peer.getChannelId(), "Manual order remains usable without host positions");
            registry.setHostPosition (nameOnly.getChannelId(), 1, std::nullopt);
            registry.setHostPosition (peer.getChannelId(), 2, std::nullopt); pump (90);
            check (order->isEnabled() && ! order->getToggleState(), "Receiving real host positions enables the order control while retaining manual order");
            order->triggerClick(); pump (90);
            const auto followed = registry.list (bank);
            check (order->getToggleState() && followed.size() == 2 && followed.front().id == nameOnly.getChannelId(), "DAW order can resume when the host supports it");
        }
        {
            DCCIAudioProcessor a, b; a.prepareToPlay (48000, 256); b.prepareToPlay (48000, 256);
            auto& registry = ChannelRegistry::get(); const auto ai = a.getChannelId(), bi = b.getChannelId();
            registry.setGroup (ai, 4); registry.setGroup (bi, 4);
            registry.setGroupLinks (ai, ConsoleMath::plugins | ConsoleMath::output);
            const auto links = registry.find (ai)->linkMask;
            const auto revision = a.getPluginHost().getStateRevision();
            DCCILookAndFeel look; ConsoleOutputStrip strip; strip.setLookAndFeel (&look);
            strip.setChannel (ai); strip.setSize (116, 500); pump (50);
            auto* group = dynamic_cast<juce::TextButton*> (childWithId (strip, "groupLink"));
            auto* bypass = dynamic_cast<juce::TextButton*> (childWithId (strip, "groupLinkBypass"));
            check (group && bypass && ! group->getBounds().intersects (bypass->getBounds()), "Group link and temporary bypass have separate native hit areas");
            const int available = strip.getWidth() - 20 - 4;
            check (group->getWidth() == juce::roundToInt (available * .75)
                && group->getRight() + 4 == bypass->getX() && bypass->getWidth() == available - group->getWidth()
                && strip.getLocalBounds().contains (bypass->getBounds()), "Group link uses three quarters and the compact icon uses the remaining quarter");
            bypass->onClick();
            check (bypass->getToggleState() && registry.find (ai)->groupLinkBypassed,
                "Temporary bypass updates its icon and link isolation before the next UI dispatch");
            pump (50);
            check (bypass->getToggleState() && registry.find (ai)->groupLinkBypassed
                && registry.find (ai)->linkMask == links && a.getPluginHost().getStateRevision() == revision,
                "Temporary bypass is visible without changing saved options or dirtying the project");
            registry.setControl (ai, ConsoleMath::output, -9);
            near (b.getConsoleState()->outputDb.load(), 0, "Temporarily bypassed peer rejects ordinary group output writes");
            bypass->triggerClick(); pump (50);
            check (! bypass->getToggleState() && ! registry.find (ai)->groupLinkBypassed
                && registry.find (ai)->linkMask == links && a.getPluginHost().getStateRevision() == revision,
                "Restoring group links preserves their options and remains runtime-only");
            registry.setControl (ai, ConsoleMath::output, -6);
            near (b.getConsoleState()->outputDb.load(), 3, "A new relative group output edit follows after temporary bypass is restored");
            juce::SharedResourcePointer<DCCIUiPreferences> preferences;
            for (auto theme : { ConsoleTheme::Mode::dark, ConsoleTheme::Mode::bright, ConsoleTheme::Mode::gold })
            {
                ConsoleTheme::setMode (theme); look.refreshColours();
                for (int language = 0; language < DCCILocalisation::languageCount; ++language)
                {
                    preferences->setLanguage (language); preferences->setTheme (theme); look.refreshColours();
                    registry.setGroupLinkBypassed (ai, language % 2 == 0); pump (50);
                    check (ConsoleTheme::mode() == theme, "Preview retains the selected theme");
                    if (std::getenv ("DCCI_TEST_PREVIEW_DIR") != nullptr)
                    {
                        const auto name = juce::String ("DCC-I-2.0.2-group-controls-") + DCCILocalisation::codes[language]
                            + "-" + (theme == ConsoleTheme::Mode::dark ? "dark" : theme == ConsoleTheme::Mode::bright ? "bright" : "gold")
                            + (bypass->getToggleState() ? "-active.png" : ".png");
                        auto file = juce::File (std::getenv ("DCCI_TEST_PREVIEW_DIR")).getChildFile (name);
                        file.deleteFile();
                        auto output = file.createOutputStream();
                        const auto snapshot = strip.createComponentSnapshot (strip.getLocalBounds());
                        check (snapshot.getPixelAt (2, 250) == ConsoleTheme::panel(), "Preview paints the selected theme's panel colour");
                        check (output && juce::PNGImageFormat().writeImageToStream (snapshot, *output),
                            "Localized group control preview saved");
                    }
                }
            }
            preferences->setLanguage (0); ConsoleTheme::setMode (ConsoleTheme::Mode::bright); strip.setLookAndFeel (nullptr);
        }
        pump (100); preview(); pump (100); fixture.deleteRecursively();
        std::cout << "Console tests passed: dB rulers, gradients, groups, DSP, Link adoption, clipping, persistence and resizing.\n";
        return 0;
    }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; fixture.deleteRecursively(); return 1; }
}
