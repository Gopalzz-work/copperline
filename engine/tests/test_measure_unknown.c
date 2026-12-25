#include <math.h>
#include <stdio.h>
#include <string.h>
#include "measure_all.h"
#include "measure_changes.h"

/* Data that the reader does not know is refused.
 *
 * The first test changes the stackup of the board of all rules: an unknown type, a missing type, a row that
 * is not there, and copper without a type. No rule may pass with a value that does not contain the value of
 * the correct stackup. The next tests have texts for a height and a capacitance. */

static CpOblResult before[CP_OBL_RULE_COUNT];

static uint32_t add_rule(CpOblRuleId rule)
{
    const MaExample *example = ma_example(rule);
    return ma_add(example, example->objects, MA_LIMIT_WIDE);
}

/* The range of the answer has the correct value. */
static bool has_value_of(const CpOblMeasurement *now, const CpOblMeasurement *old)
{
    const int64_t error = now->error + old->error;
    return (bool)(now->has_value == old->has_value && now->low - error <= old->low
                  && now->high + error >= old->high);
}

typedef struct {
    const char *name;
    const char *text;
    const char *other;
} Change;

/* These rules need the distance or the material of the layers, and have no limits without it. */
static bool needs_stack(CpOblRuleId rule)
{
    return (bool)(rule == CP_OBL_STACKUP_PLANE_DISTANCE || rule == CP_OBL_IMPEDANCE_SINGLE
                  || rule == CP_OBL_IMPEDANCE_DIFFERENTIAL);
}

static void test_stackup(void)
{
    static const Change changes[] = {
        {"another type", "(type \"core\")", "(type \"FR4\")"},
        {"no type", "(type \"core\") ", ""},
        {"one row with another type", "\"dielectric 1\" (type \"core\")",
         "\"dielectric 1\" (type \"glass\")"},
        {"an empty type", "\"dielectric 2\" (type \"core\")", "\"dielectric 2\" (type \"\")"},
        {"copper with another type", "\"In1.Cu\" (type \"copper\")", "\"In1.Cu\" (type \"metal\")"},
        {"no row", "(layer \"dielectric 1\" (type \"core\") (thickness 0.2000) (material \"FR4\")"
                   " (epsilon_r 4.5) (loss_tangent 0.02))\n", ""},
        {"no thickness", "\"dielectric 1\" (type \"core\") (thickness 0.2000)",
         "\"dielectric 1\" (type \"core\")"}};
    const MaBoard board = {.layers = 4U};
    size_t changed = 0U;
    mt_board();
    ma_board(&board);
    CHECK(mt_open(), "the board of all rules");
    mt_measure_once();
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        before[id] = *mt_judge_only(add_rule((CpOblRuleId)id));
    }
    for (size_t i = 0U; i < sizeof changes / sizeof changes[0]; ++i) {
        ma_board(&board);
        CHECK(mc_replace(changes[i].text, changes[i].other) > 0U, changes[i].name);
        CHECK(mt_open(), changes[i].name);
        for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
            const uint32_t item = add_rule((CpOblRuleId)id);
            const CpOblResult *result = mt_judge_only(item);
            const bool pass = (bool)(result->state == CP_OBL_PASS);
            changed += pass ? 0U : 1U;
            if (pass && (needs_stack((CpOblRuleId)id)
                         || !has_value_of(&result->measured, &before[id].measured))) {
                CHECK(false, cp_obl_rule((CpOblRuleId)id)->name);
                printf("     before: %.6f to %.6f, error %.6f\n",
                       (double)before[id].measured.low / 1e6, (double)before[id].measured.high / 1e6,
                       (double)before[id].measured.error / 1e6);
                ma_print(item, changes[i].name);
            }
        }
    }
    printf("     %zu results do not pass\n", changed);
    CHECK(changed >= 3U * sizeof changes / sizeof changes[0], "the stackup is refused");
}

/* A dielectric of 0.5 mm is between the trace and its plane, and the limit is 0.3 mm. */
static void test_plane_distance(void)
{
    static const char *const types[] = {"(type \"core\")", "(type \"prepreg\")", "(type \"FR4\")", "",
                                        "(type \"core\") (type \"x\")"};
    mt_board();
    for (size_t i = 0U; i < sizeof types / sizeof types[0]; ++i) {
        const MaBoard board = {.layers = 4U};
        char row[128];
        ma_board(&board);
        (void)snprintf(row, sizeof row, "\"dielectric 1\" %s (thickness 0.5000)", types[i]);
        CHECK(mc_replace("\"dielectric 1\" (type \"core\") (thickness 0.2000)", row) == 1U, types[i]);
        CHECK(mt_open(), types[i]);
        const uint32_t item = mt_obligation(CP_OBL_STACKUP_PLANE_DISTANCE, "R:=GND", -1, 300 * UM);
        const CpOblState wanted = i == 0U || i == 1U || i == 4U ? CP_OBL_FAIL : CP_OBL_NOT_CHECKED;
        if (mt_judge_only(item)->state != wanted) {
            CHECK(false, "the type of the dielectric");
            ma_print(item, types[i]);
        }
    }
}

/* The height of a part. Less than 0 is not known. */
static void test_heights(void)
{
    typedef struct {
        const char *text;
        double height;
    } Height;
    static const Height heights[] = {
        {"1.2 mm", 1.2}, {"1.2 mm max", 1.2}, {"1.2 mm +/- 0.3 mm", -1.0}, {"1.2 mm +0.3 mm", -1.0},
        {"1.2 mm \xC2\xB1 0.3 mm", -1.0}, {"1.2 +0.3/-0.1 mm", -1.0}, {"1.2 mm typ", -1.0},
        {"1.2 mm nominal", -1.0}, {"1.2 mm (+0.1)", -1.0}, {"1.2 mm 20%", -1.0}, {"1.2 to 1.5 mm", -1.0},
        {"0.9 mm - 1.3 mm", 1.3}};
    mt_board();
    for (size_t i = 0U; i < sizeof heights / sizeof heights[0]; ++i) {
        const MaBoard board = {.layers = 4U};
        char property[128];
        ma_board(&board);
        (void)snprintf(property, sizeof property, "(property \"Height\" \"%s\"", heights[i].text);
        CHECK(mc_replace("(property \"Height\" \"1.2 mm\"", property) > 10U, heights[i].text);
        CHECK(mt_open(), heights[i].text);
        const uint32_t item = mt_obligation(CP_OBL_MECHANICS_HEIGHT, "S:#area", -1, 1400 * UM);
        const CpOblState wanted = heights[i].height > 0.0 ? CP_OBL_PASS : CP_OBL_NOT_CHECKED;
        if (mt_judge_only(item)->state != wanted) {
            CHECK(false, "a text for a height");
            ma_print(item, heights[i].text);
        }
    }
}

/* C1 has this text, and C3 has 10u. The ratio is 100 with 100n. */
static void test_values(void)
{
    static const char *const known[] = {
        "100n", "100n/50V", "100nF 50V X7R 10%", "0.1uF", "100n 6V3", "100nF 16V 0402", "100n 10% K",
        "100nF, 25V, C0G", "100n \xC2\xB1 10%", "100nF (X5R)"};
    static const char *const unknown[] = {
        "100n//1n", "100n x10", "100n 1u", "100nF + 1uF", "100n 2x", "100n DNP", "100n||10n",
        "100n x 2", "100n and 1u", "100n 10n 50V", "2x100n"};
    const size_t count = sizeof known / sizeof known[0];
    mt_board();
    for (size_t i = 0U; i < count + sizeof unknown / sizeof unknown[0]; ++i) {
        const char *text = i < count ? known[i] : unknown[i - count];
        mt_again();
        mt_two_pads("U1", "Chip", (CpBoardPoint){20 * MM, 20 * MM}, 0, "VDD", "GND");
        mt_two_pads("C1", text, (CpBoardPoint){25 * MM, 20 * MM}, 0, "VDD", "GND");
        mt_two_pads("C3", "10u", (CpBoardPoint){30 * MM, 20 * MM}, 0, "VDD", "GND");
        CHECK(mt_open(), text);
        const uint32_t item = mt_obligation(CP_OBL_DECOUPLING_VALUE_RATIO, "S:C1 S:C3 V:U1.1 R:=GND",
                                            -1, 100 * (int64_t)CP_OBL_SCALE);
        if (mt_judge_only(item)->state != (i < count ? CP_OBL_PASS : CP_OBL_NOT_CHECKED)) {
            CHECK(false, "a text for a capacitance");
            ma_print(item, text);
        }
    }
}

void test_measure_unknown(void)
{
    test_stackup();
    test_plane_distance();
    test_heights();
    test_values();
}
