#include "loop_codec.h"

enum { kSlice = 20, kScales = 16 };

/* round((n + 1) ^ 2.75) */
static const int16_t s_scale[kScales] = {1, 7, 21, 45, 84, 138, 211, 304, 421, 562, 731, 928, 1157, 1419, 1715, 2048};

void gp100_loop_codec_reset(gp100_loop_codec_t *codec)
{
    for (unsigned channel = 0u; channel < 2u; ++channel) {
        codec->channel[channel] = (gp100_loop_lms_t){{0, 0, 0, 0}, {0, 0, -8192, 16384}};
    }
}

uint32_t gp100_loop_bytes(uint32_t frames, unsigned channels)
{
    return (frames / GP100_LOOP_BLOCK_FRAMES + (frames % GP100_LOOP_BLOCK_FRAMES != 0u ? 1u : 0u)) * GP100_LOOP_BLOCK_BYTES * channels;
}

static int32_t clamp16(int64_t value)
{
    return value > 32767 ? 32767 : value < -32768 ? -32768 : (int32_t)value;
}

static inline int64_t predict(const gp100_loop_lms_t *lms)
{
    return ((int64_t)lms->weight[0] * lms->history[0] + (int64_t)lms->weight[1] * lms->history[1] +
            (int64_t)lms->weight[2] * lms->history[2] + (int64_t)lms->weight[3] * lms->history[3]) >> 13;
}

/* The error that half byte `code` stands for: (code - 7.5) * 15/16 of the scale, rounded away from zero. */
static inline int32_t error_of(int32_t scale, unsigned code)
{
    const int32_t part = (2 * (int32_t)code - 15) * 15 * scale;
    return part < 0 ? -((-part + 16) >> 5) : (part + 16) >> 5;
}

static inline void adapt(gp100_loop_lms_t *lms, int32_t sample, int32_t error)
{
    const uint32_t step = (uint32_t)(error >> 4);

    for (unsigned i = 0u; i < 4u; ++i) {        /* unsigned: damaged data may run over, but the same way everywhere */
        lms->weight[i] = (int32_t)((uint32_t)lms->weight[i] + (lms->history[i] < 0 ? 0u - step : step));
    }
    lms->history[0] = lms->history[1];
    lms->history[1] = lms->history[2];
    lms->history[2] = lms->history[3];
    lms->history[3] = sample;
}

static void put_half(uint8_t *bytes, unsigned at, unsigned value)
{
    bytes[at / 2u] = (uint8_t)(at % 2u == 0u ? value << 4 : bytes[at / 2u] | value);
}

static unsigned get_half(const uint8_t *bytes, unsigned at)
{
    return at % 2u == 0u ? bytes[at / 2u] >> 4 : bytes[at / 2u] & 15u;
}

static void encode_slice(gp100_loop_lms_t *lms, const int16_t *samples, unsigned stride, uint8_t *bytes, unsigned at)
{
    gp100_loop_lms_t best_lms = *lms;
    uint64_t best = UINT64_MAX;
    unsigned best_scale = 0u;
    uint8_t best_code[kSlice] = {0};

    for (unsigned s = 0u; s < kScales; ++s) {
        const int32_t step = 15 * s_scale[s];       /* in sixteenths */
        gp100_loop_lms_t now = *lms;
        uint64_t cost = 0u;
        uint8_t code[kSlice];
        unsigned i;

        for (i = 0u; i < kSlice; ++i) {
            const int32_t wanted = samples[i * stride];
            const int64_t guess = predict(&now);
            const int32_t miss = clamp16(wanted - (guess > 65535 ? 65535 : guess < -65536 ? -65536 : guess));
            int32_t c = miss * 16 / step;

            if (miss < 0 && c * step != miss * 16) {
                --c;                                /* round down, not towards zero */
            }
            c = c < -8 ? 0 : c > 7 ? 15 : c + 8;
            const int32_t error = error_of(s_scale[s], (unsigned)c);
            const int32_t got = clamp16(guess + error);
            const int32_t off = wanted - got;

            cost += (uint64_t)((int64_t)off * off);
            if (cost >= best) {
                break;
            }
            code[i] = (uint8_t)c;
            adapt(&now, got, error);
        }
        if (i < kSlice) {
            continue;
        }
        /* Weights that grow too large would make the next slices overshoot. */
        int64_t size = 0;
        for (i = 0u; i < 4u; ++i) {
            size += (int64_t)now.weight[i] * now.weight[i];
        }
        size = (size >> 18) - 0x8ff;
        if (size > 0) {
            size = size > 0x3fffffff ? 0x3fffffff : size;
            cost += (uint64_t)(size * size);
        }
        if (cost < best) {
            best = cost;
            best_lms = now;
            best_scale = s;
            for (i = 0u; i < kSlice; ++i) {
                best_code[i] = code[i];
            }
        }
    }
    *lms = best_lms;
    put_half(bytes, at, best_scale);
    for (unsigned i = 0u; i < kSlice; ++i) {
        put_half(bytes, at + 1u + i, best_code[i]);
    }
}

void gp100_loop_encode_block(gp100_loop_codec_t *codec, unsigned channels, const int16_t *samples, uint8_t *bytes)
{
    for (unsigned channel = 0u; channel < channels; ++channel) {
        uint8_t *out = bytes + channel * GP100_LOOP_BLOCK_BYTES;
        encode_slice(&codec->channel[channel], samples + channel, channels, out, 0u);
        encode_slice(&codec->channel[channel], samples + channel + kSlice * channels, channels, out, kSlice + 1u);
    }
}

void gp100_loop_decode_block(gp100_loop_codec_t *codec, unsigned channels, const uint8_t *bytes, int16_t *samples)
{
    for (unsigned channel = 0u; channel < channels; ++channel) {
        const uint8_t *in = bytes + channel * GP100_LOOP_BLOCK_BYTES;
        gp100_loop_lms_t *lms = &codec->channel[channel];

        for (unsigned i = 0u; i < 2u * kSlice; ++i) {
            const unsigned slice = i < kSlice ? 0u : kSlice + 1u;
            const int32_t scale = s_scale[get_half(in, slice)];
            const int32_t error = error_of(scale, get_half(in, slice + 1u + i % kSlice));
            const int32_t sample = clamp16(predict(lms) + error);

            samples[i * channels + channel] = (int16_t)sample;
            adapt(lms, sample, error);
        }
    }
}
