/* A2-Lite capture files for the float kernel (a2f_blob.h). */
#include "a2f_blob.h"

#include <math.h>
#include <string.h>

static uint32_t rd32(const uint8_t *p) { return p[0] | (p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

uint32_t a2f_crc32(const uint8_t *p, unsigned n)
{
    uint32_t c = 0xFFFFFFFFu;
    while (n--) {
        c ^= *p++;
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

uint32_t a2f_capture_crc_field(const void *file)
{
    const uint8_t *f = (const uint8_t *)file;
    return rd32(f) == A2F_BLOB_MAGIC ? rd32(f + 8) : 0;
}

int a2f_capture_parse(const void *file, unsigned max_bytes, const float **weights, char name[25])
{
    const uint8_t *f = (const uint8_t *)file;
    if (max_bytes < A2F_HEADER_BYTES || rd32(f) != A2F_BLOB_MAGIC) return -1;
    const uint32_t len = rd32(f + 4);
    if (len != A2F_FILE_BYTES || len > max_bytes) return -1;
    if (a2f_crc32(f + 12, len - 12) != rd32(f + 8)) return -2;
    if (rd32(f + 12) != A2F_WEIGHTS) return -3;
    for (unsigned i = 0; i < A2F_WEIGHTS; i++) {
        float v;
        memcpy(&v, f + A2F_HEADER_BYTES + 4u * i, sizeof(v));   /* the file may sit at any address while it is staged */
        if (!isfinite(v)) return -4;
    }
    if (name != NULL) {
        for (int i = 0; i < 24; i++) name[i] = (char)f[44 + i];
        name[24] = 0;
    }
    if (weights != NULL) *weights = (const float *)(const void *)(f + A2F_HEADER_BYTES);
    return 0;
}
