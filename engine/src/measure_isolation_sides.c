#include "geom_math.h"
#include "measure_isolation.h"

/* The nets on the two sides of an isolation, and their copper. */

enum {
    SUBJECT = 1 << CP_OBL_ROLE_SUBJECT,
    REFERENCE = 1 << CP_OBL_ROLE_REFERENCE,
    SAME = 1000,        /* Two distances with a smaller difference are equal. */
    CONVEX_CORNERS = 16 /* An outline with more corners is compared line by line. */
};

/* ---- The marks ----------------------------------------------------------------------- */

/* The last four numbers of the marks belong to the current isolation: no side, the first, the
 * second, and both. */
static void clear_sides(CpMeasure *m)
{
    m->last_mark += 4U;
}

unsigned cp_iso_side(const CpMeasure *m, uint32_t net)
{
    const uint32_t none = m->last_mark - 3U;
    return net != CP_BOARD_NONE && m->net_marks[net] > none ? m->net_marks[net] - none : 0U;
}

static void set_side(CpMeasure *m, uint32_t net, unsigned side)
{
    m->net_marks[net] = m->last_mark - 3U + side;
}

static CpBoardRef part_ref(uint32_t part)
{
    const CpBoardRef ref = {CP_BOARD_KIND_FOOTPRINT, part};
    return ref;
}

/* ---- From the two references to all parts -------------------------------------------- */

static bool read_references(CpMeasure *m)
{
    uint32_t nets[2] = {CP_BOARD_NONE, CP_BOARD_NONE};
    uint32_t count = 0U;
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)REFERENCE, &i); ++i) {
        if (count < 2U) {
            nets[count] = m->objects[i].net;
        }
        count++;
    }
    if (count != 2U || nets[0] == CP_BOARD_NONE || nets[1] == CP_BOARD_NONE
        || nets[0] == nets[1]) {
        cp_measure_incomplete(m, "The check needs one reference net for each side.");
        return false;
    }
    set_side(m, nets[0], (unsigned)CP_ISO_FIRST);
    set_side(m, nets[1], (unsigned)CP_ISO_SECOND);
    return true;
}

/* All sides of the nets of a part. */
static unsigned part_sides(const CpMeasure *m, uint32_t part)
{
    const CpBoardFootprint *record = &m->index->footprints[part];
    unsigned sides = 0U;
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        sides |= cp_iso_side(m, m->index->pads[record->first_pad + i].net);
    }
    return sides;
}

/* Give the side to all nets of the part. Return true if one of them had none. */
static bool spread(CpMeasure *m, const CpBoardFootprint *record, unsigned side)
{
    bool changed = false;
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        const uint32_t net = m->index->pads[record->first_pad + i].net;
        if (net != CP_BOARD_NONE && cp_iso_side(m, net) == 0U) {
            set_side(m, net, side);
            changed = true;
        }
    }
    return changed;
}

/* One round for all parts. joined is a part with both sides. */
static bool spread_all(CpMeasure *m, uint32_t *joined)
{
    bool changed = false;
    for (uint32_t i = 0U; *joined == CP_BOARD_NONE && i < m->index->counts.footprints; ++i) {
        const unsigned sides = cp_measure_is_subject_part(m, i) ? 0U : part_sides(m, i);
        if (sides == (unsigned)CP_ISO_BOTH) {
            *joined = i;
        } else if (sides != 0U) {
            changed = (bool)(spread(m, &m->index->footprints[i], sides) || changed);
        }
    }
    return changed;
}

static bool find_parts(CpMeasure *m)
{
    uint32_t joined = CP_BOARD_NONE;
    /* Each round but the last one gives a side to at least one net. */
    for (uint32_t i = 0U; i <= m->index->net_count && spread_all(m, &joined); ++i) {
    }
    if (joined != CP_BOARD_NONE) {
        cp_measure_say_object(m, part_ref(joined));
        cp_measure_incomplete(m, " connects the two sides, but it is no subject.");
        const CpMeasurePlace place = {m->index->footprints[joined].position,
                                      (CpBoardLayer)CP_BOARD_NO_LAYER, part_ref(joined),
                                      {CP_BOARD_KIND_NONE, 0U}};
        cp_measure_place(m, &place);
        return false;
    }
    return true;
}

/* ---- The nets of the subjects -------------------------------------------------------- */

static bool has_only_subjects(const CpMeasure *m, uint32_t net)
{
    const CpBoardNet *record = &m->index->nets[net];
    bool only = true;
    for (uint32_t i = 0U; only && i < record->pad_count; ++i) {
        const CpBoardRef ref = m->index->net_items[record->first_item + i];
        only = cp_measure_is_subject_part(m, m->index->pads[ref.index].footprint);
    }
    return only;
}

/* The nearest pads of each side. */
typedef struct {
    int64_t distance[2];
} Near;

/* Compare a pad with the other pads of its part. */
static bool compare_pad(CpMeasure *m, uint32_t pad, Near *near)
{
    const CpBoardFootprint *part = &m->index->footprints[m->index->pads[pad].footprint];
    const CpBoardRef one = {CP_BOARD_KIND_PAD, pad};
    bool good = true;
    for (uint32_t i = 0U; good && i < part->pad_count; ++i) {
        const CpBoardRef two = {CP_BOARD_KIND_PAD, part->first_pad + i};
        const unsigned side = cp_iso_side(m, m->index->pads[two.index].net);
        CpMeasureGap gap = {.found = false};
        if (side != (unsigned)CP_ISO_FIRST && side != (unsigned)CP_ISO_SECOND) {
            continue;
        }
        good = cp_measure_gap(m, one, two, &gap);
        if (good && gap.found && gap.distance < near->distance[side - 1U]) {
            near->distance[side - 1U] = gap.distance;
        }
    }
    return good;
}

/* The side of the nearer pads, or 0. */
static unsigned nearer(const Near *near)
{
    const bool first = (bool)(near->distance[0] < near->distance[1]);
    const int64_t least = near->distance[first ? 0 : 1];
    const int64_t most = near->distance[first ? 1 : 0];
    if (least == INT64_MAX || most - least < (int64_t)SAME) {
        return 0U;
    }
    return first ? (unsigned)CP_ISO_FIRST : (unsigned)CP_ISO_SECOND;
}

/* The side of the nearest pad of the same part, or 0. */
static unsigned nearest_side(CpMeasure *m, uint32_t net)
{
    const CpBoardNet *record = &m->index->nets[net];
    Near near = {{INT64_MAX, INT64_MAX}};
    bool good = has_only_subjects(m, net);
    for (uint32_t i = 0U; good && i < record->pad_count; ++i) {
        good = compare_pad(m, m->index->net_items[record->first_item + i].index, &near);
    }
    return good ? nearer(&near) : 0U;
}

/* Find the side of each net of a subject without one. All sides that the search uses are those of
 * the other parts, so CpMeasure.joined keeps the new ones. */
static void find_subject_nets(CpMeasure *m)
{
    for (uint32_t i = 0U; i < m->index->counts.pads; ++i) {
        const CpBoardPad *pad = &m->index->pads[i];
        if (pad->net != CP_BOARD_NONE) {
            m->joined[pad->net] = 0U;
        }
    }
    for (uint32_t i = 0U; i < m->index->counts.pads; ++i) {
        const CpBoardPad *pad = &m->index->pads[i];
        if (pad->net == CP_BOARD_NONE || cp_iso_side(m, pad->net) != 0U
            || !cp_measure_is_subject_part(m, pad->footprint) || m->joined[pad->net] != 0U) {
            continue;
        }
        m->joined[pad->net] = nearest_side(m, pad->net);
        if (m->joined[pad->net] == 0U) {
            cp_measure_incomplete(m, "The net ");
            cp_measure_say_net(m, pad->net);
            cp_measure_say(m, " of ");
            cp_measure_say_object(m, part_ref(pad->footprint));
            cp_measure_say(m, " has no side.");
            m->joined[pad->net] = (uint32_t)CP_ISO_BOTH;
        }
    }
    for (uint32_t i = 0U; i < m->index->counts.pads; ++i) {
        const uint32_t net = m->index->pads[i].net;
        if (net != CP_BOARD_NONE && cp_iso_side(m, net) == 0U && m->joined[net] != 0U) {
            set_side(m, net, m->joined[net]);
        }
    }
}

bool cp_iso_read_sides(CpMeasure *m)
{
    uint32_t i = 0U;
    clear_sides(m);
    if (!cp_measure_object_next(m, (unsigned)SUBJECT, &i)) {
        cp_measure_incomplete(m, "The obligation names no part across the barrier.");
        return false;
    }
    if (!read_references(m) || !find_parts(m)) {
        return false;
    }
    find_subject_nets(m);
    return true;
}

/* A pin without a net is not connected. It has the side of its part, or that of the nearest pad
 * of a subject, like a net with this pin only. A pad without a number is only metal. */
unsigned cp_iso_side_of(CpMeasure *m, CpBoardRef ref)
{
    CpBoardFacts facts;
    if (!cp_board_facts(m->index, ref, &facts)) {
        return 0U;
    }
    if (facts.net != CP_BOARD_NONE || ref.kind != CP_BOARD_KIND_PAD
        || m->index->pads[ref.index].number.len == 0U) {
        return cp_iso_side(m, facts.net);
    }
    const uint32_t part = m->index->pads[ref.index].footprint;
    if (!cp_measure_is_subject_part(m, part)) {
        return part_sides(m, part);
    }
    Near near = {{INT64_MAX, INT64_MAX}};
    return compare_pad(m, ref.index, &near) ? nearer(&near) : 0U;
}

/* ---- The copper of a side ------------------------------------------------------------ */

CpBoardBox cp_iso_reach(CpBoardBox box, int64_t distance)
{
    const int64_t most = 2 * (int64_t)CP_GEOM_MAX_NM;
    return cp_measure_larger_box(box, distance < most ? distance : most);
}

void cp_iso_clear(CpMeasureCounted *list)
{
    const CpGeomShapes empty = {
        .shapes = list->shapes, .shape_capacity = (uint32_t)CP_MEASURE_COUNTED,
        .points = list->points, .point_capacity = (uint32_t)CP_MEASURE_COUNTED_POINTS};
    list->list = empty;
}

/* The layer above has the same outline of this pad or via. */
static bool same_as_above(const CpMeasure *m, CpBoardRef ref, CpBoardLayer layer)
{
    const CpBoardCopper *copper = cp_board_copper_at(m->index, ref, layer);
    return (bool)(copper != NULL && layer > 0U
                  && cp_board_copper_at(m->index, ref, (CpBoardLayer)(layer - 1U)) == copper);
}

/* Add the shapes of an object on one layer. */
static bool add_layer(CpMeasure *m, CpMeasureCounted *kept, CpBoardRef ref, CpBoardLayer layer)
{
    const uint32_t first = kept->list.shape_count;
    CpGeomStatus status = CP_GEOM_OK;
    if (!cp_measure_shapes(m, ref, layer, &kept->list)) {
        return false;
    }
    for (uint32_t i = first; status == CP_GEOM_OK && i < kept->list.shape_count; ++i) {
        kept->refs[i] = ref;
        kept->layers[i] = layer;
        status = cp_geom_box(&kept->shapes[i], &kept->boxes[i]);
    }
    if (status != CP_GEOM_OK) {
        cp_measure_geom_failed(m, status);
    }
    return (bool)(status == CP_GEOM_OK);
}

/* A straight line sees the nearest point of a convex outline, or it sees no other point that is
 * nearer than its neighbours. */
static bool is_convex(const CpGeomShape *shape)
{
    int64_t turn = 0;
    bool convex = (bool)(shape->count <= 2U
                         || (shape->filled && shape->count <= (uint32_t)CONVEX_CORNERS));
    for (uint32_t i = 0U; convex && shape->count > 2U && i < shape->count; ++i) {
        const CpGeomSide side = cp_geom_shape_side(shape, i);
        const int64_t next = cp_geom_side_of(side, shape->points[(i + 2U) % shape->count]);
        convex = (bool)!((turn < 0 && next > 0) || (turn > 0 && next < 0));
        turn = next != 0 ? next : turn;
    }
    return convex;
}

/* Add a line of the outline if it is near. */
static bool add_line(CpMeasure *m, CpMeasureCounted *kept, const CpIsoSearch *search,
                     uint32_t shape, uint32_t line)
{
    const CpGeomSide side = cp_geom_shape_side(&kept->shapes[shape], line);
    const CpBoardPoint ends[2] = {side.from, side.to};
    const CpGeomShape piece = {ends, 2U, kept->shapes[shape].radius, false};
    const uint32_t place = kept->list.shape_count;
    CpBoardBox box = {{0, 0}, {0, 0}};
    if (cp_geom_box(&piece, &box) != CP_GEOM_OK || !cp_measure_boxes_touch(box, search->box)) {
        return true;
    }
    if (!cp_measure_add_shape(&kept->list, &piece)) {
        cp_measure_geom_failed(m, CP_GEOM_FULL);
        return false;
    }
    kept->boxes[place] = box;
    kept->refs[place] = kept->refs[shape];
    kept->layers[place] = kept->layers[shape];
    return true;
}

/* Replace the shapes from first by their lines, but keep a convex one. */
static bool divide(CpMeasure *m, CpMeasureCounted *kept, const CpIsoSearch *search, uint32_t first)
{
    const uint32_t end = kept->list.shape_count;
    uint32_t place = first;
    bool good = true;
    for (uint32_t i = first; good && i < end; ++i) {
        const uint32_t sides = is_convex(&kept->shapes[i]) ? 0U
                                                           : cp_geom_side_count(&kept->shapes[i]);
        for (uint32_t k = 0U; good && k < sides; ++k) {
            good = add_line(m, kept, search, i, k);
        }
    }
    for (uint32_t i = first; i < kept->list.shape_count; ++i) {
        if (i >= end || is_convex(&kept->shapes[i])) {
            kept->shapes[place] = kept->shapes[i];
            kept->boxes[place] = kept->boxes[i];
            kept->refs[place] = kept->refs[i];
            kept->layers[place] = kept->layers[i];
            place++;
        }
    }
    kept->list.shape_count = place;
    return good;
}

/* An outline that is the same on more layers is added one time. */
static bool add_object(CpMeasure *m, CpMeasureCounted *kept, const CpIsoSearch *search,
                       CpBoardRef ref)
{
    const uint32_t start = kept->list.shape_count;
    bool good = true;
    for (uint32_t i = 0U; good && i < m->index->copper_count; ++i) {
        const CpBoardLayer layer = (CpBoardLayer)i;
        if ((search->layers >> i & 1U) != 0U
            && (kept->list.shape_count == start || !same_as_above(m, ref, layer))) {
            good = add_layer(m, kept, ref, layer);
        }
    }
    return (bool)(good && (!search->lines || divide(m, kept, search, start)));
}

bool cp_iso_read_copper(CpMeasure *m, CpMeasureCounted *list, const CpIsoSearch *search)
{
    const CpBoardSearch all = {cp_measure_layer_set(search->layers), search->box};
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    while (cp_board_search_next(m->index, &all, &ref)) {
        if (cp_iso_side_of(m, ref) == search->side && !add_object(m, list, search, ref)) {
            return false;
        }
    }
    return true;
}

bool cp_iso_box(CpMeasure *m, uint32_t layers, CpBoardBox *box, unsigned side)
{
    static const CpBoardBox all = {{INT32_MIN, INT32_MIN}, {INT32_MAX, INT32_MAX}};
    const CpBoardSearch search = {cp_measure_layer_set(layers), all};
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    bool found = false;
    while (cp_board_search_next(m->index, &search, &ref)) {
        CpBoardFacts facts;
        if (!cp_board_facts(m->index, ref, &facts) || cp_iso_side_of(m, ref) != side) {
            continue;
        }
        const CpBoardBox both = {
            {facts.box.min.x < box->min.x ? facts.box.min.x : box->min.x,
             facts.box.min.y < box->min.y ? facts.box.min.y : box->min.y},
            {facts.box.max.x > box->max.x ? facts.box.max.x : box->max.x,
             facts.box.max.y > box->max.y ? facts.box.max.y : box->max.y}};
        *box = found ? both : facts.box;
        found = true;
    }
    return found;
}

bool cp_iso_read_pair(CpMeasure *m, const CpIsoPair *pair)
{
    CpBoardBox boxes[2] = {{{0, 0}, {0, 0}}, {{0, 0}, {0, 0}}};
    if (!cp_iso_box(m, pair->layers[0], &boxes[0], (unsigned)CP_ISO_FIRST)
        || !cp_iso_box(m, pair->layers[1], &boxes[1], (unsigned)CP_ISO_SECOND)) {
        cp_measure_incomplete(m, "One side has no copper.");
        return false;
    }
    bool good = true;
    for (unsigned i = 0U; good && i < 2U; ++i) {
        const CpIsoSearch search = {cp_iso_reach(boxes[1U - i], pair->reach), pair->layers[i],
                                    i + 1U, pair->lines};
        cp_iso_clear(&m->counted[i]);
        good = cp_iso_read_copper(m, &m->counted[i], &search);
    }
    return good;
}

/* ---- The nearest copper -------------------------------------------------------------- */

/* Keep the pair if it is nearer. */
static bool compare(CpIsoGap *nearest, const CpGeomShape *one, const CpGeomShape *two,
                    CpIsoGap pair)
{
    CpGeomGap gap = {0, {0, 0}, {0, 0}};
    if (cp_geom_distance(one, two, &gap) != CP_GEOM_OK) {
        return false;
    }
    if (gap.distance < nearest->gap.distance) {
        pair.found = true;
        pair.gap = gap;
        *nearest = pair;
    }
    return true;
}

/* Two large outlines, such as the filled copper of two zones: compare only the lines of the
 * first one that are near the second one. */
static bool compare_large(CpMeasure *m, CpIsoGap *nearest, CpIsoGap pair)
{
    const CpGeomShape *one = &m->counted[0].shapes[pair.one];
    const CpGeomShape *two = &m->counted[1].shapes[pair.two];
    const CpGeomShape start = {two->points, 1U, 0, false};
    bool good = compare(nearest, one, &start, pair);
    for (uint32_t i = 0U; good && i < one->count; ++i) {
        const CpBoardPoint ends[2] = {one->points[i], one->points[(i + 1U) % one->count]};
        const CpGeomShape line = {ends, 2U, one->radius, false};
        const CpBoardBox near = cp_iso_reach(m->counted[1].boxes[pair.two], nearest->gap.distance);
        CpBoardBox box = {{0, 0}, {0, 0}};
        good = (bool)(cp_geom_box(&line, &box) == CP_GEOM_OK
                      && (!cp_measure_boxes_touch(box, near)
                          || compare(nearest, &line, two, pair)));
    }
    return good;
}

/* Compare two outlines if their boxes are near. */
static bool compare_pair(CpMeasure *m, CpIsoGap *nearest, CpIsoGap pair)
{
    enum { LARGE = 64 };
    const CpGeomShape *one = &m->counted[0].shapes[pair.one];
    const CpGeomShape *two = &m->counted[1].shapes[pair.two];
    if (!cp_measure_boxes_touch(cp_iso_reach(m->counted[0].boxes[pair.one], nearest->gap.distance),
                     m->counted[1].boxes[pair.two])) {
        return true;
    }
    return one->filled && one->count > (uint32_t)LARGE && two->count > (uint32_t)LARGE
        ? compare_large(m, nearest, pair) : compare(nearest, one, two, pair);
}

bool cp_iso_nearest(CpMeasure *m, CpIsoGap *nearest)
{
    bool good = true;
    for (uint32_t i = 0U; good && i < m->counted[0].list.shape_count; ++i) {
        for (uint32_t k = 0U; good && k < m->counted[1].list.shape_count; ++k) {
            const CpIsoGap pair = {false, {0, {0, 0}, {0, 0}}, i, k};
            good = compare_pair(m, nearest, pair);
        }
    }
    if (!good) {
        cp_measure_geom_failed(m, CP_GEOM_BAD_INPUT);
    }
    return good;
}

/* ---- The first bound ----------------------------------------------------------------- */

/* The middle of a pad or via on one of the layers, if there is copper. */
static bool middle_of(const CpMeasure *m, uint32_t layers, CpBoardRef ref, CpBoardPoint *at)
{
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        const CpBoardCopper *copper = cp_board_copper_at(m->index, ref, (CpBoardLayer)i);
        if ((layers >> i & 1U) != 0U && copper != NULL
            && cp_board_copper_state(m->index, ref, (CpBoardLayer)i) == CP_BOARD_COPPER_PRESENT) {
            *at = copper->center;
            return true;
        }
    }
    return false;
}

static int64_t positive(int64_t value)
{
    return value < 0 ? -value : value;
}

/* Find the nearest pad or via of a side and go to its middle. This point is on copper. The
 * distance is the way in x and then in y, so it is never too small. */
static int64_t go_to_side(const CpMeasure *m, uint32_t layers, CpBoardPoint *at, unsigned side)
{
    const CpBoardPoint from = *at;
    int64_t best = INT64_MAX;
    for (uint32_t i = 0U; i < m->index->counts.pads + m->index->counts.vias; ++i) {
        const bool pad = (bool)(i < m->index->counts.pads);
        const CpBoardRef ref = {pad ? CP_BOARD_KIND_PAD : CP_BOARD_KIND_VIA,
                                pad ? i : i - m->index->counts.pads};
        const uint32_t net = pad ? m->index->pads[ref.index].net : m->index->vias[ref.index].net;
        CpBoardPoint middle = {0, 0};
        if (cp_iso_side(m, net) != side || !middle_of(m, layers, ref, &middle)) {
            continue;
        }
        const int64_t distance = positive((int64_t)middle.x - from.x)
            + positive((int64_t)middle.y - from.y);
        if (distance < best) {
            best = distance;
            *at = middle;
        }
    }
    return best;
}

int64_t cp_iso_bound(const CpMeasure *m, uint32_t layers)
{
    enum { ROUNDS = 8 };
    CpBoardPoint at = {0, 0};
    int64_t best = INT64_MAX;
    if (go_to_side(m, layers, &at, (unsigned)CP_ISO_FIRST) == INT64_MAX) {
        return best;
    }
    for (int i = 0; i < (int)ROUNDS; ++i) {
        const unsigned side = i % 2 == 0 ? (unsigned)CP_ISO_SECOND : (unsigned)CP_ISO_FIRST;
        const int64_t distance = go_to_side(m, layers, &at, side);
        if (distance >= best) {
            break;
        }
        best = distance;
    }
    return best;
}
