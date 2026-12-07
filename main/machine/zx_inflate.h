// zx_inflate.h - DEFLATE decoder for the ZX Spectrum media that use zlib
// (CSW v2 compression 2, RZX blocks), in place of the zlib dsp-cpp links:
// the boards have no zlib. Stored, fixed and dynamic Huffman blocks.
#ifndef ZX_INFLATE_H
#define ZX_INFLATE_H
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

// Decompresses a zlib stream (2-byte header) or, failing that, raw DEFLATE.
// Returns a malloc'd buffer (*out_len bytes; the caller frees it) or NULL.
// expected: the uncompressed size if known (0: grow as needed); max: limit.
uint8_t *zx_inflate(const uint8_t *src, size_t src_len, size_t expected, size_t max, size_t *out_len);

// Raw DEFLATE only (the entries of a .zip).
uint8_t *zx_inflate_raw(const uint8_t *src, size_t src_len, size_t expected, size_t max, size_t *out_len);

// Raw DEFLATE, streamed: rd gives up to n bytes of input (0 at the end), wr
// takes the output in order (4 KB pieces); about 36 KB of heap. False on an error.
bool zx_inflate_raw_stream(int (*rd)(void *u, uint8_t *buf, int n), void (*wr)(void *u, const uint8_t *p, uint32_t n),
                           void *u, size_t max, size_t *out_len);

#endif
