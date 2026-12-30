/* Paired runs of Copperline and KiCad (#58, C7). KiCad decides: each native value of the rules
 * that need a proof of KiCad must be the one that KiCad has.
 *
 *     make name=<name> seed=<number> out=<board>       write a generated board
 *     plan board=<board> dir=<directory>               write round0/b.kicad_dru to round5/...
 *     compare board=<board> dir=<directory> version=<version of KiCad>
 *     fills board=<board that KiCad filled> other=<path of a work file>
 *
 * plan measures all objects of the board, and writes custom rules with a limit just above and
 * just below each native value. A test script starts KiCad for each round, and compare measures
 * again and compares the verdicts. It fails for each difference without a known reason. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/text.h"
#include "measure_kicad.h"

enum { REPORT_CAP = 33554432 };

static MkBoard board;
static MkFindings findings;
static CpDrcReport report;
static CpDrcWork drc_work;
static char text[REPORT_CAP];
static int argument_count;
static char **arguments;

static const char *argument(const char *name)
{
    const size_t len = strlen(name);
    for (int i = 2; i < argument_count; ++i) {
        if (strncmp(arguments[i], name, len) == 0 && arguments[i][len] == '=') {
            return &arguments[i][len + 1U];
        }
    }
    return "";
}

/* ---- The files of KiCad ---------------------------------------------------------------- */

/* The limits of the project are off, and also the checks that no rule here needs. The values are
 * those that mk_open gives to Copperline. */
static const char project[] =
    "{\"board\": {\"design_settings\": {\"rules\": {\"min_clearance\": 0.0,\n"
    " \"min_connection\": 0.0, \"min_track_width\": 0.0, \"min_groove_width\": 0.5,\n"
    " \"use_height_for_length_calcs\": true},\n"
    " \"rule_severities\": {\"annular_width\": \"ignore\", \"copper_edge_clearance\": \"ignore\",\n"
    " \"drill_out_of_range\": \"ignore\", \"hole_clearance\": \"ignore\",\n"
    " \"hole_to_hole\": \"ignore\", \"holes_co_located\": \"ignore\",\n"
    " \"invalid_outline\": \"ignore\", \"isolated_copper\": \"ignore\",\n"
    " \"lib_footprint_issues\": \"ignore\", \"lib_footprint_mismatch\": \"ignore\",\n"
    " \"npth_inside_courtyard\": \"ignore\", \"pth_inside_courtyard\": \"ignore\",\n"
    " \"silk_edge_clearance\": \"ignore\", \"silk_over_copper\": \"ignore\",\n"
    " \"silk_overlap\": \"ignore\", \"solder_mask_bridge\": \"ignore\",\n"
    " \"starved_thermal\": \"ignore\", \"text_height\": \"ignore\",\n"
    " \"text_thickness\": \"ignore\", \"track_dangling\": \"ignore\",\n"
    " \"unconnected_items\": \"ignore\", \"via_dangling\": \"ignore\"}}},\n"
    " \"meta\": {\"filename\": \"b.kicad_pro\", \"version\": 3},\n"
    " \"net_settings\": {\"classes\": [{\"name\": \"Default\", \"clearance\": 0.0,\n"
    " \"diff_pair_gap\": 0.0, \"microvia_diameter\": 0.3, \"track_width\": 0.2,\n"
    " \"via_diameter\": 0.6, \"via_drill\": 0.3, \"priority\": 2147483647}],\n"
    " \"meta\": {\"version\": 5}}}\n";

static FILE *open_round(unsigned round, const char *name, const char *mode)
{
    char path[CP_PATH_CAP];
    (void)snprintf(path, sizeof path, "%s/round%u/%s", argument("dir"), round, name);
    FILE *file = fopen(path, mode);
    if (file == NULL) {
        printf("cannot open %s\n", path);
    }
    return file;
}

/* Print the rounds that KiCad must run. */
static int plan(void)
{
    if (!mk_open(&board, argument("board"))) {
        return 1;
    }
    printf("rounds=");
    for (unsigned round = 0U; round < (unsigned)MK_ROUNDS; ++round) {
        FILE *settings = open_round(round, "b.kicad_pro", "wb");
        FILE *rules = settings == NULL ? NULL : open_round(round, "b.kicad_dru", "wb");
        if (rules == NULL) {
            return 1;
        }
        const bool any = mk_write_rules(&board, round, rules);
        (void)fputs(project, settings);
        if (fclose(rules) != 0 || fclose(settings) != 0) {
            return 1;
        }
        if (any) {
            printf("%u;", round);
        }
    }
    printf("\n");
    return 0;
}

/* ---- The reports ----------------------------------------------------------------------- */

/* The number in the name of a rule such as mk12, or CP_BOARD_NONE. */
static uint32_t rule_in(const char *description)
{
    const char *at = strstr(description, "mk");
    if (at == NULL || at[2] < '0' || at[2] > '9') {
        return CP_BOARD_NONE;
    }
    return (uint32_t)strtoul(at + 2, NULL, 10);
}

static CpBoardRef object_of(const CpDrcItem *item)
{
    char uuid[CP_OBL_UUID_CAP];
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    size_t len = 0U;
    for (size_t i = 0U; i < (size_t)CP_DRC_ID_BYTES; ++i) {
        const bool dash = (bool)(i == 4U || i == 6U || i == 8U || i == 10U);
        len += (size_t)snprintf(uuid + len, sizeof uuid - len, "%s%02x", dash ? "-" : "",
                                (unsigned)item->id[i]);
    }
    if (item->has_uuid) {
        (void)cp_board_uuid_find(&board.index, uuid, &ref);
    }
    return ref;
}

static void add_finding(const CpDrcFinding *from, unsigned round)
{
    MkFinding *finding = &findings.items[findings.count];
    finding->round = round;
    finding->type = from->check;
    (void)snprintf(finding->text, sizeof finding->text, "%.*s", (int)from->description.len,
                   from->description.text);
    finding->check = rule_in(finding->text);
    for (size_t i = 0U; i < 2U; ++i) {
        const CpBoardRef none = {CP_BOARD_KIND_NONE, 0U};
        CpBoardFacts facts;
        finding->objects[i] = i < from->item_count
            ? object_of(&report.items[from->first_item + i]) : none;
        finding->nets[i] = cp_board_facts(&board.index, finding->objects[i], &facts)
            ? facts.net : CP_BOARD_NONE;
    }
    findings.count++;
}

/* A list that KiCad cut can miss a finding. The canary makes a long list by itself. */
static bool lists_complete(unsigned round)
{
    bool complete = true;
    for (size_t i = 0U; i < cp_drc_check_count(); ++i) {
        if (cp_drc_cut(&report, i) && i != cp_drc_check_find("assertion_failure")) {
            printf("KiCad cut the list %s of round %u.\n", cp_drc_key(&report, i), round);
            complete = false;
        }
    }
    return complete;
}

static bool read_round(unsigned round)
{
    const CpDrcExpected expected = {"b.kicad_pcb", argument("version")};
    CpError error;
    bool canary = false;
    FILE *file = open_round(round, "report.json", "rb");
    if (file == NULL) {
        return false;
    }
    const size_t len = fread(text, 1U, sizeof text, file);
    const bool read = (bool)(ferror(file) == 0 && len < sizeof text);
    if (fclose(file) != 0 || !read
        || !cp_drc_read(text, len, &expected, &report, &drc_work, &error)) {
        printf("The report of round %u is refused: %s\n", round, read ? error.message : "size");
        return false;
    }
    for (size_t i = 0U; i < report.count && findings.count < (uint32_t)MK_FINDINGS; ++i) {
        add_finding(&report.findings[i], round);
        canary = (bool)(canary
                        || strstr(findings.items[findings.count - 1U].text, MK_CANARY) != NULL);
    }
    if (!canary) {
        printf("KiCad did not use the rules of round %u.\n", round);
    }
    return (bool)(lists_complete(round) && canary);
}

/* ---- The comparison -------------------------------------------------------------------- */

/* The results of one rule. An object counts as compared if one of its limits was compared. */
typedef struct {
    unsigned objects;
    unsigned compared;
    unsigned limits;
    unsigned known[MK_WHY_COUNT];
    unsigned not_checked;
    int64_t error;
} Row;

static Row rows[CP_OBL_RULE_COUNT];

static void print_check(uint32_t number)
{
    const MkCheck *check = &board.checks[number];
    char name[128];
    printf("  mk%u %s", (unsigned)number, cp_obl_rule(check->rule)->name);
    for (uint32_t i = 0U; i < check->net_count; ++i) {
        (void)cp_board_text_copy(&board.index, board.index.nets[check->nets[i]].name, name,
                                 sizeof name);
        printf(" %s", name);
    }
    if (check->part != CP_BOARD_NONE) {
        (void)cp_board_text_copy(&board.index, board.index.footprints[check->part].reference, name,
                                 sizeof name);
        printf(" %s", name);
    }
    printf(": %.6f to %.6f, error %.6f. %s\n", (double)check->low / 1e6,
           (double)check->high / 1e6, (double)check->error / 1e6, check->note);
}

static void print_findings(uint32_t number, unsigned round)
{
    unsigned printed = 0U;
    for (uint32_t i = 0U; i < findings.count && printed < 6U; ++i) {
        if (findings.items[i].check == number && findings.items[i].round == round) {
            printf("    KiCad: %s\n", findings.items[i].text);
            printed++;
        }
    }
}

/* Return false for a difference without a known reason. */
static bool compare_side(uint32_t number, MkSide side, Row *row)
{
    static const char *const names[] = {"pass", "low", "high"};
    const MkCheck *check = &board.checks[number];
    const bool violated = mk_violated(&board, &findings, number, side);
    row->limits++;
    if (violated == (bool)(check->states[side] == CP_OBL_FAIL)) {
        return true;
    }
    const MkWhy why = mk_why(&board, &findings, number, side);
    row->known[why]++;
    if (why == MK_WHY_DEFECT || argument("verbose")[0] != '\0') {
        print_check(number);
        printf("    limit %s %.6f to %.6f: Copperline %s, KiCad %s (%s)\n", names[side],
               (double)check->limits[side].min / 1e6, (double)check->limits[side].max / 1e6,
               cp_obl_state_name(check->states[side]), violated ? "FAIL" : "PASS",
               mk_why_name(why));
        print_findings(number, mk_round(check->rule, side));
    }
    return (bool)(why != MK_WHY_DEFECT);
}

static bool compare_check(uint32_t number)
{
    const MkCheck *check = &board.checks[number];
    Row *row = &rows[check->rule];
    bool good = true;
    bool compared = false;
    row->objects++;
    for (int i = 0; i < (int)MK_READ; ++i) {
        if (check->has_value && check->used[i] && check->states[i] != CP_OBL_NOT_CHECKED) {
            good = compare_side(number, (MkSide)i, row) && good;
            compared = true;
        }
    }
    row->compared += compared ? 1U : 0U;
    row->not_checked += compared ? 0U : 1U;
    row->error = compared && check->error > row->error ? check->error : row->error;
    if (!compared && argument("verbose")[0] != '\0') {
        print_check(number);
        printf("    not checked: %s\n", cp_obl_reason_name(check->reasons[MK_PASS]));
    }
    return good;
}

/* One line for each rule, such as "pair.gap: 40 objects, 40 compared, 120 limits, not-parallel 3,
 * 0 not checked". The test script has the expected lines. */
static void print_rows(void)
{
    for (int i = 0; i < (int)CP_OBL_RULE_COUNT; ++i) {
        const Row *row = &rows[i];
        if (row->objects == 0U) {
            continue;
        }
        printf("%s: %u objects, %u compared, %u limits, %u not checked",
               cp_obl_rule((CpOblRuleId)i)->name, row->objects, row->compared, row->limits,
               row->not_checked);
        for (int k = 0; k < (int)MK_WHY_COUNT; ++k) {
            if (row->known[k] > 0U) {
                printf(", %u %s", row->known[k], mk_why_name((MkWhy)k));
            }
        }
        printf(" [error %.6f]\n", (double)row->error / 1e6);
    }
}

static int compare(void)
{
    if (!mk_open(&board, argument("board"))) {
        return 1;
    }
    bool good = true;
    for (unsigned round = 0U; round < (unsigned)MK_ROUNDS; ++round) {
        const char at[2] = {(char)('0' + round), '\0'};
        if (strstr(argument("rounds"), at) != NULL) {
            good = read_round(round) && good;
        }
    }
    for (uint32_t i = 0U; i < board.count; ++i) {
        good = compare_check(i) && good;
    }
    print_rows();
    return good ? 0 : 1;
}

int main(int argc, char **argv)
{
    const char *command = argc < 2 ? "" : argv[1];
    argument_count = argc;
    arguments = argv;
    if (cp_text_is(command, "make")) {
        return mk_make_board(argument("name"), argument("out"),
                             (uint32_t)strtoul(argument("seed"), NULL, 10)) ? 0 : 1;
    }
    if (cp_text_is(command, "plan")) {
        return plan();
    }
    if (cp_text_is(command, "compare")) {
        return compare();
    }
    if (cp_text_is(command, "fills")) {
        return mk_compare_fills(argument("board"), argument("other"));
    }
    fprintf(stderr, "unknown command\n");
    return 2;
}
