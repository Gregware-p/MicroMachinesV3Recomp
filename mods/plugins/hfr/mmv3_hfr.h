#ifndef MMV3_HFR_H
#define MMV3_HFR_H

#include <stdint.h>

#define MMV3_HFR_PACKAGE "mmv3.high-frame-rate"
#define MMV3_HFR_FEATURE "high-frame-rate"
#define MMV3_HFR_MAX_MULTIPLE 20

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    MMV3_HFR_OFF,
    MMV3_HFR_RESTAURANT,
    MMV3_HFR_ALL,
    MMV3_HFR_SMOOTH
} Mmv3HfrMode;

/* Written while the session is stopped, immutable from guest boot until
 * renderer teardown. No environment variable can enable this feature. */
typedef struct {
    Mmv3HfrMode mode;
    int multiple;
    int races;
    int menus;
} Mmv3HfrOptions;

extern Mmv3HfrOptions mmv3_hfr;

/* Title-local runtime adapters. Timing signals are advisory only. */
uint64_t mmv3_hfr_audio_until(void);
uint64_t mmv3_hfr_wait_since(void);
struct GpuRenderBackend;
int mmv3_hfr_defer_upload(const struct GpuRenderBackend *backend, int x, int y, int w, int h);

void mmv3_hfr_begin_session(void);
int mmv3_hfr_apply(int netplay, int has_title_gates);
static inline int mmv3_hfr_interpolating(void) {
    return mmv3_hfr.mode == MMV3_HFR_SMOOTH;
}

#ifdef __cplusplus
}
#endif
#endif
