#include "measure_kicad_draw.h"
#include "measure_testing.h"
#include <stdio.h>
#include <string.h>

/* A board that KiCad fills, and the results without the fill of one zone after the other.
 *
 * The board has the places at which a demonstration board of KiCad gave a wrong PASS: a supply area in the ground plane, with
 * its via, beneath a trace, at a layer change and beneath a crystal. The areas have sizes from 1.6 mm to 9 mm. The program
 * writes the zones without a fill, and KiCad fills them. Then each result without a fill must be the one of the filled board,
 * or the check is not checked. */

enum {
    AREAS = 6,
    CHECKS = 3 * AREAS + 2,
    CAP = 4194304
};

static void open_zone(const char *net, const char *layer, CpBoardBox box, int priority)
{
    mt_add("(zone (net \"%s\") (layer \"%s\") (uuid zone%u) (hatch edge 0.5)%s\n"
           "(connect_pads yes (clearance 0.2)) (min_thickness 0.1) (fill yes (thermal_gap 0.3)"
           " (thermal_bridge_width 0.3))\n"
           "(polygon (pts (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f) (xy %.6f %.6f))))\n",
           net, layer, mk_name(), priority > 0 ? " (priority 1)" : "", mk_mm(box.min.x), mk_mm(box.min.y), mk_mm(box.max.x),
           mk_mm(box.min.y), mk_mm(box.max.x), mk_mm(box.max.y), mk_mm(box.min.x), mk_mm(box.max.y));
}

static void pin(CpBoardPoint place, const char *net, char side)
{
    const unsigned name = mk_name();
    mt_add("(footprint \"T:P\" (layer \"%c.Cu\") (uuid TP%u) (at %.6f %.6f)\n"
           "(property \"Reference\" \"TP%u\" (at 0 0) (layer \"F.Fab\"))\n"
           "(pad \"1\" smd rect (at 0 0) (size 0.8 0.8) (layers \"%c.Cu\" \"%c.Mask\") (net \"%s\") (uuid p%u)))\n", side,
           name, mk_mm(place.x), mk_mm(place.y), name, side, side, net, name);
}

/* The supply area with its via in the middle. */
static void supply_area(CpBoardPoint middle, int32_t size)
{
    const CpBoardBox box = {{middle.x - size / 2, middle.y - size / 2}, {middle.x + size / 2, middle.y + size / 2}};
    mk_via(middle, "VDD", 600 * UM);
    open_zone("VDD", "In1.Cu", box, 1);
}

void mk_make_fills(void)
{
    static const int32_t sizes[AREAS] = {1600 * UM, 2000 * UM, 2400 * UM, 3000 * UM, 5000 * UM, 9000 * UM};
    const CpBoardBox full = {{MM, MM}, {99 * MM, 79 * MM}};
    const CpBoardPoint crystal = {80 * MM, 74 * MM};
    mt_board();
    for (int i = 0; i < (int)AREAS; ++i) {
        char net[16];
        const CpBoardPoint middle = {50 * MM, (8 + 12 * i) * MM};
        const bool change = (bool)(i % 2 == 1);
        const int32_t y = middle.y + (change ? 0 : 500 * UM); /* Beside the via of the area. */
        const CpBoardPoint from = {20 * MM, y};
        const CpBoardPoint turn = {middle.x - 900 * UM, y};
        const CpBoardPoint to = {80 * MM, change ? y + 2 * MM : y};
        (void)snprintf(net, sizeof net, "LINE%d", i);
        pin(from, net, 'F');
        pin(to, net, change ? 'B' : 'F');
        mt_track("F.Cu", from, turn, 200 * UM, net);
        mt_track(change ? "B.Cu" : "F.Cu", turn, to, 200 * UM, net);
        if (change) {
            const CpBoardPoint ground = {middle.x - sizes[i] / 2 - MM, middle.y + 600 * UM};
            mk_via(turn, net, 600 * UM);
            mk_via(ground, "GND", 600 * UM);
        }
        supply_area(middle, sizes[i]);
    }
    mt_two_pads("Y1", "8M", crystal, 0, "XI", "XO");
    supply_area(crystal, 2 * MM);
    open_zone("GND", "In1.Cu", full, 0);
    open_zone("GND", "In2.Cu", full, 0);
}

/* ---- The comparison ----------------------------------------------------------------------- */

static void add_checks(uint32_t items[CHECKS])
{
    for (int i = 0; i < (int)AREAS; ++i) {
        char objects[32];
        (void)snprintf(objects, sizeof objects, "S:=LINE%d R:=GND", i);
        items[3 * i] = mt_obligation(CP_OBL_RETURN_PLANE_CROSSINGS, objects, -1, 0);
        items[3 * i + 1] = mt_obligation(CP_OBL_RETURN_MISSING_GROUND_VIA, objects, -1, 0);
        items[3 * i + 2] = mt_obligation(CP_OBL_RETURN_GROUND_VIA_DISTANCE, objects, -1, 10 * MM);
    }
    items[CHECKS - 2] = mt_obligation(CP_OBL_OSCILLATOR_GROUND_GAPS, "S:Y1 R:=GND", -1, 0);
    items[CHECKS - 1] = mt_obligation(CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE, "S:Y1 R:=GND", MM, -1);
}

/* The end of the list that starts here. No text of this board has a bracket in it. */
static const char *end_of(const char *list)
{
    int depth = 0;
    const char *at = list;
    do {
        depth += *at == '(' ? 1 : 0;
        depth -= *at == ')' ? 1 : 0;
        at++;
    } while (depth > 0 && *at != '\0');
    return at;
}

/* Write the board without the fill of the zone with this number, or of all zones for -1. Return the number of the zones. */
static int write_open(const char *text, const char *path, int hidden)
{
    static const char fill[] = "(filled_polygon";
    FILE *file = fopen(path, "wb");
    int zones = 0;
    const char *end = text;
    CHECK(file != NULL, "write a board without a fill");
    for (const char *at = text; file != NULL && *at != '\0';) {
        if (strncmp(at, "(zone", 5U) == 0 && at >= end) {
            zones++;
            end = end_of(at);
        }
        const bool open = (bool)(at < end && (hidden < 0 || hidden == zones - 1));
        if (open && strncmp(at, fill, sizeof fill - 1U) == 0) {
            at = end_of(at);
            continue;
        }
        (void)fputc(*at, file);
        at++;
    }
    CHECK(file != NULL && fclose(file) == 0, "close a board without a fill");
    return zones;
}

int mk_compare_fills(const char *path, const char *other)
{
    static char text[CAP];
    uint32_t items[CHECKS];
    CpOblState filled[CHECKS];
    unsigned counts[2] = {0U, 0U};
    unsigned equal = 0U;
    unsigned wrong = 0U;
    FILE *file = fopen(path, "rb");
    const size_t len = file == NULL ? 0U : fread(text, 1U, sizeof text - 1U, file);
    text[len] = '\0';
    if (file == NULL || fclose(file) != 0 || len == 0U) {
        printf("cannot read %s\n", path);
        return 1;
    }
    mt_start(other);
    mt_board();
    mt_measure_once();
    add_checks(items);
    CHECK(mt_open_file(path), "open the board that KiCad filled");
    for (int i = 0; i < (int)CHECKS; ++i) {
        filled[i] = mt_judge(items[i])->state;
        counts[0] += filled[i] == CP_OBL_PASS ? 1U : 0U;
        counts[1] += filled[i] == CP_OBL_FAIL ? 1U : 0U;
    }
    int zones = 1;
    for (int hidden = -1; hidden < zones; ++hidden) {
        zones = write_open(text, other, hidden);
        CHECK(mt_open_file(other), "open the board without a fill");
        for (int i = 0; i < (int)CHECKS; ++i) {
            const CpOblState state = mt_judge(items[i])->state;
            equal += state == filled[i] ? 1U : 0U;
            if (state != filled[i] && state != CP_OBL_NOT_CHECKED) {
                wrong++;
                printf("without zone %d, check %d: %s, and with it %s\n", hidden, i, cp_obl_state_name(state),
                       cp_obl_state_name(filled[i]));
            }
        }
    }
    printf("%d zones, %d checks: %u pass and %u fail. Without a fill: %u wrong\n", zones, (int)CHECKS, counts[0], counts[1],
           wrong);
    CHECK(equal > 0U, "some results do not need the fill");
    return wrong == 0U && mt_failures() == 0 ? 0 : 1;
}
