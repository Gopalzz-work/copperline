#include <stdio.h>
#include <string.h>
#include "../src/text.h"
#include "measure_truth.h"

/* The rules before a rule have no effect on its answer.
 *
 * The measurement keeps the parts of its work that more than one rule needs: the pieces of a net, the planes, the own
 * vias, the meshes and the holes. Such a part must not have what only one rule wanted, for example that it does not look
 * at a zone without a fill. On each board, a new measurement runs only one rule. Then other new measurements run all rules
 * in random orders. Each answer must be equal to the first one, with its note, its places and its fix. */

enum {
#if defined(MT_SANITIZER)
    BOARDS = 3,
    VOLTAGE = 0,
#elif !defined(NDEBUG)
    BOARDS = 6,
    VOLTAGE = 1,
#else
    BOARDS = 12,
    VOLTAGE = 1,
#endif
    ORDERS = 5,
    MORE = 14,
    ALL = CP_OBL_RULE_COUNT + MORE
};

typedef struct {
    CpOblRuleId rule;
    const char *objects;
} More;

/* The examples share few nets, so these ones use the nets of other rules too. */
static const More more[MORE] = {
    {CP_OBL_GENERAL_VIA_COUNT, "S:=GND"},
    {CP_OBL_GENERAL_VIA_COUNT, "S:=VDD"},
    {CP_OBL_GENERAL_VIA_COUNT, "S:=VBUS S:=VOUT S:=SW"},
    {CP_OBL_GENERAL_TRACE_LENGTH, "S:=GND"},
    {CP_OBL_GENERAL_TRACE_LENGTH, "S:=VDD"},
    {CP_OBL_MATCHING_VIA_DIFFERENCE, "S:=GND S:=VDD"},
    {CP_OBL_SWITCHING_NODE_AREA, "S:=GND"},
    {CP_OBL_SWITCHING_NODE_AREA, "S:=VBUS"},
    {CP_OBL_RETURN_PLANE_CROSSINGS, "S:=DP S:=DN R:=GND"},
    {CP_OBL_RETURN_GROUND_VIA_DISTANCE, "S:=DP S:=DN R:=GND"},
    {CP_OBL_DECOUPLING_OWN_GROUND_VIA, "S:C3.2 R:=GND"},
    {CP_OBL_CRITICAL_SPACING, "S:=VDD R:=GND"},
    {CP_OBL_CURRENT_COPPER_WIDTH, "S:=VOUT V:R3.2 V:J2.1"},
    {CP_OBL_IMPEDANCE_SINGLE, "S:=DP R:=GND"}};

static uint32_t numbers[ALL];

static void add_all(void)
{
    for (int i = 0; i < (int)CP_OBL_RULE_COUNT; ++i) {
        numbers[i] = tr_item((CpOblRuleId)i);
    }
    for (size_t i = 0U; i < (size_t)MORE; ++i) {
        numbers[(size_t)CP_OBL_RULE_COUNT + i] = ma_add(ma_example(more[i].rule), more[i].objects, MA_LIMIT_NORMAL);
        CHECK(numbers[(size_t)CP_OBL_RULE_COUNT + i] != 0U, more[i].objects);
    }
}

static uint64_t answer(size_t place)
{
    uint64_t hash = mt_verdict(numbers[place]);
    cp_hash_fnv1a_text(&hash, mt_fix(numbers[place]));
    return hash;
}

/* The same board in a new measurement. */
static bool open_again(void)
{
    const bool good = mt_measure_again();
    ma_flow(numbers[CP_OBL_CURRENT_VOLTAGE_DROP]);
    return good;
}

static void compare_orders(uint32_t number, uint32_t *seed, const uint64_t *alone)
{
    for (int round = 0; round < (int)ORDERS; ++round) {
        size_t order[ALL];
        for (size_t i = 0U; i < (size_t)ALL; ++i) {
            const size_t other = tr_below(seed, (uint32_t)i + 1U);
            order[i] = order[other];
            order[other] = i;
        }
        CHECK(open_again(), "open the board for an order of the rules");
        for (size_t i = 0U; i < (size_t)ALL; ++i) {
            const size_t place = order[i];
            if (alone[place] == 0U || answer(place) == alone[place]) {
                continue;
            }
            const char *name = cp_obl_rule(mt_rule(numbers[place]))->name;
            CHECK(false, name);
            printf("     board %u, order %d: %s number %u of the order: %s\n", (unsigned)number, round, name, (unsigned)i,
                   mt_answer(numbers[place])->note);
        }
    }
}

static void run(uint32_t number)
{
    static uint64_t alone[ALL];
    uint32_t seed = number * 104729U + 77U;
    MaBoard board;
    tr_board(&seed, &board);
    const uint32_t form = number % 6U;
    board.empty_zone = form == 1U || form == 2U || form == 4U ? 1U + tr_below(&seed, 6U) : 0U;
    board.no_fill = (bool)(form == 3U);
    mt_filled((form == 4U) ? MT_FILLED_NOT : MT_FILLED_ALL);
    ma_board(&board);
    if (form == 2U || form == 5U) {
        const CpBoardPoint low = {tr_from(&seed, 3000, 60000) * UM, tr_from(&seed, 3000, 30000) * UM};
        const CpBoardBox box = {low, {low.x + tr_from(&seed, 2000, 15000) * UM, low.y + tr_from(&seed, 2000, 9000) * UM}};
        mt_zone(tr_below(&seed, 2U) == 0U ? "GND" : "VDD", tr_below(&seed, 2U) == 0U ? "F.Cu" : "In2.Cu", box, NULL, NULL, 0U);
    }
    CHECK(mt_open(), "open the board");
    for (size_t i = 0U; i < (size_t)ALL; ++i) {
        /* This rule needs more time than all other rules together. The groups voltage_ test it with a sanitizer. */
        const bool used = (bool)(i != (size_t)CP_OBL_CURRENT_VOLTAGE_DROP || (VOLTAGE != 0 && number % 12U == 1U));
        CHECK(open_again(), "open the board for one rule");
        alone[i] = used ? answer(i) : 0U;
    }
    compare_orders(number, &seed, alone);
}

void test_measure_sequence(void)
{
    mt_board();
    mt_measure_once();
    ma_board(&(MaBoard){.layers = 4U});
    CHECK(mt_open(), "open the first board");
    tr_start();
    add_all();
    for (uint32_t i = 0U; i < (uint32_t)BOARDS; ++i) {
        run(i);
    }
    mt_filled(MT_FILLED_ALL);
}
