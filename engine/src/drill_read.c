#include "drill_read.h"
#include "gerber_macro.h"

typedef struct {
    uint32_t number;
    int32_t diameter;
    bool via;
} Tool;

typedef struct {
    const char *text;
    size_t len;
    size_t line;
    CpDrillList *list;
    CpGerberError *error;
    Tool tools[CP_DRILL_MAX_TOOLS];
    size_t tool_count;
    const Tool *tool;
    CpDrillSpan span;
    bool has_span;
    bool has_unit;
    bool inches;
    bool header;
    bool body;
    bool ended;
    bool via;
    CpGerberPoint at;
} Reader;

static bool fail(Reader *r, CpGerberStatus status, const char *message)
{
    r->error->status = status;
    r->error->line = r->line;
    r->error->message = message;
    return false;
}

static bool bad(Reader *r, const char *message)
{
    return fail(r, CP_GERBER_MALFORMED, message);
}

/* Skip the prefix. Return false and keep *pos when the text is different. */
static bool take(const char *text, size_t len, size_t *pos, const char *prefix)
{
    size_t at = *pos;
    for (size_t i = 0U; prefix[i] != '\0'; ++i) {
        if (at >= len || text[at] != prefix[i]) {
            return false;
        }
        at++;
    }
    *pos = at;
    return true;
}

static bool is_line(const char *text, size_t len, const char *expected)
{
    size_t pos = 0U;
    return (bool)(take(text, len, &pos, expected) && pos == len);
}

static bool digit(char c)
{
    return (bool)(c >= '0' && c <= '9');
}

static bool small_number(const char *text, size_t len, size_t *pos, uint32_t *value)
{
    size_t start = *pos;
    uint32_t result = 0U;
    while (*pos < len && digit(text[*pos])) {
        if (result > 99999U) {
            return false;
        }
        result = result * 10U + (uint32_t)(text[*pos] - '0');
        (*pos)++;
    }
    *value = result;
    return (bool)(*pos > start);
}

bool cp_drill_span(const char *function, CpDrillSpan *span)
{
    size_t len = 0U;
    size_t pos = 0U;
    uint32_t from = 0U;
    uint32_t to = 0U;
    while (len < (size_t)CP_GERBER_FUNCTION_CAP && function[len] != '\0') {
        len++;
    }
    span->plated = take(function, len, &pos, "Plated,");
    if (!span->plated && !take(function, len, &pos, "NonPlated,")) {
        return false;
    }
    bool ok = (bool)(small_number(function, len, &pos, &from)
        && take(function, len, &pos, ",") && small_number(function, len, &pos, &to)
        && from >= 1U && from < to && to <= 64U);
    span->from = ok ? (uint16_t)from : 0U;
    span->to = ok ? (uint16_t)to : 0U;
    return ok;
}

/* KiCad writes the X2 attributes as comments. */
static bool comment(Reader *r, const char *text, size_t len)
{
    size_t pos = 0U;
    if (take(text, len, &pos, "; #@! TF.FileFunction,")) {
        char function[CP_GERBER_FUNCTION_CAP];
        size_t used = 0U;
        while (pos < len && used + 1U < sizeof function) {
            function[used] = text[pos];
            used++;
            pos++;
        }
        function[used] = '\0';
        r->has_span = cp_drill_span(function, &r->span);
        return r->has_span ? true : bad(r, "The file function of the drill file is not valid.");
    }
    if (take(text, len, &pos, "; #@! TA.AperFunction,")) {
        r->via = false;
        for (size_t i = pos; i < len; ++i) {
            size_t at = i;
            r->via = (bool)(r->via || take(text, len, &at, "ViaDrill"));
        }
    }
    return true;
}

/* Read a decimal coordinate or diameter at *pos. A number without a decimal
 * point has no clear scale. */
static bool length_at(Reader *r, const char *text, size_t len, size_t *pos,
                      int32_t *nm)
{
    size_t start = *pos;
    bool point = false;
    int64_t value = 0;
    while (*pos < len && (digit(text[*pos]) || text[*pos] == '.' || text[*pos] == '-'
                          || text[*pos] == '+')) {
        point = (bool)(point || text[*pos] == '.');
        (*pos)++;
    }
    if (!point) {
        return fail(r, CP_GERBER_UNSUPPORTED,
            "A drill coordinate has no decimal point. Export the drill file with decimal coordinates.");
    }
    return cp_gerber_decimal(text + start, *pos - start, &value)
        && cp_gerber_to_nm((double)value, r->inches, nm)
        ? true : bad(r, "A drill coordinate is not valid.");
}

static bool define_tool(Reader *r, const char *text, size_t len)
{
    size_t pos = 1U;
    Tool tool = {0U, 0, r->via};
    if (!small_number(text, len, &pos, &tool.number) || !take(text, len, &pos, "C")
        || !r->has_unit) {
        return bad(r, "A drill tool is not valid.");
    }
    if (!length_at(r, text, len, &pos, &tool.diameter)) {
        return false;
    }
    if (tool.diameter <= 0 || pos != len) {
        return bad(r, "A drill tool has no valid diameter.");
    }
    if (r->tool_count >= (size_t)CP_DRILL_MAX_TOOLS) {
        return fail(r, CP_GERBER_LIMIT, "The drill file has too many tools.");
    }
    r->tools[r->tool_count] = tool;
    r->tool_count++;
    r->via = false;
    return true;
}

static bool select_tool(Reader *r, const char *text, size_t len)
{
    size_t pos = 1U;
    uint32_t number = 0U;
    if (!small_number(text, len, &pos, &number) || pos != len) {
        return bad(r, "A drill tool selection is not valid.");
    }
    r->tool = NULL;
    for (size_t i = 0U; i < r->tool_count; ++i) {
        if (r->tools[i].number == number) {
            r->tool = &r->tools[i];
        }
    }
    return r->tool != NULL || number == 0U ? true
        : bad(r, "The drill file selects a tool that it does not define.");
}

static bool point_at(Reader *r, const char *text, size_t len, size_t *pos)
{
    bool moved = false;
    if (take(text, len, pos, "X")) {
        moved = true;
        if (!length_at(r, text, len, pos, &r->at.x)) {
            return false;
        }
    }
    if (take(text, len, pos, "Y")) {
        moved = true;
        if (!length_at(r, text, len, pos, &r->at.y)) {
            return false;
        }
    }
    return moved ? true : bad(r, "A drill position is not valid.");
}

static bool add_hole(Reader *r, const char *text, size_t len)
{
    size_t pos = 0U;
    CpDrillHole hole;
    if (r->tool == NULL || !r->has_span) {
        return bad(r, "A hole comes before its tool or the file function.");
    }
    if (!point_at(r, text, len, &pos)) {
        return false;
    }
    hole.a = r->at;
    if (take(text, len, &pos, "G85") && !point_at(r, text, len, &pos)) {
        return false;
    }
    if (pos != len) {
        return fail(r, CP_GERBER_UNSUPPORTED, "A drill command is not supported.");
    }
    if (r->list->count >= (size_t)CP_DRILL_MAX_HOLES) {
        return fail(r, CP_GERBER_LIMIT, "The package has too many holes.");
    }
    hole.b = r->at;
    hole.diameter = r->tool->diameter;
    hole.file = 0U;
    hole.from = r->span.from;
    hole.to = r->span.to;
    hole.plated = r->span.plated;
    hole.via = (bool)(r->tool->via && r->span.plated);
    r->list->holes[r->list->count] = hole;
    r->list->count++;
    return true;
}

static bool set_unit(Reader *r, bool inches)
{
    r->has_unit = true;
    r->inches = inches;
    return true;
}

static bool command(Reader *r, const char *text, size_t len)
{
    size_t pos = 0U;
    if (text[0] == ';') {
        return comment(r, text, len);
    }
    if (is_line(text, len, "M48")) {
        r->header = true;
        return true;
    }
    if (is_line(text, len, "%") || is_line(text, len, "M95")) {
        r->body = true;
        return true;
    }
    if (is_line(text, len, "M30") || is_line(text, len, "M00")) {
        r->ended = true;
        return true;
    }
    if (take(text, len, &pos, "METRIC") || is_line(text, len, "M71")) {
        return set_unit(r, false);
    }
    if (take(text, len, &pos, "INCH") || is_line(text, len, "M72")) {
        return set_unit(r, true);
    }
    if (is_line(text, len, "FMAT,2") || is_line(text, len, "G90")
        || is_line(text, len, "G05")) {
        return true;
    }
    if (text[0] == 'T') {
        return r->body ? select_tool(r, text, len) : define_tool(r, text, len);
    }
    if (r->body && (text[0] == 'X' || text[0] == 'Y')) {
        return add_hole(r, text, len);
    }
    return fail(r, CP_GERBER_UNSUPPORTED, "A drill command is not supported.");
}

static void start_reader(Reader *r)
{
    r->line = 0U;
    r->tool_count = 0U;
    r->tool = NULL;
    r->span.plated = false;
    r->span.from = 0U;
    r->span.to = 0U;
    r->has_span = false;
    r->has_unit = false;
    r->inches = false;
    r->header = false;
    r->body = false;
    r->ended = false;
    r->via = false;
    r->at.x = 0;
    r->at.y = 0;
    r->error->status = CP_GERBER_OK;
    r->error->line = 0U;
    r->error->message = "";
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool cp_drill_read(const char *text, size_t len, uint32_t tag, CpDrillList *list,
                   CpGerberError *error)
{
    Reader r;
    size_t start = 0U;
    size_t first = list->count;
    r.text = text;
    r.len = len;
    r.list = list;
    r.error = error;
    start_reader(&r);
    for (size_t i = 0U; i <= len; ++i) {
        if (i < len && text[i] != '\n') {
            continue;
        }
        size_t end = i > start && text[i - 1U] == '\r' ? i - 1U : i;
        r.line++;
        if (end > start && r.ended) {
            return bad(&r, "The drill file has data after its end code.");
        }
        if (end > start && !command(&r, text + start, end - start)) {
            return false;
        }
        start = i + 1U;
    }
    for (size_t i = first; i < list->count; ++i) {
        list->holes[i].file = tag;
    }
    if (!r.header || !r.ended) {
        return bad(&r, "The drill file has no start or no end code. It can be cut short.");
    }
    return true;
}
