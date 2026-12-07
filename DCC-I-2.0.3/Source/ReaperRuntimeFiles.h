#pragma once

#include <string>
#include <utility>

// libc++ filesystem needs macOS 10.15. Keep the Mac bridge's small set of
// operations on POSIX APIs that exist on Sierra; retain the Windows backend.
#if defined(__APPLE__) || defined(DCCI_TEST_POSIX_RUNTIME_FILES)
 #include <cerrno>
 #include <cstdio>
 #include <sys/stat.h>
 #include <unistd.h>
#else
 #include <filesystem>
#endif

namespace ReaperRuntime
{
#if defined(__APPLE__) || defined(DCCI_TEST_POSIX_RUNTIME_FILES)
class Path
{
public:
    Path() = default;
    Path (const char* value) : text (value != nullptr ? value : "") {}
    Path (std::string value) : text (std::move (value)) {}
    bool empty() const noexcept { return text.empty(); }
    const char* c_str() const noexcept { return text.c_str(); }
    const std::string& string() const noexcept { return text; }
    Path& operator+= (const char* suffix) { text += suffix; return *this; }
    Path parent_path() const
    {
        const auto end = text.find_last_of ('/');
        return end == std::string::npos ? Path {} : Path (text.substr (0, end == 0 ? 1 : end));
    }
    friend Path operator/ (const Path& parent, const std::string& child)
    {
        if (parent.empty()) return Path (child);
        return Path (parent.text + (parent.text.back() == '/' ? "" : "/") + child);
    }
private:
    std::string text;
};
inline Path pathFromUtf8 (const std::string& value) { return Path (value); }
inline bool createParents (const Path& file)
{
    const auto directory = file.parent_path().string();
    if (directory.empty() || directory.find ('\0') != std::string::npos) return false;
    struct stat existing {};
    if (::stat (directory.c_str(), &existing) == 0) return S_ISDIR (existing.st_mode);
    if (errno != ENOENT) return false;
    // mkdir/EEXIST alone also succeeds for a regular file. Check that every
    // existing prefix is a directory, including when another writer creates it.
    for (std::size_t end = 1; end <= directory.size(); ++end)
    {
        if (end != directory.size() && directory[end] != '/') continue;
        const auto prefix = directory.substr (0, end);
        if (::mkdir (prefix.c_str(), 0777) != 0 && errno != EEXIST) return false;
        struct stat info {};
        if (::stat (prefix.c_str(), &info) != 0 || ! S_ISDIR (info.st_mode)) return false;
    }
    return true;
}
inline void removeFile (const Path& file) noexcept
{
    if (! file.empty()) (void) ::unlink (file.c_str());
}
inline bool replaceFile (const Path& temporary, const Path& destination) noexcept
{ return ::rename (temporary.c_str(), destination.c_str()) == 0; }
#else
using Path = std::filesystem::path;
inline Path pathFromUtf8 (const std::string& value) { return std::filesystem::u8path (value); }
inline bool createParents (const Path& file)
{
    std::error_code error;
    std::filesystem::create_directories (file.parent_path(), error);
    return ! error;
}
inline void removeFile (const Path& file)
{
    if (file.empty()) return;
    std::error_code error;
    std::filesystem::remove (file, error);
}
#endif
}
