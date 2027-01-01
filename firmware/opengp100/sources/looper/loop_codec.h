#ifndef GP100_LOOP_CODEC_H
#define GP100_LOOP_CODEC_H

/* How a saved loop is packed: 16-bit samples in 4.2 bits each. The next sample is predicted from the last four, with weights that adapt (sign-LMS,
 * as in the "Quite OK Audio" format), and the error is stored in 4 bits times one of 16 scales.
 *
 * A block holds 40 frames: for each channel 21 bytes, that is two slices of 21 half bytes (the high half first): the scale, then 20 errors. The
 * last block is filled up with silence. Nothing starts anew between blocks: read a loop from its beginning.
 *
 * Pedal and app run this same file (gp100mods/fxbuilder/native). */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GP100_LOOP_BLOCK_FRAMES 40u
#define GP100_LOOP_BLOCK_BYTES 21u      /* per channel */

/* `info` of a GP100_USER_STORE_TYPE_LOOP entry, little endian; what is not named here is 0. */
enum {
    GP100_LOOP_INFO_CODEC = 0,          /* GP100_LOOP_CODEC_LMS4 */
    GP100_LOOP_INFO_CHANNELS = 1,       /* 1 or 2, left first */
    GP100_LOOP_INFO_POSITION = 2,       /* gp100_looper_position_t: where it plays. After the effects a mono loop sounds on both sides */
    GP100_LOOP_INFO_FLAGS = 3,          /* bit 0: the end joins the beginning without a fade (a loop cut to the beat) */
    GP100_LOOP_INFO_RATE = 4,           /* u32 */
    GP100_LOOP_INFO_FRAMES = 8,         /* u32 */
    GP100_LOOP_INFO_TEMPO = 12          /* u16, BPM of the drums it was recorded with, 0 = none */
};
#define GP100_LOOP_CODEC_LMS4 1u
#define GP100_LOOP_FLAG_SEAMLESS 1u

typedef struct gp100_loop_lms {
    int32_t history[4];
    int32_t weight[4];
} gp100_loop_lms_t;

typedef struct gp100_loop_codec {
    gp100_loop_lms_t channel[2];
} gp100_loop_codec_t;

void gp100_loop_codec_reset(gp100_loop_codec_t *codec);
/* One block: 40 * channels samples and 21 * channels bytes. */
void gp100_loop_encode_block(gp100_loop_codec_t *codec, unsigned channels, const int16_t *samples, uint8_t *bytes);
void gp100_loop_decode_block(gp100_loop_codec_t *codec, unsigned channels, const uint8_t *bytes, int16_t *samples);
uint32_t gp100_loop_bytes(uint32_t frames, unsigned channels);

#ifdef __cplusplus
}
#endif

#endif
