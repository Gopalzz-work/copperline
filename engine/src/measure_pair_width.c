#include "measure_pair.h"

/* The widths of the traces of a pair: CP_OBL_PAIR_WIDTH. */

/* ---- The widths ------------------------------------------------------------------------ */

/* Step through the tracks of both lines. Start with all fields 0. */
typedef struct {
    uint32_t line;
    uint32_t net;
    uint32_t item;
} TrackStep;

static const CpBoardSegment *track_next(const CpMeasure *m, const CpMeasureLineNets lines[2],
                                        TrackStep *step, CpBoardRef *ref)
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
            return &m->index->tracks[ref->index];
        }
    }
    return NULL;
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

/* ---- The fix ------------------------------------------------------------------------------ */

static bool is_inside(const CpOblLimit *limit, int64_t width)
{
    return (bool)((!limit->has_min || width >= limit->min)
                  && (!limit->has_max || width <= limit->max));
}

/* The width of the longest track inside the limit, or 0. Without such a track, all of the pair is
 * outside the limit. It then needs another gap too, so there is no simple edit. */
static int64_t good_width(const CpMeasure *m, const CpMeasureLineNets lines[2],
                          const CpOblLimit *limit)
{
    TrackStep step = {0U, 0U, 0U};
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    double longest = 0.0;
    int64_t best = 0;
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

typedef struct {
    CpBoardRef ref;
    int64_t width; /* The new one. */
    int64_t grows;
} NewWidth;

/* The track with its new width. */
static CpMeasureStretch new_piece(const CpMeasure *m, const NewWidth *track)
{
    CpMeasureStretch piece = cp_measure_stretch(m->index, track->ref);
    piece.width = (int32_t)track->width;
    return piece;
}

static bool has_room(CpMeasure *m, const NewWidth *track)
{
    enum { AROUND = 1000000 };
    CpBoardPoint points[CP_MEASURE_STRETCH_POINTS];
    const CpMeasureStretch piece = new_piece(m, track);
    CpBoardLayerSet layers = {{0U, 0U}};
    CpBoardBox box = {{0, 0}, {0, 0}};
    if (track->grows <= 0) {
        return true;
    }
    layers.bits[piece.layer / 64U] = 1ULL << (piece.layer % 64U);
    const CpGeomShape shape = cp_measure_stretch_shape(&piece, points);
    const CpMeasureNew copper = {&shape, layers, m->index->tracks[track->ref.index].net,
                                 (unsigned)CP_BOARD_KEEPOUT_TRACKS};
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
static bool are_apart(const CpMeasure *m, const NewWidth *left, const NewWidth *right)
{
    enum { CLEARANCE = 200000 }; /* As for all new copper: see cp_measure_room_copper. */
    CpBoardPoint points[2][CP_MEASURE_STRETCH_POINTS];
    const CpMeasureStretch one = new_piece(m, left);
    const CpMeasureStretch two = new_piece(m, right);
    const CpGeomShape first = cp_measure_stretch_shape(&one, points[0]);
    const CpGeomShape second = cp_measure_stretch_shape(&two, points[1]);
    CpGeomGap gap = {0, {0, 0}, {0, 0}};
    if ((left->grows <= 0 && right->grows <= 0) || one.layer != two.layer
        || m->index->tracks[one.ref.index].net == m->index->tracks[two.ref.index].net) {
        return true;
    }
    return (bool)(cp_geom_distance(&first, &second, &gap) == CP_GEOM_OK
                  && gap.distance >= (int64_t)CLEARANCE);
}

/* The tracks outside the limit, and the range of all others. Return false if there are more than
 * a fix can change, or if a person locked one. */
typedef struct {
    NewWidth tracks[CP_MEASURE_EDITS];
    uint32_t count;
    int64_t low;
    int64_t high;
} Widths;

static bool find_outside(const CpMeasure *m, const CpMeasureLineNets lines[2],
                         const CpOblLimit *limit, Widths *widths)
{
    TrackStep step = {0U, 0U, 0U};
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    const int64_t good = good_width(m, lines, limit);
    if (good == 0) {
        return false;
    }
    for (const CpBoardSegment *track = track_next(m, lines, &step, &ref); track != NULL;
         track = track_next(m, lines, &step, &ref)) {
        const bool inside = is_inside(limit, track->width);
        const int64_t width = inside ? track->width : good;
        if (!inside && (widths->count >= (uint32_t)CP_MEASURE_EDITS || track->locked)) {
            return false;
        }
        if (!inside) {
            const NewWidth next = {ref, width, width - track->width};
            widths->tracks[widths->count] = next;
            widths->count++;
        }
        widths->low = width < widths->low ? width : widths->low;
        widths->high = width > widths->high ? width : widths->high;
    }
    return (bool)(widths->count > 0U);
}

/* The track has space for its new width, also beside the tracks before it. */
static bool can_grow(CpMeasure *m, const Widths *widths, uint32_t place)
{
    bool good = has_room(m, &widths->tracks[place]);
    for (uint32_t i = 0U; good && i < place; ++i) {
        good = are_apart(m, &widths->tracks[i], &widths->tracks[place]);
    }
    return good;
}

/* Give some tracks the width of the others. */
void cp_measure_fix_pair_width(CpMeasure *m, const CpOblLimit *limit)
{
    CpMeasureLineNets lines[2];
    Widths widths = {.count = 0U, .low = INT64_MAX, .high = 0};
    if (!cp_measure_two_lines(m, lines) || !find_outside(m, lines, limit, &widths)) {
        return;
    }
    for (uint32_t i = 0U; i < widths.count; ++i) {
        if (!can_grow(m, &widths, i)) {
            return;
        }
    }
    for (uint32_t i = 0U; i < widths.count; ++i) {
        const CpBoardSegment *track = &m->index->tracks[widths.tracks[i].ref.index];
        const CpMeasureEdit edit = {.kind = CP_MEASURE_EDIT_WIDTH,
                                    .width = (int32_t)widths.tracks[i].width};
        m->fix.edits[i] = edit;
        (void)cp_board_text_copy(m->index, track->source.uuid, m->fix.edits[i].uuid,
                                 sizeof m->fix.edits[i].uuid);
    }
    m->fix.count = widths.count;
    /* The end of the range that was outside. */
    m->fix.predicted = widths.tracks[0].grows > 0 ? widths.low : widths.high;
}
