#include "fab_netlist.h"

/* Columns of a record, from 0. */
enum {
    NET_START = 3,
    NET_END = 17,
    PART_START = 20,
    PART_END = 26,
    PIN_START = 27,
    PIN_END = 31,
    MIDDLE = 31,
    DRILL_MARK = 32,
    DRILL_START = 33,
    DRILL_END = 37,
    PLATING = 37,
    ACCESS_START = 38,
    X_START = 41,
    Y_START = 49,
    COORDINATE_BYTES = 8,
    RECORD_BYTES = Y_START + COORDINATE_BYTES,
    /* "L01L02", the layers of a blind or buried via. */
    SPAN_START = 74,
    SPAN_BYTES = 6,
    LINE_CAP = 1024
};

typedef struct {
    const char *text;
    size_t len;
} Line;

typedef struct {
    CpGerberStore *store;
    CpFabNetlist *netlist;
    CpGerberError *error;
    size_t line;
    bool units;
    bool ended;
} Reader;

static bool fail(Reader *r, CpGerberStatus status, const char *message)
{
    r->error->status = status;
    r->error->line = r->line;
    r->error->message = message;
    return false;
}

static bool starts(const Line *line, const char *prefix)
{
    size_t i = 0U;
    while (prefix[i] != '\0') {
        if (i >= line->len || line->text[i] != prefix[i]) {
            return false;
        }
        i++;
    }
    return true;
}

/* The name of a field without the spaces around it. */
static uint32_t field_name(const Reader *r, const Line *line, size_t start, size_t end) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t first = start;
    size_t last = end < line->len ? end : line->len;
    while (first < last && line->text[first] == ' ') {
        first++;
    }
    while (last > first && line->text[last - 1U] == ' ') {
        last--;
    }
    return first < last ? cp_gerber_name(r->store, &line->text[first], last - first) : 0U;
}

/* "P  NNAMEM0000 Net-(U1-EXT_RST#)" */
static bool read_alias(Reader *r, const Line *line)
{
    static const char prefix[] = "P  NNAME";
    CpFabNetlist *netlist = r->netlist;
    size_t start = sizeof prefix - 1U;
    size_t end = start;
    while (end < line->len && line->text[end] != ' ') {
        end++;
    }
    CpFabAlias alias = {field_name(r, line, start, end),
                        field_name(r, line, end, line->len)};
    if (alias.name == 0U || alias.net == 0U) {
        return fail(r, CP_GERBER_MALFORMED, "The alias of a net name is not complete.");
    }
    if (netlist->alias_count >= (size_t)CP_FAB_MAX_ALIASES) {
        return fail(r, CP_GERBER_LIMIT, "The netlist has too many aliases of net names.");
    }
    /* Keep the aliases sorted. They come almost in this order. */
    size_t at = netlist->alias_count;
    while (at > 0U && netlist->aliases[at - 1U].name > alias.name) {
        netlist->aliases[at] = netlist->aliases[at - 1U];
        at--;
    }
    if (at > 0U && netlist->aliases[at - 1U].name == alias.name) {
        return fail(r, CP_GERBER_MALFORMED, "Two aliases of net names are equal.");
    }
    netlist->aliases[at] = alias;
    netlist->alias_count++;
    return true;
}

static uint32_t real_net(const CpFabNetlist *netlist, uint32_t name)
{
    size_t low = 0U;
    size_t high = netlist->alias_count;
    while (low < high) {
        size_t middle = low + ((high - low) / 2U);
        if (netlist->aliases[middle].name < name) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    bool found = (bool)(low < netlist->alias_count && netlist->aliases[low].name == name);
    return found ? netlist->aliases[low].net : name;
}

static bool digits(const Line *line, size_t start, size_t end, int32_t *value) // NOLINT(bugprone-easily-swappable-parameters)
{
    int32_t result = 0;
    for (size_t i = start; i < end; ++i) {
        char c = line->text[i];
        if (c < '0' || c > '9') {
            return false;
        }
        result = (result * 10) + (c - '0');
    }
    *value = result;
    return true;
}

/* "X+060884": 0.0001 inch. */
static bool coordinate(const Line *line, size_t start, char axis, int32_t *nm)
{
    int32_t steps = 0;
    char sign = line->text[start + 1U];
    if (line->text[start] != axis || (sign != '+' && sign != '-')
        || !digits(line, start + 2U, start + (size_t)COORDINATE_BYTES, &steps)
        || steps > (int32_t)CP_GERBER_MAX_NM / (int32_t)CP_FAB_NETLIST_STEP_NM) {
        return false;
    }
    *nm = (sign == '-' ? -steps : steps) * (int32_t)CP_FAB_NETLIST_STEP_NM;
    return true;
}

static bool read_hole(const Line *line, CpFabPoint *point)
{
    int32_t steps = 0;
    char plating = line->text[PLATING];
    if (line->text[DRILL_MARK] == ' ') {
        return true;
    }
    if (line->text[DRILL_MARK] != 'D' || (plating != 'P' && plating != 'U')
        || !digits(line, DRILL_START, DRILL_END, &steps)) {
        return false;
    }
    point->drill = steps * (int32_t)CP_FAB_NETLIST_STEP_NM;
    point->plated = (bool)(plating == 'P');
    return true;
}

/* KiCad writes the first and the last layer of a blind or buried via. */
static bool read_span(const Line *line, CpFabPoint *point)
{
    int32_t from = 0;
    int32_t to = 0;
    if (line->len < (size_t)SPAN_START + (size_t)SPAN_BYTES || line->text[SPAN_START] != 'L'
        || line->text[SPAN_START + 3] != 'L'
        || !digits(line, (size_t)SPAN_START + 1U, (size_t)SPAN_START + 3U, &from)
        || !digits(line, (size_t)SPAN_START + 4U, (size_t)SPAN_START + 6U, &to)) {
        return false;
    }
    point->from = (uint16_t)from;
    point->to = (uint16_t)to;
    return (bool)(from > 0 && from < to);
}

static bool read_record(Reader *r, const Line *line)
{
    CpFabNetlist *netlist = r->netlist;
    CpFabPoint point = {{0, 0}, 0U, 0U, 0U, 0U, 0, 0U, 0U, 0U, false, false};
    int32_t side = 0;
    /* 307 is the hole of a blind or buried via, and 027 is its other end. */
    bool end = starts(line, "027");
    if (line->len < (size_t)RECORD_BYTES
        || !coordinate(line, X_START, 'X', &point.at.x)
        || !coordinate(line, Y_START, 'Y', &point.at.y)
        || !read_hole(line, &point) || line->text[ACCESS_START] != 'A'
        || !digits(line, (size_t)ACCESS_START + 1U, X_START, &side)
        || (starts(line, "307") && !read_span(line, &point))) {
        return fail(r, CP_GERBER_MALFORMED, "A record of the netlist is not valid.");
    }
    if (netlist->count >= (size_t)CP_FAB_MAX_POINTS) {
        return fail(r, CP_GERBER_LIMIT, "The netlist has too many records.");
    }
    uint32_t net = field_name(r, line, NET_START, NET_END);
    uint32_t none = cp_gerber_name(r->store, "N/C", 3U);
    uint32_t via = cp_gerber_name(r->store, "VIA", 3U);
    point.side = (uint16_t)side;
    point.net = net == none ? 0U : net;
    point.net_name = net == none ? 0U : real_net(netlist, net);
    point.part = field_name(r, line, PART_START, PART_END);
    point.pin = field_name(r, line, PIN_START, PIN_END);
    point.via = (bool)(point.part == via && point.pin == 0U
                        && (end || line->text[MIDDLE] == 'M'));
    netlist->points[netlist->count] = point;
    netlist->count++;
    return r->store->full ? fail(r, CP_GERBER_LIMIT, "The names use too much memory.") : true;
}

static bool read_line(Reader *r, const Line *line)
{
    if (r->ended) {
        return line->len == 0U ? true
            : fail(r, CP_GERBER_MALFORMED, "The netlist has data after its end.");
    }
    if (line->len == 0U || line->text[0] == 'C') {
        return true;
    }
    if (line->text[0] == 'P') {
        if (starts(line, "P  UNITS")) {
            r->units = starts(line, "P  UNITS CUST 0");
            return r->units ? true
                : fail(r, CP_GERBER_UNSUPPORTED, "The netlist does not use CUST 0 units.");
        }
        return starts(line, "P  NNAME") ? read_alias(r, line) : true;
    }
    if (starts(line, "999")) {
        r->ended = true;
        return true;
    }
    if (starts(line, "317") || starts(line, "327") || starts(line, "367")
        || starts(line, "307") || starts(line, "027")) {
        return r->units ? read_record(r, line)
            : fail(r, CP_GERBER_MALFORMED, "The netlist has no units.");
    }
    return fail(r, CP_GERBER_UNSUPPORTED, "The netlist has a record type that is not supported.");
}

bool cp_fab_netlist_read(const char *text, size_t len, CpGerberStore *store,
                         CpFabNetlist *netlist, CpGerberError *error)
{
    Reader r = {store, netlist, error, 0U, false, false};
    size_t pos = 0U;
    netlist->count = 0U;
    netlist->alias_count = 0U;
    error->status = CP_GERBER_OK;
    error->line = 0U;
    error->message = "";
    while (pos < len) {
        size_t start = pos;
        while (pos < len && text[pos] != '\n') {
            pos++;
        }
        size_t end = (bool)(pos > start && text[pos - 1U] == '\r') ? pos - 1U : pos;
        Line line = {&text[start], end - start};
        r.line++;
        pos++;
        if (line.len > (size_t)LINE_CAP) {
            return fail(&r, CP_GERBER_MALFORMED, "A line of the netlist is too long.");
        }
        if (!read_line(&r, &line)) {
            return false;
        }
    }
    return r.ended ? true
        : fail(&r, CP_GERBER_MALFORMED, "The end of the netlist is missing.");
}
