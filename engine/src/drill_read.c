#include "drill_read.h"
#include "gerber_macro.h"

/* The Excellon files of KiCad 10.0.9, from gendrill_excellon_writer.cpp (createDrillFile,
 * writeEXCELLONHeader and writeHoleAttribute). docs/fabrication-check.md has the same
 * list. The reader refuses each other line, and each of these lines at a place where
 * KiCad does not write it. */

/* The lines that KiCad writes. */
typedef enum {
    LINE_OTHER = 0,
    /* M48 */
    LINE_START,
    /* The comments of the header, with the file function. */
    LINE_FILE_COMMENT,
    /* The comment with the kind of the holes of the next tool. */
    LINE_KIND,
    /* FMAT,2 */
    LINE_FORMAT,
    /* METRIC or INCH */
    LINE_UNIT,
    /* T1C0.400 */
    LINE_TOOL,
    /* % */
    LINE_BODY,
    /* G90 */
    LINE_ABSOLUTE,
    /* G05 */
    LINE_DRILL,
    /* T1 */
    LINE_SELECT,
    /* X1.0Y2.0, and with G85X1.0Y3.0 for a slot */
    LINE_HOLE,
    LINE_SLOT,
    /* G00X1.0Y2.0, M15, G01X1.0Y3.0 and M16 for a slot */
    LINE_ROUTE,
    LINE_DOWN,
    LINE_CUT,
    LINE_UP,
    /* M30 */
    LINE_END
} LineKind;

typedef enum {
    PHASE_REFUSED = 0,
    PHASE_START,
    PHASE_HEADER,
    PHASE_FORMAT,
    PHASE_TOOLS,
    PHASE_KIND,
    PHASE_BODY,
    PHASE_ABSOLUTE,
    PHASE_HOLES,
    PHASE_SLOT,
    PHASE_ROUTE,
    PHASE_DOWN,
    PHASE_CUT,
    PHASE_END
} Phase;

/* Each permitted line in each phase. All other pairs are refused. */
static const struct {
    Phase phase;
    LineKind line;
    Phase next;
} permitted[] = {
    {PHASE_START, LINE_START, PHASE_HEADER},
    {PHASE_HEADER, LINE_FILE_COMMENT, PHASE_HEADER},
    {PHASE_HEADER, LINE_FORMAT, PHASE_FORMAT},
    {PHASE_FORMAT, LINE_UNIT, PHASE_TOOLS},
    {PHASE_TOOLS, LINE_KIND, PHASE_KIND},
    {PHASE_KIND, LINE_TOOL, PHASE_TOOLS},
    {PHASE_TOOLS, LINE_BODY, PHASE_BODY},
    {PHASE_BODY, LINE_ABSOLUTE, PHASE_ABSOLUTE},
    {PHASE_ABSOLUTE, LINE_DRILL, PHASE_HOLES},
    {PHASE_HOLES, LINE_SELECT, PHASE_HOLES},
    {PHASE_HOLES, LINE_HOLE, PHASE_HOLES},
    {PHASE_HOLES, LINE_SLOT, PHASE_SLOT},
    {PHASE_HOLES, LINE_ROUTE, PHASE_ROUTE},
    {PHASE_ROUTE, LINE_DOWN, PHASE_DOWN},
    {PHASE_DOWN, LINE_CUT, PHASE_CUT},
    {PHASE_CUT, LINE_UP, PHASE_SLOT},
    {PHASE_SLOT, LINE_DRILL, PHASE_HOLES},
    {PHASE_HOLES, LINE_END, PHASE_END}};

/* The kinds of holes. The second member is the plating. */
static const struct {
    const char *text;
    bool plated;
    bool via;
} kinds[] = {{"Plated,PTH,ViaDrill", true, true},
             {"Plated,Buried,ViaDrill", true, true},
             {"Plated,PTH,ComponentDrill", true, false},
             {"Plated,PTH,ComponentDrill,PressFit", true, false},
             {"Plated,PTH,CastelletedDrill", true, false},
             {"NonPlated,NPTH,ComponentDrill", false, false}};

typedef struct {
    uint32_t number;
    int32_t diameter;
    bool via;
} Tool;

typedef struct {
    CpDrillList *list;
    CpGerberError *error;
    size_t line;
    Tool tools[CP_DRILL_MAX_TOOLS];
    size_t tool_count;
    const Tool *tool;
    CpDrillSpan span;
    bool has_span;
    bool inches;
    /* The kind of the holes of the next tool. */
    bool via;
    Phase phase;
    CpGerberPoint at;
    size_t selections;
} Reader;

static bool fail(Reader *r, CpGerberStatus status, const char *message)
{
    if (r->error->status == CP_GERBER_OK) {
        r->error->status = status;
        r->error->line = r->line;
        r->error->message = message;
    }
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

/* A comment of the header. KiCad writes the X2 attributes as comments. */
static bool file_comment(Reader *r, const char *text, size_t len)
{
    size_t pos = 0U;
    if (!take(text, len, &pos, "; #@! TF.FileFunction,")) {
        return true;
    }
    if (r->has_span) {
        return bad(r, "The drill file defines its function two times.");
    }
    char function[CP_GERBER_FUNCTION_CAP];
    size_t used = 0U;
    while (pos < len && used + 1U < sizeof function) {
        function[used] = text[pos];
        used++;
        pos++;
    }
    function[used] = '\0';
    r->has_span = cp_drill_span(function, &r->span);
    size_t mixed = 0U;
    if (take(function, used, &mixed, "MixedPlating")) {
        return fail(r, CP_GERBER_UNSUPPORTED,
            "The file has holes with and without plating. Export one drill file for each, with --excellon-separate-th.");
    }
    return r->has_span ? true : bad(r, "The file function of the drill file is not valid.");
}

/* The kind of the holes of the next tool. It must agree with the plating of the file. */
static bool hole_kind(Reader *r, const char *text, size_t len)
{
    size_t start = 0U;
    (void)take(text, len, &start, "; #@! TA.AperFunction,");
    if (!r->has_span) {
        return bad(r, "A hole comes before the file function. Export the drill file with its complete header.");
    }
    for (size_t i = 0U; i < sizeof kinds / sizeof kinds[0]; ++i) {
        if (is_line(text + start, len - start, kinds[i].text)) {
            r->via = kinds[i].via;
            return kinds[i].plated == r->span.plated ? true
                : bad(r, "The holes of a tool do not have the plating of the drill file.");
        }
    }
    return fail(r, CP_GERBER_UNSUPPORTED, "The drill file has a kind of holes that is not supported.");
}

/* Read a decimal coordinate or diameter at *pos. A number without a decimal
 * point has no clear scale. */
static bool length_at(Reader *r, const char *text, size_t len, size_t *pos,
                      int32_t *nm)
{
    size_t start = *pos;
    bool point = false;
    int64_t value = 0;
    while (*pos < len && (digit(text[*pos]) || text[*pos] == '.' || text[*pos] == '-')) {
        point = (bool)(point || text[*pos] == '.');
        (*pos)++;
    }
    if (!point) {
        return fail(r, CP_GERBER_UNSUPPORTED,
            "A drill coordinate has no decimal point. Export the drill file with --excellon-zeros-format decimal.");
    }
    return cp_gerber_number(text + start, *pos - start, &value)
        && cp_gerber_to_nm((double)value, r->inches, nm)
        ? true : bad(r, "A drill coordinate is not valid.");
}

static const Tool *find_tool(const Reader *r, uint32_t number)
{
    for (size_t i = 0U; i < r->tool_count; ++i) {
        if (r->tools[i].number == number) {
            return &r->tools[i];
        }
    }
    return NULL;
}

static bool define_tool(Reader *r, const char *text, size_t len)
{
    size_t pos = 1U;
    Tool tool = {0U, 0, r->via};
    if (!small_number(text, len, &pos, &tool.number) || !take(text, len, &pos, "C")) {
        return bad(r, "A drill tool is not valid.");
    }
    if (!length_at(r, text, len, &pos, &tool.diameter)) {
        return false;
    }
    if (tool.diameter <= 0 || pos != len) {
        return bad(r, "A drill tool has no valid diameter.");
    }
    if (find_tool(r, tool.number) != NULL) {
        return bad(r, "The drill file defines a tool two times.");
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
    if (r->selections >= (size_t)CP_DRILL_MAX_HOLES) {
        return fail(r, CP_GERBER_LIMIT, "The drill file selects its tools too often.");
    }
    r->selections++;
    r->tool = find_tool(r, number);
    return r->tool != NULL ? true
        : bad(r, "The drill file selects a tool that it does not define.");
}

static bool point_at(Reader *r, const char *text, size_t len, size_t *pos)
{
    if (!take(text, len, pos, "X") || !length_at(r, text, len, pos, &r->at.x)) {
        return bad(r, "A drill position is not valid.");
    }
    if (!take(text, len, pos, "Y") || !length_at(r, text, len, pos, &r->at.y)) {
        return bad(r, "A drill position is not valid.");
    }
    return true;
}

/* Add a hole or a slot that ends at the position of the reader. */
static bool keep_hole(Reader *r, CpGerberPoint start)
{
    CpDrillHole hole;
    if (r->list->count >= (size_t)CP_DRILL_MAX_HOLES) {
        return fail(r, CP_GERBER_LIMIT, "The package has too many holes.");
    }
    hole.a = start;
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

/* A hole, a slot or one end of a route. */
static bool operate(Reader *r, const char *text, size_t len, LineKind kind)
{
    size_t pos = 0U;
    CpGerberPoint start = r->at;
    bool route = (bool)(kind == LINE_ROUTE || kind == LINE_CUT);
    if (r->tool == NULL) {
        return bad(r, "A hole comes before its tool.");
    }
    if (route) {
        (void)take(text, len, &pos, kind == LINE_ROUTE ? "G00" : "G01");
    }
    if (!point_at(r, text, len, &pos)) {
        return false;
    }
    start = kind == LINE_CUT ? start : r->at;
    if (kind == LINE_SLOT && (!take(text, len, &pos, "G85") || !point_at(r, text, len, &pos))) {
        return bad(r, "A drill position is not valid.");
    }
    if (pos != len) {
        return fail(r, CP_GERBER_UNSUPPORTED, "A drill command is not supported.");
    }
    return kind == LINE_ROUTE ? true : keep_hole(r, start);
}

/* The lines with one text. */
static const struct {
    const char *text;
    LineKind line;
} exact[] = {{"M48", LINE_START},      {"FMAT,2", LINE_FORMAT},    {"METRIC", LINE_UNIT},
             {"METRIC,TZ", LINE_UNIT}, {"METRIC,LZ", LINE_UNIT},   {"INCH", LINE_UNIT},
             {"INCH,TZ", LINE_UNIT},   {"INCH,LZ", LINE_UNIT},     {"%", LINE_BODY},
             {"G90", LINE_ABSOLUTE},   {"G05", LINE_DRILL},        {"M15", LINE_DOWN},
             {"M16", LINE_UP},         {"M30", LINE_END},          {"; #@! TD", LINE_KIND}};

/* The lines that start with this text. */
static const struct {
    const char *text;
    LineKind line;
} prefixes[] = {{"; DRILL file ", LINE_FILE_COMMENT},
                {"; FORMAT={", LINE_FILE_COMMENT},
                {"; #@! TF.CreationDate,", LINE_FILE_COMMENT},
                {"; #@! TF.GenerationSoftware,", LINE_FILE_COMMENT},
                {"; #@! TF.FileFunction,", LINE_FILE_COMMENT},
                {"; #@! TA.AperFunction,", LINE_KIND},
                {"G00X", LINE_ROUTE},
                {"G01X", LINE_CUT}};

static bool contains(const char *text, size_t len, char wanted) // NOLINT(bugprone-easily-swappable-parameters)
{
    bool found = false;
    for (size_t i = 0U; i < len && !found; ++i) {
        found = (bool)(text[i] == wanted);
    }
    return found;
}

static LineKind kind_of(const char *text, size_t len)
{
    for (size_t i = 0U; i < sizeof exact / sizeof exact[0]; ++i) {
        if (is_line(text, len, exact[i].text)) {
            return exact[i].line;
        }
    }
    for (size_t i = 0U; i < sizeof prefixes / sizeof prefixes[0]; ++i) {
        size_t pos = 0U;
        if (take(text, len, &pos, prefixes[i].text)) {
            return prefixes[i].line;
        }
    }
    if (text[0] == 'T') {
        return contains(text, len, 'C') ? LINE_TOOL : LINE_SELECT;
    }
    if (text[0] == 'X') {
        return contains(text, len, 'G') ? LINE_SLOT : LINE_HOLE;
    }
    return LINE_OTHER;
}

static Phase next_phase(Phase phase, LineKind line)
{
    for (size_t i = 0U; i < sizeof permitted / sizeof permitted[0]; ++i) {
        if (permitted[i].phase == phase && permitted[i].line == line) {
            return permitted[i].next;
        }
    }
    return PHASE_REFUSED;
}

static bool command(Reader *r, const char *text, size_t len)
{
    LineKind kind = kind_of(text, len);
    Phase next = next_phase(r->phase, kind);
    if (kind == LINE_OTHER) {
        return fail(r, CP_GERBER_UNSUPPORTED, "The drill file has a line that KiCad does not write.");
    }
    if (next == PHASE_REFUSED) {
        return bad(r, "The drill file has a line at another place than a KiCad file with a complete header. Export it without --excellon-min-header.");
    }
    r->phase = next;
    switch (kind) {
    case LINE_FILE_COMMENT:
        return file_comment(r, text, len);
    case LINE_KIND:
        return hole_kind(r, text, len);
    case LINE_UNIT:
        r->inches = (bool)(text[0] == 'I');
        return true;
    case LINE_TOOL:
        return define_tool(r, text, len);
    case LINE_SELECT:
        return select_tool(r, text, len);
    case LINE_HOLE:
    case LINE_SLOT:
    case LINE_ROUTE:
    case LINE_CUT:
        return operate(r, text, len, kind);
    default:
        /* The other lines only change the phase. */
        return true;
    }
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
    r->inches = false;
    r->via = false;
    r->phase = PHASE_START;
    r->at.x = 0;
    r->at.y = 0;
    r->selections = 0U;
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
    r.list = list;
    r.error = error;
    start_reader(&r);
    for (size_t i = 0U; i <= len; ++i) {
        if (i < len && text[i] != '\n') {
            continue;
        }
        size_t end = i > start && text[i - 1U] == '\r' ? i - 1U : i;
        r.line++;
        if (end > start && r.phase == PHASE_END) {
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
    if (r.phase != PHASE_END) {
        return bad(&r, "The drill file has no end code. It can be cut short.");
    }
    return true;
}
