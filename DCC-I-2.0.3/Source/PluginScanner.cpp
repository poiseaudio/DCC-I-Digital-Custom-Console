#include "PluginScanner.h"
#include "PluginRegistry.h"
#include "PluginCacheLock.h"
#include "ScanPolicy.h"
#include "WaveShellLoadRecovery.h"

#include <vector>

PluginScanner::PluginScanner (juce::AudioPluginFormatManager& fm)
    : juce::Thread ("DCCI Plugin Scanner"),
      formatManager (fm)
{
}

PluginScanner::~PluginScanner()
{
    stop();
}

void PluginScanner::start (bool retryFailed)
{
    if (isThreadRunning())
        return;

    progress.store (0.0f);
    retryFailedOnNextRun.store (retryFailed);
    scanning.store (true);
    setStatus ("Finding plugins...");
    if (! startThread (juce::Thread::Priority::low))
    {
        scanning.store (false);
        setStatus ("Scan failed - scanner could not start");
        if (onFinished) juce::MessageManager::callAsync (onFinished);
    }
}

void PluginScanner::stop()
{
    signalThreadShouldExit();
    stopThread (5000);
    scanning.store (false);
}

juce::String PluginScanner::getStatus() const
{
    const juce::ScopedLock lock (statusLock);
    return status;
}

void PluginScanner::setStatus (juce::String s)
{
    const juce::ScopedLock lock (statusLock);
    status = std::move (s);
}

void PluginScanner::run()
{
    // The worker owns discovery; the DAW only handles XML descriptions. Always
    // notify on early failures too, without sharing a mutable list across threads.
    const auto finished = onFinished;
    const auto complete = juce::ScopeGuard ([this, finished]
    {
        scanning.store (false);
        if (! threadShouldExit() && finished)
            juce::MessageManager::callAsync (finished);
    });
    PluginCacheLock cacheLock;
    if (! cacheLock.locked())
    {
        setStatus ("Scan unavailable - another scan is running or the cache is not writable");
        return;
    }
    juce::KnownPluginList knownPlugins;
    auto previous = juce::parseXML (DCCIFiles::pluginRegistry());
    if (previous == nullptr)
        previous = juce::parseXML (DCCIFiles::legacySupportDirectory().getChildFile ("known-plugins.xml"));
    if (previous != nullptr)
        knownPlugins.recreateFromXml (*previous);
    DCCIFiles::supportDirectory().createDirectory();
    const auto registryFile = DCCIFiles::pluginRegistry();
    const auto pedal = DCCIFiles::deadMansPedal();
    const auto legacyPedal = DCCIFiles::legacySupportDirectory()
                                 .getChildFile ("scan-dead-mans-pedal.txt");
    const auto report = DCCIFiles::scanReport();
    const auto worker = DCCIFiles::scanWorker();
    const auto temporaryDirectory = DCCIFiles::supportDirectory().getChildFile ("ScanTemp");
    temporaryDirectory.deleteRecursively();
    if (! temporaryDirectory.createDirectory())
    {
        setStatus ("Scan failed - cache folder is not writable");
        return;
    }
    const auto cleanTemporary = juce::ScopeGuard ([temporaryDirectory] { temporaryDirectory.deleteRecursively(); });

    if (! worker.existsAsFile())
    {
        setStatus ("Scanner helper missing - reinstall DCCI");
        return;
    }

    bool scanComplete = false;
    const int priorRevision = previous ? previous->getIntAttribute ("dcciScanRevision", 0) : 0;
    const auto saveResults = [&knownPlugins, registryFile, &scanComplete, priorRevision]
    {
        if (auto xml = knownPlugins.createXml())
        {
            xml->setAttribute ("dcciScanRevision", scanComplete ? 203 : priorRevision);
            return registryFile.replaceWithText (xml->toString());
        }
        return false;
    };

    const bool requestedRescan = retryFailedOnNextRun.exchange (false);
    const bool fullRescan = requestedRescan || priorRevision < 203;
    if (fullRescan)
    {
        knownPlugins.clearBlacklistedFiles();
        pedal.deleteFile();
        if (legacyPedal != pedal)
            legacyPedal.deleteFile();
        saveResults();
    }
    else
    {
        // Import the interrupted file recorded by older, in-process builds.
        for (const auto& id : juce::StringArray::fromLines (pedal.loadFileAsString()))
            if (id.isNotEmpty())
                knownPlugins.addToBlacklist (id);
        if (legacyPedal != pedal)
            for (const auto& id : juce::StringArray::fromLines (legacyPedal.loadFileAsString()))
                if (id.isNotEmpty())
                    knownPlugins.addToBlacklist (id);

        if (saveResults())
        {
            pedal.deleteFile();
            if (legacyPedal != pedal)
                legacyPedal.deleteFile();
        }
    }

    struct WorkerExit
    {
        bool started = false;
        bool finished = false;
        juce::uint32 code = 0;
    };

    const auto invokeWorker = [this, &worker] (const juce::StringArray& arguments, double timeoutMs)
    {
        juce::StringArray command { worker.getFullPathName() };
        command.addArray (arguments);
        juce::ChildProcess process;
        WorkerExit result;
        result.started = process.start (command, 0);
        if (! result.started)
            return result;

        const double deadline = juce::Time::getMillisecondCounterHiRes() + timeoutMs;
        while (! threadShouldExit() && juce::Time::getMillisecondCounterHiRes() < deadline)
            if (process.waitForProcessToFinish (20))
            {
                result.finished = true;
                result.code = process.getExitCode();
                break;
            }

        if (! result.finished)
        {
            process.kill();
            process.waitForProcessToFinish (1000);
        }
        return result;
    };

    struct Candidate
    {
        juce::AudioPluginFormat* format;
        juce::String identifier;
    };

    // Distinguish a missing/blocked/incompatible helper from a bad plugin.
    // No plugin may be blacklisted until the helper itself has launched.
    const auto selfTest = invokeWorker ({ "--self-test" }, 10000.0);
    if (! selfTest.started || ! selfTest.finished || selfTest.code != 0)
    {
        setStatus (threadShouldExit() ? "Scan stopped" : "Scanner helper failed - reinstall DCCI");
        return;
    }

    std::vector<Candidate> candidates;
    juce::StringArray reportLines;
    int formatErrors = 0;
    bool scannerBroken = false;
    for (auto* format : formatManager.getFormats())
    {
        if (threadShouldExit())
            break;
        if (format == nullptr || ! format->canScanForPlugins())
            continue;

        setStatus ("Finding " + format->getName() + " plugins...");
        const auto output = temporaryDirectory.getNonexistentChildFile ("list", ".xml");
        const auto result = invokeWorker ({ "--list", format->getName(), output.getFullPathName() }, 120000.0);
        if (threadShouldExit())
        {
            output.deleteFile();
            break;
        }

        if (! result.started)
        {
            scannerBroken = true;
            setStatus ("Scanner helper could not launch - rebuild DCCI");
            output.deleteFile();
            break;
        }

        bool listed = false;
        if (result.finished && result.code == 0)
            if (auto xml = juce::parseXML (output))
                if (xml->hasTagName ("DCCI_LIST"))
                {
                    for (const auto* item : xml->getChildIterator())
                        if (item->hasTagName ("ITEM"))
                        {
                            const auto id = item->getStringAttribute ("id");
                            if (id.isNotEmpty())
                                candidates.push_back ({ format, id });
                        }
                    listed = true;
                }
        output.deleteFile();

        if (! listed)
        {
            ++formatErrors;
            reportLines.add ("Could not enumerate " + format->getName() + " plugins");
            report.replaceWithText (reportLines.joinIntoString ("\n"));
        }
    }

    int completed = 0;
    int consecutiveFailures = 0;
    for (const auto& candidate : candidates)
    {
        if (threadShouldExit() || scannerBroken)
            break;

        auto* format = candidate.format;
        const auto& id = candidate.identifier;
        const auto shortName = id.fromLastOccurrenceOf ("/", false, false);
        const auto advance = [this, &completed, total = candidates.size()]
        {
            progress.store (static_cast<float> (++completed) / static_cast<float> (total));
        };

        if (knownPlugins.getBlacklistedFiles().contains (id)
            || (! fullRescan && ! PluginScanPolicy::isWaveShell (id) && knownPlugins.getTypeForFile (id) != nullptr))
        {
            advance();
            continue;
        }

        setStatus ("Scanning " + shortName + " (" + juce::String (completed + 1)
                   + "/" + juce::String (static_cast<int> (candidates.size())) + ")");

        const auto output = temporaryDirectory.getNonexistentChildFile ("scan", ".xml");
        const auto result = invokeWorker ({ "--scan", format->getName(), id,
                                            output.getFullPathName() }, PluginScanPolicy::timeoutMs (id));

        if (threadShouldExit())
        {
            output.deleteFile();
            break;
        }

        bool validResult = false;
        if (result.started && result.finished && result.code == 0)
            if (auto xml = juce::parseXML (output))
                if (xml->hasTagName ("DCCI_SCAN"))
                {
                    std::vector<juce::PluginDescription> discovered;
                    for (const auto* child : xml->getChildIterator())
                    {
                        juce::PluginDescription description;
                        if (description.loadFromXml (*child))
                        {
                            // Keep the stable shell container requested by this
                            // scan, rather than an internal executable path.
                            if (format->getName() == "VST3" && PluginScanPolicy::isWaveShell (id))
                                description.fileOrIdentifier = id;
                            discovered.push_back (description);
                        }
                    }
                    // An empty shell result is a failure, not permission to erase
                    // working entries. Preserve prior descriptions on every failure.
                    if (! discovered.empty())
                    {
                        for (const auto& oldType : knownPlugins.getTypes())
                            if (oldType.fileOrIdentifier == id && oldType.pluginFormatName == format->getName()) knownPlugins.removeType (oldType);
                        for (const auto& description : discovered) knownPlugins.addType (description);
                        if (format->getName() == "VST3" && PluginScanPolicy::isWaveShell (id))
                            WaveShellLoadRecovery::removeSupersededMissingEntries (knownPlugins);
                        knownPlugins.removeFromBlacklist (id); validResult = true;
                    }
                    else if (xml->hasAttribute ("diagnostic"))
                        reportLines.add (format->getName() + ": " + id + " - " + xml->getStringAttribute ("diagnostic"));
                }

        output.deleteFile();

        // A broken helper must not blacklist every installed plugin.
        if (! result.started
            || (result.finished && (result.code == 2 || result.code == 3 || result.code == 4)))
        {
            scannerBroken = true;
            setStatus ("Scanner helper failed - rebuild DCCI");
            reportLines.add ("Scanner helper error while checking " + format->getName() + ": " + id);
            report.replaceWithText (reportLines.joinIntoString ("\n"));
            break;
        }

        if (! validResult)
        {
            ++consecutiveFailures;
            const juce::String reason = ! result.finished ? "timed out"
                                        : result.code == 0 ? "returned no results"
                                                           : "scanner crashed";
            reportLines.add (format->getName() + ": " + id + " - " + reason);
            report.replaceWithText (reportLines.joinIntoString ("\n"));
            knownPlugins.addToBlacklist (id);
            setStatus ("Skipped " + shortName + " (" + reason + ")");
            if (consecutiveFailures >= 3)
            {
                // Three unrelated bad plugins must not hide everything after
                // them. Only abort if the helper's independent self-test fails.
                const auto health = invokeWorker ({ "--self-test" }, 10000.0);
                if (! health.started || ! health.finished || health.code != 0)
                { scannerBroken = true; setStatus ("Scanner helper failed - rebuild DCCI"); }
                consecutiveFailures = 0;
            }
        }
        else
            consecutiveFailures = 0;

        saveResults();
        advance();
    }

    scanComplete = ! threadShouldExit() && ! scannerBroken && formatErrors == 0;
    saveResults();
    if (reportLines.isEmpty())
        report.replaceWithText ("No plugin scan failures.\n");

    saveResults();
    if (! scannerBroken && ! threadShouldExit())
        progress.store (1.0f);
    if (threadShouldExit())
        setStatus ("Scan stopped");
    else if (! scannerBroken)
    {
        juce::String finalStatus = "Scan complete - "
                                   + juce::String (knownPlugins.getBlacklistedFiles().size()) + " skipped";
        if (formatErrors > 0)
            finalStatus += " - " + juce::String (formatErrors) + " format errors";
        setStatus (finalStatus);
    }
}
