/* Unit tests for the board index.
 * Usage: copperline-board-index-tests <boards-directory> <work-directory> */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "../src/board.h"
#include "../src/board_index.h"
#include "../src/cp_limits.h"
#include "../src/text.h"
#include "board_index_helpers.h"

enum {
    TEXT_CAP = 65536,
    EDITS = 200,
    PANEL_EDITS = 12
};

static int failures = 0;
static char work_path[CP_PATH_CAP];
static char fixture_path[CP_PATH_CAP];
static char scratch[TEXT_CAP];
static char panel[PANEL_CAP];
static CpBoardInfo info;
static CpError error;
static CpBoardWorkspace board;
static CpBoardIndex board_index;

static void check(bool ok, const char *label)
{
    if (!ok) {
        failures++;
        printf("FAIL %s (reason %s: %s)\n", label, error.reason, error.message);
    }
}

static bool open_path(const char *path, size_t edit_bytes)
{
    if (!cp_board_workspace_open_indexed(&board, path, edit_bytes, &error)) {
        return false;
    }
    if (!cp_board_read(board.data, board.len, NULL, &info, &error)
        || !cp_board_index_build(&board_index, &board, &error)) {
        cp_board_workspace_release(&board);
        return false;
    }
    return true;
}

/* Open a board with four copper layers and this content. */
static bool open_body(const char *body)
{
    int written = snprintf(scratch, sizeof scratch,
        "(kicad_pcb (version 20260206) (generator \"pcbnew\") (generator_version \"10.0\")\n"
        "(layers (0 \"F.Cu\" signal \"Top\") (4 \"In1.Cu\" signal) (6 \"In2.Cu\" power)\n"
        "(2 \"B.Cu\" signal) (1 \"F.Mask\" user) (3 \"B.Mask\" user) (13 \"F.Paste\" user)\n"
        "(15 \"B.Paste\" user) (25 \"Edge.Cuts\" user))\n%s)\n", body);
    return (bool)(written > 0 && (size_t)written < sizeof scratch
                  && file_write(work_path, scratch, (size_t)written)
                  && open_path(work_path, 65536U));
}

static CpBoardRef object(const char *uuid)
{
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    if (cp_board_uuid_find(&board_index, uuid, &ref) != 1U) {
        failures++;
        printf("FAIL object %s is not in the index one time\n", uuid);
    }
    return ref;
}

static bool point_is(CpBoardPoint point, int32_t x, int32_t y)
{
    return (bool)(point.x == x && point.y == y);
}

static bool box_is(CpBoardBox box, const int32_t edges[4])
{
    return (bool)(point_is(box.min, edges[0], edges[1])
                  && point_is(box.max, edges[2], edges[3]));
}

static bool net_is(uint32_t net, const char *name)
{
    return (bool)(net == CP_BOARD_NONE ? name[0] == '\0'
        : cp_board_text_is(&board_index, board_index.nets[net].name, name));
}

/* The copper of one pad on one layer. */
typedef struct {
    const char *uuid;
    CpBoardLayer layer;
    CpBoardPadType type;
    CpBoardPoint position;
    double angle;
    const char *net;
    CpBoardOutline outline;
    CpBoardPoint size;
    CpBoardPoint center;
} PadCase;

/* KiCad 10.0.9 gives these values for the fixture: its Python module has the
 * position, angle, size and shape position of each pad. */
static void test_pads(void)
{
    static const PadCase cases[] = {
        {"c0b0a1d0-0000-4000-8000-000000000032", 3U, CP_BOARD_PAD_THRU_HOLE,
         {102598076, 98500000}, 45.0, "GND", CP_BOARD_OUTLINE_CIRCLE,
         {1600000, 1600000}, {102598076, 98500000}},
        {"c0b0a1d0-0000-4000-8000-000000000033", 0U, CP_BOARD_PAD_THRU_HOLE,
         {105196152, 97000000}, 0.0, "", CP_BOARD_OUTLINE_OVAL,
         {1600000, 2400000}, {105296152, 97200000}},
        {"c0b0a1d0-0000-4000-8000-000000000035", 1U, CP_BOARD_PAD_NP_THRU_HOLE,
         {110392305, 94000000}, 0.0, "", CP_BOARD_OUTLINE_CIRCLE,
         {1600000, 1600000}, {110392305, 94000000}},
        {"c0b0a1d0-0000-4000-8000-00000000003c", 1U, CP_BOARD_PAD_THRU_HOLE,
         {128578838, 83500000}, 0.0, "", CP_BOARD_OUTLINE_RECT,
         {1500000, 1400000}, {128678838, 83600000}},
        {"c0b0a1d0-0000-4000-8000-00000000003c", 3U, CP_BOARD_PAD_THRU_HOLE,
         {128578838, 83500000}, 0.0, "", CP_BOARD_OUTLINE_ROUNDRECT,
         {1700000, 1800000}, {128578838, 83500000}},
        {"c0b0a1d0-0000-4000-8000-00000000003d", 2U, CP_BOARD_PAD_THRU_HOLE,
         {131176915, 82000000}, 0.0, "", CP_BOARD_OUTLINE_CUSTOM,
         {1000000, 1000000}, {131176915, 82000000}},
        {"c0b0a1d0-0000-4000-8000-000000000039", 0U, CP_BOARD_PAD_CONNECT,
         {120784610, 88000000}, 0.0, "", CP_BOARD_OUTLINE_RECT,
         {1600000, 1600000}, {120784610, 88000000}}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const PadCase *expected = &cases[i];
        CpBoardRef ref = object(expected->uuid);
        const CpBoardCopper *copper = cp_board_copper_at(&board_index, ref, expected->layer);
        if (ref.kind != CP_BOARD_KIND_PAD || copper == NULL) {
            check(false, expected->uuid);
            continue;
        }
        const CpBoardPad *pad = &board_index.pads[ref.index];
        check((bool)(pad->type == expected->type && pad->angle == expected->angle
                     && point_is(pad->position, expected->position.x, expected->position.y)
                     && net_is(pad->net, expected->net)), expected->uuid);
        check((bool)(copper->outline == expected->outline
                     && point_is(copper->size, expected->size.x, expected->size.y)
                     && point_is(copper->center, expected->center.x, expected->center.y)),
              expected->uuid);
    }
}

/* KiCad 10.0.9 gives the layers of the vias and the edges of these objects. */
static void test_objects(void)
{
    static const int32_t arc[4] = {-150001, 174850000, 2150001, 176150001};
    static const int32_t blind[4] = {14600000, 159600000, 15400000, 160400000};
    static const int32_t circle[4] = {103682051, 103146152, 105782051, 105246152};
    CpBoardRef track = object("11111111-AAAA-4aaa-8aaa-000000000002");
    CpBoardRef via = object("c0b0a1d0-0000-4000-8000-000000000077");
    CpBoardRef shape = object("c0b0a1d0-0000-4000-8000-00000000000f");
    CpBoardRef part = object("c0b0a1d0-0000-4000-8000-000000000008");
    CpBoardFacts facts;
    check((bool)(track.kind == CP_BOARD_KIND_TRACK && board_index.tracks[track.index].arc
                 && box_is(board_index.tracks[track.index].box, arc)), "arc track");
    check((bool)(via.kind == CP_BOARD_KIND_VIA && board_index.vias[via.index].top == 0U
                 && board_index.vias[via.index].bottom == 1U
                 && box_is(board_index.vias[via.index].box, blind)), "via of two layers");
    check((bool)(shape.kind == CP_BOARD_KIND_SHAPE
                 && board_index.shapes[shape.index].kind == CP_BOARD_SHAPE_CIRCLE
                 && box_is(board_index.shapes[shape.index].box, circle)), "rotated circle");
    check((bool)(cp_board_facts(&board_index, shape, &facts) && facts.footprint == part.index
                 && cp_board_layer_has(facts.layers, 0U)), "facts of a shape of a part");
    check((bool)(part.kind == CP_BOARD_KIND_FOOTPRINT
                 && board_index.footprints[part.index].angle == 30.0
                 && board_index.footprints[part.index].net_tie
                 && point_is(board_index.footprints[part.index].position,
                             100000000, 100000000)), "footprint");
    check((bool)(cp_board_facts(&board_index, part, &facts)
                 && facts.box.min.x <= 99950000 && facts.box.max.x >= 133774991),
          "the box of a part contains its pads");
    part = object("c0b0a1d0-0000-4000-8000-000000000047");
    check(board_index.footprints[part.index].bottom, "footprint on the bottom side");
    check(board_index.missing_layers == 0U, "every layer of the fixture is in its table");
    check(board_index.unmeasured_copper > 0U, "copper without an outline is counted");
}

static void test_fixture(void)
{
    if (!open_path(fixture_path, 0U)) {
        check(false, "open the fixture");
        return;
    }
    check((bool)(board_index.counts.footprints == 2U && board_index.counts.pads == 14U
                 && board_index.counts.tracks == 6U && board_index.counts.vias == 6U
                 && board_index.counts.zones == 16U && board_index.net_count == 2U),
          "object counts of the fixture");
    test_pads();
    test_objects();
    cp_board_workspace_release(&board);
}

static CpBoardCopperState state_of(const char *uuid, CpBoardLayer layer)
{
    return cp_board_copper_state(&board_index, object(uuid), layer);
}

static void expect_states(const char *uuid, const char *expected)
{
    static const char letters[] = "-+?";
    char found[5] = "";
    for (uint32_t i = 0U; i < 4U; ++i) {
        found[i] = letters[state_of(uuid, (CpBoardLayer)i)];
    }
    if (strcmp(found, expected) != 0) {
        failures++;
        printf("FAIL copper of %s: %s instead of %s\n", uuid, found, expected);
    }
}

/* The rules are those of FlashLayer in KiCad's pad.cpp and pcb_track.cpp. */
static void test_copper_states(void)
{
    static const char body[] =
        "(footprint \"a\" (layer \"F.Cu\") (at 10 10)\n"
        "(pad 1 np_thru_hole circle (at 0 0) (size 2 2) (drill 2) (layers *.Cu) (uuid \"h1\"))\n"
        "(pad 2 np_thru_hole circle (at 0 0) (size 2.1 2.1) (drill 2) (layers *.Cu) (uuid \"h2\"))\n"
        "(pad 3 np_thru_hole circle (at 0 0) (size 2 2) (drill 2 (offset 0.1 0)) (layers *.Cu) (uuid \"h3\"))\n"
        "(pad 4 np_thru_hole oval (at 0 0) (size 2 3) (drill oval 2 3) (layers *.Cu) (uuid \"h4\"))\n"
        "(pad 5 np_thru_hole oval (at 0 0) (size 2 3) (drill oval 2 2.9) (layers *.Cu) (uuid \"h5\"))\n"
        "(pad 6 np_thru_hole rect (at 0 0) (size 2 2) (drill 2) (layers *.Cu) (uuid \"h6\"))\n"
        "(pad 7 thru_hole circle (at 0 0) (size 2 2) (drill 2) (layers *.Cu) (uuid \"p1\"))\n"
        "(pad 8 thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers *.Cu) (remove_unused_layers) (uuid \"p2\"))\n"
        "(pad 9 thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers *.Cu) (remove_unused_layers yes) (keep_end_layers yes) (uuid \"p3\"))\n"
        "(pad 10 thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers *.Cu) (remove_unused_layers yes) (zone_layer_connections In1.Cu) (uuid \"p4\"))\n"
        "(pad 11 thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers *.Cu) (remove_unused_layers no) (keep_end_layers yes) (uuid \"p5\"))\n"
        "(pad 12 smd rect (at 0 0) (size 2 2) (layers F.Cu F.Mask) (remove_unused_layers yes) (uuid \"p6\"))\n"
        "(pad 13 smd rect (at 0 0) (size 2 2) (layers F.Paste) (uuid \"p7\"))\n"
        "(pad 14 thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers *.Cu) (keep_end_layers yes) (remove_unused_layers yes) (uuid \"p8\"))\n"
        "(pad 15 thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers *.Cu) (backdrill (size 1.2) (layers B.Cu In2.Cu)) (uuid \"p9\")))\n"
        "(via (at 1 1) (size 0.6) (drill 0.3) (layers F.Cu B.Cu) (uuid \"v1\"))\n"
        "(via (at 1 1) (size 0.6) (drill 0.3) (layers F.Cu B.Cu) (remove_unused_layers yes) (keep_end_layers yes) (uuid \"v2\"))\n"
        "(via (at 1 1) (size 0.6) (drill 0.3) (layers F.Cu B.Cu) (remove_unused_layers yes) (start_end_only yes) (uuid \"v3\"))\n"
        "(via blind (at 1 1) (size 0.6) (drill 0.3) (layers In1.Cu B.Cu) (remove_unused_layers yes) (keep_end_layers yes) (uuid \"v4\"))\n"
        "(via buried (at 1 1) (size 0.6) (drill 0.3) (layers In1.Cu In2.Cu) (remove_unused_layers yes) (zone_layer_connections In2.Cu) (uuid \"v5\"))\n"
        "(via (at 1 1) (size 0.6) (drill 0.3) (layers F.Cu B.Cu) (backdrill (size 0.5) (layers B.Cu In2.Cu)) (uuid \"v6\"))\n"
        "(via (at 1 1) (size 0.6) (drill 0.3) (layers F.Cu B.Cu) (backdrill (size 0.4) (layers B.Cu In2.Cu)) (backdrill (size 0.5)) (tertiary_drill (size 0.9) (layers F.Cu In2.Cu)) (tertiary_drill (size 0.8) (layers F.Cu F.Cu)) (uuid \"v7\"))\n"
        "(via (at 1 1) (size 0.6) (drill 0.3) (layers F.Cu B.Cu) (backdrill (layers B.Cu In2.Cu)) (remove_unused_layers no) (uuid \"v8\"))\n";
    static const char *const expected[][2] = {
        {"h1", "----"}, {"h2", "++++"}, {"h3", "++++"}, {"h4", "----"}, {"h5", "++++"},
        {"h6", "++++"}, {"p1", "++++"}, {"p2", "????"}, {"p3", "+??+"}, {"p4", "?+??"},
        {"p5", "+??+"}, {"p6", "+---"}, {"p7", "----"}, {"v1", "++++"}, {"v2", "+??+"},
        {"v3", "+--+"}, {"v4", "-+?+"}, {"v5", "-?+-"}, {"p8", "????"}, {"p9", "++--"},
        {"v6", "++--"}, {"v7", "-+--"}, {"v8", "++++"}
    };
    CpBoardFacts facts;
    if (!open_body(body)) {
        check(false, "open the board with unused layers");
        return;
    }
    for (size_t i = 0U; i < sizeof expected / sizeof expected[0]; ++i) {
        expect_states(expected[i][0], expected[i][1]);
    }
    static const int32_t drilled[4] = {600000, 600000, 1400000, 1400000};
    const CpBoardVia *via = &board_index.vias[object("v7").index];
    check((bool)(via->drills.size == 800000 && box_is(via->box, drilled)),
          "the box contains a back drill that is larger than the via");
    check((bool)(via->drills.tertiary && !board_index.pads[object("p9").index].drills.tertiary),
          "the size of a tertiary drill");
    check(state_of("p6", 4U) == CP_BOARD_COPPER_NONE, "a mask layer has no copper");
    check(cp_board_copper_at(&board_index, object("p6"), 4U) != NULL,
          "a mask opening has the outline of the pad");
    check((bool)(cp_board_facts(&board_index, object("p7"), &facts)
                 && cp_board_layer_has(facts.layers, 6U)), "a pad with only paste");
    cp_board_workspace_release(&board);
}

/* KiCad 10.0.9 gives each plated hole copper on all copper layers. */
static void test_plated_layers(void)
{
    static const char body[] =
        "(footprint a (layer F.Cu) (at 0 0)\n"
        "(pad 1 thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers F.Cu B.Cu F.Mask) (uuid \"a1\"))\n"
        "(pad 2 thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers F.Mask) (uuid \"a2\"))\n"
        "(pad 3 thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers In1.Cu) (remove_unused_layers yes) (keep_end_layers yes) (uuid \"a3\"))\n"
        "(pad 4 np_thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers F.Cu B.Cu) (uuid \"a4\"))\n"
        "(pad 5 smd circle (at 0 0) (size 2 2) (layers F.Cu) (uuid \"a5\")))\n";
    if (!open_body(body)) {
        check(false, "open the board with plated holes");
        return;
    }
    expect_states("a1", "++++");
    expect_states("a2", "++++");
    expect_states("a3", "+??+");
    expect_states("a4", "+--+");
    expect_states("a5", "+---");
    check((bool)(cp_board_layer_has(board_index.pads[0].layers, 4U)
                 && !cp_board_layer_has(board_index.pads[2].layers, 4U)),
          "a plated hole keeps its other layers");
    cp_board_workspace_release(&board);
}

static bool copied(CpBoardText text, const char *expected)
{
    char out[64];
    return (bool)(cp_board_text_copy(&board_index, text, out, sizeof out)
                  && strcmp(out, expected) == 0);
}

/* KiCad reads escapes in a string, but not in a word without quotes. */
static void test_texts(void)
{
    static const char body[] =
        "(footprint \"a\" (layer F.Cu) (at 0 0)\n"
        "(property \"Reference\" \"R\\\"1\\\\\" (at 0 0) (layer F.Cu) (uuid \"t1\"))\n"
        "(pad \"\\x41\\102\\n\\q\\x\\400\" smd rect (at 0 0) (size 1 1) (layers F.Cu) (net \"A\\x42\") (uuid \"t2\"))\n"
        "(pad A\\102 smd rect (at 0 0) (size 1 1) (layers F.Cu) (net AB) (uuid \"t3\"))\n"
        "(pad \"\" smd rect (at 0 0) (size 1 1) (layers F.Cu) (net \"\") (uuid \"t4\")))\n";
    char small[3];
    if (!open_body(body)) {
        check(false, "open the board with escapes");
        return;
    }
    const CpBoardPad *pads = board_index.pads;
    check(copied(board_index.footprints[0].reference, "R\"1\\"), "escaped quote");
    check(copied(pads[0].number, "AB\n\\qx"), "escapes of a string");
    check(copied(pads[1].number, "A\\102"), "a word has no escapes");
    check((bool)(copied(pads[2].number, "") && pads[2].net == CP_BOARD_NONE),
          "an empty name is no net");
    check((bool)(board_index.net_count == 1U && pads[0].net == pads[1].net
                 && cp_board_net_find(&board_index, "AB") == pads[0].net),
          "two forms of one net name");
    check((bool)(!cp_board_text_copy(&board_index, pads[0].number, small, sizeof small)
                 && strcmp(small, "AB") == 0), "a text that is cut");
    check(!cp_board_text_copy(&board_index, pads[2].number, small, 0U), "no space for a text");
    check((bool)(!cp_board_text_is(&board_index, pads[1].net_name, "A")
                 && !cp_board_text_is(&board_index, pads[1].net_name, "ABC")),
          "a part of a name is not the name");
    cp_board_workspace_release(&board);
}

static void test_names(void)
{
    static const char body[] =
        "(net 0 \"\") (net 3 \"FIRST\") (net 03 \"OLD\") (net 1000000001 \"X\") (net 1000000002 \"Y\")\n"
        "(footprint a (layer B.Cu) (at 1 1 90)\n"
        "(fp_text reference U1 (at 0 0) (layer F.Cu)) (fp_text value 10k (at 0 0) (layer F.Cu))\n"
        "(pad 1 smd rect (at 1 0 90) (size 1 1) (layers B.Cu) (net GND)))\n"
        "(footprint b (layer F.Cu) (at 5 5)\n"
        "(property Reference U1 (at 0 0) (layer F.Cu))\n"
        "(pad 1 smd rect (at 0 0) (size 1 1) (layers F&B.Cu) (net VCC))\n"
        "(pad 1 smd rect (at 0 0) (size 1 1) (layers *In.Cu *.Mask) (net VCC))\n"
        "(pad 2 smd rect (at 0 0) (size 1 1) (layers *.Cu) (net 3 \"OLD\")))\n"
        "(segment (start 0 0) (end 1 0) (width 0.2) (layer F.Cu) (net 3) (uuid \"AbC\"))\n"
        "(segment (start 0 0) (end 1 0) (width 0.2) (layer Other.Cu) (net 9) (uuid \"abc\"))\n"
        "(segment (start 0 0) (end 1 0) (width 0.2) (layer F.Cu) (net +1000000001))\n"
        "(segment (start 0 0) (end 1 0) (width 0.2) (layer F.Cu) (net 1000000002))\n"
        "(gr_line (start 0 0) (end 1 0) (layer Top))\n";
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    if (!open_body(body)) {
        check(false, "open the board with names");
        return;
    }
    const CpBoardPad *pads = board_index.pads;
    uint32_t second = cp_board_footprint_find(&board_index, "U1", 1U);
    check((bool)(cp_board_footprint_find(&board_index, "U1", 0U) == 0U && second == 1U
                 && cp_board_footprint_find(&board_index, "U1", 2U) == CP_BOARD_NONE
                 && cp_board_footprint_find(&board_index, "U", 0U) == CP_BOARD_NONE),
          "a reference that occurs two times");
    check((bool)(cp_board_pad_find(&board_index, 1U, "1", 0U) == 1U
                 && cp_board_pad_find(&board_index, 1U, "1", 2U) == 2U
                 && cp_board_pad_find(&board_index, 1U, "1", 3U) == CP_BOARD_NONE
                 && cp_board_pad_find(&board_index, 2U, "1", 0U) == CP_BOARD_NONE),
          "a pad number that occurs two times");
    check((bool)(point_is(pads[0].position, 1000000, 0) && board_index.footprints[0].bottom),
          "a pad of a rotated part");
    check((bool)(pads[1].layers.bits[0] == 9U && pads[2].layers.bits[0] == 54U
                 && pads[3].layers.bits[0] == 15U), "layer patterns");
    check((bool)(net_is(board_index.tracks[0].net, "OLD")
                 && board_index.tracks[0].net == pads[3].net
                 && board_index.tracks[1].net == CP_BOARD_NONE
                 && net_is(board_index.tracks[2].net, "X")
                 && net_is(board_index.tracks[3].net, "Y")), "nets with numbers");
    check((bool)(cp_board_uuid_find(&board_index, "aBc", &ref) == 2U
                 && ref.kind == CP_BOARD_KIND_TRACK && ref.index == 0U
                 && cp_board_uuid_find(&board_index, "", &ref) == 0U),
          "a UUID that occurs two times");
    check((bool)(cp_board_layer_find(&board_index, "B.Cu") == 3U
                 && cp_board_layer_find(&board_index, "Top") == 0U
                 && cp_board_layer_find(&board_index, "") == CP_BOARD_NO_LAYER
                 && cp_board_layer_find(&board_index, "F.Cux") == CP_BOARD_NO_LAYER),
          "layer names");
    check(board_index.missing_layers == 2U, "layers that are not in the table");
    check(cp_board_net_find(&board_index, "GN") == CP_BOARD_NONE, "an unknown net");
    cp_board_workspace_release(&board);
}

static void test_nets(void)
{
    static const char body[] =
        "(gr_line (start 0 0) (end 1 0) (layer F.Cu) (net B) (uuid \"s\"))\n"
        "(via (at 1 1) (size 0.6) (drill 0.3) (layers F.Cu B.Cu) (net A) (uuid \"v\"))\n"
        "(zone (net B) (layer F.Cu) (uuid \"z\") (polygon (pts (xy 0 0) (xy 9 0) (xy 9 9)))\n"
        "(filled_polygon (layer F.Cu) (pts (xy 1 1) (xy 8 1) (xy 8 7))))\n"
        "(segment (start 0 0) (end 1 0) (width 0.2) (layer F.Cu) (net B))\n"
        "(footprint a (layer F.Cu) (at 0 0)\n"
        "(pad 1 smd custom (at 0 0) (size 1 1) (layers F.Cu) (net C) (options (anchor circle))\n"
        "(primitives (gr_line (start 0 0) (end 3 0) (width 0.2)) (gr_bbox (start 0 0) (end 9 9))\n"
        "(gr_vector (start 0 0) (end 1 1)))))\n";
    static const CpBoardKind kinds[] = {
        CP_BOARD_KIND_TRACK, CP_BOARD_KIND_ZONE, CP_BOARD_KIND_SHAPE
    };
    static const int32_t pad_box[4] = {-500000, -500000, 3100000, 500000};
    if (!open_body(body)) {
        check(false, "open the board with nets");
        return;
    }
    uint32_t net = cp_board_net_find(&board_index, "B");
    check((bool)(board_index.net_count == 3U && net == 1U
                 && cp_board_net_find(&board_index, "C") == 0U
                 && cp_board_net_find(&board_index, "A") == 2U), "the order of the nets");
    check((bool)(board_index.nets[net].item_count == 3U
                 && board_index.nets[net].track_count == 1U
                 && board_index.nets[net].zone_count == 1U
                 && board_index.nets[net].shape_count == 1U), "the counts of a net");
    for (uint32_t i = 0U; net != CP_BOARD_NONE && i < 3U; ++i) {
        check(board_index.net_items[board_index.nets[net].first_item + i].kind == kinds[i],
              "the order of the items of a net");
    }
    check((bool)(board_index.counts.shapes == 2U && board_index.nets[0].item_count == 1U
                 && board_index.shapes[1].net == 0U
                 && box_is(board_index.pads[0].box, pad_box)), "a primitive is part of its pad");
    cp_board_workspace_release(&board);
}

static uint32_t search(const char *layer, CpBoardBox area)
{
    CpBoardSearch request = {{{0U, 0U}}, area};
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    CpBoardLayer row = cp_board_layer_find(&board_index, layer);
    uint32_t count = 0U;
    request.layers.bits[0] = (uint64_t)1U << row;
    while (cp_board_search_next(&board_index, &request, &ref)) {
        count++;
    }
    return count;
}

static void test_line_widths(void)
{
    static const char body[] =
        "(gr_line (start 0 0) (end 5 0) (stroke (width 0) (type solid)) (layer F.Cu))\n"
        "(gr_line (start 0 0) (end 5 0) (width -1) (layer Edge.Cuts))\n"
        "(gr_arc (start 0 0) (mid 2 1) (end 5 0) (layer F.Cu))\n"
        "(gr_circle (center 0 0) (end 5 0) (width 0) (fill none) (layer F.Cu))\n"
        "(gr_poly (pts (xy 0 0) (xy 5 0) (xy 5 5)) (width 0) (layer Edge.Cuts))\n"
        "(gr_poly (pts (xy 0 0) (xy 5 0) (xy 5 5)) (width 0) (layer F.Cu))\n"
        "(footprint a (layer F.Cu) (at 0 0) (fp_line (start 0 0) (end 5 0) (layer F.Cu))\n"
        "(pad 1 smd custom (at 0 0) (size 1 1) (layers F.Cu) (primitives (gr_line (start 0 0) (end 5 0) (width 0)))))\n";
    static const int32_t widths[] = {100000, 100000, 100000, 100000, 100000, 0, 100000, 100000};
    if (!open_body(body)) {
        check(false, "open the board for the widths");
        return;
    }
    bool same = (bool)(board_index.counts.shapes == sizeof widths / sizeof widths[0]);
    for (size_t i = 0U; same && i < sizeof widths / sizeof widths[0]; ++i) {
        same = (bool)(board_index.shapes[i].width == widths[i]);
    }
    check(same, "KiCad gives a line without a width 0.1 mm");
    cp_board_workspace_release(&board);
}

static bool copper_sizes_are(const int32_t *sizes, size_t count)
{
    bool same = (bool)(board_index.counts.copper == count);
    for (size_t i = 0U; same && i < count; ++i) {
        same = (bool)(board_index.copper[i].size.x == sizes[i]
                      && board_index.copper[i].size.y == sizes[i]);
    }
    return same;
}

/* The values of KiCad for a size that is not in the file. */
static void test_missing_sizes(void)
{
    static const char body[] =
        "(segment (start 0 0) (end 5 0) (layer F.Cu)) (segment (start 0 0) (end 5 0) (width 0) (layer F.Cu))\n"
        "(arc (start 0 0) (mid 2 1) (end 5 0) (layer F.Cu))\n"
        "(via (at 1 1) (size 0.6) (layers F.Cu B.Cu)) (via micro (at 1 1) (size 0.6) (drill 0) (layers F.Cu B.Cu))\n"
        "(via (at 1 1) (size -1) (drill -1) (layers F.Cu B.Cu))\n"
        "(via (at 1 1) (drill 0.4) (layers F.Cu B.Cu) (padstack (mode front_inner_back) (layer Inner) (layer B.Cu (size -1))) (size 0.6))\n"
        "(footprint a (layer F.Cu) (at 0 0) (pad 1 smd rect (at 0 0) (drill 1) (layers F.Cu))\n"
        "(pad 2 smd rect (at 0 0) (size 0 0) (layers F.Cu)) (pad 3 np_thru_hole circle (at 0 0) (size 1 1) (layers F.Cu))\n"
        "(pad 4 np_thru_hole circle (at 0 0) (size 1 1) (drill 0) (layers F.Cu))\n"
        "(pad 5 thru_hole circle (at 0 0) (size 1 1) (drill (offset 2 0)) (layers F.Cu)) (pad 6 thru_hole circle (at 0 0) (size 1 1) (drill 0) (layers F.Cu)))\n"
        "(zone (net A) (layer F.Cu) (polygon (pts (xy 0 0) (xy 1 0) (xy 1 1))))\n"
        "(zone (net A) (layer F.Cu) (connect_pads (clearance 0)) (min_thickness 0) (polygon (pts (xy 0 0) (xy 1 0) (xy 1 1))))\n"
        "(zone (layer F.Cu) (keepout (tracks not_allowed)) (polygon (pts (xy 0 0) (xy 1 0) (xy 1 1))))\n";
    static const int32_t sizes[] = {
        600000, 600000, 0, 600000, 600000, 0, 1524000, 1000, 1000000, 1000000,
        1000000, 1000000
    };
    if (!open_body(body)) {
        check(false, "open the board for the missing sizes");
        return;
    }
    const CpBoardSegment *tracks = board_index.tracks;
    const CpBoardVia *vias = board_index.vias;
    const CpBoardPad *pads = board_index.pads;
    const CpBoardZone *zones = board_index.zones;
    check((bool)(tracks[0].width == 200000 && tracks[1].width == 0
                 && tracks[2].width == 200000), "a track without a width");
    check((bool)(vias[0].drill == 300000 && vias[1].drill == 100000
                 && vias[2].drill == 300000 && vias[2].size == 0
                 && vias[3].drill == 400000), "a via without a drill");
    check((bool)(pads[0].drill.x == 0 && pads[2].drill.x == 762000
                 && pads[2].drill.y == 762000 && pads[3].drill.x == 0
                 && pads[4].drill.x == 1 && pads[4].box.min.x == -1
                 && pads[5].drill.x == 0), "a hole without a size");
    check(copper_sizes_are(sizes, sizeof sizes / sizeof sizes[0]), "an outline without a size");
    check((bool)(zones[0].clearance == 500000 && zones[0].min_thickness == 250000
                 && zones[1].clearance == 0 && zones[1].min_thickness == 0
                 && zones[2].clearance == 0), "a zone without a clearance");
    cp_board_workspace_release(&board);
}

/* How the pads of a zone connect to it, and the gap of a thermal relief. */
static void test_connections(void)
{
    static const char body[] =
        "(footprint a (layer F.Cu) (at 0 0) (zone_connect 0)\n"
        "(pad 1 smd rect (at 0 0) (size 1 1) (layers F.Cu)) (pad 2 smd rect (at 0 0) (size 1 1) (layers F.Cu) (zone_connect 1))\n"
        "(pad 3 smd rect (at 0 0) (size 1 1) (layers F.Cu) (zone_connect 2) (thermal_gap 0.4))\n"
        "(pad 4 smd rect (at 0 0) (size 1 1) (layers F.Cu) (zone_connect 3)) (pad 5 smd rect (at 0 0) (size 1 1) (layers F.Cu) (zone_connect 7)))\n"
        "(footprint b (layer F.Cu) (at 0 0) (pad 1 smd rect (at 0 0) (size 1 1) (layers F.Cu)))\n"
        "(zone (net A) (layer F.Cu) (polygon (pts (xy 0 0) (xy 1 0) (xy 1 1))))\n"
        "(zone (net A) (layer F.Cu) (connect_pads yes (clearance 0.2)) (fill yes (thermal_gap 0.3) (thermal_bridge_width 0.4)) (polygon (pts (xy 0 0) (xy 1 0) (xy 1 1))))\n"
        "(zone (net A) (layer F.Cu) (connect_pads no (clearance 0.2)) (fill (mode hatch) (thermal_gap 0)) (polygon (pts (xy 0 0) (xy 1 0) (xy 1 1))))\n"
        "(zone (net A) (layer F.Cu) (connect_pads thru_hole_only (clearance 0.2)) (polygon (pts (xy 0 0) (xy 1 0) (xy 1 1))))\n";
    static const CpBoardConnect pads[] = {CP_BOARD_CONNECT_DEFAULT, CP_BOARD_CONNECT_RELIEF, CP_BOARD_CONNECT_SOLID,
                                          CP_BOARD_CONNECT_HOLES, CP_BOARD_CONNECT_DEFAULT, CP_BOARD_CONNECT_DEFAULT};
    static const CpBoardConnect zones[] = {CP_BOARD_CONNECT_RELIEF, CP_BOARD_CONNECT_SOLID, CP_BOARD_CONNECT_NONE,
                                           CP_BOARD_CONNECT_HOLES};
    static const uint16_t gaps[] = {508U, 300U, 0U, 508U}; /* In micrometres. */
    bool good = open_body(body);
    check(good, "open the board for the connections");
    if (!good) {
        return;
    }
    for (size_t i = 0U; i < sizeof pads / sizeof pads[0]; ++i) {
        good = (bool)(good && board_index.pads[i].connect == pads[i] && board_index.pads[i].thermal_gap == (i == 2U ? 400000 : 0));
    }
    check(good, "the connection of a pad");
    check((bool)(board_index.footprints[0].connect == CP_BOARD_CONNECT_NONE
                 && board_index.footprints[1].connect == CP_BOARD_CONNECT_DEFAULT), "the connection of a part");
    good = true;
    for (size_t i = 0U; i < sizeof zones / sizeof zones[0]; ++i) {
        good = (bool)(good && board_index.zones[i].connect == zones[i] && board_index.zones[i].thermal_gap == gaps[i]);
    }
    check(good, "the connection of a zone");
    cp_board_workspace_release(&board);
}

static void test_search(void)
{
    static const char body[] =
        "(segment (start 1 1) (end 2 1) (width 0.2) (layer F.Cu))\n"
        "(segment (start 1 1) (end 2 1) (width 0.2) (layer B.Cu))\n"
        "(via (at 5 5) (size 1) (drill 0.3) (layers F.Cu B.Cu))\n"
        "(gr_circle (center 8 8) (end 9 8) (layer F.Cu))\n";
    static const CpBoardBox all = {{0, 0}, {20000000, 20000000}};
    static const CpBoardBox edge = {{2100000, 0}, {2200000, 1000000}};
    static const CpBoardBox outside = {{2100001, 0}, {2200000, 1000000}};
    static const CpBoardBox via = {{5000000, 5000000}, {5000000, 5000000}};
    if (!open_body(body)) {
        check(false, "open the board for the search");
        return;
    }
    check((bool)(search("F.Cu", all) == 3U && search("B.Cu", all) == 2U
                 && search("In1.Cu", all) == 1U && search("F.Mask", all) == 0U),
          "search a layer");
    check((bool)(search("F.Cu", edge) == 1U && search("F.Cu", outside) == 0U
                 && search("B.Cu", via) == 1U), "search an area");
    cp_board_workspace_release(&board);
}

/* Change the board. If the reader refuses the new content, put the old
 * content back and give false. */
static bool change_board(const CpBoardChange *change, const char *text)
{
    static char old[TEXT_CAP];
    CpBoardChange back = {change->start, change->new_len, change->old_len};
    if (change->old_len > sizeof old) {
        return false;
    }
    memcpy(old, board.data + change->start, change->old_len);
    if (!board_replace(&board, change, text)) {
        return false;
    }
    if (cp_board_read(board.data, board.len, NULL, &info, &error)) {
        return true;
    }
    check(board_replace(&board, &back, old), "put the old content back");
    return false;
}

/* Update the index after a change, and compare it with a new index. */
static bool update_agrees(const CpBoardChange *change)
{
    static CpBoardIndex second;
    CpBoardWorkspace other;
    const char *difference = "the update";
    if (cp_board_index_update(&board_index, &board, change, &error)
        && file_write(work_path, board.data, board.len)
        && cp_board_workspace_open_indexed(&other, work_path, 0U, &error)) {
        difference = cp_board_index_build(&second, &other, &error)
            ? index_difference(&board_index, &second) : "the new index";
        cp_board_workspace_release(&other);
    }
    if (difference != NULL) {
        failures++;
        printf("FAIL update from %zu, %zu to %zu bytes: %s\n", change->start,
               change->old_len, change->new_len, difference);
    }
    return (bool)(difference == NULL);
}

static size_t place_of(const char *text)
{
    size_t len = strlen(text);
    for (size_t i = 0U; i + len <= board.len; ++i) {
        if (memcmp(board.data + i, text, len) == 0) {
            return i;
        }
    }
    failures++;
    printf("FAIL the board has no '%s'\n", text);
    return 0U;
}

static void edit(const char *old, const char *text)
{
    CpBoardChange change = {place_of(old), strlen(old), strlen(text)};
    check((bool)(change_board(&change, text) && update_agrees(&change)), old);
}

/* An update keeps the arrays. A build divides the memory again, so the spare
 * records of the arrays show which of the two was used. */
static void test_updates(void)
{
    static const char body[] =
        "(net 1 GND)\n"
        "(footprint a (layer F.Cu) (at 1 1) (property Reference U1 (at 0 0) (layer F.Cu))\n"
        "(fp_line (start 0 0) (end 1 0) (layer F.Cu))\n"
        "(pad 1 smd custom (at 0 0) (size 1 1) (layers F.Cu) (net GND)\n"
        "(primitives (gr_line (start 0 0) (end 3 0) (width 0.2))))\n"
        "(zone (layer F.Cu) (keepout (tracks not_allowed)) (polygon (pts (xy 0 0) (xy 1 0) (xy 1 1)))))\n"
        "(segment (start 0 0) (end 1 0) (width 0.2) (layer F.Cu) (net GND) (uuid \"first\"))\n"
        "(gr_text hello (at 1 1) (layer F.Cu))\n"
        "(footprint b (layer F.Cu) (at 5 5) (fp_text user x (at 0 0) (layer F.Cu))\n"
        "(fp_text_box x (start 0 0) (end 1 1) (layer F.Cu))\n"
        "(pad 1 thru_hole circle (at 0 0) (size 1 1) (drill 0.5) (layers *.Cu) (net N$1))\n"
        "(pad 2 smd custom (at 0 0) (size 1 1) (layers F.Cu)\n"
        "(primitives (gr_poly (pts (xy 0 0) (arc (start 1 0) (mid 2 1) (end 1 2)) (xy 0 2)) (width 0)))))\n"
        "(via (at 1 1) (size 0.6) (drill 0.3) (layers F.Cu B.Cu) (net N$1))\n"
        "(zone (net GND) (layer F.Cu) (polygon (pts (xy 0 0) (arc (start 1 0) (mid 2 1) (end 1 2)) (xy 1 1)))\n"
        "(filled_polygon (layer F.Cu) (pts (xy 0 0) (xy 1 0) (xy 1 1))))\n"
        "(gr_curve (pts (xy 0 0) (xy 1 1) (xy 2 1) (xy 3 0)) (layer Edge.Cuts))\n";
    if (!open_body(body)) {
        check(false, "open the board for the updates");
        return;
    }
    uint32_t space = board_index.capacity.tracks;
    edit("(segment", "(segment (start 5 5) (end 6 5) (width 0.3) (layer Nowhere) (net NEW))\n(segment");
    edit("(uuid \"first\")", "(uuid \"second\") (locked yes)");
    edit("(pad 1 smd custom", "(pad 7 smd rect (at 3 3) (size 1 1) (layers F.Cu) (net N$1))\n(pad 1 smd custom");
    edit("(gr_text hello (at 1 1) (layer F.Cu))", "");
    edit("(gr_curve (pts (xy 0 0) (xy 1 1) (xy 2 1) (xy 3 0)) (layer Edge.Cuts))", "");
    edit("(filled_polygon", "(filled_polygon (layer F.Cu) (pts (xy 4 4) (xy 5 4) (xy 5 5)))\n(filled_polygon");
    edit("(via (at 1 1) (size 0.6) (drill 0.3) (layers F.Cu B.Cu) (net N$1))\n", "\n");
    edit("(segment (start 5 5) (end 6 5)", "(arc (start 5 5) (mid 6 6) (end 7 5)");
    check(board_index.capacity.tracks == space, "an update keeps the arrays");
    edit("(arc (start 5 5) (mid 6 6)", "(segment (start 5 5) (end 6 5) (width 0.3) (layer F.Cu) (net 1))\n(arc (start 5 5) (mid 6 6)");
    check(board_index.capacity.tracks != space, "a net number needs a new build");
    edit("(net 1 GND)", "(net 1 PWR)");
    check(net_is(board_index.tracks[0].net, "PWR"), "a net list changes other objects");
    edit("\"B.Cu\" signal", "\"B.Cu\" power");
    check(board_index.layers[3].type == CP_BOARD_LAYER_POWER, "a change of the layer table");
    edit("(footprint a", "(net 2 X)\n(footprint a");
    edit("(footprint a", "(layers (0 \"F.Cu\" signal))\n(footprint a");
    check(board_index.layer_count == 1U, "a second layer table");
    cp_board_workspace_release(&board);
}

/* Copy, replace or remove one item. The items come from the index, so each
 * change is a whole object, or an object in a place that KiCad refuses. */
static CpBoardChange random_change(uint32_t *state, char *text, size_t capacity)
{
    const CpBoardItem *from = &board_index.items[next_random(state, board_index.counts.items)];
    const CpBoardItem *to = &board_index.items[next_random(state, board_index.counts.items)];
    CpBoardChange change = {to->start, 0U, 0U};
    uint32_t kind = next_random(state, 4U);
    if (kind > 0U && from->end - from->start <= capacity) {
        change.new_len = from->end - from->start;
        memcpy(text, board.data + from->start, change.new_len);
    }
    if (kind == 1U) {
        change.start = to->end;
    } else if (kind != 2U && to->ref.kind != CP_BOARD_KIND_NONE) {
        change.old_len = to->end - to->start;
    }
    return change;
}

/* Make many changes to a board. The reader refuses some of them. */
static void random_updates(const char *path, uint32_t edits, uint32_t seed)
{
    static char text[TEXT_CAP];
    uint32_t state = seed;
    uint32_t done = 0U;
    bool agrees = true;
    if (!open_path(path, 1048576U)) {
        check(false, "open the board for random changes");
        return;
    }
    for (uint32_t i = 0U; i < edits && agrees && board_index.counts.items > 0U; ++i) {
        CpBoardChange change = random_change(&state, text, sizeof text);
        if (change_board(&change, text)) {
            agrees = update_agrees(&change);
            done++;
        }
    }
    check(agrees, "an update gives the same index as a new build");
    check(done >= edits / 2U, "most of the random changes make a valid board");
    cp_board_workspace_release(&board);
}

static void test_limits(void)
{
    static const size_t sizes[] = {0U, 1U, 15U, 16U, 17U, 1000U};
    if (!open_path(fixture_path, 0U)) {
        check(false, "open the fixture for the limits");
        return;
    }
    size_t used = board_index.memory_used;
    check((bool)((uintptr_t)board.index % 16U == 0U && used <= board.index_size),
          "the memory of the index");
    /* Without spare records the index needs less, but never more than given. */
    size_t complete = board.index_size;
    size_t smallest = 0U;
    for (size_t size = 0U; size <= used; size += 1024U) {
        board.index_size = size;
        if (cp_board_index_build(&board_index, &board, &error)) {
            smallest = smallest == 0U ? size : smallest;
            check(board_index.memory_used <= size, "the index stays in its memory");
        } else {
            check((bool)(smallest == 0U && cp_text_is(error.reason, "limit_exceeded")
                         && board_index.items == NULL), "the memory is too small");
        }
    }
    check((bool)(smallest > 0U && smallest < used), "a build without spare records");
    board.index_size = smallest;
    CpBoardChange change = {place_of("\t(segment"), 0U, 9U};
    check((bool)(cp_board_index_build(&board_index, &board, &error)
                 && change_board(&change, "(segment)")
                 && cp_board_index_update(&board_index, &board, &change, &error)
                 && board_index.counts.tracks == 7U), "an update without spare records");
    board.index_size = complete;
    cp_board_workspace_release(&board);
    check((bool)(cp_board_workspace_open(&board, fixture_path, &error)
                 && !cp_board_index_build(&board_index, &board, &error)
                 && cp_text_is(error.reason, "limit_exceeded")), "a board without index memory");
    cp_board_workspace_release(&board);
    for (size_t i = 0U; i < sizeof sizes / sizeof sizes[0]; ++i) {
        if (!file_write(work_path, panel, sizes[i])
            || !cp_board_workspace_open_indexed(&board, work_path, sizes[i], &error)) {
            check(false, "open a small file");
            continue;
        }
        check((bool)((uintptr_t)board.index % 16U == 0U
                     && board.capacity >= sizes[i] + (size_t)CP_BOARD_EDIT_SLACK
                     && board.index >= (unsigned char *)board.data + board.capacity
                     && board.index_size >= (size_t)CP_BOARD_INDEX_BASE),
              "the parts of a small allocation");
        board.data[board.capacity - 1U] = 'x';
        board.index[board.index_size - 1U] = 1U;
        cp_board_workspace_release(&board);
    }
}

/* No allocation is larger than 256 MiB and 128 bytes, plus the bytes that
 * align the index. */
static void test_large_files(void)
{
    static const size_t missing[] = {0U, 1U, 20971520U};
    for (size_t i = 0U; i < sizeof missing / sizeof missing[0]; ++i) {
        size_t size = (size_t)CP_BOARD_MAX_BYTES - missing[i];
        FILE *file = fopen(work_path, "wb");
        bool written = (bool)(file != NULL && fseek(file, (long)size - 1L, SEEK_SET) == 0
                              && fputc('x', file) == 'x');
        if (file == NULL || fclose(file) != 0 || !written
            || !cp_board_workspace_open_indexed(&board, work_path, SIZE_MAX, &error)) {
            check(false, "open a file near the size limit");
            continue;
        }
        size_t total = (size_t)(board.index - (unsigned char *)board.data) + board.index_size;
        check((bool)(board.len == size && total <= (size_t)CP_BOARD_MAX_BYTES + 128U
                     && board.capacity >= size + (size_t)CP_BOARD_EDIT_SLACK),
              "the allocation for a large file");
        check((bool)(missing[i] < 2U
                     || (board.capacity == size + (size_t)CP_BOARD_MAX_EDIT
                         && board.index_size > 4000000U)), "the parts of a large allocation");
        cp_board_workspace_release(&board);
    }
    check(file_write(work_path, "", 0U), "remove the content of the large file");
}

typedef struct {
    double angle;
    CpBoardPoint point;
} TurnCase;

/* Round each product before the sum. A processor with a joined step for the
 * product and the sum must give the same position. These sums are almost a half
 * nanometre, so one joined step changes the result. */
static int32_t sum_of_products(double left, double sine, double right, double cosine)
{
    volatile double first = left * sine;
    volatile double second = right * cosine;
    double sum = first + second;
    return (int32_t)(sum < 0.0 ? sum - 0.5 : sum + 0.5);
}

static void test_rotation(void)
{
    static const TurnCase cases[] = {
        {30.0, {-29354524, 84682402}}, {120.0, {-45246218, -88063572}},
        {120.0, {-98222794, 80198051}}, {150.0, {29354524, 51113664}},
        {210.0, {-88063572, -76458946}}, {330.0, {-37220045, 65403440}},
        {22.5, {-71374344, 97077814}}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const TurnCase *turn = &cases[i];
        double radians = turn->angle * (3.14159265358979323846 / 180.0);
        char body[256];
        int written = snprintf(body, sizeof body,
            "(footprint a (layer F.Cu) (at 0 0 %.1f)\n"
            "(pad 1 smd rect (at %.6f %.6f) (size 1 1) (layers F.Cu)))\n", turn->angle,
            (double)turn->point.x / 1e6, (double)turn->point.y / 1e6);
        if (written <= 0 || (size_t)written >= sizeof body || !open_body(body)) {
            check(false, "open the board with a rotated part");
            continue;
        }
        check(point_is(board_index.pads[0].position,
                  sum_of_products(turn->point.y, sin(radians), turn->point.x, cos(radians)),
                  sum_of_products(turn->point.y, cos(radians), -turn->point.x, sin(radians))),
              "the position of a pad in a rotated part");
        cp_board_workspace_release(&board);
    }
}

/* Fill a board with one kind of object in the form that KiCad writes. */
static size_t dense_board(const char *object, uint32_t count)
{
    static const char start[] = "(kicad_pcb\n\t(version 20260206)\n\t(generator \"pcbnew\")\n"
        "\t(generator_version \"10.0\")\n\t(layers\n\t\t(0 \"F.Cu\" signal)\n"
        "\t\t(2 \"B.Cu\" signal)\n\t)\n";
    size_t object_len = strlen(object);
    size_t len = sizeof start - 1U;
    memcpy(panel, start, len);
    for (uint32_t i = 0U; i < count && len + object_len + 3U < sizeof panel; ++i) {
        memcpy(panel + len, object, object_len);
        len += object_len;
    }
    memcpy(panel + len, ")\n", 2U);
    return len + 2U;
}

/* A board can have almost only one kind of object. Each kind and number must
 * fit in the memory that an open gives to the index. */
static void test_dense_boards(void)
{
#define UUID "(uuid \"01234567-89ab-4def-8123-456789abcdef\")"
    static const char *const objects[] = {
        "\t(via\n\t\t(at 1 1)\n\t\t(size 0.6)\n\t\t(drill 0.3)\n\t\t(layers \"F.Cu\" \"B.Cu\")\n"
        "\t\t" UUID "\n\t)\n",
        "\t(segment\n\t\t(start 1 1)\n\t\t(end 2 2)\n\t\t(width 0.2)\n\t\t(layer \"F.Cu\")\n"
        "\t\t(net \"A\")\n\t\t" UUID "\n\t)\n",
        "\t(footprint \"\"\n\t\t(layer \"F.Cu\")\n\t\t" UUID "\n\t\t(at 1 1)\n"
        "\t\t(pad \"\" smd rect\n\t\t\t(at 0 0)\n\t\t\t(size 1 1)\n\t\t\t(layers \"F.Cu\")\n"
        "\t\t\t" UUID "\n\t\t)\n\t)\n",
        "\t(gr_line\n\t\t(start 1 1)\n\t\t(end 2 2)\n\t\t(layer \"F.Cu\")\n\t\t" UUID "\n\t)\n",
        "\t(gr_text \"\"\n\t\t(at 1 1 0)\n\t\t(layer \"F.Cu\")\n\t\t" UUID "\n\t)\n",
        "\t(zone\n\t\t(layer \"F.Cu\")\n\t\t" UUID "\n\t\t(polygon\n\t\t\t(pts\n"
        "\t\t\t\t(xy 1 1) (xy 2 1) (xy 2 2)\n\t\t\t)\n\t\t)\n\t)\n",
        "\t(group \"\"\n\t\t" UUID "\n\t)\n"
    };
#undef UUID
    static const uint32_t counts[] = {1000U, 10000U};
    for (size_t i = 0U; i < sizeof objects / sizeof objects[0]; ++i) {
        for (size_t j = 0U; j < sizeof counts / sizeof counts[0]; ++j) {
            size_t len = dense_board(objects[i], counts[j]);
            if (!file_write(work_path, panel, len) || !open_path(work_path, 0U)) {
                check(false, "the index of a board with one kind of object");
                continue;
            }
            /* The board also has three header lists and the layer table. */
            check(board_index.counts.items == counts[j] + 4U, "the number of equal objects");
            check(board_index.memory_used <= len * 3U + 65536U,
                  "KiCad's objects need less than three bytes for each byte");
            cp_board_workspace_release(&board);
        }
    }
}

/* Build again in memory with old content. The result must not depend on it. */
static bool same_in_used_memory(void)
{
    static CpBoardIndex second;
    static _Alignas(16) unsigned char memory[1048576];
    CpBoardWorkspace other = board;
    other.index = memory;
    other.index_size = sizeof memory;
    memset(memory, 0xAA, sizeof memory);
    return (bool)(cp_board_index_build(&second, &other, &error)
                  && index_difference(&board_index, &second) == NULL);
}

/* A list that occurs two times adds its points or primitives to the first. */
static void test_repeated_lists(void)
{
    static const char body[] =
        "(footprint a (layer F.Cu) (at 0 0)\n"
        "(pad 1 smd custom (at 0 0) (size 1 1) (layers F.Cu) (options (anchor circle))\n"
        "(primitives (gr_line (start 0 0) (end 3 0) (width 0.2)))\n"
        "(primitives (gr_line (start 0 0) (end 0 4) (width 0.2)) (gr_line (start 0 0) (end 1 1) (width 0.2))))\n"
        "(pad 2 thru_hole custom (at 0 0) (size 1 1) (drill 0.5) (layers *.Cu) (options (anchor circle))\n"
        "(padstack (mode front_inner_back) (layer Inner (shape custom) (size 1 1) (options (anchor circle))\n"
        "(primitives (gr_line (start 0 0) (end 5 0) (width 0.2)))\n"
        "(primitives (gr_line (start 0 0) (end 0 6) (width 0.2))))))\n"
        "(fp_poly (pts (xy 0 0) (xy 1 0) (xy 1 1)) (pts (xy 7 7) (xy 8 7) (xy 8 8)) (width 0) (layer F.Cu)))\n"
        "(zone (layer F.Cu) (polygon (pts (xy 0 0) (xy 9 0)) (pts (xy 9 9) (arc (start 9 9) (mid 5 10) (end 1 9)))))\n";
    static const int32_t first[4] = {-500000, -500000, 3100000, 4100000};
    static const int32_t inner[4] = {-500000, -500000, 5100000, 6100000};
    static const int32_t poly[4] = {0, 0, 8000000, 8000000};
    if (!open_body(body)) {
        check(false, "open the board with repeated lists");
        return;
    }
    const CpBoardIndex *index = &board_index;
    CpBoardRef stack = {CP_BOARD_KIND_PAD, 1U};
    const CpBoardCopper *copper = cp_board_copper_at(index, stack, 1U);
    check((bool)(index->copper[0].primitive_count == 3U && box_is(index->pads[0].box, first)),
          "two lists of primitives in a pad");
    check((bool)(copper != NULL && copper->primitive_count == 2U && box_is(copper->box, inner)),
          "two lists of primitives in a pad stack");
    check((bool)(index->counts.shapes == 6U && index->shapes[5].point_count == 6U
                 && box_is(index->shapes[5].box, poly)), "two lists of points in a polygon");
    check((bool)(index->polygons[0].point_count == 6U && index->polygons[0].arc_count == 1U),
          "two lists of points in a zone");
    check(same_in_used_memory(), "the index does not depend on the old content of its memory");
    cp_board_workspace_release(&board);
}

/* cp_board_read accepts these boards, but KiCad does not write them. */
static void test_unsupported(void)
{
    static const char *const bodies[] = {
        "(footprint a (layer F.Cu) (at 0 0) (pad 1 thru_hole custom (at 0 0) (size 1 1) (drill 0.5)\n"
        "(layers *.Cu) (primitives (gr_line (start 0 0) (end 3 0) (width 0.2)))\n"
        "(padstack (layer B.Cu (shape custom) (primitives (gr_line (start 0 0) (end 5 0)))))\n"
        "(primitives (gr_line (start 0 0) (end 0 4) (width 0.2)))))\n",
        "(gr_curve (pts (xy 0 0) (xy 1 1) (xy 2 0)) (layer F.Cu))\n",
        "(gr_curve (pts (xy 0 0) (xy 1 1) (xy 2 0) (xy 3 0) (xy 4 0)) (layer F.Cu))\n"
    };
    for (size_t i = 0U; i < sizeof bodies / sizeof bodies[0]; ++i) {
        check((bool)(!open_body(bodies[i]) && cp_text_is(error.reason, "unsupported_object")
                     && error.status == CP_STATUS_INPUT), "an object that KiCad does not write");
    }
}

/* KiCad 10.0.9 gives these nets, sizes and ratios. */
static void test_corrections(void)
{
    static const char body[] =
        "(zone (net GND) (layer F.Cu) (keepout (tracks not_allowed)) (polygon (pts (xy 0 0) (xy 9 0) (xy 9 9))))\n"
        "(zone (net GND) (layer F.Mask) (polygon (pts (xy 0 0) (xy 9 0) (xy 9 9))))\n"
        "(zone (net VCC) (layers F.Cu F.Mask) (polygon (pts (xy 0 0) (xy 9 0) (xy 9 9))))\n"
        "(footprint a (layer F.Cu) (at 0 0)\n"
        "(pad 1 smd roundrect (at 0 0) (size 0 1) (layers F.Cu) (roundrect_rratio 0.8))\n"
        "(pad 2 smd roundrect (at 0 0) (size 1 1) (layers F.Cu) (roundrect_rratio 1e500))\n"
        "(pad 3 smd roundrect (at 0 0) (size 1 1) (layers F.Cu) (roundrect_rratio -1) (chamfer_ratio 0e500))\n"
        "(pad 4 smd roundrect (at 0 0) (size 1 1) (layers F.Cu))\n"
        "(pad 5 smd custom (at 0 0) (size 1 1) (layers F.Cu)))\n"
        "(zone (net GND) (layer F.Cu) (placement (enabled yes)) (polygon (pts (xy 0 0) (xy 9 0) (xy 9 9))))\n";
    if (!open_body(body)) {
        check(false, "open the board with corrected values");
        return;
    }
    const CpBoardCopper *copper = board_index.copper;
    check((bool)(board_index.net_count == 1U && net_is(board_index.zones[2].net, "VCC")
                 && board_index.zones[0].net == CP_BOARD_NONE
                 && board_index.zones[1].net == CP_BOARD_NONE
                 && board_index.zones[3].rule_area
                 && board_index.zones[3].net == CP_BOARD_NONE), "a zone without copper has no net");
    check((bool)(point_is(copper[0].size, 1000, 1000) && copper[0].round_ratio == 0.5
                 && copper[1].round_ratio == 0.5 && copper[2].round_ratio == 0.0
                 && copper[2].chamfer_ratio == 0.0), "sizes and ratios stay in their limits");
    check((bool)(copper[3].round_ratio == 0.25 && copper[3].chamfer_ratio == 0.2
                 && copper[4].anchor == CP_BOARD_OUTLINE_CIRCLE),
          "the values of a pad without the fields");
    cp_board_workspace_release(&board);
}

/* KiCad 10.0.9 shows a board text with the word "hide". */
static void test_unmeasured(void)
{
    static const char body[] =
        "(gr_text x (at 0 0) (layer F.Cu) (effects (font (size 1 1)) (hide yes)))\n"
        "(footprint a (layer F.Cu) (at 0 0) (fp_text user x (at 0 0) (layer F.Cu) (hide yes))\n"
        "(pad 1 thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers *.Cu) (back_post_machining countersink (size 1.5) (angle 90))))\n"
        "(gr_text_box x (start 0 0) (end 9 9) (layer B.Cu))\n"
        "(generated (uuid \"g\") (type tuning_pattern) (layer F.Cu))\n"
        "(point (at 0 0) (layer F.Cu))\n"
        "(via (at 1 1) (size 0.6) (drill 0.3) (layers F.Cu B.Cu) (front_post_machining counterbore (size 1) (depth 0.1)))\n"
        "(gr_text x (at 0 0) (layer F.Mask))\n";
    static const CpBoardLayerSet front = {{1U, 0U}};
    static const CpBoardLayerSet inner = {{2U, 0U}};
    static const CpBoardLayerSet mask = {{16U, 0U}};
    if (!open_body(body)) {
        check(false, "open the board with copper without an outline");
        return;
    }
    check((bool)(board_index.unmeasured_copper == 4U
                 && cp_board_unmeasured(&board_index, front) == 3U
                 && cp_board_unmeasured(&board_index, inner) == 2U
                 && cp_board_unmeasured(&board_index, mask) == 0U),
          "the number of objects without an outline");
    check((bool)(board_index.pads[0].drills.machined && board_index.vias[0].drills.machined),
          "a counterbore and a countersink");
    cp_board_workspace_release(&board);
}

/* A board of another tool can name each net by its number. The time must grow
 * with the size of the board, and not with its square. */
static void test_numbered_nets(void)
{
    enum { NUMBERS = 30000 };
    size_t len = dense_board("", 0U) - 2U;
    for (int i = 0; i < 2 * (int)NUMBERS; ++i) {
        int number = i < (int)NUMBERS ? i + 1 : 2 * (int)NUMBERS - i;
        int written = snprintf(panel + len, sizeof panel - len, i < (int)NUMBERS
            ? "(net %d \"N%d\")\n"
            : "(segment (start 0 0) (end 1 0) (width 0.2) (layer F.Cu) (net %d))\n",
            number, number);
        len += written > 0 ? (size_t)written : 0U;
    }
    memcpy(panel + len, ")\n", 2U);
    clock_t start = clock();
    if (!file_write(work_path, panel, len + 2U) || !open_path(work_path, 0U)) {
        check(false, "open the board with net numbers");
        return;
    }
    double seconds = (double)(clock() - start) / (double)CLOCKS_PER_SEC;
    check((bool)(board_index.net_count == (uint32_t)NUMBERS
                 && net_is(board_index.tracks[0].net, "N30000")
                 && net_is(board_index.tracks[NUMBERS - 1].net, "N1")), "nets with numbers");
    check(seconds < 5.0, "the time for nets with numbers");
    cp_board_workspace_release(&board);
}

/* The reader accepts each of these forms, although KiCad writes only one. */
static void test_number_forms(void)
{
    static const char body[] =
        "(footprint a (layer F.Cu) (at 0 0)\n"
        "(pad 1 smd roundrect (at 0 0 -90) (size 1 1) (layers F.Cu) (roundrect_rratio 2.5e-1))\n"
        "(pad 2 smd roundrect (at 0 0 -1e12) (size 1 1) (layers F.Cu) (roundrect_rratio 0.125000000000000000001))\n"
        "(pad 3 smd roundrect (at 0 0 810.5) (size 1 1) (layers F.Cu) (roundrect_rratio 100000000000000000e-18)))\n"
        "(zone (layer F.Cu) (priority 7) (polygon (pts (xy 0 0) (xy 9 0) (xy 9 9))))\n";
    if (!open_body(body)) {
        check(false, "open the board with number forms");
        return;
    }
    const CpBoardPad *pads = board_index.pads;
    const CpBoardCopper *copper = board_index.copper;
    check((bool)(pads[0].angle == 270.0 && pads[1].angle == 0.0 && pads[2].angle == 90.5),
          "the forms of an angle");
    check((bool)(copper[0].round_ratio == 0.25 && copper[1].round_ratio == 0.125
                 && fabs(copper[2].round_ratio - 0.1) < 1e-15), "the forms of a ratio");
    check(board_index.zones[0].priority == 7U, "a whole number");
    cp_board_workspace_release(&board);
}

/* The index refuses a text that ends too early, at each position. */
static void test_cut_text(void)
{
    if (!open_path(fixture_path, 0U)) {
        check(false, "open the fixture for the cut text");
        return;
    }
    size_t complete = board.len;
    uint32_t built = 0U;
    while (complete > 0U && board.data[complete - 1U] != ')') {
        complete--;
    }
    for (size_t len = 0U; len < complete; len += 101U) {
        board.len = len;
        built += cp_board_index_build(&board_index, &board, &error) ? 1U : 0U;
    }
    board.len = complete - 1U;
    check((bool)(built == 0U && !cp_board_index_build(&board_index, &board, &error)
                 && error.status == CP_STATUS_INPUT), "a text that ends too early");
    board.len = complete;
    check(cp_board_index_build(&board_index, &board, &error), "the complete text");
    cp_board_workspace_release(&board);
}

/* cp_board_read refuses points in a line. The index must stay in its arrays for
 * such a text, also in memory with old content. */
static void test_refused_text(void)
{
    static const char text[] =
        "(kicad_pcb (layers (0 F.Cu signal))\n"
        "(fp_line (start 0 0) (end 1 0) (pts (xy 0 0) (arc (start 1 0) (mid 2 1) (end 1 2))) (layer F.Cu))\n"
        "(gr_circle (center 0 0) (end 1 0) (pts (arc (start 1 0) (mid 2 1) (end 1 2))) (layer F.Cu))\n"
        "(via (at 0 0) (size 1) (layers F.Cu) (padstack (layer F.Cu (size 0.5) (primitives (gr_line (start 0 0) (end 1 1)))))))\n";
    if (!file_write(work_path, text, sizeof text - 1U)
        || !cp_board_workspace_open_indexed(&board, work_path, 0U, &error)) {
        check(false, "open a text that is not a board");
        return;
    }
    check((bool)(!cp_board_read(board.data, board.len, NULL, &info, &error)
                 && cp_board_index_build(&board_index, &board, &error)
                 && board_index.counts.shapes == 2U && board_index.shapes[0].arc_count == 0U
                 && board_index.shapes[1].arc_count == 0U
                 && board_index.counts.vias == 1U && same_in_used_memory()),
          "points in a line and in a circle, and primitives in a via");
    cp_board_workspace_release(&board);
}

static void test_panel(void)
{
    size_t len = panel_write(panel, sizeof panel);
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    if (len == 0U || !file_write(work_path, panel, len) || !open_path(work_path, 0U)) {
        check(false, "open the panel");
        return;
    }
    check((bool)(board_index.counts.footprints == (uint32_t)PANEL_PARTS
                 && board_index.counts.pads == (uint32_t)PANEL_PADS
                 && board_index.net_count == (uint32_t)PANEL_NETS
                 && board_index.copper_count == 4U && board_index.missing_layers == 0U),
          "the counts of the panel");
    check((bool)(cp_board_uuid_find(&board_index, "5a000000-0000-4000-8000-000000000001",
                                    &ref) == 1U && ref.kind == CP_BOARD_KIND_FOOTPRINT
                 && ref.index == 0U), "the first object of the panel");
    cp_board_workspace_release(&board);
}

int main(int argc, char **argv)
{
    cp_error_clear(&error);
    if (argc != 3
        || snprintf(fixture_path, sizeof fixture_path,
                    "%s/kicad-10/current/all-objects.kicad_pcb", argv[1]) <= 0
        || snprintf(work_path, sizeof work_path, "%s/board-index.kicad_pcb", argv[2]) <= 0) {
        return 2;
    }
    test_fixture();
    test_copper_states();
    test_plated_layers();
    test_texts();
    test_names();
    test_nets();
    test_line_widths();
    test_missing_sizes();
    test_connections();
    test_search();
    test_updates();
    test_rotation();
    test_dense_boards();
    test_repeated_lists();
    test_unsupported();
    test_corrections();
    test_unmeasured();
    test_number_forms();
    test_cut_text();
    test_refused_text();
    test_numbered_nets();
    test_panel();
    random_updates(fixture_path, (uint32_t)EDITS, 1U);
    if (file_write(work_path, panel, panel_write(panel, sizeof panel))) {
        random_updates(work_path, (uint32_t)PANEL_EDITS, 2U);
    }
    test_limits();
    test_large_files();
    if (failures != 0) {
        return 1;
    }
    return puts("PASS unit_board_index") == EOF ? 1 : 0;
}
