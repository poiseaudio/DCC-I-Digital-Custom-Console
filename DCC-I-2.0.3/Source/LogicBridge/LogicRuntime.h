#pragma once
#include <JuceHeader.h>
#include "../PluginRegistry.h"
#include "../ReaperRuntime.h"
#include "LogicProtocol.h"

namespace DCCILogic
{
inline constexpr std::uint32_t runtimeMagic = 0x44434c47, runtimeVersion = 1;
enum class Reason : std::uint32_t { waiting, ready, ambiguous, changed, missingFeedback };
struct Request
{
    std::uint32_t magic = runtimeMagic, version = runtimeVersion;
    std::uint64_t sequence = 0, created = 0, identity = 0, binding = 0;
    std::uint32_t mask = 0, linked = 0, gestures = 0, reserved = 0;
    float position = 0, pan = 0;
    std::uint32_t solo = 0, mute = 0;
};
struct Status
{
    std::uint32_t magic = runtimeMagic, version = runtimeVersion;
    std::uint64_t heartbeat = 0, acknowledged = 0, identity = 0, binding = 0;
    std::int32_t track = 0;
    Reason reason = Reason::waiting;
    float position = 0, db = 0, pan = 0;
    std::uint32_t solo = 0, mute = 0, capabilities = 15;
    float defaultPosition = -1;
    std::uint32_t reserved = 0;
};
static_assert (sizeof (Request) == 72 && sizeof (Status) == 80);
inline juce::File runtimeDirectory (bool live = false) { return DCCIFiles::supportDirectory().getChildFile (live ? "LiveBridge" : "LogicBridge"); }
inline juce::File runtimeFile (const juce::File& directory, const juce::String& token, const char* suffix)
{
    return ReaperRuntime::validToken (token.toStdString()) ? directory.getChildFile (token + suffix) : juce::File {};
}
inline bool valid (const Request& r)
{
    return r.magic == runtimeMagic && r.version == runtimeVersion && r.mask <= 31 && r.linked <= 1
        && r.gestures <= 3 && r.solo <= 1 && r.mute <= 1 && std::isfinite (r.position) && r.position >= 0 && r.position <= 1
        && std::isfinite (r.pan) && r.pan >= -1 && r.pan <= 1;
}
inline bool valid (const Status& s)
{
    return s.magic == runtimeMagic && s.version == runtimeVersion && s.track >= 0 && s.track <= 16384
        && static_cast<unsigned> (s.reason) <= static_cast<unsigned> (Reason::missingFeedback)
        && s.solo <= 1 && s.mute <= 1 && s.capabilities <= 31
        && std::isfinite (s.defaultPosition) && s.defaultPosition >= -1 && s.defaultPosition <= 1
        && std::isfinite (s.position) && s.position >= 0 && s.position <= 1
        && std::isfinite (s.db) && s.db >= -100 && s.db <= 12 && std::isfinite (s.pan) && s.pan >= -1 && s.pan <= 1;
}
template <class Data> bool readRecord (const juce::File& file, Data& data)
{
    if (file == juce::File {} || file.getSize() != static_cast<juce::int64> (sizeof (data))) return false;
    Data next;
    juce::FileInputStream stream (file);
    if (! stream.openedOk() || stream.read (&next, sizeof (next)) != sizeof (next) || ! valid (next)) return false;
    data = next; return true;
}
template <class Data> bool writeRecord (const juce::File& file, const Data& data)
{
    if (file == juce::File {} || ! valid (data) || ! file.getParentDirectory().createDirectory()) return false;
    juce::TemporaryFile temporary (file);
    return temporary.getFile().replaceWithData (&data, sizeof (data)) && temporary.overwriteTargetFileWithTemporary();
}
inline juce::String reasonText (Reason reason)
{
    switch (reason)
    {
        case Reason::ready: return "Logic Pro connected";
        case Reason::ambiguous: return "Logic link needs unique track names and one open Logic project.";
        case Reason::changed: return "Refreshing Logic track mapping...";
        case Reason::missingFeedback: return "Waiting for complete Logic fader feedback.";
        case Reason::waiting: return "Open Logic Link in Settings to connect Logic Pro.";
    }
    return {};
}
}
