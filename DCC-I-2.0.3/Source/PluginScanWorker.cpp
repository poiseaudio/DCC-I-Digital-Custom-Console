#include <JuceHeader.h>
#include "ScanPolicy.h"
#if JUCE_WINDOWS
 #include <windows.h>
 #include <shellapi.h>
#endif
#include <cstring>

namespace
{
juce::StringArray scanArguments;
juce::String workerArchitecture()
{
   #if JUCE_ARM
    return "arm64";
   #elif JUCE_64BIT
    return "x86_64";
   #else
    return "32-bit";
   #endif
}

int performScan (const juce::StringArray& arguments)
{
    const bool listing = arguments.size() == 4 && arguments[1] == "--list";
    const bool scanning = arguments.size() == 5 && arguments[1] == "--scan";
    if (! listing && ! scanning)
        return 2;

    const auto formatName = arguments[2];
    const juce::File output (arguments[listing ? 3 : 4]);

    juce::AudioPluginFormatManager manager;
   #if JUCE_PLUGINHOST_VST3
    manager.addFormat (std::make_unique<juce::VST3PluginFormat>());
   #endif
   #if JUCE_MAC && JUCE_PLUGINHOST_AU
    manager.addFormat (std::make_unique<juce::AudioUnitPluginFormat>());
   #endif

    for (auto* format : manager.getFormats())
    {
        if (format == nullptr || format->getName() != formatName)
            continue;

        if (listing)
        {
            auto identifiers = format->searchPathsForPlugins (format->getDefaultLocationsToSearch(), true, false);
            // Waves installs shared WaveShells rather than one VST3 file per effect.
            // Its backup shell folders are useful when the standard VST3 folder has
            // no WaveShell. Do not enumerate both copies when the normal copy exists.
            if (formatName == "VST3")
            {
                juce::Array<juce::File> roots;
               #if JUCE_MAC
                roots.add (juce::File ("/Applications/Waves"));
               #elif JUCE_WINDOWS
                const auto programFilesX86 = juce::SystemStats::getEnvironmentVariable ("ProgramFiles(x86)", {});
                if (programFilesX86.isNotEmpty())
                    roots.add (juce::File (programFilesX86).getChildFile ("Waves"));
                roots.add (juce::File::getSpecialLocation (juce::File::globalApplicationsDirectory).getChildFile ("Waves"));
               #endif
                const auto backupPaths = PluginScanPolicy::backupShellFolders (roots);
                if (backupPaths.getNumPaths() > 0)
                    for (const auto& identifier : format->searchPathsForPlugins (backupPaths, true, false))
                        if (PluginScanPolicy::isWaveShell (identifier))
                        {
                            const auto name = juce::File (identifier).getFileName();
                            bool installed = false;
                            for (const auto& existing : identifiers)
                                if (juce::File (existing).getFileName().equalsIgnoreCase (name)) { installed = true; break; }
                            if (! installed) identifiers.addIfNotAlreadyThere (identifier);
                        }
            }
            identifiers.removeDuplicates (true);
            juce::XmlElement xml ("DCCI_LIST");
            for (const auto& id : identifiers)
            {
                auto* item = xml.createNewChildElement ("ITEM");
                item->setAttribute ("id", id);
            }
            return output.replaceWithText (xml.toString()) ? 0 : 3;
        }

        const auto identifier = arguments[3];
        juce::OwnedArray<juce::PluginDescription> types;
        format->findAllTypesForFile (types, identifier);

        juce::XmlElement xml ("DCCI_SCAN");
        xml.setAttribute ("architecture", workerArchitecture());
        for (auto* type : types)
        {
            if (auto description = type->createXml())
                xml.addChildElement (description.release());
        }

        if (xml.getNumChildElements() == 0)
            xml.setAttribute ("diagnostic", "No descriptions after native application/main-loop initialization; helper architecture " + workerArchitecture());
        return output.replaceWithText (xml.toString()) ? 0 : 3;
    }

    return 4;
}

}

class ScanWorkerApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "DCC-I Scanner"; }
    const juce::String getApplicationVersion() override { return ProjectInfo::versionString; }
    bool moreThanOneInstanceAllowed() override { return true; }
    void initialise (const juce::String&) override
    {
        // Cocoa application startup and its native run loop must be active before
        // any plugin code runs. ScopedJuceInitialiser_GUI alone does not do this.
        juce::MessageManager::callAsync ([this]
        {
            if (scanArguments.size() == 3 && scanArguments[1] == "--message-loop-test")
            {
                juce::XmlElement result ("POISE_SCANNER_LOOP");
                result.setAttribute ("mainThread", juce::MessageManager::getInstance()->isThisTheMessageThread());
                result.setAttribute ("application", juce::JUCEApplicationBase::isStandaloneApp());
                result.setAttribute ("initialising", isInitialising());
                setApplicationReturnValue (juce::File (scanArguments[2]).replaceWithText (result.toString()) ? 0 : 3);
            }
            else
            {
                setApplicationReturnValue (performScan (scanArguments));
            }
            quit();
        });
    }
    void shutdown() override {}
};

// The fast helper check must also work in headless install/build sessions.
int main (int argc, char* argv[])
{
    juce::StringArray arguments;
   #if JUCE_WINDOWS
    // The narrow Windows CRT argv can lose Unicode plugin paths.
    int wideCount = 0;
    if (auto** wideArguments = CommandLineToArgvW (GetCommandLineW(), &wideCount))
    {
        for (int index = 0; index < wideCount; ++index)
            arguments.add (juce::String (wideArguments[index]));
        LocalFree (wideArguments);
    }
    juce::ignoreUnused (argc, argv);
   #else
    for (int index = 0; index < argc; ++index)
        arguments.add (juce::String::fromUTF8 (argv[index]));
   #endif

    if (arguments.size() == 2 && arguments[1] == "--self-test") return 0;
    scanArguments = std::move (arguments);
    juce::JUCEApplicationBase::createInstance = []() -> juce::JUCEApplicationBase* { return new ScanWorkerApplication(); };
    return juce::JUCEApplicationBase::main (argc, const_cast<const char**> (argv));
}
