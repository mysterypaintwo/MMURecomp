// What PS4 and PS5 need besides SDL: memory, system modules, a large stack and,
// on PS4, corrections for the OpenOrbis SDK. See docs/TECHNICAL.md "PS4 and PS5".
#include "platform.h"

#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

int32_t sceKernelAllocateMainDirectMemory(size_t size, size_t align, int32_t type, off_t* physical);
int32_t sceKernelMapDirectMemory(void** address, size_t size, int32_t prot, int32_t flags, off_t physical,
                                 size_t align);
int32_t sceKernelReleaseDirectMemory(off_t physical, size_t size);

enum { kAlign = 2 * 1024 * 1024, kCpuReadWrite = 3, kCachedMemory = 0 /* WB_ONION */ };

static void* map_direct(size_t size) {
    // The kernel library keeps objects of its own at 0x200000000, where mappings
    // without a wish would also go. Ask for addresses far above that.
    static uintptr_t next = 0x1000000000u;
    off_t physical = 0;
    void* address = (void*)next;
    size = (size + kAlign - 1) & ~(size_t)(kAlign - 1);
    if (sceKernelAllocateMainDirectMemory(size, kAlign, kCachedMemory, &physical) != 0) return NULL;
    if (sceKernelMapDirectMemory(&address, size, kCpuReadWrite, 0, physical, kAlign) != 0) {
        sceKernelReleaseDirectMemory(physical, size);
        return NULL;
    }
    next = (uintptr_t)address + size + kAlign;
    return address;
}

#if defined(MMU_PS5)
#include <sys/mman.h>

void rt_playstation_init(void) {}

void* rt_playstation_memory(size_t size) {
    void* p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (p != MAP_FAILED) return p;
    p = map_direct(size);
    if (p) memset(p, 0, size);
    return p;
}
#else  // PS4
#include <errno.h>
#include <sys/syscall.h>
#include <time.h>

void* rt_playstation_memory(size_t size) {
    void* p = map_direct(size);
    if (p) memset(p, 0, size);
    return p;
}

// ---- The C heap. The SDK's malloc reserves memory in a way that retail
// consoles refuse, so malloc and its relatives are dlmalloc's (ps4_heap.c), on
// a block of direct memory.
void* rt_ps4_morecore(intptr_t increment) {
    enum { kHeapSize = 256 * 1024 * 1024 };
    static char* base = NULL;
    static size_t used = 0;
    if (!base) {
        base = (char*)map_direct(kHeapSize);
        if (!base) return (void*)-1;
    }
    if (increment < 0 || (size_t)increment > kHeapSize - used) return (void*)-1;
    void* p = base + used;
    used += (size_t)increment;
    return p;
}

// ---- Corrections, put in place of the originals by the linker (--wrap, see
// cmake/PS4Toolchain.cmake). The SDK's headers have Linux values and types,
// but these functions are the system's, which comes from FreeBSD.

// Linux clock numbers to FreeBSD's. Unchanged, CLOCK_MONOTONIC (1) would be the
// CPU time used by the process: the game would run at the wrong speed.
int __real_clock_gettime(clockid_t id, struct timespec* time);
int __wrap_clock_gettime(clockid_t id, struct timespec* time) {
    switch (id) {
    case CLOCK_MONOTONIC:
    case CLOCK_MONOTONIC_RAW:
    case CLOCK_MONOTONIC_COARSE:
    case CLOCK_BOOTTIME: id = 4; break;
    case CLOCK_PROCESS_CPUTIME_ID: id = 15; break;
    case CLOCK_THREAD_CPUTIME_ID: id = 14; break;
    default: id = 0; break;
    }
    return __real_clock_gettime(id, time);
}

// The system's pthread_once_t has 16 bytes, the SDK's 4.
int __wrap_pthread_once(pthread_once_t* once, void (*init)(void)) {
    int* done = (int*)once;
    if (__atomic_load_n(done, __ATOMIC_ACQUIRE) == 2) return 0;
    int none = 0;
    if (__atomic_compare_exchange_n(done, &none, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        init();
        __atomic_store_n(done, 2, __ATOMIC_RELEASE);
        return 0;
    }
    while (__atomic_load_n(done, __ATOMIC_ACQUIRE) != 2) sched_yield();  // another thread is at it
    return 0;
}

// The C++ runtime tells threads apart with the system call gettid. The SDK's
// syscall always fails: all threads would look the same, and two that reach a
// static variable's initialisation together would abort the program.
long syscall(long number, ...) {
    if (number == SYS_gettid) return (long)((uintptr_t)pthread_self() & 0x7fffffff);
    errno = ENOSYS;
    return -1;
}

// A PS4 app that simply ends counts as crashed: ask the system to close it.
int32_t sceSystemServiceLoadExec(const char* path, const char* const* argv);
int32_t sceKernelUsleep(uint32_t microseconds);
_Noreturn void _exit(int status);
_Noreturn void __wrap_exit(int status) {
    fflush(NULL);
    sceSystemServiceLoadExec("exit", NULL);
    for (int i = 0; i < 100; ++i) sceKernelUsleep(100000);
    _exit(status);
}

// ---- start
uint32_t sceSysmoduleLoadModuleInternal(uint32_t id);
int32_t sceSysmoduleLoadModule(uint16_t id);
int32_t sceCommonDialogInitialize(void);
void* scePthreadSelf(void);
int32_t scePthreadSetaffinity(void* thread, uint64_t cores);

void rt_playstation_init(void) {
    // Calling a system library that is not loaded ends the app without a trace.
    static const uint32_t kModules[] = {
        0x80000010,  // SystemService
        0x80000011,  // UserService
        0x80000022,  // VideoOut
        0x80000001,  // AudioOut
        0x80000024,  // Pad
        0x80000018,  // CommonDialog
    };
    for (size_t i = 0; i < sizeof kModules / sizeof kModules[0]; ++i) sceSysmoduleLoadModuleInternal(kModules[i]);
    sceSysmoduleLoadModule(0x0096);  // ImeDialog: the on-screen keyboard
    sceCommonDialogInitialize();
    // Threads start on their creator's cores: allow all six that apps can use,
    // so that sound does not share one with the game.
    scePthreadSetaffinity(scePthreadSelf(), 0x3f);
}
#endif

static int (*g_entry)(void);
static int g_result;
static void* run_entry(void* unused) {
    (void)unused;
    g_result = g_entry();
    return NULL;
}
int rt_playstation_run(int (*entry)(void)) {
    pthread_t thread;
    pthread_attr_t attr;
    g_entry = entry;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 8 * 1024 * 1024);
    if (pthread_create(&thread, &attr, run_entry, NULL) != 0) return entry();
    pthread_join(thread, NULL);
    return g_result;
}
