// A deliberately context-dependent VST3 factory for scanner regression checks.
// This is a test fixture, not a processor for user sessions.
#include <pluginterfaces/base/ipluginbase.h>
#include <pluginterfaces/vst/ivstcomponent.h>
#include <atomic>
#include <cstring>

using namespace Steinberg;
using namespace Steinberg::Vst;
namespace
{
constexpr TUID ids[2] { INLINE_UID (0x28ae1101, 0x11223344, 0x55667788, 0x99aabbcc),
                        INLINE_UID (0x28ae1102, 0x11223344, 0x55667788, 0x99aabbcc) };
const char* names[] { "Context Shell One", "Context Shell Two" };
bool matches (const char* a, const char* b) { return std::memcmp (a, b, 16) == 0; }

class Component final : public IComponent
{
public:
    tresult PLUGIN_API queryInterface (const TUID iid, void** out) override
    {
        *out = nullptr;
        if (matches (iid, INLINE_UID_OF (IComponent)) || matches (iid, INLINE_UID_OF (IPluginBase))
            || matches (iid, INLINE_UID_OF (FUnknown)))
        { *out = static_cast<IComponent*> (this); addRef(); return kResultOk; }
        return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return ++refs; }
    uint32 PLUGIN_API release() override { const auto n = --refs; if (n == 0) delete this; return n; }
    tresult PLUGIN_API initialize (FUnknown* host) override { return host != nullptr ? kResultOk : kInvalidArgument; }
    tresult PLUGIN_API terminate() override { return kResultOk; }
    tresult PLUGIN_API getControllerClassId (TUID) override { return kResultFalse; }
    tresult PLUGIN_API setIoMode (IoMode) override { return kResultOk; }
    int32 PLUGIN_API getBusCount (MediaType media, BusDirection) override { return media == kAudio ? 1 : 0; }
    tresult PLUGIN_API getBusInfo (MediaType media, BusDirection direction, int32 index, BusInfo& info) override
    {
        if (media != kAudio || index != 0) return kInvalidArgument;
        info = {}; info.mediaType = media; info.direction = direction;
        info.channelCount = 2; info.busType = kMain; info.flags = BusInfo::kDefaultActive;
        return kResultOk;
    }
    tresult PLUGIN_API getRoutingInfo (RoutingInfo&, RoutingInfo&) override { return kNotImplemented; }
    tresult PLUGIN_API activateBus (MediaType, BusDirection, int32, TBool) override { return kResultOk; }
    tresult PLUGIN_API setActive (TBool) override { return kResultOk; }
    tresult PLUGIN_API setState (IBStream*) override { return kResultOk; }
    tresult PLUGIN_API getState (IBStream*) override { return kResultOk; }
private:
    std::atomic<uint32> refs { 1 };
};

class Factory final : public IPluginFactory3
{
public:
    tresult PLUGIN_API queryInterface (const TUID iid, void** out) override
    {
        *out = nullptr;
        if (matches (iid, INLINE_UID_OF (IPluginFactory)) || matches (iid, INLINE_UID_OF (IPluginFactory2))
            || matches (iid, INLINE_UID_OF (IPluginFactory3)) || matches (iid, INLINE_UID_OF (FUnknown)))
        { *out = static_cast<IPluginFactory3*> (this); addRef(); return kResultOk; }
        return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }
    tresult PLUGIN_API setHostContext (FUnknown* context) override { hasContext = context != nullptr; return kResultOk; }
    int32 PLUGIN_API countClasses() override { return hasContext ? 2 : 0; }
    tresult PLUGIN_API getFactoryInfo (PFactoryInfo* info) override
    {
        *info = {}; std::strcpy (info->vendor, "Poise Regression Fixture");
        info->flags = PFactoryInfo::kClassesDiscardable;
        return kResultOk;
    }
    tresult PLUGIN_API getClassInfo (int32 index, PClassInfo* info) override
    {
        if (! hasContext || index < 0 || index > 1) return kInvalidArgument;
        *info = {}; std::memcpy (info->cid, ids[index], 16);
        info->cardinality = PClassInfo::kManyInstances;
        std::strcpy (info->category, "Audio Module Class"); std::strcpy (info->name, names[index]);
        return kResultOk;
    }
    tresult PLUGIN_API getClassInfo2 (int32 index, PClassInfo2* info) override
    {
        if (! hasContext || index < 0 || index > 1) return kInvalidArgument;
        *info = {}; std::memcpy (info->cid, ids[index], 16);
        info->cardinality = PClassInfo::kManyInstances;
        std::strcpy (info->category, "Audio Module Class"); std::strcpy (info->name, names[index]);
        std::strcpy (info->vendor, "Poise Regression Fixture"); std::strcpy (info->version, "1.0");
        std::strcpy (info->subCategories, "Fx"); return kResultOk;
    }
    tresult PLUGIN_API getClassInfoUnicode (int32 index, PClassInfoW* info) override
    {
        if (! hasContext || index < 0 || index > 1) return kInvalidArgument;
        *info = {}; std::memcpy (info->cid, ids[index], 16);
        info->cardinality = PClassInfo::kManyInstances;
        std::strcpy (info->category, "Audio Module Class");
        for (int n = 0; names[index][n] != 0; ++n) info->name[n] = static_cast<char16> (names[index][n]);
        return kResultOk;
    }
    tresult PLUGIN_API createInstance (FIDString cid, FIDString iid, void** out) override
    {
        *out = nullptr;
        if (! hasContext || (! matches (cid, ids[0]) && ! matches (cid, ids[1]))) return kInvalidArgument;
        auto* component = new Component();
        const auto result = component->queryInterface (iid, out); component->release(); return result;
    }
private:
    bool hasContext = false;
};
Factory factory;
}
extern "C" __attribute__((visibility("default"))) IPluginFactory* GetPluginFactory() { return &factory; }
extern "C" __attribute__((visibility("default"))) bool ModuleEntry (void*) { return true; }
extern "C" __attribute__((visibility("default"))) bool ModuleExit() { return true; }
