#include "../Source/LiveAudioPreview.h"
#include "../Source/PluginRegistry.h"
#include <iostream>
#include <thread>
#include <chrono>

// Optional Linux scheduler benchmark for inactive analyzer previews. Compare
// the same count and compiler on the same machine. Not a RAM/CPU minimum.
int main()
{
#if JUCE_LINUX
    juce::ScopedJuceInitialiser_GUI gui;
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("DCCI-preview-idle-cost", "");
    root.createDirectory(); DCCIFiles::testRoot() = root;
    auto host = PluginHost::createShared(); host->prepareToPlay (48000, 128);
    std::vector<std::unique_ptr<PreviewAudioStream>> producers;
    std::vector<std::shared_ptr<LiveAudioPreview>> jobs;
    for (int i = 0; i < 12; ++i)
    {
        const auto file = root.getChildFile ("preview-" + juce::String (i) + ".bin");
        producers.push_back (PreviewAudioStream::create (file));
        jobs.push_back (LiveAudioPreview::start (file, host));
        if (! producers.back() || ! jobs.back()) return 1;
    }
    const auto switches = []
    {
        std::int64_t total = 0;
        for (const auto& task : juce::File ("/proc/self/task").findChildFiles (juce::File::findDirectories, false))
            for (const auto& line : juce::StringArray::fromLines (task.getChildFile ("status").loadFileAsString()))
                if (line.startsWith ("voluntary_ctxt_switches:")) total += line.fromFirstOccurrenceOf (":", false, false).trim().getLargeIntValue();
        return total;
    };
    std::this_thread::sleep_for (std::chrono::milliseconds (200));
    const auto before = switches();
    std::this_thread::sleep_for (std::chrono::milliseconds (1500));
    std::cout << "12 inactive previews: " << (switches() - before) / 1.5 << " voluntary scheduler switches/second (all process threads)\n";
    std::vector<std::weak_ptr<LiveAudioPreview>> pending;
    for (auto& job : jobs) { pending.push_back (job); job->stop(); } jobs.clear();
    for (int i = 0; i < 200; ++i)
    {
        if (std::all_of (pending.begin(), pending.end(), [] (const auto& weak) { return weak.expired(); })) break;
        std::this_thread::sleep_for (std::chrono::milliseconds (5));
    }
    if (std::any_of (pending.begin(), pending.end(), [] (const auto& weak) { return ! weak.expired(); })) return 1;
    producers.clear(); host->shutdown(); host.reset(); juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
    root.deleteRecursively();
#else
    std::cout << "The scheduler benchmark uses Linux /proc. WrapperCost is portable.\n";
#endif
}
