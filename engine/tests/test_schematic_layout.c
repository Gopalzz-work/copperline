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

/* Each change of a correct layout breaks one rule. */
static void test_rules(TestState *state)
{
    CpLayout *l = &harness.layout;
    size_t sheet = sheet_index("channel.kicad_sch");
    check_cond(state, cp_layout_sheet(&harness.design, sheet, l,
                                      &harness.error), "layout");
    (void)memcpy(&saved, l, sizeof saved);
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
    check_text(state, check_saved(sheet), "layout_contact",
               "crossing next to a wire end");
    restore();
    check_cond(state, plain_cross(l, true, CP_LAYOUT_GRID), "same net");
    check_text(state, check_saved(sheet), "layout_crossing",
               "crossing of one net");
    restore();
    check_cond(state, plain_cross(l, true, 0), "T of one net");
    check_text(state, check_saved(sheet), "", "T of one net");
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

int main(void)
{
    TestState state = {0, 0};
    test_plan(&state);
    test_default(&state);
    test_rules(&state);
    test_crossings(&state);
    test_writer(&state);
    test_parts(&state);
    test_arrange(&state);
    if (state.failures != 0) {
        (void)fprintf(stderr, "%d of %d checks failed\n", state.failures,
                      state.checks);
        return 1;
    }
    (void)printf("PASS %d checks\n", state.checks);
    return 0;
}
