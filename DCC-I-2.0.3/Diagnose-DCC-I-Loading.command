#!/bin/bash
# Poise Audio DCC-I: inspect installed AU/VST3 and run isolated load probes.
# No installation, cache deletion, DAW quit, project save or full rescan.
set -u
umask 077
script_dir="$(cd "$(dirname "$0")" && pwd)"
source_dir="${1:-$script_dir}"
fixture_root="${DCCI_LOAD_DIAG_TEST_ROOT:-}"
if [[ -n "$fixture_root" ]]; then
    if [[ "$fixture_root" != /* || ! -f "$fixture_root/.dcci-load-diagnostics-fixture" ]]; then
        echo 'Unmarked diagnostics fixture; nothing was collected.' >&2; exit 2
    fi
    installed_root="$fixture_root"
    user_dir="$fixture_root/Users/test"
    tools_dir="$fixture_root/usr/bin"
    plist_tool="$tools_dir/PlistBuddy"
    probe_timeout=2
else
    if [[ "$(uname -s)" != Darwin ]]; then echo 'Run this diagnostic on the Mac where DCC-I will not load.'; exit 2; fi
    if [[ "$(id -u)" -eq 0 ]]; then echo 'Run this as your normal Mac user, without sudo.'; exit 2; fi
    installed_root=""
    user_dir="$HOME"
    tools_dir=/usr/bin
    plist_tool=/usr/libexec/PlistBuddy
    probe_timeout=20
fi
mkdir -p "$user_dir/Desktop" || exit 1
report_dir="$(mktemp -d "$user_dir/Desktop/DCC-I-Load-Diagnostics-$(date +%Y%m%d-%H%M%S).XXXXXX")" || exit 1
report="$report_dir/Report.txt"
mkdir "$report_dir/Probes" || exit 1
printf 'Checking installed DCC-I and loading it in isolated test processes.\n'

bounded() {
    local seconds="$1" output="$2" status
    shift 2
    "$tools_dir/perl" -e '
        use Errno qw(EINTR);
        my $seconds=shift @ARGV; my $pid=fork();
        if (!defined $pid) { die "fork failed: $!"; }
        if ($pid==0) { exec @ARGV; die "exec failed: $!"; }
        my $timed=0;
        $SIG{ALRM}=sub {
            $timed=1; print STDERR "\nDCCI_DIAG_TIMEOUT: isolated test exceeded its time limit\n";
            kill "TERM",$pid;
            $SIG{ALRM}=sub { kill "KILL",$pid; };
            alarm 2;
        };
        alarm $seconds;
        my $wait;
        do { $wait=waitpid($pid,0); } while ($wait<0 && $!==EINTR);
        my $status=$?; alarm 0;
        exit($timed ? 124 : ($status & 127 ? 128+($status & 127) : $status >> 8));
    ' "$seconds" "$@" > "$output" 2>&1
    status=$?
    printf '\nExit status: %s\n' "$status" >> "$output"
    if [[ "$status" -eq 0 ]]; then printf 'PASS: %s\n' "$(basename "$output")" >> "$report"
    else printf 'FAIL or unavailable: %s (exit %s); see its exact error.\n' "$(basename "$output")" "$status" >> "$report"; fi
    return 0
}
{
    echo 'DCC-I / Poise Audio — macOS load diagnostics'
    date -u '+Collected: %Y-%m-%d %H:%M:%S UTC'
    "$tools_dir/sw_vers" 2>&1 || true
    printf 'Shell architecture: '; uname -m
    printf 'Apple Silicon hardware: '; "$tools_dir/sysctl" -n hw.optional.arm64 2>&1 || true
    printf 'Shell translated by Rosetta: '; "$tools_dir/sysctl" -n sysctl.proc_translated 2>&1 || true
    printf '\nThese tests inspect binaries and instantiate DCC-I outside the DAW.\n'
    printf 'They do not connect an audio device or open the plugin editor.\n'
    printf 'A passing factory probe is not a full REAPER/LUNA compatibility test.\n'
} > "$report"

inventory_bundle() {
    local label="$1" bundle="$2" executable binary
    [[ -d "$bundle" ]] || return
    {
        printf '\n%s: %s\n' "$label" "$bundle"
        "$plist_tool" -c 'Print :CFBundleIdentifier' "$bundle/Contents/Info.plist" 2>&1 || true
        "$plist_tool" -c 'Print :CFBundleShortVersionString' "$bundle/Contents/Info.plist" 2>&1 || true
        executable="$("$plist_tool" -c 'Print :CFBundleExecutable' "$bundle/Contents/Info.plist" 2>/dev/null)"
        [[ -n "$executable" && "$executable" != */* ]] || executable=DCC-I
        binary="$bundle/Contents/MacOS/$executable"
        if [[ -f "$binary" ]]; then
            "$tools_dir/file" "$binary" 2>&1 || true
            "$tools_dir/lipo" -archs "$binary" 2>&1 || true
            "$tools_dir/shasum" -a 256 "$binary" 2>&1 || true
            "$tools_dir/otool" -L "$binary" 2>&1 || true
        else printf 'Executable missing: %s\n' "$binary"; fi
        "$tools_dir/codesign" --verify --deep --strict --verbose=2 "$bundle" 2>&1 || true
        printf 'Bundle quarantine (if present):\n'
        "$tools_dir/xattr" -p com.apple.quarantine "$bundle" 2>&1 || true
        if [[ "$bundle" == *.component ]]; then
            "$plist_tool" -c 'Print :AudioComponents' "$bundle/Contents/Info.plist" 2>&1 || true
        fi
    } >> "$report_dir/Binary-inventory.txt"
}
for base in "$installed_root/Library/Audio/Plug-Ins" "$user_dir/Library/Audio/Plug-Ins"; do
    inventory_bundle AU "$base/Components/DCC-I.component"
    inventory_bundle VST3 "$base/VST3/DCC-I.vst3"
done
inventory_bundle Standalone "$installed_root/Applications/DCC-I.app"
for app in "$installed_root"/Applications/REAPER*.app "$installed_root/Applications/LUNA.app"; do
    inventory_bundle DAW "$app"
done
for binary in "$installed_root/Library/Application Support/Poise Audio/DCC-I/DCCIScanWorker" \
              "$installed_root/Library/Application Support/REAPER/UserPlugins/reaper_dcci.dylib" \
              "$user_dir/Library/Application Support/REAPER/UserPlugins/reaper_dcci.dylib"; do
    [[ -f "$binary" ]] || continue
    {
        printf '\nHelper/extension: %s\n' "$binary"
        "$tools_dir/file" "$binary" 2>&1 || true
        "$tools_dir/lipo" -archs "$binary" 2>&1 || true
        "$tools_dir/otool" -L "$binary" 2>&1 || true
        "$tools_dir/codesign" --verify --strict --verbose=2 "$binary" 2>&1 || true
    } >> "$report_dir/Binary-inventory.txt"
done
if [[ -f "$script_dir/Check-DCC-I.command" ]]; then
    bash "$script_dir/Check-DCC-I.command" "$source_dir" "${installed_root:-/}" > "$report_dir/Installation-check.txt" 2>&1 || true
fi

# A short native sample supplies the actual running Code Type (native/Intel),
# not merely the architectures compiled into a universal DAW application.
processes="$("$tools_dir/pgrep" -x 'REAPER|reaper|LUNA|reaper_host.*' 2>/dev/null || true)"
process_count=0
for pid in $processes; do
    [[ "$pid" =~ ^[0-9]+$ ]] || continue
    process_count=$((process_count+1)); [[ "$process_count" -le 6 ]] || break
    bounded 6 "$report_dir/Process-$pid-sample-output.tmp" "$tools_dir/sample" "$pid" 1 1 -file "$report_dir/Process-$pid-sample.tmp"
    if [[ -f "$report_dir/Process-$pid-sample.tmp" ]]; then
        LC_ALL=C grep -E '^(Process:|Path:|Identifier:|Version:|Code Type:|Platform:|Parent Process:)' \
            "$report_dir/Process-$pid-sample.tmp" > "$report_dir/Process-$pid.txt" || true
        rm -f "$report_dir/Process-$pid-sample.tmp" "$report_dir/Process-$pid-sample-output.tmp"
    else mv "$report_dir/Process-$pid-sample-output.tmp" "$report_dir/Process-$pid.txt"; fi
done
printf '\nRunning host processes sampled: %s\n' "$process_count" >> "$report"

# Only matching registration/cache lines are collected, never full preferences
# or any project/audio file. Portable REAPER resource folders are not inferred.
for cache in "$user_dir/Library/Application Support/REAPER"/reaper-auplugins*.ini \
             "$user_dir/Library/Application Support/REAPER"/reaper-vstplugins*.ini; do
    [[ -f "$cache" && ! -L "$cache" ]] || continue
    {
        printf '\nCache: %s\n' "$(basename "$cache")"
        LC_ALL=C grep -Ei 'DCC[-_ ]?I|DccI|PsAu|Poise Audio|OpenConsole' "$cache" | head -n 60 | cut -c 1-4000 || true
    } >> "$report_dir/REAPER-registration.txt"
done

probe_source="$report_dir/dcci-load-probe.cpp"
cat > "$probe_source" <<'DCCI_LOAD_PROBE_SOURCE'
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
DCCI_LOAD_PROBE_SOURCE
architectures=()
for cpu in arm64 x86_64; do
    if "$tools_dir/arch" "-$cpu" "$tools_dir/true" > "$report_dir/Probes/CPU-$cpu.txt" 2>&1; then
        architectures+=("$cpu")
        printf 'Executable test architecture available: %s\n' "$cpu" >> "$report"
    else printf 'Test architecture unavailable: %s (see CPU-%s.txt).\n' "$cpu" "$cpu" >> "$report"; fi
done
compile_args=()
for cpu in "${architectures[@]}"; do compile_args+=(-arch "$cpu"); done
probe="$report_dir/dcci-load-probe"
if [[ "${#architectures[@]}" -gt 0 ]]; then
    bounded 45 "$report_dir/Probes/Build-probe.txt" "$tools_dir/xcrun" clang++ -x objective-c++ -std=c++17 \
        "${compile_args[@]}" "$probe_source" -framework Cocoa -o "$probe"
fi
for cpu in "${architectures[@]}"; do
    # AudioComponent registration/validation is distinct from bundle loading.
    bounded 15 "$report_dir/Probes/AU-registration-$cpu.txt" "$tools_dir/arch" "-$cpu" "$tools_dir/auval" -a
    for scope in system user; do
        if [[ "$scope" == system ]]; then base="$installed_root/Library/Audio/Plug-Ins"; else base="$user_dir/Library/Audio/Plug-Ins"; fi
        au="$base/Components/DCC-I.component"
        vst3="$base/VST3/DCC-I.vst3"
        if [[ -d "$au" ]]; then
            au_type="$("$plist_tool" -c 'Print :AudioComponents:0:type' "$au/Contents/Info.plist" 2>/dev/null)"
            subtype="$("$plist_tool" -c 'Print :AudioComponents:0:subtype' "$au/Contents/Info.plist" 2>/dev/null)"
            manufacturer="$("$plist_tool" -c 'Print :AudioComponents:0:manufacturer' "$au/Contents/Info.plist" 2>/dev/null)"
            if [[ "$au_type" =~ ^[[:alnum:]]{4}$ && "$subtype" =~ ^[[:alnum:]]{4}$ && "$manufacturer" =~ ^[[:alnum:]]{4}$ ]]; then
                bounded 35 "$report_dir/Probes/AU-validation-$scope-$cpu.txt" "$tools_dir/arch" "-$cpu" "$tools_dir/auval" -v "$au_type" "$subtype" "$manufacturer"
            else printf 'AU validation skipped for %s: invalid/missing component identity; see Binary-inventory.txt.\n' "$scope" >> "$report"; fi
            if [[ -x "$probe" ]]; then
                bounded "$probe_timeout" "$report_dir/Probes/AU-bundle-$scope-$cpu.txt" "$tools_dir/arch" "-$cpu" "$probe" --au-bundle "$au"
            fi
        fi
        if [[ -d "$vst3" && -x "$probe" ]]; then
            bounded "$probe_timeout" "$report_dir/Probes/VST3-factory-$scope-$cpu.txt" "$tools_dir/arch" "-$cpu" "$probe" --vst3 "$vst3"
        fi
    done
    # Keep the registration report focused on DCC-I/OpenConsole, including
    # an explicit absence message when the system cannot enumerate DCC-I.
    registration="$report_dir/Probes/AU-registration-$cpu.txt"
    if LC_ALL=C grep -Ei 'DccI|PsAu|DCC-I|OpenConsole' "$registration" > "$registration.filtered"; then
        printf '\nDCC-I/OpenConsole registration entries above.\n' >> "$registration.filtered"
    else printf 'No DCC-I/OpenConsole entry was reported. Original auval output (bounded):\n' > "$registration.filtered"
         tail -n 30 "$registration" >> "$registration.filtered"; fi
    mv "$registration.filtered" "$registration"
done
rm -f "$probe" "$probe_source"
cat >> "$report" <<'GUIDANCE'

LUNA: use a standard Insert. In Settings > Plug-Ins, enable the tested AU/VST3
format, turn Ignore off for DCC-I, and clear browser search/category filters.
"Scanned" is LUNA's usable status; "Rejected" indicates a failed scan.
AU/VST3 load results must be read together with the running DAW's Code Type.
A missing Intel/ARM slice, a loader dependency error, AU validation failure,
or a failed createInstance/initialize stage require different fixes.
The factory probe does not exercise the editor, audio rendering or DAW APIs.

Attach this ZIP, the exact REAPER error, and a screenshot of DCC-I's LUNA
Plug-In Manager row (Format, Status, Ignore). State whether DCC-I itself
fails as a DAW insert, or a different effect fails inside DCC-I.
GUIDANCE
if "$tools_dir/ditto" -c -k --sequesterRsrc --keepParent "$report_dir" "$report_dir.zip"; then
    printf '\nLoad diagnostics saved:\n%s.zip\nAttach that ZIP with the exact REAPER load message.\n' "$report_dir"
else printf 'ZIP creation failed. Reports are here: %s\n' "$report_dir" >&2; exit 1; fi
