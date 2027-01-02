#include <math.h>
#include "measure_pair.h"

/* The parts of a pair that are near the other line, but without a parallel part beside them: two arcs
 * with different middles, an arc and short straight tracks, or two tracks with an angle. There the gap
 * has no definition, so the rules cannot compare it. But the real distance can be measured at many
 * points. If it is not the gap of the parallel parts, the answer is incomplete.
 *
 * A bend always has such a part, because the outer line is longer, and so has the place where the two
 * lines go to their pads. So a part that is not much longer than the distance of the two lines does not
 * count. */

enum {
    /* The points of a line are this part of the distance apart. */
    POINTS = 20
};

/* A line is near the other one up to this number of times the usual distance of the two lines. */
static const double NEAR = 2.5;
/* A part between two parallel parts is the effect of a bend up to this number of times the usual
 * distance. At a bend of 90 degrees, it is 2 times the distance. */
static const double BEND = 2.5;
/* A part where the two lines go away from each other can be longer. This is a direction of the two lines
 * that differs by at least 11 degrees. */
static const double LEAVE = 8.0;
/* The real gap can differ from the gap of the parallel parts by this part of it. */
static const double SAME = 0.02;
static const double ROUNDED = 2.0;

/* The parallel parts of the pair: their smallest and largest gap, and the distance of the middle lines
 * of the longest one. */
typedef struct {
    double low;
    double high;
    double distance;
    double step;
} Usual;

static Usual find_usual(const CpMeasureBeside *beside)
{
    Usual usual = {HUGE_VAL, 0.0, 0.0, 0.0};
    double longest = 0.0;
    for (uint32_t i = 0U; i < beside->span_count; ++i) {
        const CpMeasureSpan *span = &beside->spans[i];
        if (span->counts) {
            usual.low = fmin(usual.low, fmin(span->gap[0], span->gap[1]));
            usual.high = fmax(usual.high, fmax(span->gap[0], span->gap[1]));
            usual.distance = beside->totals[span->group] > longest ? span->distance
                                                                   : usual.distance;
            longest = fmax(longest, beside->totals[span->group]);
        }
    }
    usual.step = fmax(1000.0, usual.distance / (double)POINTS);
    return usual;
}

/* The next part of the piece behind the position part[0] that has a gap. A part from two pads or two
 * vias also has one, although it does not count. */
static void next_known(const CpMeasureBeside *beside, uint32_t piece, double part[2])
{
    const uint32_t line = beside->pieces[piece].line;
    const double at = part[0];
    part[0] = beside->pieces[piece].length;
    part[1] = beside->pieces[piece].length;
    for (uint32_t i = 0U; i < beside->span_count; ++i) {
        const CpMeasureSpan *span = &beside->spans[i];
        const double low = fmin(span->at[line][0], span->at[line][1]);
        const double high = fmax(span->at[line][0], span->at[line][1]);
        if ((span->counts || span->starts) && span->pieces[line] == piece && high > at
            && low < part[0]) {
            part[0] = fmax(low, at);
            part[1] = high;
        }
    }
}

/* The smallest gap from a point of the piece to the other line, or HUGE_VAL if the other line is not
 * near. */
static double gap_at(const CpMeasureBeside *beside, const CpMeasureStretch *own, double at,
                     const Usual *usual)
{
    const CpMeasurePosition here = cp_measure_stretch_at(own, at);
    double gap = HUGE_VAL;
    for (uint32_t i = 0U; i < beside->piece_count; ++i) {
        const CpMeasureStretch *other = &beside->pieces[i];
        if (other->line == own->line || other->layer != own->layer) {
            continue;
        }
        const double apart = cp_measure_position_distance(
            here, cp_measure_stretch_at(other, cp_measure_stretch_nearest(other, here)));
        if (apart < NEAR * usual->distance) {
            gap = fmin(gap, apart - ((double)own->width + (double)other->width) / 2.0);
        }
    }
    return gap;
}

/* Add a point to the last run, or to a new one. */
static void add_point(CpMeasureBeside *beside, uint32_t piece, const double part[2], double gap)
{
    CpMeasureApart *last = beside->run_count > 0U ? &beside->runs[beside->run_count - 1U] : NULL;
    if (last != NULL && last->piece == piece && part[0] - last->at[1] < 1.0) {
        last->at[1] = part[1];
        last->low = fmin(last->low, gap);
        last->high = fmax(last->high, gap);
        return;
    }
    if (beside->run_count >= (uint32_t)CP_MEASURE_BESIDE_PIECES) {
        beside->full = true;
        return;
    }
    const CpMeasureApart run = {.piece = piece, .at = {part[0], part[1]}, .low = gap,
                                .high = gap, .group = beside->run_count};
    beside->runs[beside->run_count] = run;
    beside->run_count++;
}

/* Find the runs between two positions of a piece. */
static void add_points(CpMeasureBeside *beside, uint32_t piece, const double part[2],
                       const Usual *usual)
{
    const double length = part[1] - part[0];
    const uint32_t count = (uint32_t)ceil(length / usual->step);
    for (uint32_t i = 0U; i < count && !beside->full; ++i) {
        const double small[2] = {part[0] + length * (double)i / (double)count,
                                 part[0] + length * (double)(i + 1U) / (double)count};
        const double gap = gap_at(beside, &beside->pieces[piece], (small[0] + small[1]) / 2.0,
                                  usual);
        if (gap < HUGE_VAL) {
            add_point(beside, piece, small, gap);
        }
    }
}

static void add_runs(CpMeasureBeside *beside, uint32_t piece, const Usual *usual)
{
    const double length = beside->pieces[piece].length;
    double at = 0.0;
    for (uint32_t i = 0U; i <= beside->span_count && at < length; ++i) {
        double part[2] = {at, 0.0};
        next_known(beside, piece, part);
        const double open[2] = {at, part[0]};
        if (open[1] - open[0] > ROUNDED) {
            add_points(beside, piece, open, usual);
        }
        at = part[1];
    }
}

/* The first run of the group. */
static uint32_t group_of(const CpMeasureBeside *beside, uint32_t run)
{
    uint32_t at = run;
    for (uint32_t i = 0U; i < beside->run_count && beside->runs[at].group != at; ++i) {
        at = beside->runs[at].group;
    }
    return at;
}

static CpMeasurePosition end_of(const CpMeasureBeside *beside, const CpMeasureApart *run,
                                uint32_t end)
{
    return cp_measure_stretch_at(&beside->pieces[run->piece], run->at[end]);
}

/* One run goes on in the other one. */
static bool is_joined(const CpMeasureBeside *beside, CpMeasureApart *one, CpMeasureApart *two)
{
    const CpMeasureStretch *pieces[2] = {&beside->pieces[one->piece], &beside->pieces[two->piece]};
    bool found = false;
    for (uint32_t i = 0U; pieces[0]->line == pieces[1]->line
         && pieces[0]->layer == pieces[1]->layer && i < 4U; ++i) {
        if (cp_measure_position_distance(end_of(beside, one, i / 2U), end_of(beside, two, i % 2U))
            <= ROUNDED) {
            one->closed[i / 2U] = true;
            two->closed[i % 2U] = true;
            found = true;
        }
    }
    return found;
}

/* A parallel part that counts goes on at the end of the run. */
static void close_ends(const CpMeasureBeside *beside, CpMeasureApart *run)
{
    const uint32_t line = beside->pieces[run->piece].line;
    for (uint32_t i = 0U; i < 4U * beside->span_count; ++i) {
        const CpMeasureSpan *span = &beside->spans[i / 4U];
        const CpMeasurePosition end = cp_measure_stretch_at(&beside->pieces[span->pieces[line]],
                                                            span->at[line][i % 2U]);
        const uint32_t own = (i / 2U) % 2U;
        if (span->counts
            && cp_measure_position_distance(end, end_of(beside, run, own)) <= ROUNDED) {
            run->closed[own] = true;
        }
    }
}

/* Join the run with the runs before it. */
static void join_run(CpMeasureBeside *beside, uint32_t run)
{
    close_ends(beside, &beside->runs[run]);
    for (uint32_t i = 0U; i < run; ++i) {
        if (is_joined(beside, &beside->runs[run], &beside->runs[i])) {
            const uint32_t one = group_of(beside, run);
            const uint32_t two = group_of(beside, i);
            beside->runs[one > two ? one : two].group = one > two ? two : one;
        }
    }
}

/* Runs that follow each other are one part. Its length is in the first run. */
static void join_runs(CpMeasureBeside *beside)
{
    for (uint32_t i = 0U; i < beside->run_count; ++i) {
        join_run(beside, i);
    }
    for (uint32_t i = 0U; i < beside->run_count; ++i) {
        CpMeasureApart *first = &beside->runs[group_of(beside, i)];
        first->length += beside->runs[i].at[1] - beside->runs[i].at[0];
        first->leaves = (bool)(first->leaves || !beside->runs[i].closed[0]
                               || !beside->runs[i].closed[1]);
        first->low = fmin(first->low, beside->runs[i].low);
        first->high = fmax(first->high, beside->runs[i].high);
    }
}

/* The gap between two points can differ from that of the points by this value. */
static double error_of(const Usual *usual)
{
    return usual->step / 2.0;
}

/* The gap of the run is outside of the gaps of the parallel parts by this value. */
static double outside_of(const CpMeasureApart *run, const Usual *usual)
{
    return fmax(0.0, fmax(usual->low - run->low, run->high - usual->high));
}

static void say_run(CpMeasure *m, const CpMeasureApart *run)
{
    const CpMeasureStretch *piece = &m->beside.pieces[run->piece];
    const CpMeasurePosition middle = cp_measure_stretch_at(piece, (run->at[0] + run->at[1]) / 2.0);
    const CpMeasurePlace place = {cp_measure_position_point(middle), piece->layer, piece->ref,
                                  {CP_BOARD_KIND_NONE, 0U}};
    cp_measure_skipped(m, 1U);
    cp_measure_place(m, &place);
    cp_measure_say(m, "Beside the other line, one line is not parallel to it for ");
    cp_measure_say_mm(m, (int64_t)floor(run->length + 0.5));
    cp_measure_say(m, ". The gap there is ");
    cp_measure_say_mm(m, (int64_t)floor(run->low + 0.5));
    cp_measure_say(m, " to ");
    cp_measure_say_mm(m, (int64_t)floor(run->high + 0.5));
    cp_measure_say(m, ", which is not the gap of the parallel parts, so the check does not know if "
                      "it is permitted.");
}

double cp_measure_lines_apart(CpMeasure *m)
{
    CpMeasureBeside *beside = &m->beside;
    const Usual usual = find_usual(beside);
    const CpMeasureApart *worst = NULL;
    double error = 0.0;
    beside->run_count = 0U;
    for (uint32_t i = 0U; usual.distance > 0.0 && i < beside->piece_count; ++i) {
        add_runs(beside, i, &usual);
    }
    if (beside->full) {
        cp_measure_step(m, CP_MEASURE_STEP_PAIR, false);
        cp_measure_give_up(m, "The pair has too many traces for this check.");
        return 0.0;
    }
    join_runs(beside);
    for (uint32_t i = 0U; i < beside->run_count; ++i) {
        const CpMeasureApart *run = &beside->runs[i];
        const double outside = outside_of(run, &usual);
        if (run->group != i || run->length <= (run->leaves ? LEAVE : BEND) * usual.distance) {
            continue;
        }
        if (outside > SAME * usual.high) {
            worst = worst == NULL || outside > outside_of(worst, &usual) ? run : worst;
        } else {
            error = fmax(error, outside + error_of(&usual));
        }
    }
    if (worst != NULL) {
        say_run(m, worst);
    }
    cp_measure_step(m, CP_MEASURE_STEP_PAIR, (bool)(worst == NULL));
    return error;
}
