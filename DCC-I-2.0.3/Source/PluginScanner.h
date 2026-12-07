#pragma once

#include <JuceHeader.h>

class PluginScanner final : private juce::Thread
{
public:
    explicit PluginScanner (juce::AudioPluginFormatManager&);
    ~PluginScanner() override;

    void start (bool retryFailed = false);
    void stop();
    void requestStop() { signalThreadShouldExit(); }
    bool isRunning() const { return isThreadRunning(); }

    bool isScanning() const noexcept { return scanning.load(); }
    float getProgress() const noexcept { return progress.load(); }
    juce::String getStatus() const;

    std::function<void()> onFinished;

private:
    void run() override;
    void setStatus (juce::String);

    juce::AudioPluginFormatManager& formatManager;

    std::atomic<bool> scanning { false };
    std::atomic<bool> retryFailedOnNextRun { false };
    std::atomic<float> progress { 0.0f };
    mutable juce::CriticalSection statusLock;
    juce::String status { "Ready" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginScanner)
};
