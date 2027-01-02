#include "board_index_build.h"

uint32_t cp_board_footprint_find(const CpBoardIndex *index, const char *reference,
                                 uint32_t first)
{
    for (uint32_t i = first; i < index->counts.footprints; ++i) {
        if (cp_board_text_is(index, index->footprints[i].reference, reference)) {
            return i;
        }
    }
    return CP_BOARD_NONE;
}

uint32_t cp_board_pad_find(const CpBoardIndex *index, uint32_t footprint,
                           const char *number, uint32_t first)
{
    if (footprint >= index->counts.footprints) {
        return CP_BOARD_NONE;
    }
    const CpBoardFootprint *owner = &index->footprints[footprint];
    uint32_t start = first > owner->first_pad ? first : owner->first_pad;
    for (uint32_t i = start; i < owner->first_pad + owner->pad_count; ++i) {
        if (cp_board_text_is(index, index->pads[i].number, number)) {
            return i;
        }
    }
    return CP_BOARD_NONE;
}

CpBoardLayer cp_board_layer_find(const CpBoardIndex *index, const char *name)
{
    for (uint32_t i = 0U; i < index->layer_count; ++i) {
        if (cp_board_text_is(index, index->layers[i].name, name)) {
            return (CpBoardLayer)i;
        }
    }
    for (uint32_t i = 0U; i < index->layer_count && name[0] != '\0'; ++i) {
        if (cp_board_text_is(index, index->layers[i].user_name, name)) {
            return (CpBoardLayer)i;
        }
    }
    return (CpBoardLayer)CP_BOARD_NO_LAYER;
}

static char lower(char c)
{
    return (char)(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
}

static bool same_uuid(const CpBoardIndex *index, CpBoardText text, const char *uuid)
{
    uint32_t i = 0U;
    while (i < text.len && uuid[i] != '\0'
           && lower(index->text[text.start + i]) == lower(uuid[i])) {
        i++;
    }
    return (bool)(i > 0U && i == text.len && uuid[i] == '\0');
}

uint32_t cp_board_kind_count(const CpBoardIndex *index, CpBoardKind kind)
{
    switch (kind) {
    case CP_BOARD_KIND_PAD:
        return index->counts.pads;
    case CP_BOARD_KIND_NONE:
        return 0U;
    case CP_BOARD_KIND_FOOTPRINT:
    case CP_BOARD_KIND_TRACK:
    case CP_BOARD_KIND_VIA:
    case CP_BOARD_KIND_ZONE:
    case CP_BOARD_KIND_SHAPE:
    case CP_BOARD_KIND_LABEL:
    case CP_BOARD_KIND_OTHER:
    default:
        return cp_board_first_record(&index->counts, kind);
    }
}

static const CpBoardSource *source_of(const CpBoardIndex *index, CpBoardRef ref)
{
    switch (ref.kind) {
    case CP_BOARD_KIND_FOOTPRINT:
        return &index->footprints[ref.index].source;
    case CP_BOARD_KIND_PAD:
        return &index->pads[ref.index].source;
    case CP_BOARD_KIND_TRACK:
        return &index->tracks[ref.index].source;
    case CP_BOARD_KIND_VIA:
        return &index->vias[ref.index].source;
    case CP_BOARD_KIND_ZONE:
        return &index->zones[ref.index].source;
    case CP_BOARD_KIND_SHAPE:
        return &index->shapes[ref.index].source;
    case CP_BOARD_KIND_LABEL:
        return &index->labels[ref.index].source;
    case CP_BOARD_KIND_OTHER:
    case CP_BOARD_KIND_NONE:
    default:
        return &index->others[ref.index].source;
    }
}

/* Move ref to the next record of its kind with this UUID. The search starts at
 * ref. Return false if there is none. */
static bool next_uuid(const CpBoardIndex *index, const char *uuid, CpBoardRef *ref)
{
    uint32_t count = cp_board_kind_count(index, ref->kind);
    while (ref->index < count && !same_uuid(index, source_of(index, *ref)->uuid, uuid)) {
        ref->index++;
    }
    return (bool)(ref->index < count);
}

size_t cp_board_uuid_find(const CpBoardIndex *index, const char *uuid, CpBoardRef *ref)
{
    size_t matches = 0U;
    for (int kind = (int)CP_BOARD_KIND_FOOTPRINT; kind <= (int)CP_BOARD_KIND_OTHER; ++kind) {
        CpBoardRef next = {(CpBoardKind)kind, 0U};
        while (next_uuid(index, uuid, &next)) {
            *ref = matches == 0U ? next : *ref;
            matches++;
            next.index++;
        }
    }
    return matches;
}

static void footprint_facts(const CpBoardIndex *index, uint32_t record,
                            CpBoardFacts *facts)
{
    const CpBoardFootprint *footprint = &index->footprints[record];
    facts->footprint = record;
    if (index->copper_count > 0U) {
        cp_board_layer_add(&facts->layers, footprint->bottom
            ? (CpBoardLayer)(index->copper_count - 1U) : 0U);
    }
    for (uint32_t i = 0U; i < footprint->pad_count; ++i) {
        cp_board_box_merge(&facts->box, index->pads[footprint->first_pad + i].box);
    }
    for (uint32_t i = 0U; i < footprint->shape_count; ++i) {
        cp_board_box_merge(&facts->box, index->shapes[footprint->first_shape + i].box);
    }
}

static void shape_facts(const CpBoardIndex *index, const CpBoardShape *shape,
                        CpBoardFacts *facts)
{
    facts->net = shape->net;
    facts->box = shape->box;
    if (shape->parent.kind == CP_BOARD_KIND_PAD) {
        const CpBoardPad *pad = &index->pads[shape->parent.index];
        facts->source = &pad->source;
        facts->footprint = pad->footprint;
        facts->layers = pad->layers;
        return;
    }
    if (shape->parent.kind == CP_BOARD_KIND_FOOTPRINT) {
        facts->footprint = shape->parent.index;
    }
    cp_board_layer_add(&facts->layers, shape->layer);
}

static void label_facts(const CpBoardLabel *label, CpBoardFacts *facts)
{
    facts->footprint = label->footprint;
    cp_board_layer_add(&facts->layers, label->layer);
    cp_board_box_point(&facts->box, label->position);
}

bool cp_board_facts(const CpBoardIndex *index, CpBoardRef ref, CpBoardFacts *facts)
{
    static const CpBoardFacts empty = {0};
    if (ref.index >= cp_board_kind_count(index, ref.kind)) {
        return false;
    }
    *facts = empty;
    facts->source = source_of(index, ref);
    facts->net = CP_BOARD_NONE;
    facts->footprint = CP_BOARD_NONE;
    facts->box = cp_board_box_empty();
    if (ref.kind == CP_BOARD_KIND_FOOTPRINT) {
        footprint_facts(index, ref.index, facts);
    } else if (ref.kind == CP_BOARD_KIND_PAD) {
        const CpBoardPad *pad = &index->pads[ref.index];
        facts->net = pad->net;
        facts->footprint = pad->footprint;
        facts->layers = pad->layers;
        facts->box = pad->box;
    } else if (ref.kind == CP_BOARD_KIND_TRACK) {
        facts->net = index->tracks[ref.index].net;
        facts->box = index->tracks[ref.index].box;
        cp_board_layer_add(&facts->layers, index->tracks[ref.index].layer);
    } else if (ref.kind == CP_BOARD_KIND_VIA) {
        facts->net = index->vias[ref.index].net;
        facts->box = index->vias[ref.index].box;
        facts->layers = index->vias[ref.index].layers;
    } else if (ref.kind == CP_BOARD_KIND_ZONE) {
        facts->net = index->zones[ref.index].net;
        facts->footprint = index->zones[ref.index].footprint;
        facts->box = index->zones[ref.index].box;
        facts->layers = index->zones[ref.index].layers;
    } else if (ref.kind == CP_BOARD_KIND_SHAPE) {
        shape_facts(index, &index->shapes[ref.index], facts);
    } else if (ref.kind == CP_BOARD_KIND_LABEL) {
        label_facts(&index->labels[ref.index], facts);
    } else {
        facts->footprint = index->others[ref.index].footprint;
        cp_board_layer_add(&facts->layers, index->others[ref.index].layer);
    }
    return true;
}

const CpBoardCopper *cp_board_copper_at(const CpBoardIndex *index, CpBoardRef ref,
                                        CpBoardLayer layer)
{
    uint32_t first = 0U;
    uint32_t count = 0U;
    if (ref.kind == CP_BOARD_KIND_PAD && ref.index < index->counts.pads) {
        first = index->pads[ref.index].first_copper;
        count = index->pads[ref.index].copper_count;
    } else if (ref.kind == CP_BOARD_KIND_VIA && ref.index < index->counts.vias) {
        first = index->vias[ref.index].first_copper;
        count = index->vias[ref.index].copper_count;
    }
    for (uint32_t i = first; i < first + count; ++i) {
        if (cp_board_layer_has(index->copper[i].layers, layer)) {
            return &index->copper[i];
        }
    }
    return NULL;
}

/* KiCad removes the copper of an unplated hole when the drill is as large as
 * the copper and has the same middle. */
static bool drilled_away(const CpBoardPad *pad, const CpBoardCopper *copper)
{
    if (pad->type != CP_BOARD_PAD_NP_THRU_HOLE
        || copper->center.x != pad->position.x || copper->center.y != pad->position.y) {
        return false;
    }
    if (copper->outline == CP_BOARD_OUTLINE_CIRCLE && !pad->drill_oval) {
        return (bool)(pad->drill.x >= copper->size.x);
    }
    return (bool)(copper->outline == CP_BOARD_OUTLINE_OVAL && pad->drill_oval
                  && pad->drill.x >= copper->size.x && pad->drill.y >= copper->size.y);
}

/* The state on a layer that has an outline. end is true for the first and the
 * last layer. */
static CpBoardCopperState layer_state(CpBoardUnused unused, bool end, bool zone)
{
    if (unused == CP_BOARD_UNUSED_ENDS_ONLY) {
        return end ? CP_BOARD_COPPER_PRESENT : CP_BOARD_COPPER_NONE;
    }
    if (unused == CP_BOARD_UNUSED_ALWAYS || zone
        || (unused == CP_BOARD_UNUSED_KEEP_ENDS && end)) {
        return CP_BOARD_COPPER_PRESENT;
    }
    return CP_BOARD_COPPER_IF_CONNECTED;
}

CpBoardCopperState cp_board_copper_state(const CpBoardIndex *index, CpBoardRef ref,
                                         CpBoardLayer layer)
{
    const CpBoardCopper *copper = layer < index->copper_count
        ? cp_board_copper_at(index, ref, layer) : NULL;
    if (copper == NULL) {
        return CP_BOARD_COPPER_NONE;
    }
    if (ref.kind == CP_BOARD_KIND_VIA) {
        const CpBoardVia *via = &index->vias[ref.index];
        if (cp_board_layer_has(via->drills.layers, layer)) {
            return CP_BOARD_COPPER_NONE;
        }
        return layer_state(via->unused, (bool)(layer == via->top || layer == via->bottom),
                           cp_board_layer_has(via->zone_layers, layer));
    }
    const CpBoardPad *pad = &index->pads[ref.index];
    if (drilled_away(pad, copper) || cp_board_layer_has(pad->drills.layers, layer)) {
        return CP_BOARD_COPPER_NONE;
    }
    if (pad->type != CP_BOARD_PAD_THRU_HOLE) {
        return CP_BOARD_COPPER_PRESENT;
    }
    return layer_state(pad->unused,
                       (bool)(layer == 0U || (uint32_t)layer + 1U == index->copper_count),
                       cp_board_layer_has(pad->zone_layers, layer));
}

static bool touches(const CpBoardBox *left, const CpBoardBox *right)
{
    return (bool)(left->min.x <= right->max.x && right->min.x <= left->max.x
                  && left->min.y <= right->max.y && right->min.y <= left->max.y);
}

static bool is_on(CpBoardLayer layer, CpBoardLayerSet layers)
{
    CpBoardLayerSet own = {{0U, 0U}};
    cp_board_layer_add(&own, layer);
    return cp_board_layer_overlap(own, layers);
}

/* The box and the layers of a record for a search. The net and the source are
 * not necessary, so this does less than cp_board_facts. Most records are in another place, so the
 * box comes first. */
static bool matches(const CpBoardIndex *index, const CpBoardSearch *search, CpBoardRef ref)
{
    if (ref.kind == CP_BOARD_KIND_PAD) {
        const CpBoardPad *pad = &index->pads[ref.index];
        return (bool)(touches(&pad->box, &search->area)
                      && cp_board_layer_overlap(pad->layers, search->layers));
    }
    if (ref.kind == CP_BOARD_KIND_TRACK) {
        const CpBoardSegment *track = &index->tracks[ref.index];
        return (bool)(touches(&track->box, &search->area) && is_on(track->layer, search->layers));
    }
    if (ref.kind == CP_BOARD_KIND_VIA) {
        const CpBoardVia *via = &index->vias[ref.index];
        return (bool)(touches(&via->box, &search->area)
                      && cp_board_layer_overlap(via->layers, search->layers));
    }
    if (ref.kind == CP_BOARD_KIND_ZONE) {
        const CpBoardZone *zone = &index->zones[ref.index];
        return (bool)(touches(&zone->box, &search->area)
                      && cp_board_layer_overlap(zone->layers, search->layers));
    }
    const CpBoardShape *shape = &index->shapes[ref.index];
    return (bool)(touches(&shape->box, &search->area) && is_on(shape->layer, search->layers));
}

bool cp_board_search_next(const CpBoardIndex *index, const CpBoardSearch *search,
                          CpBoardRef *ref)
{
    CpBoardRef next = {CP_BOARD_KIND_PAD, 0U};
    if (ref->kind >= CP_BOARD_KIND_PAD) {
        next.kind = ref->kind;
        next.index = ref->index + 1U;
    }
    for (int kind = (int)next.kind; kind <= (int)CP_BOARD_KIND_SHAPE; ++kind) {
        next.kind = (CpBoardKind)kind;
        uint32_t count = cp_board_kind_count(index, next.kind);
        while (next.index < count && !matches(index, search, next)) {
            next.index++;
        }
        if (next.index < count) {
            *ref = next;
            return true;
        }
        next.index = 0U;
    }
    return false;
}
