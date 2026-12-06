/* PocketRecast: system functions other games than Bloodborne call that the runtime did not have,
 * matched by bare NID (any game's library numbering). Behaviour follows shadPS4's HLE (GPL-2.0-or-later). */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "runtime.h"

/* libkernel: the thread destructor and atexit settings libc registers at start; kept, not acted on
 * (the runtime runs no PS4 thread destructors). */
static uintptr_t thread_dtors;
static ABI void guest_set_thread_dtors(uintptr_t dtor) { thread_dtors=dtor; }
static ABI void *guest_set_thread_atexit_count(int32_t count) { (void)count; return NULL; }
static ABI void *guest_set_thread_atexit_report(int32_t report) { (void)report; return NULL; }

/* libSceLibcInternalExt: where the heap tracer finds libc's mspace tables: zeroed tables of our own. */
typedef struct { uint64_t size; uint32_t flag, get_segment_info; uint64_t *mspace_atomic_id_mask, *mstate_table; } HeapTraceInfo;
static uint64_t mspace_atomic_id_mask, mstate_table[64];
static ABI int32_t guest_libc_heap_get_trace_info(HeapTraceInfo *info) {
    if (!info) return 0;
    info->mspace_atomic_id_mask=&mspace_atomic_id_mask;
    info->mstate_table=mstate_table;
    info->get_segment_info=0;
    return 0;
}

/* libkernel: the flexible memory the game was configured with (448 MiB, the PS4 default shadPS4 reports). */
static ABI int32_t guest_configured_flexible_memory_size(uint64_t *size) {
    if (!size) return (int32_t)0x80020016; /* EINVAL */
    *size=448ull<<20;
    return 0;
}

static const struct { const char *nid; void *function; } extras[]={
    {"rNhWz+lvOMU",(void *)guest_set_thread_dtors},          /* _sceKernelSetThreadDtors */
    {"pB-yGZ2nQ9o",(void *)guest_set_thread_atexit_count},   /* _sceKernelSetThreadAtexitCount */
    {"WhCc1w3EhSI",(void *)guest_set_thread_atexit_report},  /* _sceKernelSetThreadAtexitReport */
    {"NWtTN10cJzE",(void *)guest_libc_heap_get_trace_info},  /* sceLibcHeapGetTraceInfo */
    {"n1-v6FgU7MQ",(void *)guest_configured_flexible_memory_size}, /* sceKernelConfiguredFlexibleMemorySize */
};

uintptr_t runtime_extra_resolve(const char *name) {
    const char *hash=strchr(name,'#');
    const size_t n=hash ? (size_t)(hash-name) : strlen(name);
    for (size_t i=0;i<sizeof(extras)/sizeof(*extras);++i)
        if (strlen(extras[i].nid)==n && !strncmp(extras[i].nid,name,n)) return (uintptr_t)extras[i].function;
    return 0;
}
