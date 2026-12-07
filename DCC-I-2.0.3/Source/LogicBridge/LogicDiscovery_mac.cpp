#include "LogicDiscovery.h"
#include "LogicProtocol.h"
#include "../PluginRegistry.h"
#include <dns_sd.h>
#include <arpa/inet.h>
#include <sys/select.h>

namespace
{
class LocalLogicDiscovery final : public DCCILogicDiscovery
{
public:
    LocalLogicDiscovery (int port, const juce::String& address, std::function<void(bool)> connected, std::function<void(juce::String)> failed)
        : onAvailable (std::move (connected)), onError (std::move (failed))
    {
        // Logic's OSC surface discovery expects a network-style endpoint. A
        // proxy host identifies this software surface without impersonating a
        // hardware vendor. Audio/control packets stay on this same computer;
        // the server accepts only source addresses belonging to this Mac.
        const auto idFile = DCCIFiles::supportDirectory().getChildFile ("logic-surface-id.txt");
        auto id = idFile.loadFileAsString().trim();
        if ((id.length() != 32 && id.length() != 36) || ! id.containsOnly ("0123456789abcdef-"))
        {
            id = juce::Uuid().toString();
            if (! idFile.getParentDirectory().createDirectory() || ! idFile.replaceWithText (id)) { fail(); return; }
        }
        const auto host = "dcci-logic-" + id.removeCharacters ("-") + ".local.";
        const auto service = juce::String (DCCILogic::serviceName) + " " + id.substring (0, 8);
        in_addr ip {};
        if (inet_pton (AF_INET, address.toRawUTF8(), &ip) != 1) { fail(); return; }
        auto result = DNSServiceCreateConnection (&records);
        if (result == kDNSServiceErr_NoError)
            result = DNSServiceRegisterRecord (records, &hostRecord, kDNSServiceFlagsUnique, kDNSServiceInterfaceIndexAny,
                host.toRawUTF8(), kDNSServiceType_A, kDNSServiceClass_IN, sizeof (ip), &ip, 60, addressRegistered, this);
        if (result == kDNSServiceErr_NoError)
            result = DNSServiceRegister (&advert, kDNSServiceFlagsNoAutoRename, kDNSServiceInterfaceIndexAny,
                service.toRawUTF8(), "_osc._udp", "local.", host.toRawUTF8(), htons (static_cast<std::uint16_t> (port)),
                0, nullptr, registered, this);
        if (result != kDNSServiceErr_NoError) fail();
    }
    ~LocalLogicDiscovery() override
    {
        if (advert != nullptr) DNSServiceRefDeallocate (advert);
        if (records != nullptr) DNSServiceRefDeallocate (records);
    }
    void pump() override
    {
        // Nonblocking DNS callbacks, serialized on the companion GUI thread.
        // There is no DAW-owned callback, worker thread or shutdown join.
        for (const auto ref : { records, advert })
        {
            if (ref == nullptr) continue;
            const auto fd = DNSServiceRefSockFD (ref);
            if (fd < 0 || fd >= FD_SETSIZE) continue;
            fd_set readable; FD_ZERO (&readable); FD_SET (fd, &readable);
            timeval timeout {};
            if (select (fd + 1, &readable, nullptr, nullptr, &timeout) > 0)
                if (DNSServiceProcessResult (ref) != kDNSServiceErr_NoError) fail();
        }
    }
private:
    static void registered (DNSServiceRef, DNSServiceFlags, DNSServiceErrorType error, const char*, const char*, const char*, void* context)
    {
        auto& self = *static_cast<LocalLogicDiscovery*> (context);
        if (error != kDNSServiceErr_NoError) { self.fail(); return; }
        self.advertReady = true; self.ready();
    }
    static void addressRegistered (DNSServiceRef, DNSRecordRef, DNSServiceFlags, DNSServiceErrorType error, void* context)
    {
        auto& self = *static_cast<LocalLogicDiscovery*> (context);
        if (error != kDNSServiceErr_NoError) { self.fail(); return; }
        self.addressReady = true; self.ready();
    }
    void ready() { if (! failed && advertReady && addressReady) onAvailable (true); }
    void fail()
    {
        failed = true; onAvailable (false);
        onError ("Logic Link discovery failed. Restart the companion and enable Automatic Installation in Logic.");
    }
    DNSServiceRef advert = nullptr, records = nullptr;
    DNSRecordRef hostRecord = nullptr;
    bool failed = false, advertReady = false, addressReady = false;
    std::function<void(bool)> onAvailable;
    std::function<void(juce::String)> onError;
};
}
std::unique_ptr<DCCILogicDiscovery> DCCILogicDiscovery::create (int port, const juce::String& address,
    std::function<void(bool)> connected, std::function<void(juce::String)> failed)
{
    return std::make_unique<LocalLogicDiscovery> (port, address, std::move (connected), std::move (failed));
}
