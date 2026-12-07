#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "../Source/PluginRegistry.h"
#include "ConsoleTestEffect.h"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <thread>
#if JUCE_LINUX
#include <execinfo.h>
#include <csignal>
#include <unistd.h>
#endif

namespace
{
void check (bool ok, const char* why) { if (! ok) throw std::runtime_error (why); }
void pump (int ms = 30) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
struct DoubleEffect final : juce::AudioPluginInstance
{
    DoubleEffect() : AudioPluginInstance (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo(), true).withOutput ("Out", juce::AudioChannelSet::stereo(), true)) {}
    inline static int doubles = 0;
    bool supportsDoublePrecisionProcessing() const override { return true; }
    bool isBusesLayoutSupported (const BusesLayout& b) const override { return b.getMainInputChannelSet() == juce::AudioChannelSet::stereo() && b.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }
    void prepareToPlay (double, int) override {} void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override { b.applyGain (.5f); }
    void processBlock (juce::AudioBuffer<double>& b, juce::MidiBuffer&) override { ++doubles; check (isUsingDoublePrecision(), "native precision not prepared"); b.applyGain (.5); }
    void fillInPluginDescription (juce::PluginDescription& d) const override
    { d.name = "Precision double"; d.pluginFormatName = "PrecisionTest"; d.fileOrIdentifier = "double"; d.uniqueId = 203; }
    const juce::String getName() const override { return "Precision double"; }
    bool acceptsMidi() const override { return false; } bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; } int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {} const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& b) override { b.reset(); } void setStateInformation (const void*, int) override {}
    bool hasEditor() const override { return false; } juce::AudioProcessorEditor* createEditor() override { return nullptr; }
};
struct DoubleFormat final : juce::AudioPluginFormat
{
    juce::String getName() const override { return "PrecisionTest"; }
    void findAllTypesForFile (juce::OwnedArray<juce::PluginDescription>&, const juce::String&) override {}
    bool fileMightContainThisPluginType (const juce::String&) override { return true; }
    juce::String getNameOfPluginFromIdentifier (const juce::String& s) override { return s; }
    bool pluginNeedsRescanning (const juce::PluginDescription&) override { return false; }
    bool doesPluginStillExist (const juce::PluginDescription&) override { return true; }
    bool canScanForPlugins() const override { return false; } bool isTrivialToScan() const override { return true; }
    juce::StringArray searchPathsForPlugins (const juce::FileSearchPath&, bool, bool) override { return {}; }
    juce::FileSearchPath getDefaultLocationsToSearch() override { return {}; }
    bool requiresUnblockedMessageThreadDuringCreation (const juce::PluginDescription&) const override { return false; }
    void createPluginInstance (const juce::PluginDescription&, double, int, PluginCreationCallback cb) override { cb (std::make_unique<DoubleEffect>(), {}); }
};
void load (PluginHost& host, bool useDouble)
{
    juce::PluginDescription d;
    if (useDouble) { DoubleEffect effect; effect.fillInPluginDescription (d); }
    else { ConsoleTestFixture::GainEffect effect; effect.fillInPluginDescription (d); }
    bool done = false, ok = false;
    host.addPluginAsync (d, [&] (bool success, const juce::String& error) { done = true; ok = success; if (! success) std::cerr << error << '\n'; });
    for (int i = 0; i < 100 && ! done; ++i) pump (5);
    check (done && ok, "fixture load");
}
template <typename Sample> void fill (juce::AudioBuffer<Sample>& b)
{
    for (int c = 0; c < b.getNumChannels(); ++c) for (int s = 0; s < b.getNumSamples(); ++s)
        b.setSample (c, s, static_cast<Sample> (std::sin ((s + c * 37) * .0987654321) * .712345678901234));
}
template <typename Sample> void emptyNull()
{
    DCCIAudioProcessor p; p.setProcessingPrecision (std::is_same_v<Sample, double> ? juce::AudioProcessor::doublePrecision : juce::AudioProcessor::singlePrecision);
    p.prepareToPlay (96000, 512); juce::AudioBuffer<Sample> b (2, 512), original (2, 512); juce::MidiBuffer midi;
    for (bool online : {false, true, false})
    {
        p.getConsoleState()->setLoudnessOnline (online);
        for (int block = 0; block < 80; ++block)
        {
            fill (b); original.makeCopyOf (b); p.processBlock (b, midi);
            for (int c = 0; c < 2; ++c) check (std::memcmp (b.getReadPointer (c), original.getReadPointer (c), 512 * sizeof (Sample)) == 0, "empty DCC-I did not null exactly");
        }
    }
    std::cout << sizeof (Sample) * 8 << "-bit empty path: bit-exact with loudness offline/online\n";
}
void hostedPrecision()
{
    DCCIAudioProcessor p; p.setProcessingPrecision (juce::AudioProcessor::doublePrecision);
    p.prepareToPlay (96000, 512); auto& host = p.getPluginHost();
    host.getFormatManager().addFormat (std::make_unique<DoubleFormat>());
    host.getFormatManager().addFormat (std::make_unique<ConsoleTestFixture::Format>());
    load (host, true); juce::AudioBuffer<double> b (2, 512), original (2, 512); juce::MidiBuffer midi;
    fill (b); original.makeCopyOf (b); p.processBlock (b, midi);
    for (int c = 0; c < 2; ++c) for (int i = 0; i < 512; ++i) check (b.getSample (c, i) == original.getSample (c, i) * .5, "64-bit insert narrowed audio");
    check (DoubleEffect::doubles > 0, "native double callback unused");
    load (host, false); fill (b); original.makeCopyOf (b); p.processBlock (b, midi);
    for (int c = 0; c < 2; ++c) for (int i = 0; i < 512; ++i)
        check (b.getSample (c, i) == static_cast<double> (static_cast<float> (original.getSample (c, i) * .5)), "32-bit insert conversion boundary");
    host.addCpuMeterReader (true);
    for (int i = 0; i < 64; ++i) p.processBlock (b, midi);
    check (host.getPluginCpu (host.getPluginId (0)).active, "CPU timing did not activate");
    const auto telemetry = host.createCpuTelemetry(); check (telemetry.getNumChildren() == 2, "CPU telemetry missing insert");
    host.setPluginBypassedById (host.getPluginId (0), true); check (! host.getPluginCpu (host.getPluginId (0)).active, "bypassed CPU not neutral");
    host.setPluginBypassedById (host.getPluginId (0), false);
    const auto benchmark = [&] (bool metering)
    {
        if (! metering) host.addCpuMeterReader (false);
        fill (b); const auto begin = std::chrono::steady_clock::now();
        for (int i = 0; i < 12000; ++i) { for (int c = 0; c < b.getNumChannels(); ++c) b.copyFrom (c, 0, original, c, 0, b.getNumSamples()); p.processBlock (b, midi); }
        const auto elapsed = std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - begin).count() / 12000;
        if (! metering) host.addCpuMeterReader (true);
        return elapsed;
    };
    std::array<double, 5> off {}, on {};
    for (int i = 0; i < 5; ++i) { off[i] = benchmark (false); on[i] = benchmark (true); }
    std::sort (off.begin(), off.end()); std::sort (on.begin(), on.end());
    std::cout << "Two-insert callback median: CPU bars off " << off[2] << " us, on " << on[2] << " us, delta " << on[2] - off[2] << " us\n";
    host.addCpuMeterReader (false);
    host.clearPlugins(); load (host, true);
    auto buses = p.getBusesLayout(); buses.inputBuses.set (0, juce::AudioChannelSet::create5point1()); buses.outputBuses.set (0, juce::AudioChannelSet::create5point1());
    check (p.setBusesLayout (buses), "surround layout"); p.prepareToPlay (96000, 512);
    b.setSize (6, 512); original.setSize (6, 512); fill (b); original.makeCopyOf (b); p.processBlock (b, midi);
    for (int c = 0; c < 6; ++c) for (int i = 0; i < 512; ++i) check (b.getSample (c, i) == original.getSample (c, i) * .5, "64-bit replicated lane narrowed audio");
    LatencyDelay delay (6, 17); fill (b); original.makeCopyOf (b); delay.process (b);
    for (int c = 0; c < 6; ++c) for (int i = 17; i < 512; ++i) check (b.getSample (c, i) == original.getSample (c, i - 17), "latency history narrowed doubles");
}
void cpuScale()
{
    DCCIAudioProcessor p; p.prepareToPlay (48000, 512); auto& host = p.getPluginHost();
    host.getFormatManager().addFormat (std::make_unique<ConsoleTestFixture::Format>());
    for (int i = 0; i < 32; ++i) load (host, false);
    juce::AudioBuffer<float> b (2, 512); fill (b); juce::MidiBuffer events;
    const auto measure = [&]
    {
        const auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < 20000; ++i) p.processBlock (b, events);
        return std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - start).count() / 20000;
    };
    std::array<double, 5> off {}, on {};
    for (int i = 0; i < 5; ++i) { off[i] = measure(); host.addCpuMeterReader (true); on[i] = measure(); host.addCpuMeterReader (false); }
    std::sort (off.begin(), off.end()); std::sort (on.begin(), on.end());
    std::cout << "32-insert CPU bars: off " << off[2] << " us, on " << on[2] << " us, delta " << on[2] - off[2]
              << " us (" << (on[2] - off[2]) / (512.0 / 48000.0 * 1e6) * 100 << "% of a block)\n";
}
juce::Component* find (juce::Component& root, const juce::String& id)
{
    if (root.getComponentID() == id) return &root;
    for (auto* child : root.getChildren()) if (auto* found = find (*child, id)) return found;
    return nullptr;
}
int pixelsMatching (const juce::Image& image, juce::Colour colour)
{
    int count = 0;
    for (int y = 0; y < image.getHeight(); ++y) for (int x = 0; x < image.getWidth(); ++x)
    {
        const auto pixel = image.getPixelAt (x, y);
        if (std::abs (pixel.getRed() - colour.getRed()) < 8 && std::abs (pixel.getGreen() - colour.getGreen()) < 8
            && std::abs (pixel.getBlue() - colour.getBlue()) < 8) ++count;
    }
    return count;
}
void windowLifecycle()
{
    DCCIAudioProcessor p; p.prepareToPlay (48000, 512);
    auto& host = p.getPluginHost(); host.getFormatManager().addFormat (std::make_unique<ConsoleTestFixture::Format>());
    load (host, false); load (host, false); host.setChainLayout (0);
    std::cerr << "Constructing main editor\n"; DCCIAudioProcessorEditor editor (p); std::cerr << "Adding main desktop peer\n"; editor.addToDesktop (0); editor.setVisible (true); pump (80);
    check (host.isCpuMeterRequested() == editor.isShowing(), "visible CPU reader state");
    editor.setVisible (false); pump (90); check (! host.isCpuMeterRequested(), "hidden editor retained CPU measurement");
    editor.setVisible (true); pump (90); check (host.isCpuMeterRequested() == editor.isShowing(), "reopened CPU reader state");
    const auto first = host.getPluginId (0), second = host.getPluginId (1);
    auto* fold = find (editor, "effectFold-" + juce::String (first)); check (fold != nullptr, "fold control missing");
    const int width = fold->getParentComponent()->getWidth();
    const int editors = ConsoleTestFixture::GainEffect::editorsCreated.load();
    host.setAllPluginsFolded (true); pump(); check (host.isPluginFolded (first) && host.isPluginFolded (second), "Fold all");
    check (fold->getParentComponent()->getHeight() == 78 && fold->getParentComponent()->getWidth() == width, "fold changed width or failed to compact");
    host.setPluginFolded (first, false); pump(); check (! host.isPluginFolded (first) && host.isPluginFolded (second), "individual unfold after Fold all");
    host.setAllPluginsFolded (false); pump(); check (! host.isPluginFolded (first) && ! host.isPluginFolded (second), "Unfold all from mixed state");
    host.setPluginFolded (first, true); host.setAllPluginsFolded (true); pump(); check (host.isPluginFolded (first) && host.isPluginFolded (second), "Fold all from mixed state");
    auto* name = find (editor, "effectDragHandle-" + juce::String (first));
    auto* cpu = find (editor, "pluginCpu-" + juce::String (first));
    check (name && cpu && ! static_cast<bool> (name->getProperties()["DCCIVerticalHeader"]), "stacked header was rotated");
    host.setChainLayout (1); pump();
    check (fold->getParentComponent()->getWidth() == 56 && fold->getParentComponent()->getHeight() > 78,
           "side-by-side fold did not become a narrow full-height strip");
    juce::Viewport* foldedViewport = nullptr;
    for (auto* ancestor = fold->getParentComponent()->getParentComponent(); ancestor; ancestor = ancestor->getParentComponent())
        if (auto* viewport = dynamic_cast<juce::Viewport*> (ancestor)) { foldedViewport = viewport; break; }
    check (foldedViewport && fold->getParentComponent()->getBottom() <= foldedViewport->getViewArea().getBottom(),
           "folded name/CPU strip extends below its visible pane");
    check (static_cast<bool> (name->getProperties()["DCCIVerticalHeader"])
           && static_cast<bool> (cpu->getProperties()["DCCIVerticalMeter"]) && cpu->getHeight() > cpu->getWidth(),
           "folded title/CPU bar orientation incorrect");
    if (const auto* target = std::getenv ("DCCI_TEST_PREVIEW_DIR"))
    {
        juce::SharedResourcePointer<DCCIUiPreferences> preferences;
        preferences->setHorizontal (true);
        for (auto mode : { ConsoleTheme::Mode::dark, ConsoleTheme::Mode::bright, ConsoleTheme::Mode::gold })
        {
            preferences->setTheme (mode); pump (80);
            juce::PNGImageFormat png; const juce::File folder (target); folder.createDirectory();
            const auto label = mode == ConsoleTheme::Mode::dark ? "dark" : mode == ConsoleTheme::Mode::bright ? "bright" : "gold";
            if (auto output = folder.getChildFile (juce::String ("DCC-I-2.0.3-horizontal-folded-") + label + ".png").createOutputStream())
                png.writeImageToStream (editor.createComponentSnapshot (editor.getLocalBounds(), true, 1), *output);
        }
        preferences->setHorizontal (false); pump();
    }
    host.setPluginFolded (first, false); pump();
    check (fold->getParentComponent()->getWidth() >= 620 && ! static_cast<bool> (name->getProperties()["DCCIVerticalHeader"])
           && host.isPluginFolded (second), "individual horizontal unfold after Fold all");
    if (const auto* target = std::getenv ("DCCI_TEST_PREVIEW_DIR"))
    {
        juce::SharedResourcePointer<DCCIUiPreferences> preferences; preferences->setTheme (ConsoleTheme::Mode::dark); pump (80);
        juce::PNGImageFormat png; const juce::File folder (target);
        if (auto output = folder.getChildFile ("DCC-I-2.0.3-horizontal-mixed.png").createOutputStream())
            png.writeImageToStream (editor.createComponentSnapshot (editor.getLocalBounds(), true, 1), *output);
    }
    host.setAllPluginsFolded (false); pump();
    check (! host.isPluginFolded (first) && ! host.isPluginFolded (second), "horizontal Unfold all from mixed state");
    host.setPluginFolded (first, true); host.setAllPluginsFolded (true); pump();
    check (host.isPluginFolded (first) && host.isPluginFolded (second), "horizontal Fold all from mixed state");
    host.setAllPluginsFolded (true); pump(); host.setChainLayout (0); pump();
    check (fold->getParentComponent()->getHeight() == 78 && fold->getParentComponent()->getWidth() == width
           && ! static_cast<bool> (name->getProperties()["DCCIVerticalHeader"]), "layout change lost stacked fold geometry");
    {
        juce::SharedResourcePointer<DCCIUiPreferences> preferences;
        host.setChainLayout (-1); preferences->setHorizontal (true); pump();
        check (fold->getParentComponent()->getWidth() == 56 && static_cast<bool> (name->getProperties()["DCCIVerticalHeader"]), "global layout did not rotate folded header");
        preferences->setHorizontal (false); pump();
        check (fold->getParentComponent()->getHeight() == 78 && ! static_cast<bool> (name->getProperties()["DCCIVerticalHeader"]), "global stacked fold not restored");
        host.setChainLayout (0);
    }
    std::atomic<bool> running { true }; std::atomic<int> blocks { 0 };
    const int callsBefore = ConsoleTestFixture::GainEffect::processCalls.load();
    std::thread audio ([&] { juce::AudioBuffer<float> b (2, 128); juce::MidiBuffer events; fill (b); while (running.load()) { p.processBlock (b, events); ++blocks; } });
    for (int i = 0; i < 60; ++i) { host.setChainLayout (i % 2); host.setPluginFolded (first, i % 2 != 0); host.setPluginFolded (second, i % 3 != 0); editor.setSize (1120 + (i % 7) * 30, 760 + (i % 5) * 20); pump (2); }
    running.store (false); audio.join();
    check (ConsoleTestFixture::GainEffect::processCalls.load() - callsBefore == blocks.load() * 2, "fold/resize stalled native audio processing");
    check (ConsoleTestFixture::GainEffect::editorsCreated.load() == editors, "fold recreated native editors");
    host.setAllPluginsFolded (false); host.setChainLayout (0); pump();
    std::cout << "Fold/unfold mixed states and resize stress: " << blocks.load() << " blocks, no skipped native calls or recreated editors\n";
    auto* meterButton = dynamic_cast<juce::TextButton*> (find (editor, "loudnessPower"));
    check (meterButton && ! find (editor, "loudnessShow"), "loudness must have exactly one activation control");
    check (! meterButton->getToggleState() && meterButton->getButtonText() == "Loudness Meter Off", "initial loudness toggle state");
    meterButton->onClick(); pump();
    DCCILoudnessWindow* ownedMeter = nullptr;
    for (int i = 0; i < juce::Desktop::getInstance().getNumComponents(); ++i)
        if (auto* candidate = dynamic_cast<DCCILoudnessWindow*> (juce::Desktop::getInstance().getComponent (i))) ownedMeter = candidate;
    check (ownedMeter && ownedMeter->isVisible() && ownedMeter->isAlwaysOnTop() && p.getConsoleState()->loudness.isOnline()
           && meterButton->getToggleState() && meterButton->getButtonText() == "Loudness Meter On", "single-click meter activation");
    {
        juce::SharedResourcePointer<DCCIUiPreferences> preferences;
        for (auto mode : { ConsoleTheme::Mode::dark, ConsoleTheme::Mode::bright, ConsoleTheme::Mode::gold })
        {
            preferences->setTheme (mode); pump (80);
            const auto image = meterButton->createComponentSnapshot (meterButton->getLocalBounds());
            check (pixelsMatching (image, ConsoleTheme::accent()) > 500, "active meter button lacks themed fill");
            if (mode == ConsoleTheme::Mode::gold) check (pixelsMatching (image, juce::Colour (0xff21b5ef)) == 0, "blue meter glow leaked into Gold skin");
            if (const auto* target = std::getenv ("DCCI_TEST_PREVIEW_DIR"))
            {
                juce::PNGImageFormat png; const juce::File folder (target);
                const auto label = mode == ConsoleTheme::Mode::dark ? "dark" : mode == ConsoleTheme::Mode::bright ? "bright" : "gold";
                if (auto output = folder.getChildFile (juce::String ("DCC-I-2.0.3-meter-on-") + label + ".png").createOutputStream())
                    png.writeImageToStream (editor.createComponentSnapshot (editor.getLocalBounds(), true, 1), *output);
            }
        }
        for (int language = 0; language < DCCILocalisation::languageCount; ++language)
        {
            preferences->setLanguage (language); pump();
            check (meterButton->getButtonText() == DCCILocalisation::text ("Loudness Meter On"), "meter label language refresh");
        }
        preferences->setLanguage (0); preferences->setTheme (ConsoleTheme::Mode::dark); pump();
    }
    ownedMeter->setTopLeftPosition (71, 83); ownedMeter->setAlwaysOnTop (false);
    meterButton->onClick();
    check (! ownedMeter->isVisible() && ! p.getConsoleState()->loudness.isOnline() && ! meterButton->getToggleState(), "one-click Off failed while meter was behind");
    meterButton->onClick(); pump();
    check (ownedMeter->isAlwaysOnTop() && ownedMeter->getPosition() == juce::Point<int> (71, 83), "single-button reopening lost foreground/position");
    ownedMeter->closeButtonPressed(); pump (220);
    check (! meterButton->getToggleState() && meterButton->getButtonText() == "Loudness Meter Off", "closing meter did not update its sole activation button");
    std::cerr << "Constructing meter window\n";
    DCCILoudnessWindow window (p.getConsoleState(), editor, "Meter test");
    check (! p.getConsoleState()->loudness.isOnline(), "new window starts online");
    std::cerr << "Presenting meter\n"; window.present(); pump(); check (window.isVisible() && p.getConsoleState()->loudness.isOnline() && window.isAlwaysOnTop(), "initial presentation");
    window.setTopLeftPosition (71, 83); window.setAlwaysOnTop (false); window.offline();
    check (! window.isVisible() && ! p.getConsoleState()->loudness.isOnline(), "offline did not hide/stop");
    window.present(); pump(); check (window.isAlwaysOnTop() && window.getPosition() == juce::Point<int> (71, 83), "reopening did not restore foreground/position");
    if (const auto* target = std::getenv ("DCCI_TEST_PREVIEW_DIR"))
    {
        const juce::File folder (target); folder.createDirectory();
        juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer midi; fill (b);
        for (int i = 0; i < 500; ++i) p.processBlock (b, midi);
        pump (220);
        juce::PNGImageFormat png;
        if (auto output = folder.getChildFile ("DCC-I-2.0.3-loudness.png").createOutputStream()) png.writeImageToStream (window.createComponentSnapshot (window.getLocalBounds(), true, 2), *output);
        if (auto output = folder.getChildFile ("DCC-I-2.0.3-console.png").createOutputStream()) png.writeImageToStream (editor.createComponentSnapshot (editor.getLocalBounds(), true, 1), *output);
    }
    window.closeButtonPressed(); check (! window.isVisible() && ! p.getConsoleState()->loudness.isOnline(), "close did not go offline");
}
void panAccent()
{
    juce::Image board (juce::Image::RGB, 960, 230, true); juce::Graphics gallery (board); int column = 0;
    for (auto mode : { ConsoleTheme::Mode::dark, ConsoleTheme::Mode::bright, ConsoleTheme::Mode::gold })
    {
        ConsoleTheme::setMode (mode); DCCILookAndFeel look; juce::Slider pan; pan.setComponentID ("pan");
        const int left = column++ * 320; gallery.setColour (ConsoleTheme::background()); gallery.fillRect (left, 0, 320, 230);
        gallery.setColour (ConsoleTheme::text()); gallery.setFont (ConsoleTheme::font (17));
        gallery.drawText (mode == ConsoleTheme::Mode::dark ? "Dark" : mode == ConsoleTheme::Mode::bright ? "Bright" : "Gold", left + 20, 12, 280, 28, juce::Justification::centredLeft);
        int example = 0;
        for (float position : { .2f, .5f, .8f })
        {
            juce::Image image (juce::Image::RGB, 80, 80, true); juce::Graphics g (image); g.fillAll (ConsoleTheme::background());
            look.drawRotarySlider (g, 0, 0, 80, 80, position, juce::MathConstants<float>::pi * 1.2f, juce::MathConstants<float>::pi * 2.8f, pan);
            check (pixelsMatching (image, ConsoleTheme::accent()) > (position > .4f && position < .6f ? 0 : 30), "pan path lacks active themed arc");
            if (mode == ConsoleTheme::Mode::gold) check (pixelsMatching (image, juce::Colour (0xff21b5ef)) == 0, "blue pan glow leaked into Gold skin");
            const int x = left + 16 + example * 100; gallery.drawImageAt (image, x, 70);
            gallery.setColour (ConsoleTheme::secondary()); gallery.setFont (ConsoleTheme::font (11));
            gallery.drawText (example == 0 ? "LEFT" : example == 1 ? "CENTRE" : "RIGHT", x, 158, 80, 22, juce::Justification::centred); ++example;
        }
    }
    if (const auto* target = std::getenv ("DCCI_TEST_PREVIEW_DIR"))
    {
        juce::PNGImageFormat png; const juce::File folder (target);
        if (auto output = folder.getChildFile ("DCC-I-2.0.3-pan-accents.png").createOutputStream()) png.writeImageToStream (board, *output);
    }
    ConsoleTheme::setMode (ConsoleTheme::Mode::dark);
}
}
int main()
{
   #if JUCE_LINUX
    std::signal (SIGSEGV, [] (int) { void* frames[80]; const auto count = ::backtrace (frames, 80); ::backtrace_symbols_fd (frames, count, 2); ::_exit (139); });
   #endif
    std::cout.setf (std::ios::unitbuf); std::cerr << "Precision tests starting\n";
    juce::ScopedJuceInitialiser_GUI gui;
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("DCCI-ui-203", "");
    root.createDirectory(); DCCIFiles::testRoot() = root;
   #if JUCE_WINDOWS
    _putenv_s ("DCCI_TEST_ROOT", root.getFullPathName().toRawUTF8());
   #else
    setenv ("DCCI_TEST_ROOT", root.getFullPathName().toRawUTF8(), 1);
   #endif
    const auto cleanup = juce::ScopeGuard ([root] { root.deleteRecursively(); });
    try { std::cerr << "Float null\n"; emptyNull<float>(); std::cerr << "Double null\n"; emptyNull<double>(); std::cerr << "Hosted precision\n"; hostedPrecision(); cpuScale(); std::cerr << "Window lifecycle\n"; windowLifecycle(); panAccent(); std::cout << "Precision, metering, replicas, latency, folded strips, themed pan and single-button meter lifecycle passed\n"; return 0; }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
