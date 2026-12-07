#include "BridgeSetup.h"
#include "LogicServer.h"
#include "../DCCILookAndFeel.h"
#include "../UiPreferences.h"
#include "../ConsoleTheme.h"
#include "../StandaloneServices.h"
#include "../Localisation.h"
#include "../PluginRegistry.h"
#include <algorithm>

using DCCILocalisation::text;

namespace DCCIBridgeSetup
{
juce::File resources()
{
    const auto executable = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
   #if JUCE_MAC
    return executable.getParentDirectory().getSiblingFile ("Resources").getChildFile ("DCCIBridges");
   #else
    return executable.getSiblingFile ("DCCIBridges");
   #endif
}
namespace
{
juce::String automaticStatus;
int savedLogicPort()
{
    if (const auto xml = juce::parseXML (DCCIFiles::supportDirectory().getChildFile ("logic-link-settings.xml")))
    {
        const int port = xml->getIntAttribute ("inputPort", 7000);
        if (port > 0 && port <= 65535) return port;
    }
    return 7000;
}
void saveLogicPort (int port)
{
    juce::XmlElement xml ("DCCI_LOGIC_LINK"); xml.setAttribute ("inputPort", port);
    const auto file = DCCIFiles::supportDirectory().getChildFile ("logic-link-settings.xml");
    file.getParentDirectory().createDirectory(); file.replaceWithText (xml.toString());
}
bool copyOwnedFile (const juce::File& source, const juce::File& destination, bool* changed = nullptr)
{
    if (! source.existsAsFile() || destination.isSymbolicLink() || destination.getParentDirectory().isSymbolicLink()
        || ! destination.getParentDirectory().createDirectory()) return false;
    if (destination.existsAsFile())
    {
        if (source.hasIdenticalContentTo (destination)) return true;
        const auto backup = destination.getSiblingFile (destination.getFileName() + ".previous").getNonexistentSibling (true);
        if (! destination.copyFileTo (backup)) return false;
    }
    juce::TemporaryFile replacement (destination);
    const bool copied = source.copyFileTo (replacement.getFile()) && replacement.overwriteTargetFileWithTemporary();
    if (copied && changed) *changed = true;
    return copied;
}

void findUserLibraries (const juce::XmlElement& xml, juce::Array<juce::File>& paths, bool& configured, bool inUserLibrary = false)
{
    const bool inside = inUserLibrary || xml.hasTagName ("UserLibrary");
    // An unreadable custom location must not redirect installation into an
    // unrelated default library, including when its external drive is absent.
    if (xml.hasTagName ("UserLibrary")) configured = true;
    if (inside && xml.hasTagName ("LibraryProject"))
    {
        const auto* root = xml.getChildByName ("ProjectPath"); const auto* leaf = xml.getChildByName ("ProjectName");
        if (root && leaf)
        {
            const auto path = root->getStringAttribute ("Value"), name = leaf->getStringAttribute ("Value");
            if (juce::File::isAbsolutePath (path) && name.isNotEmpty() && name != "." && name != ".."
                && ! name.containsAnyOf ("/\\") && ! path.contains ("%%") && ! path.contains ("${"))
            {
                configured = true; const auto library = juce::File (path).getChildFile (name);
                if (library.isDirectory()) paths.addIfNotAlreadyThere (library);
            }
        }
    }
    for (auto* child : xml.getChildIterator()) findUserLibraries (*child, paths, configured, inside);
}
}

std::shared_ptr<DCCILogicServer> sharedLogicServer()
{
    // The app and its setup page share one owner; closing the page must not
    // disconnect Logic while the app is still being used as its companion.
    static std::weak_ptr<DCCILogicServer> existing;
    auto server = existing.lock();
    if (! server) { server = std::make_shared<DCCILogicServer>(); server->setLogicPort (savedLogicPort()); existing = server; }
    return server;
}

AutomaticInstallResult installAutomatically (const juce::File& source, const juce::File& music,
    const juce::File& defaultLibrary, const juce::File& preferences, bool includeLogic)
{
    AutomaticInstallResult result; juce::StringArray messages;
    if (includeLogic)
    {
        const auto message = installLogic (source, music); result.logicReady = message.startsWith ("Logic profile installed");
        messages.add (result.logicReady ? "Logic profile installed automatically." : message);
    }
    juce::Array<juce::File> libraries; bool configured = false, invalidConfig = false;
    auto versions = preferences.findChildFiles (juce::File::findDirectories, false, "Live *");
    std::sort (versions.begin(), versions.end(), [] (const juce::File& a, const juce::File& b) { return a.getLastModificationTime() > b.getLastModificationTime(); });
    const int limit = juce::jmin (32, versions.size());
    for (int i = 0; i < limit; ++i)
    {
        const auto version = versions[i].getFileName().fromFirstOccurrenceOf ("Live ", false, false);
        if (! version.startsWith ("10.") && ! version.startsWith ("11.")
            && ! version.startsWith ("12.") && ! version.startsWith ("13.")) continue;
        // Both placements exist in Live installations; Windows commonly uses
        // the additional Preferences directory beneath its version folder.
        for (const auto* name : { "Library.cfg", "Preferences/Library.cfg" })
        {
            const auto file = versions[i].getChildFile (name); if (! file.existsAsFile()) continue;
            if (file.getSize() > 2 * 1024 * 1024) { invalidConfig = true; continue; }
            const auto xml = juce::parseXML (file);
            if (! xml) { invalidConfig = true; continue; }
            findUserLibraries (*xml, libraries, configured);
        }
    }
    if (! configured && ! invalidConfig && defaultLibrary.createDirectory()) libraries.addIfNotAlreadyThere (defaultLibrary);
    for (const auto& library : libraries)
        if (installLive (source, library).startsWith ("Live bridge installed")) ++result.liveLibraries;
        else { messages.add ("Could not install the Live bridge."); messages.add (library.getFullPathName()); }
    if (result.liveLibraries > 0) messages.add ("Live bridge installed automatically. Select DCCI_Link once in Live's Control Surface settings; Input and Output: None.");
    else messages.add ("Live User Library could not be reached. Connect its drive and restart DCC-I, or choose it with Install Live bridge.");
    result.status = messages.joinIntoString ("\n"); return result;
}

AutomaticInstallResult installForCurrentUser()
{
    // Called at standalone startup, before audio-device/hosted-effect setup.
    // No account-wide scan, login service or DAW preference writes are needed.
   #if JUCE_MAC
    const auto music = juce::File::getSpecialLocation (juce::File::userMusicDirectory);
    auto result = installAutomatically (resources(), music, music.getChildFile ("Ableton/User Library"),
        juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("Library/Preferences/Ableton"), true);
   #elif JUCE_WINDOWS
    const auto documents = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    auto result = installAutomatically (resources(), {}, documents.getChildFile ("Ableton/User Library"),
        juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Ableton"), false);
   #else
    AutomaticInstallResult result;
   #endif
    automaticStatus = result.status; return result;
}

bool logicIsInstalled()
{
   #if JUCE_MAC
    const auto home = juce::File::getSpecialLocation (juce::File::userHomeDirectory);
    for (const auto& directory : { juce::File ("/Applications"), home.getChildFile ("Applications") })
        for (const auto* name : { "Logic Pro.app", "Logic Pro Trial.app" }) if (directory.getChildFile (name).isDirectory()) return true;
    return home.getChildFile ("Library/Preferences/com.apple.logic10.plist").existsAsFile();
   #else
    return false;
   #endif
}
juce::String installLogic (const juce::File& source, const juce::File& music)
{
    const auto target = music.getChildFile ("Audio Music Apps/MIDI Device Profiles/Poise Audio/DCC-I Logic Link.device/config.lua");
    if (! copyOwnedFile (source.getChildFile ("LogicPro/DCC-I Logic Link.device/config.lua"), target))
        return "Could not install the Logic profile.";
    return "Logic profile installed. Restart Logic Pro, enable Automatic Installation, and accept the DCC-I control surface.";
}
juce::String installLive (const juce::File& source, const juce::File& userLibrary)
{
    if (! userLibrary.isDirectory()) return "Choose the User Library shown in Live's Library preferences.";
    const auto target = userLibrary.getFileName() == "MIDI Remote Scripts" || userLibrary.getFileName() == "Remote Scripts"
        ? userLibrary.getChildFile ("DCCI_Link") : userLibrary.getChildFile ("Remote Scripts/DCCI_Link");
    bool changed = false;
    for (const auto* name : { "__init__.py", "surface.py", "bridge.py" })
        if (! copyOwnedFile (source.getChildFile ("AbletonLive/DCCI_Link").getChildFile (name), target.getChildFile (name), &changed))
            return "Could not install the Live bridge.";
    if (changed)
    {
        // Only invalidate this adapter's caches when its source changes.
        // An ordinary app launch leaves Live's existing files untouched.
        for (const auto& cache : target.findChildFiles (juce::File::findFiles, false, "*.pyc")) cache.deleteFile();
        target.getChildFile ("__pycache__").deleteRecursively();
    }
    return "Live bridge installed. Restart Live, select DCCI_Link as a Control Surface, and leave Input and Output set to None.";
}
juce::String openCompanion()
{
    if (StandaloneServices::dawLinks) { StandaloneServices::dawLinks(); return {}; }
   #if JUCE_MAC
    const juce::File application ("/Applications/DCC-I.app");
   #elif JUCE_WINDOWS
    const auto path = juce::WindowsRegistry::getValue ("HKEY_LOCAL_MACHINE\\Software\\Poise Audio\\DCC-I\\InstallDir");
    const auto application = juce::File::isAbsolutePath (path) ? juce::File (path).getChildFile ("DCC-I.exe")
        : juce::File::getSpecialLocation (juce::File::globalApplicationsDirectory).getChildFile ("Poise Audio/DCC-I/DCC-I.exe");
   #else
    const juce::File application;
   #endif
    if (application.exists() && application.startAsProcess ("--daw-links")) return {};
    return "Install the rebuilt DCC-I application before opening DAW Links.";
}

namespace
{
class Page final : public juce::Component, private juce::Timer, private juce::ChangeListener
{
public:
    Page()
    {
        setLookAndFeel (&fonts); setOpaque (true);
        heading.setText ("DAW Links", juce::dontSendNotification);
        heading.setFont (ConsoleTheme::font (24));
        liveTitle.setText ("Ableton Live", juce::dontSendNotification);
        liveDescription.setText ("Bridge files install when DCC-I starts. Select DCCI_Link once as a Control Surface in Live; Input and Output: None. Live works without the standalone app.", juce::dontSendNotification);
        for (auto* label : { &liveTitle, &logicTitle }) label->setFont (ConsoleTheme::font (17).withStyle ("Bold"));
        for (auto* label : { &liveDescription, &logicDescription, &result, &connection })
        { label->setFont (ConsoleTheme::font (13)); label->setJustificationType (juce::Justification::topLeft); }
        for (auto* c : std::initializer_list<juce::Component*> { &heading, &liveTitle, &liveDescription, &install, &result }) addAndMakeVisible (c);
        install.setComponentID ("installLiveBridge");
        install.onClick = [this]
        {
           #if JUCE_MAC
            const auto library = juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Ableton/User Library");
           #else
            const auto library = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Ableton/User Library");
           #endif
            chooser = std::make_unique<juce::FileChooser> (text ("Choose Live User Library"), library, juce::String {}, true);
            juce::Component::SafePointer<Page> safe (this);
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                [safe] (const juce::FileChooser& selected)
                { if (safe && selected.getResult().isDirectory()) safe->showResult (installLive (resources(), selected.getResult())); });
        };
       #if JUCE_MAC || DCCI_TEST_FILES
        logicTitle.setText ("Logic Pro", juce::dontSendNotification);
        portLabel.setText ("Logic OSC input port", juce::dontSendNotification);
        port.setComponentID ("logicOscInputPort");
        port.setText (juce::String (server->getLogicPort())); port.setInputRestrictions (5, "0123456789");
        addAndMakeVisible (portLabel); addAndMakeVisible (port);
        logicDescription.setText ("Keep the DCC-I app running for Logic Link. Use unique track names, one open Logic project and a separate DCC-I control-surface group. The first 256 mixer strips are available.", juce::dontSendNotification);
        for (auto* c : std::initializer_list<juce::Component*> { &logicTitle, &logicDescription, &start, &refresh, &stop, &connection }) addAndMakeVisible (c);
        start.setComponentID ("startLogicBridge"); refresh.setComponentID ("refreshLogicBridge"); stop.setComponentID ("stopLogicBridge");
        start.onClick = [this]
        {
            const auto inputPort = port.getText().getIntValue();
            if (inputPort < 1 || inputPort > 65535) { showResult ("Enter a Logic OSC input port from 1 to 65535."); return; }
            const auto message = installLogic (resources(), juce::File::getSpecialLocation (juce::File::userMusicDirectory));
            showResult (message);
            if (message.startsWith ("Logic profile installed"))
            { saveLogicPort (inputPort); server->setLogicPort (inputPort); server->start(); }
            timerCallback();
        };
        refresh.onClick = [this] { server->refresh(); };
        stop.onClick = [this] { server->stop(); timerCallback(); };
       #endif
        for (auto* c : { &result, &connection }) c->getProperties().set ("DCCIKeepText", true);
        lastResult = automaticStatus;
        preferences->addChangeListener (this); changeListenerCallback (nullptr); startTimer (250);
    }
    ~Page() override
    {
        stopTimer(); chooser.reset(); preferences->removeChangeListener (this); setLookAndFeel (nullptr);
    }
    void paint (juce::Graphics& g) override { g.fillAll (ConsoleTheme::background()); }
    void resized() override
    {
        auto area = getLocalBounds().reduced (28);
        heading.setBounds (area.removeFromTop (44)); area.removeFromTop (20);
        liveTitle.setBounds (area.removeFromTop (30));
        liveDescription.setBounds (area.removeFromTop (100)); area.removeFromTop (12);
        install.setBounds (area.removeFromTop (40)); area.removeFromTop (28);
       #if JUCE_MAC || DCCI_TEST_FILES
        logicTitle.setBounds (area.removeFromTop (30));
        logicDescription.setBounds (area.removeFromTop (100)); area.removeFromTop (12);
        auto portRow = area.removeFromTop (32);
        portLabel.setBounds (portRow.removeFromLeft (250)); port.setBounds (portRow.removeFromLeft (110));
        area.removeFromTop (12);
        auto controls = area.removeFromTop (40);
        const int third = (controls.getWidth() - 16) / 3;
        start.setBounds (controls.removeFromLeft (third)); controls.removeFromLeft (8);
        refresh.setBounds (controls.removeFromLeft (third)); controls.removeFromLeft (8); stop.setBounds (controls);
        area.removeFromTop (12); connection.setBounds (area.removeFromTop (70));
       #endif
        area.removeFromTop (12); result.setBounds (area.removeFromTop (110));
    }
private:
    void showResult (const juce::String& value)
    {
        lastResult = value; auto lines = juce::StringArray::fromLines (value);
        for (auto& line : lines) line = text (line);
        result.setText (lines.joinIntoString ("\n"), juce::dontSendNotification);
    }
    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        fonts.refreshColours(); sendLookAndFeelChange();
        // TextEditor caches the colour of inserted text runs. Updating its
        // parent LookAndFeel alone cannot recolour an existing port number.
        port.setColour (juce::TextEditor::textColourId, ConsoleTheme::text());
        port.setColour (juce::TextEditor::highlightedTextColourId, ConsoleTheme::text());
        port.setColour (juce::TextEditor::highlightColourId, ConsoleTheme::selection());
        port.setColour (juce::TextEditor::backgroundColourId, ConsoleTheme::surface());
        port.setColour (juce::TextEditor::outlineColourId, ConsoleTheme::border());
        port.setColour (juce::TextEditor::focusedOutlineColourId, ConsoleTheme::accent());
        port.setColour (juce::CaretComponent::caretColourId, ConsoleTheme::text());
        port.setFont (ConsoleTheme::font (14));
        port.applyColourToAllText (ConsoleTheme::text());
        DCCILocalisation::bindStaticText (*this);
        showResult (lastResult); timerCallback(); repaint();
    }
    void timerCallback() override
    {
        connection.setText (server->status(), juce::dontSendNotification);
        refresh.setEnabled (server->boundPort() > 0); stop.setEnabled (server->boundPort() > 0);
    }
    DCCILookAndFeel fonts;
    juce::SharedResourcePointer<DCCIUiPreferences> preferences;
    juce::TextEditor port;
    juce::Label portLabel;
    juce::Label heading, liveTitle, liveDescription, logicTitle, logicDescription, result, connection;
    juce::TextButton install { "Install Live bridge..." }, start { "Set up Logic Link" }, refresh { "Refresh" }, stop { "Stop" };
    std::shared_ptr<DCCILogicServer> server { sharedLogicServer() };
    juce::String lastResult;
    std::unique_ptr<juce::FileChooser> chooser;
};
#if JUCE_MAC || DCCI_TEST_FILES
constexpr int setupHeight = 850;
#else
constexpr int setupHeight = 520;
#endif
class ScrollPage final : public juce::Component
{
public:
    ScrollPage() { addAndMakeVisible (viewport); viewport.setViewedComponent (new Page(), true); }
    void resized() override
    {
        viewport.setBounds (getLocalBounds());
        viewport.getViewedComponent()->setSize (juce::jmax (580, getWidth() - viewport.getScrollBarThickness()),
                                               setupHeight);
    }
private:
    juce::Viewport viewport;
};
class Window final : public juce::DocumentWindow
{
public:
    explicit Window (std::function<void()> closing)
        : juce::DocumentWindow ("DCC-I / " + text ("DAW Links"), ConsoleTheme::background(), juce::DocumentWindow::closeButton), close (std::move (closing))
    {
        setUsingNativeTitleBar (true); setResizable (true, false);
        setResizeLimits (400, 300, 1600, 1400);
        setContentOwned (new ScrollPage(), false);
        const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
        const auto area = display != nullptr ? display->userBounds.toNearestInt() : juce::Rectangle<int> (0, 0, 1024, 768);
        centreWithSize (juce::jmin (760, area.getWidth()), juce::jmin (setupHeight, area.getHeight() - 50));
        setVisible (true);
    }
    void closeButtonPressed() override { if (close) close(); }
private:
    const std::function<void()> close;
};
}
#if DCCI_TEST_FILES
std::unique_ptr<juce::Component> createPageForTesting() { return std::make_unique<Page>(); }
#endif
std::unique_ptr<juce::DocumentWindow> createWindow (std::function<void()> close) { return std::make_unique<Window> (std::move (close)); }
}
