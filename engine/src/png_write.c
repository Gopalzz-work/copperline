#include "png_write.h"

/* The compressed data is one block with the fixed codes of RFC 1951. Rows use
 * filter 2 (difference from the row above), which suits flat areas and
 * vertical edges. */

enum {
    MIN_MATCH = 3,
    MAX_MATCH = 258,
    MAX_PROBES = 24,
    LENGTH_CODES = 29,
    DISTANCE_CODES = 30,
    END_OF_BLOCK = 256,
    FILTER_UP = 2
};

typedef struct {
    uint8_t *out;
    size_t capacity;
    size_t len;
    uint32_t bits;
    unsigned int bit_count;
    bool failed;
} Sink;

typedef struct {
    const uint8_t *data;
    size_t len;
    CpPngWork *work;
} Source;

typedef struct {
    size_t length;
    size_t distance;
} Match;

/* A value and the number of its bits, at most 16. */
typedef struct {
    uint32_t value;
    unsigned int count;
} Bits;

static void put_byte(Sink *sink, uint32_t value)
{
    if (sink->len >= sink->capacity) {
        sink->failed = true;
        return;
    }
    sink->out[sink->len] = (uint8_t)(value & 0xFFU);
    sink->len++;
}

static void put_u32(Sink *sink, uint32_t value)
{
    put_byte(sink, value >> 24U);
    put_byte(sink, value >> 16U);
    put_byte(sink, value >> 8U);
    put_byte(sink, value);
}

/* Add bits. The first bit is the lowest one. */
static void put_bits(Sink *sink, Bits bits)
{
    sink->bits |= bits.value << sink->bit_count;
    sink->bit_count += bits.count;
    while (sink->bit_count >= 8U) {
        put_byte(sink, sink->bits);
        sink->bits >>= 8U;
        sink->bit_count -= 8U;
    }
}

/* Add a Huffman code. Its first bit is the highest one. */
static void put_code(Sink *sink, Bits code)
{
    Bits reversed = {0U, code.count};
    for (unsigned int i = 0U; i < code.count; ++i) {
        reversed.value |= ((code.value >> i) & 1U) << (code.count - 1U - i);
    }
    put_bits(sink, reversed);
}

/* The fixed code of a literal byte, the end of the block or a length code. */
static void put_symbol(Sink *sink, uint32_t symbol)
{
    Bits code = {48U + symbol, 8U};
    if (symbol >= 280U) {
        code.value = 192U + (symbol - 280U);
    } else if (symbol >= 256U) {
        code.value = symbol - 256U;
        code.count = 7U;
    } else if (symbol >= 144U) {
        code.value = 400U + (symbol - 144U);
        code.count = 9U;
    }
    put_code(sink, code);
}

static void put_match(Sink *sink, const Match *match)
{
    static const uint16_t length_base[LENGTH_CODES] = {
        3U, 4U, 5U, 6U, 7U, 8U, 9U, 10U, 11U, 13U, 15U, 17U, 19U, 23U, 27U, 31U,
        35U, 43U, 51U, 59U, 67U, 83U, 99U, 115U, 131U, 163U, 195U, 227U, 258U
    };
    static const uint8_t length_extra[LENGTH_CODES] = {
        0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 1U, 1U, 1U, 1U, 2U, 2U, 2U, 2U,
        3U, 3U, 3U, 3U, 4U, 4U, 4U, 4U, 5U, 5U, 5U, 5U, 0U
    };
    static const uint16_t distance_base[DISTANCE_CODES] = {
        1U, 2U, 3U, 4U, 5U, 7U, 9U, 13U, 17U, 25U, 33U, 49U, 65U, 97U, 129U, 193U,
        257U, 385U, 513U, 769U, 1025U, 1537U, 2049U, 3073U, 4097U, 6145U, 8193U,
        12289U, 16385U, 24577U
    };
    uint32_t code = (uint32_t)LENGTH_CODES - 1U;
    while (code > 0U && match->length < length_base[code]) {
        code--;
    }
    put_symbol(sink, 257U + code);
    Bits extra = {(uint32_t)(match->length - length_base[code]), length_extra[code]};
    put_bits(sink, extra);
    code = (uint32_t)DISTANCE_CODES - 1U;
    while (code > 0U && match->distance < distance_base[code]) {
        code--;
    }
    Bits prefix = {code, 5U};
    put_code(sink, prefix);
    extra.value = (uint32_t)(match->distance - distance_base[code]);
    extra.count = code < 2U ? 0U : (code / 2U) - 1U;
    put_bits(sink, extra);
}

static uint32_t hash_at(const uint8_t *data)
{
    uint32_t value = ((uint32_t)data[0] << 16U) | ((uint32_t)data[1] << 8U) | data[2];
    return ((value * 2654435761U) >> 17U) % (uint32_t)CP_PNG_HASH_SIZE;
}

static void remember(const Source *source, size_t at)
{
    if (at + (size_t)MIN_MATCH <= source->len) {
        uint32_t hash = hash_at(source->data + at);
        source->work->previous[at % (size_t)CP_PNG_WINDOW] = source->work->head[hash];
        source->work->head[hash] = (uint32_t)at + 1U;
    }
}

static size_t same_bytes(const Source *source, size_t old, size_t at)
{
    size_t limit = source->len - at;
    size_t count = 0U;
    if (limit > (size_t)MAX_MATCH) {
        limit = (size_t)MAX_MATCH;
    }
    while (count < limit && source->data[old + count] == source->data[at + count]) {
        count++;
    }
    return count;
}

/* Find the longest earlier copy of the bytes at this position. The nearest one
 * wins between equal lengths. */
static Match find_match(const Source *source, size_t at)
{
    Match best = {0U, 0U};
    if (at + (size_t)MIN_MATCH > source->len) {
        return best;
    }
    uint32_t entry = source->work->head[hash_at(source->data + at)];
    for (unsigned int probe = 0U; probe < (unsigned int)MAX_PROBES && entry > 0U; ++probe) {
        size_t old = (size_t)entry - 1U;
        if (old >= at || at - old > (size_t)CP_PNG_WINDOW) {
            break;
        }
        size_t length = same_bytes(source, old, at);
        if (length > best.length) {
            best.length = length;
            best.distance = at - old;
        }
        if (length == (size_t)MAX_MATCH) {
            break;
        }
        uint32_t next = source->work->previous[old % (size_t)CP_PNG_WINDOW];
        entry = next < entry ? next : 0U;
    }
    return best;
}

static uint32_t adler32(const uint8_t *data, size_t len)
{
    uint32_t a = 1U;
    uint32_t b = 0U;
    for (size_t i = 0U; i < len; ++i) {
        a = (a + data[i]) % 65521U;
        b = (b + a) % 65521U;
    }
    return (b << 16U) | a;
}

static void put_zlib(Sink *sink, const Source *source)
{
    /* The last block, with fixed codes. */
    const Bits block = {3U, 3U};
    put_byte(sink, 0x78U);
    put_byte(sink, 0x01U);
    put_bits(sink, block);
    for (size_t at = 0U; at < source->len && !sink->failed;) {
        Match match = find_match(source, at);
        size_t used = 1U;
        if (match.length >= (size_t)MIN_MATCH) {
            put_match(sink, &match);
            used = match.length;
        } else {
            put_symbol(sink, source->data[at]);
        }
        for (size_t i = 0U; i < used; ++i) {
            remember(source, at + i);
        }
        at += used;
    }
    put_symbol(sink, (uint32_t)END_OF_BLOCK);
    Bits padding = {0U, (8U - sink->bit_count) % 8U};
    put_bits(sink, padding);
    put_u32(sink, adler32(source->data, source->len));
}

static uint32_t crc32_of(const uint8_t *data, size_t len)
{
    static const uint32_t table[16] = {
        0x00000000U, 0x1DB71064U, 0x3B6E20C8U, 0x26D930ACU, 0x76DC4190U, 0x6B6B51F4U,
        0x4DB26158U, 0x5005713CU, 0xEDB88320U, 0xF00F9344U, 0xD6D6A3E8U, 0xCB61B38CU,
        0x9B64C2B0U, 0x86D3D2D4U, 0xA00AE278U, 0xBDBDF21CU
    };
    uint32_t crc = 0xFFFFFFFFU;
    for (size_t i = 0U; i < len; ++i) {
        crc ^= data[i];
        crc = (crc >> 4U) ^ table[crc & 0x0FU];
        crc = (crc >> 4U) ^ table[crc & 0x0FU];
    }
    return crc ^ 0xFFFFFFFFU;
}

static void put_name(Sink *sink, const char name[5])
{
    for (size_t i = 0U; i < 4U; ++i) {
        put_byte(sink, (uint32_t)(unsigned char)name[i]);
    }
}

/* Start a chunk with the length 0. Return its position. */
static size_t begin_chunk(Sink *sink, const char name[5])
{
    size_t start = sink->len;
    put_u32(sink, 0U);
    put_name(sink, name);
    return start;
}

/* Write the length of the chunk and add its check value. */
static void end_chunk(Sink *sink, size_t start)
{
    if (sink->failed) {
        return;
    }
    Sink length = {sink->out + start, 4U, 0U, 0U, 0U, false};
    put_u32(&length, (uint32_t)(sink->len - start - 8U));
    put_u32(sink, crc32_of(sink->out + start + 4U, sink->len - start - 4U));
}

/* Replace each row with its difference from the row above, from the last row
 * to the first, so that no copy is necessary. */
static void filter_rows(CpPngPixels *pixels, size_t stride)
{
    for (uint32_t y = pixels->height; y > 0U; --y) {
        uint8_t *row = pixels->rows + ((size_t)(y - 1U) * stride);
        row[0] = (uint8_t)FILTER_UP;
        for (size_t x = 1U; y > 1U && x < stride; ++x) {
            row[x] = (uint8_t)(((unsigned int)row[x] + 256U - (row - stride)[x]) & 0xFFU);
        }
    }
}

size_t cp_png_row_bytes(uint32_t width, uint32_t height)
{
    if (width == 0U || height == 0U || width > (uint32_t)CP_PNG_MAX_SIDE
        || height > (uint32_t)CP_PNG_MAX_SIDE) {
        return 0U;
    }
    return (1U + (3U * (size_t)width)) * (size_t)height;
}

bool cp_png_write(CpPngPixels *pixels, CpPngWork *work, uint8_t *out,
                  size_t capacity, size_t *written)
{
    static const uint8_t signature[8] = {137U, 80U, 78U, 71U, 13U, 10U, 26U, 10U};
    static const uint8_t rgb8[5] = {8U, 2U, 0U, 0U, 0U};
    size_t total = cp_png_row_bytes(pixels->width, pixels->height);
    Sink sink = {out, capacity, 0U, 0U, 0U, false};
    *written = 0U;
    if (total == 0U || total > pixels->capacity) {
        return false;
    }
    for (size_t i = 0U; i < (size_t)CP_PNG_HASH_SIZE; ++i) {
        work->head[i] = 0U;
    }
    for (size_t i = 0U; i < (size_t)CP_PNG_WINDOW; ++i) {
        work->previous[i] = 0U;
    }
    for (size_t i = 0U; i < sizeof signature; ++i) {
        put_byte(&sink, signature[i]);
    }
    size_t start = begin_chunk(&sink, "IHDR");
    put_u32(&sink, pixels->width);
    put_u32(&sink, pixels->height);
    for (size_t i = 0U; i < sizeof rgb8; ++i) {
        put_byte(&sink, rgb8[i]);
    }
    end_chunk(&sink, start);
    filter_rows(pixels, total / pixels->height);
    Source source = {pixels->rows, total, work};
    start = begin_chunk(&sink, "IDAT");
    put_zlib(&sink, &source);
    end_chunk(&sink, start);
    end_chunk(&sink, begin_chunk(&sink, "IEND"));
    *written = sink.failed ? 0U : sink.len;
    return (bool)!sink.failed;
}
