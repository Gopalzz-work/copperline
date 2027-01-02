#include "measure_work.h"
#include "geom_math.h"

/* CP_OBL_DECOUPLING_THIN_CONNECTION: the copper from a capacitor pad to its nearest via is
 * narrower than the smaller side of the pad.
 *
 * The widest way through one spoke of a thermal relief is only as wide as this spoke. If such
 * a spoke is the narrowest place, the rule uses the sum of the spokes, and the copper from a line
 * around the pad to the via. The first distance of this line at which one spoke does not limit
 * the way is behind the gap of the thermal relief. */

enum {
    SUBJECT = 1 << CP_OBL_ROLE_SUBJECT,
    CONTACTS = 64,
    /* The distances of the line around the pad. */
    RING_STEP = 100000,
    RING_STEPS = 20,
    /* A little more, so that the line is never exactly on the edge of a relief with a usual gap, such as 0.3 mm. Each place of a line on
     * an edge is in the copper or not by a rounding error. KiCad makes round edges up to 5 um away from the circle. */
    RING_MORE = 10000,
    WIDER = 100000,
    /* Two widths of one spoke can differ by this. */
    SAME = 2 * CP_GEOM_ROUND_ERROR_NM + 2 * CP_GEOM_GRID_ERROR_NM
};

/* One pad of a capacitor. The copper is at least width - error and at most width + error. */
typedef struct {
    CpBoardRef pad;
    uint32_t net;
    CpMeasureOwnVia via;
    int64_t side; /* The smaller side of the pad. */
    CpMeasureNarrow narrow;
} Connection;

static CpBoardRef pad_ref(uint32_t pad)
{
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    return ref;
}

/* ---- The size of the pad ------------------------------------------------------------ */

/* The smaller side of the rectangle around all shapes in the list, turned with the pad. */
static int64_t smaller_side(const CpGeomShapes *list, double angle)
{
    CpBoardBox box = {{INT32_MAX, INT32_MAX}, {INT32_MIN, INT32_MIN}};
    for (uint32_t i = 0U; i < list->shape_count; ++i) {
        const CpGeomShape *shape = &list->shapes[i];
        for (uint32_t k = 0U; k < shape->count; ++k) {
            const CpBoardPoint at = cp_board_rotate(shape->points[k], -angle);
            box.min.x = at.x - shape->radius < box.min.x ? at.x - shape->radius : box.min.x;
            box.min.y = at.y - shape->radius < box.min.y ? at.y - shape->radius : box.min.y;
            box.max.x = at.x + shape->radius > box.max.x ? at.x + shape->radius : box.max.x;
            box.max.y = at.y + shape->radius > box.max.y ? at.y + shape->radius : box.max.y;
        }
    }
    const int64_t width = (int64_t)box.max.x - box.min.x;
    const int64_t height = (int64_t)box.max.y - box.min.y;
    return width < height ? width : height;
}

static int64_t side_of(CpMeasure *m, const Connection *connection)
{
    const CpBoardCopper *copper = cp_board_copper_at(m->index, connection->pad,
                                                     connection->via.layer);
    if (copper == NULL) {
        return 0;
    }
    if (copper->outline != CP_BOARD_OUTLINE_CUSTOM) {
        return copper->outline == CP_BOARD_OUTLINE_CIRCLE || copper->size.x < copper->size.y
            ? copper->size.x : copper->size.y;
    }
    cp_geom_shapes_clear(&m->others);
    if (!cp_measure_shapes(m, connection->pad, connection->via.layer, &m->others)
        || m->others.shape_count == 0U) {
        return 0;
    }
    return smaller_side(&m->others, m->index->pads[connection->pad.index].angle);
}

/* ---- Spokes --------------------------------------------------------------------------- */

/* A line from the point to the right crosses the outline an odd number of times. */
static bool in_polygon(const CpBoardPoint *points, uint32_t count, CpBoardPoint at)
{
    bool inside = false;
    for (uint32_t i = 0U; i < count; ++i) {
        const CpGeomSide side = {points[i], points[i + 1U < count ? i + 1U : 0U]};
        if ((side.from.y > at.y) != (side.to.y > at.y)) {
            const bool up = (bool)(side.to.y > side.from.y);
            const bool left = (bool)(cp_geom_side_of(side, at) > 0);
            inside = (bool)(inside != (left == up));
        }
    }
    return inside;
}

static bool in_zone(const CpBoardIndex *index, const CpBoardZone *zone, CpBoardLayer layer,
                    CpBoardPoint at)
{
    const uint32_t first = zone->first_polygon + zone->outline_count;
    for (uint32_t i = first; i < first + zone->fill_count; ++i) {
        const CpBoardPolygon *polygon = &index->polygons[i];
        if (polygon->layer == layer
            && in_polygon(&index->points[polygon->first_point], polygon->point_count, at)) {
            return true;
        }
    }
    return false;
}

/* The point is in the filled copper of a zone of the net. A spoke is a part of it. */
static bool in_fill(const CpMeasure *m, const Connection *connection, CpBoardPoint at)
{
    const CpBoardNet *record = &m->index->nets[connection->net];
    const uint32_t first = record->first_item + record->pad_count + record->track_count
        + record->via_count;
    bool found = false;
    for (uint32_t i = first; !found && i < first + record->zone_count; ++i) {
        const CpBoardZone *zone = &m->index->zones[m->index->net_items[i].index];
        found = in_zone(m->index, zone, connection->via.layer, at);
    }
    return found;
}

/* The copper around the pad on the layer of its via. After cp_measure_trial it has the edits. */
static const CpGeomMesh *mesh_of(CpMeasure *m, const Connection *connection)
{
    const CpBoardLayer layer = connection->via.layer;
    const CpBoardCopper *copper = cp_board_copper_at(m->index, connection->pad, layer);
    if (m->trial_on) {
        return &m->trial_geom.layers[layer];
    }
    if (copper == NULL) {
        return cp_measure_mesh(m, connection->net, layer);
    }
    const CpGeomNet *geom = cp_measure_piece_net(m, connection->net, layer, copper->center);
    return geom != NULL ? geom->layers : NULL;
}

/* The sum of the widths of all spokes at the pad. A contact at a corner of the pad can be wider
 * than its spoke, so none counts more than the widest one. */
static bool add_spokes(CpMeasure *m, const Connection *connection, int64_t *sum)
{
    CpGeomContact list[CONTACTS];
    CpGeomContacts contacts = {list, (uint32_t)CONTACTS, 0U};
    const CpBoardLayer layer = connection->via.layer;
    const CpGeomMesh *mesh = mesh_of(m, connection);
    *sum = 0;
    if (mesh == NULL) {
        return false;
    }
    const CpGeomStatus status = cp_geom_board_contacts(m->index, connection->pad, layer, mesh,
                                                       &m->others, &contacts);
    if (status != CP_GEOM_OK) {
        cp_measure_geom_failed(m, status);
        return false;
    }
    for (uint32_t i = 0U; i < contacts.count; ++i) {
        const int64_t width = list[i].width > 0 && list[i].width < connection->narrow.width
            ? list[i].width : connection->narrow.width;
        *sum += in_fill(m, connection, list[i].at) ? width : 0;
    }
    return true;
}

/* ---- The narrowest place -------------------------------------------------------------- */

/* The positions beside a via that is an edit of the fix. */
static CpGeomStatus new_via_exits(const CpMeasure *m, const Connection *connection,
                                  const CpGeomMesh *mesh, CpGeomPositions *exits)
{
    const CpMeasureLayerOf on = {connection->net, connection->via.layer};
    const CpGeomPort middle = {m->fix.edits[connection->via.via.index].at, on.layer, 0};
    CpMeasureAdded added;
    if (!cp_measure_trial_added(m, connection->via.via.index, on, &added)) {
        return CP_GEOM_BAD_INPUT;
    }
    const CpGeomShapes list = {.shapes = &added.shape, .shape_count = 1U};
    return cp_geom_shape_exits(&list, middle, mesh, exits);
}

/* Put the positions beside the pad or the via into CpMeasure.ports[side]. */
static bool read_exits(CpMeasure *m, const Connection *connection, uint32_t side,
                       uint32_t *count)
{
    const CpBoardRef ref = side == 0U ? connection->pad : connection->via.via;
    const CpGeomMesh *mesh = mesh_of(m, connection);
    CpGeomPositions exits = {m->ports[side], (uint32_t)CP_GEOM_MAX_PORTS, 0U};
    *count = 0U;
    if (mesh == NULL) {
        return false;
    }
    const CpGeomStatus status = ref.kind == CP_BOARD_KIND_NONE
        ? new_via_exits(m, connection, mesh, &exits)
        : cp_geom_board_layer_exits(m->index, ref, connection->via.layer, mesh, &m->others,
                                    &exits);
    if (status != CP_GEOM_OK) {
        cp_measure_geom_failed(m, status);
        return false;
    }
    *count = exits.count;
    return true;
}

/* The way through one spoke is too narrow: compare all spokes together. */
static bool look_at_spokes(CpMeasure *m, Connection *connection)
{
    const CpBoardLayer layer = connection->via.layer;
    const CpGeomMesh *mesh = mesh_of(m, connection);
    const int64_t depth = cp_measure_depth_in(m, connection->pad, layer,
                                              connection->narrow.at.at);
    int64_t sum = 0;
    if (mesh == NULL || depth < -(int64_t)RING_STEP * RING_STEPS
        || !in_fill(m, connection, connection->narrow.at.at)) {
        return (bool)(mesh != NULL);
    }
    if (!add_spokes(m, connection, &sum)) {
        return false;
    }
    for (int32_t i = 1; i <= RING_STEPS && sum > connection->narrow.width; ++i) {
        CpGeomRing ring = {m->ports[0], (uint32_t)CP_GEOM_MAX_PORTS, 0U, i * RING_STEP + RING_MORE};
        CpMeasureNarrow next;
        uint32_t counts[2] = {0U, 0U};
        const CpGeomStatus status = cp_geom_board_ring(m->index, connection->pad, layer, mesh,
                                                       &m->others, &ring);
        if (status != CP_GEOM_OK) {
            cp_measure_geom_failed(m, status);
            return false;
        }
        counts[0] = ring.count;
        if (!read_exits(m, connection, 1U, &counts[1])
            || !cp_measure_narrow(m, connection->net, layer, counts, &next)) {
            return false;
        }
        if (next.found && next.width > connection->narrow.width + (int64_t)SAME) {
            const bool spokes = (bool)(sum < next.width);
            connection->narrow = spokes ? connection->narrow : next;
            connection->narrow.width = spokes ? sum : next.width;
            return true;
        }
    }
    return true;
}

/* The narrowest place of the widest way from the pad to its via. */
static bool look_at_way(CpMeasure *m, Connection *connection)
{
    uint32_t counts[2] = {0U, 0U};
    return (bool)(read_exits(m, connection, 0U, &counts[0])
                  && read_exits(m, connection, 1U, &counts[1])
                  && cp_measure_narrow(m, connection->net, connection->via.layer, counts,
                                       &connection->narrow));
}

static bool look_at_copper(CpMeasure *m, Connection *connection)
{
    connection->side = side_of(m, connection);
    if (!look_at_way(m, connection)) {
        return false;
    }
    return (bool)(!connection->narrow.found
                  || connection->narrow.width + connection->narrow.error >= connection->side
                  || look_at_spokes(m, connection));
}

/* Measure from the pad to its nearest via. */
static bool look_at_pad(CpMeasure *m, Connection *connection)
{
    const bool alone = m->alone;
    const bool unchecked = m->unchecked;
    connection->narrow.found = false;
    if (!cp_measure_near_via(m, connection->pad.index, &connection->via)) {
        return false;
    }
    if (!connection->via.found || connection->via.distance == 0) {
        return true;
    }
    /* Only the piece of copper of the pad has an effect. */
    m->alone = true;
    m->unchecked = true;
    const bool good = look_at_copper(m, connection);
    m->alone = alone;
    m->unchecked = unchecked;
    cp_measure_reads_piece(m, connection->net, connection->via.layer,
                           m->index->pads[connection->pad.index].position);
    return good;
}

/* ---- The rule --------------------------------------------------------------------------- */

typedef struct {
    size_t thin;
    size_t unsure; /* The side of the pad is inside the error. */
    size_t without; /* Pads without a via. */
} Thin;

static void say_thin(CpMeasure *m, const Connection *connection)
{
    const CpMeasurePlace place = {connection->narrow.at.at, connection->via.layer,
                                  connection->pad, connection->via.via};
    cp_measure_place(m, &place);
    if (m->answer->value.place_count > 3U) {
        return; /* The note has the first ones. */
    }
    cp_measure_say(m, "The copper from ");
    cp_measure_say_object(m, connection->pad);
    cp_measure_say(m, " to ");
    cp_measure_say_object(m, connection->via.via);
    cp_measure_say(m, " is ");
    cp_measure_say_mm(m, connection->narrow.width);
    cp_measure_say(m, " wide, and the pad ");
    cp_measure_say_mm(m, connection->side);
    cp_measure_say(m, ".");
}

static void add_connection(CpMeasure *m, const Connection *connection, Thin *thin)
{
    const CpMeasureNarrow *narrow = &connection->narrow;
    if (!connection->via.found) {
        thin->without++;
    } else if (narrow->found && narrow->width + narrow->error < connection->side) {
        thin->thin++;
        say_thin(m, connection);
    } else if (narrow->found && narrow->width - narrow->error < connection->side) {
        thin->unsure++;
    } else {
        /* The copper is as wide as the pad. */
    }
    cp_measure_examined(m, 1U);
}

/* All pads of one capacitor. */
static bool find_thin(CpMeasure *m, uint32_t part, Thin *thin)
{
    const CpBoardFootprint *record = &m->index->footprints[part];
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        const uint32_t pad = record->first_pad + i;
        Connection connection = {.pad = pad_ref(pad), .net = m->index->pads[pad].net};
        if (connection.net == CP_BOARD_NONE) {
            cp_measure_skipped(m, 1U);
            cp_measure_say_object(m, connection.pad);
            cp_measure_say(m, " has no net.");
        } else if (!look_at_pad(m, &connection)) {
            return false;
        } else {
            add_connection(m, &connection, thin);
        }
    }
    return true;
}

void cp_measure_thin(CpMeasure *m)
{
    Thin thin = {0U, 0U, 0U};
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        const uint32_t part = m->objects[i].part;
        if (part == CP_BOARD_NONE || !cp_measure_first_of_part(m, (unsigned)SUBJECT, i)) {
            continue;
        }
        if (!find_thin(m, part, &thin)) {
            return;
        }
        cp_measure_compared_part(m, (unsigned)SUBJECT, (CpBoardRef){CP_BOARD_KIND_FOOTPRINT, part});
    }
    if (thin.without > 0U && thin.without == m->answer->value.examined) {
        cp_measure_none_found(m, "No pad of a capacitor has a via.");
        return;
    }
    const int64_t count = (int64_t)thin.thin * (int64_t)CP_OBL_SCALE;
    const CpMeasureRange range = {count, count, (int64_t)thin.unsure * (int64_t)CP_OBL_SCALE};
    cp_measure_value(m, range);
}

/* ---- The fix ------------------------------------------------------------------------------ */

static bool is_thin(const Connection *connection)
{
    const CpMeasureNarrow *narrow = &connection->narrow;
    return (bool)(connection->via.found && narrow->found
                  && narrow->width - narrow->error < connection->side);
}

/* Give each track that is too narrow the width of the pad. */
static bool widen_tracks(CpMeasure *m, Connection *connection)
{
    const int32_t width = (int32_t)connection->side;
    /* The fix of another pad can have the same tracks. */
    if (m->fix.count > 0U
        && (cp_measure_trial(m, connection->net) == NULL || !look_at_way(m, connection))) {
        return false;
    }
    while (is_thin(connection)) {
        const CpBoardRef track = connection->narrow.object;
        if (track.kind != CP_BOARD_KIND_TRACK || connection->narrow.width >= width) {
            return false;
        }
        cp_measure_trial_end(m);
        if (!cp_measure_fix_width(m, track, width) || cp_measure_trial(m, connection->net) == NULL
            || !look_at_way(m, connection)) {
            return false;
        }
    }
    return true;
}

/* Measure the pad after the edits: its nearest via can be another one. cp_measure_trial has the
 * copper. */
static bool is_wide_after(CpMeasure *m, uint32_t pad)
{
    Connection connection = {.pad = pad_ref(pad), .net = m->index->pads[pad].net};
    return (bool)(cp_measure_trial_near_via(m, pad, &connection.via)
                  && (!connection.via.found || connection.via.distance == 0
                      || (look_at_copper(m, &connection) && !is_thin(&connection))));
}

/* A new via with a track that is as wide as the pad. The copper beside the track can give its
 * width an error, so try a wider one also. */
static bool add_via(CpMeasure *m, const Connection *connection)
{
    const uint32_t before = m->fix.count;
    for (int32_t more = 0; more <= (int32_t)WIDER; more += (int32_t)WIDER) {
        const CpMeasureVia via = {connection->via.distance - 1, {0, 0}, connection->pad.index,
                                  false, false, (int32_t)connection->side + more};
        int64_t space = 0;
        const bool good = (bool)(cp_measure_fix_via(m, &via, &space)
                                 && cp_measure_trial(m, connection->net) != NULL
                                 && is_wide_after(m, connection->pad.index));
        cp_measure_trial_end(m);
        if (good) {
            return true;
        }
        m->fix.count = before;
    }
    return false;
}

/* Wider tracks are best. If they do not help, a new via goes beside the pad. It must be nearer
 * than the old one. */
static bool fix_connection(CpMeasure *m, Connection *connection)
{
    const uint32_t before = m->fix.count;
    const bool wider = widen_tracks(m, connection);
    cp_measure_trial_end(m);
    if (wider) {
        return true;
    }
    m->fix.count = before;
    return add_via(m, connection);
}

static bool fix_part(CpMeasure *m, uint32_t part)
{
    const CpBoardFootprint *record = &m->index->footprints[part];
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        const uint32_t pad = record->first_pad + i;
        Connection connection = {.pad = pad_ref(pad), .net = m->index->pads[pad].net};
        if (connection.net == CP_BOARD_NONE) {
            continue;
        }
        if (!look_at_pad(m, &connection)
            || (is_thin(&connection) && !fix_connection(m, &connection))) {
            return false;
        }
    }
    return true;
}

static uint32_t net_of_edit(const CpMeasure *m, uint32_t edit)
{
    const CpMeasureEdit *record = &m->fix.edits[edit];
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    return record->kind == CP_MEASURE_EDIT_WIDTH && cp_measure_edit_object(m, record, &ref)
        ? m->index->tracks[ref.index].net : cp_board_net_find(m->index, record->net);
}

/* Measure all pads of this net after the last edit. */
static bool is_net_wide(CpMeasure *m, uint32_t net)
{
    bool good = (bool)(cp_measure_trial(m, net) != NULL);
    for (uint32_t i = 0U; good && cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        const uint32_t part = m->objects[i].part;
        if (part == CP_BOARD_NONE || !cp_measure_first_of_part(m, (unsigned)SUBJECT, i)) {
            continue;
        }
        const CpBoardFootprint *record = &m->index->footprints[part];
        for (uint32_t k = record->first_pad; good && k < record->first_pad + record->pad_count;
             ++k) {
            good = (bool)(m->index->pads[k].net != net || is_wide_after(m, k));
        }
    }
    cp_measure_trial_end(m);
    return good;
}

/* An edit for one pad can give another one a new way to a via. */
static bool is_all_wide(CpMeasure *m)
{
    bool good = true;
    for (uint32_t i = 0U; good && i < m->fix.count; ++i) {
        const uint32_t net = net_of_edit(m, i);
        bool first = true;
        for (uint32_t k = 0U; first && k < i; ++k) {
            first = (bool)(net_of_edit(m, k) != net);
        }
        good = (bool)(!first || (net != CP_BOARD_NONE && is_net_wide(m, net)));
    }
    return good;
}

void cp_measure_fix_thin(CpMeasure *m, const CpOblLimit *limit)
{
    bool found = (bool)(limit->has_max && limit->max >= 0);
    for (uint32_t i = 0U; found && cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        found = (bool)(m->objects[i].part == CP_BOARD_NONE
                       || !cp_measure_first_of_part(m, (unsigned)SUBJECT, i)
                       || fix_part(m, m->objects[i].part));
    }
    if (!found || !is_all_wide(m)) {
        m->fix.count = 0U;
    }
    m->fix.predicted = 0;
}
