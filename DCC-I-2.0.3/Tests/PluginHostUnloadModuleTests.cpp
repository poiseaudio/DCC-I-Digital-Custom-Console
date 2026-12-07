#include <JuceHeader.h>
#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>

int main (int argc, char** argv)
{
    if (argc != 2) return 1;
    juce::DynamicLibrary module;
    if (! module.open (argv[1])) { std::cerr << "Could not load unload-test module.\n"; return 1; }
    auto create = module.getFunction<int()> ("dcciUnloadProbeCreate");
    auto release = module.getFunction<void()> ("dcciUnloadProbeRelease");
    auto drain = module.getFunction<int()> ("dcciUnloadProbeDrain");
    if (create == nullptr || release == nullptr || drain == nullptr || create() != 1) return 1;
    std::atomic<bool> finished { false };
    std::thread worker ([&] { release(); finished.store (true); });
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds (2);
    // Model a DAW joining its unload worker without processing UI callbacks.
    while (! finished.load() && std::chrono::steady_clock::now() < deadline) std::this_thread::yield();
    if (! finished.load())
    { std::cerr << "Module unload worker waited for the UI thread.\n"; std::exit (1); }
    worker.join();
    module.close(); // The DAW releases its loader reference before cleanup runs.
    // Call the original pointer, without reopening the library. The production
    // code must have retained its own loader reference before deferring work.
    if (drain() != 18) { std::cerr << "Deferred native processors were not released.\n"; return 1; }
    std::cout << "Unload returns without UI dispatch; all 18 active/cached native channel instances survive binary unload and clean up.\n";
}
