#include "stock.h"
#include "text.h"

/* Readers for the two stock files. Each member is known, stated once and
 * checked, or the file is invalid input. */
typedef struct {
    const CpJsonTree *tree;
    CpStockLoadError *error;
} Loader;

typedef struct {
    const char *key;
    char *out;
    size_t cap;
} TextField;

typedef struct {
    const char *key;
    uint64_t min;
    uint64_t max;
} CountField;

/* The largest quantity: 2^53 - 1. Each JSON reader keeps it exact. */
#define CP_STOCK_MAX_COUNT UINT64_C(9007199254740991)

#define KEY_COUNT(keys) (sizeof(keys) / sizeof((keys)[0]))

static const char *const status_names[CP_STOCK_STATUS_COUNT] = {
    "", "ok", "not_found", "rate_limited", "timeout", "unavailable",
    "unauthorized"
};

static const char *const origin_names[CP_STOCK_ORIGIN_COUNT] = {
    "", "provider_api", "manual_entry", "synthetic"
};

const char *cp_stock_origin_name(CpStockOrigin origin)
{
    size_t index = (size_t)origin;
    return index < (size_t)CP_STOCK_ORIGIN_COUNT ? origin_names[index] : "";
}

static void put(char *out, size_t cap, const char *text)
{
    CpText writer;
    cp_text_init(&writer, out, cap);
    cp_text_add(&writer, text);
}

/* Keep the first error only. */
static bool fail(const Loader *l, int node, const char *reason)
{
    if (l->error->reason[0] == '\0') {
        put(l->error->reason, sizeof l->error->reason, reason);
        cp_json_tree_path(l->tree, node, l->error->path,
                          sizeof l->error->path);
    }
    return false;
}

static bool fail_missing(const Loader *l, int object, const char *key)
{
    char path[CP_STOCK_PATH_CAP];
    CpText text;
    cp_text_init(&text, path, sizeof path);
    if (object != 0) {
        char parent[CP_STOCK_PATH_CAP];
        cp_json_tree_path(l->tree, object, parent, sizeof parent);
        cp_text_add(&text, parent);
        cp_text_char(&text, '.');
    }
    cp_text_add(&text, key);
    if (l->error->reason[0] == '\0') {
        put(l->error->reason, sizeof l->error->reason, "missing_field");
        put(l->error->path, sizeof l->error->path, path);
    }
    return false;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static const CpJsonNode *kind_of(const Loader *l, int node, CpJsonTokenKind kind)
{
    const CpJsonNode *found = cp_json_tree_node(l->tree, node);
    return found != NULL && found->kind == kind ? found : NULL;
}

/* Refuse a value that is not an object and each member that is not a key. */
static bool known_members(const Loader *l, int object, const char *const *keys,
                          size_t count)
{
    const CpJsonNode *node = kind_of(l, object, CP_JSON_TOKEN_OBJECT_BEGIN);
    if (node == NULL) {
        return fail(l, object, "malformed_field");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        bool known = false;
        for (size_t k = 0U; k < count && !known; ++k) {
            known = cp_text_is(cp_json_tree_key(l->tree, child), keys[k]);
        }
        if (!known) {
            return fail(l, child, "unsupported_field");
        }
        child = cp_json_tree_node(l->tree, child)->next;
    }
    return true;
}

/* True if the character at text is invisible or changes the order of the text
 * around it: U+0080 to U+009F, U+00AD, U+061C, U+200B to U+200F, U+2028 to
 * U+202E, U+2060 to U+206F and U+FEFF. Others exist, for example the variation
 * selectors. The JSON reader accepts only correct UTF-8, so each first byte is
 * a first byte here. A zero byte ends each comparison. */
static bool hidden_character(const char *text)
{
    unsigned char lead = (unsigned char)text[0];
    if (lead != 0xC2U && lead != 0xD8U && lead != 0xE2U && lead != 0xEFU) {
        return false;
    }
    unsigned char next = (unsigned char)text[1];
    if (lead == 0xC2U) {
        return (bool)((next >= 0x80U && next <= 0x9FU) || next == 0xADU);
    }
    if (lead == 0xD8U) {
        return (bool)(next == 0x9CU);
    }
    if (lead == 0xEFU) {
        return (bool)(next == 0xBBU && (unsigned char)text[2] == 0xBFU);
    }
    if (next != 0x80U && next != 0x81U) {
        return false;
    }
    unsigned char last = (unsigned char)text[2];
    if (next == 0x81U) {
        return (bool)(last >= 0xA0U && last <= 0xAFU);
    }
    return (bool)((last >= 0x8BU && last <= 0x8FU)
                  || (last >= 0xA8U && last <= 0xAEU));
}

/* A text has at least one byte, no control character and no
 * hidden_character. */
static bool copy_text(const Loader *l, int node, char *out, size_t cap)
{
    if (kind_of(l, node, CP_JSON_TOKEN_STRING) == NULL) {
        return fail(l, node, "malformed_field");
    }
    const char *text = cp_json_tree_text(l->tree, node);
    bool plain = (bool)(text[0] != '\0');
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        unsigned char c = (unsigned char)text[i];
        plain = (bool)(plain && c >= 32U && c != 127U
                       && !hidden_character(&text[i]));
    }
    if (!plain) {
        return fail(l, node, "invalid_value");
    }
    return cp_copy(out, cap, text) ? true : fail(l, node, "limit_exceeded");
}

static bool optional_text(const Loader *l, int object, const TextField *field)
{
    int node = cp_json_tree_member(l->tree, object, field->key);
    return node < 0 ? true : copy_text(l, node, field->out, field->cap);
}

static bool need_text(const Loader *l, int object, const TextField *field)
{
    int node = cp_json_tree_member(l->tree, object, field->key);
    return node < 0 ? fail_missing(l, object, field->key)
                    : copy_text(l, node, field->out, field->cap);
}

/* Read a whole number from its digits. Sign, fraction and exponent are
 * refused, so no value is rounded. */
static bool read_count(const Loader *l, int node, const CountField *field,
                       uint64_t *out)
{
    if (kind_of(l, node, CP_JSON_TOKEN_NUMBER) == NULL) {
        return fail(l, node, "malformed_field");
    }
    const char *digits = cp_json_tree_text(l->tree, node);
    uint64_t value = 0U;
    for (size_t i = 0U; digits[i] != '\0'; ++i) {
        if (digits[i] < '0' || digits[i] > '9') {
            return fail(l, node, "invalid_value");
        }
        uint64_t digit = (uint64_t)(digits[i] - '0');
        if (value > (field->max - digit) / 10U) {
            return fail(l, node, "limit_exceeded");
        }
        value = value * 10U + digit;
    }
    if (value < field->min) {
        return fail(l, node, "invalid_value");
    }
    *out = value;
    return true;
}

static bool need_count(const Loader *l, int object, const CountField *field,
                       uint64_t *out)
{
    int node = cp_json_tree_member(l->tree, object, field->key);
    return node < 0 ? fail_missing(l, object, field->key)
                    : read_count(l, node, field, out);
}

typedef struct {
    const char *key;
    const char *const *words;
    size_t count;
} WordField;

/* Read one of the words. Index 0 is not a word. */
static bool need_word(const Loader *l, int object, const WordField *field,
                      size_t *out)
{
    char word[CP_STOCK_TEXT_CAP] = {0};
    const TextField text = {field->key, word, sizeof word};
    if (!need_text(l, object, &text)) {
        return false;
    }
    for (size_t i = 1U; i < field->count; ++i) {
        if (cp_text_is(word, field->words[i])) {
            *out = i;
            return true;
        }
    }
    return fail(l, cp_json_tree_member(l->tree, object, field->key),
                "invalid_value");
}

/* Return the array member, or CP_JSON_TREE_NONE after an error. */
static int need_array(const Loader *l, int object, const char *key)
{
    int node = cp_json_tree_member(l->tree, object, key);
    if (node < 0) {
        (void)fail_missing(l, object, key);
        return CP_JSON_TREE_NONE;
    }
    if (kind_of(l, node, CP_JSON_TOKEN_ARRAY_BEGIN) == NULL) {
        (void)fail(l, node, "malformed_field");
        return CP_JSON_TREE_NONE;
    }
    return node;
}

static bool load_schema(const Loader *l, const char *expected)
{
    if (kind_of(l, 0, CP_JSON_TOKEN_OBJECT_BEGIN) == NULL) {
        return fail(l, 0, "malformed_field");
    }
    char schema[CP_STOCK_TEXT_CAP] = {0};
    const TextField field = {"schema", schema, sizeof schema};
    if (!need_text(l, 0, &field)) {
        return false;
    }
    return cp_text_is(schema, expected)
        ? true : fail(l, cp_json_tree_member(l->tree, 0, "schema"),
                      "unsupported_schema");
}

static bool load_identity(const Loader *l, int object, CpStockIdentity *out)
{
    const TextField fields[] = {
        {"manufacturer", out->manufacturer, sizeof out->manufacturer},
        {"orderable_id", out->orderable_id, sizeof out->orderable_id},
        {"package", out->package, sizeof out->package}};
    for (size_t i = 0U; i < KEY_COUNT(fields); ++i) {
        if (!need_text(l, object, &fields[i])) {
            return false;
        }
    }
    return true;
}

/* Request */

/* The last reference of the request must be new. */
static bool new_reference(const CpStockRequest *request)
{
    const char *last = request->references[request->reference_count];
    for (size_t i = 0U; i < request->reference_count; ++i) {
        if (cp_text_is(request->references[i], last)) {
            return false;
        }
    }
    return true;
}

/* Each reference is one part on the board. A quantity that does not agree with
 * them could hide a shortage. */
static bool load_references(const Loader *l, int object, CpStockRequest *request,
                            CpStockItem *item)
{
    item->reference_start = request->reference_count;
    if (cp_json_tree_member(l->tree, object, "references") < 0) {
        return true;
    }
    int array = need_array(l, object, "references");
    if (array < 0) {
        return false;
    }
    const CpJsonNode *node = cp_json_tree_node(l->tree, array);
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (request->reference_count >= (size_t)CP_STOCK_MAX_REFERENCES) {
            return fail(l, child, "limit_exceeded");
        }
        if (!copy_text(l, child, request->references[request->reference_count],
                       (size_t)CP_STOCK_REFERENCE_CAP)) {
            return false;
        }
        if (!new_reference(request)) {
            return fail(l, child, "duplicate_reference");
        }
        request->reference_count++;
        item->reference_count++;
        child = cp_json_tree_node(l->tree, child)->next;
    }
    return (uint64_t)item->reference_count == item->quantity_per_board
        ? true : fail(l, array, "reference_count_mismatch");
}

static bool same_item(const CpStockItem *a, const CpStockItem *b)
{
    return (bool)(cp_text_is(a->identity.manufacturer, b->identity.manufacturer)
                  && cp_text_is(a->identity.orderable_id,
                                b->identity.orderable_id)
                  && cp_text_is(a->identity.package, b->identity.package));
}

/* Two items for one part would hide a combined shortage. */
static bool check_unique(const Loader *l, int object,
                         const CpStockRequest *request, const CpStockItem *item)
{
    for (size_t i = 0U; i < request->item_count; ++i) {
        const CpStockItem *other = &request->items[i];
        if (same_item(item, other)) {
            return fail(l, object, "duplicate_item");
        }
        if (item->provider_part_id[0] != '\0'
            && cp_text_is(item->provider_part_id, other->provider_part_id)) {
            return fail(l, object, "duplicate_provider_part_id");
        }
    }
    return true;
}

static bool load_item(const Loader *l, int object, CpStockRequest *request)
{
    static const char *const keys[] = {"manufacturer", "orderable_id",
        "package", "quantity_per_board", "provider_part_id", "references"};
    static const CountField quantity = {"quantity_per_board", 1U,
                                        CP_STOCK_MAX_COUNT};
    if (request->item_count >= (size_t)CP_STOCK_MAX_ITEMS) {
        return fail(l, object, "limit_exceeded");
    }
    CpStockItem *item = &request->items[request->item_count];
    const TextField provider = {"provider_part_id", item->provider_part_id,
                                sizeof item->provider_part_id};
    if (!known_members(l, object, keys, KEY_COUNT(keys))
        || !load_identity(l, object, &item->identity)
        || !optional_text(l, object, &provider)
        || !need_count(l, object, &quantity, &item->quantity_per_board)
        || !load_references(l, object, request, item)
        || !check_unique(l, object, request, item)) {
        return false;
    }
    if (item->quantity_per_board
        > CP_STOCK_MAX_COUNT / request->build_quantity) {
        return fail(l, object, "quantity_overflow");
    }
    item->requested = item->quantity_per_board * request->build_quantity;
    request->item_count++;
    return true;
}

static bool load_request(const Loader *l, CpStockRequest *request)
{
    static const char *const keys[] = {"schema", "build_quantity", "items"};
    static const CountField build = {"build_quantity", 1U, CP_STOCK_MAX_COUNT};
    if (!load_schema(l, "copperline.stock-request.v1")
        || !known_members(l, 0, keys, KEY_COUNT(keys))
        || !need_count(l, 0, &build, &request->build_quantity)) {
        return false;
    }
    int items = need_array(l, 0, "items");
    if (items < 0) {
        return false;
    }
    const CpJsonNode *node = cp_json_tree_node(l->tree, items);
    if (node->count == 0U) {
        return fail(l, items, "empty_list");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (!load_item(l, child, request)) {
            return false;
        }
        child = cp_json_tree_node(l->tree, child)->next;
    }
    return true;
}

/* Response */

/* One to twelve digits without a leading zero, then optionally a point and one
 * to eight digits. */
static bool price_ok(const char *text)
{
    size_t whole = 0U;
    while (text[whole] >= '0' && text[whole] <= '9') {
        whole++;
    }
    if (whole < 1U || whole > 12U || (whole > 1U && text[0] == '0')) {
        return false;
    }
    if (text[whole] == '\0') {
        return true;
    }
    size_t part = 0U;
    while (text[whole] == '.' && text[whole + 1U + part] >= '0'
           && text[whole + 1U + part] <= '9') {
        part++;
    }
    return (bool)(part >= 1U && part <= 8U
                  && text[whole + 1U + part] == '\0');
}

static bool load_price(const Loader *l, int object, CpStockResponse *response,
                       CpStockPart *part)
{
    static const char *const keys[] = {"min_quantity", "unit_price"};
    static const CountField quantity = {"min_quantity", 1U, CP_STOCK_MAX_COUNT};
    if (response->price_count >= (size_t)CP_STOCK_MAX_PRICES) {
        return fail(l, object, "limit_exceeded");
    }
    CpStockPrice *price = &response->prices[response->price_count];
    const TextField text = {"unit_price", price->unit_price,
                            sizeof price->unit_price};
    if (!known_members(l, object, keys, KEY_COUNT(keys))
        || !need_count(l, object, &quantity, &price->min_quantity)
        || !need_text(l, object, &text)) {
        return false;
    }
    if (!price_ok(price->unit_price)) {
        return fail(l, cp_json_tree_member(l->tree, object, "unit_price"),
                    "invalid_value");
    }
    if (part->price_count > 0U
        && response->prices[response->price_count - 1U].min_quantity
            >= price->min_quantity) {
        return fail(l, object, "invalid_order");
    }
    response->price_count++;
    part->price_count++;
    return true;
}

static bool load_prices(const Loader *l, int object, CpStockResponse *response,
                        CpStockPart *part)
{
    part->price_start = response->price_count;
    if (cp_json_tree_member(l->tree, object, "price_breaks") < 0) {
        return true;
    }
    int array = need_array(l, object, "price_breaks");
    if (array < 0) {
        return false;
    }
    const CpJsonNode *node = cp_json_tree_node(l->tree, array);
    if (node->count == 0U) {
        return fail(l, array, "empty_list");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (!load_price(l, child, response, part)) {
            return false;
        }
        child = cp_json_tree_node(l->tree, child)->next;
    }
    return true;
}

static bool load_currency(const Loader *l, int object, CpStockPart *part)
{
    char text[CP_STOCK_TEXT_CAP] = {0};
    int node = cp_json_tree_member(l->tree, object, "currency");
    if (node < 0) {
        return true;
    }
    if (!copy_text(l, node, text, sizeof text)) {
        return false;
    }
    bool valid = cp_copy(part->currency, sizeof part->currency, text);
    for (size_t i = 0U; i < (size_t)CP_STOCK_CURRENCY_CAP - 1U; ++i) {
        valid = (bool)(valid && text[i] >= 'A' && text[i] <= 'Z');
    }
    return valid ? true : fail(l, node, "invalid_value");
}

/* The member is necessary. null says that the provider gave no number. */
static bool load_stock(const Loader *l, int object, CpStockPart *part)
{
    static const CountField stock = {"stock", 0U, CP_STOCK_MAX_COUNT};
    int node = cp_json_tree_member(l->tree, object, stock.key);
    if (node < 0) {
        return fail_missing(l, object, stock.key);
    }
    if (kind_of(l, node, CP_JSON_TOKEN_NULL) != NULL) {
        return true;
    }
    part->has_stock = read_count(l, node, &stock, &part->stock);
    return part->has_stock;
}

static bool load_part(const Loader *l, int object, CpStockResponse *response)
{
    static const char *const keys[] = {"provider_part_id", "manufacturer",
        "orderable_id", "package", "stock", "currency", "price_breaks",
        "assembly_type"};
    if (response->part_count >= (size_t)CP_STOCK_MAX_PARTS) {
        return fail(l, object, "limit_exceeded");
    }
    CpStockPart *part = &response->parts[response->part_count];
    const TextField provider = {"provider_part_id", part->provider_part_id,
                                sizeof part->provider_part_id};
    const TextField assembly = {"assembly_type", part->assembly_type,
                                sizeof part->assembly_type};
    if (!known_members(l, object, keys, KEY_COUNT(keys))
        || !need_text(l, object, &provider)
        || !load_identity(l, object, &part->identity)
        || !load_stock(l, object, part) || !load_currency(l, object, part)
        || !load_prices(l, object, response, part)
        || !optional_text(l, object, &assembly)) {
        return false;
    }
    response->part_count++;
    return true;
}

/* parts belongs to the status ok, and only to it. */
static bool load_parts(const Loader *l, int object, CpStockResponse *response,
                       CpStockResult *result)
{
    int stated = cp_json_tree_member(l->tree, object, "parts");
    result->part_start = response->part_count;
    if (result->status != CP_STOCK_STATUS_OK) {
        return stated < 0 ? true : fail(l, stated, "unsupported_field");
    }
    int array = need_array(l, object, "parts");
    if (array < 0) {
        return false;
    }
    const CpJsonNode *node = cp_json_tree_node(l->tree, array);
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (!load_part(l, child, response)) {
            return false;
        }
        result->part_count++;
        child = cp_json_tree_node(l->tree, child)->next;
    }
    return true;
}

/* A retry time belongs to a provider that refused or could not answer. */
static bool load_retry(const Loader *l, int object, CpStockResult *result)
{
    static const CountField retry = {"retry_after_s", 0U,
                                     (uint64_t)CP_STOCK_MAX_RETRY_S};
    int node = cp_json_tree_member(l->tree, object, retry.key);
    if (node < 0) {
        return true;
    }
    if (result->status != CP_STOCK_STATUS_RATE_LIMITED
        && result->status != CP_STOCK_STATUS_UNAVAILABLE
        && result->status != CP_STOCK_STATUS_TIMEOUT) {
        return fail(l, node, "unsupported_field");
    }
    result->has_retry = read_count(l, node, &retry, &result->retry_after_s);
    return result->has_retry;
}

static bool load_query(const Loader *l, int object, CpStockIdentity *out)
{
    static const char *const keys[] = {"manufacturer", "orderable_id",
                                       "package"};
    int query = cp_json_tree_member(l->tree, object, "query");
    if (query < 0) {
        return fail_missing(l, object, "query");
    }
    return (bool)(known_members(l, query, keys, KEY_COUNT(keys))
                  && load_identity(l, query, out));
}

static bool load_result(const Loader *l, int object, CpStockResponse *response)
{
    static const char *const keys[] = {"query", "status", "retry_after_s",
                                       "parts"};
    static const WordField status = {"status", status_names,
                                     CP_STOCK_STATUS_COUNT};
    if (response->result_count >= (size_t)CP_STOCK_MAX_RESULTS) {
        return fail(l, object, "limit_exceeded");
    }
    CpStockResult *result = &response->results[response->result_count];
    size_t word = 0U;
    if (!known_members(l, object, keys, KEY_COUNT(keys))
        || !load_query(l, object, &result->query)
        || !need_word(l, object, &status, &word)) {
        return false;
    }
    result->status = (CpStockStatus)word;
    if (!load_retry(l, object, result)
        || !load_parts(l, object, response, result)) {
        return false;
    }
    response->result_count++;
    return true;
}

static bool load_header(const Loader *l, CpStockResponse *response)
{
    static const char *const providers[] = {"", "jlcpcb"};
    static const WordField provider = {"provider", providers,
                                       KEY_COUNT(providers)};
    static const WordField origin = {"origin", origin_names,
                                     CP_STOCK_ORIGIN_COUNT};
    size_t word = 0U;
    if (!need_word(l, 0, &provider, &word)) {
        return false;
    }
    put(response->provider, sizeof response->provider, providers[word]);
    if (!need_word(l, 0, &origin, &word)) {
        return false;
    }
    response->origin = (CpStockOrigin)word;
    char text[CP_STOCK_TEXT_CAP] = {0};
    const TextField time = {"observed_at", text, sizeof text};
    if (!need_text(l, 0, &time)) {
        return false;
    }
    return cp_stock_time_parse(text, &response->observed_at)
            && cp_copy(response->observed_text,
                       sizeof response->observed_text, text)
        ? true : fail(l, cp_json_tree_member(l->tree, 0, time.key),
                      "invalid_value");
}

static bool load_response(const Loader *l, CpStockResponse *response)
{
    static const char *const keys[] = {"schema", "provider", "origin",
                                       "observed_at", "results"};
    if (!load_schema(l, "copperline.stock-response.v1")
        || !known_members(l, 0, keys, KEY_COUNT(keys))
        || !load_header(l, response)) {
        return false;
    }
    int results = need_array(l, 0, "results");
    if (results < 0) {
        return false;
    }
    const CpJsonNode *node = cp_json_tree_node(l->tree, results);
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (!load_result(l, child, response)) {
            return false;
        }
        child = cp_json_tree_node(l->tree, child)->next;
    }
    return true;
}

/* Files */

static const char *tree_reason(CpJsonTreeStatus status)
{
    if (status == CP_JSON_TREE_DUPLICATE_KEY) {
        return "duplicate_field";
    }
    return status == CP_JSON_TREE_LIMIT ? "limit_exceeded" : "invalid_json";
}

typedef struct {
    const char *data;
    size_t len;
} Input;

static bool parse(const Loader *l, const Input *input, CpJsonTree *tree)
{
    CpJsonTreeStatus status = cp_json_tree_parse(tree, input->data, input->len);
    return status == CP_JSON_TREE_OK
        ? true : fail(l, tree->error_node, tree_reason(status));
}

/* The hash covers each byte of the file. */
static bool hash_input(const Input *input, char out[CP_STOCK_HASH_CAP])
{
    uint64_t hash = UINT64_C(14695981039346656037);
    cp_hash_fnv1a_update(&hash, (const unsigned char *)input->data, input->len);
    return cp_hash_format(out, hash);
}

bool cp_stock_request_load(const char *text, size_t len, CpJsonTree *tree,
                           CpStockRequest *request, CpStockLoadError *error)
{
    if (text == NULL || tree == NULL || request == NULL || error == NULL) {
        return false;
    }
    cp_zero_bytes(request, sizeof *request);
    cp_zero_bytes(error, sizeof *error);
    const Loader loader = {tree, error};
    const Input input = {text, len};
    if (parse(&loader, &input, tree) && load_request(&loader, request)
        && hash_input(&input, request->hash)) {
        return true;
    }
    cp_zero_bytes(request, sizeof *request);
    return false;
}

bool cp_stock_response_load(const char *text, size_t len, CpJsonTree *tree,
                            CpStockResponse *response, CpStockLoadError *error)
{
    if (text == NULL || tree == NULL || response == NULL || error == NULL) {
        return false;
    }
    cp_zero_bytes(response, sizeof *response);
    cp_zero_bytes(error, sizeof *error);
    const Loader loader = {tree, error};
    const Input input = {text, len};
    if (parse(&loader, &input, tree) && load_response(&loader, response)
        && hash_input(&input, response->hash)) {
        return true;
    }
    cp_zero_bytes(response, sizeof *response);
    return false;
}
