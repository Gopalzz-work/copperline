/* Generated designs. A design with random parts, nets, groups and reused sheets
 * must give the same connections after the files are read back, and the order of
 * the input must not change a byte. Each design has the detail style and then
 * the simple style. The working directory is the repository root. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "index_review.h"
#include "index_rows.h"
#include "schem_harness.h"
#include "../src/schem_layout_parts.h"
#include "../src/schem_expect.h"
#include "../src/snapshot_compare.h"
#include "../src/schem_overview.h"
#include "../src/schem_expect.h"
#include "../src/snapshot_compare.h"
#include "../src/text.h"

enum {
    MAX_LINES = 2048, LINE_CAP = 256, MAX_NETS = 200, ROOT_NETS = 6,
    LOCAL_NETS = 5, MAX_ITEMS = 7, MAX_PINS = 11, DEFAULT_ROUNDS = 60,
    ROUTE_KINDS = CP_ROUTE_PAPER + 1
};

typedef struct {
    char text[MAX_LINES][LINE_CAP];
    size_t count;
} Lines;

/* kind 0 is a resistor, 1 a switch, 2 a driver and 3 a part with stacked pins
 * and a pin that both of its units show. nets gives a local net or -1 for each
 * pin, and marked is true for an open pin with a no-connect statement. sub is
 * true for a part in the group SUB. */
typedef struct {
    int kind;
    int nets[MAX_PINS];
    bool marked[MAX_PINS];
    bool sub;
} Item;

typedef struct {
    Item items[MAX_ITEMS];
    int count;
    bool outside[LOCAL_NETS];
    bool reused;
} Template;

static Lines circuit;
static Lines components;
static Lines sheets;
static Lines marks;
static Lines layouts;
static Lines overviews;
static Lines blocks;
static Lines flags;
/* The component whose pins an overview lists, or an empty text. */
static char controller[32];
/* The sheets with child sheets have the overview style. */
static bool with_overviews;
static uint32_t seed;
static char net_names[MAX_NETS][32];
static int net_count;
static size_t links;
static size_t index_rows;
static size_t mixed_rows;
static size_t wrong_rows;
static size_t stated_controllers;
static IndexSheet index_sheet;
/* Wires that join two stages of a signal path, and feedback wires. */
static size_t joints;
static size_t loops;
static char first_store[HARNESS_STORE_CAP];
/* What the design says that KiCad must read, for both orders of the input. */
static CpSnapshot expected;
static CpSnapshot again;
static CpCompareWork work;
static CpComparison comparison;

static unsigned pick(unsigned count)
{
    seed ^= seed << 13U;
    seed ^= seed >> 17U;
    seed ^= seed << 5U;
    return seed % count;
}

/* The place of the next line. The last place takes all lines after the limit. */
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

static void append(char *out, const char *text)
{
    size_t length = strlen(out);
    (void)snprintf(&out[length], (size_t)HARNESS_TEXT_CAP - length, "%s", text);
}

static void join(char *out, const Lines *lines)
{
    for (size_t i = 0U; i < lines->count; ++i) {
        append(out, i == 0U ? "" : ",\n");
        append(out, lines->text[i]);
    }
}

static int net_index(const char *name)
{
    for (int i = 0; i < net_count; ++i) {
        if (strcmp(net_names[i], name) == 0) {
            return i;
        }
    }
    (void)snprintf(net_names[net_count], sizeof net_names[0], "%s", name);
    LINE(&circuit, "{\"type\":\"source_net\",\"source_net_id\":\"n_%s\","
         "\"name\":\"%s\",\"member_source_group_ids\":[]}", name, name);
    return net_count++;
}

static int pins_of(int kind)
{
    static const int counts[] = {2, 10, 7, MAX_PINS};
    return counts[kind];
}

static void add_component(const Item *item, const char *id, const char *name,
                          const char *group)
{
    static const char *const parts[] = {"resistor", "switch", "driver",
                                        "stack"};
    static const char *const maps[] = {
        "{\"unit\":1,\"pins\":[1,2,6]},{\"unit\":2,\"pins\":[3,5,10]},{\"unit\":3,\"pins\":[4,7,8,9]}",
        "{\"unit\":1,\"pins\":[1,2,5,6,7]},{\"unit\":2,\"pins\":[3,4]}",
        "{\"unit\":1,\"pins\":[1,2,3,4,5,6,7,8,9,10]},{\"unit\":2,\"pins\":[11]}"};
    LINE(&circuit, "{\"type\":\"source_component\",\"source_component_id\":\"%s\","
         "\"name\":\"%s\",\"ftype\":\"simple_chip\",\"source_group_id\":\"%s\"%s}",
         id, name, group, item->kind == 0 ? "" : item->kind == 1
         ? ",\"unit_count\":3" : ",\"unit_count\":2");
    if (item->kind > 0) {
        LINE(&circuit, "{\"type\":\"copperline_unit_mapping\","
             "\"source_component_id\":\"%s\",\"units\":[%s]}", id,
             maps[item->kind - 1]);
    }
    for (int p = 1; p <= pins_of(item->kind); ++p) {
        LINE(&circuit, "{\"type\":\"source_port\",\"source_port_id\":\"%s_%d\","
             "\"source_component_id\":\"%s\",\"name\":\"pin%d\",\"pin_number\":%d}",
             id, p, id, p, p);
        if (item->marked[p - 1]) {
            LINE(&marks, "\"%s_%d\"", id, p);
        }
    }
    LINE(&components, "{\"component\":\"%s\",\"part\":\"%s\",\"fitted\":%s}", id,
         parts[item->kind], strlen(id) % 2U == 0U ? "true" : "false");
}

static void connect(const char *id, int pin, const char *net)
{
    (void)net_index(net);
    LINE(&circuit, "{\"type\":\"source_trace\",\"source_trace_id\":\"t_%s_%d\","
         "\"connected_source_port_ids\":[\"%s_%d\"],"
         "\"connected_source_net_ids\":[\"n_%s\"]}", id, pin, id, pin, net);
}

/* Pins 2 and 3 are one supply, 4 to 7 are not connected, and 8 and 9 have the
 * same net or are both open. */
static void stack_pins(Item *item)
{
    item->nets[2] = item->nets[1];
    item->marked[2] = item->marked[1];
    for (int p = 3; p < 7; ++p) {
        item->nets[p] = -1;
    }
    item->nets[7] = pick(2U) == 0U ? -1 : item->nets[7];
    item->marked[7] = (bool)(pick(2U) == 0U);
    item->nets[8] = item->nets[7];
    item->marked[8] = item->marked[7];
}

static void make_item(Item *item, unsigned nets)
{
    unsigned choice = pick(10U);
    item->kind = choice < 5U ? 0 : choice < 7U ? 1 : choice < 8U ? 2 : 3;
    item->sub = (bool)(pick(4U) == 0U);
    for (int p = 0; p < MAX_PINS; ++p) {
        item->nets[p] = pick(5U) == 0U ? -1 : (int)pick(nets);
        item->marked[p] = (bool)(item->nets[p] < 0 && pick(2U) == 0U);
    }
    if (item->kind == 1) {
        item->nets[3] = -1;
    }
    if (item->kind == 3) {
        stack_pins(item);
    }
    for (int p = 0; p < MAX_PINS; ++p) {
        item->marked[p] = (bool)(item->marked[p] && item->nets[p] < 0);
    }
}

static void add_group(const char *id, const char *name, const char *parent)
{
    LINE(&circuit, "{\"type\":\"source_group\",\"source_group_id\":\"%s\","
         "\"name\":\"%s\",\"parent_source_group_id\":\"%s\"}", id, name, parent);
}

/* The outside nets of one instance are different root nets. */
static void add_instance(const Template *t, int index, int number)
{
    char group[16];
    char sub[24];
    char name[16];
    (void)snprintf(group, sizeof group, "g%d", number);
    (void)snprintf(sub, sizeof sub, "g%d_sub", number);
    (void)snprintf(name, sizeof name, "T%d_%d", index, number);
    add_group(group, name, "g_root");
    bool has_sub = false;
    unsigned shift = pick((unsigned)ROOT_NETS);
    for (int i = 0; i < t->count; ++i) {
        const Item *item = &t->items[i];
        char id[24];
        char reference[16];
        (void)snprintf(id, sizeof id, "c%d_%d", number, i);
        (void)snprintf(reference, sizeof reference, "%s%d",
                       item->kind == 0 ? "R" : "U", i + 1);
        if (item->sub && !has_sub) {
            add_group(sub, "SUB", group);
            has_sub = true;
        }
        add_component(item, id, reference, item->sub ? sub : group);
        for (int p = 0; p < pins_of(item->kind); ++p) {
            int net = item->nets[p];
            char text[24];
            if (net < 0) {
                continue;
            }
            if (t->outside[net]) {
                (void)snprintf(text, sizeof text, "ROOT%u",
                               ((unsigned)net + shift) % (unsigned)ROOT_NETS);
            } else {
                (void)snprintf(text, sizeof text, "I%d_%d", number, net);
            }
            connect(id, p + 1, text);
        }
    }
}

/* A flag of a reused sheet is a flag in each instance. */
static void add_flags(int first, int uses)
{
    const unsigned net = pick((unsigned)LOCAL_NETS);
    const int count = pick(2U) == 0U ? uses : 0;
    for (int i = 0; i < count; ++i) {
        char name[32];
        (void)snprintf(name, sizeof name, "I%d_%u", first + i, net);
        for (int k = 0; k < net_count; ++k) {
            if (strcmp(net_names[k], name) == 0) {
                LINE(&flags, "\"%s\"", name);
            }
        }
    }
}

static void add_template(int index, int *number)
{
    Template t;
    (void)memset(&t, 0, sizeof t);
    t.count = 1 + (int)pick((unsigned)MAX_ITEMS);
    t.reused = (bool)(pick(3U) != 0U);
    for (int i = 0; i < t.count; ++i) {
        make_item(&t.items[i], (unsigned)LOCAL_NETS);
    }
    t.items[0].sub = false;
    for (int n = 0; n < LOCAL_NETS; ++n) {
        t.outside[n] = (bool)(pick(2U) == 0U);
    }
    int uses = 1 + (int)pick(3U);
    const int first = *number;
    char list[128] = "";
    for (int i = 0; i < uses; ++i) {
        size_t length = strlen(list);
        (void)snprintf(&list[length], sizeof list - length, "%s\"/T%d_%d\"",
                       i == 0 ? "" : ",", index, *number);
        add_instance(&t, index, *number);
        if (pick(4U) == 0U) {
            LINE(&blocks, "{\"instance\":\"/T%d_%d\",\"role\":\"Block %d\","
                 "\"order\":%u}", index, *number, *number, 1U + pick(9U));
        }
        *number += 1;
    }
    add_flags(first, uses);
    if (t.reused) {
        LINE(&sheets, "{\"file\":\"template-%d\",\"instances\":[%s]}", index,
             list);
        bool parent = false;
        for (int i = 0; i < t.count; ++i) {
            parent = (bool)(parent || t.items[i].sub);
        }
        bool overview = (bool)(parent && with_overviews);
        LINE(overview ? &overviews : &layouts,
             "{\"sheet\":\"template-%d\",\"style\":\"%s\"}", index,
             overview ? "overview" : "detail");
    }
}

static void write_texts(void)
{
    char *plan = harness.plan_text;
    char *text = harness.circuit_text;
    (void)snprintf(text, HARNESS_TEXT_CAP, "[");
    join(text, &circuit);
    append(text, "]");
    (void)snprintf(plan, HARNESS_TEXT_CAP,
        "{\"schema\":\"copperline.schematic-plan.v1\",\"project\":\"random\","
        "\"circuit\":\"c.json\",\"parts\":[");
    bool comma = false;
    static const char *const parts[] = {"resistor", "switch", "driver",
                                        "stack"};
    for (size_t i = 0U; i < 4U; ++i) {
        char needle[40];
        char entry[96];
        (void)snprintf(needle, sizeof needle, "\"part\":\"%s\"", parts[i]);
        bool used = false;
        for (size_t k = 0U; k < components.count; ++k) {
            used = (bool)(used || strstr(components.text[k], needle) != NULL);
        }
        if (used) {
            (void)snprintf(entry, sizeof entry,
                "%s{\"id\":\"%s\",\"record\":\"%s.json\"}", comma ? "," : "",
                parts[i], parts[i]);
            append(plan, entry);
            comma = true;
        }
    }
    append(plan, "],\"components\":[");
    join(plan, &components);
    append(plan, "],\"sheets\":[");
    join(plan, &sheets);
    append(plan, "],\"no_connects\":[");
    join(plan, &marks);
    append(plan, "],\"layouts\":[");
    join(plan, &overviews);
    if (harness_vertical) {
        append(plan, overviews.count > 0U && layouts.count > 0U ? "," : "");
        join(plan, &layouts);
    }
    append(plan, "],\"overview\":{\"blocks\":[");
    join(plan, &blocks);
    append(plan, "]");
    if (controller[0] != '\0') {
        append(plan, ",\"controller\":\"");
        append(plan, controller);
        append(plan, "\"");
    }
    append(plan, "},\"power_flags\":[\"ROOT0\"");
    append(plan, flags.count > 0U ? "," : "");
    join(plan, &flags);
    append(plan, "]}");
}

static void make_design(void)
{
    circuit.count = 0U;
    components.count = 0U;
    sheets.count = 0U;
    marks.count = 0U;
    layouts.count = 0U;
    overviews.count = 0U;
    blocks.count = 0U;
    flags.count = 0U;
    controller[0] = '\0';
    net_count = 0;
    LINE(&circuit, "{\"type\":\"source_board\",\"source_board_id\":\"b\","
         "\"name\":\"board\"}");
    LINE(&circuit, "{\"type\":\"source_group\",\"source_group_id\":\"g_root\","
         "\"name\":\"board\"}");
    int number = 0;
    int templates = (int)pick(4U);
    for (int i = 0; i < templates; ++i) {
        add_template(i, &number);
    }
    bool overview = (bool)(number > 0 && with_overviews);
    blocks.count = overview ? blocks.count : 0U;
    /* Some designs have many parts with two pins and a few nets, so that they
     * have long chains, wide sets and rings. */
    bool chains = (bool)(pick(3U) == 0U);
    int count = 1 + (int)pick(chains ? 24U : 6U);
    /* A part on the overview makes a label of each net that it has. */
    count = overview && pick(2U) == 0U ? 1 : count;
    unsigned nets = chains ? 2U + pick(20U) : (unsigned)ROOT_NETS;
    if (overview && pick(2U) == 0U) {
        const char *line = components.text[pick((unsigned)components.count)];
        (void)sscanf(line, "{\"component\":\"%31[^\"]", controller);
        stated_controllers++;
    }
    if (overview) {
        LINE(&overviews, "{\"sheet\":\"random\",\"style\":\"overview\"}");
    } else {
        LINE(&layouts, "{\"sheet\":\"random\",\"style\":\"detail\"%s}",
             pick(2U) == 0U ? "" : ",\"groups\":[{\"heading\":\"First part\",\"components\":[\"X1\"]}]");
    }
    for (int i = 0; i < count; ++i) {
        Item item;
        char id[24];
        char name[16];
        make_item(&item, nets);
        item.kind = chains && i > 0 ? 0 : item.kind;
        item.nets[0] = i == 0 ? 0 : item.nets[0];
        item.marked[0] = (bool)(item.marked[0] && i > 0);
        (void)snprintf(id, sizeof id, "root_%d", i);
        (void)snprintf(name, sizeof name, "X%d", i + 1);
        add_component(&item, id, name, "g_root");
        for (int p = 0; p < pins_of(item.kind); ++p) {
            char net[16];
            (void)snprintf(net, sizeof net, "ROOT%d", item.nets[p]);
            if (item.nets[p] >= 0) {
                connect(id, p + 1, net);
            }
        }
    }
}

/* Wires of a bank from one part to the next one. */
static size_t linked_parts(void)
{
    size_t count = 0U;
    const CpLayout *l = &harness.layout;
    for (size_t i = 0U; i < l->wire_count; ++i) {
        count += l->wires[i].owner.part == 11U
            && l->wires[i].x2 - l->wires[i].x1 > CP_LAYOUT_PITCH ? 1U : 0U;
    }
    return count;
}

static size_t wires_of(unsigned part)
{
    size_t count = 0U;
    for (size_t i = 0U; i < harness.layout.wire_count; ++i) {
        count += harness.layout.wires[i].owner.part == part ? 1U : 0U;
    }
    return count;
}

static bool has_item(CpItemKind kind, size_t index, unsigned unit) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t count = 0U;
    const CpLayout *l = &harness.layout;
    for (size_t i = 0U; i < l->item_count; ++i) {
        count += l->items[i].kind == kind && l->items[i].index == index
            && (kind != CP_ITEM_UNIT || l->items[i].unit == unit) ? 1U : 0U;
    }
    return (bool)(count == 1U);
}

/* Each unit and each port of the sheet is on it once. */
static bool drawn_once(size_t sheet)
{
    const CpSchematic *d = &harness.design;
    const CpSchemSheet *s = &d->sheets[sheet];
    for (size_t i = 0U; i < d->graph.component_count; ++i) {
        const unsigned units = d->components[i].instance == s->first
            ? d->parts[d->components[i].part].unit_count : 0U;
        for (unsigned u = 1U; u <= units; ++u) {
            if (!has_item(CP_ITEM_UNIT, i, u)) {
                return false;
            }
        }
    }
    for (size_t i = 0U; i < s->net_count; ++i) {
        const size_t net = s->net_start + i;
        if (d->nets[net].port && !has_item(CP_ITEM_PORT, net, 0U)) {
            return false;
        }
    }
    return true;
}

/* Each sheet obeys the rules of the layout. They come from another file than the
 * placement. */
static bool rules_obeyed(void)
{
    for (size_t i = 0U; i < harness.design.sheet_count; ++i) {
        if (!cp_layout_sheet(&harness.design, i, &harness.layout,
                             &harness.error)
            || !cp_layout_check(&harness.design, i, &harness.layout,
                                &harness.error)
            || !drawn_once(i)) {
            return false;
        }
        links += linked_parts();
        joints += wires_of(40U);
        loops += wires_of(41U);
    }
    return true;
}

/* The end of this line of a text in the file. */
static size_t cell_length(const char *text)
{
    size_t length = 0U;
    while (text[length] != '\0' && text[length] != '"'
           && text[length] != '\\') {
        length++;
    }
    return length;
}

static bool is_net(const char *text, size_t length)
{
    return (bool)((length > 4U && strncmp(text, "ROOT", 4U) == 0)
                  || (length > 3U && text[0] == 'I' && text[1] >= '0'
                      && text[1] <= '9'));
}

/* The lines of the texts of a sheet that are the name of a net. The labels are
 * other objects, so these lines are the column Net of the index. */
static size_t find_nets(char *text, char *names[], size_t cap)
{
    size_t count = 0U;
    for (char *at = strstr(text, "(text \""); at != NULL;
         at = strstr(at, "(text \"")) {
        at += 7;
        for (bool more = true; more;) {
            const size_t length = cell_length(at);
            if (is_net(at, length) && count < cap) {
                names[count] = at;
                count++;
            }
            at += length;
            more = (bool)(strncmp(at, "\\n", 2U) == 0);
            at += more ? 2 : 0;
        }
    }
    return count;
}

/* One line of an index gets the name of another net of the sheet. The review
 * must find it, also for a supply. */
static bool wrong_net_found(size_t sheet)
{
    const HarnessFile *file =
        harness_file(harness.design.sheets[sheet].file);
    char *text = &harness.store[file->start];
    char *names[64];
    const size_t count = find_nets(text, names, 64U);
    if (count < 2U) {
        return true;
    }
    char *own = names[pick((unsigned)count)];
    const char *other = names[pick((unsigned)count)];
    const size_t length = cell_length(own);
    if (cell_length(other) != length || strncmp(own, other, length) == 0) {
        return true;
    }
    char kept[32];
    (void)memcpy(kept, own, length);
    (void)memcpy(own, other, length);
    const char *result = index_review();
    (void)memcpy(own, kept, length);
    wrong_rows++;
    return (bool)(strncmp(result, "stale_index", 11U) == 0);
}

/* Each sheet in the style detail has a table for each part that needs one, and
 * each row has the pins of the graph. */
static bool index_agrees(void)
{
    for (size_t i = 0U; i < harness.design.sheet_count; ++i) {
        /* The table of an overview has its own tests. */
        if (harness.design.sheets[i].style == CP_STYLE_OVERVIEW) {
            continue;
        }
        const char *result = index_compare(i, &index_sheet);
        if (result[0] != '\0' || index_sheet.omitted) {
            (void)cp_schem_refuse(&harness.error,
                result[0] == '\0' ? "index_omitted" : "index_differs",
                harness.design.sheets[i].file, result);
            return false;
        }
        index_rows += index_sheet.row_count;
        mixed_rows += index_sheet.mixed;
    }
    /* The review of the same files finds no fault. */
    const char *review = index_review();
    if (review[0] != '\0') {
        (void)cp_schem_refuse(&harness.error, "review_differs",
                              harness.design.project, review);
        return false;
    }
    for (size_t i = 0U; i < harness.design.sheet_count; ++i) {
        if (harness.design.sheets[i].style != CP_STYLE_OVERVIEW
            && !wrong_net_found(i)) {
            (void)cp_schem_refuse(&harness.error, "wrong_net_not_found",
                harness.design.sheets[i].file, "The review accepts it.");
            return false;
        }
    }
    return true;
}

/* No drawn object of the last sheet touches another one, and all are on the
 * paper. */
static bool layout_clean(void)
{
    const CpLayout *l = &harness.layout;
    for (size_t i = 0U; i < l->item_count; ++i) {
        const CpLayoutItem *a = &l->items[i];
        if (a->x < 0 || a->y < 0 || a->x % 1270000 != 0
            || a->y % 1270000 != 0 || a->x > l->paper_width
            || a->y > l->paper_height) {
            return false;
        }
        for (size_t k = 0U; k < i; ++k) {
            if (l->items[k].x == a->x && l->items[k].y == a->y) {
                return false;
            }
        }
    }
    for (size_t i = 0U; i < l->wire_count; ++i) {
        const CpLayoutWire *w = &l->wires[i];
        if (w->x1 < 0 || w->y1 < 0 || w->x2 > l->paper_width
            || w->y2 > l->paper_height || (w->x1 != w->x2 && w->y1 != w->y2)) {
            return false;
        }
    }
    return true;
}

static size_t stacked_groups(void)
{
    size_t count = 0U;
    const CpSchematic *d = &harness.design;
    for (size_t i = 0U; i < d->graph.component_count; ++i) {
        count += strcmp(d->parts[d->components[i].part].id, "stack") == 0
            ? 1U : 0U;
    }
    return count;
}

/* Two open pins are on one net only if one graphic pin of the part has both
 * numbers ([2,3] and [6,7]), or if they are its stacked pins 8 and 9. The pins 4
 * and 5 are also at one point, but KiCad gives each pin of the type no_connect
 * its own net. */
static bool same_open_net(const CpSchematic *d, size_t left, size_t right)
{
    const CpCircuitPin *a = &d->graph.pins[left];
    const CpCircuitPin *b = &d->graph.pins[right];
    int low = atoi(a->number);
    int high = atoi(b->number);
    if (low > high) {
        const int swap = low;
        low = high;
        high = swap;
    }
    return (bool)(a->component_index == b->component_index
        && strcmp(d->parts[d->components[a->component_index].part].id,
                  "stack") == 0
        && high == low + 1 && (low == 2 || low == 6 || low == 8));
}

/* The expectation has the nets of the circuit, pin by pin. */
static bool expectation_holds(CpSnapshot *s)
{
    const CpSchematic *d = &harness.design;
    if (!cp_schem_expect(d, s) || s->pin_count != d->graph.pin_count
        || s->component_count != d->graph.component_count
        || s->sheet_count != d->instance_count) {
        return false;
    }
    for (size_t i = 0U; i < s->pin_count; ++i) {
        const int net = d->graph.pins[i].net_index;
        for (size_t k = 0U; k < i; ++k) {
            const int other = d->graph.pins[k].net_index;
            bool same = net >= 0 && other >= 0 ? net == other
                : net < 0 && other < 0 && same_open_net(d, i, k);
            if ((s->pins[i].net == s->pins[k].net) != same) {
                return false;
            }
        }
        if (cp_snap_text(s, s->nets[s->pins[i].net].name)[0] == '\0'
            || (d->no_connect[i] && !s->pins[i].no_connect)) {
            return false;
        }
    }
    return true;
}

/* Another order of the input gives the same expectation. */
static bool expectation_is_same(void)
{
    if (!expectation_holds(&again)) {
        return false;
    }
    cp_compare_reset(&comparison, CP_COMPARE_DESIGN);
    cp_compare_design(&expected, &again, &work, &comparison);
    return (bool)(comparison.count == 0U
                  && comparison.compared[CP_PART_CONNECTIVITY]
                      == expected.pin_count);
}

/* The paths of the overviews by their kind. */
static void count_routes(size_t routes[ROUTE_KINDS])
{
    const CpSchematic *d = &harness.design;
    for (size_t i = 0U; i < d->sheet_count; ++i) {
        const CpSchemSheet *sheet = &d->sheets[i];
        for (size_t n = 0U; sheet->style == CP_STYLE_OVERVIEW
                 && n < sheet->net_count; ++n) {
            routes[cp_overview_route(sheet->net_start + n)]++;
        }
    }
}

static bool run_once(uint32_t start)
{
    seed = start;
    make_design();
    write_texts();
    const char *reason = harness_run();
    if (reason[0] != '\0' || !layout_clean() || !rules_obeyed()
        || !index_agrees()) {
        (void)fprintf(stderr, "FAIL seed %u%s: %s%s %s: %s\n", start,
                      with_overviews ? " overview"
                          : harness_vertical ? " detail" : "", reason,
                      harness.error.error.reason,
                      harness.error.subject, harness.error.error.message);
        return false;
    }
    if (!expectation_holds(&expected)) {
        (void)fprintf(stderr, "FAIL seed %u: the expectation\n", start);
        return false;
    }
    size_t used = harness.store_used;
    (void)memcpy(first_store, harness.store, used);
    shuffle(&circuit);
    shuffle(&components);
    shuffle(&sheets);
    shuffle(&marks);
    shuffle(&layouts);
    shuffle(&overviews);
    shuffle(&blocks);
    shuffle(&flags);
    write_texts();
    reason = harness_run();
    if (reason[0] != '\0' || harness.store_used != used
        || memcmp(first_store, harness.store, used) != 0) {
        (void)fprintf(stderr, "FAIL seed %u: the order changes the files (%s)\n",
                      start, reason);
        return false;
    }
    if (!expectation_is_same()) {
        (void)fprintf(stderr,
                      "FAIL seed %u: the order changes the expectation: %s %s\n",
                      start, cp_diff_name(comparison.items[0].kind),
                      comparison.items[0].subject);
        return false;
    }
    return true;
}

int main(int argc, char **argv)
{
    unsigned rounds = (unsigned)DEFAULT_ROUNDS;
    unsigned first = 1U;
    if (argc == 3 && (sscanf(argv[1], "%u", &first) != 1
                      || sscanf(argv[2], "%u", &rounds) != 1)) {
        return 2;
    }
    size_t totals[13] = {0U};
    size_t routes[ROUTE_KINDS] = {0U};
    for (unsigned i = 0U; i < rounds; ++i) {
        /* The detail style, the simple style, and overviews with sheets in the
         * detail style. */
        for (int style = 0; style < 3; ++style) {
            harness_vertical = (bool)(style != 1);
            with_overviews = (bool)(style == 2);
            if (!run_once((first + i) * 2654435761U)) {
                return 1;
            }
        }
        totals[0] += harness.proof.components;
        totals[1] += harness.proof.nets;
        totals[2] += harness.proof.instances;
        totals[3] += harness.proof.open_pins;
        totals[4] += harness.design.instance_count - harness.design.sheet_count;
        totals[5] += stacked_groups();
        count_routes(routes);
    }
    totals[6] = links;
    totals[7] = index_rows;
    totals[8] = mixed_rows;
    totals[9] = wrong_rows;
    totals[10] = stated_controllers;
    totals[11] = joints;
    totals[12] = loops;
    /* The run is empty without each kind of object. */
    for (size_t i = 0U; i < 13U; ++i) {
        if (totals[i] == 0U) {
            (void)fprintf(stderr, "FAIL no object of kind %zu\n", i);
            return 1;
        }
    }
    (void)printf("Paths: %zu straight, %zu power, %zu forward, %zu feedback, %zu part, %zu rows, %zu lanes, %zu paper\n",
                 routes[1], routes[2], routes[3], routes[4], routes[5],
                 routes[6], routes[7], routes[8]);
    if (routes[CP_ROUTE_POWER] == 0U || routes[CP_ROUTE_FORWARD] == 0U
        || routes[CP_ROUTE_PART] == 0U) {
        (void)fprintf(stderr, "FAIL no overview\n");
        return 1;
    }
    (void)printf("PASS %u designs: %zu components, %zu nets, %zu sheets, %zu open pins, %zu reused sheets, %zu parts with stacked pins, %zu links in banks, %zu rows in pin indexes, %zu of them with a supply in some instances only, %zu wrong names in an index, %zu stated controllers, %zu joints, %zu feedback wires\n",
                 rounds, totals[0], totals[1], totals[2], totals[3], totals[4],
                 totals[5], totals[6], totals[7], totals[8], totals[9],
                 totals[10], totals[11], totals[12]);
    return 0;
}
