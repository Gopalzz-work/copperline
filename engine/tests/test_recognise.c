/* Unit tests for the recognition of circuits. They need no board file.
 * Usage: copperline-recognise-tests */
#include <stdio.h>
#include <string.h>
#include "recognise_board.h"
#include "recognise_cases.h"
#include "../src/recognise.h"
#include "../src/recognise_name.h"

enum {
    LIST_CAP = 4096,
    RUNS = 10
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
        check(match->possible == (match->missing[0] != '\0'), label, "the missing evidence is wrong");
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

/* The same board gives the same result, and a second run adds nothing. */
static void check_repeat(const char *label, const char *source)
{
    size_t count = set.count;
    for (size_t i = 0U; i < (size_t)RUNS; ++i) {
        cp_obl_init(&second_set);
        check(cp_recognise(&again, &board.index, &second_set, &error), label, "a run failed");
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
    check(cp_recognise(&again, &board.index, &set, &error) && again.added == 0U
              && set.count == count, label, "a second run added obligations");
    check(cp_recognise(&again, &board.index, NULL, &error)
              && again.match_count == result.match_count && again.number_count == 0U,
          label, "a run without a set is different");
    (void)source;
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
    check_repeat(item->name, item->board);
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
         "converter L1;sense_resistor R3;decoupling U2;"},
        {"half bridge with a gate driver and a shunt", "U2",
         "converter L1;gate_driver U1;gate_driver U1;?sense_resistor R3;decoupling U1;"},
        {"crystal with load capacitors", "U1", "?crystal Y1;"},
        {"USB pair with series resistors and protection", "U1",
         "?pair USB_DP;protection U2;"},
        {"USB pair with series resistors and protection", "J1",
         "?pair MCU_DP;?protection U2;decoupling U1;"},
        {"CAN pair with a choke", "J1", "?pair CAN_H_IC;protection L1;decoupling U1;"},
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
    check_repeat("memory", source);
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
        {"CLKREQ#", "1", CP_RC_PIN_CLOCK, false},
        {"VDD_SENSE", "1", CP_RC_PIN_SUPPLY, false}, {"VDDA", "1", CP_RC_PIN_SUPPLY, true},
        {"GND1", "1", CP_RC_PIN_GROUND, true}, {"", "", CP_RC_PIN_GROUND, false}
    };
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        bool has = (cp_rc_name_pin(items[i].name, items[i].number) & items[i].bits) != 0U;
        check(has == items[i].has, "pin name", items[i].name);
    }
}

static void test_nets(void)
{
    static const char *const supplies[] = {"+3V3", "+12V", "-5V", "1.8V", "VCC", "VDD_IO", "VBAT"};
    static const char *const signals[] = {"3V3_EN", "VBUS_DET", "PG_3V3", "VREF", "SDA", "PWM1", ""};
    for (size_t i = 0U; i < sizeof supplies / sizeof supplies[0]; ++i) {
        check(cp_rc_name_supply(supplies[i]) && !cp_rc_name_ground(supplies[i]), "supply", supplies[i]);
    }
    for (size_t i = 0U; i < sizeof signals / sizeof signals[0]; ++i) {
        check(!cp_rc_name_supply(signals[i]) && !cp_rc_name_ground(signals[i]), "signal", signals[i]);
    }
    check(cp_rc_name_ground("GND") && cp_rc_name_ground("AGND") && !cp_rc_name_ground("GND_DET"),
          "ground", "GND");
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
        {"DM3", -1, 3}, {"UDM", -1, 1}, {"DQ64", -1, -1}, {"USB_DM", -1, 0}, {"A5", -1, -1}, {"", -1, -1}
    };
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        check(cp_rc_name_data(items[i].name) == items[i].data
                  && cp_rc_name_lane(items[i].name) == items[i].lane, "lane name", items[i].name);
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
        {"R1206_10K_1%", true, UINT64_C(10000000000)}, {"10 mOhm", true, 10000000U}, {"5mOhm", true, 5000U},
        {"DNP", false, 0U}, {"", false, 0U}, {"R", false, 0U}, {"10uF", false, 0U},
        {"999999999M", false, 0U}, {"1.2.3", false, 0U}
    };
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        uint64_t micro = 0U;
        bool ok = cp_rc_value_ohms(items[i].text, &micro);
        check(ok == items[i].ok && (!ok || micro == items[i].micro), "value", items[i].text);
    }
}

int main(void)
{
    for (unsigned i = 0U; i < recognise_circuit_count; ++i) {
        check_case(&recognise_circuits[i]);
    }
    for (unsigned i = 0U; i < recognise_decoy_count; ++i) {
        check_case(&recognise_decoys[i]);
    }
    test_removed();
    test_memory();
    test_moved();
    test_shared();
    test_other_value();
    test_empty();
    test_report();
    test_long_names();
    test_limits();
    test_pins();
    test_nets();
    test_polarity();
    test_lanes();
    test_values();
    printf("%u circuits, %u decoys, %d failures\n", recognise_circuit_count, recognise_decoy_count,
           failures);
    return failures == 0 ? 0 : 1;
}
