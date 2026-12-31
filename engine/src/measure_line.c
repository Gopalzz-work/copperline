#include "measure_line.h"

/* ---- The nets ----------------------------------------------------------------------- */

static bool is_reference(const CpMeasure *m, uint32_t net)
{
    for (uint32_t i = 0U; cp_measure_object_next(m, 1U << CP_OBL_ROLE_REFERENCE, &i); ++i) {
        if (m->objects[i].net == net) {
            return true;
        }
    }
    return false;
}

bool cp_measure_member_next(const CpMeasure *m, uint32_t *i, uint32_t *net)
{
    while (*i < m->net_kind_count) {
        *net = m->net_kind_list[*i];
        if (m->net_kinds[*net] == (uint8_t)CP_MEASURE_NET_OWN && !is_reference(m, *net)) {
            return true;
        }
        (*i)++;
    }
    return false;
}

static bool count_net(CpMeasure *m, uint32_t net, bool good)
{
    if (good) {
        const CpBoardNet *record = &m->index->nets[net];
        if (record->item_count > record->pad_count) {
            cp_measure_compared_net(m, net); /* Pads alone are no trace. */
        }
        cp_measure_examined(m, 1U);
    } else {
        cp_measure_skipped(m, 1U);
    }
    return good;
}

bool cp_measure_net_ready(CpMeasure *m, uint32_t net)
{
    return count_net(m, net, cp_measure_routed(m, net));
}

bool cp_measure_net_length(CpMeasure *m, uint32_t net, CpMeasureLength *length)
{
    return count_net(m, net, (bool)(cp_measure_routed(m, net)
                                    && cp_measure_length(m, net, length)));
}

static bool has_net(const CpMeasureLineNets *line, uint32_t net)
{
    for (uint32_t i = 0U; i < line->count; ++i) {
        if (line->nets[i] == net) {
            return true;
        }
    }
    return false;
}

static void add_net(CpMeasureLineNets *line, uint32_t net)
{
    if (!has_net(line, net) && line->count < (uint32_t)CP_MEASURE_LINE_NETS) {
        line->nets[line->count] = net;
        line->count++;
    }
}

/* With two nets, each one is a line. With more, the rank of a net is the number of its line. */
bool cp_measure_two_lines(CpMeasure *m, CpMeasureLineNets lines[2])
{
    const CpMeasureLineNets none = {0U, {0U}};
    CpMeasureLineNets all = none;
    bool good = true;
    lines[0] = none;
    lines[1] = none;
    for (uint32_t i = 0U; cp_measure_object_next(m, 1U << CP_OBL_ROLE_SUBJECT, &i); ++i) {
        const uint32_t net = m->objects[i].net;
        const uint32_t rank = m->objects[i].object->rank;
        if (net == CP_BOARD_NONE) {
            continue;
        }
        add_net(&all, net);
        if (rank == 1U || rank == 2U) {
            add_net(&lines[rank - 1U], net);
        }
        good = (bool)(good && all.count < (uint32_t)CP_MEASURE_LINE_NETS);
    }
    if (all.count == 2U) {
        lines[0] = none;
        lines[1] = none;
        add_net(&lines[0], all.nets[0]);
        add_net(&lines[1], all.nets[1]);
    }
    /* A net in both lines counts two times here, and one time in all nets. */
    if (!good || lines[0].count == 0U || lines[1].count == 0U
        || lines[0].count + lines[1].count != all.count) {
        cp_measure_incomplete(m, "The check needs the nets of two lines.");
        return false;
    }
    return true;
}

void cp_measure_say_line(CpMeasure *m, const CpMeasureLineNets *line)
{
    if (line->count > 1U) {
        cp_measure_say(m, "The line of ");
    }
    cp_measure_say_net(m, line->nets[0]);
}

/* ---- Vias ------------------------------------------------------------------------------- */

/* Add the layer of a track that ends in the copper of the pad. */
static void add_end(const CpMeasure *m, const CpBoardSegment *track, CpBoardPoint end,
                    uint32_t *layers)
{
    for (uint32_t i = 0U; i < m->shapes.shape_count; ++i) {
        int64_t depth = -1;
        if (cp_geom_depth(&m->shapes.shapes[i], end, &depth) == CP_GEOM_OK && depth >= 0) {
            *layers |= 1U << track->layer;
        }
    }
}

bool cp_measure_pad_is_via(CpMeasure *m, uint32_t net, CpBoardRef pad)
{
    const CpBoardNet *record = &m->index->nets[net];
    const uint32_t first = record->first_item + record->pad_count;
    uint32_t layers = 0U;
    cp_geom_shapes_clear(&m->shapes);
    if (m->index->pads[pad.index].type != CP_BOARD_PAD_THRU_HOLE
        || !cp_measure_all_shapes(m, pad, &m->shapes)) {
        return false;
    }
    for (uint32_t i = 0U; i < record->track_count; ++i) {
        const CpBoardSegment *track = &m->index->tracks[m->index->net_items[first + i].index];
        if ((uint32_t)track->layer < m->index->copper_count) {
            add_end(m, track, track->start, &layers);
            add_end(m, track, track->end, &layers);
        }
    }
    return (bool)((layers & (layers - 1U)) != 0U);
}

uint32_t cp_measure_via_count(CpMeasure *m, uint32_t net)
{
    if (net >= m->index->net_count) {
        return 0U;
    }
    cp_measure_reads_net(m, net);
    return m->index->nets[net].via_count;
}

/* ---- Layers and places --------------------------------------------------------------------- */

/* The layers with copper of this object. A zone has a layer without a fill only in its outline. */
static uint32_t copper_of(const CpBoardIndex *index, CpBoardRef ref)
{
    CpBoardFacts facts;
    uint32_t layers = 0U;
    if (ref.kind != CP_BOARD_KIND_ZONE) {
        return cp_board_facts(index, ref, &facts) ? (uint32_t)facts.layers.bits[0] : 0U;
    }
    const CpBoardZone *zone = &index->zones[ref.index];
    for (uint32_t i = 0U; i < zone->fill_count; ++i) {
        layers |= 1U << index->polygons[zone->first_polygon + zone->outline_count + i].layer;
    }
    return layers;
}

uint32_t cp_measure_used_layers(CpMeasure *m, uint32_t net)
{
    uint32_t layers = 0U;
    if (net >= m->index->net_count) {
        return layers;
    }
    const CpBoardNet *record = &m->index->nets[net];
    cp_measure_reads_net(m, net);
    for (uint32_t i = record->pad_count; i < record->item_count; ++i) {
        const CpBoardRef ref = m->index->net_items[record->first_item + i];
        layers |= ref.kind != CP_BOARD_KIND_VIA ? copper_of(m->index, ref) : 0U;
    }
    return m->index->copper_count >= 32U ? layers : layers & ((1U << m->index->copper_count) - 1U);
}

void cp_measure_net_place(CpMeasure *m, uint32_t net)
{
    const CpBoardNet *record = &m->index->nets[net];
    CpBoardFacts facts;
    if (record->item_count == 0U
        || !cp_board_facts(m->index, m->index->net_items[record->first_item], &facts)) {
        return;
    }
    CpMeasurePlace place = {
        {(int32_t)(((int64_t)facts.box.min.x + facts.box.max.x) / 2),
         (int32_t)(((int64_t)facts.box.min.y + facts.box.max.y) / 2)},
        (CpBoardLayer)CP_BOARD_NO_LAYER, m->index->net_items[record->first_item],
        {CP_BOARD_KIND_NONE, 0U}};
    for (uint32_t i = m->index->copper_count; i > 0U; --i) {
        place.layer = cp_board_layer_has(facts.layers, (CpBoardLayer)(i - 1U))
            ? (CpBoardLayer)(i - 1U) : place.layer;
    }
    cp_measure_place(m, &place);
}

/* ---- Compare --------------------------------------------------------------------------------- */

void cp_measure_extremes_add(CpMeasureExtremes *extremes, uint32_t net,
                             const CpMeasureLength *length)
{
    for (int i = 0; i < 2; ++i) {
        const CpMeasureExtreme one = {net, length->routed[i]};
        if (extremes->count == 0U || one.value < extremes->low[i].value) {
            extremes->low[i] = one;
        }
        if (extremes->count == 0U || one.value > extremes->high[i].value) {
            extremes->high[i] = one;
        }
    }
    extremes->error = length->error > extremes->error ? length->error : extremes->error;
    extremes->count++;
}

/* ---- The distance to the reference plane ---------------------------------------------------- */

void cp_measure_find_plane_height(CpMeasure *m, uint32_t layers)
{
    uint32_t planes = 0U;
    int64_t largest = 0;
    cp_measure_reads(m, (unsigned)CP_MEASURE_READ_ZONES | (unsigned)CP_MEASURE_READ_EDGE);
    bool known = (bool)(m->stack.stated && cp_measure_planes_certain(m) && cp_measure_plane_layers(m, &planes));
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        int64_t height = INT64_MAX;
        for (uint32_t k = 0U; k < m->index->copper_count; ++k) {
            const int64_t next = k != i && ((planes >> k) & 1U) != 0U
                ? cp_measure_stack_between(&m->stack, i, k) : INT64_MAX;
            height = next < height ? next : height;
        }
        if (((layers >> i) & 1U) != 0U) {
            known = (bool)(known && height < INT64_MAX);
            largest = height > largest ? height : largest;
        }
    }
    m->answer->facts.has_plane_height = known;
    m->answer->facts.plane_height = known ? largest : 0;
}
