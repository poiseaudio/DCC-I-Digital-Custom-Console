#include <array>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <thread>
#include <vector>
#include "../Source/ReaperRuntime.h"

namespace
{
void verify (bool condition, const char* expression, int line)
{
    if (condition) return;
    std::fprintf (stderr, "Bridge check failed at line %d: %s\n", line, expression);
    std::abort();
}
bool fileExists (const ReaperRuntime::Path& path)
{
    std::ifstream stream (path.c_str(), std::ios::binary);
    return stream.good();
}
}
#define CHECK(condition) verify ((condition), #condition, __LINE__)

struct Fx { std::array<double, 14> values {}; std::array<unsigned char, 16> guid {}; bool dcci = true; std::string token; };
struct MediaTrack { std::vector<Fx> fx; double gain = 1, pan = 0; bool solo = false, mute = false; int writes = 0; };
struct ReaProject { std::vector<MediaTrack*> tracks; };
struct reaper_plugin_info_t { int caller_version; void* hwnd_main; int (*Register)(const char*, void*); void* (*GetFunc)(const char*); };
extern "C" int ReaperPluginEntry (void*, reaper_plugin_info_t*);
namespace
{
const char* names[] { "DCC-I Track Index", "DCC-I Project Index", "DCC-I DAW Volume", "DCC-I DAW Pan", "DCC-I DAW Solo", "DCC-I DAW Mute", "DCC-I Bridge Heartbeat", "DCC-I Request Mask", "DCC-I Request Sequence", "DCC-I Output Trim", "DCC-I Pan", "DCC-I Solo", "DCC-I Mute", "DCC-I Fader Link" };
MediaTrack a { { Fx {} } }, b { { Fx {} } }, unrelated { { Fx {} } };
ReaProject project { { &a, &b, &unrelated } };
int parameterWrites = 0; bool projectDirty = false;
void (*timer)() = nullptr; MediaTrack* selected = nullptr; ReaProject* selectedProject = nullptr;
ReaProject* projects (int i, char*, int) { return i == 0 ? &project : nullptr; }
int count (ReaProject* p) { return static_cast<int> (p->tracks.size()); }
MediaTrack* track (ReaProject* p, int i) { return p->tracks.at (static_cast<std::size_t> (i)); }
int fxCount (MediaTrack* t) { return static_cast<int> (t->fx.size()); }
int numParams (MediaTrack*, int) { return 15; }
bool name (MediaTrack* t, int f, int p, char* out, int size) { std::snprintf (out, static_cast<std::size_t> (size), "%s", (t->fx.at (static_cast<std::size_t> (f)).dcci ? (p == 14 ? (std::string (ReaperRuntime::parameterPrefix) + t->fx.at (static_cast<std::size_t> (f)).token).c_str() : names[p]) : "Unrelated plugin")); return true; }
double param (MediaTrack* t, int f, int p) { return t->fx.at (static_cast<std::size_t> (f)).values.at (static_cast<std::size_t> (p)); }
bool set (MediaTrack* t, int f, int p, double v) { ++parameterWrites; projectDirty = true; t->fx.at (static_cast<std::size_t> (f)).values.at (static_cast<std::size_t> (p)) = v; return true; }
const void* guid (MediaTrack* t, int f) { return t->fx.at (static_cast<std::size_t> (f)).guid.data(); }
double value (MediaTrack* t, const char* key)
{ if (! std::strcmp (key, "D_VOL")) return t->gain; if (! std::strcmp (key, "D_PAN")) return t->pan; if (! std::strcmp (key, "I_SOLO")) return t->solo ? 1 : 0; return t->mute ? 1 : 0; }
double volume (MediaTrack* t, double v, bool relative, bool gang) { CHECK (! relative && ! gang); ++t->writes; projectDirty = true; return t->gain = v; }
double pan (MediaTrack* t, double v, bool relative, bool gang) { CHECK (! relative && ! gang); ++t->writes; projectDirty = true; return t->pan = v; }
bool solo (MediaTrack* t, int v, bool gang) { CHECK (! gang); ++t->writes; projectDirty = true; return t->solo = v != 0; }
bool mute (MediaTrack* t, int v, bool gang) { CHECK (! gang); ++t->writes; projectDirty = true; return t->mute = v != 0; }
void focus (MediaTrack* t) { selected = t; }
void focusProject (ReaProject* p) { selectedProject = p; }
int reg (const char* n, void* f) { timer = ! std::strcmp (n, "timer") ? reinterpret_cast<void(*)()> (f) : nullptr; return 1; }
void* getFunc (const char* n)
{
    #define MAP(api, function) if (! std::strcmp (n, api)) return reinterpret_cast<void*> (function)
    MAP ("EnumProjects", projects); MAP ("CountTracks", count); MAP ("GetTrack", track);
    MAP ("TrackFX_GetCount", fxCount); MAP ("TrackFX_GetNumParams", numParams); MAP ("TrackFX_GetParamName", name);
    MAP ("TrackFX_GetParamNormalized", param); MAP ("TrackFX_SetParamNormalized", set); MAP ("TrackFX_GetFXGUID", guid);
    MAP ("GetMediaTrackInfo_Value", value); MAP ("CSurf_OnVolumeChangeEx", volume); MAP ("CSurf_OnPanChangeEx", pan);
    MAP ("CSurf_OnSoloChangeEx", solo); MAP ("CSurf_OnMuteChangeEx", mute); MAP ("SetOnlyTrackSelected", focus); MAP ("SelectProjectInstance", focusProject);
    #undef MAP
    return nullptr;
}
void tick() { std::this_thread::sleep_for (std::chrono::milliseconds (55)); timer(); }
}
int main()
{
    const auto temporaryDirectory = []
    {
        const auto name = "DCCIReaperBridge-" + std::to_string (ReaperRuntime::now());
       #if defined(_WIN32)
        return (std::filesystem::temp_directory_path() / name).string();
       #else
        const auto* root = std::getenv ("TMPDIR");
        return std::string (root != nullptr && *root != '\0' ? root : "/tmp") + "/" + name;
       #endif
    }();
    const auto directory = ReaperRuntime::pathFromUtf8 (temporaryDirectory);
   #if defined(_WIN32)
    _putenv_s ("DCCI_BRIDGE_TEST_ROOT", directory.string().c_str());
   #else
    setenv ("DCCI_BRIDGE_TEST_ROOT", directory.string().c_str(), 1);
   #endif
    a.fx[0].token = "00000000000000000000000000000001";
    b.fx[0].token = "00000000000000000000000000000002";
    a.fx[0].guid[0] = 1; b.fx[0].guid[0] = 2; unrelated.fx[0].guid[0] = 3; unrelated.fx[0].dcci = false;
    ReaperRuntime::Request request; request.created = ReaperRuntime::now();
    const auto send = [&] (const Fx& fx) { CHECK (ReaperRuntime::write (ReaperRuntime::file (directory, fx.token, false), request)); };
    const auto status = [&] (const Fx& fx)
    { ReaperRuntime::Status value; CHECK (ReaperRuntime::read (ReaperRuntime::file (directory, fx.token, true), value)); return value; };
    send (a.fx[0]); send (b.fx[0]);
    reaper_plugin_info_t info { 0x20E, nullptr, reg, getFunc };
    CHECK (ReaperPluginEntry (nullptr, &info) == 1 && timer); timer();
    CHECK (status (a.fx[0]).track == 1 && status (b.fx[0]).track == 2 && status (a.fx[0]).db == 0);
    projectDirty = false;
    const auto firstHeartbeat = status (a.fx[0]).heartbeat;
    for (int i = 0; i < 12; ++i) tick();
    CHECK (status (a.fx[0]).heartbeat > firstHeartbeat && ! projectDirty && parameterWrites == 0);
    // Link's activation alone adopts host state without moving its fader.
    a.fx[0].values[13] = 1; tick(); CHECK (a.gain == 1 && a.writes == 0);
    request.mask = 15; request.sequence = 1; request.linked = 1; request.db = -6; request.pan = .5; request.solo = request.mute = 1;
    request.created = ReaperRuntime::now(); send (a.fx[0]); tick();
    CHECK (std::abs (a.gain - std::pow (10.0, -6.0 / 20)) < 1e-9 && a.pan == .5 && a.solo && a.mute && a.writes == 4 && projectDirty);
    projectDirty = false; tick(); CHECK (a.writes == 4 && ! projectDirty);
    a.gain = .25; a.pan = -.3; a.solo = false; a.mute = false; tick();
    CHECK (std::abs (status (a.fx[0]).db - 20 * std::log10 (.25)) < 1e-9 && std::abs (status (a.fx[0]).pan + .3) < 1e-9);
    CHECK (! projectDirty && parameterWrites == 0);
    request.mask = 16; request.sequence = 2; request.created = ReaperRuntime::now(); send (a.fx[0]); tick();
    CHECK (selected == &a && selectedProject == &project && ! projectDirty);
    std::swap (project.tracks[0], project.tracks[1]); tick(); CHECK (status (a.fx[0]).track == 2 && status (b.fx[0]).track == 1);
    a.fx[0].values[13] = 0; request.mask = 1; request.sequence = 3; request.created = ReaperRuntime::now(); send (a.fx[0]); tick();
    CHECK (a.gain == .25 && a.writes == 4 && ! projectDirty);
    // Invalid and stale runtime files must never edit a mixer or revive a link.
    request.linked = 1; request.sequence = 4; request.created = ReaperRuntime::now() - 2000; send (a.fx[0]); tick();
    CHECK (a.writes == 4 && ! fileExists (ReaperRuntime::file (directory, a.fx[0].token, true)));
    request.created = ReaperRuntime::now(); send (a.fx[0]); tick();
    CHECK (status (a.fx[0]).acknowledged == 4 && a.writes == 4);
    // A temporary plugin UI stall must not replay an already acknowledged edit.
    a.fx[0].values[13] = 1; request.sequence = 5; request.created = ReaperRuntime::now(); send (a.fx[0]); tick();
    CHECK (a.writes == 5 && status (a.fx[0]).acknowledged == 5);
    request.created = ReaperRuntime::now() - 2000; send (a.fx[0]); projectDirty = false; tick();
    CHECK (a.writes == 5 && ! projectDirty && ! fileExists (ReaperRuntime::file (directory, a.fx[0].token, true)));
    a.gain = .8; request.created = ReaperRuntime::now(); send (a.fx[0]); tick();
    CHECK (a.gain == .8 && a.writes == 5 && ! projectDirty && status (a.fx[0]).acknowledged == 5);
    ReaperPluginEntry (nullptr, nullptr); CHECK (! timer);
    CHECK (! fileExists (ReaperRuntime::file (directory, a.fx[0].token, true)));
   #if defined(__APPLE__)
    ReaperRuntime::remove (directory, a.fx[0].token);
    ReaperRuntime::remove (directory, b.fx[0].token);
    CHECK (::rmdir (directory.string().c_str()) == 0);
   #else
    std::filesystem::remove_all (std::filesystem::path (directory.string()));
   #endif
    std::puts ("REAPER bridge passed: runtime identity/order/feedback, idle project stays clean, real mixer edits, no command replay after UI stalls, focus, stale-file rejection and disconnect.");
}
