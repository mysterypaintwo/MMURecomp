// malloc, free and the rest for PS4 (see playstation.c): dlmalloc over
// rt_ps4_morecore.
#include <stddef.h>
#include <stdint.h>

void* rt_ps4_morecore(intptr_t increment);

#define HAVE_MMAP 0
#define HAVE_MREMAP 0
#define MORECORE rt_ps4_morecore
#define MORECORE_CONTIGUOUS 1
#define MORECORE_CANNOT_TRIM 1
#define USE_LOCKS 1
#define malloc_getpagesize ((size_t)16384)
#define NO_MALLINFO 1
#define NO_MALLOC_STATS 1
#include "../third_party/dlmalloc/malloc.c"

void* aligned_alloc(size_t alignment, size_t size) { return memalign(alignment, size); }
