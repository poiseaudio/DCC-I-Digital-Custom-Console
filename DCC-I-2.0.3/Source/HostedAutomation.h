#pragma once
#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <memory>

// Stable, per-DCC-I parameter slots. The audio path reads only atomics;
// display metadata is queried separately by hosts/UI, never by processBlock.
class HostedAutomationBank final
{
public:
    static constexpr int capacity = 128;
    struct Slot
    {
        std::atomic<std::uint64_t> effect { 0 };
        std::atomic<int> index { -1 };
        std::atomic<float> value { 0 }, desired { 0 };
        std::atomic<bool> pending { false }, notify { false }, gestureActive { false };
        std::atomic<unsigned> gestures { 0 };
        std::atomic<juce::AudioProcessorParameter*> outer { nullptr };
    };
    std::array<Slot, capacity> slots;
    std::atomic<int> assigned { 0 };
    std::atomic<bool> pendingNotifications { false };
    std::atomic<std::uint64_t> namesRevision { 0 };
    juce::String name (int slot) const
    {
        const juce::ScopedLock lock (nameLock);
        return names[static_cast<std::size_t> (slot)].isNotEmpty() ? names[static_cast<std::size_t> (slot)]
            : "Automation " + juce::String (slot + 1).paddedLeft ('0', 3);
    }
    void setName (int slot, const juce::String& value)
    {
        const juce::ScopedLock lock (nameLock);
        auto& previous = names[static_cast<std::size_t> (slot)];
        if (previous != value) { previous = value; ++namesRevision; }
    }
    void setDesired (int slot, float value) noexcept
    {
        if (! std::isfinite (value)) return;
        auto& s = slots[static_cast<std::size_t> (slot)];
        s.desired.store (juce::jlimit (0.0f, 1.0f, value)); s.pending.store (true, std::memory_order_release); pendingValues.store (true, std::memory_order_release);
    }
    float currentValue (int index) const noexcept
    { const auto& s = slots[static_cast<std::size_t> (index)]; return s.pending.load (std::memory_order_acquire) ? s.desired.load() : s.value.load(); }
    void observe (std::uint64_t effect, int index, float value)
    {
        if (assigned.load (std::memory_order_relaxed) == 0) return;
        for (auto& slot : slots)
            if (slot.effect.load (std::memory_order_acquire) == effect && slot.index.load() == index)
            {
                if (slot.pending.load (std::memory_order_acquire)) continue;
                const auto previous = slot.value.exchange (value);
                if (std::abs (previous - value) > 1e-7f)
                { slot.notify.store (true); pendingNotifications.store (true); }
            }
    }
    void gesture (std::uint64_t effect, int index, bool start)
    {
        if (assigned.load (std::memory_order_relaxed) == 0) return;
        for (auto& slot : slots)
            if (slot.effect.load() == effect && slot.index.load() == index)
                { slot.gestures.fetch_or (start ? 1u : 2u); pendingNotifications.store (true); }
    }
    // Only the owning AudioProcessor calls this. Native/background plugin
    // callbacks above never dereference its parameters or dispatch UI work.
    void flushNotifications()
    {
        if (! pendingNotifications.load() || flushing.test_and_set (std::memory_order_acquire)) return;
        struct Reset { std::atomic_flag& flag; ~Reset() { flag.clear (std::memory_order_release); } } reset { flushing };
        pendingNotifications.store (false);
        for (auto& slot : slots)
        {
            auto* parameter = slot.outer.load(); if (! parameter) continue;
            const auto gestures = slot.gestures.exchange (0);
            if ((gestures & 1u) && ! slot.gestureActive.exchange (true)) parameter->beginChangeGesture();
            if (slot.notify.exchange (false)) parameter->sendValueChangedMessageToListeners (slot.value.load());
            if ((gestures & 2u) && slot.gestureActive.exchange (false)) parameter->endChangeGesture();
        }
    }
    void endGesture (int slot)
    { slots[static_cast<std::size_t> (slot)].gestures.fetch_or (2u); pendingNotifications.store (true); }

private:
    std::atomic_flag flushing = ATOMIC_FLAG_INIT;
    mutable juce::CriticalSection nameLock;
    std::array<juce::String, capacity> names;
public:
    std::atomic<bool> pendingValues { false };
};

class HostedAutomationParameter final : public juce::RangedAudioParameter
{
public:
    HostedAutomationParameter (std::shared_ptr<HostedAutomationBank> b, int i)
        : juce::RangedAudioParameter (juce::ParameterID { "hostedAutomation" + juce::String (i + 1).paddedLeft ('0', 3), 2 },
                                     "Automation " + juce::String (i + 1)), bank (std::move (b)), slot (i)
    { bank->slots[static_cast<std::size_t> (slot)].outer.store (this); }
    ~HostedAutomationParameter() override { bank->slots[static_cast<std::size_t> (slot)].outer.store (nullptr); }
    float getValue() const override { return bank->currentValue (slot); }
    void setValue (float value) override { bank->setDesired (slot, value); }
    float getDefaultValue() const override { return 0; }
    juce::String getName (int length) const override { return bank->name (slot).substring (0, length); }
    juce::String getLabel() const override { return "%"; }
    juce::String getText (float value, int length) const override { return juce::String (value * 100, 2).substring (0, length); }
    float getValueForText (const juce::String& value) const override { return juce::jlimit (0.0f, 1.0f, value.getFloatValue() / 100); }
    const juce::NormalisableRange<float>& getNormalisableRange() const override { return range; }
private:
    std::shared_ptr<HostedAutomationBank> bank;
    int slot;
    juce::NormalisableRange<float> range { 0, 1 };
};
