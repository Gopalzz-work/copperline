#include "measure_kicad_draw.h"
#include "measure_testing.h"
#include <stdio.h>

/* A board with isolations for the paired runs. Each cell has one: the nets of its sides are
 * A<cell>_G, A<cell>_V and A<cell>_N on the left, and B<cell>_... on the right. The subject is a
 * coupler in the middle. */

enum {
    NET_CAP = 16,
    LEFT = 0,
    RIGHT = 1
};

enum {
    KIND_TOP = 0,    /* Traces on the top face. */
    KIND_SLOT = 1,   /* The same with a rectangular slot. */
    KIND_HOLES = 2,  /* The same with holes. */
    KIND_FACES = 3,  /* Traces on both outer faces. */
    KIND_INNER = 4,  /* Traces on the inner layers. */
    KIND_AREAS = 5,  /* Zones. */
    KIND_OVER = 6,   /* One side is also on the bottom, and a slot is between them. */
    KINDS = 7
};

typedef struct {
    int32_t cell;
    char side;
    char kind; /* G, V or N. */
} Net;

/* The text is valid until the fourth next call. */
static const char *name_of(Net net)
{
    static char names[4][NET_CAP];
    static unsigned next = 0U;
    next = (next + 1U) % 4U;
    (void)snprintf(names[next], sizeof names[next], "%c%d_%c", net.side, (int)net.cell, net.kind);
    return names[next];
}

static Net any_net(int32_t cell, int side)
{
    const Net net = {cell, side == LEFT ? 'A' : 'B', mk_pick(0, 1) == 0 ? 'G' : 'V'};
    return net;
}

/* A point of one side. deep is the distance from the outer end of the cell. */
static CpBoardPoint on_side(int side, CpBoardPoint deep)
{
    return mk_at(side == LEFT ? deep.x : 44 * MM - deep.x, deep.y);
}

/* The coupler has four pins on each side. The pins 2 and 3 are not connected to other parts. */
static void coupler(int32_t cell)
{
    static const char kinds[] = "VNNG";
    const CpBoardPoint middle = mk_at(22 * MM, 12 * MM);
    const int32_t apart = mk_pick(4000 * UM, 6000 * UM);
    const unsigned name = mk_name();
    mt_add("(footprint \"T:SO8W\" (layer \"F.Cu\") (uuid U%u) (at %.6f %.6f)\n"
           "(property \"Reference\" \"U%u\" (at 0 0) (layer \"F.SilkS\"))\n", name,
           mk_mm(middle.x), mk_mm(middle.y), name);
    for (int i = 0; i < 8; ++i) {
        const Net net = {cell, i < 4 ? 'A' : 'B', kinds[i % 4]};
        mt_add("(pad \"%d\" smd %s (at %.6f %.3f) (size 1.5 0.6) (layers \"F.Cu\" \"F.Mask\")%s"
               " (net \"%s\") (uuid U%u_%d))\n", i + 1, cell % 2 == 0 ? "rect" : "roundrect",
               i < 4 ? -mk_mm(apart) : mk_mm(apart), -1.905 + 1.27 * (i % 4),
               cell % 2 == 0 ? "" : " (roundrect_rratio 0.25)", name_of(net), name, i + 1);
    }
    mt_add(")\n");
}

/* The resistor connects the two nets of the side, so both have the side of the reference. */
static void resistor(int32_t cell, int side)
{
    const Net one = {cell, side == LEFT ? 'A' : 'B', 'G'};
    const Net two = {cell, side == LEFT ? 'A' : 'B', 'V'};
    const CpBoardPoint place = on_side(side, (CpBoardPoint){mk_pick(3 * MM, 12 * MM),
                                                            mk_pick(3 * MM, 21 * MM)});
    const unsigned name = mk_name();
    mt_add("(footprint \"T:R\" (layer \"F.Cu\") (uuid R%u) (at %.6f %.6f %d)\n"
           "(property \"Reference\" \"R%u\" (at 0 0) (layer \"F.SilkS\"))\n", name,
           mk_mm(place.x), mk_mm(place.y), 0, name);
    for (int i = 0; i < 2; ++i) {
        mt_add("(pad \"%d\" smd roundrect (at %.1f 0) (size 1 1.3) (layers \"F.Cu\" \"F.Mask\")"
               " (roundrect_rratio 0.25) (net \"%s\") (uuid R%u_%d))\n", i + 1, i == 0 ? -1.2 : 1.2,
               name_of(i == 0 ? one : two), name, i + 1);
    }
    mt_add(")\n");
}

/* A trace towards the other side, with an end up to far from the outer end. There is no arc
 * beside a round hole: KiCad 10.0.9 then takes the complete circle of the arc as copper. */
static void trace(int32_t cell, int side, const char *layer, int32_t far)
{
    const char *net = name_of(any_net(cell, side));
    const CpBoardPoint from = {mk_pick(2 * MM, 9 * MM), mk_pick(2 * MM, 22 * MM)};
    const CpBoardPoint to = {mk_pick(far - 6 * MM, far), mk_pick(2 * MM, 22 * MM)};
    if (mk_pick(0, 3) == 0 && cell % KINDS != KIND_HOLES) {
        mk_arc(layer, on_side(side, from), on_side(side, to), net);
    } else {
        mt_track(layer, on_side(side, from), on_side(side, to), mk_pick(2, 20) * 50 * UM, net);
    }
}

/* A filled area with a random corner towards the other side. */
static void area(int32_t cell, int side, const char *layer)
{
    const int32_t wide = mk_pick(8 * MM, 16 * MM);
    const int32_t top = mk_pick(2 * MM, 6 * MM);
    const CpBoardPoint one = on_side(side, (CpBoardPoint){2 * MM, top});
    const CpBoardPoint two = on_side(side, (CpBoardPoint){wide, top + mk_pick(4 * MM, 14 * MM)});
    const CpBoardBox box = {{one.x < two.x ? one.x : two.x, one.y},
                            {one.x < two.x ? two.x : one.x, two.y}};
    mt_plane(name_of(any_net(cell, side)), layer, box, NULL, 0U);
}

/* ---- Slots and holes ------------------------------------------------------------------- */

/* A slot with a random direction, as four lines of the edge. */
static void turned_slot(void)
{
    const CpBoardPoint start = mk_at(mk_pick(20 * MM, 23 * MM), mk_pick(3 * MM, 11 * MM));
    const CpBoardPoint along = {mk_pick(-1 * MM, 1 * MM), mk_pick(3 * MM, 9 * MM)};
    const CpBoardPoint across = {mk_pick(1 * MM, 2 * MM), mk_pick(-500 * UM, 500 * UM)};
    const CpBoardPoint points[5] = {
        start, {start.x + along.x, start.y + along.y},
        {start.x + along.x + across.x, start.y + along.y + across.y},
        {start.x + across.x, start.y + across.y}, start};
    for (int i = 0; i < 4; ++i) {
        mt_add("(gr_line (start %.6f %.6f) (end %.6f %.6f) (stroke (width 0.1) (type solid))"
               " (layer \"Edge.Cuts\") (uuid wall%u))\n", mk_mm(points[i].x), mk_mm(points[i].y),
               mk_mm(points[i + 1].x), mk_mm(points[i + 1].y), mk_name());
    }
}

static void slot(void)
{
    if (mk_pick(0, 1) == 0) {
        turned_slot();
        return;
    }
    const int32_t wide = mk_pick(1 * MM, 2 * MM);
    const int32_t left = mk_pick(20 * MM, 24 * MM - wide);
    const int32_t top = mk_pick(3 * MM, 11 * MM);
    const CpBoardPoint one = mk_at(left, top);
    const CpBoardPoint two = mk_at(left + wide, top + mk_pick(3 * MM, 10 * MM));
    mt_add("(gr_rect (start %.6f %.6f) (end %.6f %.6f) (stroke (width 0.1) (type solid))"
           " (fill no) (layer \"Edge.Cuts\") (uuid slot%u))\n", mk_mm(one.x), mk_mm(one.y),
           mk_mm(two.x), mk_mm(two.y), mk_name());
}

/* A round hole or a slot with round ends, without a plating. The two holes of a cell are at least
 * 2 mm apart: KiCad 10.0.9 finds a way that is too short around holes that are near each other. */
static void hole(int number)
{
    const CpBoardPoint place = mk_at(mk_pick(21 * MM, 23 * MM),
                                     (number == 0 ? 6 : 18) * MM + mk_pick(-1 * MM, 1 * MM));
    const int32_t wide = mk_pick(1 * MM, 2 * MM);
    const int32_t high = mk_pick(0, 1) == 0 ? wide : wide + mk_pick(1 * MM, 6 * MM);
    const unsigned name = mk_name();
    mt_add("(footprint \"T:Hole\" (layer \"F.Cu\") (uuid H%u) (at %.6f %.6f)\n"
           "(property \"Reference\" \"H%u\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"\" np_thru_hole %s (at 0 0) (size %.6f %.6f) (drill%s %.6f %.6f)"
           " (layers \"*.Cu\" \"*.Mask\") (uuid h%u)))\n", name, mk_mm(place.x), mk_mm(place.y),
           name, wide == high ? "circle" : "oval", mk_mm(wide), mk_mm(high),
           wide == high ? "" : " oval", mk_mm(wide), mk_mm(high), name);
}

/* ---- The cells ------------------------------------------------------------------------- */

static void copper(int32_t cell, int32_t kind)
{
    for (int side = LEFT; side <= RIGHT; ++side) {
        resistor(cell, side);
        trace(cell, side, "F.Cu", 16 * MM);
        trace(cell, side, kind == KIND_FACES ? "B.Cu" : "F.Cu", 16 * MM);
        mk_one_pad(on_side(side, (CpBoardPoint){mk_pick(6 * MM, 15 * MM),
                                                mk_pick(3 * MM, 21 * MM)}),
                   name_of(any_net(cell, side)));
        if (kind == KIND_INNER) {
            /* The two sides are on two layers, and can come near each other. */
            trace(cell, side, side == LEFT ? "In1.Cu" : "In2.Cu", 21 * MM);
        }
        if (kind == KIND_OVER && side == RIGHT) {
            trace(cell, side, "B.Cu", 19 * MM);
        }
        if (kind == KIND_AREAS) {
            area(cell, side, "F.Cu");
            area(cell, side, "In1.Cu");
        }
    }
}

void mk_make_sides(void)
{
    const MkGrid grid = {4, 4, {44 * MM, 24 * MM}};
    mk_start_board(&grid);
    for (int32_t cell = 0; cell < grid.columns * grid.rows; ++cell) {
        const int32_t kind = cell % KINDS;
        mk_go_to_cell(&grid, cell);
        coupler(cell);
        copper(cell, kind);
        if (kind == KIND_SLOT || kind == KIND_OVER) {
            slot();
        }
        for (int i = 0; kind == KIND_HOLES && i < 2; ++i) {
            hole(i);
        }
    }
}
