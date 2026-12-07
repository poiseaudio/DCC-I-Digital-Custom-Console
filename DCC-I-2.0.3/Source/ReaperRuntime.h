#pragma once

// The bridge's telemetry is runtime data, never an FX parameter edit. Both
// binaries use this small, local-only protocol off their audio callbacks.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include "ReaperRuntimeFiles.h"
#include <fstream>
#include <string>
#include <type_traits>
#if defined(_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace ReaperRuntime
{
inline constexpr const char* parameterPrefix = "DCC-I Runtime ";
inline constexpr std::uint32_t magic = 0x44434352, version = 1;
inline std::uint64_t now()
{
    return static_cast<std::uint64_t> (std::chrono::duration_cast<std::chrono::milliseconds>
        (std::chrono::system_clock::now().time_since_epoch()).count());
}
struct Status
{
    std::uint32_t signature = magic, protocol = version;
    std::uint64_t heartbeat = 0, acknowledged = 0;
    std::int32_t track = 0, project = 0;
    double db = 0, pan = 0;
    std::uint32_t solo = 0, mute = 0;
};
struct Request
{
    std::uint32_t signature = magic, protocol = version;
    std::uint64_t sequence = 0, created = 0;
    std::uint32_t mask = 0, linked = 0;
    double db = 0, pan = 0;
    std::uint32_t solo = 0, mute = 0;
};
static_assert (std::is_trivially_copyable_v<Status> && sizeof (Status) == 56);
static_assert (std::is_trivially_copyable_v<Request> && sizeof (Request) == 56);
inline bool validToken (const std::string& token)
{
    return (token.size() == 32 || token.size() == 36)
        && std::all_of (token.begin(), token.end(), [] (unsigned char c)
        { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F') || c == '-'; });
}
inline Path root()
{
   #if DCCI_TEST_FILES
    if (const auto* path = std::getenv ("DCCI_BRIDGE_TEST_ROOT"); path != nullptr && *path != '\0')
        return pathFromUtf8 (path);
   #endif
   #if defined(_WIN32)
    if (const auto* path = std::getenv ("APPDATA")) return Path (path) / "Poise Audio" / "DCC-I" / "ReaperBridge";
   #elif defined(__APPLE__)
    if (const auto* path = std::getenv ("HOME")) return Path (path) / "Library" / "Application Support" / "Poise Audio" / "DCC-I" / "ReaperBridge";
   #else
    if (const auto* path = std::getenv ("XDG_CONFIG_HOME")) return Path (path) / "Poise Audio" / "DCC-I" / "ReaperBridge";
    if (const auto* path = std::getenv ("HOME")) return Path (path) / ".config" / "Poise Audio" / "DCC-I" / "ReaperBridge";
   #endif
    return {};
}
inline Path file (const Path& directory, const std::string& token, bool status)
{
    if (directory.empty() || ! validToken (token)) return {};
    return directory / (token + (status ? ".status" : ".request"));
}
inline bool valid (const Status& data)
{
    return data.signature == magic && data.protocol == version && data.track > 0 && data.track <= 16384
        && data.project > 0 && data.project <= 128 && data.solo <= 1 && data.mute <= 1
        && std::isfinite (data.db) && data.db >= -100 && data.db <= 12
        && std::isfinite (data.pan) && data.pan >= -1 && data.pan <= 1;
}
inline bool valid (const Request& data)
{
    return data.signature == magic && data.protocol == version && data.mask <= 31 && data.linked <= 1
        && data.solo <= 1 && data.mute <= 1 && std::isfinite (data.db) && std::isfinite (data.pan)
        && data.db >= -60 && data.db <= 12 && data.pan >= -1 && data.pan <= 1;
}
template <typename Data> bool read (const Path& path, Data& result)
{
    if (path.empty()) return false;
    std::ifstream stream (path.c_str(), std::ios::binary);
    Data data;
    if (! stream.read (reinterpret_cast<char*> (&data), sizeof (data)) || stream.peek() != std::char_traits<char>::eof() || ! valid (data))
        return false;
    result = data;
    return true;
}
template <typename Data> bool write (const Path& path, const Data& data)
{
    if (path.empty()) return false;
    if (! createParents (path)) return false;
    auto temporary = path; temporary += ".new";
    {
        std::ofstream stream (temporary.c_str(), std::ios::binary | std::ios::trunc);
        stream.write (reinterpret_cast<const char*> (&data), sizeof (data));
        stream.close();
        if (! stream) { removeFile (temporary); return false; }
    }
   #if defined(_WIN32)
    const bool ok = MoveFileExW (temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
   #elif defined(__APPLE__) || defined(DCCI_TEST_POSIX_RUNTIME_FILES)
    const bool ok = replaceFile (temporary, path);
   #else
    std::error_code error;
    std::filesystem::rename (temporary, path, error);
    const bool ok = ! error;
   #endif
    if (! ok) removeFile (temporary);
    return ok;
}
inline bool live (std::uint64_t time, std::uint64_t current)
{ return time != 0 && time <= current + 1000 && (time >= current || current - time < 1800); }
inline void remove (const Path& directory, const std::string& token)
{
    for (bool status : { false, true })
    {
        const auto path = file (directory, token, status);
        if (path.empty()) continue;
        removeFile (path);
        auto temporary = path; temporary += ".new";
        removeFile (temporary);
    }
}
}
