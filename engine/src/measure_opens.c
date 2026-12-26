#include "measure_return.h"
#include <math.h>

/* The parts of lines without a plane beneath them, for the plane crossings and for the
 * cross-sections of a trace. */

double cp_measure_span(CpBoardPoint one, CpBoardPoint two)
{
    const double x = (double)one.x - (double)two.x;
    const double y = (double)one.y - (double)two.y;
    return sqrt(x * x + y * y);
}

bool cp_measure_open_add(CpMeasure *m, const CpMeasureOpen *open)
{
    if (m->opens.count >= (uint32_t)CP_MEASURE_OPENS) {
        cp_measure_give_up(m, "The traces have too many parts for this check.");
        return false;
    }
    m->opens.list[m->opens.count] = *open;
    m->opens.count++;
    return true;
}

/* Keep only what the plane leaves open of one part. */
static bool cut_part(CpMeasure *m, const CpMeasureCover *cover, const CpMeasureOpen *part)
{
    const CpBoardPoint ends[2] = {part->from, part->to};
    const CpGeomShape line = {ends, 2U, 0, false};
    CpGeomCover found = {.openings = m->opens.found, .capacity = (uint32_t)CP_MEASURE_OPENS};
    if (!cp_measure_openings(m, cover, &line, &found)) {
        return false;
    }
    for (uint32_t i = 0U; i < found.count; ++i) {
        CpMeasureOpen open = *part;
        open.from = found.openings[i].from;
        open.to = found.openings[i].to;
        open.begin = part->begin + cp_measure_span(part->from, open.from);
        open.end = part->begin + cp_measure_span(part->from, open.to);
        if (!cp_measure_open_add(m, &open)) {
            return false;
        }
    }
    return true;
}

/* A plane of the net of the trace itself is no reference, so the part stays open for it. */
static bool cut_or_keep(CpMeasure *m, const CpMeasureTrace *trace, CpMeasureSpot plane,
                        const CpMeasureOpen *part)
{
    CpMeasureCover cover;
    if (trace->net == plane.net) {
        return cp_measure_open_add(m, part);
    }
    if (!cp_measure_cover(m, plane.net, (CpBoardLayer)plane.layer, trace->pair, &cover)) {
        return false;
    }
    cover.every = m->opens.every ? trace->net : CP_BOARD_NONE;
    return cut_part(m, &cover, part);
}

/* Compare the parts from first with the plane of one net. */
static bool cut_parts(CpMeasure *m, const CpMeasureTraces *traces, CpMeasureSpot plane,
                      uint32_t first)
{
    const uint32_t count = m->opens.count - first;
    for (uint32_t i = 0U; i < count; ++i) {
        m->opens.next[i] = m->opens.list[first + i];
    }
    m->opens.count = first;
    for (uint32_t i = 0U; i < count; ++i) {
        const CpMeasureOpen *part = &m->opens.next[i];
        if (!cut_or_keep(m, &traces->list[part->trace], plane, part)) {
            return false;
        }
    }
    return true;
}

bool cp_measure_opens_cut(CpMeasure *m, const CpMeasureTraces *traces, uint32_t layer,
                          uint32_t first)
{
    CpMeasureNetList planes;
    if (!cp_measure_plane_nets(m, (CpBoardLayer)layer, &planes)) {
        return false;
    }
    for (uint32_t i = 0U; i < planes.count; ++i) {
        const CpMeasureSpot plane = {planes.nets[i], layer, 0U};
        if (!cut_parts(m, traces, plane, first)) {
            return false;
        }
    }
    return true;
}
