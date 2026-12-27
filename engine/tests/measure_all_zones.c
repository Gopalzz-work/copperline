#include "measure_all.h"
#include <string.h>

/* The filled zones of the board in measure_all_board.c. KiCad writes a fill with holes as one
 * outline: it goes to each hole and back on the same way. The numbers are in micrometres. */

enum {
    CIRCLE = 32,
    HOLES_MAX = 32,
    GAP = 260 /* 0.25 mm, and the difference between a circle and its 32 lines. */
};

static const MaBoard *now = NULL;

static double mm(int64_t um)
{
    return (double)um / 1e3;
}

/* A hole in a fill. With shape, it is this outline in place of a circle. An outline starts at
 * its lowest corner. */
typedef struct {
    int32_t x;
    int32_t y;
    int32_t radius;
    const int32_t (*shape)[2];
    size_t corners;
} Hole;

typedef MaPour Pour;

static Hole holes[HOLES_MAX];
static size_t hole_count = 0U;

static void add_hole(const Pour *pour, Hole hole)
{
    if (hole.x <= pour->min_x || hole.x >= pour->max_x || hole.y <= pour->min_y
        || hole.y >= pour->max_y) {
        return;
    }
    if (hole_count == (size_t)HOLES_MAX) {
        CHECK(false, "the list of holes is large enough");
        return;
    }
    /* From the left to the right, and from the bottom to the top. */
    size_t at = hole_count;
    while (at > 0U && (holes[at - 1U].x > hole.x
                       || (holes[at - 1U].x == hole.x && holes[at - 1U].y < hole.y))) {
        holes[at] = holes[at - 1U];
        at--;
    }
    holes[at] = hole;
    hole_count++;
}

/* The openings for the tracks of a board with two layers, 0.25 mm around them. */
static const int32_t supply_gap[][2] = {
    {5000, 8645}, {4450, 8645}, {4450, 1150}, {15350, 1150}, {15350, 8645}, {14250, 8645},
    {14250, 1850}, {8350, 1850}, {8350, 4050}, {7250, 4050}, {7250, 1850}, {5550, 1850},
    {5550, 8645}};
static const int32_t out_gap[][2] = {
    {55000, 26550}, {54450, 26550}, {54450, 17550}, {43450, 17550}, {43450, 16450},
    {55550, 16450}, {55550, 26550}};
static const int32_t load_gap[][2] = {
    {66000, 35100}, {60750, 35100}, {60750, 27550}, {59750, 27550}, {59750, 26200},
    {62250, 26200}, {62250, 32900}, {67830, 32900}, {67830, 35100}};

static void add_openings(const Pour *pour)
{
    const Hole supply = {5000, 8645, 0, supply_gap, sizeof supply_gap / sizeof supply_gap[0]};
    const Hole out = {55000, 26550, 0, out_gap, sizeof out_gap / sizeof out_gap[0]};
    const Hole load = {66000, 35100, 0, load_gap, sizeof load_gap / sizeof load_gap[0]};
    add_hole(pour, supply);
    add_hole(pour, out);
    add_hole(pour, load);
}

/* The slot goes around from its lowest corner on the left. */
static void add_slot(const Pour *pour)
{
    static int32_t corners[4][2];
    const int32_t *slot = now->slot;
    if (slot[2] <= slot[0] || slot[1] <= pour->min_y || slot[3] >= pour->max_y
        || slot[0] <= pour->min_x || slot[2] >= pour->max_x
        || (now->slot_layer != NULL && strcmp(now->slot_layer, pour->layer) != 0)) {
        return;
    }
    for (size_t i = 0U; i < 4U; ++i) {
        corners[i][0] = i < 2U ? slot[0] : slot[2];
        corners[i][1] = i == 1U || i == 2U ? slot[1] : slot[3];
    }
    const Hole hole = {slot[0], slot[3], 0, (const int32_t (*)[2])corners, 4U};
    add_hole(pour, hole);
}

bool ma_slot_is_free(const MaBoard *wanted)
{
    const int32_t *slot = wanted->slot;
    size_t place = 0U;
    MaDrill drill;
    while (ma_next_drill(wanted, &place, &drill)) {
        const int32_t radius = drill.radius + 2 * GAP;
        if (drill.x > slot[0] - radius && drill.x < slot[2] + radius) {
            return false;
        }
    }
    return true;
}

/* The clearance holes of the other nets, of the holes without a net and of the cutout. */
static void find_holes(const Pour *pour)
{
    static const Hole features[] = {
        {40600, 74000, 1600 + 510, NULL, 0U}, {36000, 60000, 1700 + 510, NULL, 0U},
        {24000, 76000, 1000 + 610, NULL, 0U}, {57000, 47000, 300 + GAP, NULL, 0U}};
    static const unsigned bits[] = {MA_UNPLATED, MA_UNPLATED, MA_CUTOUTS, MA_BLIND_VIAS};
    const bool drawn = (bool)(now->layers == 2U && strcmp(pour->net, "GND") == 0);
    hole_count = 0U;
    if (drawn) {
        add_openings(pour);
    }
    size_t place = 0U;
    MaDrill drill;
    while (ma_next_drill(now, &place, &drill)) {
        const Hole hole = {drill.x, drill.y, drill.radius + GAP, NULL, 0U};
        if (strcmp(drill.net, pour->net) != 0 && !drawn) {
            add_hole(pour, hole);
        }
    }
    for (size_t i = 0U; i < sizeof features / sizeof features[0]; ++i) {
        const bool blind = (bool)(bits[i] == (unsigned)MA_BLIND_VIAS);
        if ((now->features & bits[i]) != 0U && (!blind || strcmp(pour->layer, "In1.Cu") == 0)) {
            add_hole(pour, features[i]);
        }
    }
    for (size_t i = 0U; i < now->drill_count; ++i) {
        const Hole hole = {now->drills[i].x, now->drills[i].y, now->drills[i].radius + GAP, NULL, 0U};
        if (strcmp(now->drills[i].net, pour->net) != 0) {
            add_hole(pour, hole);
        }
    }
    if (now->opening.x != 0) {
        const Hole hole = {now->opening.x / UM, now->opening.y / UM, 1000, NULL, 0U};
        add_hole(pour, hole);
    }
    add_slot(pour);
}

static int32_t beside(uint32_t *step)
{
    const int32_t range = 2 * now->ripple + 1;
    *step = *step * 1103515245U + 12345U;
    return (int32_t)((*step >> 16U) % (uint32_t)range) - now->ripple;
}

/* One corner of a fill, in millimetres. A new fill of KiCad can have other last digits, but the
 * outline goes to a hole and back through the same corners. */
static void corner(double x, double y)
{
    uint32_t step = (uint32_t)(x * 1e4) * 31U + (uint32_t)(y * 1e4);
    const int32_t dx = beside(&step);
    const int32_t dy = beside(&step);
    mt_add("(xy %.6f %.6f)", x + (double)dx / 1e6, y + (double)dy / 1e6);
}

/* The cosine and the sine of a quarter, in steps of 11.25 degrees. */
static CpBoardPoint on_circle(const Hole *hole, unsigned step)
{
    static const double sine[CIRCLE / 4 + 1] = {0.0, 0.195090, 0.382683, 0.555570, 0.707107,
                                                0.831470, 0.923880, 0.980785, 1.0};
    const unsigned quarter = (step % (unsigned)CIRCLE) / 8U;
    const unsigned rest = step % 8U;
    /* From the lowest point to the left, to the top and to the right. */
    const double one = (quarter % 2U == 0U ? sine[rest] : sine[8U - rest]) * hole->radius;
    const double two = (quarter % 2U == 0U ? sine[8U - rest] : sine[rest]) * hole->radius;
    const double x = quarter < 2U ? -one : one;
    const double y = quarter == 0U || quarter == 3U ? two : -two;
    const CpBoardPoint result = {hole->x * UM + (int32_t)(x * UM),
                                 hole->y * UM + (int32_t)(y * UM)};
    return result;
}

static void half_circle(const Hole *hole, unsigned first)
{
    for (unsigned i = 0U; i <= (unsigned)CIRCLE / 2U; ++i) {
        const CpBoardPoint at = on_circle(hole, first + i);
        corner(at.x / 1e6, at.y / 1e6);
    }
    mt_add("\n");
}

/* The line goes from the lower side of the zone up to the holes at this x, and back on the same
 * way. Holes at two different places must not be above each other. */
static void column(const Pour *pour, size_t first, size_t end)
{
    corner(mm(holes[first].x), mm(pour->max_y));
    for (size_t i = first; i < end; ++i) {
        for (size_t k = 0U; k < holes[i].corners; ++k) {
            corner(mm(holes[i].shape[k][0]), mm(holes[i].shape[k][1]));
        }
        if (holes[i].shape == NULL) {
            half_circle(&holes[i], 0U);
        }
    }
    for (size_t i = end; i > first; --i) {
        if (holes[i - 1U].shape == NULL) {
            half_circle(&holes[i - 1U], (unsigned)CIRCLE / 2U);
        } else {
            corner(mm(holes[i - 1U].x), mm(holes[i - 1U].y));
        }
    }
    corner(mm(holes[first].x), mm(pour->max_y));
}

static void write_fill(const Pour *pour)
{
    find_holes(pour);
    mt_add("(filled_polygon (layer \"%s\") (pts ", pour->layer);
    corner(mm(pour->min_x), mm(pour->min_y));
    corner(mm(pour->min_x), mm(pour->max_y));
    for (size_t i = 0U; i < hole_count;) {
        size_t end = i + 1U;
        while (end < hole_count && holes[end].x == holes[i].x) {
            end++;
        }
        column(pour, i, end);
        i = end;
    }
    corner(mm(pour->max_x), mm(pour->max_y));
    corner(mm(pour->max_x), mm(pour->min_y));
    mt_add("))\n");
}

static void write_pour(const Pour *pour, unsigned number)
{
    if (now->gone_zone == number) {
        return;
    }
    const double x[2] = {mm(pour->min_x), mm(pour->max_x)};
    const double y[2] = {mm(pour->min_y), mm(pour->max_y)};
    mt_add("(zone (net \"%s\") (layer \"%s\") (uuid zone%u) (hatch edge 0.5)\n"
           "(connect_pads yes (clearance 0.25)) (min_thickness 0.2) (fill yes\n"
           " (thermal_gap 0.3) (thermal_bridge_width 0.3))\n"
           "(polygon (pts (xy %f %f) (xy %f %f) (xy %f %f) (xy %f %f)))\n",
           pour->net, pour->layer, number, x[0], y[0], x[1], y[0], x[1], y[1], x[0], y[1]);
    if (!now->no_fill && now->empty_zone != number && !pour->no_fill) {
        Pour fill = *pour;
        fill.min_x = pour->old_x[1] > pour->old_x[0] ? pour->old_x[0] : pour->min_x;
        fill.max_x = pour->old_x[1] > pour->old_x[0] ? pour->old_x[1] : pour->max_x;
        write_fill(&fill);
    }
    mt_add(")\n");
}

void ma_zones(const MaBoard *wanted)
{
    static const Pour two[] = {{"GND", "B.Cu", 700, 700, 76500, 79300, {0, 0}, false},
                               {"GND_ISO", "B.Cu", 83500, 700, 99300, 30000, {0, 0}, false}};
    static const Pour four[] = {{"GND", "In1.Cu", 700, 700, 76500, 79300, {0, 0}, false},
                                {"GND_ISO", "In1.Cu", 83500, 700, 99300, 30000, {0, 0}, false},
                                {"VDD", "In2.Cu", 700, 700, 29000, 30000, {0, 0}, false},
                                {"GND", "In2.Cu", 29500, 700, 76500, 79300, {0, 0}, false}};
    static const Pour eight[] = {{"GND", "In4.Cu", 700, 700, 76500, 79300, {0, 0}, false},
                                 {"GND", "In6.Cu", 700, 700, 76500, 79300, {0, 0}, false}};
    unsigned number = 1U;
    now = wanted;
    for (size_t i = 0U; i < now->pour_count; ++i) {
        write_pour(&now->pours[i], number);
        number++;
    }
    if (now->pour_count > 0U) {
        return;
    }
    for (size_t i = 0U; i < 2U && now->layers == 2U; ++i) {
        write_pour(&two[i], number);
        number++;
    }
    for (size_t i = 0U; i < 4U && now->layers > 2U; ++i) {
        write_pour(&four[i], number);
        number++;
    }
    for (size_t i = 0U; i < 2U && now->layers == 8U; ++i) {
        write_pour(&eight[i], number);
        number++;
    }
}
