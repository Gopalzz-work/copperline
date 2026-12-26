#include "measure_pair.h"

/* The widths of the traces of a pair: CP_OBL_PAIR_WIDTH. */

/* ---- The widths ------------------------------------------------------------------------ */

/* Step through the tracks of both lines. Start with all fields 0. */
typedef struct {
    uint32_t line;
    uint32_t net;
    uint32_t item;
} TrackStep;

static bool ref_next(const CpMeasure *m, const CpMeasureLineNets lines[2], TrackStep *step, CpBoardRef *ref)
{
    while (step->line < 2U) {
        const CpMeasureLineNets *line = &lines[step->line];
        if (step->net >= line->count) {
            step->line++;
            step->net = 0U;
        } else if (step->item >= m->index->nets[line->nets[step->net]].track_count) {
            step->net++;
            step->item = 0U;
        } else {
            const CpBoardNet *record = &m->index->nets[line->nets[step->net]];
            *ref = m->index->net_items[record->first_item + record->pad_count + step->item];
            step->item++;
            return true;
        }
    }
    return false;
}

/* The next track that is not in a wider one. */
static const CpBoardSegment *track_next(const CpMeasure *m, const CpMeasureLineNets lines[2],
                                        TrackStep *step, CpBoardRef *ref)
{
    bool found = ref_next(m, lines, step, ref);
    while (found && cp_measure_is_hidden(m->index, *ref)) {
        found = ref_next(m, lines, step, ref);
    }
    return found ? &m->index->tracks[ref->index] : NULL;
}

static void track_place(CpMeasure *m, CpBoardRef ref)
{
    const CpMeasureStretch piece = cp_measure_stretch(m->index, ref);
    const CpMeasurePosition middle = cp_measure_stretch_at(&piece, piece.length / 2.0);
    const CpMeasurePlace place = {cp_measure_position_point(middle), piece.layer, ref,
                                  {CP_BOARD_KIND_NONE, 0U}};
    cp_measure_place(m, &place);
}

void cp_measure_pair_width(CpMeasure *m)
{
    CpMeasureLineNets lines[2];
    TrackStep step = {0U, 0U, 0U};
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    CpBoardRef low = ref;
    CpBoardRef high = ref;
    CpMeasureRange range = {INT32_MAX, 0, 0};
    if (!cp_measure_two_lines(m, lines)) {
        return;
    }
    (void)cp_measure_lines_ready(m, lines);
    cp_measure_lines_areas(m, lines);
    for (const CpBoardSegment *track = track_next(m, lines, &step, &ref); track != NULL;
         track = track_next(m, lines, &step, &ref)) {
        low = track->width < range.low ? ref : low;
        high = track->width > range.high ? ref : high;
        range.low = track->width < range.low ? track->width : range.low;
        range.high = track->width > range.high ? track->width : range.high;
    }
    if (low.kind == CP_BOARD_KIND_NONE) {
        cp_measure_incomplete(m, "The pair has no traces.");
        return;
    }
    cp_measure_value(m, range);
    track_place(m, low);
    cp_measure_say(m, "The traces of the pair are ");
    cp_measure_say_mm(m, range.low);
    if (range.high > range.low) {
        track_place(m, high);
        cp_measure_say(m, " to ");
        cp_measure_say_mm(m, range.high);
    }
    cp_measure_say(m, " wide.");
}

/* ---- The width of the others ---------------------------------------------------------------- */

static bool is_inside(const CpOblLimit *limit, int64_t width)
{
    return (bool)((!limit->has_min || width >= limit->min)
                  && (!limit->has_max || width <= limit->max));
}

/* The width of the longest track inside the limit, or 0. Without such a track, all of the pair is
 * outside the limit. It then needs another gap too, so there is no simple edit. */
static int32_t good_width(const CpMeasure *m, const CpMeasureLineNets lines[2],
                          const CpOblLimit *limit)
{
    TrackStep step = {0U, 0U, 0U};
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    double longest = 0.0;
    int32_t best = 0;
    for (const CpBoardSegment *track = track_next(m, lines, &step, &ref); track != NULL;
         track = track_next(m, lines, &step, &ref)) {
        const double length = cp_measure_stretch(m->index, ref).length;
        if (is_inside(limit, track->width) && length > longest) {
            longest = length;
            best = track->width;
        }
    }
    return best;
}

/* ---- New widths: the space ---------------------------------------------------------------- */

static CpBoardRef track_ref(uint32_t track)
{
    const CpBoardRef ref = {CP_BOARD_KIND_TRACK, track};
    return ref;
}

/* The width of the track with the edits of the list, or without a list that of now. */
static int32_t width_of(const CpMeasure *m, const CpMeasureWidths *widths, uint32_t track)
{
    int32_t width = m->index->tracks[track].width;
    for (uint32_t i = 0U; widths != NULL && i < widths->count; ++i) {
        width = widths->tracks[i] == track ? widths->widths[i] : width;
    }
    return width;
}

static CpMeasureStretch piece_of(const CpMeasure *m, const CpMeasureWidths *widths,
                                 uint32_t track)
{
    CpMeasureStretch piece = cp_measure_stretch(m->index, track_ref(track));
    piece.width = width_of(m, widths, track);
    return piece;
}

static bool grows(const CpMeasure *m, const CpMeasureWidths *widths, uint32_t place)
{
    return (bool)(widths->widths[place] > m->index->tracks[widths->tracks[place]].width);
}

bool cp_measure_widths_add(const CpMeasure *m, CpMeasureWidths *widths, CpBoardRef track,
                           int32_t width)
{
    if (widths->count >= (uint32_t)CP_MEASURE_EDITS || m->index->tracks[track.index].locked) {
        return false;
    }
    widths->tracks[widths->count] = track.index;
    widths->widths[widths->count] = width;
    widths->count++;
    return true;
}

static bool has_room(CpMeasure *m, const CpMeasureWidths *widths, uint32_t place)
{
    enum { AROUND = 1000000 };
    CpBoardPoint points[CP_MEASURE_STRETCH_POINTS];
    const CpMeasureStretch piece = piece_of(m, widths, widths->tracks[place]);
    CpBoardLayerSet layers = {{0U, 0U}};
    CpBoardBox box = {{0, 0}, {0, 0}};
    if (!grows(m, widths, place)) {
        return true;
    }
    layers.bits[piece.layer / 64U] = 1ULL << (piece.layer % 64U);
    const CpGeomShape shape = cp_measure_stretch_shape(&piece, points);
    const CpMeasureNew copper = {&shape, layers, piece.net, (unsigned)CP_BOARD_KEEPOUT_TRACKS};
    if (cp_geom_box(&shape, &box) != CP_GEOM_OK) {
        return false;
    }
    const CpBoardPoint more = {AROUND, AROUND};
    const CpBoardBox around = {cp_measure_apart(more, box.min), cp_measure_moved(box.max, more)};
    return (bool)(cp_measure_room_read(m, around, CP_BOARD_NONE)
                  && cp_measure_room_copper(m, &copper));
}

/* Two tracks of a fix can be beside each other. The one then comes nearer to the other one, which
 * the board does not show. */
static bool are_apart(const CpMeasure *m, const CpMeasureWidths *widths, uint32_t left,
                      uint32_t right)
{
    enum { CLEARANCE = 200000 }; /* As for all new copper: see cp_measure_room_copper. */
    CpBoardPoint points[2][CP_MEASURE_STRETCH_POINTS];
    const CpMeasureStretch one = piece_of(m, widths, widths->tracks[left]);
    const CpMeasureStretch two = piece_of(m, widths, widths->tracks[right]);
    const CpGeomShape first = cp_measure_stretch_shape(&one, points[0]);
    const CpGeomShape second = cp_measure_stretch_shape(&two, points[1]);
    CpGeomGap gap = {0, {0, 0}, {0, 0}};
    if ((!grows(m, widths, left) && !grows(m, widths, right)) || one.layer != two.layer
        || one.net == two.net) {
        return true;
    }
    return (bool)(cp_geom_distance(&first, &second, &gap) == CP_GEOM_OK
                  && gap.distance >= (int64_t)CLEARANCE);
}

/* The track has space for its new width, also beside the tracks before it. */
static bool can_grow(CpMeasure *m, const CpMeasureWidths *widths, uint32_t place)
{
    bool good = has_room(m, widths, place);
    for (uint32_t i = 0U; good && i < place; ++i) {
        good = are_apart(m, widths, i, place);
    }
    return good;
}

/* ---- New widths: the connections ----------------------------------------------------------- */

/* As in KiCad, two objects of a net connect if their copper touches on a layer. */

/* Put the copper of an object on one layer into the list. With new widths, each track is a small
 * part narrower, so that two objects do not only touch at their edges after the fix. */
static bool add_copper(CpMeasure *m, const CpMeasureWidths *widths, CpBoardRef ref,
                       CpBoardLayer layer, CpGeomShapes *list)
{
    enum { PART = 10000 };
    CpBoardPoint points[CP_MEASURE_STRETCH_POINTS];
    cp_geom_shapes_clear(list);
    if (ref.kind != CP_BOARD_KIND_TRACK) {
        return cp_measure_shapes(m, ref, layer, list);
    }
    CpMeasureStretch piece = piece_of(m, widths, ref.index);
    piece.width -= widths != NULL && piece.width > (int32_t)PART ? (int32_t)PART : 0;
    const CpGeomShape shape = cp_measure_stretch_shape(&piece, points);
    return cp_measure_add_shape(list, &shape);
}

/* The two objects connect on one of their layers. A box is that of the board of now, so a track
 * that grows can have a connection that this does not find. */
static bool are_joined(CpMeasure *m, const CpMeasureWidths *widths, CpBoardRef one,
                       CpBoardRef two)
{
    CpBoardFacts facts[2];
    CpGeomGap gap = {1, {0, 0}, {0, 0}};
    bool found = false;
    if (!cp_board_facts(m->index, one, &facts[0]) || !cp_board_facts(m->index, two, &facts[1])
        || !cp_measure_boxes_touch(facts[0].box, facts[1].box)) {
        return false;
    }
    for (uint32_t i = 0U; !(found && gap.distance <= 0) && i < m->index->copper_count; ++i) {
        const CpBoardLayer layer = (CpBoardLayer)i;
        if (cp_board_layer_has(facts[0].layers, layer)
            && cp_board_layer_has(facts[1].layers, layer)
            && (!add_copper(m, widths, one, layer, &m->shapes)
                || !add_copper(m, widths, two, layer, &m->others)
                || !cp_measure_list_gap(m, &m->shapes, &m->others, &gap, &found))) {
            return false;
        }
    }
    return (bool)(found && gap.distance <= 0);
}

bool cp_measure_refs_touch(CpMeasure *m, CpBoardRef one, CpBoardRef two)
{
    return are_joined(m, NULL, one, two);
}

/* The objects near a track along its connections. */
enum {
    REACH = 32
};
typedef struct {
    uint32_t count;
    CpBoardRef refs[REACH];
} Reach;

static bool has_ref(const Reach *reach, CpBoardRef ref)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < reach->count; ++i) {
        found = (bool)(reach->refs[i].kind == ref.kind && reach->refs[i].index == ref.index);
    }
    return found;
}

/* Add the objects of the net that connect to one of the list. */
static void add_joined(CpMeasure *m, const CpMeasureWidths *widths, const CpBoardNet *net,
                       Reach *reach, uint32_t place)
{
    const CpBoardRef one = reach->refs[place];
    for (uint32_t i = 0U; i < net->item_count && reach->count < (uint32_t)REACH; ++i) {
        const CpBoardRef ref = m->index->net_items[net->first_item + i];
        if (!has_ref(reach, ref) && are_joined(m, widths, one, ref)) {
            reach->refs[reach->count] = ref;
            reach->count++;
        }
    }
}

/* With the new widths, the two objects still connect through a small number of other ones. */
static bool still_joined(CpMeasure *m, const CpMeasureWidths *widths, const CpBoardNet *net,
                         const CpBoardRef refs[2])
{
    Reach reach = {1U, {refs[0]}};
    for (uint32_t i = 0U; i < reach.count && !has_ref(&reach, refs[1]); ++i) {
        add_joined(m, widths, net, &reach, i);
    }
    return has_ref(&reach, refs[1]);
}

/* No object of the net connects only to the part of the track that goes away. */
static bool keeps_joined(CpMeasure *m, const CpMeasureWidths *widths, uint32_t place)
{
    const CpBoardRef track = track_ref(widths->tracks[place]);
    const uint32_t number = m->index->tracks[track.index].net;
    if (grows(m, widths, place) || number == CP_BOARD_NONE) {
        return true;
    }
    const CpBoardNet *net = &m->index->nets[number];
    bool good = true;
    for (uint32_t i = 0U; good && i < net->item_count; ++i) {
        const CpBoardRef ref = m->index->net_items[net->first_item + i];
        const CpBoardRef refs[2] = {track, ref};
        good = (bool)((ref.kind == track.kind && ref.index == track.index)
                      || !are_joined(m, NULL, track, ref) || are_joined(m, widths, track, ref)
                      || still_joined(m, widths, net, refs));
    }
    return good;
}

/* ---- New widths: the edits ------------------------------------------------------------------ */

bool cp_measure_widths_fix(CpMeasure *m, const CpMeasureWidths *widths)
{
    bool good = (bool)(widths->count > 0U);
    m->fix.count = 0U;
    for (uint32_t i = 0U; good && i < widths->count; ++i) {
        good = (bool)(can_grow(m, widths, i) && keeps_joined(m, widths, i));
    }
    for (uint32_t i = 0U; good && i < widths->count; ++i) {
        const CpMeasureEdit edit = {.kind = CP_MEASURE_EDIT_WIDTH, .width = widths->widths[i]};
        m->fix.edits[i] = edit;
        good = cp_board_text_copy(m->index, m->index->tracks[widths->tracks[i]].source.uuid,
                                  m->fix.edits[i].uuid, sizeof m->fix.edits[i].uuid);
    }
    m->fix.count = good ? widths->count : 0U;
    return good;
}

/* ---- The fix of a pair ---------------------------------------------------------------------- */

/* The tracks outside the limit, and the range of all tracks after the fix. */
typedef struct {
    CpMeasureWidths widths;
    int64_t low;
    int64_t high;
} Outside;

static bool find_outside(const CpMeasure *m, const CpMeasureLineNets lines[2],
                         const CpOblLimit *limit, Outside *outside)
{
    TrackStep step = {0U, 0U, 0U};
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    const int32_t good = good_width(m, lines, limit);
    if (good == 0) {
        return false;
    }
    for (const CpBoardSegment *track = track_next(m, lines, &step, &ref); track != NULL;
         track = track_next(m, lines, &step, &ref)) {
        const bool inside = is_inside(limit, track->width);
        const int32_t width = inside ? track->width : good;
        if (!inside && !cp_measure_widths_add(m, &outside->widths, ref, good)) {
            return false;
        }
        outside->low = width < outside->low ? width : outside->low;
        outside->high = width > outside->high ? width : outside->high;
    }
    return true;
}

/* Give some tracks the width of the others. */
void cp_measure_fix_pair_width(CpMeasure *m, const CpOblLimit *limit)
{
    CpMeasureLineNets lines[2];
    Outside outside = {.widths = {.count = 0U}, .low = INT64_MAX, .high = 0};
    if (cp_measure_two_lines(m, lines) && find_outside(m, lines, limit, &outside)
        && cp_measure_widths_fix(m, &outside.widths)) {
        /* The end of the range that was outside. */
        m->fix.predicted = grows(m, &outside.widths, 0U) ? outside.low : outside.high;
    }
}
