/* The overview layout: the plan members, the order of the blocks, the paths,
 * the indexes and the limits. The expected values for the motor example are
 * written by hand. The working directory is the repository root. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "schem_harness.h"
#include "../src/schem_layout_parts.h"
#include "../src/schem_overview.h"
#include "../src/text.h"

enum {
    MAX_BLOCKS = 128, MAX_SIMPLE = 12, MAX_PARTS = 24, GATE_PINS = 8, MAX_LINES = 4000,
    LINE_CAP = 200, RANDOM_DESIGNS = 120, NO_NET = -1, MAX_TOP = 48,
    ROOT = MAX_BLOCKS
};

typedef struct {
    int failures;
    int checks;
} TestState;

/* A generated design. Each block has gates, or one resistor. A gate has inputs
 * at the pins 1 to 3, outputs at 5 to 7 and supplies at 4 and 8. The overview
 * itself has top gates, with their nets in top_nets. The first block has a
 * resistor in place of the gate passive_part if passive is true. */
typedef struct {
    int blocks;
    int parts;
    int top;
    bool resistors;
    bool passive;
    int passive_part;
    /* The child sheets have the style simple in place of the default. */
    bool simple;
    bool top_resistors;
    /* The blocks and the top parts after the first are in the group M, and M has
     * the overview. The first top part is a gate on the root sheet. */
    bool nested;
    /* The second half of the blocks is in the group N, which has the sheets of
     * M. The first two top parts are then on the root sheet, and the others are
     * in M and in N in turn. */
    bool twin;
    /* The value of each resistor of the overview, or an empty text. */
    char value[32];
    int nets[MAX_BLOCKS][MAX_PARTS][GATE_PINS];
    int top_nets[MAX_TOP][GATE_PINS];
    unsigned order[MAX_BLOCKS];
    /* The name in place of B with the number, or NULL. */
    const char *names[MAX_BLOCKS];
    const char *paper;
} Board;

typedef struct {
    char text[MAX_LINES][LINE_CAP];
    size_t count;
} Lines;

static Board board;
static Lines circuit;
static Lines components;
static CpOverview model;
static CpLayout first_layout;
static char first_store[HARNESS_STORE_CAP];
static HarnessFile first_files[HARNESS_MAX_FILES];
static bool reached[CP_LAYOUT_MAX_WIRES];
static uint32_t seed;

static void check_cond(TestState *state, bool condition, const char *label)
{
    state->checks++;
    if (!condition) {
        state->failures++;
        (void)fprintf(stderr, "FAIL %s (%s %s)\n", label,
                      harness.error.error.reason, harness.error.subject);
    }
}

static void check_text(TestState *state, const char *actual, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *expected, const char *label)
{
    state->checks++;
    if (strcmp(actual, expected) != 0) {
        state->failures++;
        (void)fprintf(stderr, "FAIL %s: %s, expected %s (%s)\n", label, actual,
                      expected, harness.error.subject);
    }
}

static unsigned pick(unsigned count)
{
    seed ^= seed << 13U;
    seed ^= seed >> 17U;
    seed ^= seed << 5U;
    return seed % count;
}

/* Layout queries */

static bool motor(void)
{
    return harness_fixture("motor-control.plan.json", "motor-control.json");
}

static bool edit_plan(const char *from, const char *to)
{
    return harness_edit(harness.plan_text, sizeof harness.plan_text, from, to);
}

/* Lay out the root sheet again, because the harness keeps the last sheet. */
static bool root_layout(void)
{
    return cp_layout_sheet(&harness.design, 0U, &harness.layout,
                           &harness.error);
}

static int local_net(const char *name)
{
    const CpSchemSheet *sheet = &harness.design.sheets[0];
    for (size_t i = 0U; i < sheet->net_count; ++i) {
        if (strcmp(harness.design.nets[sheet->net_start + i].name, name) == 0) {
            return (int)(sheet->net_start + i);
        }
    }
    return NO_NET;
}

static CpOverviewRoute route_of(const char *name)
{
    int net = local_net(name);
    return net < 0 ? CP_ROUTE_NONE : cp_overview_route((size_t)net);
}

static const CpLayoutItem *block(const char *name)
{
    for (size_t i = 0U; i < harness.layout.item_count; ++i) {
        const CpLayoutItem *item = &harness.layout.items[i];
        if (item->kind == CP_ITEM_SHEET
            && strcmp(cp_schem_instance_name(&harness.design,
                          &harness.design.instances[item->index]), name) == 0) {
            return item;
        }
    }
    return NULL;
}

/* The names of the blocks from the left to the right. */
static void order_text(char *out, size_t cap)
{
    int64_t last = -1;
    size_t used = 0U;
    out[0] = '\0';
    for (;;) {
        const CpLayoutItem *next = NULL;
        for (size_t i = 0U; i < harness.layout.item_count; ++i) {
            const CpLayoutItem *item = &harness.layout.items[i];
            if (item->kind == CP_ITEM_SHEET && item->x > last
                && (next == NULL || item->x < next->x)) {
                next = item;
            }
        }
        if (next == NULL || used >= cap) {
            return;
        }
        last = next->x;
        used += (size_t)snprintf(&out[used], cap - used, "%s%s",
            used == 0U ? "" : " ", cp_schem_instance_name(&harness.design,
                &harness.design.instances[next->index]));
    }
}

static const char *text_of(CpLayoutTextRole role, const char *needle)
{
    for (size_t i = 0U; i < harness.layout.text_count; ++i) {
        const CpLayoutText *text = &harness.layout.texts[i];
        if (text->role == role && strstr(text->text, needle) != NULL) {
            return text->text;
        }
    }
    return "";
}

static bool on_wire(const CpLayoutWire *w, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(x >= (w->x1 < w->x2 ? w->x1 : w->x2)
                  && x <= (w->x1 < w->x2 ? w->x2 : w->x1)
                  && y >= (w->y1 < w->y2 ? w->y1 : w->y2)
                  && y <= (w->y1 < w->y2 ? w->y2 : w->y1));
}

static bool joined(const CpLayoutWire *a, const CpLayoutWire *b)
{
    return (bool)(on_wire(a, b->x1, b->y1) || on_wire(a, b->x2, b->y2)
                  || on_wire(b, a->x1, a->y1) || on_wire(b, a->x2, a->y2));
}

static bool wire_has_net(size_t wire, size_t net)
{
    return cp_layout_owner_net(&harness.design, 0U, &harness.layout,
                               &harness.layout.wires[wire].owner) == (int)net;
}

/* Mark each wire of the net that has a contact with a marked one. */
static void spread(size_t net)
{
    const CpLayout *l = &harness.layout;
    bool more = true;
    while (more) {
        more = false;
        for (size_t i = 0U; i < l->wire_count; ++i) {
            for (size_t k = 0U; k < l->wire_count && !reached[i]
                     && wire_has_net(i, net); ++k) {
                reached[i] = (bool)(reached[k]
                                    && joined(&l->wires[i], &l->wires[k]));
                more = (bool)(more || reached[i]);
            }
        }
    }
}

/* All sheet pins of the net are on one path of wires. A label does not count,
 * because the reader must not search for it. */
static bool continuous(size_t net)
{
    const CpLayout *l = &harness.layout;
    (void)memset(reached, 0, sizeof reached);
    bool started = false;
    for (size_t p = 0U; p < l->sheet_pin_count; ++p) {
        const CpLayoutSheetPin *pin = &l->sheet_pins[p];
        size_t port = 0U;
        if (cp_layout_sheet_pin(&harness.design, l->items[pin->item].index,
                                pin->pin, &port) != (int)net) {
            continue;
        }
        bool found = false;
        for (size_t i = 0U; i < l->wire_count; ++i) {
            if (!wire_has_net(i, net) || !on_wire(&l->wires[i], pin->x, pin->y)) {
                continue;
            }
            found = (bool)(found || !started || reached[i]);
            reached[i] = (bool)(reached[i] || !started);
        }
        if (!found) {
            return false;
        }
        if (!started) {
            started = true;
            spread(net);
        }
    }
    return started;
}

/* Each net with a wire route is one path. Each net that is not one straight
 * wire is in the index. See jumps_named for the texts at the labels. */
static bool paths_complete(void)
{
    const CpSchemSheet *sheet = &harness.design.sheets[0];
    for (size_t i = 0U; i < sheet->net_count; ++i) {
        size_t net = sheet->net_start + i;
        CpOverviewRoute route = cp_overview_route(net);
        if (route >= CP_ROUTE_STRAIGHT && route <= CP_ROUTE_FEEDBACK
            && !continuous(net)) {
            return false;
        }
        if (route > CP_ROUTE_STRAIGHT
            && text_of(CP_TEXT_INDEX, harness.design.nets[net].name)[0]
                   == '\0') {
            return false;
        }
    }
    return true;
}

/* Generated designs */

static char *next_line(Lines *lines)
{
    size_t at = lines->count;
    if (at + 1U < (size_t)MAX_LINES) {
        lines->count++;
    }
    return lines->text[at];
}

#define LINE(lines, ...) \
    (void)snprintf(next_line(lines), (size_t)LINE_CAP, __VA_ARGS__)

static void join(char *out, const Lines *lines)
{
    size_t used = strlen(out);
    for (size_t i = 0U; i < lines->count; ++i) {
        used += (size_t)snprintf(&out[used], (size_t)HARNESS_TEXT_CAP - used,
                                 "%s%s", i == 0U ? "" : ",\n", lines->text[i]);
    }
}

static void shuffle(Lines *lines)
{
    char swap[LINE_CAP];
    for (size_t i = lines->count; i > 1U; --i) {
        size_t k = pick((unsigned)i);
        (void)memcpy(swap, lines->text[k], LINE_CAP);
        (void)memcpy(lines->text[k], lines->text[i - 1U], LINE_CAP);
        (void)memcpy(lines->text[i - 1U], swap, LINE_CAP);
    }
}

static void clear_board(int blocks, int parts) // NOLINT(bugprone-easily-swappable-parameters)
{
    (void)memset(&board, 0, sizeof board);
    board.blocks = blocks;
    board.parts = parts;
    for (int b = 0; b < MAX_BLOCKS; ++b) {
        for (int p = 0; p < MAX_PARTS; ++p) {
            for (int i = 0; i < GATE_PINS; ++i) {
                board.nets[b][p][i] = NO_NET;
            }
        }
    }
    for (int p = 0; p < MAX_TOP; ++p) {
        for (int i = 0; i < GATE_PINS; ++i) {
            board.top_nets[p][i] = NO_NET;
        }
    }
}

static bool resistor(int b, int p) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(board.resistors || (board.passive
                      && (b == 0 || (board.twin && b == board.blocks / 2))
                      && p == board.passive_part)
                  || (board.top_resistors && b == ROOT
                      && (p > 0 || !board.nested)));
}

/* The group of a part of the overview or of the root sheet. */
static const char *top_group(int p)
{
    if (!board.nested || p == 0 || (board.twin && p == 1)) {
        return "root";
    }
    return board.twin && p % 2 != 0 ? "n" : "m";
}

static void add_part(int b, int p) // NOLINT(bugprone-easily-swappable-parameters)
{
    const int *nets = b == ROOT ? board.top_nets[p] : board.nets[b][p];
    LINE(&circuit, "{\"type\":\"source_component\",\"source_component_id\":\"c%d_%d\",\"name\":\"X%d\",\"ftype\":\"simple_chip\",\"source_group_id\":\"%s%d\"}",
         b, p, b == ROOT && board.twin && p > 1 ? p / 2 + 2 : p + 1,
         b == ROOT ? top_group(p) : "g",
         b);
    LINE(&components, "{\"component\":\"c%d_%d\",\"part\":\"%s\"%s%s%s,\"fitted\":true}",
         b, p, resistor(b, p) ? "resistor" : "gate",
         b == ROOT && board.value[0] != '\0' ? ",\"value\":\"" : "",
         b == ROOT ? board.value : "",
         b == ROOT && board.value[0] != '\0' ? "\"" : "");
    for (int i = 0; i < (resistor(b, p) ? 2 : GATE_PINS); ++i) {
        LINE(&circuit, "{\"type\":\"source_port\",\"source_port_id\":\"p%d_%d_%d\",\"source_component_id\":\"c%d_%d\",\"name\":\"pin%d\",\"pin_number\":%d}",
             b, p, i, b, p, i + 1, i + 1);
        if (nets[i] >= 0) {
            LINE(&circuit, "{\"type\":\"source_trace\",\"source_trace_id\":\"t%d_%d_%d\",\"connected_source_port_ids\":[\"p%d_%d_%d\"],\"connected_source_net_ids\":[\"n%d\"]}",
                 b, p, i, b, p, i, nets[i]);
        }
    }
}

static void add_net(int net)
{
    static bool used[MAX_LINES];
    if (net == NO_NET) {
        (void)memset(used, 0, sizeof used);
    } else if (!used[net]) {
        used[net] = true;
        LINE(&circuit, "{\"type\":\"source_net\",\"source_net_id\":\"n%d\",\"name\":\"NET%d\"}",
             net, net);
    }
}

static void add_nets(void)
{
    add_net(NO_NET);
    for (int i = 0; i < GATE_PINS; ++i) {
        for (int b = 0; b < board.blocks; ++b) {
            for (int p = 0; p < board.parts; ++p) {
                if (board.nets[b][p][i] >= 0 && (i < 2 || !resistor(b, p))) {
                    add_net(board.nets[b][p][i]);
                }
            }
        }
        for (int p = 0; p < board.top; ++p) {
            if (board.top_nets[p][i] >= 0 && (i < 2 || !resistor(ROOT, p))) {
                add_net(board.top_nets[p][i]);
            }
        }
    }
}

/* The entries of the child sheets, or an empty text for the default style. */
static const char *child_styles(void)
{
    static char text[(CP_STEM_CAP + 40) * MAX_SIMPLE];
    size_t used = 0U;
    text[0] = '\0';
    for (int b = 0; board.simple && b < board.blocks && b < MAX_SIMPLE; ++b) {
        char path[16];
        char stem[CP_STEM_CAP];
        (void)snprintf(path, sizeof path, "/B%d", b);
        (void)cp_schem_sheet_stem(path, stem);
        used += (size_t)snprintf(&text[used], sizeof text - used,
            ",{\"sheet\":\"%s\",\"style\":\"simple\"}", stem);
    }
    return text;
}

static void write_plan(void)
{
    char *plan = harness.plan_text;
    (void)snprintf(plan, HARNESS_TEXT_CAP,
        "{\"schema\":\"copperline.schematic-plan.v1\",\"project\":\"board\",%s\"circuit\":\"c.json\",\"parts\":[{\"id\":\"%s\",\"record\":\"%s.json\"}%s],\"layouts\":[{\"sheet\":\"%s\",\"style\":\"overview\"%s%s%s}%s],\"components\":[",
        board.twin ? "\"sheets\":[{\"file\":\"middle\",\"instances\":[\"/M\",\"/N\"]},{\"file\":\"first\",\"instances\":[\"/M/B0\",\"/N/B0\"]},{\"file\":\"second\",\"instances\":[\"/M/B1\",\"/N/B1\"]}],"
                   : board.nested ? "\"sheets\":[{\"file\":\"middle\",\"instances\":[\"/M\"]}]," : "",
        board.resistors ? "resistor" : "gate",
        board.resistors ? "resistor" : "motor-interlock",
        board.passive || board.top_resistors ? ",{\"id\":\"resistor\",\"record\":\"resistor.json\"}" : "",
        board.nested ? "middle" : "board",
        board.paper == NULL ? "" : ",\"paper\":\"",
        board.paper == NULL ? "" : board.paper,
        board.paper == NULL ? "" : "\"", child_styles());
    join(plan, &components);
    size_t used = strlen(plan);
    used += (size_t)snprintf(&plan[used], (size_t)HARNESS_TEXT_CAP - used,
                             "],\"overview\":{\"blocks\":[");
    bool comma = false;
    for (int b = 0; b < board.blocks; ++b) {
        if (board.order[b] > 0U) {
            used += (size_t)snprintf(&plan[used],
                (size_t)HARNESS_TEXT_CAP - used,
                "%s{\"instance\":\"/B%d\",\"order\":%u}", comma ? "," : "", b,
                board.order[b]);
            comma = true;
        }
    }
    (void)snprintf(&plan[used], (size_t)HARNESS_TEXT_CAP - used, "]}}");
    (void)snprintf(harness.circuit_text, HARNESS_TEXT_CAP, "[");
    join(harness.circuit_text, &circuit);
    (void)snprintf(&harness.circuit_text[strlen(harness.circuit_text)], 2U,
                   "]");
}

static const char *run_board(void)
{
    circuit.count = 0U;
    components.count = 0U;
    LINE(&circuit, "{\"type\":\"source_board\",\"source_board_id\":\"b\",\"name\":\"board\"}");
    LINE(&circuit, "{\"type\":\"source_group\",\"source_group_id\":\"root128\",\"name\":\"board\"}");
    if (board.nested) {
        LINE(&circuit, "{\"type\":\"source_group\",\"source_group_id\":\"m128\",\"name\":\"M\",\"parent_source_group_id\":\"root128\"}");
    }
    if (board.twin) {
        LINE(&circuit, "{\"type\":\"source_group\",\"source_group_id\":\"n128\",\"name\":\"N\",\"parent_source_group_id\":\"root128\"}");
    }
    int half = board.twin ? board.blocks / 2 : board.blocks;
    for (int b = 0; b < board.blocks; ++b) {
        char name[16];
        (void)snprintf(name, sizeof name, "B%d", b % half);
        LINE(&circuit, "{\"type\":\"source_group\",\"source_group_id\":\"g%d\",\"name\":\"%s\",\"parent_source_group_id\":\"%s128\"}",
             b, board.names[b] == NULL ? name : board.names[b],
             b >= half ? "n" : board.nested ? "m" : "root");
        for (int p = 0; p < board.parts; ++p) {
            add_part(b, p);
        }
    }
    for (int p = 0; p < board.top; ++p) {
        add_part(ROOT, p);
    }
    add_nets();
    write_plan();
    return harness_run();
}

/* Plan */

static void test_plan(TestState *state)
{
    static const struct {
        const char *overview;
        const char *reason;
    } cases[] = {
        {"{}", ""},
        {"{\"controller\":\"c_u4\"}", ""},
        {"{\"blocks\":[{\"instance\":\"/MOTOR\",\"role\":\"Turns\"}]}", ""},
        {"{\"blocks\":[{\"instance\":\"/MOTOR\",\"order\":999}]}", ""},
        {"[]", "malformed_field"},
        {"{\"x\":1}", "unsupported_field"},
        {"{\"controller\":5}", "malformed_field"},
        {"{\"controller\":\"\"}", "invalid_value"},
        {"{\"controller\":\"c_u99\"}", "unknown_component"},
        {"{\"blocks\":{}}", "malformed_field"},
        {"{\"blocks\":[1]}", "malformed_field"},
        {"{\"blocks\":[{\"role\":\"Turns\"}]}", "missing_field"},
        {"{\"blocks\":[{\"instance\":\"/MOTOR\"}]}", "missing_field"},
        {"{\"blocks\":[{\"instance\":\"/MOTOR\",\"role\":\"${A}\"}]}", "unsupported_text"},
        {"{\"blocks\":[{\"instance\":\"/MOTOR\",\"x\":0,\"order\":1}]}", "unsupported_field"},
        {"{\"blocks\":[{\"instance\":\"/MOTOR\",\"order\":0}]}", "invalid_value"},
        {"{\"blocks\":[{\"instance\":\"/MOTOR\",\"order\":-1}]}", "invalid_value"},
        {"{\"blocks\":[{\"instance\":\"/MOTOR\",\"order\":1.5}]}", "invalid_value"},
        {"{\"blocks\":[{\"instance\":\"/MOTOR\",\"order\":1000}]}", "invalid_value"},
        {"{\"blocks\":[{\"instance\":\"/MOTOR\",\"order\":\"1\"}]}", "malformed_field"},
        {"{\"blocks\":[{\"instance\":\"/MOTOR\",\"order\":1},{\"instance\":\"/MOTOR\",\"role\":\"A\"}]}", "duplicate_instance"},
        {"{\"blocks\":[{\"instance\":\"/\",\"order\":1}]}", "unknown_instance"},
        {"{\"blocks\":[{\"instance\":\"/NOWHERE\",\"order\":1}]}", "unknown_instance"}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        bool good = (bool)(motor() && edit_plan("\"overview\": {",
                                                "\"unused\": {"));
        /* Replace the member, and keep the rest of the plan. */
        char *start = strstr(harness.plan_text, "\"unused\"");
        char *end = strstr(harness.plan_text, "\"no_connects\"");
        good = (bool)(good && start != NULL && end != NULL);
        if (good) {
            static char tail[HARNESS_TEXT_CAP];
            (void)snprintf(tail, sizeof tail, "%s", end);
            (void)snprintf(start, HARNESS_TEXT_CAP
                - (size_t)(start - harness.plan_text), "\"overview\": %s,\n%s",
                cases[i].overview, tail);
        }
        check_cond(state, good, "plan edit");
        check_text(state, harness_run(), cases[i].reason, cases[i].overview);
    }
}

/* A sheet file with several instances takes the statement for each of them, but
 * only one time for each block. */
static void test_reused_parent(TestState *state)
{
    static const char reused_one[] =
        "\"layouts\": [{\"sheet\":\"channel\",\"style\":\"overview\"}], \"overview\": {\"blocks\": ["
        "{\"instance\":\"/CH_B/FILTER\",\"role\":\"Removes the noise\"}]}, \"no_connects\"";
    bool good = (bool)(harness_fixture("dual-switch.plan.json",
                                       "dual-switch.json")
                       && edit_plan("\"no_connects\"", reused_one));
    check_cond(state, good, "reused plan");
    check_text(state, harness_run(), "", "reused parent");
    const HarnessFile *file = harness_file("channel.kicad_sch");
    check_cond(state, (bool)(file != NULL
        && strstr(&harness.store[file->start], "Removes the noise") != NULL),
        "role of the second instance");
    static const char reused_two[] =
        "\"layouts\": [{\"sheet\":\"channel\",\"style\":\"overview\"}], \"overview\": {\"blocks\": ["
        "{\"instance\":\"/CH_B/FILTER\",\"order\":1},{\"instance\":\"/CH_A/FILTER\",\"order\":2}]}, \"no_connects\"";
    good = (bool)(harness_fixture("dual-switch.plan.json", "dual-switch.json")
                  && edit_plan("\"no_connects\"", reused_two));
    check_cond(state, good, "reused plan twice");
    check_text(state, harness_run(), "duplicate_instance", "reused twice");
    static const char *const unused[] = {
        "\"overview\": {\"blocks\":[{\"instance\":\"/CH_A\",\"order\":1}]}, \"no_connects\"",
        "\"overview\": {\"controller\":\"c_u1\"}, \"no_connects\""};
    for (size_t i = 0U; i < 2U; ++i) {
        good = (bool)(harness_fixture("dual-switch.plan.json",
                                      "dual-switch.json")
                      && edit_plan("\"no_connects\"", unused[i]));
        check_cond(state, good, "plan without the style");
        check_text(state, harness_run(), "overview_not_selected", unused[i]);
    }
    good = (bool)(harness_fixture("dual-switch.plan.json", "dual-switch.json")
        && edit_plan("\"no_connects\"",
            "\"layouts\": [{\"sheet\":\"filter\",\"style\":\"overview\"}], \"no_connects\""));
    check_cond(state, good, "leaf plan");
    check_text(state, harness_run(), "no_child_sheets", "sheet without blocks");
}

/* The style of a sheet without an entry depends on the entries of the others. */
static void test_default_style(TestState *state)
{
    static const struct {
        const char *member;
        CpLayoutStyle filter;
    } cases[] = {
        {"\"no_connects\"", CP_STYLE_SIMPLE},
        {"\"layouts\": [{\"sheet\":\"channel\",\"style\":\"detail\"}], \"no_connects\"",
         CP_STYLE_SIMPLE},
        {"\"layouts\": [{\"sheet\":\"channel\",\"style\":\"overview\"}], \"no_connects\"",
         CP_STYLE_DETAIL},
        {"\"layouts\": [{\"sheet\":\"filter\",\"style\":\"simple\"}, {\"sheet\":\"channel\",\"style\":\"overview\"}], \"no_connects\"",
         CP_STYLE_SIMPLE}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const CpSchematic *d = &harness.design;
        bool found = false;
        check_cond(state, (bool)(harness_fixture("dual-switch.plan.json",
                                                 "dual-switch.json")
                       && edit_plan("\"no_connects\"", cases[i].member)),
                   "style plan");
        check_text(state, harness_run(), "", cases[i].member);
        for (size_t n = 0U; n < d->sheet_count; ++n) {
            if (strcmp(d->sheets[n].file, "filter.kicad_sch") == 0) {
                found = true;
                check_cond(state, (bool)(d->sheets[n].style
                                         == cases[i].filter), cases[i].member);
            }
        }
        check_cond(state, found, "filter sheet");
    }
}

/* The motor example */

static void test_motor(TestState *state)
{
    char order[200];
    check_cond(state, motor(), "motor fixture");
    check_text(state, harness_run(), "", "motor");
    check_cond(state, root_layout(), "motor layout");
    order_text(order, sizeof order);
    check_text(state, order, "POWER CONTROL INTERLOCK DRIVER MOTOR SENSE",
               "motor order");
    check_text(state, harness.layout.paper, "A3", "motor paper");
    static const struct {
        const char *net;
        CpOverviewRoute route;
    } paths[] = {{"PWM_CMD", CP_ROUTE_STRAIGHT}, {"PWM_SAFE", CP_ROUTE_STRAIGHT},
        {"DIR_CMD", CP_ROUTE_STRAIGHT}, {"DIR_SAFE", CP_ROUTE_STRAIGHT},
        {"MOTOR_A", CP_ROUTE_STRAIGHT}, {"MOTOR_B", CP_ROUTE_STRAIGHT},
        {"DRV_ENABLE", CP_ROUTE_FORWARD}, {"SHUNT", CP_ROUTE_FORWARD},
        {"GUARD_OK", CP_ROUTE_FEEDBACK}, {"FAULT_N", CP_ROUTE_FEEDBACK},
        {"CURRENT", CP_ROUTE_FEEDBACK}, {"GND", CP_ROUTE_POWER},
        {"V5", CP_ROUTE_POWER}, {"VIN", CP_ROUTE_POWER}};
    for (size_t i = 0U; i < sizeof paths / sizeof paths[0]; ++i) {
        check_cond(state, (bool)(route_of(paths[i].net) == paths[i].route),
                   paths[i].net);
    }
    check_cond(state, paths_complete(), "motor paths");
    check_cond(state, cp_overview_order_complete(0U), "motor order complete");
    check_cond(state, (bool)(cp_overview_route((size_t)-1) == CP_ROUTE_NONE
        && !cp_overview_order_complete((size_t)-1)), "unknown path");
}

/* Only the first block has its supply pins at the right side. A capacitor in a
 * block is not a source of power. */
static void test_supply_sides(TestState *state)
{
    const CpLayoutItem *first = block("POWER");
    size_t count = 0U;
    for (size_t i = 0U; i < harness.layout.sheet_pin_count; ++i) {
        const CpLayoutSheetPin *pin = &harness.layout.sheet_pins[i];
        const CpLayoutItem *item = &harness.layout.items[pin->item];
        size_t port = 0U;
        int net = cp_layout_sheet_pin(&harness.design, item->index, pin->pin,
                                      &port);
        if (net < 0 || cp_overview_route((size_t)net) != CP_ROUTE_POWER) {
            continue;
        }
        count++;
        check_cond(state, (bool)((pin->angle == 0U) == (item == first)),
                   harness.design.nets[net].name);
    }
    check_cond(state, (bool)(count == 12U), "supply pins of the blocks");
}

/* Power is above the blocks. The other lanes are below them, and feedback is
 * below the forward paths. */
static void test_lanes(TestState *state)
{
    const CpLayoutItem *control = block("CONTROL");
    check_cond(state, control != NULL, "control block");
    if (control == NULL) {
        return;
    }
    int64_t forward = 0;
    int64_t feedback = INT64_MAX;
    bool good = true;
    for (size_t i = 0U; i < harness.layout.label_count; ++i) {
        const CpLayoutLabel *label = &harness.layout.labels[i];
        CpOverviewRoute route = cp_overview_route(label->net);
        bool lane = (bool)(harness.layout.items[label->owner.item].kind
                           == CP_ITEM_SHEET);
        if (!lane) {
            continue;
        }
        if (route == CP_ROUTE_POWER) {
            good = (bool)(good && label->y < control->y);
        } else if (route == CP_ROUTE_FORWARD) {
            forward = label->y > forward ? label->y : forward;
            good = (bool)(good && label->y > control->y + control->height);
        } else if (route == CP_ROUTE_FEEDBACK) {
            feedback = label->y < feedback ? label->y : feedback;
        }
    }
    check_cond(state, (bool)(good && forward > 0 && feedback > forward),
               "separate lanes");
}

static void test_motor_texts(TestState *state)
{
    check_text(state, text_of(CP_TEXT_INDEX, "V5\nGUARD_OK\nC"),
        "V5\nGUARD_OK\nCURRENT\nFAULT_N\nPWM_CMD\nDIR_CMD\nDRV_ENABLE\nnot used\nnot used\nnot used\nnot used\nnot used\nLED_A\nGND",
        "nets of the controller");
    check_text(state, text_of(CP_TEXT_INDEX, "U3.7"),
        "power\nU3.7 p4\nR4.1 p7, U5.1 p7\nR2.2 p2, U4.11 p3\nU3.1 p4\nU3.3 p4\nU4.10 p3\n\n\n\n\n\nR1.1 p2\npower",
        "targets of the controller");
    check_text(state, text_of(CP_TEXT_INDEX, "VDD"),
        "VDD\nGUARD\nCURRENT\n~{FAULT}\nPWM\nDIR\nENABLE\nSPARE\nNC\nNC\nNC\nNC\nLED\nGND",
        "functions of the controller");
    check_text(state, text_of(CP_TEXT_HEADING, "Pins of"),
               "Pins of U2, page 2", "stated controller");
    check_text(state, text_of(CP_TEXT_NOTE, "SENSE (A7)"),
               "SENSE (A7) to CONTROL (A2)", "return of the current");
    check_text(state, text_of(CP_TEXT_HEADING, "Guard"),
               "Guard interlock, page 4", "title of a block");
    check_text(state, text_of(CP_TEXT_BLOCK, "Connects"),
               "Connects the motor.", "role of a block");
    bool good = (bool)(motor() && edit_plan("\"controller\": \"c_u2\",", "")
        && edit_plan("\"role\": \"Connects the motor.\"", "\"order\": 5"));
    check_cond(state, good, "plan without statements");
    check_text(state, harness_run(), "", "without statements");
    check_cond(state, root_layout(), "layout without statements");
    check_text(state, text_of(CP_TEXT_HEADING, "Pins of"),
        "Pins of U4, page 3: the part with the most connected pins",
        "selected controller");
    check_text(state, text_of(CP_TEXT_BLOCK, "not stated"),
               "Role: not stated in the\nplan", "missing role");
}

/* The index marks a part that is not fitted and an open pin. A net of the
 * controller sheet with the name of a net of the overview gets its path. */
static void test_motor_marks(TestState *state)
{
    const bool good = (bool)(motor()
        && edit_plan("\"component\": \"c_r4\",\n      \"part\": \"resistor\",\n      \"value\": \"10k\",\n      \"fitted\": true",
                     "\"component\": \"c_r4\", \"part\": \"resistor\", \"value\": \"10k\", \"fitted\": false")
        && edit_plan("\"p_u2_8\",", "")
        && edit_plan("\"file\": \"control\",", "\"file\": \"control\", \"labels\": "
                     "[{\"name\":\"PWM_SAFE\",\"component\":\"U2\",\"pin\":13}],"));
    check_cond(state, good, "marks plan");
    check_text(state, harness_run(), "", "marks");
    check_cond(state, root_layout(), "marks layout");
    check_text(state, text_of(CP_TEXT_INDEX, "V5\nGUARD_OK\nC"),
        "V5\nGUARD_OK\nCURRENT\nFAULT_N\nPWM_CMD\nDIR_CMD\nDRV_ENABLE\nopen\nnot used\nnot used\nnot used\nnot used\n/CONTROL/PWM_SAFE\nGND",
        "nets with marks");
    check_text(state, text_of(CP_TEXT_INDEX, "U3.7"),
        "power\nU3.7 p4\nR4.1 p7 (not fitted), U5.1 p7\nR2.2 p2, U4.11 p3\nU3.1 p4\nU3.3 p4\nU4.10 p3\n\n\n\n\n\nR1.1 p2\npower",
        "targets with marks");
}

/* A stated order is stronger than the direction of the signals. */
static void test_stated_order(TestState *state)
{
    char order[200];
    bool good = (bool)(motor()
        && edit_plan("\"instance\": \"/SENSE\",",
                     "\"instance\": \"/SENSE\", \"order\": 1,")
        && edit_plan("\"instance\": \"/CONTROL\",",
                     "\"instance\": \"/CONTROL\", \"order\": 2,"));
    check_cond(state, good, "stated order plan");
    check_text(state, harness_run(), "", "stated order");
    check_cond(state, root_layout(), "stated order layout");
    order_text(order, sizeof order);
    const char *sense = strstr(order, "SENSE");
    const char *control = strstr(order, "CONTROL");
    check_cond(state, (bool)(sense != NULL && control != NULL
                             && sense < control), order);
    check_cond(state, (bool)(route_of("CURRENT") != CP_ROUTE_FEEDBACK),
               "path of the stated order");
    check_cond(state, paths_complete(), "stated order paths");
}

/* True if a note is next to the label. */
static bool has_note(const CpLayoutLabel *label)
{
    int64_t width = cp_layout_text_width(harness.design.nets[label->net].name);
    for (size_t i = 0U; i < harness.layout.text_count; ++i) {
        const CpLayoutText *text = &harness.layout.texts[i];
        const CpSchemBox box = cp_layout_text_box(text);
        if (text->role != CP_TEXT_NOTE || box.bottom > label->y
            || box.top < label->y - 2540000) {
            continue;
        }
        if (label->angle == 180U ? (box.right <= label->x - width
                                    && box.right > label->x - width - 2540000)
                                 : box.left == label->x + width) {
            return true;
        }
    }
    return false;
}

/* True if a sheet pin or a part other than this item has the net. */
static bool other_end(const CpLayoutLabel *label)
{
    const CpLayout *l = &harness.layout;
    for (size_t i = 0U; i < l->sheet_pin_count; ++i) {
        size_t port = 0U;
        if (l->sheet_pins[i].item != label->owner.item
            && cp_layout_sheet_pin(&harness.design,
                   l->items[l->sheet_pins[i].item].index,
                   l->sheet_pins[i].pin, &port) == (int)label->net) {
            return true;
        }
    }
    for (size_t i = 0U; i < l->label_count; ++i) {
        size_t item = l->labels[i].owner.item;
        if (l->labels[i].net == label->net && item != label->owner.item
            && l->items[item].kind == CP_ITEM_UNIT) {
            return true;
        }
    }
    return false;
}

/* True if a list directly below the symbol starts a line with the net. */
static bool has_line(const CpLayoutLabel *label)
{
    const CpLayoutItem *item = &harness.layout.items[label->owner.item];
    const CpSchemBox box = cp_layout_item_box(&harness.design, item);
    char line[CP_NAME_CAP + 8];
    (void)snprintf(line, sizeof line, "%s to ",
                   harness.design.nets[label->net].name);
    for (size_t i = 0U; i < harness.layout.text_count; ++i) {
        const CpLayoutText *text = &harness.layout.texts[i];
        const char *found = strstr(text->text, line);
        if (text->role == CP_TEXT_NOTE && found != NULL
            && (found == text->text || found[-1] == '\n')
            && text->y >= box.bottom && text->y < box.bottom + 40000000
            && text->x <= box.right
            && cp_layout_text_box(text).right >= box.left) {
            return true;
        }
    }
    return false;
}

/* Each label of a net without one complete wire has the names of its other
 * ends, at the blocks and at the parts. A lane with a label has its ends in
 * the index if they are too long. */
static bool jumps_named(void)
{
    for (size_t i = 0U; i < harness.layout.label_count; ++i) {
        const CpLayoutLabel *label = &harness.layout.labels[i];
        CpItemKind kind = harness.layout.items[label->owner.item].kind;
        bool block_end = (bool)(kind == CP_ITEM_SHEET || kind == CP_ITEM_PORT);
        bool named = block_end
            ? (bool)(cp_overview_route(label->net) < CP_ROUTE_PART
                     || label->port || has_note(label))
            : (bool)(!other_end(label) || has_line(label));
        if (!named) {
            (void)fprintf(stderr, "label without its ends: %s\n",
                          harness.design.nets[label->net].name);
            return false;
        }
    }
    return true;
}

/* The role and the key of a text make its identifier. */
static bool texts_unique(void)
{
    const CpLayout *l = &harness.layout;
    for (size_t i = 0U; i < l->text_count; ++i) {
        for (size_t k = 0U; k < i; ++k) {
            if (l->texts[i].role == l->texts[k].role
                && strcmp(l->texts[i].key, l->texts[k].key) == 0) {
                (void)fprintf(stderr, "two texts with the key %s\n",
                              l->texts[i].key);
                return false;
            }
        }
    }
    return true;
}

static size_t route_count(CpOverviewRoute route)
{
    const CpSchemSheet *sheet = &harness.design.sheets[0];
    size_t count = 0U;
    for (size_t i = 0U; i < sheet->net_count; ++i) {
        count += cp_overview_route(sheet->net_start + i) == route ? 1U : 0U;
    }
    return count;
}

static void test_papers(TestState *state)
{
    bool good = (bool)(motor() && edit_plan("\"style\": \"overview\"",
        "\"style\": \"overview\", \"paper\": \"A4\""));
    check_cond(state, good, "A4 plan");
    check_text(state, harness_run(), "sheet_too_large", "A4");
    check_text(state, harness.error.subject, "motor-control.kicad_sch",
               "A4 sheet");
    good = (bool)(motor() && edit_plan("\"style\": \"overview\"",
        "\"style\": \"overview\", \"paper\": \"A2\""));
    check_cond(state, good, "A2 plan");
    check_text(state, harness_run(), "", "A2");
    check_cond(state, root_layout(), "A2 layout");
    check_text(state, harness.layout.paper, "A2", "A2 paper");
}

/* Changes */

static void keep_files(void)
{
    (void)memcpy(first_store, harness.store, harness.store_used);
    (void)memcpy(first_files, harness.files, sizeof first_files);
}

/* True if exactly this file is different from the kept files. */
static bool only_changed(const char *name)
{
    bool found = false;
    for (size_t i = 0U; i < harness.file_count; ++i) {
        const HarnessFile *a = &first_files[i];
        const HarnessFile *b = &harness.files[i];
        bool same = (bool)(strcmp(a->name, b->name) == 0
            && a->length == b->length
            && memcmp(&first_store[a->start], &harness.store[b->start],
                      a->length) == 0);
        bool own = (bool)(strcmp(b->name, name) == 0);
        if (same == own) {
            return false;
        }
        found = (bool)(found || own);
    }
    return found;
}

/* Each identifier of the first text is in the second one. */
static bool same_identifiers(const char *left, size_t left_length, // NOLINT(bugprone-easily-swappable-parameters)
                             const char *right, size_t right_length)
{
    static char text[HARNESS_TEXT_CAP];
    if (right_length >= sizeof text || left_length >= sizeof text) {
        return false;
    }
    (void)memcpy(text, right, right_length);
    text[right_length] = '\0';
    size_t count = 0U;
    for (size_t i = 0U; i + 50U < left_length; ++i) {
        char id[48];
        if (strncmp(&left[i], "(uuid \"", 7U) != 0) {
            continue;
        }
        (void)memcpy(id, &left[i], 44U);
        id[44] = '\0';
        if (strstr(text, id) == NULL) {
            return false;
        }
        count++;
    }
    return (bool)(count > 60U);
}

static void test_changes(TestState *state)
{
    check_cond(state, motor(), "first revision");
    check_text(state, harness_run(), "", "first revision");
    keep_files();
    check_cond(state, (bool)(motor() && edit_plan("\"100R\"", "\"50R\"")),
               "value plan");
    check_text(state, harness_run(), "", "value");
    check_cond(state, only_changed("sense.kicad_sch"),
               "a value changes its own sheet only");
    check_cond(state, (bool)(motor() && edit_plan("Connects the motor.",
                                                  "Holds the motor.")),
               "role plan");
    check_text(state, harness_run(), "", "role");
    check_cond(state, only_changed("motor-control.kicad_sch"),
               "a role changes the overview only");
    check_cond(state, (bool)(motor() && edit_plan("\"style\": \"overview\"",
        "\"style\": \"overview\", \"paper\": \"A2\"")), "paper plan");
    check_text(state, harness_run(), "", "paper");
    check_cond(state, only_changed("motor-control.kicad_sch"),
               "a paper changes the overview only");
    const HarnessFile *file = harness_file("motor-control.kicad_sch");
    const HarnessFile *old = &first_files[file == NULL ? 0
        : (size_t)(file - harness.files)];
    check_cond(state, (bool)(file != NULL
        && same_identifiers(&first_store[old->start], old->length,
                            &harness.store[file->start], file->length)),
        "a new place keeps each identifier");
}

/* Limits */

/* A chain without a loop, with its blocks in a random order. */
static void test_chain(TestState *state)
{
    int place[12];
    clear_board(12, 1);
    for (int i = 0; i < 12; ++i) {
        place[i] = (i * 7 + 3) % 12;
    }
    for (int i = 0; i < 12; ++i) {
        int *pins = board.nets[place[i]][0];
        pins[0] = i == 0 ? NO_NET : i;
        pins[4] = i == 11 ? NO_NET : i + 1;
        pins[1] = i < 2 ? NO_NET : 20 + i;
        pins[5] = i > 9 ? NO_NET : 22 + i;
    }
    check_text(state, run_board(), "", "chain");
    check_cond(state, root_layout(), "chain layout");
    bool good = true;
    const CpSchemSheet *sheet = &harness.design.sheets[0];
    for (size_t i = 0U; i < sheet->net_count; ++i) {
        CpOverviewRoute route = cp_overview_route(sheet->net_start + i);
        good = (bool)(good && (route == CP_ROUTE_STRAIGHT
                               || route == CP_ROUTE_FORWARD));
    }
    check_cond(state, good, "no feedback without a loop");
    check_cond(state, paths_complete(), "chain paths");
}

/* A chain that is too long for one row of the stated paper. */
static void test_rows(TestState *state)
{
    clear_board(14, 1);
    board.paper = "A3";
    for (int i = 0; i < 14; ++i) {
        board.nets[i][0][0] = i == 0 ? NO_NET : i;
        board.nets[i][0][4] = i == 13 ? NO_NET : i + 1;
    }
    check_text(state, run_board(), "", "rows");
    check_cond(state, root_layout(), "rows layout");
    check_text(state, harness.layout.paper, "A3", "rows paper");
    check_cond(state, (bool)(route_count(CP_ROUTE_ROWS) > 0U),
               "a jump between two rows");
    check_cond(state, (bool)(jumps_named() && paths_complete()),
               "ends of each jump");
}

/* A part of the overview drives a net, and two blocks have it. The first block
 * has a passive pin only, so it is not a source. */
static void test_top_parts(TestState *state)
{
    clear_board(2, 1);
    board.passive = true;
    board.top = 2;
    board.top_nets[0][4] = 1;
    board.nets[0][0][0] = 1;
    board.nets[1][0][0] = 1;
    board.top_nets[0][5] = 2;
    board.top_nets[1][0] = 2;
    /* A supply with a passive pin and no driver has no stated source. */
    board.nets[0][0][1] = 3;
    board.nets[1][0][3] = 3;
    check_text(state, run_board(), "", "parts of the overview");
    check_cond(state, root_layout(), "parts layout");
    check_cond(state, (bool)(route_of("NET1") == CP_ROUTE_PART
        && route_of("NET2") == CP_ROUTE_PART), "a part has the net");
    check_cond(state, (bool)(jumps_named() && paths_complete()),
               "ends at the parts");
    check_text(state, text_of(CP_TEXT_INDEX, "NET1"), "NET1\nNET2\nNET3",
               "nets of the parts");
    check_text(state, text_of(CP_TEXT_INDEX, "B1 ("),
               "B0 (A1), B1 (A2)\nX2.1 (B1)\nB0 (A1), B1 (A2)", "destinations");
    check_text(state, text_of(CP_TEXT_INDEX, ".5 ("),
               "X101.5 (B2)\nX101.6 (B2)\nnot stated", "sources");
    check_text(state, text_of(CP_TEXT_NOTE, "NET2 to X2.1"),
               "NET1 to B0 (A1), B1 (A2)\nNET2 to X2.1 (B1)",
               "list at the source");
    /* All ends drive the net, so the direction is not known. */
    clear_board(2, 1);
    board.top = 1;
    board.top_nets[0][4] = 1;
    board.nets[0][0][4] = 1;
    board.nets[1][0][4] = 1;
    check_text(state, run_board(), "", "equal ends");
    check_cond(state, cp_overview_build(&harness.design, 0U, &model,
                                        &harness.error), "equal ends model");
    check_cond(state, !model.nets[0].known,
               "no direction for equal ends");
}

/* The last heading of a group of lanes at or above this height. */
static const char *lane_heading(int64_t y)
{
    static const char *const names[] = {"Power", "Paths past a block",
                                        "Feedback"};
    const char *best = "";
    int64_t place = INT64_MIN;
    for (size_t i = 0U; i < harness.layout.text_count; ++i) {
        const CpLayoutText *text = &harness.layout.texts[i];
        for (size_t k = 0U; k < 3U; ++k) {
            if (text->role == CP_TEXT_HEADING && text->y <= y
                && text->y > place && strcmp(text->text, names[k]) == 0) {
                place = text->y;
                best = names[k];
            }
        }
    }
    return best;
}

/* A signal that goes back to an earlier row is feedback there, also when no
 * destination is in the first column. */
static void test_row_feedback(TestState *state)
{
    clear_board(14, 1);
    board.paper = "A3";
    for (int i = 0; i < 14; ++i) {
        board.order[i] = 1U + (unsigned)i;
        board.nets[i][0][0] = i == 0 ? NO_NET : i;
        board.nets[i][0][4] = i == 13 ? NO_NET : i + 1;
    }
    board.nets[13][0][5] = 50;
    board.nets[1][0][1] = 50;
    board.nets[3][0][1] = 50;
    check_text(state, run_board(), "", "row feedback");
    check_cond(state, root_layout(), "row feedback layout");
    check_cond(state, (bool)(route_of("NET50") == CP_ROUTE_ROWS),
               "feedback between rows");
    size_t lanes = 0U;
    for (size_t i = 0U; i < harness.layout.label_count; ++i) {
        const CpLayoutLabel *label = &harness.layout.labels[i];
        if ((int)label->net == local_net("NET50") && label->owner.part == 2U) {
            check_text(state, lane_heading(label->y), "Feedback",
                       "group of the lane");
            lanes++;
        }
    }
    check_cond(state, (bool)(lanes == 1U), "one lane in the first row");
}

/* The role without its line feeds. */
static bool role_is(const char *role)
{
    for (size_t i = 0U; i < harness.layout.text_count; ++i) {
        const CpLayoutText *text = &harness.layout.texts[i];
        size_t at = 0U;
        bool same = (bool)(text->role == CP_TEXT_BLOCK);
        for (size_t k = 0U; text->text[k] != '\0' && same; ++k) {
            if (text->text[k] != '\n') {
                same = (bool)(text->text[k] == role[at]);
                at += same ? 1U : 0U;
            }
        }
        if (same && role[at] == '\0') {
            return true;
        }
    }
    return false;
}

/* A role can have a word that is longer than its block, or no space. */
static void test_long_words(TestState *state)
{
    static char role[2][256];
    for (size_t i = 0U; i < 240U; ++i) {
        role[0][i] = (char)('a' + (int)(i % 26U));
    }
    for (size_t i = 0U; i < 80U; ++i) {
        (void)memcpy(&role[1][3U * i], "\xE9\x96\x80", 3U);
    }
    for (size_t i = 0U; i < 2U; ++i) {
        static char tail[HARNESS_TEXT_CAP];
        char *plan = harness.plan_text;
        check_cond(state, motor(), "role plan");
        char *start = strstr(plan, "\"instance\": \"/CONTROL\"");
        char *end = start == NULL ? NULL : strchr(start, '}');
        check_cond(state, end != NULL, "role of the plan");
        if (end != NULL) {
            (void)snprintf(tail, sizeof tail, "%s", end);
            (void)snprintf(start, HARNESS_TEXT_CAP - (size_t)(start - plan),
                "\"instance\": \"/CONTROL\", \"role\": \"%s\"%s", role[i],
                tail);
        }
        check_text(state, harness_run(), "", "long word");
        check_cond(state, (bool)(root_layout() && role_is(role[i])),
                   "complete role");
    }
}

/* A row of parts stops at the right end of the page. */
static void test_wide_parts(TestState *state)
{
    clear_board(2, 1);
    board.paper = "A0";
    board.top = MAX_TOP;
    for (int p = 0; p < MAX_TOP; ++p) {
        board.top_nets[p][0] = p == 0 ? NO_NET : p;
        board.top_nets[p][4] = p + 1;
    }
    board.nets[1][0][0] = MAX_TOP;
    check_text(state, run_board(), "", "many parts");
    check_cond(state, (bool)(root_layout() && jumps_named()), "many parts ends");
    int64_t right = 0;
    for (size_t i = 0U; i < harness.layout.item_count; ++i) {
        int64_t x = harness.layout.items[i].x;
        right = x > right ? x : right;
    }
    check_cond(state, (bool)(right > 1000000000),
               "width of the parts");
}

/* The zones of the ends change when the parts get their places. A list that was
 * too long can then become short enough, and it must not cover the next part.
 * The name of the block and the places of the parts vary the length. */
static void test_moved_zones(TestState *state)
{
    static const char *const names[] = {"B", "BB", "BBB", "BBBB"};
    for (int i = 0; i < 32; ++i) {
        int last = 23 + i / 4;
        clear_board(1, 1);
        board.names[0] = names[i % 4];
        board.paper = "A2";
        board.top = MAX_TOP;
        board.top_resistors = true;
        for (int p = 0; p < board.top; ++p) {
            board.top_nets[p][0] = 40 + p / 2;
            board.top_nets[p][1] = 80 + p / 2;
        }
        board.nets[0][0][0] = 7;
        board.top_nets[1][0] = 7;
        board.top_nets[last][0] = 7;
        board.top_nets[last + 1][0] = 7;
        check_text(state, run_board(), "", "moved zones");
        check_cond(state, (bool)(root_layout() && jumps_named()
                                 && texts_unique()), board.names[0]);
    }
}

/* These resistors fit on A3 only if a cell that is too wide after its step to
 * the grid starts a new row. The name of the block selects the width of their
 * lists, and the value selects their first places. */
static void test_part_rows(TestState *state)
{
    static const struct {
        int count;
        const char *name;
    } cases[] = {{30, "BBBBBBBBBBBBBBB"}, {34, "BBBBBBBB"}};
    for (size_t i = 0U; i < 48U; ++i) {
        int count = cases[i % 2U].count;
        clear_board(1, 7);
        board.names[0] = cases[i % 2U].name;
        board.paper = "A3";
        board.top = count;
        board.top_resistors = true;
        (void)memset(board.value, '8', 2U + i / 2U);
        for (int p = 0; p < count; ++p) {
            board.nets[0][p / 6][p / 2 % 3] = 200 + p / 2;
            board.top_nets[p][0] = 200 + p / 2;
        }
        check_text(state, run_board(), "", board.value);
    }
}

/* Names that are also words of the drawing. */
static void test_word_names(TestState *state)
{
    static const char *const names[] = {"legend", "lanes", "paths", "pins",
                                        "title"};
    clear_board(5, 1);
    board.top = 2;
    for (int b = 0; b < 5; ++b) {
        board.names[b] = names[b];
        board.nets[b][0][0] = b;
        board.nets[(b + 2) % 5][0][4] = b;
        board.nets[b][0][3] = 10;
    }
    board.top_nets[0][0] = 1;
    board.top_nets[1][0] = 2;
    check_text(state, run_board(), "", "words as names");
    check_cond(state, (bool)(root_layout() && texts_unique()),
               "an identifier for each text");
}

/* The drawing has the complete path of the sheet, or there is no drawing. */
static void test_long_path(TestState *state)
{
    static char path[CP_CIRCUIT_INSTANCE_CAP];
    check_cond(state, (bool)(motor() && harness_model()), "path model");
    for (size_t i = 0U; i + 1U < sizeof path; ++i) {
        path[i] = i % 60U == 0U ? '/' : 'P';
    }
    (void)memcpy(harness.design.instances[0].path, path, sizeof path);
    check_cond(state, root_layout(), "path layout");
    check_text(state, text_of(CP_TEXT_PATH, "/"), path, "path of the sheet");
}

/* The drawing of a reused sheet is correct for each of its instances. */
static void test_reused_names(TestState *state)
{
    bool good = (bool)(harness_fixture("dual-switch.plan.json",
                                       "dual-switch.json")
        && edit_plan("\"no_connects\"",
            "\"layouts\": [{\"sheet\":\"channel\",\"style\":\"overview\"}], \"no_connects\""));
    check_cond(state, good, "reused names plan");
    check_text(state, harness_run(), "", "reused names");
    CpSchematic *d = &harness.design;
    size_t sheet = 0U;
    while (sheet < d->sheet_count
           && strcmp(d->sheets[sheet].file, "channel.kicad_sch") != 0) {
        sheet++;
    }
    check_cond(state, cp_layout_sheet(d, sheet, &harness.layout,
                                      &harness.error), "reused layout");
    check_cond(state, (bool)(jumps_named() && texts_unique()),
               "ends at the ports");
    /* Two resistors in the block are the only possible source of this port. */
    check_cond(state, cp_overview_build(d, sheet, &model, &harness.error),
               "model of the channel");
    bool right = false;
    for (size_t i = 0U; i < model.pin_count; ++i) {
        const CpOverviewPin *pin = &model.pins[i];
        if (strcmp(d->nets[pin->net].name, "FILTER_R2_2") == 0) {
            right = (bool)(right || model.blocks[pin->block].kind
                                        == CP_BLOCK_PORTS_OUT);
            check_cond(state, (bool)(cp_overview_route(pin->net)
                                     == CP_ROUTE_STRAIGHT), "output path");
        }
    }
    check_cond(state, right, "passive output at the right end");
    check_text(state, text_of(CP_TEXT_NOTE, "R201"), "to R201/R401.2 (B1)",
               "references of both instances");
    /* Pin 5 is on IN_B only, so it drives the port in the second instance. */
    for (size_t i = 0U; i < d->record_pin_count; ++i) {
        if (strcmp(d->record_pins[i].number, "5") == 0) {
            d->record_pins[i].type = CP_PIN_OUTPUT;
        }
    }
    check_cond(state, cp_overview_build(d, sheet, &model, &harness.error),
               "reused model");
    bool driven = false;
    for (size_t i = 0U; i < model.pin_count; ++i) {
        driven = (bool)(driven || (model.pins[i].rank == CP_RANK_DRIVER
            && model.blocks[model.pins[i].block].kind != CP_BLOCK_SHEET
            && strcmp(d->nets[model.pins[i].net].name, "FILTER_R2_2") == 0));
    }
    check_cond(state, driven, "direction in the second instance");
}

/* A port with a passive source inside is an output, also if another pin inside
 * receives the signal. The source is in a block or on the overview itself. The
 * port is a source only if it is at the left end. */
static void test_outputs(TestState *state)
{
    static const struct {
        int block;
        int same;
        int other;
        int part;
        int outside;
        int resistor;
        bool source;
        CpOverviewBlockKind kind;
        const char *label;
    } cases[] = {
        {1, NO_NET, 1, NO_NET, 0, 0, true, CP_BLOCK_PORTS_OUT,
         "passive block"},
        {1, 1, NO_NET, NO_NET, 0, 0, true, CP_BLOCK_PORTS_OUT,
         "one mixed block"},
        {1, 1, 1, NO_NET, 0, 1, true, CP_BLOCK_PORTS_OUT,
         "mixed block and input"},
        {NO_NET, NO_NET, 1, 1, 0, 0, false, CP_BLOCK_PORTS_OUT,
         "passive part"},
        {1, NO_NET, 1, 1, 0, 0, true, CP_BLOCK_PORTS_OUT,
         "passive block and part"},
        {1, 1, NO_NET, 1, 0, 0, false, CP_BLOCK_PORTS_OUT,
         "mixed block and passive part"},
        {1, 1, NO_NET, 1, 0, 1, false, CP_BLOCK_PORTS_OUT,
         "mixed block with an input first"},
        {NO_NET, 1, 1, NO_NET, 0, 0, false, CP_BLOCK_PORTS_IN,
         "inputs only"},
        {1, 1, 1, 1, 4, 0, false, CP_BLOCK_PORTS_IN,
         "driver outside"}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        clear_board(2, 2);
        board.nested = true;
        board.passive = true;
        board.top = 2;
        board.top_resistors = true;
        int r = cases[i].resistor;
        board.passive_part = r;
        board.nets[0][r][0] = cases[i].block;
        board.nets[0][r][1] = cases[i].block;
        board.nets[0][1 - r][0] = cases[i].same;
        board.nets[1][0][0] = cases[i].other;
        board.top_nets[1][0] = cases[i].part;
        board.top_nets[0][cases[i].outside] = 1;
        check_text(state, run_board(), "", cases[i].label);
        const CpSchematic *d = &harness.design;
        size_t sheet = d->instances[1].sheet;
        check_cond(state, cp_layout_sheet(d, sheet, &harness.layout,
                                          &harness.error), cases[i].label);
        check_cond(state, cp_overview_build(d, sheet, &model, &harness.error),
                   cases[i].label);
        size_t ports = 0U;
        for (size_t k = 0U; k < model.pin_count; ++k) {
            const CpOverviewPin *pin = &model.pins[k];
            CpOverviewBlockKind kind = model.blocks[pin->block].kind;
            ports += kind != CP_BLOCK_SHEET ? 1U : 0U;
            check_cond(state, (bool)(kind != CP_BLOCK_SHEET
                || pin->source == (cases[i].source
                       && strcmp(d->instances[model.blocks[pin->block]
                                     .instance].path, "/M/B0") == 0)),
                       cases[i].label);
            check_cond(state, (bool)(kind == CP_BLOCK_SHEET
                || (kind == cases[i].kind
                    && pin->source == (cases[i].outside == 4))),
                       cases[i].label);
            check_cond(state, (bool)(cp_overview_route(pin->net)
                                     != CP_ROUTE_FEEDBACK), cases[i].label);
        }
        check_cond(state, (bool)(ports == 1U), cases[i].label);
    }
}

/* The pins of an end or of all pins outside, by their kind. */
enum {
    HAS_INPUT = 1,
    HAS_PASSIVE = 2,
    HAS_DRIVER = 4
};

static int expected_rank(int pins)
{
    static const int ranks[] = {0, 0, 2, 1};
    return pins >= HAS_DRIVER ? 3 : ranks[pins];
}

/* Connect net 1 of M or net 2 of N at the parts of the root sheet. */
static void connect_outside(int instance, int pins)
{
    int net = instance + 1;
    board.top_nets[0][instance] = (pins & HAS_INPUT) != 0 ? net : NO_NET;
    board.top_nets[0][4 + instance] = (pins & HAS_DRIVER) != 0 ? net : NO_NET;
    board.top_nets[1][instance] = (pins & HAS_PASSIVE) != 0 ? net
                                                            : 20 + instance;
}

/* The first block has a resistor on the net, and gates can be on it too. */
static void connect_inside(int instance, int first, int second) // NOLINT(bugprone-easily-swappable-parameters)
{
    int block = 2 * instance;
    int net = instance + 1;
    board.nets[block][0][0] = (first & HAS_PASSIVE) != 0 ? net : 10 + net;
    board.nets[block][1][0] = (first & HAS_INPUT) != 0 ? net : NO_NET;
    board.nets[block][1][2] = 12 + net;
    board.nets[block + 1][0][0] = second != 0 ? net : NO_NET;
    board.nets[block + 1][0][2] = 14 + net;
    board.nets[block + 1][1][2] = 16 + net;
}

static int larger_rank(int a, int b)
{
    return a > b ? a : b;
}

static void check_ranks(TestState *state, const int ends[3], const char *label)
{
    const CpSchematic *d = &harness.design;
    size_t sheet = d->instances[1].sheet;
    check_cond(state, cp_overview_build(d, sheet, &model, &harness.error),
               label);
    int outside = expected_rank(ends[2]);
    int inside = larger_rank(expected_rank(ends[0]), expected_rank(ends[1]));
    int top = larger_rank(inside, outside);
    size_t ports = 0U;
    for (size_t i = 0U; i < model.pin_count; ++i) {
        const CpOverviewPin *pin = &model.pins[i];
        const CpOverviewBlock *block = &model.blocks[pin->block];
        if (!d->nets[pin->net].port) {
            continue;
        }
        int rank = outside;
        if (block->kind == CP_BLOCK_SHEET) {
            const char *path = d->instances[block->instance].path;
            rank = expected_rank(ends[path[strlen(path) - 1U] == '1' ? 1 : 0]);
        } else {
            ports++;
            check_cond(state, (bool)(block->kind == (inside > outside
                ? CP_BLOCK_PORTS_OUT : CP_BLOCK_PORTS_IN)), label);
        }
        check_cond(state, (bool)(pin->source == (top > 0 && rank == top)),
                   label);
    }
    check_cond(state, (bool)(ports == 1U), label);
}

/* The pins outside of all instances of a sheet are one end, and an instance
 * without a pin there says nothing. */
static void test_twin_ports(TestState *state)
{
    static const int inside[][2] = {
        {HAS_PASSIVE, 0}, {HAS_PASSIVE, HAS_INPUT},
        {HAS_PASSIVE | HAS_INPUT, 0}, {HAS_PASSIVE | HAS_INPUT, HAS_INPUT},
        {HAS_INPUT, HAS_INPUT}};
    static const int outside[] = {0, HAS_INPUT, HAS_PASSIVE,
                                  HAS_PASSIVE | HAS_INPUT, HAS_DRIVER};
    for (size_t i = 0U; i < 5U * 5U * 5U; ++i) {
        int first = outside[i / 5U % 5U];
        int second = outside[i % 5U];
        const int ends[3] = {inside[i / 25U][0], inside[i / 25U][1],
                             first | second};
        if (ends[2] == 0) {
            continue;
        }
        clear_board(4, 2);
        board.nested = true;
        board.twin = true;
        board.passive = true;
        board.top = 2;
        board.top_resistors = true;
        board.top_nets[0][2] = 22;
        connect_inside(0, ends[0], ends[1]);
        connect_inside(1, ends[0], ends[1]);
        connect_outside(0, first);
        connect_outside(1, second);
        char label[60];
        (void)snprintf(label, sizeof label, "twin %d %d outside %d %d",
                       ends[0], ends[1], first, second);
        check_text(state, run_board(), "", label);
        check_ranks(state, ends, label);
    }
}

/* A sheet with several instances has space for the reference of each one. */
static void test_long_references(TestState *state)
{
    CpSchematic *d = &harness.design;
    clear_board(4, 2);
    board.nested = true;
    board.twin = true;
    board.top = 10;
    board.top_resistors = true;
    connect_inside(0, HAS_INPUT, 0);
    connect_inside(1, HAS_INPUT, 0);
    connect_outside(0, HAS_INPUT);
    connect_outside(1, HAS_INPUT);
    for (int p = 2; p < board.top; ++p) {
        board.top_nets[p][0] = 1 + p % 2;
        board.top_nets[p][1] = 30 + p;
    }
    check_text(state, run_board(), "", "long references");
    size_t sheet = d->instances[1].sheet;
    size_t changed = 0U;
    for (size_t i = 0U; i < d->graph.component_count; ++i) {
        CpSchemComponent *part = &d->components[i];
        char kept[sizeof part->reference];
        if (d->instances[part->instance].sheet != sheet
            || part->instance == d->sheets[sheet].first) {
            continue;
        }
        changed++;
        (void)memcpy(kept, part->reference, sizeof kept);
        (void)memset(&part->reference[1], '4', 60U);
        part->reference[61] = '\0';
        check_cond(state, cp_layout_sheet(d, sheet, &harness.layout,
                                          &harness.error),
                   harness.error.error.reason);
        (void)memcpy(part->reference, kept, sizeof kept);
        harness.error.error.status = CP_STATUS_OK;
    }
    check_cond(state, (bool)(changed == 4U), "parts of the second instance");
}

/* The supply of M at the pins of the overview: it has a source only if a block
 * drives it. driver is the number of this block, or CP_SCHEM_NONE. */
static void check_supply(TestState *state, int driver, const char *label)
{
    const CpSchematic *d = &harness.design;
    check_text(state, run_board(), "", label);
    check_cond(state, cp_overview_build(d, d->instances[1].sheet, &model,
                                        &harness.error), label);
    size_t ports = 0U;
    for (size_t i = 0U; i < model.pin_count; ++i) {
        const CpOverviewPin *pin = &model.pins[i];
        const CpOverviewBlock *block = &model.blocks[pin->block];
        bool source = false;
        if (!d->nets[pin->net].port) {
            continue;
        }
        if (block->kind == CP_BLOCK_SHEET) {
            const char *path = d->instances[block->instance].path;
            source = (bool)(path[strlen(path) - 1U] - '0' == driver);
        } else {
            ports++;
            check_cond(state, (bool)(block->kind == (driver < 0
                ? CP_BLOCK_PORTS_IN : CP_BLOCK_PORTS_OUT)), label);
        }
        check_text(state, pin->source ? "source" : "no source",
                   source ? "source" : "no source", label);
        size_t net = pin->net - d->sheets[model.sheet].net_start;
        check_text(state, model.nets[net].known ? "known" : "not known",
                   driver < 0 ? "not known" : "known", label);
    }
    check_cond(state, (bool)(ports == 1U), label);
}

/* A supply without a pin that drives it has no source, and its port is at the
 * left end. */
static void test_supply_port(TestState *state)
{
    clear_board(2, 2);
    board.nested = true;
    board.passive = true;
    board.top_resistors = true;
    board.top = 1;
    board.nets[0][0][0] = 1;
    board.nets[1][0][3] = 1;
    board.top_nets[0][3] = 1;
    board.nets[0][1][2] = 11;
    board.nets[1][1][2] = 12;
    check_supply(state, CP_SCHEM_NONE, "supply");
    board.top = 2;
    board.top_nets[1][0] = 1;
    check_supply(state, CP_SCHEM_NONE, "supply with a part of the overview");
    board.nets[1][1][4] = 1;
    check_supply(state, 1, "supply with a driver");
    /* The supply pin is outside of the second instance only. */
    clear_board(4, 2);
    board.nested = true;
    board.twin = true;
    board.passive = true;
    board.top = 1;
    connect_inside(0, HAS_PASSIVE, 0);
    connect_inside(1, HAS_PASSIVE, 0);
    board.top_nets[0][0] = 1;
    board.top_nets[0][3] = 2;
    check_supply(state, CP_SCHEM_NONE, "supply of the second instance");
}

/* More labels with notes than a sheet without tables has texts. */
static void test_limits(TestState *state)
{
    clear_board(8, 20);
    board.paper = "A1";
    int net = 0;
    for (int b = 0; b < 8; ++b) {
        for (int p = 0; p < 20; ++p) {
            for (int i = 0; i < 3; ++i) {
                board.nets[b][p][4 + i] = net;
                board.nets[(b + 3) % 8][p][i] = net;
                net++;
            }
            board.nets[(b + 1) % 8][p][3] = net - 1;
            board.nets[(b + 2) % 8][p][7] = net - 2;
        }
    }
    check_text(state, run_board(), "", "many texts");
    check_cond(state, root_layout(), "many texts layout");
    check_cond(state, (bool)(harness.layout.text_count > 1024U
        && paths_complete() && jumps_named()), "many texts paths");
}

/* A note has no space for all ends of a long path. The list has them. */
static void test_many_ends(TestState *state)
{
    clear_board(100, 1);
    board.paper = "A0";
    board.nets[0][0][4] = 0;
    board.top = 1;
    board.top_nets[0][0] = 0;
    board.top_nets[0][4] = 100;
    board.nets[0][0][0] = 100;
    for (int b = 1; b < 100; ++b) {
        board.nets[b][0][0] = 0;
        board.nets[b][0][4] = b;
        board.nets[b - 1][0][1] = b;
    }
    check_text(state, run_board(), "", "many ends");
    check_cond(state, root_layout(), "many ends layout");
    size_t more = 0U;
    for (size_t i = 0U; i < harness.layout.text_count; ++i) {
        more += strstr(harness.layout.texts[i].text, "more ends, see Paths")
            != NULL ? 1U : 0U;
    }
    check_cond(state, (bool)(more > 0U && paths_complete() && jumps_named()),
               "long note");
}

static void test_lane_limit(TestState *state)
{
    clear_board(3, 24);
    int net = 0;
    for (int p = 0; p < 24; ++p) {
        for (int i = 4; i < 7; ++i) {
            board.nets[0][p][i] = net;
            board.nets[2][p][i - 4] = net;
            net++;
        }
        board.order[p % 3] = 1U + (unsigned)(p % 3);
    }
    board.nets[0][0][3] = net;
    board.nets[1][0][3] = net;
    check_text(state, run_board(), "", "many lanes");
    check_cond(state, root_layout(), "many lanes layout");
    check_cond(state, (bool)(route_count(CP_ROUTE_FORWARD) == 64U
        && route_count(CP_ROUTE_LANES) == 8U), "64 lanes of one kind");
    check_cond(state, (bool)(paths_complete() && jumps_named()),
               "many lanes paths");
}

/* The search stops at its budget, and the result is still a correct drawing. */
static void test_order_budget(TestState *state)
{
    clear_board(100, 1);
    board.resistors = true;
    for (int b = 0; b < 100; ++b) {
        board.nets[b][0][0] = 0;
        board.nets[b][0][1] = 1 + (b * 37 % 100) / 2;
    }
    check_text(state, run_board(), "", "order budget");
    check_cond(state, root_layout(), "order budget layout");
    check_cond(state, !cp_overview_order_complete(0U), "budget reached");
}

static void test_too_large(TestState *state)
{
    clear_board(60, 3);
    board.paper = "A4";
    for (int b = 0; b < 60; ++b) {
        for (int p = 0; p < 3; ++p) {
            board.nets[b][p][0] = b == 0 ? NO_NET : b;
            board.nets[b][p][4] = p == 0 && b < 59 ? b + 1 : NO_NET;
        }
    }
    check_text(state, run_board(), "sheet_too_large", "no space");
    check_text(state, harness.error.subject, "board.kicad_sch",
               "sheet without space");
}

static void random_board(void)
{
    int blocks = 2 + (int)pick(9U);
    clear_board(blocks, 1 + (int)pick(4U));
    unsigned nets = 4U + pick(30U);
    /* The paths of a detail sheet have their own random tests. */
    board.simple = true;
    board.top = (int)pick(3U);
    board.passive = (bool)(pick(4U) == 0U);
    for (int p = 0; p < board.top; ++p) {
        for (int i = 0; i < GATE_PINS; ++i) {
            board.top_nets[p][i] = pick(3U) == 0U ? NO_NET : (int)pick(nets);
        }
    }
    static const char *const papers[] = {NULL, NULL, "A3", "A2", "A0"};
    board.paper = papers[pick(5U)];
    for (int b = 0; b < blocks; ++b) {
        board.order[b] = pick(6U) == 0U ? 1U + pick(5U) : 0U;
        for (int p = 0; p < board.parts; ++p) {
            for (int i = 0; i < GATE_PINS; ++i) {
                bool supply = (bool)(i == 3 || i == 7);
                board.nets[b][p][i] = supply ? 100 + i
                    : pick(3U) == 0U ? NO_NET : (int)pick(nets);
            }
        }
    }
}

/* Random connections. The harness reads the files back and compares the nets,
 * and the layout refuses a contact, so the result here is one of the two
 * permitted ones. */
static void test_random(TestState *state)
{
    size_t kinds[CP_ROUTE_PAPER + 1] = {0U};
    size_t refused = 0U;
    for (unsigned i = 0U; i < (unsigned)RANDOM_DESIGNS; ++i) {
        char label[40];
        seed = (i + 1U) * 2654435761U;
        random_board();
        (void)snprintf(label, sizeof label, "random design %u", i);
        const char *reason = run_board();
        if (strcmp(reason, "sheet_too_large") == 0 && board.paper != NULL) {
            refused++;
            continue;
        }
        check_text(state, reason, "", label);
        size_t used = harness.store_used;
        (void)memcpy(first_store, harness.store, used);
        check_cond(state, (bool)(root_layout() && paths_complete()
                                 && jumps_named() && texts_unique()), label);
        for (size_t n = 0U; n < harness.design.sheets[0].net_count; ++n) {
            kinds[cp_overview_route(harness.design.sheets[0].net_start + n)]++;
        }
        shuffle(&circuit);
        shuffle(&components);
        write_plan();
        check_text(state, harness_run(), "", label);
        check_cond(state, (bool)(harness.store_used == used
            && memcmp(first_store, harness.store, used) == 0), label);
    }
    check_cond(state, (bool)(refused < (size_t)RANDOM_DESIGNS / 4U),
               "enough random designs");
    for (size_t i = (size_t)CP_ROUTE_STRAIGHT; i <= (size_t)CP_ROUTE_PAPER;
         ++i) {
        check_cond(state, (bool)(kinds[i] > 0U || i == (size_t)CP_ROUTE_LANES),
                   "each kind of path");
    }
    (void)printf("Paths: %zu straight, %zu power, %zu forward, %zu feedback, %zu part, %zu rows, %zu lanes, %zu paper, %zu designs refused\n",
                 kinds[1], kinds[2], kinds[3], kinds[4], kinds[5], kinds[6],
                 kinds[7], kinds[8], refused);
}

static void test_calls(TestState *state)
{
    CpSchematic *d = &harness.design;
    CpSchemError *e = &harness.error;
    check_cond(state, (bool)(motor() && harness_model()), "calls model");
    check_cond(state, (bool)(!cp_layout_overview(NULL, 0U, &first_layout, e)
        && !cp_layout_overview(d, 0U, NULL, e)
        && !cp_layout_overview(d, 0U, &first_layout, NULL)
        && !cp_layout_overview(d, d->sheet_count, &first_layout, e)
        && !cp_overview_build(NULL, 0U, &model, e)
        && !cp_overview_build(d, d->sheet_count, &model, e)
        && !cp_schem_join_overview(NULL, &harness.plan, e)), "invalid calls");
    check_cond(state, cp_overview_build(d, 0U, &model, e), "build");
    check_cond(state, (bool)(model.block_count == 6U && model.order_complete),
               "blocks of the motor");
}

int main(void)
{
    TestState state = {0, 0};
    test_plan(&state);
    test_reused_parent(&state);
    test_default_style(&state);
    test_motor(&state);
    test_supply_sides(&state);
    test_lanes(&state);
    test_motor_texts(&state);
    test_motor_marks(&state);
    test_stated_order(&state);
    test_papers(&state);
    test_changes(&state);
    test_chain(&state);
    test_rows(&state);
    test_top_parts(&state);
    test_row_feedback(&state);
    test_long_words(&state);
    test_wide_parts(&state);
    test_moved_zones(&state);
    test_part_rows(&state);
    test_long_references(&state);
    test_outputs(&state);
    test_twin_ports(&state);
    test_supply_port(&state);
    test_word_names(&state);
    test_long_path(&state);
    test_reused_names(&state);
    test_limits(&state);
    test_many_ends(&state);
    test_lane_limit(&state);
    test_order_budget(&state);
    test_too_large(&state);
    test_random(&state);
    test_calls(&state);
    (void)printf("%s: %d checks, %d failures\n",
                 state.failures == 0 ? "PASS" : "FAIL", state.checks,
                 state.failures);
    return state.failures == 0 ? 0 : 1;
}
