#include "../Source/ConsoleLinkService.h"
#include "../Source/PluginProcessor.h"
#include "../Source/PluginRegistry.h"
#include "../Source/HostedEditorContainer.h"
#include "ConsoleTestEffect.h"
#include "ReaperRuntimeFixture.h"
#include <iostream>
#include <stdexcept>

namespace
{
void check (bool v, const char* m) { if (! v) throw std::runtime_error (m); }
void pump (int ms = 20) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
template<class Predicate> void waitFor (Predicate predicate, const char* message, int limit = 5000)
{
    const auto end = juce::Time::getMillisecondCounterHiRes() + limit;
    while (! predicate() && juce::Time::getMillisecondCounterHiRes() < end) pump();
    check (predicate(), message);
}
using ConsoleTestFixture::GainEffect;
using ConsoleTestFixture::Format;
juce::RangedAudioParameter& parameter (DCCIAudioProcessor& p, const char* name)
{
    for (auto* value : p.getParameters()) if (value->getName (128) == name) return *dynamic_cast<juce::RangedAudioParameter*> (value);
    throw std::runtime_error (name);
}
void hostSet (DCCIAudioProcessor& p, const char* name, float v) { auto& value = parameter (p, name); value.setValueNotifyingHost (value.convertTo0to1 (v)); }
juce::ValueTree proof (const juce::File& root) { if (auto xml = juce::parseXML (root.getChildFile ("proof.xml"))) return juce::ValueTree::fromXml (*xml); return {}; }
int server (const juce::File& root)
{
    DCCIFiles::testRoot() = root;
    {
    DCCIAudioProcessor a, b;
    auto layout = a.getBusesLayout(); layout.inputBuses.set (0, juce::AudioChannelSet::create9point1point6());
    layout.outputBuses.set (0, juce::AudioChannelSet::create9point1point6());
    check (a.setBusesLayout (layout), "DAW 9.1.6 layout rejected");
    a.prepareToPlay (48000, 1024); b.prepareToPlay (48000, 1024);
    ChannelRegistry::get().setManualName (a.getChannelId(), "DAW A"); ChannelRegistry::get().setManualName (b.getChannelId(), "DAW B");
    a.getPluginHost().getFormatManager().addFormat (std::make_unique<Format>());
    GainEffect temporary; juce::PluginDescription d; temporary.fillInPluginDescription (d);
    bool loaded = false; a.getPluginHost().addPluginAsync (d, [&] (bool ok, const juce::String&) { loaded = ok; });
    waitFor ([&] { return loaded; }, "Server effect failed to load");
    ReaperRuntime::Status statusA, statusB; statusA.track = statusA.project = statusB.project = 1; statusB.track = 2;
    ReaperTestFixture::publish (a, statusA); ReaperTestFixture::publish (b, statusB);
    const auto end = juce::Time::getMillisecondCounterHiRes() + 22000;
    std::uint64_t sequence = 0;
    while (! root.getChildFile ("stop").exists() && juce::Time::getMillisecondCounterHiRes() < end)
    {
        pump();
        const auto request = ReaperTestFixture::request (a);
        const auto next = request.sequence;
        if (next != sequence)
        {
            sequence = next;
            if (request.linked != 0 && (request.mask & ConsoleMath::output) != 0) statusA.db = request.db;
            statusA.acknowledged = sequence;
        }
        ReaperTestFixture::publish (a, statusA); ReaperTestFixture::publish (b, statusB);
        juce::AudioBuffer<float> buffer (16, 1024); juce::MidiBuffer midi;
        const bool deesserTone = root.getChildFile ("deesser-tone").exists();
        for (int c = 0; c < 16; ++c) for (int s = 0; s < 1024; ++s)
            buffer.setSample (c, s, deesserTone ? .5f * std::sin (juce::MathConstants<float>::twoPi * 10000.0f * static_cast<float> (s) / 96000.0f) : c == 15 ? 1.05f : .25f);
        if (root.getChildFile ("rate96000").exists())
        { a.prepareToPlay (96000, 1024); root.getChildFile ("rate96000").deleteFile(); }
        a.processBlock (buffer, midi);
        juce::ValueTree state ("PROOF"); state.setProperty ("aOutput", a.getConsoleState()->outputDb.load(), nullptr);
        state.setProperty ("bOutput", b.getConsoleState()->outputDb.load(), nullptr); state.setProperty ("gain", static_cast<float> (a.getPluginHost().createParameterSnapshot().getChild (0).getProperty ("values").getArray()->getReference (0)), nullptr);
        state.setProperty ("aGroup", ChannelRegistry::get().find (a.getChannelId())->group, nullptr); state.setProperty ("bGroup", ChannelRegistry::get().find (b.getChannelId())->group, nullptr);
        state.setProperty ("linked", a.getConsoleState()->linked.load(), nullptr); state.setProperty ("sample", buffer.getSample (0, 1023), nullptr);
        state.setProperty ("chainLayout", a.getPluginHost().getChainLayout(), nullptr);
        state.setProperty ("preOpen", a.getPluginHost().getPreSpaceSettings().open, nullptr);
        state.setProperty ("preFrequency", a.getPluginHost().getPreSpaceSettings().frequency, nullptr);
        state.setProperty ("preRatio", a.getPluginHost().getPreSpaceSettings().ratio, nullptr);
        state.setProperty ("preKnee", a.getPluginHost().getPreSpaceSettings().knee, nullptr);
        state.setProperty ("deesserReduction", a.getPluginHost().getDeesserReduction(), nullptr);
        state.setProperty ("masterBypassed", a.getPluginHost().isMasterBypassed(), nullptr); state.setProperty ("canUndo", a.getPluginHost().canUndo(), nullptr);
        state.setProperty ("aName", ChannelRegistry::get().find (a.getChannelId())->manualName, nullptr);
        state.setProperty ("aManualOrder", ChannelRegistry::get().find (a.getChannelId())->manualOrder, nullptr);
        state.setProperty ("aOrder", ChannelRegistry::get().find (a.getChannelId())->order, nullptr);
        state.setProperty ("bOrder", ChannelRegistry::get().find (b.getChannelId())->order, nullptr);
        state.setProperty ("bPan", b.getConsoleState()->pan.load(), nullptr); state.setProperty ("bSolo", b.getConsoleState()->solo.load(), nullptr); state.setProperty ("bMute", b.getConsoleState()->mute.load(), nullptr);
        if (auto xml = state.createXml()) { juce::TemporaryFile file (root.getChildFile ("proof.xml")); file.getFile().replaceWithText (xml->toString()); file.overwriteTargetFileWithTemporary(); }
    }
    }
    pump (100);
    return 0;
}
}
int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    if (argc == 3 && juce::String (argv[1]) == "--server") return server (juce::File (argv[2]));
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("DCCI-IPC", ""); root.createDirectory();
    DCCIFiles::testRoot() = root; juce::ChildProcess child;
    try
    {
        check (child.start (juce::StringArray { juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName(), "--server", root.getFullPathName() }), "DAW subprocess did not start");
        juce::SharedResourcePointer<DCCIUiPreferences> preferences;
        check (! preferences->liveAnalyzers(), "Live analyzer processing starts disabled");
        check (preferences->setLiveAnalyzers (true), "Analyzer preview can be enabled explicitly");
        auto service = ConsoleLinkService::acquire (true);
        waitFor ([&] { return ChannelRegistry::get().all().size() == 2; }, "App did not discover DAW channels across processes");
        auto channels = ChannelRegistry::get().list ("Main"); const auto a = channels[0].id, b = channels[1].id;
        check (channels[0].name == "DAW A" && channels[1].name == "DAW B", "Remote names/order did not follow DAW");
        auto controls = ChannelRegistry::get().controls (a);
        waitFor ([&] { return controls->numChannels() == 16 && controls->inputClip[15].load()
            && controls->inputLevel[15].load() > 1.0f; }, "Last surround channel's layout, level or clip latch not received");
        auto mirror = ChannelRegistry::get().findHost (a, "Main"); mirror->getFormatManager().addFormat (std::make_unique<Format>());
        check (mirror->getChannelFormat() == ChannelFormats::identify (juce::AudioChannelSet::create9point1point6()), "Remote host mirror lost the named 9.1.6 layout");
        waitFor ([&] { const auto menu = ChannelRegistry::get().pluginMenu (a); return menu && menu->size() == 1 && (*menu)[0] == "Remote Gain"; },
                 "Remote plugin menu unavailable before loading a native mirror");
        service->watch (a);
        waitFor ([&] { return mirror->getNumPlugins() == 1 && ! mirror->isBusy(); }, "Remote chain did not restore into control app");
        waitFor ([&] { return GainEffect::processCalls.load() > 0 && GainEffect::inputPeak.load() > 1.0f; }, "App native analyzer mirror did not receive actual DAW audio");
        check (GainEffect::processChannels.load() == 16 && GainEffect::preparedRate.load() == 48000, "App preview lost DAW channel count/sample rate");
        root.getChildFile ("rate96000").replaceWithText ("change");
        waitFor ([&] { return GainEffect::preparedRate.load() == 96000; }, "Live preview did not follow changed DAW sample rate");
        const auto rateCalls = GainEffect::processCalls.load();
        waitFor ([&] { return GainEffect::processCalls.load() > rateCalls && GainEffect::inputPeak.load() > 1.0f; }, "Live preview stopped after sample rate change");
        check (preferences->setLiveAnalyzers (false), "Native preview can be disabled for source GR telemetry"); pump (200);
        const auto meterOnlyCalls = GainEffect::processCalls.load();
        root.getChildFile ("deesser-tone").replaceWithText ("tone");
        const auto originalPreSpace = mirror->getPreSpaceSettings();
        auto deessing = originalPreSpace; deessing.open = true; deessing.deesser = true; deessing.frequency = 5000; deessing.threshold = -36;
        mirror->setPreSpaceSettings (deessing);
        waitFor ([&] { return mirror->getDeesserReduction() > 6 && static_cast<float> (proof (root).getProperty ("deesserReduction", 0)) > 6; },
            "Connected app GR did not receive actual source reduction while analyzer DSP was disabled");
        check (GainEffect::processCalls.load() == meterOnlyCalls, "Source GR metering unnecessarily ran native preview DSP");
        mirror->setPreSpaceSettings (originalPreSpace); root.getChildFile ("deesser-tone").deleteFile();
        waitFor ([&] { return mirror->getDeesserReduction() == 0 && ! static_cast<bool> (proof (root).getProperty ("preOpen")); }, "Remote GR did not clear when DeEsser was disabled");
        check (preferences->setLiveAnalyzers (true), "Native preview can resume after GR-only monitoring");
        service->watch (b); pump (400);
        const auto pausedCalls = GainEffect::processCalls.load(); pump (250);
        check (GainEffect::processCalls.load() == pausedCalls, "Deselected mirror continued to consume preview audio");
        waitFor ([&] { return mirror->getNumPlugins() == 0 && ! mirror->isBusy(); }, "Unviewed native mirror did not unload after the grace period");
        const auto retiredMenu = ChannelRegistry::get().pluginMenu (a);
        check (retiredMenu && retiredMenu->size() == 1 && (*retiredMenu)[0] == "Remote Gain", "Retiring DSP lost the lightweight track menu");
        service->watch (a);
        waitFor ([&] { return GainEffect::processCalls.load() > pausedCalls; }, "Reselecting track did not resume live analyzer preview");
        pump (200);
        HostedEditorContainer editor (*mirror, a); editor.setSize (800, 500);
        auto parameters = mirror->createParameterSnapshot(); auto* values = parameters.getChild (0).getProperty ("values").getArray();
        check (values && values->size() == 1, "Mirror parameters unavailable"); values->set (0, 1.0f);
        mirror->applyParameterSnapshot (parameters);
        check (static_cast<float> (mirror->createParameterSnapshot().getChild (0).getProperty ("values").getArray()->getReference (0)) > .99f, "Local native parameter setter did not change the mirror");
        waitFor ([&] { const auto state = proof (root); return static_cast<float> (state.getProperty ("gain", 0)) > .99f && std::abs (static_cast<float> (state.getProperty ("sample")) - .5f) < .001f; }, "App native parameter edit did not reach DAW audio processor");
        mirror->setChainLayout (1);
        auto builtIn = mirror->getPreSpaceSettings(); builtIn.open = true; builtIn.frequency = 7023; builtIn.ratio = 8; builtIn.knee = 4.5f;
        mirror->setPreSpaceSettings (builtIn);
        waitFor ([&] { const auto state = proof (root); return static_cast<int> (state.getProperty ("chainLayout")) == 1
            && static_cast<bool> (state.getProperty ("preOpen")) && static_cast<float> (state.getProperty ("preFrequency")) == 7023
            && static_cast<float> (state.getProperty ("preRatio")) == 8 && static_cast<float> (state.getProperty ("preKnee")) == 4.5f; },
            "Per-chain layout and built-in settings did not reach the real DAW instance");
        builtIn.open = false; mirror->setPreSpaceSettings (builtIn); mirror->setChainLayout (-1);
        waitFor ([&] { const auto state = proof (root); return static_cast<int> (state.getProperty ("chainLayout")) == -1
            && ! static_cast<bool> (state.getProperty ("preOpen")); }, "Remote built-in collapse did not persist");
        // Individual wrapper settings also reach the real DAW instance.
        PluginHost presetSource; presetSource.getFormatManager().addFormat (std::make_unique<Format>());
        GainEffect presetDescription; juce::PluginDescription pd; presetDescription.fillInPluginDescription (pd);
        bool presetLoaded = false;
        presetSource.addPluginAsync (pd, [&] (bool ok, const juce::String&) { presetLoaded = ok; });
        waitFor ([&] { return presetLoaded; }, "Settings source did not load");
        auto sourceParameters = presetSource.createParameterSnapshot(); sourceParameters.getChild (0).getProperty ("values").getArray()->set (0, .25f);
        presetSource.applyParameterSnapshot (sourceParameters);
        juce::String copyError; const auto copiedSettings = presetSource.copyPluginSettings (presetSource.getPluginId (0), copyError);
        check (copiedSettings.isValid(), "Settings source could not be copied");
        bool settingsDone = false, settingsOK = false;
        mirror->pastePluginSettingsAsync (mirror->getPluginId (0), copiedSettings, [&] (bool ok, const juce::String&) { settingsDone = true; settingsOK = ok; });
        waitFor ([&] { return settingsDone; }, "Mirror settings paste did not finish"); check (settingsOK, "Mirror settings paste failed");
        waitFor ([&] { const auto state = proof (root); return std::abs (static_cast<float> (state.getProperty ("gain", 0)) - .25f) < .001f && std::abs (static_cast<float> (state.getProperty ("sample")) - .125f) < .001f; }, "App per-plugin settings did not reach DAW audio");
        bool undoDone = false;
        mirror->undoAsync ([&] (bool ok, const juce::String&) { undoDone = ok; });
        waitFor ([&] { return undoDone; }, "App settings Undo did not finish");
        waitFor ([&] { const auto state = proof (root); return static_cast<float> (state.getProperty ("gain", 0)) > .99f && std::abs (static_cast<float> (state.getProperty ("sample")) - .5f) < .001f; }, "App settings Undo did not reach DAW audio");
        ChannelRegistry::get().setControl (a, ConsoleMath::output, -6); ChannelRegistry::get().setControl (b, ConsoleMath::output, -12);
        waitFor ([&] { const auto state = proof (root); return std::abs (static_cast<float> (state.getProperty ("aOutput")) + 6) < .1f && std::abs (static_cast<float> (state.getProperty ("bOutput")) + 12) < .1f; }, "Remote output faders did not update DAW instances");
        waitFor ([&] { return std::abs (ChannelRegistry::get().controls (a)->outputDb.load() + 6) < .1f; }, "Remote fader feedback missing");
        ChannelRegistry::get().setGroup (a, 1); ChannelRegistry::get().setGroup (b, 1); ChannelRegistry::get().setGroupLinks (a, ConsoleMath::allControls);
        waitFor ([&] { const auto state = proof (root); return static_cast<int> (state.getProperty ("aGroup")) == 1 && static_cast<int> (state.getProperty ("bGroup")) == 1; }, "Grouping did not persist on DAW processors");
        pump (400); ChannelRegistry::get().setControl (a, ConsoleMath::output, -3);
        waitFor ([&] { const auto state = proof (root); return std::abs (static_cast<float> (state.getProperty ("aOutput")) + 3) < .1f && std::abs (static_cast<float> (state.getProperty ("bOutput")) + 9) < .1f; }, "Remote group faders moved twice or lost relative balance");
        ChannelRegistry::get().setControl (a, ConsoleMath::pan, .3f); ChannelRegistry::get().setControl (a, ConsoleMath::solo, 1); ChannelRegistry::get().setControl (a, ConsoleMath::mute, 1);
        waitFor ([&] { const auto state = proof (root); return std::abs (static_cast<float> (state.getProperty ("bPan")) - .3f) < .01f && static_cast<bool> (state.getProperty ("bSolo")) && static_cast<bool> (state.getProperty ("bMute")); }, "Remote group Pan/Solo/Mute did not reach all members");
        ChannelRegistry::get().setControl (a, ConsoleMath::solo, 0); ChannelRegistry::get().setControl (a, ConsoleMath::mute, 0);
        ChannelRegistry::get().setManualName (a, "Lead vocal"); ChannelRegistry::get().move (a, 1);
        waitFor ([&] { const auto state = proof (root); return state.getProperty ("aName").toString() == "Lead vocal" && static_cast<bool> (state.getProperty ("aManualOrder")); }, "Remote rename/manual ordering did not persist to DAW");
        check (ChannelRegistry::get().placeRelative (a, b, false), "App before placement failed");
        waitFor ([&] { const auto state = proof (root); return static_cast<bool> (state.getProperty ("aManualOrder"))
            && static_cast<double> (state.getProperty ("aOrder")) < static_cast<double> (state.getProperty ("bOrder")); },
            "Before placement did not reach the DAW process");
        check (ChannelRegistry::get().placeRelative (a, b, true), "App after placement failed");
        waitFor ([&] { const auto state = proof (root); return static_cast<bool> (state.getProperty ("aManualOrder"))
            && static_cast<double> (state.getProperty ("aOrder")) > static_cast<double> (state.getProperty ("bOrder")); },
            "After placement did not reach the DAW process");
        ChannelRegistry::get().setFollowHostOrder (a, true);
        waitFor ([&] { return ! static_cast<bool> (proof (root).getProperty ("aManualOrder")); }, "DAW-order toggle did not restore following");
        check (! ChannelRegistry::get().setLinked (a, true), "Removed mixer link cannot engage from the companion");
        check (! ChannelRegistry::get().controls (a)->linked.load(), "Companion trim remains independent");
        // The browser's structural edit travels back as an atomic chain state.
        mirror->setMasterBypassed (true);
        waitFor ([&] { return static_cast<bool> (proof (root).getProperty ("masterBypassed")); }, "App chain state edit did not reach DAW");
        root.getChildFile ("stop").replaceWithText ("stop");
        check (child.waitForProcessToFinish (3000) && child.getExitCode() == 0, "DAW subprocess failed to close cleanly");
        waitFor ([&] { return ChannelRegistry::get().all().empty(); }, "Closing DAW did not remove stale app channels", 4500);
        service.reset(); root.deleteRecursively(); std::cout << "Cross-process console link passed: discovery, names/order, native chain restoration, parameter editing, per-plugin settings/Undo, output, grouping, Link adoption and disconnect.\n"; return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n' << "Proof: " << proof (root).toXmlString() << '\n';
        root.getChildFile ("stop").replaceWithText ("stop");
        if (! child.waitForProcessToFinish (1500)) child.kill();
        std::cerr << child.readAllProcessOutput();
        pump (100); root.deleteRecursively(); return 1;
    }
}
