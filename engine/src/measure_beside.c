#include "measure_beside.h"
#include <math.h>

/* Two distances are the same for a group if they differ by less than this part. */
static const double SAME_DISTANCE = 0.1;
/* The points of a board are whole nanometres. */
static const double ROUNDED = 2.0;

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

static void find_near(CpMeasureBeside *beside, uint32_t piece)
{
    const CpMeasureStretch *own = &beside->pieces[piece];
    beside->near_count = 0U;
    beside->cut_count = 0U;
    for (uint32_t i = 0U; i < beside->piece_count; ++i) {
        CpMeasureNeighbour one = {.piece = i};
        if (i == piece || !cp_measure_stretch_face(own, &beside->pieces[i], &one.face)
            || is_double(own, &beside->pieces[i], &one.face)) {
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

/* The nearest piece at this position on one side, or NULL. */
static const CpMeasureNeighbour *nearest(const CpMeasureBeside *beside, double at, bool above)
{
    const CpMeasureNeighbour *best = NULL;
    double least = 0.0;
    for (uint32_t i = 0U; i < beside->near_count; ++i) {
        const CpMeasureNeighbour *one = &beside->near[i];
        const double side = between(&one->face, one->face.side, at);
        if (at >= one->face.at[0] && at <= one->face.at[1] && (side >= 0.0) == above
            && (best == NULL || fabs(side) < least)) {
            best = one;
            least = fabs(side);
        }
    }
    return best;
}

/* ---- Spans ------------------------------------------------------------------------------ */

static double gap_at(const CpMeasureBeside *beside, const CpMeasureSpan *span, double side)
{
    const double copper = ((double)beside->pieces[span->pieces[0]].width
                           + (double)beside->pieces[span->pieces[1]].width) / 2.0;
    return fmax(0.0, fabs(side) - copper);
}

/* The span goes on behind the last one with the same two pieces. */
static bool extend(CpMeasureBeside *beside, const CpMeasureSpan *span)
{
    for (uint32_t i = beside->span_count; i > 0U && i + 2U > beside->span_count; --i) {
        CpMeasureSpan *last = &beside->spans[i - 1U];
        if (last->pieces[0] == span->pieces[0] && last->pieces[1] == span->pieces[1]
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

/* If the nearest piece on this side is on the other line, the two are beside each other. */
static void add_side(CpMeasureBeside *beside, uint32_t piece, const double part[2], bool above)
{
    const CpMeasureNeighbour *other = nearest(beside, (part[0] + part[1]) / 2.0, above);
    if (other != NULL && beside->pieces[other->piece].line == 1U) {
        add_span(beside, piece, other, part);
    }
}

/* Between two cuts, the nearest piece on each side is always the same one. */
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

static bool is_group(const CpMeasureBeside *beside, uint32_t one, uint32_t two)
{
    const CpMeasureSpan *const spans[2] = {&beside->spans[one], &beside->spans[two]};
    const double large = fmax(spans[0]->distance, spans[1]->distance);
    const double small = fmin(spans[0]->distance, spans[1]->distance);
    return (bool)(spans[0]->starts == spans[1]->starts
                  && beside->pieces[spans[0]->pieces[0]].layer
                         == beside->pieces[spans[1]->pieces[0]].layer
                  && large - small <= SAME_DISTANCE * large
                  && (touches(beside, spans, 0U) || touches(beside, spans, 1U)));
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

/* Join the span to the groups of the spans before it. */
static void join_groups(CpMeasureBeside *beside, uint32_t span)
{
    for (uint32_t i = 0U; i < span; ++i) {
        if (is_group(beside, i, span)) {
            const uint32_t one = group_of(beside, i);
            const uint32_t two = group_of(beside, span);
            beside->spans[one > two ? one : two].group = one > two ? two : one;
        }
    }
}

static void find_groups(CpMeasureBeside *beside)
{
    for (uint32_t i = 0U; i < beside->span_count; ++i) {
        beside->spans[i].group = i;
        beside->totals[i] = 0.0;
        beside->widest[i] = 0.0;
        join_groups(beside, i);
    }
    for (uint32_t i = 0U; i < beside->span_count; ++i) {
        const CpMeasureSpan *span = &beside->spans[i];
        const uint32_t group = group_of(beside, i);
        beside->totals[group] += fmax(span->at[0][1] - span->at[0][0],
                                      fabs(span->at[1][1] - span->at[1][0]));
        beside->widest[group] = fmax(beside->widest[group], span->distance);
    }
}

/* The parts from two pads or two vias only count if there are no others. */
static void choose(CpMeasureBeside *beside)
{
    bool others = false;
    for (uint32_t i = 0U; i < beside->span_count; ++i) {
        CpMeasureSpan *span = &beside->spans[i];
        const uint32_t group = group_of(beside, i);
        span->counts = (bool)(beside->totals[group] + ROUNDED >= beside->widest[group]);
        others = (bool)(others || (span->counts && !span->starts));
    }
    for (uint32_t i = 0U; i < beside->span_count; ++i) {
        CpMeasureSpan *span = &beside->spans[i];
        span->counts = (bool)(span->counts && !(others && span->starts));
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
        beside->spans[i].starts = (bool)(starts && is_start(beside, &beside->spans[i]));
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
        if (span->counts && span->pieces[line] == piece && high > at && low < part[0]) {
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
