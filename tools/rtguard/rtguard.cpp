// rtguard - finds memory allocation, locking, file and other system calls made on the audio thread.
//
// Preloaded into a host (macOS: DYLD_INSERT_LIBRARIES, Linux: LD_PRELOAD). The host marks its call into the plug-in's
// audio callback with rtguard_enter() / rtguard_leave() (looked up with dlsym, so the host also runs without the
// library). While a thread is inside that bracket, every intercepted call is counted, and the first ones keep their
// call stack. rtguard_report() prints them; only stacks that pass through a module whose path contains the filter
// given to rtguard_set_filter() (the plug-in's file name) are counted as the plug-in's own, the others are listed
// apart as the host's.
#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <execinfo.h>
#include <fcntl.h>
#include <pthread.h>
#include <semaphore.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <malloc/malloc.h>
#include <os/lock.h>
#endif

namespace {
// no thread_local here: malloc is called before thread-local storage exists. One audio thread is watched at a time.
std::atomic<int> g_depth{0};
std::atomic<pthread_t> g_thread{};
std::atomic<int> g_busy{0};
constexpr int kMaxEvents = 256, kFrames = 32, kKey = 8;
// one record per distinct call site (the kind of call and the first frames of its stack), with a count
struct Event { const char* what; int n; long count; void* frames[kFrames]; };
Event g_events[kMaxEvents];
std::atomic<int> g_count{0};
std::atomic<long> g_total{0}, g_lost{0};
char g_filter[512] = "";
char g_scope[256] = "";  // a symbol: calls whose stack passes through it are "inside the scope" (the plug-in's own callback)

inline void hit(const char* what) {
    if (g_depth.load(std::memory_order_relaxed) <= 0) return;
    if (!pthread_equal(pthread_self(), g_thread.load(std::memory_order_relaxed))) return;
    if (g_busy.exchange(1)) return;
    g_total.fetch_add(1, std::memory_order_relaxed);
    void* fr[kFrames];
    const int n = backtrace(fr, kFrames);
    const int used = g_count.load(std::memory_order_relaxed);
    int found = -1;
    for (int i = 0; i < used && found < 0; ++i) {
        if (g_events[i].what != what) continue;
        bool same = true;
        for (int k = 1; k < kKey && k < n && k < g_events[i].n; ++k) same &= g_events[i].frames[k] == fr[k];
        if (same) found = i;
    }
    if (found >= 0) ++g_events[found].count;
    else if (used < kMaxEvents) {
        Event& e = g_events[used];
        e.what = what; e.n = n; e.count = 1;
        std::memcpy(e.frames, fr, sizeof(void*) * size_t(n));
        g_count.store(used + 1, std::memory_order_relaxed);
    } else g_lost.fetch_add(1, std::memory_order_relaxed);
    g_busy = 0;
}
bool inPlugin(const Event& e) {
    if (!g_filter[0]) return true;
    for (int k = 0; k < e.n; ++k) {
        Dl_info d;
        if (dladdr(e.frames[k], &d) && d.dli_fname && std::strstr(d.dli_fname, g_filter)) return true;
    }
    return false;
}
bool inScope(const Event& e) {
    if (!g_scope[0]) return true;
    for (int k = 0; k < e.n; ++k) {
        Dl_info d;
        if (dladdr(e.frames[k], &d) && d.dli_sname && std::strstr(d.dli_sname, g_scope)) return true;
    }
    return false;
}
}  // namespace

extern "C" {
__attribute__((visibility("default"))) void rtguard_enter() { g_thread = pthread_self(); ++g_depth; }
__attribute__((visibility("default"))) void rtguard_leave() { --g_depth; }
__attribute__((visibility("default"))) void rtguard_set_filter(const char* s) { std::snprintf(g_filter, sizeof g_filter, "%s", s ? s : ""); }
__attribute__((visibility("default"))) void rtguard_set_scope(const char* s) { std::snprintf(g_scope, sizeof g_scope, "%s", s ? s : ""); }
__attribute__((visibility("default"))) void rtguard_reset() { g_count = 0; g_total = 0; g_lost = 0; }
// returns the number of calls attributed to the plug-in; prints every recorded call
__attribute__((visibility("default"))) long rtguard_report(FILE* out) {
    g_busy = 1;
    const int n = g_count.load();
    long plugin = 0, host = 0, scope = 0;
    for (int i = 0; i < n; ++i) {
        const bool own = inPlugin(g_events[i]), sc = own && inScope(g_events[i]);
        (own ? plugin : host) += g_events[i].count;
        if (sc) scope += g_events[i].count;
        std::fprintf(out, "  [%s] %s x %ld\n", sc ? "PLUG-IN, INSIDE SCOPE" : own ? "PLUG-IN, wrapper" : "host", g_events[i].what, g_events[i].count);
        for (int k = 1; k < g_events[i].n && k < 14; ++k) {
            Dl_info d;
            if (dladdr(g_events[i].frames[k], &d) && d.dli_sname)
                std::fprintf(out, "      %s  (%s)\n", d.dli_sname, d.dli_fname ? std::strrchr(d.dli_fname, '/') + 1 : "?");
            else
                std::fprintf(out, "      %p\n", g_events[i].frames[k]);
        }
    }
    std::fprintf(out, "rtguard: %ld calls in the audio callback at %d call sites: %ld from the plug-in (%ld inside '%s'), %ld from the host, %ld not classified\n",
                 g_total.load(), n, plugin, scope, g_scope, host, g_lost.load());
    g_busy = 0;
    return (g_scope[0] ? scope : plugin) + g_lost.load();
}
}

#if defined(__APPLE__)
// ---- macOS: the dyld interpose table
#define RG_WRAP(ret, name, params, args, label)                         \
    static ret rg_##name params { hit(label); return name args; }       \
    __attribute__((used, section("__DATA,__interpose"))) static const struct { const void* r; const void* o; } \
        rg_interpose_##name = {(const void*) &rg_##name, (const void*) &name};
#define RG_WRAP_VOID(name, params, args, label)                         \
    static void rg_##name params { hit(label); name args; }             \
    __attribute__((used, section("__DATA,__interpose"))) static const struct { const void* r; const void* o; } \
        rg_interpose_##name = {(const void*) &rg_##name, (const void*) &name};

RG_WRAP(void*, malloc, (size_t s), (s), "malloc")
RG_WRAP(void*, calloc, (size_t a, size_t b), (a, b), "calloc")
RG_WRAP(void*, realloc, (void* p, size_t s), (p, s), "realloc")
static void rg_free(void* p) { if (p) hit("free"); free(p); }
__attribute__((used, section("__DATA,__interpose"))) static const struct { const void* r; const void* o; } rg_interpose_free = {(const void*) &rg_free, (const void*) &free};
RG_WRAP(int, posix_memalign, (void** p, size_t a, size_t s), (p, a, s), "posix_memalign")
RG_WRAP(void*, aligned_alloc, (size_t a, size_t s), (a, s), "aligned_alloc")
RG_WRAP(void*, malloc_zone_malloc, (malloc_zone_t* z, size_t s), (z, s), "malloc_zone_malloc")
RG_WRAP_VOID(malloc_zone_free, (malloc_zone_t* z, void* p), (z, p), "malloc_zone_free")
RG_WRAP(int, pthread_mutex_lock, (pthread_mutex_t* m), (m), "pthread_mutex_lock")
RG_WRAP(int, pthread_mutex_trylock, (pthread_mutex_t* m), (m), "pthread_mutex_trylock")
RG_WRAP(int, pthread_rwlock_rdlock, (pthread_rwlock_t* m), (m), "pthread_rwlock_rdlock")
RG_WRAP(int, pthread_rwlock_wrlock, (pthread_rwlock_t* m), (m), "pthread_rwlock_wrlock")
RG_WRAP(int, pthread_cond_wait, (pthread_cond_t* c, pthread_mutex_t* m), (c, m), "pthread_cond_wait")
RG_WRAP(int, pthread_cond_timedwait, (pthread_cond_t* c, pthread_mutex_t* m, const struct timespec* t), (c, m, t), "pthread_cond_timedwait")
RG_WRAP_VOID(os_unfair_lock_lock, (os_unfair_lock_t l), (l), "os_unfair_lock_lock")
RG_WRAP(int, sem_wait, (sem_t* s), (s), "sem_wait")
RG_WRAP(int, usleep, (useconds_t u), (u), "usleep")
RG_WRAP(int, nanosleep, (const struct timespec* a, struct timespec* b), (a, b), "nanosleep")
RG_WRAP(ssize_t, read, (int f, void* b, size_t n), (f, b, n), "read")
RG_WRAP(ssize_t, write, (int f, const void* b, size_t n), (f, b, n), "write")
RG_WRAP(int, close, (int f), (f), "close")
RG_WRAP(FILE*, fopen, (const char* p, const char* m), (p, m), "fopen")
RG_WRAP(void*, mmap, (void* a, size_t l, int p, int f, int d, off_t o), (a, l, p, f, d, o), "mmap")
static int rg_open(const char* p, int fl, ...) {
    hit("open");
    va_list v; va_start(v, fl); const int mode = (fl & O_CREAT) ? va_arg(v, int) : 0; va_end(v);
    return open(p, fl, mode);
}
__attribute__((used, section("__DATA,__interpose"))) static const struct { const void* r; const void* o; } rg_interpose_open = {(const void*) &rg_open, (const void*) &open};

#else
// ---- Linux: symbols of the same name, the real ones found with RTLD_NEXT
namespace {
template <class F> F real(const char* n) { return reinterpret_cast<F>(dlsym(RTLD_NEXT, n)); }
// dlsym may itself call calloc: a small static arena serves the allocations made before the real ones are known
alignas(16) char g_arena[1 << 16]; size_t g_arenaUsed = 0;
void* arena(size_t s) { s = (s + 15) & ~size_t(15); if (g_arenaUsed + s > sizeof g_arena) return nullptr; void* p = g_arena + g_arenaUsed; g_arenaUsed += s; return p; }
bool fromArena(void* p) { return p >= g_arena && p < g_arena + sizeof g_arena; }
thread_local int t_resolving = 0;
}
#define RG_REAL(ret, name, params) static ret (*r)params = nullptr; if (!r) { ++t_resolving; r = real<ret (*)params>(#name); --t_resolving; }
extern "C" {
void* malloc(size_t s) { if (t_resolving) return arena(s); RG_REAL(void*, malloc, (size_t)); hit("malloc"); return r(s); }
void* calloc(size_t a, size_t b) {
    if (t_resolving) { void* p = arena(a * b); if (p) std::memset(p, 0, a * b); return p; }
    RG_REAL(void*, calloc, (size_t, size_t)); hit("calloc"); return r(a, b);
}
void* realloc(void* p, size_t s) { RG_REAL(void*, realloc, (void*, size_t)); hit("realloc"); return r(p, s); }
void free(void* p) { if (fromArena(p)) return; RG_REAL(void, free, (void*)); if (p) hit("free"); r(p); }
int posix_memalign(void** p, size_t a, size_t s) { RG_REAL(int, posix_memalign, (void**, size_t, size_t)); hit("posix_memalign"); return r(p, a, s); }
void* aligned_alloc(size_t a, size_t s) { RG_REAL(void*, aligned_alloc, (size_t, size_t)); hit("aligned_alloc"); return r(a, s); }
int pthread_mutex_lock(pthread_mutex_t* m) { RG_REAL(int, pthread_mutex_lock, (pthread_mutex_t*)); hit("pthread_mutex_lock"); return r(m); }
int pthread_mutex_trylock(pthread_mutex_t* m) { RG_REAL(int, pthread_mutex_trylock, (pthread_mutex_t*)); hit("pthread_mutex_trylock"); return r(m); }
int pthread_rwlock_rdlock(pthread_rwlock_t* m) { RG_REAL(int, pthread_rwlock_rdlock, (pthread_rwlock_t*)); hit("pthread_rwlock_rdlock"); return r(m); }
int pthread_rwlock_wrlock(pthread_rwlock_t* m) { RG_REAL(int, pthread_rwlock_wrlock, (pthread_rwlock_t*)); hit("pthread_rwlock_wrlock"); return r(m); }
int pthread_cond_wait(pthread_cond_t* c, pthread_mutex_t* m) { RG_REAL(int, pthread_cond_wait, (pthread_cond_t*, pthread_mutex_t*)); hit("pthread_cond_wait"); return r(c, m); }
int sem_wait(sem_t* s) { RG_REAL(int, sem_wait, (sem_t*)); hit("sem_wait"); return r(s); }
int usleep(useconds_t u) { RG_REAL(int, usleep, (useconds_t)); hit("usleep"); return r(u); }
int nanosleep(const struct timespec* a, struct timespec* b) { RG_REAL(int, nanosleep, (const struct timespec*, struct timespec*)); hit("nanosleep"); return r(a, b); }
ssize_t read(int f, void* b, size_t n) { RG_REAL(ssize_t, read, (int, void*, size_t)); hit("read"); return r(f, b, n); }
ssize_t write(int f, const void* b, size_t n) { RG_REAL(ssize_t, write, (int, const void*, size_t)); hit("write"); return r(f, b, n); }
int close(int f) { RG_REAL(int, close, (int)); hit("close"); return r(f); }
FILE* fopen(const char* p, const char* m) { RG_REAL(FILE*, fopen, (const char*, const char*)); hit("fopen"); return r(p, m); }
int open(const char* p, int fl, ...) {
    va_list v; va_start(v, fl); const int mode = (fl & O_CREAT) ? va_arg(v, int) : 0; va_end(v);
    RG_REAL(int, open, (const char*, int, ...)); hit("open"); return r(p, fl, mode);
}
void* mmap(void* a, size_t l, int p, int f, int d, off_t o) { RG_REAL(void*, mmap, (void*, size_t, int, int, int, off_t)); hit("mmap"); return r(a, l, p, f, d, o); }
}
#endif
