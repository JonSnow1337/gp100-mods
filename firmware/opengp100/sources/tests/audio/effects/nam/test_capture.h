/* A made-up A2-Lite capture file for the tests (the repository ships no real capture): the right shape and checksum, with
 * pseudo-random weights, so the network runs and answers with something finite. */
#ifndef GP100_TEST_CAPTURE_H
#define GP100_TEST_CAPTURE_H

#include "audio/effects/nam/a2f_blob.h"

#include <stdint.h>
#include <string.h>

static const uint8_t *test_capture(size_t *size)
{
    static uint8_t file[A2F_FILE_BYTES] __attribute__((aligned(4)));
    static int ready;
    if (!ready) {
        uint32_t seed = 12345u;
        const uint32_t magic = A2F_BLOB_MAGIC, length = A2F_FILE_BYTES, count = A2F_WEIGHTS;
        memcpy(file, &magic, 4);
        memcpy(file + 4, &length, 4);
        memcpy(file + 12, &count, 4);
        memcpy(file + 44, "Test capture", 12);
        for (unsigned i = 0; i < A2F_WEIGHTS; ++i) {
            seed = seed * 1664525u + 1013904223u;
            const float w = ((float)(seed >> 8) / 8388608.0f - 1.0f) * TEST_CAPTURE_SCALE;
            memcpy(file + A2F_HEADER_BYTES + 4u * i, &w, 4);
        }
        const uint32_t crc = a2f_crc32(file + 12, A2F_FILE_BYTES - 12u);
        memcpy(file + 8, &crc, 4);
        ready = 1;
    }
    if (size != NULL) {
        *size = A2F_FILE_BYTES;
    }
    return file;
}

/* A user-capture reader that holds the test capture in slot 0 (Capture control = 1) and nothing else. */
__attribute__((unused)) static const uint8_t *test_capture_reader(uint8_t slot, size_t *size)
{
    size_t bytes = 0u;
    const uint8_t *file = test_capture(&bytes);
    if (size != NULL) {
        *size = bytes;
    }
    return slot == 0u ? file : NULL;
}

#endif
