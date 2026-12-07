// Poise Audio DCC-I: optional REAPER control bridge for VST3 and AU.
// ABI and imported API signatures follow Cockos' extension SDK.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include "ReaperRuntime.h"

struct ReaProject;
struct MediaTrack;
struct reaper_plugin_info_t
{
    int caller_version;
    void* hwnd_main;
    int (*Register) (const char*, void*);
    void* (*GetFunc) (const char*);
};
namespace
{
struct Api
{
    ReaProject* (*EnumProjects) (int, char*, int) = nullptr;
    int (*CountTracks) (ReaProject*) = nullptr;
    MediaTrack* (*GetTrack) (ReaProject*, int) = nullptr;
    MediaTrack* (*GetMasterTrack) (ReaProject*) = nullptr;
    int (*TrackFX_GetCount) (MediaTrack*) = nullptr;
    int (*TrackFX_GetNumParams) (MediaTrack*, int) = nullptr;
    bool (*TrackFX_GetParamName) (MediaTrack*, int, int, char*, int) = nullptr;
    double (*TrackFX_GetParamNormalized) (MediaTrack*, int, int) = nullptr;
    const void* (*TrackFX_GetFXGUID) (MediaTrack*, int) = nullptr;
    double (*GetMediaTrackInfo_Value) (MediaTrack*, const char*) = nullptr;
    double (*CSurf_OnVolumeChangeEx) (MediaTrack*, double, bool, bool) = nullptr;
    double (*CSurf_OnPanChangeEx) (MediaTrack*, double, bool, bool) = nullptr;
    bool (*CSurf_OnSoloChangeEx) (MediaTrack*, int, bool) = nullptr;
    bool (*CSurf_OnMuteChangeEx) (MediaTrack*, int, bool) = nullptr;
    void (*SetOnlyTrackSelected) (MediaTrack*) = nullptr;
    void (*SelectProjectInstance) (ReaProject*) = nullptr;
    MediaTrack* (*SetMixerScroll) (MediaTrack*) = nullptr;
};
Api api;
int (*registerCallback) (const char*, void*) = nullptr;
std::chrono::steady_clock::time_point nextScan;
ReaperRuntime::Path runtimeDirectory;
struct FxState
{
    std::uint64_t sequence = 0, lastPublish = 0;
    std::string token;
    ReaperRuntime::Status status;
};
std::map<std::string, FxState> fxStates;

void scanTrack (ReaProject* owner, int projectNumber, MediaTrack* track, int trackNumber, std::set<std::string>& seen)
{
    if (! track) return;
    for (int fx = 0; fx < api.TrackFX_GetCount (track); ++fx)
    {
        std::string token; int linkParameter = -1;
        for (int p = 0; p < api.TrackFX_GetNumParams (track, fx); ++p)
        {
            char name[128] {};
            if (! api.TrackFX_GetParamName (track, fx, p, name, sizeof name)) continue;
            if (std::strncmp (name, ReaperRuntime::parameterPrefix, std::strlen (ReaperRuntime::parameterPrefix)) == 0)
                token = name + std::strlen (ReaperRuntime::parameterPrefix);
            if (std::strcmp (name, "DCC-I Fader Link") == 0) linkParameter = p;
            // Automation slots follow the private endpoint. Do not query their
            // dynamic titles on every track-order scan.
            if (linkParameter >= 0 && ReaperRuntime::validToken (token)) break;
        }
        if (! ReaperRuntime::validToken (token) || linkParameter < 0) continue;
        std::string key;
        if (const auto* guid = api.TrackFX_GetFXGUID (track, fx)) key.assign (static_cast<const char*> (guid), 16);
        else key = std::to_string (reinterpret_cast<std::uintptr_t> (track)) + ":" + std::to_string (fx);
        seen.insert (key);
        auto& state = fxStates[key];
        if (state.token != token)
        {
            if (! state.token.empty()) ReaperRuntime::remove (runtimeDirectory, state.token);
            state = {}; state.token = token;
        }
        ReaperRuntime::Request request;
        const auto now = ReaperRuntime::now();
        if (! ReaperRuntime::read (ReaperRuntime::file (runtimeDirectory, token, false), request)
            || ! ReaperRuntime::live (request.created, now))
        {
            // A busy UI can temporarily stop its lease. Keep acknowledged
            // commands while this same FX still exists, so resuming dispatch
            // cannot replay a mixer edit and dirty an otherwise idle project.
            ReaperRuntime::removeFile (ReaperRuntime::file (runtimeDirectory, token, true));
            state.status = {}; state.lastPublish = 0;
            continue;
        }
        if (request.sequence > state.sequence)
        {
            // Mixer writes represent real user actions. Idle feedback, track
            // order, heartbeat and acknowledgements never edit FX parameters.
            if (request.linked != 0 && api.TrackFX_GetParamNormalized (track, fx, linkParameter) >= .5)
            {
                if ((request.mask & 1) != 0)
                    api.CSurf_OnVolumeChangeEx (track, request.db <= -59.99 ? 0 : std::pow (10.0, request.db / 20.0), false, false);
                if ((request.mask & 2) != 0) api.CSurf_OnPanChangeEx (track, request.pan, false, false);
                if ((request.mask & 4) != 0) api.CSurf_OnSoloChangeEx (track, static_cast<int> (request.solo), false);
                if ((request.mask & 8) != 0) api.CSurf_OnMuteChangeEx (track, static_cast<int> (request.mute), false);
            }
            if ((request.mask & 16) != 0)
            {
                api.SelectProjectInstance (owner); api.SetOnlyTrackSelected (track);
                if (api.SetMixerScroll) api.SetMixerScroll (track);
            }
            state.sequence = request.sequence;
        }
        ReaperRuntime::Status status;
        status.track = trackNumber; status.project = projectNumber; status.acknowledged = state.sequence;
        const auto gain = api.GetMediaTrackInfo_Value (track, "D_VOL");
        status.db = gain > 0 ? std::clamp (20 * std::log10 (gain), -100.0, 12.0) : -100.0;
        status.pan = std::clamp (api.GetMediaTrackInfo_Value (track, "D_PAN"), -1.0, 1.0);
        status.solo = api.GetMediaTrackInfo_Value (track, "I_SOLO") != 0 ? 1u : 0u;
        status.mute = api.GetMediaTrackInfo_Value (track, "B_MUTE") != 0 ? 1u : 0u;
        const auto& old = state.status;
        if (status.track != old.track || status.project != old.project || status.acknowledged != old.acknowledged
            || status.db != old.db || status.pan != old.pan || status.solo != old.solo || status.mute != old.mute
            || now - state.lastPublish >= 500)
        {
            status.heartbeat = now;
            if (ReaperRuntime::write (ReaperRuntime::file (runtimeDirectory, token, true), status))
            { state.status = status; state.lastPublish = now; }
        }
    }
}
void onTimer()
{
    const auto now = std::chrono::steady_clock::now();
    if (now < nextScan) return;
    nextScan = now + std::chrono::milliseconds (50);
    std::set<std::string> seen;
    for (int p = 0; p < 128; ++p)
    {
        auto* owner = api.EnumProjects (p, nullptr, 0); if (! owner) break;
        for (int t = 0; t < std::min (16383, api.CountTracks (owner)); ++t) scanTrack (owner, p + 1, api.GetTrack (owner, t), t + 1, seen);
        if (api.GetMasterTrack) scanTrack (owner, p + 1, api.GetMasterTrack (owner), 16384, seen);
    }
    for (auto i = fxStates.begin(); i != fxStates.end();)
        if (! seen.count (i->first))
        { ReaperRuntime::remove (runtimeDirectory, i->second.token); i = fxStates.erase (i); }
        else ++i;
}
}
#if defined(_WIN32)
#define DCCI_EXPORT __declspec(dllexport)
#else
#define DCCI_EXPORT __attribute__((visibility("default")))
#endif
extern "C" DCCI_EXPORT int ReaperPluginEntry (void*, reaper_plugin_info_t* rec)
{
    if (! rec)
    {
        if (registerCallback) registerCallback ("-timer", reinterpret_cast<void*> (onTimer));
        registerCallback = nullptr; api = {};
        for (const auto& entry : fxStates)
        {
            ReaperRuntime::removeFile (ReaperRuntime::file (runtimeDirectory, entry.second.token, true));
        }
        fxStates.clear(); return 0;
    }
    if (rec->caller_version != 0x20E || ! rec->Register || ! rec->GetFunc) return 0;
    Api candidate;
    #define IMPORT(name) candidate.name = reinterpret_cast<decltype(candidate.name)> (rec->GetFunc (#name)); if (! candidate.name) return 0
    IMPORT (EnumProjects); IMPORT (CountTracks); IMPORT (GetTrack);
    IMPORT (TrackFX_GetCount); IMPORT (TrackFX_GetNumParams); IMPORT (TrackFX_GetParamName);
    IMPORT (TrackFX_GetParamNormalized); IMPORT (TrackFX_GetFXGUID);
    IMPORT (GetMediaTrackInfo_Value); IMPORT (CSurf_OnVolumeChangeEx); IMPORT (CSurf_OnPanChangeEx);
    IMPORT (CSurf_OnSoloChangeEx); IMPORT (CSurf_OnMuteChangeEx); IMPORT (SetOnlyTrackSelected); IMPORT (SelectProjectInstance);
    #undef IMPORT
    candidate.GetMasterTrack = reinterpret_cast<decltype(candidate.GetMasterTrack)> (rec->GetFunc ("GetMasterTrack"));
    candidate.SetMixerScroll = reinterpret_cast<decltype(candidate.SetMixerScroll)> (rec->GetFunc ("SetMixerScroll"));
    api = candidate; nextScan = {}; runtimeDirectory = ReaperRuntime::root(); fxStates.clear();
    if (! rec->Register ("timer", reinterpret_cast<void*> (onTimer))) { api = {}; return 0; }
    registerCallback = rec->Register; return 1;
}
