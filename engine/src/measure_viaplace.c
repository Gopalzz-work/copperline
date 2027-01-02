#include "measure_return.h"
#include <math.h>

/* A free place for a new ground via beside a layer change. */

enum {
    CLEARANCE = 200000, /* As in measure_room.c. */
    STEP = 100000,
    ROUNDS = 40,        /* So the farthest place is 4 mm from the nearest one. */
    TURNS = 24,
    WIDTH = 600000,     /* For a layer change that is no through via. */
    DRILL = 300000,
    RIM = 8
};

typedef struct {
    double radius;
    double turn; /* From 0 to 1. */
} Polar;

static CpBoardPoint on_circle(CpBoardPoint middle, Polar polar)
{
    const double pi = 3.14159265358979323846;
    const double angle = 2.0 * pi * polar.turn;
    /* Whole micrometres are easy to read. */
    const double unit = 1000.0;
    const CpBoardPoint by = {(int32_t)(round(polar.radius * cos(angle) / unit) * unit),
                             (int32_t)(round(polar.radius * sin(angle) / unit) * unit)};
    return cp_measure_moved(middle, by);
}

/* All of the via is on this area. */
static bool is_on_area(CpMeasure *m, const CpMeasureSpot *spot, const CpMeasureEdit *via)
{
    const CpGeomMesh *mesh = cp_measure_mesh(m, spot->net, (CpBoardLayer)spot->layer);
    int32_t part = 0;
    bool on = (bool)(mesh != NULL && cp_geom_part_at(mesh, via->at, &part) == CP_GEOM_OK
                     && part == (int32_t)spot->piece);
    for (uint32_t i = 0U; on && i < (uint32_t)RIM; ++i) {
        const Polar polar = {0.5 * via->width, (double)i / (double)RIM};
        const CpBoardPoint at = on_circle(via->at, polar);
        on = (bool)(cp_geom_part_at(mesh, at, &part) == CP_GEOM_OK
                    && part == (int32_t)spot->piece);
    }
    return on;
}

/* The other new vias are not on the board, so cp_measure_room_copper does not know them. */
static bool is_apart(const CpMeasureNewVias *others, const CpMeasureEdit *via)
{
    bool apart = true;
    for (uint32_t i = 0U; apart && i < others->count; ++i) {
        const CpMeasureEdit *other = &others->list[i];
        const double x = (double)via->at.x - (double)other->at.x;
        const double y = (double)via->at.y - (double)other->at.y;
        apart = (bool)(hypot(x, y) >= 0.5 * ((double)via->width + (double)other->width)
                       + (double)CLEARANCE);
    }
    return apart;
}

static bool is_free(const CpMeasure *m, const CpMeasureEdit *via)
{
    const CpBoardLayerSet all = {{UINT64_MAX, UINT64_MAX}};
    const CpGeomShape shape = {&via->at, 1U, via->width / 2, false};
    /* Without a net it also stays away from the pads of the ground net. */
    const CpMeasureNew copper = {&shape, all, CP_BOARD_NONE, (unsigned)CP_BOARD_KEEPOUT_VIAS};
    return cp_measure_room_copper(m, &copper);
}

/* The size of the via of the trace, if it goes through the board. */
static void set_size(const CpMeasure *m, const CpMeasureHop *hop, CpMeasureEdit *via)
{
    via->width = WIDTH;
    via->drill = DRILL;
    if (hop->ref.kind == CP_BOARD_KIND_VIA
        && m->index->vias[hop->ref.index].type == CP_BOARD_VIA_THROUGH) {
        via->width = m->index->vias[hop->ref.index].size;
        via->drill = m->index->vias[hop->ref.index].drill;
    }
}

bool cp_measure_free_via(CpMeasure *m, const CpMeasureHop *hop, const CpMeasureNewVias *others,
                         CpMeasureEdit *via)
{
    cp_measure_zero(via, sizeof *via);
    via->kind = CP_MEASURE_EDIT_VIA;
    set_size(m, hop, via);
    const double first = 0.5 * ((double)hop->box.max.x - (double)hop->box.min.x)
        + 0.5 * via->width + (double)CLEARANCE;
    const int64_t reach = (int64_t)first + (int64_t)ROUNDS * STEP + via->width;
    if (!cp_board_text_copy(m->index, m->index->nets[hop->from.net].name, via->net, sizeof via->net)
        || !cp_measure_room_read(m, cp_measure_larger_box(hop->box, reach), CP_BOARD_NONE)) {
        return false;
    }
    for (uint32_t i = 0U; i < (uint32_t)ROUNDS * (uint32_t)TURNS; ++i) {
        const uint32_t round = i / (uint32_t)TURNS;
        const Polar polar = {first + (double)round * STEP,
                             (double)(i % (uint32_t)TURNS) / (double)TURNS};
        via->at = on_circle(hop->at, polar);
        if (is_apart(others, via) && is_free(m, via) && is_on_area(m, &hop->from, via)
            && is_on_area(m, &hop->to, via)) {
            return true;
        }
    }
    return false;
}
