#include "part_binding.h"
#include "requirements_internal.h"
#include "status.h"
#include "text.h"

typedef struct {
    const char *key;
    char *out;
    size_t cap;
    bool hash;
    bool required;
    bool optional;
} BindingField;

typedef struct {
    const CpJsonTree *tree;
    CpPartLoadError *error;
} BindingLoader;

enum {
    HEAD_FIELDS = 15,
    PIN_FIELDS = 5,
    MICRO = 1000000
};

static void put(char *out, size_t cap, const char *text)
{
    CpText writer;
    cp_text_init(&writer, out, cap);
    cp_text_add(&writer, text);
}

/* A length before each text keeps two neighbour members apart. */
static void digest_text(uint64_t *hash, const char *text)
{
    size_t length = 0U;
    while (text[length] != '\0') {
        length++;
    }
    unsigned char size[4];
    for (size_t i = 0U; i < sizeof size; ++i) {
        size[i] = (unsigned char)((length >> (8U * i)) & 0xFFU);
    }
    cp_hash_fnv1a_update(hash, size, sizeof size);
    cp_hash_fnv1a_update(hash, (const unsigned char *)text, length);
}

const char *cp_part_checker_id(void)
{
    return "copperline.part-checker.2";
}

bool cp_part_binding_digest(const CpPartBinding *binding, char out[32])
{
    if (binding == NULL || out == NULL) {
        return false;
    }
    const char *const head[] = {"copperline.part-binding.v1", binding->outcome,
        binding->orderable_id, binding->record_hash, binding->profile,
        binding->build, binding->symbol_table_hash,
        binding->footprint_table_hash, binding->symbols_hash,
        binding->footprint, binding->footprint_hash, binding->symbol,
        binding->library_hash, binding->definition_hash};
    uint64_t hash = 14695981039346656037ULL;
    if (binding->checker[0] != '\0') {
        digest_text(&hash, binding->checker);
    }
    for (size_t i = 0U; i < sizeof head / sizeof head[0]; ++i) {
        digest_text(&hash, head[i]);
    }
    for (size_t i = 0U; i < binding->pin_count; ++i) {
        const CpBindingPin *pin = &binding->pins[i];
        digest_text(&hash, pin->pad);
        digest_text(&hash, pin->number);
        digest_text(&hash, pin->function);
        digest_text(&hash, pin->name);
        digest_text(&hash, pin->type);
        const unsigned char unit[2] = {(unsigned char)(pin->unit & 0xFFU),
                                       (unsigned char)((pin->unit >> 8U) & 0xFFU)};
        cp_hash_fnv1a_update(&hash, unit, sizeof unit);
    }
    return cp_hash_format(out, hash);
}

static bool fail(const BindingLoader *l, int node, const char *reason)
{
    if (l->error->reason[0] == '\0') {
        put(l->error->reason, sizeof l->error->reason, reason);
        cp_json_tree_path(l->tree, node, l->error->path,
                          sizeof l->error->path);
    }
    return false;
}

static bool hash_ok(const char *text)
{
    const char prefix[] = "fnv1a64:";
    for (size_t i = 0U; i < sizeof prefix - 1U; ++i) {
        if (text[i] != prefix[i]) {
            return false;
        }
    }
    const char *digits = &text[sizeof prefix - 1U];
    for (size_t i = 0U; digits[i] != '\0'; ++i) {
        if (digits[i] >= 'A' && digits[i] <= 'F') {
            return false;
        }
    }
    return cp_is_hex(digits, 16U, 16U);
}

static bool read_field(const BindingLoader *l, int object,
                       const BindingField *field)
{
    int node = cp_json_tree_member(l->tree, object, field->key);
    const CpJsonNode *found = cp_json_tree_node(l->tree, node);
    if (found == NULL) {
        return field->optional ? true : fail(l, object, "missing_field");
    }
    if (found->kind != CP_JSON_TOKEN_STRING) {
        return fail(l, node, "malformed_field");
    }
    const char *text = cp_json_tree_text(l->tree, node);
    if (!cp_copy(field->out, field->cap, text)) {
        return fail(l, node, "limit_exceeded");
    }
    if ((field->required && text[0] == '\0')
        || (field->hash && text[0] != '\0' && !hash_ok(text))) {
        return fail(l, node, "invalid_value");
    }
    return true;
}

static bool known_key(const char *key, const BindingField *fields, size_t count,
                      const char *extra)
{
    if (cp_text_is(key, extra)) {
        return true;
    }
    for (size_t i = 0U; i < count; ++i) {
        if (cp_text_is(key, fields[i].key)) {
            return true;
        }
    }
    return false;
}

static bool read_object(const BindingLoader *l, int object,
                        const BindingField *fields, size_t count,
                        const char *extra)
{
    const CpJsonNode *node = cp_json_tree_node(l->tree, object);
    if (node == NULL || node->kind != CP_JSON_TOKEN_OBJECT_BEGIN) {
        return fail(l, object, "malformed_field");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (!known_key(cp_json_tree_key(l->tree, child), fields, count, extra)) {
            return fail(l, child, "unsupported_field");
        }
        child = cp_json_tree_node(l->tree, child)->next;
    }
    for (size_t i = 0U; i < count; ++i) {
        if (!read_field(l, object, &fields[i])) {
            return false;
        }
    }
    return true;
}

static bool read_pin(const BindingLoader *l, int object, CpBindingPin *pin)
{
    const BindingField fields[PIN_FIELDS] = {
        {"pad", pin->pad, sizeof pin->pad, false, true, false},
        {"number", pin->number, sizeof pin->number, false, true, false},
        {"function", pin->function, sizeof pin->function, false, true, false},
        {"symbol_name", pin->name, sizeof pin->name, false, false, false},
        {"type", pin->type, sizeof pin->type, false, true, false}};
    if (!read_object(l, object, fields, PIN_FIELDS, "symbol_unit")) {
        return false;
    }
    int unit = cp_json_tree_member(l->tree, object, "symbol_unit");
    const CpJsonNode *node = cp_json_tree_node(l->tree, unit);
    int64_t value = 0;
    if (node == NULL) {
        return fail(l, object, "missing_field");
    }
    if (node->kind != CP_JSON_TOKEN_NUMBER
        || !cp_json_number_micro(cp_json_tree_text(l->tree, unit),
                                 node->text_len, &value)
        || value < 0 || value % MICRO != 0 || value / MICRO > 9999) {
        return fail(l, unit, "invalid_value");
    }
    pin->unit = (unsigned)(value / MICRO);
    return true;
}

static bool read_pins(const BindingLoader *l, CpPartBinding *binding)
{
    int array = cp_json_tree_member(l->tree, 0, "pin_map");
    const CpJsonNode *node = cp_json_tree_node(l->tree, array);
    if (node == NULL) {
        return fail(l, 0, "missing_field");
    }
    if (node->kind != CP_JSON_TOKEN_ARRAY_BEGIN) {
        return fail(l, array, "malformed_field");
    }
    if (node->count > (size_t)CP_PART_MAX_PADS) {
        return fail(l, array, "limit_exceeded");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (!read_pin(l, child, &binding->pins[i])) {
            return false;
        }
        binding->pin_count++;
        child = cp_json_tree_node(l->tree, child)->next;
    }
    return true;
}

/* A verified match needs a symbol and pins. A confirmed miss has none. */
static bool outcome_ok(const CpPartBinding *b)
{
    bool symbol = (bool)(b->symbol[0] != '\0' && b->library_hash[0] != '\0'
                         && b->definition_hash[0] != '\0' && b->pin_count > 0U);
    bool none = (bool)(b->symbol[0] == '\0' && b->library_hash[0] == '\0'
                       && b->definition_hash[0] == '\0' && b->pin_count == 0U);
    if (cp_text_is(b->outcome, "verified_match")) {
        return symbol;
    }
    return (bool)(cp_text_is(b->outcome, "confirmed_miss") && none);
}

static bool load_members(const BindingLoader *l, CpPartBinding *b)
{
    char schema[64] = {0};
    const BindingField fields[HEAD_FIELDS + 1] = {
        {"schema", schema, sizeof schema, false, true, false},
        {"checker", b->checker, sizeof b->checker, false, true, true},
        {"outcome", b->outcome, sizeof b->outcome, false, true, false},
        {"orderable_id", b->orderable_id, sizeof b->orderable_id, false, true, false},
        {"record_hash", b->record_hash, sizeof b->record_hash, true, true, false},
        {"profile", b->profile, sizeof b->profile, false, true, false},
        {"build", b->build, sizeof b->build, false, true, false},
        {"symbol_table_hash", b->symbol_table_hash,
         sizeof b->symbol_table_hash, true, true, false},
        {"footprint_table_hash", b->footprint_table_hash,
         sizeof b->footprint_table_hash, true, true, false},
        {"symbols_hash", b->symbols_hash, sizeof b->symbols_hash, true, true, false},
        {"footprint", b->footprint, sizeof b->footprint, false, true, false},
        {"footprint_hash", b->footprint_hash, sizeof b->footprint_hash, true,
         true, false},
        {"symbol", b->symbol, sizeof b->symbol, false, false, false},
        {"library_hash", b->library_hash, sizeof b->library_hash, true, false, false},
        {"definition_hash", b->definition_hash, sizeof b->definition_hash,
         true, false, false},
        {"digest", b->digest, sizeof b->digest, true, true, false}};
    int stated = cp_json_tree_member(l->tree, 0, "schema");
    if (stated >= 0 && !cp_text_is(cp_json_tree_text(l->tree, stated),
                                   "copperline.part-binding.v1")) {
        return fail(l, stated, "unsupported_schema");
    }
    if (!read_object(l, 0, fields, sizeof fields / sizeof fields[0], "pin_map")
        || !read_pins(l, b)) {
        return false;
    }
    char digest[32];
    if (!cp_part_binding_digest(b, digest) || !cp_text_is(digest, b->digest)) {
        return fail(l, cp_json_tree_member(l->tree, 0, "digest"),
                    "digest_mismatch");
    }
    return outcome_ok(b) ? true
                         : fail(l, cp_json_tree_member(l->tree, 0, "outcome"),
                                "invalid_value");
}

bool cp_part_binding_load(const char *text, size_t len, CpJsonTree *tree,
                          CpPartBinding *binding, CpPartLoadError *error)
{
    if (text == NULL || tree == NULL || binding == NULL || error == NULL) {
        return false;
    }
    cp_zero_bytes(binding, sizeof *binding);
    cp_zero_bytes(error, sizeof *error);
    const BindingLoader loader = {tree, error};
    CpJsonTreeStatus status = cp_json_tree_parse(tree, text, len);
    if (status == CP_JSON_TREE_DUPLICATE_KEY) {
        return fail(&loader, tree->error_node, "duplicate_field");
    }
    if (status != CP_JSON_TREE_OK) {
        return fail(&loader, tree->error_node,
                    status == CP_JSON_TREE_LIMIT ? "limit_exceeded"
                                                 : "invalid_json");
    }
    return load_members(&loader, binding);
}

void cp_part_binding_change(CpBindingChanges *changes,
                            const CpBindingChange *change)
{
    if (changes == NULL || change == NULL) {
        return;
    }
    changes->count++;
    if (change->stale) {
        changes->stale++;
    }
    if (changes->stored < (size_t)CP_BINDING_MAX_CHANGES) {
        changes->items[changes->stored] = *change;
        changes->stored++;
    }
}

typedef struct {
    const char *item;
    const char *reviewed;
    const char *target;
    bool stale;
} Pair;

static void compare_pair(CpBindingChanges *changes, const Pair *pair,
                         const char *pad)
{
    if (cp_text_is(pair->reviewed, pair->target)) {
        return;
    }
    CpBindingChange change;
    cp_zero_bytes(&change, sizeof change);
    put(change.item, sizeof change.item, pair->item);
    put(change.pad, sizeof change.pad, pad);
    put(change.reviewed, sizeof change.reviewed, pair->reviewed);
    put(change.target, sizeof change.target, pair->target);
    change.stale = pair->stale;
    cp_part_binding_change(changes, &change);
}

void cp_part_binding_compare(const CpPartBinding *reviewed,
                             const CpPartBinding *target,
                             CpBindingChanges *changes)
{
    if (reviewed == NULL || target == NULL || changes == NULL) {
        return;
    }
    /* A match depends on its own library. A miss depends on all libraries. */
    bool miss = (bool)(reviewed->symbol[0] == '\0');
    const Pair pairs[] = {
        {"checker", reviewed->checker, target->checker, true},
        {"orderable_id", reviewed->orderable_id, target->orderable_id, true},
        {"part_record", reviewed->record_hash, target->record_hash, true},
        {"adapter_profile", reviewed->profile, target->profile, true},
        {"kicad_build", reviewed->build, target->build, true},
        {"symbol_library_table", reviewed->symbol_table_hash,
         target->symbol_table_hash, true},
        {"footprint_library_table", reviewed->footprint_table_hash,
         target->footprint_table_hash, true},
        {"installed_symbols", reviewed->symbols_hash, target->symbols_hash,
         miss},
        {"footprint_id", reviewed->footprint, target->footprint, true},
        {"footprint_definition", reviewed->footprint_hash,
         target->footprint_hash, true},
        {"symbol_library", reviewed->library_hash, target->library_hash, true},
        {"symbol_definition", reviewed->definition_hash,
         target->definition_hash, true}};
    for (size_t i = 0U; i < sizeof pairs / sizeof pairs[0]; ++i) {
        if (pairs[i].target[0] != '\0') {
            compare_pair(changes, &pairs[i], "");
        }
    }
}

static const CpBindingPin *find_pin(const CpPartBinding *binding,
                                    const char *pad)
{
    for (size_t i = 0U; i < binding->pin_count; ++i) {
        if (cp_text_is(binding->pins[i].pad, pad)) {
            return &binding->pins[i];
        }
    }
    return NULL;
}

static void compare_pin(const CpBindingPin *reviewed, const CpBindingPin *target,
                        CpBindingChanges *changes)
{
    char left[16];
    char right[16];
    CpText text;
    cp_text_init(&text, left, sizeof left);
    cp_text_uint(&text, (unsigned long long)reviewed->unit);
    cp_text_init(&text, right, sizeof right);
    cp_text_uint(&text, (unsigned long long)target->unit);
    const Pair pairs[] = {
        {"symbol_pin_name", reviewed->name, target->name, true},
        {"symbol_pin_type", reviewed->type, target->type, true},
        {"symbol_pin_unit", left, right, true},
        {"manufacturer_pin", reviewed->number, target->number, true},
        {"manufacturer_function", reviewed->function, target->function, true}};
    for (size_t i = 0U; i < sizeof pairs / sizeof pairs[0]; ++i) {
        compare_pair(changes, &pairs[i], reviewed->pad);
    }
}

void cp_part_binding_compare_pins(const CpPartBinding *reviewed,
                                  const CpPartBinding *target,
                                  CpBindingChanges *changes)
{
    if (reviewed == NULL || target == NULL || changes == NULL) {
        return;
    }
    for (size_t i = 0U; i < reviewed->pin_count; ++i) {
        const CpBindingPin *pin = &reviewed->pins[i];
        const CpBindingPin *other = find_pin(target, pin->pad);
        if (other == NULL) {
            const Pair removed = {"symbol_pin_removed", pin->name, "", true};
            const Pair unnamed = {"symbol_pin_removed", "(no name)", "", true};
            compare_pair(changes, pin->name[0] == '\0' ? &unnamed : &removed,
                         pin->pad);
        } else {
            compare_pin(pin, other, changes);
        }
    }
    for (size_t i = 0U; i < target->pin_count; ++i) {
        const CpBindingPin *pin = &target->pins[i];
        if (find_pin(reviewed, pin->pad) == NULL) {
            const Pair added = {"symbol_pin_added", "",
                pin->name[0] == '\0' ? "(no name)" : pin->name, true};
            compare_pair(changes, &added, pin->pad);
        }
    }
}
