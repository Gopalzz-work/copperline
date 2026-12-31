#include "route_record.h"

#include "inspect.h"
#include "json_pull.h"
#include "json_write.h"
#include "platform/platform.h"
#include "route_inner.h"
#include "text.h"

/* Read and write the record of the tracks of the local router. The reading is strict: a file with
 * one wrong value has no own track at all. */

#define BOARD_END ".kicad_pcb"
#define RECORD_END ".routes.json"

enum {
    /* The shortest text of a route, of an object and of a name in the file. */
    ROUTE_BYTES = 128,
    OBJECT_BYTES = 77,
    NAME_BYTES = 3,
    NUMBER_CAP = 16,
    /* The largest number of digits of an int32_t. */
    NUMBER_DIGITS = 10,
    UUID_LENGTH = CP_OBJECT_UUID_CAP - 1
};

/* The members of an object, as bits. */
enum {
    HAS_SCHEMA = 1,
    HAS_ROUTER = 2,
    HAS_BOARD = 4,
    HAS_ROUTES = 8,
    HAS_ALL = 15
};

enum {
    HAS_NET = 1,
    HAS_REQUEST = 2,
    HAS_TRACKS = 4,
    HAS_VIAS = 8,
    HAS_ROUTE = 15
};

enum {
    HAS_PADS = 1,
    HAS_WIDTH = 2,
    HAS_MIN_WIDTH = 4,
    HAS_LAYERS = 8,
    HAS_NO_VIAS = 16,
    HAS_VIA_IN_PAD = 32,
    HAS_REQUEST_ALL = 63
};

enum {
    HAS_UUID = 1,
    HAS_LAYER = 2,
    HAS_FROM = 4,
    HAS_TO = 8,
    HAS_SIZE = 16,
    HAS_TRACK = 31,
    HAS_AT = 4,
    HAS_DRILL = 8,
    HAS_VIA = 29
};

/* ---- Memory -------------------------------------------------------------- */

static uint32_t smaller(size_t value, uint32_t limit)
{
    return value < (size_t)limit ? (uint32_t)value : limit;
}

bool cp_route_record_init(CpRouteRecord *record, size_t length, const CpRouteMemory *memory)
{
    static const CpRouteRecord empty = {0};
    const size_t bytes = length == 0U || length > (size_t)CP_ROUTE_RECORD_MAX_BYTES
        ? (size_t)CP_ROUTE_RECORD_MAX_BYTES : length;
    CpRouteArena arena = {memory->bytes, memory->size, 0U, false};
    *record = empty;
    record->route_capacity = smaller(bytes / (size_t)ROUTE_BYTES + 1U,
                                     (uint32_t)CP_ROUTE_RECORD_MAX_ROUTES);
    record->object_capacity = smaller(bytes / (size_t)OBJECT_BYTES + 1U,
                                      (uint32_t)CP_ROUTE_RECORD_MAX_OBJECTS);
    record->name_capacity = smaller(bytes / (size_t)NAME_BYTES + 1U,
                                    (uint32_t)CP_ROUTE_RECORD_MAX_NAMES);
    record->routes = cp_route_reserve(&arena, record->route_capacity, sizeof *record->routes);
    record->objects = cp_route_reserve(&arena, record->object_capacity, sizeof *record->objects);
    record->names = (const char **)cp_route_reserve(&arena, record->name_capacity, sizeof *record->names);
    /* With length 0, the texts get the rest of the memory, up to the last complete unit of cp_route_reserve. */
    const size_t left = arena.full ? 0U : arena.size - arena.used;
    const size_t rest = left - left % sizeof(uint64_t);
    record->text_capacity = length == 0U && rest > 0U ? rest : bytes + 1U;
    if (arena.full || record->text_capacity > rest) {
        *record = empty;
        return false;
    }
    record->text = cp_route_reserve(&arena, record->text_capacity, 1U);
    return (bool)(record->text != NULL);
}

const char *cp_route_record_text(CpRouteRecord *record, const char *text)
{
    char *start = &record->text[record->text_used];
    const size_t rest = record->text_capacity - record->text_used;
    size_t length = 0U;
    if (rest == 0U || !cp_copy(start, rest, text)) {
        return NULL;
    }
    while (start[length] != '\0') {
        length++;
    }
    record->text_used += length + 1U;
    return start;
}

/* ---- Values ---------------------------------------------------------------- */

typedef struct {
    CpJsonPull pull;
    CpRouteRecord *record;
    /* The file has more than the arrays can hold. */
    bool limit;
} Reader;

static bool full(Reader *r)
{
    r->limit = true;
    return cp_json_pull_fail(&r->pull);
}

/* The next token is a text that is not empty. */
static bool read_text(Reader *r, const char **out)
{
    if (!cp_json_pull_string(&r->pull)) {
        return false;
    }
    if (r->pull.text[0] == '\0') {
        return cp_json_pull_fail(&r->pull);
    }
    *out = cp_route_record_text(r->record, r->pull.text);
    return *out != NULL || full(r);
}

/* A whole number in the range of int32_t, without a needless zero. */
static bool read_number(Reader *r, int32_t *out)
{
    const CpJsonToken *token = &r->pull.token;
    const bool minus = (bool)(token->lexeme_len > 0U && token->lexeme[0] == '-');
    const size_t start = minus ? 1U : 0U;
    int64_t value = 0;
    if (r->pull.failed || token->kind != CP_JSON_TOKEN_NUMBER
        || token->lexeme_len > start + (size_t)NUMBER_DIGITS) {
        return cp_json_pull_fail(&r->pull);
    }
    for (size_t i = start; i < token->lexeme_len; ++i) {
        const char c = token->lexeme[i];
        if (c < '0' || c > '9') {
            return cp_json_pull_fail(&r->pull);
        }
        value = value * 10 + (int64_t)(c - '0');
    }
    if (value > (int64_t)INT32_MAX || (minus && value == 0)) {
        return cp_json_pull_fail(&r->pull);
    }
    *out = (int32_t)(minus ? -value : value);
    return true;
}

static bool read_size(Reader *r, int32_t least, int32_t *out)
{
    return (bool)(read_number(r, out)
                  && ((*out >= least && *out <= (int32_t)CP_ROUTE_MAX_SIZE_NM)
                      || cp_json_pull_fail(&r->pull)));
}

/* The two numbers of a point. */
static bool read_point(Reader *r, CpBoardPoint *out)
{
    return (bool)(cp_json_pull_array(&r->pull)
                  && cp_json_pull_value(&r->pull) && read_number(r, &out->x)
                  && cp_json_pull_value(&r->pull) && read_number(r, &out->y)
                  && !cp_json_pull_item(&r->pull) && !r->pull.failed)
        || cp_json_pull_fail(&r->pull);
}

static bool is_hexadecimal(char c)
{
    return (bool)((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'));
}

/* A UUID in the form that KiCad writes. */
static bool is_uuid(const char *text)
{
    bool good = true;
    for (size_t i = 0U; good && i < (size_t)UUID_LENGTH; ++i) {
        const bool line = (bool)(i == 8U || i == 13U || i == 18U || i == 23U);
        good = line ? (bool)(text[i] == '-') : is_hexadecimal(text[i]);
    }
    return (bool)(good && text[UUID_LENGTH] == '\0');
}

static bool read_uuid(Reader *r, char out[CP_OBJECT_UUID_CAP])
{
    return (bool)(cp_json_pull_string(&r->pull)
                  && ((is_uuid(r->pull.text) && cp_copy(out, CP_OBJECT_UUID_CAP, r->pull.text))
                      || cp_json_pull_fail(&r->pull)));
}

/* A list of names without a limit of its own: the caller examines the count. */
static bool read_names(Reader *r, uint32_t *first, uint32_t *count)
{
    CpRouteRecord *record = r->record;
    *first = record->name_count;
    if (!cp_json_pull_array(&r->pull)) {
        return false;
    }
    while (cp_json_pull_item(&r->pull)) {
        if (record->name_count >= record->name_capacity) {
            return full(r);
        }
        if (!read_text(r, &record->names[record->name_count])) {
            return false;
        }
        record->name_count++;
    }
    *count = record->name_count - *first;
    return (bool)!r->pull.failed;
}

/* ---- Objects ---------------------------------------------------------------- */

/* The name of the member and its value. Return false after a failure. */
static bool read_track_member(Reader *r, unsigned *seen, CpRouteRecordObject *track)
{
    CpJsonPull *p = &r->pull;
    if (cp_text_is(p->text, "uuid")) {
        return cp_json_pull_once(p, seen, HAS_UUID) && cp_json_pull_value(p)
            && read_uuid(r, track->uuid);
    }
    if (cp_text_is(p->text, "layer")) {
        return cp_json_pull_once(p, seen, HAS_LAYER) && cp_json_pull_value(p)
            && read_text(r, &track->layer);
    }
    if (cp_text_is(p->text, "from")) {
        return cp_json_pull_once(p, seen, HAS_FROM) && cp_json_pull_value(p)
            && read_point(r, &track->points[0]);
    }
    if (cp_text_is(p->text, "to")) {
        return cp_json_pull_once(p, seen, HAS_TO) && cp_json_pull_value(p)
            && read_point(r, &track->points[1]);
    }
    if (cp_text_is(p->text, "width")) {
        return cp_json_pull_once(p, seen, HAS_SIZE) && cp_json_pull_value(p)
            && read_size(r, 1, &track->size);
    }
    return cp_json_pull_fail(p);
}

static bool read_via_member(Reader *r, unsigned *seen, CpRouteRecordObject *via)
{
    CpJsonPull *p = &r->pull;
    if (cp_text_is(p->text, "uuid")) {
        return cp_json_pull_once(p, seen, HAS_UUID) && cp_json_pull_value(p)
            && read_uuid(r, via->uuid);
    }
    if (cp_text_is(p->text, "at")) {
        return cp_json_pull_once(p, seen, HAS_AT) && cp_json_pull_value(p)
            && read_point(r, &via->points[0]);
    }
    if (cp_text_is(p->text, "size")) {
        return cp_json_pull_once(p, seen, HAS_SIZE) && cp_json_pull_value(p)
            && read_size(r, 1, &via->size);
    }
    if (cp_text_is(p->text, "drill")) {
        return cp_json_pull_once(p, seen, HAS_DRILL) && cp_json_pull_value(p)
            && read_size(r, 1, &via->drill);
    }
    return cp_json_pull_fail(p);
}

static bool read_object(Reader *r, bool via, CpRouteRecordObject *object)
{
    const CpRouteRecordObject empty = {{0}, {{0, 0}, {0, 0}}, 0, 0, ""};
    unsigned seen = 0U;
    *object = empty;
    if (!cp_json_pull_object(&r->pull)) {
        return false;
    }
    while (cp_json_pull_member(&r->pull)) {
        if (!(via ? read_via_member(r, &seen, object) : read_track_member(r, &seen, object))) {
            return false;
        }
    }
    if (r->pull.failed || seen != (via ? (unsigned)HAS_VIA : (unsigned)HAS_TRACK)) {
        return cp_json_pull_fail(&r->pull);
    }
    if (via) {
        object->points[1] = object->points[0];
        return object->drill < object->size || cp_json_pull_fail(&r->pull);
    }
    return object->points[0].x != object->points[1].x || object->points[0].y != object->points[1].y
        || cp_json_pull_fail(&r->pull);
}

static bool read_objects(Reader *r, bool via)
{
    CpRouteRecord *record = r->record;
    if (!cp_json_pull_array(&r->pull)) {
        return false;
    }
    while (cp_json_pull_item(&r->pull)) {
        if (record->object_count >= record->object_capacity) {
            return full(r);
        }
        if (!read_object(r, via, &record->objects[record->object_count])) {
            return false;
        }
        record->object_count++;
    }
    return (bool)!r->pull.failed;
}

/* ---- Routes ------------------------------------------------------------------- */

static bool read_request_member(Reader *r, unsigned *seen, CpRouteRecordRoute *route)
{
    CpJsonPull *p = &r->pull;
    if (cp_text_is(p->text, "pads")) {
        return cp_json_pull_once(p, seen, HAS_PADS) && cp_json_pull_value(p)
            && read_names(r, &route->first_pad, &route->pad_count);
    }
    if (cp_text_is(p->text, "width")) {
        return cp_json_pull_once(p, seen, HAS_WIDTH) && cp_json_pull_value(p)
            && read_size(r, 0, &route->width);
    }
    if (cp_text_is(p->text, "min_width")) {
        return cp_json_pull_once(p, seen, HAS_MIN_WIDTH) && cp_json_pull_value(p)
            && read_size(r, 0, &route->min_width);
    }
    if (cp_text_is(p->text, "layers")) {
        return cp_json_pull_once(p, seen, HAS_LAYERS) && cp_json_pull_value(p)
            && read_names(r, &route->first_layer, &route->layer_count);
    }
    if (cp_text_is(p->text, "no_vias")) {
        return cp_json_pull_once(p, seen, HAS_NO_VIAS) && cp_json_pull_value(p)
            && cp_json_pull_boolean(p, &route->no_vias);
    }
    if (cp_text_is(p->text, "via_in_pad")) {
        return cp_json_pull_once(p, seen, HAS_VIA_IN_PAD) && cp_json_pull_value(p)
            && cp_json_pull_boolean(p, &route->via_in_pad);
    }
    return cp_json_pull_fail(p);
}

static bool read_request(Reader *r, CpRouteRecordRoute *route)
{
    unsigned seen = 0U;
    if (!cp_json_pull_object(&r->pull)) {
        return false;
    }
    while (cp_json_pull_member(&r->pull)) {
        if (!read_request_member(r, &seen, route)) {
            return false;
        }
    }
    return (bool)(!r->pull.failed && seen == (unsigned)HAS_REQUEST_ALL && route->pad_count != 1U
                  && route->pad_count <= (uint32_t)CP_ROUTE_MAX_GROUPS
                  && route->layer_count <= (uint32_t)CP_ROUTE_MAX_LAYERS)
        || cp_json_pull_fail(&r->pull);
}

/* The tracks must be before the vias, so that the order of the objects is fixed. */
static bool read_route_member(Reader *r, unsigned *seen, CpRouteRecordRoute *route)
{
    CpJsonPull *p = &r->pull;
    if (cp_text_is(p->text, "net")) {
        return cp_json_pull_once(p, seen, HAS_NET) && cp_json_pull_value(p)
            && read_text(r, &route->net);
    }
    if (cp_text_is(p->text, "request")) {
        return cp_json_pull_once(p, seen, HAS_REQUEST) && cp_json_pull_value(p)
            && read_request(r, route);
    }
    if (cp_text_is(p->text, "tracks") && (*seen & (unsigned)HAS_VIAS) == 0U) {
        return cp_json_pull_once(p, seen, HAS_TRACKS) && cp_json_pull_value(p)
            && read_objects(r, false);
    }
    if (cp_text_is(p->text, "vias")) {
        return cp_json_pull_once(p, seen, HAS_VIAS) && cp_json_pull_value(p)
            && read_objects(r, true);
    }
    return cp_json_pull_fail(p);
}

static bool read_route(Reader *r)
{
    static const CpRouteRecordRoute empty = {0};
    CpRouteRecord *record = r->record;
    unsigned seen = 0U;
    if (record->route_count >= record->route_capacity) {
        return full(r);
    }
    CpRouteRecordRoute *route = &record->routes[record->route_count];
    *route = empty;
    route->first_object = record->object_count;
    if (!cp_json_pull_object(&r->pull)) {
        return false;
    }
    while (cp_json_pull_member(&r->pull)) {
        if (!read_route_member(r, &seen, route)) {
            return false;
        }
    }
    route->object_count = record->object_count - route->first_object;
    if (r->pull.failed || seen != (unsigned)HAS_ROUTE || route->object_count == 0U) {
        return cp_json_pull_fail(&r->pull);
    }
    record->route_count++;
    return true;
}

static bool read_routes(Reader *r)
{
    if (!cp_json_pull_array(&r->pull)) {
        return false;
    }
    while (cp_json_pull_item(&r->pull)) {
        if (!read_route(r)) {
            return false;
        }
    }
    return (bool)!r->pull.failed;
}

/* ---- The file --------------------------------------------------------------- */

/* Compare a member with one value. The other values of a file with another schema are not known. */
static bool read_head_member(Reader *r, unsigned *seen, const char *board, CpRouteRecordState *state)
{
    CpJsonPull *p = &r->pull;
    const char *wanted = NULL;
    unsigned bit = 0U;
    CpRouteRecordState other = CP_ROUTE_RECORD_OTHER_SCHEMA;
    if (cp_text_is(p->text, "schema")) {
        wanted = CP_ROUTE_RECORD_SCHEMA;
        bit = (unsigned)HAS_SCHEMA;
    } else if (cp_text_is(p->text, "router")) {
        wanted = CP_ROUTE_RECORD_ROUTER;
        bit = (unsigned)HAS_ROUTER;
        other = CP_ROUTE_RECORD_OTHER_ROUTER;
    } else if (cp_text_is(p->text, "board")) {
        wanted = board;
        bit = (unsigned)HAS_BOARD;
        other = CP_ROUTE_RECORD_OTHER_BOARD;
    } else {
        return cp_json_pull_value(p) && cp_json_pull_skip(p);
    }
    if (!cp_json_pull_once(p, seen, bit) || !cp_json_pull_value(p)) {
        return false;
    }
    if (p->token.kind == CP_JSON_TOKEN_STRING && !p->token.truncated && !p->token.has_nul
        && cp_text_is(p->text, wanted)) {
        return true;
    }
    /* The schema is the strongest reason, and then the router. */
    *state = other < *state ? other : *state;
    return cp_json_pull_skip(p);
}

/* Look at the schema, the version and the board first. So a file of a newer program has the correct
 * reason, although its other members are not known. */
static CpRouteRecordState read_head(Reader *r, const char *text, size_t length, const char *board)
{
    CpRouteRecordState state = CP_ROUTE_RECORD_INVALID;
    unsigned seen = 0U;
    if (!cp_json_pull_init(&r->pull, text, length) || !cp_json_pull_object(&r->pull)) {
        return CP_ROUTE_RECORD_INVALID;
    }
    while (cp_json_pull_member(&r->pull)) {
        if (!read_head_member(r, &seen, board, &state)) {
            return CP_ROUTE_RECORD_INVALID;
        }
    }
    if (r->pull.failed || !cp_json_pull_finish(&r->pull)) {
        return CP_ROUTE_RECORD_INVALID;
    }
    if ((seen & (unsigned)HAS_SCHEMA) == 0U) {
        return CP_ROUTE_RECORD_OTHER_SCHEMA;
    }
    return state == CP_ROUTE_RECORD_INVALID ? CP_ROUTE_RECORD_GOOD : state;
}

static bool read_body_member(Reader *r, unsigned *seen)
{
    CpJsonPull *p = &r->pull;
    if (cp_text_is(p->text, "schema")) {
        return cp_json_pull_once(p, seen, HAS_SCHEMA) && cp_json_pull_value(p)
            && cp_json_pull_string(p);
    }
    if (cp_text_is(p->text, "router")) {
        return cp_json_pull_once(p, seen, HAS_ROUTER) && cp_json_pull_value(p)
            && cp_json_pull_string(p);
    }
    if (cp_text_is(p->text, "board")) {
        return cp_json_pull_once(p, seen, HAS_BOARD) && cp_json_pull_value(p)
            && read_text(r, &r->record->board);
    }
    if (cp_text_is(p->text, "routes")) {
        return cp_json_pull_once(p, seen, HAS_ROUTES) && cp_json_pull_value(p) && read_routes(r);
    }
    return cp_json_pull_fail(p);
}

static bool read_body(Reader *r, const char *text, size_t length)
{
    unsigned seen = 0U;
    if (!cp_json_pull_init(&r->pull, text, length) || !cp_json_pull_object(&r->pull)) {
        return false;
    }
    while (cp_json_pull_member(&r->pull)) {
        if (!read_body_member(r, &seen)) {
            return false;
        }
    }
    return (bool)(!r->pull.failed && seen == (unsigned)HAS_ALL && cp_json_pull_finish(&r->pull));
}

/* An empty record with this state. */
static CpRouteRecordState leave(CpRouteRecord *record, CpRouteRecordState state)
{
    static const CpRouteRecord empty = {0};
    *record = empty;
    record->state = state;
    return state;
}

CpRouteRecordState cp_route_record_parse(CpRouteRecord *record, const char *text, size_t length,
                                         const char *board, const CpRouteMemory *memory)
{
    Reader r;
    r.record = record;
    r.limit = false;
    if (length > (size_t)CP_ROUTE_RECORD_MAX_BYTES) {
        return leave(record, CP_ROUTE_RECORD_LIMIT);
    }
    const CpRouteRecordState state = read_head(&r, text, length, board);
    if (state != CP_ROUTE_RECORD_GOOD) {
        return leave(record, r.pull.limit ? CP_ROUTE_RECORD_LIMIT : state);
    }
    if (!cp_route_record_init(record, length, memory)) {
        return leave(record, CP_ROUTE_RECORD_LIMIT);
    }
    if (!read_body(&r, text, length)) {
        return leave(record, r.limit || r.pull.limit ? CP_ROUTE_RECORD_LIMIT
                                                     : CP_ROUTE_RECORD_INVALID);
    }
    record->state = CP_ROUTE_RECORD_GOOD;
    return CP_ROUTE_RECORD_GOOD;
}

/* ---- The place --------------------------------------------------------------- */

static size_t length_of(const char *text)
{
    size_t length = 0U;
    while (text[length] != '\0') {
        length++;
    }
    return length;
}

bool cp_route_record_name(const char *board, char out[CP_SHEET_FILE_CAP])
{
    const size_t tail = sizeof BOARD_END - 1U;
    const size_t length = length_of(board);
    out[0] = '\0';
    if (length <= tail || !cp_text_is(&board[length - tail], BOARD_END)
        || !cp_copy(out, CP_SHEET_FILE_CAP, board)) {
        out[0] = '\0';
        return false;
    }
    out[length - tail] = '\0';
    if (!cp_append(out, CP_SHEET_FILE_CAP, RECORD_END)) {
        out[0] = '\0';
        return false;
    }
    return true;
}

static const char *base_of(const char *name)
{
    size_t start = 0U;
    for (size_t i = 0U; name[i] != '\0'; ++i) {
        start = name[i] == '/' ? i + 1U : start;
    }
    return &name[start];
}

CpRouteRecordState cp_route_record_load(CpRouteRecord *record, const CpRouteRecordPlace *place,
                                        const CpRouteMemory *memory, char hash[CP_SHA256_CAP])
{
    char name[CP_SHEET_FILE_CAP];
    char path[CP_PATH_CAP];
    size_t length = 0U;
    CpSha256 digest;
    hash[0] = '\0';
    if (!cp_route_record_name(place->board, name) || !cp_path_join(path, place->directory, name)
        || place->capacity < 2U) {
        return leave(record, CP_ROUTE_RECORD_LIMIT);
    }
    const size_t most = place->capacity - 1U < (size_t)CP_ROUTE_RECORD_MAX_BYTES
        ? place->capacity - 1U : (size_t)CP_ROUTE_RECORD_MAX_BYTES;
    const CpReadStatus status = cp_project_read_bounded(place->directory, path, place->buffer, most,
                                                        &length);
    if (status == CP_READ_MISSING && cp_platform_entry_kind(path) == CP_ENTRY_NONE) {
        return leave(record, CP_ROUTE_RECORD_NONE);
    }
    if (status != CP_READ_OK) {
        return leave(record, status == CP_READ_LIMIT ? CP_ROUTE_RECORD_LIMIT
                                                     : CP_ROUTE_RECORD_UNREADABLE);
    }
    cp_sha256_init(&digest);
    cp_sha256_update(&digest, place->buffer, length);
    cp_sha256_final(&digest, hash);
    return cp_route_record_parse(record, place->buffer, length, base_of(place->board), memory);
}

bool cp_route_record_can_replace(CpRouteRecordState state)
{
    return (bool)(state == CP_ROUTE_RECORD_GOOD || state == CP_ROUTE_RECORD_NONE);
}

const char *cp_route_record_reason(CpRouteRecordState state)
{
    static const char *const reasons[] = {
        "record_not_read", "", "no_record", "record_unreadable", "record_other_schema",
        "record_other_router", "record_other_board", "record_invalid", "record_too_large"
    };
    const size_t at = (size_t)state;
    return at < sizeof reasons / sizeof reasons[0] ? reasons[at] : reasons[0];
}

/* ---- Write -------------------------------------------------------------------- */

static void write_number(CpJsonWriter *w, const char *key, int32_t value)
{
    char data[NUMBER_CAP];
    CpText text;
    const int64_t wide = value;
    cp_text_init(&text, data, sizeof data);
    cp_text_add(&text, value < 0 ? "-" : "");
    cp_text_uint(&text, (unsigned long long)(value < 0 ? -wide : wide));
    cp_json_write_checked(w, key, data, text.len);
}

static void write_point(CpJsonWriter *w, const char *key, CpBoardPoint point)
{
    cp_json_write_array(w, key);
    write_number(w, NULL, point.x);
    write_number(w, NULL, point.y);
    cp_json_write_end(w);
}

static void write_names(CpJsonWriter *w, const char *key, const char *const *names, uint32_t count)
{
    cp_json_write_array(w, key);
    for (uint32_t i = 0U; i < count; ++i) {
        cp_json_write_text(w, NULL, names[i]);
    }
    cp_json_write_end(w);
}

static void write_objects(CpJsonWriter *w, const CpRouteRecord *record,
                          const CpRouteRecordRoute *route, bool vias)
{
    cp_json_write_array(w, vias ? "vias" : "tracks");
    for (uint32_t i = 0U; i < route->object_count; ++i) {
        const CpRouteRecordObject *object = &record->objects[route->first_object + i];
        if ((object->drill > 0) != vias) {
            continue;
        }
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "uuid", object->uuid);
        if (vias) {
            write_point(w, "at", object->points[0]);
            write_number(w, "size", object->size);
            write_number(w, "drill", object->drill);
        } else {
            cp_json_write_text(w, "layer", object->layer);
            write_point(w, "from", object->points[0]);
            write_point(w, "to", object->points[1]);
            write_number(w, "width", object->size);
        }
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_route(CpJsonWriter *w, const CpRouteRecord *record,
                        const CpRouteRecordRoute *route)
{
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "net", route->net);
    cp_json_write_object(w, "request");
    write_names(w, "pads", &record->names[route->first_pad], route->pad_count);
    write_number(w, "width", route->width);
    write_number(w, "min_width", route->min_width);
    write_names(w, "layers", &record->names[route->first_layer], route->layer_count);
    cp_json_write_bool(w, "no_vias", route->no_vias);
    cp_json_write_bool(w, "via_in_pad", route->via_in_pad);
    cp_json_write_end(w);
    write_objects(w, record, route, false);
    write_objects(w, record, route, true);
    cp_json_write_end(w);
}

bool cp_route_record_write(const CpRouteRecord *record, CpSink *sink)
{
    CpJsonWriter w;
    cp_json_write_init_sink(&w, sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", CP_ROUTE_RECORD_SCHEMA);
    cp_json_write_text(&w, "router", CP_ROUTE_RECORD_ROUTER);
    cp_json_write_text(&w, "board", record->board);
    cp_json_write_array(&w, "routes");
    for (uint32_t i = 0U; i < record->route_count; ++i) {
        write_route(&w, record, &record->routes[i]);
    }
    cp_json_write_end(&w);
    cp_json_write_end(&w);
    return (bool)(cp_json_write_finish(&w) && !sink->failed && !cp_sink_overflowed(sink));
}
