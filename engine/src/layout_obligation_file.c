#include "layout_obligation_file.h"
#include "layout_obligation_json.h"
#include "platform/platform.h"
#include "text.h"

#define COUNT_OF(array) (sizeof (array) / sizeof (array)[0])

static const char set_schema[] = "copperline.layout-obligations.v1";

static const char *const object_kinds[CP_OBL_OBJECT_KIND_COUNT] = {
    "net", "part", "pin", "symbol", "symbol_pin", "zone", "track", "via"
};
static const char *const roles[CP_OBL_ROLE_COUNT] = {
    "subject", "serves", "reference", "away_from"
};
static const char *const sources[CP_OBL_SOURCE_COUNT] = {
    "datasheet", "handoff", "calculation", "profile"
};
static const char *const input_kinds[CP_OBL_INPUT_COUNT] = {
    "current", "power", "ambient", "position_x", "position_y"
};
static const char *const origins[CP_OBL_ORIGIN_COUNT] = {
    "engine", "agent", "handoff"
};
static const char *const decision_kinds[CP_OBL_DECISION_COUNT] = {
    "remove", "waive", "accept", "adopt"
};

const char *cp_obl_source_name(CpOblSourceKind source)
{
    size_t index = (size_t)source;
    return index < COUNT_OF(sources) ? sources[index] : "";
}

/* ---- Write ------------------------------------------------------------- */

void cp_obl_objects_write(CpJsonWriter *w, const CpOblSet *set,
                          const CpObligation *item, bool identity)
{
    cp_json_write_array(w, "objects");
    for (size_t i = 0U; i < item->object_count; ++i) {
        const CpOblObject *object = cp_obl_object(set, item, i);
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "role", roles[object->role]);
        cp_json_write_text(w, "kind", object_kinds[object->kind]);
        if (object->uuid[0] != '\0') {
            cp_json_write_text(w, "uuid", object->uuid);
        }
        if (object->path[0] != '\0') {
            cp_json_write_text(w, "path", object->path);
        }
        if (object->pin[0] != '\0') {
            cp_json_write_text(w, "pin", object->pin);
        }
        if (object->rank != 0U) {
            cp_json_write_uint(w, "rank", (unsigned long long)object->rank);
        }
        if (identity && object->identity != 0U) {
            cp_obl_hash_write(w, "identity", object->identity);
        }
        if (object->name[0] != '\0') {
            cp_json_write_text(w, "name", object->name);
        }
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_limits(CpJsonWriter *w, const CpOblSet *set,
                         const CpObligation *item, bool stored)
{
    const CpOblRule *rule = cp_obl_rule(item->rule);
    cp_json_write_array(w, "limits");
    for (size_t i = 0U; i < item->limit_count; ++i) {
        const CpOblStated *stated = &set->limits[item->limits[i]];
        cp_json_write_object(w, NULL);
        if (stored) {
            cp_json_write_text(w, "origin", origins[stated->origin]);
        }
        cp_json_write_text(w, "source", sources[stated->source]);
        cp_obl_limit_write(w, rule, &stated->limit);
        if (stated->stackup != 0U) {
            cp_obl_hash_write(w, "stackup", stated->stackup);
        }
        cp_json_write_text(w, "evidence", stated->evidence);
        if (stated->withdrawn) {
            cp_json_write_bool(w, "withdrawn", true);
        }
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

void cp_obl_inputs_write(CpJsonWriter *w, const CpOblSet *set,
                         const CpObligation *item, bool origin)
{
    cp_json_write_array(w, "inputs");
    for (size_t i = 0U; i < item->input_count; ++i) {
        const CpOblInput *input = &set->inputs[item->inputs[i]];
        cp_json_write_object(w, NULL);
        if (origin) {
            cp_json_write_text(w, "origin", origins[input->origin]);
        }
        cp_json_write_text(w, "input", input_kinds[input->kind]);
        cp_json_write_micro(w, "value", input->value);
        cp_json_write_text(w, "unit",
                           cp_obl_unit(cp_obl_input_quantity(input->kind)));
        cp_json_write_text(w, "case", input->op_case);
        cp_json_write_text(w, "source", sources[input->source]);
        cp_json_write_text(w, "evidence", input->evidence);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

void cp_obl_item_write(CpJsonWriter *w, const CpOblSet *set,
                       const CpObligation *item, bool stored)
{
    char id[CP_OBL_ID_CAP];
    const CpOblRule *rule = cp_obl_rule(item->rule);
    (void)cp_obl_id(item->number, id, sizeof id);
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "obligation", id);
    cp_json_write_text(w, "rule", rule->name);
    cp_json_write_text(w, "origin", origins[item->origin]);
    cp_json_write_bool(w, "mandatory", item->mandatory);
    cp_json_write_bool(w, "unconfirmed", item->unconfirmed);
    cp_json_write_bool(w, "withdrawn", item->withdrawn);
    cp_json_write_text(w, "statement", item->statement);
    cp_json_write_text(w, "match", item->match);
    cp_obl_objects_write(w, set, item, true);
    write_limits(w, set, item, stored);
    cp_obl_inputs_write(w, set, item, stored);
    cp_json_write_bool(w, "matched", item->matched);
    if (!stored) {
        cp_obl_hash_write(w, "design", set->derived);
    }
    if (stored && item->dispute[0] != '\0') {
        cp_json_write_object(w, "dispute");
        cp_json_write_text(w, "by", item->dispute_by);
        cp_json_write_text(w, "reason", item->dispute);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static CpOblQuantity quantity_of(const CpOblSet *set, uint32_t number)
{
    size_t index = cp_obl_find(set, number);
    return index < set->count ? cp_obl_rule(set->items[index].rule)->quantity
                              : CP_OBL_COUNT;
}

static void write_decision(CpJsonWriter *w, const CpOblSet *set,
                           const CpOblDecision *decision)
{
    char id[CP_OBL_ID_CAP];
    (void)cp_obl_id(decision->number, id, sizeof id);
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "decision", decision_kinds[decision->kind]);
    if (decision->number > 0U) {
        cp_json_write_text(w, "obligation", id);
    }
    if (decision->has_accepted) {
        const char *unit = cp_obl_unit(quantity_of(set, decision->number));
        cp_json_write_object(w, "accepted");
        cp_json_write_micro(w, "min", decision->accepted_low);
        cp_json_write_micro(w, "max", decision->accepted_high);
        cp_json_write_text(w, "unit", unit);
        cp_json_write_end(w);
    }
    if (decision->board_hash != 0U) {
        cp_obl_hash_write(w, "board", decision->board_hash);
    }
    if (decision->profile_hash != 0U) {
        cp_obl_hash_write(w, "profile", decision->profile_hash);
    }
    if (decision->accepts_absent) {
        cp_json_write_bool(w, "accepts_absent", true);
    }
    cp_json_write_text(w, "by", decision->by);
    cp_json_write_text(w, "reason", decision->reason);
    cp_json_write_text(w, "record", decision->record);
    cp_json_write_text(w, "risk", decision->risk);
    cp_json_write_text(w, "expires", decision->expires);
    cp_json_write_end(w);
}

static void write_header(CpJsonWriter *w, const CpOblSet *set)
{
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "schema", set_schema);
    cp_json_write_uint(w, "next", (unsigned long long)set->next);
    if (set->profile_id[0] == '\0') {
        cp_json_write_null(w, "profile");
    } else {
        cp_json_write_object(w, "profile");
        cp_json_write_text(w, "id", set->profile_id);
        cp_json_write_text(w, "revision", set->profile_revision);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

/* One writer makes one line. */
bool cp_obl_write(const CpOblSet *set, CpSink *out)
{
    CpJsonWriter w;
    size_t lines = 1U + set->count + set->decision_count;
    size_t start = out->len;
    for (size_t i = 0U; i < lines; ++i) {
        size_t line = out->len;
        cp_json_write_init_sink(&w, out);
        if (i == 0U) {
            write_header(&w, set);
        } else if (i <= set->count) {
            cp_obl_item_write(&w, set, &set->items[i - 1U], true);
        } else {
            write_decision(&w, set, &set->decisions[i - set->count - 1U]);
        }
        if (!cp_json_write_finish(&w)
            || out->len - line > (size_t)CP_JSON_TREE_MAX_BYTES
            || out->len - start > (size_t)CP_OBL_FILE_MAX_BYTES) {
            return false;
        }
    }
    return (bool)!cp_sink_overflowed(out);
}

/* ---- Read -------------------------------------------------------------- */

typedef struct {
    CpOblSet *set;
    CpOblReader r;
    CpOblObject objects[CP_OBL_OBJECTS_EACH];
    CpOblStated limits[CP_OBL_LIMITS_EACH];
    CpOblInput inputs[CP_OBL_INPUTS_EACH];
} Loader;

/* Read a member that is one of the words. */
static bool read_word(const CpOblReader *r, int object, const char *key,
                      const char *const *words, size_t count, size_t *out)
{
    char text[CP_OBL_ID_CAP];
    if (!cp_obl_text(r, object, key, true, text, sizeof text)) {
        return false;
    }
    for (size_t i = 0U; i < count; ++i) {
        if (cp_text_is(text, words[i])) {
            *out = i;
            return true;
        }
    }
    return cp_obl_fail(r, cp_json_tree_member(r->tree, object, key),
        "invalid_value", "Copperline does not know this word.");
}

/* Read "OB-014" from the member obligation. */
static bool read_id(const CpOblReader *r, int object, uint32_t *number)
{
    char text[CP_OBL_ID_CAP];
    char again[CP_OBL_ID_CAP];
    uint32_t value = 0U;
    if (!cp_obl_text(r, object, "obligation", true, text, sizeof text)) {
        return false;
    }
    for (size_t i = 3U; i < 10U && text[0] == 'O' && text[1] == 'B'
                        && text[2] == '-' && text[i] >= '0' && text[i] <= '9';
         ++i) {
        value = (value * 10U) + (uint32_t)(text[i] - '0');
    }
    if (value == 0U || value > (uint32_t)CP_OBL_NUMBER_MAX
        || !cp_obl_id(value, again, sizeof again) || !cp_text_is(text, again)) {
        return cp_obl_fail(r, object, "invalid_id",
            "An obligation has an ID such as OB-014.");
    }
    *number = value;
    return true;
}

/* Give the text in the tree. A long net name needs no copy. */
static bool borrow_text(const CpOblReader *r, int object, const char *key,
                        const char **out)
{
    int index = cp_json_tree_member(r->tree, object, key);
    *out = NULL;
    if (index < 0) {
        return true;
    }
    if (cp_json_tree_node(r->tree, index)->kind != CP_JSON_TOKEN_STRING) {
        return cp_obl_fail(r, index, "invalid_value", "A text is necessary.");
    }
    *out = cp_json_tree_text(r->tree, index);
    return true;
}

static bool read_object(Loader *l, int index, CpOblObject *object)
{
    static const char *const names[] = {
        "role", "kind", "uuid", "path", "pin", "rank", "identity",
        "name"
    };
    size_t kind = 0U;
    size_t role = 0U;
    uint32_t rank = 0U;
    const CpOblReader *r = &l->r;
    cp_zero_bytes(object, sizeof *object);
    if (!cp_obl_members(r, index, names, COUNT_OF(names))
        || !read_word(r, index, "role", roles, COUNT_OF(roles), &role)
        || !read_word(r, index, "kind", object_kinds, COUNT_OF(object_kinds),
                      &kind)
        || !cp_obl_text(r, index, "uuid", false, object->uuid,
                        sizeof object->uuid)
        || !cp_obl_text(r, index, "pin", false, object->pin,
                        sizeof object->pin)
        || (cp_json_tree_member(r->tree, index, "rank") >= 0
            && !cp_obl_uint(r, index, "rank", (uint32_t)UINT16_MAX, &rank))
        || !cp_obl_hash_read(r, index, "identity", &object->identity)
        || !borrow_text(r, index, "path", &object->path)
        || !borrow_text(r, index, "name", &object->name)) {
        return false;
    }
    object->role = (CpOblRole)role;
    object->rank = (uint16_t)rank;
    object->kind = (CpOblObjectKind)kind;
    return true;
}

static bool read_input(Loader *l, int index, CpOblInput *input)
{
    static const char *const names[] = {
        "origin", "input", "value", "unit", "case", "source", "evidence"
    };
    const CpOblReader *r = &l->r;
    size_t kind = 0U;
    size_t source = 0U;
    size_t origin = 0U;
    cp_zero_bytes(input, sizeof *input);
    if (!cp_obl_members(r, index, names, COUNT_OF(names))
        || !read_word(r, index, "origin", origins, COUNT_OF(origins), &origin)
        || !read_word(r, index, "input", input_kinds, COUNT_OF(input_kinds),
                      &kind)
        || !read_word(r, index, "source", sources, COUNT_OF(sources), &source)
        || !cp_obl_value_read(r, index,
                              cp_obl_input_quantity((CpOblInputKind)kind),
                              &input->value)
        || !cp_obl_text(r, index, "case", true, input->op_case,
                        sizeof input->op_case)
        || !cp_obl_text(r, index, "evidence", true, input->evidence,
                        sizeof input->evidence)) {
        return false;
    }
    input->origin = (CpOblOrigin)origin;
    input->kind = (CpOblInputKind)kind;
    input->source = (CpOblSourceKind)source;
    return true;
}

static bool read_inputs(Loader *l, int root, size_t *count)
{
    int array = cp_obl_array(&l->r, root, "inputs");
    const CpJsonNode *node = cp_json_tree_node(l->r.tree, array);
    if (node == NULL) {
        return false;
    }
    if (node->count > COUNT_OF(l->inputs)) {
        return cp_obl_fail(&l->r, array, "limit_exceeded",
            "One obligation can have at most six inputs.");
    }
    *count = node->count;
    int child = node->first;
    for (size_t i = 0U; i < *count; ++i) {
        if (!read_input(l, child, &l->inputs[i])) {
            return false;
        }
        child = cp_json_tree_node(l->r.tree, child)->next;
    }
    return true;
}

static bool read_objects(Loader *l, int root, size_t *count)
{
    int array = cp_obl_array(&l->r, root, "objects");
    const CpJsonNode *node = cp_json_tree_node(l->r.tree, array);
    if (node == NULL) {
        return false;
    }
    if (node->count > COUNT_OF(l->objects)) {
        return cp_obl_fail(&l->r, array, "limit_exceeded",
            "One obligation can have at most 64 objects.");
    }
    *count = node->count;
    int child = node->first;
    for (size_t i = 0U; i < *count; ++i) {
        if (!read_object(l, child, &l->objects[i])) {
            return false;
        }
        child = cp_json_tree_node(l->r.tree, child)->next;
    }
    return true;
}

static bool read_limit(Loader *l, int index, const CpOblRule *rule,
                       CpOblStated *stated)
{
    static const char *const names[] = {
        "origin", "source", "min", "max", "unit", "stackup", "evidence",
        "withdrawn"
    };
    const CpOblReader *r = &l->r;
    size_t source = 0U;
    size_t origin = 0U;
    bool has = false;
    cp_zero_bytes(stated, sizeof *stated);
    if (!cp_obl_members(r, index, names, COUNT_OF(names))
        || !read_word(r, index, "origin", origins, COUNT_OF(origins), &origin)
        || !read_word(r, index, "source", sources, COUNT_OF(sources), &source)
        || !cp_obl_limit_read(r, index, rule, &has, &stated->limit)
        || !cp_obl_hash_read(r, index, "stackup", &stated->stackup)
        || !cp_obl_text(r, index, "evidence", true, stated->evidence,
                        sizeof stated->evidence)) {
        return false;
    }
    if (cp_json_tree_member(r->tree, index, "withdrawn") >= 0
        && !cp_obl_bool(r, index, "withdrawn", &stated->withdrawn)) {
        return false;
    }
    stated->source = (CpOblSourceKind)source;
    stated->origin = (CpOblOrigin)origin;
    return has ? true : cp_obl_fail(r, index, "missing_member", "min or max");
}

static bool read_limits(Loader *l, int root, const CpOblRule *rule,
                        size_t *count)
{
    int array = cp_obl_array(&l->r, root, "limits");
    const CpJsonNode *node = cp_json_tree_node(l->r.tree, array);
    if (node == NULL) {
        return false;
    }
    if (node->count > COUNT_OF(l->limits)) {
        return cp_obl_fail(&l->r, array, "limit_exceeded",
            "One obligation can have at most eight stated limits.");
    }
    *count = node->count;
    int child = node->first;
    for (size_t i = 0U; i < *count; ++i) {
        if (!read_limit(l, child, rule, &l->limits[i])) {
            return false;
        }
        child = cp_json_tree_node(l->r.tree, child)->next;
    }
    return true;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool read_dispute(Loader *l, int root, uint32_t number)
{
    static const char *const names[] = {"by", "reason"};
    char by[CP_OBL_PERSON_CAP];
    char reason[CP_OBL_REASON_CAP];
    int index = cp_json_tree_member(l->r.tree, root, "dispute");
    if (index < 0) {
        return true;
    }
    return (bool)(cp_obl_members(&l->r, index, names, COUNT_OF(names))
                  && cp_obl_text(&l->r, index, "by", true, by, sizeof by)
                  && cp_obl_text(&l->r, index, "reason", true, reason,
                                 sizeof reason)
                  && cp_obl_dispute(l->set, number, by, reason, l->r.error));
}

/* Add the draft with the number of the file. cp_obl_add checks the content. */
static bool add_item(Loader *l, int root, const CpOblDraft *draft,
                     uint32_t number)
{
    CpOblSet *set = l->set;
    CpError inner;
    size_t before = set->count;
    uint32_t end = set->next;
    uint32_t start = before == 0U ? 1U : set->items[before - 1U].number + 1U;
    if (number < start || number >= end) {
        return cp_obl_fail(&l->r, root, "invalid_id",
            "The IDs must be in rising order and below next.");
    }
    set->next = number;
    cp_error_clear(&inner);
    bool ok = cp_obl_add_stored(set, draft, &inner);
    set->next = end;
    return ok ? true
        : cp_obl_fail(&l->r, root, inner.reason, inner.message);
}

/* The engine or the handoff cannot give a value for an obligation that it does
 * not give. */
static bool origin_agrees(const CpOblDraft *draft, CpOblOrigin origin,
                          bool matched)
{
    return (bool)(origin == CP_OBL_ORIGIN_AGENT || origin == draft->origin
                  || (origin == CP_OBL_ORIGIN_ENGINE && matched));
}

/* The set never writes other combinations, and they would hide from the
 * engineer that somebody took back a limit. */
static bool marks_agree(const CpOblDraft *draft, bool withdrawn, bool matched)
{
    bool agree = (bool)((draft->origin != CP_OBL_ORIGIN_ENGINE || matched)
                        && (draft->origin != CP_OBL_ORIGIN_AGENT || !matched));
    for (size_t i = 0U; i < draft->limit_count; ++i) {
        agree = (bool)(agree && (withdrawn || !draft->limits[i].withdrawn)
                       && origin_agrees(draft, draft->limits[i].origin, matched));
    }
    for (size_t i = 0U; i < draft->input_count; ++i) {
        agree = (bool)(agree
                       && origin_agrees(draft, draft->inputs[i].origin, matched));
    }
    return agree;
}

static bool read_item(Loader *l, int root)
{
    static const char *const names[] = {
        "obligation", "rule", "origin", "mandatory", "unconfirmed",
        "withdrawn", "statement", "match", "objects", "limits", "inputs",
        "matched", "dispute"
    };
    char name[CP_OBL_ID_CAP];
    char statement[CP_OBL_TEXT_CAP];
    char match[CP_OBL_TEXT_CAP];
    const CpOblReader *r = &l->r;
    CpOblDraft draft;
    size_t origin = 0U;
    uint32_t number = 0U;
    bool withdrawn = false;
    bool matched = false;
    cp_zero_bytes(&draft, sizeof draft);
    if (!cp_obl_members(r, root, names, COUNT_OF(names))
        || !read_id(r, root, &number)
        || !cp_obl_text(r, root, "rule", true, name, sizeof name)) {
        return false;
    }
    const CpOblRule *rule = cp_obl_rule_find(name);
    if (rule == NULL) {
        return cp_obl_fail(r, root, "unknown_rule",
            "Copperline has no such rule.");
    }
    if (!read_word(r, root, "origin", origins, COUNT_OF(origins), &origin)
        || !cp_obl_bool(r, root, "mandatory", &draft.mandatory)
        || !cp_obl_bool(r, root, "unconfirmed", &draft.unconfirmed)
        || !cp_obl_bool(r, root, "withdrawn", &withdrawn)
        || !cp_obl_bool(r, root, "matched", &matched)
        || !cp_obl_text(r, root, "statement", true, statement, sizeof statement)
        || !cp_obl_text(r, root, "match", true, match, sizeof match)
        || !read_objects(l, root, &draft.object_count)
        || !read_limits(l, root, rule, &draft.limit_count)
        || !read_inputs(l, root, &draft.input_count)) {
        return false;
    }
    draft.rule = rule->id;
    draft.origin = (CpOblOrigin)origin;
    draft.statement = statement;
    draft.match = match;
    draft.objects = l->objects;
    draft.limits = l->limits;
    draft.inputs = l->inputs;
    if (!marks_agree(&draft, withdrawn, matched)) {
        return cp_obl_fail(r, root, "invalid_marks",
            "The members origin, matched and withdrawn do not agree with each other or with the limits.");
    }
    if (!add_item(l, root, &draft, number)) {
        return false;
    }
    l->set->items[l->set->count - 1U].withdrawn = withdrawn;
    l->set->items[l->set->count - 1U].matched = matched;
    return read_dispute(l, root, number);
}

static bool read_accepted(Loader *l, int root, CpOblDecision *decision)
{
    static const char *const names[] = {"min", "max", "unit"};
    int index = cp_json_tree_member(l->r.tree, root, "accepted");
    size_t item = cp_obl_find(l->set, decision->number);
    CpOblLimit limit;
    bool has = false;
    if (index < 0) {
        return true;
    }
    if (item >= l->set->count) {
        return cp_obl_fail(&l->r, index, "invalid_decision",
            "Only a waiver accepts values.");
    }
    /* The range of accepted values has the unit, but not the bound, of the
     * rule. */
    CpOblRule range = *cp_obl_rule(l->set->items[item].rule);
    range.bound = CP_OBL_BOUND_RANGE;
    if (!cp_obl_members(&l->r, index, names, COUNT_OF(names))
        || !cp_obl_limit_read(&l->r, index, &range, &has, &limit)) {
        return false;
    }
    if (!limit.has_min || !limit.has_max || limit.scale != CP_OBL_ABSOLUTE) {
        return cp_obl_fail(&l->r, index, "invalid_decision",
            "A waiver accepts the values from min to max.");
    }
    decision->has_accepted = true;
    decision->accepted_low = limit.min;
    decision->accepted_high = limit.max;
    return true;
}

static bool read_decision(Loader *l, int root)
{
    static const char *const names[] = {
        "decision", "obligation", "accepted", "board", "profile",
        "accepts_absent", "by", "reason", "record", "risk", "expires"
    };
    const CpOblReader *r = &l->r;
    CpOblDecision decision;
    CpError inner;
    size_t kind = 0U;
    cp_zero_bytes(&decision, sizeof decision);
    if (!cp_obl_members(r, root, names, COUNT_OF(names))
        || !read_word(r, root, "decision", decision_kinds,
                      COUNT_OF(decision_kinds), &kind)) {
        return false;
    }
    decision.kind = (CpOblDecisionKind)kind;
    if (((decision.kind != CP_OBL_DECISION_ADOPT
          || cp_json_tree_member(r->tree, root, "obligation") >= 0)
         && !read_id(r, root, &decision.number))
        || !read_accepted(l, root, &decision)
        || !cp_obl_hash_read(r, root, "board", &decision.board_hash)
        || !cp_obl_hash_read(r, root, "profile", &decision.profile_hash)
        || (cp_json_tree_member(r->tree, root, "accepts_absent") >= 0
            && !cp_obl_bool(r, root, "accepts_absent",
                            &decision.accepts_absent))
        || !cp_obl_text(r, root, "by", true, decision.by, sizeof decision.by)
        || !cp_obl_text(r, root, "reason", true, decision.reason,
                        sizeof decision.reason)
        || !cp_obl_text(r, root, "record", false, decision.record,
                        sizeof decision.record)
        || !cp_obl_text(r, root, "risk", false, decision.risk,
                        sizeof decision.risk)
        || !cp_obl_text(r, root, "expires", false, decision.expires,
                        sizeof decision.expires)) {
        return false;
    }
    cp_error_clear(&inner);
    return cp_obl_claim(l->set, &decision, &inner)
        ? true : cp_obl_fail(r, root, inner.reason, inner.message);
}

static bool read_header(Loader *l, int root)
{
    static const char *const names[] = {"schema", "next", "profile"};
    static const char *const profile_names[] = {"id", "revision"};
    char schema[CP_OBL_ID_CAP];
    CpOblSet *set = l->set;
    const CpOblReader *r = &l->r;
    int profile = cp_json_tree_member(r->tree, root, "profile");
    if (!cp_obl_members(r, root, names, COUNT_OF(names))
        || !cp_obl_text(r, root, "schema", true, schema, sizeof schema)) {
        return false;
    }
    if (!cp_text_is(schema, set_schema)) {
        return cp_obl_fail(r, root, "wrong_schema",
            "The first line must have the schema copperline.layout-obligations.v1.");
    }
    if (!cp_obl_uint(r, root, "next", (uint32_t)CP_OBL_NUMBER_MAX, &set->next)) {
        return false;
    }
    if (set->next == 0U || profile < 0) {
        return cp_obl_fail(r, root, "invalid_header",
            "The header needs next, from 1, and profile, which can be null.");
    }
    if (cp_json_tree_node(r->tree, profile)->kind == CP_JSON_TOKEN_NULL) {
        return true;
    }
    return (bool)(cp_obl_members(r, profile, profile_names,
                                 COUNT_OF(profile_names))
                  && cp_obl_text(r, profile, "id", true, set->profile_id,
                                 sizeof set->profile_id)
                  && cp_obl_text(r, profile, "revision", true,
                                 set->profile_revision,
                                 sizeof set->profile_revision));
}

static bool read_line(Loader *l, CpJsonTree *tree, const char *line, size_t len)
{
    static const char reason[] = "invalid_json";
    CpJsonTreeStatus status = cp_json_tree_parse(tree, line, len);
    if (status == CP_JSON_TREE_DUPLICATE_KEY) {
        return cp_obl_fail(&l->r, tree->error_node, "duplicate_member",
            "The object has this member two times.");
    }
    if (status == CP_JSON_TREE_LIMIT) {
        return cp_obl_fail(&l->r, tree->error_node, "limit_exceeded",
            "The line is too long or too deep.");
    }
    if (status != CP_JSON_TREE_OK || tree->node_count == 0U) {
        return cp_obl_fail(&l->r, CP_JSON_TREE_NONE, reason,
            "Each line must be one complete JSON object.");
    }
    if (l->r.line == 1U) {
        return read_header(l, 0);
    }
    if (cp_json_tree_member(tree, 0, "decision") >= 0) {
        return read_decision(l, 0);
    }
    return l->set->decision_count == 0U ? read_item(l, 0)
        : cp_obl_fail(&l->r, 0, "wrong_order",
              "The obligations are before the decisions.");
}

static bool read_lines(Loader *l, CpJsonTree *tree, const char *text, size_t len)
{
    size_t start = 0U;
    while (start < len) {
        size_t end = start;
        while (end < len && text[end] != '\n') {
            end++;
        }
        l->r.line++;
        if (l->r.line % 64U == 0U && cp_platform_interrupted()) {
            return cp_obl_fail(&l->r, CP_JSON_TREE_NONE, "stopped", "The read was stopped.");
        }
        if (!read_line(l, tree, &text[start], end - start)) {
            return false;
        }
        start = end + 1U;
    }
    return l->r.line > 0U ? true
        : cp_obl_fail(&l->r, CP_JSON_TREE_NONE, "empty_file",
              "The file has no header.");
}

bool cp_obl_load(CpOblSet *set, const char *text, size_t len, CpJsonTree *tree,
                 CpError *error)
{
    static Loader loader;
    if (set == NULL || text == NULL || tree == NULL) {
        cp_error_set(error, CP_STATUS_INTERNAL, "internal", "invalid_argument",
            "The request is empty.", "Report this error.");
        return false;
    }
    cp_obl_init(set);
    cp_zero_bytes(&loader, sizeof loader);
    cp_zero_bytes(tree, sizeof *tree);
    loader.set = set;
    loader.r.tree = tree;
    loader.r.error = error;
    bool ok = len <= (size_t)CP_OBL_FILE_MAX_BYTES
        ? read_lines(&loader, tree, text, len)
        : cp_obl_fail(&loader.r, CP_JSON_TREE_NONE, "limit_exceeded",
              "The file is larger than the documented limit.");
    if (!ok) {
        cp_obl_init(set);
        return false;
    }
    set->missing = (size_t)set->next - 1U - set->count;
    return true;
}
