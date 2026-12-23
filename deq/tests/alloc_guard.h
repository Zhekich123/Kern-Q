#pragma once
// Wrapper around the global operator new: inside ScopedForbid any allocation on this thread counts as a violation.
#include <atomic>

namespace allocguard
{
extern thread_local bool forbid;
extern std::atomic<int> violations;

struct ScopedForbid
{
    ScopedForbid() { forbid = true; }
    ~ScopedForbid() { forbid = false; }
};
} // namespace allocguard
