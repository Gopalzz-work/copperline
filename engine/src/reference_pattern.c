#include "reference_pattern.h"
#include "text.h"

typedef struct {
    const CpRefReader *reader;
    CpRefPattern *pattern;
} Loader;

/* evidence is true for an element that must cite a source. */
typedef struct {
    const char *word;
    const char *array;
    size_t least;
    size_t most;
    bool evidence;
    const char *keys[8];
} KindRule;

static const KindRule RULES[CP_REF_KIND_COUNT] = {
    {"port", "ports", 1U, CP_REF_MAX_PORTS, false,
     {"", "", "", "", "", "", "", ""}},
    {"net", "nets", 0U, CP_REF_MAX_NETS, false,
     {"", "", "", "", "", "", "", ""}},
    {"part", "parts", 1U, CP_REF_MAX_PARTS, true,
     {"mandatory", "unit", "manufacturer", "orderable_ids", "symbols", "pins",
      "", ""}},
    {"parameter", "parameters", 1U, CP_REF_MAX_PARAMETERS, true,
     {"unit", "min", "max", "part", "", "", "", ""}},
    {"constant", "constants", 0U, CP_REF_MAX_CONSTANTS, true,
     {"unit", "value", "min", "max", "part", "", "", ""}},
    {"calculation", "calculations", 0U, CP_REF_MAX_CALCULATIONS, true,
     {"unit", "op", "a", "b", "", "", "", ""}},
    {"limit", "limits", 1U, CP_REF_MAX_LIMITS, true,
     {"unit", "value", "min", "max", "part", "", "", ""}},
    {"placement", "placement", 1U, CP_REF_MAX_PLACEMENT, true,
     {"parts", "", "", "", "", "", "", ""}},
    {"verification", "verification", 1U, CP_REF_MAX_CHECKS, false,
     {"method", "required_at", "covers", "", "", "", "", ""}}};

const char *cp_ref_kind_name(CpRefKind kind)
{
    size_t index = (size_t)kind;
    return index < (size_t)CP_REF_KIND_COUNT ? RULES[index].word : "";
}

int cp_ref_find(const CpRefPattern *pattern, const char *id)
{
    for (size_t i = 0U; i < pattern->element_count; ++i) {
        if (cp_text_is(pattern->elements[i].id, id)) {
            return (int)i;
        }
    }
    return CP_REF_NONE;
}

static int member(const Loader *l, int object, const char *key)
{
    return cp_json_tree_member(l->reader->tree, object, key);
}

static bool fail_member(const Loader *l, int object, const char *key,
                        const char *reason) // NOLINT(bugprone-easily-swappable-parameters)
{
    return cp_ref_fail(l->reader, member(l, object, key), reason);
}

/* True for a value that a calculation can use. Its number exists in each
 * instance, so an optional part cannot give one. */
static bool has_value(const CpRefElement *element)
{
    if (element->kind == CP_REF_PART) {
        return (bool)(element->mandatory && element->unit != NULL);
    }
    return (bool)(element->kind == CP_REF_PARAMETER
                  || element->kind == CP_REF_CONSTANT
                  || element->kind == CP_REF_CALCULATION);
}

/* Read the name of an element that has a value. */
static bool read_operand(const Loader *l, int object, const char *key, int *out)
{
    char id[CP_REF_ID_CAP];
    const CpRefField field = {key, id, sizeof id, false};
    if (!cp_ref_id(l->reader, object, &field)) {
        return false;
    }
    *out = cp_ref_find(l->pattern, id);
    if (*out < 0 || !has_value(&l->pattern->elements[*out])) {
        return fail_member(l, object, key, "unknown_operand");
    }
    return true;
}

/* A limit can have one bound. A parameter and a constant need both. */
static bool read_bounds(const Loader *l, int object, CpRefElement *element)
{
    const CpRefReader *r = l->reader;
    if (!cp_ref_micro(r, object, "min", &element->bounds[0], &element->has_min)
        || !cp_ref_micro(r, object, "max", &element->bounds[1],
                         &element->has_max)) {
        return false;
    }
    bool one = (bool)(element->has_min || element->has_max);
    bool both = (bool)(element->has_min && element->has_max);
    if (!one || (!both && element->kind != CP_REF_LIMIT)) {
        return cp_ref_fail(r, object, "missing_field");
    }
    return both && element->bounds[0] > element->bounds[1]
               ? cp_ref_fail(r, object, "contradictory_range") : true;
}

/* The optional part whose evidence gives the numbers of this element. */
static bool read_owner(const Loader *l, int object, CpRefElement *element)
{
    char part[CP_REF_ID_CAP];
    const CpRefField field = {"part", part, sizeof part, true};
    if (!cp_ref_id(l->reader, object, &field)) {
        return false;
    }
    if (part[0] == '\0') {
        return true;
    }
    int found = cp_ref_find(l->pattern, part);
    if (found < 0 || l->pattern->elements[found].kind != CP_REF_PART) {
        return fail_member(l, object, "part", "unknown_part");
    }
    cp_ref_set_add(&element->needs, (size_t)found);
    return true;
}

static bool read_constant(const Loader *l, int object, CpRefElement *element)
{
    bool single = false;
    if (!read_owner(l, object, element)
        || !cp_ref_micro(l->reader, object, "value", &element->bounds[0],
                         &single)) {
        return false;
    }
    if (!single) {
        return read_bounds(l, object, element);
    }
    if (member(l, object, "min") >= 0 || member(l, object, "max") >= 0) {
        return fail_member(l, object, "value", "contradictory_range");
    }
    element->bounds[1] = element->bounds[0];
    element->has_min = true;
    element->has_max = true;
    return true;
}

static bool read_calculation(const Loader *l, int object, CpRefElement *element)
{
    char op[CP_REF_WORD_CAP];
    const CpRefField field = {"op", op, sizeof op, false};
    if (!cp_ref_text(l->reader, object, &field)) {
        return false;
    }
    element->op = cp_ref_op_parse(op);
    if (element->op == CP_REF_OP_NONE) {
        return fail_member(l, object, "op", "invalid_value");
    }
    if (!read_operand(l, object, "a", &element->a)
        || !read_operand(l, object, "b", &element->b)) {
        return false;
    }
    CpRefDims dims;
    const CpRefElement *all = l->pattern->elements;
    if (!cp_ref_dims_apply(element->op, &all[element->a].unit->dims,
                           &all[element->b].unit->dims, &dims)
        || !cp_ref_dims_equal(&dims, &element->unit->dims)) {
        return fail_member(l, object, "unit", "unit_mismatch");
    }
    cp_ref_set_add(&element->needs, (size_t)element->a);
    cp_ref_set_add(&element->needs, (size_t)element->b);
    return true;
}

static bool read_limit(const Loader *l, int object, CpRefElement *element)
{
    if (!read_operand(l, object, "value", &element->a)) {
        return false;
    }
    if (!cp_ref_dims_equal(&l->pattern->elements[element->a].unit->dims,
                           &element->unit->dims)) {
        return fail_member(l, object, "unit", "unit_mismatch");
    }
    cp_ref_set_add(&element->needs, (size_t)element->a);
    return read_bounds(l, object, element);
}

/* Read names of earlier elements into needs. only_parts permits parts only. */
static bool read_names(const Loader *l, int object, const char *key,
                       CpRefElement *element)
{
    const CpRefArray rule = {key, 1U, (size_t)CP_REF_MAX_ELEMENTS};
    int array = CP_REF_NONE;
    if (!cp_ref_array(l->reader, object, &rule, &array)) {
        return false;
    }
    const CpJsonNode *node = cp_json_tree_node(l->reader->tree, array);
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        const CpJsonNode *item = cp_json_tree_node(l->reader->tree, child);
        int found = item->kind == CP_JSON_TOKEN_STRING
            ? cp_ref_find(l->pattern, cp_json_tree_text(l->reader->tree, child))
            : CP_REF_NONE;
        if (found < 0 || (element->kind == CP_REF_PLACEMENT
                && l->pattern->elements[found].kind != CP_REF_PART)) {
            return cp_ref_fail(l->reader, child, "unknown_item");
        }
        if (cp_ref_set_has(&element->needs, (size_t)found)) {
            return cp_ref_fail(l->reader, child, "duplicate_item");
        }
        cp_ref_set_add(&element->needs, (size_t)found);
        child = item->next;
    }
    return true;
}

static bool one_of(const char *text, const char *const *words, size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        if (cp_text_is(text, words[i])) {
            return true;
        }
    }
    return false;
}

static bool read_check(const Loader *l, int object, CpRefElement *element)
{
    static const char *const methods[] = {"calculation", "simulation", "bench",
                                          "inspection", "review"};
    static const char *const stages[] = {"schematic", "production"};
    const CpRefField fields[] = {
        {"method", element->method, sizeof element->method, false},
        {"required_at", element->stage, sizeof element->stage, false}};
    if (!cp_ref_texts(l->reader, object, fields, 2U)) {
        return false;
    }
    if (!one_of(element->method, methods, sizeof methods / sizeof methods[0])) {
        return fail_member(l, object, "method", "invalid_value");
    }
    if (!one_of(element->stage, stages, sizeof stages / sizeof stages[0])) {
        return fail_member(l, object, "required_at", "invalid_value");
    }
    return read_names(l, object, "covers", element);
}

/* The member net is a port, a net or null. It has no default. */
static bool read_pin_net(const Loader *l, int object, CpRefPin *pin)
{
    int index = member(l, object, "net");
    const CpJsonNode *node = cp_json_tree_node(l->reader->tree, index);
    pin->node = CP_REF_NONE;
    if (node != NULL && node->kind == CP_JSON_TOKEN_NULL) {
        return true;
    }
    char id[CP_REF_ID_CAP];
    const CpRefField field = {"net", id, sizeof id, false};
    if (!cp_ref_id(l->reader, object, &field)) {
        return false;
    }
    pin->node = cp_ref_find(l->pattern, id);
    return pin->node >= 0
                   && l->pattern->elements[pin->node].kind <= CP_REF_NET
               ? true : cp_ref_fail(l->reader, index, "unknown_net");
}

static bool read_pin(const Loader *l, int object, const CpRefElement *element)
{
    static const char *const keys[] = {"number", "function", "net"};
    CpRefPattern *p = l->pattern;
    if (p->pin_count >= (size_t)CP_REF_MAX_PINS) {
        return cp_ref_fail(l->reader, object, "limit_exceeded");
    }
    CpRefPin *pin = &p->pins[p->pin_count];
    const CpRefField fields[] = {
        {"number", pin->number, sizeof pin->number, false},
        {"function", pin->function, sizeof pin->function, false}};
    if (!cp_ref_keys(l->reader, object, keys, 3U)
        || !cp_ref_texts(l->reader, object, fields, 2U)
        || !read_pin_net(l, object, pin)) {
        return false;
    }
    for (size_t i = element->first; i < p->pin_count; ++i) {
        if (cp_text_is(p->pins[i].number, pin->number)) {
            return fail_member(l, object, "number", "duplicate_item");
        }
    }
    p->pin_count++;
    return true;
}

static bool read_pins(const Loader *l, int object, CpRefElement *element)
{
    const CpRefArray rule = {"pins", 1U, (size_t)CP_REF_MAX_PART_PINS};
    int array = CP_REF_NONE;
    if (!cp_ref_array(l->reader, object, &rule, &array)) {
        return false;
    }
    const CpJsonNode *node = cp_json_tree_node(l->reader->tree, array);
    element->first = l->pattern->pin_count;
    element->count = node->count;
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (!read_pin(l, child, element)) {
            return false;
        }
        child = cp_json_tree_node(l->reader->tree, child)->next;
    }
    return true;
}

/* Read an optional list of texts. A stated list is not empty. */
static bool read_texts(const Loader *l, int object, const char *key,
                       CpRefNames *names)
{
    const CpRefReader *r = l->reader;
    CpRefPattern *p = l->pattern;
    const CpRefArray rule = {key, 0U,
                             (size_t)CP_REF_MAX_ALLOWED - p->name_count};
    int array = CP_REF_NONE;
    if (!cp_ref_array(r, object, &rule, &array)) {
        return false;
    }
    const CpJsonNode *node = cp_json_tree_node(r->tree, array);
    names->first = p->name_count;
    if (node == NULL) {
        return true;
    }
    if (node->count == 0U) {
        return cp_ref_fail(r, array, "missing_item");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        const char *text = cp_json_tree_text(r->tree, child);
        if (cp_json_tree_node(r->tree, child)->kind != CP_JSON_TOKEN_STRING
            || !cp_printable(text)
            || !cp_copy(p->names[p->name_count], sizeof p->names[0], text)) {
            return cp_ref_fail(r, child, "invalid_value");
        }
        p->name_count++;
        names->count++;
        child = cp_json_tree_node(r->tree, child)->next;
    }
    return true;
}

/* The evidence covers exact orderable parts of one manufacturer, or each part
 * with one of the generic symbols, for example a resistor. */
static bool read_covered(const Loader *l, int object, CpRefElement *element)
{
    const CpRefField maker = {"manufacturer", element->manufacturer,
                              sizeof element->manufacturer, true};
    if (!cp_ref_text(l->reader, object, &maker)
        || !read_texts(l, object, "orderable_ids", &element->orderable)
        || !read_texts(l, object, "symbols", &element->symbols)) {
        return false;
    }
    bool exact = (bool)(element->orderable.count > 0U);
    if (exact != (bool)(element->manufacturer[0] != '\0')
        || (!exact && element->symbols.count == 0U)) {
        return cp_ref_fail(l->reader, object, "missing_field");
    }
    return true;
}

static bool read_part(const Loader *l, int object, CpRefElement *element)
{
    if (member(l, object, "unit") >= 0
        && !cp_ref_unit(l->reader, object, &element->unit)) {
        return false;
    }
    return (bool)(cp_ref_bool(l->reader, object, "mandatory",
                              &element->mandatory)
                  && read_covered(l, object, element)
                  && read_pins(l, object, element));
}

static bool read_kind(const Loader *l, int object, CpRefElement *element)
{
    bool unit = (bool)(element->kind >= CP_REF_PARAMETER
                       && element->kind <= CP_REF_LIMIT);
    if (unit && !cp_ref_unit(l->reader, object, &element->unit)) {
        return false;
    }
    switch (element->kind) {
    case CP_REF_PART:
        return read_part(l, object, element);
    case CP_REF_PARAMETER:
        return (bool)(read_owner(l, object, element)
                      && read_bounds(l, object, element));
    case CP_REF_CONSTANT:
        return read_constant(l, object, element);
    case CP_REF_CALCULATION:
        return read_calculation(l, object, element);
    case CP_REF_LIMIT:
        return (bool)(read_owner(l, object, element)
                      && read_limit(l, object, element));
    case CP_REF_PLACEMENT:
        return read_names(l, object, "parts", element);
    case CP_REF_CHECK:
        return read_check(l, object, element);
    case CP_REF_PORT:
    case CP_REF_NET:
    case CP_REF_KIND_COUNT:
    default:
        return true;
    }
}

/* source names an entry of sources. place is the page, table or section. */
static bool read_evidence(const Loader *l, int object, CpRefElement *element)
{
    char id[CP_REF_ID_CAP];
    const CpRefField fields[] = {
        {"source", id, sizeof id, false},
        {"place", element->place, sizeof element->place, false}};
    if (!cp_ref_texts(l->reader, object, fields, 2U)) {
        return false;
    }
    for (size_t i = 0U; i < l->pattern->source_count; ++i) {
        if (cp_text_is(l->pattern->sources[i].id, id)) {
            element->source = (int)i;
            cp_ref_digest_add(&element->digest, l->pattern->sources[i].digest);
            return true;
        }
    }
    return fail_member(l, object, "source", "unknown_source");
}

static bool read_element(const Loader *l, int object, CpRefKind kind) // NOLINT(bugprone-easily-swappable-parameters)
{
    const KindRule *rule = &RULES[(size_t)kind];
    const char *keys[12] = {"id", "meaning", NULL, NULL, NULL, NULL,
                            NULL, NULL, NULL, NULL, NULL, NULL};
    size_t count = 2U;
    for (size_t i = 0U; i < 8U && rule->keys[i][0] != '\0'; ++i) {
        keys[count] = rule->keys[i];
        count++;
    }
    if (rule->evidence) {
        keys[count] = "source";
        keys[count + 1U] = "place";
        count += 2U;
    }
    CpRefElement *element = &l->pattern->elements[l->pattern->element_count];
    element->kind = kind;
    element->source = CP_REF_NONE;
    element->a = CP_REF_NONE;
    element->b = CP_REF_NONE;
    element->digest = cp_ref_digest(l->reader->tree, object, NULL);
    const CpRefField id = {"id", element->id, sizeof element->id, false};
    const CpRefField meaning = {"meaning", element->meaning,
                                sizeof element->meaning, false};
    if (!cp_ref_keys(l->reader, object, keys, count)
        || !cp_ref_id(l->reader, object, &id)
        || !cp_ref_text(l->reader, object, &meaning)) {
        return false;
    }
    if (cp_ref_find(l->pattern, element->id) >= 0) {
        return fail_member(l, object, "id", "duplicate_item");
    }
    if ((rule->evidence && !read_evidence(l, object, element))
        || !read_kind(l, object, element)) {
        return false;
    }
    l->pattern->element_count++;
    return true;
}

static bool read_kind_array(const Loader *l, int array, CpRefKind kind) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpJsonNode *node = cp_json_tree_node(l->reader->tree, array);
    size_t count = node == NULL ? 0U : node->count;
    int child = node == NULL ? CP_REF_NONE : node->first;
    for (size_t i = 0U; i < count && child >= 0; ++i) {
        if (!read_element(l, child, kind)) {
            return false;
        }
        child = cp_json_tree_node(l->reader->tree, child)->next;
    }
    return true;
}

static bool read_kinds(const Loader *l)
{
    for (size_t k = 0U; k < (size_t)CP_REF_KIND_COUNT; ++k) {
        const CpRefArray rule = {RULES[k].array, RULES[k].least, RULES[k].most};
        int array = CP_REF_NONE;
        if (!cp_ref_array(l->reader, 0, &rule, &array)
            || !read_kind_array(l, array, (CpRefKind)k)) {
            return false;
        }
    }
    return true;
}

/* sha256 is null when the source has no fixed content. The report says so. */
static bool read_hash(const Loader *l, int object, CpRefSource *source)
{
    int index = member(l, object, "sha256");
    const CpJsonNode *node = cp_json_tree_node(l->reader->tree, index);
    if (node != NULL && node->kind == CP_JSON_TOKEN_NULL) {
        return true;
    }
    const CpRefField field = {"sha256", source->sha256, sizeof source->sha256,
                              false};
    if (!cp_ref_text(l->reader, object, &field)) {
        return false;
    }
    return cp_is_hex(source->sha256, 64U, 64U)
               ? true : cp_ref_fail(l->reader, index, "invalid_value");
}

static bool read_source(const Loader *l, int object)
{
    static const char *const keys[] = {"id", "title", "revision", "locator",
                                       "sha256"};
    CpRefPattern *p = l->pattern;
    CpRefSource *source = &p->sources[p->source_count];
    const CpRefField id = {"id", source->id, sizeof source->id, false};
    const CpRefField fields[] = {
        {"title", source->title, sizeof source->title, false},
        {"revision", source->revision, sizeof source->revision, false},
        {"locator", source->locator, sizeof source->locator, false}};
    if (!cp_ref_keys(l->reader, object, keys, 5U)
        || !cp_ref_id(l->reader, object, &id)
        || !cp_ref_texts(l->reader, object, fields, 3U)
        || !read_hash(l, object, source)) {
        return false;
    }
    for (size_t i = 0U; i < p->source_count; ++i) {
        if (cp_text_is(p->sources[i].id, source->id)) {
            return fail_member(l, object, "id", "duplicate_item");
        }
    }
    source->digest = cp_ref_digest(l->reader->tree, object, NULL);
    p->source_count++;
    return true;
}

static bool read_sources(const Loader *l)
{
    const CpRefArray rule = {"sources", 1U, (size_t)CP_REF_MAX_SOURCES};
    int array = CP_REF_NONE;
    if (!cp_ref_array(l->reader, 0, &rule, &array)) {
        return false;
    }
    const CpJsonNode *node = cp_json_tree_node(l->reader->tree, array);
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (!read_source(l, child)) {
            return false;
        }
        child = cp_json_tree_node(l->reader->tree, child)->next;
    }
    return true;
}

/* YYYY-MM-DD with a day that the month can have. */
static bool date_ok(const char *date)
{
    static const int days[] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const char *form = "0000-00-00";
    for (size_t i = 0U; i < 11U; ++i) {
        bool digit = (bool)(date[i] >= '0' && date[i] <= '9');
        if (form[i] == '0' ? !digit : date[i] != form[i]) {
            return false;
        }
    }
    int month = ((date[5] - '0') * 10) + (date[6] - '0');
    int day = ((date[8] - '0') * 10) + (date[9] - '0');
    return (bool)(month >= 1 && month <= 12 && day >= 1
                  && day <= days[month - 1]);
}

static bool read_review(const Loader *l)
{
    static const char *const keys[] = {"reviewer", "date", "statement",
                                       "digest"};
    int object = member(l, 0, "review");
    CpRefReview *review = &l->pattern->review;
    if (object < 0) {
        return true;
    }
    const CpRefField fields[] = {
        {"reviewer", review->reviewer, sizeof review->reviewer, false},
        {"date", review->date, sizeof review->date, false},
        {"statement", review->statement, sizeof review->statement, false},
        {"digest", review->digest, sizeof review->digest, false}};
    if (!cp_ref_keys(l->reader, object, keys, 4U)
        || !cp_ref_texts(l->reader, object, fields, 4U)) {
        return false;
    }
    if (!date_ok(review->date)) {
        return fail_member(l, object, "date", "invalid_value");
    }
    review->stated = true;
    return cp_part_hash_ok(review->digest)
               ? true : fail_member(l, object, "digest", "invalid_value");
}

/* Count the pins of one part on a node. */
static size_t count_pins(const CpRefPattern *p, const CpRefElement *part,
                         size_t node)
{
    size_t pins = 0U;
    for (size_t i = 0U; i < part->count; ++i) {
        pins += p->pins[part->first + i].node == (int)node ? 1U : 0U;
    }
    return pins;
}

/* A port needs a pin of a mandatory part. A net joins at least two pins. Thus
 * no name of the pattern is without effect. */
static bool check_nets(const Loader *l)
{
    const CpRefPattern *p = l->pattern;
    for (size_t n = 0U; n < p->element_count; ++n) {
        size_t pins = 0U;
        size_t fixed = 0U;
        if (p->elements[n].kind > CP_REF_NET) {
            return true;
        }
        for (size_t e = n; e < p->element_count; ++e) {
            size_t joined = count_pins(p, &p->elements[e], n);
            pins += joined;
            fixed += p->elements[e].mandatory ? joined : 0U;
        }
        bool port = (bool)(p->elements[n].kind == CP_REF_PORT);
        if (fixed == 0U || (!port && pins < 2U)) {
            return cp_ref_fail(l->reader, member(l, 0, port ? "ports" : "nets"),
                               "unused_net");
        }
    }
    return true;
}

/* Each document is the evidence of an element. */
static bool check_sources(const Loader *l)
{
    const CpRefPattern *p = l->pattern;
    for (size_t i = 0U; i < p->source_count; ++i) {
        bool cited = false;
        for (size_t k = 0U; k < p->element_count; ++k) {
            cited = (bool)(cited || p->elements[k].source == (int)i);
        }
        if (!cited) {
            return cp_ref_fail(l->reader, member(l, 0, "sources"),
                               "unused_source");
        }
    }
    return true;
}

static uint64_t head_digest(const CpRefPattern *p)
{
    uint64_t hash = 14695981039346656037ULL;
    cp_part_digest_text(&hash, p->id);
    cp_part_digest_text(&hash, p->title);
    cp_part_digest_text(&hash, p->revision);
    cp_part_digest_text(&hash, p->function);
    return hash;
}

const char *cp_ref_circuit_schema(void)
{
    return "copperline.reference-circuit.v1";
}

bool cp_ref_pattern_read(const CpRefReader *reader, CpRefPattern *pattern)
{
    static const char *const keys[] = {"schema", "id", "title", "revision",
        "function", "sources", "ports", "nets", "parts", "parameters",
        "constants", "calculations", "limits", "placement", "verification",
        "review"};
    const Loader l = {reader, pattern};
    char schema[CP_REF_NAME_CAP];
    const CpRefField name = {"schema", schema, sizeof schema, false};
    const CpRefField id = {"id", pattern->id, sizeof pattern->id, false};
    const CpRefField fields[] = {
        {"title", pattern->title, sizeof pattern->title, false},
        {"revision", pattern->revision, sizeof pattern->revision, false},
        {"function", pattern->function, sizeof pattern->function, false}};
    if (!cp_ref_text(reader, 0, &name)) {
        return false;
    }
    if (!cp_text_is(schema, cp_ref_circuit_schema())) {
        return fail_member(&l, 0, "schema", "unsupported_schema");
    }
    if (!cp_ref_keys(reader, 0, keys, sizeof keys / sizeof keys[0])
        || !cp_ref_id(reader, 0, &id) || !cp_ref_texts(reader, 0, fields, 3U)
        || !read_sources(&l) || !read_kinds(&l) || !check_nets(&l)
        || !check_sources(&l)
        || !read_review(&l)) {
        return false;
    }
    pattern->head_digest = head_digest(pattern);
    return cp_hash_format(pattern->digest,
                          cp_ref_digest(reader->tree, 0, "review"));
}

const char *cp_ref_review_status(const CpRefPattern *pattern)
{
    if (!pattern->review.stated) {
        return "unreviewed";
    }
    return cp_text_is(pattern->review.digest, pattern->digest) ? "current"
                                                               : "stale";
}
