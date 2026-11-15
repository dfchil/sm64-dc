/* pc-endjinn host build only (pc_endjinn.mk puts this directory first on the include path):
 * pc-endjinn's KOS shim <kos.h>, plus the few KOS calls SM64's shared platform code uses that the
 * shim does not provide. */
#ifndef SM64_PC_ENDJINN_KOS_COMPAT_H
#define SM64_PC_ENDJINN_KOS_COMPAT_H

#include_next <kos.h>
#include <arch/timer.h>

#ifndef MAPLE_FUNC_MEMCARD
#define MAPLE_FUNC_MEMCARD 0x02000000u
#endif
#ifndef O_META
#define O_META 0
#endif
#ifndef FILEHND_INVALID
#define FILEHND_INVALID (-1)
#endif
/* Older pc-endjinn shims name neither: their header has no UV clamp (it is ignored there), and
 * depth.write is a plain on/off. */
#ifndef PVR_UVCLAMP_U
#define PVR_UVCLAMP_V 1
#define PVR_UVCLAMP_U 2
#endif
#ifndef PVR_DEPTHWRITE_DISABLE
#define PVR_DEPTHWRITE_DISABLE 0
#endif
#ifndef PVR_DEPTHWRITE_ENABLE
#define PVR_DEPTHWRITE_ENABLE 1
#endif

/* Newer pc-endjinn declares these two itself: SM64's own under other names, either way. */
static inline uint64_t sm64_timer_us_gettime64(void) {
    return timer_ns_gettime64() / 1000u;
}
static inline uint64_t sm64_timer_ms_gettime64(void) {
    return timer_ns_gettime64() / 1000000u;
}
#define timer_us_gettime64 sm64_timer_us_gettime64
#define timer_ms_gettime64 sm64_timer_ms_gettime64
/* KOS's memalign (macOS has none); free() releases it. */
#include <stdlib.h>
static inline void *sm64_memalign(size_t alignment, size_t size) {
    void *p = NULL;
    return posix_memalign(&p, alignment, size) == 0 ? p : NULL;
}
#define memalign sm64_memalign
static inline ssize_t fs_total(file_t f) {
    off_t here = fs_tell(f), end = fs_seek(f, 0, SEEK_END);
    fs_seek(f, here, SEEK_SET);
    return (ssize_t) end;
}

#endif
