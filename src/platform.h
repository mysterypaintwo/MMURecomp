// Which console this is built for (none: a computer).
#pragma once

#if defined(__SWITCH__) || defined(__SWITCH2__)
#define MMU_SWITCH 1
#elif defined(__ORBIS__)  // set by cmake/PS4Toolchain.cmake
#define MMU_PS4 1
#elif defined(__PROSPERO__)  // set by the PS5 SDK's compiler
#define MMU_PS5 1
#endif
#if defined(MMU_PS4) || defined(MMU_PS5)
#define MMU_PLAYSTATION 1
#endif
#if defined(MMU_SWITCH) || defined(MMU_PLAYSTATION)
#define MMU_ANY_CONSOLE 1
#endif

#include <stddef.h>
#include <stdint.h>
#include <sys/stat.h>

static inline uint64_t rt_stat_size(const struct stat* st) {
#if defined(MMU_PS4)
    // The SDK declares st_mode too large: the system puts the size 8 bytes before st_size.
    return *(const uint64_t*)((const char*)st + 72);
#else
    return (uint64_t)st->st_size;
#endif
}

#ifdef __cplusplus
extern "C" {
#endif
// Where a console keeps the logs and mmu_port.ini; set by main() before anything
// else runs. Empty on computers (mmu_port.ini is in the game folder there).
extern char rt_data_dir[512];

#if defined(MMU_PLAYSTATION)
// playstation.c
void rt_playstation_init(void);            // first thing in main()
void* rt_playstation_memory(size_t size);  // zeroed, or NULL
int rt_playstation_run(int (*entry)(void));  // on a thread with a large stack
#endif
#ifdef __cplusplus
}
#endif
