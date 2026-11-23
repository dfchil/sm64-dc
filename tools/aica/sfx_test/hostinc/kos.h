/* sfx_test's host build: what src/pc/audio/sm64_aicaflow.c takes from KOS besides g2 (mapped to the
 * host backend's bus there). */
#ifndef SFX_TEST_HOST_KOS_H
#define SFX_TEST_HOST_KOS_H
#include <stdint.h>
#include <stdlib.h>
void thd_sleep(int ms);
void thd_pass(void);
/* KOS's memalign (macOS has none); free() releases it. */
static inline void *sfx_test_memalign(size_t alignment, size_t size) {
    void *p = NULL;
    return posix_memalign(&p, alignment, size) == 0 ? p : NULL;
}
#define memalign sfx_test_memalign
#endif
