#include "measure_beside.h"
#include <math.h>

/* Two distances are the same for a group if they differ by less than this part. */
static const double SAME_DISTANCE = 0.1;
/* The points of a board are whole nanometres. */
static const double ROUNDED = 2.0;
/* A track is beside an arc up to this number of widths, and if it does not go away from the arc by more
 * than this part of its length. */
static const double FAR = 6.0;
static const double ALONG = 0.35;

void cp_measure_beside_clear(CpMeasureBeside *beside)
{
    beside->piece_count = 0U;
    beside->span_count = 0U;
    beside->full = false;
}

void cp_measure_beside_add(CpMeasureBeside *beside, const CpMeasureStretch *piece)
{
    const uint32_t i = beside->piece_count;
    if (i >= (uint32_t)CP_MEASURE_BESIDE_PIECES) {
        beside->full = true;
        return;
    }
    beside->pieces[i] = *piece;
    beside->next[i][0] = CP_BOARD_NONE;
    beside->next[i][1] = CP_BOARD_NONE;
    beside->ports[i][0] = 0U;
    beside->ports[i][1] = 0U;
    beside->piece_count++;
}

/* ---- Straight runs --------------------------------------------------------------------- */

/* A straight track goes on in the other one without a bend. ends has the end of each one. */
static bool goes_on(const CpMeasureStretch *one, const CpMeasureStretch *two,
                    const uint32_t ends[2])
{
    const CpBoardPoint here = one->ends[ends[0]];
    const CpBoardPoint there = two->ends[ends[1]];
    const double same = one->along.x * two->along.x + one->along.y * two->along.y;
    return (bool)(here.x == there.x && here.y == there.y && one->line == two->line
                  && one->layer == two->layer && cp_measure_stretch_parallel(one, two)
                  && (ends[0] != ends[1] ? same > 0.0 : same < 0.0));
}

static void join_ends(CpMeasureBeside *beside, uint32_t one, uint32_t two)
{
    for (uint32_t i = 0U; i < 4U; ++i) {
        const uint32_t ends[2] = {i / 2U, i % 2U};
        if (goes_on(&beside->pieces[one], &beside->pieces[two], ends)) {
            beside->next[one][ends[0]] = two;
            beside->next[two][ends[1]] = one;
        }
    }
}

/* What the straight run touches where it ends in this direction. */
static unsigned run_port(const CpMeasureBeside *beside, uint32_t piece, uint32_t end)
{
    uint32_t at = piece;
    uint32_t out = end;
    for (uint32_t i = 0U; i < beside->piece_count && beside->ports[at][out] == 0U
         && beside->next[at][out] != CP_BOARD_NONE; ++i) {
        const uint32_t next = beside->next[at][out];
        out = beside->next[next][0] == at ? 1U : 0U;
        at = next;
    }
    return beside->ports[at][out];
}

/* Both runs come straight from two pads or from two vias at the same end. An arc is a bend. */
static bool is_start(const CpMeasureBeside *beside, const CpMeasureSpan *span)
{
    const bool turned = (bool)(span->at[1][1] < span->at[1][0]);
    if (beside->pieces[span->pieces[0]].arc) {
        return false;
    }
    for (uint32_t end = 0U; end < 2U; ++end) {
        if ((run_port(beside, span->pieces[0], end)
             & run_port(beside, span->pieces[1], turned ? 1U - end : end)) != 0U) {
            return true;
        }
    }
    return false;
}

/* KiCad takes two straight tracks as parallel if their middle lines do not meet at a point that
 * has whole nanometres in 32 bits: within 2.1 m of the origin of the board. With exact products,
 * parallel lines have a turn of 0. See SEG::Intersect in KiCad 10.0.9. */
static bool lines_meet(const CpMeasureStretch *one, const CpMeasureStretch *two)
{
    const double x1 = (double)one->ends[1].x - (double)one->ends[0].x;
    const double y1 = (double)one->ends[1].y - (double)one->ends[0].y;
    const double x2 = (double)two->ends[1].x - (double)two->ends[0].x;
    const double y2 = (double)two->ends[1].y - (double)two->ends[0].y;
    const double turn = x2 * y1 - x1 * y2;
    const double apart = x1 * ((double)two->ends[0].y - (double)one->ends[0].y)
        - y1 * ((double)two->ends[0].x - (double)one->ends[0].x);
    return (bool)(!one->arc && !two->arc && fabs(turn) > 0.0
                  && fabs((double)two->ends[0].x + apart / turn * x2) <= (double)INT32_MAX
                  && fabs((double)two->ends[0].y + apart / turn * y2) <= (double)INT32_MAX);
}

/* ---- The nearest pieces -------------------------------------------------------------------- */

/* Put a value into the list, in order. */
static void add_cut(CpMeasureBeside *beside, double cut)
{
    uint32_t i = beside->cut_count;
    while (i > 0U && beside->cuts[i - 1U] > cut) {
        beside->cuts[i] = beside->cuts[i - 1U];
        i--;
    }
    beside->cuts[i] = cut;
    beside->cut_count++;
}

/* Two tracks of one line on each other are one trace. */
static bool is_double(const CpMeasureStretch *one, const CpMeasureStretch *two,
                      const CpMeasureFace *face)
{
    const double small = (double)(one->width < two->width ? one->width : two->width) / 4.0;
    return (bool)(one->line == two->line && fabs(face->side[0]) < small
                  && fabs(face->side[1]) < small);
}

/* Another piece that is not parallel can be between the own piece and a third one. */
static void add_slope(CpMeasureBeside *beside, const CpMeasureStretch *own, uint32_t slope)
{
    const CpMeasureStretch *one = &beside->pieces[slope];
    if (own->layer != one->layer || cp_measure_stretch_parallel(own, one)) {
        return;
    }
    const CpMeasurePosition last = cp_measure_stretch_at(one, one->length);
    const double ends[2] = {cp_measure_stretch_sees(own, cp_measure_stretch_at(one, 0.0)).x,
                            cp_measure_stretch_sees(own, last).x};
    if (own->arc || one->arc
        || (fmax(ends[0], ends[1]) > 0.0 && fmin(ends[0], ends[1]) < own->length)) {
        beside->slopes[beside->slope_count] = slope;
        beside->slope_count++;
    }
}

static void find_near(CpMeasureBeside *beside, uint32_t piece)
{
    const CpMeasureStretch *own = &beside->pieces[piece];
    beside->near_count = 0U;
    beside->slope_count = 0U;
    beside->cut_count = 0U;
    for (uint32_t i = 0U; i < beside->piece_count; ++i) {
        CpMeasureNeighbour one = {.piece = i};
        if (i == piece) {
            continue;
        }
        if (!cp_measure_stretch_face(own, &beside->pieces[i], &one.face)) {
            add_slope(beside, own, i);
            continue;
        }
        if (is_double(own, &beside->pieces[i], &one.face)) {
            continue;
        }
        if (beside->near_count >= (uint32_t)CP_MEASURE_BESIDE_FACES) {
            beside->full = true;
            return;
        }
        beside->near[beside->near_count] = one;
        beside->near_count++;
        add_cut(beside, one.face.at[0]);
        add_cut(beside, one.face.at[1]);
    }
}

/* A value of the face at a position of the piece. */
static double between(const CpMeasureFace *face, const double values[2], double at)
{
    const double part = (at - face->at[0]) / (face->at[1] - face->at[0]);
    return values[0] + (values[1] - values[0]) * part;
}

/* The piece is opposite to this part. */
static bool is_opposite(const CpMeasureNeighbour *one, const double part[2])
{
    const double middle = (part[0] + part[1]) / 2.0;
    return (bool)(middle >= one->face.at[0] && middle <= one->face.at[1]);
}

/* The distance of the first piece on this side, above or below, that hides all pieces behind it
 * along the complete part, or HUGE_VAL. Its middle line is outside of the copper of this piece. */
static double nearest_wall(const CpMeasureBeside *beside, uint32_t piece, const double part[2],
                           bool above)
{
    const double copper = (double)beside->pieces[piece].width / 2.0;
    const double sign = above ? 1.0 : -1.0;
    double least = HUGE_VAL;
    for (uint32_t i = 0U; i < beside->near_count; ++i) {
        const CpMeasureNeighbour *one = &beside->near[i];
        if (is_opposite(one, part)) {
            const double first = sign * between(&one->face, one->face.side, part[0]);
            const double last = sign * between(&one->face, one->face.side, part[1]);
            least = fmin(first, last) > copper ? fmin(least, fmax(first, last)) : least;
        }
    }
    return least;
}

/* ---- Spans ------------------------------------------------------------------------------ */

static double gap_at(const CpMeasureBeside *beside, const CpMeasureSpan *span, double side)
{
    const double copper = ((double)beside->pieces[span->pieces[0]].width
                           + (double)beside->pieces[span->pieces[1]].width) / 2.0;
    return fmax(0.0, fabs(side) - copper);
}

/* The span goes on behind the last one with the same two pieces. The spans of one piece of line 0
 * follow each other. */
static bool extend(CpMeasureBeside *beside, const CpMeasureSpan *span)
{
    for (uint32_t i = beside->span_count;
         i > 0U && beside->spans[i - 1U].pieces[0] == span->pieces[0]; --i) {
        CpMeasureSpan *last = &beside->spans[i - 1U];
        if (last->pieces[1] == span->pieces[1]
            && span->at[0][0] - last->at[0][1] < ROUNDED) {
            last->at[0][1] = span->at[0][1];
            last->at[1][1] = span->at[1][1];
            last->gap[1] = span->gap[1];
            last->distance = fmax(last->distance, span->distance);
            return true;
        }
    }
    return false;
}

static void add_span(CpMeasureBeside *beside, uint32_t piece, const CpMeasureNeighbour *other,
                     const double part[2])
{
    if (part[1] - part[0] < 1.0) {
        return;
    }
    const CpMeasureFace *face = &other->face;
    const double sides[2] = {between(face, face->side, part[0]),
                             between(face, face->side, part[1])};
    CpMeasureSpan span = {
        .pieces = {piece, other->piece},
        .at = {{part[0], part[1]},
               {between(face, face->other, part[0]), between(face, face->other, part[1])}},
        .error = face->error,
        .distance = fmax(fabs(sides[0]), fabs(sides[1]))};
    span.gap[0] = gap_at(beside, &span, sides[0]);
    span.gap[1] = gap_at(beside, &span, sides[1]);
    if (extend(beside, &span)) {
        return;
    }
    if (beside->span_count >= (uint32_t)CP_MEASURE_BESIDE_SPANS) {
        beside->full = true;
        return;
    }
    beside->spans[beside->span_count] = span;
    beside->span_count++;
}

/* ---- Pieces between two others ------------------------------------------------------------- */

/* A piece and the one beside it. */
typedef struct {
    const CpMeasureStretch *own;
    const CpMeasureStretch *other;
    const CpMeasureFace *face;
    const double *part;
} Facing;

/* Join the part with the parts in the list that it touches. */
static void add_block(CpMeasureBeside *beside, const double block[2])
{
    double joined[2] = {block[0], block[1]};
    uint32_t kept = 0U;
    for (uint32_t i = 0U; i < beside->block_count; ++i) {
        const double *old = beside->blocks[i];
        if (old[0] > joined[1] + ROUNDED || old[1] < joined[0] - ROUNDED) {
            beside->blocks[kept][0] = old[0];
            beside->blocks[kept][1] = old[1];
            kept++;
        } else {
            joined[0] = fmin(joined[0], old[0]);
            joined[1] = fmax(joined[1], old[1]);
        }
    }
    if (kept >= (uint32_t)CP_MEASURE_BESIDE_FACES) {
        beside->full = true;
        return;
    }
    uint32_t at = kept;
    while (at > 0U && beside->blocks[at - 1U][0] > joined[0]) {
        beside->blocks[at][0] = beside->blocks[at - 1U][0];
        beside->blocks[at][1] = beside->blocks[at - 1U][1];
        at--;
    }
    beside->blocks[at][0] = joined[0];
    beside->blocks[at][1] = joined[1];
    beside->block_count = kept + 1U;
}

/* Keep the part where a value is above 0. It grows evenly from values[0] to values[1]. */
static void keep_above(double part[2], const double values[2])
{
    const uint32_t under = values[0] <= 0.0 ? 0U : 1U;
    if (values[0] <= 0.0 && values[1] <= 0.0) {
        part[0] = part[1];
    } else if (values[under] <= 0.0) {
        part[under] = part[0] + (part[1] - part[0]) * values[0] / (values[0] - values[1]);
    }
}

/* Add the part where the line between two points is between the two pieces. ends has the points as
 * the first piece sees them. */
static void block_line(CpMeasureBeside *beside, const Facing *facing,
                       const CpMeasurePosition ends[2])
{
    const uint32_t first = ends[0].x < ends[1].x ? 0U : 1U;
    const CpMeasurePosition from = ends[first];
    const CpMeasurePosition to = ends[1U - first];
    double block[2] = {fmax(from.x, facing->part[0]), fmin(to.x, facing->part[1])};
    if (block[1] - block[0] < 1.0) {
        return;
    }
    const double slope = (to.y - from.y) / (to.x - from.x);
    const double middle = (facing->part[0] + facing->part[1]) / 2.0;
    const double above = between(facing->face, facing->face->side, middle) >= 0.0 ? 1.0 : -1.0;
    double values[2];
    for (uint32_t i = 0U; i < 2U; ++i) {
        values[i] = above * (from.y + (block[i] - from.x) * slope)
                    - (double)facing->own->width / 2.0;
    }
    keep_above(block, values);
    for (uint32_t i = 0U; i < 2U; ++i) {
        values[i] = above * (between(facing->face, facing->face->side, block[i]) - from.y
                             - (block[i] - from.x) * slope)
                    - (double)facing->other->width / 2.0;
    }
    keep_above(block, values);
    if (block[1] - block[0] >= 1.0) {
        add_block(beside, block);
    }
}

/* Add the parts where this piece is between the two others. If there is an arc, the piece counts as
 * some straight lines. */
static void block_piece(CpMeasureBeside *beside, const Facing *facing, const CpMeasureStretch *one)
{
    const uint32_t steps = facing->own->arc || one->arc ? 16U : 1U;
    CpMeasurePosition ends[2];
    ends[1] = cp_measure_stretch_sees(facing->own, cp_measure_stretch_at(one, 0.0));
    for (uint32_t i = 1U; i <= steps; ++i) {
        const double at = one->length * (double)i / (double)steps;
        ends[0] = ends[1];
        ends[1] = cp_measure_stretch_sees(facing->own, cp_measure_stretch_at(one, at));
        /* Behind a full circle, the position starts again. */
        if (!facing->own->arc || fabs(ends[1].x - ends[0].x) < facing->own->radius) {
            block_line(beside, facing, ends);
        }
    }
}

/* Add the parts where a parallel piece is between the two. */
static void block_near(CpMeasureBeside *beside, const Facing *facing, uint32_t other)
{
    for (uint32_t i = 0U; i < beside->near_count && !beside->full; ++i) {
        const CpMeasureNeighbour *one = &beside->near[i];
        if (one->piece != other && is_opposite(one, facing->part)) {
            const CpMeasurePosition ends[2] = {{one->face.at[0], one->face.side[0]},
                                               {one->face.at[1], one->face.side[1]}};
            block_line(beside, facing, ends);
        }
    }
}

/* Add the parts that have no other piece between the two. */
static void add_free(CpMeasureBeside *beside, uint32_t piece, const CpMeasureNeighbour *other,
                     const double part[2])
{
    const Facing facing = {&beside->pieces[piece], &beside->pieces[other->piece], &other->face,
                           part};
    double free[2] = {part[0], part[1]};
    beside->block_count = 0U;
    block_near(beside, &facing, other->piece);
    for (uint32_t i = 0U; i < beside->slope_count && !beside->full; ++i) {
        block_piece(beside, &facing, &beside->pieces[beside->slopes[i]]);
    }
    const uint32_t count = beside->block_count;
    for (uint32_t i = 0U; i < count; ++i) {
        free[1] = beside->blocks[i][0];
        add_span(beside, piece, other, free);
        free[0] = beside->blocks[i][1];
    }
    free[1] = part[1];
    add_span(beside, piece, other, free);
}

/* All pieces of the other line that no third piece hides are beside this one. The other line can
 * have more than one track there: tracks that overlap, or a track on each side. */
static void add_side(CpMeasureBeside *beside, uint32_t piece, const double part[2], bool above)
{
    const double wall = nearest_wall(beside, piece, part, above);
    for (uint32_t i = 0U; i < beside->near_count && !beside->full; ++i) {
        const CpMeasureNeighbour *other = &beside->near[i];
        const CpMeasureStretch *one = &beside->pieces[other->piece];
        const double sides[2] = {between(&other->face, other->face.side, part[0]),
                                 between(&other->face, other->face.side, part[1])};
        const double copper = (double)one->width / 2.0;
        if (one->line == 1U && is_opposite(other, part) && (sides[0] + sides[1] >= 0.0) == above
            && fmin(fabs(sides[0]), fabs(sides[1])) - copper <= wall) {
            add_free(beside, piece, other, part);
        }
    }
}

/* Between two cuts, the pieces opposite to this one are always the same. */
static void add_spans(CpMeasureBeside *beside, uint32_t piece)
{
    for (uint32_t i = 0U; i + 1U < beside->cut_count; ++i) {
        const double part[2] = {beside->cuts[i], beside->cuts[i + 1U]};
        if (part[1] - part[0] >= 1.0) {
            add_side(beside, piece, part, true);
            add_side(beside, piece, part, false);
        }
    }
}

/* ---- Groups ----------------------------------------------------------------------------- */

static uint32_t net_of(const CpMeasureBeside *beside, const CpMeasureSpan *span, uint32_t line)
{
    return beside->pieces[span->pieces[line]].net;
}

/* One end of the first span is near an end of the second one on this line. */
static bool touches(const CpMeasureBeside *beside, const CpMeasureSpan *const spans[2],
                    uint32_t line)
{
    const double most = fmin(spans[0]->distance, spans[1]->distance) / 2.0;
    for (uint32_t i = 0U; i < 4U; ++i) {
        const CpMeasurePosition one = cp_measure_stretch_at(
            &beside->pieces[spans[0]->pieces[line]], spans[0]->at[line][i / 2U]);
        const CpMeasurePosition two = cp_measure_stretch_at(
            &beside->pieces[spans[1]->pieces[line]], spans[1]->at[line][i % 2U]);
        if (cp_measure_position_distance(one, two) <= most) {
            return true;
        }
    }
    return false;
}

/* The length of the part of one piece that is in both spans: a track of one line has two tracks of
 * the other line beside it. */
static double shared_length(const CpMeasureSpan *const spans[2])
{
    double most = 0.0;
    for (uint32_t line = 0U; line < 2U; ++line) {
        const double *one = spans[0]->at[line];
        const double *two = spans[1]->at[line];
        if (spans[0]->pieces[line] == spans[1]->pieces[line]) {
            most = fmax(most, fmin(fmax(one[0], one[1]), fmax(two[0], two[1]))
                                  - fmax(fmin(one[0], one[1]), fmin(two[0], two[1])));
        }
    }
    return most > ROUNDED ? most : 0.0;
}

static bool is_group(const CpMeasureBeside *beside, const CpMeasureSpan *const spans[2],
                     double shared)
{
    const double large = fmax(spans[0]->distance, spans[1]->distance);
    const double small = fmin(spans[0]->distance, spans[1]->distance);
    return (bool)(spans[0]->starts == spans[1]->starts
                  && net_of(beside, spans[0], 0U) == net_of(beside, spans[1], 0U)
                  && net_of(beside, spans[0], 1U) == net_of(beside, spans[1], 1U)
                  && beside->pieces[spans[0]->pieces[0]].layer
                         == beside->pieces[spans[1]->pieces[0]].layer
                  && large - small <= SAME_DISTANCE * large
                  && (shared > 0.0 || touches(beside, spans, 0U) || touches(beside, spans, 1U)));
}

/* The first span of the group. */
static uint32_t group_of(const CpMeasureBeside *beside, uint32_t span)
{
    uint32_t at = span;
    for (uint32_t i = 0U; i < beside->span_count && beside->spans[at].group != at; ++i) {
        at = beside->spans[at].group;
    }
    return at;
}

/* Join the span to the groups of the spans before it. The part that it has together with one of
 * them counts only one time for the length of the group. */
static void join_groups(CpMeasureBeside *beside, uint32_t span)
{
    for (uint32_t i = 0U; i < span; ++i) {
        const CpMeasureSpan *const spans[2] = {&beside->spans[i], &beside->spans[span]};
        const double shared = shared_length(spans);
        if (is_group(beside, spans, shared)) {
            const uint32_t one = group_of(beside, i);
            const uint32_t two = group_of(beside, span);
            beside->spans[one > two ? one : two].group = one > two ? two : one;
            beside->spans[span].shared = fmax(beside->spans[span].shared, shared);
        }
    }
}

static void find_groups(CpMeasureBeside *beside)
{
    for (uint32_t i = 0U; i < beside->span_count; ++i) {
        beside->spans[i].group = i;
        beside->spans[i].shared = 0.0;
        beside->totals[i] = 0.0;
        beside->widest[i] = 0.0;
        join_groups(beside, i);
    }
    for (uint32_t i = 0U; i < beside->span_count; ++i) {
        CpMeasureSpan *span = &beside->spans[i];
        const uint32_t group = group_of(beside, i);
        span->group = group;
        const double length = fmax(span->at[0][1] - span->at[0][0],
                                   fabs(span->at[1][1] - span->at[1][0]));
        beside->totals[group] += fmax(0.0, length - span->shared);
        beside->widest[group] = fmax(beside->widest[group], span->distance);
    }
}

/* The net of the other line with the longest part beside this net, or CP_BOARD_NONE. */
static uint32_t partner_of(const CpMeasureBeside *beside, uint32_t line, uint32_t net)
{
    uint32_t partner = CP_BOARD_NONE;
    double most = 0.0;
    for (uint32_t i = 0U; i < beside->span_count; ++i) {
        const CpMeasureSpan *span = &beside->spans[i];
        const double length = beside->totals[span->group];
        if (net_of(beside, span, line) == net && length > most) {
            most = length;
            partner = net_of(beside, span, 1U - line);
        }
    }
    return partner;
}

bool cp_measure_beside_only_starts(const CpMeasureBeside *beside, const uint32_t nets[2])
{
    for (uint32_t i = 0U; i < beside->span_count; ++i) {
        const CpMeasureSpan *span = &beside->spans[i];
        if (span->counts && !span->starts && net_of(beside, span, 0U) == nets[0]
            && net_of(beside, span, 1U) == nets[1]) {
            return false;
        }
    }
    return (bool)(partner_of(beside, 0U, nets[0]) == nets[1]
                  || partner_of(beside, 1U, nets[1]) == nets[0]);
}

/* A group that is shorter than its distance does not count, and a part from two pads or two vias
 * only if its nets have no other part. */
static void choose(CpMeasureBeside *beside)
{
    for (uint32_t i = 0U; i < beside->span_count; ++i) {
        CpMeasureSpan *span = &beside->spans[i];
        span->counts = (bool)(beside->totals[span->group] + ROUNDED
                              >= beside->widest[span->group]);
    }
    for (uint32_t i = 0U; i < beside->span_count; ++i) {
        CpMeasureSpan *span = &beside->spans[i];
        const uint32_t nets[2] = {net_of(beside, span, 0U), net_of(beside, span, 1U)};
        span->counts = (bool)(span->counts
                              && (!span->starts || cp_measure_beside_only_starts(beside, nets)));
    }
}

void cp_measure_beside_find(CpMeasureBeside *beside, bool starts)
{
    beside->span_count = 0U;
    for (uint32_t i = 0U; i < beside->piece_count; ++i) {
        for (uint32_t k = 0U; starts && k < i; ++k) {
            join_ends(beside, i, k);
        }
    }
    for (uint32_t i = 0U; i < beside->piece_count && !beside->full; ++i) {
        if (beside->pieces[i].line == 0U) {
            find_near(beside, i);
            add_spans(beside, i);
        }
    }
    for (uint32_t i = 0U; i < beside->span_count; ++i) {
        CpMeasureSpan *span = &beside->spans[i];
        span->starts = (bool)(starts && is_start(beside, span));
        span->turned = (bool)(starts && lines_meet(&beside->pieces[span->pieces[0]],
                                                   &beside->pieces[span->pieces[1]]));
    }
    find_groups(beside);
    choose(beside);
}

/* ---- Results ----------------------------------------------------------------------------- */

/* Cut the span where its gap is most. The gap grows evenly along the span. */
static void shorten(CpMeasureSpan *span, double most)
{
    const uint32_t wide = span->gap[0] > span->gap[1] ? 0U : 1U;
    const uint32_t near = 1U - wide;
    const double part = (most - span->gap[near]) / (span->gap[wide] - span->gap[near]);
    for (uint32_t i = 0U; i < 2U; ++i) {
        span->at[i][wide] = span->at[i][near] + (span->at[i][wide] - span->at[i][near]) * part;
    }
    span->gap[wide] = most;
}

void cp_measure_beside_limit(CpMeasureBeside *beside, int32_t times)
{
    for (uint32_t i = 0U; i < beside->span_count; ++i) {
        CpMeasureSpan *span = &beside->spans[i];
        const double widths[2] = {(double)beside->pieces[span->pieces[0]].width,
                                  (double)beside->pieces[span->pieces[1]].width};
        const double most = (double)times * fmax(widths[0], widths[1]) + ROUNDED;
        if (fmin(span->gap[0], span->gap[1]) > most) {
            span->counts = false;
        } else if (fmax(span->gap[0], span->gap[1]) > most) {
            shorten(span, most);
        }
    }
}

/* The next part of a piece that a span covers, behind the position part[0]. part gets the
 * start and the end of it, or two times the length of the piece. */
static void next_covered(const CpMeasureBeside *beside, uint32_t piece, double part[2])
{
    const uint32_t line = beside->pieces[piece].line;
    const double at = part[0];
    part[0] = beside->pieces[piece].length;
    part[1] = beside->pieces[piece].length;
    for (uint32_t i = 0U; i < beside->span_count; ++i) {
        const CpMeasureSpan *span = &beside->spans[i];
        const double low = fmin(span->at[line][0], span->at[line][1]);
        const double high = fmax(span->at[line][0], span->at[line][1]);
        if (span->counts && !span->turned && span->pieces[line] == piece && high > at
            && low < part[0]) {
            part[0] = low;
            part[1] = high;
        }
    }
}

/* Go along the piece from its start, always to the next span. A span can cover a part of
 * another one if the other line is on both sides. */
static void measure_open(CpMeasureBeside *beside, uint32_t piece)
{
    const double length = beside->pieces[piece].length;
    double at = 0.0;
    double longest = 0.0;
    beside->open[piece] = 0.0;
    beside->middle[piece] = length / 2.0;
    for (uint32_t i = 0U; i <= beside->span_count && at < length; ++i) {
        double part[2] = {at, 0.0};
        next_covered(beside, piece, part);
        beside->open[piece] += fmax(0.0, part[0] - at);
        if (part[0] - at > longest) {
            longest = part[0] - at;
            beside->middle[piece] = (part[0] + at) / 2.0;
        }
        at = part[1];
    }
}

double cp_measure_beside_open(CpMeasureBeside *beside, uint32_t line)
{
    double sum = 0.0;
    for (uint32_t i = 0U; i < beside->piece_count; ++i) {
        if (beside->pieces[i].line == line) {
            measure_open(beside, i);
            sum += beside->open[i];
        }
    }
    return sum;
}

/* The length of an arc that this straight track of the other line is beside. The track goes almost in
 * the direction of the arc, and the copper is not farther than some widths. */
static double beside_arc(const CpMeasureStretch *arc, const CpMeasureStretch *track)
{
    const double copper = (double)(arc->width > track->width ? arc->width : track->width);
    const CpMeasurePosition one = cp_measure_stretch_sees(arc, cp_measure_stretch_at(track, 0.0));
    const CpMeasurePosition two =
        cp_measure_stretch_sees(arc, cp_measure_stretch_at(track, track->length));
    const double from = fmax(0.0, fmin(one.x, two.x));
    const double to = fmin(arc->length, fmax(one.x, two.x));
    /* Behind a half circle, the two positions are not on one side. */
    if (fabs(one.x - two.x) > 2.0 * arc->radius || fmin(fabs(one.y), fabs(two.y)) > FAR * copper
        || fabs(one.y - two.y) > ALONG * track->length) {
        return 0.0;
    }
    return fmax(0.0, to - from);
}

double cp_measure_beside_mixed(CpMeasureBeside *beside)
{
    double sum = 0.0;
    for (uint32_t i = 0U; i < beside->piece_count; ++i) {
        const CpMeasureStretch *arc = &beside->pieces[i];
        double length = 0.0;
        for (uint32_t k = 0U; arc->arc && k < beside->piece_count; ++k) {
            const CpMeasureStretch *track = &beside->pieces[k];
            length += !track->arc && track->line != arc->line && track->layer == arc->layer
                ? beside_arc(arc, track) : 0.0;
        }
        if (length > 0.0) {
            measure_open(beside, i);
            sum += fmin(length, beside->open[i]);
        }
    }
    return sum;
}
