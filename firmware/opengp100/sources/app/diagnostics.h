#ifndef GP100_DIAGNOSTICS_H
#define GP100_DIAGNOSTICS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* What only the main loop (application.c) knows. */
typedef struct
{
    uint32_t passes;
    uint32_t longest_pass;       /* in cycles, since the peaks were reset */
    uint32_t audio_tries;
    uint8_t audio_failed_step;
    bool audio_running;
} gp100_diagnostics_loop_t;

/* The reply to OG edit DIAGNOSTICS; its layout is described in diagnostics.c. Returns its size, 0 = `capacity` is too small. */
size_t GP100_DiagnosticsRead(uint8_t *out, size_t capacity, bool resetPeaks, const gp100_diagnostics_loop_t *loop);

#endif
