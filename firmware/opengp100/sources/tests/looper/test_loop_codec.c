#include "looper/loop_codec.h"

#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { kFrames = 40 * 2000 };
static int16_t s_in[kFrames * 2], s_out[kFrames * 2];
static uint8_t s_packed[kFrames / 40 * 42];

/* Returns how far the noise lies below the signal, in dB. */
static double round_trip(unsigned channels)
{
    gp100_loop_codec_t codec;
    double signal = 0.0, noise = 1e-9;

    gp100_loop_codec_reset(&codec);
    for (unsigned b = 0u; b < kFrames / 40; ++b) gp100_loop_encode_block(&codec, channels, s_in + b * 40u * channels, s_packed + b * 21u * channels);
    gp100_loop_codec_reset(&codec);
    for (unsigned b = 0u; b < kFrames / 40; ++b) gp100_loop_decode_block(&codec, channels, s_packed + b * 21u * channels, s_out + b * 40u * channels);
    for (unsigned i = 0u; i < kFrames * channels; ++i) {
        signal += (double)s_in[i] * s_in[i];
        noise += pow(s_in[i] - s_out[i], 2);
    }
    return 10.0 * log10(signal / noise + 1e-9);
}

int main(void)
{
    gp100_loop_codec_t codec;

    assert(gp100_loop_bytes(0u, 2u) == 0u && gp100_loop_bytes(1u, 1u) == 21u && gp100_loop_bytes(40u, 2u) == 42u && gp100_loop_bytes(41u, 2u) == 84u);
    assert(gp100_loop_bytes(4013100u, 1u) == 2106888u);

    for (unsigned i = 0u; i < kFrames; ++i) {       /* chords that ring out, another one on the other side */
        const double t = i / 44100.0, d = exp(-3.0 * fmod(t, 0.5));
        s_in[2u * i] = (int16_t)(9000.0 * d * (sin(6.2832 * 110.0 * t) + sin(6.2832 * 277.2 * t) + 0.3 * sin(6.2832 * 2217.0 * t)));
        s_in[2u * i + 1u] = (int16_t)(9000.0 * d * (sin(6.2832 * 82.4 * t) + 0.5 * sin(6.2832 * 659.3 * t)));
    }
    assert(round_trip(2u) > 40.0 && round_trip(1u) > 30.0);

    memset(s_in, 0, sizeof(s_in));                  /* silence stays (nearly) silent */
    (void)round_trip(2u);
    for (unsigned i = 0u; i < kFrames * 2u; ++i) assert(abs(s_out[i]) <= 2);

    srand(1);                                       /* the worst there is must not run away */
    for (unsigned i = 0u; i < kFrames * 2u; ++i) s_in[i] = (int16_t)(rand() % 2 != 0 ? 32767 : -32768);
    assert(round_trip(2u) > 0.0);
    for (unsigned i = 0u; i < kFrames; ++i) s_in[i] = i / 50u % 2u != 0u ? 32767 : -32768;
    assert(round_trip(1u) > 10.0);

    for (unsigned i = 0u; i < sizeof(s_packed); ++i) s_packed[i] = (uint8_t)rand();      /* damaged data: anything but a crash */
    gp100_loop_codec_reset(&codec);
    for (unsigned b = 0u; b < kFrames / 40; ++b) gp100_loop_decode_block(&codec, 2u, s_packed + b * 42u, s_out + b * 80u);
    return 0;
}
