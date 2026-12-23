/* Unit tests of the router session reader and check (R1), and of the design
 * file for the router.
 * Usage: copperline-session-tests <router-fixtures-directory>
 * freerouting-2.6.0.ses is the session that Freerouting 2.6.0 made from
 * copperline.dsn. Each bad session is a small change of it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/dsn_write.h"
#include "../src/ses_check.h"
#include "../src/ses_geom.h"
#include "../src/ses_read.h"
#include "../src/text.h"
#include "test_ses_job.h"

enum {
    TEXT_CAP = 65536,
    SES_CAP = 256,
    ITEM_CAP = 1024
};

static int failures = 0;
static char original[TEXT_CAP];
static char changed[TEXT_CAP];
static char design[TEXT_CAP];
static CpSesWire wires[SES_CAP];
static CpSesVia vias[SES_CAP];
static unsigned char components[SES_CAP];
static CpSesItem items[ITEM_CAP];
static uint32_t order[ITEM_CAP];
static uint32_t open_nets[SES_CAP];
static uint32_t links[ITEM_CAP];
static CpSession session;
static CpSesResult result;
static CpError error;
static const CpSesWork work = {items, order, ITEM_CAP, open_nets, SES_CAP};

static void check(bool ok, const char *label)
{
    if (!ok) {
        failures++;
        printf("FAIL %s (reason %s: %s)\n", label, error.reason, error.message);
    }
}

static void reset(void)
{
    const CpSession empty = {wires, SES_CAP, 0U, vias, SES_CAP, 0U,
                             components, SES_CAP, 0U, 0U};
    session = empty;
    cp_error_clear(&error);
}

static bool load(const char *dir, const char *name, char *text)
{
    char path[1024];
    int written = snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *file = written > 0 && (size_t)written < sizeof path ? fopen(path, "rb") : NULL;
    if (file == NULL) {
        return false;
    }
    size_t raw = fread(text, 1U, TEXT_CAP - 1U, file);
    size_t len = 0U;
    /* A checkout on Windows can have CRLF line ends. */
    for (size_t i = 0U; i < raw; ++i) {
        if (text[i] != '\r') {
            text[len] = text[i];
            len++;
        }
    }
    text[len] = '\0';
    return (bool)(fclose(file) == 0 && len > 0U);
}

/* Copy text and change its first "from" after "after" to "to". */
static void change(const char *text, const char *after, const char *from,
                   const char *to)
{
    const char *start = strstr(text, after);
    const char *at = start == NULL ? NULL : strstr(start, from);
    if (at == NULL) {
        printf("FAIL the session does not have '%s' after '%s'\n", from, after);
        exit(1);
    }
    int written = snprintf(changed, sizeof changed, "%.*s%s%s", (int)(at - text), text,
                           to, at + strlen(from));
    if (written < 0 || (size_t)written >= sizeof changed) {
        exit(1);
    }
}

static bool accepted(const CpDsnJob *job, const char *text)
{
    reset();
    return (bool)(cp_ses_read(text, strlen(text), job, &session, &error)
                  && cp_ses_check(job, &session, &work, &result, &error));
}

static void expect_refused(const char *reason, const char *label)
{
    CpDsnJob job = test_job();
    bool ok = accepted(&job, changed);
    check((bool)(!ok && error.status == CP_STATUS_TOOL
                 && cp_text_is(error.category, "router_session")
                 && cp_text_is(error.reason, reason)), label);
}

static void expect_change(const char *after, const char *from, const char *to,
                          const char *reason)
{
    change(original, after, from, to);
    expect_refused(reason, to[0] == '\0' ? from : to);
}

static void test_design(void)
{
    CpDsnJob job = test_job();
    CpDsnWork space = {links, ITEM_CAP};
    CpText out;
    check(cp_dsn_job_check(&job, &error), "the test job is valid");
    cp_text_init(&out, changed, sizeof changed);
    check(cp_dsn_write(&job, &space, &out, &error), "write the design file");
    check(strcmp(changed, design) == 0, "the design file is equal to the fixture");
    /* A short buffer never gives a part of a file. */
    for (size_t cap = 1U; cap < strlen(design); cap += 37U) {
        cp_text_init(&out, changed, cap);
        check((bool)(!cp_dsn_write(&job, &space, &out, &error)
                     && cp_text_is(error.reason, "limit_exceeded")), "short buffer");
    }
    space.capacity = 19U;
    check(!cp_dsn_write(&job, &space, &out, &error), "short links");
    check((bool)(cp_dsn_grid(50) == 1 && cp_dsn_grid(-50) == -1 && cp_dsn_grid(49) == 0
                 && cp_dsn_grid(-149) == -1), "the grid rounds in the same way for both signs");
}

static void test_accepted(void)
{
    CpDsnJob job = test_job();
    check(accepted(&job, original), "the session of Freerouting is accepted");
    check((bool)(result.connections == 3U && result.unrouted == 0U), "all nets are complete");
    check((bool)(result.wires == 9U && result.vias == 4U), "number of new tracks and vias");
    uint32_t fixed = 0U;
    for (uint32_t i = 0U; i < session.wire_count; ++i) {
        fixed += session.wires[i].fixed ? 1U : 0U;
        check((bool)!(session.wires[i].fixed && session.wires[i].added),
              "a locked track is not new");
        check((bool)(session.wires[i].net != 3U || session.wires[i].fixed),
              "no new track on the sensitive net");
    }
    /* Four locked tracks, and one from the end of a track to the pad centre. */
    check(fixed == 5U, "number of locked tracks");
    check((bool)(cp_ses_count(&job, &work, &result, &error) && result.connections == 3U
                 && result.unrouted == 3U), "missing connections before the router");
}

/* R1: a session that moves a locked track or via. */
static void test_locked(void)
{
    expect_change("(net n3", "100000 -120000", "100000 -121000", "session_locked");
    expect_change("(net n3", "100000 -120000", "100000 -120003", "session_locked");
    expect_change("(net n3", "4004", "4104", "session_locked");
    expect_change("(net n3", "path l0", "path l2", "session_locked");
    expect_change("(net n3", "via v1 130001", "via v1 130101", "session_locked");
    expect_change("(net n3", "via v1", "via v0", "session_locked");
    expect_change("(net n3", "\n          (type protect)", "", "session_locked");
    expect_change("(net n1", "70000 -101000\n          )\n          (type protect)",
                  "69000 -101000\n          )\n          (type protect)", "session_locked");
    /* A longer locked track, and new copper with the mark of a locked track. */
    expect_change("(net n1", "70000 -101000\n          )\n          (type protect)",
                  "90000 -101000\n          )\n          (type protect)", "session_locked");
    expect_change("(net n3", "(net n3", "(net n3 (wire (path l2 4003 130001 -130001"
                  " 210000 -130001) (type protect))", "session_locked");
    expect_change("(net n1", "(via v0 70000 -101000", "(via v0 70000 -101000 (type protect)",
                  "session_locked");
    /* All copper of the net is missing, or the router did nothing. */
    expect_change("(net n2", "(net n3", "(net n1", "session_locked");
    change(original, "", original, "(session x (base_design copperline)"
        " (placement (resolution um 10) (component i0 (place c0 0 0 front 0))"
        " (component i1 (place c1 0 0 front 0))) (routes (resolution um 10) (network_out)))");
    expect_refused("session_locked", "empty session");
    /* New copper on a locked track or via of a different net. */
    expect_change("(net n0", "194000 -150000\n            94000 -50000",
                  "210000 -134000\n            110000 -134000\n            110000 -110000"
                  "\n            94000 -50000", "session_locked");
    expect_change("(net n2", "(via v0 58267 -150000", "(via v0 130001 -130001",
                  "session_locked");
    check((bool)(session.line > 0U && session.net == 2U), "the position of the problem");
}

/* The router can join and split locked tracks. That is not a change. */
static void test_same_locked(void)
{
    CpDsnJob job = test_job();
    static const char one[] = "(wire\n          (path l0 4004\n            100000 -120000\n"
        "            120000 -120000\n          )\n          (type protect)\n        )\n";
    change(original, "(net n3", one, "");
    expect_refused("session_locked", "a missing locked track");
    change(original, "(net n3", one, "(wire (path l0 4004 120000 -120000 110000 -120000)"
           " (type protect)) (wire (path l0 4004 100000 -120000 110000 -120000) (type fix))");
    check(accepted(&job, changed), "a split locked track");
    check((bool)(result.wires == 9U && result.unrouted == 0U), "a split track is not new");
    change(original, "(net n3", one, "(wire (path l0 4004 120000 -120000 110000 -120000)"
           " (type protect)) (wire (path l0 4004 100000 -120000 109000 -120000) (type fix))");
    expect_refused("session_locked", "a gap in a locked track");
    /* Join the first two tracks. */
    change(original, "(net n3", one, "");
    memmove(design, changed, strlen(changed) + 1U);
    change(design, "(net n3", "70005 -120000\n            100000 -120000",
           "70005 -120000\n            120000 -120000");
    check(accepted(&job, changed), "two locked tracks in one");
    check(result.wires == 9U, "a joined track is not new");
    /* Decimal values, as for a connection to a diagonal track. */
    change(original, "(net n3", "130001 -130001\n          )",
           "125000.250000000000000000000000 -125000.75\n            130001 -130001\n          )");
    check(accepted(&job, changed), "a locked track with a rounded point");
}

/* R1: a session that changes a net. */
static void test_nets(void)
{
    expect_change("(net n2", "(net n2", "(net n9", "session_net");
    expect_change("(net n2", "(net n2", "(net n02", "session_net");
    expect_change("(net n2", "(net n2", "(net GND", "session_net");
    /* n2 gets the tracks of n0: they end on the pads of n0. */
    expect_change("(net n0", "(net n0", "(net n2", "session_short");
    /* New copper on the sensitive net. */
    expect_change("(net n3", "(net n3", "(net n3 (wire (path l2 4003 130001 -130001"
                  " 210000 -130001))", "session_net");
    expect_change("(net n3", "(net n3", "(net n3 (via v0 80000 -120000)", "session_net");
    /* Two new tracks of different nets cross. */
    expect_change("(net n2", "(net n2", "(net n2 (wire (path l0 2500 150000 -90000"
                  " 150000 -120000))", "session_short");
    expect_change("(was_is", "(was_is", "(was_is (pins c0-1 c1-6)", "session_pins");
}

/* R1: a session that uses a missing layer or a layer without routing. */
static void test_layers(void)
{
    expect_change("(net n2", "path l2", "path l3", "session_layer");
    expect_change("(net n2", "path l2", "path F.Cu", "session_layer");
    expect_change("(net n2", "path l2", "path l1", "session_layer");
    check((bool)(session.net == 2U && session.line > 0U), "the position of the layer");
}

static void test_outline(void)
{
    CpDsnJob job = test_job();
    expect_change("(net n0", "194000 -150000", "194000 -150000\n 194000 -210000\n"
                  " 194000 -150000", "session_outline");
    /* The centre is on the board, but not the complete width. */
    expect_change("(net n0", "(net n0", "(net n0 (wire (path l2 2500 1000 -50000"
                  " 1000 -60000))", "session_outline");
    change(original, "(net n0", "(net n0",
           "(net n0 (wire (path l2 2500 1250 -50000 1250 -60000))");
    check(accepted(&job, changed), "a track beside the edge");
    /* The hole in the board. */
    expect_change("(net n0", "(net n0", "(net n0 (wire (path l2 2500 100000 -172000"
                  " 100000 -174000))", "session_outline");
    expect_change("(net n0", "(net n0", "(net n0 (wire (path l2 2500 80000 -175000"
                  " 120000 -175000))", "session_outline");
    expect_change("(net n0", "(net n0", "(net n0 (via v0 300000 -100000)",
                  "session_outline");
}

static void test_rules(void)
{
    expect_change("(net n1", "via v0", "via v1", "session_via");
    expect_change("(net n1", "via v0", "via v2", "session_via");
    expect_change("(net n1", "path l0 2500", "path l0 2000", "session_width");
    expect_change("(placement", "c1 0 0 front 0", "c1 0 100 front 0", "session_placement");
    expect_change("(placement", "c1 0 0 front 0", "c1 0 0 back 0", "session_placement");
    expect_change("(placement", "c1 0 0 front 0", "c1 0 0 front 90", "session_placement");
    expect_change("(placement", "c1 0 0", "c0 0 0", "session_placement");
    expect_change("(placement", "(component i1\n      (place c1 0 0 front 0)\n    )", "",
                  "session_placement");
    expect_change("(net n1", "path l0 2500\n            250000 -100000\n"
                  "            258267 -100000", "polygon l0 0 0 0 1 1 2 2",
                  "session_area");
    expect_change("(base_design", "copperline", "other", "session_design");
}

static void test_partial(void)
{
    CpDsnJob job = test_job();
    change(original, "(net n1", "(via v0 258267 -100000\n        )", "");
    check(accepted(&job, changed), "a session with a missing connection");
    check((bool)(result.connections == 3U && result.unrouted == 1U), "one missing connection");
    check((bool)(open_nets[1] == 1U && open_nets[0] == 0U && open_nets[2] == 0U),
          "the net of the missing connection");
}

static void test_syntax(void)
{
    static const char *const words[] = {
        "(resolution um 10)", "(routes", "(network_out", "(placement", "path", "wire",
        "(type protect)", "(session", "-150000"
    };
    CpDsnJob job = test_job();
    size_t len = strlen(original);
    while (len > 0U && original[len - 1U] != ')') {
        len--;
    }
    for (size_t i = 0U; i < len; ++i) {
        reset();
        if (cp_ses_read(original, i, &job, &session, &error)) {
            failures++;
            printf("FAIL a session of %lu bytes is accepted\n", (unsigned long)i);
        }
    }
    for (size_t i = 0U; i < sizeof words / sizeof words[0]; ++i) {
        change(original, "", words[i], "(unknown 1)");
        check((bool)!accepted(&job, changed), words[i]);
    }
    expect_change("(resolution", "um 10", "um 100", "session_syntax");
    expect_change("(resolution", "um 10", "mm 10", "session_syntax");
    expect_change("(net n1", "250000 -100000", "250000 -100000 7", "session_syntax");
    expect_change("(net n1", "250000 -100000", "250000 -1e5", "session_syntax");
    expect_change("(net n1", "250000 -100000", "250000 -99999999999999999999", "session_syntax");
    expect_change("(net n1", "path l0 2500", "path l0 0", "session_syntax");
    expect_change("(net n1", "path l0 2500", "path l0 -2500", "session_syntax");
    expect_change("(host_version", "\"1\"", "\"1", "session_syntax");
    expect_change("(net n3", "(type protect)", "(type route)", "session_syntax");
    int written = snprintf(changed, sizeof changed, "%s)", original);
    check((bool)(written > 0 && !accepted(&job, changed)
                 && cp_text_is(error.reason, "session_syntax")), "text after the session");
}

static void test_limits(void)
{
    CpDsnJob job = test_job();
    for (uint32_t cap = 0U; cap < 14U; ++cap) {
        reset();
        session.wire_capacity = cap;
        check((bool)(!cp_ses_read(original, strlen(original), &job, &session, &error)
                     && cp_text_is(error.reason, "session_limit")), "too many tracks");
    }
    reset();
    session.via_capacity = 4U;
    check(!cp_ses_read(original, strlen(original), &job, &session, &error), "too many vias");
    reset();
    session.component_capacity = 1U;
    check(!cp_ses_read(original, strlen(original), &job, &session, &error),
          "too many footprints");
    for (uint32_t cap = 0U; cap < 30U; cap += 7U) {
        CpSesWork small = work;
        small.item_capacity = cap;
        reset();
        check((bool)(cp_ses_read(original, strlen(original), &job, &session, &error)
                     && !cp_ses_check(&job, &session, &small, &result, &error)
                     && cp_text_is(error.reason, "session_limit")), "too much copper");
    }
}

typedef void (*JobChange)(CpDsnJob *job);
static CpDsnWire bad_wires[JOB_WIRES];
static CpDsnPad bad_pads[JOB_PADS];
static CpDsnContour bad_contours[2];
static CpBoardPoint bad_points[COUNT_OF(job_points)];

static void no_outline(CpDsnJob *job) { job->contour_count = 0U; }
static void no_layer(CpDsnJob *job) { job->layer_count = 0U; }
static void many_layers(CpDsnJob *job) { job->layer_count = 33U; }
static void unknown_layer(CpDsnJob *job) { job->routed_layers.bits[0] = 9U; }
static void no_routed_layer(CpDsnJob *job) { job->routed_layers.bits[0] = 0U; }
static void no_array(CpDsnJob *job) { job->pads = NULL; }
static void negative_edge(CpDsnJob *job) { job->edge_clearance = -1; }
static void missing_pads(CpDsnJob *job) { job->component_count = 1U; }
static void missing_class(CpDsnJob *job) { job->class_count = 1U; }
static void missing_via(CpDsnJob *job) { job->via_type_count = 1U; }
static void missing_point(CpDsnJob *job) { job->point_count--; }
static void missing_net(CpDsnJob *job) { job->net_count--; }
static void unlocked_sensitive(CpDsnJob *job) { bad_wires[0].locked = false; job->wires = bad_wires; }
static void no_width(CpDsnJob *job) { bad_wires[1].width = 0; job->wires = bad_wires; }
static void double_copper(CpDsnJob *job) { bad_pads[0].copper_count = 2U; job->pads = bad_pads; }
static void two_outlines(CpDsnJob *job) { bad_contours[1].hole = false; job->contours = bad_contours; }
static void far_point(CpDsnJob *job) { bad_points[2].x = CP_DSN_MAX_NM + 1; job->points = bad_points; }

static void test_jobs(void)
{
    static const JobChange changes[] = {
        no_outline, no_layer, many_layers, unknown_layer, no_routed_layer, no_array,
        negative_edge, missing_pads, missing_class, missing_via, missing_point,
        missing_net, unlocked_sensitive, no_width, double_copper, two_outlines, far_point
    };
    for (size_t i = 0U; i < sizeof changes / sizeof changes[0]; ++i) {
        CpDsnJob job = test_job();
        memcpy(bad_wires, job_wires, sizeof bad_wires);
        memcpy(bad_pads, job_pads, sizeof bad_pads);
        memcpy(bad_contours, job_contours, sizeof bad_contours);
        memcpy(bad_points, job_points, sizeof bad_points);
        changes[i](&job);
        cp_error_clear(&error);
        if (cp_dsn_job_check(&job, &error) || error.status != CP_STATUS_INPUT) {
            failures++;
            printf("FAIL the bad job %lu is accepted\n", (unsigned long)i);
        }
    }
}

/* Compare the distance test with points at known distances. */
static void test_geometry(void)
{
    static const CpBoardPoint square[] = {{0, 0}, {1000, 0}, {1000, 1000}, {0, 1000}};
    static const CpBoardPoint line[] = {{-3000, 2000}, {4000, 2000}};
    static const CpBoardPoint far[] = {{-CP_DSN_MAX_NM, -CP_DSN_MAX_NM},
                                       {CP_DSN_MAX_NM, CP_DSN_MAX_NM}};
    static const CpBoardPoint corner[] = {{-CP_DSN_MAX_NM, CP_DSN_MAX_NM}};
    CpSesShape area = {square, 4U, 0.0, true, true};
    CpSesShape track = {line, 2U, 100.0, false, false};
    CpSesShape diagonal = {far, 2U, 0.0, false, false};
    CpSesShape point = {corner, 1U, 0.0, false, false};
    check((bool)(!cp_ses_closer(&area, &track, 900.0) && cp_ses_closer(&area, &track, 901.0)
                 && cp_ses_closer(&track, &area, 901.0)), "a line beside a square");
    check((bool)(!cp_ses_closer(&diagonal, &point, 1414213561.0)
                 && cp_ses_closer(&diagonal, &point, 1414213563.0)), "the largest distance");
    for (int32_t y = -500; y <= 1500; y += 250) {
        for (int32_t x = -500; x <= 1500; x += 250) {
            CpBoardPoint at = {x, y};
            CpSesShape disc = {&at, 1U, 0.0, false, false};
            bool inside = (bool)(x >= 0 && x <= 1000 && y >= 0 && y <= 1000);
            check(cp_ses_inside(square, 4U, at) == inside, "a point and a square");
            check(cp_ses_closer(&disc, &area, 0.0) == inside, "a disc and a square");
        }
    }
}

int main(int argc, char **argv)
{
    if (argc != 2 || !load(argv[1], "freerouting-2.6.0.ses", original)
        || !load(argv[1], "copperline.dsn", design)) {
        printf("FAIL the router fixtures cannot be read\n");
        return 1;
    }
    test_design();
    test_accepted();
    test_locked();
    test_same_locked();
    test_nets();
    test_layers();
    test_outline();
    test_rules();
    test_partial();
    test_syntax();
    test_limits();
    test_jobs();
    test_geometry();
    printf("%s: %d failures\n", failures == 0 ? "PASS" : "FAIL", failures);
    return failures == 0 ? 0 : 1;
}
