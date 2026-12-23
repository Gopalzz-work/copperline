/* Unit tests for the parts of the board pictures that need no board: the PNG
 * writer, the shapes, the letters, the labels and the scale.
 * Usage: copperline-view-tests */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../src/png_write.h"
#include "../src/view_canvas.h"
#include "../src/view_frame.h"
#include "../src/view_label.h"
#include "../src/view_text.h"

enum {
    U = CP_CANVAS_UNIT,
    FILE_CAP = 3145728,
    PIXELS_CAP = 1200000
};

static int failures = 0;
static CpCanvas canvas;
static CpViewLabels labels;
static CpPngWork work;
static uint8_t file[FILE_CAP];
static uint8_t decoded[PIXELS_CAP];
static uint8_t expected[PIXELS_CAP];

static const CpCanvasColour black = {0U, 0U, 0U, 255U};
static const CpCanvasColour white = {255U, 255U, 255U, 255U};

static void check(bool ok, const char *label)
{
    if (!ok) {
        failures++;
        printf("FAIL %s\n", label);
    }
}

static uint32_t next_random(uint32_t *state)
{
    *state ^= *state << 13U;
    *state ^= *state >> 17U;
    *state ^= *state << 5U;
    return *state;
}

/* ---- An independent PNG reader ------------------------------------------ */

typedef struct {
    const uint8_t *data;
    size_t len;
    size_t at;
    unsigned int bit;
    bool bad;
} Reader;

static unsigned int read_bit(Reader *r)
{
    if (r->at >= r->len) {
        r->bad = true;
        return 0U;
    }
    unsigned int value = ((unsigned int)r->data[r->at] >> r->bit) & 1U;
    r->bit++;
    if (r->bit == 8U) {
        r->bit = 0U;
        r->at++;
    }
    return value;
}

static unsigned int read_bits(Reader *r, unsigned int count)
{
    unsigned int value = 0U;
    for (unsigned int i = 0U; i < count; ++i) {
        value |= read_bit(r) << i;
    }
    return value;
}

/* A fixed Huffman code, read one bit after the other (RFC 1951, 3.2.6). */
static unsigned int read_symbol(Reader *r)
{
    unsigned int code = 0U;
    for (unsigned int i = 0U; i < 7U; ++i) {
        code = (code << 1U) | read_bit(r);
    }
    if (code <= 23U) {
        return 256U + code;
    }
    code = (code << 1U) | read_bit(r);
    if (code >= 48U && code <= 191U) {
        return code - 48U;
    }
    if (code >= 192U && code <= 199U) {
        return 280U + (code - 192U);
    }
    code = (code << 1U) | read_bit(r);
    return 144U + (code - 400U);
}

static size_t inflate_fixed(Reader *r, uint8_t *out, size_t cap)
{
    size_t len = 0U;
    if (read_bits(r, 3U) != 3U) {
        r->bad = true;
    }
    while (!r->bad) {
        unsigned int symbol = read_symbol(r);
        if (symbol == 256U) {
            break;
        }
        if (symbol < 256U) {
            if (len >= cap) {
                r->bad = true;
                break;
            }
            out[len] = (uint8_t)symbol;
            len++;
            continue;
        }
        /* The length and distance tables, calculated from their rule. */
        unsigned int code = symbol - 257U;
        size_t length = code == 28U ? 258U : 0U;
        if (code < 8U) {
            length = 3U + code;
        } else if (code < 28U) {
            unsigned int extra = (code / 4U) - 1U;
            length = 3U + ((size_t)(4U + (code % 4U)) << extra) + read_bits(r, extra);
        }
        unsigned int back = 0U;
        for (unsigned int i = 0U; i < 5U; ++i) {
            back = (back << 1U) | read_bit(r);
        }
        size_t distance = 1U + back;
        if (back >= 4U) {
            unsigned int extra = (back / 2U) - 1U;
            distance = 1U + ((size_t)(2U + (back % 2U)) << extra) + read_bits(r, extra);
        }
        if (distance > len || len + length > cap || back > 29U || code > 28U) {
            r->bad = true;
            break;
        }
        for (size_t i = 0U; i < length; ++i) {
            out[len] = out[len - distance];
            len++;
        }
    }
    return len;
}

static uint32_t get_u32(const uint8_t *data)
{
    return ((uint32_t)data[0] << 24U) | ((uint32_t)data[1] << 16U)
        | ((uint32_t)data[2] << 8U) | data[3];
}

static uint32_t slow_crc(const uint8_t *data, size_t len)
{
    uint32_t crc = 0xFFFFFFFFU;
    for (size_t i = 0U; i < len; ++i) {
        crc ^= data[i];
        for (unsigned int k = 0U; k < 8U; ++k) {
            crc = (crc & 1U) != 0U ? (crc >> 1U) ^ 0xEDB88320U : crc >> 1U;
        }
    }
    return ~crc;
}

/* Read a chunk with the expected name. Return its content, or NULL. */
static const uint8_t *chunk(size_t *at, size_t size, const char *name, size_t *len)
{
    if (*at + 12U > size) {
        return NULL;
    }
    *len = get_u32(file + *at);
    if (*len > size - *at - 12U || memcmp(file + *at + 4U, name, 4U) != 0
        || slow_crc(file + *at + 4U, *len + 4U) != get_u32(file + *at + 8U + *len)) {
        return NULL;
    }
    const uint8_t *content = file + *at + 8U;
    *at += *len + 12U;
    return content;
}

/* Decode the file and undo the filters. Return the pixel bytes, or 0. */
static size_t decode(size_t size, uint32_t width, uint32_t height)
{
    static const uint8_t signature[8] = {137U, 80U, 78U, 71U, 13U, 10U, 26U, 10U};
    static const uint8_t format[5] = {8U, 2U, 0U, 0U, 0U};
    size_t at = 8U;
    size_t len = 0U;
    size_t stride = 1U + (3U * (size_t)width);
    if (size < 8U || memcmp(file, signature, 8U) != 0) {
        return 0U;
    }
    const uint8_t *header = chunk(&at, size, "IHDR", &len);
    if (header == NULL || len != 13U || get_u32(header) != width
        || get_u32(header + 4U) != height || memcmp(header + 8U, format, 5U) != 0) {
        return 0U;
    }
    const uint8_t *data = chunk(&at, size, "IDAT", &len);
    if (data == NULL || len < 6U || ((unsigned int)data[0] * 256U + data[1]) % 31U != 0U
        || data[0] != 0x78U) {
        return 0U;
    }
    Reader reader = {data + 2U, len - 6U, 0U, 0U, false};
    size_t got = inflate_fixed(&reader, decoded, sizeof decoded);
    uint32_t a = 1U;
    uint32_t b = 0U;
    for (size_t i = 0U; i < got; ++i) {
        a = (a + decoded[i]) % 65521U;
        b = (b + a) % 65521U;
    }
    size_t used = reader.at + (reader.bit > 0U ? 1U : 0U);
    if (reader.bad || got != stride * height || used != len - 6U
        || get_u32(data + len - 4U) != ((b << 16U) | a)
        || chunk(&at, size, "IEND", &len) == NULL || len != 0U || at != size) {
        return 0U;
    }
    for (size_t i = 0U; i < got; ++i) {
        if (i % stride == 0U && decoded[i] != 2U) {
            return 0U;
        }
        if (i % stride != 0U && i >= stride) {
            decoded[i] = (uint8_t)(decoded[i] + decoded[i - stride]);
        }
    }
    return got;
}

typedef enum { FLAT, NOISE, STRIPES, REPEAT, PATTERNS } Pattern;

/* Write a picture and read it back. */
static void check_picture(uint32_t width, uint32_t height, Pattern pattern)
{
    uint32_t state = 77U + width;
    size_t bytes = cp_png_row_bytes(width, height);
    size_t stride = bytes / height;
    size_t written = 0U;
    for (size_t i = 0U; i < bytes; ++i) {
        uint32_t random = next_random(&state);
        uint8_t value = 40U;
        value = pattern == NOISE ? (uint8_t)random : value;
        value = pattern == STRIPES ? (uint8_t)((i / 97U) * 31U) : value;
        value = pattern == REPEAT ? (uint8_t)((i * i) % 251U) : value;
        canvas.rows[i] = value;
        expected[i] = value;
    }
    CpPngPixels pixels = {canvas.rows, sizeof canvas.rows, width, height};
    bool ok = cp_png_write(&pixels, &work, file, sizeof file, &written);
    size_t got = ok ? decode(written, width, height) : 0U;
    bool same = (bool)(got == bytes);
    for (size_t i = 0U; same && i < bytes; ++i) {
        same = (bool)(i % stride == 0U || decoded[i] == expected[i]);
    }
    if (!same) {
        failures++;
        printf("FAIL png %u x %u pattern %d\n", (unsigned int)width, (unsigned int)height,
               (int)pattern);
    }
    /* One byte less than the file is not enough. */
    memcpy(canvas.rows, expected, bytes);
    size_t second = 7U;
    check(!cp_png_write(&pixels, &work, file, written - 1U, &second) && second == 0U,
          "png without space");
}

static void test_png(void)
{
    static const uint32_t sizes[][2] = {{1U, 1U}, {1U, 40U}, {40U, 1U}, {3U, 2U},
                                        {86U, 1U}, {87U, 3U}, {640U, 480U}, {1280U, 300U}};
    size_t written = 0U;
    for (size_t i = 0U; i < sizeof sizes / sizeof sizes[0]; ++i) {
        for (int pattern = 0; pattern < (int)PATTERNS; ++pattern) {
            check_picture(sizes[i][0], sizes[i][1], (Pattern)pattern);
        }
    }
    check(cp_png_row_bytes(0U, 5U) == 0U && cp_png_row_bytes(5U, 0U) == 0U
          && cp_png_row_bytes(4097U, 1U) == 0U, "png size limit");
    CpPngPixels small = {canvas.rows, 30U, 10U, 1U};
    check(!cp_png_write(&small, &work, file, sizeof file, &written), "png with missing pixels");
}

/* ---- Shapes -------------------------------------------------------------- */

static CpCanvasPoint at(double x, double y)
{
    CpCanvasPoint point = {(int32_t)(x * U), (int32_t)(y * U)};
    return point;
}

static void fresh(void)
{
    check(cp_canvas_start(&canvas, 200, 150, black), "start");
}

/* The painted area in pixels. */
static double area(void)
{
    double sum = 0.0;
    cp_canvas_paint(&canvas, white);
    for (int32_t y = 0; y < canvas.height; ++y) {
        for (int32_t x = 0; x < canvas.width; ++x) {
            sum += cp_canvas_pixel(&canvas, x, y).red;
        }
    }
    return sum / 255.0;
}

static void check_area(double wanted, double tolerance, const char *label)
{
    double got = area();
    if (got < wanted - tolerance || got > wanted + tolerance) {
        failures++;
        printf("FAIL %s: area %.2f, expected %.2f\n", label, got, wanted);
    }
}

static void add_polygon(const CpCanvasPoint *points, size_t count, bool reverse)
{
    for (size_t i = 0U; i < count; ++i) {
        CpCanvasPoint a = points[i];
        CpCanvasPoint b = points[(i + 1U) % count];
        check(cp_canvas_edge(&canvas, reverse ? b : a, reverse ? a : b), "edge");
    }
}

static void test_shape_areas(void)
{
    const double pi = 3.14159265358979;
    fresh();
    (void)cp_canvas_circle(&canvas, at(100, 75), 40 * U);
    check_area(pi * 1600.0, 6.0, "circle");
    fresh();
    (void)cp_canvas_circle(&canvas, at(0, 0), 40 * U);
    check_area(pi * 400.0, 4.0, "circle at the corner");
    fresh();
    (void)cp_canvas_ring(&canvas, at(100, 75), 30 * U, 40 * U);
    check_area(pi * 700.0, 8.0, "ring");
    fresh();
    (void)cp_canvas_line(&canvas, at(30, 40), at(110, 100), 5 * U);
    check_area(1000.0 + (pi * 25.0), 5.0, "line");
    fresh();
    (void)cp_canvas_line(&canvas, at(110, 100), at(30, 40), 5 * U);
    check_area(1000.0 + (pi * 25.0), 5.0, "line in the other direction");
    fresh();
    (void)cp_canvas_box(&canvas, at(10.25, 20.5), at(50.75, 30.0));
    check_area(40.5 * 9.5, 0.1, "box");
    fresh();
    const CpCanvasPoint half[3] = {at(60, 75), at(100, 35), at(140, 75)};
    (void)cp_canvas_arc(&canvas, half, 4 * U);
    check_area((pi * 40.0 * 8.0) + (pi * 16.0), 12.0, "half circle");
    check(cp_canvas_pixel(&canvas, 100, 35).red == 255U
          && cp_canvas_pixel(&canvas, 100, 115).red == 0U, "side of the arc");
    fresh();
    /* Three quarters, with a middle that is not halfway. */
    const CpCanvasPoint long_arc[3] = {at(140, 75), at(100, 35), at(100, 115)};
    (void)cp_canvas_arc(&canvas, long_arc, 4 * U);
    check_area((pi * 60.0 * 8.0) + (pi * 16.0), 12.0, "three quarters of a circle");
    check(cp_canvas_pixel(&canvas, 60, 75).red == 255U
          && cp_canvas_pixel(&canvas, 128, 103).red == 0U, "side of the long arc");
    fresh();
    const CpCanvasPoint full[3] = {at(140, 75), at(60, 75), at(140, 75)};
    (void)cp_canvas_arc(&canvas, full, 4 * U);
    check_area(pi * 80.0 * 8.0, 10.0, "arc with the same start and end");
    fresh();
    const CpCanvasPoint flat[3] = {at(20, 20), at(60, 20), at(100, 20)};
    (void)cp_canvas_arc(&canvas, flat, 2 * U);
    check_area(320.0 + (pi * 4.0), 3.0, "straight arc");
}

/* All forms of a polygon with a hole have the same pixels: two outlines, or
 * one outline with a line to the hole that occurs two times, as KiCad writes
 * it, in both directions. */
static void test_polygon_holes(void)
{
    const CpCanvasPoint outer[4] = {at(20.3, 20), at(150, 31), at(141, 120), at(30, 99.7)};
    const CpCanvasPoint hole[4] = {at(60, 50), at(100, 50), at(100, 80), at(60, 80)};
    const CpCanvasPoint slit[10] = {outer[0], outer[1], outer[2], outer[3], outer[0],
                                    hole[0], hole[3], hole[2], hole[1], hole[0]};
    static uint8_t first[sizeof canvas.rows];
    double before = 0.0;
    for (int form = 0; form < 4; ++form) {
        fresh();
        if (form < 2) {
            add_polygon(outer, 4U, form == 1);
            add_polygon(hole, 4U, form == 0);
        } else {
            add_polygon(slit, 10U, form == 3);
        }
        cp_canvas_polygon_close(&canvas);
        double now = area();
        if (form == 0) {
            before = now;
            memcpy(first, canvas.rows, sizeof first);
        }
        check(memcmp(first, canvas.rows, cp_png_row_bytes(200U, 150U)) == 0,
              "polygon with a hole");
    }
    check(cp_canvas_pixel(&canvas, 80, 65).red == 0U, "hole");
    check(cp_canvas_pixel(&canvas, 40, 60).red == 255U, "area around the hole");
    check(before > 8000.0 && before < 10000.0, "size of the polygon");
}

/* Two shapes with a common edge have no visible line between them, and a
 * shape outside the picture draws nothing or only its visible part. */
static void test_seams_and_clips(void)
{
    const CpCanvasPoint left[3] = {at(20, 20), at(120, 90), at(20, 90)};
    const CpCanvasPoint right[3] = {at(20, 20), at(120, 20), at(120, 90)};
    fresh();
    add_polygon(left, 3U, false);
    cp_canvas_polygon_close(&canvas);
    add_polygon(right, 3U, false);
    cp_canvas_polygon_close(&canvas);
    check_area(7000.0, 0.01, "two triangles");
    fresh();
    const CpCanvasPoint around[4] = {at(-500, -500), at(900, -500), at(900, 900), at(-500, 900)};
    add_polygon(around, 4U, false);
    cp_canvas_polygon_close(&canvas);
    check_area(30000.0, 0.01, "polygon around the picture");
    fresh();
    (void)cp_canvas_circle(&canvas, at(-100, 50), 20 * U);
    (void)cp_canvas_line(&canvas, at(300, 10), at(300, 90), 20 * U);
    (void)cp_canvas_box(&canvas, at(10, 200), at(90, 250));
    check_area(0.0, 0.01, "shapes outside the picture");
    fresh();
    const CpCanvasPoint far_from = {-CP_CANVAS_MAX_COORD, 75 * U};
    const CpCanvasPoint far_to = {CP_CANVAS_MAX_COORD, 75 * U};
    check(cp_canvas_line(&canvas, far_from, far_to, 5 * U), "longest line");
    check_area(2000.0, 0.01, "line through the picture");
    check(!cp_canvas_circle(&canvas, (CpCanvasPoint){INT32_MAX, 0}, U)
          && !cp_canvas_circle(&canvas, at(5, 5), -1)
          && !cp_canvas_edge(&canvas, (CpCanvasPoint){0, INT32_MIN}, at(5, 5))
          && !cp_canvas_ring(&canvas, at(5, 5), 3, 2)
          && !cp_canvas_box(&canvas, at(5, 5), at(4, 9)), "values outside the limits");
    check(!cp_canvas_start(&canvas, 0, 5, black)
          && !cp_canvas_start(&canvas, 5, CP_CANVAS_MAX_SIDE + 1, black), "picture size");
}

/* An arc stays on its circle for many sizes, positions and angles. The test
 * compares each painted pixel with the distance from the centre. */
static double arc_angle(const int32_t *a, const int32_t *b, const int32_t *c)
{
    const double turn = 6.28318530717959;
    double start = atan2(a[1], a[0]);
    double middle = fmod(atan2(b[1], b[0]) - start + turn, turn);
    double end = fmod(atan2(c[1], c[0]) - start + turn, turn);
    return middle < end ? end : turn - end;
}

static void test_random_arcs(void)
{
    int count = 0;
    static const int32_t offsets[8][2] = {{5, 0}, {4, 3}, {3, 4}, {0, 5}, {-3, 4},
                                          {-5, 0}, {-4, -3}, {3, -4}};
    for (int32_t i = 0; i < 336; ++i) {
        const int32_t *a = offsets[i % 8];
        const int32_t *b = offsets[(i + 1 + (i / 8) % 7) % 8];
        const int32_t *c = offsets[(i + 1 + ((i / 8) + 1 + (i / 56)) % 7) % 8];
        int32_t scale = 6 + (i % 7);
        if (b == c || a == b || a == c) {
            continue;
        }
        const CpCanvasPoint points[3] = {
            at(100 + (a[0] * scale), 75 + (a[1] * scale)),
            at(100 + (b[0] * scale), 75 + (b[1] * scale)),
            at(100 + (c[0] * scale), 75 + (c[1] * scale))
        };
        fresh();
        check(cp_canvas_arc(&canvas, points, 2 * U), "arc");
        check_area((5.0 * scale * arc_angle(a, b, c) * 4.0) + (3.14159265 * 4.0),
                   4.0 + (0.1 * scale), "length of the arc");
        count++;
        for (size_t k = 0U; k < 3U; ++k) {
            check(cp_canvas_pixel(&canvas, points[k].x / U, points[k].y / U).red > 100U,
                  "arc through its points");
        }
        double radius = 5.0 * scale;
        for (int32_t pixel = 0; pixel < 30000; ++pixel) {
            double x = (pixel % 200) + 0.5 - 100.0;
            double y = (pixel / 200) + 0.5 - 75.0;
            double squared = (x * x) + (y * y);
            bool far = (bool)(squared < (radius - 3.2) * (radius - 3.2)
                              || squared > (radius + 3.2) * (radius + 3.2));
            if (far && cp_canvas_pixel(&canvas, pixel % 200, pixel / 200).red != 0U) {
                failures++;
                printf("FAIL arc %d leaves its circle\n", (int)i);
                break;
            }
        }
    }
    check(count > 200, "number of arcs");
}

/* A line that is shorter than a pixel keeps its direction and its width. */
static void test_short_lines(void)
{
    static const int32_t ends[8][2] = {{1, 1}, {2, 2}, {1, 0}, {0, 1}, {-1, 2}, {3, -1}, {-5, -5}, {40, 9}};
    const double pi = 3.14159265358979;
    for (size_t i = 0U; i < 8U; ++i) {
        const CpCanvasPoint from = at(100, 75);
        const CpCanvasPoint to = {from.x + ends[i][0], from.y + ends[i][1]};
        double x = (double)ends[i][0] / U;
        double y = (double)ends[i][1] / U;
        fresh();
        check(cp_canvas_line(&canvas, from, to, 20 * U), "short line");
        check_area((pi * 400.0) + (40.0 * sqrt((x * x) + (y * y))), 4.0, "short line");
    }
}

/* After too much work nothing more is drawn. */
static void test_work_limit(void)
{
    fresh();
    check(!cp_canvas_too_much_work(&canvas), "no work at the start");
    cp_canvas_add_work(&canvas, CP_CANVAS_MAX_WORK);
    cp_canvas_add_work(&canvas, UINT64_MAX);
    check(cp_canvas_too_much_work(&canvas), "too much work");
    const CpCanvasPoint points[3] = {at(20, 20), at(60, 40), at(100, 20)};
    check(!cp_canvas_circle(&canvas, at(50, 50), 9 * U)
          && !cp_canvas_line(&canvas, at(5, 5), at(90, 90), 9 * U)
          && !cp_canvas_arc(&canvas, points, 9 * U), "shape after too much work");
    check_area(0.0, 0.01, "nothing is drawn after too much work");
}

/* Shapes outside the picture also cost work. A long arc costs more, because its
 * short lines are calculated first. */
static void test_work_outside(void)
{
    const CpCanvasPoint arc[3] = {at(-90000, 1000), at(-50000, -900), at(-9000, 1000)};
    int lines = 0;
    int edges = 0;
    int arcs = 0;
    fresh();
    cp_canvas_add_work(&canvas, CP_CANVAS_MAX_WORK - 100000U);
    while (lines < 100000 && cp_canvas_line(&canvas, at(-90, -90), at(-50, -90), U)) {
        lines++;
    }
    fresh();
    cp_canvas_add_work(&canvas, CP_CANVAS_MAX_WORK - 100000U);
    while (edges < 100000 && cp_canvas_edge(&canvas, at(-90, -90), at(-50, -90))) {
        edges++;
    }
    fresh();
    cp_canvas_add_work(&canvas, CP_CANVAS_MAX_WORK - 100000U);
    while (arcs < 100000 && cp_canvas_edge_arc(&canvas, arc)) {
        arcs++;
    }
    check(lines > 100 && lines < 10000 && edges > 100 && edges < 10000, "work outside the picture");
    check(arcs > 0 && arcs < 3, "work of a long arc");
}

static void test_paint(void)
{
    fresh();
    (void)cp_canvas_box(&canvas, at(10, 10), at(20, 20));
    (void)cp_canvas_box(&canvas, at(15, 10), at(30, 20));
    const CpCanvasColour half = {200U, 100U, 50U, 128U};
    cp_canvas_paint(&canvas, half);
    CpCanvasColour one = cp_canvas_pixel(&canvas, 12, 12);
    CpCanvasColour two = cp_canvas_pixel(&canvas, 17, 12);
    check(one.red == 100U && one.green == 50U && one.blue == 25U, "opacity");
    check(one.red == two.red && one.green == two.green, "overlap has one colour");
    cp_canvas_paint(&canvas, white);
    check(cp_canvas_pixel(&canvas, 12, 12).red == 100U, "mask is empty after a paint");
    check(cp_canvas_pixel(&canvas, -1, 0).opacity == 0U
          && cp_canvas_pixel(&canvas, 200, 0).opacity == 0U, "pixel outside");
}

/* ---- Letters ------------------------------------------------------------- */

static int32_t width_of(const char *text, int32_t height)
{
    const CpCanvasText line = {text, strlen(text), {0, 0}, height * U};
    return cp_canvas_text_width(&line);
}

/* Every letter has its own form, also at the smallest size of a label. */
static void test_letters(void)
{
    static uint8_t forms[95][20 * 20];
    for (size_t i = 1U; i < 95U; ++i) {
        const char letter[2] = {(char)(32 + (int)i), '\0'};
        CpCanvasText line = {letter, 1U, at(4, 4), 10 * U};
        check(cp_canvas_start(&canvas, 20, 20, black), "letter picture");
        check(cp_canvas_text(&canvas, &line, 0) && cp_canvas_text_known(letter, 1U), "letter");
        cp_canvas_paint(&canvas, white);
        for (int32_t k = 0; k < 400; ++k) {
            forms[i][k] = cp_canvas_pixel(&canvas, k % 20, k / 20).red;
        }
        for (size_t other = 1U; other < i; ++other) {
            long difference = 0;
            for (size_t k = 0U; k < 400U; ++k) {
                int delta = (int)forms[i][k] - (int)forms[other][k];
                difference += delta < 0 ? -delta : delta;
            }
            if (difference < 255) {
                failures++;
                printf("FAIL letters %c and %c look the same (%ld)\n", (char)(32 + (int)i),
                       (char)(32 + (int)other), difference);
            }
        }
    }
}

static void test_text(void)
{
    check(width_of("", 10) == 0 && width_of("~{}", 10) == 0, "empty text");
    check(width_of("~{RST}", 10) == width_of("RST", 10), "a line above has no width");
    check(cp_canvas_text_known("10k\xC2\xB5\xCE\xA9\xC2\xB0\xC2\xB1", 11U), "unit letters");
    check(!cp_canvas_text_known("\xE4\xB8\xAD", 3U) && !cp_canvas_text_known("\xFF", 1U)
          && !cp_canvas_text_known("\n", 1U), "letters without a drawing");
    check(width_of("\xE4\xB8\xAD", 10) == width_of("\xFF", 10), "box for an unknown letter");
    CpCanvasText line = {"~{A", 3U, at(5, 5), 10 * U};
    fresh();
    check(cp_canvas_text(&canvas, &line, 0), "open line above");
    line.height = -1;
    check(!cp_canvas_text(&canvas, &line, 0), "negative height");
    line.height = 10 * U;
    line.at.x = CP_CANVAS_MAX_COORD;
    check(!cp_canvas_text(&canvas, &line, 0), "text outside the limit");
    /* The line above a name is above the letter and as wide as it. */
    fresh();
    const CpCanvasText plain = {"E", 1U, at(20, 20), 20 * U};
    check(cp_canvas_text(&canvas, &plain, 0), "letter");
    double without = area();
    fresh();
    const CpCanvasText inverted = {"~{E}", 4U, at(20, 20), 20 * U};
    check(cp_canvas_text(&canvas, &inverted, 0), "letter with a line above");
    check(area() > without + 5.0, "a line above adds pixels");
    /* A letter without a drawing is a box: its edge is drawn, its middle is not. */
    fresh();
    const CpCanvasText unknown = {"\xE4\xB8\xAD", 3U, at(20, 20), 40 * U};
    check(cp_canvas_text(&canvas, &unknown, U) && area() > 50.0, "box");
    char cut[8] = "ab\xE4\xB8";
    check(cp_canvas_text_trim(cut, 4U) == 2U && strcmp(cut, "ab") == 0, "incomplete letter");
    char whole[8] = "a\xE4\xB8\xAD";
    check(cp_canvas_text_trim(whole, 4U) == 4U, "complete letter");
    char shorter[8] = "abcdef";
    check(cp_canvas_text_trim(shorter, 3U) == 3U && strcmp(shorter, "abc") == 0, "cut text");
}

/* ---- Labels -------------------------------------------------------------- */

static bool add_label(CpViewLabelKind kind, CpViewPlace place, CpCanvasRect target,
                      const char *text)
{
    const CpViewLabelRequest request = {kind, place, target, text, strlen(text), 0U};
    return cp_view_labels_add(&labels, &request);
}

static bool boxes_overlap(CpCanvasRect a, CpCanvasRect b)
{
    return (bool)(a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom);
}

/* Many labels in a small area: none of them overlap, all stay in the area, and
 * each request is counted as drawn or missing. */
static void test_label_places(void)
{
    const CpCanvasRect map = {50, 0, 600, 400};
    for (uint32_t seed = 1U; seed <= 12U; ++seed) {
        uint32_t state = seed * 7919U;
        size_t wanted = 0U;
        cp_view_labels_start(&labels, map);
        for (size_t i = 0U; i < 700U; ++i) {
            int32_t x = 50 + (int32_t)(next_random(&state) % 540U);
            int32_t y = (int32_t)(next_random(&state) % 390U);
            const CpCanvasRect target = {x, y, x + 1 + (int32_t)(next_random(&state) % 60U),
                                         y + 1 + (int32_t)(next_random(&state) % 60U)};
            if (i % 5U == 0U) {
                cp_view_labels_avoid(&labels, target);
            }
            (void)add_label((CpViewLabelKind)(i % 3U), (CpViewPlace)(i % 2U), target, i % 4U == 0U ? "/Power/VDD" : "R12");
            wanted++;
        }
        size_t counted = 0U;
        for (size_t kind = 0U; kind < (size_t)CP_VIEW_LABEL_KINDS; ++kind) {
            counted += labels.drawn[kind] + labels.missing[kind];
        }
        check(counted == wanted && labels.count > 20U && labels.count < wanted, "label counts");
        for (size_t i = 0U; i < labels.count; ++i) {
            CpCanvasRect box = labels.items[i].box;
            check(box.left >= 50 && box.top >= 0 && box.right <= 600 && box.bottom <= 400,
                  "label in the area");
            for (size_t k = 0U; k < i; ++k) {
                check(!boxes_overlap(box, labels.items[k].box), "labels do not overlap");
            }
        }
    }
}

static bool add_part(CpCanvasRect target, uint32_t body, const char *text)
{
    const CpViewLabelRequest request = {CP_VIEW_LABEL_PART, CP_VIEW_PLACE_FAR, target, text,
                                        strlen(text), body};
    return cp_view_labels_add(&labels, &request);
}

/* The exact distance of a pixel from a box, or 0. */
static int32_t outside_box(CpCanvasRect box, int32_t x, int32_t y)
{
    int32_t across = x < box.left ? box.left - x : x > box.right ? x - box.right : 0;
    int32_t down = y < box.top ? box.top - y : y > box.bottom ? y - box.bottom : 0;
    return across > down ? across : down;
}

/* The line of a label, in 64 steps. Return true when it goes under a box. */
static bool line_is_under(const CpViewLabel *label, CpCanvasRect box)
{
    int32_t x = label->anchor_x < label->box.left ? label->box.left
        : label->anchor_x > label->box.right ? label->box.right : label->anchor_x;
    int32_t y = label->anchor_y < label->box.top ? label->box.top
        : label->anchor_y > label->box.bottom ? label->box.bottom : label->anchor_y;
    for (int32_t i = 0; i <= 64; ++i) {
        int32_t px = label->anchor_x + (((x - label->anchor_x) * i) / 64);
        int32_t py = label->anchor_y + (((y - label->anchor_y) * i) / 64);
        if (px > box.left && px < box.right && py > box.top && py < box.bottom) {
            return true;
        }
    }
    return false;
}

/* The name of a part is never on or directly beside another part without a
 * line, and no line goes under the name of another part. */
static void test_part_names(void)
{
    static CpCanvasRect parts[60];
    const CpCanvasRect map = {0, 0, 700, 560};
    size_t lines = 0U;
    for (uint32_t seed = 1U; seed <= 12U; ++seed) {
        uint32_t state = seed * 104729U;
        cp_view_labels_start(&labels, map);
        for (uint32_t i = 0U; i < 60U; ++i) {
            int32_t x = (int32_t)(next_random(&state) % 580U);
            int32_t y = (int32_t)(next_random(&state) % 480U);
            int32_t size = i % 10U == 0U ? 100 : 20;
            const CpCanvasRect box = {x, y, x + size + (int32_t)(next_random(&state) % 20U),
                                      y + 20 + (int32_t)(next_random(&state) % 60U)};
            parts[i] = box;
            cp_view_labels_body(&labels, box, i + 1U);
        }
        for (uint32_t i = 0U; i < 60U; ++i) {
            char name[2] = {(char)('A' + (int)(i % 26U)), '\0'};
            size_t before = labels.count;
            if (!add_part(parts[i], i + 1U, name)) {
                continue;
            }
            const CpViewLabel *label = &labels.items[before];
            int32_t own = (parts[i].right - parts[i].left) + (parts[i].bottom - parts[i].top);
            lines += label->leader ? 1U : 0U;
            check(!label->leader
                  || outside_box(parts[i], label->anchor_x, label->anchor_y) == 0, "line to its part");
            for (uint32_t k = 0U; k < 60U && !label->leader; ++k) {
                const CpCanvasRect near = {parts[k].left - 5, parts[k].top - 5,
                                           parts[k].right + 5, parts[k].bottom + 5};
                const CpCanvasRect inner = {parts[k].left + 3, parts[k].top + 3,
                                            parts[k].right - 3, parts[k].bottom - 3};
                int32_t other = (parts[k].right - parts[k].left) + (parts[k].bottom - parts[k].top);
                bool wrong = label->inside ? (bool)(other < own && boxes_overlap(label->box, inner))
                    : boxes_overlap(label->box, near);
                /* Where the two parts overlap, the smaller one is on top. */
                wrong = (bool)(wrong && (other < own || !boxes_overlap(parts[i], parts[k])));
                check(k == i || !wrong, "name on another part without a line");
            }
        }
        for (size_t i = 0U; i < labels.count; ++i) {
            for (size_t k = 0U; k < labels.count; ++k) {
                check(i == k || !labels.items[i].leader
                      || !line_is_under(&labels.items[i], labels.items[k].box),
                      "line under another name");
            }
        }
    }
    check(lines > 50U, "names with a line");
}

/* A part under other parts: its line starts at a free place, and a part that
 * cannot be seen has no name. */
static void test_hidden_part(void)
{
    const CpCanvasRect map = {0, 0, 600, 400};
    const CpCanvasRect large = {200, 100, 300, 200};
    const CpCanvasRect small = {230, 130, 270, 170};
    const CpCanvasRect around = {180, 80, 320, 220};
    const CpCanvasRect cover = {195, 95, 255, 205};
    const CpCanvasRect rest = {250, 95, 306, 204};
    cp_view_labels_start(&labels, map);
    cp_view_labels_body(&labels, large, 1U);
    cp_view_labels_body(&labels, small, 2U);
    check(add_part(large, 1U, "U1") && !labels.items[0].inside, "no name on the small part");
    check(add_part(small, 2U, "C2") && labels.items[1].inside, "name in the small part");
    cp_view_labels_start(&labels, map);
    cp_view_labels_body(&labels, large, 1U);
    cp_view_labels_body(&labels, small, 2U);
    for (int i = 0; i < 3; ++i) {
        cp_view_labels_avoid(&labels, around);
    }
    check(add_part(large, 1U, "A long name of a part") && labels.items[0].leader
          && outside_box(small, labels.items[0].anchor_x, labels.items[0].anchor_y) > 0
          && outside_box(small, labels.items[0].anchor_x, labels.items[0].anchor_y) <= 20
          && outside_box(large, labels.items[0].anchor_x, labels.items[0].anchor_y) == 0,
          "line from the nearest free place");
    cp_view_labels_start(&labels, map);
    cp_view_labels_body(&labels, large, 1U);
    cp_view_labels_body(&labels, cover, 2U);
    cp_view_labels_body(&labels, rest, 3U);
    check(!add_part(large, 1U, "U1") && labels.missing[CP_VIEW_LABEL_PART] == 1U,
          "no name for a hidden part");
    cp_view_labels_start(&labels, map);
    check(add_label(CP_VIEW_LABEL_NET, CP_VIEW_PLACE_FAR, small, "~{A_NAME_THAT_IS_MUCH_TOO_LONG_FOR_IT}")
          && strncmp(labels.items[0].text, "...~{", 5U) == 0, "a cut name keeps its bar");
}

static void test_label_rules(void)
{
    const CpCanvasRect map = {0, 0, 600, 400};
    const CpCanvasRect small = {300, 200, 306, 206};
    const CpCanvasRect large = {100, 100, 200, 200};
    const CpCanvasRect nothing = {5, 5, 5, 9};
    cp_view_labels_start(&labels, map);
    check(!add_label(CP_VIEW_LABEL_PIN, CP_VIEW_PLACE_INSIDE, small, "12"), "pin too small");
    check(add_label(CP_VIEW_LABEL_PIN, CP_VIEW_PLACE_INSIDE, large, "12")
          && labels.items[0].inside, "pin inside");
    check(add_part(small, 1U, "U1")
          && !labels.items[1].inside && !labels.items[1].leader, "part beside");
    check(!add_label(CP_VIEW_LABEL_PART, CP_VIEW_PLACE_FAR, nothing, "U1")
          && !add_label(CP_VIEW_LABEL_PART, CP_VIEW_PLACE_FAR, small, ""), "no target or text");
    check(add_label(CP_VIEW_LABEL_NET, CP_VIEW_PLACE_FAR, small,
                    "/A very long hierarchical sheet name/SUPPLY_3V3_SENSE")
          && strcmp(labels.items[2].text, "...eet name/SUPPLY_3V3_SENSE") == 0, "long name");
    check(labels.missing[CP_VIEW_LABEL_PIN] == 1U && labels.missing[CP_VIEW_LABEL_PART] == 1U,
          "missing labels");
}

/* Around an object without free places the label is farther away, with a line
 * to the object, and both are on the picture. */
static void test_far_label(void)
{
    const CpCanvasRect map = {0, 0, 600, 400};
    const CpCanvasRect small = {300, 200, 306, 206};
    const CpCanvasRect around = {262, 182, 344, 224};
    cp_view_labels_start(&labels, map);
    for (int i = 0; i < 40; ++i) {
        cp_view_labels_avoid(&labels, around);
    }
    check(add_label(CP_VIEW_LABEL_PART, CP_VIEW_PLACE_FAR, small, "U1"), "far label");
    const CpViewLabel *label = &labels.items[0];
    check(label->leader && !boxes_overlap(label->box, small), "line to the object");
    check(label->anchor_x == 303 && label->anchor_y == 203, "the line starts in the middle");
    check(!add_label(CP_VIEW_LABEL_NET, CP_VIEW_PLACE_FAR, small, "\xE4\xB8\xAD")
          && labels.missing[CP_VIEW_LABEL_NET] == 1U, "name with unknown letters");
    cp_view_labels_miss(&labels, CP_VIEW_LABEL_NET);
    check(labels.missing[CP_VIEW_LABEL_NET] == 2U, "object without a place");
    check(cp_canvas_start(&canvas, 600, 400, black), "picture for labels");
    cp_view_labels_draw(&labels, &canvas);
    check(cp_canvas_pixel(&canvas, 303, 203).red == 255U
          && cp_canvas_pixel(&canvas, 300, 203).red == 0U, "point on the object");
    size_t inside = 0U;
    size_t outside = 0U;
    for (int32_t i = 0; i < 240000; ++i) {
        int32_t x = i % 600;
        int32_t y = i / 600;
        if (cp_canvas_pixel(&canvas, x, y).red > 100U) {
            bool in = (bool)(x >= label->box.left && x < label->box.right
                             && y >= label->box.top && y < label->box.bottom);
            inside += in ? 1U : 0U;
            outside += in ? 0U : 1U;
        }
    }
    check(inside > 10U && outside > 5U, "letters and the line to the object");
}

/* Each platform and compiler makes the same pixels. */
static void test_same_pixels(void)
{
    const CpCanvasRect map = {0, 0, 200, 150};
    const CpCanvasRect part = {60, 60, 90, 80};
    const CpCanvasPoint arc[3] = {at(20.3, 110.7), at(70.1, 140.2), at(131.9, 101.4)};
    const CpCanvasColour copper = {200U, 60U, 40U, 180U};
    uint64_t hash = 14695981039346656037ULL;
    fresh();
    (void)cp_canvas_circle(&canvas, at(40.7, 33.1), 1213);
    (void)cp_canvas_line(&canvas, at(12.4, 9.9), at(171.3, 88.6), 143);
    (void)cp_canvas_arc(&canvas, arc, 177);
    cp_canvas_paint(&canvas, copper);
    (void)cp_canvas_ring(&canvas, at(150.5, 40.25), 611, 899);
    cp_canvas_paint(&canvas, white);
    cp_view_labels_start(&labels, map);
    (void)add_label(CP_VIEW_LABEL_PART, CP_VIEW_PLACE_FAR, part, "R12 10k\xCE\xA9");
    (void)add_label(CP_VIEW_LABEL_NET, CP_VIEW_PLACE_NEAR, part, "~{RST}_3V3");
    cp_view_labels_draw(&labels, &canvas);
    for (int32_t i = 0; i < 30000; ++i) {
        CpCanvasColour colour = cp_canvas_pixel(&canvas, i % 200, i / 200);
        const uint8_t bytes[3] = {colour.red, colour.green, colour.blue};
        for (size_t k = 0U; k < 3U; ++k) {
            hash = (hash ^ bytes[k]) * 1099511628211ULL;
        }
    }
    if (hash != 0x4EB6DC5D19F3518CULL) {
        failures++;
        printf("FAIL the pixels have the hash 0x%016llX\n", (unsigned long long)hash);
    }
}

/* ---- Scale --------------------------------------------------------------- */

static void check_frame(CpViewArea wanted, int32_t size)
{
    CpViewFrame frame;
    check(cp_view_frame_fit(&frame, &wanted, size), "frame");
    check(frame.width <= size && frame.height <= size && (frame.width == size || frame.height == size),
          "frame uses the size");
    check(frame.area.left <= wanted.left && frame.area.right >= wanted.right
          && frame.area.top <= wanted.top && frame.area.bottom >= wanted.bottom,
          "frame contains the area");
    /* The four corners of the area are on the map, within one pixel. */
    const CpBoardPoint low = {(int32_t)wanted.left, (int32_t)wanted.top};
    const CpBoardPoint high = {(int32_t)wanted.right, (int32_t)wanted.bottom};
    CpCanvasPoint a = cp_view_point(&frame, low);
    CpCanvasPoint b = cp_view_point(&frame, high);
    check(a.x >= (frame.map.left - 1) * U && a.y >= (frame.map.top - 1) * U
          && b.x <= (frame.map.right + 1) * U && b.y <= (frame.map.bottom + 1) * U,
          "area on the map");
    int64_t across = (int64_t)(b.x - a.x) * (wanted.bottom - wanted.top);
    int64_t down = (int64_t)(b.y - a.y) * (wanted.right - wanted.left);
    int64_t error = across > down ? across - down : down - across;
    int64_t side = (wanted.right - wanted.left) + (wanted.bottom - wanted.top);
    check(error <= 2 * side, "same scale in both directions");
}

/* Known positions, calculated from the text of a picture: x = left + (px - 52)
 * times the size of a pixel. */
static void test_known_place(void)
{
    const CpViewArea wanted = {0, 0, 97200000, 48600000};
    CpViewFrame frame;
    check(cp_view_frame_fit(&frame, &wanted, 1024), "frame of a known size");
    const CpBoardPoint corner = {0, 0};
    const CpBoardPoint middle = {48600000, 24300000};
    CpCanvasPoint a = cp_view_point(&frame, corner);
    CpCanvasPoint b = cp_view_point(&frame, middle);
    check(cp_view_pixel_pm(&frame) == 100000000 && a.x == 52 * U && a.y == 0
          && b.x == (52 + 486) * U && b.y == 243 * U && cp_view_length(&frame, 1000000) == 10 * U,
          "known positions");
}

static void test_frames(void)
{
    static const int32_t sizes[3] = {CP_VIEW_MIN_SIZE, CP_VIEW_DEFAULT_SIZE, CP_VIEW_MAX_SIZE};
    static const CpViewArea areas[6] = {
        {100000000, 80000000, 110000000, 88000000}, {0, 0, 1000000, 90000000},
        {-5000000, -5000000, 200000000, -4000000}, {1000, 1000, 2000, 2000},
        {-2147483647, -2147483647, 2147483647, 2147483647}, {0, 0, 7, 500000000}
    };
    CpViewFrame frame;
    for (size_t i = 0U; i < 18U; ++i) {
        check_frame(areas[i % 6U], sizes[i / 6U]);
    }
    const CpViewArea reversed = {10, 0, 0, 10};
    const CpViewArea huge = {0, 0, INT64_MAX, 10};
    check(!cp_view_frame_fit(&frame, &reversed, 1024) && !cp_view_frame_fit(&frame, &huge, 1024)
          && !cp_view_frame_fit(&frame, &areas[0], 399)
          && !cp_view_frame_fit(&frame, &areas[0], 1281), "frame limits");
    check(cp_view_frame_fit(&frame, &areas[0], 1024), "frame for boxes");
    const CpBoardBox outside = {{0, 0}, {1000000, 1000000}};
    const CpBoardBox none = {{105000000, 85000000}, {104000000, 84000000}};
    const CpBoardBox whole = {{0, 0}, {900000000, 900000000}};
    CpCanvasRect pixels = cp_view_pixels(&frame, outside);
    check(pixels.left >= pixels.right && !cp_view_touches(&frame, none), "box outside the area");
    pixels = cp_view_pixels(&frame, whole);
    check(pixels.left == frame.map.left && pixels.right == frame.map.right
          && pixels.top == frame.map.top && pixels.bottom == frame.map.bottom, "box is cut");
}

int main(void)
{
    test_png();
    test_shape_areas();
    test_polygon_holes();
    test_seams_and_clips();
    test_random_arcs();
    test_short_lines();
    test_work_limit();
    test_work_outside();
    test_paint();
    test_letters();
    test_text();
    test_label_places();
    test_part_names();
    test_hidden_part();
    test_label_rules();
    test_far_label();
    test_same_pixels();
    test_known_place();
    test_frames();
    if (failures > 0) {
        printf("%d checks failed\n", failures);
        return 1;
    }
    return puts("PASS unit_view") == EOF ? 1 : 0;
}
