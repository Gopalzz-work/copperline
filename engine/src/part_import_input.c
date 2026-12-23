#include "part_import.h"
#include "json_scan.h"
#include "text.h"

/* The input side of the import: dates, the credential test, the statement of
 * the caller, the member filter, supplier texts and data sheet anchors. */

static bool is_digit(char c)
{
    return (bool)(c >= '0' && c <= '9');
}

static bool is_letter(char c)
{
    return (bool)((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'));
}

static char lower(char c)
{
    return (char)(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
}

/* Dates */

static bool leap(unsigned year)
{
    return (bool)((year % 4U == 0U && year % 100U != 0U) || year % 400U == 0U);
}

static unsigned month_days(unsigned year, unsigned month)
{
    static const unsigned char days[] = {31U, 28U, 31U, 30U, 31U, 30U,
                                         31U, 31U, 30U, 31U, 30U, 31U};
    return (unsigned)days[month - 1U]
        + (month == 2U && leap(year) ? 1U : 0U);
}

/* Read YYYY-MM-DD as year, month and day. */
static bool date_fields(const char *text, unsigned value[3])
{
    static const char shape[] = "0000-00-00";
    size_t part = 0U;
    for (size_t i = 0U; shape[i] != '\0'; ++i) {
        bool digit = (bool)(shape[i] == '0');
        if (digit ? !is_digit(text[i]) : text[i] != shape[i]) {
            return false;
        }
        if (digit) {
            value[part] = value[part] * 10U + (unsigned)(text[i] - '0');
        } else {
            part++;
        }
    }
    return (bool)(text[10] == '\0');
}

static bool date_real(const unsigned value[3])
{
    return (bool)(value[0] >= 1970U && value[1] >= 1U && value[1] <= 12U
                  && value[2] >= 1U
                  && value[2] <= month_days(value[0], value[1]));
}

bool cp_import_date(const char *text, int64_t *day)
{
    unsigned value[3] = {0U, 0U, 0U};
    if (day == NULL) {
        return false;
    }
    *day = 0;
    if (text == NULL || !date_fields(text, value) || !date_real(value)) {
        return false;
    }
    unsigned total = value[2] - 1U;
    for (unsigned year = 1970U; year < value[0]; ++year) {
        total += leap(year) ? 366U : 365U;
    }
    for (unsigned month = 1U; month < value[1]; ++month) {
        total += month_days(value[0], month);
    }
    *day = (int64_t)total;
    return true;
}

/* Credentials */

typedef struct {
    const char *text;
    size_t token;
    bool wide;
} Mark;

/* Return the length of word at data, without regard to case, or 0. */
static size_t starts(const char *data, size_t len, const char *word)
{
    size_t i = 0U;
    while (word[i] != '\0') {
        if (i >= len || lower(data[i]) != word[i]) {
            return 0U;
        }
        i++;
    }
    return i;
}

static bool token_char(char c, bool wide)
{
    bool plain = (bool)(is_letter(c) || is_digit(c) || c == '_' || c == '-');
    return (bool)(plain || (wide && (c == '.' || c == '~' || c == '+'
                                     || c == '/' || c == '=')));
}

typedef struct {
    const char *data;
    size_t len;
} Bytes;

/* True for a new parameter of an address: after ? & or ;. JSON can write the
 * first two as an escape. */
static bool parameter_start(const Bytes *b, size_t at)
{
    if (at > 0U && (b->data[at - 1U] == '?' || b->data[at - 1U] == '&'
                    || b->data[at - 1U] == ';')) {
        return true;
    }
    return (bool)(at >= 6U
                  && (starts(&b->data[at - 6U], 6U, "\\u0026") > 0U
                      || starts(&b->data[at - 6U], 6U, "\\u003f") > 0U));
}

static bool mark_at(const Bytes *b, size_t at, const Mark *mark)
{
    size_t run = 0U;
    size_t used = starts(&b->data[at], b->len - at, mark->text);
    while (used > 0U && run < mark->token && at + used + run < b->len
           && token_char(b->data[at + used + run], mark->wide)) {
        run++;
    }
    return (bool)(used > 0U && run == mark->token);
}

static bool marked(const Bytes *b, size_t at)
{
    static const Mark marks[] = {
        {"dsh_", 8U, false},
        {"bearer ", 16U, true},
        {"access_token=", 8U, true},
        {"refresh_token=", 8U, true},
        {"client_secret=", 8U, true},
        {"api_key=", 8U, true},
        {"apikey=", 8U, true},
        {"api-key=", 8U, true},
        {"x-amz-signature", 0U, false},
        {"x-amz-credential", 0U, false},
        {"x-amz-security-token", 0U, false},
        {"x-goog-signature", 0U, false},
        {"x-goog-credential", 0U, false},
        {"set-cookie:", 0U, false}};
    /* In a text these words are not a secret. In an address they are. */
    static const Mark parameters[] = {
        {"signature=", 4U, true},
        {"sig=", 4U, true},
        {"token=", 4U, true},
        {"key-pair-id=", 4U, true}};
    for (size_t i = 0U; i < sizeof marks / sizeof marks[0]; ++i) {
        if (mark_at(b, at, &marks[i])) {
            return true;
        }
    }
    for (size_t i = 0U; i < sizeof parameters / sizeof parameters[0]
                        && parameter_start(b, at); ++i) {
        if (mark_at(b, at, &parameters[i])) {
            return true;
        }
    }
    return false;
}

static size_t skip_spaces(const char *data, size_t len, size_t at)
{
    while (at < len && (data[at] == ' ' || data[at] == '\t')) {
        at++;
    }
    return at;
}

/* Read "X-Api-Key: value" or "Authorization: Basic value". A header can have no
 * space after the colon. */
static bool header(const char *data, size_t len)
{
    static const char *const names[][2] = {
        {"x-api-key:", ""}, {"api-key:", ""}, {"authorization:", "basic "},
        {"authorization:", "token "}};
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        size_t at = starts(data, len, names[i][0]);
        if (at == 0U) {
            continue;
        }
        at = skip_spaces(data, len, at);
        size_t scheme = starts(&data[at], len - at, names[i][1]);
        if (names[i][1][0] != '\0' && scheme == 0U) {
            continue;
        }
        at = skip_spaces(data, len, at + scheme);
        size_t run = 0U;
        while (run < 4U && at + run < len && token_char(data[at + run], true)) {
            run++;
        }
        if (run == 4U) {
            return true;
        }
    }
    return false;
}

/* Read "Cookie: name=value". */
static bool cookie(const char *data, size_t len)
{
    size_t at = starts(data, len, "cookie:");
    size_t name = 0U;
    while (at > 0U && at < len && data[at] == ' ') {
        at++;
    }
    while (at > 0U && at + name < len && token_char(data[at + name], false)) {
        name++;
    }
    return (bool)(name > 0U && at + name + 1U < len && data[at + name] == '='
                  && token_char(data[at + name + 1U], true));
}

/* Read "://user:password@" of an address. */
static bool password_address(const char *data, size_t len)
{
    size_t at = starts(data, len, "://");
    bool colon = false;
    size_t secret = 0U;
    for (size_t i = at; at > 0U && i < len && i < (size_t)CP_PATH_CAP; ++i) {
        char c = data[i];
        if (c == '@') {
            return (bool)(secret > 0U);
        }
        if (c <= ' ' || c == '/' || c == '"' || c == '?' || c == '#') {
            return false;
        }
        secret += colon ? 1U : 0U;
        colon = (bool)(colon || c == ':');
    }
    return false;
}

/* A signed web token starts with eyJ. Image data in base64 can contain the same
 * letters, so the token must be a new word. */
static bool web_token(const char *data, size_t len, size_t at)
{
    size_t run = 0U;
    if (at + 3U > len || data[at] != 'e' || data[at + 1U] != 'y'
        || data[at + 2U] != 'J'
        || (at > 0U && (token_char(data[at - 1U], false)
                        || data[at - 1U] == '+' || data[at - 1U] == '/'))) {
        return false;
    }
    while (run < 32U && at + run < len && token_char(data[at + run], true)) {
        run++;
    }
    return (bool)(run == 32U);
}

static size_t skip_blank(const char *data, size_t len, size_t at)
{
    while (at < len && (data[at] == ' ' || data[at] == '\t'
                        || data[at] == '\r' || data[at] == '\n')) {
        at++;
    }
    return at;
}

/* data starts at a quotation mark. The member must have a text value. */
static bool secret_member(const char *data, size_t len)
{
    static const char *const names[] = {
        "\"access_token\"", "\"refresh_token\"", "\"client_secret\"",
        "\"id_token\"", "\"api_key\"", "\"apikey\"", "\"api-key\"",
        "\"x-api-key\"", "\"authorization\"", "\"password\""};
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        size_t at = starts(data, len, names[i]);
        if (at == 0U) {
            continue;
        }
        at = skip_blank(data, len, at);
        if (at >= len || data[at] != ':') {
            continue;
        }
        at = skip_blank(data, len, at + 1U);
        if (at + 1U < len && data[at] == '"' && data[at + 1U] != '"') {
            return true;
        }
    }
    return false;
}

bool cp_import_has_credential(const char *data, size_t len)
{
    const Bytes bytes = {data, len};
    for (size_t i = 0U; data != NULL && i < len; ++i) {
        char c = lower(data[i]);
        bool found = false;
        if (c == '"') {
            found = secret_member(&data[i], len - i);
        } else if (c == ':') {
            found = password_address(&data[i], len - i);
        } else if (is_letter(c)) {
            found = (bool)(marked(&bytes, i) || web_token(data, len, i)
                           || cookie(&data[i], len - i)
                           || header(&data[i], len - i));
        }
        if (found) {
            return true;
        }
    }
    return false;
}

/* Supplier texts */

/* Control characters, invisible characters and characters that change the
 * writing direction can hide a text from a reviewer. text is valid UTF-8. */
typedef struct {
    unsigned first;
    unsigned last;
} HiddenRange;

/* Read one character of valid UTF-8. Return the number of bytes. */
static size_t read_character(const char *text, unsigned *out)
{
    unsigned char lead = (unsigned char)text[0];
    size_t length = 1U;
    unsigned value = lead;
    if (lead >= 0xF0U) {
        length = 4U;
        value = lead & 0x07U;
    } else if (lead >= 0xE0U) {
        length = 3U;
        value = lead & 0x0FU;
    } else if (lead >= 0xC0U) {
        length = 2U;
        value = lead & 0x1FU;
    }
    for (size_t i = 1U; i < length; ++i) {
        if (text[i] == '\0') {
            *out = 0U;
            return i;
        }
        value = (value << 6U) | ((unsigned)(unsigned char)text[i] & 0x3FU);
    }
    *out = value;
    return length;
}

static bool hidden(unsigned value)
{
    static const HiddenRange ranges[] = {
        {0x0000U, 0x001FU}, {0x007FU, 0x009FU}, {0x00ADU, 0x00ADU},
        {0x034FU, 0x034FU}, {0x061CU, 0x061CU}, {0x115FU, 0x1160U},
        {0x180BU, 0x180FU}, {0x200BU, 0x200FU}, {0x2028U, 0x202EU},
        {0x2060U, 0x206FU}, {0x3164U, 0x3164U}, {0xFE00U, 0xFE0FU},
        {0xFEFFU, 0xFEFFU}, {0xFFA0U, 0xFFA0U}, {0xFFF0U, 0xFFFBU},
        {0xE0000U, 0xE0FFFU}};
    for (size_t i = 0U; i < sizeof ranges / sizeof ranges[0]; ++i) {
        if (value >= ranges[i].first && value <= ranges[i].last) {
            return true;
        }
    }
    return false;
}

static bool visible(const char *text)
{
    for (size_t i = 0U; text[i] != '\0';) {
        unsigned value = 0U;
        i += read_character(&text[i], &value);
        if (hidden(value)) {
            return false;
        }
    }
    return true;
}

bool cp_import_text(const CpJsonTree *tree, int node, char *out, size_t cap)
{
    if (out == NULL || cap == 0U) {
        return false;
    }
    out[0] = '\0';
    const CpJsonNode *found = cp_json_tree_node(tree, node);
    if (found == NULL || found->kind == CP_JSON_TOKEN_NULL) {
        return true;
    }
    if (found->kind != CP_JSON_TOKEN_STRING
        && found->kind != CP_JSON_TOKEN_NUMBER) {
        return false;
    }
    const char *text = cp_json_tree_text(tree, node);
    size_t end = found->text_len;
    size_t start = 0U;
    while (start < end && text[start] == ' ') {
        start++;
    }
    while (end > start && text[end - 1U] == ' ') {
        end--;
    }
    if (end - start >= cap || !visible(text)) {
        return false;
    }
    for (size_t i = start; i < end; ++i) {
        out[i - start] = text[i];
    }
    out[end - start] = '\0';
    return true;
}

/* The statement of the caller */

typedef struct {
    const CpJsonTree *tree;
    CpPartLoadError *error;
} Reader;

typedef struct {
    const char *key;
    char *out;
    size_t cap;
    bool required;
} Field;

static bool refuse(const Reader *r, int node, const char *reason)
{
    CpText text;
    cp_text_init(&text, r->error->reason, sizeof r->error->reason);
    cp_text_add(&text, reason);
    cp_json_tree_path(r->tree, node, r->error->path, sizeof r->error->path);
    return false;
}

static bool refuse_member(const Reader *r, const char *key, const char *reason)
{
    CpText text;
    cp_text_init(&text, r->error->reason, sizeof r->error->reason);
    cp_text_add(&text, reason);
    cp_text_init(&text, r->error->path, sizeof r->error->path);
    cp_text_add(&text, key);
    return false;
}

static bool read_fields(const Reader *r, int object, const Field *fields,
                        size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        const Field *field = &fields[i];
        int node = cp_json_tree_member(r->tree, object, field->key);
        const CpJsonNode *found = cp_json_tree_node(r->tree, node);
        if (found != NULL && found->kind != CP_JSON_TOKEN_STRING
            && found->kind != CP_JSON_TOKEN_NULL) {
            return refuse(r, node, "malformed_field");
        }
        if (!cp_import_text(r->tree, node, field->out, field->cap)) {
            return refuse(r, node, "invalid_value");
        }
        if (field->required && field->out[0] == '\0') {
            return refuse_member(r, field->key, "missing_field");
        }
    }
    return true;
}

static bool only_members(const Reader *r, int object, const char *const *keys,
                         size_t count)
{
    const CpJsonNode *node = cp_json_tree_node(r->tree, object);
    if (node == NULL || node->kind != CP_JSON_TOKEN_OBJECT_BEGIN) {
        return refuse(r, object, "malformed_field");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        bool known = false;
        for (size_t k = 0U; k < count && !known; ++k) {
            known = cp_text_is(cp_json_tree_key(r->tree, child), keys[k]);
        }
        if (!known) {
            return refuse(r, child, "unsupported_field");
        }
        child = cp_json_tree_node(r->tree, child)->next;
    }
    return true;
}

static bool sha256_ok(const char *text)
{
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        if (text[i] >= 'A' && text[i] <= 'F') {
            return false;
        }
    }
    return (bool)(text[0] == '\0' || cp_is_hex(text, 64U, 64U));
}

static bool outcome_ok(const char *text)
{
    static const char *const words[] = {"ok", "authorization_denied",
        "timeout", "not_found", "rate_limited", "unavailable"};
    for (size_t i = 0U; i < sizeof words / sizeof words[0]; ++i) {
        if (cp_text_is(text, words[i])) {
            return true;
        }
    }
    return false;
}

/* An address can carry a secret as user information, a query or a fragment. */
static bool locator_ok(const char *text)
{
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        if (text[i] == '@' || text[i] == '?' || text[i] == '#') {
            return false;
        }
    }
    return true;
}

static bool read_document(const Reader *r, CpImportStatement *out)
{
    static const char *const keys[] = {"title", "locator", "revision",
                                       "sha256"};
    int object = cp_json_tree_member(r->tree, 0, "document");
    const CpJsonNode *node = cp_json_tree_node(r->tree, object);
    if (node == NULL || node->kind == CP_JSON_TOKEN_NULL) {
        return true;
    }
    const Field fields[] = {
        {"title", out->title, sizeof out->title, false},
        {"locator", out->locator, sizeof out->locator, false},
        {"revision", out->revision, sizeof out->revision, false},
        {"sha256", out->sha256, sizeof out->sha256, false}};
    if (!only_members(r, object, keys, sizeof keys / sizeof keys[0])
        || !read_fields(r, object, fields, sizeof fields / sizeof fields[0])) {
        return false;
    }
    if (!locator_ok(out->locator)) {
        return refuse_member(r, "document.locator", "invalid_value");
    }
    return sha256_ok(out->sha256)
        ? true : refuse_member(r, "document.sha256", "invalid_value");
}

bool cp_import_statement_read(const CpJsonTree *tree, CpImportStatement *out,
                              CpPartLoadError *error)
{
    static const char *const keys[] = {"schema", "manufacturer",
        "part_number", "retrieved", "outcome", "document"};
    if (tree == NULL || out == NULL || error == NULL) {
        return false;
    }
    cp_zero_bytes(out, sizeof *out);
    cp_zero_bytes(error, sizeof *error);
    const Reader r = {tree, error};
    char schema[CP_PART_NAME_CAP] = {0};
    const Field fields[] = {
        {"manufacturer", out->manufacturer, sizeof out->manufacturer, true},
        {"part_number", out->part_number, sizeof out->part_number, true},
        {"retrieved", out->retrieved, sizeof out->retrieved, true},
        {"outcome", out->outcome, sizeof out->outcome, true}};
    if (!only_members(&r, 0, keys, sizeof keys / sizeof keys[0])) {
        return false;
    }
    if (!cp_import_text(tree, cp_json_tree_member(tree, 0, "schema"), schema,
                        sizeof schema)
        || !cp_text_is(schema, "copperline.datasheets-md-request.v1")) {
        return refuse_member(&r, "schema", "unsupported_schema");
    }
    if (!read_fields(&r, 0, fields, sizeof fields / sizeof fields[0])) {
        return false;
    }
    int64_t day = 0;
    if (!cp_import_date(out->retrieved, &day)) {
        return refuse_member(&r, "retrieved", "invalid_value");
    }
    if (!outcome_ok(out->outcome)) {
        return refuse_member(&r, "outcome", "invalid_value");
    }
    return read_document(&r, out);
}

/* Member filter */

/* A key with its quotation marks in the text of the response. */
typedef struct {
    size_t offset;
    size_t length;
} Key;

typedef struct {
    CpJsonScanner scanner;
    Key sections[CP_IMPORT_MAX_SECTIONS]; /* Sections that are not read. */
    size_t section_count;
    Key key;     /* The last key. */
    bool hidden; /* The last key begins with $ or _. */
    const char *text;
    const char *part_number;
    char *out;
    size_t cap;
    size_t used;
    bool full;
    bool comma;
} Filter;

static const char *const outer_keys[] = {"uuid", "revision", "error",
    "metadata", "package_dimensions", "param_data", "cad_config"};
static const char *const param_keys[] = {"pin_table",
    "absolute_maximum_ratings", "recommended_operating_conditions",
    "package_information", "_warnings", "_pin_table_sources",
    "_package_information_figures", "_package_information_sources",
    "ordering_information"};

static void put(Filter *f, const char *data, size_t len)
{
    for (size_t i = 0U; i < len && !f->full; ++i) {
        if (f->used + 1U >= f->cap) {
            f->full = true;
            return;
        }
        f->out[f->used] = data[i];
        f->used++;
    }
}

static void put_key(Filter *f, const char *key)
{
    size_t len = 0U;
    while (key[len] != '\0') {
        len++;
    }
    put(f, ",", f->comma ? 1U : 0U);
    put(f, "\"", 1U);
    put(f, key, len);
    put(f, "\":", 2U);
    f->comma = true;
}

/* Return the kept name, or NULL. inside is the outer member of the object. */
static const char *kept_name(const char *name, const char *inside) // NOLINT(bugprone-easily-swappable-parameters)
{
    const char *const *keys = outer_keys;
    size_t count = sizeof outer_keys / sizeof outer_keys[0];
    if (inside != NULL && cp_text_is(inside, "cad_config")) {
        return cp_text_is(name, "pinout") ? "pinout" : NULL;
    }
    if (inside != NULL) {
        keys = param_keys;
        count = sizeof param_keys / sizeof param_keys[0];
    }
    for (size_t i = 0U; i < count; ++i) {
        if (cp_text_is(name, keys[i])) {
            return keys[i];
        }
    }
    return NULL;
}

static bool opens(CpJsonTokenKind kind)
{
    return (bool)(kind == CP_JSON_TOKEN_OBJECT_BEGIN
                  || kind == CP_JSON_TOKEN_ARRAY_BEGIN);
}

/* first is the first token of a value. Read the value to its end. */
static CpJsonScanStatus value_end(Filter *f, const CpJsonToken *first,
                                  size_t *end)
{
    size_t depth = opens(first->kind) ? 1U : 0U;
    *end = first->offset + first->length;
    CpJsonScanStatus status = CP_JSON_SCAN_OK;
    for (size_t step = 0U; depth > 0U && status == CP_JSON_SCAN_OK
                           && step <= (size_t)CP_JSON_SCAN_TOKEN_CAP; ++step) {
        CpJsonToken token;
        status = cp_json_scan_next(&f->scanner, &token, NULL, 0U);
        if (status != CP_JSON_SCAN_OK) {
            break;
        }
        if (opens(token.kind)) {
            depth++;
        } else if (token.kind == CP_JSON_TOKEN_OBJECT_END
                   || token.kind == CP_JSON_TOKEN_ARRAY_END) {
            depth--;
        }
        *end = token.offset + token.length;
    }
    return status;
}

/* Compare as cp_import_text does: without the blanks around the text. */
static bool names_part(const char *text, const char *part_number) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t at = 0U;
    size_t used = 0U;
    while (text[at] == ' ') {
        at++;
    }
    while (part_number[used] != '\0' && text[at] == part_number[used]) {
        at++;
        used++;
    }
    bool same = (bool)(used > 0U && part_number[used] == '\0');
    while (text[at] == ' ') {
        at++;
    }
    return (bool)(same && text[at] == '\0');
}

typedef struct {
    bool wanted; /* The row has the requested part number. */
    bool wrong;  /* A row or its part number has another JSON form. */
} Row;

/* Read the value of one member of an ordering row. */
static CpJsonScanStatus row_value(Filter *f, bool number, Row *row)
{
    CpJsonToken token;
    char text[CP_PART_ID_CAP] = {0};
    size_t end = 0U;
    CpJsonScanStatus status = cp_json_scan_next(&f->scanner, &token, text,
                                                sizeof text);
    if (status != CP_JSON_SCAN_OK) {
        return status;
    }
    if (token.kind == CP_JSON_TOKEN_NUMBER) {
        for (size_t i = 0U; i < token.length && i + 1U < sizeof text; ++i) {
            text[i] = f->text[token.offset + i];
        }
        token.truncated = (bool)(token.length >= sizeof text);
    } else if (number && token.kind != CP_JSON_TOKEN_STRING
               && token.kind != CP_JSON_TOKEN_NULL) {
        row->wrong = true;
    }
    bool usable = (bool)(number && !token.truncated && !token.has_nul
                         && (token.kind == CP_JSON_TOKEN_STRING
                             || token.kind == CP_JSON_TOKEN_NUMBER));
    row->wanted = (bool)(row->wanted
                         || (usable && names_part(text, f->part_number)));
    return value_end(f, &token, &end);
}

static void put_row(Filter *f, const CpJsonToken *first,
                    const CpJsonToken *last)
{
    size_t end = last->offset + last->length;
    put(f, ",", f->comma ? 1U : 0U);
    put(f, &f->text[first->offset], end - first->offset);
    f->comma = true;
}

/* Read one member of an ordering row, or the end of the row. */
static CpJsonScanStatus row_step(Filter *f, const CpJsonToken *first, Row *row,
                                 bool *last)
{
    CpJsonToken token;
    char name[CP_PART_NAME_CAP] = {0};
    CpJsonScanStatus status = cp_json_scan_next(&f->scanner, &token, name,
                                                sizeof name);
    if (status != CP_JSON_SCAN_OK) {
        return status;
    }
    if (token.kind == CP_JSON_TOKEN_KEY) {
        bool number = (bool)(!token.truncated && !token.has_nul
                             && cp_text_is(name, "Part Number"));
        return row_value(f, number, row);
    }
    if (row->wanted) {
        put_row(f, first, &token);
    }
    *last = true;
    return status;
}

/* Read one ordering row after its first token. */
static CpJsonScanStatus take_row(Filter *f, const CpJsonToken *first, Row *row)
{
    CpJsonScanStatus status = CP_JSON_SCAN_OK;
    bool last = false;
    row->wanted = false;
    if (first->kind != CP_JSON_TOKEN_OBJECT_BEGIN) {
        size_t end = 0U;
        row->wrong = true;
        return value_end(f, first, &end);
    }
    for (size_t step = 0U; status == CP_JSON_SCAN_OK && !last
                           && step <= (size_t)CP_JSON_SCAN_TOKEN_CAP; ++step) {
        status = row_step(f, first, row, &last);
    }
    return status;
}

/* Copy the ordering rows of the requested part. A row with another JSON form
 * becomes one false, so that the conversion reports it. */
static CpJsonScanStatus take_rows(Filter *f, const CpJsonToken *first)
{
    size_t end = 0U;
    if (first->kind != CP_JSON_TOKEN_ARRAY_BEGIN) {
        bool absent = (bool)(first->kind == CP_JSON_TOKEN_NULL);
        put(f, absent ? "null" : "false", absent ? 4U : 5U);
        return value_end(f, first, &end);
    }
    Row row = {false, false};
    CpJsonScanStatus status = CP_JSON_SCAN_OK;
    put(f, "[", 1U);
    f->comma = false;
    for (size_t step = 0U; status == CP_JSON_SCAN_OK
                           && step <= (size_t)CP_JSON_SCAN_TOKEN_CAP; ++step) {
        CpJsonToken token;
        status = cp_json_scan_next(&f->scanner, &token, NULL, 0U);
        if (status == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_ARRAY_END) {
            break;
        }
        if (status == CP_JSON_SCAN_OK) {
            status = take_row(f, &token, &row);
        }
    }
    put(f, ",", row.wrong && f->comma ? 1U : 0U);
    put(f, "false", row.wrong ? 5U : 0U);
    put(f, "]", 1U);
    f->comma = true;
    return status;
}

/* True when the value has content. An empty array, an empty object, an empty
 * text and null have none. */
static bool has_content(const Filter *f, const CpJsonToken *first, size_t end)
{
    size_t at = first->offset + 1U;
    while (at < end && (f->text[at] == ' ' || f->text[at] == '\t'
                        || f->text[at] == '\r' || f->text[at] == '\n')) {
        at++;
    }
    if (opens(first->kind) || first->kind == CP_JSON_TOKEN_STRING) {
        return (bool)(at + 1U < end);
    }
    return (bool)(first->kind != CP_JSON_TOKEN_NULL);
}

/* Keep the name of a section that the import does not read. One place more than
 * the storage tells that there are more sections. */
static void keep_section(Filter *f)
{
    if (f->hidden || f->section_count > (size_t)CP_IMPORT_MAX_SECTIONS) {
        return;
    }
    if (f->section_count < (size_t)CP_IMPORT_MAX_SECTIONS) {
        f->sections[f->section_count] = f->key;
    }
    f->section_count++;
}

/* Write the names at the end of param_data. */
static void put_sections(Filter *f)
{
    if (f->section_count == 0U) {
        return;
    }
    put_key(f, "_sections");
    put(f, "[", 1U);
    for (size_t i = 0U; i < f->section_count; ++i) {
        put(f, ",", i > 0U ? 1U : 0U);
        if (i < (size_t)CP_IMPORT_MAX_SECTIONS && f->sections[i].length > 0U) {
            put(f, &f->text[f->sections[i].offset], f->sections[i].length);
        } else {
            put(f, "null", 4U);
        }
    }
    put(f, "]", 1U);
    f->section_count = 0U;
}

/* Read one member. inside changes when the member is a filtered object. */
static CpJsonScanStatus take_member(Filter *f, const char *name,
                                    const char **inside)
{
    CpJsonToken token;
    CpJsonScanStatus status = cp_json_scan_next(&f->scanner, &token, NULL, 0U);
    if (status != CP_JSON_SCAN_OK) {
        return status;
    }
    const char *kept = kept_name(name, *inside);
    bool nested = (bool)(kept != NULL && *inside == NULL
        && token.kind == CP_JSON_TOKEN_OBJECT_BEGIN
        && (cp_text_is(kept, "param_data") || cp_text_is(kept, "cad_config")));
    if (nested) {
        put_key(f, kept);
        put(f, "{", 1U);
        f->comma = false;
        *inside = kept;
        return status;
    }
    if (kept != NULL && cp_text_is(kept, "ordering_information")) {
        put_key(f, kept);
        return take_rows(f, &token);
    }
    size_t start = token.offset;
    size_t end = start;
    status = value_end(f, &token, &end);
    if (status == CP_JSON_SCAN_OK && kept != NULL) {
        put_key(f, kept);
        put(f, &f->text[start], end - start);
    }
    if (status == CP_JSON_SCAN_OK && kept == NULL && *inside != NULL
        && cp_text_is(*inside, "param_data") && has_content(f, &token, end)) {
        keep_section(f);
    }
    return status;
}

/* Keep the place of a key. A name that no finding can show has no place. */
static void read_key(Filter *f, const CpJsonToken *token, const char *name)
{
    bool shown = (bool)(!token->has_nul
                        && token->length <= (size_t)CP_PART_TEXT_CAP);
    f->key.offset = token->offset;
    f->key.length = shown ? token->length : 0U;
    f->hidden = (bool)(name[0] == '$' || name[0] == '_');
}

/* Read one key with its value, or the end of an object. */
static CpJsonScanStatus filter_step(Filter *f, const char **inside, bool *last)
{
    CpJsonToken token;
    char name[CP_PART_NAME_CAP] = {0};
    CpJsonScanStatus status = cp_json_scan_next(&f->scanner, &token, name,
                                                sizeof name);
    if (status != CP_JSON_SCAN_OK) {
        return status;
    }
    if (token.kind == CP_JSON_TOKEN_KEY) {
        bool whole = (bool)(!token.truncated && !token.has_nul);
        read_key(f, &token, name);
        return take_member(f, whole ? name : "", inside);
    }
    put_sections(f);
    put(f, "}", 1U);
    f->comma = true;
    *last = (bool)(*inside == NULL);
    *inside = NULL;
    return status;
}

static CpJsonScanStatus filter_members(Filter *f)
{
    const char *inside = NULL;
    bool last = false;
    CpJsonScanStatus status = CP_JSON_SCAN_OK;
    put(f, "{", 1U);
    for (size_t step = 0U; status == CP_JSON_SCAN_OK && !last
                           && step <= (size_t)CP_JSON_SCAN_TOKEN_CAP; ++step) {
        status = filter_step(f, &inside, &last);
    }
    CpJsonToken token;
    return last ? cp_json_scan_next(&f->scanner, &token, NULL, 0U) : status;
}

const char *cp_import_filter(const char *text, size_t len,
                             const char *part_number, char *out, size_t cap,
                             size_t *out_len)
{
    if (text == NULL || part_number == NULL || out == NULL || out_len == NULL
        || cap == 0U) {
        return "invalid_json";
    }
    Filter f;
    cp_zero_bytes(&f, sizeof f);
    f.text = text;
    f.part_number = part_number;
    f.out = out;
    f.cap = cap;
    *out_len = 0U;
    CpJsonScanLimits limits;
    cp_json_scan_limits_default(&limits);
    CpJsonScanStatus status = cp_json_scan_init(&f.scanner, text, len, &limits);
    CpJsonToken token;
    cp_zero_bytes(&token, sizeof token);
    if (status == CP_JSON_SCAN_OK) {
        status = cp_json_scan_next(&f.scanner, &token, NULL, 0U);
    }
    if (status == CP_JSON_SCAN_OK && token.kind != CP_JSON_TOKEN_OBJECT_BEGIN) {
        return "unsupported_response";
    }
    if (status == CP_JSON_SCAN_OK) {
        status = filter_members(&f);
    }
    if (status == CP_JSON_SCAN_LIMIT_DEPTH) {
        return "limit_response_depth";
    }
    if (status == CP_JSON_SCAN_LIMIT_TOKENS
        || status == CP_JSON_SCAN_LIMIT_BYTES) {
        return "limit_response_values";
    }
    if (status == CP_JSON_SCAN_DONE && f.full) {
        return "limit_read_bytes";
    }
    if (status != CP_JSON_SCAN_DONE) {
        return "invalid_json";
    }
    out[f.used] = '\0';
    *out_len = f.used;
    return NULL;
}

/* Anchors */

static bool blank(char c)
{
    return (bool)(c == ' ' || c == '\t' || c == '\r');
}

static bool emphasis(char c)
{
    return (bool)(c == '*' || c == '_' || c == '`');
}

/* True when the heading text begins with the word page. The marks of an
 * emphasis can be before the word and in it. */
static bool names_page(const char *text, size_t len)
{
    static const char word[] = "page";
    size_t at = 0U;
    size_t used = 0U;
    while (at < len && word[used] != '\0') {
        bool skip = (bool)(emphasis(text[at]) || (used == 0U && blank(text[at])));
        if (!skip && lower(text[at]) != word[used]) {
            return false;
        }
        used += skip ? 0U : 1U;
        at++;
    }
    return (bool)(word[used] == '\0');
}

/* Read a heading at the start of a line. "## Page N" gives the page. Each
 * other heading that begins with the word page makes the page unknown. */
static void page_heading(const char *text, size_t len, unsigned long *page)
{
    size_t level = 0U;
    while (level < len && blank(text[level])) {
        level++;
    }
    size_t at = level;
    while (at < len && text[at] == '#') {
        at++;
    }
    if (at == level || !names_page(&text[at], len - at)) {
        return;
    }
    *page = 0UL;
    at = starts(text, len, "## page ");
    unsigned long value = 0UL;
    size_t digits = 0U;
    while (at > 0U && at + digits < len && digits < 6U
           && is_digit(text[at + digits])) {
        value = value * 10UL + (unsigned long)(text[at + digits] - '0');
        digits++;
    }
    size_t end = at + digits;
    while (digits > 0U && end < len && blank(text[end])) {
        end++;
    }
    if (digits > 0U && (end >= len || text[end] == '\n')) {
        *page = value;
    }
}

static bool id_char(char c)
{
    return (bool)(token_char(c, false) || c == '.');
}

/* Copy one identifier. Return its length, or 0. */
static size_t copy_id(const char *text, size_t len, char *out)
{
    size_t i = 0U;
    while (i < len && id_char(text[i])) {
        if (i + 1U >= (size_t)CP_PART_NAME_CAP) {
            return 0U;
        }
        out[i] = text[i];
        i++;
    }
    out[i] = '\0';
    return i;
}

/* Read {{kind:id table=ID ...}}. text starts after the braces. */
static bool anchor(const char *text, size_t len, CpImportPlace *place)
{
    static const char *const kinds[] = {"row", "table", "figure", "para"};
    size_t at = 0U;
    size_t kind = 0U;
    for (; kind < sizeof kinds / sizeof kinds[0]; ++kind) {
        at = starts(text, len, kinds[kind]);
        if (at > 0U && at < len && text[at] == ':') {
            break;
        }
    }
    if (kind == sizeof kinds / sizeof kinds[0]) {
        return false;
    }
    cp_zero_bytes(place, sizeof *place);
    size_t used = copy_id(&text[at + 1U], len - at - 1U, place->id);
    at += 1U + used;
    if (used == 0U || !cp_copy(place->kind, sizeof place->kind, kinds[kind])) {
        return false;
    }
    if (kind == 0U && at < len) {
        size_t table = starts(&text[at], len - at, " table=");
        if (table > 0U
            && copy_id(&text[at + table], len - at - table, place->table)
                == 0U) {
            place->table[0] = '\0';
        }
    }
    return true;
}

bool cp_import_index(const char *markdown, size_t len, CpImportIndex *index)
{
    unsigned long page = 0UL;
    if (markdown == NULL || index == NULL) {
        return false;
    }
    index->count = 0U;
    for (size_t i = 0U; i < len; ++i) {
        if (i == 0U || markdown[i - 1U] == '\n') {
            page_heading(&markdown[i], len - i, &page);
        }
        CpImportPlace seen;
        if (markdown[i] != '{' || i + 2U >= len || markdown[i + 1U] != '{'
            || !anchor(&markdown[i + 2U], len - i - 2U, &seen)) {
            continue;
        }
        if (index->count >= (size_t)CP_IMPORT_MAX_ANCHORS) {
            return false;
        }
        index->items[index->count].offset = i + 2U;
        index->items[index->count].page = page;
        index->count++;
    }
    return true;
}

bool cp_import_locate(const char *markdown, size_t len,
                      const CpImportIndex *index, const char *id,
                      CpImportPlace *place)
{
    bool found = false;
    if (markdown == NULL || index == NULL || id == NULL || place == NULL
        || id[0] == '\0') {
        return false;
    }
    cp_zero_bytes(place, sizeof *place);
    for (size_t i = 0U; i < index->count; ++i) {
        const CpImportAnchor *item = &index->items[i];
        CpImportPlace seen;
        if (!anchor(&markdown[item->offset], len - item->offset, &seen)
            || !cp_text_is(seen.id, id)) {
            continue;
        }
        if (item->page == 0UL || (found && place->page != item->page)) {
            return false;
        }
        if (!found) {
            *place = seen;
            place->page = item->page;
            found = true;
        }
    }
    return found;
}
