#include "../src/dsn_board.h"
#include "../src/dsn_build.h"
#include "../src/dsn_write.h"
#include "../src/ses_check.h"
#include "../src/ses_geom.h"
#include "../src/board_workspace.h"
#include "../src/text.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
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
    TEXT_CAP = 98304,
    MEMORY_BYTES = 8388608,
    INDEX_BYTES = 4194304,
    ITEMS = 16384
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
static CpSesItem board_items[ITEMS];
static uint32_t board_order[ITEMS];
static uint32_t board_open[ITEMS];
static const CpSesWork board_work = {board_items, board_order, ITEMS, board_open, ITEMS, 0U};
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

/* Four copper layers. In2.Cu is a power layer. */
static const char FOUR_LAYERS[] = "(0 \"F.Cu\" signal) (4 \"In1.Cu\" signal)"
    " (6 \"In2.Cu\" power) (2 \"B.Cu\" signal)";
static const char *copper_layers = FOUR_LAYERS;

static bool open_board(const char *body)
{
    static const char header[] = "(kicad_pcb (version 20260206) (generator \"pcbnew\")"
        " (generator_version \"10.0\") (general (thickness 1.6)) (paper \"A4\") (layers ";
    size_t len = 0U;
    append(&len, header);
    append(&len, copper_layers);
    append(&len, " (1 \"F.Mask\" user) (3 \"B.Mask\" user) (5 \"F.SilkS\" user)"
                 " (25 \"Edge.Cuts\" user))\n");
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

/* The number of areas for tracks and copper, or of areas only for vias. */
static uint32_t count_areas(bool tracks)
{
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < board.job.keepout_count; ++i) {
        count += board.job.keepouts[i].tracks == tracks ? 1U : 0U;
    }
    return count;
}

/* The width of the area for the hole at this place, or 0. Such an area is a disc without
 * vias on all layers. Two of them at one place are an error. */
static int32_t hole_area(double x, double y) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpDsnJob *job = &board.job;
    int32_t width = 0;
    for (uint32_t i = 0U; i < job->keepout_count; ++i) {
        const CpDsnKeepout *area = &job->keepouts[i];
        const CpBoardPoint at = job->points[area->shape.first_point];
        if (!area->tracks && area->vias && area->shape.point_count == 1U && at.x == MM(x)
            && at.y == MM(y)) {
            check((bool)(width == 0 && area->clearance == 0 && !area->shape.filled
                         && area->layers.bits[0] == ((uint64_t)1U << job->layer_count) - 1U),
                  "the area for a hole");
            width = area->shape.width;
        }
    }
    return width;
}

/* The number of areas for tracks at this point on this layer. */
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
        count += area->tracks && cp_dsn_layer_has(&area->layers, layer)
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
        /* The clearance of the hole is larger than that of an edge. */
        {PAD("np_thru_hole oval (at 0 0) (size 3 1) (drill oval 3 1) (layers \"*.Cu\")"
             " (clearance 0.8)"), -1, MM(0.8)},
        /* An oval hole with equal sizes is not an edge of the board. A slot is one. */
        {PAD("np_thru_hole oval (at 0 0) (size 3 3) (drill oval 3 3) (layers \"*.Cu\")"), -1,
         MM(0.25)},
        {PAD("np_thru_hole oval (at 0 0) (size 3 1) (drill oval 3 1) (layers \"*.Cu\")"), -1,
         MM(0.5)},
        /* The same with a ring of 0.2 mm. */
        {PAD("np_thru_hole oval (at 0 0) (size 2.4 1.4) (drill oval 2 1) (layers \"*.Cu\")"),
         MM(0.3), -1},
        {PAD("thru_hole oval (at 0 0) (size 2.4 1.4) (drill oval 2 1) (layers \"*.Cu\")"), 0, -1},
        /* The hole is 0.4 mm outside the copper, and it needs the clearance of the pad. */
        {PAD("thru_hole rect (at 0 0) (size 1.6 1.2) (drill 1 (offset 0.5 0)) (clearance 0.8)"
             " (layers \"*.Cu\")"), MM(1.2), -1},
        {PART("20 10", "(clearance 0.8) (pad \"1\" thru_hole rect (at 0 0) (size 1.6 1.2)"
              " (drill 1 (offset 0.5 0)) (layers \"*.Cu\"))"), MM(1.2), -1},
        /* The hole needs 0.25 mm. The ring is 0.05 mm and 0.02 mm, and then the hole
         * is 0.1 mm outside the copper. */
        {PAD("thru_hole circle (at 0 0) (size 1 1) (drill 0.9) (layers \"*.Cu\")"), 0, -1},
        {PAD("thru_hole circle (at 0 0) (size 1 1) (drill 0.96) (layers \"*.Cu\")"), MM(0.23),
         -1},
        {PAD("thru_hole circle (at 0 0) (size 1 1) (drill 1.2) (layers \"*.Cu\")"), MM(0.35),
         -1},
        {PAD("thru_hole rect (at 0 0) (size 2 1) (drill 0.6 (offset 0.18 0))"
             " (layers \"*.Cu\")"), MM(0.23), -1},
        {PAD("thru_hole oval (at 0 0) (size 3 1) (drill oval 2.98 0.98) (layers \"*.Cu\")"),
         MM(0.24), -1},
        {PAD("thru_hole oval (at 0 0) (size 3 1) (drill oval 2.8 1.06) (layers \"*.Cu\")"),
         MM(0.28), -1},
        {PAD("thru_hole oval (at 0 0 90) (size 1 3) (drill oval 1.06 2.8) (layers \"*.Cu\")"),
         MM(0.28), -1},
        /* The hole is 0.4 mm to the side of a disc with a radius of 1 mm. */
        {PAD("thru_hole circle (at 0 0) (size 2 2) (drill 1.4 (offset 0.3 0.4))"
             " (layers \"*.Cu\")"), MM(0.45), -1},
        /* The narrow end of the pad is 1 mm, and the cut corners are 0.7071 mm from
         * the middle. */
        {PAD("thru_hole trapezoid (at 0 0) (size 2 2) (rect_delta 1 0) (drill 0.9)"
             " (layers \"*.Cu\")"), 0, -1},
        {PAD("thru_hole trapezoid (at 0 0) (size 2 2) (rect_delta 0 -1) (drill 0.98)"
             " (layers \"*.Cu\")"), MM(0.24), -1},
        {PAD("thru_hole roundrect (at 0 0) (size 2 2) (roundrect_rratio 0) (drill 1.4)"
             " (chamfer_ratio 0.5) (chamfer top_left) (layers \"*.Cu\")"), 242893, -1},
        {PAD("thru_hole roundrect (at 0 0) (size 2 2) (roundrect_rratio 0) (drill 1.4)"
             " (layers \"*.Cu\")"), 0, -1},
        /* A circle has the size of the first number. */
        {PAD("thru_hole circle (at 0 0) (size 0.8 2.6) (drill oval 0.5 2.2)"
             " (layers \"*.Cu\")"), MM(0.95), -1},
        {PAD("thru_hole custom (at 0 0) (size 0.8 2.6) (drill oval 0.5 2.2)"
             " (layers \"*.Cu\") (options (anchor circle)) (primitives)"), MM(0.95), -1},
        {PAD("thru_hole custom (at 0 0) (size 0.8 2.6) (drill oval 0.5 2.2)"
             " (layers \"*.Cu\") (options (anchor rect)) (primitives)"), 0, -1},
        /* A clearance with other white space, or with more than one value. */
        {PAD("smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (clearance  0.9)"), MM(0.9), -1},
        {PAD("smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (clearance\n0.9\t)"), MM(0.9), -1},
        {PAD("smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") ( clearance 0.9)"), MM(0.9), -1},
        {PAD("smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (clearance 0.1)"
             " (clearance 0.9)"), MM(0.9), -1},
        {PAD("smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (clearance 0.9)"
             " (clearance 0.4)"), MM(0.4), -1},
        {PART("20 10", "( clearance\t0.1) (clearance\n 0.9) (pad \"1\" smd rect (at 0 0)"
              " (size 1 1) (layers \"F.Cu\"))"), MM(0.9), -1}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        char body[TEXT_CAP / 8];
        (void)snprintf(body, sizeof body, "%s%s", OUTLINE, cases[i].part);
        check(make(body), cases[i].part);
        check(board.job.pad_count == (cases[i].pad >= 0 ? 1U : 0U), cases[i].part);
        check((bool)(cases[i].pad < 0 || board.job.pads[0].clearance == cases[i].pad),
              cases[i].part);
        check(count_areas(true) == (cases[i].area >= 0 ? 1U : 0U), cases[i].part);
        check((bool)(cases[i].area < 0
                     || (board.job.keepouts[0].clearance == cases[i].area
                         && board.job.keepouts[0].layers.bits[0] == 15U
                         && board.job.keepouts[0].tracks && board.job.keepouts[0].vias)),
              cases[i].part);
        /* A round hole has one area without vias. A slot has none, as in KiCad. */
        const bool round = (bool)(strstr(cases[i].part, "(drill ") != NULL
                                  && (strstr(cases[i].part, "(drill oval") == NULL
                                      || strstr(cases[i].part, "(drill oval 3 3)") != NULL));
        check((bool)(count_areas(false) == (round ? 1U : 0U)
                     && (hole_area(20, 10) > 0) == round), cases[i].part);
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
                 && count_areas(true) == 0U && hole_area(20, 10) > 0), "the layers of the pad");
    /* Copper that KiCad can remove connects only at the hole. */
    check((bool)(board.job.pads[0].hole.width == MM(1) && board.job.pads[0].hole.point_count == 1U
                 && board.job.copper[1].hole_only), "the hole of the pad");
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

/* A pad or via can have a different size on each layer. */
static void test_padstacks(void)
{
    /* The outline of a round corner is outside the corner, at most 0.01 mm. */
    check(make(OUTLINE PAD("smd roundrect (at 0 0) (size 2 2) (roundrect_rratio 0.25)"
                           " (layers \"F.Cu\") (net \"A\")")), "a pad with round corners");
    for (int i = 0; i <= 90; ++i) {
        double angle = (double)i * 0.01745329;
        check((bool)(pad_has(0U, 0U, 20.5 + 0.4999 * cos(angle), 10.5 + 0.4999 * sin(angle))
                     && !pad_has(0U, 0U, 20.5 + 0.511 * cos(angle), 10.5 + 0.511 * sin(angle))),
              "the round corner");
    }
    check(make(OUTLINE PAIR PAD("thru_hole circle (at 0 0) (size 2 2) (drill 1)"
                                " (layers \"*.Cu\") (padstack (mode front_inner_back)"
                                " (layer \"Inner\" (shape circle) (size 1.05 1.05))"
                                " (layer \"B.Cu\" (shape rect) (size 1.8 1.8))) (net \"A\")")),
          "a pad with three sizes");
    check((bool)(board.job.pad_count == 3U && board.job.pads[2].copper_count == 3U
                 && pad_has(2U, 0U, 20.99, 10) && !pad_has(2U, 0U, 20.8, 10.8)
                 && pad_has(2U, 1U, 20.52, 10) && !pad_has(2U, 1U, 20.53, 10)
                 && !pad_has(2U, 2U, 20.53, 10) && pad_has(2U, 3U, 20.8, 10.8)
                 && !pad_has(2U, 3U, 20.91, 10)), "the copper on each layer");
    /* The ring is 0.025 mm on the inner layers. */
    check(board.job.pads[2].clearance == MM(0.225), "the clearance of the inner layers");
    check(make(OUTLINE PAIR "(via (at 9 9) (size 0.8) (drill 0.4) (layers \"F.Cu\" \"B.Cu\")"
               " (padstack (mode front_inner_back) (layer \"Inner\" (size 1.1))"
               " (layer \"B.Cu\" (size 0.9))) (net \"A\"))"
               "(via (at 12 9) (size 0.8) (drill 0.4) (layers \"F.Cu\" \"B.Cu\") (net \"A\"))"),
          "a via with three sizes");
    check((bool)(board.job.via_count == 1U && board.job.pad_count == 3U && board.kept_vias[0]
                 && !board.kept_vias[1] && pad_has(2U, 0U, 9.39, 9) && !pad_has(2U, 0U, 9.41, 9)
                 && pad_has(2U, 1U, 9.54, 9) && !pad_has(2U, 1U, 9.56, 9)
                 && pad_has(2U, 3U, 9.44, 9) && !pad_has(2U, 3U, 9.46, 9)),
          "each size of the via");
    /* A slot at 30 degrees: the ends are up on the right and down on the left. */
    check(make(OUTLINE PART("20 10 30", "(pad \"\" np_thru_hole oval (at 0 0 30) (size 3 1)"
                            " (drill oval 3 1) (layers \"*.Cu\"))")), "a turned slot");
    check((bool)(areas_at(0U, 21.12, 9.35) == 1U && areas_at(0U, 18.88, 10.65) == 1U
                 && areas_at(0U, 21.12, 10.65) == 0U && areas_at(0U, 18.88, 9.35) == 0U),
          "the direction of the slot");
    /* The copper of this pad is not at the position of the pad. */
    check((bool)(make(OUTLINE PAD("smd rect (at 0 0) (size 1 1) (drill (offset 2 1))"
                                  " (layers \"F.Cu\") (net \"A\")"))
                 && pad_has(0U, 0U, 22.49, 11.49) && !pad_has(0U, 0U, 20, 10)
                 && board.job.pads[0].position.x == MM(22)
                 && board.job.pads[0].position.y == MM(11)), "a pad with an offset");
    check((bool)(make(OUTLINE PAD("thru_hole rect (at 0 0) (size 1 2) (drill 0.6 (offset 0 0.18))"
                                  " (layers \"*.Cu\")")) && board.job.pads[0].clearance == MM(0.23)),
          "an offset along the pad");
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
                 && board.job.keepouts[0].tracks && board.job.keepouts[0].vias
                 && areas_at(0U, 20, 10.4) == 1U), "the pad is an area");
    check((bool)(make(OUTLINE PAD("smd rect (at 0 0) (size 0.0002 1) (layers \"F.Cu\")")
                      PART("30 10", "(pad \"1\" smd rect (at 0 0) (size 0.0002 1)"
                           " (layers \"F.Cu\")) (pad \"2\" smd rect (at 3 0) (size 1 1)"
                           " (layers \"F.Cu\"))"))
                 && board.job.pad_count == 1U && board.job.keepout_count == 2U),
          "two pads that are areas");
}

/* ---- Arcs -------------------------------------------------------------- */

typedef struct {
    double start[2];
    double mid[2];
    double end[2];
    double center[2];
    double radius;
} Arc;

/* The largest distance of the ends of the tracks from the circle, and the
 * smallest one from the middle point. */
static void measure_arc(const Arc *arc, double *from_circle, double *from_mid)
{
    *from_circle = 0.0;
    *from_mid = 1.0e9;
    for (uint32_t i = 0U; i < 2U * board.job.wire_count; ++i) {
        CpBoardPoint at = board.job.wires[i / 2U].ends[i % 2U];
        double x = (double)at.x / 1.0e6 - arc->center[0];
        double y = (double)at.y / 1.0e6 - arc->center[1];
        double away = fabs(sqrt(x * x + y * y) - arc->radius);
        *from_circle = away > *from_circle ? away : *from_circle;
        x = (double)at.x / 1.0e6 - arc->mid[0];
        y = (double)at.y / 1.0e6 - arc->mid[1];
        away = sqrt(x * x + y * y);
        *from_mid = away < *from_mid ? away : *from_mid;
    }
}

/* Each arc goes over its middle point: in both directions, over each side of the
 * circle, and for more than a half circle. */
static void test_arcs(void)
{
    static const Arc arcs[] = {
        {{23, 11}, {25, 15}, {23, 19}, {20, 15}, 5}, {{23, 19}, {25, 15}, {23, 11}, {20, 15}, 5},
        {{17, 11}, {15, 15}, {17, 19}, {20, 15}, 5}, {{17, 19}, {15, 15}, {17, 11}, {20, 15}, 5},
        {{16, 18}, {20, 20}, {24, 18}, {20, 15}, 5}, {{24, 12}, {20, 10}, {16, 12}, {20, 15}, 5},
        {{23, 11}, {15, 15}, {23, 19}, {20, 15}, 5}, {{23, 19}, {15, 15}, {23, 11}, {20, 15}, 5},
        {{17, 11}, {25, 15}, {17, 19}, {20, 15}, 5}, {{17, 19}, {25, 15}, {17, 11}, {20, 15}, 5}
    };
    for (size_t i = 0U; i < sizeof arcs / sizeof arcs[0]; ++i) {
        const Arc *arc = &arcs[i];
        char body[TEXT_CAP / 8];
        double from_circle = 0.0;
        double from_mid = 0.0;
        (void)snprintf(body, sizeof body, "%s(arc (start %.0f %.0f) (mid %.0f %.0f) (end %.0f %.0f)"
                       " (width 0.3) (layer \"F.Cu\") (net \"A\"))", OUTLINE, arc->start[0],
                       arc->start[1], arc->mid[0], arc->mid[1], arc->end[0], arc->end[1]);
        check(make(body), body);
        measure_arc(arc, &from_circle, &from_mid);
        check((bool)(board.job.wire_count > 20U && from_circle < 2.0e-6 && from_mid < 0.2), body);
        for (uint32_t k = 1U; k < board.job.wire_count; ++k) {
            CpBoardPoint left = board.job.wires[k - 1U].ends[1];
            CpBoardPoint right = board.job.wires[k].ends[0];
            check((bool)(left.x == right.x && left.y == right.y), "the parts of an arc");
        }
    }
    check((bool)(make(OUTLINE "(arc (start 10 10) (mid 15 10) (end 20 10) (width 0.3)"
                      " (layer \"F.Cu\") (net \"A\"))") && board.job.wire_count == 2U
                 && board.job.wires[0].ends[1].x == MM(15)), "an arc that is a line");
}

/* ---- The outline of the board ------------------------------------------ */

/* The area of an outline in square millimetres. */
static double outline_area(const CpBoardPoint *points, uint32_t count)
{
    double sum = 0.0;
    for (uint32_t i = 0U; i < count; ++i) {
        CpBoardPoint a = points[i];
        CpBoardPoint b = points[(i + 1U) % count];
        sum += (double)a.x / 1.0e6 * ((double)b.y / 1.0e6)
            - (double)b.x / 1.0e6 * ((double)a.y / 1.0e6);
    }
    return fabs(sum) / 2.0;
}

static void expect_area(double area, const char *label)
{
    const CpDsnContour *one = &board.job.contours[0];
    double found = board.job.contour_count > 0U
        ? outline_area(&board.job.points[one->first_point], one->point_count) : 0.0;
    if (fabs(found - area) > 0.04) {
        (void)printf("FAIL %s: the area is %.4f\n", label, found);
        ++failures;
    }
}

static void test_edges(void)
{
    /* Lines in any order and direction, with small spaces between the ends. */
    check(make(EDGE_LINE(0, 0, 40, 0) EDGE_LINE(0, 30, 0, 0) EDGE_LINE(40, 30, 40.007, 0.007)
               EDGE_LINE(40, 30, 0, 30)), "an outline with four lines");
    check((bool)(board.job.contour_count == 1U && !board.job.contours[0].hole
                 && board.job.contours[0].point_count >= 4U
                 && board.job.origin.x == MM(20) && board.job.origin.y == MM(15)
                 && board.job.edge_clearance == MM(0.5)), "the values of the outline");
    expect_area(1200.0, "the board with four lines");
    check(make(EDGE_LINE(0, 0, 40, 0) EDGE_LINE(40, 0, 40, 30) EDGE_LINE(40, 30, 0, 30)
               EDGE_LINE(0, 30, 0, 0.0099)), "a small space at the last line");
    check(make(EDGE_LINE(0, 0, 40, 0) EDGE_LINE(40, 0, 40, 30) EDGE_LINE(40, 30, 0, 30)
               "(gr_line (start 0 0) (end 0 30) (layer \"F.SilkS\"))" EDGE_LINE(0, 0, 0, 30)),
          "a line on a different layer");
    expect_area(1200.0, "the lines of the other layer");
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
    expect_area(1200.0 - 21.46, "the board with an arc");
    /* The same arc in the other direction, and two arcs one after the other. */
    check(make(EDGE_LINE(0, 0, 30, 0) EDGE_ARC(40, 10, 37.07106, 2.92893, 30, 0)
               EDGE_ARC(30, 30, 37.07106, 27.07107, 40, 20) EDGE_LINE(40, 10, 40, 20)
               EDGE_LINE(0, 0, 0, 30) EDGE_LINE(0, 30, 30, 30)), "arcs in the other direction");
    expect_area(1200.0 - 42.92, "the board with two arcs");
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
    expect_area(314.16, "the round board");
    check(make("(gr_circle (center 20 15) (end 28 21) (stroke (width 0.1) (type solid))"
               " (fill no) (layer \"Edge.Cuts\"))"), "a circle with a point at an angle");
    expect_area(314.16, "the circle with a point at an angle");
    check(make("(gr_rect (start 0 0) (end 40 30) (radius 5) (stroke (width 0.1)"
               " (type solid)) (fill no) (layer \"Edge.Cuts\"))"), "a board with round corners");
    check(board.job.contours[0].point_count > 100U, "the round corners");
    expect_area(1200.0 - 21.46, "the board with round corners");
    check(make("(gr_curve (pts (xy 0 0) (xy 0 -9) (xy 40 -9) (xy 40 0)) (stroke (width 0.1)"
               " (type solid)) (layer \"Edge.Cuts\"))"
               EDGE_LINE(40, 0, 40, 30) EDGE_LINE(40, 30, 0, 30) EDGE_LINE(0, 0, 0, 30)),
          "a board with a curve");
    expect_area(1416.0, "the board with a curve");
    check(make("(gr_curve (pts (xy 40 0) (xy 40 -18) (xy 0 -9) (xy 0 0)) (stroke (width 0.1)"
               " (type solid)) (layer \"Edge.Cuts\"))"
               EDGE_LINE(0, 0, 0, 30) EDGE_LINE(0, 30, 40, 30) EDGE_LINE(40, 0, 40, 30)),
          "a curve in the other direction");
    expect_area(1524.0, "the board with the second curve");
    check(make(EDGE_LINE(0, 0, 0, 30) "(gr_curve (pts (xy 40 0) (xy 40 -18) (xy 0 -9) (xy 0 0))"
               " (stroke (width 0.1) (type solid)) (layer \"Edge.Cuts\"))"
               EDGE_LINE(0, 30, 40, 30) EDGE_LINE(40, 0, 40, 30)), "a curve at the end");
    expect_area(1524.0, "the board with the curve at the end");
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
        "(gr_rect (start 0 0) (end 40 30) (radius 15.1) (stroke (width 0.1) (type solid))"
            " (fill no) (layer \"Edge.Cuts\"))",
        OUTLINE EDGE_CIRCLE(50, 10, 52),
        OUTLINE EDGE_CIRCLE(39, 10, 42),
        EDGE_CIRCLE(600, 10, 1200),
        "(gr_rect (start 0 0) (end 40 1200) (stroke (width 0.1) (type solid)) (fill no)"
            " (layer \"Edge.Cuts\"))",
        "(gr_rect (start 0 -1200) (end 40 0) (stroke (width 0.1) (type solid)) (fill no)"
            " (layer \"Edge.Cuts\"))"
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
/* A rule area on In1.Cu. */
#define AREA_FOR(tracks, vias, pads) "(zone (layers \"In1.Cu\") (hatch edge 0.5)" \
    " (connect_pads (clearance 0)) (min_thickness 0.25) (keepout (tracks " tracks \
    ") (vias " vias ") (pads " pads ") (copperpour allowed) (footprints allowed))" \
    " (fill (thermal_gap 0.5) (thermal_bridge_width 0.5))" \
    " (polygon (pts (xy 18 5) (xy 22 5) (xy 22 15) (xy 18 15))))"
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
    check((bool)(make(OUTLINE ZONE("", "\"F.Cu\"", SQUARE)) && board.job.plane_count == 1U
                 && board.job.planes[0].use == CP_DSN_PLANE_APART
                 && board.job.planes[0].net == CP_BOARD_NONE
                 && board.left_out_zones == 0U), "a zone without a net");
    check((bool)(make(OUTLINE ZONE("(net \"A\") (attr (teardrop (type padvia)))", "\"F.Cu\"", SQUARE))
                 && board.job.plane_count == 1U && board.left_out_zones == 0U
                 && board.job.planes[0].use == CP_DSN_PLANE_PARTLY), "a teardrop");
    check(make(OUTLINE ZONE("(net \"A\")", "\"F.Cu\"", SQUARE
                            "(polygon (pts (xy 12 12) (xy 14 12) (xy 14 14)))")),
          "a zone with a hole");
    check((bool)(board.job.plane_count == 1U && board.left_out_zones == 1U
                 && board.job.planes[0].use == CP_DSN_PLANE_PARTLY),
          "the router does not use the zone");
    check((bool)(make(OUTLINE ZONE("(net \"A\")", "\"F.Cu\"",
                                   "(polygon (pts (xy 10 10) (xy 20 10)))"))
                 && board.job.plane_count == 0U && board.left_out_zones == 1U),
          "a zone with two corners");
    check(make(OUTLINE ZONE("(net \"A\")", "\"F.Cu\"", "(polygon (pts (xy 10 10)"
                            " (arc (start 20 10) (mid 25 15) (end 20 20)) (xy 10 20)))")),
          "a zone with an arc");
    check(board.job.planes[0].point_count > 50U, "the arc of the zone");
    check(make(OUTLINE ZONE("(net \"A\")", "\"F.Cu\"", "(polygon (pts"
                            " (arc (start 20 10) (mid 25 15) (end 20 20))"
                            " (arc (start 10 20) (mid 5 15) (end 10 10))))")),
          "a zone with two arcs");
    const CpDsnPlane *plane = &board.job.planes[0];
    check(fabs(outline_area(&board.job.points[plane->first_point], plane->point_count) - 178.54)
          < 0.02, "the zone with two arcs");
    uint32_t sides = 0U;
    for (uint32_t i = 0U; i < plane->point_count; ++i) {
        const CpBoardPoint *points = &board.job.points[plane->first_point];
        CpBoardPoint next = points[(i + 1U) % plane->point_count];
        sides += abs(next.x - points[i].x) > MM(1) ? 1U : 0U;
    }
    check(sides == 2U, "the straight sides of the zone");
}

/* The sixth review: what KiCad needs to know if the copper of a pad comes back. */
static void test_ring_values(void)
{
    static const struct {
        const char *body;
        uint64_t span;
        uint64_t rings;
        bool removes;
        bool via;
        const char *label;
    } cases[] = {
        {PAD("thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers \"*.Cu\") (net \"A\")"),
         15U, 0U, false, false, "a pad that keeps its copper"},
        {PAD("thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers \"*.Cu\") (net \"A\")"
             " (remove_unused_layers yes) (keep_end_layers yes)"),
         15U, 6U, true, false, "a pad that keeps its ends"},
        {PAD("thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers \"*.Cu\") (net \"A\")"
             " (remove_unused_layers yes) (zone_layer_connections \"In1.Cu\")"),
         15U, 15U, true, false, "the last filling of a zone is not permanent"},
        {PAD("smd circle (at 0 0) (size 2 2) (layers \"B.Cu\") (net \"A\")"), 8U, 0U, false, false,
         "a pad on the last layer"},
        {PAD("np_thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers \"*.Cu\")"
             " (remove_unused_layers yes) (keep_end_layers no)"), 15U, 0U, true, false,
         "such a rule without plating"},
        {PAD("smd circle (at 0 0) (size 2 2) (layers \"F.Cu\") (net \"A\")"
             " (remove_unused_layers yes) (keep_end_layers no)"), 1U, 0U, true, false,
         "such a rule without a hole"},
        {PAD("np_thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers \"*.Cu\") (net \"A\")"),
         15U, 0U, false, false, "a pad without plating"},
        {"(via (at 20 10) (size 0.8) (drill 0.4) (layers \"F.Cu\" \"B.Cu\") (net \"A\")"
         " (remove_unused_layers yes) (keep_end_layers yes))", 15U, 6U, true, true, "a via"},
        {"(via blind (at 20 10) (size 0.8) (drill 0.4) (layers \"F.Cu\" \"In2.Cu\") (net \"A\")"
         " (remove_unused_layers yes) (keep_end_layers yes))", 7U, 2U, true, true, "a blind via"}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        char body[TEXT_CAP / 8];
        const int len = snprintf(body, sizeof body, "%s%s", OUTLINE, cases[i].body);
        const bool made = (bool)(len > 0 && (size_t)len < sizeof body && make(body)
                                 && board.job.pad_count == 1U);
        const CpDsnPad none = {0};
        const CpDsnPad pad = made ? board.job.pads[0] : none;
        uint64_t rings = 0U;
        for (uint32_t k = 0U; k < pad.copper_count; ++k) {
            const CpDsnCopper *copper = &board.job.copper[pad.first_copper + k];
            rings |= copper->hole_only ? copper->layers.bits[0] : 0U;
        }
        const bool plated = (bool)(strstr(cases[i].body, "(pad \"1\" thru_hole") != NULL || pad.via);
        const bool smd = (bool)(strstr(cases[i].body, " smd ") != NULL);
        check((bool)(made && pad.plated == plated && !pad.vague), "the plating of the pad");
        check((bool)(made && (pad.hole.point_count > 0U) == !smd), "the hole of the pad");
        check((bool)(made && pad.span.bits[0] == cases[i].span && pad.removes == cases[i].removes
                     && pad.via == cases[i].via && rings == cases[i].rings
                     && pad.drill.point_count == 0U), cases[i].label);
    }
    /* A disc around the hole of the back drill and the copper. */
    check((bool)(make(OUTLINE PAD("thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers \"*.Cu\")"
                                  " (net \"A\") (backdrill (size 1.3) (layers \"B.Cu\" \"In1.Cu\"))"))
                 && board.job.pads[0].plated && board.job.pads[0].vague
                 && board.job.pads[0].drill.point_count == 1U
                 && board.job.pads[0].drill.width >= MM(2)
                 && board.job.pads[0].drill.width <= MM(2.829)), "a back drill");
    check((bool)(make(OUTLINE PAD("thru_hole circle (at 0 0) (size 1.4 1.4) (drill 1)"
                                  " (layers \"*.Cu\") (net \"A\")"
                                  " (backdrill (size 3) (layers \"B.Cu\" \"In1.Cu\"))"))
                 && board.job.pads[0].drill.width == MM(3)), "a large back drill");
    /* The round holes for the distance to new vias. */
    check((bool)(make(OUTLINE PAD("thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers \"*.Cu\")"
                                  " (net \"A\")"))
                 && board.job.keepout_count == 1U && board.job.keepouts[0].drill == MM(1)
                 && board.job.points[board.job.keepouts[0].shape.first_point].x == MM(20)),
          "the hole of a pad");
    check(make(OUTLINE RULE_AREA("\"F.Cu\"", "not_allowed", "not_allowed")), "a rule area");
    check(board.job.keepouts[0].drill == 0, "an area without a hole");
    /* An arc is a row of lines. */
    check((bool)(make(OUTLINE "(arc (start 10 10) (mid 12 12) (end 14 10) (width 0.2) (layer \"F.Cu\")"
                      " (net \"A\"))") && board.job.wire_count > 1U && board.job.wires[0].arc
                 && board.job.wires[board.job.wire_count - 1U].arc), "an arc");
    check((bool)(make(OUTLINE "(segment (start 10 10) (end 14 10) (width 0.2) (layer \"F.Cu\")"
                      " (net \"A\"))") && board.job.wire_count == 1U && !board.job.wires[0].arc),
          "a straight track");
    /* The clearance of a zone, and a zone that does not connect its pads. */
    check((bool)(make(OUTLINE "(zone (net \"A\") (layers \"F.Cu\") (hatch edge 0.5)"
                      " (connect_pads no (clearance 0.7)) (min_thickness 0.25) (fill yes)" SQUARE ")")
                 && board.job.plane_count == 1U && board.job.planes[0].clearance == MM(0.7)
                 && board.job.planes[0].use == CP_DSN_PLANE_PARTLY && board.left_out_zones == 1U),
          "a zone that connects no pads");
}

/* Each point of this circle is in an area. */
static void expect_circle(double x, double y, double radius, const char *label) // NOLINT(bugprone-easily-swappable-parameters)
{
    for (int i = 0; i < 1000; ++i) {
        double angle = (double)i * 0.0062831853;
        if (areas_at(0U, x + radius * cos(angle), y + radius * sin(angle)) == 0U) {
            check(false, label);
            return;
        }
    }
}

static void test_drawings(void)
{
    check(make(OUTLINE PAIR "(gr_line (start 10 10) (end 20 10) (stroke (width 0.4)"
               " (type solid)) (layer \"F.Cu\") (net \"A\"))"), "a line of copper");
    check((bool)(board.uses[0] == CP_DSN_NET_DRAWN && areas_at(0U, 15, 10.199) == 1U
                 && areas_at(0U, 15, 10.201) == 0U && areas_at(3U, 15, 10) == 0U
                 && !board.job.classes[board.job.nets[0].net_class].routed),
          "the net of the line is not for the router");
    check((bool)(make(OUTLINE "(gr_circle (center 20 15) (end 23 19) (stroke (width 0.2)"
                      " (type solid)) (fill yes) (layer \"F.Cu\"))")
                 && areas_at(0U, 25.09, 15) == 1U && areas_at(0U, 25.12, 15) == 0U
                 && areas_at(0U, 20, 9.91) == 1U && areas_at(0U, 20, 15) == 1U), "a disc");
    check((bool)(make(OUTLINE "(gr_circle (center 20 15) (end 23 19) (stroke (width 0.2)"
                      " (type solid)) (fill no) (layer \"F.Cu\"))")
                 && areas_at(0U, 25.09, 15) >= 1U && areas_at(0U, 25.12, 15) == 0U
                 && areas_at(0U, 20, 9.91) >= 1U && areas_at(0U, 20, 15) == 0U), "a ring");
    expect_circle(20, 15, 5.0999, "the edge of the ring");
    check((bool)(make(OUTLINE "(gr_rect (start 10 10) (end 20 20) (radius 3) (stroke (width 0.2)"
                      " (type solid)) (fill no) (layer \"F.Cu\"))")
                 && areas_at(0U, 10, 10) == 0U && areas_at(0U, 10.88, 10.88) >= 1U
                 && areas_at(0U, 13, 9.91) >= 1U && areas_at(0U, 15, 15) == 0U),
          "a rectangle with round corners");
    /* A radius that KiCad does not permit gives sharp corners. */
    check((bool)(make(OUTLINE "(gr_rect (start 10 10) (end 20 12) (radius 3) (stroke (width 0)"
                      " (type solid)) (fill yes) (layer \"F.Cu\"))")
                 && areas_at(0U, 10.01, 10.01) == 1U && areas_at(0U, 19.99, 11.99) == 1U
                 && areas_at(0U, 9.99, 11) == 0U && areas_at(0U, 15, 12.01) == 0U),
          "a radius that is too large");
    check((bool)(make(OUTLINE "(gr_rect (start 10 10) (end 20 12) (radius 1) (stroke (width 0)"
                      " (type solid)) (fill yes) (layer \"F.Cu\"))")
                 && areas_at(0U, 10.01, 10.01) == 0U && areas_at(0U, 10.01, 11) == 1U),
          "the largest radius");
    check((bool)(make(OUTLINE PAIR "(gr_curve (pts (xy 10 10) (xy 10 20) (xy 20 20) (xy 20 10))"
                      " (stroke (width 0.2) (type solid)) (layer \"F.Cu\") (net \"A\"))")
                 && areas_at(0U, 15, 17.5) >= 1U && areas_at(0U, 15, 12) == 0U
                 && board.uses[0] == CP_DSN_NET_DRAWN), "a curve of copper");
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

/* The clearance of the area at this place on this layer, or -1. */
static int32_t area_clearance_at(uint32_t layer, double x, double y) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpDsnJob *job = &board.job;
    CpBoardPoint point = {MM(x), MM(y)};
    CpSesShape dot = {&point, 1U, 0.0, false, false};
    int32_t found = -1;
    for (uint32_t i = 0U; i < job->keepout_count; ++i) {
        const CpDsnKeepout *area = &job->keepouts[i];
        CpSesShape shape = {&job->points[area->shape.first_point], area->shape.point_count,
                            (double)area->shape.width / 2.0, area->shape.filled,
                            area->shape.filled};
        if (area->tracks && cp_dsn_layer_has(&area->layers, layer) && cp_ses_closer(&dot, &shape, 0.0)) {
            found = area->clearance > found ? area->clearance : found;
        }
    }
    return found;
}

/* MV needs 0.5 mm, HV 1 mm, and copper without a net 0.2 mm. */
#define TOUCH_PROJECT "{\"net_settings\":{\"meta\":{\"version\":5},\"classes\":[" \
    "{\"name\":\"Default\",\"clearance\":0.2,\"track_width\":0.2,\"via_diameter\":0.8," \
    "\"via_drill\":0.3,\"priority\":2147483647}," \
    "{\"name\":\"HV\",\"clearance\":1.0,\"priority\":0}," \
    "{\"name\":\"LV\",\"clearance\":0.1,\"priority\":2}," \
    "{\"name\":\"MV\",\"clearance\":0.5,\"priority\":1}],\"netclass_patterns\":[" \
    "{\"netclass\":\"LV\",\"pattern\":\"LV\"},{\"netclass\":\"HV\",\"pattern\":\"HV\"},{\"netclass\":\"MV\",\"pattern\":\"MV\"}]}}"
#define DRAW(from, to, layer) "(gr_line (start " from ") (end " to ") (stroke (width 0.2)" \
        " (type solid)) (layer \"" layer "\"))"

/* KiCad gives a drawing without a net the net of the copper that it touches. A router must then keep
 * the clearance of that net to it. MV needs 0.5 mm, HV 1 mm, and copper without a net 0.2 mm. */
static void test_touching_drawings(void)
{
#define UNUSED_VIA(ends) "(via (at 20 10) (size 2) (drill 0.4) (layers \"F.Cu\" \"B.Cu\")" \
        " (remove_unused_layers yes) (keep_end_layers " ends ") (net \"HV\"))"
#define UNUSED_PAD PART("20 10", "(pad \"1\" thru_hole circle (at 0 0) (size 2 2) (drill 0.4)" \
        " (layers \"*.Cu\") (remove_unused_layers yes) (keep_end_layers yes) (net \"HV\"))")
#define DRILLED_VIA "(via (at 20 10) (size 2) (drill 0.4) (backdrill (size 1) (layers \"B.Cu\" \"In2.Cu\"))" \
        " (layers \"F.Cu\" \"B.Cu\") (net \"HV\"))"
#define DRILLED_PAD PART("20 10", "(pad \"1\" thru_hole circle (at 0 0) (size 2 2) (drill 0.4)" \
        " (backdrill (size 1) (layers \"B.Cu\" \"In2.Cu\")) (layers \"*.Cu\") (net \"HV\"))")
#define ON_PAD(net) PART("20 10", "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"" net \
        "\"))")
    static const char project[] = TOUCH_PROJECT;
    static const struct {
        const char *body;
        uint32_t layer;
        double x;
        int32_t expected;
        const char *label;
    } cases[] = {
        {DRAW("22 10", "24 10", "F.Cu") ON_PAD("HV"), 0U, 23, MM(0.2), "touch: nothing"},
        {DRAW("20 10", "24 10", "F.Cu") ON_PAD("HV"), 0U, 23, MM(1.0), "touch: a pad"},
        {DRAW("20.6 10", "24 10", "F.Cu") ON_PAD("HV"), 0U, 23, MM(1.0), "touch: the side of a pad"},
        {DRAW("20.602 10", "24 10", "F.Cu") ON_PAD("HV"), 0U, 23, MM(0.2), "touch: 2 um away"},
        {DRAW("20 10", "24 10", "B.Cu") ON_PAD("HV"), 3U, 23, MM(0.2), "touch: another layer"},
        {DRAW("20 10", "24 10", "F.Cu") ON_PAD("A"), 0U, 23, MM(0.2), "touch: the usual class"},
        {DRAW("23 10", "25 10", "F.Cu") DRAW("22 10", "23 10", "F.Cu") DRAW("20 10", "22 10", "F.Cu")
         ON_PAD("MV") PART("5 20", "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"HV\"))"),
         0U, 24.5, MM(0.5), "touch: the last drawing of three"},
        {DRAW("20 10", "22 10", "F.Cu") DRAW("22 10", "23 10", "F.Cu") DRAW("23 10", "25 10", "F.Cu")
         ON_PAD("MV"), 0U, 24.5, MM(0.5), "touch: the first drawing of three"},
        {DRAW("20 10", "24 10", "F.Cu") ON_PAD("MV") DRAW("23 10", "23 14", "F.Cu")
         PART("23 14", "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"HV\"))"), 0U,
         21.5, MM(1.0), "touch: two nets"},
        {DRAW("20 10", "24 10", "F.Cu") "(segment (start 20 9) (end 20 11) (width 0.2) (layer \"F.Cu\")"
         " (net \"HV\"))", 0U, 23, MM(1.0), "touch: a track"},
        {DRAW("20 10", "24 10", "In1.Cu") "(via (at 20 10) (size 0.8) (drill 0.4)"
         " (layers \"F.Cu\" \"B.Cu\") (net \"HV\"))", 1U, 23, MM(1.0), "touch: a via"},
        /* The hole goes from x = 19.8 to 20.2, and its unused copper to 21. */
        {DRAW("20.2 10", "24 10", "F.Cu") UNUSED_VIA("no"), 0U, 23, MM(1.0), "touch: the hole of a via, front"},
        {DRAW("20.2 10", "24 10", "In1.Cu") UNUSED_VIA("yes"), 1U, 23, MM(1.0),
         "touch: the hole of a via, inside"},
        {DRAW("20.2 10", "24 10", "B.Cu") UNUSED_VIA("no"), 3U, 23, MM(1.0), "touch: the hole of a via, back"},
        {DRAW("20.7 10", "24 10", "In1.Cu") UNUSED_VIA("yes"), 1U, 23, MM(0.2), "touch: unused copper of a via"},
        {DRAW("20.7 10", "24 10", "F.Cu") UNUSED_VIA("yes"), 0U, 23, MM(1.0), "touch: the end copper of a via"},
        /* On the layers of a back drill, its hole gives the net. It goes from x = 19.5 to 20.5. */
        {DRAW("20.2 10", "24 10", "B.Cu") DRILLED_VIA, 3U, 23, MM(1.0), "touch: a hole with a back drill"},
        {DRAW("20.6 10", "24 10", "B.Cu") DRILLED_VIA, 3U, 23, MM(1.0), "touch: only the back drill"},
        {DRAW("20.7 10", "24 10", "B.Cu") DRILLED_VIA, 3U, 23, MM(0.2), "touch: beside the back drill"},
        /* On the front, KiCad removed the copper, and there is only the usual hole. */
        {DRAW("20.7 10", "24 10", "F.Cu") "(via (at 20 10) (size 2) (drill 0.4) (backdrill (size 1)"
         " (layers \"B.Cu\" \"In2.Cu\")) (layers \"F.Cu\" \"B.Cu\") (remove_unused_layers yes) (keep_end_layers no)"
         " (net \"HV\"))", 0U, 23, MM(0.2), "touch: the front of a via with a back drill"},
        {DRAW("20.2 10", "24 10", "B.Cu") DRILLED_PAD, 3U, 23, MM(1.0), "touch: a pad with a back drill"},
        {DRAW("20.6 10", "24 10", "B.Cu") DRILLED_PAD, 3U, 23, MM(1.0), "touch: only the back drill of a pad"},
        {DRAW("20.7 10", "24 10", "B.Cu") DRILLED_PAD, 3U, 23, MM(0.2), "touch: beside the back drill of a pad"},
        {DRAW("20.2 10", "24 10", "In1.Cu") UNUSED_PAD, 1U, 23, MM(1.0), "touch: the hole of a pad"},
        {DRAW("20.7 10", "24 10", "In1.Cu") UNUSED_PAD, 1U, 23, MM(0.2), "touch: unused copper of a pad"},
        /* The copper of this pad is only on the front. */
        {DRAW("20.2 10", "24 10", "B.Cu") PART("20 10", "(pad \"1\" thru_hole circle (at 0 0) (size 2 2)"
         " (drill 0.4) (layers \"F.Cu\") (net \"MV\"))") PART("5 20", "(pad \"1\" smd rect (at 0 0)"
         " (size 1 1) (layers \"F.Cu\") (net \"HV\"))"), 3U, 23, MM(0.5), "touch: a hole without copper"},
        {DRAW("20.2 10", "24 10", "In1.Cu") PART("20 10", "(pad \"\" np_thru_hole circle (at 0 0)"
         " (size 0.4 0.4) (drill 0.4) (layers \"*.Cu\"))"), 1U, 23, MM(0.2), "touch: a hole without plating"},
        {DRAW("20 10", "24 10", "F.Cu") "(gr_line (start 20 9) (end 20 11) (stroke (width 0.2)"
         " (type solid)) (layer \"F.Cu\") (net \"HV\"))", 0U, 23, MM(1.0), "touch: a drawing of a net"},
        {"(gr_line (start 20 10) (end 24 10) (stroke (width 0.2) (type solid)) (layer \"F.Cu\") (net \"A\"))"
         ON_PAD("HV"), 0U, 23, MM(1.0), "touch: a drawing with another net"},
        /* The class LV needs less than copper without a net. */
        {"(gr_line (start 20 10) (end 24 10) (stroke (width 0.2) (type solid)) (layer \"F.Cu\") (net \"LV\"))"
         ON_PAD("A"), 0U, 23, MM(0.2), "touch: a drawing with a small clearance"},
        {"(gr_line (start 22 10) (end 24 10) (stroke (width 0.2) (type solid)) (layer \"F.Cu\") (net \"LV\"))"
         ON_PAD("A"), 0U, 23, MM(0.1), "touch: a small clearance alone"},
        {ON_PAD("HV") "(gr_text \"ABC\" (at 20 10) (layer \"F.Cu\") (effects (font (size 1 1)"
         " (thickness 0.2))))", 0U, 20, MM(0.2), "touch: a text has no net"},
        /* Ten contacts in the wrong order are too many. Each drawing gets the largest clearance. */
        {DRAW("30 10", "31 10", "F.Cu") DRAW("29 10", "30 10", "F.Cu") DRAW("28 10", "29 10", "F.Cu")
         DRAW("27 10", "28 10", "F.Cu") DRAW("26 10", "27 10", "F.Cu") DRAW("25 10", "26 10", "F.Cu")
         DRAW("24 10", "25 10", "F.Cu") DRAW("23 10", "24 10", "F.Cu") DRAW("22 10", "23 10", "F.Cu")
         DRAW("21 10", "22 10", "F.Cu") DRAW("20 10", "21 10", "F.Cu") ON_PAD("MV") PART("5 20",
         "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"HV\"))"), 0U, 30.5, MM(1.0),
         "touch: a long chain"}};
    check(cp_dsn_rules_read(&rules, project, sizeof project - 1U, &error), "touch: the project");
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        char body[4096];
        (void)snprintf(body, sizeof body, "%s%s", OUTLINE, cases[i].body);
        const bool made = make(body);
        const int32_t found = made ? area_clearance_at(cases[i].layer, cases[i].x, 10.0) : -2;
        check(found == cases[i].expected, cases[i].label);
        if (found != cases[i].expected) {
            (void)printf("clearance %d\n", (int)found);
        }
    }
    /* The area of the hole needs 0.7 mm, but the net gives the drawing only 0.5 mm. */
    static const char holes[] = "{\"board\":{\"design_settings\":{\"rules\":{\"min_hole_clearance\":0.7}}},"
        "\"net_settings\":{\"meta\":{\"version\":5},\"classes\":[{\"name\":\"Default\",\"clearance\":0.2,"
        "\"track_width\":0.2,\"via_diameter\":0.8,\"via_drill\":0.3,\"priority\":2147483647},"
        "{\"name\":\"MV\",\"clearance\":0.5,\"priority\":1}],\"netclass_patterns\":["
        "{\"netclass\":\"MV\",\"pattern\":\"MV\"}]}}";
    check(cp_dsn_rules_read(&rules, holes, sizeof holes - 1U, &error)
          && make(OUTLINE DRAW("20.2 10", "24 10", "In1.Cu") "(via (at 20 10) (size 2) (drill 0.4)"
                  " (layers \"F.Cu\" \"B.Cu\") (remove_unused_layers yes) (start_end_only yes) (net \"MV\"))")
          && area_clearance_at(1U, 23.0, 10.0) == MM(0.5), "touch: the clearance of the net, not of the hole");
    check(cp_dsn_rules_read(&rules, project, sizeof project - 1U, &error), "touch: the project again");
    check(cp_dsn_rules_read(&rules, "", 0U, &error), "the values of a new project");
#undef DRILLED_PAD
#undef DRILLED_VIA
#undef UNUSED_PAD
#undef UNUSED_VIA
#undef ON_PAD
}

/* The work is the number of points that are compared. Each circle has about 1,410 lines, and each line
 * is an area. Three circles of HV and three without a net are below the limit. The second board has three
 * areas of HV, and each one needs about 170 million steps. The limit is 268 million, so one area is below
 * it, but not all three. This finds a limit that is two times larger, and steps that are not counted.
 * These areas have many corners and no curve, so a step needs little time. Above the limit, the drawing
 * at (23, 10) has the largest clearance, but it touches nothing. */
static void test_touching_limit(void)
{
    enum { CIRCLES = 45, AREAS = 3, TRIANGLES = 889 };
    static const char project[] = TOUCH_PROJECT;
    static char body[TEXT_CAP - 1024];
    check(cp_dsn_rules_read(&rules, project, sizeof project - 1U, &error), "touch: the project of the limit");
    for (uint32_t i = 0U; i < 2U; ++i) {
        const bool above = (bool)(i == 1U);
        CpText out;
        cp_text_init(&out, body, sizeof body);
        cp_text_add(&out, OUTLINE DRAW("22 10", "24 10", "F.Cu"));
        for (uint32_t k = 0U; k < (above ? (uint32_t)AREAS : 1U); ++k) {
            cp_text_add(&out, "(gr_poly (pts");
            for (uint32_t c = 0U; c < (above ? (uint32_t)TRIANGLES : 3U); ++c) {
                cp_text_add(&out, above ? "(xy 0 90)(xy 9 90)(xy 9 99)"
                    : "(arc (start -200 -300) (mid 0 -500) (end 200 -300))"
                      "(arc (start 200 -300) (mid 0 -100) (end -200 -300))");
            }
            cp_text_add(&out, ") (stroke (width 0) (type solid)) (fill yes) (layer \"F.Cu\") (net \"HV\"))");
        }
        cp_text_add(&out, "(gr_poly (pts");
        for (uint32_t c = 0U; c < (above ? (uint32_t)CIRCLES : 3U); ++c) {
            cp_text_add(&out, "(arc (start -200 350) (mid 0 150) (end 200 350))"
                "(arc (start 200 350) (mid 0 550) (end -200 350))");
        }
        cp_text_add(&out, ") (stroke (width 0) (type solid)) (fill yes) (layer \"F.Cu\"))");
        const bool made = (bool)(!out.failed && make(body));
        const int32_t found = made ? area_clearance_at(0U, 23.0, 10.0) : -2;
        const bool right = (bool)(found == (above ? MM(1.0) : MM(0.2)));
        check(right, above ? "touch: above the limit of the work" : "touch: below the limit of the work");
        if (!right) {
            (void)printf("clearance %d %s\n", (int)found, made ? "" : error.reason);
        }
    }
    check(cp_dsn_rules_read(&rules, "", 0U, &error), "the values of a new project");
#undef TOUCH_PROJECT
#undef DRAW
}

/* The rules of a project with this largest error of the lines of KiCad. */
static void read_error(const char *value)
{
    char project[256];
    (void)snprintf(project, sizeof project, "{\"board\":{\"design_settings\":{\"rules\":{\"max_error\":%s}}},"
        "\"net_settings\":{\"meta\":{\"version\":5}}}", value);
    check(cp_dsn_rules_read(&rules, project, strlen(project), &error), "curve: the project");
}

/* KiCad makes lines from a curve, up to this error from it. The project has the error, and also the
 * setup of a board. A value outside the range of KiCad is the usual value. */
static void test_curve_error(void)
{
#define CURVED_EDGE "(gr_curve (pts (xy 0 0) (xy 0 -9) (xy 40 -9) (xy 40 0)) (stroke (width 0.1)" \
        " (type solid)) (layer \"Edge.Cuts\"))" EDGE_LINE(40, 0, 40, 30) EDGE_LINE(40, 30, 0, 30) \
        EDGE_LINE(0, 0, 0, 30)
    static const struct {
        const char *project;
        const char *setup;
        double expected;
    } cases[] = {
        {"0.005", "", 0.005}, {"0.0002", "", 0.005}, {"0.1", "", 0.1}, {"1.0", "", 1.0}, {"1.1", "", 0.005},
        {"0.005", "(setup (max_error 0.02))", 0.02}, {"0.005", "(setup (max_error 0.002))", 0.005},
        {"0.1", "(setup (max_error 0.02))", 0.1}, {"0.005", "(setup (max_error 200))", 100.0},
        {"0.005", "(setup (pad_to_mask_clearance 0))", 0.005}};
    char body[2048];
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        read_error(cases[i].project);
        (void)snprintf(body, sizeof body, "%s%s", cases[i].setup, CURVED_EDGE);
        check((bool)(make(body) && board.curve_error == MM(cases[i].expected)
                     && board.job.edge_clearance == MM(0.5) + MM(cases[i].expected) + CP_DSN_ARC_ERROR_NM),
              "curve: the distance to a curve of the edge");
        /* The curve is only on copper, thus the edge has its usual distance. */
        (void)snprintf(body, sizeof body, "%s%s", cases[i].setup, OUTLINE "(gr_curve (pts (xy 10 10) (xy 10 20)"
            " (xy 20 20) (xy 20 10)) (stroke (width 0.1) (type solid)) (layer \"F.Cu\"))");
        check((bool)(make(body) && board.job.edge_clearance == MM(0.5)), "curve: the distance to a straight edge");
    }
    /* KiCad draws the round corner of a pad with chamfers inside this outline. */
    static const char *const values[] = {"0.005", "0.01", "0.0101", "0.1"};
    for (size_t i = 0U; i < sizeof values / sizeof values[0]; ++i) {
        read_error(values[i]);
        check((bool)(make(OUTLINE PAD("thru_hole roundrect (at 0 0) (size 2 2) (drill 1) (layers \"*.Cu\")"
                                      " (net \"A\") (roundrect_rratio 0.25) (chamfer_ratio 0.2) (chamfer top_left)"))
                     && board.job.pads[0].vague == (i >= 2U)), "curve: a pad with a chamfer");
    }
    check(cp_dsn_rules_read(&rules, "", 0U, &error), "curve: the values of a new project");
    /* The margin of a curve is only for the curve: the side of the rectangle is at x = 30. */
    check((bool)(make(OUTLINE "(gr_curve (pts (xy 10 10) (xy 10 20) (xy 20 20) (xy 20 10)) (stroke (width 0.1)"
                      " (type solid)) (layer \"F.Cu\"))(gr_rect (start 25 10) (end 30 15) (stroke (width 0)"
                      " (type solid)) (fill yes) (layer \"F.Cu\"))")
                 && area_clearance_at(0U, 29.9999, 12.0) > 0 && area_clearance_at(0U, 30.001, 12.0) == -1),
          "curve: a rectangle after a curve");
#undef CURVED_EDGE
}

/* A long curve needs more lines, so that they are not farther from it than their margin. */
static void test_long_curves(void)
{
    static const double curves[][8] = {
        {0, 0, 0, -240, 240, -240, 480, -240}, {480, -240, 240, -240, 0, -240, 0, 0},
        {0, 0, 300, -450, -300, -450, 0, 0}};
    for (size_t i = 0U; i < sizeof curves / sizeof curves[0]; ++i) {
        const double *p = curves[i];
        /* This place is between two of 128 lines, near the end with the larger bend. */
        const double t = i == 1U ? 1.0 - 1.0 / 256.0 : 1.0 / 256.0;
        const double s = 1.0 - t;
        double at[2] = {0.0, 0.0};
        double bend[2] = {0.0, 0.0};
        double way[2] = {0.0, 0.0};
        for (size_t k = 0U; k < 2U; ++k) {
            at[k] = s * s * s * p[k] + 3.0 * s * s * t * p[k + 2U] + 3.0 * s * t * t * p[k + 4U] + t * t * t * p[k + 6U];
            way[k] = s * s * (p[k + 2U] - p[k]) + 2.0 * s * t * (p[k + 4U] - p[k + 2U])
                + t * t * (p[k + 6U] - p[k + 4U]);
            bend[k] = s * (p[k] - 2.0 * p[k + 2U] + p[k + 4U]) + t * (p[k + 2U] - 2.0 * p[k + 4U] + p[k + 6U]);
        }
        const double size = sqrt(way[0] * way[0] + way[1] * way[1]);
        const double side = way[0] * bend[1] - way[1] * bend[0] > 0.0 ? 1.0 : -1.0;
        /* The outer side of the curve, and 3 um more. */
        const double out = (0.05 + 0.003) * side / size;
        char body[1024];
        (void)snprintf(body, sizeof body, "%s(gr_curve (pts (xy %.0f %.0f) (xy %.0f %.0f) (xy %.0f %.0f)"
            " (xy %.0f %.0f)) (stroke (width 0.1) (type solid)) (layer \"F.Cu\"))", OUTLINE, p[0], p[1], p[2],
            p[3], p[4], p[5], p[6], p[7]);
        check((bool)(make(body) && area_clearance_at(0U, at[0] + way[1] * out, at[1] - way[0] * out) > 0),
              "curve: the lines of a long curve");
    }
}

/* An arc that is almost straight, and one that is much larger than a board. */
static void test_large_arcs(void)
{
    /* The middle is 1 nm beside the line, so the radius is about 20 km. */
    check((bool)(make(OUTLINE "(gr_arc (start -180 15) (mid 20 14.999999) (end 220 15) (stroke (width 0.2)"
                      " (type solid)) (layer \"F.Cu\"))")
                 && area_clearance_at(0U, 100.0, 15.0) > 0 && area_clearance_at(0U, 100.0, 15.2) == -1),
          "arc: almost a straight line");
    /* A circle with a radius of 500 mm. With 1,024 lines, this place would be 1.8 um outside of its area. */
    const double turn = 3.14159265358979323846 / 1024.0;
    check((bool)(make(OUTLINE "(gr_arc (start -480 15) (mid 520 15) (end -480 15) (stroke (width 0.1)"
                      " (type solid)) (layer \"F.Cu\"))")
                 && area_clearance_at(0U, 20.0 - 500.0495 * cos(turn), 15.0 - 500.0495 * sin(turn)) > 0
                 && area_clearance_at(0U, 20.0 - 500.0495 * cos(turn), 15.0 + 500.0495 * sin(turn)) > 0),
          "arc: a large circle has enough lines");
    /* The top of this arc is at 3,030 mm. That is beyond the range of the coordinates. */
    expect_reason(OUTLINE "(gr_arc (start 2140 2145) (mid -2142.5 2142.5) (end 2140 -2145) (stroke (width 0.2)"
                  " (type solid)) (layer \"F.Cu\"))", "limit_exceeded", "arc: too large");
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
    /* Only a text of a footprint can be hidden. */
    check((bool)(make(OUTLINE PART("20 10", "(fp_text user \"ABC\" (at 0 0) (layer \"F.Cu\")"
                                   " (hide yes) (effects (font (size 1 1) (thickness 0.2))))"))
                 && board.job.keepout_count == 0U), "a hidden text");
    check((bool)(make(OUTLINE COPPER_TEXT("ABC", "20 10", " (hide yes)"))
                 && board.job.keepout_count == 1U), "a text of the board");
    /* The longest line gives the width. Other letters count as two ASCII letters. */
    static const char *const words[] = {
        OUTLINE COPPER_TEXT("ABC", "20 10", ""), OUTLINE COPPER_TEXT("A\\nABC", "20 10", ""),
        OUTLINE COPPER_TEXT("ABC\\nA", "20 10", ""), OUTLINE COPPER_TEXT("A\xC3\x84", "20 10", "")
    };
    int32_t left = 0;
    for (size_t i = 0U; i < sizeof words / sizeof words[0]; ++i) {
        check((bool)(make(words[i]) && board.job.keepout_count == 1U), words[i]);
        int32_t x = board.job.points[board.job.keepouts[0].shape.first_point].x;
        check((bool)(i == 0U || x == left), words[i]);
        left = x;
    }
    /* KiCad makes a line of 15.7 mm of this letter, and the other one is 1.25 mm high
     * from its middle. */
    check((bool)(make(OUTLINE COPPER_TEXT("\xE2\x89\xAB\xE2\x89\xAB\xE2\x89\xAB\xE2\x89\xAB"
                                          "\xE2\x89\xAB\xE2\x89\xAB\xE2\x89\xAB\xE2\x89\xAB",
                                          "20 10", ""))
                 && areas_at(0U, 12.05, 10) == 1U && areas_at(0U, 27.95, 10) == 1U),
          "a text with wide letters");
    check((bool)(make(OUTLINE COPPER_TEXT("\xE1\xBA\xB2", "20 10", ""))
                 && areas_at(0U, 20, 8.6) == 1U), "a text with a high letter");
    /* KiCad puts the right side of this letter 1.17 mm from its middle. */
    check((bool)(make(OUTLINE "(gr_text \"A\" (at 20 10) (layer \"F.Cu\" knockout) (effects (font"
                      " (size 5 0.3) (thickness 0.05) (italic yes))))")
                 && areas_at(0U, 21.1, 10) == 1U), "a high and narrow italic text");
    expect_reason(OUTLINE "(gr_text \"W\" (at 20 10) (layer \"F.Cu\") (effects (font"
                  " (face \"DejaVu Sans\") (size 1 1) (thickness 0.2))))",
                  "unsupported_board_copper", "a text with an outline font");
    expect_reason(OUTLINE COPPER_TEXT("${REV}", "20 10", ""), "unsupported_board_copper",
                  "a text with a variable");
    expect_reason(OUTLINE COPPER_TEXT("@{1/3}", "20 10", ""), "unsupported_board_copper",
                  "a text with an expression");
    expect_reason(OUTLINE COPPER_TEXT("A\tB", "20 10", ""), "unsupported_board_copper",
                  "a text with a tab");
    expect_reason(OUTLINE "(gr_text \"A\\nB\" (at 20 10) (layer \"F.Cu\") (effects (font"
                  " (size 1 1) (thickness 0.2) (line_spacing 3))))", "unsupported_board_copper",
                  "a text with a line spacing");
    expect_reason(OUTLINE "(gr_text_box \"A\" (start 1 1) (end 9 9) (layer \"F.Cu\")"
                  " (effects (font (size 1 1) (thickness 0.2))) (border no)"
                  " (stroke (width 0) (type solid)))", "unsupported_board_copper",
                  "a text box");
}

/* Copper without a net on a pad is an error in KiCad. The net of the pad stays with
 * KiCad, and the copper is an area. */
static void test_copper_on_pads(void)
{
#define ROUND PAD("thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers \"*.Cu\")" \
                  " (net \"A\")")
#define SLOT PAD("smd oval (at 0 0) (size 4 2) (layers \"F.Cu\") (net \"A\")")
#define BLOCK PAD("smd rect (at 0 0) (size 2 2) (layers \"F.Cu\") (net \"A\")")
#define STROKE(from, to, layer) "(gr_line (start " from ") (end " to ") (stroke (width 0.2)" \
    " (type solid)) (layer \"" layer "\"))"
    static const struct {
        const char *body;
        CpDsnNetUse use;
        uint32_t holes;
    } cases[] = {
        {ROUND STROKE("20.7 9.5", "20.7 10.5", "F.Cu"), CP_DSN_NET_DRAWN, 1U},
        {ROUND STROKE("20.7 9.5", "20.7 10.5", "In1.Cu"), CP_DSN_NET_DRAWN, 1U},
        {ROUND STROKE("20.7 10", "25 10", "B.Cu"), CP_DSN_NET_DRAWN, 1U},
        {ROUND STROKE("21.09 5", "21.09 15", "F.Cu"), CP_DSN_NET_DRAWN, 1U},
        {ROUND STROKE("21.11 5", "21.11 15", "F.Cu"), CP_DSN_NET_ROUTED, 1U},
        {ROUND STROKE("20.8 9.2", "20.9 9.1", "F.Cu"), CP_DSN_NET_ROUTED, 1U},
        {ROUND STROKE("18.89 5", "18.89 15", "F.Cu"), CP_DSN_NET_ROUTED, 1U},
        {ROUND STROKE("15 11.11", "25 11.11", "F.Cu"), CP_DSN_NET_ROUTED, 1U},
        {ROUND STROKE("15 8.89", "25 8.89", "F.Cu"), CP_DSN_NET_ROUTED, 1U},
        {SLOT STROKE("22 9", "22 11", "F.Cu"), CP_DSN_NET_DRAWN, 0U},
        {SLOT STROKE("22.2 9", "22.2 11", "F.Cu"), CP_DSN_NET_ROUTED, 0U},
        {BLOCK STROKE("20 10", "30 10", "B.Cu"), CP_DSN_NET_ROUTED, 0U},
        {BLOCK "(gr_poly (pts (xy 10 5) (xy 30 5) (xy 30 15) (xy 10 15)) (stroke (width 0)"
               " (type solid)) (fill yes) (layer \"F.Cu\"))", CP_DSN_NET_DRAWN, 0U},
        /* The area of a text is larger than the text, and an area without tracks is
         * not copper. */
        {BLOCK COPPER_TEXT("ABC", "20 10", ""), CP_DSN_NET_ROUTED, 0U},
        {BLOCK "(zone (net 0) (net_name \"\") (layer \"F.Cu\") (hatch edge 0.5) (keepout"
               " (tracks not_allowed) (vias not_allowed) (pads allowed) (copperpour allowed)"
               " (footprints allowed)) (polygon (pts (xy 19.5 9.5) (xy 20.5 9.5)"
               " (xy 20 10.5))))", CP_DSN_NET_ROUTED, 0U}
    };
    char body[TEXT_CAP / 8];
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        (void)snprintf(body, sizeof body, "%s%s", OUTLINE, cases[i].body);
        check((bool)(make(body) && board.job.pad_count == 1U && board.uses[0] == cases[i].use
                     && count_areas(true) == 1U && count_areas(false) == cases[i].holes),
              cases[i].body);
    }
    check((bool)(make(OUTLINE PAD("smd rect (at 0 0) (size 2 2) (layers \"F.Cu\")") PAIR
                      STROKE("19 10", "21 10", "F.Cu"))
                 && board.uses[0] == CP_DSN_NET_ROUTED), "a pad without a net");
}

/* A zone that does not connect its pads, and a pad that no zone connects. */
static void test_no_connection(void)
{
#define POUR(mode) "(zone (net \"A\") (layers \"F.Cu\") (hatch edge 0.5) (connect_pads " mode \
    "(clearance 0.5)) (min_thickness 0.25) (fill yes (thermal_gap 0.5)" \
    " (thermal_bridge_width 0.5)) (polygon (pts (xy 1 1) (xy 39 1) (xy 39 9) (xy 1 9))))"
#define PADS(first, part) PART("5 5", part "(pad \"1\" smd rect (at 0 0) (size 1 1)" \
    " (layers \"F.Cu\") (net \"A\") " first ") (pad \"2\" smd rect (at 30 0) (size 1 1)" \
    " (layers \"F.Cu\") (net \"A\"))")
    static const struct {
        const char *body;
        uint32_t left_out;
        uint32_t missing;
    } cases[] = {
        {OUTLINE PADS("", "") POUR(""), 0U, 0U},
        {OUTLINE PADS("", "") POUR("yes "), 0U, 0U},
        {OUTLINE PADS("", "") POUR("thru_hole_only "), 0U, 0U},
        {OUTLINE PADS("", "") POUR("no "), 1U, 1U},
        {OUTLINE PADS("(zone_connect 0)", "") POUR(""), 0U, 1U},
        {OUTLINE PADS("(zone_connect 1)", "") POUR(""), 0U, 0U},
        {OUTLINE PADS("(zone_connect 2)", "") POUR(""), 0U, 0U},
        {OUTLINE PADS("", "(zone_connect 0)") POUR(""), 0U, 1U},
        {OUTLINE PADS("(zone_connect 2)", "(zone_connect 0)") POUR(""), 0U, 1U},
        {OUTLINE PADS("(zone_connect 0)", "(zone_connect 2)") POUR(""), 0U, 1U},
        {OUTLINE PADS("(zone_connect 0) (zone_connect 1)", "") POUR(""), 0U, 0U},
        {OUTLINE PADS("", "(zone_connect 2)") POUR(""), 0U, 0U},
        /* The value -1 is the one of the footprint. */
        {OUTLINE PADS("(zone_connect -1)", "") POUR(""), 0U, 0U},
        {OUTLINE PADS("(zone_connect -1)", "(zone_connect 0)") POUR(""), 0U, 1U}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        CpSesResult result;
        check(make(cases[i].body), cases[i].body);
        check(cp_ses_count(&board.job, &board_work, &result, &error), cases[i].body);
        check((bool)(board.left_out_zones == cases[i].left_out
                     && result.unrouted == cases[i].missing), cases[i].body);
    }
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
    /* Two vias have one type only when the size, drill and layers are equal. */
    check((bool)(make(OUTLINE PAIR VIA("9 9", "") VIA("11 9", "")
                      "(via (at 13 9) (size 0.8) (drill 0.3) (layers \"F.Cu\" \"B.Cu\")"
                      " (net \"A\"))(via blind (at 15 9) (size 0.8) (drill 0.4)"
                      " (layers \"F.Cu\" \"In1.Cu\") (net \"A\"))"
                      "(via (at 17 9) (size 0.7) (drill 0.4) (layers \"F.Cu\" \"B.Cu\")"
                      " (net \"A\"))") && job->via_type_count == 5U
                 && job->vias[0].type == job->vias[1].type), "five via types");
}

#define GROUP_TRACK SEGMENT(5, 5, 9, 5, "(uuid \"aaaaaaaa-0000-4000-8000-00000000000a\")")
#define GROUP_VIA VIA("9 9", "(uuid \"bbbbbbbb-0000-4000-8000-00000000000b\")")
#define TRACK_ID "\"AAAAAAAA-0000-4000-8000-00000000000A\""
#define VIA_ID "\"bbbbbbbb-0000-4000-8000-00000000000b\""
#define GROUP(id, more, members) "(group \"locked\" (uuid \"" id "\") " more \
    " (members " members "))"

/* KiCad locks each track and via in a locked group. */
static void test_groups(void)
{
    static const struct {
        const char *groups;
        bool track;
        bool via;
    } cases[] = {
        {GROUP("g1", "", TRACK_ID " " VIA_ID), false, false},
        {GROUP("g1", "(locked no)", TRACK_ID " " VIA_ID), false, false},
        {GROUP("g1", "(locked yes) (locked false)", TRACK_ID), false, false},
        {GROUP("g1", "(locked yes)", TRACK_ID " " VIA_ID), true, true},
        {GROUP("g1", "(locked yes)", TRACK_ID), true, false},
        {GROUP("g1", "( locked  yes )", VIA_ID), false, true},
        {GROUP("g1", "(locked)", VIA_ID), false, true},
        {GROUP("g1", "locked", VIA_ID), false, true},
        {GROUP("g1", "", TRACK_ID) GROUP("g2", "(locked yes)", VIA_ID), false, true},
        /* A group in a group, in each order. */
        {GROUP("g1", "", TRACK_ID) GROUP("g2", "(locked yes)", "\"G1\" " VIA_ID), true, true},
        {GROUP("g2", "(locked yes)", "\"g1\"") GROUP("g1", "", TRACK_ID), true, false},
        {GROUP("g1", "", TRACK_ID) GROUP("g2", "", "\"g1\"") GROUP("g3", "", "\"g2\"")
         GROUP("g4", "(locked yes)", "\"g3\""), true, false},
        {GROUP("g1", "(locked yes)", "\"g2\"") GROUP("g2", "", "\"g1\" " TRACK_ID), true, false},
        {GROUP("g1", "(locked yes)", TRACK_ID) GROUP("g2", "", "\"g1\" " VIA_ID), true, false},
        /* A tuning pattern is a group too. */
        {"(generated (uuid \"g1\") (type tuning_pattern) (name \"T\") (layer \"F.Cu\")"
         " (locked yes) (members " TRACK_ID "))", true, false},
        {"(generated (uuid \"g1\") (type tuning_pattern) (name \"T\") (layer \"F.Cu\")"
         " (members " TRACK_ID "))" GROUP("g2", "(locked yes)", "\"g1\""), true, false},
        /* A group in a footprint has no tracks of the board. */
        {PART("30 20", GROUP("g1", "(locked yes)", TRACK_ID)), false, false}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        char body[TEXT_CAP / 8];
        (void)snprintf(body, sizeof body, "%s%s", OUTLINE PAIR GROUP_TRACK GROUP_VIA,
                       cases[i].groups);
        check(make(body), cases[i].groups);
        check((bool)(board.job.wire_count == 1U && board.job.via_count == 1U
                     && board.job.wires[0].locked == cases[i].track
                     && board.job.vias[0].locked == cases[i].via), cases[i].groups);
    }
    check((bool)(make(OUTLINE PAIR SEGMENT(38, 5, 41, 5, "(uuid \"t1\")")
                      GROUP("g1", "(locked yes)", "\"t1\""))
                 && areas_at(0U, 39, 5) == 1U && board.uses[0] == CP_DSN_NET_PAD),
          "a track over the edge in a locked group");
    check((bool)(make(OUTLINE PAIR VIA("9 31", "(uuid \"t1\")")
                      GROUP("g1", "(locked yes)", "\"t1\""))
                 && board.uses[0] == CP_DSN_NET_PAD), "a via over the edge in a locked group");
}

/* Set text to "1" for each track and via that stays, "0" for the others. */
static bool stays(const char *body, const CpDsnBoardRequest *request, const char *expected)
{
    char found[16] = {0};
    size_t count = 0U;
    if (!make_with(body, request)
        || board_index.counts.tracks + board_index.counts.vias >= sizeof found) {
        return false;
    }
    for (uint32_t i = 0U; i < board_index.counts.tracks; ++i) {
        found[count++] = board.kept_tracks[i] ? '1' : '0';
    }
    for (uint32_t i = 0U; i < board_index.counts.vias; ++i) {
        found[count++] = board.kept_vias[i] ? '1' : '0';
    }
    return strcmp(found, expected) == 0;
}

/* The caller removes the tracks and vias that the router replaces. */
static void test_kept(void)
{
    static const char copper[] = OUTLINE PAIR SEGMENT(5, 5, 9, 5, "")
        SEGMENT(9, 5, 9, 9, "(locked yes)")
        "(arc (start 9 9) (mid 10.5 7.5) (end 12 9) (width 0.3) (layer \"B.Cu\") (net \"A\"))"
        SEGMENT(38, 5, 41, 5, "")
        "(segment (start 1 1) (end 2 1) (width 0.3) (layer \"F.Cu\"))"
        VIA("9 9", "") VIA("12 9", "(locked yes)") VIA("9 31", "")
        "(via (at 15 9) (size 0.8) (drill 0.4) (layers \"F.Cu\" \"B.Cu\"))";
    static const bool reserved[] = {true};
    CpDsnBoardRequest request = {NULL, {{0U, 0U}}, false};
    check(stays(copper, &request, "011010101"), "the copper that the router replaces");
    request.keep_tracks = true;
    check(stays(copper, &request, "111111111"), "all copper stays");
    request.keep_tracks = false;
    request.reserved = reserved;
    check(stays(copper, &request, "111111111"), "the copper of a reserved net stays");
    request.reserved = NULL;
    check(stays(OUTLINE PAIR GROUP_TRACK GROUP_VIA GROUP("g1", "(locked yes)", VIA_ID),
                &request, "01"), "the copper of a locked group");
}

/* Copper of the net A in the area SQUARE, which is 10 mm to 20 mm. */
#define THIN(x1, x2, layer) "(segment (start " #x1 " 15) (end " #x2 " 15) (width 0.2)" \
    " (layer \"" layer "\") (net \"A\"))"
#define NO_TRACKS RULE_AREA("\"F.Cu\"", "not_allowed", "allowed")
#define NO_VIAS RULE_AREA("\"F.Cu\"", "allowed", "not_allowed")

/* The router cannot make these tracks and vias again, so they stay. */
static void test_not_replaced(void)
{
    static const struct {
        const char *copper;
        const char *kept;
    } cases[] = {
        {THIN(5, 9, "F.Cu") THIN(5, 9, "In2.Cu") THIN(5, 9, "B.Cu"), "010"},
        {NO_TRACKS THIN(12, 14, "F.Cu") THIN(12, 14, "B.Cu") VIA("15 15", ""), "100"},
        {NO_TRACKS THIN(5, 25, "F.Cu") THIN(21, 25, "F.Cu"), "10"},
        /* The end of the track is at 20.1 mm minus the radius. */
        {NO_TRACKS THIN(20.0999, 25, "F.Cu") THIN(20.1001, 25, "F.Cu"), "10"},
        {NO_VIAS THIN(12, 14, "F.Cu") VIA("15 15", "") VIA("20.3999 15", ""), "011"},
        {NO_VIAS VIA("15 15", "") VIA("20.4001 15", ""), "10"},
        /* The other tracks and vias must not move the numbers. */
        {NO_TRACKS NO_VIAS THIN(38, 41, "F.Cu") THIN(12, 14, "B.Cu")
             "(arc (start 25 9) (mid 26.5 7.5) (end 28 9) (width 0.3) (layer \"B.Cu\") (net \"A\"))"
             THIN(12, 14, "F.Cu") THIN(25, 28, "F.Cu") VIA("30 31", "") VIA("25 15", "")
             VIA("15 15", ""), "00110001"},
        /* The box of a text on a copper layer is an area too. */
        {"(gr_text \"TEXT\" (at 15 15 0) (layer \"F.Cu\")"
             " (effects (font (size 1 1) (thickness 0.15))))"
             THIN(12, 18, "F.Cu") THIN(25, 28, "F.Cu"), "10"}
    };
    const CpDsnBoardRequest request = {NULL, {{0U, 0U}}, false};
    const CpDsnBoardRequest front = {NULL, {{1U, 0U}}, false};
    char body[TEXT_CAP / 8];
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        (void)snprintf(body, sizeof body, "%s%s", OUTLINE PAIR, cases[i].copper);
        check(stays(body, &request, cases[i].kept), cases[i].copper);
    }
    check((bool)(make(OUTLINE PAIR THIN(5, 9, "F.Cu") THIN(5, 9, "In2.Cu"))
                 && !board.job.wires[0].locked && board.job.wires[1].locked),
          "the job has the track as locked");
    check((bool)(make(OUTLINE PAIR NO_VIAS VIA("25 15", "") VIA("15 15", ""))
                 && !board.job.vias[0].locked && board.job.vias[1].locked),
          "the job has the via as locked");
    check(stays(OUTLINE PAIR THIN(5, 9, "F.Cu") THIN(5, 9, "B.Cu") VIA("25 15", ""), &front,
                "010"), "a layer that the request does not have");
}

/* Many tracks and areas with very many lines. */
static void test_much_area(uint32_t tracks, bool accepted)
{
    static char body[TEXT_CAP - 8192];
    CpText out;
    cp_text_init(&out, body, sizeof body);
    cp_text_add(&out, OUTLINE PAIR);
    for (uint32_t i = 0U; i < 8U; ++i) {
        cp_text_add(&out, "(zone (layers \"F.Cu\") (hatch edge 0.5) (keepout (tracks not_allowed)"
                          " (vias allowed)) (polygon (pts");
        for (uint32_t k = 0U; k < 50U; ++k) {
            cp_text_add(&out, "(arc (start 0 -500) (mid -500 0) (end 0 500))");
        }
        cp_text_add(&out, ")))");
    }
    for (uint32_t i = 0U; i < tracks; ++i) {
        cp_text_add(&out, "(segment (start 5 9) (end 9 9) (width 1) (layer \"B.Cu\") (net \"A\"))");
    }
    bool ok = make(body);
    check(accepted ? ok : (bool)(!ok && cp_text_is(error.reason, "limit_exceeded")),
          "many tracks and areas");
}

/* The result of the router has only the size, drill and layers of a via. A via that
 * has more stays, and it is a pad when its copper is not the same on all layers. */
/* The minimums of a project with this distance between holes, and a class for B*. */
#define HOLES(distance) "{\"board\":{\"design_settings\":{\"rules\":{\"min_hole_to_hole\":" distance \
    ",\"min_hole_clearance\":0.25}}},\"net_settings\":{\"meta\":{\"version\":5},\"classes\":[" \
    "{\"name\":\"Default\",\"clearance\":0.2,\"track_width\":0.2,\"via_diameter\":0.6," \
    "\"via_drill\":0.3,\"priority\":2147483647},{\"name\":\"Wide\",\"clearance\":0.5," \
    "\"via_diameter\":1.2,\"via_drill\":0.4,\"priority\":0}]," \
    "\"netclass_patterns\":[{\"netclass\":\"Wide\",\"pattern\":\"B*\"}]}}"

/* Finding A of the fourth review: the router does not know the distance between two
 * holes. Each round hole that stays has an area without vias. The router keeps a via with
 * the clearance of its net out of this area. */
static void test_hole_distance(void)
{
    static const struct {
        const char *json;
        double distance;
    } projects[] = {{HOLES("0.25"), 0.25}, {HOLES("0.5"), 0.5}, {HOLES("1.5"), 1.5}};
    static const struct {
        const char *body;
        double x;
        double y;
        /* The hole that stays, or 0. */
        double drill;
        /* The copper ring of the narrowest via that can be new, and its clearance. */
        double space;
    } cases[] = {
        {PART("20 10", "(pad \"\" np_thru_hole circle (at 0 0) (size 3 3) (drill 3)"
              " (layers \"*.Cu\"))"), 20, 10, 3, 0.35},
        {PAD("thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers \"*.Cu\") (net \"C\")"),
         20, 10, 1, 0.35},
        /* A pad of the same net. */
        {PAD("thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers \"*.Cu\") (net \"A\")"),
         20, 10, 1, 0.35},
        /* The hole is not in the middle of the copper. */
        {PAD("thru_hole oval (at 0 0) (size 4 2) (drill 0.8 (offset 1 0)) (layers \"*.Cu\")"
             " (net \"A\")"), 20, 10, 0.8, 0.35},
        {PAD("thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers \"*.Cu\")"
             " (backdrill (size 1.4) (layers \"B.Cu\" \"In2.Cu\")) (net \"C\")"), 20, 10, 1.4, 0.35},
        {PAD("thru_hole oval (at 0 0) (size 3 2) (drill oval 2 1) (layers \"*.Cu\")"), 20, 10, 0,
         0.35},
        /* KiCad compares the two sizes of an oval hole. Equal sizes are a round hole. */
        {PAD("thru_hole oval (at 0 0) (size 3 2) (drill oval 0.8 0.8) (layers \"*.Cu\")"), 20, 10,
         0.8, 0.35},
        {PAD("np_thru_hole oval (at 0 0) (size 1 1) (drill oval 1 1) (layers \"*.Cu\")"), 20, 10, 1,
         0.35},
        {PAD("thru_hole oval (at 0 0) (size 3 2) (drill oval 0.8 0.8001) (layers \"*.Cu\")"), 20, 10,
         0, 0.35},
        {PAD("smd rect (at 0 0) (size 2 2) (layers \"F.Cu\") (net \"A\")"), 20, 10, 0, 0.35},
        {VIA("9 9", "(locked yes)"), 9, 9, 0.4, 0.35},
        {VIA("9 9", ""), 9, 9, 0, 0.35},
        {GROUP_VIA GROUP("g1", "(locked yes)", VIA_ID), 9, 9, 0.4, 0.35},
        {"(via blind (at 9 9) (size 0.8) (drill 0.4) (layers \"F.Cu\" \"In1.Cu\") (net \"A\")"
         " (locked yes))", 9, 9, 0.4, 0.35},
        {"(via (at 9 9) (size 0.8) (drill 0.4) (layers \"F.Cu\" \"B.Cu\"))", 9, 9, 0.4, 0.35},
        /* This via is a pad in the job. */
        {VIA("9 9", "(remove_unused_layers yes)"), 9, 9, 0.4, 0.35},
        /* A locked via beyond the outline, and one that stays in an area without vias. */
        {VIA("9 31", "(locked yes)"), 9, 31, 0.4, 0.35},
        {NO_VIAS VIA("15 15", ""), 15, 15, 0.4, 0.35},
        /* The router can put an old via with a narrow ring at a new place. */
        {VIA("9 9", "(locked yes)") "(via (at 12 9) (size 0.5) (drill 0.3) (layers \"F.Cu\""
         " \"B.Cu\") (net \"A\"))", 9, 9, 0.4, 0.3},
        /* The class of B has a wide via and a large clearance. Only that of A counts. */
        {VIA("9 9", "(locked yes)") PART("30 20", "(pad \"1\" smd rect (at 0 0) (size 1 1)"
         " (layers \"F.Cu\") (net \"B\"))"), 9, 9, 0.4, 0.35}
    };
    char body[TEXT_CAP / 8];
    for (size_t i = 0U; i < 3U * sizeof cases / sizeof cases[0]; ++i) {
        const size_t one = i / 3U;
        const double distance = projects[i % 3U].distance;
        check(cp_dsn_rules_read(&rules, projects[i % 3U].json, strlen(projects[i % 3U].json),
                                &error), "a project with a distance between holes");
        (void)snprintf(body, sizeof body, "%s%s", OUTLINE PAIR, cases[one].body);
        check(make(body), cases[one].body);
        const int32_t width = hole_area(cases[one].x, cases[one].y);
        check((width > 0) == (cases[one].drill > 0.0), cases[one].body);
        if (width <= 0) {
            continue;
        }
        /* The area outside the old hole, and the space from the area to the hole of the new
         * via, are together the distance. An area cannot be smaller than a point. */
        const double space = (double)(width - MM(cases[one].drill)) / 2.0e6 + cases[one].space;
        check((bool)(space >= distance
                     && (width == CP_DSN_MIN_WIDTH_NM || space <= distance + 0.001)),
              cases[one].body);
    }
}

/* Lock the vias of a row again with this number of steps. Return the steps that are left. */
static bool lock_row(uint64_t steps, uint64_t *left)
{
    enum { ROW = 4, POINTS = 64 };
    CpDsnVia vias[ROW];
    CpDsnKeepout areas[ROW];
    CpBoardPoint points[POINTS];
    CpBoardRef sources[ROW];
    bool kept[ROW] = {false};
    CpDsnJob job = board.job;
    CpDsnBuild build = {0};
    if (job.via_count != (uint32_t)ROW || job.keepout_count != (uint32_t)ROW
        || job.wire_count != 0U || job.point_count > (uint32_t)POINTS) {
        check(false, "the job of the row");
        return false;
    }
    memcpy(vias, job.vias, sizeof vias);
    memcpy(areas, job.keepouts, sizeof areas);
    memcpy(points, job.points, job.point_count * sizeof points[0]);
    for (uint32_t i = 0U; i < (uint32_t)ROW; ++i) {
        vias[i].locked = false;
        sources[i] = (CpBoardRef){CP_BOARD_KIND_VIA, i};
    }
    /* The last three areas are those of the holes, with one point each. */
    job.vias = vias;
    job.keepouts = areas;
    job.points = points;
    job.keepout_count = 1U;
    job.point_count -= 3U;
    build.index = &board_index;
    build.error = &error;
    build.steps = steps;
    build.sources[CP_DSN_LIST_VIAS] = sources;
    build.kept_vias = kept;
    build.lists[CP_DSN_LIST_VIAS] = (CpDsnList){vias, ROW, ROW};
    build.lists[CP_DSN_LIST_KEEPOUTS] = (CpDsnList){areas, ROW, 1U};
    build.lists[CP_DSN_LIST_POINTS] = (CpDsnList){points, POINTS, job.point_count};
    build.minimums.hole_to_hole = MM(1);
    build.via_space = MM(0.35);
    const bool ok = cp_dsn_keep_fixed(&build, &job);
    *left = build.steps;
    check((bool)(!ok || (kept[0] && kept[1] && kept[2] && !kept[3] && vias[2].locked
                         && !vias[3].locked && job.keepout_count == (uint32_t)ROW)),
          "the vias of the row stay");
    return ok;
}

/* The search for vias near a via that stays uses the work that is left. */
static void test_near_work(void)
{
    const uint64_t enough = 100000U;
    uint64_t left = 0U;
    check(stays(OUTLINE PAIR NO_VIAS VIA("20 15", "") VIA("21.2 15", "") VIA("22.4 15", "")
                VIA("23.7 15", ""), &(CpDsnBoardRequest){NULL, {{0U, 0U}}, false}, "1110"),
          "the row of vias");
    check(lock_row(enough, &left), "sufficient work for the row");
    const uint64_t used = enough - left;
    /* Each of the four vias is compared with the lines of the first area, and then with each
     * of the three new areas. A comparison has four steps. */
    const uint64_t lines = 1U + (uint64_t)board.job.keepouts[0].shape.point_count;
    check((bool)(lines > 3U && used == 4U * 4U * (lines + 3U)), "the work for the row");
    for (uint64_t steps = 1U; steps <= used; ++steps) {
        error = (CpError){0};
        if (lock_row(steps, &left) || left != 0U || !cp_text_is(error.reason, "limit_exceeded")) {
            check(false, "too much work for the row");
            return;
        }
    }
    check((bool)(lock_row(used + 1U, &left) && left == 1U), "the work for the row is known");
}

/* A via that stays in an area closes the place of its neighbour, and so on. The last via
 * is far enough away. */
static void test_near_vias(void)
{
    static const char json[] = HOLES("1");
    const CpDsnBoardRequest request = {NULL, {{0U, 0U}}, false};
    check(cp_dsn_rules_read(&rules, json, sizeof json - 1U, &error), "a project");
    check(stays(OUTLINE PAIR NO_VIAS VIA("20 15", "") VIA("21.2 15", "") VIA("22.4 15", "")
                VIA("23.7 15", ""), &request, "1110"), "a row of vias from an area");
    check((bool)(count_areas(false) == 4U && hole_area(22.4, 15) > 0 && hole_area(23.7, 15) == 0
                 && board.job.vias[2].locked && !board.job.vias[3].locked), "the areas of the row");
    check(stays(OUTLINE PAIR NO_VIAS VIA("23.7 15", "") VIA("22.4 15", "") VIA("21.2 15", "")
                VIA("20 15", ""), &request, "0111"), "the row in the reverse order");
    check(stays(OUTLINE PAIR VIA("21.2 15", "") VIA("22.4 15", ""), &request, "00"),
          "the vias without the area");
    test_near_work();
    check(cp_dsn_rules_read(&rules, "", 0U, &error), "a new project");
}

/* Finding B of the fourth review: a tuning profile has a width for each layer, and the
 * router has one width. */
static void test_tuned(void)
{
    static const char json[] = "{\"net_settings\":{\"meta\":{\"version\":5},\"classes\":["
        "{\"name\":\"Default\",\"clearance\":0.2,\"track_width\":0.2,\"via_diameter\":0.6,"
        "\"via_drill\":0.3,\"priority\":2147483647},{\"name\":\"Z50\",\"priority\":0,"
        "\"tuning_profile\":\"P50\"}],\"netclass_patterns\":[{\"netclass\":\"Z50\","
        "\"pattern\":\"T*\"}]}}";
    static const char body[] = OUTLINE PAIR SEGMENT(5, 5, 9, 5, "")
        PART("5 20", "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"T\"))"
             "(pad \"2\" smd rect (at 9 0) (size 1 1) (layers \"F.Cu\") (net \"T\"))")
        "(segment (start 5 20) (end 9 20) (width 0.35) (layer \"F.Cu\") (net \"T\"))";
    static const bool reserved[] = {false, true};
    const CpDsnBoardRequest without = {reserved, {{0U, 0U}}, false};
    check(cp_dsn_rules_read(&rules, json, sizeof json - 1U, &error), "a project with a profile");
    check((bool)(make(body) && board.uses[0] == CP_DSN_NET_ROUTED
                 && board.uses[1] == CP_DSN_NET_TUNED && board.routed_nets == 1U
                 && !board.job.classes[board.job.nets[1].net_class].routed
                 && !board.kept_tracks[0] && board.kept_tracks[1]
                 && board.job.wires[1].locked), "a net with a tuning profile");
    check((bool)(make_with(body, &without) && board.uses[1] == CP_DSN_NET_RESERVED),
          "a reserved net with a tuning profile");
    check((bool)(cp_dsn_rules_read(&rules, "", 0U, &error) && make(body)
                 && board.uses[1] == CP_DSN_NET_ROUTED && !board.kept_tracks[1]),
          "the net without the profile");
}

/* Finding E of the fourth review: a point can be more than 2 metres away, and then a
 * product of two differences does not fit in 64 bits. Each expected value is exact. */
static void test_far_points(void)
{
    static const CpBoardPoint corner[] = {{MM(-2140), MM(2140)}, {MM(2140), MM(-2130)},
                                          {MM(2140), MM(2140)}};
    static const CpBoardPoint places[] = {{MM(2100), MM(2100)}, {MM(-2100), MM(-2100)},
                                          {MM(20), MM(20)}, {MM(-20), MM(-20)},
                                          {MM(2139), MM(-2100)}, {MM(2100), MM(-2139)}};
    const CpSesShape area = {corner, 3U, 0.0, true, true};
    for (size_t i = 0U; i < sizeof places / sizeof places[0]; ++i) {
        const CpSesShape dot = {&places[i], 1U, 0.0, false, false};
        check((bool)(cp_ses_inside(corner, 3U, places[i]) == (i % 2U == 0U)
                     && cp_ses_closer(&area, &dot, 0.0) == (i % 2U == 0U)), "a far corner");
    }
    static const char *const refused[] = {
        OUTLINE PAIR PART("-3 -3", "(pad \"1\" smd custom (at 0 0) (size 0.5 0.5)"
            " (layers \"F.Cu\") (net \"A\") (options (clearance outline) (anchor circle))"
            " (primitives (gr_poly (pts (xy -2140 2140) (xy 2140 -2130) (xy 2140 2140))"
            " (width 0) (fill yes))))"),
        OUTLINE PAIR "(gr_poly (pts (xy -2140 2140) (xy 2140 -2130) (xy 2140 2140))"
            " (stroke (width 0) (type solid)) (fill yes) (layer \"F.Cu\"))"
            PART("1900 1900", "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\")"
                 " (net \"B\"))"),
        "(gr_poly (pts (xy -999 999) (xy 999 -999) (xy 999 999)) (stroke (width 0.1)"
            " (type solid)) (fill no) (layer \"Edge.Cuts\"))" PAIR
            PART("2100 2140", "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\")"
                 " (net \"A\"))"),
        "(gr_poly (pts (xy -999 -999) (xy 999 999) (xy -999 999)) (stroke (width 0.1)"
            " (type solid)) (fill no) (layer \"Edge.Cuts\"))" PAIR
            PART("-2147 2147", "(pad \"1\" smd rect (at 0 0) (size 0.6 0.6) (layers \"F.Cu\")"
                 " (net \"A\"))")
            PART("2147 -2147", "(pad \"1\" smd rect (at 0 0) (size 0.6 0.6) (layers \"F.Cu\")"
                 " (net \"A\"))")
    };
    for (size_t i = 0U; i < sizeof refused / sizeof refused[0]; ++i) {
        check((bool)(!make(refused[i]) && error.reason[0] != '\0'), refused[i]);
    }
}

static void test_special_vias(void)
{
#define SPAN(kind, layers, more) "(via " kind " (at 9 9) (size 0.9) (drill 0.3) (layers " \
    layers ") (net \"A\") " more ")"
#define FULL "\"F.Cu\" \"B.Cu\""
    static const struct {
        const char *via;
        bool kept;
        bool pad;
    } cases[] = {
        {SPAN("", FULL, ""), false, false},
        {SPAN("blind", "\"F.Cu\" \"In1.Cu\"", ""), false, false},
        {SPAN("blind", "\"In2.Cu\" \"B.Cu\"", ""), false, false},
        {SPAN("buried", "\"In1.Cu\" \"In2.Cu\"", ""), false, false},
        {SPAN("blind", FULL, ""), true, false},
        {SPAN("micro", "\"F.Cu\" \"In1.Cu\"", ""), true, false},
        {SPAN("blind", "\"In1.Cu\" \"In2.Cu\"", ""), true, false},
        {SPAN("buried", "\"F.Cu\" \"In1.Cu\"", ""), true, false},
        {SPAN("", FULL, "(backdrill (size 0.6) (layers \"B.Cu\" \"In2.Cu\"))"), true, true},
        {SPAN("", FULL, "(remove_unused_layers yes)"), true, true},
        {SPAN("", FULL, "(remove_unused_layers yes) (keep_end_layers yes)"), true, true},
        {SPAN("", FULL, "(remove_unused_layers yes) (start_end_only yes)"), true, true},
        {SPAN("", FULL, "(padstack (mode front_inner_back) (layer \"Inner\" (size 0.9))"
              " (layer \"B.Cu\" (size 0.5)))"), true, true}
    };
    char body[TEXT_CAP / 8];
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        (void)snprintf(body, sizeof body, "%s%s", OUTLINE PAIR, cases[i].via);
        check(make(body), cases[i].via);
        check((bool)(board.kept_vias[0] == cases[i].kept
                     && board.job.pad_count == (cases[i].pad ? 3U : 2U)
                     && board.job.component_count == (cases[i].pad ? 2U : 1U)
                     && board.job.via_count == (cases[i].pad ? 0U : 1U)
                     && (cases[i].pad || board.job.vias[0].locked == cases[i].kept)),
              cases[i].via);
    }
    /* The back drill has no copper, but a hole of 0.6 mm. */
    check((bool)(make(OUTLINE PAIR SPAN("", FULL, "(backdrill (size 0.6)"
                                        " (layers \"B.Cu\" \"In2.Cu\"))"))
                 && pad_has(2U, 0U, 9.44, 9) && pad_has(2U, 1U, 9.44, 9)
                 && !pad_has(2U, 2U, 9, 9) && !pad_has(2U, 3U, 9, 9)
                 && areas_at(3U, 9.29, 9) == 1U && areas_at(3U, 9.31, 9) == 0U
                 && areas_at(1U, 9, 9) == 0U && hole_area(9, 9) > 0
                 && board.job.pads[2].net == 0U), "the back drill");
    /* The hole of a blind via ends at In2.Cu, so it does not close B.Cu. */
    check((bool)(make(OUTLINE PAIR SPAN("blind", "\"F.Cu\" \"In2.Cu\"", "(backdrill (size 0.6)"
                                        " (layers \"In2.Cu\" \"In1.Cu\"))"))
                 && board.job.pad_count == 3U && areas_at(2U, 9.29, 9) == 1U
                 && areas_at(3U, 9, 9) == 0U), "the back drill of a blind via");
    check((bool)(make(OUTLINE PAIR "(via (at 9 31) (size 0.9) (drill 0.3) (layers " FULL ")"
                      " (net \"A\") (remove_unused_layers yes))")
                 && board.uses[0] == CP_DSN_NET_PAD && board.kept_vias[0]
                 && pad_has(2U, 0U, 9, 30.6)), "a special via over the edge");
    check((bool)(make(OUTLINE PAIR "(via micro (at 9 31) (size 0.9) (drill 0.3)"
                      " (layers \"F.Cu\" \"In1.Cu\") (net \"A\"))")
                 && board.uses[0] == CP_DSN_NET_PAD && board.kept_vias[0]), "a far micro via");
}

/* The middle of an object of the board of test_sources, in mm. */
static double middle_of(CpBoardRef source)
{
    static const struct {
        CpBoardKind kind;
        double x[3];
    } objects[] = {{CP_BOARD_KIND_PAD, {32.0, 36.0, 0.0}}, {CP_BOARD_KIND_TRACK, {4.0, 16.0, 20.0}},
                   {CP_BOARD_KIND_VIA, {8.0, 12.0, 0.0}}, {CP_BOARD_KIND_ZONE, {20.0, 0.0, 0.0}},
                   {CP_BOARD_KIND_SHAPE, {0.0, 24.0, 0.0}}, {CP_BOARD_KIND_LABEL, {28.0, 0.0, 0.0}}};
    for (size_t i = 0U; i < sizeof objects / sizeof objects[0]; ++i) {
        if (objects[i].kind == source.kind && source.index < 3U) {
            return objects[i].x[source.index];
        }
    }
    return 0.0;
}

static bool is_from(CpBoardRef source, CpBoardPoint point)
{
    return (bool)(fabs((double)point.x / 1.0e6 - middle_of(source)) < 1.7);
}

/* Each pad, wire, via and area of the job names the object of the board that it comes from. All
 * objects have a different place. */
static void test_sources(void)
{
    static const char body[] = OUTLINE
        "(segment (start 3 15) (end 5 15) (width 0.2) (layer \"F.Cu\") (net \"A\"))" VIA("8 15", "")
        "(via (at 12 15) (size 0.8) (drill 0.4) (layers \"F.Cu\" \"B.Cu\") (net \"A\")"
        " (remove_unused_layers yes))"
        "(arc (start 15 15) (mid 16 14) (end 17 15) (width 0.2) (layer \"B.Cu\") (net \"A\"))"
        "(segment (start 19 40) (end 21 40) (width 0.2) (locked yes) (layer \"F.Cu\") (net \"A\"))"
        "(zone (layers \"F.Cu\") (hatch edge 0.5) (keepout (tracks not_allowed) (vias not_allowed)"
        " (pads allowed) (copperpour allowed) (footprints allowed))"
        " (polygon (pts (xy 19 14) (xy 21 14) (xy 21 16) (xy 19 16))))"
        "(gr_line (start 23 15) (end 25 15) (stroke (width 0.4) (type solid)) (layer \"F.Cu\"))"
        COPPER_TEXT("I", "28 15", "")
        PART("32 15", "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"A\"))"
                      "(pad \"2\" thru_hole circle (at 4 0) (size 2 2) (drill 1) (layers \"*.Cu\")"
                      " (net \"A\"))");
    const CpDsnJob *job = &board.job;
    uint32_t kinds = 0U;
    bool good = make(body);
    check((bool)(good && job->pad_count == 3U && job->via_count == 1U && job->wire_count > 3U),
          "the objects");
    for (uint32_t i = 0U; good && i < job->pad_count; ++i) {
        good = is_from(board.pad_sources[i], job->pads[i].position)
            && board.pad_sources[i].kind == (job->pads[i].via ? CP_BOARD_KIND_VIA
                                                              : CP_BOARD_KIND_PAD);
    }
    check(good, "the source of each pad");
    for (uint32_t i = 0U; good && i < job->wire_count; ++i) {
        good = is_from(board.wire_sources[i], job->wires[i].ends[0])
            && board.wire_sources[i].kind == CP_BOARD_KIND_TRACK;
    }
    check((bool)(good && board.via_sources[0].kind == CP_BOARD_KIND_VIA
                 && board.via_sources[0].index == 0U), "the source of each track and via");
    for (uint32_t i = 0U; good && i < job->keepout_count; ++i) {
        good = is_from(board.area_sources[i], job->points[job->keepouts[i].shape.first_point]);
        kinds |= 1U << (uint32_t)board.area_sources[i].kind;
    }
    check(good, "the source of each area");
    check(kinds == (1U << (uint32_t)CP_BOARD_KIND_PAD | 1U << (uint32_t)CP_BOARD_KIND_TRACK
                    | 1U << (uint32_t)CP_BOARD_KIND_VIA | 1U << (uint32_t)CP_BOARD_KIND_ZONE
                    | 1U << (uint32_t)CP_BOARD_KIND_SHAPE | 1U << (uint32_t)CP_BOARD_KIND_LABEL),
          "areas from each kind of object");
}

/* The number of missing connections is that of the rules check of KiCad 10.0.9. */
static void test_missing(void)
{
#define ENDS PART("5 5", "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"A\"))" \
        "(pad \"2\" thru_hole circle (at 10 0) (size 1 1) (drill 0.5) (layers \"*.Cu\") (net \"A\"))")
#define FRONT "(segment (start 5 5) (end 10 5) (width 0.2) (locked yes) (layer \"F.Cu\") (net \"A\"))"
#define BACK(start, layer) "(segment (start " start " 5) (end 15 5) (width 0.2) (locked yes)" \
        " (layer \"" layer "\") (net \"A\"))"
#define JOIN(more) "(via (at 10 5) (size 0.9) (drill 0.3) (layers \"F.Cu\" \"B.Cu\") (locked yes)" \
        " (net \"A\") " more ")"
#define STACK "(padstack (mode front_inner_back) (layer \"Inner\" (size 0.9))" \
        " (layer \"B.Cu\" (size 0.5)))"
#define UNUSED "(remove_unused_layers yes)"
#define THROUGH "(pad \"2\" thru_hole circle (at 10 0) (size 2 2) (drill 0.6) (layers \"*.Cu\")" \
        " (net \"A\") (remove_unused_layers yes))"
    static const struct {
        const char *copper;
        uint32_t missing;
    } cases[] = {
        {ENDS, 1U}, {ENDS FRONT JOIN("") BACK("10", "B.Cu"), 0U},
        {ENDS FRONT JOIN("") BACK("10.36", "B.Cu"), 0U},
        /* The copper of the via is smaller on the last layer. */
        {ENDS FRONT JOIN(STACK) BACK("10.36", "B.Cu"), 1U},
        {ENDS FRONT JOIN(STACK) BACK("10.34", "B.Cu"), 0U},
        {ENDS FRONT JOIN(STACK) BACK("10.36", "In1.Cu"), 0U},
        /* KiCad removes this copper, because the track does not touch the hole. */
        {ENDS FRONT JOIN(UNUSED) BACK("10.5", "In1.Cu"), 1U},
        {ENDS FRONT JOIN(UNUSED) BACK("10.24", "In1.Cu"), 0U},
        {ENDS FRONT JOIN("") BACK("10.5", "In1.Cu"), 0U},
        {PART("5 5", "(pad \"1\" thru_hole circle (at 0 0) (size 1 1) (drill 0.5) (layers \"*.Cu\")"
              " (net \"A\"))" THROUGH) "(segment (start 5 5) (end 14.2 5) (width 0.2) (locked yes)"
              " (layer \"In1.Cu\") (net \"A\"))", 1U},
        {PART("5 5", "(pad \"1\" thru_hole circle (at 0 0) (size 1 1) (drill 0.5) (layers \"*.Cu\")"
              " (net \"A\"))" THROUGH) "(segment (start 5 5) (end 14.7 5) (width 0.2) (locked yes)"
              " (layer \"In1.Cu\") (net \"A\"))", 0U},
        /* A track or via that touches nothing is a missing connection too. */
        {PAIR SEGMENT(5, 5, 35, 5, "(locked yes)"), 0U},
        {PAIR SEGMENT(5, 5, 35, 5, "(locked yes)") SEGMENT(10, 20, 15, 20, "(locked yes)"), 1U},
        {PAIR SEGMENT(5, 5, 35, 5, "(locked yes)") VIA("20 20", "(locked yes)"), 1U},
        {PART("5 5", "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"A\"))")
             SEGMENT(10, 20, 15, 20, "(locked yes)"), 1U}
    };
    char body[TEXT_CAP / 8];
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        CpSesResult result = {0};
        (void)snprintf(body, sizeof body, "%s%s", OUTLINE, cases[i].copper);
        check((bool)(make(body) && cp_ses_count(&board.job, &board_work, &result, &error)
                     && result.unrouted == cases[i].missing), cases[i].copper);
    }
}

/* Each group is in the next one, and the last one is locked. */
static void test_nested_groups(uint32_t groups, bool accepted)
{
    char body[TEXT_CAP / 4];
    CpText out;
    cp_text_init(&out, body, sizeof body);
    cp_text_add(&out, OUTLINE PAIR GROUP_TRACK GROUP("g0", "", TRACK_ID));
    for (uint32_t i = 1U; i <= groups; ++i) {
        cp_text_add(&out, "(group \"\" (uuid \"g");
        cp_text_uint(&out, i);
        cp_text_add(&out, i == groups ? "\") (locked yes) (members \"g" : "\") (members \"g");
        cp_text_uint(&out, i - 1U);
        cp_text_add(&out, "\"))");
    }
    bool ok = make(body);
    check(accepted ? (bool)(ok && board.job.wires[0].locked)
                   : (bool)(!ok && cp_text_is(error.reason, "limit_exceeded")),
          "groups in groups");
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
    static const bool reserved[] = {true};
    const CpDsnBoardRequest without = {reserved, {{0U, 0U}}, true};
    check((bool)(make_with(line, &without) && board.uses[0] == CP_DSN_NET_RESERVED),
          "a track over the edge of a reserved net");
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

/* Use a board with this number of inner layers. */
static void name_layers(char *out, size_t cap, uint32_t inner)
{
    CpText layers;
    cp_text_init(&layers, out, cap);
    cp_text_add(&layers, "(0 \"F.Cu\" signal) (2 \"B.Cu\" signal)");
    for (uint32_t i = 1U; i <= inner; ++i) {
        cp_text_add(&layers, " (");
        cp_text_uint(&layers, 2U * i + 2U);
        cp_text_add(&layers, " \"In");
        cp_text_uint(&layers, i);
        cp_text_add(&layers, ".Cu\" signal)");
    }
    copper_layers = out;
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
    check((bool)(make(body) && board.routed_nets == 2U && board.job.origin.x == MM(20)
                 && board.job.hole_clearance == MM(0.25)
                 && board.job.hole_to_hole == MM(0.25)
                 && board.job.classes[board.job.default_class].clearance == MM(0.2)),
          "the values of the job");
    copper_layers = "(0 \"F.Cu\" power) (2 \"B.Cu\" signal)";
    check((bool)(make(body) && board.job.layer_count == 2U
                 && board.job.routed_layers.bits[0] == 2U), "a power layer at the front");
    copper_layers = "(0 \"F.Cu\" power) (2 \"B.Cu\" power)";
    expect_reason(body, "invalid_route_layers", "a board with only power layers");
    char many[2048];
    name_layers(many, sizeof many, 30U);
    check((bool)(make(body) && board.job.layer_count == 32U
                 && board.job.routed_layers.bits[0] == 0xFFFFFFFFU), "32 layers");
    name_layers(many, sizeof many, 31U);
    expect_reason(body, "limit_exceeded", "33 layers");
    copper_layers = FOUR_LAYERS;
}

/* A board that needs too much time or space is refused, and it is not slow. */
static void test_limits(void)
{
    static char body[TEXT_CAP];
    CpText out;
    cp_text_init(&out, body, sizeof body);
    /* Each arc and each circle has 1,024 points. */
    cp_text_add(&out, EDGE_ARC(-300, 200, 200, -300, 700, 200)
                      EDGE_ARC(700, 200, 200, 700, -300, 200));
    for (uint32_t i = 0U; i < 700U; ++i) {
        cp_text_add(&out, "(gr_circle (center 200 200) (end 280 280) (width 0.1)"
                          " (layer \"Edge.Cuts\"))");
    }
    expect_reason(body, "limit_exceeded", "too many points of the outline");
    check((bool)(strstr(error.message, "too complex") != NULL), "the reason is the work");
    expect_reason(OUTLINE "(gr_line (start 1 1) (end 9 9) (stroke (width 1000.1) (type solid))"
                  " (layer \"F.Cu\"))", "limit_exceeded", "a line that is too wide");
    expect_reason(OUTLINE "(segment (start 1 1) (end 9 9) (width 1000.1) (layer \"F.Cu\"))",
                  "limit_exceeded", "a track that is too wide");
    expect_reason(OUTLINE PAD("smd oval (at 0 0) (size 2000 1000.1) (layers \"F.Cu\")"),
                  "limit_exceeded", "a pad that is too large");
    expect_reason(OUTLINE PAD("smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") (net \"A\")"
                              " (clearance 1000.1)"), "limit_exceeded", "a large clearance");
    expect_reason(OUTLINE PAD("np_thru_hole circle (at 0 0) (size 1 1) (drill 1)"
                              " (layers \"*.Cu\") (clearance 1000.1)"), "limit_exceeded",
                  "a large clearance of a hole");
    expect_reason(OUTLINE PAD("thru_hole circle (at 0 0) (size 1 1) (drill 1000.000001)"
                              " (layers \"*.Cu\") (net \"A\") (remove_unused_layers yes)"
                              " (keep_end_layers yes)"),
                  "limit_exceeded", "a hole that is too large");
    expect_reason(OUTLINE "(via (at 9 9) (size 1) (drill 1000.000001) (layers \"F.Cu\" \"B.Cu\")"
                          " (net \"A\"))", "limit_exceeded", "a via hole that is too large");
    expect_reason(OUTLINE "(via (at 9 9) (size 1000.000001) (drill 1) (layers \"F.Cu\" \"B.Cu\")"
                          " (net \"A\"))", "limit_exceeded", "a via that is too large");
    expect_reason(OUTLINE PAD("thru_hole circle (at 0 0) (size 1 1) (drill oval 1.5"
                              " -2147.483637) (layers \"*.Cu\") (remove_unused_layers yes)"),
                  "limit_exceeded", "a very large negative slot");
    /* A drill that is not possible has no hole. */
    check((bool)(make(OUTLINE PAD("np_thru_hole oval (at 0 0) (size 1 1) (drill oval"
                                  " -2147.483648 1.427) (layers \"*.Cu\")"))
                 && board.job.keepout_count == 0U), "a negative drill");
    /* The search for the next line of the outline uses the work that is left. */
    uint32_t edges[8] = {0U};
    CpDsnBuild build = {0};
    check(open_board(EDGE_LINE(0, 0, 40, 0) EDGE_LINE(40, 0, 40, 30) EDGE_LINE(40, 30, 0, 0)),
          "a board with three lines");
    build.index = &board_index;
    build.error = &error;
    build.edges = edges;
    build.steps = 7U;
    check((bool)(!cp_dsn_edges(&build) && build.steps == 0U
                 && cp_text_is(error.reason, "limit_exceeded")), "too much work for the lines");
    build.steps = 10U;
    check((bool)(cp_dsn_edges(&build) && build.steps == 1U), "sufficient work for the lines");
    /* The search for an equal via type uses the work too. */
    CpDsnViaType types[4] = {{0, {{0U, 0U}}, 0}};
    int32_t drills[4] = {0};
    build.via_types = types;
    build.drills = drills;
    build.steps = 6U;
    for (int32_t i = 1; i <= 4; ++i) {
        const CpDsnViaType type = {i, {{3U, 0U}}, 1};
        check((bool)(cp_dsn_via_type(&build, type) == (i < 4 ? (uint32_t)i - 1U : 0U)
                     && build.via_type_count == (i < 4 ? (uint32_t)i : 3U)), "a new via type");
    }
    check(build.steps == 0U, "too much work for the via types");
    /* Hostile UUIDs can have the same place in the table of the locked groups. */
    CpBoardText slots[4];
    unsigned char done[8];
    check(open_board(OUTLINE GROUP_TRACK GROUP("g1", "(locked yes)", TRACK_ID)), "a group");
    build.locked = slots;
    build.locked_slots = 4U;
    build.steps = CP_DSN_STEPS;
    check(cp_dsn_lock_groups(&build, done), "sufficient work for a group");
    const uint64_t used = CP_DSN_STEPS - build.steps;
    check((bool)(used > 3U * strlen(TRACK_ID)), "the work for a group");
    for (uint64_t steps = 1U; steps <= used; ++steps) {
        error = (CpError){0};
        build.steps = steps;
        check((bool)(!cp_dsn_lock_groups(&build, done)
                     && cp_text_is(error.reason, "limit_exceeded")), "too much work for a group");
    }
    build.steps = used + 1U;
    check((bool)(cp_dsn_lock_groups(&build, done) && build.steps == 1U), "the work is known");
    const CpBoardText uuid = board_index.tracks[0].source.uuid;
    build.steps = 4U * uuid.len;
    check((bool)(cp_dsn_in_locked_group(&build, uuid) && build.steps < 2U * uuid.len
                 && build.steps > 0U), "the work for a track");
    check((bool)(!cp_dsn_in_locked_group(&build, uuid) && build.steps == 0U),
          "too much work for a track");
    /* The vias use the work too, and they stop at the first one without work. */
    CpDsnNetUse uses[2] = {CP_DSN_NET_ROUTED, CP_DSN_NET_ROUTED};
    bool kept[2] = {false, false};
    CpDsnBuild vias = {0};
    check(open_board(OUTLINE VIA("9 9", "") VIA("12 9", "")), "a board with two vias");
    vias.index = &board_index;
    vias.error = &error;
    vias.uses = uses;
    vias.kept_vias = kept;
    vias.via_types = types;
    vias.drills = drills;
    vias.steps = 1000U;
    check((bool)(cp_dsn_tracks(&vias) && vias.lists[CP_DSN_LIST_VIAS].count == 2U
                 && vias.steps > 0U && vias.steps < 1000U), "sufficient work for the vias");
    const uint64_t for_vias = 1000U - vias.steps;
    for (uint64_t steps = 1U; steps <= for_vias; ++steps) {
        error = (CpError){0};
        vias.via_type_count = 0U;
        vias.steps = steps;
        check((bool)(!cp_dsn_tracks(&vias) && cp_text_is(error.reason, "limit_exceeded")),
              "too much work for the vias");
    }
    test_nested_groups(63U, true);
    test_nested_groups(70U, false);
}

/* Every size of the memory gives the complete job or an error. */
static void test_memory(void)
{
    static const char body[] = OUTLINE PAIR SEGMENT(5, 5, 9, 5, "") VIA("9 9", "")
        COPPER_TEXT("ABC", "20 10", "") GROUP("g1", "(locked yes)", TRACK_ID);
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
    /* An old project has no edge clearance. Then the class "Default" gives it. */
    static const char old[] = "{\"board\":{\"design_settings\":{\"rules\":"
        "{\"min_copper_edge_clearance\":-0.01}}},\"net_settings\":{\"meta\":{\"version\":4},"
        "\"classes\":[{\"name\":\"Default\",\"clearance\":0.35,\"track_width\":0.25,"
        "\"via_diameter\":0.7,\"via_drill\":0.3,\"priority\":2147483647}]}}";
    check((bool)(cp_dsn_rules_read(&rules, old, sizeof old - 1U, &error) && make(OUTLINE PAIR)
                 && board.job.edge_clearance == MM(0.35)), "a project without an edge clearance");
    check(cp_dsn_rules_read(&rules, project, sizeof project - 1U, &error), "the project again");
    /* New copper of A has 0.2 mm, but the other copper keeps the 0.4 mm of its own
     * class. Copper without a net has the class "Default". */
    static const struct {
        const char *body;
        int32_t clearance;
    } areas[] = {
        {"(gr_line (start 10 10) (end 20 10) (stroke (width 0.4) (type solid))"
         " (layer \"F.Cu\") (net \"B1\"))", MM(0.4)},
        {"(gr_line (start 10 10) (end 20 10) (stroke (width 0.4) (type solid))"
         " (layer \"F.Cu\"))", MM(0.2)},
        {"(gr_text \"A\" (at 20 10) (layer \"F.Cu\") (effects (font (size 1 1)"
         " (thickness 0.2))))", MM(0.2)},
        {PAD("smd rect (at 0 0) (size 0.0002 1) (layers \"F.Cu\") (net \"B1\")"), MM(0.4)},
        {PAD("smd rect (at 0 0) (size 0.0002 1) (layers \"F.Cu\") (net \"B1\")"
             " (clearance 0.5)"), MM(0.5)},
        {PAD("smd rect (at 0 0) (size 0.0002 1) (layers \"F.Cu\") (net \"B1\")"
             " (clearance 0.3)"), MM(0.4)},
        {"(segment (start 38 5) (end 41 5) (width 0.3) (layer \"F.Cu\") (net \"B1\")"
         " (locked yes))", MM(0.4)},
        {"(segment (start 38 5) (end 41 5) (width 0.3) (layer \"F.Cu\") (locked yes))",
         MM(0.2)},
        {"(via (at 9 31) (size 0.8) (drill 0.4) (layers \"F.Cu\" \"B.Cu\") (net \"B1\")"
         " (locked yes))", MM(0.4)},
        {PAD("thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers \"*.Cu\") (net \"B1\")"
             " (backdrill (size 1.4) (layers \"B.Cu\" \"In2.Cu\"))"), MM(0.4)},
        {"(via (at 9 9) (size 0.8) (drill 0.4) (layers \"F.Cu\" \"B.Cu\") (net \"B1\")"
         " (backdrill (size 0.6) (layers \"B.Cu\" \"In2.Cu\")))", MM(0.4)},
        {PAD("np_thru_hole circle (at 0 0) (size 3 3) (drill 3) (layers \"*.Cu\")"), MM(0.2)}
    };
    for (size_t i = 0U; i < sizeof areas / sizeof areas[0]; ++i) {
        char one[TEXT_CAP / 8];
        (void)snprintf(one, sizeof one, "%s%s", OUTLINE PAIR, areas[i].body);
        check((bool)(make(one) && count_areas(true) > 0U), areas[i].body);
        for (uint32_t k = 0U; k < board.job.keepout_count; ++k) {
            /* The area for a hole has the clearance of the new via. */
            const CpDsnKeepout *area = &board.job.keepouts[k];
            check(area->clearance == (area->tracks ? areas[i].clearance : 0), areas[i].body);
        }
    }
    /* The hole is 0.4 mm outside the copper, and it needs the clearance of the class. */
    check((bool)(make(OUTLINE PAD("thru_hole rect (at 0 0) (size 1.6 1.2)"
                                  " (drill 1 (offset 0.5 0)) (layers \"*.Cu\") (net \"B1\")"))
                 && board.job.pads[0].clearance == MM(0.8)), "the hole of a pad in a net class");
    /* An area with the clearance 0 is not copper. So copper of a class with the clearance 0
     * has a very small one. */
    static const char zero[] = "{\"net_settings\":{\"meta\":{\"version\":4},\"classes\":["
        "{\"name\":\"Default\",\"clearance\":0,\"track_width\":0.25,\"via_diameter\":0.7,"
        "\"via_drill\":0.3,\"priority\":2147483647}]}}";
    check((bool)(cp_dsn_rules_read(&rules, zero, sizeof zero - 1U, &error)
                 && make(OUTLINE PAIR "(gr_line (start 10 10) (end 20 10) (stroke (width 0.4)"
                         " (type solid)) (layer \"F.Cu\"))")
                 && count_areas(true) == 1U && board.job.keepouts[0].clearance == 100),
          "copper in a class with the clearance 0");
    check(cp_dsn_rules_read(&rules, "", 0U, &error), "a new project");
}

/* ---- The seventh review ------------------------------------------------ */

/* One new track of the net "E", and all locked tracks of the board. The router has no part
 * in this. */
typedef struct {
    double from[2];
    double to[2];
    CpBoardLayer layer;
} NewTrack;

static bool add_track(const char *body, const NewTrack *track, CpSesResult *result)
{
    static CpSesWire wires[ITEMS];
    static CpSesVia vias[ITEMS];
    static unsigned char places[1];
    CpRouterSession session = {wires, ITEMS, 0U, vias, ITEMS, 0U, places, 1U, 0U, 0U};
    if (!make(body)) {
        return false;
    }
    const uint32_t net = cp_board_net_find(&board_index, "E");
    for (uint32_t i = 0U; i < board.job.wire_count; ++i) {
        const CpDsnWire *wire = &board.job.wires[i];
        wires[session.wire_count++] = (CpSesWire){{wire->ends[0], wire->ends[1]}, wire->net,
            wire->width, 1U, wire->layer, wire->locked, false, false};
    }
    wires[session.wire_count++] = (CpSesWire){
        {{MM(track->from[0]), MM(track->from[1])}, {MM(track->to[0]), MM(track->to[1])}}, net,
        board.job.classes[board.job.nets[net].net_class].width, 2U, track->layer, false, false, false};
    return cp_ses_check(&board.job, &session, &board_work, result, &error);
}

#define ALL_REMOVED "(remove_unused_layers yes) (keep_end_layers no)"
#define RING_PAD(at, net) PART(at, "(pad \"1\" thru_hole circle (at 0 0) (size 2 2) (drill 0.6)" \
    " (layers \"*.Cu\" \"*.Mask\") " net " " ALL_REMOVED ")")
#define E_PADS(x) RING_PAD(x " 10", "(net \"E\")") RING_PAD("30 10", "(net \"E\")")
#define BARE_TRACK "(segment (start 10 10) (end 7 10) (width 0.2) (locked yes) (layer \"In1.Cu\"))"
#define MASK_TRACK(more) "(segment (start 9.57 10) (end 7 10) (width 0.2) (locked yes)" \
    " (layers \"F.Cu\" \"F.Mask\") (net \"D\") " more ")" \
    "(segment (start 10 10) (end 7 12) (width 0.2) (locked yes) (layer \"B.Cu\") (net \"D\"))"

/* B1, B2 and L3: KiCad 10.0.9 reports an error for each of these routes that has a count. */
static void test_copper_back(void)
{
    static const NewTrack inner = {{11.7, 10}, {30, 10}, 1U};
    static const NewTrack later = {{12.1, 10}, {30, 10}, 1U};
    static const NewTrack front = {{11.7, 10}, {30, 10}, 0U};
    static const NewTrack apart = {{12.1, 10}, {30, 10}, 0U};
    static const NewTrack far = {{20, 10}, {30, 10}, 1U};
    static const struct {
        const char *body;
        const NewTrack *track;
        uint32_t near;
        const char *label;
    } cases[] = {
        {OUTLINE "(via (at 10 10) (size 2) (drill 0.6) (layers \"F.Cu\" \"B.Cu\") (locked yes) "
         ALL_REMOVED ")" BARE_TRACK E_PADS("11.7"), &inner, 2U, "a via without a net"},
        {OUTLINE RING_PAD("10 10", "") BARE_TRACK E_PADS("11.7"), &inner, 2U, "a pad without a net"},
        {OUTLINE RING_PAD("10 10", "") BARE_TRACK E_PADS("12.1"), &later, 2U, "such a pad at 0.1 mm"},
        {OUTLINE RING_PAD("10 10", "") E_PADS("11.7"), &inner, 0U, "such a pad without a track"},
        {"(setup (pad_to_mask_clearance 0.05))" OUTLINE RING_PAD("10 10", "(net \"D\")")
         MASK_TRACK("") E_PADS("11.7"), &front, 2U, "a contact at the solder mask"},
        {OUTLINE RING_PAD("10 10", "(net \"D\")") MASK_TRACK("(solder_mask_margin 0.05)")
         E_PADS("12.1"), &apart, 2U, "the margin of a track"},
        {OUTLINE "(via (at 20 10) (size 2) (drill 0.6) (layers \"F.Cu\" \"B.Cu\") (locked yes)"
         " (net \"E\") " ALL_REMOVED ")" E_PADS("5") AREA_FOR("allowed", "not_allowed", "allowed"),
         &far, 1U, "a via in an area without vias"},
        {OUTLINE "(via (at 20 10) (size 2) (drill 0.6) (layers \"F.Cu\" \"B.Cu\") (locked yes)"
         " (net \"E\") " ALL_REMOVED ")" E_PADS("5") AREA_FOR("allowed", "allowed", "not_allowed"),
         &far, 0U, "a via in an area without pads"},
        {OUTLINE RING_PAD("20 10", "(net \"E\")") E_PADS("5")
         AREA_FOR("allowed", "allowed", "not_allowed"), &far, 1U, "a pad in an area without pads"}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        CpSesResult result = {0};
        check((bool)(add_track(cases[i].body, cases[i].track, &result)
                     && result.near_rings == cases[i].near), cases[i].label);
    }
}

/* L1: without plating, KiCad connects only the first layer of a pad. So the copper on the other
 * layers is an open connection, and the net stays with KiCad. */
static void test_unplated(void)
{
    static const struct {
        const char *pad;
        CpDsnNetUse use;
    } cases[] = {
        {PAD("smd rect (at 0 0) (size 1 1) (layers \"F.Cu\" \"B.Cu\") (net \"A\")"), CP_DSN_NET_PAD},
        {PAD("connect rect (at 0 0) (size 1 1) (layers \"F.Cu\" \"B.Cu\") (net \"A\")"), CP_DSN_NET_PAD},
        {PAD("np_thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers \"*.Cu\") (net \"A\")"),
         CP_DSN_NET_PAD},
        {PAD("np_thru_hole oval (at 0 0) (size 2 3) (drill oval 1 2) (layers \"*.Cu\") (net \"A\")"),
         CP_DSN_NET_PAD},
        /* This pad has no copper, and KiCad needs a connection to it. */
        {PAD("np_thru_hole circle (at 0 0) (size 1 1) (drill 1) (layers \"*.Cu\") (net \"A\")"),
         CP_DSN_NET_PAD},
        {PAD("np_thru_hole circle (at 0 0) (size 1 1) (drill 1) (layers \"*.Cu\")"), CP_DSN_NET_ROUTED},
        {PAD("smd rect (at 0 0) (size 1 1) (layers \"F.Mask\") (net \"A\")"), CP_DSN_NET_ROUTED},
        {PAD("np_thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers \"F.Cu\") (net \"A\")"),
         CP_DSN_NET_ROUTED},
        {PAD("smd rect (at 0 0) (size 1 1) (layers \"B.Cu\" \"B.Mask\") (net \"A\")"), CP_DSN_NET_ROUTED},
        {PAD("thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers \"*.Cu\") (net \"A\")"),
         CP_DSN_NET_ROUTED},
        {"(arc (start 9 9) (mid 9.3 9.9) (end 9.6 9) (width 0.2) (layer \"F.Cu\") (net \"A\"))",
         CP_DSN_NET_PAD},
        /* A small arc is not permitted for half of a circle too. */
        {"(arc (start 9 9) (mid 9.3 9.3) (end 9.6 9) (width 0.2) (layer \"F.Cu\") (net \"A\"))",
         CP_DSN_NET_PAD},
        {"(arc (start 9 9) (mid 9.3 9.1) (end 9.6 9) (width 0.2) (layer \"F.Cu\") (net \"A\"))",
         CP_DSN_NET_ROUTED},
        {"(arc (start 9 9) (mid 11 14) (end 13 9) (width 0.2) (layer \"F.Cu\") (net \"A\"))",
         CP_DSN_NET_PAD},
        {"(arc (start 9 9) (mid 11 11) (end 13 9) (width 0.2) (layer \"F.Cu\") (net \"A\"))",
         CP_DSN_NET_ROUTED}
    };
    char body[TEXT_CAP / 8];
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        (void)snprintf(body, sizeof body, "%s%s", OUTLINE PAIR, cases[i].pad);
        check((bool)(make(body) && board.uses[0] == cases[i].use), cases[i].pad);
    }
}

#define CUSTOM(primitive) PAD("thru_hole custom (at 0 0) (size 2 2) (drill 1) (layers \"*.Cu\")" \
    " (net \"A\") " ALL_REMOVED " (options (clearance outline) (anchor circle)) (primitives " primitive ")")

/* L2: KiCad does not see each contact of a circle, an arc or a curve in a custom pad. */
static void test_vague_pads(void)
{
    static const struct {
        const char *body;
        bool vague;
    } cases[] = {
        {OUTLINE CUSTOM("(gr_circle (center 0 0) (end 1.6 0) (width 1) (fill no))"), true},
        {OUTLINE CUSTOM("(gr_circle (center 0 0) (end 1.6 0) (width 0) (fill yes))"), true},
        {OUTLINE CUSTOM("(gr_arc (start -1 0) (mid 0 1) (end 1 0) (width 0.3))"), true},
        {OUTLINE CUSTOM("(gr_curve (pts (xy 0 0) (xy 2 0) (xy 2 2) (xy 0 2)) (width 0.3))"), true},
        {OUTLINE CUSTOM("(gr_line (start 0 0) (end 2 0) (width 0.3))"), false},
        {OUTLINE CUSTOM("(gr_poly (pts (xy 0 0) (xy 2 0) (xy 2 2)) (width 0) (fill yes))"), false},
        {OUTLINE CUSTOM("(gr_circle (center 0 0) (end 1.6 0) (width 1) (fill no))")
         PART("30 20", "(pad \"1\" thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers \"*.Cu\"))"),
         false}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        check((bool)(make(cases[i].body)
                     && board.job.pads[board.job.pad_count - 1U].vague == cases[i].vague), cases[i].body);
    }
    /* A pad that is an area makes the margin larger. */
    check((bool)(make(OUTLINE PAD("smd custom (at 0 0) (size 0.0002 0.0002) (layers \"F.Cu\")"
                                  " (options (clearance outline) (anchor rect)) (primitives"
                                  " (gr_circle (center 1 0) (end 1.5 0) (width 0.0002) (fill no)))"))
                 && board.job.pad_count == 0U && board.job.contact_margin >= MM(1)),
          "an area with a circle");
}

/* L4 of the eighth review: the area of a back drill contains all copper of the pad, on each side of
 * a pad with an offset. The far corner of the copper is at 1.5 mm and 1 mm. */
static void test_drill_side(void)
{
    static const char *const offsets[] = {"0.5 0", "-0.5 0", "0 0.5", "0 -0.5"};
    for (size_t i = 0U; i < sizeof offsets / sizeof offsets[0]; ++i) {
        char body[TEXT_CAP / 8];
        (void)snprintf(body, sizeof body, "%s(drill 1 (offset %s)) (layers \"*.Cu\") (net \"A\")"
                       " (backdrill (size 1.3) (layers \"B.Cu\" \"In2.Cu\"))))",
                       OUTLINE PAIR "(footprint \"T:P\" (layer \"F.Cu\") (at 20 10)"
                       " (pad \"1\" thru_hole circle (at 0 0) (size 2 2) ", offsets[i]);
        const bool made = make(body);
        const CpDsnPad *pad = &board.job.pads[made ? board.job.pad_count - 1U : 0U];
        check((bool)(made && pad->drill.point_count == 1U && pad->drill.width >= MM(3.605)
                     && pad->drill.width <= MM(3.606)), offsets[i]);
    }
}

/* L1 of the eighth review: each line of a circle, an arc or a curve is one piece of copper. The
 * work for two pads must not grow with the third power of these pieces. Before, the usual limit
 * refused such small boards, and the first one needed more than half of it. */
static void test_rows(void)
{
    static const struct {
        const char *form;
        int pads;
        int in_row;
        /* The board needs less than this part of the usual limit. */
        uint32_t parts;
        const char *label;
    } rows[] = {
        {"(gr_curve (pts (xy 0 0) (xy 2 0) (xy 2 2) (xy 0 2)) (width 0.3))", 8, 8, 50U, "8 pads with a curve"},
        /* The work grows with the number of pads in rows. So 20 pads and a fifth of the limit are
         * stricter than 80 pads and the limit, and 72 pads stricter than 290. */
        {"(gr_circle (center 0 0) (end 1.6 0) (width 0.3) (fill no))", 20, 10, 5U, "20 pads with a circle"},
        {"(gr_arc (start -1 0) (mid 0 1) (end 1 0) (width 0.3))", 72, 36, 5U, "72 pads with an arc"}
    };
    enum { USUAL_LIMIT = 1073741824 };
    static char body[TEXT_CAP];
    static CpSesWire wires[ITEMS];
    static CpSesVia vias[ITEMS];
    static unsigned char places[1];
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        CpRouterSession session = {wires, ITEMS, 0U, vias, ITEMS, 0U, places, 1U, 0U, 0U};
        CpSesWork some = board_work;
        int used = snprintf(body, sizeof body, "%s", "(gr_rect (start 0 0) (end 380 80) (stroke"
                            " (width 0.1) (type solid)) (fill no) (layer \"Edge.Cuts\"))");
        for (int k = 0; k < rows[i].pads && used > 0 && used < (int)sizeof body; ++k) {
            used += snprintf(&body[used], sizeof body - (size_t)used,
                             "(footprint \"T:P\" (layer \"F.Cu\") (at %.2f %.2f) (pad \"1\" thru_hole"
                             " custom (at 0 0) (size 1.2 1.2) (drill 0.8) (layers \"*.Cu\") (net \"N%d\") "
                             ALL_REMOVED " (options (anchor circle)) (primitives %s)))",
                             3.0 + 2.54 * (k % rows[i].in_row), 3.0 + 2.54 * (k / rows[i].in_row), k % 5,
                             rows[i].form);
        }
        some.steps = (uint64_t)USUAL_LIMIT / rows[i].parts;
        check((bool)(used < (int)sizeof body && make(body)
                     && board.job.pad_count == (uint32_t)rows[i].pads && board.job.pads[0].vague
                     && board.job.pads[0].removes), "a board with rows of pads");
        check(cp_ses_trial(&board.job, &session, &some, &error), rows[i].label);
    }
}

/* Each solder mask margin of the board, and the areas that can connect copper. */
static void test_contact_values(void)
{
#define SMALL_PAD(more) "(pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\") " more ")"
    static const struct {
        const char *body;
        double margin;
    } margins[] = {
        {OUTLINE PAIR, 0.0},
        {"(setup (pad_to_mask_clearance 0.05))" OUTLINE PAIR, 0.05},
        {"(setup (pad_to_mask_clearance -0.05))" OUTLINE PAIR, 0.0},
        {"(setup (pad_to_mask_clearance 0.05))" OUTLINE PART("9 9", SMALL_PAD("(solder_mask_margin 0.07)")),
         0.07},
        {"(setup (pad_to_mask_clearance 0.05))" OUTLINE PART("9 9", SMALL_PAD("(solder_mask_margin 0.03)")),
         0.05},
        {OUTLINE PART("9 9", "(solder_mask_margin 0.08) " SMALL_PAD("")), 0.08},
        {OUTLINE PAIR SEGMENT(9, 9, 12, 9, "(solder_mask_margin 0.09)"), 0.09},
        {OUTLINE PAIR "(gr_line (start 10 10) (end 20 10) (stroke (width 0.4) (type solid))"
         " (layer \"F.Cu\") (solder_mask_margin 0.11))", 0.11}
    };
    for (size_t i = 0U; i < sizeof margins / sizeof margins[0]; ++i) {
        check((bool)(make(margins[i].body)
                     && board.job.contact_margin == MM(margins[i].margin)), margins[i].body);
    }
    static const struct {
        const char *body;
        uint32_t net;
        uint64_t span;
        const char *label;
    } areas[] = {
        {OUTLINE PAIR "(gr_line (start 10 10) (end 20 10) (stroke (width 0.4) (type solid))"
         " (layer \"B.Cu\") (net \"A\"))", 0U, 8U, "a line of a net"},
        {OUTLINE PAIR "(gr_line (start 10 10) (end 20 10) (stroke (width 0.4) (type solid))"
         " (layer \"F.Cu\"))", CP_BOARD_NONE, 1U, "a line without a net"},
        {OUTLINE PAIR "(gr_text \"T\" (at 20 10) (layer \"B.Cu\") (effects (font (size 1 1)"
         " (thickness 0.2)) (justify mirror)))", CP_BOARD_NONE, 8U, "a text"},
        {OUTLINE PAIR "(segment (start 41 5) (end 38 5) (width 0.2) (locked yes) (layer \"B.Cu\")"
         " (net \"A\"))", 0U, 8U, "a track over the edge"},
        {OUTLINE PAIR VIA("9 31", "(locked yes)"), 0U, 15U, "a via over the edge"},
        {OUTLINE PAIR PAD("np_thru_hole circle (at 0 0) (size 1 1) (drill 1) (layers \"*.Cu\")"),
         CP_BOARD_NONE, 15U, "a hole"},
        {OUTLINE PAIR PAD("smd rect (at 0 0) (size 0.0002 1) (layers \"F.Cu\") (net \"A\")"), 0U, 1U,
         "a pad that is an area"},
        /* The record of the pad connects, and not the hole of the back drill. */
        {OUTLINE PAIR PAD("thru_hole circle (at 0 0) (size 2 2) (drill 1) (layers \"*.Cu\")"
                          " (net \"A\") (backdrill (size 1.3) (layers \"B.Cu\" \"In2.Cu\"))"), 0U, 0U,
         "the hole of a back drill"}
    };
    for (size_t i = 0U; i < sizeof areas / sizeof areas[0]; ++i) {
        const CpDsnKeepout *area = board.job.keepouts;
        const bool made = make(areas[i].body);
        for (area = board.job.keepouts; made && area->clearance == 0
             && area + 1 < board.job.keepouts + board.job.keepout_count; ++area) {
            /* The areas for vias are first. */
        }
        check((bool)(made && board.job.keepout_count > 0U && area->clearance > 0
                     && area->net == areas[i].net && area->span.bits[0] == areas[i].span), areas[i].label);
    }
    check((bool)(board.job.bare_net == board.job.net_count - 1U), "the net of copper without a net");
    /* The distance between the ends of an arc of more than half of a circle. */
    check((bool)(make(OUTLINE PAIR "(arc (start 9 9) (mid 11 14) (end 13 9) (width 0.2) (layer \"F.Cu\")"
                      " (net \"A\"))") && board.job.wires[0].arc && board.job.wires[0].opening >= MM(4)
                 && board.job.wires[0].opening <= MM(4) + 2), "a large arc");
    check((bool)(board.job.wire_count > 2U && !board.job.wires[0].follows && board.job.wires[1].follows
                 && board.job.wires[board.job.wire_count - 1U].follows), "the parts of an arc");
    check((bool)(make(OUTLINE PAIR "(arc (start 9 9) (mid 11 9.5) (end 13 9) (width 0.2) (layer \"F.Cu\")"
                      " (net \"A\"))") && board.job.wires[0].arc && board.job.wires[0].opening == 0),
          "a small arc");
    /* Its parts over the edge are areas, so the margin of the job has this distance. */
    check((bool)(make(OUTLINE PAIR "(arc (start 38 9) (mid 43 11) (end 38 13) (width 0.2) (layer \"F.Cu\")"
                      " (net \"A\"))") && board.job.keepout_count > 0U && board.job.contact_margin >= MM(4)
                 && board.job.contact_margin <= MM(4) + 2), "a large arc over the edge");
    check((bool)(make(OUTLINE PAIR SEGMENT(9, 9, 12, 9, "")) && board.job.wires[0].opening == 0), "a track");
}

/* The router does not get an area that is only for pads. */
static void test_pad_areas(void)
{
    static char out[TEXT_CAP];
    static uint32_t links[ITEMS];
    CpDsnWork work = {links, ITEMS};
    CpText file;
    check((bool)(make(OUTLINE PAIR AREA_FOR("allowed", "allowed", "not_allowed"))
                 && board.job.keepout_count == 1U && board.job.keepouts[0].pads
                 && !board.job.keepouts[0].tracks && !board.job.keepouts[0].vias), "an area for pads");
    cp_text_init(&file, out, sizeof out);
    check((bool)(cp_dsn_write(&board.job, &work, &file, &error) && strstr(out, "keepout a0") == NULL),
          "the design file without this area");
    check((bool)(make(OUTLINE PAIR AREA_FOR("not_allowed", "allowed", "not_allowed"))
                 && board.job.keepouts[0].pads && board.job.keepouts[0].tracks), "an area for both");
}

/* The job says if the project has custom rules, and the result of the check repeats it. */
static void test_custom_rules(void)
{
    CpSesResult count = {0};
    check((bool)(make(OUTLINE PAIR) && board.job.custom_rules == CP_DSN_CUSTOM_UNKNOWN), "no answer");
    cp_dsn_rules_custom(&rules, "(rule x)", 8U);
    check((bool)(make(OUTLINE PAIR) && board.job.custom_rules == CP_DSN_CUSTOM_NOT_USED
                 && cp_ses_count(&board.job, &board_work, &count, &error)
                 && count.custom_rules == CP_DSN_CUSTOM_NOT_USED), "custom rules of the project");
    CpSesResult result = {0};
    check((bool)(add_track(OUTLINE PAIR PART("9 20", "(pad \"1\" smd rect (at 0 0) (size 1 1)"
                                             " (layers \"F.Cu\") (net \"E\"))"),
                           &(NewTrack){{9, 20}, {12, 20}, 0U}, &result)
                 && result.custom_rules == CP_DSN_CUSTOM_NOT_USED), "custom rules in the result");
    cp_dsn_rules_custom(&rules, NULL, 0U);
    check((bool)(make(OUTLINE PAIR) && board.job.custom_rules == CP_DSN_CUSTOM_NONE), "no custom rules");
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

/* With the argument "limit", only the test that uses the complete limit of the work runs. */
int main(int argc, char **argv)
{
    check(cp_dsn_rules_read(&rules, "", 0U, &error), "the values of a new project");
    if (argc > 1) {
        check((bool)(argc == 2 && strcmp(argv[1], "limit") == 0), "the argument");
        test_touching_limit();
        (void)printf("%s: %d failures, the limit of the work\n", failures == 0 ? "PASS" : "FAIL", failures);
        return failures == 0 ? 0 : 1;
    }
    test_outlines();
    test_padstacks();
    test_arcs();
    test_clearances();
    test_holes();
    test_positions();
    test_edges();
    test_bad_edges();
    test_zones();
    test_ring_values();
    test_copper_back();
    test_unplated();
    test_vague_pads();
    test_drill_side();
    test_rows();
    test_contact_values();
    test_pad_areas();
    test_drawings();
    test_touching_drawings();
    test_curve_error();
    test_long_curves();
    test_large_arcs();
    test_texts();
    test_copper_on_pads();
    test_no_connection();
    test_tracks();
    test_groups();
    test_kept();
    test_not_replaced();
    test_hole_distance();
    test_near_vias();
    test_tuned();
    test_far_points();
    test_special_vias();
    test_sources();
    test_missing();
    test_much_area(1U, true);
    test_much_area(700U, false);
    test_far_tracks();
    test_requests();
    test_limits();
    test_memory();
    test_classes();
    test_file();
    test_custom_rules();
    (void)printf("%s: %d failures\n", failures == 0 ? "PASS" : "FAIL", failures);
    return failures == 0 ? 0 : 1;
}
