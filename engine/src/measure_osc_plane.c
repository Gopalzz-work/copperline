#include "measure_oscillator.h"

/* The ground plane beneath an oscillator: its edge and its gaps. */

enum {
    GAPS_MAX = 64,
    MARGIN = 500, /* A smaller overlap with a gap is an error of rounding. */
    /* The corners of the mesh and two curves: see geom.h. */
    PLANE_ERROR = 2 * CP_GEOM_ROUND_ERROR_NM + CP_GEOM_GRID_ERROR_NM
};

/* ---- The distance to the edge of the plane ------------------------------------------- */

static void edge_distance(CpMeasure *m, const CpOscPlace *place, const CpMeasureCover *cover)
{
    const CpMeasureCounted *copper = &m->counted[0];
    CpMeasureRim rim;
    if (!cp_measure_plane_rim(m, cover, &copper->list, copper->boxes, &rim) || !rim.found) {
        cp_measure_skipped(m, 1U);
        return;
    }
    const CpMeasureRange range = {rim.gap.distance, rim.gap.distance, (int64_t)PLANE_ERROR};
    const CpMeasurePlace at = {rim.gap.from, place->plane, copper->refs[rim.shape],
                               {CP_BOARD_KIND_NONE, 0U}};
    cp_measure_value(m, range);
    cp_measure_place(m, &at);
    cp_measure_say_object(m, at.one);
    if (rim.gap.distance == 0) {
        cp_measure_say(m, " is not completely above ");
    } else {
        cp_measure_say(m, " is ");
        cp_measure_say_mm(m, rim.gap.distance);
        cp_measure_say(m, " from the edge of ");
    }
    cp_osc_say_plane(m, place);
}

void cp_osc_plane_edge(CpMeasure *m)
{
    CpOscPlace place;
    CpMeasureCover cover;
    if (!cp_osc_find_place(m, &place)) {
        return;
    }
    if (place.plane == (CpBoardLayer)CP_BOARD_NO_LAYER) {
        if (cp_measure_planes_known(m)) {
            cp_measure_absent(m, "");
            cp_osc_say_no_plane(m, &place);
        }
    } else if (cp_osc_cover(m, &place, &cover)) {
        edge_distance(m, &place, &cover);
    }
}

/* ---- Gaps in the plane --------------------------------------------------------------- */

/* The gaps that were found: 0 for the area around the plane, or the number of a hole. */
typedef struct {
    int32_t parts[GAPS_MAX];
    uint32_t count;
} Gaps;

static bool is_known(const Gaps *gaps, int32_t part)
{
    bool found = false;
    for (uint32_t i = 0U; i < gaps->count; ++i) {
        found = (bool)(found || gaps->parts[i] == part);
    }
    return found;
}

/* The first shape above a triangle, or false. */
static bool shape_above(const CpMeasure *m, const CpMeasureTriangle *triangle,
                        CpMeasurePlace *place)
{
    const CpMeasureCounted *copper = &m->counted[0];
    for (uint32_t i = 0U; i < copper->list.shape_count; ++i) {
        CpGeomGap gap = {0, {0, 0}, {0, 0}};
        if (cp_measure_boxes_near(triangle->box, copper->boxes[i], 0)
            && cp_geom_distance(&copper->shapes[i], &triangle->shape, &gap) == CP_GEOM_OK
            && gap.distance == 0) {
            place->at = gap.from;
            place->one = copper->refs[i];
            return true;
        }
    }
    return false;
}

/* Look at each triangle that is no plane, and count each gap one time. */
static void find_gaps(CpMeasure *m, const CpOscPlace *place, const CpMeasureCover *cover,
                      Gaps *gaps)
{
    const CpGeomMesh *mesh = cover->mesh;
    /* Without the rim, copper that only touches a gap is not above it. */
    const CpMeasureWindow window = {cp_osc_box(m), (int32_t)MARGIN};
    for (uint32_t i = 0U; i < mesh->triangle_count && gaps->count < (uint32_t)GAPS_MAX; ++i) {
        const CpGeomTriangle *triangle = &mesh->triangles[i];
        CpMeasureTriangle part;
        CpMeasurePlace gap = {.layer = place->plane};
        const bool plane = (bool)(triangle->part > 0 && cover->holes->around[triangle->part - 1] > 0);
        if (plane || is_known(gaps, triangle->part)
            || !cp_measure_triangle(mesh, i, window, &part) || !shape_above(m, &part, &gap)) {
            continue;
        }
        const int32_t opening = cp_measure_plane_at(m, cover, triangle->part);
        if (opening <= 0 && !is_known(gaps, opening)) {
            cp_measure_place(m, &gap);
            gaps->parts[gaps->count] = opening;
            gaps->count++;
        }
    }
}

void cp_osc_ground_gaps(CpMeasure *m)
{
    CpOscPlace place;
    CpMeasureCover cover;
    Gaps gaps = {.count = 0U};
    if (!cp_osc_find_place(m, &place)) {
        return;
    }
    if (place.plane == (CpBoardLayer)CP_BOARD_NO_LAYER) {
        if (cp_measure_planes_known(m)) {
            cp_osc_say_no_plane(m, &place);
            cp_measure_incomplete(m, "So the result is at least one gap.");
            cp_measure_count(m, 1U);
        }
        return;
    }
    cp_osc_read_areas(m);
    if (!cp_osc_cover(m, &place, &cover)) {
        return;
    }
    find_gaps(m, &place, &cover, &gaps);
    if (gaps.count >= (uint32_t)GAPS_MAX) {
        cp_measure_incomplete(m, "The plane has more gaps than the check counts.");
    }
    cp_measure_count(m, gaps.count);
    cp_measure_say_count(m, gaps.count, "gap");
    cp_measure_say(m, " beneath the oscillator in ");
    cp_osc_say_plane(m, &place);
}
