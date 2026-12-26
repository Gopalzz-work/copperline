#include "measure_return.h"
#include <math.h>
#include "geom_math.h"
#include "measure_pair.h"

/* The places of the cross-sections along the traces.
 *
 * There is a section for each 0.5 mm, and one at least for each track. Its place in this part changes
 * from part to part, because holes or copper at equal distances could always be between places that
 * have equal distances too. The golden ratio gives places that are nowhere far apart. A part of the trace in its
 * own pad or via has none. For a pair, a section is only where CP_OBL_PAIR_GAP measures the gap:
 * see measure_beside.c. */

enum {
    STEP = 500000,
    SMALL = 1000
};

static const double golden = 0.6180339887498949;

/* ---- The other trace of a pair ------------------------------------------------------------ */

/* A position on a piece of CpMeasure.beside. */
typedef struct {
    uint32_t piece; /* Or CP_BOARD_NONE. */
    double position;
} Place;

/* A part of the pair at one place of its first trace. */
typedef struct {
    const CpMeasureSpan *span; /* Or NULL. */
    double gap;
    CpMeasurePosition other; /* The middle of the second trace. */
} Partner;

/* What the span has at a position of one of its lines. span is NULL if it does not go there. */
static Partner partner_at(const CpMeasureBeside *beside, const CpMeasureSpan *span, uint32_t line,
                          double position)
{
    const double length = span->at[line][1] - span->at[line][0];
    const double part = fabs(length) >= 1.0 ? (position - span->at[line][0]) / length : -1.0;
    Partner partner = {NULL, HUGE_VAL, {0.0, 0.0}};
    if (part >= 0.0 && part <= 1.0) {
        const uint32_t second = 1U - line;
        partner.span = span;
        partner.gap = span->gap[0] + (span->gap[1] - span->gap[0]) * part;
        partner.other = cp_measure_stretch_at(
            &beside->pieces[span->pieces[second]],
            span->at[second][0] + (span->at[second][1] - span->at[second][0]) * part);
    }
    return partner;
}

/* The nearer partner. Between two that are equally near, the position decides, and then the width,
 * so that the order of the tracks has no effect. */
static bool is_nearer(const CpMeasureBeside *beside, const Partner *one, const Partner *two,
                      uint32_t line)
{
    if (two->span == NULL || one->gap < two->gap || one->gap > two->gap) {
        return (bool)(one->span != NULL && one->gap < two->gap);
    }
    const double x = one->other.x - two->other.x;
    const double y = one->other.y - two->other.y;
    const int32_t widths[2] = {beside->pieces[one->span->pieces[line]].width,
                               beside->pieces[two->span->pieces[line]].width};
    return (bool)(x < 0.0 || (!(x > 0.0) && (y < 0.0 || (!(y > 0.0) && widths[0] > widths[1]))));
}

/* The nearest trace of the other line beside this place. */
static Partner find_partner(const CpMeasureBeside *beside, Place place)
{
    const uint32_t line = beside->pieces[place.piece].line;
    Partner best = {NULL, HUGE_VAL, {0.0, 0.0}};
    for (uint32_t i = 0U; i < beside->span_count; ++i) {
        const CpMeasureSpan *span = &beside->spans[i];
        if (span->counts && span->pieces[line] == place.piece) {
            const Partner next = partner_at(beside, span, line, place.position);
            best = is_nearer(beside, &next, &best, 1U - line) ? next : best;
        }
    }
    return best;
}

/* Move the section to the middle of the pair. Return false if no trace is beside it. */
static bool add_partner(const CpMeasureBeside *beside, Place place, CpMeasureSection *section)
{
    const Partner best = find_partner(beside, place);
    if (best.span == NULL || best.gap > (double)INT32_MAX / 2.0) {
        return false;
    }
    const uint32_t other = best.span->pieces[1U - beside->pieces[place.piece].line];
    const int32_t width = beside->pieces[other].width;
    const double half = (double)section->wide / 2.0;
    const double side = (best.other.x - (double)section->own.x) * section->x
        + (best.other.y - (double)section->own.y) * section->y;
    const double shift = (side >= 0.0 ? 1.0 : -1.0) * (half + best.gap / 2.0);
    section->second = beside->pieces[other].net;
    /* The calculator refuses two traces that touch. */
    section->gap = (int32_t)cp_geom_round(fmax(best.gap, 1.0));
    section->reach[side >= 0.0 ? 0 : 1] = best.gap / 2.0 + (double)section->wide;
    section->reach[side >= 0.0 ? 1 : 0] = best.gap / 2.0 + (double)width;
    section->narrow = width < section->narrow ? width : section->narrow;
    section->wide = width > section->wide ? width : section->wide;
    section->at.x += (int32_t)cp_geom_round(shift * section->x);
    section->at.y += (int32_t)cp_geom_round(shift * section->y);
    return true;
}

/* ---- Along the tracks --------------------------------------------------------------------- */

/* The point at this position, and the direction across the track. */
static void set_place(const CpMeasureStretch *piece, double position, CpMeasureSection *section)
{
    const CpMeasurePosition from = cp_measure_stretch_at(piece, position - (double)SMALL);
    const CpMeasurePosition to = cp_measure_stretch_at(piece, position + (double)SMALL);
    const double length = fmax(cp_measure_position_distance(from, to), 1.0);
    section->own = cp_measure_position_point(cp_measure_stretch_at(piece, position));
    section->at = section->own;
    section->x = -(to.y - from.y) / length;
    section->y = (to.x - from.x) / length;
}

/* number is that of the piece in CpMeasure.beside for a pair, or CP_BOARD_NONE. */
static bool add_track(CpMeasure *m, const CpMeasureStretch *piece, uint32_t number,
                      const CpMeasureSection *start)
{
    const uint32_t count = (uint32_t)ceil(piece->length / (double)STEP);
    for (uint32_t i = 0U; i < count; ++i) {
        CpMeasureSection section = *start;
        section.track = piece->ref.index;
        section.layer = piece->layer;
        section.length = piece->length / (double)count;
        section.reach[0] = (double)piece->width / 2.0;
        section.reach[1] = section.reach[0];
        section.narrow = piece->width;
        section.wide = piece->width;
        section.bare = m->index->tracks[piece->ref.index].mask_open;
        const double part = 0.5 + golden * (double)i;
        const double inside = part - floor(part);
        const Place place = {number, ((double)i + inside) * section.length};
        section.shift = (0.5 - inside) * section.length;
        set_place(piece, place.position, &section);
        if (cp_measure_own_end(m, piece->net, section.layer, section.own) != CP_BOARD_NONE
            || (number != CP_BOARD_NONE && !add_partner(&m->beside, place, &section))) {
            continue;
        }
        if (m->field.count >= (uint32_t)CP_MEASURE_SECTIONS) {
            cp_measure_give_up(m, "The traces are too long for this check.");
            return false;
        }
        m->field.sections[m->field.count] = section;
        m->field.count++;
    }
    return true;
}

static CpMeasureSection start_of(uint32_t trace)
{
    const CpMeasureSection start = {
        .trace = trace, .lower = CP_BOARD_NONE, .close = CP_BOARD_NONE, .far = CP_BOARD_NONE,
        .second = CP_BOARD_NONE, .beside = HUGE_VAL, .ground = HUGE_VAL};
    return start;
}

static bool add_trace(CpMeasure *m, const CpMeasureTraces *traces, uint32_t trace)
{
    const CpBoardNet *record = &m->index->nets[traces->list[trace].net];
    const CpMeasureSection start = start_of(trace);
    bool fits = true;
    for (uint32_t i = 0U; fits && i < record->track_count; ++i) {
        const CpBoardRef ref = m->index->net_items[record->first_item + record->pad_count + i];
        const CpMeasureStretch piece = cp_measure_stretch(m->index, ref);
        fits = (bool)(piece.layer >= (CpBoardLayer)m->index->copper_count
                      || cp_measure_is_hidden(m->index, ref)
                      || add_track(m, &piece, CP_BOARD_NONE, &start));
    }
    return fits;
}

/* The number of the trace of a net. */
static uint32_t trace_of(const CpMeasureTraces *traces, uint32_t net)
{
    uint32_t trace = 0U;
    for (uint32_t i = 0U; i < traces->count; ++i) {
        trace = traces->list[i].net == net ? i : trace;
    }
    return trace;
}

/* The first name of a line, in the order of the letters. */
static uint32_t first_net(const CpBoardIndex *index, const CpMeasureLineNets *line)
{
    uint32_t first = line->nets[0];
    for (uint32_t i = 1U; i < line->count; ++i) {
        const uint32_t nets[2] = {line->nets[i], first};
        first = cp_measure_name_before(index, nets) ? nets[0] : first;
    }
    return first;
}

/* The sections of one line of the pair are sufficient. The names of the nets decide which one it
 * is, and not the order of the objects in the obligation or in the board file. */
static bool add_pair(CpMeasure *m, const CpMeasureTraces *traces)
{
    CpMeasureLineNets lines[2];
    if (!cp_measure_two_lines(m, lines) || !cp_measure_lines_beside(m, lines)) {
        return false;
    }
    (void)cp_measure_lines_apart(m);
    const uint32_t firsts[2] = {first_net(m->index, &lines[1]), first_net(m->index, &lines[0])};
    const uint32_t line = cp_measure_name_before(m->index, firsts) ? 1U : 0U;
    bool fits = true;
    for (uint32_t i = 0U; fits && i < m->beside.piece_count; ++i) {
        const CpMeasureStretch *piece = &m->beside.pieces[i];
        const CpMeasureSection start = start_of(trace_of(traces, piece->net));
        fits = (bool)(piece->line != line || piece->layer >= (CpBoardLayer)m->index->copper_count
                      || add_track(m, piece, i, &start));
    }
    return fits;
}

bool cp_measure_sections(CpMeasure *m, const CpMeasureTraces *traces, bool pair)
{
    bool fits = true;
    m->field.count = 0U;
    if (pair) {
        fits = add_pair(m, traces);
    }
    for (uint32_t i = 0U; !pair && fits && i < traces->count; ++i) {
        fits = add_trace(m, traces, i);
    }
    return (bool)(fits && cp_measure_join_sections(m));
}
