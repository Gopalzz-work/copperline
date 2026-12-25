/* Tests of the board pictures and their text with small boards that are
 * written here. Each test shows one property of a picture or its text.
 * Usage: copperline-view-board-tests <work-directory> */
#include <stdio.h>
#include <string.h>
#include "../src/board.h"
#include "../src/board_index.h"
#include "../src/board_workspace.h"
#include "../src/text.h"
#include "../src/view_board.h"
#include "../src/view_cover.h"
#include "../src/view_facts.h"
#include "../src/view_text.h"

enum {
    TEXT_CAP = 400000,
    ALL_TEXT = 1000000,
    MANY = 40000,
    WORK_TRACKS = 45000,
    WORK_PADS = 1500
};

static int failures = 0;
static const char *directory = "";
static CpView view;
static CpViewFacts facts;
static CpBoardIndex index_storage;
static CpBoardWorkspace workspace;
static bool is_open = false;
static CpError error;
/* All pages of the text of the last picture. */
static char text[ALL_TEXT];
static size_t text_len = 0U;
static size_t text_lines = 0U;

static const char header[] =
    "(kicad_pcb\n\t(version 20260206)\n\t(generator \"pcbnew\")\n\t(generator_version \"10.0\")\n"
    "\t(general (thickness 1.6) (legacy_teardrops no))\n\t(paper \"A4\")\n"
    "\t(layers (0 \"F.Cu\" signal) (4 \"In1.Cu\" signal) (6 \"In2.Cu\" signal) (2 \"B.Cu\" signal)\n"
    "\t\t(5 \"F.SilkS\" user) (7 \"B.SilkS\" user) (1 \"F.Mask\" user) (3 \"B.Mask\" user)\n"
    "\t\t(13 \"F.Paste\" user) (15 \"B.Paste\" user) (25 \"Edge.Cuts\" user) (35 \"F.Fab\" user))\n"
    "\t(setup (pad_to_mask_clearance 0))\n";
static const char edge[] =
    "\t(gr_rect (start 0 0) (end 20 20) (stroke (width 0.1) (type default)) (fill no)"
    " (layer \"Edge.Cuts\") (uuid \"e0000000-0000-4000-8000-000000000001\"))\n";

static void check(bool ok, const char *label)
{
    if (!ok) {
        failures++;
        printf("FAIL %s (%s: %s)\n", label, error.reason, error.message);
    }
}

/* The same with ten copper layers. */
static const char many_layers[] =
    "(kicad_pcb\n\t(version 20260206)\n\t(generator \"pcbnew\")\n\t(generator_version \"10.0\")\n"
    "\t(general (thickness 1.6))\n\t(paper \"A4\")\n\t(layers (0 \"F.Cu\" signal) (4 \"In1.Cu\" signal)"
    " (6 \"In2.Cu\" signal) (8 \"In3.Cu\" signal) (10 \"In4.Cu\" signal) (12 \"In5.Cu\" signal)"
    " (14 \"In6.Cu\" signal) (16 \"In7.Cu\" signal) (18 \"In8.Cu\" signal) (2 \"B.Cu\" signal)"
    " (25 \"Edge.Cuts\" user))\n\t(setup (pad_to_mask_clearance 0))\n";

static const char *board_header = header;

static FILE *start_board(char path[CP_PATH_CAP], const char *name)
{
    (void)snprintf(path, CP_PATH_CAP, "%s/%s.kicad_pcb", directory, name);
    FILE *out = fopen(path, "wb");
    if (out != NULL) {
        (void)fputs(board_header, out);
    }
    return out;
}

static void close_board(void)
{
    if (is_open) {
        cp_board_workspace_release(&workspace);
    }
    is_open = false;
}

/* Close the file, read it and build the index. */
static bool open_board(FILE *out, const char *path)
{
    CpBoardInfo info;
    close_board();
    cp_board_info_init(&info);
    if (out == NULL || fputs(")\n", out) == EOF || fclose(out) != 0) {
        check(false, "write a board");
        return false;
    }
    is_open = cp_board_workspace_open_indexed(&workspace, path, 0U, &error);
    bool ok = (bool)(is_open && cp_board_read(workspace.data, workspace.len, NULL, &info, &error)
                     && cp_board_index_build(&index_storage, &workspace, &error));
    check(ok, path);
    return ok;
}

static bool board(const char *name, const char *body)
{
    char path[CP_PATH_CAP];
    FILE *out = start_board(path, name);
    if (out != NULL) {
        (void)fputs(body, out);
    }
    return open_board(out, path);
}

static CpViewRequest request(CpViewCrop crop, const char *name)
{
    static const CpViewRequest empty = {0};
    CpViewRequest result = empty;
    result.crop = crop;
    result.name = name;
    result.size = CP_VIEW_DEFAULT_SIZE;
    if (crop == CP_VIEW_OBJECTS) {
        result.name = NULL;
        result.objects[0] = name;
        result.object_count = 1U;
    }
    return result;
}

static CpViewRequest area_request(int64_t left, int64_t top, int64_t width, int64_t height)
{
    CpViewRequest result = request(CP_VIEW_AREA, NULL);
    result.area.left = left * 1000;
    result.area.top = top * 1000;
    result.area.right = (left + width) * 1000;
    result.area.bottom = (top + height) * 1000;
    return result;
}

/* Collect all pages. Each page starts where the last one ended, and the lines
 * of all pages are the total. */
static void read_text(void)
{
    size_t next = 1U;
    text_len = 0U;
    text_lines = 0U;
    for (size_t page = 0U; page < 2000U && next > 0U; ++page) {
        check(cp_view_facts_write(&facts, &view, &index_storage, next, &error), "work of the text");
        check(facts.first == next && facts.len == strlen(facts.text), "page");
        if (text_len + facts.len >= sizeof text) {
            check(false, "text is too long for this test");
            break;
        }
        memcpy(text + text_len, facts.text, facts.len + 1U);
        text_len += facts.len;
        for (size_t i = 0U; i < facts.len; ++i) {
            text_lines += facts.text[i] == '\n' ? 1U : 0U;
        }
        check(facts.next == 0U || facts.next == text_lines + 1U, "start of the next page");
        next = facts.next;
    }
    check(next == 0U && text_lines == facts.total, "number of lines");
}

static bool draw(const CpViewRequest *wanted)
{
    static const CpError no_error = {0};
    error = no_error;
    text[0] = '\0';
    if (!cp_view_render(&view, &index_storage, wanted, &error)) {
        return false;
    }
    read_text();
    return true;
}

static bool has(const char *part)
{
    return (bool)(strstr(text, part) != NULL);
}

static void expect(const char *part)
{
    if (!has(part)) {
        failures++;
        printf("FAIL the text has no '%s':\n%s\n", part, text);
    }
}

static void expect_not(const char *part)
{
    if (has(part)) {
        failures++;
        printf("FAIL the text has '%s':\n%s\n", part, text);
    }
}

/* The colour at a board position in micrometres. */
static CpCanvasColour colour_at(int32_t x, int32_t y)
{
    const CpBoardPoint point = {x * 1000, y * 1000};
    CpCanvasPoint place = cp_view_point(&view.scene.frame, point);
    return cp_canvas_pixel(&view.canvas, place.x / CP_CANVAS_UNIT, place.y / CP_CANVAS_UNIT);
}

static bool is_empty_at(int32_t x, int32_t y)
{
    CpCanvasColour colour = colour_at(x, y);
    /* The board colour with or without a line of the ruler over it. */
    return (bool)(colour.red < 40U && colour.green < 48U && colour.blue < 58U);
}

static bool has_label(const char *name)
{
    for (size_t i = 0U; i < view.labels.count; ++i) {
        if (strcmp(view.labels.items[i].text, name) == 0) {
            return true;
        }
    }
    return false;
}

/* ---- Copper that KiCad removes ------------------------------------------- */

#define VIA_OF(net, x, y, id) \
    "\t(via (at " x " " y ") (size 1) (drill 0.4) (layers \"F.Cu\" \"B.Cu\")" \
    " (remove_unused_layers yes) (keep_end_layers yes)" net " (uuid \"" id "\"))\n"
#define VIA(x, y, id) VIA_OF(" (net \"A\")", x, y, id)
#define TRACK(points, layer, net, id) \
    "\t(segment " points " (width 0.2) (layer \"" layer "\") (net \"" net "\") (uuid \"" id "\"))\n"

/* With more pads and vias than the lists can have, all of them are compared. The
 * result is the same, and each comparison counts as work. */
static void check_full_table(void)
{
    enum { CHECKS = 256 };
    static const CpBoardCopper *fast[CHECKS];
    uint32_t vias = index_storage.counts.vias;
    uint32_t rings = 0U;
    check(vias > 0U && vias <= (uint32_t)CHECKS / 4U, "number of vias");
    for (uint32_t i = 0U; i < (uint32_t)CHECKS * 2U; ++i) {
        const CpBoardRef ref = {CP_BOARD_KIND_VIA, (i % (uint32_t)CHECKS) / 4U};
        uint64_t steps = 0U;
        if (i == (uint32_t)CHECKS) {
            view.table.complete = false;
            for (size_t k = 0U; k < (size_t)CP_VIEW_NEAR_HEADS; ++k) {
                view.table.heads[k] = UINT32_MAX;
            }
        }
        if (ref.index >= vias) {
            continue;
        }
        const CpBoardCopper *ring = cp_view_ring(&index_storage, &view.table, ref,
                                                 (CpBoardLayer)(i % 4U), &steps);
        if (i < (uint32_t)CHECKS) {
            fast[i] = ring;
            rings += ring != NULL ? 1U : 0U;
        } else {
            check(ring == fast[i - (uint32_t)CHECKS], "ring with a full table");
            check(ring != NULL || steps > (uint64_t)vias * 8U, "work of the comparisons");
        }
    }
    check(rings > 0U && rings < vias * 4U, "rings and removed rings");
}

/* KiCad 10.0.9 gives the same rings for each of these connections. A track must
 * touch the hole. A graphic shape does not count as a connection. */
static void test_removed_rings(void)
{
    static const char body[] =
        VIA("5", "5", "10000000-0000-4000-8000-000000000001")
        VIA("13", "7", "10000000-0000-4000-8000-000000000002")
        TRACK("(start 5 5) (end 15 15)", "In1.Cu", "A", "10000000-0000-4000-8000-000000000003")
        "\t(gr_line (start 13 7) (end 13 9) (stroke (width 0.2) (type default)) (layer \"In2.Cu\")"
        " (net \"A\") (uuid \"10000000-0000-4000-8000-000000000004\"))\n"
        VIA("3", "17", "10000000-0000-4000-8000-000000000005")
        TRACK("(start 1 16.69) (end 6 16.69)", "In1.Cu", "A", "10000000-0000-4000-8000-000000000006")
        TRACK("(start 1 17.31) (end 6 17.31)", "In2.Cu", "A", "10000000-0000-4000-8000-000000000007")
        VIA("9", "17", "10000000-0000-4000-8000-000000000008")
        TRACK("(start 7 16.71) (end 11 16.71)", "In1.Cu", "A", "10000000-0000-4000-8000-000000000009")
        "\t(arc (start 8.71 17) (mid 8.21 17.5) (end 7.71 17) (width 0.2) (layer \"In2.Cu\") (net \"A\")"
        " (uuid \"10000000-0000-4000-8000-000000000010\"))\n"
        VIA("17", "3", "10000000-0000-4000-8000-000000000011")
        VIA("17.9", "3", "10000000-0000-4000-8000-000000000012")
        VIA("17", "10", "10000000-0000-4000-8000-000000000013")
        VIA("18", "10", "10000000-0000-4000-8000-000000000014")
        VIA("17", "13", "10000000-0000-4000-8000-000000000015")
        VIA("17.999999", "13", "10000000-0000-4000-8000-000000000016")
        VIA("4", "11", "10000000-0000-4000-8000-000000000017")
        TRACK("(start 2 11.3) (end 6 11.3)", "In1.Cu", "A", "10000000-0000-4000-8000-000000000018")
        TRACK("(start 2 11.299999) (end 6 11.299999)", "In2.Cu", "A", "10000000-0000-4000-8000-000000000019");
    CpViewRequest inner = area_request(0, 0, 20000, 20000);
    inner.layers = "In1.Cu";
    if (!board("removed-rings", body)) {
        return;
    }
    check(draw(&inner), "inner layer");
    check(!is_empty_at(5350, 5000), "a ring with a track");
    check(is_empty_at(13350, 7000), "no ring where KiCad removed it");
    check(!is_empty_at(13215, 7000) && is_empty_at(13000, 7100), "outline of a hole without copper");
    check_full_table();
    expect("Via A at (13, 7) size 1 hole 0.4 F.Cu to B.Cu, no ring on In1.Cu\n");
    expect("Via A at (5, 5) size 1 hole 0.4 F.Cu to B.Cu\n");
    CpViewRequest all = area_request(0, 0, 20000, 20000);
    check(draw(&all) && !is_empty_at(13350, 7000), "the ends of a via keep their rings");
    expect("Via A at (13, 7) size 1 hole 0.4 F.Cu to B.Cu, no ring on In1.Cu, In2.Cu\n");
    expect("Via A at (5, 5) size 1 hole 0.4 F.Cu to B.Cu, no ring on In2.Cu\n");
    /* Tracks 0.01 mm beside the hole do not touch it. */
    expect("Via A at (3, 17) size 1 hole 0.4 F.Cu to B.Cu, no ring on In1.Cu, In2.Cu\n");
    /* A track and an arc that touch the hole by 0.01 mm. */
    expect("Via A at (9, 17) size 1 hole 0.4 F.Cu to B.Cu\n");
    /* Two vias whose rings touch on the outer layers. */
    expect("Via A at (17, 3) size 1 hole 0.4 F.Cu to B.Cu\n");
    expect("Via A at (17.9, 3) size 1 hole 0.4 F.Cu to B.Cu\n");
    /* Round edges that meet at one point do not connect, but 1 nm more does. */
    expect("Via A at (17, 10) size 1 hole 0.4 F.Cu to B.Cu, no ring on In1.Cu, In2.Cu\n");
    expect("Via A at (18, 10) size 1 hole 0.4 F.Cu to B.Cu, no ring on In1.Cu, In2.Cu\n");
    expect("Via A at (17, 13) size 1 hole 0.4 F.Cu to B.Cu\n");
    expect("Via A at (4, 11) size 1 hole 0.4 F.Cu to B.Cu, no ring on In1.Cu\n");
}

/* ---- Pads ---------------------------------------------------------------- */

#define PAD(number, type, form, rest, id) \
    "\t\t(pad \"" number "\" " type " " form " " rest " (uuid \"" id "\"))\n"
#define PART(name, layer, place, id, pads) \
    "\t(footprint \"T:" name "\" (layer \"" layer "\") (uuid \"" id "\") (at " place ")\n" \
    "\t\t(property \"Reference\" \"" name "\" (at 0 -2 0) (layer \"F.SilkS\")" \
    " (uuid \"a" id "\") (effects (font (size 1 1) (thickness 0.15))))\n" \
    pads "\t)\n"

static void test_pads(void)
{
    static const char body[] =
        PART("U1", "F.Cu", "10 10", "20000000-0000-4000-8000-000000000001",
             PAD("1", "smd", "roundrect", "(at -3 0 30) (size 2 1) (layers \"F.Cu\" \"F.Mask\" \"F.Paste\")"
                 " (roundrect_rratio 0.25) (net \"A\")", "20000000-0000-4000-8000-000000000002")
             PAD("2", "smd", "oval", "(at 3 0 22.5) (size 2 1) (layers \"B.Cu\" \"B.Mask\") (net \"B\")",
                 "20000000-0000-4000-8000-000000000003")
             PAD("", "smd", "rect", "(at 0 3) (size 1 1) (layers \"F.Paste\")",
                 "20000000-0000-4000-8000-000000000004")
             PAD("3", "thru_hole", "circle", "(at 0 0) (size 2 2)"
                 " (drill oval 2147.483637 -2147.483637) (layers \"*.Cu\" \"*.Mask\") (net \"A\")",
                 "20000000-0000-4000-8000-000000000005"));
    if (!board("pads", body)) {
        return;
    }
    CpViewRequest part = request(CP_VIEW_PART, "U1");
    part.layers = "F.Cu";
    check(draw(&part), "a hole with a wrong size");
    /* Pin 2 is not on the shown layer. The paste opening is not a pin. */
    expect(", 3 pins. Pins: 1 A (7, 10); 3 A (10, 10)\n");
    expect_not("; 2 B");
    expect("Pads of U1, 1: round rectangle 2 x 1, corner radius 0.25, angle 30, on F.Cu\n");
    CpViewRequest pin = request(CP_VIEW_OBJECTS, "20000000-0000-4000-8000-000000000003");
    check(draw(&pin) && view.scene.bottom_first, "a finding with one pin");
    expect("Subject: selected objects. Other objects are dim.\n");
    expect("Pin 2 of U1 B at (13, 10): oval 2 x 1, angle 22.5, on B.Cu\nOther objects on the picture:\n");
    CpViewRequest net = request(CP_VIEW_NET, "B");
    net.layers = "F.Cu";
    check(draw(&net), "a net without copper on the shown layer");
    expect("Net B: 0 pins, 0 tracks, 0 vias, 0 zones on the picture; 1 other pin.\n"
           "All pins of this net: U1.2\n");
}

/* Each form of a pad: a place that has copper and a place beside it. */
static void test_pad_forms(void)
{
    static const char body[] =
        PART("U2", "F.Cu", "10 10", "21000000-0000-4000-8000-000000000001",
             PAD("1", "smd", "trapezoid", "(at -6 0) (size 2 2) (rect_delta 1 0) (layers \"F.Cu\") (net \"A\")",
                 "21000000-0000-4000-8000-000000000002")
             PAD("2", "smd", "roundrect", "(at -2 0) (size 2 2) (layers \"F.Cu\") (roundrect_rratio 0)"
                 " (chamfer_ratio 0.4) (chamfer top_left) (net \"A\")", "21000000-0000-4000-8000-000000000003")
             PAD("3", "smd", "custom", "(at 2 0) (size 1 1) (layers \"F.Cu\") (net \"A\")"
                 " (options (clearance outline) (anchor circle)) (primitives"
                 " (gr_poly (pts (xy 0 0) (xy 1.5 0) (xy 1.5 3)) (width 0) (fill yes))"
                 " (gr_circle (center -1.5 0) (end -1 0) (width 0) (fill yes)))",
                 "21000000-0000-4000-8000-000000000004")
             PAD("", "thru_hole", "oval", "(at 7 0) (size 2 3) (drill oval 1 2) (layers \"*.Cu\")",
                 "21000000-0000-4000-8000-000000000005")
             PAD("5", "smd", "roundrect", "(at -6 5) (size 2 1) (layers \"F.Cu\") (roundrect_rratio 1e30)"
                 " (chamfer_ratio 1e30) (chamfer top_left)", "21000000-0000-4000-8000-000000000006")
             PAD("6", "smd", "roundrect", "(at -2 5) (size 2 1) (layers \"F.Cu\") (roundrect_rratio 0.7)",
                 "21000000-0000-4000-8000-000000000007")
             PAD("7", "np_thru_hole", "circle", "(at 2 6) (size 1 1) (drill 1) (layers \"*.Cu\")",
                 "21000000-0000-4000-8000-000000000008")
             PAD("8", "thru_hole", "rect", "(at 6 6) (size 3 1) (drill 0.6 (offset 1 0)) (layers \"*.Cu\")",
                 "21000000-0000-4000-8000-000000000009"));
    /* x and y in micrometres, and 1 for copper. */
    static const int32_t places[15][3] = {
        {17000, 9150, 0}, {17000, 10850, 0}, {3300, 8900, 1}, {3300, 10000, 1}, {4700, 10000, 1}, {4700, 8800, 0}, {7200, 9200, 0},
        {8800, 9200, 1}, {7200, 10800, 1}, {12000, 9700, 1}, {10500, 10000, 1}, {13300, 12000, 1},
        {12300, 12000, 0}, {17800, 10000, 1}, {18300, 10000, 0}
    };
    if (!board("pad-forms", body)) {
        return;
    }
    CpViewRequest part = request(CP_VIEW_PART, "U2");
    check(draw(&part), "forms of pads");
    for (size_t i = 0U; i < 15U; ++i) {
        if (is_empty_at(places[i][0], places[i][1]) == (places[i][2] == 1)) {
            failures++;
            printf("FAIL pad form at place %d\n", (int)i);
        }
    }
    expect("Pads of U2, 1: trapezoid 2 x 2, delta (1, 0), angle 0, on F.Cu\n");
    expect("Pads of U2, 2: round rectangle 2 x 2, corners cut by 0.8: top-left, angle 0, on F.Cu\n");
    expect("Pads of U2, 3: special shape around 1 x 1, box (10, 9.5) to (13.5, 13), angle 0, on F.Cu\n");
    expect("oval 2 x 3, angle 0, hole 1 x 2, on F.Cu, In1.Cu, In2.Cu, B.Cu\n");
    /* KiCad has a limit of half of the short side. */
    expect("Pads of U2, 5: round rectangle 2 x 1, corner radius 0.5, corners cut by 0.5: top-left,");
    expect("Pads of U2, 6: round rectangle 2 x 1, corner radius 0.5, angle 0, on F.Cu\n");
    expect("Pads of U2, 7: circle 1 x 1, angle 0, hole 1 not plated,");
    /* The copper of a pad can have another middle than its hole. */
    expect("; 8 no net (16, 16) with copper around (17, 16)");
    CpViewRequest pad = request(CP_VIEW_OBJECTS, "21000000-0000-4000-8000-000000000009");
    check(draw(&pad), "a pad with an offset");
    expect("Pin 8 of U2 no net at (16, 16) with copper around (17, 16): rectangle 3 x 1,");
}

/* Pads that lose their copper on an inner layer, compared with KiCad 10.0.9. */
static void test_pad_rings(void)
{
#define HOLE(number, form, place, net, id) \
    PAD(number, "thru_hole", form, place " (layers \"*.Cu\") (remove_unused_layers yes)" \
        " (keep_end_layers yes)" net, "22000000-0000-4000-8000-0000000000" id)
    static const char body[] =
        PART("U3", "F.Cu", "10 10", "22000000-0000-4000-8000-000000000001",
             HOLE("1", "rect", "(at -6 0 45) (size 4 1) (drill oval 2 0.5)", " (net \"A\")", "02")
             HOLE("2", "rect", "(at 0 0 45) (size 4 1) (drill oval 2 0.5)", " (net \"A\")", "03")
             HOLE("3", "circle", "(at 6 0) (size 2 2) (drill 0.5)", " (net \"B\")", "04")
             HOLE("4", "circle", "(at 6 6) (size 2 2) (drill 0.5)", "", "05")
             PAD("5", "smd", "roundrect", "(at 6 0.7) (size 1 1) (layers \"In1.Cu\") (roundrect_rratio 0.25)"
                 " (net \"B\")", "22000000-0000-4000-8000-000000000006")
             HOLE("6", "circle", "(at -6 6) (size 2 2) (drill 0.5)", " (net \"C\")", "07")
             HOLE("7", "circle", "(at -5.8 6) (size 2 2) (drill 0.5)", " (net \"C\")", "08")
             HOLE("8", "circle", "(at 0 6) (size 2 2) (drill 0.5)", " (net \"D\")", "09")
             HOLE("9", "circle", "(at 6 -6) (size 2 2) (drill 0.5)", " (net \"E\")", "10")
             PAD("10", "smd", "rect", "(at 6.7 -5.3) (size 1 1) (layers \"In1.Cu\") (net \"E\")",
                 "22000000-0000-4000-8000-000000000020"))
        PART("U4", "F.Cu", "3 3", "22000000-0000-4000-8000-000000000030",
             HOLE("1", "circle", "(at 0 0) (size 2 2) (drill 0.5)", " (net \"F\")", "31")
             HOLE("2", "circle", "(at 5 0) (size 2 2) (drill 0.5)", " (net \"G\")", "32"))
        PART("U5", "F.Cu", "3 3", "22000000-0000-4000-8000-000000000040",
             PAD("1", "smd", "roundrect", "(at 0 0.7) (size 1 1) (layers \"In1.Cu\") (roundrect_rratio 0.25)"
                 " (net \"F\")", "22000000-0000-4000-8000-000000000041")
             PAD("2", "smd", "rect", "(at 5.7 0.7) (size 1 1) (layers \"In1.Cu\") (net \"G\")",
                 "22000000-0000-4000-8000-000000000042"))
        TRACK("(start 4.67 10.67) (end 5.5 11.5)", "In1.Cu", "A", "22000000-0000-4000-8000-000000000011")
        TRACK("(start 10.67 9.33) (end 13 7)", "In1.Cu", "A", "22000000-0000-4000-8000-000000000012")
        "\t(arc (start 10 16.3) (mid 12 18) (end 14 16) (width 0.2) (layer \"In1.Cu\") (net \"D\")"
        " (uuid \"22000000-0000-4000-8000-000000000014\"))\n";
#undef HOLE
    /* A place on each pad that has no other copper, and 1 for a ring. */
    static const int32_t places[10][3] = {
        {5250, 8750, 0}, {8750, 11250, 1}, {15200, 10000, 0}, {15200, 16000, 0},
        {3150, 16000, 0}, {5050, 16000, 0}, {9200, 16000, 1}, {15200, 4000, 0},
        {2200, 3000, 1}, {7200, 3000, 0}
    };
    if (!board("pad-rings", body)) {
        return;
    }
    CpViewRequest inner = area_request(0, 0, 20000, 20000);
    inner.layers = "In1.Cu";
    check(draw(&inner), "pads on an inner layer");
    for (size_t i = 0U; i < 10U; ++i) {
        if (is_empty_at(places[i][0], places[i][1]) == (places[i][2] == 1)) {
            failures++;
            printf("FAIL ring of a pad at place %d\n", (int)i);
        }
    }
    CpViewRequest part = request(CP_VIEW_PART, "U3");
    check(draw(&part), "a part with removed copper");
    expect(" 1: rectangle 4 x 1, angle 45, hole 2 x 0.5, on F.Cu, In1.Cu, In2.Cu, B.Cu,"
           " no ring on In1.Cu, In2.Cu\n");
    expect(" 2: rectangle 4 x 1, angle 45, hole 2 x 0.5, on F.Cu, In1.Cu, In2.Cu, B.Cu,"
           " no ring on In2.Cu\n");
    CpViewRequest pad = request(CP_VIEW_OBJECTS, "22000000-0000-4000-8000-000000000002");
    check(draw(&pad), "a pad with removed copper");
    expect(" on F.Cu, In1.Cu, In2.Cu, B.Cu, no ring on In1.Cu, In2.Cu\n");
}

/* A hole completely in a pad, and a hole in a pad with a special shape. KiCad
 * 10.0.9 gives the same rings. */
static void test_holes_in_pads(void)
{
    static const char body[] =
        PART("U6", "F.Cu", "3 3", "23000000-0000-4000-8000-000000000001",
             PAD("3", "smd", "rect", "(at 9 0) (size 3 3) (layers \"In1.Cu\") (net \"A\")",
                 "23000000-0000-4000-8000-000000000002")
             PAD("4", "smd", "custom", "(at 16 5) (size 1 1) (layers \"In1.Cu\") (net \"A\")"
                 " (options (clearance outline) (anchor circle)) (primitives"
                 " (gr_circle (center 0 1) (end 0 1.5) (width 0) (fill yes)))",
                 "23000000-0000-4000-8000-000000000003"))
        VIA("12", "3", "23000000-0000-4000-8000-000000000004")
        VIA("19", "9.2", "23000000-0000-4000-8000-000000000005");
    if (!board("holes-in-pads", body)) {
        return;
    }
    CpViewRequest all = area_request(0, 0, 20000, 20000);
    check(draw(&all), "holes in pads");
    expect("Via A at (12, 3) size 1 hole 0.4 F.Cu to B.Cu, no ring on In2.Cu\n");
    expect("Via A at (19, 9.2) size 1 hole 0.4 F.Cu to B.Cu, no ring on In2.Cu\n");
}

/* A connection to a zone keeps the copper on its layer, but that copper does not
 * connect another pad or via there: only the hole counts. KiCad 10.0.9 gives the
 * same rings. */
static void test_zone_layer_rings(void)
{
#define HAS_ZONE " (remove_unused_layers yes) (keep_end_layers no) (zone_layer_connections \"In1.Cu\")"
#define ZONE_VIA(place, id) \
    "\t(via buried (at " place ") (size 1.2) (drill 0.4) (layers \"In1.Cu\" \"In2.Cu\")" \
    HAS_ZONE " (net \"A\") (uuid \"" id "\"))\n"
#define BLIND_VIA(place, layers, id) \
    "\t(via blind (at " place ") (size 1) (drill 0.4) (layers " layers ")" \
    " (remove_unused_layers yes) (keep_end_layers yes) (net \"A\") (uuid \"" id "\"))\n"
#define LOSES_ALL(place, layers, id) \
    "\t(via blind (at " place ") (size 1) (drill 0.4) (layers " layers ")" \
    " (remove_unused_layers yes) (keep_end_layers no) (net \"A\") (uuid \"" id "\"))\n"
#define ZONE_PAD(id) \
    PAD("1", "thru_hole", "rect", "(at 0 0) (size 1 1) (drill oval 0.9 0.4) (layers \"*.Cu\")" \
        HAS_ZONE " (net \"A\")", id)
    static const char body[] =
        /* The ring of the via meets the hole of the pad only where it is kept. */
        PART("U6", "F.Cu", "5 5", "29000000-0000-4000-8000-000000000001",
             ZONE_PAD("29000000-0000-4000-8000-000000000002"))
        ZONE_VIA("4.6 5.75", "29000000-0000-4000-8000-000000000003")
        /* The holes overlap. */
        PART("U7", "F.Cu", "12 5", "29000000-0000-4000-8000-000000000004",
             ZONE_PAD("29000000-0000-4000-8000-000000000005"))
        ZONE_VIA("11.6 5.3", "29000000-0000-4000-8000-000000000006")
        /* A pad without a plated hole always has its copper. */
        PART("U8", "F.Cu", "5 12", "29000000-0000-4000-8000-000000000007",
             PAD("1", "smd", "rect", "(at 0 0) (size 2 2) (layers \"In2.Cu\")"
                 " (remove_unused_layers yes) (keep_end_layers no) (net \"A\")",
                 "29000000-0000-4000-8000-000000000008"))
        ZONE_VIA("5.9 12", "29000000-0000-4000-8000-000000000009")
        /* The rings of a via meet the ring of a blind via on one outer layer. */
        VIA("12", "12", "29000000-0000-4000-8000-000000000010")
        BLIND_VIA("12.9 12", "\"F.Cu\" \"In1.Cu\"", "29000000-0000-4000-8000-000000000011")
        VIA("12", "16", "29000000-0000-4000-8000-000000000012")
        BLIND_VIA("12.9 16", "\"In2.Cu\" \"B.Cu\"", "29000000-0000-4000-8000-000000000013")
        /* The two vias have only one layer in common, an inner end of the second. */
        LOSES_ALL("17.6 12", "\"F.Cu\" \"In1.Cu\"", "29000000-0000-4000-8000-000000000014")
        BLIND_VIA("17 12", "\"In1.Cu\" \"B.Cu\"", "29000000-0000-4000-8000-000000000015")
        LOSES_ALL("17.6 16", "\"In2.Cu\" \"B.Cu\"", "29000000-0000-4000-8000-000000000016")
        BLIND_VIA("17 16", "\"F.Cu\" \"In2.Cu\"", "29000000-0000-4000-8000-000000000017");
#undef LOSES_ALL
#undef BLIND_VIA
#undef ZONE_PAD
#undef ZONE_VIA
#undef HAS_ZONE
    if (!board("zone-layer-rings", body)) {
        return;
    }
    CpViewRequest all = area_request(0, 0, 20000, 20000);
    check(draw(&all), "rings on a layer with a zone");
    expect("Via A at (4.6, 5.75) size 1.2 hole 0.4 In1.Cu to In2.Cu, no ring on In2.Cu\n");
    expect("Via A at (11.6, 5.3) size 1.2 hole 0.4 In1.Cu to In2.Cu\n");
    expect("Via A at (5.9, 12) size 1.2 hole 0.4 In1.Cu to In2.Cu\n");
    expect("Via A at (12, 12) size 1 hole 0.4 F.Cu to B.Cu, no ring on In2.Cu\n");
    expect("Via A at (12, 16) size 1 hole 0.4 F.Cu to B.Cu, no ring on In1.Cu\n");
    expect("Via A at (17.6, 12) size 1 hole 0.4 F.Cu to In1.Cu, no ring on F.Cu\n");
    expect("Via A at (17.6, 16) size 1 hole 0.4 In2.Cu to B.Cu, no ring on B.Cu\n");
}

/* On a layer with a back drill the hole is larger, but a via is compared only with
 * objects in the box of its copper. KiCad 10.0.9 gives the same rings. */
static void test_back_drill_rings(void)
{
#define LOSES_ALL(place, size, extra, id) \
    "\t(via (at " place ") (size " size ") (drill 0.4) (layers \"F.Cu\" \"B.Cu\")" \
    " (remove_unused_layers yes) (keep_end_layers no)" extra " (net \"A\") (uuid \"" id "\"))\n"
#define KEEPS_ALL(place, size, extra, id) \
    "\t(via (at " place ") (size " size ") (drill 0.4) (layers \"F.Cu\" \"B.Cu\")" extra \
    " (net \"A\") (uuid \"" id "\"))\n"
#define TERTIARY(size) " (tertiary_drill (size " size ") (layers \"F.Cu\" \"F.Cu\"))"
#define DRILL(size) " (backdrill (size " size ") (layers \"B.Cu\" \"In2.Cu\"))"
    static const char body[] =
        /* Only the larger hole reaches the other hole. */
        LOSES_ALL("3 3", "1.2", "", "2a000000-0000-4000-8000-000000000001")
        LOSES_ALL("3.45 3", "1.2", DRILL("0.6"), "2a000000-0000-4000-8000-000000000002")
        LOSES_ALL("8 3", "1.2", "", "2a000000-0000-4000-8000-000000000003")
        LOSES_ALL("8.55 3", "1.2", DRILL("0.6"), "2a000000-0000-4000-8000-000000000004")
        /* On the drilled layers the via has no ring, only its hole. */
        LOSES_ALL("3 8", "1.2", DRILL("1"), "2a000000-0000-4000-8000-000000000005")
        KEEPS_ALL("4.05 8", "1.2", DRILL("1"), "2a000000-0000-4000-8000-000000000006")
        /* The larger hole is outside the box of the copper. */
        LOSES_ALL("3 13", "0.6", DRILL("1.2"), "2a000000-0000-4000-8000-000000000007")
        KEEPS_ALL("3.8 13", "0.8", "", "2a000000-0000-4000-8000-000000000008")
        /* KiCad does not use the size of a tertiary drill. */
        LOSES_ALL("8 13", "1.2", "", "2a000000-0000-4000-8000-000000000009")
        LOSES_ALL("8.6 13", "1.2", TERTIARY("1"), "2a000000-0000-4000-8000-000000000010")
        LOSES_ALL("13 13", "1.2", "", "2a000000-0000-4000-8000-000000000011")
        LOSES_ALL("13.6 13", "1.2", DRILL("1") TERTIARY("0.6"),
                  "2a000000-0000-4000-8000-000000000012");
#undef TERTIARY
#undef DRILL
#undef KEEPS_ALL
#undef LOSES_ALL
    if (!board("back-drill-rings", body)) {
        return;
    }
    CpViewRequest all = area_request(0, 0, 20000, 20000);
    check(draw(&all), "rings near back drills");
    expect("Via A at (8, 13) size 1.2 hole 0.4 F.Cu to B.Cu,"
           " no ring on F.Cu, In1.Cu, In2.Cu, B.Cu\n");
    expect("Via A at (13, 13) size 1.2 hole 0.4 F.Cu to B.Cu\n");
    expect("Via A at (3, 3) size 1.2 hole 0.4 F.Cu to B.Cu\n");
    expect("Via A at (8, 3) size 1.2 hole 0.4 F.Cu to B.Cu,"
           " no ring on F.Cu, In1.Cu, In2.Cu, B.Cu\n");
    expect("Via A at (3, 8) size 1.2 hole 0.4 F.Cu to B.Cu, back drill 1 on In2.Cu, B.Cu,"
           " no ring on F.Cu, In1.Cu, In2.Cu, B.Cu\n");
    expect("Via A at (3, 13) size 0.6 hole 0.4 F.Cu to B.Cu, back drill 1.2 on In2.Cu, B.Cu,"
           " no ring on F.Cu, In1.Cu, In2.Cu, B.Cu\n");
}

/* A pad without a plated hole connects a via only on its first copper layer, and
 * not at all if the hole removes its copper. KiCad 10.0.9 gives the same rings. */
static void test_unplated_rings(void)
{
#define LOSES_ALL(place, net, id) \
    "\t(via (at " place ") (size 0.9) (drill 0.4) (layers \"F.Cu\" \"B.Cu\")" \
    " (remove_unused_layers yes) (keep_end_layers no)" net " (uuid \"" id "\"))\n"
#define UNPLATED(type, place, rest, id) \
    PAD("", type, "circle", "(at " place ") (size 1.4 1.4) " rest, id)
    static const char body[] =
        PART("U6", "F.Cu", "0 0", "2b000000-0000-4000-8000-000000000001",
             UNPLATED("np_thru_hole", "3.5 3", "(drill 0.5) (layers \"*.Cu\")",
                      "2b000000-0000-4000-8000-000000000002")
             UNPLATED("np_thru_hole", "8.5 3", "(drill 1.4) (layers \"*.Cu\")",
                      "2b000000-0000-4000-8000-000000000003")
             UNPLATED("smd", "3.5 8", "(layers \"In2.Cu\" \"In1.Cu\") (net \"A\")",
                      "2b000000-0000-4000-8000-000000000004")
             UNPLATED("np_thru_hole", "8.5 8", "(drill 0.5) (layers \"In2.Cu\" \"B.Cu\") (net \"A\")",
                      "2b000000-0000-4000-8000-000000000005"))
        LOSES_ALL("3 3", "", "2b000000-0000-4000-8000-000000000006")
        LOSES_ALL("8 3", "", "2b000000-0000-4000-8000-000000000007")
        LOSES_ALL("3 8", " (net \"A\")", "2b000000-0000-4000-8000-000000000008")
        LOSES_ALL("8 8", " (net \"A\")", "2b000000-0000-4000-8000-000000000009");
#undef UNPLATED
#undef LOSES_ALL
    if (!board("unplated-rings", body)) {
        return;
    }
    CpViewRequest all = area_request(0, 0, 20000, 20000);
    check(draw(&all), "rings near pads without a plated hole");
    expect(" at (3, 3) size 0.9 hole 0.4 F.Cu to B.Cu, no ring on In1.Cu, In2.Cu, B.Cu\n");
    expect(" at (8, 3) size 0.9 hole 0.4 F.Cu to B.Cu, no ring on F.Cu, In1.Cu, In2.Cu, B.Cu\n");
    expect(" at (3, 8) size 0.9 hole 0.4 F.Cu to B.Cu, no ring on F.Cu, In2.Cu, B.Cu\n");
    expect(" at (8, 8) size 0.9 hole 0.4 F.Cu to B.Cu, no ring on F.Cu, In1.Cu, B.Cu\n");
}

/* Outlines with cut and round corners, objects without a net, and pads of two
 * parts that can both lose copper. KiCad 10.0.9 gives the same rings. */
static void test_corner_rings(void)
{
#define SMD(number, form, place, extra, net, id) \
    PAD(number, "smd", form, place " (size 2 2) (layers \"In1.Cu\")" extra " (net \"" net "\")", id)
#define LOSES(id) \
    PAD("1", "thru_hole", "circle", "(at 0 0) (size 2 2) (drill 0.5) (layers \"*.Cu\")" \
        " (remove_unused_layers yes) (keep_end_layers yes) (net \"T\")", id)
#define CORNER " (roundrect_rratio 0.25) (chamfer_ratio 0.4) (chamfer top_left)"
    static const char body[] =
        PART("U6", "F.Cu", "0 0", "24000000-0000-4000-8000-000000000001",
             SMD("1", "roundrect", "(at 5 5)", CORNER, "P", "24000000-0000-4000-8000-000000000002")
             SMD("2", "trapezoid", "(at 4 10)", " (rect_delta 1 0)", "Q", "24000000-0000-4000-8000-000000000003")
             SMD("3", "roundrect", "(at 10 5 90)", CORNER, "R", "24000000-0000-4000-8000-000000000004")
             SMD("4", "roundrect", "(at 15 12)", CORNER, "S", "24000000-0000-4000-8000-000000000018"))
        PART("U7", "F.Cu", "10 12", "24000000-0000-4000-8000-000000000005",
             LOSES("24000000-0000-4000-8000-000000000006"))
        PART("U8", "F.Cu", "10.5 12", "24000000-0000-4000-8000-000000000007",
             LOSES("24000000-0000-4000-8000-000000000008"))
        VIA_OF(" (net \"P\")", "4.15", "4.15", "24000000-0000-4000-8000-000000000009")
        VIA_OF(" (net \"P\")", "6.05", "3.95", "24000000-0000-4000-8000-000000000010")
        VIA_OF(" (net \"S\")", "14.3", "11.3", "24000000-0000-4000-8000-000000000011")
        VIA_OF(" (net \"P\")", "5.9", "5.9", "24000000-0000-4000-8000-000000000012")
        VIA_OF(" (net \"Q\")", "4.9", "8.9", "24000000-0000-4000-8000-000000000013")
        VIA_OF(" (net \"Q\")", "3.1", "8.7", "24000000-0000-4000-8000-000000000014")
        VIA_OF(" (net \"Q\")", "3.1", "11.3", "24000000-0000-4000-8000-000000000021")
        VIA_OF(" (net \"Q\")", "4.9", "11.1", "24000000-0000-4000-8000-000000000022")
        VIA_OF(" (net \"R\")", "9.15", "5.85", "24000000-0000-4000-8000-000000000015")
        VIA_OF("", "15", "5", "24000000-0000-4000-8000-000000000016")
        /* The table has one mark for a long track. */
        VIA_OF(" (net \"L\")", "2", "19", "24000000-0000-4000-8000-000000000019")
        TRACK("(start 2 19) (end 40 60)", "In1.Cu", "L", "24000000-0000-4000-8000-000000000020")
        "\t(segment (start 15 5) (end 18 5) (width 0.2) (layer \"In1.Cu\")"
        " (uuid \"24000000-0000-4000-8000-000000000017\"))\n";
#undef CORNER
#undef LOSES
#undef SMD
    static const char *const both = " size 1 hole 0.4 F.Cu to B.Cu, no ring on In1.Cu, In2.Cu\n";
    static const char *const one = " size 1 hole 0.4 F.Cu to B.Cu, no ring on In2.Cu\n";
    static const struct {
        const char *name;
        bool ring;
    } vias[11] = {
        {"Via P at (4.15, 4.15)", false}, {"Via P at (6.05, 3.95)", false},
        {"Via S at (14.3, 11.3)", true}, {"Via P at (5.9, 5.9)", true},
        {"Via Q at (4.9, 8.9)", false}, {"Via Q at (3.1, 8.7)", true},
        {"Via Q at (3.1, 11.3)", true}, {"Via Q at (4.9, 11.1)", false},
        {"Via R at (9.15, 5.85)", false}, {"Via no net at (15, 5)", true},
        {"Via L at (2, 19)", true}
    };
    if (!board("corner-rings", body)) {
        return;
    }
    CpViewRequest all = area_request(0, 0, 20000, 20000);
    check(draw(&all), "corners and holes");
    for (size_t i = 0U; i < 11U; ++i) {
        char line[160];
        (void)snprintf(line, sizeof line, "%s%s", vias[i].name, vias[i].ring ? one : both);
        expect(line);
    }
    expect("Pads of U7, 1: circle 2 x 2, angle 0, hole 0.5, on F.Cu, In1.Cu, In2.Cu, B.Cu,"
           " no ring on In1.Cu, In2.Cu\n");
    CpViewRequest inner = area_request(9000, 11000, 2000, 2000);
    inner.layers = "In2.Cu";
    check(draw(&inner), "a hole without copper");
    check(!is_empty_at(9749, 12000) && is_empty_at(9700, 12000), "outline of the hole of a pad");
}

/* A back drill removes copper and has a larger hole. */
static void test_back_drills(void)
{
#define BACK " (backdrill (size 0.8) (layers \"B.Cu\" \"In2.Cu\"))"
#define DRILLED(number, place, extra, id) \
    PAD(number, "thru_hole", "circle", place " (size 1.6 1.6) (drill 0.4) (layers \"*.Cu\")" extra, id)
    static const char body[] =
        PART("J1", "F.Cu", "5 5", "26000000-0000-4000-8000-000000000001",
             DRILLED("1", "(at 0 0)", BACK, "26000000-0000-4000-8000-000000000002")
             DRILLED("4", "(at 0 -3)", " (backdrill (size 0.7) (layers \"B.Cu\" \"In2.Cu\"))",
                     "26000000-0000-4000-8000-000000000006")
             DRILLED("5", "(at 3 -3)", " (backdrill (size 0.7) (layers \"B.Cu\" \"B.Cu\"))",
                     "26000000-0000-4000-8000-000000000007")
             DRILLED("2", "(at 3 0)", "", "26000000-0000-4000-8000-000000000003")
             DRILLED("3", "(at 6 0)", " (back_post_machining countersink (size 1.5) (angle 90))",
                     "26000000-0000-4000-8000-000000000004")
             /* A slot that is longer than the back drill. */
             PAD("6", "thru_hole", "circle", "(at 6 5) (size 3 3) (drill oval 2 0.4) (layers \"*.Cu\")" BACK,
                 "26000000-0000-4000-8000-000000000008"))
        "\t(via (at 8 10) (size 1.6) (drill 1.2) (layers \"F.Cu\" \"B.Cu\")" BACK
        " (net \"B\") (uuid \"26000000-0000-4000-8000-000000000009\"))\n"
        "\t(via (at 5 9) (size 1.2) (drill 0.4) (layers \"F.Cu\" \"B.Cu\")" BACK
        " (net \"A\") (uuid \"26000000-0000-4000-8000-000000000005\"))\n";
#undef DRILLED
#undef BACK
    static const char *const form = ": circle 1.6 x 1.6, angle 0, hole 0.4";
    char line[256];
    if (!board("back-drills", body)) {
        return;
    }
    CpViewRequest area = area_request(0, 0, 14000, 12000);
    check(draw(&area), "back drills from the top");
    (void)snprintf(line, sizeof line, "Pads of J1, 1%s, back drill 0.8 on In2.Cu, B.Cu,"
                   " on F.Cu, In1.Cu, In2.Cu, B.Cu, no ring on In2.Cu, B.Cu\n", form);
    expect(line);
    (void)snprintf(line, sizeof line, "Pads of J1, 4%s, back drill 0.7 on In2.Cu, B.Cu,", form);
    expect(line);
    (void)snprintf(line, sizeof line, "Pads of J1, 5%s, back drill 0.7 on B.Cu,", form);
    expect(line);
    (void)snprintf(line, sizeof line, "Pads of J1, 2%s, on F.Cu, In1.Cu, In2.Cu, B.Cu\n", form);
    expect(line);
    (void)snprintf(line, sizeof line, "Pads of J1, 3%s, counterbore or countersink"
                   " (not on the picture), on F.Cu, In1.Cu, In2.Cu, B.Cu\n", form);
    expect(line);
    expect("Via A at (5, 9) size 1.2 hole 0.4 F.Cu to B.Cu, back drill 0.8 on In2.Cu, B.Cu,"
           " no ring on In2.Cu, B.Cu\n");
    expect("Not or not completely on the picture: 1 object of the board");
    check(!is_empty_at(5300, 5000) && !is_empty_at(5300, 9000), "small hole from the top");
    area.side = CP_VIEW_SIDE_BOTTOM;
    check(draw(&area), "back drills from the bottom");
    check(is_empty_at(5300, 5000) && is_empty_at(5300, 9000), "large hole from the bottom");
    check(!is_empty_at(8300, 5000) && !is_empty_at(5500, 5000), "copper beside the holes");
    check(is_empty_at(11900, 10000) && is_empty_at(11000, 10350) && !is_empty_at(11900, 10350),
          "a slot and its back drill");
    check(is_empty_at(8500, 10000) && !is_empty_at(8700, 10000), "a hole larger than its back drill");
    area.layers = "F.Cu";
    check(draw(&area) && !is_empty_at(5300, 5000), "a front layer without the back drill");
    area.layers = "B.Cu";
    check(draw(&area), "back drills on the back layer");
    check(is_empty_at(5300, 5000) && is_empty_at(5600, 5000) && is_empty_at(5550, 9000)
          && !is_empty_at(8300, 5000), "no copper on a drilled layer");
}

/* A trapezoid that is wide at the bottom. KiCad 10.0.9 gives the same rings. */
static void test_trapezoid_rings(void)
{
    static const char body[] =
        PART("U10", "F.Cu", "8 16", "24000000-0000-4000-8000-000000000023",
             PAD("1", "smd", "trapezoid", "(at 0 0) (size 2 2) (layers \"In1.Cu\") (rect_delta 0 1)"
                 " (net \"V\")", "24000000-0000-4000-8000-000000000024"))
        VIA_OF(" (net \"V\")", "6.7", "16.9", "24000000-0000-4000-8000-000000000025")
        VIA_OF(" (net \"V\")", "9.3", "16.9", "24000000-0000-4000-8000-000000000026")
        VIA_OF(" (net \"V\")", "6.9", "15.1", "24000000-0000-4000-8000-000000000027")
        VIA_OF(" (net \"V\")", "9.1", "15.1", "24000000-0000-4000-8000-000000000028");
    static const char *const lines[4] = {
        "Via V at (6.7, 16.9) size 1 hole 0.4 F.Cu to B.Cu, no ring on In2.Cu\n",
        "Via V at (9.3, 16.9) size 1 hole 0.4 F.Cu to B.Cu, no ring on In2.Cu\n",
        "Via V at (6.9, 15.1) size 1 hole 0.4 F.Cu to B.Cu, no ring on In1.Cu, In2.Cu\n",
        "Via V at (9.1, 15.1) size 1 hole 0.4 F.Cu to B.Cu, no ring on In1.Cu, In2.Cu\n"
    };
    if (!board("trapezoid-rings", body)) {
        return;
    }
    CpViewRequest whole = request(CP_VIEW_BOARD, NULL);
    check(draw(&whole), "a trapezoid and holes");
    for (size_t i = 0U; i < 4U; ++i) {
        expect(lines[i]);
    }
}

/* Only the nets of the file count. KiCad gives the via the net of the track
 * while it opens this board. Sizes of 0 have a hole outline. The area of a board
 * without an outline has no silkscreen. */
static void test_odd_vias(void)
{
    static const char body[] =
        VIA_OF("", "5", "5", "27000000-0000-4000-8000-000000000001")
        TRACK("(start 5 5) (end 9 5)", "In1.Cu", "A", "27000000-0000-4000-8000-000000000002")
        /* This track without a net is near, but does not touch the hole. */
        "\t(segment (start 5.4 5.4) (end 5.45 5.45) (width 0.1) (layer \"In1.Cu\")"
        " (uuid \"27000000-0000-4000-8000-000000000005\"))\n"
        "\t(via (at 9 9) (size 1) (drill 0) (layers \"F.Cu\" \"B.Cu\") (net \"C\")"
        " (remove_unused_layers yes) (keep_end_layers yes)"
        " (uuid \"27000000-0000-4000-8000-000000000006\"))\n"
        TRACK("(start 9 9) (end 12 9)", "In1.Cu", "C", "27000000-0000-4000-8000-000000000007")
        "\t(via (at 5 9) (size 0) (drill 0.4) (layers \"F.Cu\" \"B.Cu\") (net \"B\")"
        " (uuid \"27000000-0000-4000-8000-000000000003\"))\n"
        "\t(gr_line (start 1 90) (end 90 90) (stroke (width 0.2) (type default)) (layer \"F.SilkS\")"
        " (uuid \"27000000-0000-4000-8000-000000000004\"))\n";
    if (!board("odd-vias", body)) {
        return;
    }
    CpViewRequest whole = request(CP_VIEW_BOARD, NULL);
    check(draw(&whole) && view.scene.frame.span < 20000000, "vias without a net or a size");
    expect("Via no net at (5, 5) size 1 hole 0.4 F.Cu to B.Cu, no ring on In1.Cu, In2.Cu\n");
    /* KiCad gives a via with a drill of 0 its default hole. */
    expect("Via C at (9, 9) size 1 hole 0.3 F.Cu to B.Cu, no ring on In2.Cu\n");
    check(!is_empty_at(5203, 9000), "outline of the hole of a via without a size");
}

/* Arcs near slots and round holes, compared with KiCad 10.0.9. Positions are in
 * micrometres from the middle of the hole. */
static void test_arc_rings(void)
{
    static const struct {
        bool slot;
        bool ring;
        int32_t arc[6];
    } cases[15] = {
        {true, true, {0, -2000, 100, 0, 0, 2000}},           /* Across the slot. */
        {true, false, {-2000, -2500, 0, -500, 2000, -2500}}, /* Its middle is near. */
        {true, true, {-2000, -2300, 0, -300, 2000, -2300}},
        {true, false, {-2000, 0, 0, -2000, 2000, 0}},        /* Around the slot. */
        {true, false, {-2000, -2300, 0, -4300, 2000, -2300}}, /* The other half of the circle. */
        {true, true, {3000, -2000, 1000, 0, 3000, 2000}},    /* At the end of the slot. */
        {true, false, {3200, -2000, 1200, 0, 3200, 2000}},
        {true, true, {600, 200, 2600, -1800, 4600, 200}},    /* One end of the arc. */
        {false, true, {-2000, -2250, 0, -250, 2000, -2250}},
        {false, false, {-2000, -2350, 0, -350, 2000, -2350}},
        {false, false, {-1000, 0, 0, -1000, 1000, 0}},       /* Its circle has the same middle. */
        {false, false, {-2000, -2250, 0, -4250, 2000, -2250}},
        {true, false, {1200, -700, 0, -4300, -1200, -700}},  /* The hole is at the gap of the arc. */
        {true, true, {0, -300, 828, -2300, -2000, -5128}},   /* Only an end of the arc is near. */
        {true, true, {-2000, -5128, 828, -2300, 0, -300}}
    };
    char path[CP_PATH_CAP];
    FILE *out = start_board(path, "arc-rings");
    for (int i = 0; i < 15 && out != NULL; ++i) {
        const int32_t *arc = cases[i].arc;
        double x = 5.0 + (9.0 * (i % 4));
        double y = 6.0 + (9.0 * (double)(i / 4));
        (void)fprintf(out, "\t(footprint \"T:S\" (layer \"F.Cu\")"
                           " (uuid \"25000000-0000-4000-8000-0000000001%02d\") (at %.3f %.3f)"
                           " (pad \"1\" thru_hole oval (at 0 0) (size 3 1.5) (drill %s) (layers \"*.Cu\")"
                           " (remove_unused_layers yes) (keep_end_layers yes) (net \"N%d\")"
                           " (uuid \"25000000-0000-4000-8000-0000000002%02d\")))\n",
                      i, x, y, cases[i].slot ? "oval 2 0.5" : "0.4", i, i);
        (void)fprintf(out, "\t(arc (start %.3f %.3f) (mid %.3f %.3f) (end %.3f %.3f) (width 0.2)"
                           " (layer \"In1.Cu\") (net \"N%d\")"
                           " (uuid \"25000000-0000-4000-8000-0000000003%02d\"))\n",
                      x + (arc[0] / 1000.0), y + (arc[1] / 1000.0), x + (arc[2] / 1000.0),
                      y + (arc[3] / 1000.0), x + (arc[4] / 1000.0), y + (arc[5] / 1000.0), i, i);
    }
    if (!open_board(out, path)) {
        return;
    }
    CpViewRequest inner = area_request(0, 0, 40000, 38000);
    inner.layers = "In1.Cu";
    check(draw(&inner), "arcs near holes");
    for (int i = 0; i < 15; ++i) {
        if (is_empty_at(4600 + (9000 * (i % 4)), 6550 + (9000 * (i / 4))) == cases[i].ring) {
            failures++;
            printf("FAIL ring near an arc, case %d\n", i);
        }
    }
}

/* ---- Outline, zones and shapes ------------------------------------------- */

static void test_corners(void)
{
    static const char body[] =
        "\t(gr_poly (pts (xy 0 0) (xy 20 0) (xy 20 10) (xy 10 10) (xy 10 20) (xy 0 20))"
        " (stroke (width 0.1) (type default)) (fill no) (layer \"Edge.Cuts\")"
        " (uuid \"30000000-0000-4000-8000-000000000001\"))\n"
        "\t(gr_circle (center 4 4) (end 5 4) (stroke (width 0.1) (type default)) (fill no)"
        " (layer \"Edge.Cuts\") (uuid \"30000000-0000-4000-8000-000000000002\"))\n"
        "\t(zone (net \"\") (layers \"F.Cu\" \"B.Cu\") (uuid \"30000000-0000-4000-8000-000000000003\")"
        " (name \"keep\") (hatch edge 0.5) (connect_pads (clearance 0)) (min_thickness 0.25)"
        " (keepout (tracks not_allowed) (vias not_allowed) (pads allowed) (copperpour allowed)"
        " (footprints allowed)) (fill (thermal_gap 0.5) (thermal_bridge_width 0.5))"
        " (polygon (pts (xy 12 1) (xy 18 1) (xy 15 8))))\n"
        "\t(gr_poly (pts (xy 1 12) (xy 5 12) (xy 5 16)) (stroke (width 0) (type solid)) (fill yes)"
        " (layer \"F.Cu\") (net \"A\") (uuid \"30000000-0000-4000-8000-000000000004\"))\n"
        "\t(gr_line (start 1 18) (end 5 18) (stroke (width 0.2) (type default)) (layer \"B.SilkS\")"
        " (uuid \"30000000-0000-4000-8000-000000000005\"))\n"
        "\t(gr_line (start 6 18) (end 9 18) (stroke (width 0.2) (type default)) (layer \"F.Fab\")"
        " (uuid \"30000000-0000-4000-8000-000000000006\"))\n"
        "\t(gr_text \"note\" (at 5 8 0) (layer \"B.SilkS\") (uuid \"30000000-0000-4000-8000-000000000007\")"
        " (effects (font (size 1 1) (thickness 0.15))))\n"
        "\t(group \"\" (uuid \"30000000-0000-4000-8000-000000000008\")"
        " (members \"30000000-0000-4000-8000-000000000005\"))\n"
        "\t(zone (net \"A\") (layers \"F.Cu\" \"B.Cu\") (uuid \"30000000-0000-4000-8000-000000000009\")"
        " (hatch edge 0.5) (connect_pads (clearance 0.5)) (min_thickness 0.25)"
        " (fill yes (thermal_gap 0.5) (thermal_bridge_width 0.5))"
        " (polygon (pts (xy 1 6) (xy 9 6) (xy 9 9) (xy 1 9)))"
        " (filled_polygon (layer \"F.Cu\") (pts (xy 1 6) (xy 9 6) (xy 9 9) (xy 1 9))))\n";
    if (!board("corners", body)) {
        return;
    }
    CpViewRequest whole = request(CP_VIEW_BOARD, NULL);
    check(draw(&whole), "an outline with a cut corner");
    expect("Board outline: polygon with corners (0, 0) (20, 0) (20, 10) (10, 10) (10, 20) (0, 20);"
           " circle around (4, 4) through (5, 4)\n");
    expect("Rule area keep on F.Cu, B.Cu; not allowed: tracks vias; outline with corners"
           " (12, 1) (18, 1) (15, 8)\n");
    expect("Shape A on F.Cu width 0, filled: polygon with corners (1, 12) (5, 12) (5, 16)\n");
    expect("Net A: 0 pins, 0 tracks, 0 vias, 1 zone, 1 copper shape on the picture; 0 other pins.\n");
    expect("Zone A on F.Cu, B.Cu; no filled copper on B.Cu, so the picture has its outline;"
           " outline rectangle (1, 6) to (9, 9)\n");
    whole.layers = "B.Cu";
    check(draw(&whole), "a zone without copper on the shown layer");
    expect("Zone A on B.Cu; no filled copper on B.Cu, so the picture has its outline;");
    check(is_empty_at(5000, 7500) && !is_empty_at(5000, 6000), "outline of the zone");
    whole.layers = "F.Cu";
    check(draw(&whole) && !is_empty_at(5000, 7500), "filled zone");
    expect("Zone A on F.Cu; filled; outline rectangle (1, 6) to (9, 9)\n");
}

/* The text says nothing about the copper of a zone that is not on the shown
 * layers. */
static void test_other_layer(void)
{
    static const char body[] =
        "\t(zone (net \"Z\") (layer \"B.Cu\") (uuid \"32000000-0000-4000-8000-000000000001\")"
        " (hatch edge 0.5) (connect_pads (clearance 0)) (min_thickness 0.25)"
        " (fill (thermal_gap 0.5) (thermal_bridge_width 0.5))"
        " (polygon (pts (xy 1 6) (xy 9 6) (xy 9 9) (xy 1 9))))\n"
        "\t(zone (net \"Z\") (layer \"F.Cu\") (uuid \"32000000-0000-4000-8000-000000000002\")"
        " (attr (teardrop (type padvia)))"
        " (hatch edge 0.5) (connect_pads (clearance 0)) (min_thickness 0.25)"
        " (fill yes (thermal_gap 0.5) (thermal_bridge_width 0.5))"
        " (polygon (pts (xy 1 1) (xy 3 1) (xy 3 3) (xy 1 3)))"
        " (filled_polygon (layer \"F.Cu\") (pts (xy 1 1) (xy 3 1) (xy 3 3) (xy 1 3))))\n"
        "\t(footprint \"T:L\" (layer \"F.Cu\") (locked yes) (uuid \"32000000-0000-4000-8000-000000000003\")"
        " (at 12 5) (property \"Reference\" \"L1\" (at 0 0 0) (layer \"F.SilkS\")"
        " (uuid \"32000000-0000-4000-8000-000000000004\") (effects (font (size 1 1) (thickness 0.15))))\n"
        PAD("1", "smd", "rect", "(at 0 0) (size 1 1) (layers \"F.Cu\")", "32000000-0000-4000-8000-000000000005")
        "\t)\n\t(gr_line (start 10 2) (end 12 2) (stroke (width 0.2) (type default)) (layer \"F.SilkS\")"
        " (uuid \"32000000-0000-4000-8000-000000000006\"))\n"
        "\t(gr_text \"T\" (at 9 2 0) (layer \"F.Cu\") (uuid \"32000000-0000-4000-8000-000000000007\")"
        " (effects (font (size 1 1) (thickness 0.15))))\n";
    if (!board("other-layer", body)) {
        return;
    }
    CpViewRequest zone = request(CP_VIEW_OBJECTS, "32000000-0000-4000-8000-000000000001");
    zone.layers = "F.Cu";
    check(draw(&zone), "a zone on another layer");
    expect("Zone Z on no layer of the picture; outline rectangle (1, 6) to (9, 9)\n");
    CpViewRequest whole = request(CP_VIEW_BOARD, NULL);
    check(draw(&whole), "a teardrop, a locked part and a copper text");
    expect("Zone Z on B.Cu; no filled copper on B.Cu, so the picture has its outline;");
    expect("Teardrop Z on F.Cu; filled; outline rectangle (1, 1) to (3, 3)\n");
    expect(", locked, 1 pin.");
    expect(" Only on the picture: 1 silkscreen shape.\n");
    expect("Not or not completely on the picture: 1 object of the board on these copper layers"
           " (text, hatch, counterbore or other).\n");
    whole.layers = "B.Cu";
    check(draw(&whole), "the back layer has no text");
    expect_not("Not or not completely");
}

/* Pads with other sizes on other layers, and a text on a layer that is not on
 * the picture. A part with 7 pins has its name. */
static void test_pad_stack(void)
{
    static const char body[] =
        PART("U9", "F.Cu", "3 5", "34000000-0000-4000-8000-000000000001",
             "\t\t(pad \"1\" thru_hole circle (at 0 0) (size 2 2) (drill 0.5) (layers \"*.Cu\")"
             " (padstack (mode front_inner_back) (layer \"Inner\" (shape rect) (size 1 1))"
             " (layer \"B.Cu\" (shape circle) (size 1.5 1.5)))"
             " (uuid \"34000000-0000-4000-8000-000000000002\"))\n"
             PAD("2", "smd", "rect", "(at 2 0) (size 1 1) (layers \"F.Cu\")", "34000000-0000-4000-8000-000000000003")
             PAD("3", "smd", "rect", "(at 4 0) (size 1 1) (layers \"F.Cu\")", "34000000-0000-4000-8000-000000000004")
             PAD("4", "smd", "rect", "(at 6 0) (size 1 1) (layers \"F.Cu\")", "34000000-0000-4000-8000-000000000005")
             PAD("5", "smd", "rect", "(at 6 2) (size 1 1) (layers \"F.Cu\")", "34000000-0000-4000-8000-000000000006")
             PAD("6", "smd", "rect", "(at 4 2) (size 1 1) (layers \"F.Cu\")", "34000000-0000-4000-8000-000000000007")
             PAD("7", "smd", "rect", "(at 2 2) (size 1 1) (layers \"F.Cu\")", "34000000-0000-4000-8000-000000000008"))
        "\t(gr_text \"OTHER\" (at 5 6 0) (layer \"F.Mask\") (uuid \"34000000-0000-4000-8000-000000000009\")"
        " (effects (font (size 1 1) (thickness 0.15))))\n";
    if (!board("pad-stack", body)) {
        return;
    }
    CpViewRequest whole = request(CP_VIEW_BOARD, NULL);
    check(draw(&whole) && has_label("U9"), "a part with 7 pins");
    expect_not("OTHER");
    CpViewRequest part = request(CP_VIEW_PART, "U9");
    check(draw(&part), "a pad with other sizes");
    expect("Pads of U9, 1: circle 2 x 2, angle 0, other sizes on other layers, hole 0.5,");
}

/* The copper of a zone covers a part of the area. The text says how much and
 * where, for each direction and form of its line. The expected values come from
 * the areas of triangles and rectangles. */
static void test_cover(void)
{
    static const char body[] =
        "\t(zone (net \"A\") (layers \"F.Cu\" \"In1.Cu\" \"In2.Cu\" \"B.Cu\") (uuid \"35000000-0000-4000-8000-000000000001\")"
        " (hatch edge 0.5) (connect_pads (clearance 0)) (min_thickness 0.25)"
        " (fill yes (thermal_gap 0.5) (thermal_bridge_width 0.5))"
        " (polygon (pts (xy 2 2) (xy 18 2) (xy 18 18) (xy 2 18)))"
        /* A triangle of 32 mm2, and one in the other direction with an island. The
         * line from the last corner to the first is the long side. */
        " (filled_polygon (layer \"F.Cu\") (pts (xy 2 10) (xy 2 2) (xy 10 2)))"
        " (filled_polygon (layer \"B.Cu\") (pts (xy 2 10) (xy 10 2) (xy 2 2)))"
        " (filled_polygon (layer \"B.Cu\") (pts (xy 7 7) (xy 8 7) (xy 8 8) (xy 7 8)))"
        /* A square of 8 mm with a hole of 4 mm, which a line connects to the edge. */
        " (filled_polygon (layer \"In1.Cu\") (pts (xy 2 2) (xy 10 2) (xy 10 10) (xy 2 10) (xy 2 4)"
        " (xy 4 4) (xy 4 8) (xy 8 8) (xy 8 4) (xy 2 4)))"
        /* A turned hole. The line to it goes through full areas. */
        " (filled_polygon (layer \"In2.Cu\") (pts (xy 2 2) (xy 18 2) (xy 18 18) (xy 2 18) (xy 2 2)"
        " (xy 11.123457 13.765431) (xy 13.234561 15.345679) (xy 15.567891 13.456789) (xy 13.876543 10.987653)"
        " (xy 11.123457 13.765431))))\n";
    static const struct {
        CpViewArea area;
        const char *lines[4];
    } cases[] = {
        {{4000, 4000, 4000, 4000},
         {"F.Cu: 50 % of this area (4 x 4 cells from the top left, in %:"
          " 100 100 100 50 / 100 100 50 0 / 100 50 0 0 / 50 0 0 0)\n",
          "In1.Cu: not in this area\n", "In2.Cu: 100 % of this area\n",
          "B.Cu: 56.2 % of this area (4 x 4 cells from the top left, in %:"
          " 100 100 100 50 / 100 100 50 0 / 100 50 0 0 / 50 0 0 100)\n"}},
        {{2000, 2000, 4000, 4000},
         {"F.Cu: 100 % of this area\n",
          "In1.Cu: 75 % of this area (4 x 4 cells from the top left, in %:"
          " 100 100 100 100 / 100 100 100 100 / 100 100 0 0 / 100 100 0 0)\n",
          "In2.Cu: 100 % of this area\n", "B.Cu: 100 % of this area\n"}},
        {{0, 0, 20000, 20000}, {"F.Cu: 8 % of this area", "In1.Cu: 12 % of this area", NULL, NULL}},
        {{5900, 5900, 1000, 1000},
         {"F.Cu: 2 % of this area (4 x 4 cells from the top left, in %:"
          " 32 0 0 0 / 0 0 0 0 / 0 0 0 0 / 0 0 0 0)\n", NULL, NULL, "B.Cu: 2 % of this area"}},
        {{5980, 5980, 1000, 1000},
         {"F.Cu: less than 0.1 % of this area (4 x 4 cells from the top left, in %: 1 0 0 0 /",
          NULL, NULL, NULL}},
        {{5998, 5998, 1000, 1000},
         {"F.Cu: less than 0.1 % of this area (4 x 4 cells from the top left, in %: <1 0 0 0 /",
          NULL, NULL, NULL}},
        {{1999, 3000, 1000, 1000},
         {"F.Cu: 99.9 % of this area (4 x 4 cells from the top left, in %:"
          " 99 100 100 100 / 99 100 100 100 / 99 100 100 100 / 99 100 100 100)\n",
          "In1.Cu: 99.9 % of this area", NULL, NULL}},
        {{12777, 12777, 1111, 1333}, {"F.Cu: not in this area\n", NULL, "In2.Cu: not in this area\n", NULL}},
        {{7123, 8457, 1217, 1319}, {NULL, NULL, "In2.Cu: 100 % of this area\n", NULL}}
    };
    if (!board("cover", body)) {
        return;
    }
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const CpViewArea *area = &cases[i].area;
        CpViewRequest one = area_request(area->left, area->top, area->right, area->bottom);
        check(draw(&one), "an area of a zone");
        for (size_t k = 0U; k < 4U; ++k) {
            char line[256];
            (void)snprintf(line, sizeof line, "\nCopper of zone A on %s",
                           cases[i].lines[k] != NULL ? cases[i].lines[k] : "");
            expect(line);
        }
    }
    CpViewRequest whole = request(CP_VIEW_BOARD, NULL);
    check(draw(&whole), "the complete board with a zone");
    expect_not("Copper of zone");
    /* Each point of the copper counts as work. */
    const CpViewArea all = {0, 0, 20000000, 20000000};
    uint64_t work = 5U;
    check(cp_view_cover(&index_storage, index_storage.zones, 0U, &all, &work) == 80 && work == 8U,
          "the work of the sum");
}

/* Only a shown layer with filled copper has a line. A teardrop has none. */
static void test_layers_without_cover(void)
{
#define COVER_ZONE(name, id) \
    "\t(zone (net \"" name "\") (layers \"F.Cu\" \"In1.Cu\" \"B.Cu\") (uuid \"" id "\")" \
    " (hatch edge 0.5) (connect_pads (clearance 0)) (min_thickness 0.25)" \
    " (fill yes (thermal_gap 0.5) (thermal_bridge_width 0.5))" \
    " (polygon (pts (xy 2 2) (xy 18 2) (xy 18 18) (xy 2 18)))" \
    " (filled_polygon (layer \"F.Cu\") (pts (xy 2 2) (xy 18 2) (xy 18 18) (xy 2 18)))" \
    " (filled_polygon (layer \"B.Cu\") (pts (xy 2 2) (xy 18 2) (xy 18 18) (xy 2 18)))"
    static const char body[] =
        COVER_ZONE("A", "39000000-0000-4000-8000-000000000001") ")\n"
        COVER_ZONE("B", "39000000-0000-4000-8000-000000000002") " (attr (teardrop (type padvia))))\n";
#undef COVER_ZONE
    if (!board("cover-shown", body)) {
        return;
    }
    CpViewRequest area = area_request(4000, 4000, 4000, 4000);
    check(draw(&area), "an area of a zone with a layer without fill");
    expect("\nCopper of zone A on F.Cu: 100 % of this area\n");
    expect("\nCopper of zone A on B.Cu: 100 % of this area\n");
    expect_not("Copper of zone A on In1.Cu");
    expect_not("Copper of zone B");
    area.layers = "F.Cu";
    check(draw(&area), "an area of a zone on one layer");
    expect("\nCopper of zone A on F.Cu: 100 % of this area\n");
    expect_not("Copper of zone A on B.Cu");
}

/* The text has one line for each of 32 layers. */
static void test_many_cover_layers(void)
{
    char path[CP_PATH_CAP];
    (void)snprintf(path, sizeof path, "%s/cover-layers.kicad_pcb", directory);
    FILE *out = fopen(path, "wb");
    if (out != NULL) {
        (void)fputs("(kicad_pcb\n\t(version 20260206)\n\t(generator \"pcbnew\")\n\t(generator_version \"10.0\")\n"
                    "\t(general (thickness 1.6))\n\t(paper \"A4\")\n\t(layers (0 \"F.Cu\" signal)", out);
        for (int i = 1; i <= 30; ++i) {
            (void)fprintf(out, " (%d \"In%d.Cu\" signal)", 2 + (2 * i), i);
        }
        (void)fputs(" (2 \"B.Cu\" signal) (25 \"Edge.Cuts\" user))\n\t(setup (pad_to_mask_clearance 0))\n"
                    "\t(zone (net \"A\") (layers \"*.Cu\") (uuid \"37000000-0000-4000-8000-000000000001\")"
                    " (hatch edge 0.5) (connect_pads (clearance 0)) (min_thickness 0.25)"
                    " (fill yes (thermal_gap 0.5) (thermal_bridge_width 0.5))"
                    " (polygon (pts (xy 2 2) (xy 18 2) (xy 18 18) (xy 2 18)))", out);
        for (int i = 0; i < 32; ++i) {
            char name[16];
            (void)snprintf(name, sizeof name, "In%d.Cu", i);
            (void)fprintf(out, "\n\t\t(filled_polygon (layer \"%s\") (pts (xy 2 2) (xy 18 2) (xy 2 18)))",
                          i == 0 ? "F.Cu" : i == 31 ? "B.Cu" : name);
        }
        (void)fputs(")\n", out);
    }
    if (!open_board(out, path)) {
        return;
    }
    CpViewRequest area = area_request(2000, 2000, 16000, 16000);
    check(draw(&area), "a zone on 32 layers");
    for (int i = 0; i < 32; ++i) {
        char line[160];
        char name[16];
        (void)snprintf(name, sizeof name, "In%d.Cu", i);
        (void)snprintf(line, sizeof line, "\nCopper of zone A on %s: 50 %% of this area (4 x 4 cells from the top left,"
                       " in %%: 100 100 100 50 / 100 100 50 0 / 100 50 0 0 / 50 0 0 0)\n",
                       i == 0 ? "F.Cu" : i == 31 ? "B.Cu" : name);
        expect(line);
    }
}

/* KiCad opens a board with a polygon without points. It has no place, so the box
 * of the outline does not count it. */
static void test_empty_outline(void)
{
#define EMPTY_EDGE \
    "\t(gr_poly (pts) (stroke (width 0.1) (type default)) (fill no) (layer \"Edge.Cuts\")" \
    " (uuid \"38000000-0000-4000-8000-000000000001\"))\n"
    static const char alone[] =
        EMPTY_EDGE TRACK("(start 1 5) (end 9 5)", "F.Cu", "A", "38000000-0000-4000-8000-000000000002");
    static const char beside[] =
        EMPTY_EDGE TRACK("(start 1 5) (end 9 5)", "F.Cu", "A", "38000000-0000-4000-8000-000000000002")
        "\t(gr_line (start 0 0) (end 20 0) (stroke (width 0.100001) (type default)) (layer \"Edge.Cuts\")"
        " (uuid \"38000000-0000-4000-8000-000000000003\"))\n";
#undef EMPTY_EDGE
    CpViewRequest area = area_request(4000, 4000, 2000, 2000);
    CpViewRequest whole = request(CP_VIEW_BOARD, NULL);
    if (board("empty-outline", alone)) {
        check(draw(&area), "an area of a board with an empty outline");
        expect("The board has no outline on Edge.Cuts.\n");
        check(draw(&whole), "a board with an empty outline");
        expect("Board outline: shape without a form\n");
    }
    if (board("half-outline", beside)) {
        check(draw(&area), "an empty shape beside a line");
        expect("Board outline: not in this area. Box around the outline: (0, 0) to (20, 0)\n");
        check(draw(&whole), "the complete board with an empty shape");
        expect("Board outline: shape without a form; line (0, 0) to (20, 0)\n");
    }
}

/* A crop has only the outline near its area. A part without a pin on the picture
 * is in a list, and it has a name only if the picture shows one of its layers. */
static void test_near_text(void)
{
#define SIDE(points, id) \
    "\t(gr_line " points " (stroke (width 0.1) (type default)) (layer \"Edge.Cuts\")" \
    " (uuid \"36000000-0000-4000-8000-00000000000" id "\"))\n"
    static const char body[] =
        SIDE("(start 0 0) (end 20 0)", "1") SIDE("(start 20 0) (end 20 20)", "2")
        SIDE("(start 20 20) (end 0 20)", "3") SIDE("(start 0 20) (end 0 0)", "4")
        PART("J1", "F.Cu", "5 5", "36000000-0000-4000-8000-000000000011",
             PAD("1", "smd", "rect", "(at 0 0) (size 1 1) (layers \"F.Cu\")", "36000000-0000-4000-8000-000000000012")
             PAD("2", "smd", "rect", "(at 10 0) (size 1 1) (layers \"F.Cu\")", "36000000-0000-4000-8000-000000000013"))
        PART("U2", "B.Cu", "10 5", "36000000-0000-4000-8000-000000000014",
             PAD("1", "smd", "rect", "(at 0 0) (size 1 1) (layers \"B.Cu\")", "36000000-0000-4000-8000-000000000015"))
        PART("H3", "F.Cu", "10 6", "36000000-0000-4000-8000-000000000016",
             PAD("", "smd", "rect", "(at 0 0) (size 1 1) (layers \"F.Paste\")", "36000000-0000-4000-8000-000000000017"));
#undef SIDE
    if (!board("near-text", body)) {
        return;
    }
    CpViewRequest area = area_request(8000, 3000, 4000, 4000);
    check(draw(&area), "an area without the outline");
    expect("Board outline: not in this area. Box around the outline: (0, 0) to (20, 20)\n");
    expect("Names on the picture: 3 parts, 0 pins, ");
    expect("Part U2: bottom, at (10, 5)");
    expect("Part H3: top, at (10, 6)");
    expect("Parts without a pin in this area and on these layers: J1 top\n");
    area.layers = "F.Cu";
    check(draw(&area), "only the top layer");
    expect("In the area: 3 parts, 0 pins, ");
    expect("Names on the picture: 2 parts, 0 pins, 0 nets.\n");
    expect("Parts without a pin in this area and on these layers: J1 top; U2 bottom\n");
    expect_not("Part U2");
    expect_not("Pads of J1");
    CpViewRequest part = request(CP_VIEW_PART, "U2");
    part.layers = "F.Cu";
    check(draw(&part), "a part on the other side");
    expect("Part U2: bottom, at (10, 5), angle 0, box (9.5, 4.5) to (10.5, 5.5), 1 pin."
           " No pin is in this area and on these layers.\n");
    expect("Names on the picture: 3 parts, ");
    CpViewRequest corner = area_request(16000, 16000, 6000, 6000);
    check(draw(&corner), "a corner of the board");
    expect("Board outline: line (20, 0) to (20, 20); line (20, 20) to (0, 20);"
           " other pieces are not in this area. Box around the outline: (0, 0) to (20, 20)\n");
    CpViewRequest whole = request(CP_VIEW_BOARD, NULL);
    check(draw(&whole), "the complete outline");
    expect("; line (0, 20) to (0, 0)\n");
    expect_not("Box around the outline");
}

/* An outline with many corners has its box. */
static void test_many_corners(void)
{
    char path[CP_PATH_CAP];
    FILE *out = start_board(path, "many-corners");
    if (out != NULL) {
        (void)fputs("\t(gr_poly (pts", out);
        for (int i = 0; i < 300; ++i) {
            (void)fprintf(out, " (xy %d.%d %d)", 1 + (i / 10), i % 10, i % 2 == 0 ? 3 : 4);
        }
        (void)fputs(" (xy 15 9)) (stroke (width 0) (type default)) (fill yes) (layer \"F.Cu\")"
                    " (uuid \"33000000-0000-4000-8000-000000000001\"))\n", out);
    }
    if (open_board(out, path)) {
        CpViewRequest whole = request(CP_VIEW_BOARD, NULL);
        check(draw(&whole), "an outline with many corners");
        expect("Shape on F.Cu width 0, filled: polygon with 301 corners in the box (1, 3) to (30.9, 9)\n");
    }
}

/* Every kind of object in a finding has its line, and objects of the bottom
 * side are drawn from there. Call this after test_corners. */
static void test_findings(void)
{
    CpViewRequest one = request(CP_VIEW_OBJECTS, "30000000-0000-4000-8000-000000000001");
    check(draw(&one) && !view.scene.bottom_first, "the outline as a finding");
    expect("Shape on Edge.Cuts width 0.1: polygon with corners (0, 0) (20, 0)");
    one.objects[0] = "30000000-0000-4000-8000-000000000005";
    check(draw(&one) && view.scene.bottom_first, "a silkscreen line of the bottom side");
    expect("Shape on B.SilkS width 0.2: line (1, 18) to (5, 18)\n");
    check(!is_empty_at(3000, 18000), "the silkscreen line is on the picture");
    one.objects[0] = "30000000-0000-4000-8000-000000000006";
    check(draw(&one) && !is_empty_at(7500, 18000), "a line on another layer");
    expect("Shape on F.Fab width 0.2: line (6, 18) to (9, 18)\n");
    one.objects[0] = "30000000-0000-4000-8000-000000000007";
    check(draw(&one) && view.scene.bottom_first, "a text of the bottom side");
    expect("Text \"note\" on B.SilkS at (5, 8) (its letters are not on the picture)\n"
           "Other objects on the picture:\n");
    one.objects[0] = "30000000-0000-4000-8000-000000000008";
    check(!draw(&one) && cp_text_is(error.reason, "nothing_to_draw"), "only a group");
    one.objects[1] = "30000000-0000-4000-8000-000000000003";
    one.object_count = 2U;
    check(draw(&one), "a group and a rule area");
    expect("Object of the type group. Copperline does not know its position,"
           " so it is not on the picture\nRule area keep on F.Cu, B.Cu;");
}

/* Curves, circles, round corners and outlines with arcs. */
static void test_round_forms(void)
{
#define STROKE " (stroke (width 0.2) (type default))"
    static const char body[] =
        "\t(gr_curve (pts (xy 1 1) (xy 1 5) (xy 9 1) (xy 9 5))" STROKE " (layer \"F.Cu\") (net \"A\")"
        " (uuid \"31000000-0000-4000-8000-000000000001\"))\n"
        "\t(gr_circle (center 14 4) (end 16 4)" STROKE " (fill yes) (layer \"F.Cu\") (net \"A\")"
        " (uuid \"31000000-0000-4000-8000-000000000002\"))\n"
        "\t(gr_rect (start 1 8) (end 9 14)" STROKE " (fill no) (radius 2) (layer \"F.Cu\") (net \"A\")"
        " (uuid \"31000000-0000-4000-8000-000000000003\"))\n"
        "\t(gr_arc (start 12 14) (mid 14 12) (end 16 14)" STROKE " (layer \"F.Cu\") (net \"A\")"
        " (uuid \"31000000-0000-4000-8000-000000000004\"))\n"
        "\t(arc (start 12 9) (mid 14 7) (end 16 9) (width 0.2) (layer \"F.Cu\") (net \"A\")"
        " (uuid \"31000000-0000-4000-8000-000000000005\"))\n"
        "\t(zone (net \"\") (layer \"F.Cu\") (uuid \"31000000-0000-4000-8000-000000000006\")"
        " (hatch edge 0.5) (connect_pads (clearance 0)) (min_thickness 0.25)"
        " (keepout (tracks not_allowed) (vias allowed) (pads allowed) (copperpour allowed)"
        " (footprints allowed)) (fill (thermal_gap 0.5) (thermal_bridge_width 0.5))"
        " (polygon (pts (xy 2 17) (arc (start 4 17) (mid 6 19) (end 4 21)) (xy 2 21))))\n"
        "\t(gr_poly (pts (xy 12 17) (arc (start 14 17) (mid 16 19) (end 14 21)) (xy 12 21))" STROKE
        " (fill yes) (layer \"F.Cu\") (net \"A\") (uuid \"31000000-0000-4000-8000-000000000007\"))\n";
#undef STROKE
    static const int32_t places[16][3] = {
        {2250, 2750, 1}, {16060, 4000, 1}, {5000, 3000, 1}, {5000, 4000, 0}, {14000, 5500, 1}, {14000, 6300, 0}, {5000, 8000, 1},
        {1586, 8586, 1}, {1100, 8100, 0}, {5000, 11000, 0}, {14000, 12000, 1}, {14000, 14000, 0},
        {14000, 7000, 1}, {14000, 9000, 0}, {15700, 19000, 1}, {16300, 19000, 0}
    };
    if (!board("round-forms", body)) {
        return;
    }
    CpViewRequest area = area_request(0, 0, 20000, 22000);
    check(draw(&area), "round forms");
    for (size_t i = 0U; i < 16U; ++i) {
        if (is_empty_at(places[i][0], places[i][1]) == (places[i][2] == 1)) {
            failures++;
            printf("FAIL round form at place %d\n", (int)i);
        }
    }
    check(!is_empty_at(5414, 17586), "outline of an area with an arc");
    expect("Track A F.Cu width 0.2: (12, 9) arc by (14, 7) to (16, 9)\n");
    expect("curve with control points (1, 1)");
    expect(" corner radius 2");
    expect("circle around (14, 4) through (16, 4)");
    expect("(12, 14) by (14, 12) to (16, 14)");
    expect("(2, 17) (4, 17) arc by (6, 19) to (4, 21) (2, 21)");
}

/* A name or UUID that is not unique has no picture. */
static void test_ambiguous(void)
{
    static const char body[] =
        PART("R1", "F.Cu", "5 5", "51000000-0000-4000-8000-000000000001", "")
        PART("R1", "F.Cu", "9 9", "51000000-0000-4000-8000-000000000002",
             PAD("1", "smd", "rect", "(at 0 0) (size 1 1) (layers \"F.Cu\")", "51000000-0000-4000-8000-000000000004"))
        TRACK("(start 1 5) (end 9 5)", "F.Cu", "A", "51000000-0000-4000-8000-000000000003")
        TRACK("(start 1 6) (end 9 6)", "F.Cu", "A", "51000000-0000-4000-8000-000000000003");
    if (!board("ambiguous", body)) {
        return;
    }
    CpViewRequest part = request(CP_VIEW_PART, "R1");
    check(!draw(&part) && cp_text_is(error.reason, "object_ambiguous"), "two parts with one name");
    CpViewRequest one = request(CP_VIEW_OBJECTS, "51000000-0000-4000-8000-000000000003");
    check(!draw(&one) && cp_text_is(error.reason, "object_ambiguous"), "two objects with one UUID");
    one.objects[0] = "51000000-0000-4000-8000-000000000002";
    check(draw(&one), "one of two parts by its UUID");
    expect("Part R1: top, at (9, 9)");
    one.objects[0] = "51000000-0000-4000-8000-000000000001";
    check(!draw(&one) && cp_text_is(error.reason, "nothing_to_draw"), "a part without geometry");
}

/* ---- Names --------------------------------------------------------------- */

static void test_names(void)
{
    static const char body[] =
        TRACK("(start 0 5) (end 40 5)", "F.Cu", "LONG", "40000000-0000-4000-8000-000000000001")
        TRACK("(start 0 9) (end 40 9)", "F.Cu", "LONG", "40000000-0000-4000-8000-000000000002")
        TRACK("(start 1 7) (end 5 7)", "F.Cu", "\xE7\x94\xB5", "40000000-0000-4000-8000-000000000003")
        TRACK("(start 1 8) (end 5 8)", "F.Cu", "\xE7\x94\xB5", "40000000-0000-4000-8000-000000000004")
        TRACK("(start 1 2) (end 5 2)", "F.Cu", "A\\xff\\x1b[2J\\nB", "40000000-0000-4000-8000-000000000005")
        TRACK("(start 1 3) (end 5 3)", "F.Cu", "C\xC2\x9B" "D\xE2\x80\xAE" "E", "40000000-0000-4000-8000-000000000006")
        TRACK("(start 5 12) (end 5.05 12)", "F.Cu", "TINY", "40000000-0000-4000-8000-000000000007")
        TRACK("(start 5.05 12) (end 5.1 12)", "F.Cu", "TINY", "40000000-0000-4000-8000-000000000008");
    if (!board("names", body)) {
        return;
    }
    /* The middle of the long tracks is outside the area. */
    CpViewRequest end = area_request(0, 0, 10000, 14000);
    check(draw(&end) && has_label("LONG"), "name of a track with its middle outside");
    check(!has_label("\xE7\x94\xB5"), "no name with unknown letters");
    check(view.labels.missing[CP_VIEW_LABEL_NET] == 2U, "nets without a name are counted");
    expect(" Without a name: 2 nets.");
    expect("Net \xE7\x94\xB5: 0 pins, 2 tracks,");
    expect("Net C?D?E: 0 pins");
    check(cp_utf8_valid(text, text_len), "the text is UTF-8");
    for (size_t i = 0U; i < text_len; ++i) {
        check((unsigned char)text[i] >= 32U || text[i] == '\n', "no control character");
    }
    /* A note cannot add a line. read_text compares the number of lines. */
    CpViewRequest note = request(CP_VIEW_OBJECTS, "40000000-0000-4000-8000-000000000001");
    note.note = "x\nTrack GND\x1B";
    check(draw(&note), "a note with a line end");
    expect("Subject: x?Track GND?. Other objects are dim.\n");
}

/* A net with one object, and a note for a first object without a position. */
static void test_single_net(void)
{
    static const char body[] =
        TRACK("(start 1 5) (end 9 5)", "F.Cu", "ONE", "41000000-0000-4000-8000-000000000001")
        TRACK("(start 1 7) (end 9 7)", "F.Cu", "TWO", "41000000-0000-4000-8000-000000000002")
        TRACK("(start 9 7) (end 9 9)", "F.Cu", "TWO", "41000000-0000-4000-8000-000000000003")
        "\t(group \"g\" (uuid \"41000000-0000-4000-8000-000000000004\")"
        " (members \"41000000-0000-4000-8000-000000000001\"))\n";
    if (!board("single-net", body)) {
        return;
    }
    CpViewRequest whole = request(CP_VIEW_BOARD, NULL);
    check(draw(&whole) && has_label("TWO") && !has_label("ONE"), "names of nets");
    expect("Names on the picture: 0 parts, 0 pins, 1 net. Only in the text: 1 net with one object.\n");
    CpViewRequest net = request(CP_VIEW_NET, "ONE");
    check(draw(&net) && has_label("ONE"), "the subject has its name");
    expect_not("Only in the text");
    CpViewRequest finding = request(CP_VIEW_OBJECTS, "41000000-0000-4000-8000-000000000004");
    finding.objects[1] = "41000000-0000-4000-8000-000000000002";
    finding.object_count = 2U;
    finding.note = "too near";
    check(draw(&finding) && has_label("too near"), "note at the second object");
}

/* Compare the last text of the legend with a drawing of the text. It clears a
 * part of the picture. */
static bool legend_number_is(const char *text_wanted, int32_t after)
{
    const CpViewFrame *frame = &view.scene.frame;
    int32_t top = frame->map.bottom + CP_VIEW_RULER_HEIGHT + 4;
    int32_t from = frame->width;
    int32_t dark = 0;
    /* The text starts after the last wide space. */
    for (int32_t x = after + 13; x < frame->width; ++x) {
        bool lit = false;
        for (int32_t y = top; y < top + 12; ++y) {
            lit = (bool)(lit || cp_canvas_pixel(&view.canvas, x, y).red > 150U);
        }
        from = lit && dark > 12 ? x : from;
        dark = lit ? 0 : dark + 1;
    }
    bool found[2][12][20];
    for (size_t pass = 0U; pass < 2U; ++pass) {
        int32_t start = pass == 0U ? from : frame->width;
        if (pass == 1U) {
            const CpCanvasPoint corner = {0, top * CP_CANVAS_UNIT};
            const CpCanvasPoint end = {frame->width * CP_CANVAS_UNIT, (top + 12) * CP_CANVAS_UNIT};
            const CpCanvasColour panel = {24U, 32U, 44U, 255U};
            const CpCanvasColour letters = {225U, 230U, 236U, 255U};
            CpCanvasText number = {text_wanted, strlen(text_wanted),
                                   {40 * CP_CANVAS_UNIT, (top + 1) * CP_CANVAS_UNIT}, 10 * CP_CANVAS_UNIT};
            (void)cp_canvas_box(&view.canvas, corner, end);
            cp_canvas_paint(&view.canvas, panel);
            (void)cp_canvas_text(&view.canvas, &number, 0);
            cp_canvas_paint(&view.canvas, letters);
            for (int32_t i = 0; i < 100 * 12; ++i) {
                int32_t x = i % 100;
                bool lit = cp_canvas_pixel(&view.canvas, x, top + (i / 100)).red > 150U;
                start = lit && x < start ? x : start;
            }
        }
        for (int32_t i = 0; i < 12 * 20; ++i) {
            int32_t x = start + (i % 20);
            found[pass][i / 20][i % 20] = (bool)(x < frame->width
                && cp_canvas_pixel(&view.canvas, x, top + (i / 20)).red > 150U);
        }
    }
    return (bool)(memcmp(found[0], found[1], sizeof found[0]) == 0);
}

/* The legend has the colour of each layer that has space, and then the number
 * of the others. */
static void test_legend(void)
{
    board_header = many_layers;
    bool ok = board("legend", TRACK("(start 1 5) (end 9 5)", "F.Cu", "A",
                                    "42000000-0000-4000-8000-000000000001"));
    board_header = header;
    CpViewRequest whole = request(CP_VIEW_BOARD, NULL);
    whole.size = 400;
    if (!ok || !draw(&whole)) {
        check(false, "a board with ten layers");
        return;
    }
    const CpViewFrame *frame = &view.scene.frame;
    int32_t row = frame->map.bottom + CP_VIEW_RULER_HEIGHT + 10;
    int32_t last = 0;
    uint32_t shown = 0U;
    for (uint32_t i = 0U; i < 10U; ++i) {
        CpCanvasColour wanted = cp_view_layer_colour(&index_storage, (CpBoardLayer)i);
        for (uint32_t k = 0U; k < i; ++k) {
            CpCanvasColour other = cp_view_layer_colour(&index_storage, (CpBoardLayer)k);
            check(wanted.red != other.red || wanted.green != other.green || wanted.blue != other.blue,
                  "each layer has its colour");
        }
        for (int32_t x = frame->map.left; x < frame->width; ++x) {
            CpCanvasColour colour = cp_canvas_pixel(&view.canvas, x, row);
            if (colour.red == wanted.red && colour.green == wanted.green && colour.blue == wanted.blue) {
                last = x;
                shown++;
                break;
            }
        }
    }
    int32_t dark = 0;
    bool more = false;
    for (int32_t x = last + 13; x < frame->width; ++x) {
        bool lit = false;
        for (int32_t y = row - 5; y < row + 5; ++y) {
            lit = (bool)(lit || cp_canvas_pixel(&view.canvas, x, y).red > 150U);
        }
        more = (bool)(more || (lit && dark > 12));
        dark = lit ? 0 : dark + 1;
    }
    check(shown == 4U && last > frame->width / 2 && more, "four layers and the number of the others");
    check(legend_number_is("+6", last), "the number of the other layers");
    expect("Copper layers: F.Cu, In1.Cu, In2.Cu, In3.Cu, In4.Cu, In5.Cu, In6.Cu, In7.Cu, In8.Cu, B.Cu.\n");
}

/* The name of a part on the box of another part has a line. */
static void test_part_on_part(void)
{
    static const char body[] =
        PART("U1", "F.Cu", "10 10", "43000000-0000-4000-8000-000000000001",
             PAD("1", "smd", "rect", "(at -9 -9) (size 1 1) (layers \"F.Cu\")", "43000000-0000-4000-8000-000000000002")
             PAD("2", "smd", "rect", "(at 9 9) (size 1 1) (layers \"F.Cu\")", "43000000-0000-4000-8000-000000000003"))
        PART("R1", "F.Cu", "10 14", "43000000-0000-4000-8000-000000000004",
             PAD("1", "smd", "rect", "(at 0 0) (size 0.2 0.2) (layers \"F.Cu\")", "43000000-0000-4000-8000-000000000005"));
    if (!board("part-on-part", body)) {
        return;
    }
    CpViewRequest whole = request(CP_VIEW_BOARD, NULL);
    check(draw(&whole) && has_label("U1") && has_label("R1"), "names of two parts");
    for (size_t i = 0U; i < view.labels.count; ++i) {
        const CpViewLabel *label = &view.labels.items[i];
        check(strcmp(label->text, "R1") != 0 || label->leader, "a line for the name of the small part");
        check(strcmp(label->text, "U1") != 0 || !label->leader, "no line for the name of the large part");
    }
}

/* ---- Objects that are easy to miss --------------------------------------- */

static void test_omitted(void)
{
    static const char body[] =
        PART("R1", "F.Cu", "10 10", "50000000-0000-4000-8000-000000000001",
             PAD("1", "smd", "rect", "(at 0 0) (size 1 1) (layers \"F.Cu\")", "50000000-0000-4000-8000-000000000002"))
        PART("R2", "F.Cu", "60 10", "50000000-0000-4000-8000-000000000003",
             PAD("1", "smd", "rect", "(at 0 0) (size 1 1) (layers \"F.Cu\")", "50000000-0000-4000-8000-000000000004"))
        TRACK("(start 1 5) (end 9 5)", "In9.Cu", "A", "50000000-0000-4000-8000-000000000005")
        PART("LOGO1", "F.Cu", "5 15", "50000000-0000-4000-8000-000000000007", "")
        TRACK("(start 40 5) (end 49 5)", "F.Cu", "B", "50000000-0000-4000-8000-000000000008")
        TRACK("(start 40 6) (end 49 6)", "F.Cu", "B", "50000000-0000-4000-8000-000000000009")
        VIA("40", "9", "50000000-0000-4000-8000-000000000010")
        "\t(zone (net \"B\") (layer \"F.Cu\") (uuid \"50000000-0000-4000-8000-000000000011\")"
        " (hatch edge 0.5) (connect_pads (clearance 0)) (min_thickness 0.25)"
        " (fill (thermal_gap 0.5) (thermal_bridge_width 0.5))"
        " (polygon (pts (xy 40 1) (xy 45 1) (xy 45 4) (xy 40 4))))\n"
        /* The position of this part is outside, but its pin is inside. */
        PART("R3", "F.Cu", "30 15", "50000000-0000-4000-8000-000000000012",
             PAD("1", "smd", "rect", "(at -15 0) (size 1 1) (layers \"F.Cu\")", "50000000-0000-4000-8000-000000000013"));
    char path[CP_PATH_CAP];
    FILE *out = start_board(path, "omitted");
    if (out != NULL) {
        (void)fputs(edge, out);
        (void)fputs(body, out);
    }
    if (!open_board(out, path)) {
        return;
    }
    CpViewRequest whole = request(CP_VIEW_BOARD, NULL);
    check(draw(&whole), "a part outside the outline");
    expect("Parts outside this area: R2 (60, 10)\nAlso outside this area: 2 tracks, 1 via, 1 zone.\n"
           "Parts with nothing to draw: LOGO1 (5, 15)\n");
    CpViewRequest area = area_request(0, 0, 20000, 20000);
    check(draw(&area), "an area with a part that has only texts");
    expect("Parts with nothing to draw: LOGO1 (5, 15)\n");
    expect_not("outside this area");
    whole.layers = "B.Cu";
    check(draw(&whole), "only the back layer");
    expect("Also outside this area: 1 via.\n");
    expect("Parts outside this area: R2 (60, 10)\n");
    whole.layers = NULL;
    check(draw(&whole), "the complete board again");
    expect("Not on the picture: objects with 1 reference to layers that the board does not define.\n");
    if (board("no-outline", TRACK("(start 1 5) (end 9 5)", "F.Cu", "A",
                                  "50000000-0000-4000-8000-000000000006"))) {
        check(draw(&whole), "a board without an outline");
        expect("The board has no outline on Edge.Cuts.\n");
    }
}

/* ---- Work ---------------------------------------------------------------- */

/* Many vias of one net without copper on the inner layers. Each via must not
 * be compared with each other via: that is more than 12,000 million steps. The
 * test counts the work, because the time depends on the computer. */
static void test_many_vias(void)
{
    char path[CP_PATH_CAP];
    FILE *out = start_board(path, "many-vias");
    for (uint32_t i = 0U; i < (uint32_t)MANY && out != NULL; ++i) {
        (void)fprintf(out, "\t(via (at %u.%u %u.%u) (size 0.15) (drill 0.1) (layers \"F.Cu\" \"B.Cu\")"
            " (remove_unused_layers yes) (keep_end_layers yes) (free yes) (capping no)"
            " (covering (front no) (back no)) (plugging (front no) (back no)) (filling no) (net \"GND\")"
            " (uuid \"60000000-0000-4000-8000-%012u\"))\n",
            (i % 400U) / 5U, ((i % 400U) % 5U) * 2U, (i / 400U) / 5U, ((i / 400U) % 5U) * 2U, i);
    }
    if (!open_board(out, path)) {
        return;
    }
    CpViewRequest inner = request(CP_VIEW_BOARD, NULL);
    inner.layers = "In1.Cu";
    check(cp_view_render(&view, &index_storage, &inner, &error) && view.canvas.work < 200000000U,
          "many vias on an inner layer");
    CpViewRequest all = request(CP_VIEW_BOARD, NULL);
    check(cp_view_render(&view, &index_storage, &all, &error), "many vias on all layers");
    check(cp_view_facts_write(&facts, &view, &index_storage, 1U, &error)
          && facts.total > (size_t)MANY && facts.next > 0U && facts.work < 50000000U,
          "text for many vias");
}

/* The search for removed copper in the text is part of the work limit. One long
 * track on each inner layer makes each pad look at all tracks of the net. */
static void test_text_work(void)
{
    char path[CP_PATH_CAP];
    board_header = many_layers;
    FILE *out = start_board(path, "text-work");
    board_header = header;
    for (int i = 1; i <= 8 && out != NULL; ++i) {
        (void)fprintf(out, "\t(segment (start 0 60) (end 60 120) (width 0.2) (layer \"In%d.Cu\")"
                           " (net \"A\") (uuid \"44000000-0000-4000-8000-%012d\"))\n", i, i);
    }
    for (int i = 0; i < WORK_TRACKS && out != NULL; ++i) {
        (void)fprintf(out, "\t(segment (start %d.%02d 130) (end %d.%02d 130.1) (width 0.1)"
                           " (layer \"F.Cu\") (net \"A\") (uuid \"45000000-0000-4000-8000-%012d\"))\n",
                      i / 100, i % 100, i / 100, i % 100, i);
    }
    if (out != NULL) {
        (void)fputs("\t(footprint \"T:B\" (layer \"F.Cu\") (at 0 0)"
                    " (uuid \"46000000-0000-4000-8000-000000000001\")"
                    " (property \"Reference\" \"U1\" (at 0 0 0) (layer \"F.SilkS\")"
                    " (uuid \"46000000-0000-4000-8000-000000000002\")"
                    " (effects (font (size 1 1) (thickness 0.15))))\n", out);
    }
    for (int i = 0; i < WORK_PADS && out != NULL; ++i) {
        (void)fprintf(out, "\t\t(pad \"%d\" thru_hole circle (at %d %d) (size 0.6 0.6) (drill 0.3)"
                           " (layers \"*.Cu\") (remove_unused_layers yes) (keep_end_layers yes)"
                           " (net \"A\") (uuid \"47000000-0000-4000-8000-%012d\"))\n",
                      i, i % 50, i / 50, i);
    }
    if (out != NULL) {
        (void)fputs("\t)\n", out);
    }
    if (!open_board(out, path)) {
        return;
    }
    CpViewRequest part = request(CP_VIEW_PART, "U1");
    check(cp_view_render(&view, &index_storage, &part, &error), "picture of a part with many pads");
    check(!cp_view_facts_write(&facts, &view, &index_storage, 1U, &error)
          && strcmp(error.reason, "limit_exceeded") == 0
          && facts.work < CP_CANVAS_MAX_WORK + (CP_CANVAS_MAX_WORK / 100U),
          "limit for the work of the text");
    part.layers = "F.Cu,B.Cu";
    check(draw(&part), "the same part with fewer layers");
}

/* Many wide arcs that each cover the complete picture. After the limit nothing
 * more is drawn, so the counted work is not more than 0.1 % above the limit. */
static void test_wide_arcs(void)
{
    char path[CP_PATH_CAP];
    FILE *out = start_board(path, "wide-arcs");
    for (uint32_t i = 0U; i < 400U && out != NULL; ++i) {
        (void)fprintf(out, "\t(arc (start 0 0) (mid 50 %u.5) (end 100 0) (width 90) (layer \"F.Cu\")"
            " (net \"A\") (uuid \"70000000-0000-4000-8000-%012u\"))\n", 20U + (i % 20U), i);
    }
    if (!open_board(out, path)) {
        return;
    }
    CpViewRequest area = area_request(49000, 10000, 2000, 2000);
    bool drawn = cp_view_render(&view, &index_storage, &area, &error);
    check(!drawn && cp_text_is(error.reason, "limit_exceeded")
          && view.canvas.work < CP_CANVAS_MAX_WORK + (CP_CANVAS_MAX_WORK / 1000U),
          "too many wide arcs are refused");
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        (void)fputs("Usage: copperline-view-board-tests <work-directory>\n", stderr);
        return 2;
    }
    directory = argv[1];
    test_removed_rings();
    test_pads();
    test_pad_forms();
    test_pad_rings();
    test_holes_in_pads();
    test_zone_layer_rings();
    test_back_drill_rings();
    test_unplated_rings();
    test_corner_rings();
    test_arc_rings();
    test_back_drills();
    test_trapezoid_rings();
    test_odd_vias();
    test_corners();
    test_findings();
    test_other_layer();
    test_pad_stack();
    test_cover();
    test_layers_without_cover();
    test_many_cover_layers();
    test_empty_outline();
    test_near_text();
    test_many_corners();
    test_round_forms();
    test_ambiguous();
    test_names();
    test_single_net();
    test_legend();
    test_part_on_part();
    test_omitted();
    test_many_vias();
    test_wide_arcs();
    test_text_work();
    close_board();
    if (failures > 0) {
        printf("%d checks failed\n", failures);
        return 1;
    }
    return puts("PASS unit_view_board") == EOF ? 1 : 0;
}
