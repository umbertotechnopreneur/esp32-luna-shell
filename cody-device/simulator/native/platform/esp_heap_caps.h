#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

// Capability bits are host admission identities, not physical RAM measurements.
enum {
    MALLOC_CAP_INTERNAL = 1U << 0,
    MALLOC_CAP_8BIT = 1U << 1,
    MALLOC_CAP_SPIRAM = 1U << 2,
};

static inline int cody_host_heap_caps_supported(uint32_t capabilities)
{
    const uint32_t supported = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT | MALLOC_CAP_SPIRAM;
    return !(capabilities & ~supported) &&
        !((capabilities & MALLOC_CAP_INTERNAL) && (capabilities & MALLOC_CAP_SPIRAM));
}

// size: Bytes requested by the original settings executor.
// capabilities: Host-supported request for internal byte-addressable storage.
// Exception: Returns nullptr for unsupported capabilities or allocation failure.
static inline void *heap_caps_malloc(size_t size, uint32_t capabilities)
{
    return cody_host_heap_caps_supported(capabilities) ? malloc(size) : NULL;
}

// pointer: Original host allocation, which is retained on failure.
static inline void *heap_caps_realloc(void *pointer, size_t size, uint32_t capabilities)
{
    return cody_host_heap_caps_supported(capabilities) ? realloc(pointer, size) : NULL;
}

// pointer: Allocation returned by heap_caps_malloc; nullptr is allowed.
// Exception: None.
static inline void heap_caps_free(void *pointer) { free(pointer); }
