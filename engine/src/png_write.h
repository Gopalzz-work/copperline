#ifndef COPPERLINE_PNG_WRITE_H
#define COPPERLINE_PNG_WRITE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Write one RGB picture as a PNG file in memory. The writer uses only integers
 * and has no date or name in the file, so the same pixels always give the same
 * bytes on every system. */

enum {
    CP_PNG_MAX_SIDE = 4096,
    CP_PNG_HASH_SIZE = 32768,
    CP_PNG_WINDOW = 32768
};

/* The pixels of a picture. Each row starts with one byte that belongs to the
 * writer, followed by red, green and blue for each pixel. A row thus has
 * 1 + 3 * width bytes, and there is no space between rows. */
typedef struct {
    uint8_t *rows;
    size_t capacity;
    uint32_t width;
    uint32_t height;
} CpPngPixels;

/* The search tables of the compressor. Values are positions plus 1, and 0 is
 * an empty entry. */
typedef struct {
    uint32_t head[CP_PNG_HASH_SIZE];
    uint32_t previous[CP_PNG_WINDOW];
} CpPngWork;

/* The number of bytes in the rows of a picture, or 0 for a size that the
 * writer does not support. */
size_t cp_png_row_bytes(uint32_t width, uint32_t height);

/* Write the picture to out. This replaces the pixels with differences between
 * rows, so draw again before another use. Return false when the size is not
 * supported or the file does not fit in capacity. */
bool cp_png_write(CpPngPixels *pixels, CpPngWork *work, uint8_t *out,
                  size_t capacity, size_t *written);

#endif
