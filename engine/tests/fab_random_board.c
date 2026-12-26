/* Write a random board with all shapes of pads for the fabrication check.
 *
 * copperline-fab-random <seed> <style> <board.kicad_pcb> <bom.csv>
 *
 * The same seed and style always give the same board. KiCad then exports the board,
 * and the check must accept the files. So KiCad says what is correct, and not the
 * code of the check. */
#include <inttypes.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    COLUMNS = 5,
    ROWS = 4,
    PITCH_NM = 10000000,
    FIRST_NM = 105000000,
    PLACE_NM = 2000000,
    PADS = 4,
    PRIMITIVES = 3,
    CORNERS = 8,
    TEXT_CAP = 32,
    NET_CAP = 96
};

/* The style is a set of these letters. */
typedef struct {
    /* h: no pad and no via has a hole. */
    bool no_holes;
    /* o: the board has a drill origin. */
    bool origin;
    /* c: most pads have one common offset, and all pads of a part one angle. */
    bool common;
    /* m: the mask and the paste have margins. */
    bool margins;
    /* i: the board has two inner layers. */
    bool inner;
    /* d: the first two pads of a part have one number, and the last pad has no net. */
    bool doubles;
    /* n: the first two pads of a part cover each other and have one number without a
     * connection. As in KiCad, each of them has its own generated net. */
    bool open_pins;
    /* s: a custom pad is a rectangle of parts that touch or overlap, and its openings are
     * smaller than the pad. */
    bool seams;
    /* e: a custom pad has shapes with an overlap or a gap of at most 0.02 mm. */
    bool near;
    /* a: the outline, a pad and some tracks are arcs with a radius up to 30 m. */
    bool arcs;
    /* x: the same board as without this letter, but with one other overlap or radius. */
    bool other;
} Style;

typedef struct {
    int32_t x;
    int32_t y;
} Point;

typedef enum {
    SHAPE_CIRCLE = 0,
    SHAPE_RECT,
    SHAPE_OVAL,
    SHAPE_ROUND_RECT,
    SHAPE_CHAMFER,
    SHAPE_TRAPEZOID,
    SHAPE_CUSTOM,
    SHAPE_COUNT
} Shape;

typedef struct {
    Shape shape;
    Point size;
    Point offset;
    int32_t angle;
    bool drilled;
    bool plated;
    bool paste_only;
    Point drill;
} Pad;

typedef struct {
    FILE *out;
    Style style;
    uint32_t random;
    uint32_t next_id;
    /* The values of pick_other, and the one that the style x changes. */
    int32_t values;
    int32_t changed;
    Point common;
} Board;

static const double pi = 3.14159265358979323846;

static uint32_t next_random(Board *board)
{
    uint32_t value = board->random;
    value ^= value << 13U;
    value ^= value >> 17U;
    value ^= value << 5U;
    board->random = value;
    return value;
}

/* A whole number from least to most. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static int32_t pick(Board *board, int32_t least, int32_t most)
{
    uint32_t count = (uint32_t)(most - least) + 1U;
    return least + (int32_t)((next_random(board) >> 3U) % count);
}

static bool one_of(Board *board, int32_t count)
{
    return (bool)(pick(board, 1, count) == 1);
}

/* A length in steps of 0.01 mm, or of 1 nm for one of eight. */
static int32_t length(Board *board, int32_t least, int32_t most)
{
    if (one_of(board, 8)) {
        return pick(board, least, most);
    }
    return pick(board, least / 10000, most / 10000) * 10000;
}

/* The text of a number with six decimals. Each call uses the next text. */
static const char *mm(int32_t value)
{
    static char texts[16][TEXT_CAP];
    static size_t next = 0U;
    char *text = texts[next];
    next = (next + 1U) % 16U;
    int64_t size = value < 0 ? -(int64_t)value : value;
    (void)snprintf(text, (size_t)TEXT_CAP, "%s%" PRId64 ".%06" PRId64, value < 0 ? "-" : "",
                   size / 1000000, size % 1000000);
    return text;
}

static void write_id(Board *board)
{
    (void)fprintf(board->out, "(uuid \"71000000-0000-4000-8100-%012" PRIu32 "\")", board->next_id);
    board->next_id++;
}

/* The rotation of KiCad: y goes down and the angle is counterclockwise. */
static Point turned(Point point, int32_t angle)
{
    double turn = (double)angle / 1000000.0 * pi / 180.0;
    Point result = {
        (int32_t)lround((double)point.x * cos(turn) + (double)point.y * sin(turn)),
        (int32_t)lround((double)point.y * cos(turn) - (double)point.x * sin(turn))};
    return result;
}

/* An angle in 10^-6 degrees. */
static int32_t random_angle(Board *board)
{
    int32_t kind = pick(board, 0, 5);
    if (kind < 2) {
        return pick(board, 0, 3) * 90000000;
    }
    if (kind == 2) {
        return pick(board, 0, 7) * 45000000;
    }
    return pick(board, 0, 3599) * 100000;
}

static void random_drill(Board *board, Pad *pad)
{
    int32_t least = pad->size.x < pad->size.y ? pad->size.x : pad->size.y;
    pad->plated = (bool)!one_of(board, 4);
    pad->drill.x = length(board, 300000, least - 200000);
    pad->drill.y = pad->drill.x;
    if (one_of(board, 3)) {
        pad->drill.x = length(board, 300000, pad->size.x - 200000);
        pad->drill.y = length(board, 300000, pad->size.y - 200000);
    }
    if (!pad->plated && one_of(board, 2)) {
        pad->drill = pad->size;
        pad->shape = pad->size.x == pad->size.y ? SHAPE_CIRCLE : SHAPE_OVAL;
        pad->offset = (Point){0, 0};
    }
}

static Pad random_pad(Board *board)
{
    Pad pad;
    (void)memset(&pad, 0, sizeof pad);
    pad.shape = (Shape)pick(board, 0, (int32_t)SHAPE_COUNT - 1);
    pad.size.x = length(board, 600000, 2200000);
    pad.size.y = pad.shape == SHAPE_CIRCLE ? pad.size.x : length(board, 600000, 2200000);
    pad.angle = random_angle(board);
    if (one_of(board, 3)) {
        pad.offset.x = length(board, -400000, 400000);
        pad.offset.y = one_of(board, 2) ? 0 : length(board, -400000, 400000);
    }
    if (pad.shape == SHAPE_CUSTOM) {
        pad.size.x = length(board, 300000, 700000);
        pad.size.y = pad.size.x;
    }
    pad.plated = true;
    if (board->style.common) {
        pad.offset = one_of(board, 5) ? pad.offset : board->common;
        return pad;
    }
    if (!board->style.no_holes && pad.shape != SHAPE_CUSTOM && one_of(board, 3)) {
        pad.drilled = true;
        random_drill(board, &pad);
    }
    pad.paste_only = (bool)(!pad.drilled && one_of(board, 15));
    return pad;
}

/* The middle of an arc from zero to this end. KiCad writes only the real middle. */
static Point arc_middle(Board *board, Point end)
{
    double chord = hypot((double)end.x, (double)end.y);
    double height = chord * (double)pick(board, 10, 90) / 100.0 * (one_of(board, 2) ? 1.0 : -1.0);
    Point middle = {(int32_t)lround((double)end.x / 2.0 - (double)end.y / chord * height),
                    (int32_t)lround((double)end.y / 2.0 + (double)end.x / chord * height)};
    return middle;
}

static void write_stroke(const Board *board, int32_t width, bool filled)
{
    (void)fprintf(board->out, " (width %s) (fill %s))\n", mm(width), filled ? "yes" : "no");
}

/* A polygon around the middle of the pad. */
static void write_polygon(Board *board)
{
    int32_t count = pick(board, 3, CORNERS);
    int32_t start = pick(board, 0, 359);
    (void)fprintf(board->out, "(gr_poly (pts");
    for (int32_t i = 0; i < count; ++i) {
        double turn = ((double)start + 360.0 * (double)i / (double)count) * pi / 180.0;
        double reach = (double)length(board, 400000, 1300000);
        (void)fprintf(board->out, " (xy %s %s)", mm((int32_t)lround(reach * cos(turn))),
                      mm((int32_t)lround(reach * sin(turn))));
    }
    (void)fprintf(board->out, ")");
    write_stroke(board, one_of(board, 2) ? 0 : length(board, 50000, 200000), true);
}

/* One shape that touches the middle of the pad. */
static void write_primitive(Board *board)
{
    FILE *out = board->out;
    Point end = {length(board, -900000, 900000), length(board, 300000, 900000)};
    Point mid = {length(board, 200000, 700000), length(board, -600000, -200000)};
    int32_t width = length(board, 100000, 300000);
    int32_t radius = length(board, 300000, 600000);
    switch (pick(board, 0, 6)) {
    case 0:
        (void)fprintf(out, "(gr_line (start 0 0) (end %s %s) (width %s))\n", mm(end.x), mm(end.y),
                      mm(width));
        break;
    case 1:
        mid = arc_middle(board, end);
        (void)fprintf(out, "(gr_arc (start 0 0) (mid %s %s) (end %s %s) (width %s))\n", mm(mid.x),
                      mm(mid.y), mm(end.x), mm(end.y), mm(width));
        break;
    case 2:
        (void)fprintf(out, "(gr_circle (center %s 0) (end %s 0)", mm(radius), mm(2 * radius));
        write_stroke(board, width, one_of(board, 2));
        break;
    case 3:
        (void)fprintf(out, "(gr_rect (start %s %s) (end %s %s)", mm(-radius), mm(-width), mm(mid.x),
                      mm(end.y));
        write_stroke(board, one_of(board, 2) ? 0 : width, true);
        break;
    case 4:
        (void)fprintf(out, "(gr_curve (pts (xy 0 0) (xy %s %s) (xy %s %s) (xy %s %s)) (width %s))\n",
                      mm(mid.x), mm(mid.y), mm(end.x), mm(mid.y), mm(end.x), mm(end.y), mm(width));
        break;
    default:
        write_polygon(board);
        break;
    }
}

/* A rectangle from parts. The first part has the anchor. */
static void write_parts(Board *board)
{
    int32_t half = length(board, 200000, 700000);
    int32_t from = -length(board, 200000, 400000);
    int32_t count = pick(board, 2, 4);
    for (int32_t i = 0; i < count; ++i) {
        int32_t to = from + length(board, 250000, 400000);
        (void)fprintf(board->out, "(gr_rect (start %s %s) (end %s %s) (width 0) (fill yes))\n",
                      mm(from), mm(-half), mm(to), mm(half));
        from = to - (one_of(board, 2) ? 0 : length(board, 10000, 200000));
    }
}

/* One of two values, so that a board with the style x is equal to the other one but for one
 * of these values. Both boards use the same random numbers. */
static int32_t pick_other(Board *board, int32_t least, int32_t most)
{
    int32_t first = pick(board, least, most);
    int32_t second = pick(board, least, most);
    board->values++;
    return board->style.other && board->values == board->changed ? second : first;
}

/* A shape from its left side to its right side. The first one has the anchor. */
static void write_near_shape(Board *board, int32_t from, int32_t to, int32_t half)
{
    FILE *out = board->out;
    int32_t middle = from + (to - from) / 2;
    int32_t wide = to - from;
    switch (pick(board, 0, 4)) {
    case 0:
        (void)fprintf(out, "(gr_line (start %s %s) (end %s %s) (width %s))\n", mm(middle), mm(-half),
                      mm(middle), mm(half), mm(wide));
        break;
    case 1:
        (void)fprintf(out, "(gr_circle (center %s 0) (end %s 0) (width 0) (fill yes))\n", mm(middle), mm(to));
        break;
    case 2:
        (void)fprintf(out, "(gr_poly (pts (xy %s %s) (xy %s %s) (xy %s %s) (xy %s %s)) (width 0) (fill yes))\n",
                      mm(from), mm(-half), mm(to), mm(-half / 2), mm(to), mm(half / 3), mm(from), mm(half));
        break;
    default:
        (void)fprintf(out, "(gr_rect (start %s %s) (end %s %s) (width 0) (fill yes))\n", mm(from),
                      mm(-half), mm(to), mm(half));
        break;
    }
}

/* Shapes in a row. The seam between two of them is near the tolerance of the check. */
static void write_near(Board *board)
{
    int32_t from = -length(board, 200000, 400000);
    int32_t count = pick(board, 2, 4);
    for (int32_t i = 0; i < count; ++i) {
        int32_t to = from + 2 * length(board, 150000, 300000);
        write_near_shape(board, from, to, length(board, 200000, 700000));
        int32_t most = one_of(board, 2) ? 20000 : 8000;
        from = to - pick_other(board, -most, most);
    }
}

/* The height of an arc with a radius from 0.05 m to 30 m, but not more than the limit. */
static int32_t arc_height(Board *board, int32_t chord, int32_t most)
{
    double radius = pow(10.0, 7.7 + (double)pick_other(board, 0, 2800) / 1000.0);
    double half = (double)chord / 2.0;
    double height = radius > half ? radius - sqrt(radius * radius - half * half) : half;
    return (int32_t)lround(fmin(height, (double)most));
}

static void write_custom(Board *board)
{
    if (board->style.near) {
        (void)fprintf(board->out, "(options (clearance outline) (anchor circle)) (primitives\n");
        write_near(board);
        (void)fprintf(board->out, ")\n");
        return;
    }
    if (board->style.seams) {
        (void)fprintf(board->out, "(options (clearance outline) (anchor rect)) (primitives\n");
        write_parts(board);
        (void)fprintf(board->out, ")\n");
        return;
    }
    (void)fprintf(board->out, "(options (clearance outline) (anchor %s)) (primitives\n",
                  one_of(board, 2) ? "circle" : "rect");
    int32_t count = pick(board, 1, PRIMITIVES);
    for (int32_t i = 0; i < count; ++i) {
        write_primitive(board);
    }
    (void)fprintf(board->out, ")\n");
}

static void write_chamfer(Board *board)
{
    static const char *const names[4] = {"top_left", "top_right", "bottom_left", "bottom_right"};
    int32_t set = pick(board, 1, 15);
    (void)fprintf(board->out, "(chamfer_ratio 0.%02" PRId32 ") (chamfer", pick(board, 5, 50));
    for (int32_t i = 0; i < 4; ++i) {
        if (((uint32_t)set & (1U << (uint32_t)i)) != 0U) {
            (void)fprintf(board->out, " %s", names[i]);
        }
    }
    (void)fprintf(board->out, ")\n");
}

static void write_shape(Board *board, const Pad *pad)
{
    if (pad->shape == SHAPE_ROUND_RECT || pad->shape == SHAPE_CHAMFER) {
        (void)fprintf(board->out, "(roundrect_rratio 0.%02" PRId32 ")\n",
                      pad->shape == SHAPE_CHAMFER && one_of(board, 2) ? 0 : pick(board, 1, 50));
    }
    if (pad->shape == SHAPE_CHAMFER) {
        write_chamfer(board);
    }
    if (pad->shape == SHAPE_TRAPEZOID) {
        bool wide = one_of(board, 2);
        int32_t size = wide ? pad->size.y : pad->size.x;
        int32_t delta = length(board, 50000, size - 100000) * (one_of(board, 2) ? 1 : -1);
        (void)fprintf(board->out, "(rect_delta %s %s)\n", mm(wide ? delta : 0), mm(wide ? 0 : delta));
    }
    if (pad->shape == SHAPE_CUSTOM) {
        write_custom(board);
    }
}

static void write_drill(const Board *board, const Pad *pad)
{
    bool moved = (bool)(pad->offset.x != 0 || pad->offset.y != 0);
    if (!pad->drilled && !moved) {
        return;
    }
    (void)fprintf(board->out, "(drill");
    if (pad->drilled && pad->drill.x != pad->drill.y) {
        (void)fprintf(board->out, " oval %s %s", mm(pad->drill.x), mm(pad->drill.y));
    } else if (pad->drilled) {
        (void)fprintf(board->out, " %s", mm(pad->drill.x));
    }
    if (moved) {
        (void)fprintf(board->out, " (offset %s %s)", mm(pad->offset.x), mm(pad->offset.y));
    }
    (void)fprintf(board->out, ")\n");
}

static void write_margins(Board *board)
{
    if (board->style.near && one_of(board, 2)) {
        (void)fprintf(board->out, "(solder_mask_margin %s) (solder_paste_margin %s)\n",
                      mm(length(board, -40000, 60000)), mm(length(board, -60000, 0)));
        return;
    }
    if (board->style.seams) {
        (void)fprintf(board->out, "(solder_mask_margin %s) (solder_paste_margin %s)\n",
                      mm(length(board, -150000, -20000)), mm(length(board, -150000, -20000)));
        return;
    }
    if (!board->style.margins || one_of(board, 2)) {
        return;
    }
    (void)fprintf(board->out, "(solder_mask_margin %s)\n", mm(length(board, -100000, 200000)));
    if (one_of(board, 2)) {
        (void)fprintf(board->out, "(solder_paste_margin %s)\n", mm(length(board, -100000, 50000)));
    }
    if (one_of(board, 2)) {
        (void)fprintf(board->out, "(solder_paste_margin_ratio %s0.%02" PRId32 ")\n",
                      one_of(board, 4) ? "" : "-", pick(board, 1, 20));
    }
}

/* Write a pad. Its net has the number of the part and of the pad. */
static void write_pad(Board *board, const Pad *pad, Point at, const char *name, const char *net,
                      bool bottom)
{
    static const char *const shapes[SHAPE_COUNT] = {"circle", "rect", "oval", "roundrect",
                                                    "roundrect", "trapezoid", "custom"};
    const char *type = pad->drilled ? (pad->plated ? "thru_hole" : "np_thru_hole") : "smd";
    const char *side = bottom ? "B" : "F";
    (void)fprintf(board->out, "(pad \"%s\" %s %s (at %s %s %s) (size %s %s)\n", name, type,
                  shapes[pad->shape], mm(at.x), mm(at.y), mm(pad->angle), mm(pad->size.x),
                  mm(pad->size.y));
    write_drill(board, pad);
    if (pad->paste_only) {
        (void)fprintf(board->out, "(layers \"%s.Paste\")\n", side);
    } else if (pad->drilled) {
        (void)fprintf(board->out, "(layers \"*.Cu\" \"*.Mask\")\n");
        if (pad->plated && one_of(board, 3)) {
            (void)fprintf(board->out, "(remove_unused_layers yes) (keep_end_layers yes)\n");
        }
    } else {
        (void)fprintf(board->out, "(layers \"%s.Cu\" \"%s.Mask\" \"%s.Paste\")\n", side, side, side);
    }
    write_shape(board, pad);
    write_margins(board);
    if (net[0] != '\0') {
        (void)fprintf(board->out, "(net \"%s\") ", net);
    }
    if (net[0] == 'u') {
        (void)fprintf(board->out, "(pintype \"passive+no_connect\") ");
    }
    write_id(board);
    (void)fprintf(board->out, ")\n");
}

/* A track between two points of a layer. */
static void write_track(Board *board, Point from, Point to, const char *net, bool bottom)
{
    (void)fprintf(board->out,
                  "(segment (start %s %s) (end %s %s) (width 0.2) (layer \"%s.Cu\") (net \"%s\") ",
                  mm(from.x), mm(from.y), mm(to.x), mm(to.y), bottom ? "B" : "F", net);
    write_id(board);
    (void)fprintf(board->out, ")\n");
}

static Point add(Point left, Point right)
{
    Point sum = {left.x + right.x, left.y + right.y};
    return sum;
}

static void write_property(Board *board, const char *name, const char *value, const char *layer)
{
    (void)fprintf(board->out, "(property \"%s\" \"%s\" (at 0 0 0) (layer \"%s\") (hide yes) ", name,
                  value, layer);
    write_id(board);
    (void)fprintf(board->out, " (effects (font (size 1 1) (thickness 0.15))))\n");
}

/* The first two pads have one net and a track. The third pad has a track to a via. */
static void write_part(Board *board, int32_t number, FILE *bom)
{
    static const Point places[PADS] = {{-PLACE_NM, -PLACE_NM}, {PLACE_NM, -PLACE_NM},
                                       {-PLACE_NM, PLACE_NM}, {PLACE_NM, PLACE_NM}};
    Point at = {FIRST_NM + (number % COLUMNS) * PITCH_NM, FIRST_NM + (number / COLUMNS) * PITCH_NM};
    int32_t angle = random_angle(board);
    bool bottom = one_of(board, 3);
    Pad pads[PADS];
    Point middles[PADS];
    char nets[PADS][NET_CAP];
    char reference[TEXT_CAP];
    (void)snprintf(reference, sizeof reference, "U%" PRId32, number + 1);
    (void)fprintf(board->out, "(footprint \"fab:Random\" (layer \"%s.Cu\") ", bottom ? "B" : "F");
    write_id(board);
    (void)fprintf(board->out, " (at %s %s %s)\n", mm(at.x), mm(at.y), mm(angle));
    write_property(board, "Reference", reference, bottom ? "B.SilkS" : "F.SilkS");
    write_property(board, "Value", "RANDOM", bottom ? "B.Fab" : "F.Fab");
    (void)fprintf(board->out, "(attr smd)\n");
    for (int32_t i = 0; i < PADS; ++i) {
        char name[TEXT_CAP];
        pads[i] = random_pad(board);
        pads[i].angle = board->style.common ? angle : pads[i].angle;
        if (board->style.near && !one_of(board, 4)) {
            pads[i].shape = SHAPE_CUSTOM;
            pads[i].drilled = false;
        }
        if (pads[i].shape == SHAPE_CUSTOM && (board->style.seams || board->style.near)) {
            pads[i].size.x = pads[i].size.y = 100000;
        }
        Point place = places[i];
        if (i == 1 && board->style.open_pins) {
            place.x = places[0].x + length(board, -300000, 300000);
            place.y = places[0].y + length(board, -300000, 300000);
        }
        Point middle = turned(pads[i].offset, pads[i].angle);
        middles[i] = add(add(at, turned(place, angle)), middle);
        bool second = (bool)(i == 1 && (board->style.doubles || board->style.open_pins));
        (void)snprintf(name, sizeof name, "%" PRId32, second ? 1 : i + 1);
        (void)snprintf(nets[i], sizeof nets[i], "N%" PRId32 "_%" PRId32, number + 1, i == 1 ? 1 : i + 1);
        if (i < 2 && board->style.open_pins) {
            (void)snprintf(nets[i], sizeof nets[i], "unconnected-(%s-NC-Pad1)%s", reference,
                           i == 0 ? "" : "_1");
        }
        if (!pads[i].plated || pads[i].paste_only) {
            name[0] = '\0';
        }
        if (name[0] == '\0' || (i == PADS - 1 && board->style.doubles)) {
            nets[i][0] = '\0';
        }
        write_pad(board, &pads[i], place, name, nets[i], bottom);
    }
    (void)fprintf(board->out, "(embedded_fonts no))\n");
    if (nets[0][0] != '\0' && nets[1][0] != '\0' && !board->style.open_pins) {
        write_track(board, middles[0], middles[1], nets[0], bottom);
    }
    if (nets[2][0] != '\0' && !board->style.no_holes) {
        write_track(board, middles[2], at, nets[2], bottom);
        (void)fprintf(board->out, "(via (at %s %s) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\") "
                      "(net \"%s\") ", mm(at.x), mm(at.y), nets[2]);
        write_id(board);
        (void)fprintf(board->out, ")\n");
    }
    (void)fprintf(bom, "\"%s\",\"RANDOM\",\"fab:Random\",\"1\",\"\",\"C%" PRId32 "\"\n", reference,
                  number + 1);
}

static void write_start(Board *board)
{
    FILE *out = board->out;
    (void)fprintf(out, "(kicad_pcb (version 20260206) (generator \"pcbnew\") (generator_version \"10.0\")\n"
                  "(general (thickness 1.6) (legacy_teardrops no)) (paper \"A4\")\n"
                  "(title_block (title \"Random pads\") (rev \"A\"))\n(layers (0 \"F.Cu\" signal)\n");
    if (board->style.inner) {
        (void)fprintf(out, "(4 \"In1.Cu\" signal) (6 \"In2.Cu\" signal)\n");
    }
    (void)fprintf(out, "(2 \"B.Cu\" signal) (13 \"F.Paste\" user) (15 \"B.Paste\" user)\n"
                  "(5 \"F.SilkS\" user \"F.Silkscreen\") (7 \"B.SilkS\" user \"B.Silkscreen\")\n"
                  "(1 \"F.Mask\" user) (3 \"B.Mask\" user) (25 \"Edge.Cuts\" user)\n"
                  "(35 \"F.Fab\" user) (33 \"B.Fab\" user))\n(setup\n");
    int32_t mask = board->style.margins ? length(board, 0, 100000) : 0;
    (void)fprintf(out, "(pad_to_mask_clearance %s)\n", mm(mask));
    if (board->style.margins) {
        (void)fprintf(out, "(pad_to_paste_clearance %s)\n", mm(length(board, -60000, 0)));
    }
    (void)fprintf(out, "(allow_soldermask_bridges_in_footprints no) (tenting (front %s) (back yes))\n",
                  one_of(board, 2) ? "yes" : "no");
    if (board->style.origin) {
        int32_t x = 100000000 + length(board, 0, 2000000);
        int32_t y = 140000000 - length(board, 0, 2000000);
        (void)fprintf(out, "(aux_axis_origin %s %s)\n", mm(x), mm(y));
    }
    (void)fprintf(out, ")\n");
}

static void write_line_end(Board *board, const char *layer)
{
    (void)fprintf(board->out, " (stroke (width 0.05) (type default)) (layer \"%s\") ", layer);
    write_id(board);
    (void)fprintf(board->out, ")\n");
}

/* The four sides of the board as lines and arcs. The last side is in a footprint, so its
 * file has other coordinates for the same place. */
static void write_sides(Board *board)
{
    static const Point corners[4] = {{99000000, 99000000}, {151000000, 99000000},
                                     {151000000, 151000000}, {99000000, 151000000}};
    static const Point outside[4] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}};
    const Point zero = {120000000, 120000000};
    for (int32_t i = 0; i < 4; ++i) {
        Point a = corners[i];
        Point b = corners[(i + 1) % 4];
        int32_t height = arc_height(board, 52000000, 9000000);
        /* A high arc goes to the outside, because the parts are inside. */
        height = height < 1500000 && one_of(board, 2) ? -height : height;
        Point mid = {(a.x + b.x) / 2 + outside[i].x * height, (a.y + b.y) / 2 + outside[i].y * height};
        bool line = one_of(board, 5);
        if (i == 3) {
            int32_t angle = pick(board, 0, 3) * 90000000;
            const Point *ends[3] = {&a, &mid, &b};
            (void)fprintf(board->out, "(footprint \"fab:Side\" (layer \"F.Cu\") ");
            write_id(board);
            (void)fprintf(board->out, " (at 120 120 %s) (attr board_only exclude_from_pos_files exclude_from_bom)\n", mm(angle));
            (void)fprintf(board->out, line ? "(fp_line" : "(fp_arc");
            for (int32_t k = 0; k < 3; ++k) {
                static const char *const names[3] = {"start", "mid", "end"};
                const Point place = {ends[k]->x - zero.x, ends[k]->y - zero.y};
                Point own = turned(place, -angle);
                if (!line || k != 1) {
                    (void)fprintf(board->out, " (%s %s %s)", names[k], mm(own.x), mm(own.y));
                }
            }
            write_line_end(board, "Edge.Cuts");
            (void)fprintf(board->out, "(embedded_fonts no))\n");
        } else if (line) {
            (void)fprintf(board->out, "(gr_line (start %s %s) (end %s %s)", mm(a.x), mm(a.y), mm(b.x), mm(b.y));
            write_line_end(board, "Edge.Cuts");
        } else {
            (void)fprintf(board->out, "(gr_arc (start %s %s) (mid %s %s) (end %s %s)", mm(a.x), mm(a.y),
                          mm(mid.x), mm(mid.y), mm(b.x), mm(b.y));
            write_line_end(board, "Edge.Cuts");
        }
    }
}

/* Tracks and a pad as arcs below the parts. */
static void write_arcs(Board *board)
{
    for (int32_t i = 0; i < 2; ++i) {
        int32_t chord = length(board, 200000, 40000000);
        int32_t y = 142000000 + i * 3000000;
        int32_t x = 101000000;
        int32_t height = arc_height(board, chord, 900000) * (one_of(board, 2) ? 1 : -1);
        (void)fprintf(board->out, "(arc (start %s %s) (mid %s %s) (end %s %s) (width 0.2) (layer \"F.Cu\") (net \"ARC%" PRId32 "\") ",
                      mm(x), mm(y), mm(x + chord / 2), mm(y + height), mm(x + chord), mm(y), i + 1);
        write_id(board);
        (void)fprintf(board->out, ")\n");
    }
    int32_t half = length(board, 1000000, 20000000);
    int32_t height = arc_height(board, 2 * half, 900000);
    (void)fprintf(board->out, "(footprint \"fab:Arc\" (layer \"F.Cu\") ");
    write_id(board);
    (void)fprintf(board->out, " (at 125 148 %s)\n", one_of(board, 2) ? "0" : "180");
    write_property(board, "Reference", "ARC1", "F.SilkS");
    write_property(board, "Value", "ARC", "F.Fab");
    (void)fprintf(board->out, "(attr smd exclude_from_bom exclude_from_pos_files)\n(pad \"1\" smd custom (at 0 0) (size 0.3 0.3)\n"
                  "(layers \"F.Cu\" \"F.Mask\" \"F.Paste\") (net \"ARC3\") (options (clearance outline) (anchor circle)) (primitives\n"
                  "(gr_arc (start %s 0) (mid 0 %s) (end %s 0) (width 0.4))\n"
                  "(gr_line (start 0 0) (end 0 %s) (width 0.4))) ", mm(-half), mm(-height), mm(half), mm(-height));
    write_id(board);
    (void)fprintf(board->out, ")\n(embedded_fonts no))\n");
}

static void write_board(Board *board, FILE *bom)
{
    board->common = (Point){0, length(board, 300000, 700000)};
    write_start(board);
    (void)fprintf(bom, "\"Refs\",\"Value\",\"Footprint\",\"Qty\",\"DNP\",\"LCSC\"\n");
    for (int32_t i = 0; i < (int32_t)COLUMNS * (int32_t)ROWS; ++i) {
        write_part(board, i, bom);
    }
    if (board->style.arcs) {
        write_arcs(board);
        write_sides(board);
    } else {
        (void)fprintf(board->out, "(gr_rect (start 99 99) (end 151 141) (stroke (width 0.05) (type default)) "
                      "(fill no) (layer \"Edge.Cuts\") ");
        write_id(board);
        (void)fprintf(board->out, ")\n");
    }
    (void)fprintf(board->out, "(embedded_fonts no)\n)\n");
}

int main(int argc, char **argv)
{
    static Board board;
    if (argc != 5) {
        (void)fprintf(stderr, "usage: copperline-fab-random <seed> <style> <board> <bom>\n");
        return 2;
    }
    const char *style = argv[2];
    board.random = ((uint32_t)strtoul(argv[1], NULL, 10) * 2654435761U) | 1U;
    board.style = (Style){(bool)(strchr(style, 'h') != NULL), (bool)(strchr(style, 'o') != NULL),
                          (bool)(strchr(style, 'c') != NULL), (bool)(strchr(style, 'm') != NULL),
                          (bool)(strchr(style, 'i') != NULL), (bool)(strchr(style, 'd') != NULL),
                          (bool)(strchr(style, 'n') != NULL), (bool)(strchr(style, 's') != NULL),
                          (bool)(strchr(style, 'e') != NULL), (bool)(strchr(style, 'a') != NULL),
                          (bool)(strchr(style, 'x') != NULL)};
    /* A board has 7 radii, and about 60 overlaps. */
    board.changed = (int32_t)(strtoul(argv[1], NULL, 10) % (board.style.near ? 60U : 7U)) + 1;
    board.out = fopen(argv[3], "wb");
    FILE *bom = fopen(argv[4], "wb");
    bool ok = (bool)(board.out != NULL && bom != NULL);
    if (ok) {
        write_board(&board, bom);
    }
    ok = (bool)(board.out != NULL && fclose(board.out) == 0 && ok);
    ok = (bool)(bom != NULL && fclose(bom) == 0 && ok);
    return ok ? 0 : 1;
}
