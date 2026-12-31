/* The signal paths of the detail style with small circuits: the direction of a
 * signal, gain stages, ports, equal channels and the limits of a path. The
 * working directory is the repository root. */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "schem_harness.h"
#include "../src/schem_layout_parts.h"

enum { JOINT = 40, LOOP = 41, LEFT = 180, RIGHT = 0 };

/* nets has one name for each pin, and "-" for an open pin. A name of a part that
 * starts with J is on the root sheet, and its nets are the ports of the sheet
 * with the other parts. */
typedef struct {
    const char *name;
    const char *part;
    const char *nets;
} Part;

static const struct {
    const char *part;
    const char *record;
    const char *units;
} kinds[] = {
    {"r", "resistor.json", NULL},
    {"c", "capacitor.json", NULL},
    {"h", "header.json", NULL},
    {"tp", "test-point.json", NULL},
    {"reg", "mcp1700-sot23.json", NULL},
    {"adj", "adjustable-regulator.json", NULL},
    {"adj3", "adjustable-regulator-3.json", NULL}, {"lamp", "lamp.json", NULL},
    {"gate", "open-drain-gate.json", NULL}, {"h4", "connector-4.json", NULL},
    {"sensor", "no-stock-sensor.json", NULL},
    {"driver", "driver.json",
     "{\"unit\":1,\"pins\":[1,2,5,6,7]},{\"unit\":2,\"pins\":[3,4]}"},
    {"amp", "lm358-soic8.json",
     "{\"unit\":1,\"pins\":[1,2,3]},{\"unit\":2,\"pins\":[5,6,7]},{\"unit\":3,\"pins\":[4,8]}"}};

static int failures;
static int checks;
static const char *circuit_name = "";
static char known_nets[4096];

#define ADD(out, ...) \
    (void)snprintf(&(out)[strlen(out)], \
                   (size_t)HARNESS_TEXT_CAP - strlen(out), __VA_ARGS__)

static void check_cond(bool condition, const char *label) // NOLINT(bugprone-easily-swappable-parameters)
{
    checks++;
    if (!condition) {
        failures++;
        (void)fprintf(stderr, "FAIL %s: %s (%s %s)\n", circuit_name, label,
                      harness.error.error.reason, harness.error.subject);
    }
}

/* Circuits */

static size_t kind_of(const Part *part)
{
    size_t i = 0U;
    while (strcmp(kinds[i].part, part->part) != 0) {
        i++;
    }
    return i;
}

static void add_net(const char *net)
{
    char needle[40];
    (void)snprintf(needle, sizeof needle, " %s ", net);
    if (strstr(known_nets, needle) == NULL) {
        (void)snprintf(&known_nets[strlen(known_nets)],
                       sizeof known_nets - strlen(known_nets), "%s", needle);
        ADD(harness.circuit_text, ",{\"type\":\"source_net\","
            "\"source_net_id\":\"n_%s\",\"name\":\"%s\","
            "\"member_source_group_ids\":[]}", net, net);
    }
}

static void add_pins(const Part *part, char *marks, size_t cap)
{
    char *text = harness.circuit_text;
    const char *at = part->nets;
    char net[32];
    int used = 0;
    for (int pin = 1; sscanf(at, "%31s%n", net, &used) == 1; ++pin) {
        at = &at[used];
        ADD(text, ",{\"type\":\"source_port\",\"source_port_id\":\"%s_%d\","
            "\"source_component_id\":\"%s\",\"name\":\"pin%d\",\"pin_number\":%d}",
            part->name, pin, part->name, pin, pin);
        if (strcmp(net, "-") == 0) {
            (void)snprintf(&marks[strlen(marks)], cap - strlen(marks),
                           "%s\"%s_%d\"", marks[0] == '\0' ? "" : ",",
                           part->name, pin);
            continue;
        }
        add_net(net);
        ADD(text, ",{\"type\":\"source_trace\",\"source_trace_id\":\"t_%s_%d\","
            "\"connected_source_port_ids\":[\"%s_%d\"],"
            "\"connected_source_net_ids\":[\"n_%s\"]}", part->name, pin,
            part->name, pin, net);
    }
}

static void add_part(const Part *part, bool first, char *marks, size_t cap)
{
    const char *units = kinds[kind_of(part)].units;
    ADD(harness.circuit_text, ",{\"type\":\"source_component\","
        "\"source_component_id\":\"%s\",\"name\":\"%s\",\"ftype\":\"simple_chip\","
        "\"source_group_id\":\"%s\"%s}", part->name, part->name,
        part->name[0] == 'J' ? "g" : "g_s",
        units == NULL ? "" : strcmp(part->part, "amp") == 0
            ? ",\"unit_count\":3" : ",\"unit_count\":2");
    if (units != NULL) {
        ADD(harness.circuit_text, ",{\"type\":\"copperline_unit_mapping\","
            "\"source_component_id\":\"%s\",\"units\":[%s]}", part->name, units);
    }
    add_pins(part, marks, cap);
    ADD(harness.plan_text, "%s{\"component\":\"%s\",\"part\":\"%s\",\"fitted\":true}",
        first ? "" : ",", part->name, part->part);
}

/* layout has more members of the layout of the sheet. */
static void make_texts(const Part *parts, const char *layout) // NOLINT(bugprone-easily-swappable-parameters)
{
    static char marks[4096];
    marks[0] = '\0';
    known_nets[0] = '\0';
    (void)snprintf(harness.circuit_text, HARNESS_TEXT_CAP,
        "[{\"type\":\"source_board\",\"source_board_id\":\"b\",\"name\":\"board\"},"
        "{\"type\":\"source_group\",\"source_group_id\":\"g\",\"name\":\"board\"},"
        "{\"type\":\"source_group\",\"source_group_id\":\"g_s\",\"name\":\"S\","
        "\"parent_source_group_id\":\"g\"}");
    (void)snprintf(harness.plan_text, HARNESS_TEXT_CAP,
        "{\"schema\":\"copperline.schematic-plan.v1\",\"project\":\"path\","
        "\"circuit\":\"c.json\",\"parts\":[");
    bool comma = false;
    for (size_t k = 0U; k < sizeof kinds / sizeof kinds[0]; ++k) {
        size_t i = 0U;
        while (parts[i].name != NULL && kind_of(&parts[i]) != k) {
            i++;
        }
        if (parts[i].name != NULL) {
            ADD(harness.plan_text, "%s{\"id\":\"%s\",\"record\":\"%s\"}",
                comma ? "," : "", kinds[k].part, kinds[k].record);
            comma = true;
        }
    }
    ADD(harness.plan_text, "],\"components\":[");
    for (size_t i = 0U; parts[i].name != NULL; ++i) {
        add_part(&parts[i], i == 0U, marks, sizeof marks);
    }
    ADD(harness.circuit_text, "]");
    ADD(harness.plan_text, "],\"sheets\":[{\"file\":\"s\",\"title\":\"S\","
        "\"instances\":[\"/S\"]}],\"layouts\":[{\"sheet\":\"s\",\"style\":\"detail\"%s}],"
        "\"no_connects\":[%s],\"power_flags\":[\"V5\",\"GND\"]}", layout, marks);
}

/* Sheets */

static size_t sheet_index(void)
{
    size_t i = 0U;
    while (i + 1U < harness.design.sheet_count
           && strcmp(harness.design.sheets[i].file, "s.kicad_sch") != 0) {
        i++;
    }
    return i;
}

static bool same_net(size_t net, const char *name)
{
    return (bool)(strcmp(harness.design.nets[net].name, name) == 0);
}

static size_t count_items(CpItemKind kind, size_t index, unsigned unit) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpLayout *l = &harness.layout;
    size_t count = 0U;
    for (size_t i = 0U; i < l->item_count; ++i) {
        count += l->items[i].kind == kind && l->items[i].index == index
            && (kind != CP_ITEM_UNIT || l->items[i].unit == unit) ? 1U : 0U;
    }
    return count;
}

/* Each unit and each port of the sheet is on it once. */
static bool drawn_once(size_t sheet)
{
    const CpSchematic *d = &harness.design;
    const CpSchemSheet *s = &d->sheets[sheet];
    bool good = true;
    for (size_t i = 0U; i < d->graph.component_count; ++i) {
        const unsigned units = d->components[i].instance == s->first
            ? d->parts[d->components[i].part].unit_count : 0U;
        for (unsigned u = 1U; u <= units; ++u) {
            good = (bool)(good && count_items(CP_ITEM_UNIT, i, u) == 1U);
        }
    }
    for (size_t i = 0U; i < s->net_count; ++i) {
        const size_t net = s->net_start + i;
        const size_t want = d->nets[net].port ? 1U : 0U;
        good = (bool)(good && count_items(CP_ITEM_PORT, net, 0U) == want);
    }
    return good;
}

/* The drawing rules of a path that cp_layout_check does not have */

static CpSchemBox line_of(const CpLayoutWire *w)
{
    const CpSchemBox box = {w->x1 < w->x2 ? w->x1 : w->x2,
        w->y1 < w->y2 ? w->y1 : w->y2, w->x1 < w->x2 ? w->x2 : w->x1,
        w->y1 < w->y2 ? w->y2 : w->y1};
    return box;
}

static bool touch(const CpSchemBox *a, const CpSchemBox *b)
{
    return (bool)(a->left <= b->right && b->left <= a->right
                  && a->top <= b->bottom && b->top <= a->bottom);
}

/* No wire and no other body is on the body of a unit or on its edge. Only the
 * wire of its own pin can start there. */
static bool bodies_clear(void)
{
    const CpLayout *l = &harness.layout;
    for (size_t i = 0U; i < l->item_count; ++i) {
        const CpSchemBox body = cp_layout_body_box(&harness.design,
                                                   &l->items[i]);
        if (l->items[i].kind != CP_ITEM_UNIT) {
            continue;
        }
        for (size_t k = 0U; k < l->wire_count; ++k) {
            const CpSchemBox line = line_of(&l->wires[k]);
            const bool own = (bool)(l->wires[k].owner.item == i
                                    && l->wires[k].owner.part == 0U);
            if (!own && touch(&line, &body)) {
                return false;
            }
        }
        for (size_t k = 0U; k < i; ++k) {
            const CpSchemBox other = cp_layout_body_box(&harness.design,
                                                        &l->items[k]);
            if (l->items[k].kind == CP_ITEM_UNIT && touch(&other, &body)) {
                return false;
            }
        }
    }
    return true;
}

/* Mark the wires of one piece. */
static void find_piece(const CpLayoutLabel *from, bool *piece)
{
    const CpLayout *l = &harness.layout;
    const CpSchemBox at = {from->x, from->y, from->x, from->y};
    bool more = true;
    for (size_t i = 0U; i < l->wire_count; ++i) {
        const CpSchemBox line = line_of(&l->wires[i]);
        piece[i] = touch(&line, &at);
    }
    while (more) {
        more = false;
        for (size_t i = 0U; i < l->wire_count * l->wire_count; ++i) {
            const size_t a = i / l->wire_count;
            const size_t b = i % l->wire_count;
            const CpSchemBox lines[2] = {line_of(&l->wires[a]),
                                         line_of(&l->wires[b])};
            if (piece[a] && !piece[b] && cp_layout_owner_net(&harness.design,
                    sheet_index(), l, &l->wires[a].owner)
                    == cp_layout_owner_net(&harness.design, sheet_index(), l,
                                           &l->wires[b].owner)
                && touch(&lines[0], &lines[1])) {
                piece[b] = true;
                more = true;
            }
        }
    }
}

/* A signal has not more than one name on one piece. */
static bool one_name(void)
{
    static bool piece[CP_LAYOUT_MAX_WIRES];
    const CpLayout *l = &harness.layout;
    for (size_t i = 0U; i < l->label_count; ++i) {
        const CpLayoutLabel *name = &l->labels[i];
        if (name->port || harness.design.nets[name->net].power_flag) {
            continue;
        }
        find_piece(name, piece);
        for (size_t k = 0U; k < l->label_count * l->wire_count; ++k) {
            const CpLayoutLabel *other = &l->labels[k / l->wire_count];
            const CpSchemBox at = {other->x, other->y, other->x, other->y};
            const CpSchemBox line = line_of(&l->wires[k % l->wire_count]);
            if (other != name && !other->port && other->net == name->net
                && piece[k % l->wire_count] && touch(&line, &at)) {
                return false;
            }
        }
    }
    return true;
}

static bool holds_point(int64_t x, int64_t y, size_t wire) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSchematic *d = &harness.design;
    const CpLayout *l = &harness.layout;
    const CpSchemBox at = {x, y, x, y};
    bool found = false;
    for (size_t i = 0U; i < l->wire_count; ++i) {
        const CpSchemBox line = line_of(&l->wires[i]);
        found = (bool)(found || (i != wire && touch(&line, &at)));
    }
    for (size_t i = 0U; i < l->label_count; ++i) {
        found = (bool)(found || (l->labels[i].x == x && l->labels[i].y == y));
    }
    for (size_t i = 0U; i < l->item_count; ++i) {
        const CpLayoutItem *item = &l->items[i];
        const CpSchemPart *part = item->kind == CP_ITEM_UNIT
            ? &d->parts[d->components[item->index].part] : NULL;
        for (size_t k = 0U; part != NULL && k < part->symbol_pin_count; ++k) {
            const CpSchemSymbolPin *pin =
                &d->symbol_pins[part->symbol_pin_start + k];
            found = (bool)(found || (item->x + pin->x == x
                                     && item->y - pin->y == y));
        }
    }
    return found;
}

/* The number of the wires and the pins that go away from the point. */
static size_t arms_at(int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSchematic *d = &harness.design;
    const CpLayout *l = &harness.layout;
    const CpSchemBox at = {x, y, x, y};
    size_t arms = 0U;
    for (size_t i = 0U; i < l->wire_count; ++i) {
        const CpLayoutWire *w = &l->wires[i];
        const CpSchemBox line = line_of(w);
        const bool end = (bool)((w->x1 == x && w->y1 == y)
                                || (w->x2 == x && w->y2 == y));
        arms += end ? 1U : touch(&line, &at) ? 2U : 0U;
    }
    for (size_t i = 0U; i < l->item_count; ++i) {
        const CpLayoutItem *item = &l->items[i];
        const CpSchemPart *part = item->kind == CP_ITEM_UNIT
            ? &d->parts[d->components[item->index].part] : NULL;
        for (size_t k = 0U; part != NULL && k < part->symbol_pin_count; ++k) {
            const CpSchemSymbolPin *pin =
                &d->symbol_pins[part->symbol_pin_start + k];
            arms += item->x + pin->x == x && item->y - pin->y == y ? 1U : 0U;
        }
    }
    return arms;
}

/* A dot shows that three or more wires meet, and it is there one time. */
static bool dots_join(void)
{
    const CpLayout *l = &harness.layout;
    for (size_t i = 0U; i < l->junction_count; ++i) {
        const CpLayoutPoint *dot = &l->junctions[i];
        if (arms_at(dot->x, dot->y) < 3U) {
            return false;
        }
        for (size_t k = 0U; k < i; ++k) {
            if (l->junctions[k].x == dot->x && l->junctions[k].y == dot->y) {
                return false;
            }
        }
    }
    return true;
}

/* Each end of a wire holds a pin, a name or another wire. */
static bool ends_hold(void)
{
    const CpLayout *l = &harness.layout;
    for (size_t i = 0U; i < l->wire_count; ++i) {
        const CpLayoutWire *w = &l->wires[i];
        if (!holds_point(w->x1, w->y1, i) || !holds_point(w->x2, w->y2, i)) {
            return false;
        }
    }
    return true;
}

/* Generate the circuit, read it back, and keep the layout of the sheet. */
static bool draw(const char *name, const Part *parts, const char *layout) // NOLINT(bugprone-easily-swappable-parameters)
{
    circuit_name = name;
    make_texts(parts, layout);
    const char *reason = harness_run();
    const bool good = (bool)(reason[0] == '\0'
        && cp_layout_sheet(&harness.design, sheet_index(), &harness.layout,
                           &harness.error));
    check_cond(good, reason[0] == '\0' ? "layout" : reason);
    check_cond((bool)(good && drawn_once(sheet_index())),
               "each unit and each port once");
    check_cond((bool)(good && bodies_clear()), "free bodies");
    check_cond((bool)(good && one_name()), "one name on each piece");
    check_cond((bool)(good && ends_hold()), "no loose wire");
    check_cond((bool)(good && dots_join()), "a dot joins wires");
    return good;
}

static size_t wires_of(unsigned part)
{
    const CpLayout *l = &harness.layout;
    size_t count = 0U;
    for (size_t i = 0U; i < l->wire_count; ++i) {
        count += l->wires[i].owner.part == part ? 1U : 0U;
    }
    return count;
}

/* The pieces of a net: each one has a name. The name of a port is not for a
 * piece. */
static size_t names_of(const char *net)
{
    size_t count = 0U;
    for (size_t i = 0U; i < harness.layout.label_count; ++i) {
        const CpLayoutLabel *label = &harness.layout.labels[i];
        count += !label->port && same_net(label->net, net) ? 1U : 0U;
    }
    return count;
}

static const CpLayoutItem *unit_of(const char *name, unsigned unit)
{
    static const CpLayoutItem none = {0};
    const CpLayout *l = &harness.layout;
    for (size_t i = 0U; i < l->item_count; ++i) {
        const CpLayoutItem *item = &l->items[i];
        if (item->kind == CP_ITEM_UNIT && item->unit == unit
            && strcmp(harness.design.components[item->index].reference, name)
                == 0) {
            return item;
        }
    }
    return &none;
}

/* The label of a port, with an x of zero if it is not at this end of a path. A
 * port in the section of the free ports does not count. */
static CpLayoutLabel port_at(const char *net, unsigned angle)
{
    CpLayoutLabel none = {{0U, 0U, 0U}, 0U, 0, 0, 0U, false};
    const CpLayout *l = &harness.layout;
    CpLayoutText free_ports;
    (void)memset(&free_ports, 0, sizeof free_ports);
    free_ports.x = INT64_MAX;
    for (size_t i = 0U; i < l->text_count; ++i) {
        free_ports = strcmp(l->texts[i].text, "Interface") == 0 ? l->texts[i]
                                                                : free_ports;
    }
    for (size_t i = 0U; i < l->label_count; ++i) {
        const CpLayoutLabel *label = &l->labels[i];
        if (label->port && label->angle == angle && same_net(label->net, net)
            && (label->x < free_ports.x || label->y < free_ports.y)) {
            return *label;
        }
    }
    return none;
}

static bool comes_in(const char *net)
{
    return (bool)(port_at(net, LEFT).x > 0 && port_at(net, RIGHT).x == 0);
}

static bool goes_out(const char *net)
{
    return (bool)(port_at(net, RIGHT).x > 0 && port_at(net, LEFT).x == 0);
}

static bool has_text(const char *text)
{
    bool found = false;
    for (size_t i = 0U; i < harness.layout.text_count; ++i) {
        found = (bool)(found
                       || strcmp(harness.layout.texts[i].text, text) == 0);
    }
    return found;
}

/* The second part is below the first one, and so are the two units of U1. */
static bool below(const char *a, const char *b)
{
    const CpLayoutItem *first = unit_of(a, 1U);
    const CpLayoutItem *second = unit_of(b, 1U);
    return (bool)(first->x > 0 && first->x == second->x
                  && second->y > first->y
                  && unit_of("U1", 1U)->x == unit_of("U1", 2U)->x
                  && unit_of("U1", 2U)->y > unit_of("U1", 1U)->y);
}

/* Tests */

/* Two comparators share one port. The port is in one path, and the other unit
 * has a label. */
static void test_shared_port(void)
{
    static const Part parts[] = {
        {"J1", "h", "REF SENSE1 SENSE2 OUT1 OUT2 V5 GND -"},
        {"U1", "amp", "OUT1 REF SENSE1 GND SENSE2 REF OUT2 V5"},
        {NULL, NULL, NULL}};
    (void)draw("shared port", parts, "");
    check_cond((bool)(comes_in("REF") && comes_in("SENSE1")
                      && comes_in("SENSE2")), "inputs at the left");
    check_cond((bool)(goes_out("OUT1") && goes_out("OUT2")),
               "outputs at the right");
}

/* The resistors that set the gain are after the amplifier in each channel, for
 * each order of the pins of the unit. */
static void test_gain(void)
{
    static const Part direct[] = {
        {"J1", "h", "IN1 IN2 OUT1 OUT2 V5 GND - -"},
        {"R1", "r", "OUT1 FB1"}, {"R2", "r", "FB1 GND"},
        {"R3", "r", "OUT2 FB2"}, {"R4", "r", "FB2 GND"},
        {"U1", "amp", "OUT1 FB1 IN1 GND IN2 FB2 OUT2 V5"},
        {NULL, NULL, NULL}};
    static const Part filtered[] = {
        {"J1", "h", "IN1 IN2 OUT1 OUT2 V5 GND - -"},
        {"R1", "r", "IN1 F1"}, {"C1", "c", "F1 GND"},
        {"R2", "r", "OUT1 FB1"}, {"R3", "r", "FB1 GND"},
        {"R4", "r", "IN2 F2"}, {"C2", "c", "F2 GND"},
        {"R5", "r", "OUT2 FB2"}, {"R6", "r", "FB2 GND"},
        {"U1", "amp", "OUT1 FB1 F1 GND F2 FB2 OUT2 V5"},
        {NULL, NULL, NULL}};
    for (int i = 0; i < 2; ++i) {
        (void)draw(i == 0 ? "gain" : "gain with a filter",
                   i == 0 ? direct : filtered, "");
        check_cond((bool)(comes_in("IN1") && comes_in("IN2")), "inputs");
        check_cond((bool)(goes_out("OUT1") && goes_out("OUT2")), "outputs");
        check_cond(wires_of(JOINT) == (i == 0 ? 2U : 4U), "joints");
        check_cond(below("R1", i == 0 ? "R3" : "R4"), "equal channels");
    }
    check_cond((bool)(unit_of("R2", 1U)->x > unit_of("U1", 1U)->x
                      && unit_of("R1", 1U)->x < unit_of("U1", 1U)->x),
               "filter, amplifier, gain");
    check_cond(port_at("OUT1", RIGHT).y == port_at("OUT2", RIGHT).y
                   - (unit_of("U1", 2U)->y - unit_of("U1", 1U)->y),
               "equal outputs");
}

/* The part of the feedback has the first number, but the input comes first. */
static void test_inverting(void)
{
    static const Part parts[] = {
        {"J1", "h", "IN1 IN2 OUT1 OUT2 V5 GND REF -"},
        {"R1", "r", "OUT1 N1"}, {"R2", "r", "IN1 N1"},
        {"R3", "r", "IN2 N2"}, {"R4", "r", "OUT2 N2"},
        {"U1", "amp", "OUT1 N1 REF GND REF N2 OUT2 V5"},
        {NULL, NULL, NULL}};
    (void)draw("inverting amplifiers", parts, "");
    check_cond((bool)(comes_in("IN1") && comes_in("IN2")), "inputs");
    check_cond((bool)(goes_out("OUT1") && goes_out("OUT2")), "outputs");
    check_cond((bool)(below("R2", "R3") && below("R1", "R4")),
               "equal channels");
}

/* An input is never at the right end, also if its part is in the last bank. */
static void test_inputs(void)
{
    static const Part sum[] = {
        {"J1", "h", "IN1 IN2 SUM OUT2 V5 GND A -"},
        {"R1", "r", "A SUM"}, {"R2", "r", "IN2 SUM"},
        {"U1", "amp", "A A IN1 GND GND OUT2 OUT2 V5"},
        {NULL, NULL, NULL}};
    static const Part pull[] = {
        {"J1", "h", "IN1 F1 OUT1 V5 GND - - -"},
        {"R1", "r", "IN1 F1"}, {"C1", "c", "F1 GND"}, {"R2", "r", "IN1 GND"},
        {"U1", "amp", "OUT1 OUT1 GND GND GND X X V5"},
        {NULL, NULL, NULL}};
    (void)draw("sum of two signals", sum, "");
    check_cond((bool)(goes_out("SUM") && goes_out("A") && comes_in("IN1")),
               "ports of the path");
    check_cond((bool)(port_at("IN2", RIGHT).x == 0), "second input");
    check_cond((bool)(port_at("SUM", RIGHT).x == port_at("A", RIGHT).x),
               "ports below each other");
    (void)draw("filter with a pull resistor", pull, "");
    check_cond((bool)(comes_in("IN1") && goes_out("F1")), "ends of the filter");
}

/* An output that goes to another sheet too is not the input of its load. */
static void test_driven_port(void)
{
    static const Part parts[] = {
        {"J1", "h", "IN1 OUT1 OUT2 V5 GND - - -"},
        {"U1", "amp", "OUT1 OUT1 IN1 GND OUT1 OUT2 OUT2 V5"},
        {"U2", "amp", "X X OUT1 GND OUT1 Y Y V5"},
        {NULL, NULL, NULL}};
    static const Part driver[] = {
        {"J1", "h", "IN1 IN2 OUT1 OUT2 SYNC V5 GND -"},
        {"U1", "driver", "IN1 OUT1 IN2 OUT2 V5 SYNC GND"},
        {NULL, NULL, NULL}};
    (void)draw("output with three loads", parts, "");
    check_cond((bool)(port_at("OUT1", LEFT).x == 0), "no input port");
    (void)draw("bidirectional pin at the right side", driver, "");
    check_cond((bool)(comes_in("IN1") && comes_in("IN2")
                      && goes_out("OUT1") && goes_out("OUT2")),
               "ports of the inputs and of the outputs");
    check_cond((bool)(port_at("SYNC", RIGHT).x == 0), "not an output");
}

/* The input or the output goes to more than one column of a bank. */
static void test_wide_banks(void)
{
    static const Part pull[] = {
        {"J1", "h", "IN1 OUT1 V5 GND - - - -"},
        {"R1", "r", "IN1 F1"}, {"C1", "c", "F1 GND"}, {"R2", "r", "IN1 GND"},
        {"U1", "amp", "OUT1 OUT1 F1 GND GND X X V5"},
        {NULL, NULL, NULL}};
    static const Part two[] = {
        {"J1", "h", "IN1 OUT1 FA FB V5 GND - -"},
        {"R1", "r", "OUT1 FA"}, {"C1", "c", "FA GND"},
        {"R2", "r", "OUT1 FB"}, {"C2", "c", "FB V5"},
        {"U1", "amp", "OUT1 OUT1 IN1 GND GND X X V5"},
        {NULL, NULL, NULL}};
    (void)draw("pull resistor at an amplifier", pull, "");
    check_cond((bool)(comes_in("IN1") && goes_out("OUT1")
                      && wires_of(JOINT) == 1U), "path of the input");
    (void)draw("two filters at one output", two, "");
    check_cond((bool)(comes_in("IN1") && goes_out("OUT1") && goes_out("FB")
                      && wires_of(JOINT) == 1U), "path of the output");
}

/* An output with a filter and a load that are not next to each other. The port is
 * at the first name of the net, and the other column keeps its name. */
static void test_split_output(void)
{
    static const char *const ends[] = {"F1 V5", "F1 GND"};
    for (size_t i = 0U; i < 2U; ++i) {
        const Part parts[] = {
            {"J1", "h", "IN1 OUT1 V5 GND - - - -"},
            {"R1", "r", "OUT1 F1"}, {"C1", "c", ends[i]},
            {"R2", "r", "F1 GND"}, {"R3", "r", "OUT1 GND"},
            {"U1", "amp", "OUT1 OUT1 IN1 GND GND X X V5"},
            {NULL, NULL, NULL}};
        (void)draw("output with a filter and a load", parts, "");
        check_cond((bool)(comes_in("IN1") && goes_out("OUT1")
                          && wires_of(JOINT) == 1U), "path of the output");
    }
}

/* The pin numbers of a resistor do not give the direction. */
static void test_turned_parts(void)
{
    static const char *const input[] = {"IN1 F1", "F1 IN1"};
    static const char *const upper[] = {"OUT1 FB1", "FB1 OUT1"};
    static const char *const lower[] = {"FB1 GND", "GND FB1"};
    for (size_t i = 0U; i < 8U; ++i) {
        const Part parts[] = {
            {"J1", "h", "IN1 OUT1 V5 GND - - - -"},
            {"R1", "r", input[i % 2U]}, {"C1", "c", "F1 GND"},
            {"R2", "r", upper[i / 2U % 2U]}, {"R3", "r", lower[i / 4U]},
            {"U1", "amp", "OUT1 FB1 F1 GND GND X X V5"},
            {NULL, NULL, NULL}};
        (void)draw("turned parts", parts, "");
        check_cond((bool)(comes_in("IN1") && goes_out("OUT1")
                          && wires_of(JOINT) == 2U), "one path");
        check_cond((bool)(unit_of("R1", 1U)->x < unit_of("U1", 1U)->x
            && unit_of("R2", 1U)->x > unit_of("U1", 1U)->x), "order");
    }
}

/* The capacitors share the return net, but the signal joins the columns. */
static void test_two_poles(void)
{
    static const Part parts[] = {
        {"J1", "h", "IN1 OUT1 V5 GND - - - -"},
        {"R1", "r", "IN1 F"}, {"C1", "c", "F GND"},
        {"R2", "r", "F G"}, {"C2", "c", "G GND"},
        {"U1", "amp", "OUT1 OUT1 G GND GND X X V5"},
        {NULL, NULL, NULL}};
    (void)draw("filter with two poles", parts, "");
    check_cond((bool)(comes_in("IN1") && goes_out("OUT1")
                      && names_of("F") == 1U
                      && wires_of(JOINT) == 1U), "one connected path");
}

/* A feedback over two amplifiers, and a network with a bridge. */
static void test_long_feedback(void)
{
    static const Part loop[] = {
        {"J1", "h", "IN1 OUT2 REF V5 GND - - -"},
        {"R1", "r", "OUT2 N1"}, {"R2", "r", "IN1 N1"},
        {"R3", "r", "O1 N2"}, {"C1", "c", "N2 GND"},
        {"U1", "amp", "O1 N1 REF GND N2 OUT2 OUT2 V5"},
        {NULL, NULL, NULL}};
    static const Part bridge[] = {
        {"J1", "h", "IN1 OUT1 V5 GND - - - -"},
        {"R1", "r", "OUT1 A"}, {"C1", "c", "A GND"}, {"R2", "r", "A B"},
        {"C2", "c", "B GND"}, {"R3", "r", "OUT1 B"},
        {"U1", "amp", "OUT1 B IN1 GND GND X X V5"},
        {NULL, NULL, NULL}};
    (void)draw("feedback over two amplifiers", loop, "");
    check_cond((bool)(comes_in("IN1") && goes_out("OUT2")
        && wires_of(JOINT) == 3U
        && unit_of("U1", 1U)->x < unit_of("U1", 2U)->x), "input first");
    (void)draw("feedback with a bridge", bridge, "");
    check_cond((bool)(comes_in("IN1") && goes_out("OUT1")), "network last");
}

/* The input goes through its pull resistor and capacitor to the unit. A divider
 * is not an input. */
static void test_shunt(void)
{
    static const Part shunt[] = {
        {"J1", "h", "IN1 OUT1 V5 GND - - - -"},
        {"R1", "r", "IN1 GND"}, {"C1", "c", "IN1 GND"},
        {"U1", "amp", "OUT1 OUT1 IN1 GND GND X X V5"},
        {NULL, NULL, NULL}};
    static const Part divider[] = {
        {"J1", "h", "VR OUT1 V5 GND - - - -"},
        {"R1", "r", "VR V5"}, {"R2", "r", "VR GND"}, {"C1", "c", "VR GND"},
        {"U1", "amp", "OUT1 OUT1 VR GND GND X X V5"},
        {NULL, NULL, NULL}};
    (void)draw("parts from an input to a supply", shunt, "");
    check_cond((bool)(comes_in("IN1") && goes_out("OUT1")
                      && wires_of(JOINT) == 1U), "input through the parts");
    (void)draw("divider before an amplifier", divider, "");
    check_cond((bool)(port_at("VR", LEFT).x == 0 && goes_out("OUT1")
                      && wires_of(JOINT) == 1U), "divider as the source");
}

/* The ports of two adjacent pins have names of different length. */
static void test_name_length(void)
{
    static const char *const pins[] = {"OUT1 REF SENSE1 GND M OUT2 OUT2 V5",
                                       "OUT1 SENSE1 REF GND M OUT2 OUT2 V5"};
    for (size_t i = 0U; i < 2U; ++i) {
        const Part parts[] = {
            {"J1", "h", "REF SENSE1 OUT1 OUT2 X V5 GND -"},
            {"R1", "r", "OUT1 M"}, {"C1", "c", "M GND"},
            {"U1", "amp", pins[i]},
            {NULL, NULL, NULL}};
        (void)draw(i == 0U ? "short name first" : "long name first", parts, "");
        check_cond((bool)(comes_in("REF") && comes_in("SENSE1")
            && port_at("REF", LEFT).x == port_at("SENSE1", LEFT).x
            && wires_of(JOINT) == 2U), "path with both ports");
    }
}

/* Another path is between equal channels, and a block has at most four. */
static void test_rows(void)
{
    static const Part parts[] = {
        {"J1", "h", "IN1 IN2 IN3 IN4 IN5 V5 GND -"},
        {"R1", "r", "IN1 F1"}, {"C1", "c", "F1 GND"},
        {"R2", "r", "IN2 F2"}, {"C2", "c", "F2 GND"},
        {"R3", "r", "IN3 F3"}, {"C3", "c", "F3 GND"},
        {"R4", "r", "IN4 F4"}, {"C4", "c", "F4 GND"},
        {"R5", "r", "IN5 F5"}, {"C5", "c", "F5 GND"},
        {"R8", "r", "V5 VR"}, {"R9", "r", "VR GND"},
        {"U1", "amp", "O1 O1 F1 GND VR VB VB V5"},
        {"U2", "amp", "O2 O2 F2 GND F3 O3 O3 V5"},
        {"U3", "amp", "O4 O4 F4 GND F5 O5 O5 V5"},
        {NULL, NULL, NULL}};
    (void)draw("five channels and a reference", parts, "");
    const int64_t x = unit_of("R1", 1U)->x;
    const int64_t step = unit_of("R2", 1U)->y - unit_of("R1", 1U)->y;
    check_cond((bool)(step > 0 && unit_of("R2", 1U)->x == x
        && unit_of("R3", 1U)->x == x && unit_of("R4", 1U)->x == x
        && unit_of("R3", 1U)->y == unit_of("R2", 1U)->y + step
        && unit_of("R4", 1U)->y == unit_of("R3", 1U)->y + step),
        "four channels below each other");
    check_cond((bool)(unit_of("R5", 1U)->x != x), "a new column for the fifth");
}

/* Followers and comparators have the same parts, but not the same function. */
static void test_functions(void)
{
    static const Part parts[] = {
        {"J1", "h", "IN1 IN2 IN3 REF V5 GND - -"},
        {"J2", "h", "O1 O2 O3 P1 P2 P3 V5 GND"},
        {"U1", "amp", "O1 O1 IN1 GND REF P1 X1 V5"},
        {"U2", "amp", "O2 O2 IN2 GND REF P2 X2 V5"},
        {"U3", "amp", "O3 O3 IN3 GND REF P3 X3 V5"},
        {NULL, NULL, NULL}};
    (void)draw("followers and comparators", parts, "");
    for (unsigned u = 1U; u <= 2U; ++u) {
        check_cond((bool)(unit_of("U1", u)->x == unit_of("U2", u)->x
                          && unit_of("U1", u)->x == unit_of("U3", u)->x),
                   "one column for each function");
    }
}

/* A path stays in its group of the plan. */
static void test_group(void)
{
    static const Part parts[] = {
        {"J1", "h", "IN1 OUT1 V5 GND - - - -"},
        {"R1", "r", "IN1 F1"}, {"C1", "c", "F1 GND"},
        {"U1", "amp", "OUT1 OUT1 F1 GND GND X X V5"},
        {NULL, NULL, NULL}};
    (void)draw("one group", parts, "");
    check_cond((bool)(wires_of(JOINT) == 1U), "joint without a group");
    (void)draw("two groups", parts, ",\"groups\":[{\"heading\":\"Filter\","
               "\"components\":[\"R1\",\"C1\"]}]");
    check_cond((bool)(wires_of(JOINT) == 0U && comes_in("IN1")
                      && goes_out("OUT1")), "no joint between groups");
}

/* Amplifiers in series, with a resistor before each one. */
static void draw_series(size_t count, const char *layout)
{
    enum { MOST = 4 };
    static char names[2 * MOST][2][160];
    static const Part root = {"J1", "h", "IN V5 GND - - - - -"};
    Part parts[2 * MOST + 2];
    (void)memset(parts, 0, sizeof parts);
    parts[0] = root;
    for (size_t i = 0U; i < count; ++i) {
        char (*r)[160] = names[2U * i];
        char (*u)[160] = names[2U * i + 1U];
        (void)snprintf(r[0], sizeof r[0], "R%zu", i + 1U);
        (void)snprintf(r[1], sizeof r[1], "N%zu M%zu", i, i);
        (void)snprintf(u[0], sizeof u[0], "U%zu", i + 1U);
        (void)snprintf(u[1], sizeof u[1], "N%zu N%zu M%zu GND M%zu P%zu P%zu V5",
                       i + 1U, i + 1U, i, i, i, i);
        const Part resistor = {r[0], "r", r[1]};
        const Part amplifier = {u[0], "amp", u[1]};
        parts[1U + 2U * i] = resistor;
        parts[2U + 2U * i] = amplifier;
    }
    (void)draw(layout, parts, layout);
}

/* A small paper has shorter paths, then single stages, and at the end no
 * paths. */
static void test_small_paper(void)
{
    draw_series(4U, ",\"paper\":\"A2\"");
    check_cond((bool)(wires_of(JOINT) == 7U && wires_of(LOOP) == 8U),
               "long path");
    draw_series(4U, ",\"paper\":\"A3\"");
    check_cond((bool)(wires_of(JOINT) == 0U && wires_of(LOOP) == 8U
                      && has_text("Signal paths")), "single stages");
    static const Part two[] = {
        {"J1", "h", "SENSE1A DRIVE1A SENSE1B DRIVE1B V5 GND - -"},
        {"J2", "h", "SENSE2A DRIVE2A SENSE2B DRIVE2B V5 GND - -"},
        {"U1", "amp", "DRIVE1A DRIVE1A SENSE1A GND SENSE1B DRIVE1B DRIVE1B V5"},
        {"U2", "amp", "DRIVE2A DRIVE2A SENSE2A GND SENSE2B DRIVE2B DRIVE2B V5"},
        {NULL, NULL, NULL}};
    (void)draw("two amplifiers", two, "");
    check_cond((bool)(wires_of(LOOP) == 4U), "paths on a larger paper");
    (void)draw("two amplifiers on A4", two, ",\"paper\":\"A4\"");
    check_cond((bool)(wires_of(JOINT) == 0U && wires_of(LOOP) == 0U
                      && !has_text("Signal paths")), "no paths");
}

/* Random circuits */

enum { RANDOM_PARTS = 14, RANDOM_MORE = 5, RANDOM_NETS = 9, RANDOM_PORTS = 6, ROUNDS = 100 };

static unsigned seed;

static unsigned pick(unsigned count)
{
    seed = seed * 1103515245U + 12345U;
    return (seed >> 16U) % count;
}

/* A supply, or one of the nets. */
static const char *pick_net(void)
{
    static const char *const nets[RANDOM_NETS + 2] = {"N0", "N1", "NET_2",
        "N3", "NET_NUMBER_4", "N5", "N6", "N7", "N8", "GND", "V5"};
    const unsigned at = pick((unsigned)RANDOM_NETS + 4U);
    return nets[at < (unsigned)RANDOM_NETS + 2U ? at
                                                : (unsigned)RANDOM_NETS];
}

static void make_amplifier(char *nets, size_t cap)
{
    const char *const out[2] = {pick_net(), pick_net()};
    const bool follows[2] = {(bool)(pick(3U) == 0U), (bool)(pick(3U) == 0U)};
    (void)snprintf(nets, cap, "%s %s %s GND %s %s %s V5", out[0],
                   follows[0] ? out[0] : pick_net(), pick_net(), pick_net(),
                   follows[1] ? out[1] : pick_net(), out[1]);
}

static void make_passive(char *nets, size_t cap)
{
    const char *const first = pick_net();
    const char *second = pick_net();
    while (strcmp(first, second) == 0) {
        second = pick_net();
    }
    (void)snprintf(nets, cap, "%s %s", first, second);
}

/* The first nets can be ports. */
static void make_ports(char *nets, size_t cap)
{
    static const char *const names[RANDOM_PORTS] = {"N0", "N1", "NET_2", "N3",
                                                    "NET_NUMBER_4", "N5"};
    (void)snprintf(nets, cap, "V5 GND");
    for (size_t i = 0U; i < (size_t)RANDOM_PORTS; ++i) {
        (void)snprintf(&nets[strlen(nets)], cap - strlen(nets), " %s",
                       pick(2U) == 0U ? "-" : names[i]);
    }
}

static bool on_output(const Part *parts, const char *net)
{
    bool found = false;
    for (size_t i = 0U; parts[i].name != NULL; ++i) {
        char nets[8][32];
        if (strcmp(parts[i].part, "amp") == 0
            && sscanf(parts[i].nets, "%31s %31s %31s %31s %31s %31s %31s",
                      nets[0], nets[1], nets[2], nets[3], nets[4], nets[5],
                      nets[6]) == 7) {
            found = (bool)(found || strcmp(nets[0], net) == 0
                           || strcmp(nets[6], net) == 0);
        }
    }
    return found;
}

/* No output comes in at the left end of a path. */
static bool outputs_leave(const Part *parts)
{
    const CpLayout *l = &harness.layout;
    for (size_t i = 0U; i < l->label_count; ++i) {
        const char *net = harness.design.nets[l->labels[i].net].name;
        if (l->labels[i].port && on_output(parts, net)
            && port_at(net, LEFT).x > 0) {
            return false;
        }
    }
    return true;
}

/* A connector, a test point or another device. */
static const char *make_other(char *nets, size_t cap)
{
    static const struct {
        const char *part;
        const char *nets;
    } others[] = {
        {"tp", "%s"}, {"h", "%s %s %s %s GND V5 - -"},
        {"sensor", "%s %s %s GND %s - GND V5"},
        {"driver", "%s %s %s %s V5 - GND"}, {"reg", "GND V5 %s"},
        {"adj", "%s GND %s V5"}, {"gate", "%s %s GND V5"},
        {"adj3", "%s V5 %s"}, {"lamp", "%s %s"},
        {"h4", "%s %s GND %s"}};
    const size_t kind = pick((unsigned)(sizeof others / sizeof others[0]));
    const char *at = others[kind].nets;
    nets[0] = '\0';
    while (*at != '\0') {
        const size_t used = strlen(nets);
        const bool net = (bool)(*at == '%');
        (void)snprintf(&nets[used], cap - used, "%.*s", net ? 32 : 1,
                       net ? pick_net() : at);
        at = net ? &at[2] : &at[1];
    }
    return others[kind].part;
}

/* Half of the circuits have a group with some parts. */
static void make_group(const Part *parts, size_t count, char *out, size_t cap)
{
    out[0] = '\0';
    if (count < 4U || pick(2U) == 0U) {
        return;
    }
    (void)snprintf(out, cap, ",\"groups\":[{\"heading\":\"G\","
                   "\"components\":[\"%s\"", parts[count - 1U].name);
    for (size_t i = 1U; i + 1U < count; ++i) {
        if (pick(3U) == 0U) {
            (void)snprintf(&out[strlen(out)], cap - strlen(out), ",\"%s\"",
                           parts[i].name);
        }
    }
    (void)snprintf(&out[strlen(out)], cap - strlen(out), "]}]");
}

static void name_part(char *name, size_t cap, const char *kind, size_t number)
{
    const char *letters = strcmp(kind, "tp") == 0 ? "TP"
        : strcmp(kind, "r") == 0 || strcmp(kind, "c") == 0 ? "R"
        : kind[0] != 'h' ? "U" : number == 1U ? "J" : "CN";
    (void)snprintf(name, cap, "%s%zu", letters, number);
}

/* Each circuit gives a drawing that keeps its nets, for each order of the pins
 * and each place of the ports. */
static void test_random(unsigned first, unsigned rounds) // NOLINT(bugprone-easily-swappable-parameters)
{
    enum { MOST = RANDOM_PARTS + RANDOM_MORE };
    static char texts[MOST][2][160];
    static char layout[512];
    size_t joints = 0U;
    for (unsigned round = first; round - first < rounds; ++round) {
        Part parts[MOST + 1];
        (void)memset(parts, 0, sizeof parts);
        seed = round * 7919U + 1U;
        const size_t amplifiers = 1U + pick(3U);
        const size_t passives = 1U + amplifiers + 2U
            + pick((unsigned)RANDOM_PARTS - 2U - (unsigned)amplifiers);
        const size_t count = passives + pick((unsigned)RANDOM_MORE + 1U);
        for (size_t i = 0U; i < count; ++i) {
            const char *kind = i == 0U ? "h" : i <= amplifiers ? "amp"
                : pick(3U) == 0U ? "c" : "r";
            if (i == 0U) {
                make_ports(texts[i][1], sizeof texts[i][1]);
            } else if (i <= amplifiers) {
                make_amplifier(texts[i][1], sizeof texts[i][1]);
            } else if (i < passives) {
                make_passive(texts[i][1], sizeof texts[i][1]);
            } else {
                kind = make_other(texts[i][1], sizeof texts[i][1]);
            }
            name_part(texts[i][0], sizeof texts[i][0], kind, i + 1U);
            const Part part = {texts[i][0], kind, texts[i][1]};
            parts[i] = part;
        }
        char name[32];
        (void)snprintf(name, sizeof name, "random circuit %u", round);
        make_group(parts, count, layout, sizeof layout);
        (void)draw(name, parts, layout);
        check_cond(outputs_leave(parts), "output at the left end");
        joints += wires_of(JOINT);
    }
    circuit_name = "random circuits";
    check_cond((bool)(joints > (size_t)rounds / 2U), "joints");
}

/* The heading names the supply pins only if they are there. */
static void test_supply_heading(void)
{
    static const Part apart[] = {
        {"J1", "h", "IN1 OUT1 V5 GND - - - -"},
        {"C1", "c", "V5 GND"},
        {"U1", "amp", "OUT1 OUT1 IN1 GND GND X X V5"},
        {NULL, NULL, NULL}};
    static const Part together[] = {
        {"J1", "h", "CS1 CS2 SCK V5 GND - - -"},
        {"R1", "r", "M1 M2"}, {"C2", "c", "M2 GND"}, {"C1", "c", "V5 GND"},
        {"U1", "sensor", "CS1 M1 - GND CS2 SCK GND V5"},
        {NULL, NULL, NULL}};
    (void)draw("supply unit", apart, "");
    check_cond(has_text("Supply pins and bypass"), "heading with supply pins");
    (void)draw("supply pins in the only unit", together, "");
    check_cond((bool)(has_text("Signal paths") && has_text("Supply bypass")
                      && !has_text("Supply pins and bypass")),
               "heading without supply pins");
}

/* A pull resistor, a test point and a connector hang on the wires of the path,
 * and each net has its name once. */
static void test_side_parts(void)
{
    static const Part parts[] = {
        {"J1", "h", "IN1 OUT1 V5 GND - - - -"},
        {"R1", "r", "IN1 F1"}, {"C1", "c", "F1 GND"},
        {"R2", "r", "OUT1 V5"}, {"TP1", "tp", "F1"}, {"TP2", "tp", "OUT1"},
        {"U1", "amp", "OUT1 OUT1 F1 GND GND X X V5"},
        {NULL, NULL, NULL}};
    static const Part terminals[] = {
        {"J1", "h", "OUT1 V5 GND - - - - -"},
        {"CN1", "h", "S1 GND - - - - - -"},
        {"R1", "r", "S1 F1"}, {"C1", "c", "F1 GND"},
        {"U1", "amp", "OUT1 OUT1 F1 GND GND X X V5"},
        {NULL, NULL, NULL}};
    (void)draw("parts at the side", parts, "");
    check_cond((bool)(comes_in("IN1") && goes_out("OUT1")
        && names_of("IN1") == 1U && names_of("OUT1") == 1U
        && names_of("F1") == 1U), "one name for each net");
    check_cond((bool)(!has_text("Bias") && !has_text("Test points")),
               "no section without parts");
    (void)draw("connector at the input", terminals, "");
    check_cond((bool)(names_of("S1") == 1U && names_of("F1") == 1U
        && goes_out("OUT1") && !has_text("Connectors")
        && unit_of("CN1", 1U)->x < unit_of("U1", 1U)->x),
        "wire from the connector");
}

/* A connector of two channels stays in its section, and a part that hangs on two
 * paths too. */
static void test_shared_parts(void)
{
    static const Part parts[] = {
        {"J1", "h", "OUT1 OUT2 V5 GND - - - -"},
        {"CN1", "h", "S1 S2 GND - - - - -"},
        {"R1", "r", "S1 F1"}, {"C1", "c", "F1 GND"},
        {"R2", "r", "S2 F2"}, {"C2", "c", "F2 GND"},
        {"U1", "amp", "OUT1 OUT1 F1 GND F2 OUT2 OUT2 V5"},
        {NULL, NULL, NULL}};
    (void)draw("connector of two channels", parts, "");
    check_cond((bool)(names_of("S1") == 2U && names_of("S2") == 2U
        && has_text("Connectors") && unit_of("R1", 1U)->x
        == unit_of("R2", 1U)->x), "equal channels and a separate connector");
}

/* The ports of a sheet with a connector only are at its pins. */
static void test_connector_ports(void)
{
    static const Part parts[] = {
        {"J1", "h", "A1 LONG_NAME_B A3 V5 GND - - -"},
        {"CN1", "h", "A1 LONG_NAME_B A3 V5 GND - - -"},
        {NULL, NULL, NULL}};
    (void)draw("connector with ports", parts, "");
    check_cond((bool)(names_of("A1") == 1U && names_of("LONG_NAME_B") == 1U
        && names_of("A3") == 1U && comes_in("A1")
        && comes_in("LONG_NAME_B") && comes_in("A3")),
        "a wire from each port to its pin");
}

/* On the sheet of a regulator, its supplies are signals, with their
 * capacitors. */
static void test_regulator(void)
{
    static const Part parts[] = {
        {"J1", "h", "VIN V5 GND - - - - -"},
        {"C1", "c", "VIN GND"}, {"C2", "c", "V5 GND"},
        {"U1", "reg", "GND V5 VIN"},
        {NULL, NULL, NULL}};
    (void)draw("regulator", parts, "");
    check_cond((bool)(names_of("VIN") == 1U && names_of("V5") == 1U
        && comes_in("VIN") && goes_out("V5")
        && unit_of("C1", 1U)->x < unit_of("U1", 1U)->x
        && unit_of("C2", 1U)->x > unit_of("U1", 1U)->x),
        "input, regulator, output");
}

/* The resistors of the gain join the feedback, also with an output that goes to
 * a filter. */
static void test_joined_feedback(void)
{
    static const Part parts[] = {
        {"J1", "h", "IN1 M1 V5 GND - - - -"},
        {"R1", "r", "OUT1 FB1"}, {"R2", "r", "FB1 GND"},
        {"R3", "r", "OUT1 M1"}, {"C1", "c", "M1 GND"},
        {"U1", "amp", "OUT1 FB1 IN1 GND GND X X V5"},
        {NULL, NULL, NULL}};
    (void)draw("gain and an output filter", parts, "");
    check_cond((bool)(names_of("OUT1") == 1U && names_of("FB1") == 1U
        && comes_in("IN1") && goes_out("M1") && names_of("M1") == 1U),
        "one name for each net");
}

/* The regulator with a divider at its output. */
static void test_adjustable_regulator(void)
{
    static const Part parts[] = {
        {"J1", "h", "VIN V5 GND - - - - -"},
        {"C1", "c", "VIN GND"}, {"C2", "c", "V5 GND"},
        {"R1", "r", "V5 FB"}, {"R2", "r", "FB GND"},
        {"R3", "r", "V5 LED"}, {"R4", "r", "LED GND"},
        {"U1", "adj", "VIN GND FB V5"},
        {NULL, NULL, NULL}};
    (void)draw("adjustable regulator", parts, "");
    const int64_t x = unit_of("U1", 1U)->x;
    check_cond((bool)(comes_in("VIN") && goes_out("V5")
        && names_of("V5") == 1U && names_of("FB") == 1U
        && unit_of("R1", 1U)->x > x && unit_of("R2", 1U)->x > x
        && !has_text("Supply bypass")), "divider after the regulator");
}

/* A regulator without a pin at the return net, which is a port. */
static void test_floating_regulator(void)
{
    static const Part parts[] = {
        {"J1", "h", "VIN V5 GND - - - - -"},
        {"U1", "adj3", "FB V5 VIN"},
        {"C1", "c", "VIN GND"}, {"C2", "c", "V5 GND"},
        {"R1", "r", "V5 FB"}, {"R2", "r", "FB GND"},
        {NULL, NULL, NULL}};
    (void)draw("regulator without a return pin", parts, "");
    const int64_t x = unit_of("U1", 1U)->x;
    check_cond((bool)(comes_in("VIN") && goes_out("V5")
        && names_of("FB") == 1U && unit_of("R1", 1U)->x > x
        && unit_of("C1", 1U)->x < x && unit_of("C2", 1U)->x > x
        && !has_text("Supply bypass")), "parts of the regulator");
}

/* An arrow of the lamp goes past the end of its pin. */
static void test_lamp(void)
{
    static const char *const nets[][2] = {
        {"V5 A", "GND A"}, {"A V5", "A GND"}, {"OUT A", "GND A"},
        {"V5 A", "OUT A"}, {"V5 OUT", "GND OUT"}};
    for (size_t i = 0U; i < sizeof nets / sizeof nets[0]; ++i) {
        const Part parts[] = {
            {"J1", "h", "V5 GND IN - - - - -"},
            {"U1", "amp", "OUT OUT IN GND GND X X V5"},
            {"R1", "r", nets[i][0]}, {"D1", "lamp", nets[i][1]},
            {NULL, NULL, NULL}};
        (void)draw("lamp", parts, "");
    }
}

/* A connector with one net at two pins: each piece keeps its name if a wire
 * cannot join them. */
static void test_repeated_net(void)
{
    static const char *const pins[] = {"DRV ALARM GND ALARM",
        "F ALARM V5 ALARM", "GND ALARM GND ALARM", "ALARM GND ALARM GND"};
    static const char *const filters[][2] = {
        {"DRV F", "F GND"}, {"F DRV", "F IN"}};
    for (size_t i = 0U; i < 8U; ++i) {
        const Part parts[] = {
            {"J1", "h", "V5 GND EN REF - - - -"},
            {"U3", "gate", "EN DRV GND V5"},
            {"R7", "r", filters[i / 4U][0]}, {"C3", "c", filters[i / 4U][1]},
            {"U2", "amp", "ALARM REF F GND GND X X V5"},
            {"CN1", "h4", pins[i % 4U]},
            {NULL, NULL, NULL}};
        (void)draw("connector with a net at two pins", parts, "");
    }
}

/* The input of a unit in another group, and a connector with the same net. The
 * bank has no input, so its first column gives no distance for the port. */
static void test_port_of_connector(void)
{
    static const char *const turned[] = {"IN F", "F IN"};
    for (size_t i = 0U; i < 2U; ++i) {
        const Part parts[] = {
            {"J1", "h", "IN OUT V5 GND - - - -"},
            {"CN1", "h", "IN GND - - - - - -"},
            {"R1", "r", turned[i]}, {"C1", "c", "F GND"},
            {"U1", "amp", "OUT OUT F GND GND X X V5"},
            {"U2", "sensor", "IN A - GND V5 V5 GND V5"},
            {NULL, NULL, NULL}};
        (void)draw("port of a connector", parts,
                   ",\"groups\":[{\"heading\":\"Sensor\","
                   "\"components\":[\"U2\"]}]");
    }
}

/* Test points between units with high bodies. */
static void test_high_bodies(void)
{
    static const Part parts[] = {
        {"J1", "h", "A Y V5 GND EN - - -"},
        {"U1", "sensor", "A N1 - GND EN EN GND V5"},
        {"U2", "sensor", "N1 N2 - GND EN EN GND V5"},
        {"U3", "sensor", "N2 Y - GND EN EN GND V5"},
        {"TP1", "tp", "N1"}, {"TP2", "tp", "N2"}, {"TP3", "tp", "Y"},
        {NULL, NULL, NULL}};
    static const Part supply[] = {
        {"J1", "h", "VIN V5 GND - - - - -"},
        {"C1", "c", "VIN GND"}, {"C2", "c", "V5 GND"},
        {"CN1", "h", "V5 - VIN VIN - - - -"},
        {"TP1", "tp", "GND"}, {"TP2", "tp", "VIN"},
        {"U1", "reg", "GND V5 VIN"},
        {NULL, NULL, NULL}};
    (void)draw("test points between units", parts, "");
    (void)draw("test points of a regulator", supply, "");
}

/* Two parts with the same two nets are a ring. */
static void test_ring(void)
{
    static const Part parts[] = {
        {"J1", "h", "V5 GND IN1 - - - - -"},
        {"R1", "r", "A B"}, {"C1", "c", "B A"},
        {"R2", "r", "IN1 F"}, {"C2", "c", "F IN1"},
        {"U1", "amp", "X1 X1 F GND GND X X V5"},
        {NULL, NULL, NULL}};
    (void)draw("ring", parts, "");
}

/* The arguments are the first random circuit and the number of circuits. */
int main(int argc, char **argv)
{
    unsigned first = 0U;
    unsigned rounds = (unsigned)ROUNDS;
    if (argc == 3 && (sscanf(argv[1], "%u", &first) != 1
                      || sscanf(argv[2], "%u", &rounds) != 1)) {
        return 2;
    }
    harness_vertical = true;
    test_shared_port();
    test_gain();
    test_inverting();
    test_inputs();
    test_driven_port();
    test_wide_banks();
    test_split_output();
    test_turned_parts();
    test_two_poles();
    test_long_feedback();
    test_shunt();
    test_name_length();
    test_rows();
    test_functions();
    test_group();
    test_small_paper();
    test_supply_heading();
    test_side_parts();
    test_shared_parts();
    test_connector_ports();
    test_regulator();
    test_joined_feedback();
    test_adjustable_regulator();
    test_floating_regulator();
    test_lamp();
    test_repeated_net();
    test_port_of_connector();
    test_high_bodies();
    test_ring();
    /* These two had a wire without a length. */
    test_random(6084U, 1U);
    test_random(8065U, 1U);
    test_random(first, rounds);
    (void)printf("schematic path: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
