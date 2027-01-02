#include "measure_kicad_draw.h"
#include "measure_testing.h"

/* The parts of the generated boards: see measure_kicad_draw.h. */

static uint32_t state = 1U;
static CpBoardPoint origin = {0, 0};
static unsigned names = 0U; /* The number of vias and pads, for their UUIDs. */

void mk_start_random(uint32_t seed)
{
    state = seed * 2654435769U + 1U;
}

unsigned mk_name(void)
{
    names++;
    return names;
}

int32_t mk_pick(int32_t low, int32_t high)
{
    state ^= state << 13U;
    state ^= state >> 17U;
    state ^= state << 5U;
    return low + (int32_t)(state % (uint32_t)(high - low + 1));
}

double mk_mm(int32_t nm)
{
    return (double)nm / (double)MM;
}

CpBoardPoint mk_at(int32_t x, int32_t y)
{
    const CpBoardPoint result = {origin.x + x, origin.y + y};
    return result;
}

void mk_start_board(const MkGrid *grid)
{
    names = 0U;
    mt_board();
    mt_again_without_edge();
    mt_add("(gr_rect (start -5 -5) (end %.6f %.6f) (stroke (width 0.1) (type solid)) (fill no)\n"
           " (layer \"Edge.Cuts\") (uuid edge))\n", mk_mm(grid->columns * grid->size.x) + 5.0,
           mk_mm(grid->rows * grid->size.y) + 5.0);
}

void mk_go_to_cell(const MkGrid *grid, int32_t cell)
{
    origin.x = cell % grid->columns * grid->size.x;
    origin.y = cell / grid->columns * grid->size.y;
}

void mk_via(CpBoardPoint place, const char *net, int32_t size)
{
    const unsigned name = mk_name();
    mt_add("(via (at %.6f %.6f) (size %.6f) (drill %.6f) (layers \"F.Cu\" \"B.Cu\")"
           " (net \"%s\") (uuid v%u))\n", mk_mm(place.x), mk_mm(place.y), mk_mm(size),
           mk_mm(size / 2), net, name);
}

void mk_one_pad(CpBoardPoint place, const char *net)
{
    static const char *const forms[] = {"circle", "rect", "oval", "roundrect"};
    const int form = mk_pick(0, 3);
    const double wide = mk_mm(mk_pick(400 * UM, 1500 * UM));
    const double high = form == 0 ? wide : mk_mm(mk_pick(400 * UM, 1500 * UM));
    const bool hole = (bool)(mk_pick(0, 3) == 0);
    const unsigned name = mk_name();
    mt_add("(footprint \"T:P1\" (layer \"F.Cu\") (uuid TP%u) (at %.6f %.6f %d)\n"
           "(property \"Reference\" \"TP%u\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" %s %s (at 0 0 %d) (size %.6f %.6f)%s (layers %s)%s (net \"%s\")"
           " (uuid p%u)))\n", name, mk_mm(place.x), mk_mm(place.y), 0, name,
           hole ? "thru_hole" : "smd", forms[form], 15 * mk_pick(0, 23), wide, high,
           hole ? " (drill 0.3)" : "", hole ? "\"*.Cu\" \"*.Mask\"" : "\"F.Cu\" \"F.Mask\"",
           form == 3 ? " (roundrect_rratio 0.25)" : "", net, name);
}

void mk_arc(const char *layer, CpBoardPoint from, CpBoardPoint to, const char *net)
{
    const double x = 0.5 * ((double)from.x + to.x);
    const double y = 0.5 * ((double)from.y + to.y);
    const double bend = (double)mk_pick(5, 40) / 100.0;
    const unsigned name = mk_name();
    mt_add("(arc (start %.6f %.6f) (mid %.6f %.6f) (end %.6f %.6f) (width 0.2) (layer \"%s\")"
           " (net \"%s\") (uuid arc%u))\n", mk_mm(from.x), mk_mm(from.y),
           (x + bend * ((double)to.y - from.y)) / 1e6, (y - bend * ((double)to.x - from.x)) / 1e6,
           mk_mm(to.x), mk_mm(to.y), layer, net, name);
}

void mk_random_way(const CpBoardPoint *points, int count, const char *net)
{
    static const char *const layers[] = {"F.Cu", "In1.Cu", "In2.Cu", "B.Cu"};
    int layer = 0;
    for (int i = 0; i + 1 < count; ++i) {
        if (mk_pick(0, 3) == 0) {
            mk_arc(layers[layer], points[i], points[i + 1], net);
        } else {
            mt_track(layers[layer], points[i], points[i + 1], mk_pick(2, 10) * 50 * UM, net);
        }
        const int next = i + 2 < count ? mk_pick(0, 5) : 0;
        if (i + 2 == count ? layer != 0 : next < 4 && next != layer) {
            mk_via(points[i + 1], net, 600 * UM);
            layer = next;
        }
    }
}

static void write_points(const CpBoardPoint *points, size_t count)
{
    mt_add(" (pts");
    for (size_t i = 0U; i < count; ++i) {
        mt_add(" (xy %.6f %.6f)", mk_mm(points[i].x), mk_mm(points[i].y));
    }
    mt_add(")");
}

void mk_zone(const char *net, const char *layer, const CpBoardPoint *points, size_t count)
{
    mt_add("(zone (net \"%s\") (layer \"%s\") (uuid zone%u) (hatch edge 0.5)\n"
           "(connect_pads yes (clearance 0.2)) (min_thickness 0.1) (fill yes (thermal_gap 0.3)\n"
           " (thermal_bridge_width 0.3))\n(polygon", net, layer, mk_name());
    write_points(points, count);
    mt_add(")\n(filled_polygon (layer \"%s\")", layer);
    write_points(points, count);
    mt_add("))\n");
}
