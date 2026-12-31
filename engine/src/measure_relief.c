#include "measure_heat.h"
#include <math.h>

/* The thermal relief around a pad or via. The index has only its gap, so the relief is measured in the
 * filled copper. */

enum {
    NM_PER_UM = 1000
};

/* A look from the middle of a pad in all directions. */
typedef struct {
    CpGeomShapes pad;
    const CpGeomMesh *mesh;
    CpMeasureCover cover;
    CpBoardPoint from;
    double far;
    uint32_t open;    /* Directions with an opening at the edge of the pad. */
    uint32_t closed;  /* Those with a closed hole. */
    uint32_t quarters; /* One bit for each quarter of the circle with an opening. */
} Look;

int32_t cp_measure_relief_gap(const CpMeasure *m, CpBoardRef pad, CpBoardLayer layer)
{
    const CpBoardPad *record = &m->index->pads[pad.index];
    int32_t gap = 0;
    for (uint32_t i = 0U; i < m->index->counts.zones; ++i) {
        const CpBoardZone *zone = &m->index->zones[i];
        CpBoardConnect connect = record->connect;
        if (zone->rule_area || zone->net != record->net || record->net == CP_BOARD_NONE || zone->fill_count == 0U
            || !cp_board_layer_has(zone->layers, layer)) {
            continue;
        }
        if (connect == CP_BOARD_CONNECT_DEFAULT && record->footprint != CP_BOARD_NONE) {
            connect = m->index->footprints[record->footprint].connect;
        }
        connect = connect == CP_BOARD_CONNECT_DEFAULT ? zone->connect : connect;
        const int32_t own = record->thermal_gap > 0 ? record->thermal_gap : (int32_t)zone->thermal_gap * NM_PER_UM;
        const bool relief = (bool)((connect == CP_BOARD_CONNECT_RELIEF
                                    || (connect == CP_BOARD_CONNECT_HOLES && record->type == CP_BOARD_PAD_THRU_HOLE))
                                   && cp_measure_boxes_touch(cp_measure_larger_box(record->box, own), zone->box));
        gap = relief && own > gap ? own : gap;
    }
    return gap;
}

int64_t cp_measure_from_pad(const CpGeomShapes *pad, CpBoardPoint at)
{
    int64_t best = INT64_MAX;
    for (uint32_t i = 0U; i < pad->shape_count; ++i) {
        int64_t depth = 0;
        if (cp_geom_depth(&pad->shapes[i], at, &depth) == CP_GEOM_OK) {
            best = -depth < best ? -depth : best;
        }
    }
    return best < 0 ? 0 : best;
}

/* The first opening after the edge of the pad. */
static void look_along(CpMeasure *m, Look *look, uint32_t ray)
{
    static const double turn = 6.283185307179586;
    enum { OPENINGS = 16 };
    CpGeomOpening openings[OPENINGS];
    CpGeomCover cover = {.openings = openings, .capacity = (uint32_t)OPENINGS};
    const double angle = turn * ((double)ray + 0.5) / (double)CP_MEASURE_RELIEF_RAYS;
    const CpBoardPoint by = {(int32_t)lround(look->far * cos(angle)),
                             (int32_t)lround(look->far * sin(angle))};
    const CpBoardPoint line[2] = {look->from, cp_measure_moved(look->from, by)};
    const CpGeomStatus status = cp_geom_cover(look->mesh, line, 2U, &cover);
    const uint32_t count = cover.count < (uint32_t)OPENINGS ? cover.count : (uint32_t)OPENINGS;
    for (uint32_t i = 0U; (status == CP_GEOM_OK || status == CP_GEOM_CUT) && i < count; ++i) {
        if (cp_measure_from_pad(&look->pad, openings[i].from) > (int64_t)CP_MEASURE_RELIEF_NEAR) {
            continue;
        }
        look->open++;
        look->quarters |= 1U << (ray / ((uint32_t)CP_MEASURE_RELIEF_RAYS / 4U));
        look->closed += cp_measure_is_closed(m, &look->cover, openings[i].part) ? 1U : 0U;
        return;
    }
}

bool cp_measure_relief(CpMeasure *m, CpBoardRef pad, CpBoardLayer layer, CpMeasureRelief *relief)
{
    const CpMeasureRelief none = {.layer = layer, .closed = true};
    const CpBoardCopper *copper = cp_board_copper_at(m->index, pad, layer);
    CpBoardFacts facts;
    Look look = {.pad = m->shapes};
    *relief = none;
    if (copper == NULL || !cp_board_facts(m->index, pad, &facts)) {
        return true;
    }
    cp_geom_shapes_clear(&look.pad);
    if (!cp_measure_shapes(m, pad, layer, &look.pad)
        || !cp_measure_cover(m, facts.net, layer, NULL, &look.cover)) {
        return false;
    }
    look.mesh = look.cover.mesh;
    look.from = copper->center;
    look.far = hypot((double)facts.box.max.x - (double)facts.box.min.x,
                     (double)facts.box.max.y - (double)facts.box.min.y)
        + (double)CP_MEASURE_RELIEF_MAX;
    for (uint32_t i = 0U; look.pad.shape_count > 0U && i < (uint32_t)CP_MEASURE_RELIEF_RAYS; ++i) {
        look_along(m, &look, i);
    }
    relief->closed = (bool)(look.closed == look.open);
    /* A clearance hole of another object is on one side of the pad. A relief goes around it. */
    const uint32_t bits = look.quarters - ((look.quarters >> 1U) & 5U);
    relief->spokes = (bool)((bits & 3U) + (bits >> 2U) >= 3U);
    return true;
}
