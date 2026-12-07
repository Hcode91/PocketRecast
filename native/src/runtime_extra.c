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

/* libc string functions whose PS4 code uses SSE4.2 string instructions (PCMPESTRI/PCMPISTRI) the Rebuild Tool cannot
 * translate: host versions stand in for the guest functions (guest_cpu_override; bb-prepare lists their addresses in
 * host-overrides.txt). Same results as the C standard functions; strnlen_s is C11 Annex K (0 for a null pointer). */
static ABI void *libc_memchr(const void *s, int c, size_t n) { return memchr(s,c,n); }
static ABI char *libc_strchr(const char *s, int c) { return strchr(s,c); }
static ABI size_t libc_strlen(const char *s) { return strlen(s); }
static ABI int libc_strncmp(const char *a, const char *b, size_t n) { return strncmp(a,b,n); }
static ABI char *libc_strncpy(char *d, const char *s, size_t n) { return strncpy(d,s,n); }
static ABI size_t libc_strnlen_s(const char *s, size_t n) { return s ? strnlen(s,n) : 0; }
static ABI char *libc_strrchr(const char *s, int c) { return strrchr(s,c); }
static const struct { const char *nid; void *function; } libc_overrides[]={
    {"8u8lPzUEq+U",(void *)libc_memchr}, {"ob5xAW4ln-0",(void *)libc_strchr}, {"j4ViWNHEgww",(void *)libc_strlen},
    {"aesyjrHVWy4",(void *)libc_strncmp}, {"6sJWiWSRuqk",(void *)libc_strncpy}, {"DQbtGaBKlaw",(void *)libc_strnlen_s},
    {"9yDWMxEFdJU",(void *)libc_strrchr},
};
void *runtime_libc_override(const char *nid) {
    for (size_t i=0;i<sizeof(libc_overrides)/sizeof(*libc_overrides);++i)
        if (!strcmp(libc_overrides[i].nid,nid)) return libc_overrides[i].function;
    return NULL;
}
