#include <stdio.h>
#include <string.h>
#include "test_measure_current.h"
#include "../src/measure_work.h"

/* The copper of a net after the edits of a fix: a new track, a wider track and a moved via. The
 * tests of the fixes use the edits too. */

/* The net has two parts with a space from x = 20 mm to x = 40 mm. */
static CpMeasure *open_gap(void)
{
    mt_board();
    ct_clear();
    ct_part("J1", ct_at(10.0, 20.0), (CpBoardPoint){4 * MM, 4 * MM}, "VIN");
    ct_part("U1", ct_at(50.0, 20.0), (CpBoardPoint){4 * MM, 4 * MM}, "VIN");
    ct_part("R1", ct_at(30.0, 60.0), (CpBoardPoint){4 * MM, 4 * MM}, "OUT");
    ct_track("T1", "F.Cu", ct_at(10.0, 20.0), ct_at(20.0, 20.0), 2.0);
    ct_track("T2", "F.Cu", ct_at(40.0, 20.0), ct_at(50.0, 20.0), 2.0);
    ct_write();
    CHECK(mt_open(), "open the board");
    CpMeasure *m = mt_work(mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=VIN", MM, -1));
    m->fix.count = 0U;
    return m;
}

static void edit(CpMeasure *m, CpMeasureEditKind kind, const char *net, const char *layer)
{
    const CpMeasureEdit next = {.kind = kind, .at = ct_at(20.0, 20.0), .end = ct_at(40.0, 20.0),
                                .width = 500 * UM, .drill = 300 * UM};
    CpMeasureEdit *place = &m->fix.edits[m->fix.count];
    *place = next;
    (void)snprintf(place->net, sizeof place->net, "%s", net);
    (void)snprintf(place->layer, sizeof place->layer, "%s", layer);
    m->fix.count++;
}

/* The width of the way from J1 to U1, or 0 without a way. */
static int64_t width_of(CpGeomNet *net)
{
    const CpGeomPort from = {ct_at(10.0, 20.0), 0U, 0};
    const CpGeomPort to = {ct_at(50.0, 20.0), 0U, 0};
    const CpGeomEnds ends = {&from, 1U, &to, 1U};
    CpGeomNeck neck = {.width = 0};
    CHECK(net != NULL, "the copper of the net");
    const CpGeomStatus status = net != NULL ? cp_geom_neck(net, &ends, &neck) : CP_GEOM_FULL;
    CHECK(status == CP_GEOM_OK || status == CP_GEOM_NOT_CONNECTED, "a result for the neck");
    return status == CP_GEOM_OK ? neck.width : 0;
}

static bool is_track(int64_t width)
{
    return (bool)(width > 495 * UM && width < 505 * UM);
}

static void test_new_track(void)
{
    CpMeasure *m = open_gap();
    const uint32_t net = mt_net("VIN");
    CHECK(width_of(cp_measure_net(m, net)) == 0, "no way on the board");
    edit(m, CP_MEASURE_EDIT_TRACK, "VIN", "F.Cu");
    CHECK(is_track(width_of(cp_measure_trial(m, net))), "a way through the new track");
    cp_measure_trial_end(m);
    CHECK(width_of(cp_measure_net(m, net)) == 0, "the board has no new track");
}

/* The track is on the other side, so it needs a via at each end. */
static void test_other_side(void)
{
    CpMeasure *m = open_gap();
    const uint32_t net = mt_net("VIN");
    edit(m, CP_MEASURE_EDIT_TRACK, "VIN", "B.Cu");
    CHECK(width_of(cp_measure_trial(m, net)) == 0, "the track without vias");
    edit(m, CP_MEASURE_EDIT_VIA, "VIN", "");
    CHECK(width_of(cp_measure_trial(m, net)) == 0, "the track with one via");
    edit(m, CP_MEASURE_EDIT_VIA, "VIN", "");
    m->fix.edits[2].at = ct_at(40.0, 20.0);
    CHECK(is_track(width_of(cp_measure_trial(m, net))), "the track with two vias");
    cp_measure_trial_end(m);
}

/* A track of another net changes nothing, and a wrong name gives no copper. */
static void test_other_names(void)
{
    CpMeasure *m = open_gap();
    const uint32_t net = mt_net("VIN");
    edit(m, CP_MEASURE_EDIT_TRACK, "OUT", "F.Cu");
    CHECK(width_of(cp_measure_trial(m, net)) == 0, "a track of another net");
    cp_measure_trial_end(m);
    m->fix.count = 0U;
    edit(m, CP_MEASURE_EDIT_TRACK, "NONE", "F.Cu");
    CHECK(cp_measure_trial(m, net) == NULL, "a net that is not there");
    m->fix.count = 0U;
    edit(m, CP_MEASURE_EDIT_TRACK, "VIN", "F.Mask");
    CHECK(cp_measure_trial(m, net) == NULL, "a layer without copper");
}

static void change(CpMeasure *m, CpMeasureEditKind kind, const char *name)
{
    char uuid[CP_OBL_UUID_CAP];
    mt_uuid(name, strlen(name), uuid);
    edit(m, kind, "", "");
    CpMeasureEdit *place = &m->fix.edits[m->fix.count - 1U];
    (void)snprintf(place->uuid, sizeof place->uuid, "%s", uuid);
}

/* A track on the other side is ready, but one of its vias is 5 mm beside it. */
static void test_moved_via(void)
{
    mt_board();
    ct_clear();
    ct_part("J1", ct_at(10.0, 20.0), (CpBoardPoint){4 * MM, 4 * MM}, "VIN");
    ct_part("U1", ct_at(50.0, 20.0), (CpBoardPoint){4 * MM, 4 * MM}, "VIN");
    ct_track("T1", "F.Cu", ct_at(10.0, 20.0), ct_at(20.0, 20.0), 2.0);
    ct_track("T2", "F.Cu", ct_at(40.0, 20.0), ct_at(50.0, 20.0), 2.0);
    ct_track("T3", "B.Cu", ct_at(20.0, 20.0), ct_at(40.0, 20.0), 0.5);
    ct_via("V1", ct_at(20.0, 25.0));
    ct_via("V2", ct_at(40.0, 20.0));
    ct_write();
    CHECK(mt_open(), "open the board");
    CpMeasure *m = mt_work(mt_obligation(CP_OBL_CURRENT_COPPER_WIDTH, "S:=VIN", MM, -1));
    const uint32_t net = mt_net("VIN");
    CHECK(width_of(cp_measure_net(m, net)) == 0, "no way on the board");
    m->fix.count = 0U;
    change(m, CP_MEASURE_EDIT_MOVE, "V1");
    CHECK(is_track(width_of(cp_measure_trial(m, net))), "a way through the moved via");
    CpBoardBox box;
    const CpBoardRef via = m->edited[0];
    CHECK(cp_measure_trial_box(m, via, &box) && box.min.x == 19700 * UM
          && box.max.y == 20300 * UM, "the box moves with the via");
    /* The via of 0.6 mm hides the end of a narrower track. */
    change(m, CP_MEASURE_EDIT_WIDTH, "T3");
    m->fix.edits[1].width = 400 * UM;
    const int64_t narrow = width_of(cp_measure_trial(m, net));
    CHECK(narrow > 395 * UM && narrow < 405 * UM, "both edits");
    /* The kind of the object is wrong. */
    m->fix.count = 0U;
    change(m, CP_MEASURE_EDIT_MOVE, "T3");
    CHECK(cp_measure_trial(m, net) == NULL, "a track does not move");
    CHECK(width_of(cp_measure_net(m, net)) == 0, "the board did not change");
}

void test_measure_trial(void)
{
    test_moved_via();
    test_new_track();
    test_other_side();
    test_other_names();
}
