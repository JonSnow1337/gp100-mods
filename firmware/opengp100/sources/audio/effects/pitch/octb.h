#ifndef GP100_OCTB_H
#define GP100_OCTB_H

#include "audio/dsp/audio_biquad.h"

#include <stdint.h>

#define GP100_OCTB_UNITY_LEVEL 99.0f
#define GP100_OCTB_MAX_LEVEL 150.0f

typedef struct gp100_octb {
    gp100_biquad_channel_state_t tracker[2];
    float oct1[3];
    float oct2[3];
    float input_bias[2];
    float tracker_bias;
    float detector_reference;
    float positive_peak;
    float negative_peak;
    float switch_feedback;
    float oct1_bias;
    float output_bias[2];
    float gate;
    float levels[3];
    uint16_t samples_since_edge;
    uint8_t divider;
    bool armed;
    bool active;
} gp100_octb_t;

void gp100_octb_reset(gp100_octb_t *state, const float levels[3]);
void gp100_octb_process(gp100_octb_t *state, const float controls[4],
                         float *stereo, size_t frames, bool enabled);

#endif
