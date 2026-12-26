#include "measure_work.h"
#include <string.h>
#include "text.h"

/* The parts, pins and nets that an obligation names, and what the other nets are
 * for it. */

enum {
    REFERENCE_CAP = 32,
    LETTERS_CAP = 16,
    MISSING_NAMES = 4,
    CASE_BIT = 32
};

/* ---- Parts by UUID ---------------------------------------------------------- */

/* KiCad reads a UUID without a look at the case of its letters. */
static uint32_t uuid_slot(const char *uuid)
{
    uint64_t hash = 14695981039346656037ULL;
    for (size_t i = 0U; uuid[i] != '\0'; ++i) {
        const unsigned char own = (unsigned char)uuid[i];
        const unsigned char letter = own >= (unsigned char)'A' && own <= (unsigned char)'Z'
            ? (unsigned char)(own | CASE_BIT) : own;
        cp_hash_fnv1a_update(&hash, &letter, 1U);
    }
    return (uint32_t)(hash % (uint64_t)CP_MEASURE_PART_SLOTS);
}

static bool part_has_uuid(const CpBoardIndex *index, uint32_t part, const char *uuid)
{
    char own[CP_OBL_UUID_CAP];
    return (bool)(cp_board_text_copy(index, index->footprints[part].source.uuid, own, sizeof own)
                  && cp_hex_equals_ci(own, uuid));
}

void cp_measure_read_parts(CpMeasure *m)
{
    cp_measure_clear(m->part_table, sizeof m->part_table / sizeof m->part_table[0]);
    for (uint32_t i = 0U; i < m->index->counts.footprints; ++i) {
        char uuid[CP_OBL_UUID_CAP];
        if (!cp_board_text_copy(m->index, m->index->footprints[i].source.uuid, uuid, sizeof uuid)
            || uuid[0] == '\0') {
            continue;
        }
        uint32_t slot = uuid_slot(uuid);
        while (m->part_table[slot] != 0U) {
            slot = (slot + 1U) % (uint32_t)CP_MEASURE_PART_SLOTS;
        }
        m->part_table[slot] = i + 1U;
    }
}

/* Return the part, or CP_BOARD_NONE without one or with more than one. */
static uint32_t find_part(const CpMeasure *m, const char *uuid)
{
    uint32_t found = CP_BOARD_NONE;
    uint32_t matches = 0U;
    uint32_t slot = uuid_slot(uuid);
    while (m->part_table[slot] != 0U) {
        if (part_has_uuid(m->index, m->part_table[slot] - 1U, uuid)) {
            found = m->part_table[slot] - 1U;
            matches++;
        }
        slot = (slot + 1U) % (uint32_t)CP_MEASURE_PART_SLOTS;
    }
    return matches == 1U ? found : CP_BOARD_NONE;
}

/* ---- Objects ---------------------------------------------------------------- */

static bool load_pin(const CpMeasure *m, CpMeasureObject *out)
{
    const uint32_t pad = cp_board_pad_find(m->index, out->part, out->object->pin, 0U);
    if (pad == CP_BOARD_NONE) {
        return false;
    }
    out->ref.kind = CP_BOARD_KIND_PAD;
    out->ref.index = pad;
    out->net = m->index->pads[pad].net;
    return true;
}

/* A track, via or zone with this UUID. */
static bool load_copper(const CpMeasure *m, CpMeasureObject *out, CpBoardKind kind)
{
    CpBoardFacts facts;
    if (cp_board_uuid_find(m->index, out->object->uuid, &out->ref) != 1U
        || out->ref.kind != kind || !cp_board_facts(m->index, out->ref, &facts)) {
        return false;
    }
    out->net = facts.net;
    out->part = facts.footprint;
    cp_measure_need_uuid(&m->answer->needs, m->index, facts.source->uuid);
    return true;
}

static bool load_object(const CpMeasure *m, CpMeasureObject *out)
{
    switch (out->object->kind) {
    case CP_OBL_OBJECT_NET:
        out->net = cp_board_net_find(m->index, out->object->name);
        return (bool)(out->net != CP_BOARD_NONE);
    case CP_OBL_OBJECT_PART:
    case CP_OBL_OBJECT_PIN:
        out->part = find_part(m, out->object->uuid);
        out->ref.kind = CP_BOARD_KIND_FOOTPRINT;
        out->ref.index = out->part;
        return (bool)(out->part != CP_BOARD_NONE
                      && (out->object->kind == CP_OBL_OBJECT_PART || load_pin(m, out)));
    case CP_OBL_OBJECT_ZONE:
        return load_copper(m, out, CP_BOARD_KIND_ZONE);
    case CP_OBL_OBJECT_TRACK:
        return load_copper(m, out, CP_BOARD_KIND_TRACK);
    case CP_OBL_OBJECT_VIA:
        return load_copper(m, out, CP_BOARD_KIND_VIA);
    case CP_OBL_OBJECT_SYMBOL:
    case CP_OBL_OBJECT_SYMBOL_PIN:
    case CP_OBL_OBJECT_KIND_COUNT:
    default:
        return false;
    }
}

/* Forget what the nets were for the obligation before. */
static void clear_kinds(CpMeasure *m)
{
    for (uint32_t i = 0U; i < m->net_kind_count; ++i) {
        m->net_kinds[m->net_kind_list[i]] = (uint8_t)CP_MEASURE_NET_UNKNOWN;
    }
    m->net_kind_count = 0U;
}

/* A net gets a kind one time. */
static void set_kind(CpMeasure *m, uint32_t net, CpMeasureNetKind kind)
{
    if (net < m->index->net_count && m->net_kinds[net] == (uint8_t)CP_MEASURE_NET_UNKNOWN) {
        m->net_kinds[net] = (uint8_t)kind;
        m->net_kind_list[m->net_kind_count] = net;
        m->net_kind_count++;
    }
}

static void set_part_nets(CpMeasure *m, uint32_t part)
{
    const CpBoardFootprint *footprint = &m->index->footprints[part];
    for (uint32_t i = 0U; i < footprint->pad_count; ++i) {
        set_kind(m, m->index->pads[footprint->first_pad + i].net, CP_MEASURE_NET_OWN);
    }
}

/* The nets that the obligation must stay away from are signals, also if another
 * object has the same net. */
static void set_kinds(CpMeasure *m)
{
    for (uint32_t i = 0U; cp_measure_object_next(m, 1U << CP_OBL_ROLE_AWAY_FROM, &i); ++i) {
        set_kind(m, m->objects[i].net, CP_MEASURE_NET_SIGNAL);
    }
    for (uint32_t i = 0U; i < m->object_count; ++i) {
        const CpMeasureObject *object = &m->objects[i];
        if (!object->found) {
            continue;
        }
        set_kind(m, object->net, CP_MEASURE_NET_OWN);
        if (object->object->kind == CP_OBL_OBJECT_PART
            && object->object->role == CP_OBL_ROLE_SUBJECT) {
            set_part_nets(m, object->part);
        }
    }
}

/* These rules say themselves which copper of the reference net they read. */
static bool reads_reference(CpOblRuleId rule)
{
    bool reads = false;
    switch (rule) {
    case CP_OBL_DECOUPLING_PIN_DISTANCE:
    case CP_OBL_DECOUPLING_LOOP_INDUCTANCE:
    case CP_OBL_DECOUPLING_OWN_GROUND_VIA:
    case CP_OBL_DECOUPLING_THIN_CONNECTION:
    case CP_OBL_CRITICAL_SPACING:
    case CP_OBL_PROTECTION_CONNECTOR_DISTANCE:
    case CP_OBL_PROTECTION_GROUND_VIA_DISTANCE:
        reads = true;
        break;
    default:
        break;
    }
    return reads;
}

/* A track or via without a net is not in the text of a net, so the answer needs its place. */
static void read_free_object(CpMeasure *m, CpBoardRef ref)
{
    const CpBoardLayerSet all = {{UINT64_MAX, UINT64_MAX}};
    CpBoardFacts facts;
    if (ref.kind == CP_BOARD_KIND_ZONE) {
        cp_measure_reads(m, (unsigned)CP_MEASURE_READ_ZONES);
    } else if (cp_board_facts(m->index, ref, &facts)) {
        cp_measure_reads_area(m, all, facts.box);
    }
}

/* The answer ends if one of the objects changes. A part that is not there can come
 * back, and a second part can get the UUID of the first one. */
static void read_object(CpMeasure *m, const CpMeasureObject *object)
{
    if (!object->found) {
        m->answer->value.object_missing = true;
        cp_measure_reads(m, (unsigned)CP_MEASURE_READ_ALL);
    } else if (object->object->kind != CP_OBL_OBJECT_NET && object->part != CP_BOARD_NONE) {
        cp_measure_reads_part(m, object->part);
    } else if (object->object->kind == CP_OBL_OBJECT_NET
               && object->object->role == CP_OBL_ROLE_REFERENCE
               && reads_reference(m->item->rule)) {
        cp_measure_reads_pins(m, object->net);
    } else if (object->net == CP_BOARD_NONE) {
        read_free_object(m, object->ref);
    } else {
        cp_measure_reads_net(m, object->net);
    }
}

/* Name the first objects that are not on the board. The label of an object can be empty. */
static void say_missing(CpMeasure *m)
{
    uint32_t missing = 0U;
    for (uint32_t i = 0U; i < m->object_count; ++i) {
        const CpOblObject *object = m->objects[i].object;
        if (m->objects[i].found) {
            continue;
        }
        missing++;
        if (missing <= (uint32_t)MISSING_NAMES && object != NULL) {
            const bool named = (bool)(object->name != NULL && object->name[0] != '\0');
            cp_measure_say(m, object->kind == CP_OBL_OBJECT_NET ? "The net " : "The object ");
            cp_measure_say_name(m, named ? object->name : object->uuid);
            cp_measure_say(m, " is not on the board.");
        }
    }
    if (missing > (uint32_t)MISSING_NAMES) {
        cp_measure_say_count(m, missing - (uint32_t)MISSING_NAMES, "other object");
        cp_measure_say(m, missing == (uint32_t)MISSING_NAMES + 1U ? " is not there."
                                                                  : " are not there.");
    }
}

void cp_measure_load_objects(CpMeasure *m)
{
    m->object_count = 0U;
    clear_kinds(m);
    for (size_t i = 0U; i < m->item->object_count && i < (size_t)CP_MEASURE_OBJECTS; ++i) {
        CpMeasureObject *out = &m->objects[i];
        const CpMeasureObject empty = {
            cp_obl_object(m->set, m->item, i), {CP_BOARD_KIND_NONE, 0U}, CP_BOARD_NONE,
            CP_BOARD_NONE, false, false};
        *out = empty;
        out->found = (bool)(out->object != NULL && load_object(m, out));
        m->object_count++;
        read_object(m, out);
    }
    say_missing(m);
    set_kinds(m);
}

bool cp_measure_object_next(const CpMeasure *m, unsigned roles, uint32_t *i)
{
    while (*i < m->object_count
           && (!m->objects[*i].found
               || (roles & (1U << (unsigned)m->objects[*i].object->role)) == 0U)) {
        (*i)++;
    }
    return (bool)(*i < m->object_count);
}

bool cp_measure_pad_next(const CpMeasure *m, const CpMeasureObject *object, uint32_t *pad)
{
    if (object->part == CP_BOARD_NONE) {
        return false;
    }
    const CpBoardFootprint *part = &m->index->footprints[object->part];
    const uint32_t end = part->first_pad + part->pad_count;
    *pad = *pad < part->first_pad ? part->first_pad : *pad;
    if (object->object->kind == CP_OBL_OBJECT_PIN) {
        *pad = cp_board_pad_find(m->index, object->part, object->object->pin, *pad);
    }
    return (bool)(*pad < end);
}

bool cp_measure_first_of_part(const CpMeasure *m, unsigned roles, uint32_t i)
{
    uint32_t first = 0U;
    bool earlier = false;
    while (!earlier && cp_measure_object_next(m, roles, &first) && first < i) {
        earlier = (bool)(m->objects[first].part == m->objects[i].part);
        first++;
    }
    return (bool)!earlier;
}

const CpMeasureObject *cp_measure_object_first(const CpMeasure *m, CpOblRole role,
                                               CpOblObjectKind kind)
{
    for (uint32_t i = 0U; cp_measure_object_next(m, 1U << (unsigned)role, &i); ++i) {
        if (m->objects[i].object->kind == kind) {
            return &m->objects[i];
        }
    }
    return NULL;
}

uint32_t cp_measure_ground(const CpMeasure *m)
{
    const CpMeasureObject *ground =
        cp_measure_object_first(m, CP_OBL_ROLE_REFERENCE, CP_OBL_OBJECT_NET);
    return ground != NULL ? ground->net : CP_BOARD_NONE;
}

/* ---- Other nets ------------------------------------------------------------- */

/* The letters before the number of a reference: "CN" for "CN12". */
static void reference_letters(const CpMeasure *m, uint32_t part, char out[LETTERS_CAP])
{
    char reference[REFERENCE_CAP];
    size_t len = 0U;
    (void)cp_board_text_copy(m->index, m->index->footprints[part].reference, reference,
                             sizeof reference);
    while (len + 1U < (size_t)LETTERS_CAP
           && ((reference[len] >= 'A' && reference[len] <= 'Z')
               || (reference[len] >= 'a' && reference[len] <= 'z'))) {
        out[len] = reference[len];
        len++;
    }
    out[len] = '\0';
    if (reference[len] < '0' || reference[len] > '9') {
        out[0] = '\0';
    }
}

bool cp_measure_is_fitted(const CpMeasure *m, uint32_t part)
{
    return (bool)(part >= m->index->counts.footprints
                  || (m->index->footprints[part].attributes
                      & (uint32_t)CP_BOARD_FOOTPRINT_DNP) == 0U);
}

bool cp_measure_is_pin(const CpMeasure *m, uint32_t pad)
{
    return cp_measure_is_fitted(m, m->index->pads[pad].footprint);
}

bool cp_measure_reference_is(const CpMeasure *m, uint32_t part, const char *words)
{
    char letters[LETTERS_CAP];
    reference_letters(m, part, letters);
    const size_t len = strlen(letters);
    for (const char *word = words; len > 0U && *word != '\0'; word = strchr(word, ',') + 1) {
        if (strncmp(word, letters, len) == 0 && word[len] == ',') {
            return true;
        }
    }
    return false;
}

/* The other net of a capacitor: a part with two pads and a reference such as C12.
 * CP_BOARD_NONE for each other part. */
static uint32_t across_capacitor(const CpMeasure *m, uint32_t pad)
{
    const uint32_t part = m->index->pads[pad].footprint;
    if (part == CP_BOARD_NONE) {
        return CP_BOARD_NONE;
    }
    const CpBoardFootprint *footprint = &m->index->footprints[part];
    if (footprint->pad_count != 2U || !cp_measure_reference_is(m, part, "C,")) {
        return CP_BOARD_NONE;
    }
    const uint32_t other = footprint->first_pad == pad ? pad + 1U : footprint->first_pad;
    return m->index->pads[other].net;
}

static bool is_supply(const CpMeasure *m, uint32_t net, uint32_t ground)
{
    const CpBoardNet *record = &m->index->nets[net];
    bool power = false;
    bool capacitor = false;
    if (ground == CP_BOARD_NONE) {
        return false;
    }
    /* The pads are the first items of a net. Those of parts that are not fitted count too: a supply does not
     * become a signal because its load is not there. */
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        const uint32_t pad = m->index->net_items[record->first_item + i].index;
        const uint32_t other = across_capacitor(m, pad);
        if (other != CP_BOARD_NONE && other != net && other != ground) {
            return false;
        }
        capacitor = (bool)(capacitor || other == ground);
        power = (bool)(power || cp_board_text_is(m->index, m->index->pads[pad].pin_type,
                                                 "power_in"));
    }
    return (bool)(power && capacitor);
}

bool cp_measure_is_supply(CpMeasure *m, uint32_t net)
{
    cp_measure_reads_pins(m, net);
    return (bool)(net < m->index->net_count && is_supply(m, net, cp_measure_ground(m)));
}

CpMeasureNetKind cp_measure_net_kind(CpMeasure *m, uint32_t net)
{
    if (net >= m->index->net_count) {
        return CP_MEASURE_NET_UNKNOWN;
    }
    if (m->net_kinds[net] == (uint8_t)CP_MEASURE_NET_UNKNOWN) {
        cp_measure_reads_pins(m, net);
        set_kind(m, net, is_supply(m, net, cp_measure_ground(m)) ? CP_MEASURE_NET_SUPPLY
                                                                : CP_MEASURE_NET_SIGNAL);
    }
    return (CpMeasureNetKind)m->net_kinds[net];
}
