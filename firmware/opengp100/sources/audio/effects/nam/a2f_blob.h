/* A2-Lite capture file for the tone3000 float kernel (t3k/nam_a2lite.h): what the app's converter writes and the pedal
 * keeps in flash. Little-endian, 4-byte aligned:
 *   0  "A2F1"  4  length (bytes, whole file)  8  CRC-32 (zlib) of bytes 12 .. length-1
 *   12 weight count u32 (NAM_A2F_WEIGHTS)  16 .. 43 zero  44 name, 24 bytes (UTF-8, zero-padded)
 *   68 the weights, float32, in the order of a .nam file's "weights" array (the gain of the pedal's level matching
 *      is already folded into them by the converter)
 * The capture store, the SysEx upload and the picker only look at the header (magic, length, CRC, name). */
#ifndef A2F_BLOB_H
#define A2F_BLOB_H

#include <stdint.h>

#define A2F_BLOB_MAGIC 0x31463241u     /* "A2F1" */
#define A2F_WEIGHTS 1871u              /* A2-Lite: 3 channels, 23 layers (nam_a2lite_load_weights takes exactly this many) */
#define A2F_HEADER_BYTES 68u
#define A2F_FILE_BYTES (A2F_HEADER_BYTES + 4u * A2F_WEIGHTS)

uint32_t a2f_crc32(const uint8_t *p, unsigned n);
/* 0 = a good capture (*weights points into the file, 4-byte aligned, valid as long as the file is);
 * < 0: -1 no / bad header, -2 bad checksum, -3 wrong weight count, -4 a weight is not a finite number */
int a2f_capture_parse(const void *file, unsigned max_bytes, const float **weights, char name[25]);
/* Just the header's checksum field, when the magic is there (0 otherwise): a cheap "did it change" */
uint32_t a2f_capture_crc_field(const void *file);
#endif
