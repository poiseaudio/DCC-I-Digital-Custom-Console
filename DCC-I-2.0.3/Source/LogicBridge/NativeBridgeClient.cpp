#include "NativeBridgeClient.h"
#include "../ChannelRegistry.h"
#if ! JUCE_WINDOWS
 #include <unistd.h>
#endif

DCCINativeBridgeClient::DCCINativeBridgeClient (DCCIBridgeHost kind, juce::String id, std::uint64_t channel, std::shared_ptr<ConsoleState> controls)
    : token (std::move (id)), bridgeHost (kind), channelId (channel),
      directory (DCCILogic::runtimeDirectory (kind == DCCIBridgeHost::live)), state (std::move (controls))
{
    state->nativeFader.store (true);
    request.identity = 1;
    if (const auto row = ChannelRegistry::get().find (channelId)) setName (row->hostName);
    publish();
}
DCCINativeBridgeClient::~DCCINativeBridgeClient()
{
    // The server releases any held touch when this lease disappears. It never
    // owns the processor, calls a native effect, or waits for DAW shutdown.
    for (const auto* extension : { ".info", ".request", ".status" })
        DCCILogic::runtimeFile (directory, token, extension).deleteFile();
}
void DCCINativeBridgeClient::setName (const juce::String& next)
{
    if (name == next && DCCILogic::runtimeFile (directory, token, ".info").existsAsFile()) return;
    name = next; ++request.identity; request.binding = 0; request.mask = 0; request.gestures = 0;
    state->bridgeAvailable.store (false);
    juce::XmlElement info (bridgeHost == DCCIBridgeHost::live ? "DCCI_LIVE_INSTANCE" : "DCCI_LOGIC_INSTANCE");
    info.setAttribute ("version", 1); info.setAttribute ("token", token);
    info.setAttribute ("identity", juce::String (static_cast<juce::int64> (request.identity)));
    info.setAttribute ("hostName", name);
   #if JUCE_WINDOWS
    const auto process = static_cast<juce::int64> (::GetCurrentProcessId());
   #else
    const auto process = static_cast<juce::int64> (::getpid());
   #endif
    info.setAttribute ("ownerPid", juce::String (process));
    const auto file = DCCILogic::runtimeFile (directory, token, ".info");
    if (directory.createDirectory())
    {
        juce::TemporaryFile temporary (file);
        if (info.writeTo (temporary.getFile())) temporary.overwriteTargetFileWithTemporary();
    }
    publish();
}
void DCCINativeBridgeClient::publish()
{
    request.created = ReaperRuntime::now(); request.linked = state->linked.load() ? 1u : 0u;
    ++request.sequence;
    if (DCCILogic::writeRecord (DCCILogic::runtimeFile (directory, token, ".request"), request)) lastLease = request.created;
}
void DCCINativeBridgeClient::poll()
{
    const auto now = ReaperRuntime::now();
    DCCILogic::Status status;
    const bool live = DCCILogic::readRecord (DCCILogic::runtimeFile (directory, token, ".status"), status)
        && ReaperRuntime::live (status.heartbeat, now) && status.identity == request.identity;
    const bool available = live && status.reason == DCCILogic::Reason::ready && status.track > 0 && status.binding != 0;
    state->bridgeAvailable.store (available);
    state->bridgeStatus = bridgeHost == DCCIBridgeHost::logic ? DCCILogic::reasonText (live ? status.reason : DCCILogic::Reason::waiting)
        : available ? "Ableton Live connected" : "Select DCCI_Link in Live's Control Surface settings to connect.";
    if (available)
    {
        if (request.binding != status.binding)
        {
            // A reconnect/reorder cannot replay a movement made against the
            // previous mapping. Link simply adopts the newly reported state.
            request.binding = status.binding; request.mask = 0; request.gestures = 0;
            publish();
        }
        const bool pending = now >= lastControl && now - lastControl < 600;
        const bool holdPosition = pending && (request.mask & 1u) != 0 && std::abs (status.position - request.position) > .0001f;
        const bool holdPan = pending && (request.mask & 2u) != 0 && std::abs (status.pan - request.pan) > .001f;
        const bool holdSolo = pending && (request.mask & 4u) != 0 && status.solo != request.solo;
        const bool holdMute = pending && (request.mask & 8u) != 0 && status.mute != request.mute;
        state->dawDb.store (status.db); // Always Logic/Live's actual dB readout.
        if (! holdPosition) state->dawFaderPosition.store (status.position);
        state->dawDefaultPosition.store (status.defaultPosition); state->dawCapabilities.store (status.capabilities);
        if (! holdPan) state->dawPan.store (status.pan);
        if (! holdSolo) state->dawSolo.store (status.solo != 0);
        if (! holdMute) state->dawMute.store (status.mute != 0);
        ChannelRegistry::get().setHostPosition (channelId, status.track, 1);
        if (status.acknowledged >= request.sequence && ! holdPosition && ! holdPan && ! holdSolo && ! holdMute) request.mask = 0;
    }
    else
    {
        const bool cancel = request.binding != 0 || request.mask != 0 || request.gestures != 0;
        request.binding = 0; request.mask = 0; request.gestures = 0;
        state->dawCapabilities.store (0);
        ChannelRegistry::get().setHostPosition (channelId, {}, {});
        if (cancel) publish();
    }
    if (now < lastLease || now - lastLease >= 500) publish();
}
void DCCINativeBridgeClient::setLinked()
{
    request.mask = 0; request.gestures = 0; publish();
}
void DCCINativeBridgeClient::change (unsigned control, float value)
{
    if (! std::isfinite (value) || ! state->linked.load() || ! state->bridgeAvailable.load() || request.binding == 0) return;
    switch (control)
    {
        case ConsoleMath::nativeOutput:
            request.position = juce::jlimit (0.0f, 1.0f, value); request.mask |= ConsoleMath::output;
            state->dawFaderPosition.store (request.position); break;
        case ConsoleMath::pan:
            request.pan = juce::jlimit (-1.0f, 1.0f, value); request.mask |= ConsoleMath::pan;
            state->dawPan.store (request.pan); break;
        case ConsoleMath::solo:
            request.solo = value >= .5f ? 1u : 0u; request.mask |= ConsoleMath::solo;
            state->dawSolo.store (request.solo != 0); break;
        case ConsoleMath::mute:
            request.mute = value >= .5f ? 1u : 0u; request.mask |= ConsoleMath::mute;
            state->dawMute.store (request.mute != 0); break;
        default: return; // Never guess Logic's normalized fader law from dB.
    }
    lastControl = ReaperRuntime::now(); publish();
}
void DCCINativeBridgeClient::gesture (unsigned control, bool beginning)
{
    const unsigned flag = control == ConsoleMath::nativeOutput ? 1u : control == ConsoleMath::pan ? 2u : 0u;
    if (flag == 0 || (beginning && (! state->linked.load() || ! state->bridgeAvailable.load()))) return;
    if (beginning) request.gestures |= flag;
    else request.gestures &= ~flag;
    publish();
}
void DCCINativeBridgeClient::focus()
{
    if (! state->bridgeAvailable.load() || request.binding == 0 || (state->dawCapabilities.load() & 16u) == 0) return;
    request.mask |= 16u; publish();
}
