#pragma once

#include "PluginRegistry.h"
#include <mutex>

namespace DCCITrace
{
// Lifecycle/state diagnostics only: never called from an audio callback or
// parameter automation. BEGIN without END identifies the native call that
// failed to return. No plugin API is invoked to obtain a diagnostic name.
inline void write (const void* object, const juce::String& event, const juce::String& name = {}) noexcept
{
    try
    {
        struct State
        {
            State()
            {
                auto directory = DCCIFiles::supportDirectory();
                directory.createDirectory();
                file = directory.getChildFile ("shutdown-2.0.2-" + juce::Uuid().toString() + ".log");
            }
            std::mutex mutex;
            juce::File file;
        };
        // The binary is pinned while asynchronous work exists. Avoid static
        // JUCE-object destruction after the framework's final shutdown.
        static auto* state = new State();
        const std::lock_guard<std::mutex> lock (state->mutex);
        if (state->file.getSize() > 4 * 1024 * 1024)
            return;
        auto* manager = juce::MessageManager::getInstanceWithoutCreating();
        const auto thread = manager != nullptr && manager->isThisTheMessageThread() ? " UI " : " worker ";
        state->file.appendText (juce::Time::getCurrentTime().toISO8601 (true) + thread
                               + juce::String::toHexString (reinterpret_cast<juce::pointer_sized_int> (object))
                               + " " + event + " " + name.replaceCharacters ("\r\n", "  ") + "\n");
    }
    catch (...) {} // A failed diagnostic write must not stop lifecycle work.
}

struct Scope
{
    Scope (const void* target, juce::String phase, juce::String pluginName = {})
        : object (target), event (std::move (phase)), name (std::move (pluginName)),
          start (juce::Time::getMillisecondCounterHiRes())
    { write (object, event + " BEGIN", name); }
    ~Scope()
    { write (object, event + " END " + juce::String (juce::Time::getMillisecondCounterHiRes() - start, 1) + "ms", name); }
    const void* object;
    const juce::String event, name;
    const double start;
};
}
