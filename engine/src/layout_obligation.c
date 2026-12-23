#include "layout_obligation.h"
#include "layout_obligation_file.h"
#include "layout_obligation_json.h"
#include "text.h"

static bool refuse(CpError *error, const char *reason, const char *message)
{
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", reason, message,
        "Correct the request and send it again. Nothing was changed.");
    return false;
}

static bool gate(CpError *error, const char *message)
{
    cp_error_set(error, CP_STATUS_GATE, "human_gate", "engineer_required",
        message,
        "Dispute the obligation with a reason, or ask an engineer to sign the decision.");
    return false;
}

void cp_obl_init(CpOblSet *set)
{
    if (set != NULL) {
        /* The counts say what is valid, so the large lists stay as they are. */
        cp_zero_bytes(set->slots, sizeof set->slots);
        set->count = 0U;
        set->object_count = 0U;
        set->limit_count = 0U;
        set->input_count = 0U;
        set->decision_count = 0U;
        set->adoption = 0U;
        set->next = 1U;
        set->missing = 0U;
        set->derived = 0U;
        set->deriving = false;
        set->change++; /* No old result counts for the new content. */
        set->adopted_hash = 0U;
        set->names_used = 0U;
        set->profile_id[0] = '\0';
        set->profile_revision[0] = '\0';
    }
}

size_t cp_obl_find(const CpOblSet *set, uint32_t number)
{
    size_t low = 0U;
    size_t high = set->count;
    /* The numbers are in rising order. */
    while (low < high) {
        size_t middle = low + ((high - low) / 2U);
        if (set->items[middle].number < number) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    return low < set->count && set->items[low].number == number ? low
                                                                : set->count;
}

const CpOblObject *cp_obl_object(const CpOblSet *set, const CpObligation *item,
                                 size_t index)
{
    return index < item->object_count
        ? &set->objects[item->first_object + index] : NULL;
}

bool cp_obl_id(uint32_t number, char *out, size_t cap)
{
    CpText text;
    cp_text_init(&text, out, cap);
    cp_text_add(&text, "OB-");
    for (uint32_t limit = 100U; limit > number && limit > 1U; limit /= 10U) {
        cp_text_char(&text, '0');
    }
    cp_text_uint(&text, (unsigned long long)number);
    return (bool)!text.failed;
}

static bool needs_path(CpOblObjectKind kind)
{
    return (bool)(kind == CP_OBL_OBJECT_SYMBOL
                  || kind == CP_OBL_OBJECT_SYMBOL_PIN);
}

static bool needs_uuid(CpOblObjectKind kind)
{
    return (bool)(kind != CP_OBL_OBJECT_NET && !needs_path(kind));
}

static bool needs_pin(CpOblObjectKind kind)
{
    return (bool)(kind == CP_OBL_OBJECT_PIN
                  || kind == CP_OBL_OBJECT_SYMBOL_PIN);
}

static bool uuid_valid(const char *uuid)
{
    for (size_t i = 0U; i < 36U; ++i) {
        char c = uuid[i];
        bool dash = (bool)(i == 8U || i == 13U || i == 18U || i == 23U);
        bool hex = (bool)((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'));
        if (dash ? c != '-' : !hex) {
            return false;
        }
    }
    return true;
}

/* One or more UUIDs, each after a slash. */
static bool path_valid(const char *path)
{
    size_t at = 0U;
    if (path == NULL) {
        return false;
    }
    while (path[at] == '/' && at + 37U < (size_t)CP_OBL_NET_CAP
           && uuid_valid(&path[at + 1U])) {
        at += 37U;
    }
    return (bool)(at > 0U && path[at] == '\0');
}

static const char *text_or_empty(const char *text)
{
    return text == NULL ? "" : text;
}

static bool object_valid(const CpOblObject *object)
{
    if ((size_t)object->kind >= (size_t)CP_OBL_OBJECT_KIND_COUNT
        || (size_t)object->role >= (size_t)CP_OBL_ROLE_COUNT) {
        return false;
    }
    bool pin = needs_pin(object->kind);
    bool net = (bool)(object->kind == CP_OBL_OBJECT_NET);
    bool known = needs_uuid(object->kind)
        ? (bool)(uuid_valid(object->uuid) && object->uuid[36] == '\0')
        : (bool)(object->uuid[0] == '\0');
    known = (bool)(known && (needs_path(object->kind)
        ? path_valid(object->path) : text_or_empty(object->path)[0] == '\0'));
    return (bool)(known
        && cp_obl_text_valid(object->pin, sizeof object->pin, pin)
        && (pin || object->pin[0] == '\0')
        && cp_obl_text_valid(object->name, (size_t)CP_OBL_NET_CAP, net));
}

static bool same_name(const char *left, const char *right)
{
    for (size_t i = 0U; i < (size_t)CP_OBL_NET_CAP; ++i) {
        if (left[i] != right[i]) {
            return false;
        }
        if (left[i] == '\0') {
            return true;
        }
    }
    return false;
}

/* The name of an object other than a net is a label, so it is not compared. */
static bool same_object(const CpOblObject *left, const CpOblObject *right)
{
    return (bool)(left->kind == right->kind && left->role == right->role
                  && cp_text_is(left->uuid, right->uuid)
                  && cp_text_is(left->pin, right->pin)
                  && same_name(text_or_empty(left->path),
                               text_or_empty(right->path))
                  && (left->kind != CP_OBL_OBJECT_NET
                      || same_name(left->name, right->name)));
}

/* FNV-1a changes only a few bits for another last character. In a sum, such
 * small differences of two objects, for example the next pin and the next net,
 * cancel each other. This step (the last one of MurmurHash3) changes all bits
 * and gives different results for different values. */
static uint64_t mix(uint64_t hash)
{
    hash ^= hash >> 33U;
    hash *= UINT64_C(0xFF51AFD7ED558CCD);
    hash ^= hash >> 33U;
    hash *= UINT64_C(0xC4CEB9FE1A85EC53);
    hash ^= hash >> 33U;
    return hash;
}

/* The order of the objects does not change the key. A UUID and each part of a
 * path have a fixed length, and a pin is shorter than one part of a path, so the
 * texts need no mark between them. */
static uint64_t draft_key(const CpOblDraft *draft)
{
    uint64_t key = mix((uint64_t)draft->rule);
    if (draft->rule == CP_OBL_GENERAL_PERSON_CHECK) {
        uint64_t hash = UINT64_C(14695981039346656037);
        cp_hash_fnv1a_text(&hash, draft->statement);
        key += mix(hash);
    }
    for (size_t i = 0U; i < draft->object_count; ++i) {
        const CpOblObject *object = &draft->objects[i];
        uint64_t hash = UINT64_C(14695981039346656037);
        unsigned char kinds[4] = {(unsigned char)object->kind,
                                  (unsigned char)object->role,
                                  (unsigned char)(object->rank & 0xFFU),
                                  (unsigned char)(object->rank >> 8U)};
        cp_hash_fnv1a_update(&hash, kinds, sizeof kinds);
        cp_hash_fnv1a_text(&hash, object->uuid);
        cp_hash_fnv1a_text(&hash, object->pin);
        cp_hash_fnv1a_text(&hash, text_or_empty(object->path));
        cp_hash_fnv1a_text(&hash, object->kind == CP_OBL_OBJECT_NET
            ? object->name : "");
        key += mix(hash);
    }
    return key;
}

/* The position of the object in the list, or count. */
static size_t find_object(const CpOblObject *list, size_t count,
                          const CpOblObject *object)
{
    for (size_t i = 0U; i < count; ++i) {
        if (same_object(&list[i], object)) {
            return i;
        }
    }
    return count;
}

/* No list has an object two times, so equal counts and this are sufficient. */
static bool same_item(const CpOblSet *set, const CpObligation *item,
                      const CpOblDraft *draft)
{
    const CpOblObject *list = &set->objects[item->first_object];
    bool same = (bool)(item->rule == draft->rule
                       && item->object_count == draft->object_count
                       && (item->rule != CP_OBL_GENERAL_PERSON_CHECK
                           || cp_text_is(item->statement, draft->statement)));
    for (size_t k = 0U; same && k < draft->object_count; ++k) {
        size_t at = find_object(list, item->object_count, &draft->objects[k]);
        same = (bool)(at < item->object_count
                      && list[at].rank == draft->objects[k].rank);
    }
    return same;
}

/* Return the slot of the item with this key, or the first empty slot. A slot
 * has the position + 1. At least half of the slots are empty. No two items have
 * the same key, so equal keys do not make the search slow. */
static size_t find_slot(const CpOblSet *set, uint64_t key)
{
    size_t slot = (size_t)((key ^ (key >> 32U)) & (uint64_t)(CP_OBL_SLOTS - 1));
    for (size_t i = 0U; i < (size_t)CP_OBL_SLOTS; ++i) {
        size_t position = set->slots[slot];
        if (position == 0U || set->items[position - 1U].key == key) {
            break;
        }
        slot = (slot + 1U) & (size_t)(CP_OBL_SLOTS - 1);
    }
    return slot;
}

/* index is the position of the equal obligation, or the number of them. */
static bool find_same(const CpOblSet *set, const CpOblDraft *draft,
                      uint64_t key, size_t *index, CpError *error)
{
    size_t position = set->slots[find_slot(set, key)];
    *index = position == 0U ? set->count : position - 1U;
    return position == 0U || same_item(set, &set->items[*index], draft)
        ? true
        : refuse(error, "key_collision",
            "Another obligation has the same 64-bit key. This does not occur by chance, so examine the names of the objects.");
}

enum {
    SUBJECT_ROLE = 1U << CP_OBL_ROLE_SUBJECT
};

static bool is_line(const CpOblObject *object)
{
    return (bool)(object->kind == CP_OBL_OBJECT_NET
                  && object->role == CP_OBL_ROLE_SUBJECT);
}

static bool is_pair(const CpOblRule *rule)
{
    return (bool)(rule->family == CP_OBL_FAMILY_PAIR
                  || rule->id == CP_OBL_MATCHING_PAIR_SKEW
                  || rule->id == CP_OBL_IMPEDANCE_DIFFERENTIAL);
}

/* lines is the number of nets as subjects. */
static bool rank_valid(const CpOblRule *rule, const CpOblObject *object,
                       size_t lines)
{
    if (rule->id == CP_OBL_DECOUPLING_VALUE_ORDER
        && object->role == CP_OBL_ROLE_SUBJECT) {
        return (bool)(object->rank > 0U);
    }
    if (is_pair(rule) && lines > 2U && is_line(object)) {
        return (bool)(object->rank == 1U || object->rank == 2U);
    }
    return (bool)(object->rank == 0U);
}

static bool objects_valid(const CpOblRule *rule, const CpOblDraft *draft,
                          CpError *error)
{
    unsigned roles = rule->board_wide ? SUBJECT_ROLE : 0U;
    size_t references = 0U;
    size_t lines = 0U;
    unsigned ranks = 0U;
    if (draft->object_count > (size_t)CP_OBL_OBJECTS_EACH
        || (draft->object_count > 0U && draft->objects == NULL)) {
        return refuse(error, "limit_exceeded",
            "One obligation can have at most 64 objects.");
    }
    for (size_t i = 0U; i < draft->object_count; ++i) {
        if (is_line(&draft->objects[i])) {
            ++lines;
            ranks |= draft->objects[i].rank == 2U ? 2U : 1U;
        }
    }
    if (is_pair(rule) && lines > 2U && ranks != 3U) {
        return refuse(error, "invalid_rank",
            "A pair with more than two nets needs nets with rank 1 and nets with rank 2.");
    }
    for (size_t i = 0U; i < draft->object_count; ++i) {
        const CpOblObject *object = &draft->objects[i];
        if (!object_valid(object)) {
            return refuse(error, "invalid_object",
                "A net needs its name, with at most 1023 bytes. A symbol needs its path, and each other object its KiCad UUID, in small letters. A pin needs its number.");
        }
        if (!rank_valid(rule, object, lines)) {
            return refuse(error, "invalid_rank",
                "Each capacitor of decoupling.value_order needs its rank, from 1 for the nearest. In a pair with more than two nets, the rank is the line, 1 or 2. No other object has one.");
        }
        if (find_object(draft->objects, i, object) < i) {
            return refuse(error, "duplicate_object",
                "The obligation has the same object two times.");
        }
        roles |= 1U << (unsigned)object->role;
        references += object->role == CP_OBL_ROLE_REFERENCE ? 1U : 0U;
    }
    if ((roles & SUBJECT_ROLE) == 0U) {
        return refuse(error, "missing_subject",
            "The obligation does not name what the rule measures.");
    }
    if ((roles & rule->roles) != rule->roles
        || (rule->family == CP_OBL_FAMILY_ISOLATION && references != 2U)) {
        return refuse(error, "missing_role",
            "The rule needs an object with another role, such as the pin that a part serves or the ground net. An isolation needs one reference for each side.");
    }
    return true;
}

static bool stated_valid(const CpOblRule *rule, const CpOblStated *stated,
                         CpError *error)
{
    if ((size_t)stated->source >= (size_t)CP_OBL_SOURCE_PROFILE) {
        return refuse(error, "invalid_source",
            "A limit comes from a data sheet, the handoff or a calculation. The layout profile adds its own limits.");
    }
    if (stated->stackup != 0U && stated->source != CP_OBL_SOURCE_CALCULATION) {
        return refuse(error, "invalid_limit",
            "Only a calculated limit depends on the stackup.");
    }
    if (rule->id == CP_OBL_IMPEDANCE_TRACE_WIDTH && stated->stackup == 0U
        && stated->source == CP_OBL_SOURCE_CALCULATION) {
        return refuse(error, "missing_stackup",
            "A calculated width for an impedance needs the stackup of the calculation.");
    }
    if (!cp_obl_limit_valid(rule, &stated->limit)) {
        return refuse(error, "invalid_limit",
            "The limit does not agree with the bound or the quantity of the rule.");
    }
    return cp_obl_evidence_valid(stated->evidence) ? true
        : refuse(error, "missing_evidence",
            "Name the document and the page, or the calculation. Copperline does not accept a limit without a source.");
}

static bool input_valid(const CpOblRule *rule, const CpOblInput *input,
                        CpError *error)
{
    size_t kind = (size_t)input->kind;
    if (kind >= (size_t)CP_OBL_INPUT_COUNT
        || (rule->inputs & (1U << (unsigned)kind)) == 0U) {
        return refuse(error, "invalid_input_kind",
            "The checker of this rule does not use this input.");
    }
    if ((size_t)input->source >= (size_t)CP_OBL_SOURCE_PROFILE
        || !cp_obl_evidence_valid(input->evidence)
        || !cp_obl_text_valid(input->op_case, sizeof input->op_case, true)) {
        return refuse(error, "missing_evidence",
            "An input needs its operating case, and the document and the page or the calculation.");
    }
    return cp_obl_value_valid(input->kind, input->value) ? true
        : refuse(error, "invalid_value", "The input is outside the range.");
}

static bool repeated_limit(const CpOblDraft *draft, bool keep)
{
    bool repeated = false;
    for (size_t i = 0U; i < draft->limit_count; ++i) {
        const CpOblStated *limit = &draft->limits[i];
        for (size_t k = 0U; k < i; ++k) {
            const CpOblStated *other = &draft->limits[k];
            repeated = (bool)(repeated
                || (limit->source == other->source
                    && (!keep || limit->origin == other->origin)
                    && cp_text_is(limit->evidence, other->evidence)));
        }
    }
    return repeated;
}

static size_t name_size(const char *name)
{
    size_t len = 0U;
    while (name != NULL && len < (size_t)CP_OBL_NET_CAP && name[len] != '\0') {
        len++;
    }
    return len + 1U;
}

static size_t names_size(const CpOblDraft *draft)
{
    size_t names = 0U;
    for (size_t i = 0U; i < draft->object_count; ++i) {
        names += name_size(draft->objects[i].name)
            + name_size(draft->objects[i].path);
    }
    return names;
}

/* The writer needs at most three bytes for one byte of a name. With all other
 * texts, the line of the file is then never too long for a load. */
static bool names_fit(const CpOblDraft *draft, CpError *error)
{
    return names_size(draft) <= (size_t)CP_OBL_NAMES_EACH ? true
        : refuse(error, "limit_exceeded",
              "The names and the paths of the objects of one obligation have at most 65536 bytes.");
}

static bool draft_valid(const CpOblRule *rule, const CpOblDraft *draft,
                        CpError *error)
{
    if (rule == NULL || (size_t)draft->origin >= (size_t)CP_OBL_ORIGIN_COUNT) {
        return refuse(error, "unknown_rule", "Copperline has no such rule.");
    }
    if (!cp_obl_text_valid(draft->statement, (size_t)CP_OBL_TEXT_CAP, true)
        || !cp_obl_text_valid(draft->match, (size_t)CP_OBL_TEXT_CAP, true)) {
        return refuse(error, "invalid_text",
            "State the obligation and the reason for it, each in at most 255 bytes.");
    }
    if (draft->limit_count > (size_t)CP_OBL_LIMITS_EACH
        || (draft->limit_count > 0U && draft->limits == NULL)) {
        return refuse(error, "limit_exceeded",
            "One obligation can have at most eight stated limits.");
    }
    for (size_t i = 0U; i < draft->limit_count; ++i) {
        if (!stated_valid(rule, &draft->limits[i], error)) {
            return false;
        }
    }
    if (draft->input_count > (size_t)CP_OBL_INPUTS_EACH
        || (draft->input_count > 0U && draft->inputs == NULL)) {
        return refuse(error, "limit_exceeded",
            "One obligation can have at most six inputs.");
    }
    for (size_t i = 0U; i < draft->input_count; ++i) {
        if (!input_valid(rule, &draft->inputs[i], error)) {
            return false;
        }
    }
    return (bool)(objects_valid(rule, draft, error)
                  && names_fit(draft, error));
}

/* Two inputs of one kind and origin would hide each other. */
static bool inputs_unique(const CpOblDraft *draft, bool keep)
{
    bool unique = true;
    for (size_t i = 0U; i < draft->input_count; ++i) {
        const CpOblInput *input = &draft->inputs[i];
        for (size_t k = 0U; k < i; ++k) {
            const CpOblInput *other = &draft->inputs[k];
            unique = (bool)(unique && (input->kind != other->kind
                || (keep && input->origin != other->origin)));
        }
    }
    return unique;
}

static bool values_unique(const CpOblDraft *draft, bool keep, CpError *error)
{
    if (repeated_limit(draft, keep)) {
        return refuse(error, "duplicate_limit",
            "Two limits have the same source and evidence.");
    }
    return inputs_unique(draft, keep) ? true
        : refuse(error, "duplicate_input",
              "The obligation has two inputs of the same kind from the same origin.");
}

static bool has_room(const CpOblSet *set, const CpOblDraft *draft,
                     CpError *error)
{
    return set->count < (size_t)CP_OBL_MAX_OBLIGATIONS
            && set->next < (uint32_t)CP_OBL_NUMBER_MAX
            && draft->object_count
                <= (size_t)CP_OBL_MAX_OBJECTS - set->object_count
            && draft->limit_count
                <= (size_t)CP_OBL_MAX_LIMITS - set->limit_count
            && draft->input_count
                <= (size_t)CP_OBL_MAX_INPUTS - set->input_count
            && names_size(draft) <= sizeof set->names - set->names_used
        ? true
        : refuse(error, "limit_exceeded",
            "The project has the largest permitted number of obligations.");
}

static const char *store_name(CpOblSet *set, const char *text)
{
    size_t size = name_size(text);
    char *name = &set->names[set->names_used];
    for (size_t i = 0U; i + 1U < size; ++i) {
        name[i] = text[i];
    }
    name[size - 1U] = '\0';
    set->names_used += size;
    return name;
}

static void store_object(CpOblSet *set, const CpOblObject *object)
{
    CpOblObject *stored = &set->objects[set->object_count];
    *stored = *object;
    stored->name = store_name(set, object->name);
    stored->path = store_name(set, object->path);
    set->object_count++;
}

/* A changed obligation is not what the engineer decided on. */
static void content_changed(CpOblSet *set, const CpObligation *item)
{
    for (size_t i = 0U; i < (size_t)CP_OBL_DECISION_COUNT; ++i) {
        if (item->decisions[i] > 0U) {
            set->decisions[item->decisions[i] - 1U].proven = false;
        }
    }
    set->change++;
}

/* An engineer decided for one design. The reasons, and the values of an agent,
 * can depend on parts that the obligation does not name. */
static void end_design(CpOblSet *set)
{
    set->derived = 0U;
    set->change++;
    for (size_t i = 0U; i < set->decision_count; ++i) {
        CpOblDecision *decision = &set->decisions[i];
        if (decision->kind != CP_OBL_DECISION_ADOPT) {
            decision->proven = false;
        }
    }
}

/* Only a round says what the objects of the current design are. Another
 * identity outside a round leaves the set without a design. */
static bool put_identity(CpOblSet *set, const CpObligation *item,
                         // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
                         size_t index, uint64_t identity)
{
    CpOblObject *object = &set->objects[item->first_object + index];
    bool changed = (bool)(object->identity != identity);
    object->identity = identity;
    if (changed && !set->deriving && set->derived != 0U) {
        end_design(set);
    }
    return changed;
}

/* The bytes that the new labels of the design need. A label that is not longer
 * takes the place of the old one. */
static size_t label_room(const CpOblSet *set, const CpObligation *item,
                         const CpOblDraft *draft)
{
    size_t room = 0U;
    for (size_t i = 0U; i < draft->object_count; ++i) {
        const CpOblObject *list = &set->objects[item->first_object];
        size_t at = find_object(list, item->object_count, &draft->objects[i]);
        size_t size = name_size(draft->objects[i].name);
        room += at < item->object_count && size > name_size(list[at].name)
            ? size : 0U;
    }
    return room;
}

/* A part can have a new reference, such as C15 for C12. */
static bool put_label(CpOblSet *set, CpOblObject *object, const char *name)
{
    size_t size = name_size(name);
    if (same_name(object->name, text_or_empty(name))) {
        return false;
    }
    if (size > name_size(object->name)) {
        object->name = store_name(set, name);
        return true;
    }
    char *place = &set->names[object->name - set->names];
    for (size_t i = 0U; i + 1U < size; ++i) {
        place[i] = name[i];
    }
    place[size - 1U] = '\0';
    return true;
}

/* labels: the draft leads, so its labels are those of the current design. */
static bool put_identities(CpOblSet *set, const CpObligation *item,
                           const CpOblDraft *draft, bool labels)
{
    bool changed = false;
    for (size_t i = 0U; i < draft->object_count; ++i) {
        size_t at = find_object(&set->objects[item->first_object],
                                item->object_count, &draft->objects[i]);
        if (at >= item->object_count) {
            continue;
        }
        CpOblObject *object = &set->objects[item->first_object + at];
        bool moved = put_identity(set, item, at, draft->objects[i].identity);
        bool renamed = (bool)(labels
                              && put_label(set, object, draft->objects[i].name));
        changed = (bool)(changed || moved || renamed);
    }
    return changed;
}

/* The handoff knows more than the recognition, and that more than an agent. */
static int origin_rank(CpOblOrigin origin)
{
    if (origin == CP_OBL_ORIGIN_HANDOFF) {
        return 2;
    }
    return origin == CP_OBL_ORIGIN_ENGINE ? 1 : 0;
}

static bool same_limit(const CpOblStated *one, const CpOblStated *two)
{
    const CpOblLimit *left = &one->limit;
    const CpOblLimit *right = &two->limit;
    return (bool)(one->stackup == two->stackup && left->scale == right->scale
                  && left->has_min == right->has_min
                  && left->has_max == right->has_max
                  && left->min == right->min && left->max == right->max);
}

static bool same_place(const CpOblStated *left, const CpOblStated *right)
{
    return (bool)(left->source == right->source && left->origin == right->origin
                  && cp_text_is(left->evidence, right->evidence));
}

/* Return the position in the limits of the item, or their number. */
static size_t find_limit(const CpOblSet *set, const CpObligation *item,
                         const CpOblStated *stated)
{
    size_t index = 0U;
    while (index < item->limit_count
           && !same_place(&set->limits[item->limits[index]], stated)) {
        index++;
    }
    return index;
}

/* Add a limit, or replace that of the same origin, source and evidence. A limit
 * that was taken back comes back with another value, or if an agent gives it
 * again. */
static bool put_limit(CpOblSet *set, CpObligation *item,
                      const CpOblStated *stated, bool *changed, CpError *error)
{
    size_t index = find_limit(set, item, stated);
    if (index < item->limit_count) {
        CpOblStated *old = &set->limits[item->limits[index]];
        bool again = (bool)(old->withdrawn
                            && stated->origin == CP_OBL_ORIGIN_AGENT);
        if (!same_limit(old, stated) || again) {
            *old = *stated;
            *changed = true;
        }
        return true;
    }
    if (item->limit_count >= (size_t)CP_OBL_LIMITS_EACH
        || set->limit_count >= (size_t)CP_OBL_MAX_LIMITS) {
        return refuse(error, "limit_exceeded",
            "The obligation or the project has the largest permitted number of stated limits.");
    }
    set->limits[set->limit_count] = *stated;
    item->limits[item->limit_count] = set->limit_count;
    item->limit_count++;
    set->limit_count++;
    *changed = true;
    return true;
}

const CpOblInput *cp_obl_input(const CpOblSet *set, const CpObligation *item,
                               CpOblInputKind kind)
{
    const CpOblInput *best = NULL;
    for (size_t i = 0U; i < item->input_count; ++i) {
        const CpOblInput *input = &set->inputs[item->inputs[i]];
        if (input->kind == kind
            && (best == NULL || input->source < best->source
                || (input->source == best->source
                    && origin_rank(input->origin)
                        > origin_rank(best->origin)))) {
            best = input;
        }
    }
    return best;
}

static bool same_input(const CpOblInput *left, const CpOblInput *right)
{
    return (bool)(left->source == right->source && left->value == right->value
                  && cp_text_is(left->op_case, right->op_case)
                  && cp_text_is(left->evidence, right->evidence));
}

/* The place of the input of the same kind and origin, or input_count. */
static size_t find_input(const CpOblSet *set, const CpObligation *item,
                         const CpOblInput *input)
{
    size_t i = 0U;
    while (i < item->input_count
           && (set->inputs[item->inputs[i]].kind != input->kind
               || set->inputs[item->inputs[i]].origin != input->origin)) {
        i++;
    }
    return i;
}

/* Add an input, or replace that of the same kind and origin. */
static bool put_input(CpOblSet *set, CpObligation *item,
                      const CpOblInput *input, bool *changed, CpError *error)
{
    size_t index = find_input(set, item, input);
    if (index < item->input_count) {
        CpOblInput *old = &set->inputs[item->inputs[index]];
        if (!same_input(old, input)) {
            *old = *input;
            *changed = true;
        }
        return true;
    }
    if (item->input_count >= (size_t)CP_OBL_INPUTS_EACH
        || set->input_count >= (size_t)CP_OBL_MAX_INPUTS) {
        return refuse(error, "limit_exceeded",
            "The project has the largest permitted number of inputs.");
    }
    set->inputs[set->input_count] = *input;
    item->inputs[item->input_count] = set->input_count;
    item->input_count++;
    set->input_count++;
    *changed = true;
    return true;
}

/* keep is for a file, where each value has its own origin. */
static bool put_values(CpOblSet *set, CpObligation *item,
                       const CpOblDraft *draft, bool keep, bool *changed,
                       CpError *error)
{
    for (size_t i = 0U; i < draft->limit_count; ++i) {
        CpOblStated stated = draft->limits[i];
        if (!keep) {
            stated.origin = draft->origin;
            stated.withdrawn = false;
        }
        if (!put_limit(set, item, &stated, changed, error)) {
            return false;
        }
    }
    for (size_t i = 0U; i < draft->input_count; ++i) {
        CpOblInput input = draft->inputs[i];
        input.origin = keep ? input.origin : draft->origin;
        if (!put_input(set, item, &input, changed, error)) {
            return false;
        }
    }
    return true;
}

/* Count the limits of the draft that the item does not have. */
static size_t new_limits(const CpOblSet *set, const CpObligation *item,
                         const CpOblDraft *draft)
{
    size_t count = 0U;
    for (size_t i = 0U; i < draft->limit_count; ++i) {
        CpOblStated stated = draft->limits[i];
        stated.origin = draft->origin;
        if (find_limit(set, item, &stated) == item->limit_count) {
            count++;
        }
    }
    return count;
}

/* The engine or the handoff gave this limit before and does not give it now. */
static bool old_limit(const CpOblStated *stated, const CpOblDraft *draft)
{
    if (stated->origin != draft->origin) {
        return false;
    }
    for (size_t i = 0U; i < draft->limit_count; ++i) {
        if (draft->limits[i].source == stated->source
            && cp_text_is(draft->limits[i].evidence, stated->evidence)) {
            return false;
        }
    }
    return true;
}

static bool old_input(const CpOblInput *input, const CpOblDraft *draft)
{
    if (input->origin != draft->origin) {
        return false;
    }
    for (size_t i = 0U; i < draft->input_count; ++i) {
        if (draft->inputs[i].kind == input->kind) {
            return false;
        }
    }
    return true;
}

/* Count the inputs of the draft that need a new place. */
static size_t new_inputs(const CpOblSet *set, const CpObligation *item,
                         const CpOblDraft *draft)
{
    size_t count = 0U;
    for (size_t i = 0U; i < draft->input_count; ++i) {
        CpOblInput input = draft->inputs[i];
        input.origin = draft->origin;
        count += find_input(set, item, &input) == item->input_count ? 1U : 0U;
    }
    return count;
}

static size_t old_limits(const CpOblSet *set, const CpObligation *item,
                         const CpOblDraft *draft)
{
    size_t count = 0U;
    for (size_t i = 0U; i < item->limit_count; ++i) {
        count += old_limit(&set->limits[item->limits[i]], draft) ? 1U : 0U;
    }
    return count;
}

/* Take back what the current design does not give any more. */
static void drop_old(const CpOblSet *set, CpObligation *item,
                     const CpOblDraft *draft, bool *changed)
{
    size_t kept = 0U;
    for (size_t i = 0U; i < item->limit_count; ++i) {
        if (!old_limit(&set->limits[item->limits[i]], draft)) {
            item->limits[kept] = item->limits[i];
            kept++;
        }
    }
    bool fewer = (bool)(kept < item->limit_count);
    item->limit_count = kept;
    kept = 0U;
    for (size_t i = 0U; i < item->input_count; ++i) {
        if (!old_input(&set->inputs[item->inputs[i]], draft)) {
            item->inputs[kept] = item->inputs[i];
            kept++;
        }
    }
    fewer = (bool)(fewer || kept < item->input_count);
    item->input_count = kept;
    item->withdrawn = (bool)(item->withdrawn || fewer);
    *changed = (bool)(*changed || fewer);
}

static void put_text(char out[CP_OBL_TEXT_CAP], const char *text, bool *changed)
{
    if (!cp_text_is(out, text)) {
        (void)cp_copy(out, (size_t)CP_OBL_TEXT_CAP, text);
        *changed = true;
    }
}

static uint8_t origin_bit(CpOblOrigin origin)
{
    return (uint8_t)(1U << (unsigned)origin);
}

/* False in a round before this origin gives the obligation again. Its old texts
 * then do not hide those of another origin: it possibly does not come. */
static bool still_gives(const CpOblSet *set, const CpObligation *item,
                        CpOblOrigin origin)
{
    return (bool)(!set->deriving || (item->given & origin_bit(origin)) != 0U);
}

/* The texts of a draft of the design apply, but not if a better origin gives
 * the obligation too. */
static bool draft_leads(const CpOblSet *set, const CpObligation *item,
                        const CpOblDraft *draft)
{
    return (bool)(draft->origin != CP_OBL_ORIGIN_AGENT
                  && (origin_rank(draft->origin) >= origin_rank(item->origin)
                      || !still_gives(set, item, item->origin)));
}

/* The engine or the handoff describes the current design. */
static void refresh(CpOblSet *set, CpObligation *item, const CpOblDraft *draft,
                    bool *changed)
{
    bool engine = (bool)(draft->origin == CP_OBL_ORIGIN_ENGINE);
    bool higher = (bool)(origin_rank(draft->origin) >= origin_rank(item->origin));
    bool leads = draft_leads(set, item, draft);
    drop_old(set, item, draft, changed);
    if (leads) {
        *changed = (bool)(*changed || item->unconfirmed != draft->unconfirmed);
        item->unconfirmed = draft->unconfirmed;
        put_text(item->statement, draft->statement, changed);
    }
    if (higher) {
        *changed = (bool)(*changed || item->origin != draft->origin);
        item->origin = draft->origin;
    }
    if (engine || (leads && (!item->matched
                             || !still_gives(set, item, CP_OBL_ORIGIN_ENGINE)))) {
        put_text(item->match, draft->match, changed);
    }
    *changed = (bool)(*changed || (engine && !item->matched));
    item->matched = (bool)(item->matched || engine);
}

static bool merge(CpOblSet *set, CpObligation *item, const CpOblDraft *draft,
                  CpError *error)
{
    bool design = (bool)(draft->origin != CP_OBL_ORIGIN_AGENT);
    bool leads = draft_leads(set, item, draft);
    size_t added = new_limits(set, item, draft);
    size_t kept = item->limit_count
        - (design ? old_limits(set, item, draft) : 0U);
    bool changed = (bool)(draft->mandatory && !item->mandatory);
    if (leads && label_room(set, item, draft)
            > sizeof set->names - set->names_used) {
        return refuse(error, "limit_exceeded",
            "The names of the project have the largest permitted size. Save and load the obligations, which frees the old names.");
    }
    if (kept + added > (size_t)CP_OBL_LIMITS_EACH
        || added > (size_t)CP_OBL_MAX_LIMITS - set->limit_count
        || new_inputs(set, item, draft)
            > (size_t)CP_OBL_MAX_INPUTS - set->input_count) {
        return refuse(error, "limit_exceeded",
            "The obligation or the project has the largest permitted number of stated limits or inputs.");
    }
    item->mandatory = (bool)(item->mandatory || draft->mandatory);
    if (design) {
        refresh(set, item, draft, &changed);
    }
    if (!put_values(set, item, draft, false, &changed, error)) {
        return false;
    }
    if (put_identities(set, item, draft, leads) || changed) {
        content_changed(set, item);
    }
    return true;
}

static bool append(CpOblSet *set, const CpOblDraft *draft, bool keep,
                   uint64_t key, CpError *error)
{
    CpObligation *item = &set->items[set->count];
    bool changed = false;
    if (!has_room(set, draft, error)) {
        return false;
    }
    cp_zero_bytes(item, sizeof *item);
    item->number = set->next;
    item->rule = draft->rule;
    item->origin = draft->origin;
    item->mandatory = (bool)(cp_obl_rule(draft->rule)->mandatory
                             || draft->mandatory);
    item->matched = (bool)(draft->origin == CP_OBL_ORIGIN_ENGINE);
    item->unconfirmed = draft->unconfirmed;
    item->key = key;
    item->first_object = set->object_count;
    item->object_count = draft->object_count;
    (void)cp_copy(item->statement, sizeof item->statement, draft->statement);
    (void)cp_copy(item->match, sizeof item->match, draft->match);
    if (!put_values(set, item, draft, keep, &changed, error)) {
        return false;
    }
    for (size_t i = 0U; i < draft->object_count; ++i) {
        store_object(set, &draft->objects[i]);
    }
    set->slots[find_slot(set, key)] = (uint16_t)(set->count + 1U);
    set->count++;
    set->next++;
    set->change++;
    return true;
}

/* A draft of the design outside a round leaves the set without a design. */
static void note_draft(CpOblSet *set, CpObligation *item, CpOblOrigin origin)
{
    item->given = (uint8_t)(item->given | origin_bit(origin));
    if (origin != CP_OBL_ORIGIN_AGENT && !set->deriving
        && set->derived != 0U) {
        end_design(set);
    }
}

bool cp_obl_add_stored(CpOblSet *set, const CpOblDraft *draft, CpError *error)
{
    if (!draft_valid(cp_obl_rule(draft->rule), draft, error)
        || !values_unique(draft, true, error)) {
        return false;
    }
    uint64_t key = draft_key(draft);
    size_t index = 0U;
    if (!find_same(set, draft, key, &index, error)) {
        return false;
    }
    if (index < set->count) {
        return refuse(error, "duplicate_obligation",
            "An earlier obligation has the same rule and objects.");
    }
    return append(set, draft, true, key, error);
}

bool cp_obl_add(CpOblSet *set, const CpOblDraft *draft, uint32_t *number,
                CpError *error)
{
    if (set == NULL || draft == NULL || number == NULL) {
        return refuse(error, "invalid_argument", "The request is empty.");
    }
    if (!draft_valid(cp_obl_rule(draft->rule), draft, error)
        || !values_unique(draft, false, error)) {
        return false;
    }
    uint64_t key = draft_key(draft);
    size_t index = 0U;
    if (!find_same(set, draft, key, &index, error)) {
        return false;
    }
    bool ok = index < set->count
        ? merge(set, &set->items[index], draft, error)
        : append(set, draft, false, key, error);
    if (ok) {
        *number = set->items[index].number;
        note_draft(set, &set->items[index], draft->origin);
    }
    return ok;
}

void cp_obl_derive_begin(CpOblSet *set)
{
    for (size_t i = 0U; i < set->count; ++i) {
        set->items[i].given = 0U;
    }
    set->deriving = true;
    end_design(set);
}

static CpObligation *locate(CpOblSet *set, uint32_t number, CpError *error)
{
    size_t index = set == NULL ? 0U : cp_obl_find(set, number);
    if (set == NULL || index >= set->count) {
        (void)refuse(error, "unknown_obligation",
            "The project has no obligation with this number.");
        return NULL;
    }
    return &set->items[index];
}

enum {
    GIVEN_IDENTITY = 1 << CP_OBL_ORIGIN_COUNT
};

bool cp_obl_derive_identity(CpOblSet *set, uint32_t number,
                            const uint64_t *identities, size_t count,
                            CpError *error)
{
    CpObligation *item = locate(set, number, error);
    bool changed = false;
    if (item == NULL) {
        return false;
    }
    if (count != item->object_count || (count > 0U && identities == NULL)) {
        return refuse(error, "invalid_argument",
            "Give one identity for each object of the obligation.");
    }
    for (size_t i = 0U; i < count; ++i) {
        if (put_identity(set, item, i, identities[i])) {
            changed = true;
        }
    }
    item->given = (uint8_t)(item->given | GIVEN_IDENTITY);
    if (changed) {
        content_changed(set, item);
    }
    return true;
}

/* The design gave this obligation before, and does not give it now. */
static bool leave(CpObligation *item, CpOblOrigin origin)
{
    bool engine = (bool)(origin == CP_OBL_ORIGIN_ENGINE);
    if (engine ? !item->matched : item->origin != origin) {
        return false;
    }
    if (engine) {
        item->matched = false;
    }
    if (item->origin == origin) {
        item->origin = item->matched ? CP_OBL_ORIGIN_ENGINE
                                     : CP_OBL_ORIGIN_AGENT;
    }
    item->withdrawn = true;
    return true;
}

static void forget_identities(CpOblSet *set, const CpObligation *item)
{
    bool changed = false;
    for (size_t i = 0U; item->given == 0U && i < item->object_count; ++i) {
        if (put_identity(set, item, i, 0U)) {
            changed = true;
        }
    }
    if (changed) {
        content_changed(set, item);
    }
}

/* Drop what the engine or the handoff did not give in this round. */
static void end_round(CpOblSet *set, CpObligation *item, CpOblOrigin origin)
{
    CpOblDraft nothing;
    bool changed = false;
    if ((item->given & origin_bit(origin)) != 0U) {
        return;
    }
    cp_zero_bytes(&nothing, sizeof nothing);
    nothing.origin = origin;
    drop_old(set, item, &nothing, &changed);
    if (leave(item, origin) || changed) {
        content_changed(set, item);
    }
}

void cp_obl_derived(CpOblSet *set, uint64_t design_hash)
{
    for (size_t i = 0U; set->deriving && i < set->count; ++i) {
        end_round(set, &set->items[i], CP_OBL_ORIGIN_ENGINE);
        end_round(set, &set->items[i], CP_OBL_ORIGIN_HANDOFF);
        forget_identities(set, &set->items[i]);
    }
    end_design(set);
    set->derived = set->deriving ? design_hash : 0U;
    set->deriving = false;
}

bool cp_obl_state_limit(CpOblSet *set, uint32_t number,
                        const CpOblStated *stated, CpError *error)
{
    CpObligation *item = locate(set, number, error);
    bool changed = false;
    if (item == NULL) {
        return false;
    }
    if (stated == NULL) {
        return refuse(error, "invalid_argument", "The request is empty.");
    }
    CpOblStated own = *stated;
    own.origin = CP_OBL_ORIGIN_AGENT;
    own.withdrawn = false;
    if (!stated_valid(cp_obl_rule(item->rule), &own, error)
        || !put_limit(set, item, &own, &changed, error)) {
        return false;
    }
    if (changed) {
        content_changed(set, item);
    }
    return true;
}

bool cp_obl_state_input(CpOblSet *set, uint32_t number,
                        const CpOblInput *input, CpError *error)
{
    CpObligation *item = locate(set, number, error);
    bool changed = false;
    if (item == NULL) {
        return false;
    }
    if (input == NULL) {
        return refuse(error, "invalid_argument", "The request is empty.");
    }
    CpOblInput own = *input;
    own.origin = CP_OBL_ORIGIN_AGENT;
    if (!input_valid(cp_obl_rule(item->rule), &own, error)
        || !put_input(set, item, &own, &changed, error)) {
        return false;
    }
    if (changed) {
        content_changed(set, item);
    }
    return true;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool cp_obl_withdraw_limit(CpOblSet *set, uint32_t number,
                           CpOblSourceKind source, const char *evidence,
                           CpError *error)
{
    CpObligation *item = locate(set, number, error);
    if (item == NULL) {
        return false;
    }
    size_t kept = 0U;
    size_t found = 0U;
    for (size_t i = 0U; i < item->limit_count; ++i) {
        CpOblStated *stated = &set->limits[item->limits[i]];
        bool match = (bool)(!stated->withdrawn && stated->source == source
                            && cp_text_is(stated->evidence, evidence));
        found += match ? 1U : 0U;
        stated->withdrawn = (bool)(stated->withdrawn || match);
        /* The design can give its limit again, so keep the mark. */
        if (!match || stated->origin != CP_OBL_ORIGIN_AGENT) {
            item->limits[kept] = item->limits[i];
            kept++;
        }
    }
    if (found == 0U) {
        return refuse(error, "unknown_limit",
            "The obligation has no limit with this source and evidence.");
    }
    item->limit_count = kept;
    item->withdrawn = true;
    content_changed(set, item);
    return true;
}

bool cp_obl_dispute(CpOblSet *set, uint32_t number, const char *by,
                    const char *reason, CpError *error)
{
    CpObligation *item = locate(set, number, error);
    if (item == NULL) {
        return false;
    }
    if (!cp_obl_text_valid(by, sizeof item->dispute_by, true)
        || !cp_obl_text_valid(reason, sizeof item->dispute, true)) {
        return refuse(error, "missing_reason",
            "A dispute needs a name and a reason.");
    }
    (void)cp_copy(item->dispute_by, sizeof item->dispute_by, by);
    (void)cp_copy(item->dispute, sizeof item->dispute, reason);
    set->change++;
    return true;
}

const CpOblDecision *cp_obl_decision(const CpOblSet *set,
                                     const CpObligation *item,
                                     CpOblDecisionKind kind)
{
    uint32_t position = item->decisions[kind];
    return position == 0U ? NULL : &set->decisions[position - 1U];
}

/* The place that has the position of a decision about this target. */
static uint32_t *decision_place(CpOblSet *set, const CpOblDecision *decision)
{
    size_t index = cp_obl_find(set, decision->number);
    return index < set->count ? &set->items[index].decisions[decision->kind]
                              : &set->adoption;
}

bool cp_obl_active(const CpOblSet *set, const CpObligation *item)
{
    const CpOblDecision *removal =
        cp_obl_decision(set, item, CP_OBL_DECISION_REMOVE);
    return (bool)(removal == NULL || (item->mandatory && !removal->proven));
}

/* Ask the authority about the exact content of one decision. */
static bool proves(CpOblSet *set, const CpOblDecision *decision,
                   const CpLayoutProfile *profile,
                   const CpOblAuthority *authority)
{
    char target[CP_NAME_CAP];
    CpOblAct act = {decision, target, NULL, 0U};
    CpText text;
    if (authority == NULL || authority->proves == NULL
        || decision->record[0] == '\0') {
        return false;
    }
    if (decision->kind == CP_OBL_DECISION_ADOPT) {
        if (profile == NULL || profile->text == NULL) {
            return false;
        }
        cp_text_init(&text, target, sizeof target);
        cp_text_add(&text, profile->id);
        cp_text_add(&text, " revision ");
        cp_text_add(&text, profile->revision);
        act.content = profile->text;
        act.content_len = profile->text_len;
        return (bool)(!text.failed && authority->proves(authority->context, &act));
    }
    size_t index = cp_obl_find(set, decision->number);
    CpSink sink;
    CpJsonWriter writer;
    if (index >= set->count || set->derived == 0U
        || (decision->kind == CP_OBL_DECISION_ACCEPT
            && !cp_obl_objects_known(set, &set->items[index]))
        || !cp_obl_id(decision->number, target, sizeof target)) {
        return false;
    }
    cp_sink_buffer(&sink, set->content, sizeof set->content);
    cp_json_write_init_sink(&writer, &sink);
    cp_obl_item_write(&writer, set, &set->items[index], false);
    if (!cp_json_write_finish(&writer) || cp_sink_overflowed(&sink)) {
        return false;
    }
    act.content = set->content;
    act.content_len = sink.len;
    return authority->proves(authority->context, &act);
}

static bool needs_engineer(const CpOblSet *set, const CpOblDecision *decision)
{
    size_t index = cp_obl_find(set, decision->number);
    return (bool)(decision->kind != CP_OBL_DECISION_REMOVE
                  || index >= set->count || set->items[index].mandatory);
}

/* The accepted values follow the rule, so that a file can have them. */
static bool range_valid(CpOblSet *set, const CpOblDecision *decision,
                        CpError *error)
{
    const CpObligation *item = locate(set, decision->number, error);
    if (item == NULL || !decision->has_accepted) {
        return item != NULL;
    }
    const CpOblLimit range = {
        .scale = CP_OBL_ABSOLUTE, .has_min = true, .has_max = true,
        .min = decision->accepted_low, .max = decision->accepted_high
    };
    CpOblRule rule = *cp_obl_rule(item->rule);
    rule.bound = CP_OBL_BOUND_RANGE;
    return cp_obl_limit_valid(&rule, &range) ? true
        : refuse(error, "invalid_decision",
            "The accepted values are outside the range of the rule. A count is a whole number.");
}

static bool decision_valid(CpOblSet *set, const CpOblDecision *decision,
                           CpError *error)
{
    bool adopt = (bool)(decision->kind == CP_OBL_DECISION_ADOPT);
    if ((size_t)decision->kind >= (size_t)CP_OBL_DECISION_COUNT
        || (adopt && decision->number != 0U)
        || (decision->has_accepted
            && (decision->accepts_absent
                || decision->accepted_low > decision->accepted_high))
        || (decision->kind != CP_OBL_DECISION_WAIVE
            && (decision->has_accepted || decision->accepts_absent
                || decision->profile_hash != 0U))) {
        return refuse(error, "invalid_decision",
            "The decision does not agree with its target.");
    }
    if (!cp_obl_text_valid(decision->by, sizeof decision->by, true)
        || !cp_obl_text_valid(decision->reason, sizeof decision->reason, true)
        || !cp_obl_text_valid(decision->record, sizeof decision->record, false)
        || !cp_obl_text_valid(decision->risk, sizeof decision->risk,
                              (bool)(decision->kind == CP_OBL_DECISION_WAIVE))
        || !cp_obl_text_valid(decision->expires, sizeof decision->expires,
                              false)) {
        return refuse(error, "missing_reason",
            "A decision needs a name and a reason, and a waiver also needs its risk.");
    }
    if ((decision->kind == CP_OBL_DECISION_WAIVE)
        != (decision->board_hash != 0U)
        || (decision->expires[0] != '\0'
            && !cp_text_is(decision->expires, "revision")
            && !cp_obl_date_valid(decision->expires))) {
        return refuse(error, "invalid_decision",
            "Only a waiver has a board, and it must have one. It ends on a date such as 2026-12-23, or with the revision.");
    }
    return adopt ? true : range_valid(set, decision, error);
}

/* The newest decision of one kind replaces the older one. */
static bool store_decision(CpOblSet *set, const CpOblDecision *decision,
                           bool proven, CpError *error)
{
    uint32_t *place = decision_place(set, decision);
    size_t index = *place == 0U ? set->decision_count : (size_t)*place - 1U;
    if (index >= (size_t)CP_OBL_MAX_DECISIONS) {
        return refuse(error, "limit_exceeded",
            "The project has the largest permitted number of decisions.");
    }
    set->decisions[index] = *decision;
    set->decisions[index].proven = proven;
    if (index == set->decision_count) {
        set->decision_count++;
        *place = (uint32_t)set->decision_count;
    }
    set->change++;
    return true;
}

bool cp_obl_decide(CpOblSet *set, const CpOblDecision *decision,
                   const CpLayoutProfile *profile,
                   const CpOblAuthority *authority, CpError *error)
{
    if (set == NULL || decision == NULL) {
        return refuse(error, "invalid_argument", "The request is empty.");
    }
    if (!decision_valid(set, decision, error)) {
        return false;
    }
    bool proven = proves(set, decision, profile, authority);
    if (!proven && needs_engineer(set, decision)) {
        if (authority != NULL && set->derived == 0U
            && decision->kind != CP_OBL_DECISION_ADOPT) {
            return refuse(error, "not_derived",
                "An engineer decides for one design. Derive the obligations of the current design first.");
        }
        if (authority != NULL && decision->kind == CP_OBL_DECISION_ACCEPT
            && !cp_obl_objects_known(set,
                    &set->items[cp_obl_find(set, decision->number)])) {
            return refuse(error, "object_unknown",
                "The design does not say what an object of this obligation is, so nobody can accept it.");
        }
        return gate(error,
            decision->kind == CP_OBL_DECISION_REMOVE
                ? "Only an engineer can remove a mandatory obligation."
                : "Only an engineer can waive an obligation, accept its limits or adopt a layout profile.");
    }
    if (!store_decision(set, decision, proven, error)) {
        return false;
    }
    if (decision->kind == CP_OBL_DECISION_ADOPT) {
        (void)cp_copy(set->profile_id, sizeof set->profile_id, profile->id);
        (void)cp_copy(set->profile_revision, sizeof set->profile_revision,
                      profile->revision);
        set->adopted_hash = profile->hash;
    }
    return true;
}

bool cp_obl_claim(CpOblSet *set, const CpOblDecision *decision, CpError *error)
{
    if (!decision_valid(set, decision, error)) {
        return false;
    }
    if (*decision_place(set, decision) != 0U) {
        return refuse(error, "duplicate_decision",
            "An earlier decision has the same kind and target.");
    }
    return store_decision(set, decision, false, error);
}

bool cp_obl_restore(CpOblSet *set, uint32_t number, CpError *error)
{
    CpObligation *item = locate(set, number, error);
    if (item == NULL) {
        return false;
    }
    item->decisions[CP_OBL_DECISION_REMOVE] = 0U;
    item->decisions[CP_OBL_DECISION_WAIVE] = 0U;
    size_t kept = 0U;
    for (size_t i = 0U; i < set->decision_count; ++i) {
        const CpOblDecision *decision = &set->decisions[i];
        if (decision->number != number
            || decision->kind == CP_OBL_DECISION_ACCEPT) {
            *decision_place(set, decision) = (uint32_t)(kept + 1U);
            set->decisions[kept] = *decision;
            kept++;
        }
    }
    set->decision_count = kept;
    set->change++;
    return true;
}

/* Nobody needs another decision about an obligation that an engineer removed. A
 * removal without a proof is not sufficient, because the file says if the
 * obligation is mandatory. */
static bool is_removed(const CpOblSet *set, const CpOblDecision *decision)
{
    size_t index = cp_obl_find(set, decision->number);
    const CpOblDecision *removal = index < set->count
        ? cp_obl_decision(set, &set->items[index], CP_OBL_DECISION_REMOVE)
        : NULL;
    return (bool)(removal != NULL && removal->proven);
}

bool cp_obl_decision_open(const CpOblSet *set, const CpOblDecision *decision)
{
    return (bool)(!decision->proven && needs_engineer(set, decision)
                  && !is_removed(set, decision));
}

size_t cp_obl_verify(CpOblSet *set, const CpLayoutProfile *profile,
                     const CpOblAuthority *authority)
{
    size_t open = 0U;
    uint64_t adopted = 0U;
    bool changed = false;
    for (size_t i = 0U; i < set->decision_count; ++i) {
        CpOblDecision *decision = &set->decisions[i];
        bool proven = proves(set, decision, profile, authority);
        changed = (bool)(changed || proven != decision->proven);
        decision->proven = proven;
        if (proven && decision->kind == CP_OBL_DECISION_ADOPT) {
            adopted = profile->hash;
        }
    }
    for (size_t i = 0U; i < set->decision_count; ++i) {
        open += cp_obl_decision_open(set, &set->decisions[i]) ? 1U : 0U;
    }
    if (changed || adopted != set->adopted_hash) {
        set->adopted_hash = adopted;
        set->change++;
    }
    return open;
}
