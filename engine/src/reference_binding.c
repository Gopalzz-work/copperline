#include "reference_binding.h"
#include "status.h"
#include "text.h"

const char *cp_ref_binding_schema(void)
{
    return "copperline.reference-binding.v1";
}

const char *cp_ref_checker_id(void)
{
    return "copperline.reference-checker.1";
}

/* Items are in this order: the circuit, its connections, its elements without the verification
 * cases, the requirements, the verification cases. Each item thus depends only
 * on earlier items. */
static size_t item_index(const CpRefSubject *s, size_t element)
{
    bool check = (bool)(s->pattern->elements[element].kind == CP_REF_CHECK);
    return element + (size_t)CP_REF_FIXED_ITEMS
           + (check ? s->instance->link_count : 0U);
}

static size_t first_check(const CpRefPattern *pattern)
{
    size_t index = 0U;
    while (index < pattern->element_count
           && pattern->elements[index].kind != CP_REF_CHECK) {
        index++;
    }
    return index;
}

static CpRefItem *add_item(CpRefBoundInstance *bound, const char *kind,
                           const char *id) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpRefItem *item = &bound->items[bound->item_count];
    CpText text;
    cp_text_init(&text, item->name, sizeof item->name);
    cp_text_add(&text, kind);
    cp_text_char(&text, ':');
    cp_text_add(&text, id);
    bound->item_count++;
    return item;
}

static const char *node_name(const CpRefPattern *pattern, int node)
{
    return node < 0 ? "" : pattern->elements[node].id;
}

/* The statements of the instance about one part: its use, its record and its
 * local edits. */
static uint64_t part_digest(const CpRefSubject *s, int element)
{
    const CpRefPartUse *use = cp_ref_use_of(s->instance, element);
    if (use == NULL) {
        return 0U;
    }
    uint64_t hash = use->digest;
    cp_part_digest_text(&hash, s->result->parts[element].hash);
    for (size_t i = 0U; i < s->instance->edit_count; ++i) {
        if (s->instance->edits[i].element == element) {
            cp_ref_digest_add(&hash, s->instance->edits[i].digest);
        }
    }
    return hash;
}

static uint64_t instance_digest(const CpRefSubject *s, int element)
{
    const CpRefElement *item = &s->pattern->elements[element];
    if (item->kind == CP_REF_PART) {
        return part_digest(s, element);
    }
    if (item->kind == CP_REF_PORT) {
        const CpRefConnection *own = cp_ref_connection_of(s->instance, element);
        return own == NULL ? 0U : own->digest;
    }
    if (item->kind == CP_REF_PARAMETER) {
        const CpRefInput *input = cp_ref_input_of(s->instance, element);
        return input == NULL ? 0U : input->digest;
    }
    return 0U;
}

/* The connection set: each pin with its net, which parts are fitted, and the
 * local edits. A value or a record of a part is not in it. */
static void add_connections(const CpRefSubject *s, CpRefBoundInstance *bound)
{
    const CpRefPattern *p = s->pattern;
    CpRefItem *item = add_item(bound, "connections", "pins");
    for (size_t i = 0U; i < p->element_count; ++i) {
        const CpRefElement *part = &p->elements[i];
        if (part->kind != CP_REF_PART) {
            continue;
        }
        const CpRefPartUse *use = cp_ref_use_of(s->instance, (int)i);
        cp_part_digest_text(&item->reference, part->id);
        cp_ref_digest_add(&item->instance,
                          use != NULL && use->fitted ? 1U : 2U);
        for (size_t k = part->first; k < part->first + part->count; ++k) {
            cp_part_digest_text(&item->reference, p->pins[k].number);
            cp_part_digest_text(&item->reference, p->pins[k].function);
            cp_part_digest_text(&item->reference,
                                node_name(p, p->pins[k].node));
            cp_part_digest_text(&item->instance,
                                node_name(p, s->result->pins[k].node));
        }
    }
}

/* Another connection can change each value, condition and test result. */
static bool needs_connections(CpRefKind kind)
{
    return (bool)(kind == CP_REF_PARAMETER || kind == CP_REF_CALCULATION
                  || kind == CP_REF_CHECK);
}

/* A net of a port brings its supply or load, so each operating condition
 * depends on each port. A verification case also depends on each requirement
 * that it proves. */
static void add_needs(const CpRefSubject *s, size_t element, CpRefItem *item)
{
    const CpRefPattern *p = s->pattern;
    if (needs_connections(p->elements[element].kind)) {
        cp_ref_set_add(&item->needs, (size_t)CP_REF_CONNECTIONS);
    }
    for (size_t i = 0U; i < element; ++i) {
        if (cp_ref_set_has(&p->elements[element].needs, i)) {
            cp_ref_set_add(&item->needs, item_index(s, i));
        }
    }
    for (size_t i = 0U; i < element; ++i) {
        if (p->elements[element].kind == CP_REF_PARAMETER
            && p->elements[i].kind == CP_REF_PORT) {
            cp_ref_set_add(&item->needs, item_index(s, i));
        }
    }
    if (p->elements[element].kind != CP_REF_CHECK) {
        return;
    }
    for (size_t i = 0U; i < s->instance->link_count; ++i) {
        if (cp_ref_set_has(&s->instance->links[i].checks, element)) {
            cp_ref_set_add(&item->needs, first_check(p) + (size_t)CP_REF_FIXED_ITEMS + i);
        }
    }
}

static void add_elements(const CpRefSubject *s, CpRefBoundInstance *bound,
                         size_t from, size_t to) // NOLINT(bugprone-easily-swappable-parameters)
{
    for (size_t i = from; i < to; ++i) {
        const CpRefElement *element = &s->pattern->elements[i];
        CpRefItem *item = add_item(bound, cp_ref_kind_name(element->kind),
                                   element->id);
        item->reference = element->digest;
        item->instance = instance_digest(s, (int)i);
        add_needs(s, i, item);
    }
}

static void add_covers(const CpRefSubject *s, const CpRefLink *link,
                       const CpOperatingCase *point, CpRefItem *item)
{
    for (size_t i = 0U; i < point->condition_count; ++i) {
        int element = cp_ref_cover_of(s->instance, link,
                                      point->conditions[i].name);
        if (element >= 0) {
            cp_ref_set_add(&item->needs, item_index(s, (size_t)element));
        }
    }
}

/* Add what one test covers: earlier tests to proof, and other items to item. */
static void add_test(const CpRefSubject *s, size_t test, CpRefSet *proof,
                     CpRefItem *item)
{
    const CpRefPattern *p = s->pattern;
    for (size_t k = 0U; k < test; ++k) {
        if (!cp_ref_set_has(&p->elements[test].needs, k)) {
            continue;
        }
        if (p->elements[k].kind == CP_REF_CHECK) {
            cp_ref_set_add(proof, k);
        } else {
            cp_ref_set_add(&item->needs, item_index(s, k));
        }
    }
}

/* A test comes after the requirements. Thus the requirement takes the content
 * of its tests and the items that they cover. A test can cover an earlier test,
 * so the last test is first. */
static void add_proof(const CpRefSubject *s, const CpRefLink *link,
                      CpRefItem *item)
{
    const CpRefPattern *p = s->pattern;
    CpRefSet proof = link->checks;
    for (size_t i = p->element_count; i > first_check(p); --i) {
        if (cp_ref_set_has(&proof, i - 1U)) {
            cp_ref_digest_add(&item->reference, p->elements[i - 1U].digest);
            cp_ref_set_add(&item->needs, (size_t)CP_REF_CONNECTIONS);
            add_test(s, i - 1U, &proof, item);
        }
    }
}

static void add_link(const CpRefSubject *s, const CpRefLink *link,
                     CpRefBoundInstance *bound)
{
    const CpRequirement *requirement = &s->requirements->document.requirements
                                            .requirements[link->requirement];
    CpRefItem *item = add_item(bound, "requirement", requirement->id);
    item->instance = link->digest;
    add_proof(s, link, item);
    if (link->calculation < 0) {
        return;
    }
    cp_ref_set_add(&item->needs, item_index(s, (size_t)link->calculation));
    for (size_t i = 0U; i < requirement->case_count; ++i) {
        add_covers(s, link, &requirement->cases[i], item);
    }
}

void cp_ref_binding_add(const CpRefSubject *subject, CpRefBinding *binding)
{
    const CpRefPattern *p = subject->pattern;
    CpRefBoundInstance *bound = &binding->instances[binding->instance_count];
    size_t checks = first_check(p);
    if (!cp_copy(bound->id, sizeof bound->id, subject->instance->id)
        || !cp_copy(bound->circuit, sizeof bound->circuit, p->id)
        || !cp_copy(bound->revision, sizeof bound->revision, p->revision)) {
        return;
    }
    add_item(bound, "circuit", p->id)->reference = p->head_digest;
    add_connections(subject, bound);
    add_elements(subject, bound, 0U, checks);
    for (size_t i = 0U; i < subject->instance->link_count; ++i) {
        add_link(subject, &subject->instance->links[i], bound);
    }
    add_elements(subject, bound, checks, p->element_count);
    binding->instance_count++;
}

bool cp_ref_binding_digest(const CpRefBinding *binding, char out[32])
{
    uint64_t hash = 14695981039346656037ULL;
    cp_part_digest_text(&hash, cp_ref_binding_schema());
    cp_part_digest_text(&hash, binding->checker);
    cp_part_digest_text(&hash, binding->design);
    for (size_t i = 0U; i < binding->instance_count; ++i) {
        const CpRefBoundInstance *bound = &binding->instances[i];
        cp_part_digest_text(&hash, bound->id);
        cp_part_digest_text(&hash, bound->circuit);
        cp_part_digest_text(&hash, bound->revision);
        cp_ref_digest_add(&hash, (uint64_t)bound->item_count);
        for (size_t k = 0U; k < bound->item_count; ++k) {
            cp_part_digest_text(&hash, bound->items[k].name);
            cp_ref_digest_add(&hash, bound->items[k].reference);
            cp_ref_digest_add(&hash, bound->items[k].instance);
        }
    }
    return cp_hash_format(out, hash);
}

/* Read fnv1a64: and 16 hexadecimal digits. An omitted digest is zero. */
static bool read_digest(const CpRefReader *reader, int object, const char *key,
                        uint64_t *out)
{
    char text[32];
    const CpRefField field = {key, text, sizeof text, true};
    *out = 0U;
    if (!cp_ref_text(reader, object, &field)) {
        return false;
    }
    if (text[0] == '\0') {
        return true;
    }
    if (!cp_part_hash_ok(text)) {
        return cp_ref_fail(reader,
            cp_json_tree_member(reader->tree, object, key), "invalid_value");
    }
    for (size_t i = 8U; i < 24U; ++i) {
        bool digit = (bool)(text[i] <= '9');
        unsigned value = (unsigned)(text[i] - (digit ? '0' : 'a'));
        *out = (*out << 4U) | (uint64_t)(value + (digit ? 0U : 10U));
    }
    return true;
}

static bool read_item(const CpRefReader *reader, int object,
                      CpRefBoundInstance *bound)
{
    static const char *const keys[] = {"item", "reference", "instance"};
    CpRefItem *item = &bound->items[bound->item_count];
    const CpRefField name = {"item", item->name, sizeof item->name, false};
    if (!cp_ref_keys(reader, object, keys, 3U)
        || !cp_ref_text(reader, object, &name)
        || !read_digest(reader, object, "reference", &item->reference)
        || !read_digest(reader, object, "instance", &item->instance)) {
        return false;
    }
    for (size_t i = 0U; i < bound->item_count; ++i) {
        if (cp_text_is(bound->items[i].name, item->name)) {
            return cp_ref_fail(reader, object, "duplicate_item");
        }
    }
    bound->item_count++;
    return true;
}

static bool read_instance(const CpRefReader *reader, int object,
                          CpRefBinding *binding)
{
    static const char *const keys[] = {"id", "circuit", "revision", "items"};
    CpRefBoundInstance *bound = &binding->instances[binding->instance_count];
    const CpRefField fields[] = {
        {"id", bound->id, sizeof bound->id, false},
        {"circuit", bound->circuit, sizeof bound->circuit, false},
        {"revision", bound->revision, sizeof bound->revision, false}};
    const CpRefArray rule = {"items", 1U, (size_t)CP_REF_MAX_ITEMS};
    int array = CP_REF_NONE;
    if (!cp_ref_keys(reader, object, keys, 4U)
        || !cp_ref_texts(reader, object, fields, 3U)
        || !cp_ref_array(reader, object, &rule, &array)) {
        return false;
    }
    for (size_t i = 0U; i < binding->instance_count; ++i) {
        if (cp_text_is(binding->instances[i].id, bound->id)) {
            return cp_ref_fail(reader, object, "duplicate_item");
        }
    }
    const CpJsonNode *node = cp_json_tree_node(reader->tree, array);
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (!read_item(reader, child, bound)) {
            return false;
        }
        child = cp_json_tree_node(reader->tree, child)->next;
    }
    binding->instance_count++;
    return true;
}

static bool read_head(const CpRefReader *reader, CpRefBinding *binding)
{
    static const char *const keys[] = {"schema", "checker", "design",
                                       "instances", "digest"};
    char schema[CP_REF_NAME_CAP];
    const CpRefField name = {"schema", schema, sizeof schema, false};
    const CpRefField fields[] = {
        {"checker", binding->checker, sizeof binding->checker, false},
        {"design", binding->design, sizeof binding->design, false},
        {"digest", binding->digest, sizeof binding->digest, false}};
    if (!cp_ref_text(reader, 0, &name)) {
        return false;
    }
    if (!cp_text_is(schema, cp_ref_binding_schema())) {
        return cp_ref_fail(reader,
            cp_json_tree_member(reader->tree, 0, "schema"),
            "unsupported_schema");
    }
    return (bool)(cp_ref_keys(reader, 0, keys, 5U)
                  && cp_ref_texts(reader, 0, fields, 3U));
}

bool cp_ref_binding_read(const CpRefReader *reader, CpRefBinding *binding)
{
    const CpRefArray rule = {"instances", 1U, (size_t)CP_REF_MAX_INSTANCES};
    int array = CP_REF_NONE;
    if (!read_head(reader, binding)
        || !cp_ref_array(reader, 0, &rule, &array)) {
        return false;
    }
    const CpJsonNode *node = cp_json_tree_node(reader->tree, array);
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (!read_instance(reader, child, binding)) {
            return false;
        }
        child = cp_json_tree_node(reader->tree, child)->next;
    }
    char digest[32];
    if (!cp_ref_binding_digest(binding, digest)
        || !cp_text_is(digest, binding->digest)) {
        return cp_ref_fail(reader,
            cp_json_tree_member(reader->tree, 0, "digest"), "digest_mismatch");
    }
    return true;
}

static bool changed(const CpRefItem *item)
{
    return (bool)(!item->present || item->reference_changed
                  || item->instance_changed);
}

bool cp_ref_item_open(const CpRefItem *item)
{
    return (bool)(changed(item) || !cp_ref_set_empty(&item->causes));
}

/* Find the changed items that this item depends on, also through others. */
static void find_causes(const CpRefBoundInstance *bound, size_t index,
                        CpRefItem *item)
{
    for (size_t i = 0U; i < index; ++i) {
        if (!cp_ref_set_has(&item->needs, i)) {
            continue;
        }
        if (changed(&bound->items[i])) {
            cp_ref_set_add(&item->causes, i);
        }
        cp_ref_set_join(&item->causes, &bound->items[i].causes);
    }
}

static void compare_item(CpRefItem *item, CpRefBoundInstance *reviewed)
{
    for (size_t i = 0U; i < reviewed->item_count; ++i) {
        CpRefItem *old = &reviewed->items[i];
        if (cp_text_is(old->name, item->name)) {
            old->present = true;
            item->present = true;
            item->reference_changed = (bool)(old->reference != item->reference);
            item->instance_changed = (bool)(old->instance != item->instance);
            return;
        }
    }
}

static size_t compare_instance(CpRefBoundInstance *bound,
                               CpRefBoundInstance *reviewed)
{
    size_t open = 0U;
    bound->present = true;
    reviewed->present = true;
    for (size_t i = 0U; i < bound->item_count; ++i) {
        compare_item(&bound->items[i], reviewed);
        find_causes(bound, i, &bound->items[i]);
        open += cp_ref_item_open(&bound->items[i]) ? 1U : 0U;
    }
    for (size_t i = 0U; i < reviewed->item_count; ++i) {
        open += reviewed->items[i].present ? 0U : 1U;
    }
    return open;
}

/* Return the number of open items, or one for a new instance. */
static size_t compare_bound(CpRefBoundInstance *bound, CpRefBinding *reviewed)
{
    for (size_t i = 0U; i < reviewed->instance_count; ++i) {
        if (cp_text_is(reviewed->instances[i].id, bound->id)) {
            return compare_instance(bound, &reviewed->instances[i]);
        }
    }
    return 1U;
}

size_t cp_ref_binding_compare(CpRefBinding *current, CpRefBinding *reviewed)
{
    size_t open = 0U;
    for (size_t i = 0U; i < current->instance_count; ++i) {
        open += compare_bound(&current->instances[i], reviewed);
    }
    for (size_t k = 0U; k < reviewed->instance_count; ++k) {
        open += reviewed->instances[k].present ? 0U : 1U;
    }
    open += cp_text_is(current->checker, reviewed->checker) ? 0U : 1U;
    open += cp_text_is(current->design, reviewed->design) ? 0U : 1U;
    return open;
}
