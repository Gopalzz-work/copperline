/* The layout boundary: the plan members, the join with the sheets, the shared
 * elements and the rules of the approved style. The working directory is the
 * repository root. */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "schem_harness.h"
#include "../src/schem_arrange.h"
#include "../src/schem_layout_parts.h"
#include "../src/text.h"

typedef struct {
    int failures;
    int checks;
} TestState;

static CpLayout saved;
static char first_store[HARNESS_STORE_CAP];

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

/* The fixture with this text as its last member. */
static bool with_layouts(const char *layouts)
{
    char member[1024];
    if (!harness_fixture("dual-switch.plan.json", "dual-switch.json")) {
        return false;
    }
    (void)snprintf(member, sizeof member, "\"layouts\": %s,\n  \"no_connects\"",
                   layouts);
    return harness_edit(harness.plan_text, sizeof harness.plan_text,
                        "\"no_connects\"", member);
}

static void test_plan(TestState *state)
{
    static const struct {
        const char *layouts;
        const char *reason;
    } cases[] = {
        {"[]", ""},
        {"[{\"sheet\":\"channel\",\"style\":\"simple\"}]", ""},
        {"[{\"sheet\":\"channel\",\"style\":\"simple\",\"paper\":\"A3\",\"groups\":[{\"heading\":\"Input filter\",\"components\":[\"R1\"]}]}]", ""},
        {"{}", "malformed_field"},
        {"[1]", "malformed_field"},
        {"[{\"style\":\"simple\"}]", "missing_field"},
        {"[{\"sheet\":\"channel\"}]", "missing_field"},
        {"[{\"sheet\":\"channel\",\"style\":3}]", "malformed_field"},
        {"[{\"sheet\":\"channel\",\"style\":\"dense\"}]", "invalid_value"},
        {"[{\"sheet\":\"channel\",\"style\":\"simple\",\"x\":1}]", "unsupported_field"},
        {"[{\"sheet\":\"channel\",\"style\":\"simple\",\"paper\":\"A5\"}]", "invalid_value"},
        {"[{\"sheet\":\"channel\",\"style\":\"simple\",\"paper\":\"B4\"}]", "invalid_value"},
        {"[{\"sheet\":\"channel\",\"style\":\"simple\",\"paper\":\"A10\"}]", "invalid_value"},
        {"[{\"sheet\":\"channel\",\"style\":\"simple\"},{\"sheet\":\"CHANNEL\",\"style\":\"simple\"}]", "duplicate_layout"},
        {"[{\"sheet\":\"nowhere\",\"style\":\"simple\"}]", "unknown_sheet"},
        {"[{\"sheet\":\"channel\",\"style\":\"simple\",\"groups\":[{\"heading\":\"A\",\"components\":[]}]}]", "missing_field"},
        {"[{\"sheet\":\"channel\",\"style\":\"simple\",\"groups\":[{\"components\":[\"R1\"]}]}]", "missing_field"},
        {"[{\"sheet\":\"channel\",\"style\":\"simple\",\"groups\":[{\"heading\":\"${A}\",\"components\":[\"R1\"]}]}]", "unsupported_text"},
        {"[{\"sheet\":\"channel\",\"style\":\"simple\",\"groups\":[{\"heading\":\"A\",\"components\":[\"R77\"]}]}]", "unknown_component"},
        {"[{\"sheet\":\"channel\",\"style\":\"simple\",\"groups\":[{\"heading\":\"A\",\"components\":[\"U1\"]}]}]", "unknown_component"},
        {"[{\"sheet\":\"channel\",\"style\":\"simple\",\"groups\":[{\"heading\":\"A\",\"components\":[\"R1\",\"R1\"]}]}]", "duplicate_component"}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        check_cond(state, with_layouts(cases[i].layouts), "layout fixture");
        check_text(state, harness_run(), cases[i].reason, cases[i].layouts);
    }
}

/* The simple style is the default, and the member itself changes no byte. */
static void test_default(TestState *state)
{
    check_cond(state, harness_fixture("dual-switch.plan.json",
                                      "dual-switch.json"), "fixture");
    check_text(state, harness_run(), "", "default style");
    size_t used = harness.store_used;
    (void)memcpy(first_store, harness.store, used);
    check_cond(state, with_layouts("[{\"sheet\":\"channel\",\"style\":\"simple\",\"groups\":[{\"heading\":\"A\",\"components\":[\"R1\"]}]}]"),
               "fixture with a style");
    check_text(state, harness_run(), "", "simple style");
    check_cond(state, (bool)(used == harness.store_used
                             && memcmp(first_store, harness.store, used) == 0),
               "the simple style gives other bytes");
    check_cond(state, (bool)(harness.design.group_count == 1U
                             && strcmp(harness.design.groups[0].heading, "A") == 0),
               "group of the design");
}

static size_t sheet_index(const char *file)
{
    size_t i = 0U;
    while (i < harness.design.sheet_count
           && strcmp(harness.design.sheets[i].file, file) != 0) {
        i++;
    }
    return i;
}

static const char *check_saved(size_t sheet)
{
    (void)memset(&harness.error, 0, sizeof harness.error);
    return cp_layout_check(&harness.design, sheet, &harness.layout,
                           &harness.error) ? "" : harness.error.error.reason;
}

static void restore(void)
{
    (void)memcpy(&harness.layout, &saved, sizeof saved);
}

/* Place the sheet, and keep its layout for restore. */
static void save_sheet(TestState *state, const char *file)
{
    check_cond(state, cp_layout_sheet(&harness.design, sheet_index(file),
                                      &harness.layout, &harness.error), file);
    (void)memcpy(&saved, &harness.layout, sizeof saved);
}

/* Each change of a correct layout breaks one rule. */
static void test_rules(TestState *state)
{
    CpLayout *l = &harness.layout;
    size_t sheet = sheet_index("channel.kicad_sch");
    save_sheet(state, "channel.kicad_sch");
    check_text(state, check_saved(sheet), "", "correct layout");

    l->items[0].x = 0;
    check_text(state, check_saved(sheet), "layout_off_page", "left of the page");
    restore();
    CpLayoutText text = {CP_TEXT_NOTE, "note", "Text", 0, 0,
                         CP_LAYOUT_TEXT_SIZE, false};
    text.x = l->frame.title_block.left + CP_LAYOUT_PITCH;
    text.y = l->frame.title_block.top + CP_LAYOUT_PITCH;
    check_cond(state, cp_layout_add_text(l, &text), "text");
    check_text(state, check_saved(sheet), "layout_off_page", "title block");
    restore();
    size_t unit = 0U;
    while (unit + 1U < l->item_count && l->items[unit].kind != CP_ITEM_UNIT) {
        unit++;
    }
    const CpSchemBox body = cp_layout_body_box(&harness.design, &l->items[unit]);
    text.x = body.left;
    text.y = body.top;
    check_cond(state, cp_layout_add_text(l, &text), "text");
    check_text(state, check_saved(sheet), "layout_overlap", "text on a body");
    restore();
    text.x = l->frame.notes.left;
    text.y = l->frame.notes.top;
    check_cond(state, cp_layout_add_text(l, &text), "text");
    check_text(state, check_saved(sheet), "", "text in the space for notes");
    restore();

    /* A wire of the first net to the first wire of another net. */
    size_t other = 0U;
    int net = cp_layout_owner_net(&harness.design, sheet, l, &l->wires[0].owner);
    while (other < l->wire_count
           && cp_layout_owner_net(&harness.design, sheet, l,
                                  &l->wires[other].owner) == net) {
        other++;
    }
    check_cond(state, (bool)(other < l->wire_count), "two nets");
    CpLayoutWire wire = l->wires[other];
    wire.owner = l->wires[0].owner;
    check_cond(state, cp_layout_add_wire(l, &wire), "wire");
    check_text(state, check_saved(sheet), "layout_contact", "two nets touch");
    restore();
}

/* A wire without a length, a diagonal wire, and a pin without a name. */
static void test_wire_rules(TestState *state)
{
    CpLayout *l = &harness.layout;
    size_t sheet = sheet_index("channel.kicad_sch");
    const int64_t x = l->frame.notes.left + 20 * (int64_t)CP_LAYOUT_PITCH;
    const int64_t y = l->frame.notes.top + 4 * (int64_t)CP_LAYOUT_PITCH;
    CpLayoutWire wire = {l->wires[0].owner, x, y, x, y};
    check_cond(state, cp_layout_add_wire(l, &wire), "wire");
    check_text(state, check_saved(sheet), "layout_wire", "wire without a length");
    restore();
    wire.x2 = x + CP_LAYOUT_PITCH;
    wire.y2 = y + CP_LAYOUT_PITCH;
    check_cond(state, cp_layout_add_wire(l, &wire), "wire");
    check_text(state, check_saved(sheet), "layout_wire", "diagonal wire");
    restore();
    const size_t names = l->label_count;
    size_t needed = 0U;
    for (size_t i = 0U; i < names; ++i) {
        for (size_t k = i; k + 1U < l->label_count; ++k) {
            l->labels[k] = l->labels[k + 1U];
        }
        l->label_count--;
        const char *reason = check_saved(sheet);
        check_cond(state, cp_layout_places(&harness.design, sheet, l,
                                           &harness.error),
                   "a drawing in work has no name");
        needed += strcmp(reason, "layout_name") == 0 ? 1U : 0U;
        check_cond(state, (bool)(reason[0] == '\0'
                                 || strcmp(reason, "layout_name") == 0),
                   reason);
        restore();
    }
    check_cond(state, (bool)(needed > 0U), "each piece at a pin has a name");
}

/* The body of a square of 10 mm with one pin. The area stops at the end of a pin
 * that is not more than 2.54 mm inside. */
static void test_pin_in_body(TestState *state)
{
    static const struct {
        const char *pin;
        CpSchemBox body;
        const char *type;
    } cases[] = {
        {"-3 1 0) (hide no", {-3, -5, 5, 5}, "no_connect"},
        {"-4 1", {-5, -5, 5, 5}, NULL},
        {"-4 1 0) (hide yes", {-5, -5, 5, 5}, "no_connect"},
        {"-4 1 0) (hide", {-5, -5, 5, 5}, "no_connect"},
        {"-4 1 0) (hide yes", {-4, -5, 5, 5}, "passive"},
        {"4 1 180) (hide", {-5, -5, 4, 5}, "output"},
        {"-4 1 0))(pin passive line (at 0 1 0", {-4, -5, 5, 5}, NULL},
        {"0 1 0))(pin passive line (at -4 1 0", {-4, -5, 5, 5}, NULL},
        {"-4 1 0", {-4, -5, 5, 5}, NULL}, {"4 1 180", {-5, -5, 4, 5}, NULL},
        {"1 -4 90", {-5, -5, 5, 4}, NULL}, {"1 4 270", {-5, -4, 5, 5}, NULL},
        {"-2 1 0", {-5, -5, 5, 5}, NULL}, {"-5 1 0", {-5, -5, 5, 5}, NULL},
        {"-7 1 0", {-5, -5, 5, 5}, NULL}, {"-4 7 0", {-5, -5, 5, 5}, NULL},
        {"-4 1 45", {-5, -5, 5, 5}, NULL}};
    static CpSchemPart part;
    for (size_t i = 0U; i < 2U * sizeof cases / sizeof cases[0]; ++i) {
        const size_t at = i / 2U;
        char text[320];
        /* The pin comes before the graphics, for one unit or for all units. */
        (void)snprintf(text, sizeof text, "(symbol \"S\" (symbol \"S_%zu_1\""
                       " (pin %s line (at %s) (length 1)))"
                       " (symbol \"S_0_1\" (rectangle (start -5 -2) (end 3 5)))"
                       " (symbol \"S_1_1\" (rectangle (start 0 -5) (end 5 5))))",
                       i % 2U, cases[at].type == NULL ? "passive" : cases[at].type,
                       cases[at].pin);
        check_cond(state, cp_symbol_bodies(text, strlen(text), &part),
                   "symbol with a pin");
        const CpSchemBox *a = &part.bodies[0];
        const CpSchemBox *b = &part.bodies[1];
        const int64_t mm = 1000000;
        const CpSchemBox got = {
            (a->left < b->left ? a->left : b->left) / mm,
            (a->top < b->top ? a->top : b->top) / mm,
            (a->right > b->right ? a->right : b->right) / mm,
            (a->bottom > b->bottom ? a->bottom : b->bottom) / mm};
        check_cond(state, memcmp(&got, &cases[at].body, sizeof got) == 0,
                   cases[at].pin);
    }
    static const char *const bad[] = {
        "(symbol \"S\" (symbol \"S_1_1\" (pin passive line (at 1 x 0))))",
        "(symbol \"S\" (symbol \"S_1_1\" (pin passive line (at 1 1 up))))",
        "(symbol \"S\" (symbol \"S_1_1\" (pin passive line (at 1 (a)))))",
        "(symbol \"S\" (symbol \"S_1_1\" (pin (at 1 1 0))))",
        "(symbol \"S\" (symbol \"S_1_1\" (pin",
        "(symbol \"S\" (symbol \"S_1_1\" (pin passive line (at 1 1 (a)))))",
        "(symbol \"S\" (symbol \"S_1_1\" (pin passive line (hide",
        "(symbol \"S\" (symbol \"S_1_1\" (pin passive line (at 1"};
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        check_cond(state, !cp_symbol_bodies(bad[i], strlen(bad[i]), &part),
                   bad[i]);
    }
    static const char plain[] = "(symbol \"S\" (symbol \"S_1_1\""
        " (pin passive line) (pin passive line (length 1) (at 0 0 0))))";
    check_cond(state, cp_symbol_bodies(plain, sizeof plain - 1U, &part), plain);
    check_cond(state, (bool)(part.bodies[1].left > part.bodies[1].right),
               "pins have no body");
}

/* A wire on the edge of a body, and two bodies with less than one grid step. */
static void test_clear(TestState *state)
{
    CpLayout *l = &harness.layout;
    size_t unit = 0U;
    while (unit + 1U < l->item_count && l->items[unit].kind != CP_ITEM_UNIT) {
        unit++;
    }
    check_cond(state, cp_layout_clear(&harness.design, l, 0U), "free bodies");
    const CpSchemBox body = cp_layout_body_box(&harness.design, &l->items[unit]);
    const CpLayoutOwner owner = {unit, 0U, 1U};
    const CpLayoutWire edge = {owner, body.left, body.top, body.right, body.top};
    check_cond(state, cp_layout_add_wire(l, &edge), "wire");
    check_cond(state, !cp_layout_clear(&harness.design, l, 0U),
               "wire on the edge");
    restore();
    CpLayoutItem next = l->items[unit];
    next.x += body.right - body.left + (int64_t)CP_LAYOUT_GRID / 2;
    l->wire_count = 0U;
    l->items[0] = l->items[unit];
    l->items[1] = next;
    l->item_count = 2U;
    check_cond(state, !cp_layout_clear(&harness.design, l, 1U), "near bodies");
    check_cond(state, cp_layout_clear(&harness.design, l, 2U), "bodies before");
    l->items[1].x += CP_LAYOUT_GRID;
    check_cond(state, cp_layout_clear(&harness.design, l, 1U), "free space");
    restore();
}

static bool plain_cross(CpLayout *l, bool same, int64_t reach)
{
    const int64_t x = l->frame.notes.left + 20 * (int64_t)CP_LAYOUT_PITCH;
    const int64_t y = l->frame.notes.top + 4 * (int64_t)CP_LAYOUT_PITCH;
    const CpLayoutWire flat = {l->wires[0].owner, x - reach, y,
        x + 2 * (int64_t)CP_LAYOUT_PITCH, y};
    size_t other = 0U;
    int net = cp_layout_owner_net(&harness.design,
        sheet_index("channel.kicad_sch"), l, &l->wires[0].owner);
    while (!same && other + 1U < l->wire_count
           && cp_layout_owner_net(&harness.design,
                  sheet_index("channel.kicad_sch"), l,
                  &l->wires[other].owner) == net) {
        other++;
    }
    const CpLayoutWire steep = {l->wires[other].owner, x,
        y - 2 * (int64_t)CP_LAYOUT_PITCH, x, y + 2 * (int64_t)CP_LAYOUT_PITCH};
    return (bool)(cp_layout_add_wire(l, &flat)
                  && cp_layout_add_wire(l, &steep));
}

static void test_crossings(TestState *state)
{
    CpLayout *l = &harness.layout;
    size_t sheet = sheet_index("channel.kicad_sch");
    check_cond(state, plain_cross(l, false, CP_LAYOUT_GRID), "clear crossing");
    check_text(state, check_saved(sheet), "", "clear crossing of two nets");
    restore();
    check_cond(state, plain_cross(l, false, 0), "T of two nets");
    check_text(state, check_saved(sheet), "layout_contact", "T of two nets");
    restore();
    check_cond(state, plain_cross(l, false, CP_LAYOUT_GRID / 2), "near cross");
    check_text(state, check_saved(sheet), "layout_crossing",
               "crossing next to a wire end");
    restore();
    check_cond(state, plain_cross(l, true, CP_LAYOUT_GRID), "same net");
    check_text(state, check_saved(sheet), "layout_crossing",
               "crossing of one net");
    restore();
    check_cond(state, plain_cross(l, true, 0), "T of one net");
    check_text(state, check_saved(sheet), "layout_contact",
               "T of one net without a junction");
    const CpLayoutWire *flat = &l->wires[l->wire_count - 2U];
    CpLayoutPoint dot = {flat->owner, flat->x1, flat->y1};
    check_cond(state, cp_layout_add_junction(l, &dot), "junction");
    check_text(state, check_saved(sheet), "", "T of one net");
    restore();
    /* A junction on one of the wires, next to the crossing. */
    check_cond(state, plain_cross(l, false, CP_LAYOUT_PITCH), "clear crossing");
    check_text(state, check_saved(sheet), "", "clear crossing of long wires");
    flat = &l->wires[l->wire_count - 2U];
    dot.x = flat->x1 + CP_LAYOUT_PITCH - CP_LAYOUT_GRID / 2;
    check_cond(state, cp_layout_add_junction(l, &dot), "junction");
    check_text(state, check_saved(sheet), "layout_crossing",
               "crossing next to a junction");
    restore();
}

/* Three and then four wires of one net that end at one point. */
static void test_nodes(TestState *state)
{
    CpLayout *l = &harness.layout;
    size_t sheet = sheet_index("channel.kicad_sch");
    const int64_t arm = 2 * (int64_t)CP_LAYOUT_PITCH;
    const int64_t x = l->frame.notes.left + 20 * (int64_t)CP_LAYOUT_PITCH;
    const int64_t y = l->frame.notes.top + 4 * (int64_t)CP_LAYOUT_PITCH;
    const int64_t ends[4][2] = {{x - arm, y}, {x + arm, y}, {x, y - arm},
                                {x, y + arm}};
    static const char *const reasons[4] = {"", "", "layout_contact",
                                           "layout_crossing"};
    for (size_t i = 0U; i < 4U; ++i) {
        const CpLayoutWire wire = {l->wires[0].owner, ends[i][0], ends[i][1],
                                   x, y};
        check_cond(state, cp_layout_add_wire(l, &wire), "arm");
        check_text(state, check_saved(sheet), reasons[i], "wires at one point");
    }
    const CpLayoutPoint dot = {l->wires[0].owner, x, y};
    check_cond(state, cp_layout_add_junction(l, &dot), "junction");
    check_text(state, check_saved(sheet), "layout_crossing", "four wires");
    l->wire_count--;
    check_text(state, check_saved(sheet), "", "three wires and a junction");
    restore();
}

/* Give the wire that starts at a pin of this kind to another net. No other wire
 * touches it, so only the rule for pins finds it. */
static bool other_net_at(CpLayout *l, size_t sheet, CpItemKind kind)
{
    size_t at = 0U;
    while (at < l->wire_count
           && l->items[l->wires[at].owner.item].kind != kind) {
        at++;
    }
    if (at == l->wire_count) {
        return false;
    }
    int net = cp_layout_owner_net(&harness.design, sheet, l,
                                  &l->wires[at].owner);
    size_t other = 0U;
    while (other + 1U < l->wire_count
           && cp_layout_owner_net(&harness.design, sheet, l,
                                  &l->wires[other].owner) == net) {
        other++;
    }
    l->wires[at].owner = l->wires[other].owner;
    /* The label at the other end is not the subject. */
    l->label_count = 0U;
    return true;
}

static void test_pins(TestState *state, const char *file, CpItemKind kind)
{
    CpLayout *l = &harness.layout;
    size_t sheet = sheet_index(file);
    save_sheet(state, file);
    check_cond(state, other_net_at(l, sheet, kind), "wire at a pin");
    check_text(state, check_saved(sheet), "layout_contact",
               "wire of another net at a pin");
    restore();
}

/* The pin of the unit without a net, or the number of its pins. */
static size_t open_pin(const CpLayout *l, size_t sheet, size_t index) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSchemPart *part = &harness.design.parts[
        harness.design.components[l->items[index].index].part];
    for (size_t i = 0U; i < part->symbol_pin_count; ++i) {
        const CpLayoutOwner owner = {index, i, 0U};
        const CpSchemSymbolPin *pin =
            &harness.design.symbol_pins[part->symbol_pin_start + i];
        if (pin->unit == l->items[index].unit
            && cp_layout_owner_net(&harness.design, sheet, l, &owner) < 0) {
            return part->symbol_pin_start + i;
        }
    }
    return harness.design.symbol_pin_count;
}

/* A wire that ends at an open pin, and a wire through a body. */
static void test_wires(TestState *state)
{
    CpLayout *l = &harness.layout;
    size_t sheet = sheet_index("dual-switch.kicad_sch");
    save_sheet(state, "dual-switch.kicad_sch");
    size_t at = 0U;
    size_t pin = harness.design.symbol_pin_count;
    for (size_t i = 0U; i < l->item_count
                        && pin == harness.design.symbol_pin_count; ++i) {
        at = i;
        pin = l->items[i].kind == CP_ITEM_UNIT ? open_pin(l, sheet, i) : pin;
    }
    check_cond(state, (bool)(pin < harness.design.symbol_pin_count), "open pin");
    const CpSchemSymbolPin *open = &harness.design.symbol_pins[pin];
    const CpSchemBox body = cp_layout_body_box(&harness.design, &l->items[at]);
    CpLayoutWire wire = {l->wires[0].owner, l->items[at].x + open->x,
        l->items[at].y - open->y, 0, 0};
    int64_t away = open->angle == 0U || open->angle == 90U
        ? -(int64_t)CP_LAYOUT_GRID : CP_LAYOUT_GRID;
    bool flat = (bool)(open->angle == 0U || open->angle == 180U);
    wire.x2 = wire.x1 + (flat ? away : 0);
    wire.y2 = wire.y1 + (flat ? 0 : -away);
    l->no_connect_count = 0U;
    check_cond(state, cp_layout_add_wire(l, &wire), "wire at an open pin");
    check_text(state, check_saved(sheet), "layout_contact", "open pin");
    restore();
    wire.x1 = (body.left + body.right) / 2;
    wire.x2 = wire.x1;
    wire.y1 = body.top + CP_LAYOUT_GRID / 4;
    wire.y2 = body.bottom - CP_LAYOUT_GRID / 4;
    check_cond(state, cp_layout_add_wire(l, &wire), "wire in a body");
    check_text(state, check_saved(sheet), "layout_overlap",
               "wire through a body");
    restore();
    wire.x1 = l->items[at].text_x;
    wire.x2 = wire.x1 + CP_LAYOUT_PITCH;
    wire.y1 = l->items[at].text_y;
    wire.y2 = wire.y1;
    check_cond(state, cp_layout_add_wire(l, &wire), "wire on a field");
    check_text(state, check_saved(sheet), "layout_overlap",
               "wire through a field");
    restore();
}

/* Texts and places of sheet pins get to the file, and no text changes a net. */
static void test_writer(TestState *state)
{
    static char out_text[1048576];
    CpLayout *l = &harness.layout;
    CpText out;
    size_t sheet = sheet_index("channel.kicad_sch");
    const CpLayoutText text = {CP_TEXT_HEADING, "c_a_r1", "Input\n\"A\"",
        l->frame.notes.left, l->frame.notes.top, 2540000, true};
    check_cond(state, cp_layout_add_text(l, &text), "heading");
    cp_text_init(&out, out_text, sizeof out_text);
    check_cond(state, cp_write_sheet(&harness.design, sheet, l, &out,
                                     &harness.error), "sheet with a text");
    check_cond(state, (bool)(strstr(out_text,
        "\n\t(text \"Input\\n\\\"A\\\"\"\n\t\t(exclude_from_sim no)\n\t\t(at 12.7 ") != NULL),
        "text element");
    check_cond(state, (bool)(strstr(out_text,
        "(size 2.54 2.54)\n\t\t\t\t(bold yes)") != NULL), "text size");
    const CpSchemBox box = cp_layout_text_box(&text);
    check_cond(state, (bool)(box.bottom - box.top >= 4 * 2032000
                             && box.right - box.left >= 5 * 2540000),
               "box of two lines");
    restore();
    if (l->sheet_pin_count > 0U) {
        l->sheet_pins[0].angle = 0U;
        cp_text_init(&out, out_text, sizeof out_text);
        check_cond(state, cp_write_sheet(&harness.design, sheet, l, &out,
                                         &harness.error), "right pin");
        check_cond(state, (bool)(strstr(out_text, "(justify right)\n\t\t\t)") != NULL),
                   "right pin text");
        l->sheet_pin_count = 0U;
        cp_text_init(&out, out_text, sizeof out_text);
        check_cond(state, (bool)!cp_write_sheet(&harness.design, sheet, l, &out,
                                                &harness.error),
                   "a sheet pin without a place");
    } else {
        check_cond(state, false, "the fixture has a child sheet");
    }
    restore();
}

/* The parts alone, below other elements. */
static void test_parts(TestState *state)
{
    CpLayout *l = &harness.layout;
    int64_t bottom = 0;
    const int64_t top = 30 * (int64_t)CP_LAYOUT_PITCH;
    size_t sheet = sheet_index("dual-switch.kicad_sch");
    cp_layout_start(l, 1U);
    const CpLayoutText text = {CP_TEXT_TITLE, "", "Title", l->frame.page.left,
        l->frame.page.top, CP_LAYOUT_TEXT_SIZE, true};
    check_cond(state, cp_layout_add_text(l, &text), "title");
    check_cond(state, cp_layout_parts(&harness.design, sheet, l, top, &bottom,
                                      &harness.error), "parts");
    check_cond(state, (bool)(l->text_count == 1U && l->item_count > 2U
                             && bottom > top), "parts below the title");
    for (size_t i = 0U; i < l->item_count; ++i) {
        check_cond(state, (bool)(l->items[i].kind != CP_ITEM_SHEET
                                 && l->items[i].text_y >= top), "part place");
    }
    check_text(state, check_saved(sheet), "", "parts obey the rules");
}

static bool apart(const CpSchemBox *a, const CpSchemBox *b)
{
    return (bool)(a->right <= b->left || b->right <= a->left
                  || a->bottom <= b->top || b->bottom <= a->top);
}

/* Three equal channels, a wide block and an obstacle at the start. */
static void test_arrange(TestState *state)
{
    const int64_t mm = 1000000;
    CpArrangeBlock blocks[4] = {
        {{0, 0, 30 * mm, 20 * mm}, 1U, 5 * mm, 0, 0},
        {{50 * mm, 3 * mm, 90 * mm, 30 * mm}, 1U, 10 * mm, 0, 0},
        {{0, 0, 30 * mm, 20 * mm}, 1U, 5 * mm, 0, 0},
        {{-10 * mm, -10 * mm, 60 * mm, 10 * mm}, 2U, 0, 0, 0}};
    CpArrangeSection sections[2] = {{0U, 3U, 40 * mm, 5080000, {0, 0, 0, 0}},
                                    {3U, 1U, 0, 0, {0, 0, 0, 0}}};
    const CpSchemBox obstacle = {10 * mm, 10 * mm, 40 * mm, 40 * mm};
    CpArrangePage page = {{10 * mm, 10 * mm, 170 * mm, 200 * mm}, 5080000,
                          &obstacle, 1U};
    check_cond(state, cp_arrange(&page, sections, 2U, blocks), "arrange");
    CpSchemBox out[4];
    for (size_t i = 0U; i < 4U; ++i) {
        out[i] = blocks[i].box;
        out[i].left += blocks[i].dx;
        out[i].right += blocks[i].dx;
        out[i].top += blocks[i].dy;
        out[i].bottom += blocks[i].dy;
        const CpSchemBox *own = &sections[i / 3U].box;
        check_cond(state, (bool)(blocks[i].dx % CP_ARRANGE_STEP == 0
            && blocks[i].dy % CP_ARRANGE_STEP == 0), "arrange step");
        check_cond(state, (bool)(out[i].left >= own->left
            && out[i].right <= own->right && out[i].top >= own->top
            && out[i].bottom <= own->bottom && apart(&out[i], &obstacle)),
            "block in its section");
        for (size_t k = 0U; k < i; ++k) {
            check_cond(state, apart(&out[i], &out[k]), "blocks apart");
        }
    }
    int64_t line = blocks[0].reference_y + blocks[0].dy;
    int64_t second = blocks[1].reference_y + blocks[1].dy;
    check_cond(state, (bool)(second - line < CP_ARRANGE_STEP
                             && line - second < CP_ARRANGE_STEP),
               "one line for equal channels");
    check_cond(state, apart(&sections[0].box, &sections[1].box),
               "sections apart");
    page.region.bottom = 60 * mm;
    check_cond(state, (bool)!cp_arrange(&page, sections, 2U, blocks),
               "a page that is too small");
}

/* Detail style */

/* The input stage with a different text of the plan. */
static const char *run_stage(const char *from, const char *to) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (!harness_fixture("input-stage.plan.json", "input-stage.json")
        || (from != NULL && !harness_edit(harness.plan_text,
                sizeof harness.plan_text, from, to))) {
        return "fixture";
    }
    return harness_run();
}

/* All sheets fit in the limits of the reader, also at the right end of A0. */
static void test_largest_paper(TestState *state)
{
    CpLayout *l = &harness.layout;
    const CpLayoutMark first = {0U, 0U, 0U, 0U, 0U, 0U};
    check_text(state, run_stage("\"sheet\": \"inputs\",",
        "\"sheet\": \"inputs\", \"paper\": \"A0\","), "", "A0");
    HarnessFile *file = harness_file("inputs.kicad_sch");
    size_t sheet = sheet_index("inputs.kicad_sch");
    const CpLayoutMark last = cp_layout_mark(l);
    int64_t right = 0;
    for (size_t i = 0U; i < l->item_count; ++i) {
        right = l->items[i].x > right ? l->items[i].x : right;
    }
    cp_layout_shift(l, &first, &last, (l->frame.page.right - right)
        / CP_LAYOUT_PITCH * CP_LAYOUT_PITCH - 6 * (int64_t)CP_LAYOUT_PITCH, 0);
    CpText out;
    cp_text_init(&out, &harness.store[harness.store_used],
                 sizeof harness.store - harness.store_used);
    check_cond(state, (bool)(file != NULL
        && cp_write_sheet(&harness.design, sheet, l, &out, &harness.error)),
        "sheet at the right end");
    if (file != NULL) {
        file->start = harness.store_used;
        file->length = out.len;
    }
    check_cond(state, (bool)(harness_read() && harness_verify()),
               "reader at the right end of A0");
}

/* The unit of a component of the last sheet, with its place. */
static const CpLayoutItem *unit_of(const char *reference)
{
    static const CpLayoutItem none = {0};
    const CpLayout *l = &harness.layout;
    for (size_t i = 0U; i < l->item_count; ++i) {
        if (l->items[i].kind == CP_ITEM_UNIT
            && strcmp(harness.design.components[l->items[i].index].reference,
                      reference) == 0) {
            return &l->items[i];
        }
    }
    return &none;
}

static const CpLayoutText *text_of(const char *text)
{
    static const CpLayoutText none = {0};
    const CpLayout *l = &harness.layout;
    for (size_t i = 0U; i < l->text_count; ++i) {
        if (strcmp(l->texts[i].text, text) == 0) {
            return &l->texts[i];
        }
    }
    return &none;
}

/* Each channel has the same drawing below the one before it, at equal
 * distances. */
static void test_channels(TestState *state, const char *last)
{
    const char *const channels[4][3] = {{"R1", "R2", "C1"},
        {"R3", "R4", "C2"}, {"R5", "R6", "C3"}, {last, "R8", "C4"}};
    const CpLayoutItem *first = unit_of("R1");
    const int64_t step = unit_of("R3")->y - first->y;
    check_cond(state, (bool)(step > 0), "distance of the channels");
    for (size_t i = 0U; i < 4U; ++i) {
        const CpLayoutItem *top = unit_of(channels[i][0]);
        check_cond(state, (bool)(top->x == first->x
            && top->y == first->y + (int64_t)i * step), "aligned channel");
        for (size_t k = 1U; k < 3U; ++k) {
            const CpLayoutItem *own = unit_of(channels[i][k]);
            const CpLayoutItem *same = unit_of(channels[0][k]);
            check_cond(state, (bool)(own->x == same->x
                && own->y - top->y == same->y - first->y && own->y > top->y),
                "part of a channel");
        }
    }
    /* The fields are at the right of the body. */
    const CpSchemBox body = cp_layout_body_box(&harness.design, first);
    check_cond(state, (bool)(first->text_x > body.right
        && first->text_y > body.top && first->text_y < body.bottom),
        "fields next to the body");
}

/* Signal paths */

enum { JOINT = 40, LOOP = 41 };

/* The wires of the last sheet with this part. */
static size_t wires_of(unsigned part)
{
    const CpLayout *l = &harness.layout;
    size_t count = 0U;
    for (size_t i = 0U; i < l->wire_count; ++i) {
        count += l->wires[i].owner.part == part ? 1U : 0U;
    }
    return count;
}

/* The labels of the net at the left side or at the right side of an element. */
static size_t labels_of(const char *net, unsigned angle, bool port)
{
    const CpLayout *l = &harness.layout;
    size_t count = 0U;
    for (size_t i = 0U; i < l->label_count; ++i) {
        const CpLayoutLabel *label = &l->labels[i];
        count += label->angle == angle && label->port == port
            && strcmp(harness.design.nets[label->net].name, net) == 0 ? 1U : 0U;
    }
    return count;
}

static const CpLayoutItem *port_of(const char *net)
{
    static const CpLayoutItem none = {0};
    const CpLayout *l = &harness.layout;
    for (size_t i = 0U; i < l->item_count; ++i) {
        if (l->items[i].kind == CP_ITEM_PORT
            && strcmp(harness.design.nets[l->items[i].index].name, net) == 0) {
            return &l->items[i];
        }
    }
    return &none;
}

/* Each channel is one connected path: port, filter, amplifier with feedback. */
static void test_paths(TestState *state)
{
    static const char *const filtered[] = {"F1", "F2", "F3", "F4"};
    static const char *const outputs[] = {"OUT1", "OUT2", "OUT3", "OUT4"};
    static const char *const inputs[] = {"IN1", "IN2", "IN3", "IN4"};
    check_cond(state, (bool)(wires_of(JOINT) == 4U && wires_of(LOOP) == 4U),
               "one joint and one feedback in each channel");
    for (size_t i = 0U; i < 4U; ++i) {
        check_cond(state, (bool)(labels_of(filtered[i], 0U, false) == 1U
            && labels_of(filtered[i], 180U, false) == 0U), "name of a joint");
        check_cond(state, (bool)(labels_of(outputs[i], 180U, false) == 0U),
                   "no label at the feedback and at the test point");
        check_cond(state, (bool)(labels_of(inputs[i], 180U, true) == 1U
            && port_of(inputs[i])->x == port_of(inputs[0])->x
            && port_of(inputs[i])->x < unit_of("R1")->x), "port of a channel");
    }
    check_cond(state, (bool)(unit_of("U1")->x > unit_of("R2")->x),
               "amplifier after the filter");
    check_cond(state, (bool)(labels_of("VREF", 0U, true) == 1U
        && port_of("VREF")->x > unit_of("R10")->x), "port of an output");
}

/* Give a pin of the circuit another net. */
static bool move_pin(const char *pin, const char *net) // NOLINT(bugprone-easily-swappable-parameters)
{
    char needle[96];
    (void)snprintf(needle, sizeof needle, "\"source_trace_id\": \"t_%s\"", pin);
    char *at = strstr(harness.circuit_text, needle);
    at = at == NULL ? NULL : strstr(at, "\"n_");
    char *end = at == NULL ? NULL : strchr(&at[1], '"');
    if (end == NULL) {
        return false;
    }
    static char rest[HARNESS_TEXT_CAP];
    (void)snprintf(rest, sizeof rest, "%s", end);
    (void)snprintf(at, sizeof harness.circuit_text
        - (size_t)(at - harness.circuit_text), "\"n_%s%s", net, rest);
    return true;
}

static bool start_stage(void)
{
    return harness_fixture("input-stage.plan.json", "input-stage.json");
}

/* The channels one after the other are one path. A smaller paper gets shorter
 * paths, and labels join them. */
static void test_long_path(TestState *state)
{
    check_cond(state, (bool)(start_stage() && move_pin("in_r3_1", "out1")
        && move_pin("in_r5_1", "out2") && move_pin("in_r7_1", "out3")),
        "channels in series");
    check_text(state, harness_run(), "", "channels in series");
    const size_t joints = wires_of(JOINT);
    check_cond(state, (bool)(joints == 7U && wires_of(LOOP) == 4U),
               "one path with eight stages");
    check_cond(state, (bool)(unit_of("R1")->x < unit_of("R3")->x
        && unit_of("R3")->x < unit_of("R5")->x
        && unit_of("R5")->x < unit_of("R7")->x), "order of the signal");
    check_cond(state, harness_edit(harness.plan_text, sizeof harness.plan_text,
        "\"sheet\": \"inputs\",", "\"sheet\": \"inputs\", \"paper\": \"A3\","),
        "smaller paper");
    check_text(state, harness_run(), "", "channels in series on A3");
    check_cond(state, (bool)(wires_of(JOINT) > 0U && wires_of(JOINT) < joints),
               "shorter paths");
}

/* The feedback goes to one pin at the upper or at the lower end of the left
 * side. Another feedback has a label. */
static void test_feedback(TestState *state)
{
    check_cond(state, (bool)(start_stage() && move_pin("in_u1_3", "out1")
        && move_pin("in_u1_2", "f1")), "feedback to the other pin");
    check_text(state, harness_run(), "", "feedback to the other pin");
    check_cond(state, (bool)(wires_of(LOOP) == 4U && wires_of(JOINT) == 4U),
               "feedback at the other side of the body");
    check_cond(state, (bool)(start_stage() && move_pin("in_u1_3", "out1")),
               "feedback to two pins");
    check_text(state, harness_run(), "", "feedback to two pins");
    check_cond(state, (bool)(wires_of(LOOP) == 3U && wires_of(JOINT) == 3U
        && labels_of("OUT1", 180U, false) == 1U), "label of a feedback");
    check_cond(state, (bool)(start_stage() && move_pin("in_r2_2", "out1")),
               "feedback to the filter");
    check_text(state, harness_run(), "", "feedback to the filter");
    check_cond(state, (bool)(wires_of(LOOP) == 4U && wires_of(JOINT) == 4U),
               "path with a part between the input and the output");
}

/* Two units take one net: the first one is in the path, and the net keeps its
 * name for the other one. */
static void test_branch(TestState *state)
{
    check_cond(state, (bool)(start_stage() && move_pin("in_u1_5", "f1")),
               "net with two inputs");
    check_text(state, harness_run(), "", "net with two inputs");
    check_cond(state, (bool)(labels_of("F1", 0U, false) == 1U
        && labels_of("F1", 180U, false) == 1U && wires_of(LOOP) == 4U),
        "label of the second input");
}

static void test_regions(TestState *state)
{
    const CpLayout *l = &harness.layout;
    static const char *const headings[] = {"Signal paths", "Reference voltage",
        "Interface", "Supply pins and bypass"};
    for (size_t i = 0U; i < sizeof headings / sizeof headings[0]; ++i) {
        const CpLayoutText *text = text_of(headings[i]);
        check_cond(state, (bool)(text->role == CP_TEXT_HEADING && text->bold
                                 && text->x >= l->frame.body.left
                                 && text->y >= l->frame.body.top), headings[i]);
    }
    check_cond(state, (bool)(strcmp(l->texts[0].text, "Four input channels") == 0
        && strcmp(l->texts[1].text, "${SHEETPATH}") == 0), "title and path");
    for (size_t i = 0U; i < l->item_count; ++i) {
        const CpSchemBox box = l->items[i].kind == CP_ITEM_UNIT
            ? cp_layout_item_box(&harness.design, &l->items[i])
            : l->frame.body;
        check_cond(state, (bool)(box.left >= l->frame.body.left
            && box.top >= l->frame.body.top && box.right <= l->frame.body.right
            && box.bottom <= l->frame.body.bottom), "part in the body region");
    }
    /* The parts of the group are below its heading, before the next one. */
    const CpLayoutText *group = text_of("Reference voltage");
    const CpLayoutText *next = text_of("Interface");
    static const char *const members[] = {"R9", "R10", "C5"};
    for (size_t i = 0U; i < 3U; ++i) {
        const CpLayoutItem *item = unit_of(members[i]);
        check_cond(state, (bool)(item->x > group->x && item->y > group->y
                                 && item->x < next->x), "part of the group");
    }
}

/* Two supply parts with the same nets share their wires. */
static void test_bypass(TestState *state)
{
    const CpLayoutItem *left = unit_of("C6");
    const CpLayoutItem *right = unit_of("C7");
    check_cond(state, (bool)(left->y == right->y && left->x < right->x
                             && text_of("Supply pins and bypass")->y
                                 < left->y),
               "bypass parts in one row");
    /* With one other device, the bypass parts belong to it. */
    check_text(state, run_stage("\"C5\"\n          ]\n        }",
        "\"C5\"]},{\"heading\":\"Second amplifier\",\"components\":[\"U2\"]}"),
        "", "one device without a group");
    check_cond(state, (bool)(text_of("Supply bypass")->text[0] == '\0'
        && unit_of("C6")->y > text_of("Supply pins and bypass")->y
        && text_of("Second amplifier")->bold), "bypass parts of the device");
}

/* The page, and the identifiers of a different page. */
static void test_page(TestState *state)
{
    static const char member[] = "\"sheet\": \"inputs\",";
    check_text(state, run_stage(member, "\"sheet\": \"inputs\", \"paper\": \"A4\","),
               "layout_page_full", "page that is too small");
    check_text(state, harness.error.subject, "inputs.kicad_sch",
               "subject of a full page");
    check_text(state, run_stage(NULL, NULL), "", "input stage");
    check_text(state, harness.layout.paper, "A3", "smallest page");
    static CpLayoutText texts[CP_LAYOUT_MAX_TEXTS];
    const size_t count = harness.layout.text_count;
    (void)memcpy(texts, harness.layout.texts, sizeof texts);
    check_text(state, run_stage(member, "\"sheet\": \"inputs\", \"paper\": \"A2\","),
               "", "larger page");
    check_text(state, harness.layout.paper, "A2", "page of the plan");
    check_cond(state, (bool)(count == harness.layout.text_count),
               "texts of a larger page");
    for (size_t i = 0U; i < count; ++i) {
        const CpLayoutText *text = &harness.layout.texts[i];
        check_cond(state, (bool)(strcmp(texts[i].key, text->key) == 0
            && texts[i].size == text->size), "text of a larger page");
        for (size_t k = 0U; k < i; ++k) {
            check_cond(state, (bool)(texts[k].role != texts[i].role
                || strcmp(texts[k].key, texts[i].key) != 0), "text key");
        }
    }
}

/* Two texts with one identifier are a difference. */
static void test_text_identifier(TestState *state)
{
    char ids[2][37] = {"", ""};
    const HarnessFile *file = harness_file("inputs.kicad_sch");
    const char *at = file == NULL ? NULL : &harness.store[file->start];
    for (size_t i = 0U; i < 2U && at != NULL; ++i) {
        at = strstr(at, "\n\t(text ");
        at = at == NULL ? NULL : strstr(at, "(uuid \"");
        if (at != NULL) {
            (void)memcpy(ids[i], &at[7], 36U);
        }
    }
    check_cond(state, (bool)(at != NULL && strcmp(ids[0], ids[1]) != 0
        && harness_change("inputs.kicad_sch", ids[1], ids[0])
        && harness_read() && !harness_verify()), "repeated text identifier");
    check_text(state, harness.error.error.reason, "readback_mismatch",
               "repeated text identifier");
}

/* Two symbols without wires, with one pin end at the same point. */
static void test_touching_pins(TestState *state)
{
    CpLayout *l = &harness.layout;
    save_sheet(state, "inputs.kicad_sch");
    size_t sheet = sheet_index("inputs.kicad_sch");
    const CpLayoutItem upper = *unit_of("R1");
    const CpLayoutItem lower = *unit_of("R9");
    const CpSchemPart *part = &harness.design.parts[
        harness.design.components[upper.index].part];
    const CpSchemSymbolPin *pins =
        &harness.design.symbol_pins[part->symbol_pin_start];
    cp_layout_start(l, 1U);
    l->items[0] = upper;
    l->items[1] = lower;
    l->item_count = 2U;
    l->items[1].x = upper.x;
    l->items[1].y = upper.y + pins[0].y - pins[1].y;
    l->items[0].text_x = l->frame.notes.left;
    l->items[1].text_x = l->frame.notes.left + 10 * (int64_t)CP_LAYOUT_PITCH;
    l->items[0].text_y = l->frame.notes.top + CP_LAYOUT_PITCH;
    l->items[1].text_y = l->items[0].text_y;
    check_cond(state, (bool)(pins[0].y > pins[1].y), "vertical pins");
    check_text(state, check_saved(sheet), "layout_contact", "touching pins");
    l->items[1].y += CP_LAYOUT_PITCH;
    check_text(state, check_saved(sheet), "", "pins with a space");
}

static bool rename_net(const char *from, const char *to) // NOLINT(bugprone-easily-swappable-parameters)
{
    char old[64];
    char text[64];
    (void)snprintf(old, sizeof old, "\"name\": \"%s\"", from);
    (void)snprintf(text, sizeof text, "\"name\": \"%s\"", to);
    return harness_edit(harness.circuit_text, sizeof harness.circuit_text, old,
                        text);
}

/* Longer texts in one channel give each channel more space. */
static void test_text_widths(TestState *state)
{
    static const char group[] = "\"C5\"\n          ]\n        }";
    check_cond(state, (bool)(harness_fixture("input-stage.plan.json",
                                             "input-stage.json")
        && rename_net("IN4", "SENSOR_INPUT_4") && rename_net("F2", "FILTERED_2")
        && harness_edit(harness.plan_text, sizeof harness.plan_text,
               "\"component\": \"c_in_r7\",",
               "\"component\": \"c_in_r7\", \"reference\": \"R100077\",")),
        "input stage with long texts");
    check_text(state, harness_run(), "", "long texts");
    test_channels(state, "R100077");
    /* The four capacitors alone are one row of single parts. */
    check_cond(state, (bool)(harness_fixture("input-stage.plan.json",
                                             "input-stage.json")
        && rename_net("F2", "FILTERED_2")
        && harness_edit(harness.plan_text, sizeof harness.plan_text, group,
               "\"C5\"]},{\"heading\":\"Filter\",\"components\":[\"C1\",\"C2\",\"C3\",\"C4\"]}")),
        "row of single parts");
    check_text(state, harness_run(), "", "row of single parts");
    const int64_t step = unit_of("C2")->x - unit_of("C1")->x;
    check_cond(state, (bool)(step > 0
        && unit_of("C3")->x - unit_of("C2")->x == step
        && unit_of("C4")->x - unit_of("C3")->x == step
        && unit_of("C4")->y == unit_of("C1")->y), "equal distances");
}

/* The second instance of a sheet has longer references than the first one. */
static void test_instances(TestState *state)
{
    static const char reference[] = "RIGHT_CHANNEL_1001";
    check_cond(state, (bool)(harness_fixture("dual-follower.plan.json",
                                             "dual-follower.json")
        && harness_edit(harness.plan_text, sizeof harness.plan_text,
               "\"component\": \"c_right_r1\",",
               "\"component\": \"c_right_r1\", \"reference\": \"RIGHT_CHANNEL_1001\",")
        && harness_edit(harness.plan_text, sizeof harness.plan_text,
               "\"power_flags\"", "\"layouts\": [{\"sheet\":\"bias\",\"style\":\"detail\",\"groups\":[{\"heading\":\"A\",\"components\":[\"R1\"]},{\"heading\":\"B\",\"components\":[\"R2\"]}]}], \"power_flags\"")),
        "two instances");
    check_text(state, harness_run(), "", "two instances");
    CpLayout *l = &harness.layout;
    size_t sheet = sheet_index("bias.kicad_sch");
    const CpLayoutItem *first = unit_of("R201");
    const CpLayoutItem *second = unit_of("R202");
    const CpSchemBox body = cp_layout_body_box(&harness.design, second);
    check_cond(state, (bool)(first->kind == CP_ITEM_UNIT && first->x < second->x
        && first->text_x + cp_layout_text_width(reference) <= body.left),
        "space for the reference of each instance");
    /* The first instance alone would permit this place. */
    size_t at = (size_t)(first - l->items);
    l->items[at].text_x = body.left - 6 * (int64_t)CP_LAYOUT_TEXT_SIZE;
    check_text(state, check_saved(sheet), "layout_overlap",
               "long reference of another instance");
}

/* Append formatted text to a buffer of the harness. */
#define ADD(out, ...) \
    (void)snprintf(&(out)[strlen(out)], \
                   (size_t)HARNESS_TEXT_CAP - strlen(out), __VA_ARGS__)

/* Many devices on one sheet: each one is a section. The largest circuit does
 * not fit, and the refusal names the page and not a limit of Copperline. */
static void test_many_devices(TestState *state, unsigned count,
                              const char *reason)
{
    char *plan = harness.plan_text;
    char *text = harness.circuit_text;
    (void)snprintf(text, HARNESS_TEXT_CAP, "[{\"type\":\"source_board\","
        "\"source_board_id\":\"b\",\"name\":\"board\"},{\"type\":\"source_group\","
        "\"source_group_id\":\"g\",\"name\":\"board\"},{\"type\":\"source_net\","
        "\"source_net_id\":\"n\",\"name\":\"GND\",\"member_source_group_ids\":[]}");
    (void)snprintf(plan, HARNESS_TEXT_CAP,
        "{\"schema\":\"copperline.schematic-plan.v1\",\"project\":\"many\","
        "\"circuit\":\"c.json\",\"parts\":[{\"id\":\"u\",\"record\":\"mcp1700-sot23.json\"}],"
        "\"layouts\":[{\"sheet\":\"many\",\"style\":\"detail\"}],"
        "\"power_flags\":[\"GND\"],\"components\":[");
    for (unsigned i = 0U; i < count; ++i) {
        ADD(text, ",{\"type\":\"source_component\",\"source_component_id\":\"u%u\","
            "\"name\":\"U%u\",\"ftype\":\"simple_chip\",\"source_group_id\":\"g\"}",
            i, i + 1U);
        for (unsigned p = 1U; p <= 3U; ++p) {
            ADD(text, ",{\"type\":\"source_port\",\"source_port_id\":\"u%u_%u\","
                "\"source_component_id\":\"u%u\",\"name\":\"pin%u\",\"pin_number\":%u}",
                i, p, i, p, p);
        }
        ADD(text, ",{\"type\":\"source_trace\",\"source_trace_id\":\"t%u\","
            "\"connected_source_port_ids\":[\"u%u_1\"],\"connected_source_net_ids\":[\"n\"]}",
            i, i);
        ADD(plan, "%s{\"component\":\"u%u\",\"part\":\"u\",\"fitted\":true}",
            i == 0U ? "" : ",", i);
    }
    ADD(text, "]");
    ADD(plan, "]}");
    check_text(state, harness_run(), reason, "many devices on one sheet");
    /* The other texts are those of the pin index. */
    size_t sections = 0U;
    for (size_t i = 0U; i < harness.layout.text_count; ++i) {
        const CpLayoutText *own = &harness.layout.texts[i];
        sections += own->role == CP_TEXT_HEADING
            && own->size > CP_LAYOUT_TEXT_SIZE ? 1U : 0U;
    }
    check_cond(state, (bool)(sections == (size_t)count + 1U),
               "one section for each device");
}

static void test_detail(TestState *state)
{
    harness_vertical = true;
    check_text(state, run_stage(NULL, NULL), "", "detail style");
    test_channels(state, "R7");
    test_paths(state);
    test_regions(state);
    test_bypass(state);
    test_touching_pins(state);
    test_page(state);
    test_text_identifier(state);
    test_largest_paper(state);
    test_text_widths(state);
    test_instances(state);
    test_long_path(state);
    test_feedback(state);
    test_branch(state);
    harness_vertical = false;
    /* Parts with horizontal pins are not turned. */
    check_text(state, run_stage(NULL, NULL), "", "detail style, flat parts");
    check_cond(state, (bool)(unit_of("R9")->x > text_of("Reference voltage")->x),
               "flat part in its group");
    test_many_devices(state, 300U, "");
    test_many_devices(state, (unsigned)CP_CIRCUIT_MAX_COMPONENTS,
                      "layout_page_full");
}

/* The last text that a sheet can have, and one more. */
static void test_text_limit(TestState *state)
{
    static const CpLayoutText text = {.role = CP_TEXT_INDEX, .text = "1"};
    CpLayout *layout = &harness.layout;
    layout->text_count = 0U;
    size_t added = 0U;
    while (added <= (size_t)CP_LAYOUT_MAX_TEXTS
           && cp_layout_add_text(layout, &text)) {
        added++;
    }
    check_cond(state, (bool)(added == 8192U && layout->text_count == 8192U),
               "limit of the texts");
}

int main(void)
{
    TestState state = {0, 0};
    test_text_limit(&state);
    test_plan(&state);
    test_default(&state);
    test_rules(&state);
    test_wire_rules(&state);
    test_clear(&state);
    test_pin_in_body(&state);
    test_crossings(&state);
    test_nodes(&state);
    test_wires(&state);
    test_pins(&state, "channel.kicad_sch", CP_ITEM_SHEET);
    test_pins(&state, "dual-switch.kicad_sch", CP_ITEM_UNIT);
    test_pins(&state, "dual-switch.kicad_sch", CP_ITEM_FLAG);
    save_sheet(&state, "channel.kicad_sch");
    test_writer(&state);
    test_parts(&state);
    test_arrange(&state);
    test_detail(&state);
    if (state.failures != 0) {
        (void)fprintf(stderr, "%d of %d checks failed\n", state.failures,
                      state.checks);
        return 1;
    }
    (void)printf("PASS %d checks\n", state.checks);
    return 0;
}
