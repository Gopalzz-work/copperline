/* Tests of the board pictures and their text with small boards that are
 * written here. Each test shows one property of a picture or its text.
 * Usage: copperline-view-board-tests <work-directory> */
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "../src/board.h"
#include "../src/board_index.h"
#include "../src/board_workspace.h"
#include "../src/text.h"
#include "../src/view_board.h"
#include "../src/view_facts.h"

enum {
    TEXT_CAP = 400000,
    ALL_TEXT = 1000000,
    MANY = 100000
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

static FILE *start_board(char path[CP_PATH_CAP], const char *name)
{
    (void)snprintf(path, CP_PATH_CAP, "%s/%s.kicad_pcb", directory, name);
    FILE *out = fopen(path, "wb");
    if (out != NULL) {
        (void)fputs(header, out);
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
        cp_view_facts_write(&facts, &view, &index_storage, next);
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

#define VIA(x, y, id) \
    "\t(via (at " x " " y ") (size 1) (drill 0.4) (layers \"F.Cu\" \"B.Cu\")" \
    " (remove_unused_layers yes) (keep_end_layers yes) (net \"A\") (uuid \"" id "\"))\n"
#define TRACK(points, layer, net, id) \
    "\t(segment " points " (width 0.2) (layer \"" layer "\") (net \"" net "\") (uuid \"" id "\"))\n"

/* The box of a diagonal track contains the second via, but the track does not
 * touch it. A graphic shape does not count as a connection. */
static void test_removed_rings(void)
{
    static const char body[] =
        VIA("5", "5", "10000000-0000-4000-8000-000000000001")
        VIA("13", "7", "10000000-0000-4000-8000-000000000002")
        TRACK("(start 5 5) (end 15 15)", "In1.Cu", "A", "10000000-0000-4000-8000-000000000003")
        "\t(gr_line (start 13 7) (end 13 9) (stroke (width 0.2) (type default)) (layer \"In2.Cu\")"
        " (net \"A\") (uuid \"10000000-0000-4000-8000-000000000004\"))\n";
    CpViewRequest inner = area_request(0, 0, 20000, 20000);
    inner.layers = "In1.Cu";
    if (!board("removed-rings", body)) {
        return;
    }
    check(draw(&inner), "inner layer");
    check(!is_empty_at(5350, 5000), "a ring with a track");
    check(is_empty_at(13350, 7000), "no ring where KiCad removed it");
    expect("Via A at (13, 7) size 1 hole 0.4 F.Cu to B.Cu, no ring on In1.Cu\n");
    expect("Via A at (5, 5) size 1 hole 0.4 F.Cu to B.Cu\n");
    CpViewRequest all = area_request(0, 0, 20000, 20000);
    check(draw(&all) && !is_empty_at(13350, 7000), "the ends of a via keep their rings");
    expect("Via A at (13, 7) size 1 hole 0.4 F.Cu to B.Cu, no ring on In1.Cu, In2.Cu\n");
    expect("Via A at (5, 5) size 1 hole 0.4 F.Cu to B.Cu, no ring on In2.Cu\n");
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
    expect("Pads of U1, 1: round rectangle 2 x 1, angle 30, on F.Cu\n");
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

/* ---- Objects that are easy to miss --------------------------------------- */

static void test_omitted(void)
{
    static const char body[] =
        PART("R1", "F.Cu", "10 10", "50000000-0000-4000-8000-000000000001",
             PAD("1", "smd", "rect", "(at 0 0) (size 1 1) (layers \"F.Cu\")", "50000000-0000-4000-8000-000000000002"))
        PART("R2", "F.Cu", "60 10", "50000000-0000-4000-8000-000000000003",
             PAD("1", "smd", "rect", "(at 0 0) (size 1 1) (layers \"F.Cu\")", "50000000-0000-4000-8000-000000000004"))
        TRACK("(start 1 5) (end 9 5)", "In9.Cu", "A", "50000000-0000-4000-8000-000000000005");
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
    expect("Parts outside this area: R2 (60, 10)\n");
    expect("Not on the picture: objects with 1 reference to layers that the board does not define.\n");
    if (board("no-outline", TRACK("(start 1 5) (end 9 5)", "F.Cu", "A",
                                  "50000000-0000-4000-8000-000000000006"))) {
        check(draw(&whole), "a board without an outline");
        expect("The board has no outline on Edge.Cuts.\n");
    }
}

/* ---- Work ---------------------------------------------------------------- */

static double seconds(clock_t start)
{
    return (double)(clock() - start) / (double)CLOCKS_PER_SEC;
}

/* Many vias of one net without copper on the inner layers. Each via must not
 * be compared with each other via. */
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
    clock_t start = clock();
    check(cp_view_render(&view, &index_storage, &inner, &error) && seconds(start) < 20.0,
          "many vias on an inner layer");
    CpViewRequest all = request(CP_VIEW_BOARD, NULL);
    start = clock();
    check(cp_view_render(&view, &index_storage, &all, &error), "many vias on all layers");
    cp_view_facts_write(&facts, &view, &index_storage, 1U);
    check(facts.total > (size_t)MANY && facts.next > 0U && seconds(start) < 20.0,
          "text for many vias");
}

/* Many wide arcs that each cover the complete picture. */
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
    clock_t start = clock();
    bool drawn = cp_view_render(&view, &index_storage, &area, &error);
    check(!drawn && cp_text_is(error.reason, "limit_exceeded") && seconds(start) < 60.0,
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
    test_corners();
    test_findings();
    test_names();
    test_omitted();
    test_many_vias();
    test_wide_arcs();
    close_board();
    if (failures > 0) {
        printf("%d checks failed\n", failures);
        return 1;
    }
    return puts("PASS unit_view_board") == EOF ? 1 : 0;
}
