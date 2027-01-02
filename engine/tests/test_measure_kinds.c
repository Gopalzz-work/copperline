#include <stdio.h>
#include <string.h>
#include "measure_changes.h"
#include "measure_truth.h"

/* The same copper has the same answer for each kind of a subject.
 *
 * An obligation can name a trace by its net, by a pin, by a via or by a track. It can name a capacitor by the
 * part or by one of its pads. The rule measures the same copper then, so the state and the value must be
 * equal. The boards have copper that the engine cannot know, near the trace and far from the named object. */

enum {
#if defined(MT_SANITIZER)
    BOARDS = 4,
#elif !defined(NDEBUG)
    BOARDS = 12,
#else
    BOARDS = 60,
#endif
    KINDS = 4,
    TEXT = 128,
    REPORTS = 30
};

static unsigned results[CP_OBL_RULE_COUNT][3];
static unsigned reports;

/* ---- The names of the objects ---------------------------------------------------------------------- */

/* A track "t7" or a via "v7" of this net on the open board. */
static bool find_name(const char *net, char letter, char *name, size_t cap)
{
    const CpBoardIndex *index = mt_index();
    const uint32_t wanted = mt_net(net);
    const bool via = (bool)(letter == 'v');
    const uint32_t count = via ? index->counts.vias : index->counts.tracks;
    for (unsigned number = 1U; number <= (unsigned)MA_TRACKS; ++number) {
        char uuid[CP_OBL_UUID_CAP];
        (void)snprintf(name, cap, "%c%u", letter, number);
        mt_uuid(name, strlen(name), uuid);
        for (uint32_t i = 0U; i < count; ++i) {
            const CpBoardText own = via ? index->vias[i].source.uuid : index->tracks[i].source.uuid;
            const uint32_t at = via ? index->vias[i].net : index->tracks[i].net;
            if (at == wanted && cp_board_text_is(index, own, uuid)) {
                return true;
            }
        }
    }
    return false;
}

/* The last pin with this net: "U1.7". */
static bool find_pin(const char *net, char *name, size_t cap)
{
    const CpBoardIndex *index = mt_index();
    const uint32_t wanted = mt_net(net);
    char part[32];
    char pin[16];
    for (uint32_t i = index->counts.pads; i > 0U; --i) {
        const CpBoardPad *pad = &index->pads[i - 1U];
        if (pad->net != wanted || pad->footprint == CP_BOARD_NONE) {
            continue;
        }
        (void)cp_board_text_copy(index, index->footprints[pad->footprint].reference, part, sizeof part);
        (void)cp_board_text_copy(index, pad->number, pin, sizeof pin);
        (void)snprintf(name, cap, "%s.%s", part, pin);
        return true;
    }
    return false;
}

/* The name of the net as another object. Kind 0 is a pin, 1 is a via and 2 is a track. */
static bool other_name(const char *net, unsigned kind, char *out, size_t cap)
{
    char name[48];
    const bool found = kind == 0U ? find_pin(net, name, sizeof name)
                                  : find_name(net, kind == 1U ? 'v' : 't', name, sizeof name);
    (void)snprintf(out, cap, "%s%s", kind == 0U ? "" : kind == 1U ? "@" : "-", name);
    return found;
}

/* Replace each net with the role S. Return false if a net has no such object. */
static bool replace_nets(const char *objects, unsigned kind, char *out, size_t cap)
{
    size_t len = 0U;
    unsigned count = 0U;
    char list[TEXT];
    (void)snprintf(list, sizeof list, "%s", objects);
    out[0] = '\0';
    for (char *next = list; next != NULL && next[0] != '\0';) {
        char *end = strchr(next, ' ');
        char name[64] = "";
        if (end != NULL) {
            *end = '\0';
        }
        const bool net = (bool)(strncmp(next, "S:=", 3U) == 0);
        if (net && !other_name(next + 3, kind, name, sizeof name)) {
            return false;
        }
        const int more = snprintf(out + len, cap - len, "%s%s%s", len > 0U ? " " : "", net ? "S:" : next, name);
        len += more > 0 ? (size_t)more : 0U;
        count += net ? 1U : 0U;
        next = end != NULL ? end + 1 : NULL;
    }
    return (bool)(count > 0U && len < cap);
}

/* Replace the first subject: a pin becomes its part, and a part becomes its first pin. */
static bool replace_part(const char *objects, char *out, size_t cap)
{
    const size_t len = strcspn(objects, " ");
    const char *dot = memchr(objects, '.', len);
    if (dot != NULL) {
        (void)snprintf(out, cap, "%.*s%s", (int)(dot - objects), objects, objects + len);
    } else {
        (void)snprintf(out, cap, "%.*s.1%s", (int)len, objects, objects + len);
    }
    return true;
}

/* The other name of the same copper for this rule. */
static bool other_objects(CpOblRuleId rule, unsigned kind, char *out, size_t cap)
{
    const char *objects = ma_example(rule)->objects;
    const CpOblFamily family = cp_obl_rule(rule)->family;
    if (family == CP_OBL_FAMILY_CURRENT) {
        return false; /* A named pin is an end of the current, so it is another path. */
    }
    if (kind < 3U) {
        /* The other pads of the oscillator are pads of parts, and its nets have more copper. */
        return (bool)(family != CP_OBL_FAMILY_OSCILLATOR && replace_nets(objects, kind, out, cap));
    }
    const bool one = (bool)(rule == CP_OBL_DECOUPLING_OWN_GROUND_VIA || rule == CP_OBL_DECOUPLING_THIN_CONNECTION
                            || rule == CP_OBL_PROTECTION_GROUND_VIA_DISTANCE
                            || (family == CP_OBL_FAMILY_OSCILLATOR && rule != CP_OBL_OSCILLATOR_CHIP_DISTANCE));
    return (bool)(one && replace_part(objects, out, cap));
}

/* ---- The boards -------------------------------------------------------------------------------------- */

static void add_unknown(uint32_t *seed, unsigned kind)
{
    static const char *const nets[] = {"CLK", "DP", "DN", "FB", "SW", "XI", "CLK", "VDD"};
    const char *net = nets[tr_below(seed, (uint32_t)(sizeof nets / sizeof nets[0]))];
    const CpBoardPoint on = tr_on_net(seed, net);
    const double x = (double)on.x / 1e6 + (double)tr_from(seed, -3000, 3000) / 1000.0;
    const double y = (double)on.y / 1e6 + (double)tr_from(seed, -3000, 3000) / 1000.0;
    if (kind == 0U) {
        mt_add("(footprint \"T:Hole\" (layer \"F.Cu\") (uuid H9) (at %.3f %.3f)\n"
               "(pad \"1\" thru_hole circle (at 0 0) (size 1 1) (drill 0.6) (layers \"*.Cu\" \"*.Mask\")\n"
               " (front_post_machining counterbore (size 2) (depth 0.6)) (net \"GND\") (uuid H9_1)))\n", x, y);
    } else if (kind == 1U) {
        mt_add("(zone (net \"%s\") (layer \"%s\") (uuid open) (hatch edge 0.5) (connect_pads yes (clearance 0.2))"
               " (min_thickness 0.2) (fill yes) (polygon (pts (xy %.3f %.3f) (xy %.3f %.3f) (xy %.3f %.3f))))\n",
               tr_below(seed, 2U) == 0U ? "GND" : net, tr_below(seed, 2U) == 0U ? "F.Cu" : "B.Cu", x, y, x + 2.0,
               y, x, y + 2.0);
    } else if (kind == 2U) {
        mt_add("(gr_text \"H\" (at %.3f %.3f) (layer \"F.Cu\") (uuid text)\n"
               "(effects (font (size 1 1) (thickness 0.15))))\n", x, y);
    } else {
        /* All copper is known. */
    }
}

static void compare(uint32_t number, CpOblRuleId rule, const char *objects, const TrAnswer *one)
{
    const uint32_t item = ma_add(ma_example(rule), objects, MA_LIMIT_NORMAL);
    const TrAnswer two = tr_answer(rule, item);
    results[rule][one->state == CP_OBL_PASS ? 0 : one->state == CP_OBL_FAIL ? 1 : 2]++;
    if (tr_is_equal(one, &two) && one->state == two.state) {
        return;
    }
    CHECK(false, cp_obl_rule(rule)->name);
    reports++;
    if (reports <= (unsigned)REPORTS) {
        printf("     board %u: %s and %s\n", (unsigned)number, ma_example(rule)->objects, objects);
        tr_print("first ", one);
        tr_print("second", &two);
    }
}

static void run(uint32_t number)
{
    uint32_t seed = number * 7919U + 77U;
    MaBoard board;
    tr_board(&seed, &board);
    ma_board(&board);
    if (!mt_open()) {
        CHECK(false, "open a board");
        return;
    }
    ma_board(&board);
    add_unknown(&seed, number % 4U);
    CHECK(mt_open(), "open a board with unknown copper");
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        const CpOblRuleId rule = (CpOblRuleId)id;
        char objects[TEXT];
        bool known = false;
        TrAnswer one;
        for (unsigned kind = 0U; kind < (unsigned)KINDS; ++kind) {
            if (!other_objects(rule, kind, objects, sizeof objects)) {
                continue;
            }
            if (!known) {
                one = tr_answer(rule, tr_item(rule));
                known = true;
            }
            compare(number, rule, objects, &one);
        }
    }
}

void test_measure_kinds(void)
{
    mt_board();
    ma_board(&(MaBoard){.layers = 4U});
    CHECK(mt_open(), "open the first board");
    tr_start();
    for (uint32_t i = 0U; i < (uint32_t)BOARDS; ++i) {
        run(i);
    }
    for (int id = 0; id < (int)CP_OBL_RULE_COUNT; ++id) {
        if (results[id][0] + results[id][1] + results[id][2] > 0U) {
            printf("     %-34s %3u pass, %3u fail, %3u not checked\n", cp_obl_rule((CpOblRuleId)id)->name,
                   results[id][0], results[id][1], results[id][2]);
        }
    }
}
