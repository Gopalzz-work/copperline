#include "measure_isolation.h"
#include "measure_work.h"

/* A zone without a fill gives no result, unless this file has a proof that the zone has no effect.
 *
 * Nobody knows where such a zone has copper. It can join two areas, be an island in a clearance hole, be the
 * plane beneath a trace, or make a barrier narrower. A rule cannot forget one of these cases, because it does not
 * have to look for the zone. Each measurement keeps a list of everything that it read, and an edit there makes its
 * answer old. A new fill of the zone is such an edit. So the zone counts if its new fill makes the answer old.
 *
 * The table in measure_proof.c names for each rule the proof that it can use. A rule without a proof, and a new
 * rule, has no result near such a zone. */

enum {
    BESIDE = 10000000, /* No rule looks farther than this for a plane beside its objects. */
    SUBJECT = 1 << CP_OBL_ROLE_SUBJECT
};

/* The answer is old if this net or part changes. */
static bool has_name(const CpMeasure *m, const CpMeasureStrange *strange)
{
    const CpMeasureNeeds *needs = &m->answer->needs;
    if (strange->net == CP_BOARD_NONE) {
        return false;
    }
    bool found = cp_measure_needs_net(needs, cp_measure_net_name(m->index, strange->net));
    for (uint32_t i = 0U; !found && i < m->index->copper_count; ++i) {
        const CpBoardLayer layer = (CpBoardLayer)i;
        found = (bool)(cp_board_layer_has(strange->layers, layer)
                       && cp_measure_needs_net(needs, cp_measure_layer_name(m->index, strange->net, layer)));
    }
    return found;
}

/* A place that can have copper of a zone, on these layers. */
typedef struct {
    CpBoardLayerSet layers;
    CpBoardBox box;
} Place;

/* The object is at the place. */
static bool touches(const CpMeasure *m, CpBoardRef ref, const Place *place)
{
    CpBoardFacts facts;
    return (bool)(cp_board_facts(m->index, ref, &facts) && cp_board_layer_overlap(facts.layers, place->layers)
                  && cp_measure_boxes_touch(facts.box, place->box));
}

static bool touches_net(const CpMeasure *m, uint32_t net, const Place *place)
{
    const CpBoardNet *record = &m->index->nets[net];
    bool found = false;
    for (uint32_t i = 0U; !found && i < record->item_count; ++i) {
        found = touches(m, m->index->net_items[record->first_item + i], place);
    }
    return found;
}

/* The box is near copper that the obligation names. The ground net is only a reference. */
static bool is_beside(const CpMeasure *m, CpBoardBox box)
{
    const Place place = {{{UINT64_MAX, UINT64_MAX}}, cp_measure_larger_box(box, (int64_t)BESIDE)};
    bool found = false;
    for (uint32_t i = 0U; !found && i < m->object_count; ++i) {
        const CpMeasureObject *object = &m->objects[i];
        if (!object->found || object->object->role == CP_OBL_ROLE_REFERENCE) {
            continue;
        }
        found = (bool)((object->net != CP_BOARD_NONE && touches_net(m, object->net, &place))
                       || touches(m, object->ref, &place)
                       || (object->part != CP_BOARD_NONE
                           && touches(m, (CpBoardRef){CP_BOARD_KIND_FOOTPRINT, object->part}, &place)));
    }
    return found;
}

/* The value is a distance from the named copper, and the box is farther away. New copper of the named net itself can be
 * nearer to the other end. */
static bool is_behind_value(const CpMeasure *m, uint32_t net, CpBoardBox box)
{
    const CpOblMeasurement *value = &m->answer->value;
    const int64_t distance = value->high + value->error;
    return (bool)(m->reach.to_value && distance > m->reach.near && !cp_measure_reach_owns(m, net)
                  && !cp_measure_boxes_touch(cp_measure_larger_box(m->reach.named, distance), box));
}

/* Copper at this place can have an effect on the value. If the rule has no limit for the distance, this is copper
 * near the named copper. */
static bool is_near_box(const CpMeasure *m, const CpMeasureStrange *zone, CpBoardBox box)
{
    CpMeasureStrange place = *zone;
    place.box = box;
    if (m->reach.near < 0) {
        return is_beside(m, box);
    }
    return (bool)(cp_measure_in_reach(m, &place) && !is_behind_value(m, zone->net, box));
}

/* The plane layers of the zone on which its net has no filled zone now. */
static CpBoardLayerSet new_layers(const CpMeasure *m, const CpMeasureStrange *zone)
{
    CpBoardLayerSet layers = cp_measure_layer_set((uint32_t)zone->layers.bits[0] & cp_measure_plane_bits(m));
    for (uint32_t i = 0U; i < m->index->counts.zones; ++i) {
        const CpBoardZone *other = &m->index->zones[i];
        for (uint32_t k = 0U; other->net == zone->net && k < other->fill_count; ++k) {
            const CpBoardLayer layer = m->index->polygons[other->first_polygon + other->outline_count + k].layer;
            layers.bits[layer / 64U] &= ~(1ULL << (layer % 64U));
        }
    }
    return layers;
}

/* A net is a plane on a plane layer only if it has a filled zone there. So with the first one, all its copper on this
 * layer counts, for example a filled drawing far from the zone. */
static bool has_new_plane(const CpMeasure *m, const CpMeasureStrange *zone)
{
    const Place place = {new_layers(m, zone), {{INT32_MIN, INT32_MIN}, {INT32_MAX, INT32_MAX}}};
    const bool planes = (bool)((m->answer->needs.reads & (unsigned)CP_MEASURE_READ_ZONES) != 0U);
    const CpBoardNet *record = planes && zone->net != CP_BOARD_NONE ? &m->index->nets[zone->net] : NULL;
    bool found = false;
    for (uint32_t i = 0U; record != NULL && !found && i < record->item_count; ++i) {
        const CpBoardRef ref = m->index->net_items[record->first_item + i];
        CpBoardFacts facts;
        found = (bool)(touches(m, ref, &place) && cp_board_facts(m->index, ref, &facts)
                       && is_near_box(m, zone, facts.box));
    }
    return found;
}

/* The zone is too far away for the value. */
static bool is_far(const CpMeasure *m, const CpMeasureStrange *zone)
{
    return (bool)(!(m->reach.near < 0 && has_name(m, zone)) && !is_near_box(m, zone, zone->box)
                  && !has_new_plane(m, zone));
}

/* The zone is not farther from the nets of the subjects than the value, on one of their layers. These rules compare
 * the signals only. */
static bool is_near(CpMeasure *m, const CpMeasureStrange *zone)
{
    const CpOblMeasurement *value = &m->answer->value;
    if (!value->has_value) {
        return true;
    }
    const Place place = {zone->layers, cp_measure_larger_box(zone->box, value->high + value->error)};
    bool found = false;
    for (uint32_t i = 0U; !found && cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        const uint32_t net = m->objects[i].net;
        if (net != CP_BOARD_NONE && net == zone->net) {
            return true; /* It can be nearer to the other nets. */
        }
        found = (bool)(net != CP_BOARD_NONE && touches_net(m, net, &place));
    }
    return (bool)(found && (zone->net == CP_BOARD_NONE
                            || cp_measure_net_kind(m, zone->net) == CP_MEASURE_NET_SIGNAL));
}

static bool counts(CpMeasure *m, const CpMeasureStrange *zone, CpMeasureZoneProof proof)
{
    const unsigned all = (unsigned)CP_MEASURE_READ_ZONES | (unsigned)CP_MEASURE_READ_ALL;
    const bool own = (bool)(zone->read || has_name(m, zone));
    switch (proof) {
    case CP_MEASURE_ZONE_NOTHING:
        return false;
    case CP_MEASURE_ZONE_LAYERS:
        return (bool)!cp_measure_planes_certain(m);
    case CP_MEASURE_ZONE_SIDES:
        return cp_iso_zone_counts(m, zone);
    case CP_MEASURE_ZONE_NETS:
        return (bool)(own && cp_measure_in_reach(m, zone));
    case CP_MEASURE_ZONE_NAMES:
        return (bool)((zone->named || has_name(m, zone)) && cp_measure_in_reach(m, zone));
    case CP_MEASURE_ZONE_DISTANCE:
        return is_near(m, zone);
    case CP_MEASURE_ZONE_COUNTS:
    default:
        return (bool)((own || (m->answer->needs.reads & all) != 0U) && !is_far(m, zone));
    }
}

bool cp_measure_is_unfilled(const CpMeasureStrange *strange)
{
    return (bool)(strange->kind == (unsigned)CP_MEASURE_STRANGE_OPEN && strange->ref.kind == CP_BOARD_KIND_ZONE);
}

bool cp_measure_zones_count(CpMeasure *m, CpMeasureZoneProof proof)
{
    bool started = false;
    bool found = false;
    for (uint32_t i = 0U; !found && i < m->stranges.count; ++i) {
        const CpMeasureStrange *zone = &m->stranges.list[i];
        if (!cp_measure_is_unfilled(zone)) {
            continue;
        }
        if (!started && proof == CP_MEASURE_ZONE_SIDES) {
            cp_iso_zones_start(m);
        }
        started = true;
        found = counts(m, zone, proof);
    }
    return found;
}
