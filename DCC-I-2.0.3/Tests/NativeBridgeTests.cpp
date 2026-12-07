#include "../Source/PluginProcessor.h"
#include "../Source/PluginRegistry.h"
#include "../Source/ConsoleWidgets.h"
#include "../Source/DCCILookAndFeel.h"
#include "../Source/SettingsPage.h"
#include "../Source/LogicBridge/LogicServer.h"
#include "../Source/LogicBridge/BridgeSetup.h"
#include <iostream>
#include <stdexcept>

namespace
{
void check (bool ok, const char* reason) { if (! ok) throw std::runtime_error (reason); }
void near (float actual, float expected) { check (std::abs (actual - expected) < .0002f, "Native value matches feedback"); }
void pump (int ms = 30) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
template <class Predicate> void waitFor (Predicate predicate, const char* reason)
{
    const auto end = juce::Time::getMillisecondCounter() + 3500;
    while (! predicate() && juce::Time::getMillisecondCounter() < end) pump (10);
    check (predicate(), reason);
}
juce::Component* find (juce::Component& parent, const juce::String& id)
{
    if (parent.getComponentID() == id) return &parent;
    for (auto* child : parent.getChildren()) if (auto* result = find (*child, id)) return result;
    return nullptr;
}
struct DirtyObserver final : juce::AudioProcessorListener
{
    int dirty = 0, parameters = 0;
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& details) override { if (details.nonParameterStateChanged) ++dirty; }
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override { ++parameters; }
};
void name (DCCIAudioProcessor& processor, const char* value)
{
    juce::AudioProcessor::TrackProperties properties; properties.name = value; processor.updateTrackProperties (properties);
}
juce::String token (bool live)
{
    const auto files = DCCILogic::runtimeDirectory (live).findChildFiles (juce::File::findFiles, false, "*.info");
    check (files.size() == 1, "One native bridge endpoint exists"); return files[0].getFileNameWithoutExtension();
}
DCCILogic::Request request (const juce::String& id, bool live)
{
    DCCILogic::Request r;
    check (DCCILogic::readRecord (DCCILogic::runtimeFile (DCCILogic::runtimeDirectory (live), id, ".request"), r), "Valid native request exists"); return r;
}
void feedback (const juce::String& id, bool live, float position, float db, std::uint64_t binding, unsigned capabilities = 31)
{
    const auto r = request (id, live);
    DCCILogic::Status status;
    status.heartbeat = ReaperRuntime::now(); status.acknowledged = r.sequence; status.identity = r.identity;
    status.binding = binding; status.track = 3; status.reason = DCCILogic::Reason::ready;
    status.position = position; status.db = db; status.capabilities = capabilities; status.defaultPosition = .85f;
    check (DCCILogic::writeRecord (DCCILogic::runtimeFile (DCCILogic::runtimeDirectory (live), id, ".status"), status), "Native host feedback published");
}
void preview (juce::Component& view, const char* filename)
{
    const auto* path = std::getenv ("DCCI_TEST_PREVIEW_DIR"); if (! path) return;
    juce::Image image (juce::Image::ARGB, view.getWidth(), view.getHeight(), true); juce::Graphics g (image);
    view.paintEntireComponent (g, true);
    auto stream = juce::File (path).getChildFile (filename).createOutputStream();
    check (stream && stream->setPosition (0) && stream->truncate().wasOk() && juce::PNGImageFormat().writeImageToStream (image, *stream), "Native link UI preview written");
}
void clientTest (bool live)
{
    DCCIAudioProcessor processor; name (processor, live ? "Live vocal" : "Logic vocal");
    if (live) processor.useLiveBridgeForTesting(); else processor.useLogicBridgeForTesting();
    processor.prepareToPlay (48000, 1024);
    const auto id = token (live); auto state = processor.getConsoleState();
    check (! state->bridgeAvailable.load() && state->nativeFader.load(), "Bridge starts disconnected, never falsely linked");
    feedback (id, live, .65f, -9.4f, 11);
    waitFor ([&] { return state->bridgeAvailable.load(); }, "Source adopts real native bridge feedback");
    near (state->dawDb.load(), -9.4f); near (state->dawFaderPosition.load(), .65f);
    ChannelRegistry::get().setControl (processor.getChannelId(), ConsoleMath::output, -6);
    check (! ChannelRegistry::get().setLinked (processor.getChannelId(), true), "2.0 fader link stays inactive");
    near (state->outputDb.load(), -6); near (state->displayed (ConsoleMath::output), -6);
    pump (120); DirtyObserver observer; processor.addListener (&observer);
    juce::MemoryBlock before, after; processor.getStateInformation (before);
    for (int i = 0; i < 3; ++i) { feedback (id, live, .65f, -9.4f + i, 11); pump (110); }
    processor.getStateInformation (after);
    check (before == after && observer.dirty == 0, "Order/feedback telemetry never changes saved trim state");
    DCCILookAndFeel look; ConsoleOutputStrip strip; strip.setLookAndFeel (&look); strip.setSize (126, 680); strip.setChannel (processor.getChannelId()); pump (40);
    auto* fader = dynamic_cast<juce::Slider*> (find (strip, "outputFader"));
    check (fader && fader->getMinimum() == -60 && fader->getMaximum() == 12, "Trim always uses independent dB scale");
    fader->setValue (-12, juce::sendNotificationSync); near (state->outputDb.load(), -12);
    check ((request (id, live).mask & 1u) == 0, "Trim sends no native fader command");
    check (find (strip, "chainLink") == nullptr, "Removed link icon is absent");
    DCCILogic::runtimeFile (DCCILogic::runtimeDirectory (live), id, ".status").deleteFile();
    waitFor ([&] { return ! state->bridgeAvailable.load(); }, "Disconnect detected");
    feedback (id, live, .82f, 1.2f, 99);
    waitFor ([&] { return state->bridgeAvailable.load(); }, "Order bridge reconnects");
    near (state->outputDb.load(), -12); check (request (id, live).mask == 0, "Reconnect does not replay native moves");
    strip.setLookAndFeel (nullptr); processor.removeListener (&observer);

}
class MockLogic final
{
public:
    MockLogic() { check (socket.bindToPort (0, "127.0.0.1"), "Mock Logic socket bound"); }
    int port() const { return socket.getBoundPort(); }
    void send (int destination, const std::string& path, float value)
    { const auto bytes = DCCILogic::encode (path, value); check (socket.write ("127.0.0.1", destination, bytes.data(), static_cast<int> (bytes.size())) > 0, "Mock feedback sent"); }
    void text (int destination, const std::string& path, const std::string& value)
    { const auto bytes = DCCILogic::encodeText (path, value); check (socket.write ("127.0.0.1", destination, bytes.data(), static_cast<int> (bytes.size())) > 0, "Mock text feedback sent"); }
    void snapshot (int destination, int index, const std::string& name)
    {
        const auto p = std::string (DCCILogic::prefix) + "strip/" + std::to_string (index) + "/";
        text (destination, p + "name", name); send (destination, p + "volume", .73f);
        text (destination, p + "volume/value", "-3.25 dB"); send (destination, p + "pan", .5f);
        send (destination, p + "solo", 0); send (destination, p + "mute", 0);
    }
    std::vector<DCCILogic::Message> receive()
    {
        std::vector<DCCILogic::Message> result;
        std::array<std::uint8_t, 8192> buffer;
        while (socket.waitUntilReady (true, 0) > 0)
        {
            const int size = socket.read (buffer.data(), static_cast<int> (buffer.size()), false);
            if (size > 0) DCCILogic::decode (buffer.data(), static_cast<std::size_t> (size), result);
        }
        return result;
    }
    juce::DatagramSocket socket { false };
};
void logicServerTest()
{
    DCCIAudioProcessor processor; name (processor, "Logic test vocal"); processor.useLogicBridgeForTesting();
    auto state = processor.getConsoleState();
    DCCILogicServer server (0, false); check (server.start(), "Companion starts without audio devices");
    MockLogic logic; server.connectForTesting (logic.port()); logic.receive();
    logic.send (server.boundPort(), std::string (DCCILogic::prefix) + "bank", 0);
    logic.snapshot (server.boundPort(), 4, "Logic test vocal");
    waitFor ([&] { return state->bridgeAvailable.load(); }, "UDP profile feedback resolves source instance");
    near (state->dawDb.load(), -3.25f); near (state->dawFaderPosition.load(), .73f);
    check (ChannelRegistry::get().find (processor.getChannelId())->hostIndex == 4, "Logic mixer order reaches registry");
    check (! ChannelRegistry::get().setLinked (processor.getChannelId(), true), "Logic order bridge does not enable trim linking");
    logic.receive(); ChannelRegistry::get().setControl (processor.getChannelId(), ConsoleMath::output, -9); pump (150);
    check (logic.receive().empty(), "Independent trim sends no Logic mixer movement");
    logic.snapshot (server.boundPort(), 7, "Logic test vocal");
    waitFor ([&] { return ! state->bridgeAvailable.load(); }, "Duplicate Logic track names disable ambiguous binding");
    logic.receive(); ChannelRegistry::get().setControl (processor.getChannelId(), ConsoleMath::nativeOutput, .1f); pump (150);
    check (logic.receive().empty(), "Ambiguous track never receives a fader movement");
    server.stop(); server.stop(); check (server.start(), "Companion can stop and restart cleanly"); server.stop();
}
void setupTest()
{
    const auto root = DCCIFiles::testRoot(); const auto resources = root.getChildFile ("fake resources");
    for (const auto* file : { "LogicPro/DCC-I Logic Link.device/config.lua", "AbletonLive/DCCI_Link/__init__.py", "AbletonLive/DCCI_Link/surface.py", "AbletonLive/DCCI_Link/bridge.py" })
    { const auto source = resources.getChildFile (file); source.getParentDirectory().createDirectory(); check (source.replaceWithText ("fixture original"), "Setup source created"); }
    const auto music = root.getChildFile ("Music");
    check (DCCIBridgeSetup::installLogic (resources, music).startsWith ("Logic profile installed"), "Profile installs without changing Logic application bundle");
    const auto library = root.getChildFile ("Custom Live User Library"); library.createDirectory();
    check (DCCIBridgeSetup::installLive (resources, library).startsWith ("Live bridge installed"), "Custom Live User Library is supported");
    const auto existing = library.getChildFile ("Remote Scripts/DCCI_Link/bridge.py"); existing.replaceWithText ("user previous");
    DCCIBridgeSetup::installLive (resources, library);
    check (existing.getSiblingFile ("bridge.py.previous").loadFileAsString() == "user previous", "Prior adapter file is retained on update");
    check (existing.loadFileAsString() == "fixture original", "Adapter update is complete");
}
juce::File liveConfiguration (const juce::File& preferences, const juce::String& version,
                              const juce::File& library, bool nested = false)
{
    juce::XmlElement xml ("Ableton");
    auto* project = xml.createNewChildElement ("ContentLibrary")->createNewChildElement ("UserLibrary")
        ->createNewChildElement ("LibraryProject");
    project->createNewChildElement ("ProjectPath")->setAttribute ("Value", library.getParentDirectory().getFullPathName());
    project->createNewChildElement ("ProjectName")->setAttribute ("Value", library.getFileName());
    const auto file = preferences.getChildFile (version).getChildFile (nested ? "Preferences/Library.cfg" : "Library.cfg");
    check (file.getParentDirectory().createDirectory().wasOk() && file.replaceWithText (xml.toString()), "Live library fixture saved");
    return file;
}
void automaticSetupTest()
{
    const auto root = DCCIFiles::testRoot().getChildFile ("automatic setup");
    const auto resources = DCCIFiles::testRoot().getChildFile ("fake resources");
    const auto music = root.getChildFile ("Account A/Music"), library = music.getChildFile ("Ableton/User Library");
    const auto preferences = root.getChildFile ("Account A/Preferences/Ableton");
    auto report = DCCIBridgeSetup::installAutomatically (resources, music, library, preferences, true);
    check (report.logicReady && report.liveLibraries == 1, "Fresh account receives both bridges automatically");
    check (music.getChildFile ("Audio Music Apps/MIDI Device Profiles/Poise Audio/DCC-I Logic Link.device/config.lua").existsAsFile(),
           "Automatic Logic profile uses the account's Music folder");
    const auto scripts = library.getChildFile ("Remote Scripts/DCCI_Link");
    check (scripts.getChildFile ("surface.py").loadFileAsString() == "fixture original", "Default Live library receives the owned scripts");
    const auto cache = scripts.getChildFile ("__pycache__/surface.cpython-3.pyc");
    cache.getParentDirectory().createDirectory(); cache.replaceWithText ("unchanged cache");
    report = DCCIBridgeSetup::installAutomatically (resources, music, library, preferences, true);
    check (report.logicReady && report.liveLibraries == 1 && cache.loadFileAsString() == "unchanged cache",
           "Repeated startup leaves matching scripts and Python caches untouched");
    check (scripts.findChildFiles (juce::File::findFiles, false, "*.previous*").isEmpty(), "Idempotent install makes no backups");
    scripts.getChildFile ("bridge.py").replaceWithText ("old adapter");
    DCCIBridgeSetup::installAutomatically (resources, music, library, preferences, true);
    check (! cache.exists() && scripts.getChildFile ("bridge.py.previous").loadFileAsString() == "old adapter",
           "Actual adapter updates preserve the previous source and invalidate only its caches");

    const auto otherMusic = root.getChildFile ("Account B/Music");
    report = DCCIBridgeSetup::installAutomatically (resources, otherMusic, otherMusic.getChildFile ("Ableton/User Library"),
        root.getChildFile ("Account B/Preferences/Ableton"), true);
    check (report.logicReady && report.liveLibraries == 1
        && otherMusic.getChildFile ("Ableton/User Library/Remote Scripts/DCCI_Link/bridge.py").existsAsFile()
        && scripts.getChildFile ("bridge.py").loadFileAsString() == "fixture original",
           "Another account installs independently from the same system-wide resources");

    const auto customPreferences = root.getChildFile ("custom preferences");
    juce::Array<juce::File> configured;
    juce::Array<juce::File> configurationFiles;
    juce::StringArray originalConfiguration;
    int index = 0;
    for (const auto* version : { "Live 10.1.43", "Live 11.3.43", "Live 12.4.3", "Live 13.0b29" })
    {
        const auto custom = root.getChildFile (juce::String::fromUTF8 ("Custom 音乐 & library ") + juce::String (++index));
        custom.createDirectory(); configured.add (custom);
        const auto file = liveConfiguration (customPreferences, version, custom, index % 2 == 0);
        configurationFiles.add (file); originalConfiguration.add (file.loadFileAsString());
    }
    liveConfiguration (customPreferences, "Live 13.0b28", configured.getLast(), true);
    const auto unusedDefault = root.getChildFile ("unused default library");
    report = DCCIBridgeSetup::installAutomatically (resources, {}, unusedDefault, customPreferences, false);
    check (! report.logicReady && report.liveLibraries == 4 && ! unusedDefault.exists(),
           "Live 10-13 beta custom libraries are discovered, deduplicated and preferred over defaults");
    for (const auto& custom : configured)
        check (custom.getChildFile ("Remote Scripts/DCCI_Link/bridge.py").loadFileAsString() == "fixture original",
               "Each configured library receives the bridge");
    for (int i = 0; i < configurationFiles.size(); ++i)
        check (configurationFiles[i].loadFileAsString() == originalConfiguration[i], "Automatic setup never rewrites Live preferences");

    const auto absentPreferences = root.getChildFile ("absent drive preferences");
    const auto absentLibrary = root.getChildFile ("Disconnected external drive/User Library");
    liveConfiguration (absentPreferences, "Live 13.0b29", absentLibrary);
    report = DCCIBridgeSetup::installAutomatically (resources, {}, unusedDefault, absentPreferences, false);
    check (report.liveLibraries == 0 && ! absentLibrary.exists() && ! unusedDefault.exists(),
           "A disconnected custom library is not replaced with an unrelated default or fabricated drive");

    const auto invalidPreferences = root.getChildFile ("invalid preferences");
    const auto invalid = liveConfiguration (invalidPreferences, "Live 13.0b29", configured.getLast());
    for (const auto& contents : { juce::String ("<Ableton><broken>"),
        juce::String ("<Ableton><UserLibrary><LibraryProject/></UserLibrary></Ableton>"),
        juce::String::repeatedString (" ", 2 * 1024 * 1024 + 1) })
    {
        invalid.replaceWithText (contents);
        report = DCCIBridgeSetup::installAutomatically (resources, {}, unusedDefault, invalidPreferences, false);
        check (report.liveLibraries == 0 && ! unusedDefault.exists(), "Invalid or oversized configuration uses manual recovery, never a guessed folder");
    }
}
void sharedCompanionTest()
{
    auto app = DCCIBridgeSetup::sharedLogicServer();
    std::weak_ptr<DCCILogicServer> lifetime = app;
    check (app == DCCIBridgeSetup::sharedLogicServer(), "App and setup share one Logic companion");
    app->setLogicPort (7132);
    {
        auto page = DCCIBridgeSetup::createPageForTesting();
        auto* port = dynamic_cast<juce::TextEditor*> (find (*page, "logicOscInputPort"));
        check (port && port->getText() == "7132", "Reopened setup reflects the app companion's configured port");
    }
    check (! lifetime.expired() && app->getLogicPort() == 7132, "Closing setup retains the app-owned companion");
    app.reset(); check (lifetime.expired(), "Companion is released when its last owner closes");
}
void visualPolishTest()
{
    juce::SharedResourcePointer<DCCIUiPreferences> preferences;
    const auto previous = preferences->theme();
    auto page = DCCIBridgeSetup::createPageForTesting(); page->setSize (760, 850);
    auto* port = dynamic_cast<juce::TextEditor*> (find (*page, "logicOscInputPort"));
    check (port != nullptr, "Logic OSC port field is available in the setup fixture");
    auto signal = std::make_shared<ConsoleState>();
    ChannelMeter meter (true, true); meter.setState (signal); meter.setSize (30, 180);
    for (auto theme : { ConsoleTheme::Mode::dark, ConsoleTheme::Mode::bright, ConsoleTheme::Mode::gold })
    {
        preferences->setTheme (theme == ConsoleTheme::Mode::bright ? ConsoleTheme::Mode::gold : ConsoleTheme::Mode::bright); pump (40);
        port->setText ("7000"); port->setColour (juce::TextEditor::textColourId, juce::Colours::white);
        port->applyColourToAllText (juce::Colours::white);
        preferences->setTheme (theme); pump (50);
        check (port->getText() == "7000" && port->findColour (juce::TextEditor::textColourId) == ConsoleTheme::text()
            && port->findColour (juce::TextEditor::highlightedTextColourId) == ConsoleTheme::text(),
            "Existing and selected OSC port numbers use the current theme without changing the value");
        check (port->findColour (juce::TextEditor::backgroundColourId) == ConsoleTheme::surface()
            && port->getFont().getTypefaceName() == ConsoleTheme::fontFamily(), "Port surface and font match console styling");
        const auto renderMeter = [&]
        {
            juce::Image image (juce::Image::ARGB, 30, 180, true); juce::Graphics g (image); meter.paint (g); return image;
        };
        signal->outputClip[0].store (true); signal->outputClip[1].store (false); const auto left = renderMeter();
        signal->outputClip[0].store (false); signal->outputClip[1].store (true); const auto right = renderMeter();
        signal->outputClip[0].store (true); const auto both = renderMeter();
        int redPixels = 0;
        for (int y = 0; y < 12; ++y) for (int x = 0; x < 30; ++x)
        {
            check (left.getPixelAt (x, y) == right.getPixelAt (x, y) && left.getPixelAt (x, y) == both.getPixelAt (x, y),
                "Stereo clip light is one consistent shape regardless of which channel clips");
            if (left.getPixelAt (x, y) == ConsoleTheme::red()) ++redPixels;
        }
        check (redPixels > 40, "Active clipping remains clearly red");
        for (int x = 0; x < 30; ++x) check (left.getPixelAt (x, 8).getAlpha() == 0, "No clip-light notches extend below its bounds");
        preview (*page, theme == ConsoleTheme::Mode::bright ? "DCC-I-1.0.3-logic-port-bright.png"
            : theme == ConsoleTheme::Mode::gold ? "DCC-I-1.0.3-logic-port-gold.png" : "DCC-I-1.0.3-logic-port-dark.png");
        preview (meter, theme == ConsoleTheme::Mode::bright ? "DCC-I-1.0.3-clip-bright.png"
            : theme == ConsoleTheme::Mode::gold ? "DCC-I-1.0.3-clip-gold.png" : "DCC-I-1.0.3-clip-dark.png");
        const auto now = juce::Time::getCurrentTime();
        juce::MouseEvent event { juce::Desktop::getInstance().getMainMouseSource(), { 5, 5 }, {}, 0, 0, 0, 0, 0,
            &meter, &meter, now, { 5, 5 }, now, 1, false };
        meter.mouseDown (event);
        check (! signal->isClipping (true), "Clicking the polished meter still clears the clip latch");
    }
    preferences->setTheme (previous); pump (40);
}

}
int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("DCCI-NativeBridgeTests", "");
    root.createDirectory(); DCCIFiles::testRoot() = root;
    try
    {
        clientTest (false); clientTest (true); logicServerTest(); setupTest(); automaticSetupTest(); sharedCompanionTest(); visualPolishTest();
        pump (100); root.deleteRecursively();
        std::cout << "Native bridge wire/client/UI, gain, latency, no-dirty feedback, reconnect, Logic UDP, ambiguity, shared companion lifecycle, per-user automatic installation, Live 10-13 beta/custom libraries and teardown checks passed\n";
    }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; root.deleteRecursively(); return 1; }
}
