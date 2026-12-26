#include "measure_work.h"

/* The copper of the subjects, and if a net is completely routed. */

enum {
    SUBJECT = 1 << CP_OBL_ROLE_SUBJECT
};

/* ---- The copper of the subjects ----------------------------------------------------- */

static bool has_pads(const CpMeasureObject *object)
{
    return (bool)(object->object->kind == CP_OBL_OBJECT_PART
                  || object->object->kind == CP_OBL_OBJECT_PIN);
}

static bool is_net(const CpMeasureObject *object)
{
    return (bool)(object->object->kind == CP_OBL_OBJECT_NET);
}

/* An earlier subject has the same part or the same net. */
static bool is_repeated(const CpMeasure *m, uint32_t at)
{
    const CpMeasureObject *object = &m->objects[at];
    bool found = false;
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SUBJECT, &i) && i < at; ++i) {
        const CpMeasureObject *other = &m->objects[i];
        found = (bool)(found
            || (has_pads(object) && has_pads(other) && other->part == object->part)
            || (is_net(object) && is_net(other) && other->net == object->net));
    }
    return found;
}

/* The copper with this number of one subject. Return false after the last one. */
static bool copper_of(const CpMeasure *m, const CpMeasureObject *object, uint32_t item,
                      CpBoardRef *ref)
{
    if (has_pads(object)) {
        const CpBoardFootprint *part = &m->index->footprints[object->part];
        ref->kind = CP_BOARD_KIND_PAD;
        ref->index = part->first_pad + item;
        return (bool)(item < part->pad_count);
    }
    if (is_net(object)) {
        const CpBoardNet *net = &m->index->nets[object->net];
        if (item >= net->item_count - net->pad_count) {
            return false;
        }
        *ref = m->index->net_items[net->first_item + net->pad_count + item];
        return true;
    }
    *ref = object->ref;
    return (bool)(item == 0U);
}

bool cp_measure_copper_next(const CpMeasure *m, CpMeasureStep *step, CpBoardRef *ref)
{
    while (cp_measure_object_next(m, (unsigned)SUBJECT, &step->object)) {
        if (!is_repeated(m, step->object)
            && copper_of(m, &m->objects[step->object], step->item, ref)) {
            step->item++;
            return true;
        }
        step->object++;
        step->item = 0U;
    }
    return false;
}

bool cp_measure_has_copper_of(const CpMeasure *m, uint32_t subject)
{
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    const bool found = copper_of(m, &m->objects[subject], 0U, &ref);
    return (bool)(found && !(ref.kind == CP_BOARD_KIND_ZONE
                             && m->index->zones[ref.index].rule_area));
}

bool cp_measure_is_subject_part(const CpMeasure *m, uint32_t part)
{
    bool found = false;
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        found = (bool)(found || (has_pads(&m->objects[i]) && m->objects[i].part == part));
    }
    return found;
}

bool cp_measure_is_subject_copper(const CpMeasure *m, CpBoardRef ref)
{
    CpBoardFacts facts;
    bool found = false;
    if (!cp_board_facts(m->index, ref, &facts)) {
        return false;
    }
    if (ref.kind == CP_BOARD_KIND_PAD) {
        return cp_measure_is_subject_part(m, facts.footprint);
    }
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        const CpMeasureObject *object = &m->objects[i];
        found = (bool)(found || (is_net(object) && object->net == facts.net)
                       || (object->ref.kind == ref.kind && object->ref.index == ref.index));
    }
    return found;
}

/* ---- Is a net completely routed? ------------------------------------------------------- */

/* The pieces of copper of a net on all layers. Piece i of layer k is at first[k] + i - 1 in
 * CpMeasure.joined. Pieces that a via or a pad connects have the same root. */
typedef struct {
    const CpGeomNet *geom;
    uint32_t first[CP_GEOM_MAX_LAYERS];
} Pieces;

static uint32_t root_of(const CpMeasure *m, uint32_t piece)
{
    while (m->joined[piece] != piece) {
        piece = m->joined[piece];
    }
    return piece;
}

/* Join the copper at a point of a layer with the piece last, if there is one. */
static uint32_t join_at(CpMeasure *m, const Pieces *pieces, const CpGeomPort *port, uint32_t last)
{
    int32_t part = 0;
    if (cp_geom_part_at(&pieces->geom->layers[port->layer], port->at, &part) != CP_GEOM_OK
        || part <= 0) {
        return last;
    }
    const uint32_t root = root_of(m, pieces->first[port->layer] + (uint32_t)part - 1U);
    if (last != CP_BOARD_NONE) {
        m->joined[root] = root_of(m, last);
    }
    return root_of(m, root);
}

static void join_links(CpMeasure *m, const Pieces *pieces)
{
    for (uint32_t i = 0U; i < pieces->geom->link_count; ++i) {
        const CpGeomLink *link = &pieces->geom->links[i];
        uint32_t last = CP_BOARD_NONE;
        for (uint32_t k = 0U; k < pieces->geom->layer_count; ++k) {
            const CpGeomPort port = {link->at, k, 0};
            last = (link->layers & (1U << k)) != 0U ? join_at(m, pieces, &port, last) : last;
        }
    }
}

/* The copper of a pad on all its layers is one piece. piece is CP_BOARD_NONE for a pad
 * without copper. Return false if the copper of the pad is not in the mesh. */
static bool join_pad(CpMeasure *m, const Pieces *pieces, uint32_t pad, uint32_t *piece)
{
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    CpGeomPort ports[CP_GEOM_MAX_LAYERS];
    uint32_t count = 0U;
    const CpGeomStatus status = cp_geom_board_ports(m->index, ref, &m->others, ports,
                                                    (uint32_t)CP_GEOM_MAX_LAYERS, &count);
    *piece = CP_BOARD_NONE;
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < count; ++i) {
        *piece = join_at(m, pieces, &ports[i], *piece);
    }
    return (bool)(status == CP_GEOM_OK && (count == 0U || *piece != CP_BOARD_NONE));
}

/* Give each piece its own number. */
static bool number_pieces(CpMeasure *m, Pieces *pieces)
{
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < pieces->geom->layer_count; ++i) {
        const uint32_t more = pieces->geom->layers[i].piece_count;
        pieces->first[i] = count;
        if (more > (uint32_t)CP_MEASURE_AREAS - count) {
            cp_measure_geom_failed(m, CP_GEOM_FULL);
            return false;
        }
        count += more;
    }
    for (uint32_t i = 0U; i < count; ++i) {
        m->joined[i] = i;
    }
    return true;
}

/* The pads join their layers in the first round, so compare them in a second one. No copper must go to the pad
 * of a part that is not fitted. */
static bool all_joined(CpMeasure *m, const Pieces *pieces, const CpBoardNet *record)
{
    uint32_t first = CP_BOARD_NONE;
    bool joined = true;
    for (uint32_t i = 0U; joined && i < 2U * record->pad_count; ++i) {
        const uint32_t item = record->first_item + i % record->pad_count;
        uint32_t piece = CP_BOARD_NONE;
        const uint32_t pad = m->index->net_items[item].index;
        joined = join_pad(m, pieces, pad, &piece);
        if (i >= record->pad_count && cp_measure_is_pin(m, pad) && piece != CP_BOARD_NONE) {
            joined = (bool)(joined && (first == CP_BOARD_NONE || piece == first));
            first = piece;
        }
    }
    return joined;
}

bool cp_measure_routed(CpMeasure *m, uint32_t net)
{
    if (net >= m->index->net_count) {
        return false;
    }
    Pieces pieces = {cp_measure_net(m, net), {0U}};
    if (pieces.geom == NULL || !number_pieces(m, &pieces)) {
        cp_measure_step(m, CP_MEASURE_STEP_ROUTED, false);
        return false;
    }
    join_links(m, &pieces);
    const bool joined = all_joined(m, &pieces, &m->index->nets[net]);
    cp_measure_step(m, CP_MEASURE_STEP_ROUTED, joined);
    if (!joined) {
        cp_measure_incomplete(m, "");
        cp_measure_say_net(m, net);
        cp_measure_say(m, " is not completely routed.");
        return false;
    }
    return true;
}
