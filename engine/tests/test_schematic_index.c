/* The pin index, the engineering notes and the revision of a generated sheet.
 * The tests read the texts of the sheet files, and they do not depend on the
 * places of the circuit. With "--rows <file>" the program prints the index of a
 * sheet for the comparison with KiCad. The working directory is the repository
 * root. */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "index_review.h"
#include "index_rows.h"
#include "schem_harness.h"
#include "../src/schem_run.h"
#include "../src/schem_layout_parts.h"
#include "../src/text.h"

typedef struct {
    int failures;
    int checks;
} TestState;

static IndexSheet rows;
static char sheet_text[HARNESS_TEXT_CAP * 4];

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

/* Append formatted text to a buffer of the harness. */
#define ADD(out, ...) \
    (void)snprintf(&(out)[strlen(out)], \
                   (size_t)HARNESS_TEXT_CAP - strlen(out), __VA_ARGS__)

static size_t sheet_index(const char *file)
{
    size_t i = 0U;
    while (i < harness.design.sheet_count
           && strcmp(harness.design.sheets[i].file, file) != 0) {
        i++;
    }
    return i;
}

/* Place one sheet again, so that its layout is in the harness. */
static bool place(const char *file)
{
    const size_t sheet = sheet_index(file);
    return (bool)(sheet < harness.design.sheet_count
        && cp_layout_sheet(&harness.design, sheet, &harness.layout,
                           &harness.error)
        && cp_layout_check(&harness.design, sheet, &harness.layout,
                           &harness.error));
}

static const char *run_edited(const char *plan, const char *circuit,
                              const char *from, const char *to)
{
    if (!harness_fixture(plan, circuit)
        || !harness_edit(harness.plan_text, sizeof harness.plan_text, from,
                         to)) {
        return "fixture";
    }
    return harness_run();
}

static const char *run_stage(const char *from, const char *to) // NOLINT(bugprone-easily-swappable-parameters)
{
    return run_edited("input-stage.plan.json", "input-stage.json", from, to);
}

static bool inside(const CpSchemBox *box, const CpSchemBox *area)
{
    return (bool)(box->left >= area->left && box->top >= area->top
                  && box->right <= area->right && box->bottom <= area->bottom);
}

/* All texts of the index and of the notes are in their regions, and the regions
 * are apart. */
static void check_regions(TestState *state, const char *label)
{
    const CpLayout *l = &harness.layout;
    const CpLayoutFrame *f = &l->frame;
    for (size_t i = 0U; i < l->text_count; ++i) {
        const CpLayoutText *text = &l->texts[i];
        const CpSchemBox box = cp_layout_text_box(text);
        const bool index = (bool)(text->role == CP_TEXT_INDEX
            || (text->role == CP_TEXT_HEADING
                && text->size == CP_LAYOUT_TEXT_SIZE));
        check_cond(state, (bool)(text->size >= CP_LAYOUT_TEXT_SIZE), label);
        check_cond(state, (bool)(!index || inside(&box, &f->index)), label);
        /* The text about the direction of the signals is below the title. */
        const CpSchemBox *own = strcmp(text->key, "flow") == 0
            ? &f->heading : &f->notes;
        check_cond(state, (bool)(text->role != CP_TEXT_NOTE
                                 || inside(&box, own)), label);
    }
    check_cond(state, (bool)(f->body.right < f->index.left
        && f->body.bottom < f->notes.top
        && (f->index.left >= f->notes.right
            || f->index.bottom < f->notes.top)
        && f->index.bottom <= f->title_block.top
        && f->notes.right <= f->title_block.left), label);
}

/* Check the row of one pin, or an empty function for no such row. */
static void check_row(TestState *state, const char *title, const char *pin, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *net, const char *others)
{
    const IndexRow *found = NULL;
    for (size_t i = 0U; i < rows.row_count; ++i) {
        if (strcmp(rows.rows[i].title, title) == 0
            && strcmp(rows.rows[i].cell[0], pin) == 0) {
            found = &rows.rows[i];
        }
    }
    check_cond(state, (bool)(found != NULL), pin);
    if (found != NULL) {
        check_text(state, found->cell[2], net, title);
        check_text(state, found->cell[3], others, title);
    }
}

/* Contents */

static void test_rows(TestState *state)
{
    check_text(state, run_stage("\"p_j1_5\"", "\"p_j1_5\""), "", "input stage");
    check_text(state, index_compare(sheet_index("input-stage.kicad_sch"),
                                    &rows), "", "index of the root sheet");
    check_cond(state, (bool)(rows.table_count == 1U && rows.row_count == 8U),
               "one connector");
    check_row(state, "J1", "1", "IN1", "R1.1 p2");
    check_row(state, "J1", "5", "not used", "");
    check_row(state, "J1", "8", "GND", "power");
    check_text(state, index_compare(sheet_index("inputs.kicad_sch"), &rows),
               "", "index of the amplifiers");
    check_cond(state, (bool)(rows.table_count == 2U && rows.row_count == 16U
                             && rows.continued == 0U), "two amplifiers");
    check_row(state, "U1", "3", "F1", "C1.1 p2, R1.2 p2, R2.1 p2");
    check_row(state, "U2", "6", "OUT4",
              "R11.2 p2 (not fitted), TP4.1 p2, U2.7 p2");
    check_cond(state, place("inputs.kicad_sch"), "layout of the amplifiers");
    check_cond(state, (bool)(harness.layout.pin_index == CP_INDEX_ON_SHEET),
               "state of the index");
    check_regions(state, "regions of the amplifiers");
    /* Without the statement, the pin is open. */
    check_text(state, run_stage("\"p_j1_5\"", ""), "", "open pin");
    check_text(state, index_compare(sheet_index("input-stage.kicad_sch"),
                                    &rows), "", "index with an open pin");
    check_row(state, "J1", "5", "open", "");
}

/* A sheet with two instances. The resistors get other names, so that one of
 * them is a connector. */
static void test_reused(TestState *state)
{
    static const char flags[] = "\"power_flags\"";
    check_cond(state, (bool)(harness_fixture("dual-follower.plan.json",
                                             "dual-follower.json")
        && harness_edit(harness.plan_text, sizeof harness.plan_text, flags,
               "\"layouts\": [{\"sheet\":\"bias\",\"style\":\"detail\"}],\n  \"power_flags\"")
        && harness_edit(harness.plan_text, sizeof harness.plan_text,
               "\"component\": \"c_left_r1\",",
               "\"component\": \"c_left_r1\", \"reference\": \"J7\",")
        && harness_edit(harness.plan_text, sizeof harness.plan_text,
               "\"component\": \"c_right_r1\",",
               "\"component\": \"c_right_r1\", \"reference\": \"J12\",")
        && harness_edit(harness.plan_text, sizeof harness.plan_text,
               "r2\", \"part\": \"bias-resistor\", \"fitted\": true",
               "r2\", \"part\": \"bias-resistor\", \"fitted\": false")),
        "two instances");
    check_text(state, harness_run(), "", "two instances");
    check_text(state, index_compare(sheet_index("bias.kicad_sch"), &rows), "",
               "index of two instances");
    check_cond(state, (bool)(rows.table_count == 1U && rows.row_count == 2U),
               "one table for two instances");
    check_row(state, "J7/J12", "1", "V5", "power");
    check_row(state, "J7/J12", "2", "BIAS",
              "R202/R302.1 (not fitted), other sheets");
}

/* The style simple and a sheet without such a part have no index. */
static void test_not_applicable(TestState *state)
{
    check_text(state, run_stage("\"detail\"", "\"simple\""), "", "simple");
    check_cond(state, place("inputs.kicad_sch"), "simple layout");
    check_cond(state, (bool)(harness.layout.pin_index
                             == CP_INDEX_NOT_APPLICABLE), "simple style");
    check_text(state, index_compare(sheet_index("inputs.kicad_sch"), &rows),
               "", "no table in the simple style");
    check_cond(state, (bool)(rows.row_count == 0U && !rows.omitted),
               "no index in the simple style");
    check_text(state, run_edited("dual-follower.plan.json",
        "dual-follower.json", "\"power_flags\"",
        "\"layouts\": [{\"sheet\":\"bias\",\"style\":\"detail\"}],\n  \"power_flags\""),
        "", "resistors only");
    check_cond(state, place("bias.kicad_sch"), "resistors only");
    check_cond(state, (bool)(harness.layout.pin_index
                             == CP_INDEX_NOT_APPLICABLE), "resistors only");
}

/* Long texts */

/* Connectors with eight pins in groups with this number of instances. Pin 1 of
 * each connector is on one net of the instance, pin 2 is on one net of the
 * board, and the other pins are open. paper can be empty. */
static void make_headers(unsigned groups, unsigned count, const char *paper) // NOLINT(bugprone-easily-swappable-parameters)
{
    char *plan = harness.plan_text;
    char *text = harness.circuit_text;
    (void)snprintf(text, HARNESS_TEXT_CAP, "[{\"type\":\"source_board\","
        "\"source_board_id\":\"b\",\"name\":\"board\"},{\"type\":\"source_group\","
        "\"source_group_id\":\"g\",\"name\":\"board\"},{\"type\":\"source_net\","
        "\"source_net_id\":\"n\",\"name\":\"SHARED\",\"member_source_group_ids\":[]}");
    (void)snprintf(plan, HARNESS_TEXT_CAP,
        "{\"schema\":\"copperline.schematic-plan.v1\",\"project\":\"many\","
        "\"circuit\":\"c.json\",\"parts\":[{\"id\":\"j\",\"record\":\"header.json\"}],"
        "\"layouts\":[{\"sheet\":\"connectors\",\"style\":\"detail\"%s%s%s}],"
        "\"sheets\":[{\"file\":\"connectors\",\"instances\":[",
        paper[0] == '\0' ? "" : ",\"paper\":\"", paper,
        paper[0] == '\0' ? "" : "\"");
    for (unsigned g = 0U; g < groups; ++g) {
        ADD(plan, "%s\"/G%u\"", g == 0U ? "" : ",", g);
        ADD(text, ",{\"type\":\"source_group\",\"source_group_id\":\"g%u\","
            "\"name\":\"G%u\",\"parent_source_group_id\":\"g\"},"
            "{\"type\":\"source_net\",\"source_net_id\":\"n%u\",\"name\":\"LOCAL%u\","
            "\"member_source_group_ids\":[]}", g, g, g, g);
    }
    ADD(plan, "],\"labels\":[{\"name\":\"LOCAL\",\"component\":\"J1\",\"pin\":1}]}],\"components\":[");
    for (unsigned i = 0U; i < groups * count; ++i) {
        const unsigned g = i / count;
        ADD(text, ",{\"type\":\"source_component\",\"source_component_id\":\"j%u\","
            "\"name\":\"J%u\",\"ftype\":\"simple_chip\",\"source_group_id\":\"g%u\"}",
            i, i % count + 1U, g);
        for (unsigned p = 1U; p <= 8U; ++p) {
            ADD(text, ",{\"type\":\"source_port\",\"source_port_id\":\"j%u_%u\","
                "\"source_component_id\":\"j%u\",\"name\":\"pin%u\",\"pin_number\":%u}",
                i, p, i, p, p);
        }
        ADD(text, ",{\"type\":\"source_trace\",\"source_trace_id\":\"t%u\","
            "\"connected_source_port_ids\":[\"j%u_1\"],\"connected_source_net_ids\":[\"n%u\"]}"
            ",{\"type\":\"source_trace\",\"source_trace_id\":\"s%u\","
            "\"connected_source_port_ids\":[\"j%u_2\"],\"connected_source_net_ids\":[\"n\"]}",
            i, i, g, i, i);
        ADD(plan, "%s{\"component\":\"j%u\",\"part\":\"j\",\"fitted\":true}",
            i == 0U ? "" : ",", i);
    }
    ADD(text, "]");
    ADD(plan, "]}");
}

static void check_index(TestState *state, const char *file, CpPinIndex wanted,
                        const char *label)
{
    check_text(state, index_compare(sheet_index(file), &rows), "", label);
    check_text(state, index_review(), "", label);
    check_cond(state, (bool)(rows.omitted == (wanted == CP_INDEX_OMITTED)
        && (rows.row_count > 0U) == (wanted == CP_INDEX_ON_SHEET)), label);
    check_cond(state, place(file), label);
    check_cond(state, (bool)(harness.layout.pin_index == wanted), label);
    check_regions(state, label);
}

/* Tables that continue in another strip, and cells with more bytes than one
 * text can have. */
static void test_long_index(TestState *state)
{
    make_headers(1U, 60U, "");
    check_text(state, harness_run(), "", "sixty connectors");
    check_index(state, "connectors.kicad_sch", CP_INDEX_ON_SHEET,
                "sixty connectors");
    check_cond(state, (bool)(rows.table_count == 60U), "sixty tables");
    check_cond(state, (bool)(rows.blocks > 1U), "a cell in two texts");
    size_t continued = 0U;
    for (unsigned count = 12U; count < 19U; ++count) {
        make_headers(1U, count, "A2");
        check_text(state, harness_run(), "", "connectors on A2");
        check_index(state, "connectors.kicad_sch", CP_INDEX_ON_SHEET,
                    "connectors on A2");
        continued += rows.continued;
    }
    check_cond(state, (bool)(continued > 0U), "a table that continues");
    make_headers(3U, 2U, "");
    check_text(state, harness_run(), "", "three instances");
    check_index(state, "connectors.kicad_sch", CP_INDEX_ON_SHEET,
                "three instances");
    check_row(state, "J201/J301/J401", "1", "LOCAL", "J202/J302/J402.1");
    check_row(state, "J201/J301/J401", "2", "SHARED",
              "J202/J302/J402.2, other sheets");
    /* No instance has a pin on another sheet for this line. */
    check_cond(state, harness_change("connectors.kicad_sch",
        "J202/J302/J402.1", "J202/J302/J402.1, other sheets"), "other sheets");
    check_text(state, index_review(),
               "stale_index: text Pins of J201/J301/J401, J201.1 goes to no other sheet in connectors.kicad_sch",
               "no other sheet");
    /* A row with one other target of each kind. */
    make_headers(1U, 1U, "");
    check_text(state, harness_run(), "", "one connector");
    check_index(state, "connectors.kicad_sch", CP_INDEX_ON_SHEET,
                "one connector");
    check_row(state, "J1", "1", "LOCAL", "no other pin");
}

/* A net of a child sheet has the name of another net of the overview. The table
 * on the overview then has the path of the sheet before the name. */
static void test_same_names(TestState *state)
{
    make_headers(2U, 2U, "");
    check_cond(state, (bool)(harness_edit(harness.plan_text,
        sizeof harness.plan_text,
        "{\"name\":\"LOCAL\",\"component\":\"J1\",\"pin\":1}",
        "{\"name\":\"SHARED\",\"component\":\"J1\",\"pin\":1},{\"name\":\"BUS\",\"component\":\"J1\",\"pin\":2}")
        && harness_edit(harness.plan_text, sizeof harness.plan_text,
        "\"layouts\":[", "\"overview\":{\"controller\":\"j2\"},\"layouts\":[{\"sheet\":\"many\",\"style\":\"overview\"},")),
        "same names");
    check_text(state, harness_run(), "", "same names");
    const HarnessFile *file = harness_file("many.kicad_sch");
    check_cond(state, (bool)(file != NULL && strstr(
        &harness.store[file->start], "\"/G1/SHARED\\nSHARED\\n") != NULL),
        "path before the name");
    check_text(state, index_review(), "", "same names");
}

/* The name of a net can be a word that the table uses. */
static void test_words(TestState *state)
{
    static const char *const words[] = {"open", "Pin", "Net", "power", "A/B",
                                        "other"};
    for (size_t i = 0U; i < sizeof words / sizeof words[0]; ++i) {
        char member[64];
        (void)snprintf(member, sizeof member, "\"name\":\"%s\"", words[i]);
        for (unsigned count = 1U; count < 3U; ++count) {
            make_headers(1U, count, "");
            check_cond(state, harness_edit(harness.circuit_text,
                sizeof harness.circuit_text, "\"name\":\"LOCAL0\"", member),
                words[i]);
            check_cond(state, harness_edit(harness.plan_text,
                sizeof harness.plan_text,
                ",\"labels\":[{\"name\":\"LOCAL\",\"component\":\"J1\",\"pin\":1}]",
                ""), words[i]);
            check_text(state, harness_run(), "", words[i]);
            check_index(state, "connectors.kicad_sch", CP_INDEX_ON_SHEET,
                        words[i]);
            check_row(state, "J1", "1", words[i],
                      count == 1U ? "no other pin" : "J2.1 p2");
        }
    }
}

/* The circuit fits, and the index does not. The design is not refused. */
static void test_omitted(TestState *state)
{
    /* Many instances: the heading is wider than each paper. */
    make_headers(100U, 1U, "");
    check_text(state, harness_run(), "", "index too wide for each paper");
    check_index(state, "connectors.kicad_sch", CP_INDEX_OMITTED,
                "index too wide for each paper");
    char paper[4];
    (void)snprintf(paper, sizeof paper, "%s", harness.layout.paper);
    /* The permitted paper has the space for the connectors only. */
    make_headers(1U, 20U, "");
    check_text(state, harness_run(), "", "twenty connectors");
    check_index(state, "connectors.kicad_sch", CP_INDEX_ON_SHEET,
                "twenty connectors");
    static const char *const papers[] = {"A3", "A2", "A1", "A0"};
    size_t omitted = 0U;
    size_t refused = 0U;
    for (size_t i = 0U; i < sizeof papers / sizeof papers[0]; ++i) {
        make_headers(1U, 60U, papers[i]);
        const char *reason = harness_run();
        if (reason[0] != '\0') {
            check_text(state, reason, "layout_page_full", papers[i]);
            refused++;
            continue;
        }
        const bool none = (bool)(place("connectors.kicad_sch")
            && harness.layout.pin_index == CP_INDEX_OMITTED);
        omitted += none ? 1U : 0U;
        check_index(state, "connectors.kicad_sch",
                    none ? CP_INDEX_OMITTED : CP_INDEX_ON_SHEET, papers[i]);
        check_text(state, harness.layout.paper, papers[i], "permitted paper");
    }
    check_cond(state, (bool)(omitted > 0U && omitted + refused < 4U),
               "one paper without the index and one with it");
}

/* Identifiers */

/* The identifier after each text of the notes and the index in the file. */
static size_t text_ids(const char *file, char ids[][512], size_t cap)
{
    const HarnessFile *f = harness_file(file);
    const char *at = f == NULL ? NULL
        : strstr(&harness.store[f->start], "\n\t(text \"");
    size_t count = 0U;
    while (at != NULL && count < cap) {
        const char *uuid = strstr(at, "(uuid \"");
        const char *end = strstr(at, "\n\t\t(exclude_from_sim");
        if (uuid == NULL || end == NULL) {
            break;
        }
        (void)snprintf(ids[count], sizeof ids[0], "%.36s %.*s", &uuid[7],
                       (int)(end - at < 400 ? end - at : 400), at);
        count++;
        at = strstr(uuid, "\n\t(text \"");
    }
    return count;
}

/* Another paper moves the texts, and each one keeps its identifier. The file has
 * the texts in the order of the identifiers. */
static void test_identifiers(TestState *state)
{
    static char first[256][512];
    static char second[256][512];
    static const char member[] = "\"sheet\": \"inputs\",";
    check_text(state, run_stage(member,
        "\"sheet\": \"inputs\", \"notes\": [{\"text\":\"One\"},{\"text\":\"Two\"}],"),
        "", "smallest paper");
    const size_t count = text_ids("inputs.kicad_sch", first, 256U);
    check_text(state, run_stage(member,
        "\"sheet\": \"inputs\", \"paper\": \"A2\", \"notes\": [{\"text\":\"One\"},{\"text\":\"Two\"}],"),
        "", "larger paper");
    const size_t other = text_ids("inputs.kicad_sch", second, 256U);
    check_cond(state, (bool)(count == other && count > 20U && count < 256U),
               "number of texts");
    check_cond(state, (bool)(memcmp(first, second, sizeof first) == 0),
               "identifiers of the texts");
}

/* The rules of the layout also cover these texts. */
static void test_check(TestState *state)
{
    CpLayout *l = &harness.layout;
    const size_t sheet = sheet_index("inputs.kicad_sch");
    check_cond(state, place("inputs.kicad_sch"), "layout");
    size_t at = 0U;
    while (at + 2U < l->text_count && l->texts[at].role != CP_TEXT_INDEX) {
        at++;
    }
    const CpLayoutText kept = l->texts[at];
    l->texts[at].x = l->texts[at + 1U].x;
    l->texts[at].y = l->texts[at + 1U].y;
    check_cond(state, (bool)!cp_layout_check(&harness.design, sheet, l,
                                             &harness.error), "overlap");
    check_text(state, harness.error.error.reason, "layout_overlap", "overlap");
    (void)memset(&harness.error, 0, sizeof harness.error);
    l->texts[at] = kept;
    l->texts[at].y = l->frame.title_block.top;
    check_cond(state, (bool)!cp_layout_check(&harness.design, sheet, l,
                                             &harness.error), "title block");
    check_text(state, harness.error.error.reason, "layout_off_page",
               "title block");
    (void)memset(&harness.error, 0, sizeof harness.error);
}

/* Notes */

/* The input stage with this list of notes, and with other members of the
 * layout. */
static const char *run_notes(const char *members, const char *notes) // NOLINT(bugprone-easily-swappable-parameters)
{
    static char text[HARNESS_TEXT_CAP / 4];
    (void)snprintf(text, sizeof text, "\"sheet\": \"inputs\",%s \"notes\": %s,",
                   members, notes);
    return run_stage("\"sheet\": \"inputs\",", text);
}

/* count notes with this number of words. */
static const char *many_notes(unsigned count, unsigned words) // NOLINT(bugprone-easily-swappable-parameters)
{
    static char text[HARNESS_TEXT_CAP / 8];
    size_t used = 0U;
    for (unsigned i = 0U; i < count; ++i) {
        used += (size_t)snprintf(&text[used], sizeof text - used, "%s{\"text\":\"",
                                 i == 0U ? "[" : ",");
        for (unsigned w = 0U; w < words; ++w) {
            used += (size_t)snprintf(&text[used], sizeof text - used, "%sword",
                                     w == 0U ? "" : " ");
        }
        used += (size_t)snprintf(&text[used], sizeof text - used, "\"}");
    }
    (void)snprintf(&text[used], sizeof text - used, "]");
    return text;
}

static const CpLayoutText *note_text(const char *key)
{
    static const CpLayoutText none = {.key = ""};
    for (size_t i = 0U; i < harness.layout.text_count; ++i) {
        const CpLayoutText *text = &harness.layout.texts[i];
        if (text->role == CP_TEXT_NOTE && strcmp(text->key, key) == 0) {
            return text;
        }
    }
    return &none;
}

static void test_notes(TestState *state)
{
    check_text(state, run_notes("",
        "[{\"text\":\"Use a 1% divider.\",\"source\":\"REQ-7\"},{\"text\":\"No source here.\"}]"),
        "", "two notes");
    check_cond(state, place("inputs.kicad_sch"), "two notes");
    check_text(state, note_text("1")->text, "1. Use a 1% divider. [REQ-7]",
               "note with a source");
    check_text(state, note_text("2")->text,
               "2. No source here. [no source stated]", "note without a source");
    check_regions(state, "two notes");
    const HarnessFile *file = harness_file("inputs.kicad_sch");
    check_cond(state, (bool)(file != NULL
        && strstr(&harness.store[file->start], "(text \"Notes\"") != NULL),
        "heading of the notes");
    /* The largest number of long notes needs a higher region. */
    check_text(state, run_notes("", many_notes(32U, 80U)), "", "32 long notes");
    check_cond(state, place("inputs.kicad_sch"), "32 long notes");
    check_regions(state, "32 long notes");
    const CpLayoutText *last = note_text("32");
    check_cond(state, (bool)(strncmp(last->text, "32. word", 8U) == 0),
               "last note");
    size_t spaces = 0U;
    for (size_t i = 0U; last->text[i] != '\0'; ++i) {
        spaces += last->text[i] == ' ' || last->text[i] == '\n' ? 1U : 0U;
    }
    check_cond(state, (bool)(spaces == 83U && strchr(last->text, '\n') != NULL),
               "words of a note with more than one line");
}

/* The notes do not fit on the only permitted paper. They are never left out. */
static void test_full_notes(TestState *state)
{
    static char text[HARNESS_TEXT_CAP / 4];
    check_text(state, run_stage("\"sheet\": \"input-stage\",",
        "\"sheet\": \"input-stage\", \"paper\": \"A4\","), "",
        "root sheet on A4");
    (void)snprintf(text, sizeof text,
        "\"sheet\": \"input-stage\", \"paper\": \"A4\", \"notes\": %s,",
        many_notes(32U, 80U));
    check_text(state, run_stage("\"sheet\": \"input-stage\",", text),
               "layout_page_full", "notes higher than A4");
    check_text(state, harness.error.subject, "input-stage.kicad_sch",
               "sheet of the notes");
    check_text(state, harness.error.error.message,
               "The notes of the detail layout do not fit on the permitted paper. Select a larger paper or remove notes.",
               "advice for the notes");
    char word[401];
    (void)memset(word, 'a', sizeof word - 1U);
    word[sizeof word - 1U] = '\0';
    (void)snprintf(text, sizeof text,
        "\"sheet\": \"input-stage\", \"paper\": \"A4\", \"notes\": [{\"text\":\"%s\"}],",
        word);
    check_text(state, run_stage("\"sheet\": \"input-stage\",", text),
               "layout_page_full", "a word longer than A4");
    (void)snprintf(text, sizeof text,
        "\"sheet\": \"input-stage\", \"notes\": [{\"text\":\"%s\"}],", word);
    check_text(state, run_stage("\"sheet\": \"input-stage\",", text), "",
               "the word on a larger paper");
}

/* A plan with 32 notes in each of the layouts, and one more note. */
static void test_total(TestState *state, unsigned extra, const char *reason)
{
    static char text[HARNESS_TEXT_CAP / 2];
    size_t used = (size_t)snprintf(text, sizeof text, "\"layouts\": [");
    for (unsigned i = 0U; i < 8U + (extra > 0U ? 1U : 0U); ++i) {
        used += (size_t)snprintf(&text[used], sizeof text - used,
            "{\"sheet\":\"sheet%u\",\"style\":\"detail\",\"notes\":%s},", i,
            many_notes(i < 8U ? 32U : extra, 1U));
    }
    check_text(state, run_stage("\"layouts\": [", text), reason,
               "number of notes in the plan");
}

static void test_note_refusals(TestState *state)
{
    static const struct {
        const char *notes;
        const char *reason;
    } cases[] = {
        {"[]", ""},
        {"{}", "malformed_field"},
        {"[1]", "malformed_field"},
        {"[{}]", "missing_field"},
        {"[{\"source\":\"A\"}]", "missing_field"},
        {"[{\"text\":\"\"}]", "invalid_value"},
        {"[{\"text\":2}]", "malformed_field"},
        {"[{\"text\":\"A\",\"source\":\"\"}]", "invalid_value"},
        {"[{\"text\":\"A\",\"place\":1}]", "unsupported_field"},
        {"[{\"text\":\"A\\nB\"}]", "unsupported_text"},
        {"[{\"text\":\"${A}\"}]", "unsupported_text"},
        {"[{\"text\":\"A\",\"source\":\"@{B}\"}]", "unsupported_text"}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        check_text(state, run_notes("", cases[i].notes), cases[i].reason,
                   cases[i].notes);
    }
    char text[600];
    char word[402];
    (void)memset(word, 'a', sizeof word - 1U);
    word[401] = '\0';
    for (size_t length = 401U; length >= 400U; --length) {
        word[length] = '\0';
        (void)snprintf(text, sizeof text, "[{\"text\":\"%s\"}]", word);
        check_text(state, run_notes("", text),
                   length == 401U ? "limit_exceeded" : "", "length of a note");
    }
    for (size_t length = 64U; length >= 63U; --length) {
        word[length] = '\0';
        (void)snprintf(text, sizeof text,
                       "[{\"text\":\"A\",\"source\":\"%s\"}]", word);
        check_text(state, run_notes("", text),
                   length == 64U ? "limit_exceeded" : "", "length of a source");
    }
    check_text(state, run_notes("", many_notes(33U, 1U)), "limit_exceeded",
               "33 notes");
    test_total(state, 0U, "unknown_sheet");
    test_total(state, 1U, "limit_exceeded");
    /* Only the style detail draws notes. */
    static const char *const styles[] = {"simple", "overview"};
    for (size_t i = 0U; i < 2U; ++i) {
        char to[96];
        (void)snprintf(to, sizeof to,
            "\"style\": \"%s\", \"notes\": [{\"text\":\"A\"}]", styles[i]);
        check_text(state, run_stage("\"style\": \"detail\"", to),
                   "notes_not_supported", styles[i]);
        check_text(state, harness.error.subject, "input-stage", styles[i]);
    }
}

/* Revision */

static void test_revision(TestState *state)
{
    static char plain[HARNESS_TEXT_CAP * 4];
    static const char member[] = "\"project\": \"input-stage\",";
    static const struct {
        const char *text;
        const char *reason;
    } cases[] = {
        {"\"revision\": \"\",", "invalid_value"},
        {"\"revision\": 2,", "malformed_field"},
        {"\"revision\": \"A\\u0001\",", "unsupported_text"},
        {"\"revision\": \"A\\nB\",", "unsupported_text"},
        {"\"revision\": \"${REV}\",", "unsupported_text"},
        {"\"revision\": \"0123456789012345678901234567890\",", ""},
        {"\"revision\": \"01234567890123456789012345678901\",", "limit_exceeded"}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        char to[128];
        (void)snprintf(to, sizeof to, "%s %s", member, cases[i].text);
        check_text(state, run_stage(member, to), cases[i].reason,
                   cases[i].text);
    }
    check_text(state, run_stage(member, member), "", "no revision");
    const size_t used = harness.store_used;
    check_cond(state, (bool)(used < sizeof plain), "size of the sheets");
    (void)memcpy(plain, harness.store, used < sizeof plain ? used : 0U);
    check_text(state, run_stage(member,
        "\"project\": \"input-stage\", \"revision\": \"B \\\"2\\\"\","), "",
        "revision");
    /* Without the line of the revision, no byte is different. */
    size_t at = 0U;
    for (size_t i = 0U; i < harness.file_count; ++i) {
        static const char line[] = "\n\t\t(rev \"B \\\"2\\\"\")";
        const char *text = &harness.store[harness.files[i].start];
        const char *found = strstr(text, line);
        const char *block = strstr(text, "\n\t(title_block\n\t\t(title \"");
        check_cond(state, (bool)(found != NULL && block != NULL
            && found > block && strncmp(&found[sizeof line - 1U], "\n\t)", 3U)
                == 0), "revision in the title block");
        const size_t head = found == NULL ? 0U : (size_t)(found - text);
        const size_t tail = strlen(text) - head - (sizeof line - 1U);
        check_cond(state, (bool)(memcmp(&plain[at], text, head) == 0
            && memcmp(&plain[at + head], &text[head + sizeof line - 1U],
                      tail + 1U) == 0), "bytes without the revision");
        at += head + tail + 1U;
    }
    check_cond(state, (bool)(at == used), "size without the revision");
}

/* The manifest and the report have the state of the index for each instance. */
static void test_manifest(TestState *state)
{
    static CpSchemRun run;
    static char text[262144];
    static const char *const states[] = {"\"pin_index\":\"not_applicable\"",
        "\"pin_index\":\"on_sheet\"", "\"pin_index\":\"omitted\""};
    run.design = harness.design;
    size_t before = 0U;
    for (size_t i = 0U; i < 3U; ++i) {
        CpSink sink;
        run.design.sheets[0].pin_index = (CpPinIndex)i;
        cp_sink_buffer(&sink, text, sizeof text);
        check_cond(state, (bool)(cp_schem_manifest_write(&run, &sink)
            && !cp_sink_overflowed(&sink)
            && strstr(text, states[i]) != NULL), states[i]);
        check_cond(state, (bool)(strstr(text, "\"revision\":\"B") != NULL),
                   "revision in the manifest");
        /* The budget is checked before the layout gives a state. */
        check_cond(state, (bool)(i == 0U || sink.len <= before),
                   "size of the manifest");
        before = i == 0U ? sink.len : before;
    }
    run.design.revision[0] = '\0';
    CpSink sink;
    cp_sink_buffer(&sink, text, sizeof text);
    check_cond(state, (bool)(cp_schem_manifest_write(&run, &sink)
        && strstr(text, "\"revision\":null") != NULL), "no revision");
}

/* Print the rows of a sheet file for the comparison with KiCad. */
static int print_rows(const char *path)
{
    if (!harness_load(path, sheet_text, sizeof sheet_text)
        || !index_read(sheet_text, &rows)) {
        (void)fprintf(stderr, "no index: %s\n",
                      rows.defect == NULL ? "file" : rows.defect);
        return 1;
    }
    for (size_t i = 0U; i < rows.row_count; ++i) {
        const IndexRow *row = &rows.rows[i];
        (void)printf("%s.%s|%s|%s|%s\n", row->title, row->cell[0],
                     row->cell[1], row->cell[2], row->cell[3]);
    }
    return 0;
}

int main(int argc, char **argv)
{
    TestState state = {0, 0};
    if (argc == 3 && strcmp(argv[1], "--rows") == 0) {
        return print_rows(argv[2]);
    }
    harness_vertical = true;
    test_rows(&state);
    test_check(&state);
    test_reused(&state);
    test_not_applicable(&state);
    test_long_index(&state);
    test_words(&state);
    test_same_names(&state);
    test_omitted(&state);
    test_identifiers(&state);
    test_notes(&state);
    test_full_notes(&state);
    test_note_refusals(&state);
    test_revision(&state);
    test_manifest(&state);
    if (state.failures != 0) {
        (void)fprintf(stderr, "%d of %d checks failed\n", state.failures,
                      state.checks);
        return 1;
    }
    (void)printf("PASS %d checks\n", state.checks);
    return 0;
}
