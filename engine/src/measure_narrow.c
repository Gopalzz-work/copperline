#include "measure_work.h"
#include <math.h>
#include "geom_math.h"

/* The narrowest place of the widest way between two ends, with its error and the object
 * there. */

enum {
    /* The two edges of one track in a mesh: the error of two curved edges and two corners. */
    SAME = 2 * CP_GEOM_ROUND_ERROR_NM + 2 * CP_GEOM_GRID_ERROR_NM,
    /* The positions beside a pad are this much farther from its edge: see
     * cp_geom_board_exits. */
    BESIDE = 3
};

static bool is_near(int64_t value, int64_t other)
{
    return (bool)(value - other <= (int64_t)SAME && other - value <= (int64_t)SAME);
}

/* ---- The error of a neck ------------------------------------------------------------- */

/* The curved edges at one end of a neck. In the middle of a contact, contact is true and the
 * edges of all copper there count. */
typedef struct {
    CpBoardPoint at;
    bool contact;
    double radius; /* The largest one, or 0. */
} Corner;

/* The point is beside the straight part of a track or of an oval pad. */
static bool is_beside(const CpGeomShape *shape, CpBoardPoint at)
{
    if (shape->count != 2U || shape->filled) {
        return false;
    }
    const CpGeomSide side = {shape->points[0], shape->points[1]};
    const double x = (double)side.to.x - (double)side.from.x;
    const double y = (double)side.to.y - (double)side.from.y;
    const double along = ((double)at.x - (double)side.from.x) * x
        + ((double)at.y - (double)side.from.y) * y;
    return (bool)(along > 0.0 && along < x * x + y * y);
}

/* The radius of the outer edge: that of the ends, or that of the circle through three points
 * of an arc. */
static double radius_of(const CpGeomShape *shape)
{
    if (shape->filled || shape->count <= 2U) {
        return (double)shape->radius;
    }
    const CpGeomSide sides[3] = {
        {shape->points[0], shape->points[shape->count / 2U]},
        {shape->points[shape->count / 2U], shape->points[shape->count - 1U]},
        {shape->points[shape->count - 1U], shape->points[0]}};
    const double x[2] = {(double)sides[0].to.x - (double)sides[0].from.x,
                         (double)sides[1].to.x - (double)sides[0].from.x};
    const double y[2] = {(double)sides[0].to.y - (double)sides[0].from.y,
                         (double)sides[1].to.y - (double)sides[0].from.y};
    const double area = fabs(x[0] * y[1] - y[0] * x[1]);
    const double most = (double)CP_GEOM_MAX_RADIUS_NM;
    const double product = cp_geom_span(sides[0]) * cp_geom_span(sides[1])
        * cp_geom_span(sides[2]);
    return area > 0.0 ? fmin(0.5 * product / area, most) + (double)shape->radius : most;
}

static void add_edge(const CpGeomShape *shape, Corner *corner)
{
    int64_t depth = 0;
    if (shape->radius > 0 && cp_geom_depth(shape, corner->at, &depth) == CP_GEOM_OK
        && (corner->contact ? depth >= -(int64_t)SAME
                            : is_near(depth, 0) && !is_beside(shape, corner->at))) {
        corner->radius = fmax(corner->radius, radius_of(shape));
    }
}

/* See the list of the errors in geom.h. Each curved edge can cross another edge, so each one
 * counts with the larger error of such a place. */
static int64_t neck_error(const Corner corners[2], int64_t width)
{
    const double round = (double)CP_GEOM_ROUND_ERROR_NM * (corners[0].contact ? BESIDE : 1);
    const double each = 2.0 * sqrt(round * corners[0].radius)
        + 2.0 * sqrt(round * corners[1].radius);
    const double both = 8.0 * round * fmin(corners[0].radius, corners[1].radius)
        / fmax((double)width, 1.0);
    return 2 * (int64_t)CP_GEOM_GRID_ERROR_NM + (int64_t)ceil(fmax(each, both));
}

/* ---- One track ----------------------------------------------------------------------- */

/* The points of the neck are on the two edges of the track, or the neck is a contact in it. */
static bool is_track(const CpGeomShape *shape, const CpGeomNeck *neck, bool contact)
{
    int64_t from = 0;
    int64_t to = 0;
    if (cp_geom_depth(shape, neck->from, &from) != CP_GEOM_OK
        || cp_geom_depth(shape, neck->to, &to) != CP_GEOM_OK) {
        return false;
    }
    return contact ? from >= 0 : (bool)(is_near(from, 0) && is_near(to, 0));
}

/* The same for a track of an edit. It has no object. */
static bool find_new_track(const CpMeasure *m, uint32_t net, const CpGeomNeck *neck, bool contact,
                           CpMeasureNarrow *narrow)
{
    const CpMeasureLayerOf on = {net, (CpBoardLayer)neck->layer};
    for (uint32_t i = 0U; m->trial_on && i < m->fix.count; ++i) {
        const int32_t width = m->fix.edits[i].width;
        CpMeasureAdded added;
        if (cp_measure_trial_added(m, i, on, &added) && added.track && is_near(neck->width, width)
            && is_track(&added.shape, neck, contact)) {
            narrow->width = width;
            narrow->error = 0;
            return true;
        }
    }
    return false;
}

/* A person gives a track the width of the limit. An error would then hide the result, so a
 * neck between the two edges of one track has the width from the file. */
static void find_track(CpMeasure *m, uint32_t net, const CpGeomNeck *neck, CpMeasureNarrow *narrow)
{
    const CpBoardNet *record = &m->index->nets[net];
    const bool contact = (bool)(neck->from.x == neck->to.x && neck->from.y == neck->to.y);
    if (find_new_track(m, net, neck, contact, narrow)) {
        return;
    }
    for (uint32_t i = 0U; i < record->track_count; ++i) {
        const CpBoardRef ref = m->index->net_items[record->first_item + record->pad_count + i];
        const CpBoardLayer layer = m->index->tracks[ref.index].layer;
        const int32_t width = cp_measure_trial_width(m, ref.index);
        cp_geom_shapes_clear(&m->others);
        if (layer == (CpBoardLayer)neck->layer && is_near(neck->width, width)
            && cp_measure_trial_shapes(m, ref, layer, &m->others) && m->others.shape_count > 0U
            && is_track(&m->others.shapes[0], neck, contact)) {
            narrow->object = ref;
            narrow->width = width;
            narrow->error = 0;
            return;
        }
    }
}

static bool is_in_box(CpBoardBox box, CpBoardPoint at)
{
    const CpBoardBox near = cp_measure_larger_box(box, (int64_t)SAME);
    return (bool)(at.x >= near.min.x && at.x <= near.max.x && at.y >= near.min.y
                  && at.y <= near.max.y);
}

static void find_error(CpMeasure *m, uint32_t net, const CpGeomNeck *neck, CpMeasureNarrow *narrow)
{
    const CpBoardNet *record = &m->index->nets[net];
    const bool contact = (bool)(neck->from.x == neck->to.x && neck->from.y == neck->to.y);
    Corner corners[2] = {{neck->from, contact, 0.0}, {neck->to, contact, 0.0}};
    for (uint32_t i = 0U; i < record->item_count; ++i) {
        const CpBoardRef ref = m->index->net_items[record->first_item + i];
        CpBoardFacts facts;
        CpBoardBox box;
        if (ref.kind == CP_BOARD_KIND_ZONE || !cp_board_facts(m->index, ref, &facts)
            || !cp_board_layer_has(facts.layers, (CpBoardLayer)neck->layer)
            || !cp_measure_trial_box(m, ref, &box)
            || !(is_in_box(box, neck->from) || is_in_box(box, neck->to))) {
            continue;
        }
        cp_geom_shapes_clear(&m->others);
        if (!cp_measure_trial_shapes(m, ref, (CpBoardLayer)neck->layer, &m->others)) {
            continue;
        }
        for (uint32_t k = 0U; k < m->others.shape_count; ++k) {
            add_edge(&m->others.shapes[k], &corners[0]);
            add_edge(&m->others.shapes[k], &corners[1]);
        }
    }
    const CpMeasureLayerOf on = {net, (CpBoardLayer)neck->layer};
    for (uint32_t i = 0U; m->trial_on && i < m->fix.count; ++i) {
        CpMeasureAdded added;
        if (cp_measure_trial_added(m, i, on, &added)) {
            add_edge(&added.shape, &corners[0]);
            add_edge(&added.shape, &corners[1]);
        }
    }
    narrow->error = neck_error(corners, neck->width);
}

/* ---- The result ---------------------------------------------------------------------- */

/* The copper of one layer. A way does not leave the piece of its start. */
static CpGeomNet *layer_copper(CpMeasure *m, uint32_t net, CpBoardLayer layer,
                               const CpMeasurePoints *from)
{
    return cp_measure_in_piece(m, net, layer, from)
        ? cp_measure_piece_net(m, net, layer, from->ports[0].at)
        : cp_measure_layer_net(m, net, layer);
}

/* The copper of the net, or that of one layer. After cp_measure_trial it is the copper with the
 * edits. */
static CpGeomNet *copper_of(CpMeasure *m, uint32_t net, CpBoardLayer layer,
                            const CpMeasurePoints *from)
{
    const bool single = (bool)(layer != (CpBoardLayer)CP_BOARD_NO_LAYER);
    if (!m->trial_on) {
        return single ? layer_copper(m, net, layer, from) : cp_measure_net(m, net);
    }
    if (single) {
        return cp_geom_net_layer(&m->trial_geom, layer, &m->trial_layer) == CP_GEOM_OK
            ? &m->trial_layer : NULL;
    }
    return &m->trial_geom;
}

static CpGeomStatus find_neck(const CpMeasure *m, CpGeomNet *geom, const uint32_t counts[2],
                              CpGeomNeck *neck)
{
    const CpGeomEnds ends = {m->ports[0], counts[0], m->ports[1], counts[1]};
    return counts[0] == 0U || counts[1] == 0U ? CP_GEOM_OFF_COPPER
                                              : cp_geom_neck(geom, &ends, neck);
}

bool cp_measure_narrow(CpMeasure *m, uint32_t net, CpBoardLayer layer, const uint32_t counts[2],
                       CpMeasureNarrow *narrow)
{
    const CpMeasureNarrow none = {
        .found = false, .at = {{0, 0}, 0U}, .object = {CP_BOARD_KIND_NONE, 0U}};
    const bool single = (bool)(layer != (CpBoardLayer)CP_BOARD_NO_LAYER);
    const CpMeasurePoints from = {m->ports[0], counts[0]};
    CpGeomNet *geom = copper_of(m, net, layer, &from);
    CpGeomNeck neck;
    *narrow = none;
    if (geom == NULL) {
        return false;
    }
    for (uint32_t i = 0U; single && i < 2U; ++i) {
        for (uint32_t k = 0U; k < counts[i]; ++k) {
            m->ports[i][k].layer = 0U;
        }
    }
    const CpGeomStatus status = find_neck(m, geom, counts, &neck);
    if (status == CP_GEOM_OFF_COPPER || status == CP_GEOM_NOT_CONNECTED) {
        return true;
    }
    if (status != CP_GEOM_OK) {
        cp_measure_geom_failed(m, status);
        return false;
    }
    neck.layer = single ? layer : neck.layer;
    const CpGeomSide across = {neck.from, neck.to};
    const CpGeomStop middle = {cp_geom_at(across, 0.5), neck.layer};
    narrow->found = true;
    narrow->width = neck.width;
    narrow->at = middle;
    narrow->hole = (bool)(neck.link >= 0);
    if (narrow->hole) {
        narrow->error = 1; /* The circumference in whole nanometres. */
        return true;
    }
    find_error(m, net, &neck, narrow);
    find_track(m, net, &neck, narrow);
    return true;
}
