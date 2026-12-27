#include "measure_length.h"
#include <string.h>
#include "board_lex.h"
#include "board_number.h"

/* The routed length of a net as KiCad 10.0.9 calculates it for its rule "length": the
 * traces, the height of the vias, and the length from the pads to the die. The height of a via
 * counts between the first and the last layer with a track or a pad at the via. */

enum {
    DIE_TOKENS = 100000
};

/* ---- The height of the vias ------------------------------------------------------------------ */

typedef struct {
    uint32_t first;
    uint32_t last;
} Span;

static void add_layer(Span *span, uint32_t layer)
{
    span->first = layer < span->first ? layer : span->first;
    span->last = span->last == CP_BOARD_NONE || layer > span->last ? layer : span->last;
}

/* KiCad counts an outer copper layer completely, and an inner layer half. */
static int64_t span_height(const CpMeasureStack *stack, const Span *span)
{
    if (span->first == CP_BOARD_NONE || span->first == span->last
        || span->last >= stack->copper_count) {
        return 0;
    }
    const int32_t top = stack->copper[span->first];
    const int32_t bottom = stack->copper[span->last];
    return cp_measure_stack_between(stack, span->first, span->last)
        + (span->first == 0U ? top : top / 2)
        + (span->last + 1U == stack->copper_count ? bottom : bottom / 2);
}

/* The layers of the tracks that end in the via. */
static Span track_span(const CpMeasure *m, CpBoardRef via)
{
    const CpMeasureRoute *route = &m->route;
    const CpBoardPoint center = m->index->vias[via.index].position;
    Span span = {CP_BOARD_NONE, CP_BOARD_NONE};
    int64_t reach = 0;
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        const int64_t radius = cp_measure_trace_disc(m, via, (CpBoardLayer)i).radius;
        reach = radius > reach ? radius : reach;
    }
    const CpBoardPoint size = {(int32_t)reach, (int32_t)reach};
    for (uint32_t i = cp_measure_trace_find(m, cp_measure_apart(size, center));
         i < route->end_count && route->ends[i].at.x <= center.x + reach; ++i) {
        const CpMeasureDisc disc = cp_measure_trace_disc(m, via, route->ends[i].layer);
        if (cp_measure_trace_in(&disc, route->ends[i].at)) {
            add_layer(&span, route->ends[i].layer);
        }
    }
    return span;
}

/* KiCad takes the first pad that touches the via. Its layer is that of its solder side. */
static bool pad_layer(CpMeasure *m, CpBoardRef via, CpBoardRef ref, uint32_t *layer)
{
    const CpBoardPad *pad = &m->index->pads[ref.index];
    const CpBoardVia *record = &m->index->vias[via.index];
    bool found = false;
    *layer = CP_BOARD_NONE;
    if (pad->box.min.x > record->box.max.x || pad->box.max.x < record->box.min.x
        || pad->box.min.y > record->box.max.y || pad->box.max.y < record->box.min.y) {
        return false;
    }
    for (uint32_t i = 0U; !found && i < m->index->copper_count; ++i) {
        CpGeomGap gap = {0};
        cp_geom_shapes_clear(&m->shapes);
        cp_geom_shapes_clear(&m->others);
        if (cp_geom_board_shapes(m->index, via, (CpBoardLayer)i, &m->shapes) == CP_GEOM_OK
            && cp_geom_board_shapes(m->index, ref, (CpBoardLayer)i, &m->others) == CP_GEOM_OK) {
            bool any = false;
            found = (bool)(cp_measure_list_gap(m, &m->shapes, &m->others, &gap, &any) && any
                           && gap.distance == 0);
        }
    }
    if (pad->type != CP_BOARD_PAD_SMD && pad->type != CP_BOARD_PAD_CONNECT) {
        *layer = pad->footprint != CP_BOARD_NONE && m->index->footprints[pad->footprint].bottom
            ? m->index->copper_count - 1U : 0U;
        return found;
    }
    for (uint32_t i = 0U; *layer == CP_BOARD_NONE && i < m->index->copper_count; ++i) {
        *layer = cp_board_layer_has(pad->layers, (CpBoardLayer)i) ? i : *layer;
    }
    return (bool)(found && *layer != CP_BOARD_NONE);
}

/* The height of one via. If it touches several pads, KiCad takes the one with the smallest address
 * in its memory: the error is the difference to the others. */
static CpMeasureSum via_height(CpMeasure *m, const CpBoardNet *record, CpBoardRef via)
{
    const Span tracks = track_span(m, via);
    CpMeasureSum height = {span_height(&m->stack, &tracks), 0};
    bool first = true;
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        uint32_t layer = CP_BOARD_NONE;
        if (pad_layer(m, via, m->index->net_items[record->first_item + i], &layer)) {
            Span span = tracks;
            add_layer(&span, layer);
            const int64_t other = span_height(&m->stack, &span);
            const int64_t more = other > height.total ? other - height.total : height.total - other;
            height.error = !first && more > height.error ? more : height.error;
            height.total = first ? other : height.total;
            first = false;
        }
    }
    return height;
}

static void add_vias(CpMeasure *m, const CpBoardNet *record, CpMeasureSum *sum)
{
    for (uint32_t i = 0U; i < record->via_count; ++i) {
        const CpMeasureSum height = via_height(m, record, cp_measure_trace_via(m, record, i));
        sum->total += height.total;
        sum->error += height.error;
    }
}

/* ---- From the pad to the die ----------------------------------------------------------------- */

/* Read (die_length 1.2) of a pad. */
static int64_t die_length(const CpMeasure *m, uint32_t pad)
{
    static const char word[] = "die_length";
    const CpBoardSource *source = &m->index->pads[pad].source;
    CpBoardLexer lexer;
    CpBoardToken token = {.kind = CP_BOARD_OPEN};
    uint32_t depth = 0U;
    cp_board_lex_init(&lexer, m->index->text, source->end);
    lexer.pos = source->start;
    for (uint32_t i = 0U; i < (uint32_t)DIE_TOKENS; ++i) {
        const bool opened = (bool)(token.kind == CP_BOARD_OPEN);
        int32_t length = 0;
        cp_board_lex_next(&lexer, &token);
        if (token.kind == CP_BOARD_END || token.kind == CP_BOARD_BAD) {
            break;
        }
        depth += token.kind == CP_BOARD_OPEN ? 1U : 0U;
        depth -= token.kind == CP_BOARD_CLOSE && depth > 0U ? 1U : 0U;
        if (opened && depth == 2U && token.len == sizeof word - 1U
            && memcmp(lexer.text + token.start, word, sizeof word - 1U) == 0) {
            cp_board_lex_next(&lexer, &token);
            return token.kind == CP_BOARD_NUMBER
                && cp_board_length_nm(lexer.text + token.start, token.len, &length) ? length : 0;
        }
    }
    return 0;
}

bool cp_measure_length(CpMeasure *m, uint32_t net, CpMeasureLength *length)
{
    const CpMeasureLength none = {{0, 0}, 0};
    CpMeasureSum vias = {0, 0};
    CpMeasureSum traces = {0, 0};
    *length = none;
    if (net >= m->index->net_count) {
        return false;
    }
    const CpBoardNet *record = &m->index->nets[net];
    cp_measure_reads_net(m, net);
    cp_measure_reads(m, (unsigned)CP_MEASURE_READ_STACK);
    if (!cp_measure_trace_ends(m, record)) {
        return false;
    }
    add_vias(m, record, &vias);
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        const uint32_t pad = m->index->net_items[record->first_item + i].index;
        traces.total += die_length(m, pad); /* As in KiCad, also for a part that is not fitted. */
    }
    const bool good = cp_measure_trace_sum(m, record, &traces);
    length->routed[0] = traces.total + vias.total;
    length->routed[1] = traces.total;
    length->error = traces.error + vias.error;
    return good;
}

bool cp_measure_heights(CpMeasure *m, bool differs, uint32_t *use)
{
    const CpMeasureHeights heights = m->revision.heights;
    const bool stack = (bool)(heights == CP_MEASURE_HEIGHTS_IGNORE || !m->stack.refused);
    m->answer->vias = true;
    *use = heights == CP_MEASURE_HEIGHTS_IGNORE ? 1U : 0U;
    if (differs && heights == CP_MEASURE_HEIGHTS_UNKNOWN) {
        cp_measure_incomplete(m, "The KiCad project must say if the height of the vias counts in a "
                                 "track length.");
    }
    if (differs && !stack) {
        cp_measure_incomplete(m, "The stackup of the board does not have each copper layer.");
    }
    return (bool)(!differs || (stack && heights != CP_MEASURE_HEIGHTS_UNKNOWN));
}
