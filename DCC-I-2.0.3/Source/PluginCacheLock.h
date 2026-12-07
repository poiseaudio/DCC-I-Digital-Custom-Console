#pragma once
#include "PluginRegistry.h"

#if JUCE_WINDOWS
 #include <windows.h>
#else
 #include <fcntl.h>
 #include <sys/file.h>
 #include <unistd.h>
#endif

// Keep this file in place during cache resets: removing a locked inode would
// let another process write a stale registry over the reset. Each open is a
// separate lock, including scans launched by two channels in the same DAW.
class PluginCacheLock final
{
public:
    PluginCacheLock()
    {
        if (! DCCIFiles::supportDirectory().createDirectory())
            return;
        const auto path = DCCIFiles::supportDirectory().getChildFile ("scan.lock");
       #if JUCE_WINDOWS
        handle = CreateFileW (path.getFullPathName().toWideCharPointer(), GENERIC_READ | GENERIC_WRITE,
                              0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
       #else
        handle = ::open (path.getFullPathName().toRawUTF8(), O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (handle >= 0 && ::flock (handle, LOCK_EX | LOCK_NB) != 0)
        {
            ::close (handle);
            handle = -1;
        }
       #endif
    }
    ~PluginCacheLock()
    {
       #if JUCE_WINDOWS
        if (locked()) CloseHandle (handle);
       #else
        if (locked()) { ::flock (handle, LOCK_UN); ::close (handle); }
       #endif
    }
    bool locked() const noexcept
    {
       #if JUCE_WINDOWS
        return handle != INVALID_HANDLE_VALUE;
       #else
        return handle >= 0;
       #endif
    }
private:
   #if JUCE_WINDOWS
    HANDLE handle = INVALID_HANDLE_VALUE;
   #else
    int handle = -1;
   #endif
    JUCE_DECLARE_NON_COPYABLE (PluginCacheLock)
};
