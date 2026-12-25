/* Unit tests for the recognition of circuits.
 * Usage: copperline-recognise-tests <fixtures/recognition> <layout profile>
 *        copperline-recognise-tests --counts <board>
 *        copperline-recognise-tests --lists
 * The second form prints the number of matches and possible matches of each
 * kind. .github/checks/board-recognition.sh uses it. The last form prints the
 * complete list of the obligations of each small board, in the format of
 * circuit-obligations.txt. Read each changed line before you copy it to that
 * file. */
#include <stdio.h>
#include <string.h>
#include "recognise_board.h"
#include "recognise_cases.h"
#include "recognise_list.h"
#include "../src/board_workspace.h"
#include "../src/layout_obligation_file.h"
#include "../src/recognise.h"
#include "../src/recognise_circuit.h"
#include "../src/recognise_name.h"

enum {
    LIST_CAP = 4096,
    RUNS = 10, /* Of each board file and of O1. */
    CASE_RUNS = 3 /* Of each small circuit. */
};

static int failures = 0;
static TestBoard board;
static CpRecognition result;
static CpRecognition again;
static CpOblSet set;
static CpOblSet second_set;
static CpError error;

static void check(bool ok, const char *label, const char *detail)
{
    if (!ok) {
        failures++;
        printf("FAIL %s: %s\n", label, detail);
    }
}

/* Write the matches in the format of the cases. */
static void list_matches(const CpRecognition *found, char out[LIST_CAP])
{
    size_t used = 0U;
    out[0] = '\0';
    for (size_t i = 0U; i < found->match_count && used < (size_t)LIST_CAP; ++i) {
        const CpRecogMatch *match = &found->matches[i];
        int written = snprintf(out + used, (size_t)LIST_CAP - used, "%s%s %s;",
                               match->possible ? "?" : "", cp_recog_kind_name(match->kind),
                               match->name);
        used += written > 0 ? (size_t)written : 0U;
    }
}

static bool run(const char *source, CpOblSet *obligations)
{
    memset(&error, 0, sizeof error);
    return test_board_make(&board, source)
        && cp_recognise(&result, &board.index, obligations, &error);
}

static bool same_matches(const CpRecogMatch *left, const CpRecogMatch *right)
{
    bool same = left->kind == right->kind && left->possible == right->possible
        && left->number_count == right->number_count && left->fact_count == right->fact_count
        && strcmp(left->name, right->name) == 0 && strcmp(left->missing, right->missing) == 0;
    for (size_t i = 0U; same && i < left->fact_count; ++i) {
        same = strcmp(left->facts[i], right->facts[i]) == 0;
    }
    return same;
}

/* Each complete match has evidence and obligations. A possible match says what
 * is missing and has no obligation. */
static void check_evidence(const char *label)
{
    for (size_t i = 0U; i < result.match_count; ++i) {
        const CpRecogMatch *match = &result.matches[i];
        check(match->fact_count > 0U, label, "a match has no fact");
        check(!match->possible || match->missing[0] != '\0', label, "a possible match has no reason");
        check(match->possible == (match->number_count == 0U), label, "the obligations are wrong");
    }
    for (size_t i = 0U; i < set.count; ++i) {
        const CpObligation *item = &set.items[i];
        check(item->unconfirmed, label, "an obligation is confirmed");
        check(item->origin == CP_OBL_ORIGIN_ENGINE, label, "an obligation has another origin");
        check(item->limit_count == 0U, label, "an obligation has an invented limit");
        check(item->object_count > 0U && item->statement[0] != '\0' && item->match[0] != '\0',
              label, "an obligation is empty");
    }
}

/* The outputs of the converters in this circuit or board, or NULL. */
static const char *outputs_of(const char *name)
{
    for (unsigned i = 0U; i < recognise_outputs_count; ++i) {
        if (strcmp(recognise_outputs[i].name, name) == 0) {
            return recognise_outputs[i].outputs;
        }
    }
    return NULL;
}

/* Each object of each obligation is a proven object of its match, and the feedback net of each
 * converter reads one of these outputs. */
static void check_proven(const char *label, const CpBoardIndex *index, const char *outputs)
{
    const char *text = test_find_unproven(&result, index, &set, outputs);
    check(text == NULL, label, text == NULL ? "" : text);
}

/* ---- Objects of the obligations ---------------------------------------- */

/* Find an obligation with this rule and these objects. */
static void check_objects(const char *label, CpOblRuleId rule, const char *objects)
{
    char found[LIST_CAP];
    char last[LIST_CAP] = "no obligation with this rule";
    for (size_t i = 0U; i < set.count; ++i) {
        if (set.items[i].rule == rule) {
            (void)test_list_objects(&set, &set.items[i], found, sizeof found);
            if (objects != NULL && strcmp(found, objects) == 0) {
                return;
            }
            memcpy(last, found, sizeof last);
        }
    }
    if (objects != NULL || strcmp(last, "no obligation with this rule") != 0) {
        printf("%s: expected \"%s\"\n", label, objects != NULL ? objects : "no obligation");
        check(false, label, last);
    }
}

/* The same board gives the same result, and a second run adds nothing. */
static void check_repeat(const char *label, const CpBoardIndex *index, size_t runs)
{
    size_t count = set.count;
    for (size_t i = 0U; i < runs; ++i) {
        cp_obl_init(&second_set);
        check(cp_recognise(&again, index, &second_set, &error), label, "a run failed");
        bool same = again.match_count == result.match_count && second_set.count == count;
        for (size_t k = 0U; same && k < again.match_count; ++k) {
            same = same_matches(&result.matches[k], &again.matches[k]);
        }
        for (size_t k = 0U; same && k < count; ++k) {
            same = set.items[k].rule == second_set.items[k].rule
                && strcmp(set.items[k].match, second_set.items[k].match) == 0;
        }
        check(same, label, "two runs are different");
    }
    check(cp_recognise(&again, index, &set, &error) && again.added == 0U
              && set.count == count, label, "a second run added obligations");
    check(cp_recognise(&again, index, NULL, &error)
              && again.match_count == result.match_count && again.number_count == 0U,
          label, "a run without a set is different");
}

/* ---- All obligations of a circuit -------------------------------------- */

static char golden[LINES_CAP * 4];
static bool print_lists = false;

/* Read the complete lists of the obligations. */
static bool read_golden(const char *directory)
{
    char path[1024];
    (void)snprintf(path, sizeof path, "%s/circuit-obligations.txt", directory);
    FILE *file = fopen(path, "rb");
    size_t len = file == NULL ? 0U : fread(golden, 1U, sizeof golden - 1U, file);
    golden[len] = '\0';
    if (file != NULL) {
        (void)fclose(file);
    }
    return (bool)(len > 0U && len + 1U < sizeof golden);
}

/* The obligations must be those of the list: none is missing, none is new. */
static void check_golden(const char *name)
{
    static char found[LINES_CAP];
    static char expected[LINES_CAP];
    char title[LIST_CAP];
    check(test_list_obligations(&set, true, found), name, "the list is too long");
    (void)snprintf(title, sizeof title, "## %s\n", name);
    if (print_lists) {
        printf("%s%s", title, found);
        return;
    }
    const char *start = strstr(golden, title);
    expected[0] = '\0';
    if (start != NULL) {
        start += strlen(title);
        const char *end = strstr(start, "## ");
        size_t len = end == NULL ? strlen(start) : (size_t)(end - start);
        if (len < sizeof expected) {
            memcpy(expected, start, len);
            expected[len] = '\0';
        }
    }
    if (start == NULL || strcmp(found, expected) != 0) {
        printf("%s: the complete list is now\n%s", name, found);
        check(false, name, start == NULL ? "no list of all obligations" : "the obligations changed");
    }
}

/* Write one line for each match, with its facts. */
static bool list_facts(const CpRecognition *found, char out[LINES_CAP])
{
    size_t used = 0U;
    out[0] = '\0';
    for (size_t i = 0U; i < found->match_count; ++i) {
        const CpRecogMatch *match = &found->matches[i];
        if (used + ((size_t)CP_RECOG_FACTS + 3U) * (size_t)CP_RECOG_FACT_CAP >= (size_t)LINES_CAP) {
            return false;
        }
        used += (size_t)snprintf(out + used, (size_t)LINES_CAP - used, "%s%s %s",
                                 match->possible ? "?" : "", cp_recog_kind_name(match->kind),
                                 match->name);
        for (size_t k = 0U; k < match->fact_count; ++k) {
            used += (size_t)snprintf(out + used, (size_t)LINES_CAP - used, " | %s", match->facts[k]);
        }
        used += (size_t)snprintf(out + used, (size_t)LINES_CAP - used, " | %s\n", match->missing);
    }
    return true;
}

/* The order of the parts in the file must have no effect. */
static void check_orders(const RecogniseCase *item)
{
    static char source[LINES_CAP];
    static char found[LINES_CAP];
    static char expected[LINES_CAP];
    static char expected_facts[LINES_CAP];
    static char found_facts[LINES_CAP];
    check(test_list_obligations(&set, false, expected), item->name, "the list is too long");
    for (unsigned order = 0U; order < (unsigned)ORDERS; ++order) {
        cp_obl_init(&second_set);
        bool made = test_reorder(item->board, order, source) && test_board_make(&board, source)
            && cp_recognise(&again, &board.index, &second_set, &error)
            && test_list_obligations(&second_set, false, found);
        check(made, item->name, "the board in another order failed");
        if (made && !test_same_lines(expected, found)) {
            printf("order %u, expected\n%sfound\n%s", order, expected, found);
            check(false, item->name, "another order of the parts gives other obligations");
        }
        check(list_facts(&result, expected_facts) && list_facts(&again, found_facts), item->name,
              "the facts are too long");
        if (made && !test_same_lines(expected_facts, found_facts)) {
            printf("order %u, expected\n%sfound\n%s", order, expected_facts, found_facts);
            check(false, item->name, "another order of the parts gives other matches");
        }
    }
}

static void check_case(const RecogniseCase *item)
{
    char found[LIST_CAP];
    cp_obl_init(&set);
    if (!run(item->board, &set)) {
        check(false, item->name, error.message);
        return;
    }
    list_matches(&result, found);
    check(strcmp(found, item->expected) == 0, item->name, found);
    check(result.examined.unnamed == 0U, item->name, "an obligation has no usable objects");
    check_evidence(item->name);
    check_proven(item->name, &board.index, outputs_of(item->name));
    for (unsigned i = 0U; i < recognise_objects_count; ++i) {
        if (strcmp(recognise_objects[i].name, item->name) == 0) {
            check_objects(item->name, recognise_objects[i].rule, recognise_objects[i].objects);
        }
    }
    check_golden(item->name);
    check_repeat(item->name, &board.index, (size_t)CASE_RUNS);
    check_orders(item);
}

/* Remove one part, with its pads, from a board. Return false after the last. */
static bool without_part(const char *source, size_t skip, char out[LIST_CAP], char name[16])
{
    size_t part = 0U;
    size_t used = 0U;
    bool removed = false;
    for (const char *line = source; *line != '\0';) {
        const char *end = strchr(line, '\n');
        size_t len = (size_t)(end - line) + 1U;
        part += line[0] == '.' ? 0U : 1U;
        if (part == skip + 1U) {
            if (line[0] != '.') {
                (void)snprintf(name, 16U, "%.*s", (int)strcspn(line, "|"), line);
            }
            removed = true;
        } else if (used + len < (size_t)LIST_CAP) {
            memcpy(out + used, line, len);
            used += len;
        }
        line += len;
    }
    out[used] = '\0';
    return removed;
}

/* A match without its evidence is a guess. Remove each part of each circuit and
 * look at the first match, which is the circuit of the case. */
static void check_removed(const RecogniseCase *item, const char *part, const char *expected)
{
    char source[LIST_CAP];
    char found[LIST_CAP];
    char name[16];
    for (size_t i = 0U; without_part(item->board, i, source, name); ++i) {
        if (strcmp(name, part) != 0) {
            continue;
        }
        check(run(source, NULL), item->name, "a run without one part failed");
        list_matches(&result, found);
        check(strcmp(found, expected) == 0, item->name, found);
        return;
    }
    check(false, item->name, "the part to remove is not there");
}

/* A changed text ends the decisions of an engineer about an obligation. */
static char texts[1024][CP_OBL_TEXT_CAP];

static void keep_texts(void)
{
    for (size_t i = 0U; i < set.count && i < sizeof texts / sizeof texts[0]; ++i) {
        memcpy(texts[i], set.items[i].match, sizeof texts[i]);
    }
}

static size_t changed_texts(void)
{
    size_t count = 0U;
    for (size_t i = 0U; i < set.count && i < sizeof texts / sizeof texts[0]; ++i) {
        count += strcmp(texts[i], set.items[i].match) != 0 ? 1U : 0U;
    }
    return count;
}

static const RecogniseCase *find_case(const char *name)
{
    for (unsigned i = 0U; i < recognise_circuit_count; ++i) {
        if (strcmp(recognise_circuits[i].name, name) == 0) {
            return &recognise_circuits[i];
        }
    }
    for (unsigned i = 0U; i < recognise_decoy_count; ++i) {
        if (strcmp(recognise_decoys[i].name, name) == 0) {
            return &recognise_decoys[i];
        }
    }
    check(false, name, "no circuit has this name");
    return &recognise_circuits[0];
}

static void test_removed(void)
{
    static const struct {
        const char *name;
        const char *part;
        const char *expected;
    } items[] = {
        {"buck converter", "L1", "decoupling U1;"},
        {"buck converter", "C2", "?converter U1;decoupling U1;"},
        {"half bridge with a gate driver and a shunt", "U1",
         "?converter L1;sense_resistor R3;decoupling U2;"},
        {"half bridge with a gate driver and a shunt", "U2",
         "converter L1;gate_driver U1;gate_driver U1;?sense_resistor R3;decoupling U1;"},
        {"crystal with load capacitors", "U1", "?crystal Y1;"},
        {"USB pair with series resistors and protection", "U1",
         "?pair USB_DP;protection U2;"},
        {"USB pair with series resistors and protection", "J1",
         "?pair MCU_DP;?protection U2;decoupling U1;"},
        {"CAN pair with a choke", "J1", "?pair CAN_H_IC;?protection L1;decoupling U1;"},
        {"clock and reset", "J1", "decoupling U1;"}
    };
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        check_removed(find_case(items[i].name), items[i].part, items[i].expected);
    }
}

/* Eight data lines, a strobe pair and a mask. */
static size_t memory_board(char *out, size_t cap, bool strobe)
{
    static const char *const heads[] = {"U1|Package_BGA:BGA-256|SOC|s1|0|0|0\n",
                                        "U2|Package_BGA:BGA-96|DDR|s1|20000|0|0\n"};
    size_t used = 0U;
    for (size_t part = 0U; part < 2U; ++part) {
        used += (size_t)snprintf(out + used, cap - used, "%s", heads[part]);
        for (unsigned bit = 0U; bit < 16U; ++bit) {
            used += (size_t)snprintf(out + used, cap - used, ".A%u|DQ%u|bidirectional|/DDR.DQ%u\n",
                                     bit, bit, bit);
        }
        for (unsigned lane = 0U; strobe && lane < 2U; ++lane) {
            used += (size_t)snprintf(out + used, cap - used,
                ".B%u|DQS%u_P|bidirectional|/DDR.DQS%u_P\n.C%u|DQS%u_N|bidirectional|/DDR.DQS%u_N\n"
                ".D%u|DM%u|bidirectional|/DDR.DM%u\n",
                lane, lane, lane, lane, lane, lane, lane, lane, lane);
        }
    }
    return used;
}

static void test_memory(void)
{
    char source[LIST_CAP];
    char found[LIST_CAP];
    check(memory_board(source, sizeof source, true) < sizeof source, "memory", "too long");
    cp_obl_init(&set);
    check(run(source, &set), "memory", error.message);
    list_matches(&result, found);
    check(strcmp(found, "memory_lane U1;memory_lane U1;pair /DDR.DQS0_P;"
                        "pair /DDR.DQS1_P;") == 0, "memory", found);
    check_evidence("memory");
    check_repeat("memory", &board.index, (size_t)RUNS);
    (void)memory_board(source, sizeof source, false);
    check(run(source, NULL), "memory", error.message);
    list_matches(&result, found);
    check(strcmp(found, "?memory_lane U1;?memory_lane U1;") == 0, "memory without a strobe", found);
}

/* An edit moves the parts. The obligations must stay the same, also those with
 * the nearest capacitor. */
static void test_moved(void)
{
    static const char source[] =
        "U1|Package_QFP:LQFP-32|MCU|s1|0|0|0\n.1|VDD|power_in|+3V3|0|0\n.2|VSS|power_in|GND|1000|0\n"
        "C1|Capacitor_SMD:C_0402|100n|s1|1000|1000|0\n.1||passive|+3V3\n.2||passive|GND\n"
        "C2|Capacitor_SMD:C_0402|100n|s1|30000|1000|0\n.1||passive|+3V3\n.2||passive|GND\n";
    cp_obl_init(&set);
    check(run(source, &set), "moved", error.message);
    size_t count = set.count;
    uint64_t design = result.design_hash;
    keep_texts();
    check(strstr(result.matches[0].facts[1], "C1") != NULL, "moved", result.matches[0].facts[1]);
    test_board_move(&board, "C1", 40000L, 0L);
    test_board_move(&board, "C2", 1000L, 1000L);
    check(cp_recognise(&result, &board.index, &set, &error) && set.count == count
              && result.added == 0U, "moved", "a moved part gave new obligations");
    check(changed_texts() == 0U, "moved", "a moved part changed the text of an obligation");
    check(design != 0U && result.design_hash == design, "moved", "a moved part changed the design");
    check(strstr(result.matches[0].facts[1], "C1") != NULL, "moved", result.matches[0].facts[1]);
    cp_obl_init(&set);
    check(cp_recognise(&result, &board.index, &set, &error)
              && strstr(result.matches[0].facts[1], "C2") != NULL, "moved",
          "a new set does not use the nearest capacitor");
}

/* A circuit whose supply has a capacitor C1 to the correct ground and C2 to another one. */
typedef struct {
    const char *name;
    const char *board;
    const char *supply;
    const char *ground;
    const char *other;
    CpOblRuleId rule;
} TwoGrounds;

/* Write the board. near is the part beside the IC. With exchanged, C1 has the wrong ground. */
static void two_ground_board(const TwoGrounds *item, unsigned variant, bool exchanged, char out[LIST_CAP])
{
    const bool near = (bool)((variant & 1U) != 0U);
    const bool last = (bool)((variant & 2U) != 0U);
    const char *grounds[2] = {exchanged ? item->other : item->ground, exchanged ? item->ground : item->other};
    char caps[2][160];
    for (unsigned i = 0U; i < 2U; ++i) {
        (void)snprintf(caps[i], sizeof caps[i], "C%u|C|10u|s1|%s|0|0\n.1||passive|%s\n.2||passive|%s\n", i + 1U,
                       (bool)(i == 0U) == near ? "1000" : "30000", item->supply, grounds[i]);
    }
    (void)snprintf(out, (size_t)LIST_CAP, "%s%s%s%s", (variant & 4U) != 0U ? caps[last ? 1U : 0U] : "", item->board,
                   caps[last ? 0U : 1U], (variant & 4U) != 0U ? "" : caps[last ? 1U : 0U]);
}

/* Each obligation of the last run names C1, and none names C2. */
static void check_first_capacitor(const TwoGrounds *item, const char *step)
{
    char found[LIST_CAP];
    size_t named = 0U;
    size_t rules = 0U;
    for (size_t i = 0U; i < result.number_count; ++i) {
        const CpObligation *obligation = &set.items[result.numbers[i] - 1U];
        (void)test_list_objects(&set, obligation, found, sizeof found);
        check(strstr(found, "C2") == NULL, item->name, step);
        named += strstr(found, "C1.") != NULL ? 1U : 0U;
        rules += obligation->rule == item->rule && strstr(found, "C1.1") != NULL ? 1U : 0U;
    }
    check(named > 0U && rules == 1U, item->name, step);
}

/* The obligations name the capacitor that the condition proves: at each place, in each order
 * of the file, after a move, and in a run after one on a board with exchanged grounds. */
static void test_two_grounds(void)
{
    static const TwoGrounds items[] = {
        {"amplifier with two grounds",
         "U1|SOT-23-5|MCP6001|s1|0|0|0\n.1|OUT|output|OUT\n.2|V-|power_in|AGND\n.3|+|input|INP\n.4|-|input|OUT\n"
         ".5|V+|power_in|+5V\n"
         "J1|Conn|P\n.1|1|passive|+5V\n.2|2|passive|GND\n.3|3|passive|GND\n.4|4|passive|AGND\n", "+5V", "AGND", "GND", CP_OBL_DECOUPLING_PIN_DISTANCE},
        {"amplifier with an input at another ground",
         "U1|SOT-23-5|MCP6001|s1|0|0|0\n.1|OUT|output|OUT\n.2|V-|power_in|GND\n.3|+|input|AGND\n.4|-|input|OUT\n"
         ".5|V+|power_in|+5V\n"
         "J1|Conn|P\n.1|1|passive|+5V\n.2|2|passive|GND\n.3|3|passive|GND\n.4|4|passive|AGND\n", "+5V", "GND", "AGND", CP_OBL_DECOUPLING_PIN_DISTANCE},
        {"input of a step-down converter with two grounds",
         "U1|SOT-23|BUCK|s1|0|0|0\n.1|SW|output|SW\n.2|PGND|power_in|PGND\n.3|FB|input|FB\n.4|AGND|power_in|AGND\n"
         ".5|VIN|power_in|+12V\nL1|L|10u\n.1||passive|SW\n.2||passive|+3V3\nR1|R|10k\n.1||passive|FB\n"
         ".2||passive|AGND\nR2|R|33k\n.1||passive|+3V3\n.2||passive|FB\nC4|C|22u\n.1||passive|+3V3\n.2||passive|PGND\n",
         "+12V", "PGND", "AGND", CP_OBL_SWITCHING_LOOP_LENGTH},
        {"output of a step-up converter with two grounds",
         "U1|SOT-23|BOOST|s1|0|0|0\n.1|SW|output|SW\n.2|PGND|power_in|PGND\n.3|FB|input|FB\n.4|AGND|power_in|AGND\n"
         ".5|VIN|power_in|+3V3\nD1|D_SMA|SS34\n.1|K|passive|+12V\n.2|A|passive|SW\nL1|L|10u\n.1||passive|+3V3\n"
         ".2||passive|SW\nR1|R|10k\n.1||passive|FB\n.2||passive|AGND\nR2|R|100k\n.1||passive|+12V\n.2||passive|FB\n"
         "C4|C|10u\n.1||passive|+3V3\n.2||passive|PGND\n", "+12V", "PGND", "AGND", CP_OBL_SWITCHING_LOOP_LENGTH}
    };
    char source[LIST_CAP];
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        for (unsigned variant = 0U; variant < 8U; ++variant) {
            two_ground_board(&items[i], variant, false, source);
            cp_obl_init(&set);
            check(run(source, &set), items[i].name, error.message);
            check_first_capacitor(&items[i], "another capacitor");
            test_board_move(&board, "C1", (variant & 1U) != 0U ? 30000L : 1000L, 0L);
            test_board_move(&board, "C2", (variant & 1U) != 0U ? 1000L : 30000L, 0L);
            check(cp_recognise(&result, &board.index, &set, &error) && result.added == 0U, items[i].name,
                  "a move changed the obligations");
            check_first_capacitor(&items[i], "another capacitor after a move");
            two_ground_board(&items[i], variant, true, source);
            cp_obl_init(&set);
            check(run(source, &set) && set.count > 0U, items[i].name, error.message);
            two_ground_board(&items[i], variant, false, source);
            check(run(source, &set) && result.added > 0U, items[i].name, error.message);
            check_first_capacitor(&items[i], "the capacitor of an old obligation stays at a wrong ground");
        }
    }
}

/* The other side of the board, and another angle: no text and no obligation
 * changes. */
static void test_flipped(void)
{
    static const char *const names[] = {"digital isolator with two grounds", "optocoupler",
                                        "isolator with an isolated supply module", "thermal pad",
                                        "isolator with its rows above each other",
                                        "a driver with two grounds and an unknown name is only possible",
                                        "converter with three channels"};
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        for (size_t turned = 0U; turned < 2U; ++turned) {
            char source[LIST_CAP];
            (void)snprintf(source, sizeof source, "%s", find_case(names[i])->board);
            const char *angle = strstr(source, "|0\n");
            check(angle != NULL, "flipped", names[i]);
            if (angle != NULL && turned == 1U) {
                size_t before = (size_t)(angle - source);
                (void)snprintf(source + before, sizeof source - before, "|45%s",
                               find_case(names[i])->board + before + 2U);
            }
            cp_obl_init(&set);
            check(run(source, &set) && set.count > 0U, "flipped", names[i]);
            list_matches(&result, source);
            check(strcmp(source, find_case(names[i])->expected) == 0, "flipped", source);
            size_t count = set.count;
            keep_texts();
            test_board_flip(&board);
            check(cp_recognise(&again, &board.index, &set, &error) && set.count == count
                      && again.added == 0U && changed_texts() == 0U
                      && again.design_hash == result.design_hash, "flipped", names[i]);
            for (size_t k = 0U; k < again.match_count; ++k) {
                check(strcmp(again.matches[k].name, result.matches[k].name) == 0
                          && strcmp(again.matches[k].facts[1], result.matches[k].facts[1]) == 0,
                      "flipped", "a fact changed");
            }
        }
    }
}

/* ---- Large boards ------------------------------------------------------ */

static char large[2097152];
static size_t large_used;

/* The text of the largest board here needs less space than large has. */
#define ADD_LARGE(...) \
    (large_used += (size_t)snprintf(large + large_used, sizeof large - large_used, __VA_ARGS__))

/* One ground net with many pull-down resistors, IC pins and capacitors. */
static void make_ground_net(unsigned size)
{
    ADD_LARGE("J1|Connector:Conn|X|s1|0|0|0\n.1|1|passive|GND\n.2|2|passive|+3V3\n");
    for (unsigned i = 1U; i <= 80U * size; ++i) {
        ADD_LARGE("R%u|Resistor_SMD:R_0402|10k|s1|0|0|0\n.1||passive|S%u\n.2||passive|GND\n", i, i);
    }
    for (unsigned i = 1U; i <= 3U * size; ++i) {
        ADD_LARGE("U%u|Package_BGA:BGA|CHIP|s1|0|0|0\n.1|VDD|power_in|+3V3\n.2|IO|bidirectional|S%u\n",
                  i, i);
        for (unsigned pad = 3U; pad < 100U; ++pad) {
            ADD_LARGE(".%u|VSS_%u|power_in|GND\n", pad, pad);
        }
    }
    for (unsigned i = 1U; i <= 30U * size; ++i) {
        ADD_LARGE("C%u|Capacitor_SMD:C_0402|100n|s1|%u|9000|0\n.1||passive|+3V3\n.2||passive|GND\n", i, i);
    }
}

/* Parallel resistors in front of many gates. */
static void make_parallel_resistors(unsigned size)
{
    ADD_LARGE("U1|Package_SO:SO-8|DRV|s1|0|0|0\n.1|IO|output|B\n.2|GND|power_in|GND\n");
    for (unsigned i = 1U; i <= size; ++i) {
        ADD_LARGE("R%u|Resistor_SMD:R_0402|10R|s1|0|0|0\n.1||passive|A\n.2||passive|B\n", i);
        ADD_LARGE("Q%u|Package_TO:SOT-23|NMOS|s1|0|0|0\n.1|G|input|A\n.2|S|passive|S%u\n", i, i);
    }
}

/* An IC with many pads on one net and 200 switch pins. */
static void make_pads_on_one_net(unsigned size)
{
    ADD_LARGE("U1|Package_BGA:BGA|PMIC|s1|0|0|0\n.1|GND|power_in|GND\n");
    for (unsigned i = 1U; i <= size; ++i) {
        ADD_LARGE(".A%u|VIN|power_in|VRAW\n", i);
    }
    for (unsigned i = 1U; i <= 200U; ++i) {
        ADD_LARGE(".L%u|SW%u|output|LX%u\n", i, i, i);
    }
    for (unsigned i = 1U; i <= 200U; ++i) {
        ADD_LARGE("L%u|Inductor_SMD:L|1u|s1|0|0|0\n.1||passive|LX%u\n.2||passive|O%u\n", i, i, i);
        ADD_LARGE("C%u|Capacitor_SMD:C|1u|s1|0|0|0\n.1||passive|O%u\n.2||passive|GND\n", i, i);
    }
}

static void make_return_pins(unsigned size)
{
    ADD_LARGE("U1|Package_BGA:BGA|DRV|s1|0|0|0\n.1|GND|power_in|GND\n.2|HO|output|G\n.3|N|input|A\n");
    for (unsigned i = 1U; i <= size; ++i) {
        ADD_LARGE(".A%u|VS|power_in|VRAW\n.B%u|L|power_in|LINE\n", i, i);
        ADD_LARGE(".C%u|SWP|output|LINEP\n", i);
    }
    ADD_LARGE("Q1|Package_TO:TO-252|NMOS|s1|0|0|0\n.1|G|input|G\n.2|D|passive|+48V\n.3|S|passive|VRAW\n");
    ADD_LARGE("C1|Capacitor_SMD:C|1n|s1|0|0|0\n.1||passive|VRAW\n.2||passive|GND\n");
}

static void make_supply_pins(unsigned size)
{
    ADD_LARGE("U1|Package_BGA:BGA|MCU|s1|0|0|0\n.1|GND|power_in|GND\n");
    for (unsigned i = 1U; i <= size; ++i) {
        ADD_LARGE(".A%u|VDD|power_in|+1V8\n", i);
    }
    ADD_LARGE("C1|Capacitor_SMD:C|1u|s1|0|0|0\n.1||passive|+1V8\n.2||passive|GND\n");
}

/* 100 transistors with many source pins for the driver. */
static void make_transistors(unsigned size)
{
    ADD_LARGE("U1|SO8|DRV|s1|0|0|0\n.1|GND|power_in|GND\n.2|HO|output|G\n.3|VS|passive|KH\n.4|VB|passive|B\n");
    for (unsigned i = 1U; i <= 100U; ++i) {
        ADD_LARGE("Q%u|MODULE|NMOS|s1|0|0|0\n.1|G|input|G\n.2|D|passive|+48V\n.3|S|passive|SW\n", i);
        for (unsigned k = 4U; k < size; ++k) {
            ADD_LARGE(".%u|KS|passive|K%u\n", k, (i + k) % size);
        }
    }
    ADD_LARGE("C1|Capacitor_SMD:C|1n|s1|0|0|0\n.1||passive|SW\n.2||passive|GND\n");
}

/* One transistor with many source pins, each at an inductor. */
static void make_sources(unsigned size)
{
    ADD_LARGE("U1|SO8|DRV|s1|0|0|0\n.1|GND|power_in|GND\n.2|LO|output|G\nQ1|MODULE|NMOS|s1|0|0|0\n.1|G|input|G\n.2|D|passive|+48V\n");
    for (unsigned i = 3U; i <= size; ++i) {
        ADD_LARGE(".%u|S|passive|S%u\n", i, i);
    }
    for (unsigned i = 3U; i <= size; ++i) {
        ADD_LARGE("L%u|L|1u|s1|0|0|0\n.1||passive|S%u\n.2||passive|O%u\n", i, i, i);
        ADD_LARGE("C%u|C|1u|s1|0|0|0\n.1||passive|O%u\n.2||passive|GND\n", i, i);
    }
}

/* A board that grows with size, and the matches at the full size. */
typedef struct {
    const char *label;
    void (*make)(unsigned size);
    unsigned size;
    size_t matches;
    unsigned growth; /* The largest correct growth of the work for two times the size, in percent. */
    uint64_t limit;  /* The largest correct number of steps at the full size. */
    unsigned runs;   /* 0 without a set. The last run then has the obligations of the ones before. */
} Growth;

/* The number of steps does not depend on the computer or on other processes. With two times
 * the size, proportional work has two times the steps, quadratic work four times and cubic
 * work eight times. Some boards have work that is a product of two numbers: the supply pins and
 * the pads of a net or the obligations of an earlier run, the gates and the resistors of a net,
 * and the nets and the pads of a transistor. Their limits permit this work, but not one more
 * factor. */
static void test_growth(void)
{
    static const Growth items[] = {
        {"large board", make_ground_net, 100U, 300U, 350U, 12000000U, 0U},
        {"parallel resistors", make_parallel_resistors, 1000U, 0U, 420U, 20000000U, 0U},
        {"many pads on one net", make_pads_on_one_net, 10000U, 200U, 250U, 42000000U, 0U},
        {"many pins with a return or mains name", make_return_pins, 6000U, 1U, 250U, 2900000U, 0U},
        {"many supply pins with a capacitor", make_supply_pins, 10000U, 1U, 250U, 1700000U, 0U},
        {"many transistors with many pads", make_transistors, 200U, 0U, 250U, 18000000U, 0U},
        {"a transistor with many nets", make_sources, 1000U, 0U, 420U, 28000000U, 0U},
        {"large board with a set", make_ground_net, 20U, 60U, 350U, 1300000U, 1U},
        {"many supply pins with a set", make_supply_pins, 2000U, 1U, 420U, 20000000U, 1U},
        {"many supply pins with the set of the first run", make_supply_pins, 2000U, 1U, 420U, 18000000U, 2U}
    };
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        uint64_t steps[2] = {0U, 0U};
        bool good = true;
        for (unsigned pass = 0U; pass < 2U; ++pass) {
            large_used = 0U;
            items[i].make(pass == 0U ? items[i].size / 2U : items[i].size);
            good = (bool)(good && test_board_make(&board, large));
            cp_obl_init(&set);
            for (unsigned run_of = 0U; run_of < (items[i].runs == 0U ? 1U : items[i].runs); ++run_of) {
                good = (bool)(good && cp_recognise(&again, &board.index, items[i].runs == 0U ? NULL : &set, &error));
            }
            steps[pass] = again.steps;
        }
        check(good && again.match_count == items[i].matches, items[i].label, "the matches are wrong");
        printf("%s: %.2f million steps, %.2f times those of half the size\n", items[i].label,
               (double)steps[1] / 1.0e6, steps[0] == 0U ? 0.0 : (double)steps[1] / (double)steps[0]);
        check(steps[0] > 0U && steps[1] <= steps[0] / 100U * items[i].growth, items[i].label,
              "the work grows too fast");
        check(steps[1] <= items[i].limit, items[i].label, "the work is more than the limit");
    }
    cp_obl_init(&set);
}

/* The facts of a match are the same with and without a set for the obligations. */
static void test_same_facts(void)
{
    large_used = 0U;
    ADD_LARGE("U1|Package_BGA:BGA|MCU|s1|0|0|0\n.G|GND|power_in|GND\n");
    for (unsigned i = 1U; i <= 20U; ++i) {
        ADD_LARGE(".A%u|VDD|power_in|+1V8|%u|0\n", i, i * 10000U);
    }
    for (unsigned i = 1U; i <= 20U; ++i) {
        ADD_LARGE("C%u|Capacitor_SMD:C|1u|s1|%u|0|0\n.1||passive|+1V8\n.2||passive|GND\n", i, i * 10000U);
    }
    bool good = run(large, NULL);
    again = result;
    good = good && run(large, &set) && result.match_count == 1U && again.match_count == 1U;
    check(good, "facts without a set", "no match");
    /* The number of the obligations differs. */
    again.matches[0].number_count = result.matches[0].number_count;
    check(good && same_matches(&again.matches[0], &result.matches[0]), "facts without a set", "differ");
    check(good && result.matches[0].fact_count > 2U, "facts without a set", "too few");
}

/* Too many matches or obligations give an error, never a partial success. */
static void test_full(void)
{
    large_used = 0U;
    for (unsigned i = 0U; i <= (unsigned)CP_RECOG_MAX_MATCHES; ++i) {
        ADD_LARGE("R%u|Resistor_SMD:R_0402|1k|s1|0|0|0\n.1||passive|RST_%u\n", i, i);
        ADD_LARGE(".2||passive|+3V3\nU%u|Package_SO:SO|X|s1|0|0|0\n.1|EN|input|RST_%u\n", i, i);
    }
    check(!run(large, NULL) && error.status == CP_STATUS_SCOPE, "full", "too many matches are accepted");
    cp_obl_init(&set);
    check(!run(large, &set) && error.message[0] != '\0', "full", "too many obligations are accepted");
}

/* Obligations that two circuits share have one text, and it stays. */
static void test_shared(void)
{
    static const char source[] =
        "U1|Package_QFP:LQFP-32|MCU|s1|0|0|0\n.1|VDD|power_in|+3V3|0|0\n.2|VSS|power_in|GND|1000|0\n"
        ".3|VDD|power_in|+3V3|2000|0\n"
        "U2|Package_SO:SOIC-8|FLASH|s1|9000|0|0\n.8|VCC|power_in|+3V3|0|0\n.4|GND|power_in|GND|1000|0\n"
        "C1|Capacitor_SMD:C_0402|100n|s1|1000|1000|0\n.1||passive|+3V3\n.2||passive|GND\n";
    cp_obl_init(&set);
    check(run(source, &set) && set.count == 8U && result.number_count == 10U, "shared", "count");
    keep_texts();
    check(cp_recognise(&result, &board.index, &set, &error) && changed_texts() == 0U, "shared",
          "a second run changed a text");
}

/* Another part in the same place must not keep the decisions about the first. */
static void test_other_value(void)
{
    static const char *const values[] = {"100n", "10u",
        "a value with more than forty-seven characters, ending in 1",
        "a value with more than forty-seven characters, ending in 2"};
    char source[LIST_CAP];
    uint64_t design = 0U;
    for (size_t i = 0U; i < sizeof values / sizeof values[0]; ++i) {
        (void)snprintf(source, sizeof source,
            "U1|Package_QFP:LQFP-32|MCU|s1|0|0|0\n.1|VDD|power_in|+3V3\n.2|VSS|power_in|GND\n"
            "C1|Capacitor_SMD:C_0402|%s|s1|1000|1000|0\n.1||passive|+3V3\n.2||passive|GND\n", values[i]);
        cp_obl_init(&set);
        check(run(source, &set) && set.count == 4U, "other value", values[i]);
        check(i == 0U || changed_texts() == set.count, "other value", "a text is the same");
        check(result.design_hash != design, "other value", "the design is the same");
        design = result.design_hash;
        keep_texts();
    }
}

/* A circuit without a part of its loop says so. It keeps its other obligations. */
static void test_incomplete(void)
{
    static const struct {
        const char *name;
        const char *missing;
    } items[] = {
        {"inverting converter in one IC", "an inverting converter"},
        {"boost converter with three pins", "feedback pin"},
        {"clock through a series resistor", "Nothing shows one ground net"},
        {"clock between two parts without a common ground", "Nothing shows one ground net"},
        {"crystal with its load capacitors on two grounds", "Nothing shows one ground net"}
    };
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        check(run(find_case(items[i].name)->board, &set)
                  && strstr(result.matches[0].missing, items[i].missing) != NULL
                  && !result.matches[0].possible && result.matches[0].number_count > 0U,
              items[i].name, result.matches[0].missing);
    }
    static const char source[] =
        "U1|Package_SO:SOIC-8|DRV0001|s1|0|0|0\n.3|LO|output|GL1\n.4|COM|power_in|GND\n"
        "Q1|Package_SO:SO-8|DUAL|s1|6000|0|0\n.1|S1|passive|GND\n.2|G2|input|GL1\n.3|D2|passive|COIL\n";
    cp_obl_init(&set);
    check(run(find_case("two channels and one input without a capacitor")->board, &set)
              && strstr(result.matches[0].missing, "loop") != NULL && result.matches[0].possible
              && !result.matches[1].possible && strstr(result.matches[1].missing, "loop") == NULL,
          "incomplete", result.matches[0].missing);
    check(run(source, &set) && result.match_count > 0U
              && strstr(result.matches[0].missing, "source") != NULL,
          "incomplete", "the source of another transistor is used");
}

static bool a_match_says(const char *text)
{
    for (size_t i = 0U; i < result.match_count; ++i) {
        if (strstr(result.matches[i].missing, text) != NULL) {
            return true;
        }
    }
    return false;
}

/* Run a circuit with more parts than an obligation can name. The result must say
 * so. Without the additional parts it must not. */
static void check_crowded(const char *circuit, const char *text)
{
    const char *source = find_case(circuit)->board;
    check(run(source, &set) && !a_match_says(text), circuit, text);
    ADD_LARGE("%s", source);
    check(run(large, &set) && a_match_says(text), circuit, text);
    large_used = 0U;
}

static bool a_match_shows(const char *fact)
{
    for (size_t i = 0U; i < result.match_count; ++i) {
        for (size_t k = 0U; k < result.matches[i].fact_count; ++k) {
            if (strcmp(result.matches[i].facts[k], fact) == 0) {
                return true;
            }
        }
    }
    return false;
}

/* How one pad is changed. */
typedef enum {
    PAD_OPEN,   /* It has no net. */
    PAD_SHORT,  /* It has the net of the pad before it. */
    PAD_GROUND  /* It has another ground net, as the other ground pads of its part. */
} PadChange;

/* True if the pad on this line is to be changed. */
static bool changes(PadChange change, bool this_pad, bool this_part, const char *net, size_t len)
{
    if (change == PAD_GROUND) {
        return (bool)(this_part && len == 3U && strncmp(net, "GND", 3U) == 0);
    }
    return (bool)(this_pad && len > 0U);
}

/* Copy a board and change one pad. Return false after the last pad. */
static bool change_pad(const char *source, unsigned pad, PadChange change, char out[LINES_CAP])
{
    char before[128] = "";
    size_t used = 0U;
    unsigned pads = 0U;
    const char *part = source;
    const char *changed_part = NULL;
    for (unsigned pass = 0U; pass < 2U; ++pass) {
        used = 0U;
        pads = 0U;
        for (const char *line = source; *line != '\0'; line = strchr(line, '\n') + 1) {
            const char *net = line;
            part = line[0] == '.' ? part : line;
            pads += line[0] == '.' ? 1U : 0U;
            changed_part = line[0] == '.' && pads == pad + 1U ? part : changed_part;
            for (unsigned i = 0U; line[0] == '.' && i < 3U; ++i) {
                net = strchr(net, '|') + 1;
            }
            size_t len = line[0] == '.' ? strcspn(net, "|\n") : 0U;
            bool now = changes(change, (bool)(pads == pad + 1U), (bool)(part == changed_part), net, len);
            const char *name = change == PAD_GROUND ? "PGND" : change == PAD_SHORT ? before : "";
            size_t rest = strcspn(net + len, "\n") + 1U;
            used += (size_t)snprintf(out + used, (size_t)LINES_CAP - used, "%.*s%.*s%.*s",
                                     (int)(net - line), line, now ? (int)strlen(name) : (int)len,
                                     now ? name : net, (int)rest, net + len);
            if (used + 1U >= (size_t)LINES_CAP) {
                return false;
            }
            (void)snprintf(before, sizeof before, "%.*s", (int)len, net);
        }
    }
    return pads > pad;
}

/* A pad without a net, a short circuit and two ground nets are usual on a board
 * that is not complete. They must not stop the search. One change at each fourth
 * pad is sufficient, because the kind of change and the first pad vary. */
static void test_changed_pads(void)
{
    static const char *const labels[] = {"a pad without a net stops the search",
                                         "a short circuit stops the search",
                                         "a second ground net stops the search"};
    static char source[LINES_CAP];
    for (unsigned i = 0U; i < recognise_circuit_count + recognise_decoy_count; ++i) {
        const RecogniseCase *item = i < recognise_circuit_count ? &recognise_circuits[i]
            : &recognise_decoys[i - recognise_circuit_count];
        for (unsigned pad = i % 4U; change_pad(item->board, pad, (PadChange)((pad + i) % 3U), source);
             pad += 4U) {
            cp_obl_init(&set);
            check(run(source, &set), item->name, labels[(pad + i) % 3U]);
        }
    }
    /* Two pads of a transistor with one number are one pin, so the loop has it two times. */
    const char *bridge = find_case("half bridge with a gate driver and a shunt")->board;
    const char *drain = strstr(bridge, ".5|D|passive|PHASE");
    (void)snprintf(source, sizeof source, "%.*s.1%s", (int)(drain - bridge), bridge, drain + 2);
    cp_obl_init(&set);
    check(run(source, &set) && a_match_says("An obligation has the same pad"),
          "two pads with one number", "the sentence is missing");
}

/* The net name in a line of a board text for a pad. Return its length, or 0. */
static size_t pad_net(const char *line, const char **net)
{
    const char *end = strchr(line, '\n');
    *net = line[0] == '.' && end != NULL ? line : NULL;
    for (unsigned i = 0U; *net != NULL && i < 3U; ++i) {
        *net = strchr(*net, '|');
        *net = *net != NULL && *net < end ? *net + 1 : NULL;
    }
    return *net == NULL ? 0U : strcspn(*net, "|\n");
}

/* True if a capacitor of the board connects the net to ground. */
static bool has_capacitor(const char *source, const char *name)
{
    bool capacitor = false;
    bool ground = false;
    bool found = false;
    for (const char *line = source; *line != '\0'; line = strchr(line, '\n') + 1) {
        const char *net = NULL;
        char own[128];
        if (line[0] != '.') {
            capacitor = (bool)(line[0] == 'C' && line[1] >= '0' && line[1] <= '9');
            ground = false;
            found = false;
            continue;
        }
        (void)snprintf(own, sizeof own, "%.*s", (int)pad_net(line, &net), net == NULL ? "" : net);
        ground = (bool)(ground || cp_rc_name_ground(own));
        found = (bool)(found || strcmp(own, name) == 0);
        if (capacitor && ground && found) {
            return true;
        }
    }
    return false;
}

/* The words that test_voltage_names adds to the names of the signals and of the
 * supplies. */
#define SIGNAL_WORD "_3V3"
#define SUPPLY_WORD "_SW"

/* Copy a board and add a voltage to the names of its signals, or "_SW" to the
 * names of its supplies that have a capacitor to ground. KiCad's own names, such
 * as "Net-(U1-SW)", and other names of supplies, such as "VINA", do not change. */
static bool add_word(const char *source, bool supplies, char out[LINES_CAP])
{
    size_t used = 0U;
    for (const char *line = source; *line != '\0';) {
        const char *end = strchr(line, '\n');
        const char *net = NULL;
        char name[128];
        size_t len = pad_net(line, &net);
        size_t before = len == 0U ? 0U : (size_t)(net - line) + len;
        (void)snprintf(name, sizeof name, "%.*s", (int)len, len == 0U ? "" : net);
        CpRcSupplyName kind = cp_rc_name_supply(name);
        bool change = supplies ? (bool)(kind == CP_RC_SUPPLY_YES && has_capacitor(source, name))
            : (bool)(len > 0U && name[0] != 'V' && strchr(name, '(') == NULL
                     && !cp_rc_name_ground(name) && kind == CP_RC_SUPPLY_NO);
        const char *word = supplies ? SUPPLY_WORD : SIGNAL_WORD;
        used += (size_t)snprintf(out + used, (size_t)LINES_CAP - used, "%.*s%s%.*s\n", (int)before,
                                 line, change ? word : "", (int)((size_t)(end - line) - before),
                                 line + before);
        if (used + 1U >= (size_t)LINES_CAP) {
            return false;
        }
        line = end + 1;
    }
    return true;
}

static void remove_word(char *text, const char *word)
{
    size_t used = 0U;
    for (size_t i = 0U; text[i] != '\0';) {
        if (strncmp(text + i, word, strlen(word)) == 0) {
            i += strlen(word);
        } else {
            text[used] = text[i];
            used++;
            i++;
        }
    }
    text[used] = '\0';
}

/* All facts and obligations of the last run, as one text. */
static bool list_all(char out[2][LINES_CAP])
{
    return (bool)(list_facts(&result, out[0]) && test_list_obligations(&set, false, out[1]));
}

/* "SW_3V3" is a switch net and not a supply, and "3V3_SW" is a supply and not a
 * switch net. These words change no match, no fact and no obligation. */
static void test_voltage_names(void)
{
    static char source[LINES_CAP];
    static char expected[2][LINES_CAP];
    static char found[2][LINES_CAP];
    for (unsigned i = 0U; i < 2U * (recognise_circuit_count + recognise_decoy_count); ++i) {
        unsigned place = i / 2U;
        bool supplies = (bool)(i % 2U == 1U);
        const char *word = supplies ? SUPPLY_WORD : SIGNAL_WORD;
        const RecogniseCase *item = place < recognise_circuit_count ? &recognise_circuits[place]
            : &recognise_decoys[place - recognise_circuit_count];
        cp_obl_init(&set);
        bool made = (bool)(run(item->board, &set) && list_all(expected));
        cp_obl_init(&set);
        made = (bool)(made && add_word(item->board, supplies, source) && run(source, &set)
                      && list_all(found));
        check(made, item->name, "the board with other names failed");
        for (unsigned part = 0U; made && part < 2U; ++part) {
            remove_word(found[part], word);
            remove_word(expected[part], word);
            if (!test_same_lines(expected[part], found[part])) {
                printf("%s: expected\n%sfound\n%s", item->name, expected[part], found[part]);
                check(false, item->name, supplies ? "\"_SW\" in the name of a supply changes the result"
                      : "a voltage in the name of a signal changes the result");
            }
        }
    }
}

/* An obligation that a complete match does not have needs a sentence. A second
 * sentence does not replace the first one. */
static void test_sentences(void)
{
    static const char *const items[][3] = {
        {"converter with a known supply only for the logic", "The names do not show one supply for the switched current.",
         "The names do not show each pin of the loop."},
        {"two converters beside a supply for the logic", "The names do not show one supply for the switched current.", ""},
        {"half bridge with a gate driver and a shunt", "No pin of U1 has the name of a feedback pin.", ""},
        {"buck controller with a part without a value at the low transistor",
         "The other end or the direction of Q2 does not fit a converter.", "The return pin of the driver for Q2.4 was not found"},
        {"memory lane without a mask", "No mask line was found for the data lines of U1.", ""},
        {"buck-boost controller with four transistors and one shunt", "Q2.5 is on a switch net", ""},
        {"buck-boost controller with four transistors and one shunt", "Q3.5 is on a switch net", ""},
        {"tab of the low transistor on a switch net with a voltage in its name", "Q2.5 is on a switch net", ""},
        {"gate driver whose return pin has an unknown name", "The return pin of the driver for Q1.1 was not found", ""},
        {"half bridge with two ground nets and a net tie", "The switched current returns to PGND, but no capacitor connects its supply to this net.",
         "The return pin of the driver for Q2.4 was not found"},
        {"memory lane with a short circuit", "One net connects to two lines of the lane at U2.", ""},
        {"optocoupler with two outputs on two grounds", "U1 connects to more than two circuits.", ""},
        {"an eight-line memory without a mask beside a USB pair", "No mask line was found for the data lines of U1.", ""},
        {"an eight-line memory beside a pair that its nets call OTG", "No mask line was found for the data lines of U1.", ""},
        {"a switch for a load with an output diode and a filter is not a certain converter",
         "The name of U1.6 does not say that it is a switch pin.", ""},
        {"a P-channel switch for a load with a diode and a filter is not a certain converter",
         "The names do not show that the IC of a converter drives Q1, so Q1 can switch a load.", ""},
        {"relay with two contact sets", "LINE is also at the contacts.", "LOAD_L is also at the contacts."},
        {"step-down converter whose output pin reads the output, not its FB pin",
         "No feedback pin of U1 reads the output of this converter.", ""},
        {"step-down converter with two feedback pins that fit equally",
         "Two feedback pins of U1 read the output, and nothing shows which one is correct.", ""}
    };
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        check(run(find_case(items[i][0])->board, NULL) && a_match_says(items[i][1])
                  && a_match_says(items[i][2]), items[i][0], "a sentence is missing");
    }
}

/* The facts name each part of a loop, also those of a second loop. */
static void test_facts(void)
{
    static const char *const items[][3] = {
        {"charger with four transistors", "Q2 switches SW1.", "Q4 switches SW2."},
        {"converter with four transistors in parallel", "Q1 switches SW.", "Q5 switches SW."},
        {"step-up converter with two outputs", "D2 switches SW.",
         "C3 connects VAUX to ground beside the switch."},
        {"two monitors at one shunt", "U1.3 measures at VBATT_IN.", "U2.4 measures at +24V."},
        {"gate driver with one output for each direction",
         "It connects to the gate Q1.1 through R1.", "It connects to the gate Q1.1 through R2."}
    };
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        check(run(find_case(items[i][0])->board, NULL) && a_match_shows(items[i][1])
                  && a_match_shows(items[i][2]), items[i][0], "a fact is missing");
    }
    check(run(find_case("regulator with a tab")->board, NULL)
              && !a_match_shows("It is between the other pads."),
          "regulator with a tab", "a tab is not between the other pads");
    /* An IC with one ground connects the two sides. An unknown one only can. */
    check(run(find_case("a driver between the two sides makes an isolator only possible")->board, NULL)
              && a_match_says("Other parts connect the two sides of U1."),
          "driver between the two sides", "the text is wrong");
}

static bool has_kind(CpRecogKind kind)
{
    bool found = false;
    for (size_t i = 0U; i < result.match_count; ++i) {
        found = (bool)(found || result.matches[i].kind == kind);
    }
    return found;
}

/* A Zener or protection diode at an output is not the diode of a converter. The
 * names are from all diodes of KiCad's libraries, one or more for each series. */
static void test_diode_names(void)
{
    static const struct {
        const char *reference;
        const char *value;
        bool limits;
    } items[] = {
        {"D1", "1N4728A", true}, {"D1", "1N4745A", true}, {"D1", "1N5231B", true}, {"D1", "1N5349B", true},
        {"D1", "1N5913B", true}, {"D1", "1N746A", true}, {"D1", "1N751A", true}, {"D1", "1N967B", true},
        {"D1", "1N4370A", true}, {"D1", "BZX84C15", true}, {"D1", "BZT52C15", true}, {"D1", "BZV55C15", true},
        {"D1", "BZD27C15P", true}, {"D1", "MM3Z15VT1G", true}, {"D1", "MM5Z15V", true}, {"D1", "MMSZ5245B", true},
        {"D1", "MMBZ5245B", true}, {"D1", "SZMMSZ5245B", true}, {"D1", "ZMM15", true}, {"D1", "ZPD15", true},
        {"D1", "ZPY15", true}, {"D1", "PDZ15B", true}, {"D1", "PZU15B", true}, {"D1", "UDZS15B", true},
        {"D1", "SMAZ15", true}, {"D1", "SMZJ3797B", true}, {"D1", "1SMA5929B", true}, {"D1", "1SMB5929B", true},
        {"D1", "Z1SMA15", true}, {"D1", "SMF15A", true}, {"D1", "SMAJ15A", true}, {"D1", "SMBJ15A", true},
        {"D1", "SM6T15A", true}, {"D1", "SM15T15A", true}, {"D1", "1.5KE18A", true}, {"D1", "1.5SMC18A", true},
        {"D1", "P4SMA18A", true}, {"D1", "P6SMB18A", true}, {"D1", "PTVS15VS1UR", true}, {"D1", "SM5908", true},
        {"D1", "1N6277A", true}, {"D1", "ZEN056V130A24LS", true}, {"D1", "Zener 15V", true}, {"D1", "ZD15", true},
        {"ZD1", "15V", true}, {"DZ1", "15V", true}, {"TVS1", "15V", true}, {"ESD1", "15V", true},
        {"D1", "B360A", false}, {"D1", "SS34", false}, {"D1", "1N4007", false}, {"D1", "1N5819", false},
        {"D1", "1N5822", false}, {"D1", "1N5399", false}, {"D1", "1N5408", false}, {"D1", "1N6263", false}, {"D1", "1N4148", false},
        {"D1", "MBRS340", false}, {"D1", "SMF", false}, {"D1", "ES1D", false}, {"D1", "SK54", false},
        {"D1", "STPS3L60", false}, {"D1", "US1M", false}, {"D1", "BYV27-200", false}, {"D1", "SBR3U60", false}
    };
    static char source[LINES_CAP];
    const char *circuit = find_case("a switch for a load with an output diode and a filter is not a certain converter")->board;
    const char *diode = strstr(circuit, "D1|D_SMB|B360A");
    check(diode != NULL, "diode names", "the circuit has no diode");
    for (size_t i = 0U; diode != NULL && i < sizeof items / sizeof items[0]; ++i) {
        (void)snprintf(source, sizeof source, "%.*s%s|D_SMF|%s%s", (int)(diode - circuit), circuit,
                       items[i].reference, items[i].value, strchr(diode, '\n'));
        check(run(source, NULL) && has_kind(CP_RECOG_CONVERTER) == !items[i].limits, "diode names",
              items[i].value);
    }
}

/* A gate driver has the return of its high output at a net with a capacitor. One of
 * its other pins must show that it has a high output. Without such a pin, the net
 * is the output of a switch for a load. */
static void test_high_names(void)
{
    static const struct {
        const char *high;
        const char *back;
        bool drives;
    } items[] = {
        {"HO", "VS", true}, {"HO1", "VS1", true}, {"HOA", "VSA", true}, {"HOB", "VSB", true},
        {"HOC", "VSC", true}, {"AHO", "VS", true}, {"BHO", "VS", true}, {"HIDRV", "VS", true},
        {"HDRV", "VS", true}, {"TG", "TS", true}, {"UGATE", "VS", true}, {"VB", "VS", true},
        {"HB", "HSA", true}, {"HB", "HSB", true}, {"HB", "HSC", true}, {"AHB", "VS", true},
        {"BHB", "VS", true}, {"BS", "VS", true}, {"BST", "SH", true}, {"BSTA", "VS", true},
        {"BSTB", "VS", true}, {"BSTC", "VS", true}, {"BOOT", "VS", true}, {"BOOST", "TS", true},
        {"VBST", "VS", true}, {"VBOOT", "VS", true}, {"CBOOT", "VS", true}, {"V_{B}", "V_{S}", true},
        {"SEL", "SW", true}, {"SEL", "VS", false}, {"SEL", "TS", false}, {"HGATE", "VS", false},
        {"HDRVA", "VS", true}, {"HDRVB", "VS", true}, {"HDRVC", "VS", true}, {"TGA", "VS", true},
        {"TGB", "VS", true}, {"TGC", "VS", true}, {"UGATEA", "VS", true}, {"UGATEB", "VS", true},
        {"UGATEC", "VS", true}, {"HG1", "VS", true}, {"HGA", "VS", true}, {"HGB", "VS", true},
        {"HGC", "VS", true}, {"HVG", "VS", true}, {"GH1", "VS", true}, {"GHA", "VS", true},
        {"GHB", "VS", true}, {"GHC", "VS", true}, {"GATEH", "VS", true}, {"DRVH", "VS", true},
        {"DRVHA", "VS", true}, {"DRVHB", "VS", true}, {"DRVHC", "VS", true}, {"DRVHI", "VS", true},
        {"DH", "VS", true}, {"DHA", "VS", true}, {"DHB", "VS", true}, {"DHC", "VS", true},
        {"UG", "VS", true}, {"UGA", "VS", true}, {"UGB", "VS", true}, {"UGC", "VS", true},
        {"SEL", "SH1", true}, {"HVG3", "VS3", true}, {"GATEH2", "VS2", true}, {"VB1", "VS1", true},
        {"BST2", "TS2", true}, {"BOOT_A", "TS_A", true}, {"SEL", "VS1", false}, {"SEL", "SH", true}, {"HGATEA", "VS", false},
        {"HO", "OUT", true}, {"VBOOT", "BRIDGE", true}, {"SEL", "OUT", false}, {"HO", "VSENSE", false}
    };
    static char source[LINES_CAP];
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        (void)snprintf(source, sizeof source,
                       "U1|SOIC-8|DRIVER\n.1|GATE|output|G\n.2|%s|passive|HIGH\n.3|%s|passive|A\n"
                       ".4|GND|power_in|GND\nQ1|TO-252|NMOS\n.1|G|input|G\n.2|D|passive|+48V\n"
                       ".3|S|passive|A\nC1|C|1n\n.1||passive|A\n.2||passive|GND\n",
                       items[i].high, items[i].back);
        check(run(source, NULL) && has_kind(CP_RECOG_GATE_DRIVER) == items[i].drives, "high output",
              items[i].high);
    }
}

/* The gate loop of a transistor with a source pin only for its driver has this pin.
 * The names of the two source pins and the order of the pads change. A package can
 * have pads without a number, and many pads for one pin. */
static void test_driver_sources(void)
{
    static const struct {
        const char *power;
        const char *driver;
    } items[] = {
        {"S", "DS"}, {"S", "KS"}, {"S", "SS"}, {"S", "SK"}, {"E", "KE"}, {"E", "EK"},
        {"PS", "DS"}, {"PS", "KS"}, {"S1", "DS1"}, {"SOURCE", "SK"}, {"S", "KELVIN SOURCE"},
        {"S", "S_K"}, {"E", "E_K"}, {"S", "SENSE"}, {"S", "S"}, {"SOURCE", "DRIVER"}
    };
    /* The driver connects to the driver source, or to the power source. */
    static const char *const nets[] = {"KS", "", "SENSE", "SW"};
    static const char *const backs[] = {"KS", "SW", "SW", "SW"};
    const size_t named = 13U; /* The names after these do not show the driver source. */
    static const char paste[] = ".|||\n.|||\n.|||\n.|||\n.|||\n.|||\n.|||\n.|||\n.|||\n.|||\n.|||\n.|||\n";
    static const char drains[] =
        ".5|D|passive|+48V\n.6|D|passive|+48V\n.7|D|passive|+48V\n.8|D|passive|+48V\n.9|D|passive|+48V\n"
        ".10|D|passive|+48V\n.11|D|passive|+48V\n.12|D|passive|+48V\n.13|D|passive|+48V\n";
    static const char *const more[] = {"", paste, drains};
    static char source[LINES_CAP];
    for (size_t i = 0U; i < 2U * (sizeof items / sizeof items[0]); ++i) {
        const char *power = items[i / 2U].power;
        const char *driver = items[i / 2U].driver;
        bool first = (bool)(i % 2U == 0U);
        for (unsigned step = 0U; step < 12U; ++step) {
            const unsigned open = step % 4U;
            if (open == 3U && strcmp(power, driver) == 0) {
                continue; /* Each of the two pins is correct. */
            }
            (void)snprintf(source, sizeof source,
                           "U1|SOIC-8|DRIVER\n.1|HO|output|G\n.2|VS|passive|%s\n.3|VB|passive|B\n"
                           ".4|GND|power_in|GND\n.5|VCC|power_in|+12V\n.6|LO|output|GL\n.7|IN|input|PWM\n"
                           "Q2|TO-252|NMOS\n.1|G|input|GL\n.2|D|passive|SW\n.3|S|passive|GND\n"
                           "C1|C|1u\n.1||passive|+48V\n.2||passive|GND\nC2|C|1u\n.1||passive|B\n.2||passive|%s\n"
                           "J1|Conn|X\n.1||passive|SW\n.2||passive|PWM\n"
                           "Q1|TO-247-4|NMOS\n.1|D|passive|+48V\n.2|%s|passive|%s\n"
                           ".3|%s|passive|%s\n.4|G|input|G\n%sR1|R|1k\n.1||passive|SENSE\n.2||passive|AD\n",
                           backs[open], backs[open], first ? power : driver,
                           first ? "SW" : nets[open], first ? driver : power,
                           first ? nets[open] : "SW", more[step / 4U]);
            cp_obl_init(&set);
            check(run(source, &set) && has_kind(CP_RECOG_GATE_DRIVER), "source for the driver", driver);
            if (i / 2U >= named && a_match_says("Nothing shows that the transistor switches")) {
                continue; /* The names of the two pins do not show which one is the return. */
            }
            /* Without this connection, the power source is the return. */
            check_objects(driver, CP_OBL_SWITCHING_LOOP_LENGTH,
                          first == (bool)(open == 0U || (open == 3U && i / 2U < named)) ? "S:U1.1 S:Q1.4 S:Q1.3 S:U1.2"
                                                      : "S:U1.1 S:Q1.4 S:Q1.2 S:U1.2");
        }
    }
    /* "SS" of an IC is not such a pin. */
    check(run("U1|TSSOP|IC\n.1|G|output|G\n.2|SS|passive|SS\n.3|GND|power_in|GND\n", NULL)
          && !result.parts[0].gated && result.pins[1] == 0U, "source for the driver", "an IC");
}

/* A supply module with an unknown name has its input at the ends of the two rows, and a
 * diode before it. No names of its pins give the two rows as its two sides. A pin that
 * switches the module on can also have a capacitor. */
static void test_module_names(void)
{
    static const struct {
        const char *names[4];
        const char *input; /* The net of the input capacitor. */
        bool on;
    } items[] = {
        {{"-VIN", "+VIN", "+VOUT", "-VOUT"}, "+24V", false}, {{"-INPUT", "+INPUT", "+OUTPUT", "-OUTPUT"}, "+24V", false},
        {{"VI-", "VI+", "VO1+", "VO1-"}, "+24V", false}, {{"GND", "VCC", "+VO", "0V"}, "+24V", false},
        {{"GND1", "VDD", "VISO", "GND2"}, "+24V", false}, {{"", "", "", ""}, "+24V", false},
        {{"GNDI", "VDC", "VS", "GNDO"}, "+24V", false}, {{"-VIN", "+VIN", "+VOUT", "-VOUT"}, "+24V", true},
        {{"-IN", "+IN", "+OUT", "-OUT"}, "+24V", true}, {{"-VI", "+VI", "+VO", "-VO"}, "+24V", true},
        {{"GND1", "VDD", "VISO", "GND2"}, "Net-(D1-K)", true}
    };
    static char source[LINES_CAP];
    char found[LIST_CAP];
    for (size_t i = 0U; i < 2U * (sizeof items / sizeof items[0]); ++i) {
        const char *const *names = items[i / 2U].names;
        char rows[2][LINES_CAP / 8];
        (void)snprintf(rows[0], sizeof rows[0],
                       ".2|%s|unspecified|GND|0|2540\n.3|%s|unspecified|GND|0|5080\n.9|ON|passive|%s|0|20320\n",
                       names[0], names[0], items[i / 2U].on ? "EN" : "");
        (void)snprintf(rows[1], sizeof rows[1],
                       ".14|%s|unspecified|+5V_ISO|15240|25400\n.16|%s|unspecified|GND_ISO|15240|20320\n"
                       ".22|%s|unspecified|Net-(D1-K)|15240|5080\n.23|%s|unspecified|Net-(D1-K)|15240|2540\n",
                       names[2], names[3], names[1], names[1]);
        (void)snprintf(source, sizeof source,
                       "U1|DIP-24|PWM2411\n%s%sD1|D_SMA|SS34\n.1|K|passive|Net-(D1-K)\n.2|A|passive|+24V\n"
                       "C1|C|10u\n.1||passive|%s\n.2||passive|GND\nC2|C|10u\n.1||passive|+5V_ISO\n"
                       ".2||passive|GND_ISO\nC3|C|10n\n.1||passive|EN\n.2||passive|GND\n"
                       "J1|Conn|IN\n.1|1|passive|+24V\n.2|2|passive|GND\n",
                       rows[i % 2U], rows[1U - i % 2U], items[i / 2U].input);
        cp_obl_init(&set);
        check(run(source, &set), "module names", error.message);
        list_matches(&result, found);
        check(strstr(found, "?isolation U1;") != NULL, "module names", names[1]);
        check_objects(names[1], CP_OBL_ISOLATION_CLEARANCE, NULL);
    }
}

/* No limit removes an object without a text. */
static void test_crowded(void)
{
    large_used = 0U;
    for (unsigned i = 100U; i < 133U; ++i) {
        ADD_LARGE("Q%u|Package_SO:PowerPAK|N\n.1|S|passive|SW\n.4|G|input|TG\n.5|D|passive|+48V\n", i);
    }
    check_crowded("converter with four transistors in parallel", "More than 32 transistors");
    for (unsigned i = 100U; i < 103U; ++i) {
        ADD_LARGE("U%u|Package_TO_SOT_SMD:SOT-23-5|INA0024\n.2|GND|power_in|GND\n", i);
        ADD_LARGE(".3|IN+|input|VBATT_IN\n.4|IN-|input|+24V\n.5|VS|power_in|+3V3\n");
    }
    check_crowded("two monitors at one shunt", "More than four ICs measure at R1");
    ADD_LARGE("J9|Connector:Conn_01x40|X\n");
    for (unsigned i = 1U; i <= 40U; ++i) {
        ADD_LARGE(".%u|P|passive|+24V\n", i);
    }
    check_crowded("protection of a supply with twelve connector pins", "more connector pins");
    for (unsigned i = 100U; i < 103U; ++i) {
        ADD_LARGE("C%u|Capacitor_SMD:C_0402|2p\n.1||passive|X2\n.2||passive|GND\n", i);
    }
    check_crowded("crystal with two load capacitors at one pin", "X2 has more load capacitors");
    ADD_LARGE("D9|Diode_SMD:D_SOD-123|SCHOTTKY\n.1|K|passive|+24V\n.2|A|passive|SW\n");
    ADD_LARGE("C9|Capacitor_SMD:C_0805|10u\n.1||passive|+24V\n.2||passive|GND\n");
    check_crowded("step-up converter with two outputs", "go to more than two supplies");
    ADD_LARGE("U1|Package_SO:SOIC-16W|Isolated_Driver\n.1|IN|input|IN|0|0|600|600\n");
    ADD_LARGE(".2|VCC|power_in|+3V3|0|1270|600|600\n.3|GND|power_in|GND|0|2540|600|600\n");
    for (unsigned i = 1U; i <= 5U; ++i) {
        ADD_LARGE(".%u|VSS%u|power_in|GND_%u|9000|%u|600|600\n", i + 3U, i, i, i * 1270U);
    }
    ADD_LARGE("J1|Connector:Conn|X\n.1||passive|GND\n.2||passive|+3V3\n");
    for (unsigned i = 1U; i <= 5U; ++i) {
        ADD_LARGE("C%u|Capacitor_SMD:C_0805|10u\n.1||passive|V_%u\n.2||passive|GND_%u\n", i, i, i);
    }
    check(test_board_make(&board, large) && cp_recognise(&result, &board.index, NULL, &error)
              && a_match_says("U1 has more circuits on one side"), "isolator with five circuits",
          "the sentence is missing");
}

/* A converter, and the nets for a pin that only measures. upper is the resistor of its divider at
 * the output. */
typedef struct {
    const char *name;
    const char *input;
    const char *output;
    const char *upper;
    bool certain; /* The converter is also certain without a pin that reads the output. */
    bool alone;   /* It is not certain if a feedback pin reads its input. */
} Sensed;

/* Write the board with a pin "ADJ" that measures at the net other. way 1: the divider has two
 * resistors at the output, 2: it starts behind a ferrite bead. Return false if the text does not
 * have the parts. */
static bool add_sense_pin(const Sensed *item, const char *other, unsigned way)
{
    const char *source = find_case(item->name)->board;
    const char *line = strstr(source, "U1|");
    line = line == NULL ? NULL : strchr(line, '\n');
    const char *upper = strstr(source, item->upper);
    char net[64];
    (void)snprintf(net, sizeof net, "|%s\n", item->output);
    const char *end = upper == NULL ? NULL : strstr(upper, net);
    if (line == NULL || end == NULL || line > end) {
        return false;
    }
    large_used = 0U;
    ADD_LARGE("%.*s.90|ADJ|input|ADJ\n", (int)(line + 1 - source), source);
    ADD_LARGE("%.*s|%s%s", (int)(end - line - 1), line + 1, way == 0U ? item->output : "MID", end + strlen(net) - 1U);
    ADD_LARGE("R90|R_0402|24k\n.1||passive|ADJ\n.2||passive|%s\n", other);
    if (way > 0U) {
        ADD_LARGE("%s\n.1||passive|%s\n.2||passive|MID\n", way == 1U ? "R91|R_0402|10k" : "FB91|L_0805|600R@100MHz",
                  item->output);
    }
    return true;
}

/* A pin with the name of a feedback pin can measure the input or another supply. The obligation
 * names the net that reads the output, or there is no such obligation and a sentence says so. */
static void test_sense_pins(void)
{
    static const Sensed items[] = {
        {"converter with quiet and power pins", "+12V", "+3V3", "R1|", false, false},
        {"step-down converter with an emitter pin", "+12V", "+3V3", "R1|", true, false},
        {"a step-down controller with a P transistor and a diode", "+24V", "LOAD", "R1|", true, false},
        {"converter with four transistors in parallel", "+48V", "+12V", "R1|", true, false},
        {"boost converter with the switch pin L", "VBAT", "+3V3", "R1|", true, false},
        {"step-up converter with a collector pin", "+12V", "+28V", "R1|", true, true},
        {"step-up controller without a pin on the switch net", "+5V", "+12V", "R1|", true, false},
        {"inverting converter in one IC", "+5V", "-15V", "R1|", true, false},
        {"buck-boost converter with the inductor in the other direction", "VBAT", "+3V3", "R1|", true, false},
        {"buck-boost controller with four transistors and one shunt", "+24V", "+12V", "R1|", true, false}
    };
    for (size_t i = 0U; i < 6U * (sizeof items / sizeof items[0]); ++i) {
        const Sensed *item = &items[i / 6U];
        const unsigned way = (unsigned)(i % 3U);
        const char *other = i % 6U < 3U ? item->input : "+9V";
        char label[256];
        (void)snprintf(label, sizeof label, "%s, a pin measures %s, divider %u", item->name, other, way);
        cp_obl_init(&set);
        if (!add_sense_pin(item, other, way) || !run(large, &set)) {
            check(false, label, "the board has an error");
            continue;
        }
        size_t named = 0U;
        for (size_t k = 0U; k < set.count; ++k) {
            named += set.items[k].rule == CP_OBL_SWITCHING_FEEDBACK_DISTANCE ? 1U : 0U;
        }
        const CpRecogMatch *match = &result.matches[0];
        const bool confused = (bool)(item->alone && i % 6U < 3U);
        const bool certain = (bool)(!confused && (way == 0U || item->certain));
        check_proven(label, &board.index, outputs_of(item->name));
        check(result.match_count > 0U && match->kind == CP_RECOG_CONVERTER
                  && !match->possible == certain, label, match->missing);
        check(named == (certain && way == 0U ? 1U : 0U), label, "the number of the feedback obligations is wrong");
        check(way == 0U || match->possible || strstr(match->missing, "No feedback pin of U1 reads the output") != NULL,
              label, match->missing);
    }
    large_used = 0U;
    cp_obl_init(&set);
}

/* The rules examine 256 pads of the net of a gate or a transistor. With more pads the match is only
 * possible, and it says so. */
static void test_crowded_net(void)
{
    static const char source[] =
        "U1|QFN|LTC0038\n.1|VIN|power_in|+48V\n.2|VS|passive|SW\n.3|TG|output|TG\n.4|BG|output|BG\n"
        ".5|PGND|power_in|GND\n.6|VFB|input|FB\n.91|BST|passive|BOOT\n"
        "Q1|PowerPAK_SO-8|N\n.1|S|passive|SW\n.4|G|input|GX\n.5|D|passive|+48V\n"
        "Q2|PowerPAK_SO-8|N\n.1|S|passive|GND\n.4|G|input|BG\n.5|D|passive|SW\n"
        "R1|R|2R2\n.1||passive|TG\n.2||passive|GX\nL1|L|10u\n.1||passive|SW\n.2||passive|+12V\n"
        "R2|R|100k\n.1||passive|+12V\n.2||passive|FB\nR3|R|10k\n.1||passive|FB\n.2||passive|GND\n"
        "C1|C|10u\n.1||passive|+48V\n.2||passive|GND\nC2|C|10u\n.1||passive|+12V\n.2||passive|GND\n"
        "C3|C|100n\n.1||passive|BOOT\n.2||passive|SW\n";
    static const char *const text = " has more than 256 pads, and the rules did not examine all of them.";
    for (unsigned more = 0U; more < 2U; ++more) {
        const char *label = more == 1U ? "nets with more than 256 pads" : "nets with fewer than 256 pads";
        size_t limited = 0U;
        size_t certain = 0U;
        large_used = 0U;
        ADD_LARGE("%s", source);
        for (unsigned i = 100U; i < (more == 1U ? 400U : 300U); ++i) {
            ADD_LARGE("R%u|R|100k\n.1||passive|GX\n.2||passive|SW\n", i);
        }
        cp_obl_init(&set);
        check(run(large, &set) && has_kind(CP_RECOG_CONVERTER) && has_kind(CP_RECOG_GATE_DRIVER), label,
              "a match is missing");
        for (size_t i = 0U; i < result.match_count; ++i) {
            certain += !result.matches[i].possible && result.matches[i].kind != CP_RECOG_DECOUPLING ? 1U : 0U;
            limited += strstr(result.matches[i].missing, text) != NULL ? 1U : 0U;
        }
        check(limited == (more == 1U ? 3U : 0U) && certain == (more == 1U ? 0U : 3U), label,
              "the matches or their sentences are wrong");
        check_proven(label, &board.index, "SW=+12V");
    }
    large_used = 0U;
    cp_obl_init(&set);
}

/* The same for the pads of a transistor. */
static void test_crowded_part(void)
{
    static const char *const text = "Q1 has more pads or gates than the rules examine.";
    for (unsigned more = 0U; more < 2U; ++more) {
        large_used = 0U;
        ADD_LARGE("U1|QFN|LTC0038\n.1|VIN|power_in|+48V\n.2|SW|passive|SW\n.3|TG|output|TG\n.4|BG|output|BG\n"
                  ".5|PGND|power_in|GND\n.6|VFB|input|FB\n.91|BST|passive|BOOT\n"
                  "Q2|PowerPAK_SO-8|N\n.1|S|passive|GND\n.4|G|input|BG\n.5|D|passive|SW\n"
                  "L1|L|10u\n.1||passive|SW\n.2||passive|+12V\n");
        ADD_LARGE("C1|C|10u\n.1||passive|+48V\n.2||passive|GND\nC2|C|10u\n.1||passive|+12V\n.2||passive|GND\n"
                  "C3|C|100n\n.1||passive|BOOT\n.2||passive|SW\nQ1|MODULE|N\n.1|S|passive|SW\n.4|G|input|TG\n");
        for (unsigned i = 5U; i < (more == 1U ? 305U : 205U); ++i) {
            ADD_LARGE(".%u|D|passive|+48V\n", i);
        }
        cp_obl_init(&set);
        check(run(large, &set) && result.match_count > 0U && result.matches[0].kind == CP_RECOG_CONVERTER
                  && result.matches[0].possible == (bool)(more == 1U) && a_match_says(text) == (bool)(more == 1U),
              "a transistor with many pads", result.match_count > 0U ? result.matches[0].missing : "no match");
    }
    large_used = 0U;
    cp_obl_init(&set);
}

/* No object follows the proof, and a full list of objects is an error. */
static void test_objects(void)
{
    CpRcCircuit c = {0};
    check(run(find_case("buck converter")->board, NULL), "objects", error.message);
    c.r = &result;
    c.board = &board.index;
    c.error = &error;
    result.object_count = 0U;
    check(cp_rc_match_begin(&c, CP_RECOG_RESET, CP_BOARD_NONE, 0U), "objects", error.message);
    cp_rc_prove_object(&c, (uint32_t)CP_RC_SLOT_LINE, cp_rc_item_net(0U));
    cp_rc_match_prove(&c, UINT32_MAX, true);
    check(cp_rc_match_certain(&c, CP_RC_LIST_RESET) && result.object_count == 1U && result.late == 0U, "objects",
          "the object is not recorded");
    cp_rc_prove_object(&c, (uint32_t)CP_RC_SLOT_LINE, cp_rc_item_net(1U));
    check(result.object_count == 1U && result.late == 1U
              && test_find_unproven(&result, &board.index, &set, NULL) != NULL, "objects", "an object follows the proof");
    check(cp_rc_match_begin(&c, CP_RECOG_RESET, CP_BOARD_NONE, 0U), "objects", error.message);
    result.object_count = (size_t)CP_RECOG_MAX_OBJECTS;
    cp_rc_prove_object(&c, (uint32_t)CP_RC_SLOT_LINE, cp_rc_item_net(0U));
    check(c.failed && strstr(error.message, "more objects") != NULL, "objects", "a full list is not an error");
}

/* A capacitor that is not fitted is no evidence and gets no obligation. */
static void test_not_fitted(void)
{
    char found[LIST_CAP];
    check(run(find_case("buck converter")->board, NULL), "not fitted", error.message);
    for (uint32_t i = 0U; i < board.index.counts.footprints; ++i) {
        char name[16];
        CpBoardFootprint *part = &board.index.footprints[i];
        if (cp_board_text_copy(&board.index, part->reference, name, sizeof name)
            && strcmp(name, "C1") == 0) {
            part->attributes |= (uint32_t)CP_BOARD_FOOTPRINT_DNP;
        }
    }
    check(cp_recognise(&result, &board.index, NULL, &error), "not fitted", error.message);
    list_matches(&result, found);
    check(strcmp(found, "?converter U1;?decoupling U1;") == 0
              && strstr(result.matches[0].missing, "loop") != NULL, "not fitted", found);
}

/* ---- Identities -------------------------------------------------------- */

static uint64_t identity_of(CpOblObjectKind kind, CpOblRole role, const char *uuid, const char *name)
{
    CpOblObject object;
    memset(&object, 0, sizeof object);
    object.kind = kind;
    object.role = role;
    object.name = name;
    (void)snprintf(object.uuid, sizeof object.uuid, "%s", uuid);
    if (kind == CP_OBL_OBJECT_PIN) {
        (void)snprintf(object.pin, sizeof object.pin, "1");
    }
    return cp_recog_identity(&result, &board.index, &object);
}

/* The UUID of the first part. */
static void first_uuid(char out[CP_OBL_UUID_CAP])
{
    check(cp_board_text_copy(&board.index, board.index.footprints[0].source.uuid, out,
                             (size_t)CP_OBL_UUID_CAP), "identity", "no UUID");
}

typedef struct {
    uint64_t part;
    uint64_t pin;
    uint64_t net;
    uint64_t reference;
} Identities;

static Identities identities_of(const char *source)
{
    char uuid[CP_OBL_UUID_CAP];
    check(run(source, NULL), "identity", error.message);
    first_uuid(uuid);
    Identities all = {
        identity_of(CP_OBL_OBJECT_PART, CP_OBL_ROLE_SUBJECT, uuid, "C1"),
        identity_of(CP_OBL_OBJECT_PIN, CP_OBL_ROLE_SUBJECT, uuid, "C1.1"),
        identity_of(CP_OBL_OBJECT_NET, CP_OBL_ROLE_SUBJECT, "", "+3V3"),
        identity_of(CP_OBL_OBJECT_NET, CP_OBL_ROLE_REFERENCE, "", "+3V3")
    };
    return all;
}

static void test_identity(void)
{
    static const char first[] =
        "C1|Capacitor_SMD:C_0402|100n|s1|0|0|0\n.1||passive|+3V3\n.2||passive|GND\n";
    static const struct {
        const char *source;
        bool part;
        bool pin;
        bool net;
    } items[] = {
        {"C1|Capacitor_SMD:C_0402|100n|s1|7000|90|90\n.1||passive|+3V3\n.2||passive|GND\n", true, true, true},
        {"C1|Capacitor_SMD:C_0402|10u|s1|0|0|0\n.1||passive|+3V3\n.2||passive|GND\n", false, false, false},
        {"C1|Capacitor_SMD:C_0805|100n|s1|0|0|0\n.1||passive|+3V3\n.2||passive|GND\n", false, false, false},
        {"C1|Capacitor_SMD:C_0402|100n|s1|0|0|0\n.1||passive|+3V3\n.2||passive|GND\n"
         "R1|Resistor_SMD:R_0402|1k|s1|0|0|0\n.1||passive|+3V3\n.2||passive|A\n", true, true, false},
        {"C1|Capacitor_SMD:C_0402|100n|s1|0|0|0\n.2||passive|+3V3\n.1||passive|GND\n", false, false, false},
        {"C1|Capacitor_SMD:C_0402|100n|s1|0|0|0\n.1||passive|+3V3\n.2||passive|GNDA\n", false, true, true},
        {"C1|Capacitor_SMD:C_0402|100n|s1|0|0|0\n=MPN|A1|\n.1||passive|+3V3\n.2||passive|GND\n", false, false, false},
        {"C1|Capacitor_SMD:C_0402|100n|s1|0|0|0\n=LCSC Part|A1|\n.1||passive|+3V3\n.2||passive|GND\n", false, false, false},
        {"C1|Capacitor_SMD:C_0402|100n|s1|0|0|0\n=ManufacturerPartNumber|A1|\n.1||passive|+3V3\n.2||passive|GND\n", false, false, false},
        {"C1|Capacitor_SMD:C_0402|100n|s1|0|0|0\n=Description|A1|\n.1||passive|+3V3\n.2||passive|GND\n", true, true, true}
    };
    Identities start = identities_of(first);
    uint64_t design = result.design_hash;
    check(start.part != 0U && start.pin != 0U && start.pin != start.part && start.net != 0U
              && start.reference != 0U && start.reference != start.net, "identity", "one is not known");
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        Identities now = identities_of(items[i].source);
        /* The hash of the design changes with the parts and nets. */
        check((result.design_hash == design) == (items[i].part && items[i].net), "design",
              items[i].source);
        check((now.part == start.part) == items[i].part, "identity of a part", items[i].source);
        check((now.pin == start.pin) == items[i].pin, "identity of a pin", items[i].source);
        check((now.net == start.net) == items[i].net, "identity of a net", items[i].source);
        check(now.reference == start.reference, "identity of a reference", items[i].source);
    }
    (void)identities_of(first);
    check(identity_of(CP_OBL_OBJECT_PART, CP_OBL_ROLE_SUBJECT, "none", "C9") == 0U
              && identity_of(CP_OBL_OBJECT_NET, CP_OBL_ROLE_SUBJECT, "", "+9V") == 0U
              && identity_of(CP_OBL_OBJECT_NET, CP_OBL_ROLE_REFERENCE, "", "+9V") == 0U
              && identity_of(CP_OBL_OBJECT_SYMBOL, CP_OBL_ROLE_SUBJECT, "none", "C1") == 0U
              && identity_of(CP_OBL_OBJECT_TRACK, CP_OBL_ROLE_SUBJECT, "none", "T") == 0U,
          "identity", "an object that is not there has one");
    char uuid[CP_OBL_UUID_CAP];
    first_uuid(uuid);
    board.index.footprints[0].attributes |= (uint32_t)CP_BOARD_FOOTPRINT_DNP;
    check(cp_recognise(&result, &board.index, NULL, &error)
              && identity_of(CP_OBL_OBJECT_PART, CP_OBL_ROLE_SUBJECT, uuid, "C1") != start.part
              && identity_of(CP_OBL_OBJECT_PIN, CP_OBL_ROLE_SUBJECT, uuid, "C1.1") != start.pin
              && identity_of(CP_OBL_OBJECT_NET, CP_OBL_ROLE_SUBJECT, "", "+3V3") != start.net,
          "identity", "a part that is not fitted has the same one");
    check(run(items[3].source, NULL), "identity", error.message);
    first_uuid(uuid);
    board.index.footprints[1].source.uuid = board.index.footprints[0].source.uuid;
    check(cp_recognise(&result, &board.index, NULL, &error)
              && identity_of(CP_OBL_OBJECT_PART, CP_OBL_ROLE_SUBJECT, uuid, "C1") == 0U
              && identity_of(CP_OBL_OBJECT_NET, CP_OBL_ROLE_SUBJECT, "", "+3V3") == 0U,
          "identity", "two parts with one UUID have one");
}

/* The basis of a value covers the identities. Keep those of one round. */
static uint64_t bases[1024];

static size_t changed_bases(bool keep)
{
    size_t count = 0U;
    for (size_t i = 0U; i < set.count && i < sizeof bases / sizeof bases[0]; ++i) {
        uint64_t now = cp_obl_basis(&set, &set.items[i]);
        count += now != bases[i] ? 1U : 0U;
        bases[i] = keep ? now : bases[i];
    }
    return count;
}

/* One round: recognise, identify the rest, end. */
static bool do_round(const char *source, bool identify)
{
    cp_obl_derive_begin(&set);
    bool ok = run(source, &set)
        && (!identify || cp_recog_identify(&result, &board.index, &set, &error));
    cp_obl_derived(&set, result.design_hash);
    return ok;
}

static void test_round(void)
{
    char source[LIST_CAP];
    char uuid[CP_OBL_UUID_CAP];
    CpOblObject object;
    CpOblDraft draft;
    uint32_t number = 0U;
    const char *buck = find_case("buck converter")->board;
    cp_obl_init(&set);
    check(do_round(buck, true), "round", error.message);
    first_uuid(uuid);
    memset(&object, 0, sizeof object);
    memset(&draft, 0, sizeof draft);
    object.kind = CP_OBL_OBJECT_PART;
    object.name = "U1";
    (void)snprintf(object.uuid, sizeof object.uuid, "%s", uuid);
    object.identity = identity_of(CP_OBL_OBJECT_PART, CP_OBL_ROLE_SUBJECT, uuid, "U1");
    draft.rule = CP_OBL_HEAT_COPPER_AREA;
    draft.origin = CP_OBL_ORIGIN_AGENT;
    draft.statement = "The regulator has enough copper.";
    draft.match = "An agent gave it.";
    draft.objects = &object;
    draft.object_count = 1U;
    size_t engine = set.count;
    check(cp_obl_add(&set, &draft, &number, &error) && set.count == engine + 1U, "round", error.message);
    (void)changed_bases(true);
    check(do_round(buck, true) && set.count == engine + 1U && changed_bases(false) == 0U,
          "round", "the same design changed an obligation");
    for (size_t i = 0U; i < engine; ++i) {
        check(set.items[i].matched && !set.items[i].withdrawn, "round", "the engine does not give one");
    }
    check(do_round(buck, false) && changed_bases(false) == 1U, "round",
          "the obligation of the agent keeps its identity without a call");
    check(do_round(buck, true) && changed_bases(false) == 0U, "round", "the identity is not back");
    /* Another chip in the same place. */
    (void)snprintf(source, sizeof source, "%s", buck);
    char *value = strstr(source, "LMR0001");
    check(value != NULL, "round", "no value to change");
    if (value != NULL) {
        value[6] = '2';
        check(do_round(source, true) && changed_bases(false) > 1U
                  && cp_obl_basis(&set, &set.items[engine]) != bases[engine],
              "round", "another chip has the same identity");
    }
    /* The converter is not there. */
    check(do_round("C1|Capacitor_SMD:C_0402|1n|s1|0|0|0\n.1||passive|A\n.2||passive|B\n", true)
              && set.items[0].withdrawn && !set.items[0].matched, "round", "an old obligation stays");
}

static void test_empty(void)
{
    cp_obl_init(&set);
    check(run("", &set) && result.match_count == 0U && set.count == 0U
              && result.examined.parts == 0U && result.examined.nets == 0U,
          "empty", "an empty board has matches");
}

/* A name from a board is data. It cannot break the report. */
static void test_report(void)
{
    static const char source[] =
        "U1|Package_QFP:LQFP-32|M\\\"CU\x01|s1|0|0|0\n.6|NRST|input|N\\\"R\\\\ST_RST\n"
        "R1|Resistor_SMD:R_0402|1k|s1|5000|0|0\n.1||passive|N\\\"R\\\\ST_RST\n";
    char text[LIST_CAP];
    FILE *file = tmpfile();
    check(run(source, NULL) && result.match_count == 1U, "report", "the match is missing");
    if (file == NULL) {
        check(false, "report", "no temporary file");
        return;
    }
    check(cp_recog_report(&result, file), "report", "not written");
    rewind(file);
    size_t len = fread(text, 1U, sizeof text - 1U, file);
    text[len] = '\0';
    (void)fclose(file);
    check(strstr(text, "copperline.recognition.v1") != NULL, "report", text);
    check(strstr(text, "N\\\"R\\\\ST_RST") != NULL, "report", text);
}

/* Long names and names with other letters do not break a table or a text. */
static void test_long_names(void)
{
    static char source[8192];
    static char name[2048];
    memset(name, 'A', sizeof name - 1U);
    (void)snprintf(source, sizeof source,
        "U1|Package_QFP:LQFP-32|MCU|s1|0|0|0\n.6|NRST|input|/%.240s_RST\n.7|SCK|output|/\xc3\xa9\xc3\xa9.SCK\n"
        "J1|Connector:Conn|X|s1|9000|0|0\n.1|1|passive|/%.240s_RST\n.2|2|passive|/\xc3\xa9\xc3\xa9.SCK\n",
        name, name);
    cp_obl_init(&set);
    check(run(source, &set), "long names", error.message);
    for (size_t i = 0U; i < result.match_count; ++i) {
        for (size_t k = 0U; k < result.matches[i].fact_count; ++k) {
            check(strlen(result.matches[i].facts[k]) < (size_t)CP_RECOG_FACT_CAP - 1U,
                  "long names", "a fact is too long");
        }
    }
    check(result.match_count >= 1U, "long names", "no match");
}

static void test_limits(void)
{
    static const char source[] = "U1|Package_QFP:LQFP-32|MCU|s1|0|0|0\n.6|NRST|input|NRST\n"
        "R1|Resistor_SMD:R_0402|1k|s1|5000|0|0\n.1||passive|NRST\n";
    CpBoardIndex changed;
    check(run(source, NULL), "limits", error.message);
    changed = board.index;
    changed.net_count = (uint32_t)CP_RECOG_MAX_NETS + 1U;
    check(!cp_recognise(&result, &changed, NULL, &error) && error.status == CP_STATUS_SCOPE,
          "limits", "too many nets are accepted");
    changed = board.index;
    changed.counts.pads = (uint32_t)CP_RECOG_MAX_PADS + 1U;
    check(!cp_recognise(&result, &changed, NULL, &error) && error.status == CP_STATUS_SCOPE,
          "limits", "too many pads are accepted");
    changed = board.index;
    changed.counts.footprints = (uint32_t)CP_RECOG_MAX_PARTS + 1U;
    check(!cp_recognise(&result, &changed, NULL, &error) && error.status == CP_STATUS_SCOPE,
          "limits", "too many parts are accepted");
}

/* ---- Names ------------------------------------------------------------- */

static void test_pins(void)
{
    static const struct {
        const char *name;
        const char *number;
        uint32_t bits;
        bool has;
    } items[] = {
        {"SW", "1", CP_RC_PIN_SWITCH, true}, {"SW_7", "7", CP_RC_PIN_SWITCH, true},
        {"SWDIO", "1", CP_RC_PIN_SWITCH, false}, {"PHASE_C", "8", CP_RC_PIN_SWITCH, true},
        {"PF0-OSC_IN", "5", CP_RC_PIN_OSCILLATOR, true},
        {"~{RESET}", "1", CP_RC_PIN_RESET, true}, {"PRESET", "1", CP_RC_PIN_RESET, false},
        {"~{HOLD}/~{RESET}/IO_{3}", "7", CP_RC_PIN_RESET, false},
        {"SCLK", "1", CP_RC_PIN_CLOCK, true}, {"SWDCLK", "1", CP_RC_PIN_CLOCK, false},
        {"CLKREQ#", "1", CP_RC_PIN_CLOCK, false}, {"SUSCLK", "1", CP_RC_PIN_CLOCK, false},
        {"VLXSMPS", "1", CP_RC_PIN_SWITCH, true}, {"VREG_LX", "1", CP_RC_PIN_SWITCH, true},
        {"DCDC_LX", "1", CP_RC_PIN_SWITCH, true}, {"VIN_C", "1", CP_RC_PIN_POWER_IN, true},
        {"IN+1", "1", CP_RC_PIN_SENSE_WEAK, true}, {"IN-1", "1", CP_RC_PIN_SENSE_WEAK, true},
        {"IN-1", "1", CP_RC_PIN_POWER_IN, false}, {"-IN", "1", CP_RC_PIN_SENSE_WEAK, true},
        {"-IN", "1", CP_RC_PIN_POWER_IN, false}, {"INA+", "1", CP_RC_PIN_SENSE_WEAK, true},
        {"V_{IN+}", "1", CP_RC_PIN_SENSE_WEAK, true}, {"+VIN", "1", CP_RC_PIN_POWER_IN, true},
        {"+VIN", "1", CP_RC_PIN_SENSE_WEAK, false}, {"+", "1", CP_RC_PIN_SENSE_WEAK, true},
        {"V_{CC}", "1", CP_RC_PIN_SUPPLY, true}, {"L_{X}", "1", CP_RC_PIN_SWITCH, true},
        {"SH1", "1", CP_RC_PIN_SWITCH, true}, {"LXC", "1", CP_RC_PIN_SWITCH, true},
        {"FB_C", "1", CP_RC_PIN_FEEDBACK, true}, {"VFBB", "1", CP_RC_PIN_FEEDBACK, true}, {"HGA", "1", CP_RC_PIN_DRIVE, true},
        {"LG_B", "1", CP_RC_PIN_DRIVE, true}, {"UGATEC", "1", CP_RC_PIN_DRIVE, true},
        {"DRVLA", "1", CP_RC_PIN_DRIVE, true}, {"D_{L}", "1", CP_RC_PIN_SWITCH, false}, {"L3", "1", CP_RC_PIN_SWITCH, true},
        {"IN1", "1", CP_RC_PIN_SENSE_WEAK, false}, {"MDI[0]+", "1", CP_RC_PIN_SENSE_WEAK, false},
        {"C1^{+}", "1", CP_RC_PIN_SENSE_WEAK, false},
        {"VDD_SENSE", "1", CP_RC_PIN_SUPPLY, false}, {"VDDA", "1", CP_RC_PIN_SUPPLY, true},
        {"GND1", "1", CP_RC_PIN_GROUND, true}, {"", "", CP_RC_PIN_GROUND, false}
    };
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        bool has = (cp_rc_name_pin(items[i].name, items[i].number) & items[i].bits) != 0U;
        check(has == items[i].has, "pin name", items[i].name);
    }
}

/* Each output of a gate driver can have a number or a letter for its channel. */
static void test_channels(void)
{
    static const char *const outputs[] = {
        "HO", "LO", "HG", "LG", "UGATE", "LGATE", "HGATE", "DRVH", "DRVL", "TG", "BG", "GH", "GL",
        "GATE", "HDRV", "LDRV", "GATEH", "GATEL", "DH", "DL", "UG", "GDRV", "GDR", "GD", "NDRV",
        "PDRV", "NGATE", "PGATE", "DRV", "HIDRV", "LODRV", "HVG", "LVG", "GON", "GOFF", "GOUT",
        "OUTH", "OUTL"};
    static const char *const ends[] = {"", "1", "3", "12", "A", "C", "_B", "_2"};
    static const char *const others[] = {"GATE1X", "GDE", "HOLD", "DRVAB", "TGE"};
    char name[CP_NAME_CAP];
    for (size_t i = 0U; i < sizeof outputs / sizeof outputs[0] * (sizeof ends / sizeof ends[0]); ++i) {
        const size_t count = sizeof ends / sizeof ends[0];
        (void)snprintf(name, sizeof name, "%s%s", outputs[i / count], ends[i % count]);
        check((cp_rc_name_pin(name, "99") & (uint32_t)CP_RC_PIN_DRIVE) != 0U, "drive output", name);
    }
    for (size_t i = 0U; i < sizeof others / sizeof others[0]; ++i) {
        check((cp_rc_name_pin(others[i], "99") & (uint32_t)CP_RC_PIN_DRIVE) == 0U, "no drive output", others[i]);
    }
}

static void test_nets(void)
{
    static const char *const supplies[] = {"+3V3", "+12V", "-5V", "1.8V", "VCC", "VDD_IO", "VBAT",
                                           "5V_SW", "VBAT_SW", "VCC_OSC", "3V3_CLK"};
    static const char *const signals[] = {"3V3_EN", "VBUS_DET", "PG_3V3", "VREF", "SDA", "PWM1", "", "SW_3V3",
                                          "PH_12V", "HG_3V3", "SPI_CLK_3V3", "USB_DP_3V3",
                                          "XI_1V8", "LX_VOUT"};
    for (size_t i = 0U; i < sizeof supplies / sizeof supplies[0]; ++i) {
        check(cp_rc_name_supply(supplies[i]) >= CP_RC_SUPPLY_MAYBE && !cp_rc_name_ground(supplies[i]), "supply", supplies[i]);
    }
    for (size_t i = 0U; i < sizeof signals / sizeof signals[0]; ++i) {
        check(cp_rc_name_supply(signals[i]) <= CP_RC_SUPPLY_SIGNAL && !cp_rc_name_ground(signals[i]), "signal", signals[i]);
    }
    check(cp_rc_name_ground("HVGND") && cp_rc_name_ground("/HVGND") && !cp_rc_name_ground("HVGNDX"),
          "ground", "HVGND");
    check(cp_rc_name_ground("GND") && cp_rc_name_ground("AGND") && !cp_rc_name_ground("GND_DET"),
          "ground", "GND");
    check(cp_rc_name_ground("GND_ADC") && cp_rc_name_ground("GND_REF"), "ground", "GND_ADC");
    check(cp_rc_name_supply("3V3_LCD") == CP_RC_SUPPLY_FIRST
              && cp_rc_name_supply("LCD_3V3") == CP_RC_SUPPLY_MAYBE
              && cp_rc_name_supply("+3V3") == CP_RC_SUPPLY_YES, "supply", "3V3_LCD");
}

static void test_polarity(void)
{
    static const char *const pairs[][2] = {
        {"USB_D+", "USB_D-"}, {"TX0_P", "TX0_N"}, {"USB_DP", "USB_DM"}, {"DQS_T", "DQS_C"},
        {"TX_P_0", "TX_N_0"}, {"CANH", "CANL"}, {"CAN_H", "CAN_L"}, {"RX1+", "RX1-"}
    };
    static const char *const others[][2] = {
        {"USB_D+", "USB_D"}, {"TX0_P", "TX1_N"}, {"A", "B"}, {"", ""}, {"A_LONG_NAME_P", "A"},
        {"SDA", "SCL"}, {"TX0_N", "TX0_P"}
    };
    for (size_t i = 0U; i < sizeof pairs / sizeof pairs[0]; ++i) {
        check(cp_rc_name_pair(pairs[i][0], pairs[i][1]), "pair name", pairs[i][0]);
    }
    for (size_t i = 0U; i < sizeof others / sizeof others[0]; ++i) {
        check(!cp_rc_name_pair(others[i][0], others[i][1]), "not a pair name", others[i][0]);
    }
}

static void test_lanes(void)
{
    static const struct {
        const char *name;
        int data;
        int lane;
    } items[] = {
        {"DQ5", 5, -1}, {"DDR_DQ31", 31, -1}, {"DQU3", 11, -1}, {"DQL7", 7, -1}, {"DQ3_B", 67, -1},
        {"DQS1_N", -1, 1}, {"DQSU", -1, 1}, {"LDQS", -1, 0}, {"PS_DDR_DQS_P2", -1, 2},
        {"DM3", -1, 3}, {"DM/TDQS", -1, 0}, {"TDQS", -1, -1}, {"UDM", -1, 1}, {"DQ64", -1, -1}, {"USB_DM", -1, -1},
        {"OSPI_DQS_3V3", -1, 0}, {"DM1_1V8", -1, 1},
        {"DDR_DQS1_B", -1, 1}, {"DQS1_T_B", -1, 9}, {"DM1_B", -1, 9}, {"A5", -1, -1}, {"", -1, -1}
    };
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        size_t start = 0U;
        check(cp_rc_name_data(items[i].name, &start) == items[i].data
                  && cp_rc_name_lane(items[i].name, &start) == items[i].lane, "lane name", items[i].name);
    }
}

static void test_values(void)
{
    static const struct {
        const char *text;
        bool ok;
        uint64_t micro;
    } items[] = {
        {"10m", true, 10000U}, {"0R01", true, 10000U}, {"R010", true, 10000U}, {"0.05", true, 50000U},
        {"4k7", true, UINT64_C(4700000000)}, {"22", true, 22000000U}, {"1M", true, UINT64_C(1000000000000)},
        {"0", true, 0U}, {"R0402_22R_1%", true, 22000000U}, {"R_0R001_0805", true, 1000U},
        {"R1206_10K_1%", true, UINT64_C(10000000000)}, {"10 mOhm", true, 10000U}, {"5 m\xCE\xA9", true, 5000U},
        {"1 k", true, UINT64_C(1000000000)}, {"1 M", true, UINT64_C(1000000000000)}, {"47 \xE2\x84\xA6 1%", true, 47000000U},
        {"4.7 kOhm 1%", true, UINT64_C(4700000000)}, {"22 1%", true, 22000000U}, {"10 mA", true, 10000000U}, {"5mOhm", true, 5000U},
        {"DNP", false, 0U}, {"", false, 0U}, {"R", false, 0U}, {"10uF", false, 0U},
        {"999999999M", false, 0U}, {"1.2.3", false, 0U}
    };
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        uint64_t micro = 0U;
        bool ok = cp_rc_value_ohms(items[i].text, &micro);
        check(ok == items[i].ok && (!ok || micro == items[i].micro), "value", items[i].text);
    }
}

/* ---- Boards that KiCad saved -------------------------------------------- */

static CpBoardWorkspace workspace;
static CpBoardIndex saved;

static bool open_board(const char *path)
{
    memset(&error, 0, sizeof error);
    return cp_board_workspace_open_indexed(&workspace, path, 0U, &error)
        && cp_board_index_build(&saved, &workspace, &error);
}

/* Find a line and remove it, thus each line counts one time. */
static bool take_line(char *text, const char *line)
{
    size_t len = strlen(line);
    for (char *at = strstr(text, line); at != NULL; at = strstr(at + 1, line)) {
        if ((at == text || at[-1] == '\n') && at[len] == '\n') {
            memset(at, '#', len);
            return true;
        }
    }
    return false;
}

/* Compare a board with the list that a person checked. */
static void check_board(const char *directory, const char *name)
{
    static char expected[LIST_CAP];
    char path[1024];
    size_t wrong = 0U;
    size_t missed = 0U;
    (void)snprintf(path, sizeof path, "%s/%s.txt", directory, name);
    FILE *file = fopen(path, "rb");
    size_t len = file == NULL ? 0U : fread(expected, 1U, sizeof expected - 1U, file);
    expected[len] = '\0';
    if (file != NULL) {
        (void)fclose(file);
    }
    check(len > 0U && len + 1U < sizeof expected, name, "no list of matches");
    (void)snprintf(path, sizeof path, "%s/%s.kicad_pcb", directory, name);
    cp_obl_init(&set);
    if (!open_board(path) || !cp_recognise(&result, &saved, &set, &error)) {
        check(false, name, error.message);
        return;
    }
    for (size_t i = 0U; i < result.match_count; ++i) {
        char line[2U * CP_NAME_CAP];
        (void)snprintf(line, sizeof line, "%s%s %s", result.matches[i].possible ? "?" : "",
                       cp_recog_kind_name(result.matches[i].kind), result.matches[i].name);
        bool there = take_line(expected, line);
        check(there, name, line);
        wrong += there ? 0U : 1U;
    }
    for (char *line = strtok(expected, "\n"); line != NULL; line = strtok(NULL, "\n")) {
        bool there = line[0] == '#';
        check(there, name, line);
        missed += there ? 0U : 1U;
    }
    printf("%s: %zu matches, %zu false, %zu missed\n", name, result.match_count, wrong, missed);
    check_evidence(name);
    check_proven(name, &saved, outputs_of(name));
    keep_texts();
    check_repeat(name, &saved, (size_t)RUNS);
    check(changed_texts() == 0U, name, "a later run changed a text");
    cp_board_workspace_release(&workspace);
}

/* The identity of one copper object is that of the name of its net. */
static bool copper_has_net_identity(CpOblObjectKind kind, CpBoardText uuid, uint32_t net)
{
    char name[CP_OBL_NET_CAP];
    CpOblObject object;
    CpOblObject reference;
    memset(&object, 0, sizeof object);
    memset(&reference, 0, sizeof reference);
    object.kind = kind;
    object.name = "copper";
    reference.kind = CP_OBL_OBJECT_NET;
    reference.role = CP_OBL_ROLE_REFERENCE;
    reference.name = name;
    if (net >= saved.net_count
        || !cp_board_text_copy(&saved, uuid, object.uuid, sizeof object.uuid)
        || !cp_board_text_copy(&saved, saved.nets[net].name, name, sizeof name)) {
        return false;
    }
    uint64_t identity = cp_recog_identity(&result, &saved, &object);
    return identity != 0U && identity == cp_recog_identity(&result, &saved, &reference);
}

static uint64_t zone_identity(const CpBoardZone *zone)
{
    CpOblObject object;
    memset(&object, 0, sizeof object);
    object.kind = CP_OBL_OBJECT_ZONE;
    object.name = "area";
    return cp_board_text_copy(&saved, zone->source.uuid, object.uuid, sizeof object.uuid)
        ? cp_recog_identity(&result, &saved, &object) : 0U;
}

/* The identity of a rule area changes with its name, layers, keepout settings
 * and outline, because a smaller area is a weaker rule. */
static bool check_area(CpBoardZone *zone)
{
    const CpBoardZone before = *zone;
    CpBoardPolygon *line = &saved.polygons[zone->first_polygon];
    CpBoardPoint *point = &saved.points[line->first_point];
    uint64_t start = zone_identity(zone);
    check(start != 0U && start == zone_identity(zone), "area", "no identity");
    zone->keepout ^= (uint32_t)CP_BOARD_KEEPOUT_VIAS;
    check(zone_identity(zone) != start, "area", "keepout");
    *zone = before;
    zone->name.len = zone->name.len > 0U ? zone->name.len - 1U : 1U;
    check(zone_identity(zone) != start, "area", "name");
    *zone = before;
    memset(&zone->layers, 0, sizeof zone->layers);
    check(zone_identity(zone) != start, "area", "layers");
    *zone = before;
    point->y += 1;
    check(zone_identity(zone) != start, "area", "outline");
    point->y -= 1;
    zone->priority++;
    check(zone_identity(zone) == start, "area", "another field");
    *zone = before;
    return true;
}

static void test_copper_identity(const char *directory)
{
    size_t areas = 0U;
    char path[1024];
    size_t zones = 0U;
    size_t tracks = 0U;
    size_t vias = 0U;
    (void)snprintf(path, sizeof path, "%s/../boards/kicad-10/current/all-objects.kicad_pcb", directory);
    if (!open_board(path) || !cp_recognise(&result, &saved, NULL, &error)) {
        check(false, "copper", error.message);
        return;
    }
    for (uint32_t i = 0U; i < saved.counts.zones; ++i) {
        areas += saved.zones[i].rule_area && check_area(&saved.zones[i]) ? 1U : 0U;
        zones += copper_has_net_identity(CP_OBL_OBJECT_ZONE, saved.zones[i].source.uuid,
                                         saved.zones[i].net) ? 1U : 0U;
    }
    for (uint32_t i = 0U; i < saved.counts.tracks; ++i) {
        tracks += copper_has_net_identity(CP_OBL_OBJECT_TRACK, saved.tracks[i].source.uuid,
                                          saved.tracks[i].net) ? 1U : 0U;
    }
    for (uint32_t i = 0U; i < saved.counts.vias; ++i) {
        vias += copper_has_net_identity(CP_OBL_OBJECT_VIA, saved.vias[i].source.uuid,
                                        saved.vias[i].net) ? 1U : 0U;
    }
    check(areas > 0U && zones > 0U && tracks > 0U && vias > 0U, "copper", "one kind has no identity");
    cp_board_workspace_release(&workspace);
}

/* O1: these circuits need at least these obligations. No limit is given, so the
 * layout profile gives it or the obligation stays open. */
static void check_o1(void)
{
    static const struct {
        CpRecogKind kind;
        CpOblRuleId rules[10];
        size_t count;
    } needs[] = {
        {CP_RECOG_CONVERTER, {CP_OBL_SWITCHING_LOOP_LENGTH, CP_OBL_SWITCHING_LOOP_LAYERS,
             CP_OBL_SWITCHING_NODE_AREA, CP_OBL_SWITCHING_FEEDBACK_DISTANCE,
             CP_OBL_CURRENT_COPPER_WIDTH, CP_OBL_CURRENT_DENSITY, CP_OBL_CURRENT_VIA_COUNT}, 7U},
        {CP_RECOG_CRYSTAL, {CP_OBL_OSCILLATOR_CHIP_DISTANCE, CP_OBL_OSCILLATOR_OTHER_SIDE,
             CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE, CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE,
             CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE, CP_OBL_OSCILLATOR_GROUND_GAPS,
             CP_OBL_OSCILLATOR_SIGNALS_BENEATH, CP_OBL_OSCILLATOR_SIGNAL_DISTANCE}, 8U},
        {CP_RECOG_MEMORY_LANE, {CP_OBL_IMPEDANCE_SINGLE, CP_OBL_MATCHING_GROUP_SPREAD,
             CP_OBL_MATCHING_VIA_DIFFERENCE, CP_OBL_MATCHING_LAYERS, CP_OBL_RETURN_PLANE_CROSSINGS,
             CP_OBL_RETURN_MISSING_GROUND_VIA, CP_OBL_RETURN_GROUND_VIA_DISTANCE}, 7U},
        {CP_RECOG_PAIR, {CP_OBL_PAIR_WIDTH, CP_OBL_PAIR_GAP, CP_OBL_PAIR_UNCOUPLED_LENGTH,
             CP_OBL_PAIR_UNPAIRED_VIAS, CP_OBL_PAIR_SPACING, CP_OBL_MATCHING_PAIR_SKEW,
             CP_OBL_IMPEDANCE_DIFFERENTIAL, CP_OBL_RETURN_PLANE_CROSSINGS,
             CP_OBL_RETURN_MISSING_GROUND_VIA,
             CP_OBL_RETURN_GROUND_VIA_DISTANCE}, 10U},
        {CP_RECOG_THERMAL_PAD, {CP_OBL_HEAT_COPPER_AREA, CP_OBL_HEAT_PAD_VIAS, CP_OBL_HEAT_PLANE_CONTACT}, 3U},
        {CP_RECOG_SENSE_RESISTOR, {CP_OBL_SENSE_OFF_PAD_STARTS, CP_OBL_SENSE_UNPAIRED_LENGTH,
             CP_OBL_SENSE_PARTS_BETWEEN, CP_OBL_CURRENT_COPPER_WIDTH, CP_OBL_CURRENT_DENSITY}, 5U}
    };
    for (size_t i = 0U; i < sizeof needs / sizeof needs[0]; ++i) {
        for (size_t k = 0U; k < needs[i].count; ++k) {
            bool found = false;
            for (size_t m = 0U; m < result.match_count; ++m) {
                const CpRecogMatch *match = &result.matches[m];
                for (size_t n = 0U; match->kind == needs[i].kind && n < match->number_count; ++n) {
                    size_t at = cp_obl_find(&set, result.numbers[match->first_number + n]);
                    found = found || (at < set.count && set.items[at].rule == needs[i].rules[k]);
                }
            }
            check(found, "O1", cp_recog_kind_name(needs[i].kind));
        }
    }
}

/* O1: each of these obligations has a limit with a source or a question. */
static void check_sources(const char *path)
{
    static char text[262144];
    static CpLayoutProfile profile;
    static CpJsonTree tree;
    static CpOblResult judged;
    size_t sourced = 0U;
    FILE *file = fopen(path, "rb");
    size_t len = file == NULL ? 0U : fread(text, 1U, sizeof text - 1U, file);
    text[len] = '\0';
    if (file != NULL) {
        (void)fclose(file);
    }
    check(len > 0U && cp_profile_load(&profile, text, len, &tree, &error), "O1", "no profile");
    for (size_t i = 0U; i < set.count; ++i) {
        const CpObligation *item = &set.items[i];
        cp_obl_judge(&set, item, &profile, NULL, NULL, 1U, &judged);
        bool asked = judged.choice.state == CP_OBL_LIMIT_ASKED && judged.choice.view_count == 0U;
        bool source = judged.choice.view_count > 0U && judged.choice.views[0].evidence[0] != '\0';
        check(judged.state == CP_OBL_NOT_CHECKED && (asked || source), "O1",
              cp_obl_rule(item->rule)->name);
        sourced += source ? 1U : 0U;
    }
    printf("O1: %zu obligations, %zu with a source, %zu questions\n", set.count, sourced,
           set.count - sourced);
    check(sourced > 0U && sourced < set.count, "O1", "all obligations are equal");
}

static int print_counts(const char *path)
{
    size_t counts[CP_RECOG_KIND_COUNT][2] = {{0U}};
    cp_obl_init(&set);
    if (!open_board(path) || !cp_recognise(&result, &saved, &set, &error)) {
        printf("FAIL %s\n", error.message);
        return 1;
    }
    for (size_t i = 0U; i < result.match_count; ++i) {
        counts[result.matches[i].kind][result.matches[i].possible ? 1 : 0]++;
    }
    for (size_t i = 0U; i < (size_t)CP_RECOG_KIND_COUNT; ++i) {
        if (counts[i][0] + counts[i][1] > 0U) {
            printf("%s %zu %zu\n", cp_recog_kind_name((CpRecogKind)i), counts[i][0], counts[i][1]);
        }
    }
    printf("obligations %zu 0\n", set.count);
    cp_board_workspace_release(&workspace);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 3 && strcmp(argv[1], "--counts") == 0) {
        return print_counts(argv[2]);
    }
    if (argc == 2 && strcmp(argv[1], "--lists") == 0) {
        print_lists = true;
    } else if (argc != 3) {
        printf("Usage: copperline-recognise-tests <fixtures/recognition> <layout profile>\n");
        return 2;
    } else {
        check(read_golden(argv[1]), "circuits", "no lists of the obligations");
    }
    for (unsigned i = 0U; i < recognise_circuit_count; ++i) {
        check_case(&recognise_circuits[i]);
    }
    for (unsigned i = 0U; i < recognise_decoy_count; ++i) {
        check_case(&recognise_decoys[i]);
    }
    if (print_lists) {
        return failures == 0 ? 0 : 1;
    }
    test_removed();
    test_memory();
    test_moved();
    test_two_grounds();
    test_flipped();
    test_growth();
    test_same_facts();
    test_full();
    test_shared();
    test_other_value();
    test_incomplete();
    test_facts();
    test_sentences();
    test_diode_names();
    test_high_names();
    test_driver_sources();
    test_module_names();
    test_voltage_names();
    test_changed_pads();
    test_crowded();
    test_sense_pins();
    test_crowded_net();
    test_crowded_part();
    test_objects();
    test_not_fitted();
    test_identity();
    test_copper_identity(argv[1]);
    test_round();
    test_empty();
    test_report();
    test_long_names();
    test_limits();
    test_pins();
    test_channels();
    test_nets();
    test_polarity();
    test_lanes();
    test_values();
    check_board(argv[1], "look-alikes");
    check_board(argv[1], "common-circuits");
    check_o1();
    check_sources(argv[2]);
    printf("%u circuits, %u decoys, %d failures\n", recognise_circuit_count, recognise_decoy_count,
           failures);
    return failures == 0 ? 0 : 1;
}
