#include <JuceHeader.h>
#include "ConsoleWidgets.h"
#include "StandaloneServices.h"
#include "PluginRegistry.h"
#include "PluginProcessor.h"
#include "Localisation.h"
#include "DCCILookAndFeel.h"
#include "UiPreferences.h"
#include "ConsoleTooltipWindow.h"
#include "LogicBridge/BridgeSetup.h"
#include "LogicBridge/LogicServer.h"
#include <juce_audio_plugin_client/detail/juce_PluginUtilities.h>
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>

namespace
{
class DeviceSelector final : public juce::AudioDeviceSelectorComponent
{
public:
    explicit DeviceSelector (juce::AudioDeviceManager& manager)
        : AudioDeviceSelectorComponent (manager, 0, ChannelFormats::maximumChannels, 0,
                                        ChannelFormats::maximumChannels, true, true, false, false)
    {
        setLookAndFeel (&fonts); tooltips.setLookAndFeel (&fonts); preferences->addChangeListener (&themeListener);
        if (DCCILocalisation::currentLanguage.load() >= 4) setItemHeight (32);
    }
    ~DeviceSelector() override { tooltips.detachOwner(); preferences->removeChangeListener (&themeListener); setLookAndFeel (nullptr); }
private:
    struct ThemeListener final : juce::ChangeListener
    {
        explicit ThemeListener (DeviceSelector& device) : owner (device) {}
        void changeListenerCallback (juce::ChangeBroadcaster*) override
        { owner.fonts.refreshColours(); owner.sendLookAndFeelChange(); owner.tooltips.sendLookAndFeelChange(); owner.repaint(); }
        DeviceSelector& owner;
    };
    DCCILookAndFeel fonts;
    juce::SharedResourcePointer<DCCIUiPreferences> preferences;
    ThemeListener themeListener { *this };
    ConsoleTooltipWindow tooltips { *this, 600 };
};
}

class DCCIApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "DCC-I"; }
    const juce::String getApplicationVersion() override { return JucePlugin_VersionString; }
    bool moreThanOneInstanceAllowed() override { return false; }
    void initialise (const juce::String& arguments) override
    {
        const auto bridges = DCCIBridgeSetup::installForCurrentUser();
       #if JUCE_MAC
        if (! logicBridge && bridges.logicReady && DCCIBridgeSetup::logicIsInstalled())
        { logicBridge = DCCIBridgeSetup::sharedLogicServer(); logicBridge->start(); }
       #else
        juce::ignoreUnused (bridges);
       #endif
        StandaloneServices::dawLinks = [this] { showDawLinks(); };
        if (arguments.contains ("--daw-links"))
        {
            // Control-surface setup/Logic companion needs no audio interface,
            // scanner, chain restoration or third-party processing copies.
            showDawLinks(); return;
        }
       #if JUCE_MAC
        // New accounts can activate the shared bridge without reinstalling.
        const auto installed = juce::File ("/Library/Application Support/REAPER/UserPlugins/reaper_dcci.dylib");
        const auto resources = juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("Library/Application Support/REAPER/UserPlugins");
        if (installed.existsAsFile() && ! resources.getChildFile ("reaper_dcci.dylib").exists())
        { resources.createDirectory(); installed.createSymbolicLink (resources.getChildFile ("reaper_dcci.dylib"), true); }
       #elif JUCE_WINDOWS
        const auto installed = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getSiblingFile ("reaper_dcci.dll");
        const auto resources = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("REAPER/UserPlugins");
        if (installed.existsAsFile() && ! resources.getChildFile ("reaper_dcci.dll").existsAsFile())
        { resources.createDirectory(); installed.copyFileTo (resources.getChildFile ("reaper_dcci.dll")); }
       #endif
        juce::PropertiesFile::Options options;
        options.applicationName = "DCC-I"; options.folderName = "Poise Audio/DCC-I";
        options.filenameSuffix = ".settings"; options.osxLibrarySubFolder = "Application Support";
        properties.setStorageParameters (options);
        auto* settings = properties.getUserSettings();
        // Restore the selected speaker layout before loading native effects.
        const auto savedChain = settings->getValue ("filterState");
        settings->removeValue ("filterState");
        holder = std::make_unique<juce::StandalonePluginHolder> (settings, false);
        settings->setValue ("filterState", savedChain);
        const auto startupError = setChannelFormat (settings->getIntValue ("channelFormat", ChannelFormats::stereo));
        if (startupError.isNotEmpty()) setChannelFormat (ChannelFormats::stereo);
        holder->reloadPluginState();
        StandaloneServices::audioSettings = [this]
        {
            juce::DialogWindow::LaunchOptions dialog;
            dialog.content.setOwned (new DeviceSelector (holder->deviceManager));
            dialog.content->setSize (560, 600);
            dialog.dialogTitle = DCCILocalisation::text ("DCC-I Audio / MIDI Settings");
            dialog.dialogBackgroundColour = ConsoleTheme::panel();
            dialog.useNativeTitleBar = true; dialog.resizable = true;
            dialog.launchAsync();
        };
        StandaloneServices::setChannelFormat = [this] (int format) { return setChannelFormat (format); };
        StandaloneServices::inputMonitoring = [this] (bool on) { holder->getMuteInputValue() = ! on; };
        StandaloneServices::isMonitoring = [this] { return ! static_cast<bool> (holder->getMuteInputValue().getValue()); };
        StandaloneServices::saveSession = [this] { holder->askUserToSaveState ("dccistate"); };
        StandaloneServices::loadSession = [this] { holder->askUserToLoadState ("dccistate"); };
        window = std::make_unique<Window> (*holder->processor);
        if (startupError.isNotEmpty()) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
            DCCILocalisation::text ("DCC-I channel layout"), DCCILocalisation::text (startupError) + "\n" + DCCILocalisation::text ("Select a compatible audio interface in Settings."));
    }
    void shutdown() override
    {
        StandaloneServices::dawLinks = {}; dawLinksWindow.reset(); logicBridge.reset();
        StandaloneServices::audioSettings = {}; StandaloneServices::inputMonitoring = {}; StandaloneServices::isMonitoring = {};
        StandaloneServices::saveSession = {}; StandaloneServices::loadSession = {};
        StandaloneServices::setChannelFormat = {};
        window.reset();
        if (holder) holder->savePluginState();
        holder.reset(); properties.saveIfNeeded();
    }
    void systemRequestedQuit() override
    {
        if (juce::ModalComponentManager::getInstance()->cancelAllModalComponents())
        { juce::Timer::callAfterDelay (100, [] { if (auto* app = juce::JUCEApplicationBase::getInstance()) app->systemRequestedQuit(); }); return; }
        quit();
    }
    void anotherInstanceStarted (const juce::String& arguments) override
    {
        if (arguments.contains ("--daw-links")) { showDawLinks(); return; }
        if (! holder) initialise ({});
        if (window) window->toFront (true);
    }
private:
    void showDawLinks()
    {
       #if JUCE_MAC
        if (! logicBridge) logicBridge = DCCIBridgeSetup::sharedLogicServer();
       #endif
        if (! dawLinksWindow)
            dawLinksWindow = DCCIBridgeSetup::createWindow ([this]
            {
                juce::MessageManager::callAsync ([this]
                { dawLinksWindow.reset(); if (! holder) quit(); });
            });
        dawLinksWindow->toFront (true);
    }
    juce::String setChannelFormat (int format)
    {
        if (! ChannelFormats::valid (format)) return "Unknown channel layout.";
        const auto count = ChannelFormats::layout (format).size();
        auto* processor = dynamic_cast<DCCIAudioProcessor*> (holder->processor.get());
        auto* device = holder->deviceManager.getCurrentAudioDevice();
        if (processor == nullptr || device == nullptr) return "Open an audio device first.";
        if (device->getOutputChannelNames().size() < count)
            return juce::String (ChannelFormats::name (format)) + " needs " + juce::String (count) + " audio outputs.";
        const bool monitor = ! static_cast<bool> (holder->getMuteInputValue().getValue());
        if (count > 2 && monitor && device->getInputChannelNames().size() < count)
            return juce::String (ChannelFormats::name (format)) + " input monitoring needs " + juce::String (count) + " audio inputs.";
        const auto previous = processor->getConsoleState()->channelFormat.load();
        const auto previousSetup = holder->deviceManager.getAudioDeviceSetup();
        auto setup = previousSetup;
        setup.useDefaultInputChannels = setup.useDefaultOutputChannels = false;
        setup.outputChannels.clear(); setup.outputChannels.setRange (0, count, true);
        setup.inputChannels.clear();
        const auto inputs = device->getInputChannelNames().size();
        // Avoid duplicating a single mono hardware input to every speaker.
        if (count <= 2 || inputs >= count) setup.inputChannels.setRange (0, juce::jmin (count, inputs), true);
        holder->stopPlaying();
        juce::String error;
        if (! processor->setStandaloneChannelFormat (format)) error = "Could not set the speaker layout.";
        else error = holder->deviceManager.setAudioDeviceSetup (setup, true);
        if (error.isNotEmpty())
        {
            processor->setStandaloneChannelFormat (previous);
            holder->deviceManager.setAudioDeviceSetup (previousSetup, true);
        }
        holder->startPlaying();
        if (error.isEmpty()) properties.getUserSettings()->setValue ("channelFormat", format);
        return error;
    }
    class Window final : public juce::DocumentWindow
    {
    public:
        explicit Window (juce::AudioProcessor& processor)
            : DocumentWindow ("DCC-I Digital Custom Console / Poise Audio", ConsoleTheme::background(), allButtons)
        {
            setUsingNativeTitleBar (true); setResizable (true, false);
            auto* editor = processor.createEditorAndMakeActive();
            setContentOwned (editor, true); setResizeLimits (1120, 744, 4096, 2200);
            centreWithSize (getWidth(), getHeight()); setVisible (true);
        }
        void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
    };
    juce::ApplicationProperties properties;
    std::unique_ptr<juce::StandalonePluginHolder> holder;
    std::unique_ptr<Window> window;
    std::unique_ptr<juce::DocumentWindow> dawLinksWindow;
    std::shared_ptr<DCCILogicServer> logicBridge;
};

juce::JUCEApplicationBase* juce_CreateApplication() { return new DCCIApplication(); }
