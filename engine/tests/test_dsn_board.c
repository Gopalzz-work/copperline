#include "../src/dsn_board.h"
#include "../src/dsn_build.h"
#include "../src/dsn_write.h"
#include "../src/ses_check.h"
#include "../src/ses_geom.h"
#include "../src/board_workspace.h"
#include "../src/text.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/* The job for the router from small KiCad boards. Each expected value is from the
 * rules of KiCad 10.0.9. The board has a size of 40 mm x 30 mm, if the case has no
 * other outline. */

#define MM(value) ((int32_t)((value) * 1000000.0 + ((value) < 0.0 ? -0.5 : 0.5)))
#define OUTLINE "(gr_rect (start 0 0) (end 40 30) (stroke (width 0.1) (type solid))" \
    " (fill no) (layer \"Edge.Cuts\"))"
#define EDGE_LINE(x1, y1, x2, y2) "(gr_line (start " #x1 " " #y1 ") (end " #x2 " " #y2 ")" \
    " (stroke (width 0.1) (type solid)) (layer \"Edge.Cuts\"))"
#define EDGE_ARC(x1, y1, x2, y2, x3, y3) "(gr_arc (start " #x1 " " #y1 ") (mid " #x2 " " #y2 \
    ") (end " #x3 " " #y3 ") (stroke (width 0.1) (type solid)) (layer \"Edge.Cuts\"))"
#define EDGE_CIRCLE(x, y, edge) "(gr_circle (center " #x " " #y ") (end " #edge " " #y ")" \
    " (stroke (width 0.1) (type solid)) (fill no) (layer \"Edge.Cuts\"))"
#define PART(at, inside) "(footprint \"T:P\" (layer \"F.Cu\") (at " at ") " inside ")"
/* Two pads of the net A, so that the net has a connection. */
#define PAIR PART("5 5", "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"A\"))" \
                  "(pad \"2\" smd rect (at 30 0) (size 1 1) (layers \"F.Cu\") (net \"A\"))")
/* One pad in a footprint at 20 mm, 10 mm. */
#define PAD(text) PART("20 10", "(pad \"1\" " text ")")

enum {
    TEXT_CAP = 65536,
    MEMORY_BYTES = 1048576,
    INDEX_BYTES = 4194304,
    ITEMS = 4096
};

static char text[TEXT_CAP];
static union {
    double align;
    unsigned char bytes[INDEX_BYTES];
} index_memory;
static union {
    double align;
    unsigned char bytes[MEMORY_BYTES];
} memory;
static CpBoardIndex board_index;
static CpDsnRules rules;
static CpDsnBoard board;
static CpError error;
static int failures;

static void check(bool ok, const char *label)
{
    if (!ok) {
        (void)printf("FAIL %s (reason %s: %s)\n", label, error.reason, error.message);
        ++failures;
    }
}

static void append(size_t *len, const char *part)
{
    size_t count = strlen(part);
    if (*len + count < sizeof text) {
        memcpy(&text[*len], part, count + 1U);
        *len += count;
    } else {
        check(false, "the text of the test is too long");
    }
}

/* Open a board with four copper layers. In2.Cu is a power layer. */
static bool open_board(const char *body)
{
    static const char header[] = "(kicad_pcb (version 20260206) (generator \"pcbnew\")"
        " (generator_version \"10.0\") (general (thickness 1.6)) (paper \"A4\")"
        " (layers (0 \"F.Cu\" signal) (4 \"In1.Cu\" signal) (6 \"In2.Cu\" power)"
        " (2 \"B.Cu\" signal) (1 \"F.Mask\" user) (3 \"B.Mask\" user)"
        " (5 \"F.SilkS\" user) (25 \"Edge.Cuts\" user))\n";
    size_t len = 0U;
    append(&len, header);
    append(&len, body);
    append(&len, ")\n");
    CpBoardWorkspace workspace = {text, sizeof text, len, 0U, index_memory.bytes,
                                  sizeof index_memory.bytes};
    return cp_board_index_build(&board_index, &workspace, &error);
}

static bool make_with(const char *body, const CpDsnBoardRequest *request)
{
    const CpDsnMemory space = {memory.bytes, sizeof memory.bytes};
    cp_error_clear(&error);
    if (!open_board(body)) {
        check(false, "the test board is not readable");
        return false;
    }
    return cp_dsn_board_job(&board_index, &rules, request, &space, &board, &error);
}

static bool make(const char *body)
{
    const CpDsnBoardRequest request = {NULL, {{0U, 0U}}, false};
    return make_with(body, &request);
}

static void expect_reason(const char *body, const char *reason, const char *label)
{
    bool ok = make(body);
    check((bool)(!ok && cp_text_is(error.reason, reason)), label);
}

/* Is the point in the copper of a pad on this layer? */
static bool pad_has(uint32_t pad, uint32_t layer, double x, double y) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpDsnJob *job = &board.job;
    CpBoardPoint point = {MM(x), MM(y)};
    CpSesShape dot = {&point, 1U, 0.0, false, false};
    for (uint32_t i = 0U; pad < job->pad_count && i < job->pads[pad].copper_count; ++i) {
        const CpDsnCopper *copper = &job->copper[job->pads[pad].first_copper + i];
        CpSesShape shape = {&job->points[copper->shape.first_point], copper->shape.point_count,
                            (double)copper->shape.width / 2.0, copper->shape.filled,
                            copper->shape.filled};
        if (cp_dsn_layer_has(&copper->layers, layer) && cp_ses_closer(&dot, &shape, 0.0)) {
            return true;
        }
    }
    return false;
}

/* The number of areas at this point on this layer. */
static uint32_t areas_at(uint32_t layer, double x, double y) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpDsnJob *job = &board.job;
    CpBoardPoint point = {MM(x), MM(y)};
    CpSesShape dot = {&point, 1U, 0.0, false, false};
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < job->keepout_count; ++i) {
        const CpDsnKeepout *area = &job->keepouts[i];
        CpSesShape shape = {&job->points[area->shape.first_point], area->shape.point_count,
                            (double)area->shape.width / 2.0, area->shape.filled,
                            area->shape.filled};
        count += cp_dsn_layer_has(&area->layers, layer)
            && cp_ses_closer(&dot, &shape, 0.0) ? 1U : 0U;
    }
    return count;
}

/* Compare the edge of the first pad: the first point of each pair is in the pad
 * and the second one is not. */
typedef struct {
    const char *pad;
    double points[8][2];
} Outline;

static void expect_outline(const Outline *outline)
{
    char body[TEXT_CAP / 8];
    int len = snprintf(body, sizeof body, "%s(footprint \"T:P\" (layer \"F.Cu\") (at 20 10)"
                       " (pad \"1\" %s (layers \"F.Cu\") (net \"A\")))", OUTLINE, outline->pad);
    check((bool)(len > 0 && (size_t)len < sizeof body && make(body)), outline->pad);
    for (uint32_t i = 0U; i < 8U; ++i) {
        double x = outline->points[i][0];
        double y = outline->points[i][1];
        bool inside = (bool)(i % 2U == 0U);
        if ((x != 0.0 || y != 0.0)
            && pad_has(0U, 0U, 20.0 + x, 10.0 + y) != inside) {
            (void)printf("FAIL %s: the point %.4f %.4f\n", outline->pad, x, y);
            ++failures;
        }
    }
}

/* ---- Pads -------------------------------------------------------------- */

static void test_outlines(void)
{
    static const Outline outlines[] = {
        {"smd circle (at 0 0) (size 2 2)",
         {{0.999, 0}, {1.001, 0}, {0.7, 0.7}, {0.71, 0.71}, {0, -0.999}, {0, -1.001}}},
        {"smd rect (at 1 2) (size 2 1)",
         {{1.999, 2.499}, {2.001, 2.4}, {0.001, 1.501}, {-0.001, 1.6}, {1, 2.499}, {1, 2.501}}},
        /* KiCad turns counterclockwise on the screen. */
        {"smd rect (at 0 0 30) (size 4 1)",
         {{1.6, -0.9}, {1.6, 0.9}, {-1.6, 0.9}, {-1.6, -0.9}, {1.98, -0.57}, {2.0, -0.55}}},
        {"smd oval (at 0 0 90) (size 3 1)",
         {{0, 1.499}, {0, 1.501}, {0.499, 0.9}, {0.501, 0.9}, {0.34, 1.34}, {0.36, 1.37}}},
        {"smd oval (at 0 0) (size 1 3)", {{0, 1.499}, {0, 1.501}, {0.499, 0.9}, {0.501, 0.9}}},
        /* The radius is 0.25 mm. The straight parts are outside the corner. */
        {"smd roundrect (at 0 0) (size 2 1) (roundrect_rratio 0.25)",
         {{0.926, 0.426}, {0.935, 0.435}, {0.999, 0.2}, {1.001, 0.2}, {-0.926, -0.426},
          {-0.935, -0.435}, {0.7, -0.499}, {0.7, -0.501}}},
        {"smd roundrect (at 0 0) (size 2 1) (roundrect_rratio 0.25) (chamfer_ratio 0.4)"
         " (chamfer top_left bottom_right)",
         {{0.79, 0.3}, {0.81, 0.31}, {-0.79, -0.3}, {-0.81, -0.31}, {0.92, -0.42},
          {0.94, -0.44}, {-0.92, 0.42}, {-0.94, 0.44}}},
        {"smd roundrect (at 0 0) (size 2 1) (roundrect_rratio 0) (chamfer_ratio 0.4)"
         " (chamfer top_right bottom_left)",
         {{0.79, -0.3}, {0.81, -0.31}, {-0.79, 0.3}, {-0.81, 0.31}, {0.999, 0.499},
          {1.001, 0.499}, {-0.999, -0.499}, {-1.001, -0.499}}},
        {"smd trapezoid (at 0 0) (size 2 2) (rect_delta 1 0)",
         {{0.9, 0.5}, {0.9, 0.6}, {-0.9, 1.4}, {-0.9, 1.5}, {-0.999, 0}, {-1.001, 0}}},
        {"thru_hole circle (at 0 0) (size 2 2) (drill 0.8 (offset 0.5 0))",
         {{1.499, 0}, {1.501, 0}, {-0.499, 0}, {-0.501, 0}}},
        {"smd custom (at 0 0 90) (size 0.5 0.5) (options (clearance outline) (anchor rect))"
         " (primitives (gr_poly (pts (xy 0 0) (xy 2 0) (xy 2 1)) (width 0.1) (fill yes)))",
         {{0.249, 0.249}, {0.251, 0.249}, {0.5, -1.9}, {0.5, -0.7}, {0, -2.049}, {0, -2.051},
          {0.95, -1.99}, {0.5, -2.06}}},
        {"smd custom (at 0 0) (size 0.5 0.5) (options (clearance outline) (anchor circle))"
         " (primitives (gr_circle (center 1 0) (end 1.5 0) (width 0.2) (fill yes))"
         " (gr_circle (center -2 0) (end -1 0) (width 0.2) (fill no))"
         " (gr_arc (start 0 2) (mid 2 0) (end 0 -2) (width 0.2))"
         " (gr_line (start 0 0) (end 0 3) (width 0.2))"
         " (gr_curve (pts (xy 0 0) (xy 0 -4) (xy 1 -4) (xy 1 0)) (width 0.2))"
         " (gr_rect (start 3 3) (end 4 4) (width 0) (fill yes)))",
         {{1.0, 0.59}, {1.0, 0.61}, {-2, 1.09}, {-2, 0.89}, {0.5, -3.09}, {0.5, -3.11},
          {3.9, 3.9}, {4.01, 3.9}}}
    };
    for (size_t i = 0U; i < sizeof outlines / sizeof outlines[0]; ++i) {
        expect_outline(&outlines[i]);
    }
}

/* The clearance of a pad, its footprint and its hole. */
static void test_clearances(void)
{
    static const struct {
        const char *part;
        int32_t pad;
        int32_t area;
    } cases[] = {
        {PAD("smd rect (at 0 0) (size 1 1) (layers \"F.Cu\")"), 0, -1},
        {PAD("smd rect (at 0 0) (size 1 1) (clearance 0.5) (layers \"F.Cu\")"), MM(0.5), -1},
        {PAD("smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (clearance 0.1)"), 0, -1},
        {PAD("smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (pinfunction \"a\\\"(b\")"
             " (clearance 0.7)"), MM(0.7), -1},
        {PART("20 10", "(clearance 0.9) (pad \"1\" smd rect (at 0 0) (size 1 1)"
              " (layers \"F.Cu\"))"), MM(0.9), -1},
        {PART("20 10", "(clearance 0.9) (pad \"1\" smd rect (at 0 0) (size 1 1)"
              " (layers \"F.Cu\") (clearance 0.4))"), MM(0.4), -1},
        {PART("20 10", "(descr \"(clearance 9)\") (pad \"1\" smd rect (at 0 0) (size 1 1)"
              " (layers \"F.Cu\") (pinfunction \"(clearance 9)\"))"), 0, -1},
        /* A mounting hole without copper. */
        {PAD("np_thru_hole circle (at 0 0) (size 3 3) (drill 3) (layers \"*.Cu\")"), -1,
         MM(0.25)},
        {PAD("np_thru_hole circle (at 0 0) (size 3 3) (drill 3) (layers \"*.Cu\")"
             " (clearance 1.7)"), -1, MM(1.7)},
        /* A slot without plating is an edge of the board. */
        {PAD("np_thru_hole oval (at 0 0) (size 3 1) (drill oval 3 1) (layers \"*.Cu\")"), -1,
         MM(0.5)},
        /* The hole needs 0.25 mm. The ring is 0.05 mm, 0.02 mm and nothing. */
        {PAD("thru_hole circle (at 0 0) (size 1 1) (drill 0.9) (layers \"*.Cu\")"), 0, -1},
        {PAD("thru_hole circle (at 0 0) (size 1 1) (drill 0.96) (layers \"*.Cu\")"), MM(0.23),
         -1},
        {PAD("thru_hole circle (at 0 0) (size 1 1) (drill 1.2) (layers \"*.Cu\")"), MM(0.25),
         -1},
        {PAD("thru_hole rect (at 0 0) (size 2 1) (drill 0.6 (offset 0.18 0))"
             " (layers \"*.Cu\")"), MM(0.23), -1},
        {PAD("thru_hole oval (at 0 0) (size 3 1) (drill oval 2.98 0.98) (layers \"*.Cu\")"),
         MM(0.25), -1}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        char body[TEXT_CAP / 8];
        (void)snprintf(body, sizeof body, "%s%s", OUTLINE, cases[i].part);
        check(make(body), cases[i].part);
        check(board.job.pad_count == (cases[i].pad >= 0 ? 1U : 0U), cases[i].part);
        check((bool)(cases[i].pad < 0 || board.job.pads[0].clearance == cases[i].pad),
              cases[i].part);
        check(board.job.keepout_count == (cases[i].area >= 0 ? 1U : 0U), cases[i].part);
        check((bool)(cases[i].area < 0
                     || (board.job.keepouts[0].clearance == cases[i].area
                         && board.job.keepouts[0].layers.bits[0] == 15U
                         && board.job.keepouts[0].tracks && board.job.keepouts[0].vias)),
              cases[i].part);
    }
    /* The value of a footprint is for its own pads only. */
    check((bool)(make(OUTLINE PART("10 10", "(clearance 0.9) (pad \"1\" smd rect (at 0 0)"
                                   " (size 1 1) (layers \"F.Cu\")) (pad \"2\" smd rect (at 2 0)"
                                   " (size 1 1) (layers \"F.Cu\"))")
                      PAD("smd rect (at 0 0) (size 1 1) (layers \"F.Cu\")"))
                 && board.job.pad_count == 3U && board.job.pads[0].clearance == MM(0.9)
                 && board.job.pads[1].clearance == MM(0.9)
                 && board.job.pads[2].clearance == 0), "two footprints");
}

static void test_holes(void)
{
    /* A track can give this pad its copper on the inner layers. */
    check(make(OUTLINE PAD("thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers \"*.Cu\")"
                           " (remove_unused_layers yes) (keep_end_layers yes) (net \"A\")")),
          "a pad with unused layers");
    check((bool)(board.job.pad_count == 1U && pad_has(0U, 0U, 20.9, 10)
                 && pad_has(0U, 1U, 20.9, 10) && pad_has(0U, 3U, 20.9, 10)
                 && board.job.keepout_count == 0U), "the layers of the pad");
    check(make(OUTLINE PART("20 10 90", "(pad \"\" np_thru_hole oval (at 0 0 90) (size 3 1)"
                            " (drill oval 3 1) (layers \"*.Cu\"))")), "a slot");
    check((bool)(areas_at(0U, 20, 11.499) == 1U && areas_at(0U, 20, 11.501) == 0U
                 && areas_at(2U, 20.499, 10) == 1U && areas_at(2U, 20.501, 10) == 0U),
          "the place of the slot");
    expect_reason(OUTLINE PAD("thru_hole circle (at 0 0) (size 2 2) (drill 1)"
                              " (layers \"*.Cu\") (front_post_machining counterbore (size 3)"
                              " (depth 0.5))"),
                  "unsupported_board_copper", "a counterbore");
    expect_reason(OUTLINE "(via (at 9 9) (size 2) (drill 1) (layers \"F.Cu\" \"B.Cu\")"
                  " (front_post_machining counterbore (size 3) (depth 0.5)) (net \"A\"))",
                  "unsupported_board_copper", "a counterbore in a via");
    /* A back drill removes copper and has a larger hole. */
    check(make(OUTLINE PAD("thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers \"*.Cu\")"
                           " (backdrill (size 1.4) (layers \"B.Cu\" \"In2.Cu\")) (net \"A\")")),
          "a back drill");
    check((bool)(pad_has(0U, 1U, 20.9, 10) && !pad_has(0U, 3U, 20.9, 10)
                 && areas_at(3U, 20.69, 10) == 1U && areas_at(3U, 20.71, 10) == 0U),
          "the hole of the back drill");
}

/* A position for the end of a track: in the copper and with the track on the
 * board. */
static void test_positions(void)
{
    check(make(OUTLINE PAIR PART("39.95 10", "(pad \"1\" smd rect (at 0 0) (size 1 1)"
                                 " (layers \"F.Cu\") (net \"A\"))")), "a pad over the edge");
    check((bool)(board.job.pad_count == 3U && board.uses[0] == CP_DSN_NET_ROUTED
                 && board.job.pads[2].position.x <= MM(39.9)
                 && board.job.pads[2].position.x > MM(39.8)
                 && board.job.pads[2].position.y == MM(10)), "a position on the board");
    /* The track is 0.2 mm wide, and only 0.05 mm of the pad is on the board. */
    check(make(OUTLINE PAIR PART("40.45 10", "(pad \"1\" smd rect (at 0 0) (size 1 1)"
                                 " (layers \"F.Cu\") (net \"A\"))")), "a pad far over the edge");
    check((bool)(board.job.pad_count == 3U && board.uses[0] == CP_DSN_NET_PAD
                 && board.routed_nets == 0U && board.job.pads[2].position.x == MM(40.45)),
          "a net without a position for a track");
    /* The two parts of the first pad have no common place. */
    check(make(OUTLINE PAIR PAD("smd custom (at 0 0) (size 0.5 0.5) (layers \"F.Cu\")"
                                " (net \"A\") (clearance 0.3) (options (clearance outline)"
                                " (anchor circle)) (primitives (gr_poly (pts (xy 0.05 -0.5)"
                                " (xy 1 -0.5) (xy 1 0.5) (xy 0.05 0.5)) (width 0) (fill yes)))")),
          "a pad with two parts");
    check((bool)(board.job.pad_count == 3U && board.uses[0] == CP_DSN_NET_ROUTED),
          "the position of a pad with two parts");
    check(make(OUTLINE PAD("smd rect (at 0 0) (size 0.0002 1) (layers \"F.Cu\") (net \"A\")"
                           " (clearance 0.3)")), "a pad that is too narrow");
    check((bool)(board.job.pad_count == 0U && board.uses[0] == CP_DSN_NET_PAD
                 && board.job.keepout_count == 1U && board.job.keepouts[0].clearance == MM(0.3)
                 && areas_at(0U, 20, 10.4) == 1U), "the pad is an area");
}

/* ---- The outline of the board ------------------------------------------ */

static void test_edges(void)
{
    /* Lines in any order and direction, with small spaces between the ends. */
    check(make(EDGE_LINE(0, 0, 40, 0) EDGE_LINE(0, 30, 0, 0) EDGE_LINE(40, 30, 40.007, 0.007)
               EDGE_LINE(40, 30, 0, 30)), "an outline with four lines");
    check((bool)(board.job.contour_count == 1U && !board.job.contours[0].hole
                 && board.job.contours[0].point_count >= 4U
                 && board.job.origin.x == MM(20) && board.job.origin.y == MM(15)
                 && board.job.edge_clearance == MM(0.5)), "the values of the outline");
    check(make(EDGE_LINE(0, 0, 30, 0) EDGE_ARC(30, 0, 37.07106, 2.92893, 40, 10)
               EDGE_LINE(40, 30, 40, 10) EDGE_LINE(0, 0, 0, 30) EDGE_LINE(0, 30, 40, 30)),
          "an outline with an arc");
    double farthest = 0.0;
    for (uint32_t i = 0U; i < board.job.contours[0].point_count; ++i) {
        double x = (double)board.job.points[i].x - (double)MM(30);
        double y = (double)MM(10) - (double)board.job.points[i].y;
        double away = x > 0.0 && y > 0.0 ? fabs(sqrt(x * x + y * y) - (double)MM(10)) : 0.0;
        farthest = away > farthest ? away : farthest;
    }
    check((bool)(farthest < 30.0 && board.job.contours[0].point_count > 50U
                 && board.job.edge_clearance == MM(0.5) + CP_DSN_ARC_ERROR_NM),
          "the points of the arc");
    /* Holes, also from a footprint, and the outer line is not the first one. */
    check(make(EDGE_CIRCLE(10, 10, 12) OUTLINE
               PART("30 10", "(fp_rect (start -1 -1) (end 1 1) (stroke (width 0.1)"
                    " (type solid)) (fill no) (layer \"Edge.Cuts\"))")), "holes in the board");
    check((bool)(board.job.contour_count == 3U && board.job.contours[0].hole
                 && !board.job.contours[1].hole && board.job.contours[2].hole),
          "the holes are holes");
    check(make("(gr_circle (center 20 15) (end 30 15) (stroke (width 0.1) (type solid))"
               " (fill yes) (layer \"Edge.Cuts\"))"), "a round board");
    check((bool)(board.job.contour_count == 1U && board.job.origin.x == MM(20)), "its middle");
    check(make("(gr_rect (start 0 0) (end 40 30) (radius 5) (stroke (width 0.1)"
               " (type solid)) (fill no) (layer \"Edge.Cuts\"))"), "a board with round corners");
    check(board.job.contours[0].point_count > 100U, "the round corners");
    check(make("(gr_curve (pts (xy 0 0) (xy 0 -9) (xy 40 -9) (xy 40 0)) (stroke (width 0.1)"
               " (type solid)) (layer \"Edge.Cuts\"))"
               EDGE_LINE(40, 0, 40, 30) EDGE_LINE(40, 30, 0, 30) EDGE_LINE(0, 0, 0, 30)),
          "a board with a curve");
    check(make("(gr_poly (pts (xy 0 0) (xy 40 0) (xy 40 30)) (stroke (width 0.1)"
               " (type solid)) (fill no) (layer \"Edge.Cuts\"))"), "a board from a polygon");
    check(board.job.contours[0].point_count == 3U, "its corners");
}

static void test_bad_edges(void)
{
    static const char *const outlines[] = {
        "",
        EDGE_LINE(0, 0, 40, 0) EDGE_LINE(40, 0, 40, 30) EDGE_LINE(40, 30, 0, 30)
            EDGE_LINE(0, 30, 0, 0.02),
        EDGE_LINE(0, 0, 40, 0) EDGE_LINE(40, 0.02, 40, 30) EDGE_LINE(40, 30, 0, 0),
        EDGE_LINE(0, 0, 40, 0) EDGE_LINE(40, 0, 0, 0),
        OUTLINE EDGE_LINE(5, 5, 6, 6),
        OUTLINE EDGE_CIRCLE(50, 10, 52),
        OUTLINE EDGE_CIRCLE(39, 10, 42),
        EDGE_CIRCLE(600, 10, 1200)
    };
    for (size_t i = 0U; i < sizeof outlines / sizeof outlines[0]; ++i) {
        expect_reason(outlines[i], "invalid_route_outline", outlines[i]);
    }
}

/* ---- Areas ------------------------------------------------------------- */

#define SQUARE "(polygon (pts (xy 10 10) (xy 20 10) (xy 20 20) (xy 10 20)))"
#define RULE_AREA(layers, tracks, vias) "(zone (layers " layers ") (hatch edge 0.5)" \
    " (connect_pads (clearance 0)) (min_thickness 0.25) (keepout (tracks " tracks \
    ") (vias " vias ") (pads allowed) (copperpour allowed) (footprints allowed))" \
    " (fill (thermal_gap 0.5) (thermal_bridge_width 0.5)) " SQUARE ")"
#define ZONE(net, layers, polygons) "(zone " net " (layers " layers ") (hatch edge 0.5)" \
    " (connect_pads (clearance 0.5)) (min_thickness 0.25)" \
    " (fill yes (thermal_gap 0.5) (thermal_bridge_width 0.5)) " polygons ")"

static void test_zones(void)
{
    check(make(OUTLINE RULE_AREA("\"F.Cu\" \"B.Cu\" \"F.Mask\"", "not_allowed", "allowed")),
          "an area without tracks");
    check((bool)(board.job.keepout_count == 1U && board.job.keepouts[0].tracks
                 && !board.job.keepouts[0].vias && board.job.keepouts[0].layers.bits[0] == 9U
                 && board.job.keepouts[0].shape.point_count == 4U
                 && board.job.keepouts[0].clearance == 0
                 && areas_at(0U, 19.9, 19.9) == 1U && areas_at(0U, 20.1, 19.9) == 0U),
          "the values of the area");
    check(make(OUTLINE RULE_AREA("\"F.Cu\"", "allowed", "not_allowed")),
          "an area without vias");
    check((bool)(!board.job.keepouts[0].tracks && board.job.keepouts[0].vias), "only vias");
    check((bool)(make(OUTLINE RULE_AREA("\"F.Cu\"", "allowed", "allowed"))
                 && board.job.keepout_count == 0U), "an area without a rule for tracks");
    check((bool)(make(OUTLINE RULE_AREA("\"F.Mask\"", "not_allowed", "not_allowed"))
                 && board.job.keepout_count == 0U), "an area without a copper layer");
    check(make(OUTLINE ZONE("(net \"A\")", "\"F.Cu\" \"In2.Cu\"", SQUARE)), "a zone");
    check((bool)(board.job.plane_count == 2U && board.job.planes[0].net == 0U
                 && board.job.planes[0].layer == 0U && board.job.planes[1].layer == 2U
                 && board.job.planes[0].point_count == 4U && board.left_out_zones == 0U),
          "the outline of the zone");
    check((bool)(make(OUTLINE ZONE("", "\"F.Cu\"", SQUARE)) && board.job.plane_count == 0U
                 && board.left_out_zones == 0U), "a zone without a net");
    check(make(OUTLINE ZONE("(net \"A\")", "\"F.Cu\"", SQUARE
                            "(polygon (pts (xy 12 12) (xy 14 12) (xy 14 14)))")),
          "a zone with a hole");
    check((bool)(board.job.plane_count == 0U && board.left_out_zones == 1U),
          "the zone is not in the job");
    check(make(OUTLINE ZONE("(net \"A\")", "\"F.Cu\"", "(polygon (pts (xy 10 10)"
                            " (arc (start 20 10) (mid 25 15) (end 20 20)) (xy 10 20)))")),
          "a zone with an arc");
    check(board.job.planes[0].point_count > 50U, "the arc of the zone");
}

static void test_drawings(void)
{
    check(make(OUTLINE PAIR "(gr_line (start 10 10) (end 20 10) (stroke (width 0.4)"
               " (type solid)) (layer \"F.Cu\") (net \"A\"))"), "a line of copper");
    check((bool)(board.uses[0] == CP_DSN_NET_DRAWN && areas_at(0U, 15, 10.199) == 1U
                 && areas_at(0U, 15, 10.201) == 0U && areas_at(3U, 15, 10) == 0U
                 && !board.job.classes[board.job.nets[0].net_class].routed),
          "the net of the line is not for the router");
    check(make(OUTLINE PAIR "(gr_rect (start 10 10) (end 20 20) (stroke (width 0)"
               " (type solid)) (fill hatch) (layer \"B.Cu\"))"
               "(gr_line (start 1 1) (end 2 2) (stroke (width 0.4) (type solid))"
               " (layer \"F.SilkS\"))"), "a hatched area");
    check((bool)(board.uses[0] == CP_DSN_NET_ROUTED && board.job.keepout_count == 1U
                 && areas_at(3U, 15, 15) == 1U), "a hatched area is closed");
    check(make(OUTLINE "(gr_rect (start 10 10) (end 20 20) (stroke (width 0.2)"
               " (type solid)) (fill no) (layer \"B.Cu\"))"), "a rectangle without an inside");
    check((bool)(areas_at(3U, 15, 15) == 0U && areas_at(3U, 15, 10.099) == 1U
                 && areas_at(3U, 10, 15) == 1U), "only the line of the rectangle");
    check(make(OUTLINE PART("20 10", "(net_tie_pad_groups \"1,2\")"
               " (pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"A\"))"
               " (pad \"2\" smd rect (at 1 0) (size 1 1) (layers \"F.Cu\") (net \"B\"))"
               " (pad \"3\" smd rect (at 5 0) (size 1 1) (layers \"F.Cu\"))")), "a net tie");
    check((bool)(board.uses[0] == CP_DSN_NET_TIED && board.uses[1] == CP_DSN_NET_TIED
                 && board.uses[2] == CP_DSN_NET_NONE && board.routed_nets == 0U),
          "the nets of a net tie");
}

#define COPPER_TEXT(words, at, effects) "(gr_text \"" words "\" (at " at ") (layer \"F.Cu\")" \
    " (effects (font (size 1 1) (thickness 0.2))" effects "))"

static void test_texts(void)
{
    /* KiCad makes the text ABC 2.7 mm wide. */
    check((bool)(make(OUTLINE COPPER_TEXT("ABC", "20 10", "")) && areas_at(0U, 18.7, 10) == 1U
                 && areas_at(0U, 21.3, 10) == 1U && areas_at(0U, 20, 10.6) == 1U
                 && areas_at(0U, 20, 14) == 0U && areas_at(0U, 25, 10) == 0U), "a text");
    check((bool)(make(OUTLINE COPPER_TEXT("ABC", "20 10 90", "")) && areas_at(0U, 20, 8.7) == 1U
                 && areas_at(0U, 20, 11.3) == 1U && areas_at(0U, 23, 10) == 0U),
          "a turned text");
    check((bool)(make(OUTLINE COPPER_TEXT("ABC", "20 10", " (justify left)"))
                 && areas_at(0U, 22.7, 10) == 1U), "a text from the left");
    check((bool)(make(OUTLINE COPPER_TEXT("A\\nB\\nC", "20 10", " (justify top)"))
                 && areas_at(0U, 20, 14.5) == 1U), "a text with three lines");
    check((bool)(make(OUTLINE COPPER_TEXT("", "20 10", "")) && board.job.keepout_count == 0U),
          "an empty text");
    expect_reason(OUTLINE COPPER_TEXT("${REV}", "20 10", ""), "unsupported_board_copper",
                  "a text with a variable");
    expect_reason(OUTLINE "(gr_text_box \"A\" (start 1 1) (end 9 9) (layer \"F.Cu\")"
                  " (effects (font (size 1 1) (thickness 0.2))) (border no)"
                  " (stroke (width 0) (type solid)))", "unsupported_board_copper",
                  "a text box");
}

/* ---- Tracks, nets and layers ------------------------------------------- */

#define SEGMENT(x1, y1, x2, y2, more) "(segment (start " #x1 " " #y1 ") (end " #x2 " " #y2 \
    ") (width 0.3) (layer \"F.Cu\") (net \"A\") " more ")"
#define VIA(at, more) "(via (at " at ") (size 0.8) (drill 0.4) (layers \"F.Cu\" \"B.Cu\")" \
    " (net \"A\") " more ")"

static void test_tracks(void)
{
    static const char tracks[] = OUTLINE PAIR SEGMENT(5, 5, 9, 5, "")
        SEGMENT(9, 5, 9, 9, "(locked yes)") VIA("9 9", "") VIA("12 9", "(locked yes)")
        "(via blind (at 15 9) (size 0.5) (drill 0.2) (layers \"F.Cu\" \"In1.Cu\") (net \"A\"))"
        "(arc (start 9 9) (mid 10.5 7.5) (end 12 9) (width 0.3) (layer \"B.Cu\") (net \"A\"))"
        "(segment (start 1 1) (end 2 1) (width 0.0005) (layer \"F.Cu\"))";
    const CpDsnBoardRequest keep = {NULL, {{0U, 0U}}, true};
    const CpDsnJob *job = &board.job;
    check(make(tracks), "tracks and vias");
    check((bool)(job->via_count == 3U && job->net_count == 2U && job->wire_count > 20U
                 && !job->wires[0].locked && job->wires[0].width == MM(0.3)
                 && job->wires[0].ends[1].x == MM(9) && job->wires[1].locked), "the tracks");
    /* The parts of an arc are locked. A track without a net has the last net. */
    const CpDsnWire *last = &job->wires[job->wire_count - 1U];
    check((bool)(last->net == 1U && last->locked && last->width == CP_DSN_MIN_WIDTH_NM
                 && job->wires[2].locked && job->wires[2].layer == 3U
                 && job->wires[2].width == MM(0.3) + 2 * CP_DSN_ARC_ERROR_NM
                 && job->wires[2].ends[0].x == MM(9)
                 && job->wires[job->wire_count - 2U].ends[1].x == MM(12)), "the arc");
    check((bool)(!job->vias[0].locked && job->vias[1].locked
                 && job->vias[0].type == job->vias[1].type
                 && job->via_types[job->vias[0].type].size == MM(0.8)
                 && board.drills[job->vias[0].type] == MM(0.4)
                 && job->via_types[job->vias[0].type].layers.bits[0] == 15U
                 && job->via_types[job->vias[2].type].layers.bits[0] == 3U
                 && board.drills[job->vias[2].type] == MM(0.2)), "the via types");
    uint32_t via = job->classes[job->nets[0].net_class].via;
    check((bool)(via != CP_BOARD_NONE && job->via_types[via].size == MM(0.6)
                 && board.drills[via] == MM(0.3)), "the via of the net class");
    check((bool)(make_with(tracks, &keep) && job->wires[0].locked && job->vias[0].locked),
          "all tracks stay");
    /* The hole of this via needs more than the clearance of the class. */
    check((bool)(make(OUTLINE PAIR VIA("9 9", "") "(via (at 12 9) (size 0.5) (drill 0.46)"
                      " (layers \"F.Cu\" \"B.Cu\") (net \"A\"))")
                 && job->classes[job->nets[0].net_class].clearance == MM(0.23)),
          "a via with a narrow ring");
}

/* Freerouting ignores a track that has an end beyond the box of the outline. */
static void test_far_tracks(void)
{
    const CpDsnBoardRequest keep = {NULL, {{0U, 0U}}, true};
    static const char line[] = OUTLINE PAIR SEGMENT(38, 5, 41, 5, "");
    static const char via[] = OUTLINE PAIR VIA("9 31", "");
    check((bool)(make(line) && board.job.wire_count == 0U && board.job.keepout_count == 0U
                 && board.uses[0] == CP_DSN_NET_ROUTED), "an unlocked track over the edge");
    check((bool)(make_with(line, &keep) && board.job.wire_count == 0U
                 && areas_at(0U, 39, 5.149) == 1U && areas_at(0U, 39, 5.151) == 0U
                 && board.uses[0] == CP_DSN_NET_PAD), "a track over the edge that stays");
    check((bool)(make(OUTLINE PAIR SEGMENT(41, 5, 38, 5, "(locked yes)"))
                 && areas_at(0U, 39, 5) == 1U && board.uses[0] == CP_DSN_NET_PAD),
          "a locked track over the edge");
    check((bool)(make(OUTLINE PAIR "(arc (start 10 29) (mid 11 31) (end 12 29) (width 0.3)"
                      " (layer \"F.Cu\") (net \"A\"))")
                 && board.uses[0] == CP_DSN_NET_PAD && areas_at(0U, 11, 31) >= 1U
                 && board.job.wire_count > 0U), "an arc over the edge");
    check((bool)(make(via) && board.job.via_count == 0U && board.job.keepout_count == 0U),
          "an unlocked via over the edge");
    check((bool)(make_with(via, &keep) && board.job.via_count == 0U
                 && areas_at(1U, 9, 30.61) == 1U && areas_at(1U, 9, 30.59) == 0U
                 && board.uses[0] == CP_DSN_NET_PAD), "a via over the edge that stays");
    check((bool)(make(OUTLINE PAIR VIA("9 31", "(locked yes)"))
                 && board.uses[0] == CP_DSN_NET_PAD), "a locked via over the edge");
    check((bool)(make_with(OUTLINE PAIR SEGMENT(3, 10, -1, 10, ""), &keep)
                 && areas_at(0U, 1, 10) == 1U && board.uses[0] == CP_DSN_NET_PAD),
          "a track over the left edge");
    check((bool)(make_with(OUTLINE PAIR SEGMENT(10, -1, 10, 3, ""), &keep)
                 && areas_at(0U, 10, 1) == 1U && board.uses[0] == CP_DSN_NET_PAD),
          "a track over the top edge");
    check((bool)(make_with(OUTLINE PAIR SEGMENT(0, 0, 40, 0, ""), &keep)
                 && board.job.wire_count == 1U && board.uses[0] == CP_DSN_NET_ROUTED),
          "a track on the edge");
}

static void test_requests(void)
{
    static const bool reserved[] = {true, false};
    CpDsnBoardRequest request = {reserved, {{0U, 0U}}, false};
    static const char body[] = OUTLINE PAIR PART("5 20", "(pad \"1\" smd rect (at 0 0)"
        " (size 1 1) (layers \"F.Cu\") (net \"B\"))") SEGMENT(5, 5, 9, 5, "");
    check((bool)(make_with(body, &request) && board.uses[0] == CP_DSN_NET_RESERVED
                 && board.uses[1] == CP_DSN_NET_ROUTED && board.routed_nets == 1U
                 && board.job.wires[0].locked), "a reserved net");
    /* In2.Cu is a power layer. */
    check(board.job.routed_layers.bits[0] == 11U, "the layers for tracks");
    request.routed_layers.bits[0] = 20U;
    check((bool)(make_with(body, &request) && board.job.routed_layers.bits[0] == 4U),
          "the layers of the request");
    request.routed_layers.bits[0] = 16U;
    check((bool)(!make_with(body, &request) && cp_text_is(error.reason, "invalid_route_layers")),
          "a request without a copper layer");
    check((bool)(make(body) && board.job.origin.x == MM(20) && board.job.hole_clearance == MM(0.25)
                 && board.job.hole_to_hole == MM(0.25)
                 && board.job.classes[board.job.default_class].clearance == MM(0.2)),
          "the values of the job");
}

/* Every size of the memory gives the complete job or an error. */
static void test_memory(void)
{
    static const char body[] = OUTLINE PAIR SEGMENT(5, 5, 9, 5, "") VIA("9 9", "")
        COPPER_TEXT("ABC", "20 10", "");
    const CpDsnBoardRequest request = {NULL, {{0U, 0U}}, false};
    check(make(body), "a job");
    size_t needed = board.memory_used;
    for (size_t size = 0U; size <= needed; ++size) {
        const CpDsnMemory space = {memory.bytes, size};
        bool ok = cp_dsn_board_job(&board_index, &rules, &request, &space, &board, &error);
        if (ok != (size == needed)
            || (!ok && !cp_text_is(error.reason, "limit_exceeded"))) {
            check(false, "the size of the memory");
            return;
        }
    }
}

/* The numbers of the nets and their classes from the project. */
static void test_classes(void)
{
    static const char project[] = "{\"board\":{\"design_settings\":{\"rules\":"
        "{\"min_clearance\":0.15,\"min_copper_edge_clearance\":0.3,\"min_hole_clearance\":0.2}}},"
        "\"net_settings\":{\"meta\":{\"version\":4},\"classes\":["
        "{\"name\":\"Default\",\"clearance\":0.2,\"track_width\":0.25,\"via_diameter\":0.7,"
        "\"via_drill\":0.3,\"priority\":2147483647},"
        "{\"name\":\"Wide\",\"clearance\":0.4,\"track_width\":1,\"via_diameter\":1,"
        "\"via_drill\":0.5,\"priority\":0}],"
        "\"netclass_patterns\":[{\"netclass\":\"Wide\",\"pattern\":\"B*\"}]}}";
    static const char body[] = OUTLINE PAIR PART("5 20", "(pad \"1\" smd rect (at 0 0)"
        " (size 1 1) (layers \"F.Cu\") (net \"B1\"))") PART("9 20", "(pad \"1\" smd rect"
        " (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"B2\"))");
    check(cp_dsn_rules_read(&rules, project, sizeof project - 1U, &error), "a project");
    check(make(body), "a board with a project");
    const CpDsnJob *job = &board.job;
    const CpDsnClass *wide = &job->classes[job->nets[1].net_class];
    check((bool)(job->class_count == 3U && job->nets[1].net_class == job->nets[2].net_class
                 && wide->width == MM(1) && wide->clearance == MM(0.4) && wide->routed
                 && job->via_types[wide->via].size == MM(1)
                 && job->classes[job->nets[0].net_class].width == MM(0.25)
                 && job->edge_clearance == MM(0.3) && job->hole_clearance == MM(0.2)),
          "the net classes");
    check(cp_dsn_rules_read(&rules, "", 0U, &error), "a new project");
}

/* The writer gives an own clearance to a pad and to an area. */
static void test_file(void)
{
    static char out[TEXT_CAP];
    static uint32_t links[ITEMS];
    CpDsnWork work = {links, ITEMS};
    CpText file;
    check(make(OUTLINE PAIR PAD("smd rect (at 0 0) (size 1 1) (clearance 0.5)"
                                " (layers \"F.Cu\") (net \"A\")")
               PART("30 20", "(pad \"\" np_thru_hole circle (at 0 0) (size 3 3) (drill 3)"
                    " (layers \"*.Cu\") (clearance 1.75))")), "a board with clearances");
    cp_text_init(&file, out, sizeof out);
    check(cp_dsn_write(&board.job, &work, &file, &error), "the design file");
    check((bool)(strstr(out, "(clearance 1750 (type default_c17500))") != NULL
                 && strstr(out, "(clearance 500 (type default_c5000))") != NULL
                 && strstr(out, "(place c1 0 0 front 0 (pin 2 (clearance_class c5000))))") != NULL
                 && strstr(out, "(keepout a0 (circle l0 3000 10000 -5000)"
                                " (clearance_class c17500))") != NULL), "the clearance classes");
}

int main(void)
{
    check(cp_dsn_rules_read(&rules, "", 0U, &error), "the values of a new project");
    test_outlines();
    test_clearances();
    test_holes();
    test_positions();
    test_edges();
    test_bad_edges();
    test_zones();
    test_drawings();
    test_texts();
    test_tracks();
    test_far_tracks();
    test_requests();
    test_memory();
    test_classes();
    test_file();
    (void)printf("%s: %d failures\n", failures == 0 ? "PASS" : "FAIL", failures);
    return failures == 0 ? 0 : 1;
}
