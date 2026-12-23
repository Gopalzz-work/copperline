#include "part_record.h"
#include "copperline/copperline.h"
#include "requirements_internal.h"
#include "status.h"
#include "text.h"

typedef struct {
    const CpJsonTree *tree;
    CpPartRecord *record;
    CpPartIssues *issues;
    CpPartLoadError *error;
    const char *pin;
} Loader;

typedef struct {
    const char *key;
    char *out;
    size_t cap;
} TextField;

static const char *const pin_type_names[CP_PIN_TYPE_COUNT] = {
    "", "input", "output", "bidirectional", "tri_state", "passive", "free",
    "unspecified", "power_in", "power_out", "open_collector", "open_emitter",
    "no_connect"
};

static const char *const polarity_names[] = {
    "", "none", "anode", "cathode", "positive", "negative"
};

static const char *const numbering_names[] = {
    "", "counterclockwise", "two_terminal", "other"
};

enum {
    POLARITY_COUNT = 6,
    NUMBERING_COUNT = 4,
    MICRO = 1000000
};

const char *cp_pin_type_name(CpPinType type)
{
    if (type <= CP_PIN_TYPE_NONE || type >= CP_PIN_TYPE_COUNT) {
        return "none";
    }
    return pin_type_names[type];
}

CpPinType cp_pin_type_parse(const char *text, size_t len)
{
    if (text == NULL) {
        return CP_PIN_TYPE_NONE;
    }
    for (int i = 1; i < (int)CP_PIN_TYPE_COUNT; ++i) {
        const char *word = pin_type_names[i];
        size_t at = 0U;
        while (at < len && word[at] != '\0' && word[at] == text[at]) {
            at++;
        }
        if (at == len && word[at] == '\0') {
            return (CpPinType)i;
        }
    }
    return CP_PIN_TYPE_NONE;
}

const char *cp_polarity_name(CpPolarity polarity)
{
    size_t index = (size_t)polarity;
    return index > 0U && index < (size_t)POLARITY_COUNT ? polarity_names[index]
                                                        : "unset";
}

const char *cp_numbering_name(CpNumbering numbering)
{
    size_t index = (size_t)numbering;
    return index > 0U && index < (size_t)NUMBERING_COUNT
        ? numbering_names[index] : "unset";
}

void cp_part_issue_add(CpPartIssues *issues, const CpPartIssue *issue)
{
    if (issues == NULL || issue == NULL) {
        return;
    }
    if (issue->kind == CP_PART_ISSUE_MISSING) {
        issues->missing++;
    } else {
        issues->conflicts++;
    }
    issues->count++;
    if (issues->stored >= (size_t)CP_PART_MAX_ISSUES) {
        issues->truncated = true;
        return;
    }
    issues->items[issues->stored] = *issue;
    issues->stored++;
}

static void fill(char *out, size_t cap, const char *text)
{
    CpText writer;
    cp_text_init(&writer, out, cap);
    cp_text_add(&writer, text);
}

void cp_part_digest_text(uint64_t *hash, const char *text)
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

bool cp_part_hash_ok(const char *text)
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

/* Record the first structural error only. */
static void note_error(Loader *l, int node, const char *reason)
{
    if (l->error->reason[0] == '\0') {
        fill(l->error->reason, sizeof l->error->reason, reason);
        cp_json_tree_path(l->tree, node, l->error->path,
                          sizeof l->error->path);
    }
}

static bool fail(Loader *l, int node, const char *reason)
{
    note_error(l, node, reason);
    return false;
}

static void note_missing(Loader *l, int object, const char *key)
{
    CpPartIssue issue;
    cp_zero_bytes(&issue, sizeof issue);
    issue.kind = CP_PART_ISSUE_MISSING;
    fill(issue.code, sizeof issue.code, "missing_information");
    CpText path;
    cp_json_tree_path(l->tree, object, issue.path, sizeof issue.path);
    cp_text_init(&path, issue.message, sizeof issue.message);
    if (object != 0) {
        cp_text_add(&path, issue.path);
        cp_text_char(&path, '.');
    }
    cp_text_add(&path, key);
    fill(issue.path, sizeof issue.path, issue.message);
    cp_text_add(&path, " is not stated.");
    fill(issue.pin, sizeof issue.pin, l->pin);
    cp_part_issue_add(l->issues, &issue);
}

/* An omission is not a structural error, so loading continues. */
static bool missing(Loader *l, int object, const char *key)
{
    note_missing(l, object, key);
    return true;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool same_word(const char *value, const char *word)
{
    size_t i = 0U;
    while (word[i] != '\0') {
        char c = value[i];
        char upper = (char)(c >= 'a' && c <= 'z' ? c - ('a' - 'A') : c);
        if (upper != word[i]) {
            return false;
        }
        i++;
    }
    return (bool)(value[i] == '\0');
}

/* A placeholder is not evidence. */
bool cp_part_placeholder(const char *value)
{
    static const char *const words[] = {"", "TBD", "TBC", "TODO", "UNKNOWN",
                                        "?"};
    for (size_t i = 0U; i < sizeof words / sizeof words[0]; ++i) {
        if (same_word(value, words[i])) {
            return true;
        }
    }
    return false;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static const CpJsonNode *kind_of(const Loader *l, int node, CpJsonTokenKind kind)
{
    const CpJsonNode *found = cp_json_tree_node(l->tree, node);
    return found != NULL && found->kind == kind ? found : NULL;
}

/* Return the member, or CP_JSON_TREE_NONE after recording the omission. */
static int need(Loader *l, int object, const char *key)
{
    int node = cp_json_tree_member(l->tree, object, key);
    if (node >= 0 && kind_of(l, node, CP_JSON_TOKEN_NULL) == NULL) {
        return node;
    }
    note_missing(l, object, key);
    return CP_JSON_TREE_NONE;
}

static bool plain_text(const char *text)
{
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (c < 32U || c == 127U) {
            return false;
        }
    }
    return true;
}

static bool copy_string(Loader *l, int node, char *out, size_t cap)
{
    if (kind_of(l, node, CP_JSON_TOKEN_STRING) == NULL) {
        return fail(l, node, "malformed_field");
    }
    const char *text = cp_json_tree_text(l->tree, node);
    if (!plain_text(text)) {
        return fail(l, node, "invalid_value");
    }
    if (!cp_copy(out, cap, text)) {
        return fail(l, node, "limit_exceeded");
    }
    return true;
}

static bool need_text(Loader *l, int object, const TextField *field)
{
    int node = need(l, object, field->key);
    if (node < 0) {
        return true;
    }
    if (!copy_string(l, node, field->out, field->cap)) {
        return false;
    }
    if (cp_part_placeholder(field->out)) {
        field->out[0] = '\0';
        return missing(l, object, field->key);
    }
    return true;
}

static bool need_texts(Loader *l, int object, const TextField *fields,
                       size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        if (!need_text(l, object, &fields[i])) {
            return false;
        }
    }
    return true;
}

/* Refuse every member that the schema does not define. */
static bool known_members(Loader *l, int object, const char *const *keys,
                          size_t count)
{
    const CpJsonNode *node = kind_of(l, object, CP_JSON_TOKEN_OBJECT_BEGIN);
    if (node == NULL) {
        return fail(l, object, "malformed_field");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        const char *key = cp_json_tree_key(l->tree, child);
        bool known = false;
        for (size_t k = 0U; k < count && !known; ++k) {
            known = cp_text_is(key, keys[k]);
        }
        if (!known) {
            return fail(l, child, "unsupported_field");
        }
        child = cp_json_tree_node(l->tree, child)->next;
    }
    return true;
}

#define KEY_COUNT(keys) (sizeof(keys) / sizeof((keys)[0]))

/* Read one bounded array of strings. The caller gives the store and stride. */
typedef struct {
    char *store;
    size_t stride;
    size_t cap;
    size_t *count;
    bool allow_empty_text;
} TextList;

static bool read_list(Loader *l, int array, const TextList *list)
{
    const CpJsonNode *node = kind_of(l, array, CP_JSON_TOKEN_ARRAY_BEGIN);
    if (node == NULL) {
        return fail(l, array, "malformed_field");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (*list->count >= list->cap) {
            return fail(l, child, "limit_exceeded");
        }
        char *out = &list->store[*list->count * list->stride];
        if (!copy_string(l, child, out, list->stride)) {
            return false;
        }
        if (out[0] == '\0' && !list->allow_empty_text) {
            return fail(l, child, "invalid_value");
        }
        *list->count += 1U;
        child = cp_json_tree_node(l->tree, child)->next;
    }
    return true;
}

static bool read_micro(Loader *l, int node, int64_t *out)
{
    const CpJsonNode *number = kind_of(l, node, CP_JSON_TOKEN_NUMBER);
    if (number == NULL) {
        return fail(l, node, "malformed_field");
    }
    if (!cp_json_number_micro(cp_json_tree_text(l->tree, node),
                              number->text_len, out)) {
        return fail(l, node, "invalid_number");
    }
    return true;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool read_count(Loader *l, int node, unsigned max, unsigned *out)
{
    int64_t micro = 0;
    if (!read_micro(l, node, &micro)) {
        return false;
    }
    if (micro < 0 || micro % MICRO != 0 || micro / MICRO > (int64_t)max) {
        return fail(l, node, "invalid_value");
    }
    *out = (unsigned)(micro / MICRO);
    return true;
}

static bool read_flag(Loader *l, int object, const char *key, bool *out)
{
    int node = need(l, object, key);
    if (node < 0) {
        return true;
    }
    if (kind_of(l, node, CP_JSON_TOKEN_TRUE) != NULL) {
        *out = true;
        return true;
    }
    *out = false;
    return kind_of(l, node, CP_JSON_TOKEN_FALSE) != NULL
        ? true : fail(l, node, "malformed_field");
}

typedef struct {
    const char *key;
    const char *const *words;
    int count;
} WordField;

static bool need_word(Loader *l, int object, const WordField *field, int *out)
{
    int node = need(l, object, field->key);
    if (node < 0) {
        return true;
    }
    char word[CP_PART_NAME_CAP];
    if (!copy_string(l, node, word, sizeof word)) {
        return false;
    }
    if (cp_part_placeholder(word)) {
        return missing(l, object, field->key);
    }
    for (int i = 1; i < field->count; ++i) {
        if (cp_text_is(word, field->words[i])) {
            *out = i;
            return true;
        }
    }
    return fail(l, node, "invalid_value");
}

static bool need_sha256(Loader *l, int object, char out[CP_PART_HASH_CAP])
{
    TextField field = {"sha256", out, CP_PART_HASH_CAP};
    if (!need_text(l, object, &field)) {
        return false;
    }
    bool ok = (bool)(out[0] == '\0' || cp_is_hex(out, 64U, 64U));
    for (size_t i = 0U; ok && out[i] != '\0'; ++i) {
        ok = (bool)(out[i] < 'A' || out[i] > 'F');
    }
    return ok ? true
              : fail(l, cp_json_tree_member(l->tree, object, "sha256"),
                     "invalid_value");
}

/* A library ID has one nickname, one colon and one name. */
static bool library_id_ok(const char *id)
{
    size_t colon = 0U;
    size_t length = 0U;
    size_t colons = 0U;
    while (id[length] != '\0') {
        unsigned char c = (unsigned char)id[length];
        if (c <= 32U || c > 126U || c == (unsigned char)'"'
            || c == (unsigned char)'\\' || c == (unsigned char)'/') {
            return false;
        }
        if (c == (unsigned char)':') {
            colon = length;
            colons++;
        }
        length++;
    }
    return (bool)(colons == 1U && colon > 0U && colon + 1U < length);
}

static bool load_source(Loader *l)
{
    static const char *const keys[] = {"title", "locator", "revision",
                                       "sha256"};
    int object = need(l, 0, "source");
    if (object < 0) {
        return true;
    }
    CpPartRecord *r = l->record;
    const TextField fields[] = {
        {"title", r->source_title, sizeof r->source_title},
        {"locator", r->source_locator, sizeof r->source_locator},
        {"revision", r->source_revision, sizeof r->source_revision}};
    return (bool)(known_members(l, object, keys, KEY_COUNT(keys))
                  && need_texts(l, object, fields, KEY_COUNT(fields))
                  && need_sha256(l, object, r->source_sha256));
}

/* pitch_mm and body_mm accept null. Null states that the source gives no such
 * dimension. An absent member is missing information. */
static bool nullable(Loader *l, int object, const char *key, int *node)
{
    *node = cp_json_tree_member(l->tree, object, key);
    if (*node < 0) {
        return missing(l, object, key);
    }
    if (kind_of(l, *node, CP_JSON_TOKEN_NULL) != NULL) {
        *node = CP_JSON_TREE_NONE;
    }
    return true;
}

static bool load_body(Loader *l, int node)
{
    CpPartPackage *package = &l->record->package;
    const CpJsonNode *array = kind_of(l, node, CP_JSON_TOKEN_ARRAY_BEGIN);
    if (array == NULL) {
        return fail(l, node, "malformed_field");
    }
    if (array->count != 2U) {
        return fail(l, node, "invalid_value");
    }
    if (!read_micro(l, array->first, &package->body[0])
        || !read_micro(l, array->last, &package->body[1])) {
        return false;
    }
    if (package->body[0] <= 0 || package->body[1] <= 0) {
        return fail(l, node, "invalid_value");
    }
    package->has_body = true;
    return true;
}

static bool load_geometry(Loader *l, int object)
{
    CpPartPackage *package = &l->record->package;
    int pitch = CP_JSON_TREE_NONE;
    int body = CP_JSON_TREE_NONE;
    if (!nullable(l, object, "pitch_mm", &pitch)
        || !nullable(l, object, "body_mm", &body)) {
        return false;
    }
    if (pitch >= 0) {
        if (!read_micro(l, pitch, &package->pitch)) {
            return false;
        }
        if (package->pitch <= 0) {
            return fail(l, pitch, "invalid_value");
        }
        package->has_pitch = true;
    }
    if (body >= 0 && !load_body(l, body)) {
        return false;
    }
    bool stated = (bool)(cp_json_tree_member(l->tree, object, "pitch_mm") >= 0
        && cp_json_tree_member(l->tree, object, "body_mm") >= 0);
    if (stated && !package->has_pitch && !package->has_body) {
        return missing(l, object, "pitch_mm or package.body_mm");
    }
    return true;
}

static bool load_package(Loader *l)
{
    static const char *const keys[] = {"name", "terminal_count", "pitch_mm",
                                       "body_mm", "numbering", "evidence"};
    int object = need(l, 0, "package");
    if (object < 0) {
        return true;
    }
    CpPartPackage *package = &l->record->package;
    const TextField fields[] = {
        {"name", package->name, sizeof package->name},
        {"evidence", package->evidence, sizeof package->evidence}};
    if (!known_members(l, object, keys, KEY_COUNT(keys))
        || !need_texts(l, object, fields, KEY_COUNT(fields))
        || !load_geometry(l, object)) {
        return false;
    }
    int terminals = need(l, object, "terminal_count");
    if (terminals >= 0) {
        if (!read_count(l, terminals, (unsigned)CP_PART_MAX_PINS,
                        &package->terminals)) {
            return false;
        }
        package->has_terminals = true;
    }
    const WordField word = {"numbering", numbering_names, NUMBERING_COUNT};
    int value = 0;
    if (!need_word(l, object, &word, &value)) {
        return false;
    }
    package->numbering = (CpNumbering)value;
    return true;
}

static bool load_libraries(Loader *l)
{
    static const char *const keys[] = {"symbols", "footprints"};
    int object = need(l, 0, "libraries");
    if (object < 0) {
        return true;
    }
    CpPartRecord *r = l->record;
    const TextField fields[] = {
        {"symbols", r->symbols_revision, sizeof r->symbols_revision},
        {"footprints", r->footprints_revision, sizeof r->footprints_revision}};
    return (bool)(known_members(l, object, keys, KEY_COUNT(keys))
                  && need_texts(l, object, fields, KEY_COUNT(fields)));
}

static bool load_generic(Loader *l, int array)
{
    CpPartRecord *r = l->record;
    const TextList list = {&r->generic[0][0], CP_LIB_ID_CAP,
                           CP_PART_MAX_SYMBOLS, &r->generic_count, false};
    if (!read_list(l, array, &list)) {
        return false;
    }
    int child = cp_json_tree_node(l->tree, array)->first;
    for (size_t i = 0U; i < r->generic_count && child >= 0; ++i) {
        if (!library_id_ok(r->generic[i])) {
            return fail(l, child, "invalid_value");
        }
        child = cp_json_tree_node(l->tree, child)->next;
    }
    return true;
}

static bool load_symbols(Loader *l)
{
    static const char *const keys[] = {"names", "generic"};
    int object = need(l, 0, "symbols");
    if (object < 0) {
        return true;
    }
    if (!known_members(l, object, keys, KEY_COUNT(keys))) {
        return false;
    }
    CpPartRecord *r = l->record;
    const TextList list = {&r->symbol_names[0][0], CP_LIB_ID_CAP,
                           CP_PART_MAX_SYMBOLS, &r->symbol_name_count, false};
    int names = need(l, object, "names");
    if (names >= 0 && !read_list(l, names, &list)) {
        return false;
    }
    int generic = need(l, object, "generic");
    return (bool)(generic < 0 || load_generic(l, generic));
}

static bool load_footprint(Loader *l)
{
    CpPartRecord *r = l->record;
    const TextField field = {"footprint", r->footprint, sizeof r->footprint};
    if (!need_text(l, 0, &field)) {
        return false;
    }
    if (r->footprint[0] != '\0' && !library_id_ok(r->footprint)) {
        return fail(l, cp_json_tree_member(l->tree, 0, "footprint"),
                    "invalid_value");
    }
    return true;
}

static bool load_model(Loader *l)
{
    static const char *const identified[] = {"applicable", "name", "revision",
                                             "sha256"};
    static const char *const absent[] = {"applicable", "reason"};
    static const char *const any[] = {"name", "revision", "sha256", "reason"};
    int object = need(l, 0, "model");
    if (object < 0) {
        return true;
    }
    if (kind_of(l, object, CP_JSON_TOKEN_OBJECT_BEGIN) == NULL) {
        return fail(l, object, "malformed_field");
    }
    CpPartModel *model = &l->record->model;
    if (cp_json_tree_member(l->tree, object, "applicable") < 0) {
        return (bool)(known_members(l, object, any, KEY_COUNT(any))
                      && missing(l, object, "applicable"));
    }
    if (!read_flag(l, object, "applicable", &model->applicable)) {
        return false;
    }
    if (!model->applicable) {
        const TextField reason = {"reason", model->reason,
                                  sizeof model->reason};
        return (bool)(known_members(l, object, absent, KEY_COUNT(absent))
                      && need_text(l, object, &reason));
    }
    const TextField fields[] = {
        {"name", model->name, sizeof model->name},
        {"revision", model->revision, sizeof model->revision}};
    return (bool)(known_members(l, object, identified, KEY_COUNT(identified))
                  && need_texts(l, object, fields, KEY_COUNT(fields))
                  && need_sha256(l, object, model->sha256));
}

static bool load_pads(Loader *l, int object, CpPartPin *pin)
{
    CpPartRecord *r = l->record;
    pin->pad_start = r->pad_count;
    int array = need(l, object, "pads");
    if (array < 0) {
        return true;
    }
    const CpJsonNode *node = kind_of(l, array, CP_JSON_TOKEN_ARRAY_BEGIN);
    if (node == NULL) {
        return fail(l, array, "malformed_field");
    }
    if (node->count == 0U) {
        return missing(l, object, "pads");
    }
    if (node->count > (size_t)CP_PART_MAX_PIN_PADS) {
        return fail(l, array, "limit_exceeded");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (r->pad_count >= (size_t)CP_PART_MAX_PADS) {
            return fail(l, child, "limit_exceeded");
        }
        CpPartPad *pad = &r->pads[r->pad_count];
        if (!copy_string(l, child, pad->number, sizeof pad->number)) {
            return false;
        }
        if (!cp_text_is_pin_number(pad->number)) {
            return fail(l, child, "invalid_value");
        }
        pad->pin = r->pin_count;
        r->pad_count++;
        pin->pad_count++;
        child = cp_json_tree_node(l->tree, child)->next;
    }
    return true;
}

static bool load_pin_type(Loader *l, int object, CpPartPin *pin)
{
    const WordField type = {"type", pin_type_names, CP_PIN_TYPE_COUNT};
    const WordField polarity = {"polarity", polarity_names, POLARITY_COUNT};
    int value = 0;
    if (!need_word(l, object, &type, &value)) {
        return false;
    }
    if (value == (int)CP_PIN_UNSPECIFIED) {
        note_missing(l, object, "type");
        value = 0;
    }
    pin->type = (CpPinType)value;
    value = 0;
    if (!need_word(l, object, &polarity, &value)) {
        return false;
    }
    pin->polarity = (CpPolarity)value;
    return true;
}

static bool load_pin_number(Loader *l, int object, CpPartPin *pin)
{
    const TextField number = {"number", pin->number, sizeof pin->number};
    if (!need_text(l, object, &number)) {
        return false;
    }
    if (pin->number[0] != '\0' && !cp_text_is_pin_number(pin->number)) {
        return fail(l, cp_json_tree_member(l->tree, object, "number"),
                    "invalid_value");
    }
    l->pin = pin->number;
    return true;
}

static bool load_pin_unit(Loader *l, int object, CpPartPin *pin)
{
    int unit = need(l, object, "unit");
    if (unit < 0) {
        return true;
    }
    pin->has_unit = true;
    return read_count(l, unit, (unsigned)CP_PART_MAX_UNIT, &pin->unit);
}

static bool load_pin_flags(Loader *l, int object, CpPartPin *pin)
{
    size_t before = l->issues->missing;
    if (!read_flag(l, object, "exposed_pad", &pin->exposed_pad)) {
        return false;
    }
    pin->has_exposed_pad = (bool)(l->issues->missing == before);
    before = l->issues->missing;
    if (!read_flag(l, object, "no_connect", &pin->no_connect)) {
        return false;
    }
    pin->has_no_connect = (bool)(l->issues->missing == before);
    return true;
}

static bool load_pin(Loader *l, int object)
{
    static const char *const keys[] = {"number", "function", "symbol_names",
        "type", "unit", "polarity", "exposed_pad", "no_connect", "pads"};
    CpPartRecord *r = l->record;
    if (r->pin_count >= (size_t)CP_PART_MAX_PINS) {
        return fail(l, object, "limit_exceeded");
    }
    CpPartPin *pin = &r->pins[r->pin_count];
    const TextField function = {"function", pin->function,
                                sizeof pin->function};
    if (!known_members(l, object, keys, KEY_COUNT(keys))
        || !load_pin_number(l, object, pin)
        || !need_text(l, object, &function)
        || !load_pin_type(l, object, pin)
        || !load_pin_unit(l, object, pin)
        || !load_pin_flags(l, object, pin)
        || !load_pads(l, object, pin)) {
        return false;
    }
    int names = cp_json_tree_member(l->tree, object, "symbol_names");
    const TextList list = {&pin->aliases[0][0], CP_PART_NAME_CAP,
                           CP_PART_MAX_ALIASES, &pin->alias_count, true};
    if (names >= 0 && !read_list(l, names, &list)) {
        return false;
    }
    r->pin_count++;
    return true;
}

static bool load_pins(Loader *l)
{
    int array = need(l, 0, "pins");
    if (array < 0) {
        return true;
    }
    const CpJsonNode *node = kind_of(l, array, CP_JSON_TOKEN_ARRAY_BEGIN);
    if (node == NULL) {
        return fail(l, array, "malformed_field");
    }
    if (node->count == 0U) {
        return missing(l, 0, "pins");
    }
    int child = node->first;
    bool ok = true;
    for (size_t i = 0U; i < node->count && child >= 0 && ok; ++i) {
        l->pin = "";
        ok = load_pin(l, child);
        child = cp_json_tree_node(l->tree, child)->next;
    }
    l->pin = "";
    return ok;
}

static bool load_alternate_pin(Loader *l, int object)
{
    static const char *const keys[] = {"number", "function"};
    CpPartRecord *r = l->record;
    if (r->alternate_pin_count >= (size_t)CP_PART_MAX_ALTERNATE_PINS) {
        return fail(l, object, "limit_exceeded");
    }
    CpPartAlternatePin *pin = &r->alternate_pins[r->alternate_pin_count];
    const TextField fields[] = {
        {"number", pin->number, sizeof pin->number},
        {"function", pin->function, sizeof pin->function}};
    if (!known_members(l, object, keys, KEY_COUNT(keys))
        || !need_texts(l, object, fields, KEY_COUNT(fields))) {
        return false;
    }
    r->alternate_pin_count++;
    return true;
}

static bool load_alternate(Loader *l, int object)
{
    static const char *const keys[] = {"name", "evidence", "pins"};
    CpPartRecord *r = l->record;
    if (r->alternate_count >= (size_t)CP_PART_MAX_ALTERNATES) {
        return fail(l, object, "limit_exceeded");
    }
    CpPartAlternate *alternate = &r->alternates[r->alternate_count];
    const TextField fields[] = {
        {"name", alternate->name, sizeof alternate->name},
        {"evidence", alternate->evidence, sizeof alternate->evidence}};
    if (!known_members(l, object, keys, KEY_COUNT(keys))
        || !need_texts(l, object, fields, KEY_COUNT(fields))) {
        return false;
    }
    alternate->pin_start = r->alternate_pin_count;
    r->alternate_count++;
    int array = need(l, object, "pins");
    if (array < 0) {
        return true;
    }
    const CpJsonNode *node = kind_of(l, array, CP_JSON_TOKEN_ARRAY_BEGIN);
    if (node == NULL) {
        return fail(l, array, "malformed_field");
    }
    if (node->count == 0U) {
        return missing(l, object, "pins");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (!load_alternate_pin(l, child)) {
            return false;
        }
        alternate->pin_count++;
        child = cp_json_tree_node(l->tree, child)->next;
    }
    return true;
}

static bool load_alternates(Loader *l)
{
    int array = need(l, 0, "alternate_packages");
    if (array < 0) {
        return true;
    }
    const CpJsonNode *node = kind_of(l, array, CP_JSON_TOKEN_ARRAY_BEGIN);
    if (node == NULL) {
        return fail(l, array, "malformed_field");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (!load_alternate(l, child)) {
            return false;
        }
        child = cp_json_tree_node(l->tree, child)->next;
    }
    return true;
}

static bool load_bound(Loader *l, int node, CpUnit unit, CpQuantity *out)
{
    out->unit = unit;
    if (!read_micro(l, node, &out->value_micro)) {
        return false;
    }
    int64_t canonical = 0;
    if (unit != CP_UNIT_NONE && !cp_quantity_canonical(out, &canonical)) {
        return fail(l, node, "invalid_number");
    }
    return true;
}

static bool load_unit(Loader *l, int object, CpUnit *unit)
{
    char word[CP_PART_NAME_CAP] = {0};
    const TextField field = {"unit", word, sizeof word};
    if (!need_text(l, object, &field)) {
        return false;
    }
    if (word[0] != '\0' && !cp_unit_parse(word, unit)) {
        return fail(l, cp_json_tree_member(l->tree, object, "unit"),
                    "invalid_value");
    }
    return true;
}

static bool load_rating(Loader *l, int object, CpPartRatings *ratings)
{
    static const char *const keys[] = {"parameter", "conditions", "min", "max",
                                       "unit", "evidence"};
    if (ratings->count >= (size_t)CP_PART_MAX_RATINGS) {
        return fail(l, object, "limit_exceeded");
    }
    CpPartRating *rating = &ratings->items[ratings->count];
    const TextField fields[] = {
        {"parameter", rating->parameter, sizeof rating->parameter},
        {"conditions", rating->conditions, sizeof rating->conditions},
        {"evidence", rating->evidence, sizeof rating->evidence}};
    CpUnit unit = CP_UNIT_NONE;
    if (!known_members(l, object, keys, KEY_COUNT(keys))
        || !need_texts(l, object, fields, KEY_COUNT(fields))
        || !load_unit(l, object, &unit)) {
        return false;
    }
    int min = cp_json_tree_member(l->tree, object, "min");
    int max = cp_json_tree_member(l->tree, object, "max");
    rating->has_min = (bool)(min >= 0
        && kind_of(l, min, CP_JSON_TOKEN_NULL) == NULL);
    rating->has_max = (bool)(max >= 0
        && kind_of(l, max, CP_JSON_TOKEN_NULL) == NULL);
    if (rating->has_min && !load_bound(l, min, unit, &rating->min)) {
        return false;
    }
    if (rating->has_max && !load_bound(l, max, unit, &rating->max)) {
        return false;
    }
    ratings->count++;
    if (!rating->has_min && !rating->has_max) {
        return missing(l, object, "min or max");
    }
    return true;
}

static bool load_rating_list(Loader *l, int object, const char *key,
                             CpPartRatings *ratings)
{
    int array = need(l, object, key);
    if (array < 0) {
        return true;
    }
    const CpJsonNode *node = kind_of(l, array, CP_JSON_TOKEN_ARRAY_BEGIN);
    if (node == NULL) {
        return fail(l, array, "malformed_field");
    }
    if (node->count == 0U) {
        return missing(l, object, key);
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (!load_rating(l, child, ratings)) {
            return false;
        }
        child = cp_json_tree_node(l->tree, child)->next;
    }
    return true;
}

static bool load_ratings(Loader *l)
{
    static const char *const keys[] = {"recommended", "absolute_maximum"};
    int object = need(l, 0, "ratings");
    if (object < 0) {
        return true;
    }
    CpPartRecord *r = l->record;
    return (bool)(known_members(l, object, keys, KEY_COUNT(keys))
                  && load_rating_list(l, object, "recommended",
                                      &r->recommended)
                  && load_rating_list(l, object, "absolute_maximum",
                                      &r->absolute_maximum));
}

/* Read YYYY-MM-DD. */
bool cp_part_date_ok(const char *text)
{
    static const unsigned days[] = {31U, 29U, 31U, 30U, 31U, 30U, 31U, 31U,
                                    30U, 31U, 30U, 31U};
    unsigned value[3] = {0U, 0U, 0U};
    size_t part = 0U;
    size_t i = 0U;
    for (; i < 10U && text[i] != '\0'; ++i) {
        bool dash = (bool)(i == 4U || i == 7U);
        if (dash ? text[i] != '-' : (text[i] < '0' || text[i] > '9')) {
            return false;
        }
        part += dash ? 1U : 0U;
        value[part] = dash ? 0U
            : value[part] * 10U + (unsigned)(text[i] - '0');
    }
    return (bool)(i == 10U && text[i] == '\0' && value[1] >= 1U
                  && value[1] <= 12U && value[2] >= 1U
                  && value[2] <= days[value[1] - 1U]);
}

/* An empty text was already reported as missing. */
static bool valid_or_empty(Loader *l, int object, const char *key,
                           bool valid)
{
    return valid ? true : fail(l, cp_json_tree_member(l->tree, object, key),
                               "invalid_value");
}

static bool named_before(const CpPartRejection *rejection, size_t index)
{
    for (size_t i = 0U; i < index; ++i) {
        if (cp_text_is(rejection->named[i], rejection->named[index])) {
            return true;
        }
    }
    return false;
}

static bool load_named(Loader *l, int object, CpPartRejection *rejection)
{
    const TextList list = {&rejection->named[0][0], CP_PART_TEXT_CAP,
                           CP_PART_MAX_NAMED, &rejection->named_count, false};
    int array = need(l, object, "named_symbols");
    if (array < 0) {
        return true;
    }
    if (!read_list(l, array, &list)) {
        return false;
    }
    int child = cp_json_tree_node(l->tree, array)->first;
    for (size_t i = 0U; i < rejection->named_count && child >= 0; ++i) {
        if (!library_id_ok(rejection->named[i]) || named_before(rejection, i)) {
            return fail(l, child, "invalid_value");
        }
        child = cp_json_tree_node(l->tree, child)->next;
    }
    return true;
}

/* The statement is optional. If it is present, each member is necessary. */
static bool load_rejection(Loader *l)
{
    static const char *const keys[] = {"reviewer", "date", "reason",
        "symbol_count", "digest", "named_symbols"};
    int object = cp_json_tree_member(l->tree, 0, "reviewed_rejection");
    if (object < 0) {
        return true;
    }
    CpPartRejection *rejection = &l->record->rejection;
    const TextField fields[] = {
        {"reviewer", rejection->reviewer, sizeof rejection->reviewer},
        {"date", rejection->date, sizeof rejection->date},
        {"reason", rejection->reason, sizeof rejection->reason},
        {"digest", rejection->digest, sizeof rejection->digest}};
    if (!known_members(l, object, keys, KEY_COUNT(keys))
        || !need_texts(l, object, fields, KEY_COUNT(fields))
        || !valid_or_empty(l, object, "date",
               (bool)(rejection->date[0] == '\0'
                      || cp_part_date_ok(rejection->date)))
        || !valid_or_empty(l, object, "digest",
               (bool)(rejection->digest[0] == '\0'
                      || cp_part_hash_ok(rejection->digest)))) {
        return false;
    }
    rejection->stated = true;
    int count = need(l, object, "symbol_count");
    if (count >= 0) {
        if (!read_count(l, count, (unsigned)CP_PART_MAX_OPEN,
                        &rejection->count)) {
            return false;
        }
        if (rejection->count == 0U) {
            return fail(l, count, "invalid_value");
        }
    }
    return load_named(l, object, rejection);
}

/* The first node after a value and all its members. The nodes are in document
 * order. */
static int range_end(const CpJsonTree *tree, int node)
{
    int at = node;
    for (int i = 0; i <= CP_JSON_TREE_MAX_DEPTH && at > 0; ++i) {
        const CpJsonNode *item = cp_json_tree_node(tree, at);
        if (item->next >= 0) {
            return item->next;
        }
        at = item->parent;
    }
    return (int)tree->node_count;
}

void cp_part_digest_json(uint64_t *hash, const CpJsonTree *tree, int root,
                         const char *skip_member)
{
    int skip = cp_json_tree_member(tree, root, skip_member);
    int resume = skip < 0 ? 0 : range_end(tree, skip);
    int end = range_end(tree, root);
    for (int i = root; i < end; ++i) {
        if (i >= skip && i < resume) {
            continue;
        }
        const CpJsonNode *node = cp_json_tree_node(tree, i);
        size_t count = node->count - (i == root && skip >= 0 ? 1U : 0U);
        const unsigned char shape[4] = {(unsigned char)node->kind,
            (unsigned char)(count & 0xFFU),
            (unsigned char)((count >> 8U) & 0xFFU),
            (unsigned char)((count >> 16U) & 0xFFU)};
        cp_hash_fnv1a_update(hash, shape, sizeof shape);
        cp_part_digest_text(hash, i == root ? "" : cp_json_tree_key(tree, i));
        cp_part_digest_text(hash, node->text_len == 0U
                                      ? "" : cp_json_tree_text(tree, i));
    }
}

/* Hash each member except the statement of the reviewer, which contains a
 * digest of this hash. */
static bool content_hash(const CpJsonTree *tree, char out[32])
{
    uint64_t hash = 14695981039346656037ULL;
    cp_part_digest_json(&hash, tree, 0, "reviewed_rejection");
    return cp_hash_format(out, hash);
}

static bool load_schema(Loader *l)
{
    static const char *const keys[] = {"schema", "manufacturer",
        "orderable_id", "source", "package", "libraries", "symbols",
        "footprint", "model", "pin_evidence", "pins", "alternate_packages",
        "ratings", "reviewed_rejection"};
    if (kind_of(l, 0, CP_JSON_TOKEN_OBJECT_BEGIN) == NULL) {
        return fail(l, 0, "malformed_field");
    }
    char schema[CP_PART_NAME_CAP] = {0};
    const TextField field = {"schema", schema, sizeof schema};
    if (!need_text(l, 0, &field)) {
        return false;
    }
    if (schema[0] != '\0' && !cp_text_is(schema, COPPERLINE_PART_SCHEMA)) {
        return fail(l, cp_json_tree_member(l->tree, 0, "schema"),
                    "unsupported_schema");
    }
    return known_members(l, 0, keys, KEY_COUNT(keys));
}

static bool load_document(Loader *l)
{
    CpPartRecord *r = l->record;
    const TextField fields[] = {
        {"manufacturer", r->manufacturer, sizeof r->manufacturer},
        {"orderable_id", r->orderable_id, sizeof r->orderable_id},
        {"pin_evidence", r->pin_evidence, sizeof r->pin_evidence}};
    return (bool)(load_schema(l)
                  && need_texts(l, 0, fields, KEY_COUNT(fields))
                  && load_source(l) && load_package(l) && load_libraries(l)
                  && load_symbols(l) && load_footprint(l) && load_model(l)
                  && load_pins(l) && load_alternates(l) && load_ratings(l)
                  && load_rejection(l));
}

static const char *tree_reason(CpJsonTreeStatus status)
{
    if (status == CP_JSON_TREE_DUPLICATE_KEY) {
        return "duplicate_field";
    }
    return status == CP_JSON_TREE_LIMIT ? "limit_exceeded" : "invalid_json";
}

CpPartLoadStatus cp_part_record_load(const char *text, size_t len,
                                     CpJsonTree *tree, CpPartRecord *record,
                                     CpPartIssues *issues,
                                     CpPartLoadError *error)
{
    if (text == NULL || tree == NULL || record == NULL || issues == NULL
        || error == NULL) {
        return CP_PART_LOAD_INVALID;
    }
    cp_zero_bytes(record, sizeof *record);
    cp_zero_bytes(issues, sizeof *issues);
    cp_zero_bytes(error, sizeof *error);
    Loader loader = {tree, record, issues, error, ""};
    CpJsonTreeStatus status = cp_json_tree_parse(tree, text, len);
    if (status != CP_JSON_TREE_OK) {
        note_error(&loader, tree->error_node, tree_reason(status));
        return CP_PART_LOAD_INVALID;
    }
    if (!load_document(&loader)) {
        cp_zero_bytes(record, sizeof *record);
        cp_zero_bytes(issues, sizeof *issues);
        return CP_PART_LOAD_INVALID;
    }
    uint64_t hash = 14695981039346656037ULL;
    cp_hash_fnv1a_update(&hash, (const unsigned char *)text, len);
    if (!cp_hash_format(record->hash, hash)
        || !content_hash(tree, record->content_hash)) {
        return CP_PART_LOAD_INVALID;
    }
    cp_part_record_check(record, issues);
    return CP_PART_LOAD_OK;
}
