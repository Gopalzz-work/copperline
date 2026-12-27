#ifndef COPPERLINE_TEST_SES_JOB_H
#define COPPERLINE_TEST_SES_JOB_H

/* One small board for the tests of the router adapter: 30 mm x 20 mm, three
 * copper layers, and a ground zone on the middle layer.
 *
 *   n0 pad 0 to pad 6     n1 ground, pads 1 and 5    n2 pad 2 to pad 4
 *   n3 pads 3 and 7: a sensitive net with locked tracks, not for the router
 *
 * A locked track of n1 starts beside the centre of pad 1. */
#include "../src/dsn_job.h"

enum {
    JOB_NETS = 4,
    JOB_PADS = 8,
    JOB_WIRES = 5
};

#define MM(value) ((int32_t)((value) * 1000000))
/* No hole, and a pad on the first layer. */
#define NO_HOLE {0U, 0U, 0, false}, {{1U, 0U}}, false, false, {0U, 0U, 0, false}, false, false
/* An area that connects nothing. */
#define AREA_REST false, CP_BOARD_NONE, {{0U, 0U}}
#define ROUND_PAD {{{7U, 0U}}, {4U, 1U, MM(1.5), false}, false}
#define SQUARE_PAD(first) {{{1U, 0U}}, {(first), 4U, 0, true}, false}
#define SQUARE(x, y) {MM((x) - 0.5), MM((y) - 0.5)}, {MM((x) + 0.5), MM((y) - 0.5)}, \
    {MM((x) + 0.5), MM((y) + 0.5)}, {MM((x) - 0.5), MM((y) + 0.5)}

static const CpBoardPoint job_points[] = {
    {0, 0}, {MM(30), 0}, {MM(30), MM(20)}, {0, MM(20)},
    {MM(25), MM(15)},
    SQUARE(5, 5), SQUARE(5, 10), SQUARE(5, 15), SQUARE(25, 5), SQUARE(25, 10),
    {MM(6.7005), MM(12)}, {MM(7.3005), MM(12)},
    {MM(20.7), MM(12)}, {MM(21.3), MM(12)},
    {MM(0.1), MM(0.1)}, {MM(29.9), MM(0.1)}, {MM(29.9), MM(19.9)}, {MM(0.1), MM(19.9)},
    {MM(14), MM(4)}, {MM(16), MM(4)}, {MM(16), MM(6)}, {MM(14), MM(6)},
    {MM(9), MM(17)}, {MM(11), MM(17)}, {MM(11), MM(18)}, {MM(9), MM(18)}
};

static const CpDsnClass job_classes[] = {
    {MM(0.25), MM(0.2), 0U, true},
    {400300, MM(0.3), 0U, false}
};
static const CpDsnNet job_nets[JOB_NETS] = {{0U}, {0U}, {0U}, {1U}};
static const CpDsnViaType job_via_types[] = {
    {MM(0.6), {{7U, 0U}}, MM(0.3)},
    {MM(0.8), {{7U, 0U}}, MM(0.4)}
};
static const CpDsnComponent job_components[] = {{0U, 4U}, {4U, 4U}};
static const CpDsnPad job_pads[JOB_PADS] = {
    {0U, {MM(5), MM(5)}, 0U, 1U, 0, false, NO_HOLE},
    {1U, {MM(5), MM(10)}, 1U, 1U, 0, false, NO_HOLE},
    {2U, {MM(5), MM(15)}, 2U, 1U, 0, false, NO_HOLE},
    {3U, {7000500, MM(12)}, 3U, 1U, 0, false, NO_HOLE},
    {2U, {MM(25), MM(5)}, 4U, 1U, 0, false, NO_HOLE},
    {1U, {MM(25), MM(10)}, 5U, 1U, 0, false, NO_HOLE},
    {0U, {MM(25), MM(15)}, 6U, 1U, 0, false, NO_HOLE},
    {3U, {MM(21), MM(12)}, 7U, 1U, 0, false, NO_HOLE}
};
static const CpDsnCopper job_copper[] = {
    SQUARE_PAD(5U), SQUARE_PAD(9U), SQUARE_PAD(13U),
    {{{1U, 0U}}, {25U, 2U, MM(0.8), false}, false},
    SQUARE_PAD(17U), SQUARE_PAD(21U), ROUND_PAD,
    {{{1U, 0U}}, {27U, 2U, MM(0.8), false}, false}
};
/* The last track is not locked: the router can replace it. */
static const CpDsnWire job_wires[JOB_WIRES] = {
    {{{7000500, MM(12)}, {MM(10), MM(12)}}, 3U, 400300, 0U, true, false, 0, false},
    {{{MM(10), MM(12)}, {MM(12), MM(12)}}, 3U, 400300, 0U, true, false, 0, false},
    {{{MM(12), MM(12)}, {13000060, 13000060}}, 3U, 400300, 0U, true, false, 0, false},
    {{{MM(5.2), MM(10.1)}, {MM(7), MM(10.1)}}, 1U, MM(0.25), 0U, true, false, 0, false},
    {{{MM(5), MM(15)}, {MM(9), MM(15)}}, 2U, MM(0.25), 0U, false, false, 0, false}
};
static const CpDsnVia job_vias[] = {{{13000060, 13000060}, 3U, 1U, true}};
static const CpDsnKeepout job_keepouts[] = {
    {{{1U, 0U}}, {33U, 4U, 0, true}, true, true, 0, 0, AREA_REST}
};
static const CpDsnContour job_contours[] = {{0U, 4U, false}, {37U, 4U, true}};
static const CpDsnPlane job_planes[] = {{1U, 1U, 29U, 4U, 0, CP_DSN_PLANE_JOINS}};

#define COUNT_OF(array) ((uint32_t)(sizeof(array) / sizeof((array)[0])))

static CpDsnJob test_job(void)
{
    CpDsnJob job = {
        3U, {{5U, 0U}}, {0, 0}, MM(0.5), MM(0.25), MM(0.25),
        job_classes, COUNT_OF(job_classes), 0U, job_nets, COUNT_OF(job_nets),
        job_via_types, COUNT_OF(job_via_types),
        job_components, COUNT_OF(job_components), job_pads, COUNT_OF(job_pads),
        job_copper, COUNT_OF(job_copper), job_wires, COUNT_OF(job_wires),
        job_vias, COUNT_OF(job_vias), job_keepouts, COUNT_OF(job_keepouts),
        job_contours, COUNT_OF(job_contours), job_planes, COUNT_OF(job_planes),
        job_points, COUNT_OF(job_points), false, 0, CP_BOARD_NONE,
        CP_DSN_CUSTOM_UNKNOWN
    };
    return job;
}

#endif
