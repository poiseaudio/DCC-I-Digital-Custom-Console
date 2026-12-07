// Isolated module/factory/processor initialization diagnostic, not a DAW.
// The small interface declarations below follow the public VST3 ABI used by
// the bundled MIT-licensed Steinberg headers. No JUCE or SDK build is needed.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#ifdef __APPLE__
 #import <Cocoa/Cocoa.h>
 #include <CoreFoundation/CoreFoundation.h>
#else
 #include <dlfcn.h>
#endif

namespace ProbeABI
{
using Result = std::int32_t;
class Unknown
{
public:
    virtual Result queryInterface (const char*, void**) = 0;
    virtual std::uint32_t addRef() = 0;
    virtual std::uint32_t release() = 0;
};
struct FactoryInfo { char vendor[64], url[256], email[128]; std::int32_t flags; };
struct ClassInfo { char cid[16]; std::int32_t cardinality; char category[32], name[64]; };
class Factory : public Unknown
{
public:
    virtual Result getFactoryInfo (FactoryInfo*) = 0;
    virtual std::int32_t countClasses() = 0;
    virtual Result getClassInfo (std::int32_t, ClassInfo*) = 0;
    virtual Result createInstance (const char*, const char*, void**) = 0;
};
class PluginBase : public Unknown
{
public:
    virtual Result initialize (Unknown*) = 0;
    virtual Result terminate() = 0;
};
// VST3 IPluginBase UID, in the non-COM byte order used on macOS/Linux.
const unsigned char pluginBaseUID[] { 0x22,0x88,0x8d,0xdb,0x15,0x6e,0x45,0xae,
                                     0x83,0x58,0xb3,0x48,0x08,0x19,0x06,0x25 };
}

int inspectFactory (ProbeABI::Factory* factory)
{
    if (! factory) { std::puts ("FAIL: GetPluginFactory returned null"); return 31; }
    ProbeABI::FactoryInfo info {};
    const auto factoryResult = factory->getFactoryInfo (&info);
    std::printf ("Factory info result: %d; manufacturer: %.64s\n", factoryResult, info.vendor);
    const auto count = factory->countClasses();
    std::printf ("Factory classes: %d\n", count);
    if (count < 1 || count > 128) { factory->release(); return 32; }
    int result = 33;
    for (std::int32_t index = 0; index < count; ++index)
    {
        ProbeABI::ClassInfo type {};
        const auto descriptionResult = factory->getClassInfo (index, &type);
        std::printf ("Class %d: result %d, name %.64s, category %.32s, CID ", index, descriptionResult, type.name, type.category);
        for (unsigned char c : type.cid) std::printf ("%02X", c);
        std::puts ("");
        if (descriptionResult != 0 || std::strncmp (type.category, "Audio Module Class", sizeof type.category) != 0) continue;
        std::puts ("STAGE: create audio processor");
        ProbeABI::PluginBase* processor = nullptr;
        const auto createResult = factory->createInstance (type.cid,
            reinterpret_cast<const char*> (ProbeABI::pluginBaseUID), reinterpret_cast<void**> (&processor));
        std::printf ("createInstance result: %d, processor present: %s\n", createResult, processor ? "yes" : "no");
        if (createResult != 0 || ! processor) { result = 34; break; }
        std::puts ("STAGE: initialize processor (no audio device or editor)");
        const auto initializeResult = processor->initialize (nullptr);
        std::printf ("initialize result: %d\n", initializeResult);
        result = initializeResult == 0 ? 0 : 35;
        if (initializeResult == 0)
        {
            std::puts ("STAGE: terminate processor");
            const auto terminateResult = processor->terminate();
            std::printf ("terminate result: %d\n", terminateResult);
            if (terminateResult != 0) result = 36;
        }
        std::puts ("STAGE: release processor");
        processor->release();
        break;
    }
    std::puts ("STAGE: release factory");
    factory->release();
    return result;
}

#ifdef __APPLE__
int inspectBundle (const char* path, bool vst3)
{
    auto url = CFURLCreateFromFileSystemRepresentation (nullptr, reinterpret_cast<const UInt8*> (path), std::strlen (path), true);
    auto bundle = url ? CFBundleCreate (nullptr, url) : nullptr;
    if (url) CFRelease (url);
    if (! bundle) { std::puts ("FAIL: CFBundleCreate failed"); return 20; }
    CFErrorRef error = nullptr;
    std::puts ("STAGE: load Mach-O bundle");
    if (! CFBundleLoadExecutableAndReturnError (bundle, &error))
    {
        if (error)
        {
            auto description = CFErrorCopyDescription (error);
            char text[8192] {};
            if (description && CFStringGetCString (description, text, sizeof text, kCFStringEncodingUTF8))
                std::printf ("FAIL: bundle loader: %s\n", text);
            // The description can be generic; retain the underlying dyld,
            // dependency or preflight error from the system's user-info tree.
            CFShow (error);
            if (auto details = CFErrorCopyUserInfo (error)) { CFShow (details); CFRelease (details); }
            if (description) CFRelease (description);
            CFRelease (error);
        }
        CFRelease (bundle); return 21;
    }
    std::puts ("Mach-O bundle loaded");
    int result = 0;
    if (vst3)
    {
        auto entry = reinterpret_cast<bool (*) (CFBundleRef)> (CFBundleGetFunctionPointerForName (bundle, CFSTR ("bundleEntry")));
        auto exit = reinterpret_cast<bool (*)()> (CFBundleGetFunctionPointerForName (bundle, CFSTR ("bundleExit")));
        auto getFactory = reinterpret_cast<ProbeABI::Factory* (*)()> (CFBundleGetFunctionPointerForName (bundle, CFSTR ("GetPluginFactory")));
        if (! entry || ! exit || ! getFactory) { std::puts ("FAIL: required VST3 entry point missing"); result = 22; }
        else
        {
            std::puts ("STAGE: bundleEntry");
            if (! entry (bundle)) { std::puts ("FAIL: bundleEntry returned false"); result = 23; }
            else
            {
                std::puts ("STAGE: GetPluginFactory");
                result = inspectFactory (getFactory());
                // Let JUCE's deferred message-thread cleanup complete before
                // asking the wrapper to shut down. Do not open its editor.
                [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.2]];
                std::puts ("STAGE: bundleExit");
                if (! exit()) { std::puts ("FAIL: bundleExit returned false"); if (result == 0) result = 24; }
            }
        }
    }
    CFRelease (bundle);
    return result;
}
#else
// Exercise the same factory ABI against the real Linux VST3 in regression
// tests. The user-facing collector invokes only the macOS path above.
int inspectBundle (const char* path, bool vst3)
{
    if (! vst3) return 2;
    auto module = dlopen (path, RTLD_NOW | RTLD_LOCAL);
    if (! module) { std::printf ("FAIL: module loader: %s\n", dlerror()); return 21; }
    auto entry = reinterpret_cast<bool (*) (void*)> (dlsym (module, "ModuleEntry"));
    auto exit = reinterpret_cast<bool (*)()> (dlsym (module, "ModuleExit"));
    auto getFactory = reinterpret_cast<ProbeABI::Factory* (*)()> (dlsym (module, "GetPluginFactory"));
    if (! entry || ! exit || ! getFactory) return 22;
    if (! entry (module)) return 23;
    int result = inspectFactory (getFactory());
    if (! exit() && result == 0) result = 24;
    dlclose (module);
    return result;
}
#endif

int main (int argc, char** argv)
{
    std::setvbuf (stdout, nullptr, _IONBF, 0);
    if (argc != 3 || (std::strcmp (argv[1], "--vst3") != 0 && std::strcmp (argv[1], "--au-bundle") != 0))
    { std::puts ("Usage: load-probe --vst3|--au-bundle PATH"); return 2; }
   #if defined(__aarch64__) || defined(__arm64__)
    std::puts ("Probe CPU: arm64");
   #elif defined(__x86_64__)
    std::puts ("Probe CPU: x86_64");
   #else
    std::puts ("Probe CPU: other");
   #endif
    std::printf ("Bundle: %s\n", argv[2]);
    int result = 37;
    try
    {
       #ifdef __APPLE__
        @autoreleasepool
        {
            [NSApplication sharedApplication];
            [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];
            result = inspectBundle (argv[2], std::strcmp (argv[1], "--vst3") == 0);
        }
       #else
        result = inspectBundle (argv[2], true);
       #endif
    }
    catch (const std::exception& error) { std::printf ("FAIL: exception: %s\n", error.what()); }
    catch (...) { std::puts ("FAIL: unknown exception"); }
    std::printf ("Probe result: %s (%d)\n", result == 0 ? "PASS" : "FAIL", result);
    return result;
}
