#include <math.h>
#include <stdio.h>
#include <string.h>
#include "measure_changes.h"
#include "measure_truth.h"

/* Unknown copper never decides a result.
 *
 * A board has copper that the engine cannot know: a zone without a fill, a hatched shape, a text, or a
 * counterbore. Other boards have a copper with a known shape in its place: nothing, a small fill, a large
 * fill, or a via without copper on this side. Each of them can be the real board. So the result of the
 * board with the unknown copper must agree with the result of each of them for each limit, or it is NOT
 * CHECKED. The places are at the worst place of one rule after the other.
 *
 * A board that is not finished has the same condition: a track or the edge is missing, and the complete board
 * is known. The same board with its objects in another order must have equal results. */

enum {
    /* The boards for each rule, and the most boards until one has an effect on the value of the rule. */
#if defined(MT_SANITIZER)
    LEAST = 1,
    MOST = 1,
    MISSING = 0,
#elif !defined(NDEBUG)
    LEAST = 1,
    MOST = 1,
    MISSING = 1,
#else
    LEAST = 2,
    MOST = 40,
    MISSING = 3, /* Unfinished boards for each rule. */
#endif
    PARTS = 9, /* The rules are in so many groups, one for each start of the program. */
    FORMS = 5,
    REPORTS = 30
};

typedef enum {
    POUR = 0,  /* One zone more. */
    GONE = 1,  /* A zone of the board. */
    HATCH = 2, /* A shape with a net. */
    MARK = 3,  /* A text. */
    CUT = 4,   /* A counterbore at a via. */
    KINDS = 5,
    BREAK = 5, /* A net that is not completely routed: one track is not there. */
    EDGE = 6   /* The board has no edge. */
} Kind;

typedef struct {
    Kind kind;
    MaBoard board;
    const char *net;
    const char *layer;
    CpBoardLayer number;
    CpBoardBox box;
    unsigned via;
    CpBoardPoint added; /* The place of a new via, or 0, 0. */
    CpBoardPoint gone[2]; /* This track is not there, and the unknown copper can be in its place. */
    unsigned zone;
    int count;            /* The forms. Form 0 is the unknown one, and form 1 has nothing. */
    CpBoardBox fills[FORMS];
    int32_t cut[FORMS]; /* The radius without copper, in micrometres. */
} Case;

static const char *const names[] = {"a zone without a fill", "a zone of the board without a fill",
                                    "a hatched shape", "a text", "a counterbore",
                                    "a missing track", "no edge"};
static TrCounts counts;
static unsigned reports;

static const char *layer_name(uint32_t layer, uint32_t count)
{
    static char name[24];
    if (layer == 0U || layer + 1U == count) {
        return layer == 0U ? "F.Cu" : "B.Cu";
    }
    (void)snprintf(name, sizeof name, "In%u.Cu", (unsigned)layer);
    return name;
}

/* ---- The text of a form ------------------------------------------------------------------------------ */

static void write_box(CpBoardBox box)
{
    mt_add("(pts (xy %.3f %.3f) (xy %.3f %.3f) (xy %.3f %.3f) (xy %.3f %.3f))", box.min.x / 1e6,
           box.min.y / 1e6, box.max.x / 1e6, box.min.y / 1e6, box.max.x / 1e6, box.max.y / 1e6,
           box.min.x / 1e6, box.max.y / 1e6);
}

static void write_pour(const Case *item, int form)
{
    mt_add("(zone (net \"%s\") (layer \"%s\") (uuid pour) (hatch edge 0.5)\n"
           "(connect_pads yes (clearance 0.2)) (min_thickness 0.1) (fill yes)\n(polygon ", item->net,
           item->layer);
    write_box(item->box);
    mt_add(")");
    if (form > 0) {
        mt_add("\n(filled_polygon (layer \"%s\") ", item->layer);
        write_box(item->fills[form]);
        mt_add(")");
    }
    mt_add(")\n");
}

static void write_shape(const Case *item, int form)
{
    const CpBoardBox box = form == 0 ? item->box : item->fills[form];
    mt_add("(gr_rect (start %.3f %.3f) (end %.3f %.3f) (stroke (width 0) (type solid)) (fill %s)"
           " (layer \"%s\")", box.min.x / 1e6, box.min.y / 1e6, box.max.x / 1e6, box.max.y / 1e6,
           form == 0 ? "hatch" : "yes", item->layer);
    if (item->net[0] != '\0') {
        mt_add(" (net \"%s\")", item->net);
    }
    mt_add(" (uuid shape))\n");
}

static void write_mark(const Case *item)
{
    mt_add("(gr_text \"HHHHHHHH\" (at %.3f %.3f) (layer \"%s\") (uuid mark)\n"
           "(effects (font (size 1 1) (thickness 0.15))))\n",
           (item->box.min.x / 1e6 + item->box.max.x / 1e6) / 2.0,
           (item->box.min.y / 1e6 + item->box.max.y / 1e6) / 2.0, item->layer);
}

/* The text of the via, and the ends of the tracks at it, without the copper of the counterbore. */
static void write_cut(const Case *item, int form)
{
    char name[16] = "vnew";
    if (item->added.x == 0) {
        (void)snprintf(name, sizeof name, "v%u", item->via);
    }
    CHECK(mc_bored_via(name, item->number != 0U, item->cut[form]), "the board has this via");
}

static void write_form(const Case *item, int form)
{
    MaBoard board = item->board;
    if (item->kind == GONE) {
        board.empty_zone = form == 0 ? item->zone : 0U;
        board.gone_zone = form == 1 ? item->zone : 0U;
    }
    board.no_edge = (bool)(item->kind == EDGE && form == 0);
    if (item->added.x != 0) {
        board.opening = item->added;
    }
    ma_board(&board);
    if (item->gone[0].x != 0 && (item->kind != BREAK || form == 0)) {
        CHECK(mc_drop_track(item->gone[0], item->gone[1]), "the board has this track");
    }
    if (item->added.x != 0) {
        mt_via("vnew", item->added, item->net);
    }
    if (item->kind == CUT) {
        if (form != 1) {
            write_cut(item, form);
        }
    } else if ((item->kind == POUR || item->kind == HATCH || item->kind == MARK) && form != 1) {
        if (item->kind == POUR) {
            write_pour(item, form);
        } else if (item->kind == MARK && form == 0) {
            write_mark(item);
        } else {
            write_shape(item, form);
        }
    }
}

/* ---- The cases ------------------------------------------------------------------------------------------ */

/* The number of the via of the board that is nearest to this place. */
static unsigned nearest_via(const Case *item, CpBoardPoint at)
{
    size_t place = 0U;
    size_t found = 0U;
    double least = 1e12;
    MaDrill drill;
    while (ma_next_drill(&item->board, &place, &drill) && place <= (size_t)MA_VIAS) {
        const double distance = hypot((double)drill.x * 1e3 - at.x, (double)drill.y * 1e3 - at.y);
        found = distance < least ? place : found;
        least = fmin(least, distance);
    }
    return (unsigned)found;
}

/* A random place has seldom an effect on some rules. So each second board of them has the copper here. half is
 * half of the size of the box in micrometres. With 0, the box is around the nearest track, and this track is
 * gone. */
typedef struct {
    CpOblRuleId rule;
    Kind kind;
    const char *net;
    CpBoardPoint at;
    int32_t half;
} Hint;

static const Hint hints[] = {
    {CP_OBL_SENSE_PARTS_BETWEEN, POUR, "GND", {47400 * UM, 20730 * UM}, 300},
    {CP_OBL_SENSE_OFF_PAD_STARTS, POUR, "OUT", {57600 * UM, 22 * MM}, 1000},
    {CP_OBL_SENSE_UNPAIRED_LENGTH, CUT, "VOUT", {55 * MM, 20200 * UM}, 1},
    {CP_OBL_ISOLATION_BRIDGES, POUR, "CM1", {80 * MM, 20 * MM}, 2500},
    {CP_OBL_MATCHING_PAIR_SKEW, CUT, "DP", {16 * MM, 18 * MM}, 1},
    {CP_OBL_MATCHING_GROUP_SPREAD, CUT, "DN", {16500 * UM, 18 * MM}, 1},
    {CP_OBL_SWITCHING_LOOP_LENGTH, POUR, "GND", {40 * MM, 22500 * UM}, 0},
    {CP_OBL_SWITCHING_LOOP_LAYERS, POUR, "GND", {40 * MM, 22500 * UM}, 0},
    {CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE, POUR, "XO", {5500 * UM, 11600 * UM}, 300},
    {CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE, POUR, "XI", {2200 * UM, 8 * MM}, 400},
    {CP_OBL_DECOUPLING_THIN_CONNECTION, POUR, "VDD", {6500 * UM, 7300 * UM}, 0},
    {CP_OBL_MATCHING_VIA_DIFFERENCE, CUT, "DP", {16 * MM, 18 * MM}, 1},
    {CP_OBL_DECOUPLING_OWN_GROUND_VIA, POUR, "GND", {8700 * UM, 6500 * UM}, 0},
    {CP_OBL_CRITICAL_GUARD_RING_GAPS, POUR, "GND", {20 * MM, 48 * MM}, 0},
    {CP_OBL_RETURN_PLANE_CROSSINGS, GONE, "GND", {20 * MM, 9 * MM}, 1},
    {CP_OBL_RETURN_GROUND_SPLITS, GONE, "GND", {20 * MM, 9 * MM}, 1},
    {CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE, GONE, "GND", {4 * MM, 10 * MM}, 1},
    {CP_OBL_OSCILLATOR_SIGNALS_BENEATH, POUR, "EN", {3500 * UM, 10 * MM}, 150},
    {CP_OBL_CURRENT_DENSITY, POUR, "VBUS", {25 * MM, 24 * MM}, 0}};

static const Hint *hint_of(uint32_t *seed, CpOblRuleId rule)
{
    for (size_t i = 0U; i < sizeof hints / sizeof hints[0]; ++i) {
        if (hints[i].rule == rule && tr_below(seed, 2U) == 0U) {
            return &hints[i];
        }
    }
    return NULL;
}

/* The track of this net that is nearest to the place, or a random one. */
static const CpBoardSegment *track_of(uint32_t *seed, uint32_t net, CpBoardPoint at, bool nearest)
{
    const CpBoardIndex *index = mt_index();
    const CpBoardSegment *found = NULL;
    const uint32_t first = tr_below(seed, index->counts.tracks);
    const bool any = (bool)(!nearest && tr_below(seed, 3U) == 0U);
    double least = HUGE_VAL;
    for (uint32_t i = 0U; i < index->counts.tracks; ++i) {
        const CpBoardSegment *track = &index->tracks[(first + i) % index->counts.tracks];
        const double x = ((double)track->start.x + (double)track->end.x) / 2.0 - (double)at.x;
        const double y = ((double)track->start.y + (double)track->end.y) / 2.0 - (double)at.y;
        const double distance = any ? (double)i : hypot(x, y);
        if (track->net == net && !track->arc && distance < least) {
            found = track;
            least = distance;
        }
    }
    return found;
}

/* The copper of the rule can become wider only if the box covers all of a track. This track can also be
 * gone. */
static CpBoardBox track_box(uint32_t *seed, Case *item, CpBoardPoint at, bool gone)
{
    const CpBoardSegment *track = track_of(seed, mt_net(item->net), at, gone);
    if (track == NULL) {
        return (CpBoardBox){at, {at.x + 200 * UM, at.y + 200 * UM}};
    }
    if (gone || tr_below(seed, 2U) == 0U) {
        item->gone[0] = track->start;
        item->gone[1] = track->end;
    }
    item->number = track->layer;
    const int32_t more = tr_from(seed, 50, 400) * UM;
    const CpBoardBox wide = {{track->box.min.x - more, track->box.min.y - more},
                             {track->box.max.x + more, track->box.max.y + more}};
    return wide;
}

static void choose_box(Case *item, uint32_t *seed, CpBoardPoint at, const Hint *hint)
{
    /* A text has 8 letters of 1 mm, and it has space for all of them. */
    const bool text = (bool)(item->kind == MARK);
    const int32_t half = hint != NULL ? hint->half : tr_from(seed, 300, 3000);
    const int32_t x = text ? 3600 : half;
    const int32_t y = text ? 500 : hint != NULL ? half : tr_from(seed, 300, 3000);
    CpBoardBox box = {{at.x - x * UM, at.y - y * UM}, {at.x + x * UM, at.y + y * UM}};
    const bool gone = (bool)(hint != NULL && half == 0);
    if (gone || (hint == NULL && item->net[0] != '\0' && tr_below(seed, 2U) == 0U)) {
        box = track_box(seed, item, at, gone);
    }
    item->box = box;
    item->count = 2;
    if (item->net[0] != '\0' && tr_is_free(item->net, item->number, box)) {
        item->fills[item->count] = box;
        item->count++;
    }
    for (int i = 0; i < 2; ++i) {
        if (tr_free(seed, item->net, item->number, box, &item->fills[item->count])) {
            item->count++;
        }
    }
}

/* A new via on a trace, with space for it on both sides of the board. */
static void choose_via(Case *item, uint32_t *seed)
{
    static const char *const planes[] = {"GND", "VDD", "GND_ISO"};
    for (size_t i = 0U; i < sizeof planes / sizeof planes[0]; ++i) {
        if (strcmp(item->net, planes[i]) == 0) {
            return;
        }
    }
    for (int i = 0; i < 20 && item->added.x == 0; ++i) {
        const CpBoardPoint at = tr_on_net(seed, item->net);
        const CpBoardBox box = {{at.x - 300 * UM, at.y - 300 * UM}, {at.x + 300 * UM, at.y + 300 * UM}};
        if (tr_is_free(item->net, 0U, box)
            && tr_is_free(item->net, (CpBoardLayer)(item->board.layers - 1U), box)) {
            item->added = at;
        }
    }
}

/* A board of this kind, or of a random one with KINDS. */
static void choose(Case *item, uint32_t number, uint32_t *seed, Kind kind)
{
    const CpOblRuleId rule = (CpOblRuleId)(number % (uint32_t)CP_OBL_RULE_COUNT);
    const uint32_t layers = item->board.layers;
    static char net[32];
    const Hint *hint = hint_of(seed, rule);
    hint = hint != NULL && kind != KINDS && hint->kind != kind ? NULL : hint;
    (void)snprintf(net, sizeof net, "%s", hint != NULL ? hint->net : tr_net(seed, rule));
    const CpBoardPoint near = tr_below(seed, 2U) == 0U ? tr_place(seed, rule) : tr_on_net(seed, net);
    const CpBoardPoint at = hint != NULL ? hint->at : near;
    const Kind own = hint != NULL ? hint->kind : (Kind)tr_below(seed, (uint32_t)KINDS);
    item->kind = hint == NULL && kind != KINDS ? kind : own;
    item->net = net;
    /* Most of the copper is on the top. */
    item->number = (CpBoardLayer)(hint != NULL || tr_below(seed, 2U) == 0U ? 0U : tr_below(seed, layers));
    item->count = 1;
    if (item->kind == GONE) {
        item->zone = hint != NULL ? 1U : 1U + tr_below(seed, layers == 2U ? 2U : 4U);
        item->count = 3;
    } else if (item->kind == CUT) {
        item->number = (CpBoardLayer)(tr_below(seed, 2U) == 0U ? 0U : layers - 1U);
        item->via = nearest_via(item, at);
        item->count = layers != 4U || item->via == 0U ? 1 : 4;
        item->cut[2] = 300;
        item->cut[3] = 450;
        if (item->count > 1 && (hint != NULL || tr_below(seed, 3U) != 0U)) {
            choose_via(item, seed);
        }
    } else {
        item->net = item->kind == MARK ? "" : item->net;
        choose_box(item, seed, at, hint);
    }
    item->layer = layer_name((uint32_t)item->number, layers);
}

static void report(uint32_t number, const Case *item, CpOblRuleId rule, const TrAnswer *one,
                   const TrAnswer *two)
{
    CHECK(false, cp_obl_rule(rule)->name);
    reports++;
    if (reports <= (unsigned)REPORTS) {
        printf("     board %u with %s of \"%s\" on %s, from %.3f %.3f to %.3f %.3f, zone %u, via %u\n",
               (unsigned)number, names[item->kind], item->net, item->layer, item->box.min.x / 1e6,
               item->box.min.y / 1e6, item->box.max.x / 1e6, item->box.max.y / 1e6, item->zone, item->via);
        tr_print("unknown copper", one);
        tr_print("known copper", two);
    }
}

/* The definition does not count a text as copper without a connection. */
static bool is_left_out(const Case *item, CpOblRuleId rule)
{
    return (bool)(item->kind == MARK && rule == CP_OBL_RETURN_UNCONNECTED_COPPER);
}

/* ---- Definite results --------------------------------------------------------------------------------- */

/* How many results are definite for each kind of unknown copper. A test that accepts each NOT CHECKED cannot find
 * a check that is too careful.
 *
 * The seeds are fixed, so a failure is the same on each computer. The comparison of the results is true for each seed. But the
 * checks of the counts are only true for the seeds here: they show that the test is not empty, or that a check is not too
 * careful, and with other seeds a rule can need more boards. If a change of the boards makes a count zero, use more boards or
 * another seed. This is no fault of the engine. */
typedef struct {
    unsigned passes; /* A pass is possible. */
    unsigned fails;  /* The unknown copper has an effect, so no pass is possible, but a fail is. */
} Definite;

static Definite definite[KINDS][CP_OBL_RULE_COUNT];

/* These rules have no pass with the information of today. */
static bool never_passes(CpOblRuleId rule)
{
    return (bool)(rule == CP_OBL_GENERAL_PERSON_CHECK || rule == CP_OBL_CURRENT_VOLTAGE_DROP
                  || rule == CP_OBL_CURRENT_TEMPERATURE || rule == CP_OBL_HEAT_TEMPERATURE);
}

/* The definition has all copper of the board, so there is no pass with unknown copper. Or the rule follows the
 * ground on the complete board, and each via of this board goes through the ground plane. A text is no such
 * copper. */
static bool may_not_pass(CpOblRuleId rule, Kind kind)
{
    static const CpOblRuleId ground[] = {
        CP_OBL_RETURN_MISSING_GROUND_VIA, CP_OBL_RETURN_GROUND_VIA_DISTANCE, CP_OBL_RETURN_GROUND_SPLITS,
        CP_OBL_CRITICAL_GUARD_RING_GAPS, CP_OBL_HEAT_PAD_VIAS, CP_OBL_HEAT_PLANE_CONTACT,
        CP_OBL_HEAT_COPPER_AREA, CP_OBL_PROTECTION_TRACE_WIDTH};
    bool found = (bool)(never_passes(rule) || (rule == CP_OBL_RETURN_UNCONNECTED_COPPER && kind != MARK));
    for (size_t i = 0U; i < sizeof ground / sizeof ground[0]; ++i) {
        found = (bool)(found || (kind == CUT && ground[i] == rule));
    }
    return found;
}

/* The unknown copper can only make the value of these rules worse, or it cannot change it. So a value outside of
 * the limit stays there, and the result is a fail. more is for a zone, a hatched shape and a text: there is
 * more copper than the engine knows. less is for a counterbore. The table comes from the definitions.
 * current.voltage_drop is not here: its calculation needs the shape of all copper of the net. */
typedef struct {
    CpOblRuleId rule;
    bool more;
    bool less;
} Worse;

static const Worse worse[] = {
    /* A distance, with a minimum: more copper is nearer. */
    {CP_OBL_CRITICAL_CLOCK_EDGE_DISTANCE, true, false}, {CP_OBL_CRITICAL_RESET_EDGE_DISTANCE, true, false},
    {CP_OBL_CRITICAL_SPACING, true, false}, {CP_OBL_PAIR_SPACING, true, false},
    {CP_OBL_ISOLATION_CLEARANCE, true, false}, {CP_OBL_ISOLATION_CREEPAGE, true, false},
    {CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE, true, false}, {CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE, true, false},
    /* A distance or a way, with a maximum: less copper is farther away. */
    {CP_OBL_DECOUPLING_PIN_DISTANCE, false, true}, {CP_OBL_OSCILLATOR_CHIP_DISTANCE, false, true},
    {CP_OBL_PROTECTION_CONNECTOR_DISTANCE, false, true},
    /* An area or a number of layers, with a maximum. */
    {CP_OBL_SWITCHING_NODE_AREA, true, false}, {CP_OBL_CRITICAL_LAYERS, true, false},
    {CP_OBL_MATCHING_LAYERS, true, false},
    /* A width, an area or a number of vias, with a minimum. */
    {CP_OBL_CURRENT_COPPER_WIDTH, false, true}, {CP_OBL_PROTECTION_TRACE_WIDTH, false, true},
    {CP_OBL_HEAT_COPPER_AREA, false, true}, {CP_OBL_HEAT_PAD_VIAS, false, true},
    /* The width and the length of the tracks: a zone is no track. */
    {CP_OBL_PAIR_WIDTH, true, false}, {CP_OBL_IMPEDANCE_TRACE_WIDTH, true, false},
    {CP_OBL_MATCHING_GROUP_SPREAD, true, false}, {CP_OBL_MATCHING_PAIR_SKEW, true, false},
    {CP_OBL_GENERAL_TRACE_LENGTH, true, false},
    /* A counterbore removes no via. */
    {CP_OBL_GENERAL_VIA_COUNT, false, true}, {CP_OBL_MATCHING_VIA_DIFFERENCE, false, true},
    {CP_OBL_PAIR_UNPAIRED_VIAS, false, true}};

static Worse worse_of(CpOblRuleId rule)
{
    Worse found = {rule, false, false};
    for (size_t i = 0U; i < sizeof worse / sizeof worse[0]; ++i) {
        found = worse[i].rule == rule ? worse[i] : found;
    }
    return found;
}

static void count_result(const Case *item, const TrAnswer *hidden, const TrAnswer *known, CpOblRuleId rule)
{
    if (item->kind < KINDS) {
        Definite *count = &definite[item->kind][rule];
        const bool pass = tr_can_pass(hidden);
        const bool lost = (bool)(!pass && tr_can_pass(known));
        count->passes += pass ? 1U : 0U;
        count->fails += lost && tr_can_fail(hidden) ? 1U : 0U;
    }
}

/* A result that no board had until now, or NULL. The kind is one that can give it. */
static const char *missing_result(CpOblRuleId rule, Kind *wanted)
{
    const Worse bad = worse_of(rule);
    unsigned more = 0U;
    for (int kind = 0; kind < (int)KINDS; ++kind) {
        const Definite *count = &definite[kind][rule];
        *wanted = (Kind)kind;
        if (count->passes == 0U && !may_not_pass(rule, (Kind)kind)) {
            return names[kind];
        }
        more += kind != (int)CUT ? count->fails : 0U;
    }
    if (bad.more && more == 0U) {
        *wanted = POUR;
        return "a fail with more copper";
    }
    return bad.less && definite[CUT][rule].fails == 0U ? "a fail with less copper" : NULL;
}

/* ---- The comparison -------------------------------------------------------------------------------------- */

static void compare(uint32_t number, const Case *item, const TrAnswers *answers)
{
    /* Without the shape it is another board. */
    const int first = item->kind == HATCH ? 2 : 1;
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        const TrAnswer *hidden = &answers[0].rules[id];
        bool changed = false;
        for (int form = first; !is_left_out(item, (CpOblRuleId)id) && form < item->count; ++form) {
            const TrAnswer *known = &answers[form].rules[id];
            for (int other = first; other < form; ++other) {
                changed = (bool)(changed || !tr_is_equal(known, &answers[other].rules[id]));
            }
            if (tr_differs(hidden, known) || tr_passes_alone(hidden, known)) {
                report(number, item, (CpOblRuleId)id, hidden, known);
                break;
            }
        }
        counts.effects[id] += changed ? 1U : 0U;
        counts.results[id] += tr_decides(hidden) ? 1U : 0U;
        count_result(item, hidden, &answers[first].rules[id], (CpOblRuleId)id);
    }
}

/* The board with the unknown copper has the same results with its objects in another order. */
static void compare_order(uint32_t number, const Case *item, const TrAnswers *answers)
{
    static TrAnswers other;
    write_form(item, 0);
    mt_shuffle(number);
    const bool good = tr_open(&other, number);
    for (int id = 0; good && id < (int)CP_OBL_RULE_COUNT; ++id) {
        const TrAnswer *one = &answers->rules[id];
        const TrAnswer *two = &other.rules[id];
        if (!tr_is_equal(one, two) || one->state != two->state) {
            report(number, item, (CpOblRuleId)id, one, two);
        }
    }
}

/* An unfinished board: a track of the rule or the edge is missing. The board with it is known. */
static void choose_missing(Case *item, uint32_t number, uint32_t *seed)
{
    static char net[32];
    (void)snprintf(net, sizeof net, "%s", tr_net(seed, (CpOblRuleId)(number % (uint32_t)CP_OBL_RULE_COUNT)));
    item->net = net;
    item->layer = "";
    item->count = 2;
    if (item->kind == BREAK) {
        const CpBoardSegment *track = track_of(seed, mt_net(net), tr_on_net(seed, net), false);
        item->count = track != NULL ? 2 : 1;
        item->gone[0] = track != NULL ? track->start : item->gone[0];
        item->gone[1] = track != NULL ? track->end : item->gone[1];
    }
}

static void run(uint32_t number, Kind kind)
{
    static TrAnswers answers[FORMS];
    uint32_t seed = number * 7919U + 17U;
    Case item;
    memset(&item, 0, sizeof item);
    tr_board(&seed, &item.board);
    ma_board(&item.board);
    if (!tr_open(&answers[1], number)) {
        return;
    }
    if (kind <= KINDS) {
        choose(&item, number, &seed, kind);
    } else {
        item.kind = kind;
        choose_missing(&item, number, &seed);
    }
    bool good = (bool)(item.count > 1);
    for (int form = 0; good && form < item.count; ++form) {
        if (form != 1 || item.kind == GONE || item.added.x != 0 || item.gone[0].x != 0) {
            write_form(&item, form);
            good = tr_open(&answers[form], number);
        }
    }
    if (good) {
        compare(number, &item, answers);
        compare_order(number, &item, &answers[0]);
    }
}

/* The unknown copper of these boards has no effect on the value of these rules. */
static bool has_no_effect(CpOblRuleId rule)
{
    static const CpOblRuleId rules[] = {
        /* A person checks it. */
        CP_OBL_GENERAL_PERSON_CHECK,
        /* The value of a part, its body, its marks, its side and its position: no copper. */
        CP_OBL_DECOUPLING_VALUE_RATIO, CP_OBL_DECOUPLING_VALUE_ORDER, CP_OBL_OSCILLATOR_OTHER_SIDE,
        CP_OBL_HEAT_SENSITIVE_DISTANCE, CP_OBL_MECHANICS_HEIGHT, CP_OBL_MECHANICS_LOCK_OFFSET,
        CP_OBL_MECHANICS_COURTYARD_OVERLAPS, CP_OBL_MECHANICS_POLARITY,
        /* A lower limit from the ambient temperature and the size of the board. */
        CP_OBL_HEAT_TEMPERATURE, CP_OBL_CURRENT_TEMPERATURE,
        /* Vias: a counterbore does not remove one, and other copper is no via. */
        CP_OBL_PAIR_UNPAIRED_VIAS,
        /* Pads: only a counterbore in the hole of such a pad changes them, and these pads have no hole.
         * See test_measure_shapes.c and test_measure_known.c. */
        CP_OBL_DECOUPLING_PIN_DISTANCE, CP_OBL_OSCILLATOR_CHIP_DISTANCE, CP_OBL_GENERAL_DISTANCE,
        CP_OBL_MECHANICS_TEST_ACCESS};
    for (size_t i = 0U; i < sizeof rules / sizeof rules[0]; ++i) {
        if (rules[i] == rule) {
            return true;
        }
    }
    return false;
}

/* The boards for one rule, until each kind of result was there. After the first ones, each board has the kind that is
 * still missing. Return the number of the boards. */
static uint32_t run_rule(CpOblRuleId rule)
{
    uint32_t i = 0U;
    Kind wanted = KINDS;
    bool more = true;
    for (; i < (uint32_t)LEAST || (i < (uint32_t)MOST && more); ++i) {
        run(i * (uint32_t)CP_OBL_RULE_COUNT + (uint32_t)rule, i < (uint32_t)LEAST ? KINDS : wanted);
        const bool missing = (bool)(missing_result(rule, &wanted) != NULL);
        wanted = missing ? wanted : KINDS;
        more = (bool)(missing || (counts.effects[rule] == 0U && !has_no_effect(rule)));
    }
    return i;
}

void test_measure_hide(unsigned part)
{
    mt_board();
    ma_board(&(MaBoard){.layers = 4U});
    CHECK(mt_open(), "open the first board");
    tr_start();
    for (uint32_t id = part; id < (uint32_t)CP_OBL_RULE_COUNT; id += (uint32_t)PARTS * (uint32_t)MT_EACH) {
        const uint32_t i = run_rule((CpOblRuleId)id);
        for (uint32_t k = 0U; k < (uint32_t)MISSING; ++k) {
            run((100U + k) * (uint32_t)CP_OBL_RULE_COUNT + id, k == 0U ? EDGE : BREAK);
        }
        printf("     %-34s %3u effects, %3u results, %3u boards\n", cp_obl_rule((CpOblRuleId)id)->name,
               counts.effects[id], counts.results[id], (unsigned)i);
#if defined(NDEBUG) && !defined(MT_SANITIZER)
        /* A Debug build is slower and has fewer boards, so only the Release build searches for an effect. */
        CHECK(counts.effects[id] > 0U || has_no_effect((CpOblRuleId)id),
              "a change has an effect on the value of each rule");
        Kind kind = KINDS;
        const char *missing = missing_result((CpOblRuleId)id, &kind);
        CHECK(missing == NULL, missing);
#endif
    }
}
