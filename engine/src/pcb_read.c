#include "pcb_read.h"
#include "requirements_internal.h"
#include "text.h"

enum { MAX_WORDS = 16, NANO_PER_MICRO = 1000 };

#define COUNT_OF(items) (sizeof(items) / sizeof((items)[0]))

bool cp_pcb_fail(const CpPcbLoader *l, int node, const char *reason)
{
    if (l->error->reason[0] == '\0') {
        CpText text;
        cp_text_init(&text, l->error->reason, sizeof l->error->reason);
        cp_text_add(&text, reason);
        cp_json_tree_path(l->tree, node, l->error->path,
                          sizeof l->error->path);
    }
    return false;
}

static const CpJsonNode *of_kind(const CpPcbLoader *l, int node, // NOLINT(bugprone-easily-swappable-parameters)
                                 CpJsonTokenKind kind)
{
    const CpJsonNode *found = cp_json_tree_node(l->tree, node);
    return found != NULL && found->kind == kind ? found : NULL;
}

int cp_pcb_member(const CpPcbLoader *l, int object, const char *key)
{
    return cp_json_tree_member(l->tree, object, key);
}

bool cp_pcb_shape(const CpPcbLoader *l, int object, const CpPcbShape *shape)
{
    const CpJsonNode *node = of_kind(l, object, CP_JSON_TOKEN_OBJECT_BEGIN);
    if (node == NULL) {
        return cp_pcb_fail(l, object, "malformed_field");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        bool found = false;
        for (size_t k = 0U; k < shape->count && !found; ++k) {
            found = cp_text_is(cp_json_tree_key(l->tree, child),
                               shape->keys[k]);
        }
        if (!found) {
            return cp_pcb_fail(l, child, "unsupported_field");
        }
        child = cp_json_tree_node(l->tree, child)->next;
    }
    for (size_t k = 0U; k < shape->required; ++k) {
        if (cp_pcb_member(l, object, shape->keys[k]) < 0) {
            return cp_pcb_fail(l, object, "missing_field");
        }
    }
    return true;
}

/* Texts */

static bool clean_text(const CpPcbLoader *l, int node, const char **out)
{
    if (of_kind(l, node, CP_JSON_TOKEN_STRING) == NULL) {
        return cp_pcb_fail(l, node, "malformed_field");
    }
    *out = cp_json_tree_text(l->tree, node);
    return cp_text_clean(*out, (size_t)CP_JSON_TREE_MAX_BYTES, CP_TEXT_NAME)
        ? true : cp_pcb_fail(l, node, "invalid_value");
}

bool cp_pcb_text(const CpPcbLoader *l, int object, const char *key, char *out, // NOLINT(bugprone-easily-swappable-parameters)
                 size_t cap)
{
    const char *text = NULL;
    int node = cp_pcb_member(l, object, key);
    if (node < 0) {
        return true;
    }
    if (!clean_text(l, node, &text)) {
        return false;
    }
    if (cp_part_placeholder(text)) {
        out[0] = '\0';
        return true;
    }
    return cp_copy(out, cap, text) ? true
                                   : cp_pcb_fail(l, node, "limit_exceeded");
}

static bool copy_token(const CpPcbLoader *l, int node, char *out, size_t cap)
{
    const char *text = NULL;
    if (!clean_text(l, node, &text)) {
        return false;
    }
    bool good = (bool)(text[0] != '\0');
    for (size_t i = 0U; text[i] != '\0' && good; ++i) {
        good = (bool)(text[i] > ' ' && text[i] < 127 && text[i] != '"');
    }
    if (!good) {
        return cp_pcb_fail(l, node, "invalid_value");
    }
    return cp_copy(out, cap, text) ? true
                                   : cp_pcb_fail(l, node, "limit_exceeded");
}

bool cp_pcb_token(const CpPcbLoader *l, int object, const char *key, char *out, // NOLINT(bugprone-easily-swappable-parameters)
                  size_t cap)
{
    int node = cp_pcb_member(l, object, key);
    return node < 0 ? true : copy_token(l, node, out, cap);
}

/* KiCad reads a class name in a rule. These characters have no meaning there. */
static bool name_ok(const char *text)
{
    bool good = (bool)(text[0] != '\0' && text[0] != '-');
    for (size_t i = 0U; text[i] != '\0' && good; ++i) {
        char c = text[i];
        good = (bool)((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
                      || (c >= '0' && c <= '9') || c == '-' || c == '_');
    }
    return good;
}

bool cp_pcb_name(const CpPcbLoader *l, int object, const char *key,
                 char out[CP_PCB_NAME_CAP])
{
    int node = cp_pcb_member(l, object, key);
    if (node < 0) {
        return true;
    }
    if (!copy_token(l, node, out, (size_t)CP_PCB_NAME_CAP)) {
        return false;
    }
    return name_ok(out) ? true : cp_pcb_fail(l, node, "invalid_name");
}

bool cp_pcb_word(const CpPcbLoader *l, int object, const char *key,
                 const char *const *words, unsigned *out)
{
    char word[CP_PART_NAME_CAP] = {0};
    int node = cp_pcb_member(l, object, key);
    *out = 0U;
    if (node < 0) {
        return true;
    }
    if (!copy_token(l, node, word, sizeof word)) {
        return false;
    }
    for (unsigned i = 1U; i < (unsigned)MAX_WORDS && words[i] != NULL; ++i) {
        if (cp_text_is(words[i], word)) {
            *out = i;
            return true;
        }
    }
    return cp_pcb_fail(l, node, "invalid_value");
}

/* Numbers */

static bool read_micro(const CpPcbLoader *l, int node, int64_t *out)
{
    const CpJsonNode *number = of_kind(l, node, CP_JSON_TOKEN_NUMBER);
    if (number == NULL) {
        return cp_pcb_fail(l, node, "malformed_field");
    }
    return cp_json_number_micro(cp_json_tree_text(l->tree, node),
                                number->text_len, out)
        ? true : cp_pcb_fail(l, node, "invalid_number");
}

bool cp_pcb_micro(const CpPcbLoader *l, int object, const char *key,
                  int64_t *out)
{
    int node = cp_pcb_member(l, object, key);
    return node < 0 ? true : read_micro(l, node, out);
}

/* 10^-6 mm is 1 nm. A number in um needs at most three decimals. */
static bool length_value(const char *unit, int64_t micro, int64_t *out)
{
    if (cp_text_is(unit, "um")) {
        if (micro % (int64_t)NANO_PER_MICRO != 0) {
            return false;
        }
        micro /= (int64_t)NANO_PER_MICRO;
    }
    *out = micro;
    return (bool)(micro >= 0 && micro <= (int64_t)CP_PCB_MAX_LENGTH);
}

static bool unit_ok(CpPcbQuantity quantity, const char *unit)
{
    CpUnit found = CP_UNIT_NONE;
    CpDimension dimension = CP_DIM_NONE;
    switch (quantity) {
    case CP_PCB_LENGTH:
        return (bool)(cp_text_is(unit, "mm") || cp_text_is(unit, "um"));
    case CP_PCB_TEMPERATURE: return cp_text_is(unit, "degC");
    case CP_PCB_RISE: return cp_text_is(unit, "K");
    case CP_PCB_VOLTAGE:
    case CP_PCB_CURRENT:
        return (bool)(cp_unit_parse(unit, &found)
                      && cp_unit_dimension(found, &dimension)
                      && dimension == (quantity == CP_PCB_VOLTAGE
                          ? CP_DIM_VOLTAGE : CP_DIM_CURRENT));
    case CP_PCB_COUNT:
    default: return (bool)(unit[0] == '\0');
    }
}

static bool convert(CpPcbQuantity quantity, const char *unit, int64_t micro,
                    int64_t *out)
{
    CpQuantity value = {micro, CP_UNIT_NONE};
    switch (quantity) {
    case CP_PCB_LENGTH: return length_value(unit, micro, out);
    case CP_PCB_VOLTAGE:
    case CP_PCB_CURRENT:
        return (bool)(cp_unit_parse(unit, &value.unit)
                      && cp_quantity_canonical(&value, out));
    case CP_PCB_COUNT:
        *out = micro / (int64_t)CP_QUANTITY_SCALE;
        return (bool)(micro >= 0 && micro % (int64_t)CP_QUANTITY_SCALE == 0);
    case CP_PCB_TEMPERATURE:
    case CP_PCB_RISE:
    default:
        *out = micro;
        return true;
    }
}

bool cp_pcb_quantity(const CpPcbLoader *l, int object, const char *key,
                     CpPcbQuantity quantity, int64_t *out)
{
    char unit[CP_PART_NAME_CAP] = {0};
    int64_t micro = 0;
    int node = cp_pcb_member(l, object, key);
    if (node < 0) {
        return true;
    }
    if (!cp_pcb_token(l, object, "unit", unit, sizeof unit)
        || !read_micro(l, node, &micro)) {
        return false;
    }
    if (!unit_ok(quantity, unit)) {
        int at = cp_pcb_member(l, object, "unit");
        return cp_pcb_fail(l, at < 0 ? object : at,
                           at < 0 ? "missing_field" : "invalid_unit");
    }
    return convert(quantity, unit, micro, out)
        ? true : cp_pcb_fail(l, node, "invalid_number");
}

static bool number_range(const CpPcbLoader *l, int node, CpPcbQuantity quantity,
                         const CpPcbNumber *out)
{
    if (!out->has_low && !out->has_high) {
        return cp_pcb_fail(l, node, "missing_field");
    }
    if (out->has_low && out->has_high && out->low > out->high) {
        return cp_pcb_fail(l, node, "contradictory_range");
    }
    bool negative = (bool)((out->has_low && out->low < 0)
                           || (out->has_high && out->high < 0));
    return !negative || quantity == CP_PCB_VOLTAGE
            || quantity == CP_PCB_TEMPERATURE
        ? true : cp_pcb_fail(l, node, "invalid_value");
}

bool cp_pcb_number(const CpPcbLoader *l, int object, const char *key,
                   CpPcbQuantity quantity, CpPcbNumber *out)
{
    static const char *const keys[] = {"min", "max", "unit", "evidence"};
    static const char *const absent[] = {"not_applicable"};
    const CpPcbShape shape = {keys, COUNT_OF(keys), 0U};
    const CpPcbShape reason = {absent, COUNT_OF(absent), 1U};
    int node = cp_pcb_member(l, object, key);
    if (node < 0) {
        return true;
    }
    if (cp_pcb_member(l, node, absent[0]) >= 0) {
        return (bool)(cp_pcb_shape(l, node, &reason)
                      && cp_pcb_text(l, node, absent[0], out->absent,
                                     sizeof out->absent)
                      && (out->absent[0] != '\0'
                          || cp_pcb_fail(l, node, "missing_field")));
    }
    if (!cp_pcb_shape(l, node, &shape)
        || !cp_pcb_quantity(l, node, "min", quantity, &out->low)
        || !cp_pcb_quantity(l, node, "max", quantity, &out->high)
        || !cp_pcb_text(l, node, "evidence", out->evidence,
                        sizeof out->evidence)) {
        return false;
    }
    out->stated = true;
    out->has_low = (bool)(cp_pcb_member(l, node, "min") >= 0);
    out->has_high = (bool)(cp_pcb_member(l, node, "max") >= 0);
    return number_range(l, node, quantity, out);
}

/* Lists */

bool cp_pcb_each(const CpPcbLoader *l, int array, CpPcbReadItem read,
                 void *context)
{
    if (array < 0) {
        return true;
    }
    const CpJsonNode *node = of_kind(l, array, CP_JSON_TOKEN_ARRAY_BEGIN);
    if (node == NULL) {
        return cp_pcb_fail(l, array, "malformed_field");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (!read(l, child, context)) {
            return false;
        }
        child = cp_json_tree_node(l->tree, child)->next;
    }
    return true;
}

static bool read_net(const CpPcbLoader *l, int node, void *context)
{
    CpRailSpan *span = context;
    CpPcbModel *m = l->model;
    if (m->net_count >= (size_t)CP_PCB_MAX_NETS) {
        return cp_pcb_fail(l, node, "limit_exceeded");
    }
    char *name = m->nets[m->net_count];
    if (!copy_token(l, node, name, (size_t)CP_CIRCUIT_NAME_CAP)) {
        return false;
    }
    for (size_t i = 0U; i < span->count; ++i) {
        if (cp_text_is(m->nets[span->start + i], name)) {
            return cp_pcb_fail(l, node, "duplicate_name");
        }
    }
    m->net_count++;
    span->count++;
    return true;
}

bool cp_pcb_nets(const CpPcbLoader *l, int object, const char *key,
                 CpRailSpan *span)
{
    int array = cp_pcb_member(l, object, key);
    span->start = l->model->net_count;
    span->count = 0U;
    if (!cp_pcb_each(l, array, read_net, span)) {
        return false;
    }
    return array < 0 || span->count > 0U
        ? true : cp_pcb_fail(l, array, "missing_field");
}

/* Items */

static bool read_review(const CpPcbLoader *l, int object, CpPcbItem *item)
{
    static const char *const keys[] = {"reviewer", "date", "digest"};
    const CpPcbShape shape = {keys, COUNT_OF(keys), 0U};
    int node = cp_pcb_member(l, object, "review");
    if (node < 0) {
        return true;
    }
    if (!cp_pcb_shape(l, node, &shape)
        || !cp_pcb_text(l, node, keys[0], item->reviewer,
                        sizeof item->reviewer)
        || !cp_pcb_text(l, node, keys[1], item->date, sizeof item->date)
        || !cp_pcb_text(l, node, keys[2], item->stated_digest,
                        sizeof item->stated_digest)) {
        return false;
    }
    if (item->date[0] != '\0' && !cp_part_date_ok(item->date)) {
        return cp_pcb_fail(l, node, "invalid_date");
    }
    return item->stated_digest[0] == '\0'
            || cp_part_hash_ok(item->stated_digest)
        ? true : cp_pcb_fail(l, node, "invalid_digest");
}

static void set_review(CpPcbItem *item)
{
    if (!cp_hash_format(item->digest, item->hash)) {
        item->digest[0] = '\0';
    }
    if (item->reviewer[0] == '\0' || item->date[0] == '\0'
        || item->stated_digest[0] == '\0') {
        item->review = CP_RAIL_REVIEW_MISSING;
    } else {
        item->review = item->digest[0] != '\0'
                && cp_text_is(item->stated_digest, item->digest)
            ? CP_RAIL_REVIEW_CURRENT : CP_RAIL_REVIEW_STALE;
    }
}

/* KiCad compares class names without the case of the letters. */
static bool same_name(const char *left, const char *right) // NOLINT(bugprone-easily-swappable-parameters)
{
    for (size_t i = 0U; i < (size_t)CP_PCB_NAME_CAP; ++i) {
        char a = left[i];
        char b = right[i];
        a = (char)(a >= 'A' && a <= 'Z' ? a - 'A' + 'a' : a);
        b = (char)(b >= 'A' && b <= 'Z' ? b - 'A' + 'a' : b);
        if (a != b) {
            return false;
        }
        if (a == '\0') {
            break;
        }
    }
    return true;
}

bool cp_pcb_item(const CpPcbLoader *l, int object, CpPcbItemKind kind, // NOLINT(bugprone-easily-swappable-parameters)
                 const char *id, size_t *index)
{
    CpPcbModel *m = l->model;
    if (m->item_count >= (size_t)CP_PCB_MAX_ITEMS) {
        return cp_pcb_fail(l, object, "limit_exceeded");
    }
    CpPcbItem *item = &m->items[m->item_count];
    item->kind = kind;
    if (id != NULL ? !cp_copy(item->id, sizeof item->id, id)
                   : !cp_pcb_name(l, object, "id", item->id)) {
        return cp_pcb_fail(l, object, "invalid_name");
    }
    for (size_t i = 0U; i < m->item_count; ++i) {
        if (m->items[i].kind == kind && same_name(m->items[i].id, item->id)) {
            return cp_pcb_fail(l, object, "duplicate_id");
        }
    }
    if (!cp_pcb_text(l, object, "evidence", item->evidence,
                     sizeof item->evidence)
        || !read_review(l, object, item)) {
        return false;
    }
    item->hash = 14695981039346656037ULL;
    cp_part_digest_text(&item->hash, cp_pcb_item_name(kind));
    if (kind >= CP_PCB_ITEM_COPPER) {
        /* Another process or revision needs another review. */
        cp_part_digest_text(&item->hash, m->process);
        cp_part_digest_text(&item->hash, m->revision);
    }
    cp_part_digest_json(&item->hash, l->tree, object, "review");
    set_review(item);
    *index = m->item_count;
    m->item_count++;
    return true;
}
