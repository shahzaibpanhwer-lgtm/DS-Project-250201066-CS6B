// ChessTrie - peak memory of the current process
//
// Returns the most RAM this process has held at once (its "peak resident
// set size"), in bytes, or 0 if the platform gives no way to read it.
// Operating-system calls only; nothing chess-specific.

#ifndef CHESSTRIE_MEMORY_H
#define CHESSTRIE_MEMORY_H

#include <cstddef>

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN   // keeps windows.h from clashing with winsock2.h
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <psapi.h>
#else
#  include <sys/resource.h>
#endif

namespace chesstrie {

inline size_t peak_memory_bytes() {
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS pmc;
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc)))
        return static_cast<size_t>(pmc.PeakWorkingSetSize);
    return 0;
#else
    struct rusage usage;
    if (getrusage(RUSAGE_SELF, &usage) != 0) return 0;
#  if defined(__APPLE__)
    return static_cast<size_t>(usage.ru_maxrss);          // macOS: bytes
#  else
    return static_cast<size_t>(usage.ru_maxrss) * 1024;   // Linux: kilobytes
#  endif
#endif
}

}  // namespace chesstrie

#endif  // CHESSTRIE_MEMORY_H
