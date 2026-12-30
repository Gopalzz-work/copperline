#include <stdio.h>
#include <string.h>
#include "measure_truth.h"

/* A board without all its information never decides something that is wrong.
 *
 * Each board has inner layers with zones of the ground and of other nets beside each other, so a layer is a plane of more
 * nets, or of none. Then a part of the information goes away: the fill of some zones or of a complete layer, or
 * the edge of the board. Or the board is newer than the fill of its zones. The complete board is known. For each rule and
 * each limit, a PASS or a FAIL of the board with the missing information must be the result of the complete
 * board. A zone that KiCad filled without copper has the same text as a zone that nobody filled. So the result
 * must also agree with the board on which these zones are not there.
 *
 * test_measure_small_planes.c has the same for many small boards.
 *
 * The seeds are fixed, so a failure is the same on each computer. The checks of the results are true for each seed. The
 * counts at the end only show that the test is not empty: with other seeds, a rule can need more boards. */

enum {
#if defined(MT_SANITIZER)
    BOARDS = 12,
#elif !defined(NDEBUG)
    BOARDS = 24,
#else
    BOARDS = 120,
#endif
    STRIPS = 3,
    POURS = 16,
    LEFT = 700,
    RIGHT = 76500,
    TOP = 700,
    BOTTOM = 79300,
    BETWEEN = 500, /* The space between two zones. */
    CLEAR = 1200,  /* From the edge of a zone to a hole. */
    REPORTS = 30,
    COUNTED = 100 /* With fewer boards, a rule can have no result. */
};

/* What is missing. A board can have more of it. */
enum {
    FILL = 1,     /* The fill of some zones. */
    LAYER = 2,    /* The fill of all zones on a layer. */
    NO_EDGE = 4,
    OPEN_EDGE = 8, /* One side is missing. */
    CUTOUT = 16,   /* Only the line of a cutout is there. */
    BESIDE = 32,   /* The edge is around another area, and most parts are beside it. */
    OLD_FILL = 64, /* The fill is from before the last edits. */
    EDGES = NO_EDGE | OPEN_EDGE | CUTOUT | BESIDE
};

typedef struct {
    MaBoard board;
    MaPour pours[POURS];
    size_t count;
    MaDrill drills[2];
    size_t drill_count;
    uint32_t without; /* One bit for each zone without a fill. */
    unsigned missing;
} Case;

/* The three texts of a board. */
typedef enum { HIDDEN = 0, KNOWN = 1, GONE = 2, FORMS = 3 } Form;

static unsigned results[CP_OBL_RULE_COUNT];
static unsigned open[CP_OBL_RULE_COUNT];
static unsigned reports;

/* ---- The boards ------------------------------------------------------------------------------ */

/* A line from the top to the bottom at this x does not touch a hole. */
static bool is_free(const Case *item, int32_t x)
{
    size_t place = 0U;
    MaDrill drill;
    bool good = true;
    while (good && ma_next_drill(&item->board, &place, &drill)) {
        good = (bool)(x < drill.x - (int32_t)CLEAR || x > drill.x + (int32_t)CLEAR);
    }
    for (size_t i = 0U; i < item->drill_count; ++i) {
        good = (bool)(good && (x < item->drills[i].x - (int32_t)CLEAR || x > item->drills[i].x + (int32_t)CLEAR));
    }
    return good;
}

static int32_t free_line(uint32_t *seed, const Case *item, int32_t low, int32_t high)
{
    int32_t x = (low + high) / 2;
    for (int i = 0; i < 40; ++i) {
        const int32_t next = tr_from(seed, low, high);
        if (is_free(item, next)) {
            return next;
        }
    }
    return x;
}

static void add_pour(Case *item, const MaPour *pour)
{
    if (item->count < (size_t)POURS) {
        item->pours[item->count] = *pour;
        item->count++;
    }
}

/* The zones of one layer from the left to the right. */
static void add_layer(uint32_t *seed, Case *item, const char *layer)
{
    static const char *const nets[] = {"GND", "GND", "VDD", "VBUS", "GND", "VOUT"};
    const uint32_t count = 1U + tr_below(seed, (uint32_t)STRIPS);
    const bool old = (bool)((item->missing & (unsigned)OLD_FILL) != 0U && tr_below(seed, 2U) == 0U);
    int32_t from = LEFT;
    int32_t old_from = LEFT;
    for (uint32_t i = 0U; i < count; ++i) {
        const int32_t low = (int32_t)LEFT + (int32_t)i * 25000 + 4000;
        const bool last = (bool)(i + 1U == count);
        const int32_t to = last ? (int32_t)RIGHT : free_line(seed, item, low, low + 20000);
        const int32_t old_to = last ? (int32_t)RIGHT : free_line(seed, item, low, low + 20000);
        MaPour pour = {nets[tr_below(seed, (uint32_t)(sizeof nets / sizeof nets[0]))], layer, from, TOP, to, BOTTOM,
                       {0, 0}, false};
        pour.old_x[0] = old ? old_from : 0;
        pour.old_x[1] = old ? old_to : 0;
        if (tr_below(seed, 6U) != 0U) {
            add_pour(item, &pour);
        }
        from = to + (int32_t)BETWEEN;
        old_from = old_to + (int32_t)BETWEEN;
    }
}

/* Vias that are new. */
static void add_drills(uint32_t *seed, Case *item)
{
    static const char *const nets[] = {"VDD", "GND", "VBUS"};
    static const CpBoardPoint places[] = {{25000, 52000}, {47000, 40000}, {13000, 57000}, {70000, 60000}, {30500, 36000}};
    const uint32_t count = tr_below(seed, 3U);
    const uint32_t first = tr_below(seed, 5U);
    for (uint32_t i = 0U; i < count; ++i) {
        const CpBoardPoint at = places[(first + i) % 5U];
        const MaDrill drill = {nets[tr_below(seed, 3U)], at.x, at.y, 300};
        item->drills[i] = drill;
        item->drill_count++;
    }
}

static unsigned missing_of(uint32_t *seed)
{
    static const unsigned kinds[] = {FILL, FILL, LAYER, LAYER, NO_EDGE, OPEN_EDGE, CUTOUT, BESIDE, OLD_FILL, OLD_FILL,
                                     FILL | OPEN_EDGE, LAYER | CUTOUT};
    return kinds[tr_below(seed, (uint32_t)(sizeof kinds / sizeof kinds[0]))];
}

static void choose(uint32_t *seed, Case *item)
{
    static const char *const layers[] = {"In1.Cu", "In2.Cu", "In4.Cu"};
    memset(item, 0, sizeof *item);
    item->missing = missing_of(seed);
    item->board.layers = tr_below(seed, 4U) == 0U ? 8U : 4U;
    item->board.gone_via = tr_below(seed, 3U) == 0U ? 1U + tr_below(seed, (uint32_t)MA_VIAS) : 0U;
    if ((item->missing & (unsigned)OLD_FILL) != 0U) {
        add_drills(seed, item);
    }
    for (uint32_t i = 0U; i < (item->board.layers == 8U ? 3U : 2U); ++i) {
        add_layer(seed, item, layers[i]);
    }
    const char *layer = layers[tr_below(seed, 2U)];
    const uint32_t bits = 1U + tr_below(seed, 0xFFFFU);
    for (size_t i = 0U; i < item->count; ++i) {
        const bool all = (bool)((item->missing & (unsigned)LAYER) != 0U && strcmp(item->pours[i].layer, layer) == 0);
        const bool some = (bool)((item->missing & (unsigned)FILL) != 0U && (bits & (1U << i)) != 0U);
        item->without |= all || some ? 1U << i : 0U;
    }
}

static void line(int x1, int y1, int x2, int y2)
{
    mt_add("(gr_line (start %d %d) (end %d %d) (stroke (width 0.1) (type solid)) (layer \"Edge.Cuts\")"
           " (uuid e%d_%d_%d))\n", x1, y1, x2, y2, x1, y1, x2);
}

static void write_edge(unsigned missing)
{
    if ((missing & (unsigned)OPEN_EDGE) != 0U) {
        line(0, 0, 100, 0);
        line(100, 0, 100, 80);
        line(100, 80, 0, 80);
    } else if ((missing & (unsigned)CUTOUT) != 0U) {
        line(90, 70, 95, 70);
        line(95, 70, 95, 75);
        line(95, 75, 90, 75);
        line(90, 75, 90, 70);
    } else if ((missing & (unsigned)BESIDE) != 0U) {
        line(62, 36, 100, 36);
        line(100, 36, 100, 80);
        line(100, 80, 62, 80);
        line(62, 80, 62, 36);
    } else {
        /* No edge. */
    }
}

/* Write one of the texts of the board, and read all rules. */
static bool open_form(const Case *item, Form form, uint32_t number, TrAnswers *answers)
{
    static const MaPour iso = {"GND_ISO", "In1.Cu", 83500, 700, 99300, 30000, {0, 0}, false};
    MaPour pours[POURS + 1];
    MaBoard board = item->board;
    const unsigned missing = form == HIDDEN ? item->missing : 0U;
    size_t count = 0U;
    for (size_t i = 0U; i < item->count; ++i) {
        const bool without = (bool)((item->without & (1U << i)) != 0U);
        pours[count] = item->pours[i];
        pours[count].no_fill = (bool)(without && form == HIDDEN);
        if ((missing & (unsigned)OLD_FILL) == 0U) {
            pours[count].old_x[0] = 0;
            pours[count].old_x[1] = 0;
        }
        count += without && form == GONE ? 0U : 1U;
    }
    pours[count] = iso;
    count++;
    board.pours = pours;
    board.pour_count = count;
    board.drills = item->drills;
    board.drill_count = (missing & (unsigned)OLD_FILL) != 0U ? 0U : item->drill_count;
    board.no_edge = (bool)((missing & (unsigned)EDGES) != 0U);
    ma_board(&board);
    for (size_t i = 0U; i < item->drill_count; ++i) {
        const CpBoardPoint at = {item->drills[i].x * UM, item->drills[i].y * UM};
        mt_via(i == 0U ? "new1" : "new2", at, item->drills[i].net);
    }
    if (board.no_edge) {
        write_edge(missing);
    }
    mt_filled(((missing & (unsigned)OLD_FILL) != 0U) ? MT_FILLED_NOT : MT_FILLED_ALL);
    return tr_open(answers, number);
}

/* ---- The comparison ----------------------------------------------------------------------------- */

static void report(uint32_t number, const Case *item, CpOblRuleId rule, const TrAnswer *hidden, const TrAnswer *known)
{
    CHECK(false, cp_obl_rule(rule)->name);
    reports++;
    if (reports > (unsigned)REPORTS) {
        return;
    }
    printf("     board %u, missing %u\n", (unsigned)number, item->missing);
    for (size_t i = 0U; i < item->count; ++i) {
        const MaPour *pour = &item->pours[i];
        printf("       %s %s from %d to %d, before %d to %d%s\n", pour->net, pour->layer, (int)pour->min_x,
               (int)pour->max_x, (int)pour->old_x[0], (int)pour->old_x[1],
               (item->without & (1U << i)) != 0U ? ", without its fill" : "");
    }
    tr_print("missing ", hidden);
    tr_print("complete", known);
}

static void run(uint32_t number)
{
    static TrAnswers answers[FORMS];
    uint32_t seed = number * 7919U + 211U;
    Case item;
    choose(&seed, &item);
    const int forms = item.without != 0U ? (int)FORMS : (int)GONE;
    bool good = true;
    for (int form = 0; good && form < forms; ++form) {
        good = open_form(&item, (Form)form, number, &answers[form]);
    }
    for (int id = 0; good && id < (int)CP_OBL_RULE_COUNT; ++id) {
        const TrAnswer *hidden = &answers[HIDDEN].rules[id];
        bool same = true;
        for (int form = (int)KNOWN; same && form < forms; ++form) {
            const TrAnswer *known = &answers[form].rules[id];
            same = (bool)(!tr_differs(hidden, known) && !tr_passes_alone(hidden, known));
            if (!same) {
                report(number, &item, (CpOblRuleId)id, hidden, known);
            }
        }
        results[id] += tr_decides(hidden) ? 1U : 0U;
        open[id] += tr_decides(hidden) ? 0U : 1U;
    }
}

/* These rules use a plane layer, the edge of the board or the ground copper. On some of the boards, the missing
 * information has no effect on them. */
static const CpOblRuleId users[] = {
    CP_OBL_DECOUPLING_OWN_GROUND_VIA, CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, CP_OBL_PROTECTION_TRACE_WIDTH,
    CP_OBL_RETURN_GROUND_SPLITS, CP_OBL_RETURN_GROUND_VIA_DISTANCE, CP_OBL_RETURN_MISSING_GROUND_VIA,
    CP_OBL_RETURN_PLANE_CROSSINGS, CP_OBL_IMPEDANCE_SINGLE, CP_OBL_STACKUP_PLANE_DISTANCE, CP_OBL_STACKUP_ASYMMETRY,
    CP_OBL_SWITCHING_FEEDBACK_DISTANCE, CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE, CP_OBL_OSCILLATOR_GROUND_GAPS,
    CP_OBL_OSCILLATOR_SIGNALS_BENEATH, CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE, CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE,
    CP_OBL_ISOLATION_CREEPAGE};

void test_measure_planes(void)
{
    mt_board();
    ma_board(&(MaBoard){.layers = 4U});
    CHECK(mt_open(), "open the first board");
    tr_start();
    for (uint32_t i = 0U; i < (uint32_t)BOARDS; ++i) {
        run(i);
    }
    mt_filled(MT_FILLED_ALL);
    for (size_t i = 0U; i < sizeof users / sizeof users[0]; ++i) {
        const CpOblRuleId id = users[i];
        printf("     %-34s %3u results, %3u without one\n", cp_obl_rule(id)->name, results[id], open[id]);
        CHECK((unsigned)BOARDS < (unsigned)COUNTED || (results[id] > 0U && open[id] > 0U), cp_obl_rule(id)->name);
    }
}
