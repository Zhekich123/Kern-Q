#include "alloc_guard.h"

#include <cstdlib>
#include <new>

namespace allocguard
{
thread_local bool forbid = false;
std::atomic<int> violations { 0 };
} // namespace allocguard

namespace
{
void note() noexcept
{
    if (allocguard::forbid)
        ++allocguard::violations;
}

void* allocAligned (std::size_t n, std::size_t al)
{
    note();
#if defined(_MSC_VER)
    void* p = _aligned_malloc (n ? n : 1, al);
#else
    void* p = std::aligned_alloc (al, ((n ? n : 1) + al - 1) / al * al);
#endif
    if (p == nullptr)
        throw std::bad_alloc();
    return p;
}

void freeAligned (void* p) noexcept
{
#if defined(_MSC_VER)
    _aligned_free (p);
#else
    std::free (p);
#endif
}
} // namespace

void* operator new (std::size_t n)
{
    note();
    if (void* p = std::malloc (n ? n : 1))
        return p;
    throw std::bad_alloc();
}
void* operator new[] (std::size_t n) { return operator new (n); }
void* operator new (std::size_t n, const std::nothrow_t&) noexcept
{
    note();
    return std::malloc (n ? n : 1);
}
void* operator new[] (std::size_t n, const std::nothrow_t& t) noexcept { return operator new (n, t); }
void operator delete (void* p) noexcept { std::free (p); }
void operator delete[] (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }
void operator delete[] (void* p, std::size_t) noexcept { std::free (p); }
void* operator new (std::size_t n, std::align_val_t al) { return allocAligned (n, static_cast<std::size_t> (al)); }
void* operator new[] (std::size_t n, std::align_val_t al) { return allocAligned (n, static_cast<std::size_t> (al)); }
void operator delete (void* p, std::align_val_t) noexcept { freeAligned (p); }
void operator delete[] (void* p, std::align_val_t) noexcept { freeAligned (p); }
void operator delete (void* p, std::size_t, std::align_val_t) noexcept { freeAligned (p); }
void operator delete[] (void* p, std::size_t, std::align_val_t) noexcept { freeAligned (p); }
