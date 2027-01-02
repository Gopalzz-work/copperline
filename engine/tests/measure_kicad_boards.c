#include "measure_kicad.h"
#include <math.h>
#include <string.h>
#include "measure_kicad_draw.h"
#include "measure_testing.h"

/* The generated boards of the paired runs with traces and pairs. */

/* ---- Traces of single nets ------------------------------------------------------------- */

/* Two pads with a wide track and a narrow one between them. The width is that of the wide one. */
static void loop_of_tracks(const char *net)
{
    const CpBoardPoint points[4] = {mk_at(1500 * UM, 4500 * UM), mk_at(4 * MM, 1200 * UM),
                                    mk_at(10 * MM, 1200 * UM), mk_at(13 * MM, 4500 * UM)};
    const int32_t narrow = mk_pick(2, 4) * 50 * UM;
    mk_one_pad(points[0], net);
    mk_one_pad(points[3], net);
    for (int i = 0; i < 3; ++i) {
        mt_track("F.Cu", points[i], points[i + 1], narrow, net);
    }
    mt_track("F.Cu", points[0], points[3], narrow + mk_pick(1, 3) * 50 * UM, net);
}

/* A via or a pin without a ring on the inner layers, with a hole of 0.4 mm. */
static void bare_hole(CpBoardPoint place, const char *net, bool pin)
{
    static const char rings[] = "(remove_unused_layers yes) (keep_end_layers yes)";
    const unsigned name = mk_name();
    if (pin) {
        mt_add("(footprint \"T:J\" (layer \"F.Cu\") (uuid B%u) (at %.6f %.6f)\n"
               "(property \"Reference\" \"B%u\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(pad \"1\" thru_hole circle (at 0 0) (size 0.9 0.9) (drill 0.4) (layers \"*.Cu\")"
               " %s (net \"%s\") (uuid b%u)))\n", name, mk_mm(place.x), mk_mm(place.y), name,
               rings, net, name);
    } else {
        mt_add("(via (at %.6f %.6f) (size 0.9) (drill 0.4) (layers \"F.Cu\" \"B.Cu\") %s"
               " (net \"%s\") (uuid b%u))\n", mk_mm(place.x), mk_mm(place.y), rings, net, name);
    }
}

/* A trace through such a hole, and copper of another net beside its wall on an inner layer: a trace
 * or a zone. The two nets have pads at their ends. A hole that has only the zone beside it would
 * get the net of the zone when KiCad opens the board. */
static void copper_beside_wall(const char *net, bool pin, bool zone)
{
    char other[24];
    const char *layer = mk_pick(0, 1) == 0 ? "In1.Cu" : "In2.Cu";
    const int32_t width = mk_pick(2, 5) * 50 * UM;
    const CpBoardPoint hole = mk_at(7 * MM, 2500 * UM);
    const int32_t top = hole.y + 200 * UM + mk_pick(150 * UM, 400 * UM);
    const CpBoardPoint ends[4] = {mk_at(1500 * UM, 1500 * UM), mk_at(12500 * UM, 1500 * UM),
                                  mk_at(1500 * UM, 5500 * UM), mk_at(12500 * UM, 5500 * UM)};
    (void)snprintf(other, sizeof other, "W%s", net);
    bare_hole(hole, net, pin);
    mk_one_pad(ends[0], net);
    mt_track("F.Cu", ends[0], hole, 200 * UM, net);
    mt_track("B.Cu", hole, ends[1], 200 * UM, net);
    mk_via(ends[1], net, 600 * UM);
    mk_one_pad(ends[1], net);
    if (zone) {
        const CpBoardPoint corners[4] = {{hole.x - 3 * MM, top}, {hole.x + 3 * MM, top},
                                         {hole.x + 3 * MM, top + 2 * MM},
                                         {hole.x - 3 * MM, top + 2 * MM}};
        mk_zone(other, layer, corners, 4U);
        return;
    }
    for (int i = 0; i < 2; ++i) {
        const int32_t line = top + width / 2;
        const CpBoardPoint near = {hole.x + (i == 0 ? -1 : 1) * 2 * MM, line};
        mk_via(ends[2 + i], other, 600 * UM);
        mk_one_pad(ends[2 + i], other);
        mt_track(layer, ends[2 + i], near, width, other);
        mt_track(layer, near, (CpBoardPoint){hole.x, line}, width, other);
    }
}

/* Loops, and holes without a ring. This is a board of its own, because KiCad gives at most 199
 * results of one kind. */
static void make_walls(void)
{
    const MkGrid grid = {6, 6, {15 * MM, 7 * MM}};
    mk_start_board(&grid);
    for (int32_t cell = 0; cell < grid.columns * grid.rows; ++cell) {
        char net[16];
        (void)snprintf(net, sizeof net, "S%d", (int)cell);
        mk_go_to_cell(&grid, cell);
        if (cell % 3 == 0) {
            loop_of_tracks(net);
        } else {
            copper_beside_wall(net, (bool)(cell % 2 == 1), (bool)(cell % 3 == 2));
        }
    }
}

/* Each cell has one net with two or three pads. Some are not completely routed. */
static void make_routes(void)
{
    const MkGrid grid = {10, 12, {15 * MM, 7 * MM}};
    mk_start_board(&grid);
    for (int32_t cell = 0; cell < grid.columns * grid.rows; ++cell) {
        CpBoardPoint points[7];
        char net[16];
        const int count = mk_pick(2, 7);
        (void)snprintf(net, sizeof net, cell % 17 == 16 ? "GND" : "S%d", (int)cell);
        mk_go_to_cell(&grid, cell);
        for (int i = 0; i < count; ++i) {
            points[i] = mk_at(mk_pick(i * 2 * MM + 700 * UM, i * 2 * MM + 2200 * UM),
                           mk_pick(800 * UM, 6200 * UM));
        }
        mk_one_pad(points[0], net);
        mk_one_pad(points[count - 1], net);
        mk_random_way(points, cell % 19 == 18 ? count - 1 : count, net);
        if (count > 3 && mk_pick(0, 1) == 0) {
            const int32_t down = mk_pick(800 * UM, 6200 * UM);
            const CpBoardPoint end = mk_at(points[1].x - mk_at(0, 0).x, down);
            mk_one_pad(end, net);
            mt_track("F.Cu", end, points[1], 200 * UM, net);
            mk_via(points[1], net, 500 * UM);
        }
    }
}

/* ---- Pairs ----------------------------------------------------------------------------- */

typedef struct {
    char nets[2][16];
    int32_t width;
    int32_t gap;
} Pair;

/* A part with a pad for each line. */
static void port(CpBoardPoint one, CpBoardPoint two, const Pair *pair, int32_t size)
{
    const unsigned name = mk_name();
    mt_add("(footprint \"T:P2\" (layer \"F.Cu\") (uuid J%u) (at %.6f %.6f)\n"
           "(property \"Reference\" \"J%u\" (at 0 0) (layer \"F.SilkS\"))\n", name, mk_mm(one.x),
           mk_mm(one.y), name);
    for (int i = 0; i < 2; ++i) {
        mt_add("(pad \"%d\" smd circle (at %.6f %.6f) (size %.6f %.6f) (layers \"F.Cu\" \"F.Mask\")"
               " (net \"%s\") (uuid J%u_%d))\n", i + 1, i == 0 ? 0.0 : mk_mm(two.x - one.x),
               i == 0 ? 0.0 : mk_mm(two.y - one.y), mk_mm(size), mk_mm(size), pair->nets[i],
               name, i + 1);
    }
    mt_add(")\n");
}

static void line(const char *layer, const CpBoardPoint *points, int count, const Pair *pair,
                 int which)
{
    for (int i = 0; i + 1 < count; ++i) {
        mt_track(layer, points[i], points[i + 1], pair->width, pair->nets[which]);
    }
}

/* Two straight lines from pad to pad. */
static void straight(const Pair *pair)
{
    const int32_t low = 4 * MM + pair->gap + pair->width;
    const int32_t more = mk_pick(0, 1) * mk_pick(100 * UM, 3 * MM);
    const CpBoardPoint one[2] = {mk_at(2 * MM, 4 * MM), mk_at(30 * MM, 4 * MM)};
    const CpBoardPoint two[2] = {mk_at(2 * MM, low), mk_at(30 * MM + more, low)};
    port(one[0], two[0], pair, pair->width);
    port(one[1], two[1], pair, pair->width);
    line("F.Cu", one, 2, pair, 0);
    line("F.Cu", two, 2, pair, 1);
}

/* The pads have a larger pitch than the traces. */
static void funnel(const Pair *pair)
{
    const int32_t top = 4 * MM;
    const int32_t low = top + pair->gap + pair->width;
    const int32_t wide = mk_pick(300 * UM, 900 * UM);
    const CpBoardPoint one[6] = {mk_at(2 * MM, top - wide), mk_at(3 * MM, top - wide),
                                 mk_at(3 * MM + wide, top), mk_at(28 * MM, top),
                                 mk_at(28 * MM + wide, top - wide), mk_at(31 * MM, top - wide)};
    const CpBoardPoint two[6] = {mk_at(2 * MM, low + wide), mk_at(3 * MM, low + wide),
                                 mk_at(3 * MM + wide, low), mk_at(28 * MM, low),
                                 mk_at(28 * MM + wide, low + wide), mk_at(31 * MM, low + wide)};
    port(one[0], two[0], pair, 400 * UM);
    port(one[5], two[5], pair, 400 * UM);
    line("F.Cu", one, 6, pair, 0);
    line("F.Cu", two, 6, pair, 1);
}

/* The pair turns by 45 degrees two times and keeps its gap. Two layers have a part each if the
 * pair has vias. */
static void bends(const Pair *pair, bool vias)
{
    const int32_t pitch = pair->gap + pair->width;
    const int32_t shift = (int32_t)lround((double)pitch * 0.41421356237);
    const int32_t down = mk_pick(1 * MM, 2 * MM);
    const CpBoardPoint one[4] = {mk_at(2 * MM, 3 * MM), mk_at(12 * MM, 3 * MM),
                                 mk_at(12 * MM + down, 3 * MM + down),
                                 mk_at(30 * MM, 3 * MM + down)};
    const CpBoardPoint two[4] = {mk_at(2 * MM, 3 * MM + pitch),
                                 mk_at(12 * MM - shift, 3 * MM + pitch),
                                 mk_at(12 * MM - shift + down, 3 * MM + pitch + down),
                                 mk_at(30 * MM, 3 * MM + pitch + down)};
    const CpBoardPoint ends[2] = {mk_at(34 * MM, 3 * MM + down),
                                  mk_at(34 * MM, 3 * MM + pitch + down)};
    port(one[0], two[0], pair, pair->width);
    line("F.Cu", one, 4, pair, 0);
    line("F.Cu", two, 4, pair, 1);
    if (vias) {
        mk_via(one[3], pair->nets[0], pair->width + 100 * UM);
        mk_via(two[3], pair->nets[1], pair->width + 100 * UM);
        mt_track("B.Cu", one[3], ends[0], pair->width, pair->nets[0]);
        mt_track("B.Cu", two[3], ends[1], pair->width, pair->nets[1]);
        mk_via(ends[0], pair->nets[0], pair->width + 100 * UM);
        mk_via(ends[1], pair->nets[1], pair->width + 100 * UM);
        port(ends[0], ends[1], pair, pair->width);
    } else {
        port(one[3], two[3], pair, pair->width);
    }
}

/* The second line has a detour around nothing, with a slope or a right angle. */
static void detour(const Pair *pair, bool slope)
{
    const int32_t low = 3 * MM + pair->gap + pair->width;
    const int32_t deep = mk_pick(1000 * UM, 2500 * UM);
    const int32_t side = slope ? deep : 0;
    const CpBoardPoint one[2] = {mk_at(2 * MM, 3 * MM), mk_at(30 * MM, 3 * MM)};
    const CpBoardPoint two[6] = {mk_at(2 * MM, low), mk_at(10 * MM, low),
                                 mk_at(10 * MM + side, low + deep),
                                 mk_at(20 * MM - side, low + deep), mk_at(20 * MM, low),
                                 mk_at(30 * MM, low)};
    port(one[0], two[0], pair, pair->width);
    port(one[1], two[5], pair, pair->width);
    line("F.Cu", one, 2, pair, 0);
    line("F.Cu", two, 6, pair, 1);
}

/* Two straight lines that go down a little. The whole nanometres of their ends make a very small
 * angle between them. With a turn, the angle is up to 0.6 degrees. */
static void slope(const Pair *pair, bool turn)
{
    const CpBoardPoint end = {28 * MM, mk_pick(500 * UM, 2500 * UM)};
    const int32_t more = turn ? mk_pick(20 * UM, 300 * UM) : 0;
    const double length = hypot((double)end.x, (double)end.y);
    const double pitch = (double)pair->gap + (double)pair->width;
    const int32_t x = -(int32_t)lround(pitch * (double)end.y / length);
    const int32_t y = (int32_t)lround(pitch * (double)end.x / length);
    const CpBoardPoint one[2] = {mk_at(2 * MM, 3 * MM), mk_at(2 * MM + end.x, 3 * MM + end.y)};
    const CpBoardPoint two[2] = {mk_at(2 * MM + x, 3 * MM + y),
                                 mk_at(2 * MM + end.x + x, 3 * MM + end.y + y + more)};
    port(one[0], two[0], pair, pair->width);
    port(one[1], two[1], pair, pair->width);
    line("F.Cu", one, 2, pair, 0);
    line("F.Cu", two, 2, pair, 1);
}

/* A quarter of a circle to the right and down. ends gets its two ends. */
static void quarter(const Pair *pair, int which, CpBoardPoint middle, int32_t radius,
                    CpBoardPoint ends[2])
{
    const double part = (double)radius * 0.70710678118654752;
    ends[0] = (CpBoardPoint){middle.x, middle.y - radius};
    ends[1] = (CpBoardPoint){middle.x + radius, middle.y};
    mt_add("(arc (start %.6f %.6f) (mid %.6f %.6f) (end %.6f %.6f) (width %.6f)"
           " (layer \"F.Cu\") (net \"%s\") (uuid arc%u))\n", mk_mm(ends[0].x), mk_mm(ends[0].y),
           ((double)middle.x + part) / 1e6, ((double)middle.y - part) / 1e6, mk_mm(ends[1].x),
           mk_mm(ends[1].y), mk_mm(pair->width), pair->nets[which], mk_name());
}

/* A corner with two arcs around the same middle. */
static void curve(const Pair *pair)
{
    const int32_t radius = 2 * MM;
    const int32_t outer = radius + pair->gap + pair->width;
    const CpBoardPoint middle = mk_at(20 * MM, 1 * MM + outer);
    const int32_t end = middle.y + 2 * MM;
    const int32_t left = mk_at(2 * MM, 0).x;
    for (int i = 0; i < 2; ++i) {
        CpBoardPoint ends[2];
        quarter(pair, i, middle, i == 0 ? outer : radius, ends);
        mt_track("F.Cu", (CpBoardPoint){left, ends[0].y}, ends[0], pair->width, pair->nets[i]);
        mt_track("F.Cu", ends[1], (CpBoardPoint){ends[1].x, end}, pair->width, pair->nets[i]);
    }
    port((CpBoardPoint){left, middle.y - outer},
         (CpBoardPoint){left, middle.y - radius}, pair, pair->width);
    port((CpBoardPoint){middle.x + outer, end}, (CpBoardPoint){middle.x + radius, end}, pair,
         pair->width);
}

/* The same between two pads that are apart, on any nanometre, and with any line outside. */
static void bow(const Pair *pair)
{
    const int32_t radius = mk_pick(1 * MM, 3 * MM);
    const int32_t outer = radius + pair->gap + pair->width;
    const int outside = mk_pick(0, 1);
    const int32_t right = mk_pick(20 * MM, 21 * MM);
    const CpBoardPoint middle = mk_at(right, mk_pick(1500 * UM, 2 * MM) + outer);
    CpBoardPoint first[2];
    CpBoardPoint last[2];
    for (int i = 0; i < 2; ++i) {
        const int32_t apart = i == outside ? 800 * UM : -800 * UM;
        CpBoardPoint ends[2];
        quarter(pair, i, middle, i == outside ? outer : radius, ends);
        const CpBoardPoint start = {ends[0].x - 5 * MM, ends[0].y};
        first[i] = (CpBoardPoint){start.x - 2 * MM, start.y - apart};
        last[i] = (CpBoardPoint){ends[1].x + apart, ends[1].y + 1400 * UM};
        const CpBoardPoint from[3] = {first[i], start, ends[0]};
        line("F.Cu", from, 3, pair, i);
        mt_track("F.Cu", ends[1], last[i], pair->width, pair->nets[i]);
    }
    port(first[0], first[1], pair, 400 * UM);
    port(last[0], last[1], pair, 400 * UM);
}

static void one_pair(const Pair *pair, int32_t kind)
{
    switch (kind) {
    case 0:
        straight(pair);
        break;
    case 1:
        funnel(pair);
        break;
    case 2:
    case 3:
        detour(pair, (bool)(kind == 2));
        break;
    case 4:
        curve(pair);
        break;
    case 5:
    case 6:
        slope(pair, (bool)(kind == 6));
        break;
    case 9:
        bow(pair);
        break;
    default:
        bends(pair, (bool)(kind == 7));
        break;
    }
}

/* KiCad gives at most 199 results of one kind. This board has 198 tracks and arcs. */
static void make_pairs(void)
{
    enum { KINDS = 10 };
    const MkGrid grid = {5, 7, {38 * MM, 8 * MM}};
    mk_start_board(&grid);
    for (int32_t cell = 0; cell < grid.columns * grid.rows; ++cell) {
        Pair pair = {{"", ""}, mk_pick(2, 8) * 50 * UM, mk_pick(120 * UM, 600 * UM)};
        (void)snprintf(pair.nets[0], sizeof pair.nets[0], "D%d_P", (int)cell);
        (void)snprintf(pair.nets[1], sizeof pair.nets[1], "D%d_N", (int)cell);
        mk_go_to_cell(&grid, cell);
        one_pair(&pair, cell % KINDS);
    }
}

/* ---- The table of the boards ----------------------------------------------------------- */

bool mk_make_board(const char *name, const char *path, uint32_t seed)
{
    mk_start_random(seed);
    mt_start(path);
    mt_keep_file();
    if (strcmp(name, "routes") == 0) {
        make_routes();
    } else if (strcmp(name, "walls") == 0) {
        make_walls();
    } else if (strcmp(name, "pairs") == 0) {
        make_pairs();
    } else if (strcmp(name, "sides") == 0) {
        mk_make_sides();
    } else if (strcmp(name, "power") == 0) {
        mk_make_power();
    } else if (strcmp(name, "parts") == 0) {
        mk_make_parts();
    } else if (strcmp(name, "fills") == 0) {
        mk_make_fills();
    } else {
        printf("There is no board %s.\n", name);
        return false;
    }
    return (bool)(mt_open() && mt_failures() == 0);
}
