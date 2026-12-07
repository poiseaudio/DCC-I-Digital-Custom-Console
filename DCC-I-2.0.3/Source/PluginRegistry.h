#pragma once

#include <JuceHeader.h>

namespace DCCIFiles
{
#if DCCI_TEST_FILES
inline juce::File& testRoot()
{
    // Also isolate an actual VST3 loaded into the test process: its copy of
    // this static may live in a separate dynamic module.
    static juce::File directory = []
    {
        const auto path = juce::SystemStats::getEnvironmentVariable ("DCCI_TEST_ROOT", {});
        return juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
    }();
    return directory;
}
#endif
inline juce::File legacySupportDirectory()
{
   #if DCCI_TEST_FILES
    if (testRoot() != juce::File()) return testRoot().getChildFile ("legacy");
   #endif
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
        .getChildFile ("Poise Audio/DCC-I");
}

inline juce::File supportDirectory()
{
   #if DCCI_TEST_FILES
    if (testRoot() != juce::File()) return testRoot().getChildFile ("support");
   #endif
   #if JUCE_MAC
    // Use the same directory as the build script and isolated scanner.
    return juce::File::getSpecialLocation (juce::File::userHomeDirectory)
        .getChildFile ("Library")
        .getChildFile ("Application Support")
        .getChildFile ("Poise Audio/DCC-I");
   #else
    return legacySupportDirectory();
   #endif
}

inline juce::File pluginRegistry()
{
    return supportDirectory().getChildFile ("known-plugins.xml");
}

inline juce::File deadMansPedal()
{
    return supportDirectory().getChildFile ("scan-dead-mans-pedal.txt");
}

inline juce::File scanWorker()
{
   #if DCCI_TEST_FILES
    if (testRoot() != juce::File())
       #if JUCE_WINDOWS
        return supportDirectory().getChildFile ("DCCIScanWorker.exe");
       #else
        return supportDirectory().getChildFile ("DCCIScanWorker");
       #endif
   #endif
   #if JUCE_MAC
    const auto installed = juce::File ("/Library/Application Support/Poise Audio/DCC-I/DCCIScanWorker");
    if (installed.existsAsFile())
        return installed;
    return supportDirectory().getChildFile ("DCCIScanWorker"); // Legacy installation.
   #elif JUCE_WINDOWS
    // currentExecutableFile is the DAW executable when running as a plugin.
    const auto installPath = juce::WindowsRegistry::getValue ("HKEY_LOCAL_MACHINE\\Software\\Poise Audio\\DCC-I\\InstallDir");
    if (juce::File::isAbsolutePath (installPath))
    {
        const auto registered = juce::File (installPath).getChildFile ("DCCIScanWorker.exe");
        if (registered.existsAsFile()) return registered;
    }
    const auto installed = juce::File::getSpecialLocation (juce::File::globalApplicationsDirectory)
        .getChildFile ("Poise Audio/DCC-I/DCCIScanWorker.exe");
    if (installed.existsAsFile())
        return installed;
    return juce::File::getSpecialLocation (juce::File::currentExecutableFile)
        .getSiblingFile ("DCCIScanWorker.exe");
   #else
    return supportDirectory().getChildFile ("DCCIScanWorker");
   #endif
}

inline juce::File scanReport()
{
    return supportDirectory().getChildFile ("scan-report.txt");
}

inline juce::String registryStamp()
{
    juce::String stamp;
    for (const auto& file : { pluginRegistry(), legacySupportDirectory().getChildFile ("known-plugins.xml") })
        stamp += juce::String (static_cast<int> (file.existsAsFile())) + ":" + juce::String (file.getSize())
                 + ":" + juce::String (file.getLastModificationTime().toMilliseconds()) + ";";
    return stamp;
}
}
