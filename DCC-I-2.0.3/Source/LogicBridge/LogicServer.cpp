#include "LogicServer.h"
#include "../Localisation.h"

using DCCILocalisation::text;
namespace
{
juce::String logicLocalAddress()
{
    const auto addresses = juce::IPAddress::getAllAddresses (false);
    // Prefer an ordinary IPv4 interface over VPN/link-local interfaces.
    for (int pass = 0; pass < 2; ++pass)
        for (const auto& ip : addresses)
        {
            if (ip.isIPv6 || ip.isNull() || ip.address[0] == 127 || ip.address[0] >= 224) continue;
            const bool privateAddress = ip.address[0] == 10 || (ip.address[0] == 192 && ip.address[1] == 168)
                || (ip.address[0] == 172 && ip.address[1] >= 16 && ip.address[1] <= 31);
            if (pass == 1 || privateAddress) return ip.toString();
        }
    return {};
}
}

DCCILogicServer::DCCILogicServer (int localPort, bool discover)
    : requestedPort (localPort), automaticDiscovery (discover) {}
DCCILogicServer::~DCCILogicServer() { stop(); }
bool DCCILogicServer::start()
{
    if (running) return true;
    if (! ownerLock.enter (0))
    { error = "Logic Link could not open its local port. Close another Logic Link window and try again."; return false; }
    ownsLock = true;
    error.clear(); socket = std::make_unique<juce::DatagramSocket> (false);
    localAddress = automaticDiscovery ? logicLocalAddress() : juce::String ("127.0.0.1");
    if (localAddress.isEmpty())
    {
        error = "Logic Link needs an active IPv4 network interface. Internet access is not required.";
        socket.reset(); ownerLock.exit(); ownsLock = false; return false;
    }
    if (! socket->bindToPort (requestedPort, localAddress))
    {
        error = "Logic Link could not open its local port. Close another Logic Link window and try again.";
        socket.reset(); ownerLock.exit(); ownsLock = false; return false;
    }
    running = true;
    connection = static_cast<std::uint64_t> (juce::Random::getSystemRandom().nextInt64()) | 1u;
    model.reset (ReaperRuntime::now()); observedModel = model.revision();
    if (automaticDiscovery)
        discovery = DCCILogicDiscovery::create (boundPort(), localAddress, [this] (bool available) { connect (available ? configuredLogicPort : 0); },
                                               [this] (juce::String message) { error = std::move (message); });
    startTimer (20); return true;
}
void DCCILogicServer::stop()
{
    stopTimer();
    for (auto& [token, endpoint] : endpoints)
    {
        release (endpoint);
        DCCILogic::runtimeFile (directory, token, ".status").deleteFile();
    }
    endpoints.clear(); discovery.reset();
    if (socket) socket->shutdown();
    socket.reset(); logicPort = 0; running = false; connectedChannels = 0; receivedFeedback = false;
    if (ownsLock) { ownerLock.exit(); ownsLock = false; }
}
void DCCILogicServer::connect (int port)
{
    if (port < 0 || port > 65535 || port == boundPort() || logicPort == port) return;
    for (auto& [token, endpoint] : endpoints) { juce::ignoreUnused (token); release (endpoint); }
    logicPort = port; ++connection; receivedFeedback = false;
    if (port != 0) error.clear();
    model.reset (ReaperRuntime::now()); observedModel = model.revision();
    if (port != 0) refresh();
}
void DCCILogicServer::setLogicPort (int port)
{
    if (port < 1 || port > 65535) return;
    configuredLogicPort = port;
    if (running) connect (port);
}
#if DCCI_TEST_FILES
void DCCILogicServer::connectForTesting (int port) { connect (port); restoreBankAt = 0; }
#endif
void DCCILogicServer::refresh()
{
    receivedFeedback = false;
    for (auto& [token, endpoint] : endpoints) { juce::ignoreUnused (token); release (endpoint); }
    model.reset (ReaperRuntime::now()); observedModel = model.revision(); ++connection;
    // This changes only our separate control-surface group's bank. It never
    // writes a track parameter or sends transport/keyboard commands.
    if (logicPort != 0)
    {
        send (std::string (DCCILogic::prefix) + "bank", 1);
        restoreBankAt = ReaperRuntime::now() + 120;
    }
}
bool DCCILogicServer::send (const std::string& path, float value)
{
    if (! socket || logicPort == 0 || ! std::isfinite (value)) return false;
    const auto bytes = DCCILogic::encode (path, value);
    return socket->write (localAddress, logicPort, bytes.data(), static_cast<int> (bytes.size())) == static_cast<int> (bytes.size());
}
std::string DCCILogicServer::stripPath (int track, const char* field) const
{
    return std::string (DCCILogic::prefix) + "strip/" + std::to_string (track) + "/" + field;
}
void DCCILogicServer::receive()
{
    std::array<std::uint8_t, 65536> bytes;
    // A large project may send an initial burst. Bound the amount of work in
    // one GUI dispatch and finish the burst in subsequent ticks.
    for (int count = 0; socket && count < 256 && socket->waitUntilReady (true, 0) > 0; ++count)
    {
        juce::String sender;
        int senderPort = 0;
        const auto length = socket->read (bytes.data(), static_cast<int> (bytes.size()), false, sender, senderPort);
        if (length <= 0 || (sender != localAddress && sender != "127.0.0.1") || senderPort == boundPort() || logicPort == 0) continue;
        std::vector<DCCILogic::Message> messages;
        if (! DCCILogic::decode (bytes.data(), static_cast<std::size_t> (length), messages)) continue;
        const auto now = ReaperRuntime::now();
        for (const auto& message : messages) if (model.receive (message, now)) receivedFeedback = true;
    }
}
void DCCILogicServer::updateGestures (Endpoint& endpoint, int track, unsigned gestures)
{
    if (endpoint.heldTrack != track) release (endpoint);
    for (const auto flag : { 1u, 2u })
        if ((endpoint.gestures & flag) != (gestures & flag))
            send (stripPath (track, flag == 1 ? "volume/touched" : "pan/touched"), (gestures & flag) != 0 ? 1.0f : 0.0f);
    endpoint.heldTrack = track; endpoint.gestures = gestures;
}
void DCCILogicServer::release (Endpoint& endpoint)
{
    if (endpoint.heldTrack > 0)
        for (const auto flag : { 1u, 2u })
            if ((endpoint.gestures & flag) != 0)
                send (stripPath (endpoint.heldTrack, flag == 1 ? "volume/touched" : "pan/touched"), 0);
    endpoint.gestures = 0; endpoint.heldTrack = 0;
}
void DCCILogicServer::scanEndpoints (std::uint64_t now)
{
    const auto infos = directory.findChildFiles (juce::File::findFiles, false, "*.info");
    juce::StringArray present;
    int inspected = 0;
    for (const auto& file : infos)
    {
        if (++inspected > 4096) break;
        const auto token = file.getFileNameWithoutExtension();
        if (! ReaperRuntime::validToken (token.toStdString()) || file.getSize() > 8192) continue;
        DCCILogic::Request request;
        if (! DCCILogic::readRecord (DCCILogic::runtimeFile (directory, token, ".request"), request)
            || ! ReaperRuntime::live (request.created, now)) continue;
        const auto info = juce::parseXML (file);
        if (! info || ! info->hasTagName ("DCCI_LOGIC_INSTANCE") || info->getIntAttribute ("version") != 1
            || info->getStringAttribute ("token") != token) continue;
        const auto identity = static_cast<std::uint64_t> (info->getStringAttribute ("identity").getLargeIntValue());
        const auto name = info->getStringAttribute ("hostName");
        if (identity == 0 || identity != request.identity || name.getNumBytesAsUTF8() > 2048) continue;
        present.add (token);
        auto& endpoint = endpoints[token];
        if (endpoint.identity != identity || endpoint.name != name)
        {
            release (endpoint); endpoint.name = name; endpoint.identity = identity;
            endpoint.acknowledged = request.sequence; endpoint.lastWrite = 0;
        }
        endpoint.infoFile = file; endpoint.request = request;
    }
    for (auto it = endpoints.begin(); it != endpoints.end();)
        if (! present.contains (it->first))
        {
            release (it->second); DCCILogic::runtimeFile (directory, it->first, ".status").deleteFile();
            it = endpoints.erase (it);
        }
        else ++it;
    lastScan = now;
}
void DCCILogicServer::processEndpoints (std::uint64_t now)
{
    std::map<juce::String, int> owners;
    for (auto& [token, endpoint] : endpoints)
    {
        DCCILogic::Request request;
        if (DCCILogic::readRecord (DCCILogic::runtimeFile (directory, token, ".request"), request)
            && request.identity == endpoint.identity && ReaperRuntime::live (request.created, now))
        { endpoint.request = request; ++owners[endpoint.name]; }
        else endpoint.request.created = 0;
    }
    connectedChannels = 0;
    for (auto& [token, endpoint] : endpoints)
    {
        const auto& request = endpoint.request;
        DCCILogic::Status status;
        status.heartbeat = now; status.identity = endpoint.identity;
        const bool duplicate = owners[endpoint.name] > 1 || model.nameCount (endpoint.name.toStdString()) > 1;
        const auto track = logicPort == 0 || duplicate || ! ReaperRuntime::live (request.created, now)
            ? std::nullopt : model.find (endpoint.name.toStdString(), now);
        if (track)
        {
            const auto& strip = model.at (*track);
            status.reason = DCCILogic::Reason::ready; status.track = *track; status.binding = connection;
            status.position = strip.position; status.db = strip.db; status.pan = strip.pan;
            status.solo = strip.solo ? 1u : 0u; status.mute = strip.mute ? 1u : 0u;
            ++connectedChannels;
        }
        else status.reason = duplicate ? DCCILogic::Reason::ambiguous : logicPort == 0 ? DCCILogic::Reason::waiting
                           : ! model.zeroBank() ? DCCILogic::Reason::changed : DCCILogic::Reason::missingFeedback;

        if (! track || request.linked == 0 || request.binding != status.binding) release (endpoint);
        if (request.sequence > endpoint.acknowledged)
        {
            if (track && request.linked != 0 && request.binding == status.binding)
            {
                updateGestures (endpoint, *track, request.gestures);
                const auto& strip = model.at (*track);
                const auto move = [&] (unsigned mask, const char* field, float value, float current, unsigned touch)
                {
                    if ((request.mask & mask) == 0 || std::abs (current - value) < .000001f) return;
                    const bool discrete = touch != 0 && (request.gestures & touch) == 0;
                    const std::string touchPath = stripPath (*track, touch == 1 ? "volume/touched" : "pan/touched");
                    if (discrete) send (touchPath, 1);
                    send (stripPath (*track, field), value);
                    if (discrete) send (touchPath, 0);
                };
                move (1, "volume", request.position, strip.position, 1);
                move (2, "pan", (request.pan + 1) * .5f, (strip.pan + 1) * .5f, 2);
                move (4, "solo", static_cast<float> (request.solo), strip.solo ? 1.0f : 0.0f, 0);
                move (8, "mute", static_cast<float> (request.mute), strip.mute ? 1.0f : 0.0f, 0);
            }
            // Acknowledgement consumes the request; displayed values always
            // come from Logic's feedback, including rejected/lost movements.
            endpoint.acknowledged = request.sequence;
        }
        status.acknowledged = endpoint.acknowledged;
        const bool changed = status.binding != endpoint.lastStatus.binding || status.track != endpoint.lastStatus.track
            || status.reason != endpoint.lastStatus.reason || status.identity != endpoint.lastStatus.identity
            || status.acknowledged != endpoint.lastStatus.acknowledged || status.position != endpoint.lastStatus.position
            || status.db != endpoint.lastStatus.db || status.pan != endpoint.lastStatus.pan
            || status.solo != endpoint.lastStatus.solo || status.mute != endpoint.lastStatus.mute;
        if (changed || now < endpoint.lastWrite || now - endpoint.lastWrite >= 500)
            if (DCCILogic::writeRecord (DCCILogic::runtimeFile (directory, token, ".status"), status))
            { endpoint.lastStatus = status; endpoint.lastWrite = now; }
    }
}
void DCCILogicServer::timerCallback()
{
    if (! running) return;
    if (discovery) discovery->pump();
    const auto now = ReaperRuntime::now();
    if (automaticDiscovery && now - addressCheck >= 1000)
    {
        addressCheck = now;
        const auto addresses = juce::IPAddress::getAllAddresses (false);
        if (std::none_of (addresses.begin(), addresses.end(), [this] (const auto& ip) { return ip.toString() == localAddress; }))
        {
            connect (0);
            error = "The network address changed. Restart Logic Pro and the companion to reconnect.";
        }
    }
    if (restoreBankAt != 0 && now >= restoreBankAt)
    { send (std::string (DCCILogic::prefix) + "bank", 0); restoreBankAt = 0; }
    receive();
    if (automaticDiscovery && logicPort != 0 && ! receivedFeedback && now - lastProbe >= 2000)
    { refresh(); lastProbe = now; }
    if (observedModel != model.revision())
    {
        for (auto& [token, endpoint] : endpoints) { juce::ignoreUnused (token); release (endpoint); }
        observedModel = model.revision(); ++connection;
    }
    if (lastScan == 0 || now < lastScan || now - lastScan >= 500) scanEndpoints (now);
    if (now >= nextRequestPoll)
    { processEndpoints (now); nextRequestPoll = now + 40; }
}
juce::String DCCILogicServer::status() const
{
    if (error.isNotEmpty()) return text (error);
    if (! running) return text ("Logic Link is stopped.");
    if (logicPort == 0 || ! receivedFeedback) return text ("Waiting for Logic Pro. Enable Automatic Installation in Control Surfaces Setup.");
    return DCCILocalisation::format ("Logic Pro connected: {0} DCC-I channels ready.", juce::String (connectedChannels));
}

#if ! JUCE_MAC
std::unique_ptr<DCCILogicDiscovery> DCCILogicDiscovery::create (int, const juce::String&, std::function<void(bool)>, std::function<void(juce::String)>)
{ return {}; }
#endif
