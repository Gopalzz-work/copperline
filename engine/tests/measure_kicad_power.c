#include "measure_kicad_draw.h"
#include "measure_testing.h"
#include <math.h>
#include <stdio.h>

/* A board with zones for the width of the copper, and a board with courtyards. */

/* ---- Zones with narrow copper ---------------------------------------------------------- */

/* Two notches make a zone narrow. Each notch is at x, from the edge of the zone to y. It has a
 * flat end that is flat long, or a corner with flat = 0. */
typedef struct {
    CpBoardBox box;
    CpBoardPoint notch[2]; /* From the top edge and from the bottom edge. */
    int32_t flat;
    int32_t slope;
} Narrow;

static void narrow_zone(const Narrow *zone, const char *net)
{
    const CpBoardBox box = zone->box;
    const CpBoardPoint top = zone->notch[0];
    const CpBoardPoint low = zone->notch[1];
    const CpBoardPoint points[] = {
        box.min, {top.x - zone->slope, box.min.y}, top, {top.x + zone->flat, top.y},
        {top.x + zone->flat + zone->slope, box.min.y}, {box.max.x, box.min.y},
        box.max, {low.x + zone->flat + zone->slope, box.max.y}, {low.x + zone->flat, low.y}, low,
        {low.x - zone->slope, box.max.y}, {box.min.x, box.max.y}};
    mk_zone(net, "F.Cu", points, sizeof points / sizeof points[0]);
}

/* A zone from top to top + 8 mm whose narrowest copper has this width. */
static Narrow random_narrow(int32_t top, int32_t width)
{
    const bool corner = (bool)(mk_pick(0, 1) == 0);
    const int32_t x = mk_pick(12 * MM, 16 * MM);
    const int32_t y = top + mk_pick(3 * MM, 4 * MM);
    /* Between two corners, the narrowest copper can have any direction near the vertical one. */
    const int32_t aside = corner ? mk_pick(-width / 3, width / 3) : 0;
    const int32_t down = (int32_t)lround(sqrt((double)width * width - (double)aside * aside));
    const Narrow result = {
        {mk_at(4 * MM, top), mk_at(26 * MM, top + 8 * MM)},
        {mk_at(x, y), mk_at(x + aside, y + down)},
        corner ? 0 : mk_pick(500 * UM, 4000 * UM),
        mk_pick(200 * UM, 1500 * UM)};
    return result;
}

/* Two zones with a track between them. */
static void bridged_zones(const char *net, int32_t width)
{
    const CpBoardBox left = {mk_at(4 * MM, 2 * MM), mk_at(11 * MM, 10 * MM)};
    const CpBoardBox right = {mk_at(17 * MM, 2 * MM), mk_at(26 * MM, 10 * MM)};
    mt_plane(net, "F.Cu", left, NULL, 0U);
    mt_plane(net, "F.Cu", right, NULL, 0U);
    mt_track("F.Cu", mk_at(9 * MM, mk_pick(4 * MM, 8 * MM)),
             mk_at(19 * MM, mk_pick(4 * MM, 8 * MM)), width, net);
}

/* Two triangles with the long sides towards each other. The boxes around them overlap, so KiCad
 * compares the two zones. */
static void two_triangles(const char *net, int32_t cell)
{
    char other[16];
    const int32_t wide = mk_pick(15 * MM, 20 * MM);
    const int32_t high = mk_pick(5 * MM, 7 * MM);
    const CpBoardPoint one[3] = {mk_at(4 * MM, 2 * MM), mk_at(4 * MM + wide, 2 * MM),
                                 mk_at(4 * MM, 2 * MM + high)};
    const CpBoardPoint two[3] = {mk_at(26 * MM, 11 * MM), mk_at(26 * MM - wide, 11 * MM),
                                 mk_at(26 * MM, 11 * MM - high)};
    (void)snprintf(other, sizeof other, "T%d", (int)cell);
    mk_zone(net, "F.Cu", one, 3U);
    mk_zone(other, "F.Cu", two, 3U);
}

void mk_make_power(void)
{
    const MkGrid grid = {5, 8, {30 * MM, 20 * MM}};
    mk_start_board(&grid);
    for (int32_t cell = 0; cell < grid.columns * grid.rows; ++cell) {
        char net[16];
        const int32_t width = mk_pick(150 * UM, 2500 * UM);
        const int32_t kind = cell % 5;
        (void)snprintf(net, sizeof net, "I%d", (int)cell);
        mk_go_to_cell(&grid, cell);
        if (kind == 2) {
            two_triangles(net, cell);
            continue;
        }
        if (kind == 4) {
            bridged_zones(net, width);
        } else {
            const Narrow zone = random_narrow(2 * MM, width);
            narrow_zone(&zone, net);
        }
        if (kind == 3) {
            /* A second path from the left end to the right end. */
            const Narrow other = random_narrow(9900 * UM, mk_pick(150 * UM, 2500 * UM));
            narrow_zone(&other, net);
        }
        mk_one_pad(mk_at(6 * MM, 6 * MM), net);
        mk_one_pad(mk_at(24 * MM, 6 * MM), net);
    }
}

/* ---- Courtyards ------------------------------------------------------------------------ */

static void courtyard(const char *layer, int32_t wide, int32_t high)
{
    const double x = mk_mm(wide);
    const double y = mk_mm(high);
    const unsigned name = mk_name();
    static const char *const end = "(stroke (width 0.05) (type solid)) (fill no)";
    switch (mk_pick(0, 3)) {
    case 0:
        mt_add("(fp_circle (center 0 0) (end %.6f 0) %s (layer \"%s\") (uuid y%u))\n", x, end,
               layer, name);
        break;
    case 1:
        mt_add("(fp_poly (pts (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f)"
               " (xy %.6f 0)) %s (layer \"%s\") (uuid y%u))\n", -x, -y, x * 0.5, -y, x, y * 0.3,
               x * 0.2, y, -x * 1.3, end, layer, name);
        break;
    default:
        mt_add("(fp_rect (start %.6f %.6f) (end %.6f %.6f) %s (layer \"%s\") (uuid y%u))\n", -x, -y,
               x, y, end, layer, name);
        break;
    }
}

static void part(CpBoardPoint place, int32_t angle, CpBoardPoint size)
{
    const unsigned name = mk_name();
    const int32_t sides = mk_pick(0, 5); /* 0 is the bottom, 1 is both, and others are the top. */
    mt_add("(footprint \"T:C\" (layer \"%s\") (uuid C%u) (at %.6f %.6f %d)\n"
           "(property \"Reference\" \"C%u\" (at 0 0) (layer \"F.SilkS\"))\n",
           sides == 0 ? "B.Cu" : "F.Cu", name, mk_mm(place.x), mk_mm(place.y), (int)angle, name);
    if (sides > 0) {
        courtyard("F.CrtYd", size.x, size.y);
    }
    if (sides < 2) {
        courtyard("B.CrtYd", size.x, size.y);
    }
    mt_add(")\n");
}

/* A round courtyard: a circle, or two arcs with a random start and direction. */
static void round_yard(int32_t radius)
{
    static const char *const end = "(stroke (width 0.05) (type solid)) (layer \"F.CrtYd\")";
    if (mk_pick(0, 1) == 0) {
        mt_add("(fp_circle (center 0 0) (end %.6f 0) %s (uuid y%u))\n", mk_mm(radius), end,
               mk_name());
        return;
    }
    const double start = (double)mk_pick(0, 360) * acos(-1.0) / 180.0;
    const double half = (double)mk_pick(80, 100) * acos(-1.0) / 180.0;
    const double sizes[3] = {start, start + half, start + 2.0 * half};
    const double other = start + half + acos(-1.0);
    double x[4];
    double y[4];
    for (int i = 0; i < 4; ++i) {
        const double angle = i < 3 ? sizes[i] : other;
        x[i] = mk_mm(radius) * cos(angle);
        y[i] = mk_mm(radius) * sin(angle);
    }
    const bool turned = (bool)(mk_pick(0, 1) == 0);
    const int from = turned ? 0 : 2;
    const int to = 2 - from;
    mt_add("(fp_arc (start %.6f %.6f) (mid %.6f %.6f) (end %.6f %.6f) %s (uuid y%u))\n", x[0], y[0],
           x[1], y[1], x[2], y[2], end, mk_name());
    mt_add("(fp_arc (start %.6f %.6f) (mid %.6f %.6f) (end %.6f %.6f) %s (uuid y%u))\n", x[from],
           y[from], x[3], y[3], x[to], y[to], end, mk_name());
}

/* Two round courtyards in a random direction that overlap by 4 um to 16 um. KiCad has polygons in
 * place of them, so the side where they touch has an effect. */
static void two_round(void)
{
    const int32_t one = mk_pick(400 * UM, 2500 * UM);
    const int32_t two = mk_pick(400 * UM, 2500 * UM);
    const double apart = (double)one + (double)two - (double)mk_pick(4 * UM, 16 * UM);
    const double angle = (double)mk_pick(0, 360000) / 360000.0 * 2.0 * acos(-1.0);
    const CpBoardPoint first = mk_at(6 * MM, 5 * MM);
    const CpBoardPoint places[2] = {
        first, {first.x + (int32_t)lround(apart * cos(angle)),
                first.y + (int32_t)lround(apart * sin(angle))}};
    for (int i = 0; i < 2; ++i) {
        const unsigned name = mk_name();
        mt_add("(footprint \"T:C\" (layer \"F.Cu\") (uuid C%u) (at %.6f %.6f)\n"
               "(property \"Reference\" \"C%u\" (at 0 0) (layer \"F.SilkS\"))\n", name,
               mk_mm(places[i].x), mk_mm(places[i].y), name);
        round_yard(i == 0 ? one : two);
        mt_add(")\n");
    }
}

/* Two rectangles that touch, with this distance between them. It is negative for an overlap. */
static void two_near(int32_t distance)
{
    const int32_t wide = mk_pick(500 * UM, 2000 * UM);
    const int32_t other = mk_pick(500 * UM, 2000 * UM);
    const CpBoardPoint places[2] = {mk_at(3 * MM, 3 * MM), mk_at(3 * MM + wide + other + distance,
                                                                 3 * MM)};
    for (int i = 0; i < 2; ++i) {
        const unsigned name = mk_name();
        const double x = mk_mm(i == 0 ? wide : other);
        mt_add("(footprint \"T:C\" (layer \"F.Cu\") (uuid C%u) (at %.6f %.6f)\n"
               "(property \"Reference\" \"C%u\" (at 0 0) (layer \"F.SilkS\"))\n"
               "(fp_rect (start %.6f -1) (end %.6f 1) (stroke (width 0.05) (type solid)) (fill no)"
               " (layer \"F.CrtYd\") (uuid y%u)))\n", name, mk_mm(places[i].x), mk_mm(places[i].y),
               name, -x, x, name);
    }
}

void mk_make_parts(void)
{
    const MkGrid grid = {8, 9, {14 * MM, 14 * MM}};
    static const int32_t distances[] = {0, 1, -1, -5000, -9900, -10100, -15000, 5000};
    mk_start_board(&grid);
    for (int32_t cell = 0; cell < grid.columns * grid.rows; ++cell) {
        mk_go_to_cell(&grid, cell);
        if (cell < 8) {
            two_near(distances[cell]);
            continue;
        }
        if (cell < 40) {
            two_round();
            continue;
        }
        const CpBoardPoint first = mk_at(3 * MM, 4 * MM);
        const CpBoardPoint second = mk_at(mk_pick(5 * MM, 8 * MM), mk_pick(2 * MM, 7 * MM));
        part(first, 15 * mk_pick(0, 23), (CpBoardPoint){mk_pick(500 * UM, 2200 * UM),
                                                        mk_pick(500 * UM, 2200 * UM)});
        part(second, 15 * mk_pick(0, 23), (CpBoardPoint){mk_pick(500 * UM, 2200 * UM),
                                                         mk_pick(500 * UM, 2200 * UM)});
    }
}
