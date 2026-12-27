#include "ses_read.h"
#include "text.h"

typedef enum {
    TOKEN_END = 0,
    TOKEN_OPEN = 1,
    TOKEN_CLOSE = 2,
    TOKEN_WORD = 3,
    TOKEN_BAD = 4
} TokenKind;

enum {
    FRACTION_DIGITS = 2,
    MAX_WORD = 1024
};

/* start and len are the characters of a word without its quotes. */
typedef struct {
    const char *text;
    size_t len;
    size_t pos;
    uint32_t line;
    TokenKind kind;
    size_t start;
    size_t word;
    bool failed;
    const CpDsnJob *job;
    CpRouterSession *session;
    CpError *error;
} Reader;

/* The first problem is the result. */
static bool refuse(Reader *reader, const char *reason, const char *message)
{
    if (!reader->failed) {
        reader->failed = true;
        reader->session->line = reader->line;
        cp_error_set(reader->error, CP_STATUS_TOOL, "router_session", reason, message,
            "The board is unchanged. Route again, or report the session file with the design file.");
    }
    return false;
}

static bool bad_syntax(Reader *reader)
{
    return refuse(reader, "session_syntax",
        "The router session is incomplete, or it has an item that Copperline does not know.");
}

static bool is_space(char c)
{
    return (bool)(c == ' ' || c == '\t' || c == '\r' || c == '\n');
}

static void read_quoted(Reader *reader)
{
    reader->pos++;
    reader->start = reader->pos;
    while (reader->pos < reader->len && reader->text[reader->pos] != '"'
           && reader->text[reader->pos] != '\n') {
        reader->pos++;
    }
    reader->word = reader->pos - reader->start;
    if (reader->pos >= reader->len || reader->text[reader->pos] != '"') {
        reader->kind = TOKEN_BAD;
        return;
    }
    reader->pos++;
    reader->kind = TOKEN_WORD;
}

static void read_word(Reader *reader)
{
    reader->start = reader->pos;
    while (reader->pos < reader->len && !is_space(reader->text[reader->pos])
           && reader->text[reader->pos] != '(' && reader->text[reader->pos] != ')'
           && reader->text[reader->pos] != '"') {
        reader->pos++;
    }
    reader->word = reader->pos - reader->start;
    reader->kind = TOKEN_WORD;
}

static TokenKind next(Reader *reader)
{
    while (reader->pos < reader->len && is_space(reader->text[reader->pos])) {
        reader->line += reader->text[reader->pos] == '\n' ? 1U : 0U;
        reader->pos++;
    }
    reader->word = 0U;
    reader->start = reader->pos;
    if (reader->pos >= reader->len) {
        reader->kind = TOKEN_END;
        return reader->kind;
    }
    char c = reader->text[reader->pos];
    if (c == '(' || c == ')') {
        reader->pos++;
        reader->kind = c == '(' ? TOKEN_OPEN : TOKEN_CLOSE;
        return reader->kind;
    }
    if (c == '"') {
        read_quoted(reader);
    } else {
        read_word(reader);
    }
    if (reader->word > (size_t)MAX_WORD) {
        reader->kind = TOKEN_BAD;
    }
    return reader->kind;
}

static bool word_is(const Reader *reader, const char *expected)
{
    size_t i = 0U;
    if (reader->kind != TOKEN_WORD) {
        return false;
    }
    while (i < reader->word && expected[i] != '\0'
           && reader->text[reader->start + i] == expected[i]) {
        i++;
    }
    return (bool)(i == reader->word && expected[i] == '\0');
}

static bool expect(Reader *reader, TokenKind kind)
{
    return next(reader) == kind ? true : bad_syntax(reader);
}

static bool expect_word(Reader *reader, const char *word)
{
    (void)next(reader);
    return word_is(reader, word) ? true : bad_syntax(reader);
}

/* Read the start of the next list. Return false at the end of this list and
 * after an error. The word after the parenthesis is the current token. */
static bool next_list(Reader *reader)
{
    if (reader->failed || next(reader) == TOKEN_CLOSE) {
        return false;
    }
    if (reader->kind != TOKEN_OPEN || next(reader) != TOKEN_WORD) {
        return bad_syntax(reader);
    }
    return true;
}

/* Skip the rest of a list that has no effect on the board. */
static bool skip_list(Reader *reader)
{
    size_t depth = 1U;
    while (depth > 0U) {
        TokenKind kind = next(reader);
        if (kind == TOKEN_END || kind == TOKEN_BAD) {
            return bad_syntax(reader);
        }
        if (kind == TOKEN_OPEN) {
            depth++;
        } else if (kind == TOKEN_CLOSE) {
            depth--;
        }
    }
    return true;
}

/* Read a name of cp_dsn_write: a letter and an index without leading zeros. */
static bool read_index(const Reader *reader, char prefix, uint32_t count, // NOLINT(bugprone-easily-swappable-parameters)
                       uint32_t *index)
{
    const char *word = reader->text + reader->start;
    uint32_t value = 0U;
    if (reader->kind != TOKEN_WORD || reader->word < 2U || reader->word > 8U
        || word[0] != prefix || (word[1] == '0' && reader->word > 2U)) {
        return false;
    }
    for (size_t i = 1U; i < reader->word; ++i) {
        if (word[i] < '0' || word[i] > '9') {
            return false;
        }
        value = value * 10U + (uint32_t)(word[i] - '0');
    }
    *index = value;
    return (bool)(value < count);
}

/* Read a number of router steps and round it to whole nanometres. */
static bool read_steps(Reader *reader, int32_t *nm)
{
    if (next(reader) != TOKEN_WORD) {
        return bad_syntax(reader);
    }
    const char *word = reader->text + reader->start;
    size_t at = word[0] == '-' ? 1U : 0U;
    int64_t value = 0;
    size_t digits = 0U;
    for (; at < reader->word && word[at] >= '0' && word[at] <= '9'; ++at) {
        if (value > (int64_t)CP_DSN_MAX_NM) {
            return bad_syntax(reader);
        }
        value = value * 10 + (int64_t)(word[at] - '0');
        digits++;
    }
    bool point = (bool)(at < reader->word && word[at] == '.');
    at += point ? 1U : 0U;
    size_t fraction = 0U;
    bool up = false;
    for (; point && at < reader->word && word[at] >= '0' && word[at] <= '9'; ++at) {
        if (fraction < (size_t)FRACTION_DIGITS) {
            value = value * 10 + (int64_t)(word[at] - '0');
        } else if (fraction == (size_t)FRACTION_DIGITS) {
            up = (bool)(word[at] >= '5');
        }
        fraction++;
    }
    for (size_t i = fraction; i < (size_t)FRACTION_DIGITS; ++i) {
        value *= 10;
    }
    value += up ? 1 : 0;
    if (digits == 0U || at != reader->word || (point && fraction == 0U)
        || value > (int64_t)CP_DSN_MAX_NM) {
        return bad_syntax(reader);
    }
    *nm = (int32_t)(word[0] == '-' ? -value : value);
    return true;
}

/* Specctra has y up, and its zero point is the origin of the job. */
static bool read_point(Reader *reader, CpBoardPoint *point)
{
    int32_t right = 0;
    int32_t up = 0;
    if (!read_steps(reader, &right) || !read_steps(reader, &up)) {
        return false;
    }
    int64_t x = (int64_t)reader->job->origin.x + (int64_t)right;
    int64_t y = (int64_t)reader->job->origin.y - (int64_t)up;
    if (x < -(int64_t)CP_DSN_MAX_NM || x > (int64_t)CP_DSN_MAX_NM
        || y < -(int64_t)CP_DSN_MAX_NM || y > (int64_t)CP_DSN_MAX_NM) {
        return bad_syntax(reader);
    }
    point->x = (int32_t)x;
    point->y = (int32_t)y;
    return true;
}

/* The current token is the word "resolution". */
static bool read_resolution(Reader *reader)
{
    if (!word_is(reader, "resolution")) {
        return bad_syntax(reader);
    }
    return (bool)(expect_word(reader, "um") && expect_word(reader, "10")
                  && expect(reader, TOKEN_CLOSE));
}

static bool bad_placement(Reader *reader)
{
    return refuse(reader, "session_placement",
        "The router session moves, adds or removes a footprint.");
}

/* (place c3 0 0 front 0): every footprint is still at the origin. */
static bool read_place(Reader *reader, uint32_t component)
{
    static const char *const place[] = {"0", "0", "front", "0"};
    uint32_t index = 0U;
    if (!word_is(reader, "place")) {
        return bad_syntax(reader);
    }
    (void)next(reader);
    if (!read_index(reader, 'c', reader->job->component_count, &index)
        || index != component || reader->session->components[index] != 0U) {
        return bad_placement(reader);
    }
    reader->session->components[index] = 1U;
    for (size_t i = 0U; i < sizeof place / sizeof place[0]; ++i) {
        (void)next(reader);
        if (!word_is(reader, place[i])) {
            return bad_placement(reader);
        }
    }
    return expect(reader, TOKEN_CLOSE);
}

static bool read_component(Reader *reader)
{
    uint32_t index = 0U;
    if (!word_is(reader, "component")) {
        return bad_syntax(reader);
    }
    (void)next(reader);
    if (!read_index(reader, 'i', reader->job->component_count, &index)) {
        return bad_placement(reader);
    }
    return (bool)(next_list(reader) && read_place(reader, index)
                  && expect(reader, TOKEN_CLOSE));
}

static bool read_placement(Reader *reader)
{
    if (!next_list(reader) || !read_resolution(reader)) {
        return bad_syntax(reader);
    }
    while (next_list(reader)) {
        if (!read_component(reader)) {
            return bad_syntax(reader);
        }
    }
    for (uint32_t i = 0U; !reader->failed && i < reader->job->component_count; ++i) {
        if (reader->session->components[i] == 0U) {
            return bad_placement(reader);
        }
    }
    return (bool)!reader->failed;
}

static bool read_swaps(Reader *reader)
{
    if (next(reader) == TOKEN_CLOSE) {
        return true;
    }
    return refuse(reader, "session_pins",
        "The router session swaps pins. That changes the net of a pad.");
}

/* Read "(type protect)" or "(type fix)" if it is there, and the end of the
 * track or via. */
static bool read_type(Reader *reader, bool *fixed)
{
    *fixed = false;
    if (!next_list(reader)) {
        return (bool)!reader->failed;
    }
    if (!word_is(reader, "type") || next(reader) != TOKEN_WORD
        || (!word_is(reader, "protect") && !word_is(reader, "fix"))) {
        return bad_syntax(reader);
    }
    *fixed = true;
    return (bool)(expect(reader, TOKEN_CLOSE) && expect(reader, TOKEN_CLOSE));
}

static bool too_large(Reader *reader)
{
    return refuse(reader, "session_limit",
        "The router session has more tracks or vias than the documented limit.");
}

/* A track without a length has no effect, but a wrong one is still an error:
 * all other values were read before. */
static bool add_wire(Reader *reader, const CpSesWire *wire)
{
    CpRouterSession *session = reader->session;
    if (session->wire_count >= session->wire_capacity) {
        return too_large(reader);
    }
    session->wires[session->wire_count] = *wire;
    session->wire_count++;
    return true;
}

static bool is_number(const Reader *reader)
{
    char c = '\0';
    if (reader->word > 0U) {
        c = reader->text[reader->start];
    }
    return (bool)(reader->kind == TOKEN_WORD && (c == '-' || (c >= '0' && c <= '9')));
}

/* (path l0 2500 x y x y ...) */
static bool read_path(Reader *reader, CpSesWire *wire)
{
    uint32_t layer = 0U;
    size_t points = 1U;
    (void)next(reader);
    if (!read_index(reader, 'l', reader->job->layer_count, &layer)) {
        return refuse(reader, "session_layer",
            "The router session has a track on a layer that the board does not have.");
    }
    wire->layer = (CpBoardLayer)layer;
    if (!read_steps(reader, &wire->width) || !read_point(reader, &wire->ends[0])) {
        return false;
    }
    if (wire->width <= 0) {
        return bad_syntax(reader);
    }
    while (!reader->failed) {
        size_t before = reader->pos;
        uint32_t line = reader->line;
        if (next(reader) == TOKEN_CLOSE) {
            return points >= 2U ? true : bad_syntax(reader);
        }
        if (!is_number(reader)) {
            return bad_syntax(reader);
        }
        wire->line = reader->line;
        reader->pos = before;
        reader->line = line;
        if (!read_point(reader, &wire->ends[1]) || !add_wire(reader, wire)) {
            return false;
        }
        wire->ends[0] = wire->ends[1];
        points++;
    }
    return false;
}

static bool read_wire(Reader *reader, uint32_t net)
{
    CpSesWire wire = {{{0, 0}, {0, 0}}, net, 0, reader->line, 0U, false, false, false};
    uint32_t first = reader->session->wire_count;
    bool fixed = false;
    if (!next_list(reader)) {
        return bad_syntax(reader);
    }
    if (word_is(reader, "polygon")) {
        return refuse(reader, "session_area",
            "The router session adds a copper area. Only tracks and vias are possible.");
    }
    if (!word_is(reader, "path")) {
        return bad_syntax(reader);
    }
    if (!read_path(reader, &wire) || !read_type(reader, &fixed)) {
        return false;
    }
    for (uint32_t i = first; i < reader->session->wire_count; ++i) {
        reader->session->wires[i].fixed = fixed;
    }
    return true;
}

static bool read_via(Reader *reader, uint32_t net)
{
    CpRouterSession *session = reader->session;
    CpSesVia via = {{0, 0}, net, 0U, reader->line, false, false, false};
    (void)next(reader);
    if (!read_index(reader, 'v', reader->job->via_type_count, &via.type)) {
        return refuse(reader, "session_via",
            "The router session has a via that the design file does not define.");
    }
    if (!read_point(reader, &via.position) || !read_type(reader, &via.fixed)) {
        return false;
    }
    if (session->via_count >= session->via_capacity) {
        return too_large(reader);
    }
    session->vias[session->via_count] = via;
    session->via_count++;
    return true;
}

static bool read_net(Reader *reader)
{
    uint32_t net = 0U;
    if (!word_is(reader, "net")) {
        return bad_syntax(reader);
    }
    (void)next(reader);
    if (!read_index(reader, 'n', reader->job->net_count, &net)) {
        return refuse(reader, "session_net",
            "The router session has a net that the board does not have.");
    }
    reader->session->net = net;
    while (next_list(reader)) {
        bool ok = word_is(reader, "wire") ? read_wire(reader, net)
            : (bool)(word_is(reader, "via") && read_via(reader, net));
        if (!ok) {
            return bad_syntax(reader);
        }
    }
    if (!reader->failed) {
        reader->session->net = CP_BOARD_NONE;
    }
    return (bool)!reader->failed;
}

static bool read_network(Reader *reader)
{
    while (next_list(reader)) {
        if (!read_net(reader)) {
            return bad_syntax(reader);
        }
    }
    return true;
}

static bool read_routes(Reader *reader)
{
    uint32_t networks = 0U;
    if (!next_list(reader) || !read_resolution(reader)) {
        return bad_syntax(reader);
    }
    while (next_list(reader)) {
        bool ok = false;
        if (word_is(reader, "network_out")) {
            networks++;
            ok = read_network(reader);
        } else if (word_is(reader, "parser") || word_is(reader, "library_out")) {
            ok = skip_list(reader);
        }
        if (!ok) {
            return bad_syntax(reader);
        }
    }
    return networks == 1U && !reader->failed ? true : bad_syntax(reader);
}

static bool read_design(Reader *reader)
{
    (void)next(reader);
    if (!word_is(reader, "copperline")) {
        return refuse(reader, "session_design",
            "The router session is for a different design file.");
    }
    return expect(reader, TOKEN_CLOSE);
}

/* Read the four parts of a session. Each one can occur only one time. */
static bool read_parts(Reader *reader)
{
    bool design = false;
    bool placement = false;
    bool swaps = false;
    bool routes = false;
    while (next_list(reader)) {
        bool ok = false;
        if (word_is(reader, "base_design") && !design) {
            design = true;
            ok = read_design(reader);
        } else if (word_is(reader, "placement") && !placement) {
            placement = true;
            ok = read_placement(reader);
        } else if (word_is(reader, "was_is") && !swaps) {
            swaps = true;
            ok = read_swaps(reader);
        } else if (word_is(reader, "routes") && !routes) {
            routes = true;
            ok = read_routes(reader);
        }
        if (!ok) {
            return bad_syntax(reader);
        }
    }
    return design && placement && routes && !reader->failed ? true
                                                            : bad_syntax(reader);
}

bool cp_ses_read(const char *text, size_t len, const CpDsnJob *job,
                 CpRouterSession *session, CpError *error)
{
    Reader reader = {text, len, 0U, 1U, TOKEN_END, 0U, 0U, false, job, session, error};
    session->wire_count = 0U;
    session->via_count = 0U;
    session->line = 0U;
    session->net = CP_BOARD_NONE;
    if (session->component_capacity < job->component_count) {
        return too_large(&reader);
    }
    for (uint32_t i = 0U; i < job->component_count; ++i) {
        session->components[i] = 0U;
    }
    if (!expect(&reader, TOKEN_OPEN) || !expect_word(&reader, "session")
        || !expect(&reader, TOKEN_WORD) || !read_parts(&reader)
        || !expect(&reader, TOKEN_END)) {
        return false;
    }
    session->line = 0U;
    return true;
}
