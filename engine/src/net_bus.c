#include "net_bus.h"
#include "text.h"

/* A bus with more members is joined with all names of its sheet. */
enum { MAX_MEMBERS = 4096, MAX_DIGITS = 9 };

/* A part of the name of a bus. */
typedef struct {
    const char *text;
    size_t length;
} Part;

/* The name of a member starts with the sheet. For a global bus, it is also a name
 * for all sheets. all is the hash that joins each name of the sheet. */
typedef struct {
    CpNetGraph *graph;
    uint32_t node;
    uint64_t starts[2];
    size_t start_count;
    uint64_t all;
    size_t left;
    bool unknown;
    bool group;
} Bus;

static uint64_t hash_sheet(const CpNetSheet *x, const char *mark) // NOLINT(bugprone-easily-swappable-parameters)
{
    uint64_t hash = CP_HASH_START;
    cp_hash_fnv1a_text(&hash, cp_snap_text(x->s, x->s->sheets[x->sheet].path));
    cp_hash_fnv1a_text(&hash, mark);
    return hash;
}

static void add_part(uint64_t *hash, Part part)
{
    cp_hash_fnv1a_update(hash, (const unsigned char *)part.text, part.length);
}

static size_t length_of(const char *text)
{
    size_t length = 0U;
    while (text[length] != '\0') {
        length++;
    }
    return length;
}

/* The place of a letter, or the length. */
static size_t place_of(Part part, char letter)
{
    size_t at = 0U;
    while (at < part.length && part.text[at] != letter) {
        at++;
    }
    return at;
}

static Part from(Part part, size_t start)
{
    const Part rest = {part.text + start, part.length - start};
    return rest;
}

static Part until(Part part, size_t end)
{
    const Part first = {part.text, end};
    return first;
}

/* One member. The name of the group and a dot are before its name. */
static void add_member(Bus *bus, Part group, Part name, Part number, Part rest) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (bus->left == 0U) {
        bus->unknown = true;
        return;
    }
    bus->left--;
    for (size_t i = 0U; i < bus->start_count; ++i) {
        uint64_t hash = bus->starts[i];
        add_part(&hash, group);
        cp_hash_fnv1a_text(&hash, group.length > 0U ? "." : "");
        add_part(&hash, name);
        add_part(&hash, number);
        add_part(&hash, rest);
        cp_graph_add_name(bus->graph, hash, bus->node, CP_GRAPH_GLOBAL);
    }
}

/* Read a number, and return the rest. unknown is set for another text. */
static Part read_number(Bus *bus, Part part, unsigned *out)
{
    size_t at = 0U;
    *out = 0U;
    while (at < part.length && at < (size_t)MAX_DIGITS
           && part.text[at] >= '0' && part.text[at] <= '9') {
        *out = *out * 10U + (unsigned)(part.text[at] - '0');
        at++;
    }
    bus->unknown = (bool)(bus->unknown || at == 0U);
    return from(part, at);
}

/* A name such as D[0..7]. */
static void add_vector(Bus *bus, Part group, Part part) // NOLINT(bugprone-easily-swappable-parameters)
{
    const size_t open = place_of(part, '[');
    unsigned first = 0U;
    unsigned last = 0U;
    Part rest = read_number(bus, from(part, open + 1U), &first);
    if (rest.length < 2U || rest.text[0] != '.' || rest.text[1] != '.') {
        bus->unknown = true;
        return;
    }
    rest = read_number(bus, from(rest, 2U), &last);
    if (bus->unknown || rest.length == 0U || rest.text[0] != ']') {
        bus->unknown = true;
        return;
    }
    rest = from(rest, 1U);
    const unsigned low = first < last ? first : last;
    const unsigned high = first < last ? last : first;
    for (unsigned i = low; i <= high && !bus->unknown; ++i) {
        char digits[MAX_DIGITS + 2];
        CpText text;
        cp_text_init(&text, digits, sizeof digits);
        cp_text_uint(&text, i);
        const Part number = {digits, length_of(digits)};
        add_member(bus, group, until(part, open), number, rest);
    }
}

/* A name such as USB{DP DM}. A member can be an alias or a vector. */
static void add_group(Bus *bus, Part part)
{
    const size_t open = place_of(part, '{');
    const Part empty = {"", 0U};
    const Part group = until(part, open);
    Part rest = from(part, open + 1U);
    const size_t close = place_of(rest, '}');
    if (close + 1U != rest.length) {
        bus->unknown = true;
        return;
    }
    bus->group = true;
    rest = until(rest, close);
    while (rest.length > 0U) {
        const Part own = until(rest, place_of(rest, ' '));
        if (place_of(own, '{') < own.length) {
            bus->unknown = true;
        } else if (own.length > 0U) {
            add_member(bus, group, own, empty, empty);
        }
        if (place_of(own, '[') < own.length) {
            add_vector(bus, group, own);
        }
        rest = from(rest, own.length < rest.length ? own.length + 1U
                                                   : own.length);
    }
}

/* KiCad has the marks ~{}, _{} and ^{} for the form of a text. */
static bool is_group(Part part)
{
    const size_t open = place_of(part, '{');
    return (bool)(open < part.length
                  && (open == 0U || (part.text[open - 1U] != '~'
                                     && part.text[open - 1U] != '_'
                                     && part.text[open - 1U] != '^'
                                     && part.text[open - 1U] != '$')));
}

/* D[0..1] is a bus, and D[0] is a net. */
static bool is_vector(Part part)
{
    for (size_t i = place_of(part, '['); i + 1U < part.length; ++i) {
        if (part.text[i] == '.' && part.text[i + 1U] == '.') {
            return true;
        }
    }
    return false;
}

static bool is_bus(const char *name)
{
    const Part part = {name, length_of(name)};
    return (bool)(is_group(part) || is_vector(part));
}

static bool has_name(const CpNetSheet *x, size_t node)
{
    const unsigned kinds = (unsigned)(CP_NET_LABELS | CP_NET_SHEET_PINS);
    return (bool)((cp_net_kind(x, node) & kinds) != 0U
                  || (cp_net_is_pin(node) && cp_net_is_used(x, node)
                      && cp_net_pin(x, node)->names_net));
}

static const char *name_of(const CpNetSheet *x, size_t node)
{
    return cp_rv_word(x->map, cp_net_is_pin(node)
        ? cp_net_pin(x, node)->net_name : x->map->items[node].name);
}

static void add_bus(CpNetGraph *graph, const CpNetSheet *x, size_t node)
{
    const char *name = name_of(x, node);
    const Part part = {name, length_of(name)};
    const Part empty = {"", 0U};
    Bus bus = {graph, cp_graph_node(graph, x, node),
               {hash_sheet(x, "\n\n"), cp_graph_global("")}, 1U,
               hash_sheet(x, "\n\n\n"), (size_t)MAX_MEMBERS, false, false};
    bus.start_count = cp_net_kind(x, node) == (unsigned)CP_NET_GLOBALS ? 2U : 1U;
    if (is_group(part)) {
        add_group(&bus, part);
    } else if (place_of(part, '{') < part.length) {
        bus.unknown = true;
    } else {
        add_vector(&bus, empty, part);
    }
    if (bus.unknown || bus.group) {
        cp_graph_add_name(graph, bus.all, bus.node,
                          bus.unknown ? CP_GRAPH_GLOBAL : CP_GRAPH_ALIAS);
    }
}

void cp_bus_add(CpNetGraph *graph, const CpNetSheet *x)
{
    bool buses = false;
    for (size_t node = cp_net_first(x); node < cp_net_limit(x);
         node = cp_net_next(x, node)) {
        if (has_name(x, node) && is_bus(name_of(x, node))) {
            add_bus(graph, x, node);
            buses = true;
        }
    }
    const uint64_t start = hash_sheet(x, "\n\n");
    const uint64_t all = hash_sheet(x, "\n\n\n");
    for (size_t node = cp_net_first(x); buses && node < cp_net_limit(x);
         node = cp_net_next(x, node)) {
        if (has_name(x, node)) {
            const uint32_t own = cp_graph_node(graph, x, node);
            uint64_t hash = start;
            cp_hash_fnv1a_text(&hash, name_of(x, node));
            cp_graph_add_name(graph, hash, own, CP_GRAPH_LOCAL);
            cp_graph_add_name(graph, all, own, CP_GRAPH_LOCAL);
        }
    }
}
