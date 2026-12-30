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
static char draft[TEXT_CAP];
static CpSesWire wires[SES_CAP];
static CpSesVia vias[SES_CAP];
static unsigned char components[SES_CAP];
static CpSesItem items[ITEM_CAP];
static uint32_t order[ITEM_CAP];
static uint32_t open_nets[SES_CAP];
static uint32_t links[ITEM_CAP];
static CpRouterSession session;
static CpSesResult result;
static CpError error;
static const CpSesWork work = {items, order, ITEM_CAP, open_nets, SES_CAP, 0U};

static void check(bool ok, const char *label)
{
    if (!ok) {
        failures++;
        printf("FAIL %s (reason %s: %s)\n", label, error.reason, error.message);
    }
}

static void reset(void)
{
    const CpRouterSession empty = {wires, SES_CAP, 0U, vias, SES_CAP, 0U,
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
    CpDsnPad free_pad = job_pads[0];
    CpDsnComponent part = {0U, 1U};
    CpDsnJob empty = job;
    free_pad.net = CP_BOARD_NONE;
    empty.pads = &free_pad;
    empty.components = &part;
    empty.pad_count = empty.component_count = 1U;
    empty.class_count = empty.net_count = empty.wire_count = 0U;
    empty.via_count = empty.plane_count = 0U;
    check(cp_dsn_job_check(&empty, &error), "a job without nets and classes is valid");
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
    cp_text_init(&out, changed, sizeof changed);
    check((bool)(!cp_dsn_write(&job, &space, &out, &error)
                 && cp_text_is(error.reason, "limit_exceeded")), "short links");
    /* The router gets only the zones that connect their pads. */
    CpDsnPlane plane = job_planes[0];
    CpDsnJob other = job;
    const char *zones = strstr(design, "(plane ");
    check((bool)(zones != NULL && strstr(zones + 1, "(plane ") == NULL), "one zone");
    plane.use = CP_DSN_PLANE_PARTLY;
    other.planes = &plane;
    space.capacity = 20U;
    cp_text_init(&out, changed, sizeof changed);
    check((bool)(cp_dsn_write(&other, &space, &out, &error) && strstr(changed, "(plane ") == NULL),
          "a zone that connects no pads");
    /* Two kinds of areas, a class without a via, and an unlocked via. */
    CpDsnKeepout areas[2] = {job_keepouts[0], job_keepouts[0]};
    CpDsnVia via = job_vias[0];
    CpDsnClass classes[2];
    memcpy(classes, job_classes, sizeof classes);
    classes[1].via = CP_BOARD_NONE;
    via.net = 1U;
    via.locked = false;
    job.classes = classes;
    job.vias = &via;
    job.keepouts = areas;
    job.keepout_count = 2U;
    space.capacity = 20U;
    areas[1].vias = false;
    cp_text_init(&out, changed, sizeof changed);
    check((bool)(cp_dsn_write(&job, &space, &out, &error)
                 && strstr(changed, "    (keepout a0 (polygon l0") != NULL
                 && strstr(changed, "    (wire_keepout a1 (polygon l0") != NULL
                 && strstr(changed, "(class k1 n3 (circuit (use_layer l0 l1 l2)) (rule") != NULL
                 && strstr(changed, "(via v1 13000.1 -13000.1 (net n1))") != NULL),
          "an area without tracks, and an unlocked via");
    /* A power layer without a zone is not in the list of layers. */
    job.plane_count = 0U;
    cp_text_init(&out, changed, sizeof changed);
    check((bool)(cp_dsn_write(&job, &space, &out, &error)
                 && strstr(changed, "(use_layer l0 l1") == NULL
                 && strstr(changed, "(class k1 n3 (circuit (use_layer l0 l2)) (rule") != NULL),
          "a power layer without a zone");
    job.plane_count = test_job().plane_count;
    areas[1].vias = true;
    areas[1].tracks = false;
    cp_text_init(&out, changed, sizeof changed);
    check((bool)(cp_dsn_write(&job, &space, &out, &error)
                 && strstr(changed, "    (via_keepout a1 (polygon l0") != NULL), "an area without vias");
    check((bool)(cp_dsn_grid(50) == 1 && cp_dsn_grid(-50) == -1 && cp_dsn_grid(49) == 0
                 && cp_dsn_grid(-149) == -1), "the grid rounds in the same way for both signs");
}

static void test_accepted(void)
{
    CpDsnJob job = test_job();
    check(accepted(&job, original), "the session of Freerouting is accepted");
    check((bool)(result.connections == 3U && result.unrouted == 0U), "all nets are complete");
    check((bool)(result.wires == 9U && result.vias == 4U), "number of new tracks and vias");
    check((bool)(result.nets == 3U && result.skipped_nets == 1U), "the examined nets");
    /* Only the ground zone connects the two pads of n1. */
    check(result.by_zones == 1U, "number of connections by zones");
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
                 && result.unrouted == 3U && result.by_zones == 0U), "missing connections before the router");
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
    expect_change("(net n0", "195000 -150000\n            95000 -50000",
                  "210000 -134000\n            110000 -134000\n            110000 -110000"
                  "\n            95000 -50000", "session_locked");
    expect_change("(net n2", "(via v0 58267 -150000", "(via v0 130001 -130001",
                  "session_locked");
    check((bool)(session.line > 0U && session.net == 2U), "the position of the problem");
}

/* Copper with the mark of a locked track that is not on the board. */
static void test_false_locked(void)
{
    static const char *const added[] = {
        /* Too wide in a pad, far from the board, and a very short one. */
        "(net n3 (wire (path l0 200000 70005 -120000 72000 -120000) (type protect))",
        "(net n3 (wire (path l0 200000 900000 900000 900001 900000) (type protect))",
        "(net n3 (wire (path l1 4004 150000 -100000 150001 -100000) (type protect))",
        "(net n3 (wire (path l1 4004 110000 -120000 110001 -120000) (type protect))",
        "(net n3 (via v1 130001 -130101 (type protect))",
        "(net n3 (via v0 130001 -130001 (type protect))",
        "(net n3 (wire (path l0 4004 72000 -121000 72000 -121000) (type protect))"
    };
    for (size_t i = 0U; i < sizeof added / sizeof added[0]; ++i) {
        expect_change("(net n3", "(net n3", added[i], "session_locked");
    }
    /* A locked track and via of n3 in a different net. */
    expect_change("(net n1", "(net n1", "(net n1 (wire (path l0 4004 100000 -120000"
                  " 120000 -120000) (type protect))", "session_locked");
    expect_change("(net n1", "(net n1", "(net n1 (via v1 130001 -130001 (type protect))",
                  "session_locked");
    /* The locked via of n3 with a different type. */
    expect_change("(net n3", "(via v1", "(via v0", "session_locked");
    /* The track that ends in the pad of n2 is not locked. */
    expect_change("(net n2", "(net n2", "(net n2 (wire (path l0 2500 52000 -150000 50000 -150000)"
                  " (type protect))", "session_locked");
    /* The track to the pad centre: a wrong width, a wrong end, a wrong start. */
    expect_change("(net n1", "path l0 2500\n            52000", "path l0 5000\n            52000",
                  "session_locked");
    expect_change("(net n1", "50000 -100000\n          )\n          (type",
                  "49000 -100000\n          )\n          (type", "session_locked");
    expect_change("(net n1", "52000 -101000\n            50000",
                  "53000 -103000\n            50000", "session_locked");
}

static CpDsnWire more_wires[JOB_WIRES + 1];
static CpDsnVia more_vias[3];
static CpBoardPoint more_points[COUNT_OF(job_points) + 8U];

static CpDsnJob job_with_wire(CpDsnWire wire)
{
    CpDsnJob job = test_job();
    memcpy(more_wires, job_wires, sizeof job_wires);
    more_wires[JOB_WIRES] = wire;
    job.wires = more_wires;
    job.wire_count = (uint32_t)JOB_WIRES + 1U;
    return job;
}

static void expect_job(const CpDsnJob *job, const char *text, const char *reason,
                       const char *label)
{
    CpError problem;
    check(cp_dsn_job_check(job, &problem), label);
    bool ok = accepted(job, text);
    check(reason == NULL ? ok : (bool)(!ok && cp_text_is(error.reason, reason)), label);
}

/* Locked tracks that the session does not have. */
static void test_missing_locked(void)
{
    static const CpBoardPoint gap[] = {
        {4900000, 9900000}, {5050000, 9900000}, {5050000, 10300000}, {5150000, 10300000},
        {5150000, 9900000}, {5300000, 9900000}, {5300000, 10400000}, {4900000, 10400000}
    };
    CpDsnWire in_pad = {{{MM(5), MM(5)}, {MM(5.3), MM(5)}}, 0U, MM(0.25), 0U, true, false, 0, false};
    CpDsnWire dot = {{{MM(12), MM(8)}, {MM(12), MM(8)}}, 0U, MM(0.5), 2U, true, false, 0, false};
    CpDsnWire step = {{{MM(12), MM(8)}, {12000100, MM(8)}}, 0U, MM(0.5), 2U, true, false, 0, false};
    CpDsnJob job = job_with_wire(in_pad);
    expect_job(&job, original, "session_locked", "a missing locked track in a pad");
    job = job_with_wire(dot);
    expect_job(&job, original, NULL, "a locked track without a length");
    check(session.wires[0].added, "the session is complete");
    job = job_with_wire(step);
    expect_job(&job, original, "session_locked", "a missing short locked track");
    /* The pad has a gap between its centre and the end of the track. */
    static CpDsnCopper copper[COUNT_OF(job_copper)];
    memcpy(copper, job_copper, sizeof copper);
    memcpy(more_points, job_points, sizeof job_points);
    memcpy(more_points + COUNT_OF(job_points), gap, sizeof gap);
    job = test_job();
    copper[1].shape.first_point = COUNT_OF(job_points);
    copper[1].shape.point_count = 8U;
    job.copper = copper;
    job.points = more_points;
    job.point_count = COUNT_OF(job_points) + 8U;
    expect_job(&job, original, "session_locked", "a track across the gap of a pad");
}

/* The router returns unlocked copper with its old width, via and layer. */
static void test_unlocked(void)
{
    static const char wire[] = "(net n2 (wire (path l0 1500 50000 -150000 90000 -150000))";
    static const char via[] = "(net n2 (via v1 90000 -150000)";
    static const char power[] = "(net n2 (wire (path l1 2500 90000 -150000 90000 -160000))";
    static const char moved[] = "(net n2 (wire (path l1 2500 95000 -150000 95000 -160000))";
    CpDsnWire old = {{{MM(9), MM(15)}, {MM(9), MM(16)}}, 2U, MM(0.25), 1U, false, false, 0, false};
    CpDsnJob job = job_with_wire(old);
    memcpy(more_vias, job_vias, sizeof job_vias);
    more_vias[1] = job_vias[0];
    more_vias[1].position = more_wires[4].ends[1];
    more_vias[1].net = 2U;
    more_vias[1].locked = false;
    more_wires[4].width = MM(0.15);
    job.vias = more_vias;
    job.via_count = 2U;
    expect_change("(net n2", "(net n2", wire, "session_width");
    expect_job(&job, changed, NULL, "an old narrow track");
    /* The router can move such a track, but not give its width to another net. */
    change(original, "(net n2", "(net n2",
           "(net n2 (wire (path l0 1500 50000 -150000 90000 -151000))");
    expect_job(&job, changed, NULL, "an old narrow track at a new place");
    change(original, "(net n0", "(net n0",
           "(net n0 (wire (path l0 1500 250000 -150000 250000 -160000))");
    expect_job(&job, changed, "session_width", "the width of a different net");
    expect_change("(net n2", "(net n2", via, "session_via");
    expect_job(&job, changed, NULL, "an old via");
    expect_change("(net n2", "(net n2", power, "session_layer");
    expect_job(&job, changed, NULL, "an old track on a layer without routing");
    change(original, "(net n2", "(net n2", moved);
    expect_job(&job, changed, "session_layer", "a moved track on a layer without routing");
    /* The old via stays in an area without vias. */
    static const CpDsnKeepout area = {{{7U, 0U}}, {COUNT_OF(job_points), 1U, MM(2), false},
                                      true, true, 0, 0, AREA_REST};
    memcpy(more_points, job_points, sizeof job_points);
    more_points[COUNT_OF(job_points)] = more_vias[1].position;
    CpDsnJob closed = job;
    closed.points = more_points;
    closed.point_count++;
    closed.keepouts = &area;
    change(original, "(net n2", "(net n2", via);
    expect_job(&closed, changed, NULL, "an old via in an area without vias");
    change(original, "(net n2", "(net n2", "(net n2 (via v1 90000 -152000)");
    expect_job(&closed, changed, "session_keepout", "a moved via in an area without vias");
    change(original, "(net n1", "(net n1", "(net n1 (via v1 90000 -100000)");
    expect_job(&job, changed, "session_via", "an old via of a different net");
}

/* A track from the end of a locked track to the centre of a pad or via. */
static void test_stubs(void)
{
    static const char via[] = "(net n1 (via v1 72000 -102000 (type protect))"
        " (wire (path l0 2500 70000 -101000 72000 -102000) (type protect))";
    static const char far[] = "(net n1 (via v1 80000 -106000 (type protect))"
        " (wire (path l0 2500 70000 -101000 80000 -106000) (type protect))";
    static CpDsnViaType types[3];
    CpDsnJob job = test_job();
    memcpy(types, job_via_types, sizeof job_via_types);
    types[2] = job_via_types[0];
    more_vias[0] = job_vias[0];
    more_vias[1] = job_vias[0];
    more_vias[1].net = 1U;
    more_vias[1].position.x = MM(7.2);
    more_vias[1].position.y = MM(10.2);
    job.via_types = types;
    job.vias = more_vias;
    job.via_count = 2U;
    change(original, "(net n1", "(net n1", via);
    expect_job(&job, changed, NULL, "a track to the centre of a via");
    check((bool)(result.wires == 9U && result.vias == 4U), "that track is not new");
    types[1].layers.bits[0] = 6U;
    expect_job(&job, changed, "session_locked", "a via that is not on the layer");
    types[1].layers.bits[0] = 7U;
    more_vias[1].position.x = MM(8);
    more_vias[1].position.y = MM(10.6);
    change(original, "(net n1", "(net n1", far);
    expect_job(&job, changed, "session_locked", "a track outside the copper of a via");
    /* The same place, but a via of a different net. */
    more_vias[1].position.x = MM(7.2);
    more_vias[1].position.y = MM(10.2);
    more_vias[1].net = 0U;
    change(original, "(net n0", "(net n0", "(net n0 (via v1 72000 -102000 (type protect))");
    memcpy(draft, changed, strlen(changed) + 1U);
    change(draft, "(net n1", "(net n1",
           "(net n1 (wire (path l0 2500 70000 -101000 72000 -102000) (type protect))");
    expect_job(&job, changed, "session_locked", "a via of a different net");
    /* The pad has a different net, or no copper on the layer. */
    static CpDsnPad pads[JOB_PADS];
    static CpDsnCopper copper[COUNT_OF(job_copper)];
    memcpy(pads, job_pads, sizeof pads);
    memcpy(copper, job_copper, sizeof copper);
    job = test_job();
    pads[1].net = 0U;
    job.pads = pads;
    expect_job(&job, original, "session_locked", "a track to a pad of a different net");
    copper[1].layers.bits[0] = 4U;
    job = test_job();
    job.copper = copper;
    expect_job(&job, original, "session_locked", "a track to a pad on a different layer");
}

/* A pad with two shapes on one layer is one piece of copper. */
static void test_two_shapes(void)
{
    static const CpBoardPoint halves[] = {
        {MM(4.5), MM(9.5)}, {MM(5.1), MM(9.5)}, {MM(5.1), MM(10.5)}, {MM(4.5), MM(10.5)},
        {MM(5.1), MM(9.5)}, {MM(5.5), MM(9.5)}, {MM(5.5), MM(10.5)}, {MM(5.1), MM(10.5)}
    };
    static CpDsnPad pads[JOB_PADS];
    static CpDsnCopper copper[COUNT_OF(job_copper) + 2U];
    CpDsnJob job = test_job();
    CpDsnWork space = {links, ITEM_CAP};
    CpText out;
    memcpy(pads, job_pads, sizeof pads);
    memcpy(copper, job_copper, sizeof job_copper);
    memcpy(more_points, job_points, sizeof job_points);
    memcpy(more_points + COUNT_OF(job_points), halves, sizeof halves);
    copper[COUNT_OF(job_copper)] = job_copper[1];
    copper[COUNT_OF(job_copper)].shape.first_point = COUNT_OF(job_points) + 4U;
    copper[COUNT_OF(job_copper) + 1U] = job_copper[1];
    copper[COUNT_OF(job_copper) + 1U].shape.first_point = COUNT_OF(job_points);
    pads[1].first_copper = COUNT_OF(job_copper);
    pads[1].copper_count = 2U;
    job.pads = pads;
    job.copper = copper;
    job.copper_count = COUNT_OF(copper);
    job.points = more_points;
    job.point_count = COUNT_OF(job_points) + 8U;
    check(cp_dsn_job_check(&job, &error), "a pad with two shapes on a layer");
    cp_text_init(&out, changed, sizeof changed);
    check(cp_dsn_write(&job, &space, &out, &error), "write the design with two shapes");
    const char *first = strstr(changed, "(padstack p1 (shape (polygon l0");
    const char *second = first == NULL ? NULL : strstr(first + 20, "(shape (polygon l0");
    const char *next = strstr(changed, "(padstack p2");
    check((bool)(second != NULL && next != NULL && second < next),
          "both shapes are in the design");
    expect_job(&job, original, NULL, "a track over both shapes of a pad");
    check((bool)(result.connections == 3U && result.unrouted == 0U),
          "two shapes are one pad");
    pads[1].first_copper++;
    pads[1].copper_count = 1U;
    expect_job(&job, original, "session_locked", "a track to the missing shape of a pad");
    pads[1].first_copper--;
    check(!cp_dsn_job_check(&job, &error), "a pad position in no shape");
    pads[1].copper_count = 2U;
    copper[COUNT_OF(job_copper)].layers.bits[0] = 5U;
    check((bool)(!cp_dsn_job_check(&job, &error)
                 && cp_text_is(error.reason, "invalid_route_pad")),
          "a pad position in a shape on only one of its layers");
}

/* Two locked tracks end on the line to the same pad centre. Freerouting 2.6.0
 * returned these tracks for the pads of n2. */
static void test_two_stubs(void)
{
    static const struct {
        CpDsnWire first;
        CpDsnWire second;
        const char *tracks;
    } cases[] = {
        {{{{MM(5.4), MM(15)}, {MM(8), MM(15)}}, 2U, MM(0.25), 0U, true, false, 0, false},
         {{{MM(5.2), MM(15)}, {MM(5.2), MM(17.5)}}, 2U, MM(0.25), 0U, true, false, 0, false},
         "(net n2 (wire (path l0 2500 54000 -150000 80000 -150000) (type protect))"
         " (wire (path l0 2500 54000 -150000 50000 -150000) (type protect))"
         " (wire (path l0 2500 52000 -150000 52000 -175000) (type protect))"
         " (wire (path l0 2500 52000 -150000 50000 -150000) (type protect))"},
        {{{{MM(3), MM(15)}, {MM(4.6), MM(15)}}, 2U, MM(0.25), 0U, true, false, 0, false},
         {{{MM(4.8), MM(15)}, {MM(4.8), MM(17)}}, 2U, MM(0.25), 0U, true, false, 0, false},
         "(net n2 (wire (path l0 2500 30000 -150000 46000 -150000) (type protect))"
         " (wire (path l0 2500 50000 -150000 46000 -150000) (type protect))"
         " (wire (path l0 2500 48000 -150000 48000 -170000) (type protect))"},
        {{{{MM(5.4), MM(15.4)}, {MM(7), MM(17)}}, 2U, MM(0.25), 0U, true, false, 0, false},
         {{{MM(5.2), MM(15.2)}, {MM(5.2), MM(17.5)}}, 2U, MM(0.25), 0U, true, false, 0, false},
         "(net n2 (wire (path l0 2500 70000 -170000 50000 -150000) (type protect))"
         " (wire (path l0 2500 52000 -152000 52000 -175000) (type protect))"}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        CpDsnJob job = job_with_wire(cases[i].first);
        more_wires[4] = cases[i].second;
        change(original, "(net n2", "(net n2", cases[i].tracks);
        expect_job(&job, changed, NULL, "two tracks to one pad centre");
        check(result.wires == 9U, "those tracks are not new");
        /* The line goes past the centre. */
        more_wires[4].locked = false;
        change(original, "(net n2", "(net n2",
               "(net n2 (wire (path l0 2500 54000 -150000 47000 -150000) (type protect))");
        expect_job(&job, changed, "session_locked", "a track past the pad centre");
    }
}

/* A different track joins the short track to a pad centre: the router splits it. */
static void test_split_stub(void)
{
    static const char split[] = "(net n2"
        " (wire (path l0 2500 80000 -150000 54000 -150000) (type protect))"
        " (wire (path l0 2500 54000 -150000 52500 -150000) (type protect))"
        " (wire (path l0 2500 50000 -150000 52500 -150000) (type protect))"
        " (wire (path l0 2500 52500 -150000 52500 -152000))";
    const CpDsnWire wire = {{{MM(5.4), MM(15)}, {MM(8), MM(15)}}, 2U, MM(0.25), 0U, true, false, 0, false};
    CpDsnJob job = job_with_wire(wire);
    change(original, "(net n2", "(net n2", split);
    expect_job(&job, changed, NULL, "a split track to a pad centre");
    check(result.wires == 10U, "only the joining track is new");
    memcpy(draft, changed, strlen(changed) + 1U);
    change(draft, "(net n2", "50000 -150000 52500 -150000", "50000 -150300 52500 -150300");
    expect_job(&job, changed, "session_locked", "a part beside the line");
    change(draft, "(net n2", "50000 -150000 52500 -150000", "49000 -150000 52500 -150000");
    expect_job(&job, changed, "session_locked", "a part past the centre");
}

/* Every corner of the polygon of an oval is at most 2 % of the radius outside the
 * copper, and the middle of each side is not inside it. */
static void test_oval_shape(void)
{
    static const CpBoardPoint second[] = {
        {MM(6), MM(5)}, {MM(5), MM(6)}, {MM(5.92388), MM(5.38268)}, {MM(4.3), MM(4.3)},
        {MM(4.61732), MM(5.92388)}, {MM(5.001), MM(5)}, {MM(3.1), MM(5.1)}
    };
    CpDsnWork space = {links, ITEM_CAP};
    memcpy(more_points, job_points, sizeof job_points);
    more_points[5].x = MM(5);
    more_points[5].y = MM(5);
    for (size_t i = 0U; i < sizeof second / sizeof second[0]; ++i) {
        CpDsnCopper copper[COUNT_OF(job_copper)];
        CpDsnJob job = test_job();
        CpText out;
        memcpy(copper, job_copper, sizeof copper);
        copper[0].shape.point_count = 2U;
        copper[0].shape.width = MM(1);
        copper[0].shape.filled = false;
        more_points[6] = second[i];
        job.points = more_points;
        job.copper = copper;
        cp_text_init(&out, changed, sizeof changed);
        check((bool)(cp_dsn_job_check(&job, &error)
                     && cp_dsn_write(&job, &space, &out, &error)), "write an oval pad");
        const char *at = strstr(changed, "(padstack p0 (shape (polygon l0 0 ");
        char *end = NULL;
        CpBoardPoint corners[17];
        CpSesShape inner = {&more_points[5], 2U, MM(0.5) - 200.0, false, false};
        CpSesShape outer = {&more_points[5], 2U, MM(0.5) * 1.02 + 200.0, false, false};
        at = at == NULL ? "" : at + strlen("(padstack p0 (shape (polygon l0 0 ");
        for (size_t k = 0U; k < 17U; ++k) {
            corners[k].x = MM(5) + (int32_t)(strtod(at, &end) * 1000.0);
            corners[k].y = MM(5) - (int32_t)(strtod(end, &end) * 1000.0);
            at = end;
            CpSesShape corner = {&corners[k], 1U, 0.0, false, false};
            check((bool)(cp_ses_closer(&corner, &outer, 0.0)
                         && !cp_ses_closer(&corner, &inner, 0.0)), "a corner of an oval");
            if (k > 0U) {
                CpBoardPoint half = {(corners[k].x + corners[k - 1U].x) / 2,
                                     (corners[k].y + corners[k - 1U].y) / 2};
                CpSesShape middle = {&half, 1U, 0.0, false, false};
                check(!cp_ses_closer(&middle, &inner, 0.0), "a side of an oval");
            }
        }
        check((bool)(*at == ')' && corners[0].x == corners[16].x
                     && corners[0].y == corners[16].y), "the oval has 16 sides");
    }
}

/* An oval without a length is a disc. */
static void test_round_oval(void)
{
    CpDsnWork space = {links, ITEM_CAP};
    CpDsnCopper copper[COUNT_OF(job_copper)];
    CpDsnJob job = test_job();
    CpText out;
    memcpy(copper, job_copper, sizeof copper);
    memcpy(more_points, job_points, sizeof job_points);
    copper[0].shape.point_count = 2U;
    copper[0].shape.width = MM(1);
    copper[0].shape.filled = false;
    more_points[5] = job_pads[0].position;
    more_points[6] = job_pads[0].position;
    job.points = more_points;
    job.copper = copper;
    cp_text_init(&out, changed, sizeof changed);
    check((bool)(cp_dsn_job_check(&job, &error) && cp_dsn_write(&job, &space, &out, &error)
                 && strstr(changed, "(padstack p0 (shape (circle l0 1000 0 0))") != NULL),
          "an oval without a length");
}

/* The design file has an oval as a polygon that is a little larger. A locked
 * track that ends between both edges gets a line to the pad centre. */
static void test_oval_stub(void)
{
    static const struct {
        int32_t from;
        const char *tracks;
        const char *reason;
    } cases[] = {
        {12406000, "(net n3 (wire (path l0 4004 70005 -124060 70005 -140000) (type protect))"
         " (wire (path l0 4004 70005 -124060 70005 -120000) (type protect))", NULL},
        {12420000, "(net n3 (wire (path l0 4004 70005 -124200 70005 -140000) (type protect))"
         " (wire (path l0 4004 70005 -124200 70005 -120000) (type protect))", "session_locked"}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const CpDsnWire wire = {{{7000500, cases[i].from}, {7000500, MM(14)}},
                                3U, 400300, 0U, true, false, 0, false};
        CpDsnJob job = job_with_wire(wire);
        change(original, "(net n3", "(net n3", cases[i].tracks);
        expect_job(&job, changed, cases[i].reason, "a track beside an oval pad");
    }
}

/* One track over a row of pads, with a locked track between each two pads. */
static void test_row(void)
{
    static CpDsnCopper copper[JOB_PADS];
    static CpDsnPad pads[JOB_PADS];
    static CpDsnWire tracks[JOB_PADS - 1];
    CpDsnJob job = test_job();
    memcpy(more_points, job_points, sizeof job_points);
    for (uint32_t i = 0U; i < (uint32_t)JOB_PADS; ++i) {
        CpBoardPoint at = {MM(4) + (int32_t)i * MM(3), MM(2)};
        CpDsnCopper disc = {{{1U, 0U}}, {COUNT_OF(job_points) + i, 1U, MM(1), false}, false};
        CpDsnPad pad = {2U, at, i, 1U, 0, false, NO_HOLE};
        more_points[COUNT_OF(job_points) + i] = at;
        copper[i] = disc;
        pads[i] = pad;
    }
    for (uint32_t i = 0U; i + 1U < (uint32_t)JOB_PADS; ++i) {
        /* The last track comes first. */
        CpDsnWire track = {{pads[i].position, pads[i + 1U].position}, 2U, MM(0.25), 0U, true, false, 0, false};
        track.ends[0].x += MM(0.3);
        track.ends[1].x -= MM(0.3);
        tracks[(uint32_t)JOB_PADS - 2U - i] = track;
    }
    job.points = more_points;
    job.point_count = COUNT_OF(job_points) + (uint32_t)JOB_PADS;
    job.pads = pads;
    job.copper = copper;
    job.copper_count = (uint32_t)JOB_PADS;
    job.wires = tracks;
    job.wire_count = (uint32_t)JOB_PADS - 1U;
    job.via_count = 0U;
    CpSesWire joined = {{tracks[JOB_PADS - 2].ends[0], tracks[0].ends[1]},
                        2U, MM(0.25), 1U, 0U, true, false, false};
    reset();
    session.wires[0] = joined;
    session.wire_count = 1U;
    session.via_count = 0U;
    check(cp_dsn_job_check(&job, &error), "a row of pads");
    check(cp_ses_check(&job, &session, &work, &result, &error), "one track over a row of pads");
}

/* A track in the session at the other side of the tolerance: 0.14 micrometres. */
static void test_tolerance(void)
{
    const CpDsnWire wire = {{{MM(8), 18000060}, {MM(5), 18000060}}, 2U, MM(0.25), 0U, true, false, 0, false};
    CpDsnJob job = job_with_wire(wire);
    change(original, "(net n2", "(net n2", "(net n2 (wire (path l0 2500 80000 -180002"
           " 50000 -180002) (type protect))");
    expect_job(&job, changed, NULL, "a locked track 0.14 micrometres away");
    change(original, "(net n2", "(net n2", "(net n2 (wire (path l0 2500 80000 -180003"
           " 50000 -180003) (type protect))");
    expect_job(&job, changed, "session_locked", "a locked track 0.24 micrometres away");
}

/* The end of a track with the width of the class (0.25 mm) must be on the board
 * at each pad of a net for the router. */
static void test_edge_pads(void)
{
    static const struct {
        uint32_t pad;
        CpBoardPoint position;
        bool good;
    } cases[] = {
        {0U, {MM(0.124), MM(5)}, false}, {0U, {MM(0.126), MM(5)}, true},
        {0U, {MM(-1), MM(5)}, false}, {0U, {MM(8.9), MM(17.5)}, false},
        {0U, {MM(10), MM(17.5)}, false}, {0U, {MM(8.8), MM(17.5)}, true},
        /* A net that is not for the router. */
        {3U, {MM(0.1), MM(12)}, true}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        CpDsnPad pads[JOB_PADS];
        CpDsnJob job = test_job();
        memcpy(pads, job_pads, sizeof pads);
        pads[cases[i].pad].position = cases[i].position;
        job.pads = pads;
        bool good = cp_ses_count(&job, &work, &result, &error);
        check((bool)(good == cases[i].good
                     && (good || cp_text_is(error.reason, "invalid_route_pad"))), "an edge pad");
        /* A net with one pad needs no track. */
        pads[6].net = CP_BOARD_NONE;
        check(cp_ses_count(&job, &work, &result, &error), "an edge pad without a connection");
    }
    /* A later pad, in a class with a different width. */
    CpDsnClass classes[2] = {job_classes[0], job_classes[1]};
    CpDsnPad pads[JOB_PADS];
    CpDsnJob job = test_job();
    memcpy(pads, job_pads, sizeof pads);
    classes[1].routed = true;
    job.classes = classes;
    job.pads = pads;
    pads[7].position.x = MM(29.79);
    check(cp_ses_count(&job, &work, &result, &error), "a wide track to a pad near the edge");
    pads[7].position.x = MM(29.81);
    check((bool)(!cp_ses_count(&job, &work, &result, &error)
                 && cp_text_is(error.reason, "invalid_route_pad")), "a wide track over the edge");
}

/* As in KiCad 10.0.9, copper that overlaps other copper of its net is a connection,
 * also without the end of a track in it. The pad ends at 5.5 mm, and the track has
 * a round end of 0.125 mm. The outline of the pad has an error of 0.01 mm. */
static void test_touch(void)
{
    static const char end[] = "50000 -50000\n            58267";
    static const struct {
        const char *start;
        uint32_t missing;
    } cases[] = {
        {"54000 -50000\n            58267", 0U},
        {"55001 -50000\n            58267", 0U},
        {"56040 -50000\n            58267", 0U},
        {"56160 -50000\n            58267", 1U},
        {"56250 -50000\n            58267", 1U},
        {"57000 -50000\n            58267", 1U}
    };
    CpDsnJob job = test_job();
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        change(original, "(net n0", end, cases[i].start);
        expect_job(&job, changed, NULL, "a track that starts at the edge of its pad");
        check((bool)(result.unrouted == cases[i].missing
                     && open_nets[0] == cases[i].missing), "a track end at the edge of a pad");
    }
}

/* A pad that is only partly in a zone is connected to it. */
static void test_pad_over_zone(void)
{
    static const CpBoardPoint zone[] = {
        {MM(4.9), MM(1)}, {MM(29), MM(1)}, {MM(29), MM(19)}, {MM(4.9), MM(19)}
    };
    CpDsnPlane plane = {1U, 0U, COUNT_OF(job_points), 4U, 0, CP_DSN_PLANE_JOINS};
    CpDsnJob job = test_job();
    memcpy(more_points, job_points, sizeof job_points);
    memcpy(more_points + COUNT_OF(job_points), zone, sizeof zone);
    job.points = more_points;
    job.point_count = COUNT_OF(job_points) + 4U;
    job.planes = &plane;
    /* Without the locked track from pad 1. */
    job.wire_count = 3U;
    check((bool)(cp_ses_count(&job, &work, &result, &error) && open_nets[1] == 0U
                 && result.by_zones == 1U), "a pad at the edge of a zone");
    /* A small contact is sufficient, because KiCad must confirm the connections of zones. */
    static const double sides[2][2] = {{5.495, 29}, {4.9, 24.505}};
    for (size_t i = 0U; i < COUNT_OF(sides); ++i) {
        /* The zone is not an upright rectangle. */
        more_points[COUNT_OF(job_points)].x = MM(sides[i][0]);
        more_points[COUNT_OF(job_points) + 3U].x = MM(sides[i][0] - 0.001);
        more_points[COUNT_OF(job_points) + 1U].x = MM(sides[i][1]);
        more_points[COUNT_OF(job_points) + 2U].x = MM(sides[i][1] + 0.001);
        check((bool)(cp_ses_count(&job, &work, &result, &error) && open_nets[1] == 0U
                     && result.by_zones == 1U), "a small contact with a zone");
    }
    more_points[COUNT_OF(job_points)].x = MM(5.6);
    more_points[COUNT_OF(job_points) + 3U].x = MM(5.6);
    check((bool)(cp_ses_count(&job, &work, &result, &error) && open_nets[1] == 1U
                 && result.by_zones == 0U), "a pad beside a zone");
}

static void test_no_net(void)
{
    static CpDsnPad pads[JOB_PADS];
    CpDsnJob job = test_job();
    memcpy(pads, job_pads, sizeof pads);
    pads[3].net = CP_BOARD_NONE;
    pads[7].net = CP_BOARD_NONE;
    job.pads = pads;
    check((bool)(cp_dsn_job_check(&job, &error)
                 && cp_ses_count(&job, &work, &result, &error) && result.connections == 3U
                 && result.nets == 3U && result.skipped_nets == 0U), "pads without a net");
    pads[6].net = CP_BOARD_NONE;
    check((bool)(cp_ses_count(&job, &work, &result, &error) && result.connections == 2U
                 && result.nets == 2U), "a net with one pad has no connection");
    CpDsnWork space = {links, ITEM_CAP};
    CpText out;
    cp_text_init(&out, changed, sizeof changed);
    check((bool)(cp_dsn_write(&job, &space, &out, &error)
                 && strstr(changed, "    (net u3 (pins c0-3))\n    (net u6 (pins c1-6))\n") != NULL
                 && strstr(changed, "    (class k2 u3 u6 u7 (circuit (use_layer l0 l1 l2)) (rule"
                                    " (width 250) (clearance 200)))\n") != NULL),
          "each pad without a net has its own net");
    job.default_class = 1U;
    cp_text_init(&out, changed, sizeof changed);
    check((bool)(cp_dsn_write(&job, &space, &out, &error)
                 && strstr(changed, "    (class k2 u3 u6 u7 (circuit (use_layer l0 l1 l2)) (rule"
                                    " (width 400.3) (clearance 300)))\n") != NULL),
          "the class with the clearance of the pads without a net");
    /* The smallest values, also when they are not in the first class. */
    CpDsnClass classes[2] = {job_classes[1], job_classes[0]};
    job.classes = classes;
    cp_text_init(&out, changed, sizeof changed);
    check((bool)(cp_dsn_write(&job, &space, &out, &error)
                 && strstr(changed, "\n    (rule (width 250) (clearance 200)"
                                    " (clearance 500 (type default_edge)))\n") != NULL),
          "the rule for areas when the first class has the largest clearance");
    job.class_count = 0U;
    cp_text_init(&out, changed, sizeof changed);
    check((bool)(cp_dsn_write(&job, &space, &out, &error)
                 && strstr(changed, "class k") == NULL), "a design without net classes");
}

/* A zone that starts to the right of vias of other nets, on their layer. */
static void test_zone_edge(void)
{
    CpDsnJob job = test_job();
    memcpy(more_points, job_points, sizeof job_points);
    more_points[job_planes[0].first_point].x = 5826700;
    more_points[job_planes[0].first_point + 3U].x = 5826700;
    job.points = more_points;
    expect_job(&job, original, NULL, "a zone on vias of other nets");
    check(result.by_zones == 1U, "a connection by the smaller zone");
    more_points[job_planes[0].first_point].x = 7100000;
    more_points[job_planes[0].first_point + 3U].x = 7100000;
    expect_job(&job, original, NULL, "a zone edge in a via");
    check((bool)(result.by_zones == 1U && result.unrouted == 0U), "a via over the zone edge");
}

/* One track from the pad centre over the start of a locked track to its end. */
static void test_joined_centre(void)
{
    static const char joined[] = "(wire (path l0 2500 50000 -100000 70000 -100000)"
                                 " (type protect))";
    CpDsnJob job = job_with_wire(job_wires[0]);
    more_wires[3].ends[0].y = MM(10);
    more_wires[3].ends[1].y = MM(10);
    job.wire_count = JOB_WIRES;
    change(original, "(net n1", "(wire\n          (path l0 2500\n            52000 -101000\n"
           "            50000 -100000\n          )\n          (type protect)\n        )", joined);
    memcpy(draft, changed, strlen(changed) + 1U);
    change(draft, "(net n1", "(wire\n          (path l0 2500\n            52000 -101000\n"
           "            70000 -101000\n          )\n          (type protect)\n        )", "");
    expect_job(&job, changed, NULL, "a locked track that starts at the pad centre");
    check(result.wires == 9U, "that track is not new");
}

/* Unlocked copper is not a connection, because the router can remove it. */
static void test_count(void)
{
    CpDsnWire old = {{{MM(5), MM(5)}, {MM(25), MM(15)}}, 0U, MM(0.25), 0U, false, false, 0, false};
    CpDsnJob job = job_with_wire(old);
    memcpy(more_vias, job_vias, sizeof job_vias);
    more_vias[1] = job_vias[0];
    more_vias[1].position.x = MM(7);
    more_vias[1].position.y = MM(10.1);
    more_vias[1].net = 1U;
    more_vias[1].locked = false;
    more_vias[2] = more_vias[1];
    more_vias[2].position.x = MM(25);
    more_vias[2].position.y = MM(10);
    job.vias = more_vias;
    job.via_count = 3U;
    check((bool)(cp_ses_count(&job, &work, &result, &error) && result.connections == 3U),
          "unlocked copper is not a connection");
    more_wires[JOB_WIRES].locked = true;
    more_vias[1].locked = true;
    more_vias[2].locked = true;
    check((bool)(cp_ses_count(&job, &work, &result, &error) && result.connections == 1U
                 && result.by_zones == 1U), "locked copper is a connection");
    /* Two pieces of one pad that do not touch are one pad. */
    static CpDsnCopper copper[COUNT_OF(job_copper) + 2U];
    static CpDsnPad pads[JOB_PADS];
    memcpy(copper, job_copper, sizeof job_copper);
    memcpy(pads, job_pads, sizeof pads);
    copper[COUNT_OF(job_copper)] = job_copper[2];
    copper[COUNT_OF(job_copper) + 1U] = job_copper[2];
    copper[COUNT_OF(job_copper) + 1U].layers.bits[0] = 4U;
    pads[2].first_copper = COUNT_OF(job_copper);
    pads[2].copper_count = 2U;
    job = test_job();
    job.copper = copper;
    job.copper_count = COUNT_OF(job_copper) + 2U;
    job.pads = pads;
    check((bool)(cp_dsn_job_check(&job, &error)
                 && cp_ses_count(&job, &work, &result, &error)
                 && result.connections == 3U), "a pad with two pieces of copper");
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
    memcpy(draft, changed, strlen(changed) + 1U);
    change(draft, "(net n3", "70005 -120000\n            100000 -120000",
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

/* The router can draw a track in the zone of its own net on a power layer. Such a
 * track is not used, and the missing connections are counted without it. */
static void test_zone_tracks(void)
{
    static const char wire[] =
        "(net n1 (wire (path l1 2500 50000 -150000 90000 -151000))";
    static const char narrow[] = "(net n1 (wire (path l1 1 50000 -150000 90000 -151000))";
    CpDsnJob job = test_job();
    expect_job(&job, original, NULL, "the session without a track in a zone");
    const CpSesResult before = result;
    check(before.zone_tracks == 0U, "no track in a zone");
    change(original, "(net n1", "(net n1", wire);
    expect_job(&job, changed, NULL, "a track in the zone of its net");
    check((bool)(result.zone_tracks == 1U && result.outside == 0U
                 && result.wires == before.wires && result.vias == before.vias
                 && result.unrouted == before.unrouted && result.by_zones == before.by_zones),
          "the counts are without the track in the zone");
    uint32_t used = 0U;
    for (uint32_t i = 0U; i < session.wire_count; ++i) {
        used += session.wires[i].added ? 1U : 0U;
        check((bool)!(session.wires[i].added && session.wires[i].layer == 1U),
              "the track in the zone is not used");
    }
    check(used == result.wires, "the number of used tracks");
    change(original, "(net n1", "(net n1", narrow);
    expect_job(&job, changed, NULL, "a narrow track in the zone of its net");
    /* The zone is not of this net, or not on this layer. */
    expect_change("(net n0", "(net n0",
                  "(net n0 (wire (path l1 2500 50000 -150000 90000 -151000))", "session_layer");
    CpDsnPlane plane = job_planes[0];
    plane.layer = 2U;
    job.planes = &plane;
    change(original, "(net n1", "(net n1", wire);
    expect_job(&job, changed, "session_layer", "a power layer without a zone of the net");
}

/* Copper over the edge refuses the session, or only that copper is not used. */
static void expect_outside(const char *replacement, uint32_t outside, const char *label)
{
    CpDsnJob job = test_job();
    change(original, "(net n0", "(net n0", replacement);
    expect_job(&job, changed, outside > 0U ? "session_outline" : NULL, label);
    job.drop_outside = true;
    expect_job(&job, changed, NULL, label);
    check(result.outside == outside, label);
    uint32_t used = 0U;
    for (uint32_t i = 0U; i < session.wire_count; ++i) {
        used += session.wires[i].added ? 1U : 0U;
    }
    check(used == result.wires, label);
    used = 0U;
    for (uint32_t i = 0U; i < session.via_count; ++i) {
        used += session.vias[i].added ? 1U : 0U;
    }
    /* Other copper of the session touches nothing, so it is a missing connection. */
    check((bool)(used == result.vias && result.unrouted == (result.outside == 0U ? 1U : 0U)),
          label);
}

static void test_outline(void)
{
    CpDsnJob job = test_job();
    /* The only track between the pads of n0 leaves the board and returns. */
    change(original, "(net n0", "195000 -150000", "195000 -150000\n 195000 -210000\n"
           " 185000 -210000\n 185000 -150000");
    expect_job(&job, changed, "session_outline", "a track that leaves the board is refused");
    check((bool)(session.net == 0U && session.line > 0U), "the position of the track");
    job.drop_outside = true;
    expect_job(&job, changed, NULL, "a track that leaves the board");
    check((bool)(result.outside == 3U && result.unrouted == 1U && open_nets[0] == 1U),
          "the net has a missing connection");
    /* The centre is on the board, but not the complete width. */
    expect_outside("(net n0 (wire (path l2 2500 1000 -50000 1000 -60000))", 1U,
                   "a track over the edge");
    expect_outside("(net n0 (wire (path l2 2500 1250 -50000 1250 -60000))", 0U,
                   "a track beside the edge");
    expect_outside("(net n0 (wire (path l2 2500 1249 -50000 1249 -60000))", 0U,
                   "a track over the edge by the tolerance");
    expect_outside("(net n0 (wire (path l2 2500 1246 -50000 1246 -60000))", 1U,
                   "a track over the edge by more");
    /* The hole in the board. */
    expect_outside("(net n0 (wire (path l2 2500 100000 -172000 100000 -174000))", 1U,
                   "a track in a hole");
    expect_outside("(net n0 (wire (path l2 2500 80000 -175000 120000 -175000))", 1U,
                   "a track over a hole");
    expect_outside("(net n0 (via v0 300000 -100000)", 1U, "a via at the edge");
    /* Such copper must obey the other rules too. */
    expect_change("(net n2", "(net n2", "(net n2 (via v1 300000 -100000)", "session_via");
}

/* Freerouting ignores a track that has an end beyond the box of the outline. */
static void test_far_tracks(void)
{
    static const CpBoardPoint places[] = {
        {0, MM(10)}, {-100, MM(10)}, {MM(30) + 100, MM(10)}, {MM(3), -100},
        {MM(3), MM(20) + 100}
    };
    for (size_t i = 0U; i < sizeof places / sizeof places[0]; ++i) {
        CpDsnWire wire = {{{MM(3), MM(10)}, places[i]}, 0U, MM(0.25), 0U, true, false, 0, false};
        CpDsnJob job = job_with_wire(wire);
        check(cp_dsn_job_check(&job, &error) == (i == 0U), "the end of a locked track");
        more_wires[JOB_WIRES].ends[0] = places[i];
        more_wires[JOB_WIRES].ends[1].x = MM(3);
        more_wires[JOB_WIRES].ends[1].y = MM(10);
        check(cp_dsn_job_check(&job, &error) == (i == 0U), "the start of a locked track");
        job = test_job();
        memcpy(more_vias, job_vias, sizeof job_vias);
        more_vias[0].position = places[i];
        job.vias = more_vias;
        check(cp_dsn_job_check(&job, &error) == (i == 0U), "a locked via");
    }
}

static void test_keepouts(void)
{
    static const char track[] = "(net n2 (wire (path l0 2500 145000 -45000 155000 -45000))";
    static const char other_layer[] =
        "(net n2 (wire (path l2 2500 145000 -45000 155000 -45000))";
    static const char via[] = "(net n2 (via v0 150000 -45000)";
    CpDsnKeepout area = job_keepouts[0];
    CpDsnJob job = test_job();
    job.keepouts = &area;
    expect_change("(net n2", "(net n2", track, "session_keepout");
    area.tracks = false;
    expect_job(&job, changed, NULL, "a track in an area without vias");
    expect_change("(net n2", "(net n2", via, "session_keepout");
    expect_job(&job, changed, "session_keepout", "a via in an area without vias");
    area.tracks = true;
    area.vias = false;
    expect_job(&job, changed, NULL, "a via in an area without tracks");
    change(original, "(net n2", "(net n2", other_layer);
    expect_job(&job, changed, NULL, "a track on a different layer than the area");
}

/* The zero point of the design file can be far from the zero point of the board. */
/* A track can go over an area where it is completely in a pad of its net. */
static void test_area_on_pad(void)
{
    static const struct {
        const char *net;
        CpBoardPoint line[2];
        int32_t clearance;
        const char *reason;
    } cases[] = {
        /* The round pad has a radius of 0.75 mm, and the track is 0.25 mm wide. */
        {"(net n0 (wire (path l0 2500 250000 -150000 280000 -150000))",
         {{MM(25.4), MM(14.5)}, {MM(25.4), MM(15.5)}}, MM(0.2), NULL},
        {"(net n0 (wire (path l0 2500 280000 -150000 250000 -150000))",
         {{MM(25.4), MM(14.5)}, {MM(25.4), MM(15.5)}}, MM(0.2), NULL},
        {"(net n0 (wire (path l0 2500 250000 -150000 254000 -150000))",
         {{MM(25.4), MM(14.5)}, {MM(25.4), MM(15.5)}}, MM(0.2), NULL},
        /* The area leaves the pad at a different place than the track. */
        {"(net n0 (wire (path l0 2500 250000 -150000 280000 -150000))",
         {{MM(25), MM(14.9)}, {MM(20), MM(12)}}, MM(0.2), NULL},
        {"(net n0 (wire (path l0 2500 250000 -150000 280000 -150000))",
         {{MM(25.4), MM(14.5)}, {MM(25.4), MM(15.5)}}, 0, "session_keepout"},
        {"(net n0 (wire (path l0 2500 250000 -150000 280000 -150000))",
         {{MM(25.7), MM(14.5)}, {MM(25.7), MM(15.5)}}, MM(0.2), "session_keepout"},
        {"(net n0 (wire (path l0 2500 250000 -150000 280000 -150000))",
         {{MM(26.5), MM(14.5)}, {MM(26.5), MM(15.5)}}, MM(0.2), "session_keepout"},
        {"(net n0 (via v0 250000 -150000)",
         {{MM(25.1), MM(14.5)}, {MM(25.1), MM(15.5)}}, MM(0.2), "session_keepout"},
        /* A pad with four corners, and from pad to pad. */
        {"(net n0 (wire (path l0 2500 50000 -50000 80000 -50000))",
         {{MM(5.2), MM(4.7)}, {MM(5.2), MM(5.3)}}, MM(0.2), NULL},
        {"(net n0 (wire (path l0 2500 50000 -50000 80000 -50000))",
         {{MM(5.45), MM(4.7)}, {MM(5.45), MM(5.3)}}, MM(0.2), "session_keepout"},
        /* The pad has a different net. */
        {"(net n2 (wire (path l0 2500 50000 -50000 80000 -50000))",
         {{MM(5.2), MM(4.7)}, {MM(5.2), MM(5.3)}}, MM(0.2), "session_keepout"}
    };
    memcpy(more_points, job_points, sizeof job_points);
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const CpDsnKeepout area = {{{1U, 0U}}, {COUNT_OF(job_points), 2U, MM(0.1), false},
                                   true, true, cases[i].clearance, 0, AREA_REST};
        CpDsnJob job = test_job();
        more_points[COUNT_OF(job_points)] = cases[i].line[0];
        more_points[COUNT_OF(job_points) + 1U] = cases[i].line[1];
        job.points = more_points;
        job.point_count += 2U;
        job.keepouts = &area;
        const char from[] = {'(', 'n', 'e', 't', ' ', 'n', cases[i].net[6], '\0'};
        change(original, from, from, cases[i].net);
        expect_job(&job, changed, cases[i].reason, cases[i].net);
    }
}

static void test_origin(void)
{
    static CpBoardPoint points[COUNT_OF(job_points)];
    static CpDsnPad pads[JOB_PADS];
    static CpDsnVia via[1];
    const int32_t right = MM(-900);
    const int32_t down = MM(700);
    CpDsnJob job = job_with_wire(job_wires[0]);
    CpDsnWork space = {links, ITEM_CAP};
    CpText out;
    memcpy(points, job_points, sizeof points);
    memcpy(pads, job_pads, sizeof pads);
    memcpy(via, job_vias, sizeof via);
    for (size_t i = 0U; i < sizeof points / sizeof points[0]; ++i) {
        points[i].x += right;
        points[i].y += down;
    }
    for (size_t i = 0U; i < (size_t)JOB_PADS; ++i) {
        pads[i].position.x += right;
        pads[i].position.y += down;
    }
    for (size_t i = 0U; i < 2U * (size_t)JOB_WIRES; ++i) {
        more_wires[i / 2U].ends[i % 2U].x += right;
        more_wires[i / 2U].ends[i % 2U].y += down;
    }
    via[0].position.x += right;
    via[0].position.y += down;
    job.wire_count = JOB_WIRES;
    job.points = points;
    job.pads = pads;
    job.vias = via;
    check(!cp_dsn_job_check(&job, &error), "a board far from its origin");
    job.origin.x = right;
    job.origin.y = down;
    expect_job(&job, original, NULL, "a session with a different origin");
    check((bool)(session.wires[0].ends[0].x == MM(-875) && session.wires[0].ends[0].y == MM(710)),
          "the place of a track");
    cp_text_init(&out, changed, sizeof changed);
    check((bool)(cp_dsn_write(&job, &space, &out, &error) && strcmp(changed, design) == 0),
          "the same design file");
    change(original, "(net n1", "250000 -100000", "-9000000 -100000");
    expect_job(&job, changed, "session_syntax", "a point too far from the board");
}

static uint32_t line_of(const char *text, const char *part)
{
    const char *end = strstr(text, part);
    uint32_t line = 1U;
    for (const char *at = text; end != NULL && at < end; ++at) {
        line += *at == '\n' ? 1U : 0U;
    }
    return line;
}

/* The numbers and the lines of a session. */
static void test_values(void)
{
    CpDsnJob job = test_job();
    change(original, "(net n0", "195000 -150000", "195000.256 -150000.254");
    check(accepted(&job, changed), "a session with fractions");
    bool found = false;
    for (uint32_t i = 0U; i < session.wire_count; ++i) {
        const CpBoardPoint *end = &session.wires[i].ends[1];
        found = (bool)(found || (end->x == 19500026 && end->y == 15000025
            && session.wires[i].line == line_of(changed, "195000.256")));
    }
    check(found, "a rounded point and its line");
    expect_change("(net n2", "path l2", "path l9", "session_layer");
    check(session.line == line_of(changed, "path l9"), "the line of a wrong layer");
    expect_change("(placement", "(was_is", "(placement (resolution um 10)"
                  " (component i0 (place c0 0 0 front 0)) (component i1 (place c1 0 0 front 0)))"
                  " (was_is", "session_syntax");
    expect_change("(network_out", "(network_out", "(network_out ) (network_out",
                  "session_syntax");
    change(original, "(placement", "(place c0", "(place c7");
    memcpy(draft, changed, strlen(changed) + 1U);
    change(draft, "(placement", "(place c1", "(place c0");
    memcpy(draft, changed, strlen(changed) + 1U);
    change(draft, "(placement", "(place c7", "(place c1");
    expect_refused("session_placement", "two footprints at the place of each other");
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
    expect_change("(placement", "(component i1\n      (place c1", "(component i0\n      (place c0 0 0 front 0)\n    )\n"
                  "    (component i1\n      (place c1",
                  "session_placement");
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
    CpSesWork small = work;
    small.open_capacity = (uint32_t)JOB_NETS - 1U;
    check((bool)(!cp_ses_count(&job, &small, &result, &error)
                 && error.status == CP_STATUS_INPUT
                 && cp_text_is(error.reason, "limit_exceeded")), "too many nets");
}

/* Finding C of the fourth review: KiCad removes the copper of a pad on a layer where
 * nothing connects to it. An old track of a different net can be there. A new one cannot,
 * because KiCad gives the pad its copper again when a track of its net comes. */
static void test_unused_copper(void)
{
    static const struct {
        const char *session;
        /* The place and width of an unlocked track of the board. A width of 0 is none. */
        double x;
        double width;
        bool unused;
        const char *reason;
    } cases[] = {
        /* The pad has a radius of 0.75 mm at x = 25 mm, and its hole has 0.2 mm. */
        {"(net n2 (wire (path l2 2500 255500 -140000 255500 -160000))", 0, 0, true,
         "session_short"},
        {"(net n2 (wire (path l2 2500 255500 -140000 255500 -160000))", 25.55, 0.25, true, NULL},
        {"(net n2 (wire (path l2 2500 255500 -160000 255500 -140000))", 25.5501, 0.25, true, NULL},
        {"(net n2 (wire (path l2 2500 255500 -145000 255500 -150000))", 25.55, 0.25, true, NULL},
        /* The old track is at a different place, or it has a different width. */
        {"(net n2 (wire (path l2 2500 255500 -140000 255500 -160000))", 25.551, 0.25, true,
         "session_short"},
        {"(net n2 (wire (path l2 2500 255500 -140000 255500 -160000))", 25.55, 0.3, true,
         "session_short"},
        {"(net n2 (wire (path l2 2500 255500 -140000 255500 -161000))", 25.55, 0.25, true,
         "session_short"},
        /* The copper that KiCad does not remove. */
        {"(net n2 (wire (path l2 2500 255500 -140000 255500 -160000))", 25.55, 0.25, false,
         "session_short"},
        /* The track touches the hole. */
        {"(net n2 (wire (path l2 2500 252500 -140000 252500 -160000))", 25.25, 0.25, true,
         "session_short"},
        {"(net n2 (wire (path l2 2500 252500 -140000 252500 -160000))", 0, 0, true,
         "session_short"},
        /* The track is beside the pad. */
        {"(net n2 (wire (path l2 2500 259500 -140000 259500 -160000))", 0, 0, true, NULL},
        /* The board has an unlocked via at 25.65 mm, and one at 9 mm. */
        {"(net n2 (via v2 256500 -150000)", 0, 0, true, NULL},
        {"(net n2 (via v2 256500 -150010)", 0, 0, true, "session_short"},
        {"(net n2 (via v2 256500 -150000)", 0, 0, false, "session_short"}
    };
    static CpDsnCopper copper[COUNT_OF(job_copper) + 2U];
    static CpDsnPad pads[JOB_PADS];
    static CpDsnVia old_vias[3];
    static CpDsnWire old_wires[JOB_WIRES + 1];
    static const CpDsnViaType types[] = {
        {MM(0.6), {{7U, 0U}}, MM(0.3)}, {MM(0.8), {{7U, 0U}}, MM(0.4)}, {MM(0.6), {{4U, 0U}}, MM(0.3)}
    };
    memcpy(copper, job_copper, sizeof job_copper);
    memcpy(pads, job_pads, sizeof pads);
    memcpy(old_wires, job_wires, sizeof job_wires);
    copper[COUNT_OF(job_copper)] = job_copper[6];
    copper[COUNT_OF(job_copper)].layers.bits[0] = 1U;
    copper[COUNT_OF(job_copper) + 1U] = job_copper[6];
    copper[COUNT_OF(job_copper) + 1U].layers.bits[0] = 4U;
    pads[6].first_copper = COUNT_OF(job_copper);
    pads[6].copper_count = 2U;
    pads[6].hole = job_copper[6].shape;
    pads[6].hole.width = MM(0.4);
    old_vias[0] = job_vias[0];
    old_vias[1] = (CpDsnVia){{MM(25.65), MM(15)}, 2U, 2U, false};
    old_vias[2] = (CpDsnVia){{MM(9), MM(15)}, 2U, 2U, false};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        CpDsnJob job = test_job();
        const int32_t x = MM(cases[i].x);
        const CpDsnWire old = {{{x, MM(14)}, {x, MM(16)}}, 2U, MM(cases[i].width), 2U, false, false, 0, false};
        copper[COUNT_OF(job_copper) + 1U].hole_only = cases[i].unused;
        old_wires[JOB_WIRES] = old;
        job.copper = copper;
        job.copper_count = COUNT_OF(copper);
        job.pads = pads;
        job.vias = old_vias;
        job.via_count = 3U;
        job.via_types = types;
        job.via_type_count = 3U;
        job.wires = old_wires;
        job.wire_count = (uint32_t)JOB_WIRES + (cases[i].width > 0.0 ? 1U : 0U);
        change(original, "(net n2", "(net n2", cases[i].session);
        expect_job(&job, changed, cases[i].reason, cases[i].session);
    }
}

/* ---- Copper that comes back, and new vias ------------------------------ */

typedef enum { NO_COPPER = 0, LOCKED, OLD, NEW } Source;

/* A track, or a via when both ends are equal. LOCKED and OLD copper is on the board and in
 * the session. NEW copper is only in the session. */
typedef struct {
    Source source;
    uint32_t net;
    double ends[4];
    double width;
    CpBoardLayer layer;
} Extra;

enum { EXTRAS = 3, SPARE_POINTS = 12, EXTRA_LINE = 77 };

static CpDsnWire extra_wires[JOB_WIRES + EXTRAS];
static CpDsnVia extra_vias[1 + EXTRAS];
static CpBoardPoint extra_points[COUNT_OF(job_points) + SPARE_POINTS];
static CpDsnCopper ring_copper[COUNT_OF(job_copper) + 4U];
static CpDsnPad ring_pads[JOB_PADS];
/* The line of the extra track that is an arc, and the opening of the first one. */
static uint32_t arc_line;
/* The line of the track that is the next part of this arc. */
static uint32_t arc_next;
/* Each extra track is an arc. */
static bool both_arcs;
static int32_t arc_opening;

static void add_extra(CpDsnJob *job, const Extra *extra, uint32_t line)
{
    const CpBoardPoint from = {MM(extra->ends[0]), MM(extra->ends[1])};
    const CpBoardPoint to = {MM(extra->ends[2]), MM(extra->ends[3])};
    const bool via = (bool)(from.x == to.x && from.y == to.y);
    const uint32_t type = extra->width > 0.7 ? 1U : 0U;
    if (extra->source == NO_COPPER) {
        return;
    }
    if (via) {
        extra_vias[job->via_count] = (CpDsnVia){from, extra->net, type, extra->source == LOCKED};
        job->via_count += extra->source == NEW ? 0U : 1U;
        session.vias[session.via_count] = (CpSesVia){from, extra->net, type, line,
                                                     extra->source == LOCKED, false, false};
        session.via_count++;
    } else {
        extra_wires[job->wire_count] = (CpDsnWire){{from, to}, extra->net, MM(extra->width),
                                                   extra->layer, extra->source == LOCKED,
                                                   (bool)(line == arc_line || line == arc_next || both_arcs),
                                                   line == (uint32_t)EXTRA_LINE ? arc_opening : 0,
                                                   (bool)(line == arc_next)};
        job->wire_count += extra->source == NEW ? 0U : 1U;
        session.wires[session.wire_count] = (CpSesWire){{from, to}, extra->net, MM(extra->width),
            line, extra->layer, extra->source == LOCKED, false, false};
        session.wire_count++;
    }
}

/* Read the session of Freerouting, and add the copper to the session and to the board. */
static bool with_extras(CpDsnJob *job, const Extra extras[EXTRAS])
{
    memcpy(extra_wires, job_wires, sizeof job_wires);
    memcpy(extra_vias, job_vias, sizeof job_vias);
    reset();
    check(cp_ses_read(original, strlen(original), job, &session, &error), "the session");
    job->wires = extra_wires;
    job->vias = extra_vias;
    for (size_t i = 0U; i < (size_t)EXTRAS; ++i) {
        add_extra(job, &extras[i], (uint32_t)EXTRA_LINE + (uint32_t)i);
    }
    check(cp_dsn_job_check(job, &error), "a job with more copper");
    return cp_ses_check(job, &session, &work, &result, &error);
}

/* Pad 6 of n0 is at 25 mm, 15 mm, with a radius of 0.75 mm. Its hole has a radius of
 * 0.2 mm. KiCad removes its copper on the last layer. Pad 5 of n1 gets the same form at
 * 25 mm and this y. */
static CpDsnJob ring_job(double other)
{
    CpDsnJob job = test_job();
    const uint32_t first = COUNT_OF(job_copper);
    const uint32_t spare = COUNT_OF(job_points);
    const CpBoardPoint corners[] = {{MM(25), MM(other)}, {MM(26.2), MM(15)},
        {MM(22), MM(12)}, {MM(28), MM(12)}, {MM(28), MM(18)}, {MM(22), MM(18)},
        {MM(26.2), MM(14.9)}, {MM(26.6), MM(14.9)}, {MM(26.6), MM(15.3)}};
    memcpy(extra_points, job_points, sizeof job_points);
    memcpy(&extra_points[spare], corners, sizeof corners);
    memcpy(ring_copper, job_copper, sizeof job_copper);
    memcpy(ring_pads, job_pads, sizeof ring_pads);
    for (uint32_t i = 0U; i < 4U; ++i) {
        CpDsnCopper *copper = &ring_copper[first + i];
        *copper = job_copper[6];
        copper->layers.bits[0] = i % 2U == 0U ? 1U : 4U;
        copper->hole_only = (bool)(i % 2U == 1U);
        copper->shape.first_point = i < 2U ? job_copper[6].shape.first_point : spare;
    }
    for (uint32_t i = 0U; i < (other > 0.0 ? 2U : 1U); ++i) {
        CpDsnPad *pad = &ring_pads[6U - i];
        pad->first_copper = first + 2U * i;
        pad->copper_count = 2U;
        pad->hole = ring_copper[first + 2U * i].shape;
        pad->hole.width = MM(0.4);
        pad->span.bits[0] = 7U;
        pad->plated = true;
        pad->removes = true;
        pad->position = extra_points[ring_copper[first + 2U * i].shape.first_point];
    }
    job.points = extra_points;
    job.point_count = COUNT_OF(extra_points);
    job.copper = ring_copper;
    job.copper_count = COUNT_OF(ring_copper);
    job.pads = ring_pads;
    return job;
}

/* The board has a short circuit before the route. */
static bool shorted(CpDsnJob *job)
{
    reset();
    return (bool)(!cp_ses_trial(job, &session, &work, &error)
                  && cp_text_is(error.reason, "board_short"));
}

/* The copper that connects the pad on the last layer. */
#define OWN(source, x) {source, 0U, {x, 15, 22, 15}, 0.25, 2U}
#define OWN_VIA(source, x) {source, 0U, {x, 15, x, 15}, 0.6, 0U}
/* Different copper beside the pad: a track with its middle at x. */
#define BESIDE(source, net, x) {source, net, {x, 14, x, 16}, net == 3U ? 0.4003 : 0.25, 2U}
#define NOTHING {NO_COPPER, 0U, {0, 0, 0, 0}, 0, 0U}

/* B1 of the fifth review: the route connects a pad, KiCad brings its copper back, and
 * other copper is in that place. The session has no change there. */
static void test_rings(void)
{
    static const struct {
        Extra extras[EXTRAS];
        const char *reason;
        uint32_t near;
        const char *label;
    } cases[] = {
        {{OWN(NEW, 25), BESIDE(LOCKED, 2U, 25.55), NOTHING}, "session_short", 0U, "locked track"},
        {{OWN(NEW, 25), BESIDE(LOCKED, 3U, 25.55), NOTHING}, "session_short", 0U,
         "locked track of a net that is not for the router"},
        {{BESIDE(OLD, 2U, 25.55), OWN(NEW, 25), NOTHING}, "session_short", 0U, "unlocked track"},
        {{OWN_VIA(NEW, 24.2), BESIDE(LOCKED, 2U, 25.55), NOTHING}, "session_short", 0U,
         "a via that touches only the ring"},
        /* The pad starts at 24.25 mm. Copper at less than 0.1 mm from it can connect. */
        {{OWN_VIA(NEW, 23.86), BESIDE(LOCKED, 2U, 25.55), NOTHING}, NULL, 1U, "a via beside the pad"},
        {{OWN_VIA(NEW, 23.84), BESIDE(LOCKED, 2U, 25.55), NOTHING}, NULL, 0U, "a via farther away"},
        {{NOTHING, BESIDE(LOCKED, 2U, 25.55), NOTHING}, NULL, 0U, "a pad without a connection"},
        {{{NEW, 0U, {25, 15, 22, 15}, 0.25, 0U}, BESIDE(LOCKED, 2U, 25.55), NOTHING}, NULL, 0U,
         "a connection on a different layer"},
        /* The end of the track has a radius of 0.125 mm, and the hole starts at 24.8 mm. */
        {{OWN(NEW, 24.6), BESIDE(LOCKED, 2U, 25.55), NOTHING}, NULL, 1U, "only in the ring"},
        {{OWN(NEW, 24.674), BESIDE(LOCKED, 2U, 25.55), NOTHING}, NULL, 1U, "almost at the hole"},
        {{OWN(NEW, 24.676), BESIDE(LOCKED, 2U, 25.55), NOTHING}, "session_short", 0U, "at the hole"},
        /* The ring was there before the route, and the route changes nothing at the pad. */
        {{OWN(LOCKED, 25), BESIDE(LOCKED, 2U, 25.55), NOTHING}, NULL, 0U, "an old locked contact"},
        {{OWN(OLD, 25), BESIDE(OLD, 2U, 25.55), NOTHING}, NULL, 0U, "an old contact"},
        {{OWN_VIA(NEW, 24.2), BESIDE(LOCKED, 2U, 25.55), OWN(LOCKED, 25)}, "session_short", 0U,
         "a new and an old contact"},
        /* The ring ends at 25.75 mm, and the clearance is 0.2 mm, or 0.3 mm for n3. */
        {{OWN(NEW, 25), BESIDE(LOCKED, 2U, 26), NOTHING}, NULL, 1U, "too near"},
        {{OWN(NEW, 25), BESIDE(LOCKED, 2U, 26.0746), NOTHING}, NULL, 1U, "0.4 um too near"},
        {{OWN(NEW, 25), BESIDE(LOCKED, 2U, 26.0749), NOTHING}, NULL, 0U, "in the tolerance"},
        {{OWN(NEW, 25), BESIDE(LOCKED, 3U, 26.24), NOTHING}, NULL, 1U, "the clearance of n3"},
        {{OWN(NEW, 25), BESIDE(LOCKED, 3U, 26.251), NOTHING}, NULL, 0U, "beside n3"},
        {{OWN(LOCKED, 25), BESIDE(LOCKED, 2U, 26), NOTHING}, NULL, 0U, "too near before"},
        {{OWN(LOCKED, 25), BESIDE(NEW, 2U, 26), NOTHING}, NULL, 1U, "a new track at an old ring"},
        {{NOTHING, BESIDE(NEW, 2U, 26), NOTHING}, NULL, 0U, "a new track without a ring"},
        /* The box of the pad starts before that of the track. */
        {{{NEW, 0U, {25, 15, 28, 15}, 0.25, 2U}, BESIDE(LOCKED, 2U, 24.45), NOTHING},
         "session_short", 0U, "a track to the right"}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        CpDsnJob job = ring_job(0.0);
        const bool ok = with_extras(&job, cases[i].extras);
        /* The place is the new copper that makes the connection. */
        const uint32_t line = (uint32_t)EXTRA_LINE + (cases[i].extras[0].source == NEW ? 0U : 1U);
        check((bool)(ok == (cases[i].reason == NULL)
                     && (ok || (cp_text_is(error.reason, cases[i].reason) && session.net == 0U
                                && session.line == line))), cases[i].label);
        check((bool)(!ok || result.near_rings == cases[i].near), cases[i].label);
    }
}

/* All rings that are too near, also when the route changed nothing there. */
static uint32_t rings(void)
{
    return result.near_rings + result.old_rings;
}

/* Pads with other forms. */
static void test_ring_forms(void)
{
    static const Extra locked[EXTRAS] = {OWN_VIA(LOCKED, 24.2), BESIDE(LOCKED, 2U, 25.55), NOTHING};
    static const Extra wide[EXTRAS] = {OWN_VIA(NEW, 23.6), BESIDE(LOCKED, 2U, 25.55), NOTHING};
    static const Extra connected[EXTRAS] = {OWN(NEW, 25), BESIDE(LOCKED, 2U, 25.55), NOTHING};
    static const Extra far[EXTRAS] = {OWN(NEW, 25), BESIDE(LOCKED, 2U, 27.2), NOTHING};
    const uint32_t first = COUNT_OF(job_copper);
    /* The pad can lose its copper on each layer. The via touches only this copper. That is no
     * connection in KiCad, but it is not certain. */
    CpDsnJob job = ring_job(0.0);
    ring_copper[first].hole_only = true;
    check((bool)(with_extras(&job, locked) && rings() == 1U), "a via that touches no hole");
    /* A via touches only the large copper on the first layer. KiCad brings the copper of
     * the last layer back too. */
    job = ring_job(0.0);
    ring_copper[first].shape.width = MM(2.5);
    check((bool)(!with_extras(&job, wide) && cp_text_is(error.reason, "session_short")),
          "a contact on a different layer");
    /* The copper of a pad does not bring its other copper back. */
    job = ring_job(0.0);
    ring_copper[first + 2U] = ring_copper[first + 1U];
    ring_pads[6].copper_count = 3U;
    check((bool)(!with_extras(&job, connected) && cp_text_is(error.reason, "session_short")),
          "a pad with two pieces on a layer");
    /* The distance is 1.325 mm. */
    job = ring_job(0.0);
    ring_pads[6].clearance = MM(1.33);
    check((bool)(with_extras(&job, far) && result.near_rings == 1U), "a large clearance");
    ring_pads[6].clearance = MM(1.32);
    check((bool)(with_extras(&job, far) && result.near_rings == 0U), "far enough for it");
}

/* The same with a second ring, areas, the edge and a zone. */
static void test_ring_places(void)
{
    static const Extra connected[EXTRAS] = {OWN(NEW, 25), NOTHING, NOTHING};
    static const Extra both[EXTRAS] = {
        OWN(NEW, 25), {NEW, 1U, {25, 13.4, 22, 13.4}, 0.25, 2U}, NOTHING
    };
    static const Extra overlap[EXTRAS] = {
        OWN(NEW, 25), {NEW, 1U, {25, 13.6, 22, 13.6}, 0.25, 2U}, NOTHING
    };
    static const Extra locked[EXTRAS] = {BESIDE(LOCKED, 2U, 25.55), NOTHING, NOTHING};
    const uint32_t spare = COUNT_OF(job_points);
    CpDsnJob job = ring_job(13.4);
    check((bool)(with_extras(&job, both) && result.near_rings == 2U), "two rings come back");
    job = ring_job(13.4);
    check((bool)(with_extras(&job, connected) && result.near_rings == 0U), "one ring comes back");
    /* The hole of the other pad ends 0.65 mm from the ring. */
    job = ring_job(13.4);
    job.hole_clearance = MM(0.66);
    check((bool)(with_extras(&job, connected) && result.near_rings == 1U), "a ring near a hole");
    job.hole_clearance = MM(0.64);
    check((bool)(with_extras(&job, connected) && result.near_rings == 0U), "a hole far enough away");
    job = ring_job(13.6);
    check((bool)(!with_extras(&job, overlap) && cp_text_is(error.reason, "session_short")),
          "two rings on each other");
    /* An area for copper at 26.2 mm, with its edge 0.15 mm from the ring. */
    CpDsnKeepout area = {{{4U, 0U}}, {spare + 1U, 1U, MM(0.6), false}, true, true, MM(0.1), 0,
                         AREA_REST};
    job = ring_job(0.0);
    job.keepouts = &area;
    check((bool)(with_extras(&job, connected) && result.near_rings == 1U), "a ring near an area");
    area.clearance = 0;
    check((bool)(with_extras(&job, connected) && result.near_rings == 0U), "an area without copper");
    area.clearance = MM(0.1);
    area.layers.bits[0] = 3U;
    check((bool)(with_extras(&job, connected) && result.near_rings == 0U), "a different layer");
    /* The pad or the area can have a larger clearance than the class. */
    area.layers.bits[0] = 4U;
    area.shape.width = MM(0.4);
    check((bool)(with_extras(&job, connected) && result.near_rings == 0U), "an area far enough away");
    area.clearance = MM(0.3);
    check((bool)(with_extras(&job, connected) && result.near_rings == 1U), "the clearance of the area");
    area.clearance = MM(0.1);
    ring_pads[6].clearance = MM(0.3);
    check((bool)(with_extras(&job, connected) && result.near_rings == 1U), "the clearance of the pad");
    /* The ring is 4.25 mm from the edge. */
    job = ring_job(0.0);
    job.edge_clearance = MM(4.26);
    check((bool)(with_extras(&job, connected) && result.near_rings == 1U), "a ring near the edge");
    job.edge_clearance = MM(4.24);
    check((bool)(with_extras(&job, connected) && result.near_rings == 0U), "far from the edge");
    /* A zone of n0 on the last layer. KiCad fills it again after the route, so the ring can
     * come back, but the route did not make the contact. */
    CpDsnPlane planes[2] = {job_planes[0], {0U, 2U, spare + 2U, 4U, 0, CP_DSN_PLANE_JOINS}};
    job = ring_job(0.0);
    job.planes = planes;
    job.plane_count = 2U;
    check((bool)(with_extras(&job, locked) && result.near_rings == 1U), "a ring in a zone");
    check(!shorted(&job), "a zone is no proof");
    ring_pads[6].no_zone = true;
    check((bool)(with_extras(&job, locked) && result.near_rings == 1U), "a pad without a zone");
    /* A zone of a different net does not bring the copper back, and it keeps its distance. */
    planes[1].net = 1U;
    ring_pads[6].no_zone = false;
    check((bool)(with_extras(&job, locked) && result.near_rings == 0U), "a zone of a different net");
    job = ring_job(0.0);
    job.planes = planes;
    job.plane_count = 2U;
    check((bool)(with_extras(&job, connected) && result.near_rings == 0U), "a ring in such a zone");
}

/* L1 of the fifth review: the router does not know the distance between two new holes. */
static void test_near_holes(void)
{
#define HOLE(source, net, x, width) {source, net, {x, 17, x, 17}, width, 0U}
    static const struct {
        Extra extras[EXTRAS];
        double distance;
        uint32_t near;
        const char *label;
    } cases[] = {
        /* The holes have 0.3 mm and 0.4 mm. */
        {{HOLE(NEW, 0U, 18, 0.6), HOLE(NEW, 0U, 18.54, 0.6), NOTHING}, 0.25, 2U, "two new vias"},
        {{HOLE(NEW, 0U, 18, 0.6), HOLE(NEW, 0U, 18.5503, 0.6), NOTHING}, 0.25, 0U, "far enough away"},
        {{HOLE(NEW, 0U, 18, 0.6), HOLE(NEW, 0U, 18, 0.6), NOTHING}, 0.25, 2U, "at one place"},
        {{HOLE(NEW, 0U, 18, 0.6), HOLE(NEW, 2U, 18.9, 0.6), NOTHING}, 0.61, 2U, "two nets"},
        {{HOLE(NEW, 0U, 18, 0.6), HOLE(LOCKED, 2U, 18.9, 0.8), NOTHING}, 0.56, 1U,
         "a new via at a locked via"},
        {{HOLE(NEW, 0U, 18, 0.6), HOLE(LOCKED, 2U, 18.9, 0.8), NOTHING}, 0.54, 0U,
         "far enough from a locked via"},
        {{HOLE(NEW, 0U, 18, 0.6), HOLE(OLD, 0U, 18.5, 0.6), NOTHING}, 0.25, 1U,
         "a new via at an old via"},
        {{HOLE(LOCKED, 0U, 18, 0.6), HOLE(OLD, 0U, 18.5, 0.6), HOLE(OLD, 0U, 17.5, 0.6)}, 0.25, 0U,
         "old vias"}
    };
#undef HOLE
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        CpDsnJob job = test_job();
        job.hole_to_hole = MM(cases[i].distance);
        check((bool)(with_extras(&job, cases[i].extras) && result.near_vias == cases[i].near
                     && result.distances_open), cases[i].label);
    }
    static const Extra one[EXTRAS] = {{NEW, 0U, {18, 17, 18, 17}, 0.6, 0U}, NOTHING, NOTHING};
    static const Extra edge[EXTRAS] = {{NEW, 0U, {29, 17, 29, 17}, 0.6, 0U},
                                       {NEW, 0U, {29.95, 17, 29.95, 17}, 0.6, 0U}, NOTHING};
    /* The router removed this via of the board. */
    CpDsnJob job = test_job();
    check((bool)(with_extras(&job, one) && result.near_vias == 0U), "one new via");
    extra_vias[job.via_count] = (CpDsnVia){{MM(18.5), MM(17)}, 0U, 0U, false};
    job.via_count++;
    check((bool)(cp_ses_check(&job, &session, &work, &result, &error) && result.near_vias == 0U),
          "a new via at a removed via");
    /* Copperline leaves the second via out. */
    job = test_job();
    job.drop_outside = true;
    job.hole_to_hole = MM(1);
    check((bool)(with_extras(&job, edge) && result.outside == 1U && result.near_vias == 0U),
          "a via outside the board");
    /* The board without a change has no new distance. */
    job = test_job();
    job.vias = NULL;
    job.via_count = 0U;
    job.wire_count = 0U;
    reset();
    check((bool)(cp_ses_check(&job, &session, &work, &result, &error) && !result.distances_open),
          "an empty session");
    static CpDsnWire kept_wire;
    kept_wire = job_wires[4];
    job.wires = &kept_wire;
    job.wire_count = 1U;
    session.wires[0] = (CpSesWire){{kept_wire.ends[0], kept_wire.ends[1]}, kept_wire.net,
                                   kept_wire.width, 1U, 0U, false, false, false};
    session.wire_count = 1U;
    check((bool)(cp_ses_check(&job, &session, &work, &result, &error) && result.wires == 1U
                 && session.wires[0].kept && !result.distances_open), "a kept track");
    session.wires[0].ends[1].x += MM(1);
    check((bool)(cp_ses_check(&job, &session, &work, &result, &error) && result.wires == 1U
                 && !session.wires[0].kept && result.distances_open), "a changed track");
    session.wires[0].ends[1] = kept_wire.ends[1];
    session.vias[0] = (CpSesVia){{MM(18), MM(17)}, 0U, 0U, 2U, false, false, false};
    session.via_count = 1U;
    check((bool)(cp_ses_check(&job, &session, &work, &result, &error) && result.vias == 1U
                 && session.wires[0].kept && result.distances_open), "only a new via");
}

/* ---- The complete result ------------------------------------------------- */

/* A result is complete only after an accepted session, and only without each of these. */
static void test_complete(void)
{
    CpDsnJob job = test_job();
    const CpSesResult nothing = {0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, false, false,
                                 CP_DSN_CUSTOM_NONE, false};
    check((bool)!cp_ses_complete(&nothing), "a result without a check");
    check((bool)(cp_ses_count(&job, &work, &result, &error) && !result.checked
                 && !cp_ses_complete(&result)), "a count is not a check");
    CpSesResult counted = result;
    counted.unrouted = 0U;
    check((bool)!cp_ses_complete(&counted), "a count without a missing connection");
    check((bool)(accepted(&job, original) && result.checked && cp_ses_complete(&result)),
          "the complete session");
    const CpSesResult good = result;
    static const char *const labels[] = {"no check", "no net for the router", "a missing connection",
        "copper over the edge", "a hole too near", "a ring too near"};
    for (size_t i = 0U; i < sizeof labels / sizeof labels[0]; ++i) {
        CpSesResult bad = good;
        bad.checked = i != 0U;
        bad.nets = i == 1U ? 0U : good.nets;
        bad.unrouted = i == 2U ? 1U : 0U;
        bad.outside = i == 3U ? 1U : 0U;
        bad.near_vias = i == 4U ? 1U : 0U;
        bad.near_rings = i == 5U ? 1U : 0U;
        check((bool)!cp_ses_complete(&bad), labels[i]);
    }
    /* These do not change the answer. */
    CpSesResult other = good;
    other.by_zones = 1U;
    other.zone_tracks = 1U;
    other.old_rings = 1U;
    other.skipped_nets = 9U;
    other.distances_open = true;
    other.refill_zones = true;
    other.custom_rules = CP_DSN_CUSTOM_NOT_USED;
    check(cp_ses_complete(&other), "facts that are for KiCad");
    /* A refusal after a complete session leaves no complete result. */
    change(original, "(net n0", "(net n0", "(net n1");
    check((bool)(!accepted(&job, changed) && !result.checked && !cp_ses_complete(&result)),
          "a refused session");
    CpSesWork small = work;
    small.steps = 1U;
    reset();
    check((bool)(accepted(&job, original) && !cp_ses_check(&job, &session, &small, &result, &error)
                 && !result.checked && !cp_ses_complete(&result)), "a check that was cut short");
}

/* ---- The work of the check --------------------------------------------- */

enum {
    /* The sizes are 1/20 of those of a large board, and then the work is 1/400. */
    WORK_PARTS = 400,
    WORK_LIMIT = 1073741824,
    WORK_LINES = 4000,
    WORK_PADS = 250,
    WORK_SESSION = 2000
};

typedef struct {
    CpDsnWire wires[WORK_LINES];
    CpDsnPad pads[WORK_PADS];
    CpDsnCopper copper[WORK_PADS];
    CpDsnComponent components[WORK_PADS];
    CpBoardPoint points[8 + 4 * WORK_PADS];
    CpSesWire session[WORK_SESSION];
    CpSesItem items[WORK_PADS + WORK_LINES + WORK_SESSION];
    uint32_t order[WORK_PADS + WORK_LINES + WORK_SESSION];
    CpDsnKeepout area;
    CpDsnJob job;
    CpRouterSession result;
} Load;

static Load work_load;

static void load_pad(Load *l, double x, double y) // NOLINT(bugprone-easily-swappable-parameters)
{
    const uint32_t i = l->job.pad_count;
    const uint32_t first = 8U + 4U * i;
    const CpBoardPoint corners[4] = {SQUARE(x, y)};
    const CpDsnPad pad = {0U, {MM(x), MM(y)}, i, 1U, 0, false, NO_HOLE};
    const CpDsnCopper square = SQUARE_PAD(first);
    memcpy(&l->points[first], corners, sizeof corners);
    l->pads[i] = pad;
    l->copper[i] = square;
    l->components[i] = (CpDsnComponent){i, 1U};
    l->job.pad_count++;
    l->job.copper_count++;
    l->job.component_count++;
    l->job.point_count += 4U;
}

static void load_track(Load *l, const double at[4], uint32_t net, bool board, bool fixed)
{
    const CpBoardPoint ends[2] = {{MM(at[0]), MM(at[1])}, {MM(at[2]), MM(at[3])}};
    if (board) {
        const CpDsnWire wire = {{ends[0], ends[1]}, net, MM(0.2), 0U, true, false, 0, false};
        l->wires[l->job.wire_count] = wire;
        l->job.wire_count++;
    } else {
        CpSesWire wire = {0};
        wire.ends[0] = ends[0];
        wire.ends[1] = ends[1];
        wire.net = net;
        wire.width = MM(0.2);
        wire.fixed = fixed;
        wire.line = 1U;
        l->session[l->result.wire_count] = wire;
        l->result.wire_count++;
    }
}

static void load_clear(Load *l)
{
    static const CpDsnClass classes[] = {{MM(0.2), MM(0.2), 0U, true}};
    static const CpDsnNet nets[3] = {{0U}, {0U}, {0U}};
    static const CpDsnViaType types[] = {{MM(0.6), {{3U, 0U}}, MM(0.3)}};
    static const CpDsnContour outline = {0U, 4U, false};
    static const CpBoardPoint corners[] = {{0, 0}, {MM(500), 0}, {MM(500), MM(500)}, {0, MM(500)},
        {MM(49), MM(49)}, {MM(51), MM(49)}, {MM(51), MM(51)}, {MM(49), MM(51)}};
    memset(l, 0, sizeof *l);
    memcpy(l->points, corners, sizeof corners);
    l->area = (CpDsnKeepout){{{1U, 0U}}, {4U, 4U, 0, true}, true, true, MM(0.2), 0,
                              AREA_REST};
    l->job.layer_count = 2U;
    l->job.routed_layers.bits[0] = 3U;
    l->job.classes = classes;
    l->job.class_count = 1U;
    l->job.nets = nets;
    l->job.net_count = 3U;
    l->job.via_types = types;
    l->job.via_type_count = 1U;
    l->job.components = l->components;
    l->job.pads = l->pads;
    l->job.copper = l->copper;
    l->job.wires = l->wires;
    l->job.contours = &outline;
    l->job.contour_count = 1U;
    l->job.points = l->points;
    l->job.point_count = 8U;
    l->job.drop_outside = true;
    l->result.wires = l->session;
    l->result.wire_capacity = WORK_SESSION;
}

/* Separate locked tracks of one net. */
static void load_separate(Load *l)
{
    load_pad(l, 5, 5);
    load_pad(l, 5, 9);
    for (uint32_t i = 0U; i < 1000U; ++i) {
        const double x = 2.0 + (double)(i % 200U) * 2.0;
        const double y = 20.0 + (double)(i / 200U) * 3.0;
        const double at[4] = {x, y, x + 1.5, y + (double)(i % 3U) * 0.5};
        load_track(l, at, 0U, true, true);
        load_track(l, at, 0U, false, true);
    }
}

/* Pads with a short track beside their centre. The router adds the part to the centre. */
static void load_stubs(Load *l, double step)
{
    for (uint32_t i = 0U; i < (uint32_t)WORK_PADS; ++i) {
        const double x = 50.0 + (double)(i % 20U) * step;
        const double y = 50.0 + (double)(i / 20U) * step;
        const double track[4] = {x + 0.2, y, x + 3.0, y + (double)i * 0.001};
        const double stub[4] = {x, y, x + 0.2, y};
        load_pad(l, x, y);
        load_track(l, track, 0U, true, true);
        load_track(l, track, 0U, false, true);
        load_track(l, stub, 0U, false, true);
    }
}

static void load_far_stubs(Load *l) { load_stubs(l, 6.0); }
static void load_near_stubs(Load *l) { load_stubs(l, 0.0); }

/* One track of the session for many short tracks in line. */
static void load_line(Load *l, uint32_t factor, uint32_t shift) // NOLINT(bugprone-easily-swappable-parameters)
{
    const double all[4] = {2.0, 5.0, 22.0, 5.0};
    load_pad(l, 2, 5);
    load_pad(l, 22, 5);
    for (uint32_t i = 0U; i < 1000U; ++i) {
        const double x = 2.0 + (double)((i * factor + shift) % 1000U) * 0.02;
        const double at[4] = {x, 5.0, x + 0.02, 5.0};
        load_track(l, at, 0U, true, true);
    }
    load_track(l, all, 0U, false, true);
}

static void load_forward(Load *l) { load_line(l, 1U, 0U); }
static void load_backward(Load *l) { load_line(l, 999U, 999U); }
static void load_mixed(Load *l) { load_line(l, 387U, 11U); }

/* Tracks of two nets, all with overlapping boxes. */
static void load_cross(Load *l, uint32_t count, bool twice)
{
    load_pad(l, 5, 5);
    load_pad(l, 5, 9);
    for (uint32_t i = 0U; i < count; ++i) {
        const double at[4] = {10.0, 10.0 + (double)(i % 1000U) * 0.01, 100.0,
                              20.0 + (double)(i / 1000U) * 0.01};
        load_track(l, at, 1U + i % 2U, true, true);
        if (twice) {
            load_track(l, at, 1U + i % 2U, false, true);
        }
    }
}

static void load_board(Load *l) { load_cross(l, (uint32_t)WORK_LINES, false); }
static void load_session(Load *l) { load_cross(l, 700U, true); }

/* 300 tracks that are not locked, and tracks of two nets have contacts. */
static void load_contacts(Load *l)
{
    load_cross(l, 300U, false);
    for (uint32_t i = 0U; i < l->job.wire_count; ++i) {
        l->wires[i].locked = false;
    }
}

/* Copies of one short track at many pads at one place, and many tracks far away. Almost all
 * of the work is the search over the ends of all tracks. */
static void load_ends(Load *l)
{
    const double all[4] = {2.0, 5.0, 81.98, 5.0};
    const double track[4] = {50.2, 50.0, 53.0, 50.0};
    const double stub[4] = {50.0, 50.0, 50.2, 50.0};
    for (uint32_t i = 0U; i < (uint32_t)WORK_PADS; ++i) {
        load_pad(l, 50, 50);
    }
    for (uint32_t i = 0U; i + 1U < (uint32_t)WORK_LINES; ++i) {
        const double at[4] = {2.0 + (double)i * 0.02, 5.0, 2.02 + (double)i * 0.02, 5.0};
        load_track(l, at, 0U, true, true);
    }
    load_track(l, track, 0U, true, true);
    load_track(l, all, 0U, false, true);
    load_track(l, track, 0U, false, true);
    for (uint32_t i = 0U; i < 3U; ++i) {
        load_track(l, stub, 0U, false, true);
    }
}

/* New tracks in an area on many pads of their net. */
static void load_area(Load *l)
{
    for (uint32_t i = 0U; i < 150U; ++i) {
        load_pad(l, 50, 50);
    }
    l->job.keepouts = &l->area;
    l->job.keepout_count = 1U;
    for (uint32_t i = 0U; i < 500U; ++i) {
        const double at[4] = {50.0, 50.0, 50.1, 50.1 + (double)i * 0.00001};
        load_track(l, at, 0U, false, false);
    }
}

/* Finding D of the fourth review: the check of a large board that is usual is complete,
 * and a board that needs too much work is refused in some seconds. The work grows with
 * the square of the size, so small boards with a small limit prove the same. */
static void test_work(void)
{
    static const struct {
        void (*fill)(Load *l);
        const char *count;
        const char *session;
        /* The part of the work that a small board can have. */
        uint32_t parts;
        const char *label;
    } cases[] = {
        {load_separate, NULL, NULL, WORK_PARTS, "20,000 locked tracks of one net"},
        {load_far_stubs, NULL, NULL, WORK_PARTS, "5,000 pads with a short track"},
        /* These orders need a small part of the work of the mixed order. */
        {load_forward, NULL, NULL, 10U * WORK_PARTS, "one track for 20,000 tracks in line"},
        {load_backward, NULL, NULL, 10U * WORK_PARTS, "20,000 tracks in the reverse order"},
        {load_mixed, NULL, NULL, WORK_PARTS, "20,000 tracks in a mixed order"},
        {load_board, "limit_exceeded", "limit_exceeded", WORK_PARTS, "80,000 overlapping tracks"},
        {load_session, NULL, "session_limit", WORK_PARTS,
         "a session with 14,000 overlapping tracks"},
        {load_near_stubs, NULL, "session_limit", WORK_PARTS, "5,000 pads at one place"},
        {load_ends, NULL, "session_limit", WORK_PARTS,
         "3 copies of a track at 5,000 pads and 80,000 tracks"},
        {load_area, NULL, "session_limit", WORK_PARTS, "10,000 tracks in an area on pads"}
    };
    Load *l = &work_load;
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const CpSesWork small = {l->items, l->order, COUNT_OF(l->items), open_nets, SES_CAP,
                                 (uint64_t)WORK_LIMIT / cases[i].parts};
        load_clear(l);
        cases[i].fill(l);
        cp_error_clear(&error);
        bool ok = cp_ses_count(&l->job, &small, &result, &error);
        check((bool)(ok == (cases[i].count == NULL)
                     && (ok || cp_text_is(error.reason, cases[i].count))), cases[i].label);
        /* The count stops when no work is left, so it has no number then. */
        check((bool)(ok || result.connections == 0U), "the count stops early");
        cp_error_clear(&error);
        ok = cp_ses_check(&l->job, &l->result, &small, &result, &error);
        check((bool)(ok == (cases[i].session == NULL)
                     && (ok || cp_text_is(error.reason, cases[i].session))), cases[i].label);
    }
}

/* L3 of the fifth review: the work of the check is known before the router starts. */
static void test_trial(void)
{
    static CpDsnKeepout areas[3000];
    static const struct {
        void (*fill)(Load *l);
        uint32_t areas;
        uint32_t capacity;
        bool good;
        const char *label;
    } cases[] = {
        {load_separate, 0U, WORK_SESSION, true, "20,000 locked tracks of one net"},
        {load_far_stubs, 0U, WORK_SESSION, true, "5,000 pads with a short track"},
        {load_board, 0U, WORK_LINES, false, "80,000 overlapping tracks"},
        {load_far_stubs, 0U, 249U, false, "more tracks than the session can have"},
        /* 250 pads without a connection. The router can add 8 pieces for each of them. */
        {load_far_stubs, 1000U, WORK_SESSION, true, "many areas"},
        {load_far_stubs, 3000U, WORK_SESSION, false, "too many areas"}
    };
    static CpSesWire room[WORK_LINES];
    static CpSesItem trial_items[2 * WORK_LINES + WORK_PADS];
    static uint32_t trial_order[2 * WORK_LINES + WORK_PADS];
    Load *l = &work_load;
    const CpSesWork small = {trial_items, trial_order, COUNT_OF(trial_items), open_nets, SES_CAP,
                             (uint64_t)WORK_LIMIT / WORK_PARTS};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        CpRouterSession empty = {room, cases[i].capacity, 0U, vias, SES_CAP, 0U,
                                 components, SES_CAP, 5U, 5U};
        load_clear(l);
        cases[i].fill(l);
        for (uint32_t k = 0U; k < cases[i].areas; ++k) {
            areas[k] = (CpDsnKeepout){{{1U, 0U}}, {0U, 1U, MM(0.1), false}, true, true, 0, 0,
                                       AREA_REST};
        }
        l->job.keepouts = areas;
        l->job.keepout_count = cases[i].areas;
        cp_error_clear(&error);
        const bool ok = cp_ses_trial(&l->job, &empty, &small, &error);
        check((bool)(ok == cases[i].good
                     && (ok || (cp_text_is(error.reason, "limit_exceeded")
                                && error.status == CP_STATUS_INPUT))), cases[i].label);
        check((bool)(empty.wire_count == 0U && empty.via_count == 0U && empty.line == 0U
                     && empty.net == CP_BOARD_NONE), "the session is empty after the trial");
    }
    /* A short circuit of the board does not stop the trial before all work is known. The
     * complete trial needs 1,889,495 steps, and 801,221 of them come before the pairs. */
    CpSesWork few = small;
    CpRouterSession empty = {room, WORK_LINES, 0U, vias, SES_CAP, 0U, components, SES_CAP, 0U, 0U};
    load_clear(l);
    load_contacts(l);
    check((bool)(!cp_ses_trial(&l->job, &empty, &few, &error)
                 && cp_text_is(error.reason, "board_short")), "a board with short circuits");
    few.steps = 1300000U;
    check((bool)(!cp_ses_trial(&l->job, &empty, &few, &error)
                 && cp_text_is(error.reason, "limit_exceeded")), "the work after a short circuit");
    /* A track of n2 on pad 1 of n1. */
    CpDsnJob job = test_job();
    CpDsnWire crossing[JOB_WIRES];
    memcpy(crossing, job_wires, sizeof crossing);
    crossing[4].ends[1] = job_pads[1].position;
    job.wires = crossing;
    reset();
    check((bool)(!cp_ses_trial(&job, &session, &work, &error)
                 && cp_text_is(error.reason, "board_short")), "a short circuit of the board");
}

/* Only this copper is on the board and in the session. */
static bool only_extras(CpDsnJob *job, const Extra extras[EXTRAS])
{
    job->wires = extra_wires;
    job->wire_count = 0U;
    job->vias = extra_vias;
    job->via_count = 0U;
    reset();
    for (size_t i = 0U; i < (size_t)EXTRAS; ++i) {
        add_extra(job, &extras[i], (uint32_t)EXTRA_LINE + (uint32_t)i);
    }
    check(cp_dsn_job_check(job, &error), "a job with only this copper");
    return cp_ses_check(job, &session, &work, &result, &error);
}

/* Each of the pads 5 and 6 is in its own footprint. */
static const CpDsnComponent apart_parts[] = {{0U, 4U}, {4U, 2U}, {6U, 2U}};

static CpDsnJob pair_job(double other)
{
    CpDsnJob job = ring_job(other);
    job.components = apart_parts;
    job.component_count = COUNT_OF(apart_parts);
    ring_pads[5].net = 0U;
    return job;
}

/* Copper that KiCad does not remove. */
static void keep_copper(void)
{
    const uint32_t first = ring_pads[5].first_copper;
    ring_copper[first + 1U].hole_only = false;
    ring_pads[5].removes = false;
    ring_pads[5].hole.point_count = 0U;
}

/* Different copper on the ring of pad 6, and not on pad 5. */
#define CORNER {LOCKED, 2U, {25.55, 13, 25.55, 14.4}, 0.25, 2U}

/* B1 of the sixth review: which copper of the same net proves that the ring of pad 6 is there,
 * and which copper only makes it possible? A track of a different net is in that place. Each
 * certain contact is from KiCad 10.0.9. */
static void test_ring_pairs(void)
{
    static const Extra extras[EXTRAS] = {CORNER, NOTHING, NOTHING};
    enum { TWO_RINGS, HOLES, VIA_HOLES, RING_VIA, KEPT, FIRST_ONLY, LAST_ONLY, SURFACE, UNPLATED };
    enum { GONE, POSSIBLE, CERTAIN };
    static const struct {
        double y;
        int form;
        bool one_part;
        int state;
        const char *label;
    } cases[] = {
        /* The radius is 0.75 mm, and 0.2 mm for the hole. */
        {15.6, TWO_RINGS, false, POSSIBLE, "two pads that can lose their copper"},
        {15.39, HOLES, false, POSSIBLE, "the holes of two such pads"},
        {15.39, VIA_HOLES, false, CERTAIN, "the holes of a pad and a via"},
        {15.39, RING_VIA, false, CERTAIN, "the holes of a via and a pad"},
        {15.41, VIA_HOLES, false, POSSIBLE, "a via beside the hole"},
        {15.3997, VIA_HOLES, false, CERTAIN, "a contact that is certain"},
        {15.3999, VIA_HOLES, false, POSSIBLE, "a contact that is not certain"},
        {15.9, KEPT, false, CERTAIN, "a pad at the hole"},
        {15.9, KEPT, true, POSSIBLE, "a pad of the same footprint"},
        {16.4, KEPT, false, CERTAIN, "a contact only on the first layer"},
        {16.55, KEPT, false, POSSIBLE, "a pad beside the pad"},
        {16.599, KEPT, false, POSSIBLE, "a pad at 0.099 mm"},
        {16.601, KEPT, false, GONE, "a pad at 0.101 mm"},
        {15.9, LAST_ONLY, false, CERTAIN, "a pad on the last layer at the hole"},
        {16.4, LAST_ONLY, false, POSSIBLE, "a pad on the last layer beside the hole"},
        {15.9, FIRST_ONLY, false, CERTAIN, "a plated pad with copper on the first layer"},
        {15.9, SURFACE, false, GONE, "a pad that is only on the first layer"},
        {15.9, UNPLATED, false, POSSIBLE, "a pad on two layers without plating"}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        CpDsnJob job = pair_job(cases[i].y);
        const int form = cases[i].form;
        CpDsnPad *pad = &ring_pads[5];
        if (form == HOLES || form == VIA_HOLES || form == RING_VIA) {
            ring_copper[ring_pads[6].first_copper].hole_only = true;
            ring_copper[pad->first_copper].hole_only = true;
            pad->via = (bool)(form == VIA_HOLES);
            ring_pads[6].via = (bool)(form == RING_VIA);
        } else if (form != TWO_RINGS) {
            keep_copper();
        } else {
            /* Both have a ring. */
        }
        if (form == FIRST_ONLY || form == SURFACE || form == LAST_ONLY) {
            pad->copper_count = 1U;
            pad->first_copper += form == LAST_ONLY ? 1U : 0U;
            pad->span.bits[0] = form == FIRST_ONLY ? 7U : ring_copper[pad->first_copper].layers.bits[0];
        }
        pad->plated = (bool)(form != UNPLATED && form != SURFACE);
        if (cases[i].one_part) {
            job.components = job_components;
            job.component_count = COUNT_OF(job_components);
        }
        check((bool)(only_extras(&job, extras)
                     && rings() == (cases[i].state == GONE ? 0U : 1U)), cases[i].label);
        check(shorted(&job) == (cases[i].state == CERTAIN), cases[i].label);
    }
}

/* Contacts that are not certain. The ring counts, and the board or route is not refused. */
static void test_ring_doubts(void)
{
    static const Extra beside[EXTRAS] = {CORNER, NOTHING, NOTHING};
    static const Extra arc[EXTRAS] = {OWN(LOCKED, 25), CORNER, NOTHING};
    static const Extra track[EXTRAS] = {OWN(LOCKED, 23.95), CORNER, NOTHING};
    static const Extra doubt[EXTRAS] = {OWN(NEW, 23.95), CORNER, NOTHING};
    static const Extra across[EXTRAS] = {{LOCKED, 0U, {22, 14.4, 24.6, 11.8}, 0.25, 2U}, CORNER, NOTHING};
    /* This track is on the copper with a radius of 1.5 mm, and outside the hole. */
    static const Extra outside[EXTRAS] = {
        {LOCKED, 2U, {23.6, 14, 23.6, 16}, 0.25, 2U}, NOTHING, NOTHING
    };
    static const Extra at_arc[][EXTRAS] = {
        {OWN(NEW, 25), BESIDE(LOCKED, 2U, 25.854), NOTHING},
        {OWN(NEW, 25), BESIDE(LOCKED, 2U, 25.856), NOTHING}
    };
    static const struct {
        double overlap;
        bool certain;
    } corners[] = {{-0.03, false}, {-0.01, false}, {0.01, false}, {0.03, true}};
    const uint32_t spare = COUNT_OF(job_points);
    /* KiCad does not see each contact of a short arc. */
    CpDsnJob job = pair_job(0.0);
    check((bool)(only_extras(&job, arc) && rings() == 1U && shorted(&job)), "an old track");
    arc_line = (uint32_t)EXTRA_LINE;
    check((bool)(only_extras(&job, arc) && rings() == 1U && !shorted(&job)), "an old arc");
    /* The different copper can be an arc. Its place is certain, but not for 0.02 mm. */
    arc_line++;
    check((bool)(only_extras(&job, arc) && shorted(&job)), "an arc of a different net on the ring");
    check((bool)(!only_extras(&job, at_arc[0]) && cp_text_is(error.reason, "session_short")),
          "a new contact and such an arc");
    check((bool)(only_extras(&job, at_arc[1]) && rings() == 1U), "a small overlap with an arc");
    /* A track is compared with its line, and an arc with its box. */
    arc_line = 0U;
    check((bool)(only_extras(&job, across) && rings() == 0U), "a track at the corner");
    arc_line = (uint32_t)EXTRA_LINE;
    check((bool)(only_extras(&job, across) && rings() == 1U), "an arc at the corner");
    arc_line = 0U;
    /* The outline of a polygon has an error of 0.02 mm. The corner is 1.204159 mm from the
     * middle of the pad. */
    for (size_t i = 0U; i < sizeof corners / sizeof corners[0]; ++i) {
        job = pair_job(15.9);
        keep_copper();
        ring_pads[5].first_copper++;
        ring_pads[5].copper_count = 1U;
        ring_pads[5].span.bits[0] = 4U;
        ring_copper[ring_pads[5].first_copper].shape = (CpDsnShape){spare + 6U, 3U, 0, true};
        ring_pads[5].position = (CpBoardPoint){MM(26.5), MM(15)};
        ring_pads[6].hole.width = MM(2.0 * (1.204159 + corners[i].overlap));
        ring_copper[ring_pads[6].first_copper + 1U].shape.width = MM(3);
        check((bool)(only_extras(&job, outside) && rings() == 1U
                     && shorted(&job) == corners[i].certain), "the corner of a polygon");
    }
    /* The hole of a back drill connects. The copper of the pad has a radius of 0.2 mm. */
    job = pair_job(16.2);
    keep_copper();
    ring_copper[ring_pads[5].first_copper].shape.width = MM(0.4);
    ring_pads[5].copper_count = 1U;
    check((bool)(only_extras(&job, beside) && rings() == 0U), "no back drill");
    ring_pads[5].drill = (CpDsnShape){spare, 1U, MM(1.8), false};
    check((bool)(only_extras(&job, beside) && rings() == 1U), "a back drill near the pad");
    job = pair_job(0.0);
    check((bool)(only_extras(&job, track) && rings() == 0U), "a track beside the pad");
    ring_pads[6].drill = (CpDsnShape){job_copper[6].shape.first_point, 1U, MM(1.8), false};
    check((bool)(only_extras(&job, track) && rings() == 1U), "a track at the back drill");
    check((bool)(only_extras(&job, doubt) && rings() == 1U), "a new track at the back drill");
}

/* A contact in the tolerance is not a connection, because KiCad possibly does not see it. KiCad
 * also does not see each contact of an arc with a pad, only the ones where its centre line goes
 * through the edge, and none of these with certainty at an upright rectangle. The result is 1
 * more open connection. */
static void test_sure_joins(void)
{
    static const struct {
        double from;
        double to;
        double y;
        bool arc;
        uint32_t open;
        const char *label;
    } cases[] = {
        /* Pad 0 is an upright rectangle and ends at 5.5 mm. */
        {5.614, 9, 5, false, 0U, "0.011 mm in a polygon"},
        {5.616, 9, 5, false, 1U, "0.009 mm in a polygon"},
        {5.2, 9, 5, true, 1U, "an arc in an upright rectangle"},
        /* Pad 6 is round and ends at 25.75 mm. */
        {25.8747, 28, 15, false, 0U, "a contact with a disc"},
        {25.8749, 28, 15, false, 1U, "a contact with a disc in the tolerance"},
        {25.8751, 28, 15, false, 1U, "no contact with a disc"},
        {24.8, 25.2, 15, false, 0U, "a track in a disc"},
        {25.8, 28, 15, true, 1U, "an arc beside the edge of a disc"},
        {25.7485, 28, 15, true, 0U, "an arc from 1.5 um in a disc"},
        {25.7495, 28, 15, true, 1U, "an arc from 0.5 um in a disc"},
        {24.8, 25.2, 15, true, 1U, "an arc in a disc"},
        {24.8, 25.7515, 15, true, 0U, "an arc to 1.5 um beside a disc"},
        {24.8, 25.7505, 15, true, 1U, "an arc to 0.5 um beside a disc"}
    };
    static const Extra empty[EXTRAS] = {NOTHING, NOTHING, NOTHING};
    CpDsnJob bare = pair_job(0.0);
    check(only_extras(&bare, empty), "a board without tracks");
    const uint32_t before = result.unrouted;
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const Extra extras[EXTRAS] = {
            {LOCKED, 0U, {cases[i].from, cases[i].y, cases[i].to, cases[i].y}, 0.25, 0U}, NOTHING, NOTHING
        };
        CpDsnJob job = pair_job(0.0);
        arc_line = cases[i].arc ? (uint32_t)EXTRA_LINE : 0U;
        check((bool)(only_extras(&job, extras) && result.unrouted == before + cases[i].open), cases[i].label);
        /* A larger box of the arc changes the order of the pieces. */
        arc_opening = MM(2);
        check((bool)(only_extras(&job, extras) && result.unrouted == before + cases[i].open), cases[i].label);
        arc_opening = 0;
    }
    /* The rectangle is not upright now. */
    static const struct {
        double from;
        CpBoardPoint low;
        CpBoardPoint high;
        uint32_t open;
    } tilted[] = {
        {5.2, {MM(5.53), MM(4.5)}, {MM(5.5), MM(5.5)}, 0U}, {5.2, {MM(5.5), MM(4.5)}, {MM(5.53), MM(5.5)}, 0U},
        {5.2, {MM(5.5), MM(4.47)}, {MM(5.5), MM(5.5)}, 0U}, {5.2, {MM(5.5), MM(4.53)}, {MM(5.5), MM(5.5)}, 0U},
        {5.2, {MM(5.515), MM(4.515)}, {MM(5.5), MM(5.5)}, 1U}, {5.503, {MM(5.53), MM(4.5)}, {MM(5.5), MM(5.5)}, 0U},
        {5.507, {MM(5.53), MM(4.5)}, {MM(5.5), MM(5.5)}, 1U}
    };
    arc_line = (uint32_t)EXTRA_LINE;
    for (size_t i = 0U; i < sizeof tilted / sizeof tilted[0]; ++i) {
        const Extra extras[EXTRAS] = {{LOCKED, 0U, {tilted[i].from, 5, 9, 5}, 0.25, 0U}, NOTHING, NOTHING};
        CpDsnJob job = pair_job(0.0);
        extra_points[6] = tilted[i].low;
        extra_points[7] = tilted[i].high;
        check((bool)(only_extras(&job, extras) && result.unrouted == before + tilted[i].open),
              "an arc in a rectangle that is not upright");
    }
    arc_line = 0U;
}

/* The parts of one arc, and two arcs. KiCad sees each contact of two arcs only where they have
 * the same end. */
static void test_arc_parts(void)
{
    static const struct {
        double first[2];
        /* The last number is the distance of the start of the second one from the line. */
        double second[3];
        /* The second one is a part of the same arc. */
        bool follows;
        uint32_t open;
        const char *label;
    } cases[] = {
        {{24.8, 25.75}, {25.75, 26, 0}, true, 0U, "one arc through the edge"},
        {{24.8, 25.75}, {25.75, 26, 0}, false, 1U, "two arcs that end at the edge"},
        {{24.8, 25.74}, {25.76, 26, 0}, true, 2U, "two parts with different ends"},
        {{27, 28}, {28, 29, 0}, true, 1U, "two parts of an arc"},
        {{27, 28}, {28, 29, 0}, false, 1U, "the end and the start"},
        {{27, 28}, {29, 28, 0}, false, 1U, "the end and the end"},
        {{28, 27}, {28, 29, 0}, false, 1U, "the start and the start"},
        {{28, 27}, {29, 28, 0}, false, 1U, "the start and the end"},
        {{27, 28}, {27.9, 29, 0}, false, 2U, "two arcs with different ends"},
        {{27, 28}, {28, 29, 0.01}, false, 2U, "two arcs with a different end above"},
        {{24.8, 25.75}, {25.75, 26, 0.01}, true, 2U, "two parts with a different end above"}
    };
    static const Extra empty[EXTRAS] = {NOTHING, NOTHING, NOTHING};
    CpDsnJob bare = pair_job(0.0);
    check(only_extras(&bare, empty), "a board without arcs");
    const uint32_t before = result.unrouted;
    arc_line = (uint32_t)EXTRA_LINE;
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const double *first = cases[i].first;
        const double *second = cases[i].second;
        const Extra extras[EXTRAS] = {{LOCKED, 0U, {first[0], 15, first[1], 15}, 0.25, 0U},
            {LOCKED, 0U, {second[0], 15 + second[2], second[1], 15}, 0.25, 0U}, NOTHING};
        CpDsnJob job = pair_job(0.0);
        both_arcs = true;
        arc_next = cases[i].follows ? (uint32_t)EXTRA_LINE + 1U : 0U;
        check((bool)(only_extras(&job, extras) && result.unrouted == before + cases[i].open),
              cases[i].label);
    }
    /* The third arc starts in the middle of the first one, which has two parts. */
    static const Extra middle[EXTRAS] = {{LOCKED, 0U, {27, 15, 27.5, 15}, 0.25, 0U},
        {LOCKED, 0U, {27.5, 15, 28, 15}, 0.25, 0U}, {LOCKED, 0U, {27.5, 15, 27.5, 17}, 0.25, 0U}};
    CpDsnJob three = pair_job(0.0);
    arc_next = (uint32_t)EXTRA_LINE + 1U;
    check((bool)(only_extras(&three, middle) && result.unrouted == before + 2U), "an arc from the middle");
    /* A part after the last track of the job is not used. */
    static const Extra last[EXTRAS] = {{LOCKED, 0U, {24.8, 15, 25.75, 15}, 0.25, 0U}, NOTHING, NOTHING};
    extra_wires[1] = (CpDsnWire){{{MM(25.75), MM(15)}, {MM(26), MM(15)}}, 0U, MM(0.25), 0U, true, true, 0, true};
    three = pair_job(0.0);
    check((bool)(only_extras(&three, last) && result.unrouted == before + 1U), "the last part of the job");
    both_arcs = false;
    /* KiCad sees each contact of an arc with a track, also beside its line. */
    static const Extra beside[EXTRAS] = {{LOCKED, 0U, {27, 15, 28, 15}, 0.25, 0U},
        {LOCKED, 0U, {27, 15.2, 28, 15.2}, 0.25, 0U}, NOTHING};
    for (uint32_t i = 0U; i < 2U; ++i) {
        CpDsnJob two = pair_job(0.0);
        arc_line = (uint32_t)EXTRA_LINE + i;
        arc_next = 0U;
        check((bool)(only_extras(&two, beside) && result.unrouted == before + 1U), "an arc beside a track");
    }
    arc_line = (uint32_t)EXTRA_LINE;
    /* The first track of a job has no part before it. */
    static const Extra one[EXTRAS] = {{LOCKED, 0U, {24.8, 15, 28, 15}, 0.25, 0U}, NOTHING, NOTHING};
    CpDsnJob job = pair_job(0.0);
    arc_next = (uint32_t)EXTRA_LINE;
    check((bool)(only_extras(&job, one) && result.unrouted == before), "the first track of the job");
    arc_next = 0U;
    /* An arc in an oval pad, in a via and in a zone. */
    static const Extra inside[EXTRAS] = {{LOCKED, 0U, {24.8, 15, 25.2, 15}, 0.25, 0U}, NOTHING, NOTHING};
    const uint32_t spare = COUNT_OF(job_points);
    job = pair_job(0.0);
    extra_points[spare + 9U] = (CpBoardPoint){MM(24.9), MM(15)};
    extra_points[spare + 10U] = (CpBoardPoint){MM(25.1), MM(15)};
    ring_copper[COUNT_OF(job_copper)].shape = (CpDsnShape){spare + 9U, 2U, MM(1.5), false};
    check((bool)(only_extras(&job, inside) && result.unrouted == before + 1U), "an arc in an oval");
    static const Extra in_via[EXTRAS] = {{LOCKED, 0U, {27.95, 15, 28.05, 15}, 0.25, 0U}, OWN_VIA(LOCKED, 28), NOTHING};
    job = pair_job(0.0);
    check((bool)(only_extras(&job, in_via) && result.unrouted == before + 2U), "an arc in a via");
    static const Extra in_zone[EXTRAS] = {{LOCKED, 0U, {26.5, 15, 27.5, 15}, 0.25, 0U}, NOTHING, NOTHING};
    const CpDsnPlane zone = {0U, 0U, spare + 2U, 4U, 0, CP_DSN_PLANE_JOINS};
    job = pair_job(0.0);
    job.planes = &zone;
    job.plane_count = 1U;
    check((bool)(only_extras(&job, in_zone) && result.unrouted == before && result.by_zones == 1U),
          "an arc in a zone");
    arc_line = 0U;
}

/* The form of a pad with a circle or an arc is not known. Only its position is in its copper. */
static void test_vague_joins(void)
{
    static const struct {
        uint32_t pad;
        Extra track;
        bool arc;
        uint32_t open;
        const char *label;
    } cases[] = {
        {6U, {LOCKED, 0U, {25.124, 15, 28, 15}, 0.25, 0U}, false, 0U, "a track on the position"},
        {6U, {LOCKED, 0U, {25.126, 15, 28, 15}, 0.25, 0U}, false, 1U, "a track beside the position"},
        {6U, {LOCKED, 0U, {25, 15, 28, 15}, 0.25, 0U}, true, 1U, "an arc from the position"},
        {6U, {LOCKED, 0U, {25.3, 15, 28, 15}, 0.25, 2U}, false, 0U, "a track at the hole"},
        {0U, {LOCKED, 0U, {5.124, 5, 9, 5}, 0.25, 0U}, false, 0U, "a track in a polygon"},
        {0U, {LOCKED, 0U, {5.126, 5, 9, 5}, 0.25, 0U}, false, 1U, "a track beside the position in a polygon"}
    };
    static const Extra empty[EXTRAS] = {NOTHING, NOTHING, NOTHING};
    CpDsnJob bare = pair_job(0.0);
    check(only_extras(&bare, empty), "a board without tracks");
    const uint32_t before = result.unrouted;
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const Extra extras[EXTRAS] = {cases[i].track, NOTHING, NOTHING};
        CpDsnJob job = pair_job(0.0);
        ring_pads[cases[i].pad].vague = true;
        arc_line = cases[i].arc ? (uint32_t)EXTRA_LINE : 0U;
        check((bool)(only_extras(&job, extras) && result.unrouted == before + cases[i].open), cases[i].label);
    }
    arc_line = 0U;
}

/* The position of a vague pad and a pad that is a polygon. */
static void test_vague_polygons(void)
{
    static const struct {
        double at;
        bool both;
        /* The polygon starts at 3 mm. */
        bool large;
        bool joined;
        const char *label;
    } cases[] = {
        {5.3, false, false, true, "a position in a polygon"},
        {5.3, false, true, true, "a position in a large polygon"},
        {5.285, false, false, true, "a position 0.015 mm in a polygon"},
        {5.275, false, false, false, "a position 0.005 mm in a polygon"},
        {5.2, false, false, false, "a position beside a polygon"},
        {5.3, true, false, false, "two vague pads"}
    };
    static const Extra empty[EXTRAS] = {NOTHING, NOTHING, NOTHING};
    static const CpBoardPoint corners[2][4] = {{SQUARE(5, 5)}, {SQUARE(5.77, 5)}};
    for (size_t i = 0U; i < 2U * COUNT_OF(cases); ++i) {
        const uint32_t vague = (uint32_t)(i % 2U);
        const size_t at = i / 2U;
        CpDsnJob job = pair_job(0.0);
        ring_pads[1].net = 0U;
        const uint32_t apart = only_extras(&job, empty) ? result.unrouted : 0U;
        memcpy(&extra_points[5U + 4U * vague], corners[0], sizeof corners[0]);
        memcpy(&extra_points[9U - 4U * vague], corners[1], sizeof corners[1]);
        if (cases[at].large) {
            extra_points[9U - 4U * vague].x = MM(3);
            extra_points[12U - 4U * vague].x = MM(3);
        }
        ring_pads[vague].position = (CpBoardPoint){MM(cases[at].at), MM(5)};
        ring_pads[vague].vague = true;
        ring_pads[1U - vague].position = (CpBoardPoint){MM(6), MM(5)};
        ring_pads[1U - vague].vague = cases[at].both;
        check((bool)(only_extras(&job, empty) && apart > 1U
                     && result.unrouted == apart - (cases[at].joined ? 1U : 0U)), cases[at].label);
    }
}

/* Two pads that are polygons have no width. So one point must be deep in both. */
static void test_polygon_joins(void)
{
    static const struct {
        CpBoardPoint first[4];
        CpBoardPoint second[4];
        bool joined;
        const char *label;
    } cases[] = {
#define BOX(x0, y0, x1, y1) {{MM(x0), MM(y0)}, {MM(x1), MM(y0)}, {MM(x1), MM(y1)}, {MM(x0), MM(y1)}}
        {{SQUARE(5, 5)}, {SQUARE(5, 5)}, true, "two equal pads"},
        {{SQUARE(5, 5)}, {SQUARE(5.5, 5.5)}, true, "two corners"},
        /* KiCad sees each contact of two upright rectangles with even sizes. */
        {{SQUARE(5, 5)}, {SQUARE(6, 5)}, true, "a common side"},
        {{SQUARE(5, 5)}, {SQUARE(5, 6)}, true, "a common side above"},
        {{SQUARE(5, 5)}, {SQUARE(6, 6)}, false, "a common corner"},
        {{SQUARE(5, 5)}, {SQUARE(6, 5.985)}, true, "0.015 mm of a common side"},
        {{SQUARE(5, 5)}, {SQUARE(6, 5.995)}, false, "0.005 mm of a common side"},
        {{SQUARE(5, 5)}, {SQUARE(5.995, 6)}, false, "0.005 mm of a common side above"},
        {{SQUARE(5, 5)}, {SQUARE(6.000002, 5)}, false, "two pads that are apart"},
        {{SQUARE(5, 5)}, {SQUARE(5, 6.000002)}, false, "a pad above that is apart"},
        /* The size of the second pad is odd, or it is not upright. */
        {{SQUARE(5, 5)}, BOX(5.5, 4.5, 6.500001, 5.5), false, "an odd width"},
        {{SQUARE(5, 5)}, BOX(5.5, 4.5, 6.5, 5.500001), false, "an odd height"},
        {{SQUARE(5, 5)}, BOX(5.475, 4.5, 6.475001, 5.5), true, "0.025 mm"},
        {{SQUARE(5, 5)}, BOX(5.485, 4.5, 6.485001, 5.5), false, "0.015 mm"},
        {{SQUARE(5, 5)}, {{MM(5.485), MM(4.5)}, {MM(6.5), MM(4.6)}, {MM(6.5), MM(5.6)}, {MM(5.485), MM(5.5)}}, false,
         "a pad that is not upright"},
        {{{MM(4.5), MM(4.5)}, {MM(5.485), MM(4.4)}, {MM(5.485), MM(5.4)}, {MM(4.5), MM(5.5)}}, {SQUARE(5.978, 5)}, false,
         "a first pad that is not upright"},
        {{SQUARE(5, 5)}, BOX(4, 4.9, 6, 5.1), true, "a cross"},
        {{SQUARE(5, 5)}, BOX(5.2, 5.2, 5.4, 5.4), true, "a small pad in a large one"},
        /* The two parts of an angle have two common sides (vme-wren). */
        {BOX(4.5, 4.5, 5.5, 4.8), BOX(4.5, 4.5, 4.7, 5.5), true, "an angle at the left"},
        {BOX(4.5, 5.2, 5.5, 5.5), BOX(5.3, 4.5, 5.5, 5.5), true, "an angle at the right"},
        /* A pad with an opening. */
        {{{MM(4.5), MM(4.5)}, {MM(5.5), MM(4.5)}, {MM(4.6), MM(4.6)}, {MM(4.5), MM(5.5)}},
         BOX(4.9, 4.9, 5.1, 5.1), false, "a pad in the opening of a different one"},
        {{{MM(4.5), MM(4.5)}, {MM(5.5), MM(4.5)}, {MM(4.6), MM(4.6)}, {MM(4.5), MM(5.5)}},
         BOX(4.8, 4, 6, 4.9), true, "the corner of the first pad"},
        {BOX(4, 4, 5.2, 4.9), {{MM(5.5), MM(4.5)}, {MM(5.5), MM(5.5)}, {MM(5.4), MM(4.6)}, {MM(4.5), MM(4.5)}},
         true, "the corner of the second pad"},
        {BOX(4.4, 4.9, 5.1, 5.1), {{MM(5.5), MM(4.5)}, {MM(5.5), MM(5.5)}, {MM(5.4), MM(4.6)}, {MM(4.5), MM(4.5)}},
         false, "a pad in the opening of the second pad"}
#undef BOX
    };
    static const Extra empty[EXTRAS] = {NOTHING, NOTHING, NOTHING};
    for (size_t i = 0U; i < 2U * COUNT_OF(cases); ++i) {
        const bool swap = (bool)(i % 2U == 1U);
        CpDsnJob job = pair_job(0.0);
        ring_pads[1].net = 0U;
        const uint32_t apart = only_extras(&job, empty) ? result.unrouted : 0U;
        memcpy(&extra_points[swap ? 9U : 5U], cases[i / 2U].first, sizeof cases[0].first);
        memcpy(&extra_points[swap ? 5U : 9U], cases[i / 2U].second, sizeof cases[0].second);
        for (uint32_t k = 0U; k < 2U; ++k) {
            const CpBoardPoint *points = &extra_points[5U + 4U * k];
            ring_pads[k].position.x = points[0].x + (points[2].x - points[0].x) / 4;
            ring_pads[k].position.y = points[0].y + (points[2].y - points[0].y) / 4;
        }
        check((bool)(only_extras(&job, empty) && apart > 1U
                     && result.unrouted == apart - (cases[i / 2U].joined ? 1U : 0U)), cases[i / 2U].label);
    }
    /* An angle has only upright sides, but it is not a rectangle. */
    static const CpBoardPoint angle[6] = {{MM(4.5), MM(4.5)}, {MM(5.5), MM(4.5)}, {MM(5.5), MM(4.7)},
                                          {MM(4.7), MM(4.7)}, {MM(4.7), MM(5.5)}, {MM(4.5), MM(5.5)}};
    static const CpBoardPoint beside[4] = {{MM(5.2), MM(5.2)}, {MM(5.6), MM(5.2)}, {MM(5.6), MM(5.6)},
                                           {MM(5.2), MM(5.6)}};
    const uint32_t spare = COUNT_OF(job_points) + 2U;
    CpDsnJob job = pair_job(0.0);
    ring_pads[1].net = 0U;
    const uint32_t apart = only_extras(&job, empty) ? result.unrouted : 0U;
    memcpy(&extra_points[5], angle, sizeof angle);
    ring_copper[0].shape.point_count = 6U;
    ring_pads[0].position = (CpBoardPoint){MM(4.6), MM(4.6)};
    memcpy(&extra_points[spare], beside, sizeof beside);
    ring_copper[1].shape = (CpDsnShape){spare, 4U, 0, true};
    ring_pads[1].position = (CpBoardPoint){MM(5.4), MM(5.4)};
    check((bool)(only_extras(&job, empty) && apart > 1U && result.unrouted == apart), "a pad in an angle");
}

/* L4 of the eighth review: the margins at a pad 5 with a different size in each direction. */
static void test_ring_lengths(void)
{
    static const Extra beside[EXTRAS] = {CORNER, NOTHING, NOTHING};
    static const struct {
        double y;
        /* Half of the width and of the height. */
        double wide;
        double high;
        bool vague;
        uint32_t near;
        const char *label;
    } cases[] = {
        /* The box of a pad with a circle gets the longer side of the pad, here 3 mm. */
        {9.7, 0.5, 1.5, true, 1U, "a high pad with a circle"},
        {9.6, 0.5, 1.5, true, 0U, "such a high pad far away"},
        {10.7, 1.5, 0.5, true, 1U, "a wide pad with a circle"},
        {10.6, 1.5, 0.5, true, 0U, "such a wide pad far away"},
        /* A different net at the hole of the ring. The outline of a polygon has an error. */
        {16.21, 1.5, 1, false, 1U, "0.01 mm from the hole"},
        {16.23, 1.5, 1, false, 0U, "0.03 mm from the hole"}
    };
    const uint32_t spare = COUNT_OF(job_points) + 2U;
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        CpDsnJob job = pair_job(cases[i].y);
        const int32_t x[2] = {MM(25 - cases[i].wide), MM(25 + cases[i].wide)};
        const int32_t y[2] = {MM(cases[i].y - cases[i].high), MM(cases[i].y + cases[i].high)};
        const CpBoardPoint area[4] = {{x[0], y[0]}, {x[1], y[0]}, {x[1], y[1]}, {x[0], y[1]}};
        keep_copper();
        memcpy(&extra_points[spare], area, sizeof area);
        /* Only its copper on the last layer, where the ring is. */
        ring_pads[5].first_copper += 1U;
        ring_pads[5].copper_count = 1U;
        ring_pads[5].net = cases[i].vague ? 0U : 1U;
        ring_pads[5].vague = cases[i].vague;
        ring_copper[ring_pads[5].first_copper].shape = (CpDsnShape){spare, 4U, 0, true};
        check((bool)(only_extras(&job, beside) && rings() == cases[i].near), cases[i].label);
    }
}

/* B1 and B2 of the seventh review, and the margin of the proof that a ring is not there. */
static void test_ring_margin(void)
{
    static const Extra beside[EXTRAS] = {CORNER, NOTHING, NOTHING};
    static const struct {
        Extra own;
        double margin;
        double opening;
        bool bare;
        uint32_t near;
        const char *label;
    } tracks[] = {
        /* The pad starts at 24.25 mm. */
        {OWN(LOCKED, 24.026), 0.0, 0.0, false, 1U, "a track at 0.099 mm"},
        {OWN(LOCKED, 24.024), 0.0, 0.0, false, 0U, "a track at 0.101 mm"},
        {OWN(LOCKED, 23.976), 0.05, 0.0, false, 1U, "the margin of the solder mask"},
        {OWN(LOCKED, 23.974), 0.05, 0.0, false, 0U, "beside this margin"},
        {OWN(LOCKED, 23.8), 0.0, 0.25, false, 1U, "the opening of an arc"},
        {OWN(LOCKED, 23.7), 0.0, 0.25, false, 0U, "beside this opening"},
        {{LOCKED, 3U, {24.1, 15, 22, 15}, 0.25, 2U}, 0.0, 0.0, true, 1U, "a track without a net"},
        {{LOCKED, 3U, {24.1, 15, 22, 15}, 0.25, 2U}, 0.0, 0.0, false, 0U, "a track of a different net"},
        {{LOCKED, 3U, {24.4, 15, 22, 15}, 0.25, 0U}, 0.0, 0.0, false, 0U, "a contact on a different layer"},
        {{LOCKED, 3U, {24.8, 15, 22, 15}, 0.25, 2U}, 0.0, 0.0, false, 1U, "a different net at the hole"}
    };
    for (size_t i = 0U; i < sizeof tracks / sizeof tracks[0]; ++i) {
        const Extra extras[EXTRAS] = {tracks[i].own, CORNER, NOTHING};
        CpDsnJob job = pair_job(0.0);
        job.contact_margin = MM(tracks[i].margin);
        job.bare_net = tracks[i].bare ? 3U : CP_BOARD_NONE;
        arc_opening = MM(tracks[i].opening);
        arc_line = arc_opening > 0 ? (uint32_t)EXTRA_LINE : 0U;
        check((bool)(only_extras(&job, extras) && rings() == tracks[i].near), tracks[i].label);
        arc_opening = 0;
        arc_line = 0U;
        check(!shorted(&job), "no certain contact");
    }
    static const struct {
        double y;
        uint32_t ring;
        uint32_t other;
        bool via;
        bool vague;
        bool vague_ring;
        uint32_t near;
        const char *label;
    } pads[] = {
        {15.9, CP_BOARD_NONE, CP_BOARD_NONE, false, false, false, 1U, "two pads without a net"},
        {16.55, CP_BOARD_NONE, CP_BOARD_NONE, false, false, false, 1U, "two near pads without a net"},
        {16.55, 0U, CP_BOARD_NONE, false, false, false, 1U, "a pad without a net"},
        {16.55, CP_BOARD_NONE, 1U, false, false, false, 0U, "a ring without a net"},
        {16.55, CP_BOARD_NONE, 1U, true, false, false, 1U, "a via without a net"},
        {16.55, 0U, 1U, true, false, false, 0U, "a via of a different net"},
        /* The box of the pad gets 1.5 mm on each side. */
        {18.05, 0U, 0U, false, true, false, 1U, "a pad with a circle"},
        {18.15, 0U, 0U, false, true, false, 0U, "such a pad far away"},
        {18.05, 0U, 0U, false, false, true, 1U, "a ring with a circle"},
        {15.9, 0U, 0U, false, true, false, 1U, "a contact with such a pad"},
        {15.9, 0U, 0U, false, false, true, 1U, "a contact with such a ring"}
    };
    for (size_t i = 0U; i < sizeof pads / sizeof pads[0]; ++i) {
        CpDsnJob job = pair_job(pads[i].y);
        keep_copper();
        ring_pads[6].net = pads[i].ring;
        ring_pads[5].net = pads[i].other;
        ring_pads[6].via = pads[i].via;
        ring_pads[5].vague = pads[i].vague;
        ring_pads[6].vague = pads[i].vague_ring;
        check((bool)(only_extras(&job, beside) && rings() == pads[i].near), pads[i].label);
        check(!shorted(&job), pads[i].label);
    }
    test_ring_lengths();
    /* Only the copper that can go is so large. The pad then starts at 23.5 mm. */
    static const Extra at_large[EXTRAS] = {OWN(LOCKED, 23.45), CORNER, NOTHING};
    CpDsnJob large = pair_job(0.0);
    ring_copper[ring_pads[6].first_copper + 1U].shape.width = MM(3);
    check((bool)(only_extras(&large, at_large) && rings() == 1U), "a track at the large copper");
    /* Two pieces of one pad without a net. The clearance is 0.01 mm. */
    static const Extra bare[EXTRAS] = {{LOCKED, 3U, {24.075, 15, 22, 15}, 0.25, 2U}, NOTHING, NOTHING};
    CpDsnClass thin[2];
    memcpy(thin, job_classes, sizeof thin);
    thin[0].clearance = thin[1].clearance = MM(0.01);
    CpDsnJob job = pair_job(0.0);
    job.classes = thin;
    job.bare_net = 3U;
    ring_copper[COUNT_OF(job_copper) + 2U] = ring_copper[COUNT_OF(job_copper) + 1U];
    ring_pads[6].copper_count = 3U;
    ring_pads[6].net = CP_BOARD_NONE;
    check((bool)(only_extras(&job, bare) && rings() == 0U), "the pieces of one pad");
}

/* A ring that is too near counts as a new error when the route can have changed something there.
 * KiCad reports all others before the route too. */
static void test_ring_changes(void)
{
    enum { NO_ZONE, SAME_ZONE, OTHER_ZONE };
    static const struct {
        Extra own;
        Extra other;
        int zone;
        uint32_t near;
        uint32_t old;
        const char *label;
    } cases[] = {
        {OWN(LOCKED, 25), BESIDE(LOCKED, 2U, 26), NO_ZONE, 0U, 1U, "nothing is new"},
        {OWN(OLD, 25), BESIDE(OLD, 2U, 26), NO_ZONE, 0U, 1U, "old tracks"},
        {OWN(LOCKED, 25), BESIDE(NEW, 2U, 26), NO_ZONE, 1U, 0U, "new copper beside the ring"},
        {OWN(NEW, 25), BESIDE(LOCKED, 2U, 26), NO_ZONE, 1U, 0U, "a new contact"},
        {OWN(NEW, 24.1), BESIDE(LOCKED, 2U, 26), NO_ZONE, 1U, 0U, "a new contact that is possible"},
        {NOTHING, BESIDE(LOCKED, 2U, 26), SAME_ZONE, 1U, 0U, "a zone of the net"},
        {OWN(LOCKED, 25), BESIDE(LOCKED, 2U, 26), OTHER_ZONE, 0U, 1U, "a zone of a different net"}
    };
    const uint32_t spare = COUNT_OF(job_points);
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const Extra extras[EXTRAS] = {cases[i].own, cases[i].other, NOTHING};
        const CpDsnPlane zone = {cases[i].zone == SAME_ZONE ? 0U : 1U, 2U, spare + 2U, 4U, 0,
                                 CP_DSN_PLANE_JOINS};
        CpDsnJob job = pair_job(0.0);
        job.planes = &zone;
        job.plane_count = cases[i].zone == NO_ZONE ? 0U : 1U;
        check((bool)(only_extras(&job, extras) && result.near_rings == cases[i].near
                     && result.old_rings == cases[i].old), cases[i].label);
    }
    /* Two rings. Pad 5 is 0.1 mm from pad 6. New copper is possibly on one of them or on none. */
    static const struct {
        Source first;
        Source second;
        uint32_t near;
        uint32_t old;
    } pairs[] = {{LOCKED, LOCKED, 0U, 2U}, {NEW, LOCKED, 2U, 0U}, {LOCKED, NEW, 2U, 0U}, {NEW, NEW, 2U, 0U}};
    for (size_t i = 0U; i < sizeof pairs / sizeof pairs[0]; ++i) {
        const Extra extras[EXTRAS] = {OWN(pairs[i].first, 25),
            {pairs[i].second, 1U, {25, 13.4, 22, 13.4}, 0.25, 2U}, NOTHING};
        CpDsnJob job = pair_job(13.4);
        ring_pads[5].net = 1U;
        check((bool)(only_extras(&job, extras) && result.near_rings == pairs[i].near
                     && result.old_rings == pairs[i].old), "the changes of two rings");
    }
    /* The hole of the other pad is always there, and the edge and the areas too. */
    static const Extra hole[EXTRAS] = {OWN(LOCKED, 25), NOTHING, NOTHING};
    static const Extra new_hole[EXTRAS] = {OWN(NEW, 25), NOTHING, NOTHING};
    const CpDsnKeepout rule = {{{4U, 0U}}, {spare + 1U, 1U, MM(1), false}, false, false, 0, 0, true,
                               CP_BOARD_NONE, {{0U, 0U}}};
    for (uint32_t i = 0U; i < 3U; ++i) {
        CpDsnJob job = pair_job(i == 0U ? 13.4 : 0.0);
        ring_pads[5].net = 1U;
        job.hole_clearance = i == 0U ? MM(0.66) : job.hole_clearance;
        job.edge_clearance = i == 1U ? MM(4.26) : job.edge_clearance;
        job.keepouts = i == 2U ? &rule : job.keepouts;
        check((bool)(only_extras(&job, hole) && result.near_rings == 0U && result.old_rings == 1U),
              "an old ring near a hole, the edge or a rule area");
        check((bool)(only_extras(&job, new_hole) && result.near_rings == 1U && result.old_rings == 0U),
              "a new ring there");
    }
}

/* Areas that connect, and rule areas (L3 of the seventh review). */
static void test_ring_areas(void)
{
    static const Extra left[EXTRAS] = {{LOCKED, 2U, {24.45, 14, 24.45, 16}, 0.25, 2U}, NOTHING, NOTHING};
    static const Extra connected[EXTRAS] = {OWN(LOCKED, 25), NOTHING, NOTHING};
    static const struct {
        double width;
        uint32_t net;
        uint64_t span;
        uint32_t near;
        const char *label;
    } copper[] = {
        /* The area is at 26.2 mm, and the ring ends at 25.75 mm. */
        {0.8, 0U, 4U, 1U, "an area of the same net"},
        {0.6, 0U, 4U, 0U, "such an area at 0.15 mm"},
        {0.8, 0U, 0U, 0U, "an area that connects nothing"},
        {0.8, 0U, 3U, 0U, "an area on different layers"},
        {0.8, 2U, 4U, 0U, "an area of a different net"},
        {0.8, CP_BOARD_NONE, 4U, 1U, "an area without a net"}
    };
    static const struct {
        double width;
        bool vias;
        bool pads;
        bool via;
        uint32_t near;
        const char *label;
    } rules[] = {
        {1.0, false, true, false, 1U, "a pad in an area without pads"},
        {0.8, false, true, false, 0U, "a pad beside such an area"},
        {1.0, true, false, false, 0U, "a pad in an area without vias"},
        {1.0, true, false, true, 1U, "a via in an area without vias"},
        {1.0, false, true, true, 0U, "a via in an area without pads"}
    };
    const uint32_t spare = COUNT_OF(job_points);
    for (size_t i = 0U; i < sizeof copper / sizeof copper[0]; ++i) {
        const CpDsnKeepout area = {{{4U, 0U}}, {spare + 1U, 1U, MM(copper[i].width), false}, true, true,
                                   MM(0.1), 0, false, copper[i].net, {{copper[i].span, 0U}}};
        CpDsnJob job = pair_job(0.0);
        job.keepouts = &area;
        check((bool)(only_extras(&job, left) && rings() == copper[i].near), copper[i].label);
        check(!shorted(&job), copper[i].label);
    }
    for (size_t i = 0U; i < sizeof rules / sizeof rules[0]; ++i) {
        const CpDsnKeepout area = {{{4U, 0U}}, {spare + 1U, 1U, MM(rules[i].width), false}, false,
                                   rules[i].vias, 0, 0, rules[i].pads, CP_BOARD_NONE, {{0U, 0U}}};
        CpDsnJob job = pair_job(0.0);
        job.keepouts = &area;
        ring_pads[6].via = rules[i].via;
        check((bool)(only_extras(&job, connected) && rings() == rules[i].near), rules[i].label);
    }
    /* An area can be larger than its copper, so a contact with it is not certain. */
    static const Extra fresh[EXTRAS] = {OWN(NEW, 25), NOTHING, NOTHING};
    const CpDsnKeepout on_ring = {{{4U, 0U}}, {spare + 1U, 1U, MM(1.4), false}, true, true, MM(0.1), 0,
                                  AREA_REST};
    CpDsnJob job = pair_job(0.0);
    job.keepouts = &on_ring;
    check((bool)(only_extras(&job, fresh) && rings() == 1U), "an area on the ring");
    /* The clearance of an area is larger than that of all other copper. */
    const CpDsnKeepout wide = {{{4U, 0U}}, {spare + 1U, 1U, MM(0.1), false}, true, true, MM(0.5), 0,
                               AREA_REST};
    job = pair_job(0.0);
    job.keepouts = &wide;
    check((bool)(only_extras(&job, connected) && rings() == 1U), "a large clearance of an area");
    /* A via with a narrow ring: the hole needs more space than the copper. The hole starts at
     * 26.11 mm, which is 0.36 mm from the ring. */
    static const Extra via[EXTRAS] = {OWN(LOCKED, 25), {LOCKED, 2U, {26.26, 15, 26.26, 15}, 0.6, 0U},
                                      NOTHING};
    for (uint32_t i = 0U; i < 2U; ++i) {
        job = pair_job(0.0);
        job.hole_clearance = i == 0U ? MM(0.37) : MM(0.35);
        check((bool)(only_extras(&job, via) && rings() == 1U - i), "the hole of a via");
    }
    /* The check needs one piece for each area, but only when a pad can lose copper. */
    CpSesWork small = work;
    small.item_capacity = COUNT_OF(ring_copper) + job.plane_count + 2U;
    job = pair_job(0.0);
    (void)only_extras(&job, connected);
    small.item_capacity = job.copper_count + job.plane_count + 1U + 1U + 1U;
    check(cp_ses_check(&job, &session, &small, &result, &error), "space for the areas");
    small.item_capacity--;
    check((bool)(!cp_ses_check(&job, &session, &small, &result, &error)
                 && cp_text_is(error.reason, "session_limit")), "no space for the areas");
    /* Without such copper, the areas need no space. */
    for (uint32_t i = 0U; i < job.copper_count; ++i) {
        ring_copper[i].hole_only = false;
    }
    check(cp_ses_check(&job, &session, &small, &result, &error), "a board without such copper");
}

/* L1 of the sixth review: a contact at each side of the pad, also outside the copper of the
 * ring itself. */
static void test_ring_sides(void)
{
    static const Extra sides[][EXTRAS] = {
        {OWN_VIA(NEW, 23.6), BESIDE(LOCKED, 2U, 25.55), NOTHING},
        {OWN_VIA(NEW, 26.4), BESIDE(LOCKED, 2U, 25.55), NOTHING},
        {{NEW, 0U, {25, 13.6, 25, 13.6}, 0.6, 0U}, BESIDE(LOCKED, 2U, 25.55), NOTHING},
        {{NEW, 0U, {25, 16.4, 25, 16.4}, 0.6, 0U}, BESIDE(LOCKED, 2U, 25.55), NOTHING}
    };
    static const Extra hole[EXTRAS] = {
        {NEW, 0U, {26.5, 15, 28, 15}, 0.25, 2U}, BESIDE(LOCKED, 2U, 25.55), NOTHING
    };
    static const Extra outside[EXTRAS] = {
        {NEW, 0U, {26.53, 15, 28, 15}, 0.25, 2U}, BESIDE(LOCKED, 2U, 25.55), NOTHING
    };
    for (size_t i = 0U; i < sizeof sides / sizeof sides[0]; ++i) {
        CpDsnJob job = pair_job(0.0);
        ring_copper[COUNT_OF(job_copper)].shape.width = MM(2.5);
        check((bool)(!only_extras(&job, sides[i]) && cp_text_is(error.reason, "session_short")
                     && session.line == (uint32_t)EXTRA_LINE), "a contact at one side");
    }
    /* The hole is from 26 mm to 26.4 mm, and the copper ends at 25.75 mm. */
    CpDsnJob job = pair_job(0.0);
    ring_pads[6].hole.first_point = COUNT_OF(job_points) + 1U;
    check((bool)(!only_extras(&job, hole) && cp_text_is(error.reason, "session_short")),
          "a hole outside the copper");
    check((bool)(only_extras(&job, outside) && result.near_rings == 1U), "beside such a hole");
}

/* The limits of each distance to a ring. */
static void test_ring_limits(void)
{
    static const Extra connected[EXTRAS] = {OWN(NEW, 25), NOTHING, NOTHING};
    static const Extra before[EXTRAS] = {OWN(LOCKED, 25), NOTHING, NOTHING};
    static const Extra both[EXTRAS] = {
        OWN(NEW, 25), {NEW, 1U, {25, 13, 22, 13}, 0.25, 2U}, NOTHING
    };
    static const struct {
        Extra beside;
        bool good;
    } contacts[] = {{BESIDE(LOCKED, 2U, 25.8747), false}, {BESIDE(LOCKED, 2U, 25.8749), true},
                    {BESIDE(LOCKED, 2U, 25.8751), true}};
    static const struct {
        double copper;
        double edge;
        uint32_t near;
    } gaps[] = {{0.1501, 0.0, 0U}, {0.1503, 0.0, 1U}, {0.0, 4.2501, 0U}, {0.0, 4.2503, 1U}};
    const uint32_t spare = COUNT_OF(job_points);
    for (size_t i = 0U; i < sizeof contacts / sizeof contacts[0]; ++i) {
        const Extra extras[EXTRAS] = {OWN(NEW, 25), contacts[i].beside, NOTHING};
        CpDsnJob job = pair_job(0.0);
        const bool ok = only_extras(&job, extras);
        check((bool)(ok == contacts[i].good && (!ok || result.near_rings == 1U)), "almost a contact");
    }
    /* An area at 0.15 mm, and the edge at 4.25 mm. */
    for (size_t i = 0U; i < sizeof gaps / sizeof gaps[0]; ++i) {
        CpDsnKeepout area = {{{4U, 0U}}, {spare + 1U, 1U, MM(0.6), false}, true, true,
                             MM(gaps[i].copper), 0, AREA_REST};
        CpDsnClass thin[2];
        memcpy(thin, job_classes, sizeof thin);
        thin[0].clearance = MM(0.1);
        CpDsnJob job = pair_job(0.0);
        job.classes = thin;
        job.keepouts = &area;
        job.keepout_count = 1U;
        job.edge_clearance = MM(gaps[i].edge);
        check((bool)(only_extras(&job, connected) && result.near_rings == gaps[i].near),
              "the tolerance of an area and of the edge");
    }
    /* The route changed nothing here. */
    CpDsnKeepout area = {{{4U, 0U}}, {spare + 1U, 1U, MM(0.6), false}, true, true, MM(0.2), 0,
                         AREA_REST};
    CpDsnJob job = pair_job(0.0);
    job.keepouts = &area;
    check((bool)(only_extras(&job, before) && result.near_rings == 0U && result.old_rings == 1U),
          "an old ring near an area");
    /* A hole in the board is 0.454 mm from the ring. */
    CpDsnContour lines[2] = {job_contours[0], {spare + 6U, 3U, true}};
    job = pair_job(0.0);
    job.contours = lines;
    job.edge_clearance = MM(0.455);
    check((bool)(only_extras(&job, connected) && result.near_rings == 1U), "a hole in the board");
    job.edge_clearance = MM(0.453);
    check((bool)(only_extras(&job, connected) && result.near_rings == 0U), "far from such a hole");
    /* The pad without a net has the clearance of the class Default. The distance is 0.25 mm. */
    for (uint32_t i = 0U; i < 2U; ++i) {
        job = pair_job(16.2);
        keep_copper();
        ring_pads[5].net = CP_BOARD_NONE;
        ring_copper[ring_pads[5].first_copper].shape.width = MM(0.4);
        ring_copper[ring_pads[5].first_copper + 1U].shape.width = MM(0.4);
        job.default_class = i;
        check((bool)(only_extras(&job, connected) && result.near_rings == i), "the class Default");
    }
    /* Only the clearance of a hole is so large. The hole is 0.65 mm from the ring. */
    job = pair_job(15.0);
    extra_points[spare].x = MM(26.6);
    ring_pads[5].position = extra_points[spare];
    ring_pads[5].net = 1U;
    ring_copper[ring_pads[5].first_copper].shape.width = MM(0.4);
    ring_copper[ring_pads[5].first_copper + 1U].shape.width = MM(0.4);
    job.hole_clearance = MM(0.66);
    check((bool)(only_extras(&job, connected) && result.near_rings == 1U), "a hole far to the right");
    job.hole_clearance = MM(0.64);
    check((bool)(only_extras(&job, connected) && result.near_rings == 0U), "a hole farther away");
    /* When both rings come back, their copper has 0.5 mm. A hole is 1.05 mm from the ring. */
    job = pair_job(13.0);
    ring_pads[5].net = 1U;
    job.hole_clearance = MM(1.1);
    check((bool)(only_extras(&job, both) && result.near_rings == 2U), "two rings and their holes");
    job.hole_clearance = MM(1.04);
    check((bool)(only_extras(&job, both) && result.near_rings == 0U), "two rings far from the holes");
}

/* L4 of the sixth review: new copper near a filled zone of a different net. */
static void test_refill(void)
{
#define TRACK(source, net, y, layer) {source, net, {10, y, 14, y}, 0.25, layer}
    static const Extra ring[EXTRAS] = {OWN_VIA(NEW, 24.2), NOTHING, NOTHING};
    static const struct {
        Extra extra;
        uint32_t net;
        CpDsnPlaneUse use;
        double clearance;
        bool refill;
        const char *label;
    } cases[] = {
        /* The zone is from 22 mm, 12 mm to 28 mm, 18 mm, on the last layer. */
        {{NEW, 0U, {23, 13, 24, 13}, 0.25, 2U}, 1U, CP_DSN_PLANE_JOINS, 0, true, "a track in a zone"},
        {{NEW, 0U, {23, 13, 24, 13}, 0.25, 2U}, 1U, CP_DSN_PLANE_PARTLY, 0, true, "a zone with a hole"},
        {{NEW, 0U, {23, 13, 24, 13}, 0.25, 2U}, CP_BOARD_NONE, CP_DSN_PLANE_APART, 0, true,
         "a zone without a net"},
        {{NEW, 0U, {23, 13, 23, 13}, 0.6, 0U}, 1U, CP_DSN_PLANE_JOINS, 0, true, "a via in a zone"},
        {{NEW, 1U, {23, 13, 24, 13}, 0.25, 2U}, 1U, CP_DSN_PLANE_JOINS, 0, false, "the same net"},
        {{NEW, 0U, {23, 13, 24, 13}, 0.25, 0U}, 1U, CP_DSN_PLANE_JOINS, 0, false, "a different layer"},
        {{LOCKED, 0U, {23, 13, 24, 13}, 0.25, 2U}, 1U, CP_DSN_PLANE_JOINS, 0, false, "a locked track"},
        {{OLD, 0U, {23, 13, 24, 13}, 0.25, 2U}, 1U, CP_DSN_PLANE_JOINS, 0, false, "an old track"},
        /* The track ends 0.1 mm or 0.3 mm from the zone. The clearance is 0.2 mm. */
        {{NEW, 0U, {21.775, 13, 20, 13}, 0.25, 2U}, 1U, CP_DSN_PLANE_JOINS, 0, true, "near a zone"},
        {{NEW, 0U, {21.575, 13, 20, 13}, 0.25, 2U}, 1U, CP_DSN_PLANE_JOINS, 0, false, "far enough"},
        {{NEW, 0U, {21.475, 13, 20, 13}, 0.25, 2U}, 1U, CP_DSN_PLANE_JOINS, 0.5, true,
         "the clearance of the zone"}
    };
#undef TRACK
    const uint32_t spare = COUNT_OF(job_points);
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const Extra extras[EXTRAS] = {cases[i].extra, NOTHING, NOTHING};
        const CpDsnPlane zone = {cases[i].net, 2U, spare + 2U, 4U, MM(cases[i].clearance),
                                 cases[i].use};
        CpDsnJob job = pair_job(0.0);
        job.planes = &zone;
        job.plane_count = 1U;
        check((bool)(only_extras(&job, extras) && result.refill_zones == cases[i].refill),
              cases[i].label);
    }
    /* The pad has its copper, but the filling in the file can be older. */
    static const Extra before[EXTRAS] = {OWN(LOCKED, 25), NOTHING, NOTHING};
    const CpDsnPlane around = {1U, 2U, spare + 2U, 4U, 0, CP_DSN_PLANE_JOINS};
    CpDsnJob old = pair_job(0.0);
    old.planes = &around;
    old.plane_count = 1U;
    check((bool)(only_extras(&old, before) && result.refill_zones), "an old ring in a zone");
    /* The zone starts at 25.8 mm. Only the ring is near it. */
    CpDsnPlane zone = {1U, 2U, spare + 2U, 4U, 0, CP_DSN_PLANE_JOINS};
    CpDsnJob job = pair_job(0.0);
    job.planes = &zone;
    job.plane_count = 1U;
    extra_points[spare + 2U].x = MM(25.8);
    extra_points[spare + 5U].x = MM(25.8);
    check((bool)(only_extras(&job, ring) && result.refill_zones), "a ring near a zone");
    /* The clearance of the pad, and copper without a net. */
    extra_points[spare + 2U].x = MM(26);
    extra_points[spare + 5U].x = MM(26);
    check((bool)(only_extras(&job, ring) && !result.refill_zones), "a ring at 0.25 mm");
    ring_pads[6].clearance = MM(0.3);
    check((bool)(only_extras(&job, ring) && result.refill_zones), "the clearance of the ring");
    zone.net = CP_BOARD_NONE;
    zone.use = CP_DSN_PLANE_APART;
    ring_pads[6].net = CP_BOARD_NONE;
    check((bool)(only_extras(&job, before) && result.refill_zones), "a ring and a zone without a net");
    zone.net = 1U;
    zone.use = CP_DSN_PLANE_JOINS;
    ring_pads[6].net = 0U;
    ring_copper[COUNT_OF(job_copper) + 1U].layers.bits[0] = 2U;
    zone.layer = 0U;
    check((bool)(only_extras(&job, ring) && !result.refill_zones), "copper that was there before");
}

/* L2 of the sixth review, and the limits of the distance between two holes. */
static void test_hole_limits(void)
{
#define HOLE(source, net, x, width) {source, net, {x, 17, x, 17}, width, 0U}
    static const struct {
        Extra extras[EXTRAS];
        double distance;
        uint32_t near;
        const char *label;
    } cases[] = {
        {{HOLE(NEW, 0U, 18, 0.6), HOLE(NEW, 0U, 18.5499, 0.6), NOTHING}, 0.25, 0U, "in the tolerance"},
        {{HOLE(NEW, 0U, 18, 0.6), HOLE(NEW, 0U, 18.5497, 0.6), NOTHING}, 0.25, 2U, "0.3 um too near"},
        {{HOLE(NEW, 0U, 18, 0.6), HOLE(NEW, 0U, 18.9, 0.8), NOTHING}, 0.56, 2U, "two types"},
        {{HOLE(NEW, 0U, 18, 0.6), HOLE(NEW, 0U, 18.9, 0.8), NOTHING}, 0.54, 0U, "two types far away"},
        {{HOLE(NEW, 0U, 18, 0.8), HOLE(NEW, 0U, 19, 0.8), NOTHING}, 0.61, 2U, "two large vias"},
        {{HOLE(NEW, 0U, 18, 0.8), HOLE(NEW, 0U, 19, 0.8), NOTHING}, 0.59, 0U, "two large far vias"}
    };
    static const Extra old[EXTRAS] = {HOLE(OLD, 0U, 18, 0.6), NOTHING, NOTHING};
    static const Extra one[EXTRAS] = {HOLE(NEW, 0U, 26.2, 0.6), NOTHING, NOTHING};
#undef HOLE
    static const struct {
        double distance;
        double drill;
        uint32_t near;
    } areas[] = {{1.66, 0.4, 1U}, {1.64, 0.4, 0U}, {1.9, 0.0, 0U}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        CpDsnJob job = test_job();
        static CpDsnClass two[2];
        memcpy(two, job_classes, sizeof two);
        /* The large via is the via of the class. */
        two[0].via = cases[i].extras[0].width > 0.7 ? 1U : 0U;
        job.classes = two;
        job.hole_to_hole = MM(cases[i].distance);
        if (two[0].via == 0U && cases[i].extras[1].width > 0.7) {
            /* The router can move a via of the board with a different type. */
            Extra extras[EXTRAS];
            memcpy(extras, cases[i].extras, sizeof extras);
            extras[1].source = OLD;
            check(only_extras(&job, extras), "an old via with a different type");
            extra_vias[0].position.x = MM(10);
            check((bool)(cp_ses_check(&job, &session, &work, &result, &error)
                         && result.near_vias == cases[i].near), cases[i].label);
            continue;
        }
        check((bool)(only_extras(&job, cases[i].extras) && result.near_vias == cases[i].near),
              cases[i].label);
    }
    CpDsnJob job = test_job();
    check((bool)(only_extras(&job, old) && result.near_vias == 0U && !result.distances_open),
          "a via that stays");
    /* The round hole of a pad at 26.2 mm, 15 mm. */
    for (size_t i = 0U; i < sizeof areas / sizeof areas[0]; ++i) {
        const CpDsnKeepout hole = {{{7U, 0U}}, {COUNT_OF(job_points) + 1U, 1U, 1000, false}, false,
                                   true, 0, MM(areas[i].drill), AREA_REST};
        job = pair_job(0.0);
        job.keepouts = &hole;
        job.keepout_count = 1U;
        job.hole_to_hole = MM(areas[i].distance);
        check((bool)(only_extras(&job, one) && result.near_vias == areas[i].near), "the hole of a pad");
    }
}

/* A locked track is only for its own net, and its width is not a rule for new tracks. */
static void test_other_locked(void)
{
    static const Extra locked[EXTRAS] = {{LOCKED, 1U, {12, 8, 16, 8}, 0.25, 2U}, NOTHING, NOTHING};
    static const Extra narrow[EXTRAS] = {
        {LOCKED, 0U, {12, 8, 16, 8}, 0.15, 2U}, {NEW, 0U, {12, 9, 16, 9}, 0.15, 2U}, NOTHING
    };
    for (uint32_t net = 0U; net < 3U; ++net) {
        CpDsnJob job = pair_job(0.0);
        check(only_extras(&job, locked), "a locked track");
        session.wires[0].net = net;
        const bool ok = cp_ses_check(&job, &session, &work, &result, &error);
        check((bool)(ok == (net == 1U) && (ok || cp_text_is(error.reason, "session_locked"))),
              "a locked track with a different net");
    }
    static const Extra old[EXTRAS] = {{OLD, 1U, {12, 8, 16, 8}, 0.25, 2U}, NOTHING, NOTHING};
    for (uint32_t net = 0U; net < 3U; ++net) {
        CpDsnJob job = pair_job(0.0);
        check((bool)(only_extras(&job, old) && !result.distances_open), "an old track that stays");
        session.wires[0].net = net;
        check((bool)(cp_ses_check(&job, &session, &work, &result, &error)
                     && result.distances_open == (net != 1U)), "a new track in its place");
    }
    CpDsnJob job = pair_job(0.0);
    check((bool)(!only_extras(&job, narrow) && cp_text_is(error.reason, "session_width")),
          "the width of a locked track");
    /* The same for an unlocked track of a net with a lower or higher number. */
    static const Extra widths[2][EXTRAS] = {
        {{OLD, 0U, {12, 8, 16, 8}, 0.15, 2U}, {NEW, 1U, {12, 9, 16, 9}, 0.15, 2U}, NOTHING},
        {{OLD, 2U, {12, 8, 16, 8}, 0.15, 2U}, {NEW, 1U, {12, 9, 16, 9}, 0.15, 2U}, NOTHING}
    };
    for (size_t i = 0U; i < 2U; ++i) {
        job = pair_job(0.0);
        check((bool)(!only_extras(&job, widths[i]) && cp_text_is(error.reason, "session_width")),
              "the width of a track of a different net");
    }
    /* A zone that connects no pads does not permit a track on its layer. */
    static const Extra inside[EXTRAS] = {
        {NEW, 1U, {10, 10, 12, 10}, 0.25, 1U}, NOTHING, NOTHING
    };
    CpDsnPlane zone = job_planes[0];
    job = pair_job(0.0);
    job.planes = &zone;
    check((bool)(only_extras(&job, inside) && result.zone_tracks == 1U), "a track in its zone");
    zone.use = CP_DSN_PLANE_PARTLY;
    check((bool)(!only_extras(&job, inside) && cp_text_is(error.reason, "session_layer")),
          "a track in a zone that connects no pads");
}

/* The smallest limit that is sufficient. */
static uint64_t steps_for(Load *l, bool trial)
{
    uint64_t low = 0U;
    uint64_t high = WORK_LIMIT;
    while (high - low > 1U) {
        const CpSesWork some = {l->items, l->order, COUNT_OF(l->items), open_nets, SES_CAP,
                                low + (high - low) / 2U};
        const uint32_t tracks = l->result.wire_count;
        const uint32_t holes = l->result.via_count;
        cp_error_clear(&error);
        const bool ok = trial ? cp_ses_trial(&l->job, &l->result, &some, &error)
                              : cp_ses_check(&l->job, &l->result, &some, &result, &error);
        l->result.wire_count = tracks;
        l->result.via_count = holes;
        if (ok || !(cp_text_is(error.reason, "session_limit")
                    || cp_text_is(error.reason, "limit_exceeded"))) {
            high = some.steps;
        } else {
            low = some.steps;
        }
    }
    return high;
}

enum { COUNT_AREAS = 1000, COUNT_VIAS = 100, COUNT_RINGS = 100, COUNT_TRACKS = 200 };

static CpDsnKeepout count_areas[COUNT_AREAS];

static void load_areas(Load *l, uint32_t count)
{
    for (uint32_t k = 0U; k < count; ++k) {
        count_areas[k] = (CpDsnKeepout){{{1U, 0U}}, {0U, 1U, MM(0.1), false}, true, true, 0, 0,
                                       AREA_REST};
    }
    l->job.keepouts = count_areas;
    l->job.keepout_count = count;
    l->result.vias = vias;
    l->result.via_capacity = SES_CAP;
}

/* Each loop of the check uses the limit, so a large board does not need some hours. */
static void test_counted_work(void)
{
    Load *l = &work_load;
    /* Each new via is compared with each other via and area. */
    load_clear(l);
    load_areas(l, COUNT_AREAS);
    for (uint32_t i = 0U; i < (uint32_t)COUNT_VIAS; ++i) {
        vias[i] = (CpSesVia){{MM(10.0 + 3.0 * (double)i), MM(10)}, 0U, 0U, 1U, false, false, false};
    }
    l->result.via_count = COUNT_VIAS;
    check((bool)(steps_for(l, false) >= 4U * (uint64_t)COUNT_VIAS * (COUNT_AREAS + COUNT_VIAS)),
          "the work for the holes of new vias");
    /* Each ring that comes back is compared with each area. */
    uint64_t needed[2] = {0U, 0U};
    for (uint32_t ring = 0U; ring < 2U; ++ring) {
        load_clear(l);
        load_areas(l, COUNT_AREAS);
        for (uint32_t i = 0U; i < (uint32_t)COUNT_RINGS; ++i) {
            const double x = 10.0 + 4.0 * (double)i;
            const double at[4] = {x, 10.0, x + 1.0, 10.0};
            load_pad(l, x, 10.0);
            load_track(l, at, 0U, false, false);
            l->copper[i].hole_only = (bool)(ring == 1U);
            l->pads[i].hole = l->copper[i].shape;
        }
        needed[ring] = steps_for(l, false);
    }
    check((bool)(needed[1] >= needed[0] + (uint64_t)COUNT_RINGS * COUNT_AREAS),
          "the work for the areas at a ring");
    /* Each search looks at all tracks of the net. */
    load_clear(l);
    load_separate(l);
    check((bool)(steps_for(l, false) >= 2000000U), "the work for the tracks of a net");
    /* Each part of an arc in a pad is a search over all parts. */
    load_clear(l);
    load_pad(l, 10.0, 10.0);
    l->points[8] = l->pads[0].position;
    l->copper[0].shape = (CpDsnShape){8U, 1U, MM(1), false};
    for (uint32_t i = 0U; i < (uint32_t)COUNT_TRACKS; ++i) {
        const double at[4] = {10.0 + 0.0001 * (double)i, 10.0, 10.0001 + 0.0001 * (double)i, 10.0};
        load_track(l, at, 0U, true, false);
        l->wires[i].arc = true;
        l->wires[i].follows = (bool)(i > 0U);
    }
    check((bool)(steps_for(l, true) >= 32U * (uint64_t)COUNT_TRACKS * COUNT_TRACKS),
          "the work for the parts of an arc");
    /* The search for a point that is deep in two polygons. */
    for (uint32_t i = 0U; i < 2U; ++i) {
        load_clear(l);
        load_pad(l, 10.0, 10.0);
        load_pad(l, i == 0U ? 20.0 : 10.5, 10.0);
        needed[i] = steps_for(l, true);
    }
    check((bool)(needed[1] >= needed[0] + 4U * 8U * 16U), "the work for two polygons");
    /* The trial counts the areas and the outline for each unlocked track and via. */
    static CpDsnVia free_vias[COUNT_VIAS];
    static const struct {
        uint32_t tracks;
        uint32_t holes;
        uint32_t areas;
        uint32_t area_points;
        uint32_t edge_points;
    } trials[] = {{COUNT_TRACKS, 0U, COUNT_AREAS, 1U, 0U}, {0U, COUNT_VIAS, COUNT_AREAS, 1U, 0U},
                  {COUNT_TRACKS, 0U, 1U, COUNT_AREAS, 0U}, {COUNT_TRACKS, 0U, 0U, 1U, COUNT_AREAS}};
    for (size_t i = 0U; i < sizeof trials / sizeof trials[0]; ++i) {
        load_clear(l);
        load_areas(l, trials[i].areas);
        for (uint32_t k = 0U; k < trials[i].tracks; ++k) {
            const double at[4] = {10.0, 20.0 + 2.0 * (double)k, 12.0, 20.0 + 2.0 * (double)k};
            load_track(l, at, 0U, true, false);
            l->wires[k].locked = false;
        }
        for (uint32_t k = 0U; k < trials[i].holes; ++k) {
            free_vias[k] = (CpDsnVia){{MM(10.0 + 3.0 * (double)k), MM(10)}, 0U, 0U, false};
        }
        l->job.vias = free_vias;
        l->job.via_count = trials[i].holes;
        count_areas[0].shape = (CpDsnShape){8U, trials[i].area_points, MM(0.1), false};
        const CpDsnContour lines[2] = {{0U, 4U, false}, {8U, trials[i].edge_points, true}};
        l->job.contours = lines;
        l->job.contour_count = trials[i].edge_points > 0U ? 2U : 1U;
        l->result.via_count = 0U;
        const uint64_t per_piece = (uint64_t)COUNT_AREAS * (trials[i].areas > 1U ? 1U : 3U);
        check((bool)(steps_for(l, true) >= per_piece * (trials[i].tracks + trials[i].holes)),
              "the work of the trial");
    }
}

/* L5 of the sixth review: a short circuit that is on the board before the router starts. */
static void test_board_short(void)
{
#define ACROSS(source, net, layer) {source, net, {14, 7, 14, 9}, net == 3U ? 0.4003 : 0.25, layer}
#define ALONG(y) {LOCKED, 0U, {12, y, 16, y}, 0.25, 2U}
    static const struct {
        Extra extras[EXTRAS];
        double other;
        bool good;
        const char *label;
    } cases[] = {
        {{ALONG(8), ACROSS(LOCKED, 2U, 2U), NOTHING}, 0, false, "two locked tracks"},
        {{ALONG(8), ACROSS(OLD, 2U, 2U), NOTHING}, 0, false, "an unlocked track"},
        {{ALONG(8), {OLD, 2U, {14, 8, 14, 8}, 0.6, 0U}, NOTHING}, 0, false, "a via on a track"},
        {{ALONG(8), ACROSS(LOCKED, 2U, 0U), NOTHING}, 0, true, "two layers"},
        {{ALONG(8), ACROSS(LOCKED, 0U, 2U), NOTHING}, 0, true, "one net"},
        {{ALONG(8), ACROSS(LOCKED, 3U, 2U), NOTHING}, 0, true, "a net that is not for the router"},
        {{ALONG(8), {LOCKED, 3U, {12, 7, 12, 9}, 0.4003, 2U}, NOTHING}, 0, true,
         "such a net to the left"},
        /* The error of a polygon is not a short circuit. */
        {{ALONG(8), {LOCKED, 2U, {12, 8.231, 16, 8.231}, 0.25, 2U}, NOTHING}, 0, true, "0.019 mm"},
        {{ALONG(8), {LOCKED, 2U, {12, 8.229, 16, 8.229}, 0.25, 2U}, NOTHING}, 0, false, "0.021 mm"},
        {{{LOCKED, 2U, {25, 14, 25, 16}, 0.25, 0U}, NOTHING, NOTHING}, 0, false, "a track on a pad"},
        {{NOTHING, NOTHING, NOTHING}, 15.6, true, "two pads"},
        {{BESIDE(LOCKED, 2U, 25.55), NOTHING, NOTHING}, 0, true, "a pad without its copper"},
        {{BESIDE(LOCKED, 2U, 25.05), NOTHING, NOTHING}, 0, false, "a track on the hole"},
        {{OWN(LOCKED, 25), BESIDE(LOCKED, 2U, 25.55), NOTHING}, 0, false, "a pad with its copper"},
        {{OWN(OLD, 25), BESIDE(OLD, 2U, 25.8751), NOTHING}, 0, true, "beside such a pad"},
        {{OWN(OLD, 25), BESIDE(OLD, 2U, 25.856), NOTHING}, 0, true, "0.019 mm on such a pad"},
        {{OWN(OLD, 25), BESIDE(OLD, 2U, 25.854), NOTHING}, 0, false, "0.021 mm on such a pad"}
    };
#undef ACROSS
#undef ALONG
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        CpDsnJob job = pair_job(cases[i].other);
        ring_pads[5].net = 1U;
        (void)only_extras(&job, cases[i].extras);
        reset();
        const bool ok = cp_ses_trial(&job, &session, &work, &error);
        check((bool)(ok == cases[i].good
                     && (ok ? session.net == CP_BOARD_NONE
                            : cp_text_is(error.reason, "board_short") && session.net < 3U
                                && error.status == CP_STATUS_INPUT)), cases[i].label);
        check((bool)(session.wire_count == 0U && session.via_count == 0U && session.line == 0U),
              "the session is empty");
    }
    /* The net of the message is the one that has a name. */
    static const Extra on_pad[EXTRAS] = {{LOCKED, 2U, {22, 15, 25, 15}, 0.25, 0U}, NOTHING, NOTHING};
    CpDsnJob job = pair_job(0.0);
    ring_pads[6].net = CP_BOARD_NONE;
    (void)only_extras(&job, on_pad);
    check((bool)(shorted(&job) && session.net == 2U), "a pad without a net on a track");
    /* A small overlap with new copper is refused. The tracks have 0.005 mm in common. */
    static const Extra overlap[EXTRAS] = {
        {LOCKED, 0U, {12, 8, 16, 8}, 0.25, 2U}, {NEW, 2U, {12, 8.245, 16, 8.245}, 0.25, 2U}, NOTHING
    };
    job = pair_job(0.0);
    check((bool)(!only_extras(&job, overlap) && cp_text_is(error.reason, "session_locked")),
          "a small overlap with new copper");
}

/* The board can have more tracks or vias than the memory of the session. */
static void test_trial_room(void)
{
    static CpSesVia guarded[2];
    static CpSesWire room[JOB_WIRES + 1];
    static const struct {
        uint32_t tracks;
        uint32_t holes;
        bool good;
    } cases[] = {{JOB_WIRES, 2U, true}, {JOB_WIRES, 1U, false}, {JOB_WIRES, 0U, false},
                 {JOB_WIRES - 1, 2U, false}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        CpDsnJob job = test_job();
        CpDsnVia two[2] = {job_vias[0], job_vias[0]};
        CpRouterSession small = {room, cases[i].tracks, 0U, guarded, cases[i].holes, 0U,
                                 components, SES_CAP, 0U, 0U};
        two[1].position = (CpBoardPoint){MM(18), MM(17)};
        two[1].net = 0U;
        job.vias = two;
        job.via_count = 2U;
        memset(guarded, 0x5A, sizeof guarded);
        memset(room, 0x5A, sizeof room);
        const CpSesVia mark = guarded[1];
        const CpSesWire last = room[JOB_WIRES - 1];
        cp_error_clear(&error);
        const bool ok = cp_ses_trial(&job, &small, &work, &error);
        check((bool)(ok == cases[i].good && (ok || cp_text_is(error.reason, "limit_exceeded"))),
              "the memory of the trial");
        check((bool)(ok || (memcmp(&guarded[1], &mark, sizeof mark) == 0
                            && memcmp(&room[JOB_WIRES - 1], &last, sizeof last) == 0)),
              "no value after the memory");
    }
}

/* Each limit that is too small refuses the session, and no wrong answer comes. */
static void test_small_work(void)
{
    CpDsnJob job = test_job();
    CpSesWork small = work;
    uint64_t low = 0U;
    uint64_t high = WORK_LIMIT;
    while (high - low > 1U) {
        small.steps = low + (high - low) / 2U;
        if (cp_ses_count(&job, &small, &result, &error)) {
            high = small.steps;
        } else {
            low = small.steps;
        }
    }
    check((bool)(high > 100U && high < 100000U), "the work of a small board");
    for (uint64_t steps = 1U; steps < 4U * high; steps += 1U + steps / 32U) {
        small.steps = steps;
        cp_error_clear(&error);
        const bool counted = cp_ses_count(&job, &small, &result, &error);
        check((bool)(counted == (steps >= high)
                     && (counted ? result.connections == 3U
                                 : cp_text_is(error.reason, "limit_exceeded"))), "a count");
    }
    uint32_t refused = 0U;
    bool good = false;
    for (uint64_t steps = high; steps < (uint64_t)WORK_LIMIT && !good; steps += 1U + steps / 32U) {
        small.steps = steps;
        reset();
        check(cp_ses_read(original, strlen(original), &job, &session, &error), "the session");
        good = cp_ses_check(&job, &session, &small, &result, &error);
        refused += good ? 0U : 1U;
        check((bool)(good ? result.unrouted == 0U && result.wires == 9U
                          : cp_text_is(error.reason, "session_limit") && session.line == 0U
                              && session.net == CP_BOARD_NONE), "a check");
    }
    check((bool)(good && refused > 3U), "the work of a session");
    small.steps = UINT64_MAX;
    check(cp_ses_count(&job, &small, &result, &error), "a limit that is too large");
}

typedef void (*JobChange)(CpDsnJob *job);
static CpDsnWire bad_wires[JOB_WIRES];
static CpDsnVia bad_vias[1];
static CpDsnCopper bad_copper[COUNT_OF(job_copper)];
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
static void wrong_default(CpDsnJob *job) { job->default_class = 2U; }
static void missing_via(CpDsnJob *job) { job->via_type_count = 1U; }
static void missing_point(CpDsnJob *job) { job->point_count--; }
static void missing_net(CpDsnJob *job) { job->net_count--; }
static void unlocked_sensitive(CpDsnJob *job) { bad_wires[0].locked = false; job->wires = bad_wires; }
static void no_width(CpDsnJob *job) { bad_wires[1].width = 0; job->wires = bad_wires; }
static void other_copper(CpDsnJob *job)
{
    bad_pads[0].first_copper = 1U;
    bad_pads[0].copper_count = 2U;
    job->pads = bad_pads;
}
static void two_outlines(CpDsnJob *job) { bad_contours[1].hole = false; job->contours = bad_contours; }
static void far_point(CpDsnJob *job) { bad_points[2].x = CP_DSN_MAX_NM + 1; job->points = bad_points; }

static CpDsnClass bad_classes[2];
static CpDsnPlane bad_plane;
static CpDsnKeepout bad_area;
static CpDsnViaType bad_types[2];

static void no_via(CpDsnJob *job) { bad_classes[0].via = CP_BOARD_NONE; job->classes = bad_classes; }
static void thin_class(CpDsnJob *job) { bad_classes[0].width = 999; job->classes = bad_classes; }
static void thin_track(CpDsnJob *job) { bad_wires[1].width = 999; job->wires = bad_wires; }
static void thin_via(CpDsnJob *job) { bad_types[1].size = 999; job->via_types = bad_types; }
static void track_layer(CpDsnJob *job) { bad_wires[1].layer = 3U; job->wires = bad_wires; }
static void plane_layer(CpDsnJob *job) { bad_plane.layer = 3U; job->planes = &bad_plane; }
static void plane_net(CpDsnJob *job) { bad_plane.net = JOB_NETS; job->planes = &bad_plane; }
static void no_drill(CpDsnJob *job) { bad_types[1].drill = 0; job->via_types = bad_types; }
static void wide_drill(CpDsnJob *job)
{
    bad_types[1].drill = CP_DSN_MAX_NM + 1;
    job->via_types = bad_types;
}
static void no_use(CpDsnJob *job)
{
    bad_area.tracks = false;
    bad_area.vias = false;
    job->keepouts = &bad_area;
}
static void bad_span(CpDsnJob *job) { bad_pads[0].span.bits[0] = 8U; job->pads = bad_pads; }
static void bad_drill(CpDsnJob *job)
{
    bad_pads[0].drill = (CpDsnShape){job->point_count, 1U, MM(1), false};
    job->pads = bad_pads;
}
static void bad_zone_clearance(CpDsnJob *job) { bad_plane.clearance = -1; job->planes = &bad_plane; }
static void bad_area_drill(CpDsnJob *job) { bad_area.drill = -1; job->keepouts = &bad_area; }
static void joined_nothing(CpDsnJob *job) { bad_plane.net = CP_BOARD_NONE; job->planes = &bad_plane; }
static void bare_routed(CpDsnJob *job) { job->bare_net = 0U; }
/* The record after the last net has good values, but it is not a net of the job. */
static void bare_missing(CpDsnJob *job)
{
    static CpDsnNet nets[JOB_NETS + 1];
    memcpy(nets, job_nets, sizeof job_nets);
    nets[JOB_NETS] = job_nets[JOB_NETS - 1];
    job->nets = nets;
    job->bare_net = JOB_NETS;
}
static void bad_opening(CpDsnJob *job) { bad_wires[0].opening = -1; job->wires = bad_wires; }
static void bad_margin(CpDsnJob *job) { job->contact_margin = -1; }
static void area_net(CpDsnJob *job) { bad_area.net = JOB_NETS; job->keepouts = &bad_area; }
static void area_layers(CpDsnJob *job) { bad_area.span.bits[0] = 8U; job->keepouts = &bad_area; }
static void odd_origin(CpDsnJob *job) { job->origin.x = 50; }
static void far_origin(CpDsnJob *job) { job->origin.y = CP_DSN_REACH_NM + CP_DSN_GRID_NM; }

static void far_end(CpDsnJob *job) { bad_wires[1].ends[1].x = CP_DSN_REACH_NM + 1; job->wires = bad_wires; }
static void far_low(CpDsnJob *job) { bad_wires[1].ends[0].y = -CP_DSN_REACH_NM - 1; job->wires = bad_wires; }
static void far_via(CpDsnJob *job) { bad_vias[0].position.y = CP_DSN_REACH_NM + 1; job->vias = bad_vias; }
static void far_pad(CpDsnJob *job) { bad_pads[7].position.x = CP_DSN_REACH_NM + 1; job->pads = bad_pads; }
static void high_layer(CpDsnJob *job) { bad_copper[0].layers.bits[1] = 1U; job->copper = bad_copper; }
static void two_points(CpDsnJob *job) { bad_copper[0].shape.point_count = 2U; job->copper = bad_copper; }
static void moved_pad(CpDsnJob *job) { bad_pads[0].position.x += MM(2); job->pads = bad_pads; }
static void pad_edge(CpDsnJob *job) { bad_pads[0].position.x += MM(0.5) - 100; job->pads = bad_pads; }
static void oval_edge(CpDsnJob *job) { bad_pads[3].position.y += MM(0.4) - 100; job->pads = bad_pads; }
static void three_points(CpDsnJob *job) { bad_copper[3].shape.point_count = 3U; job->copper = bad_copper; }
static void thick_area(CpDsnJob *job) { bad_copper[0].shape.width = 1000; job->copper = bad_copper; }
static void many_nets(CpDsnJob *job) { job->net_count = CP_DSN_MAX_RECORDS + 1; }
static void many_points(CpDsnJob *job)
{
    static CpBoardPoint points[CP_DSN_MAX_SHAPE_POINTS + 1];
    memcpy(points, job_points, sizeof job_points);
    job->points = points;
    job->point_count = COUNT_OF(points);
    bad_copper[0].shape.first_point = 0U;
    bad_copper[0].shape.point_count = CP_DSN_MAX_SHAPE_POINTS + 1;
    job->copper = bad_copper;
}

static void test_jobs(void)
{
    static const JobChange changes[] = {
        bare_routed, bare_missing, bad_opening, bad_margin, area_net, area_layers,
        bad_span, bad_drill, bad_zone_clearance, bad_area_drill, joined_nothing,
        no_outline, no_layer, many_layers, unknown_layer, no_routed_layer, no_array,
        negative_edge, missing_pads, missing_class, wrong_default, missing_via, missing_point,
        missing_net, unlocked_sensitive, no_width, other_copper, two_outlines, far_point,
        no_via, thin_class, thin_track, thin_via, no_drill, wide_drill, track_layer, plane_layer, plane_net,
        moved_pad, pad_edge, oval_edge, three_points, no_use, odd_origin, far_origin, far_end, far_low, far_via, far_pad, high_layer,
        two_points, thick_area, many_nets, many_points
    };
    for (size_t i = 0U; i < sizeof changes / sizeof changes[0]; ++i) {
        CpDsnJob job = test_job();
        memcpy(bad_wires, job_wires, sizeof bad_wires);
        memcpy(bad_vias, job_vias, sizeof bad_vias);
        memcpy(bad_copper, job_copper, sizeof bad_copper);
        memcpy(bad_pads, job_pads, sizeof bad_pads);
        memcpy(bad_contours, job_contours, sizeof bad_contours);
        memcpy(bad_points, job_points, sizeof bad_points);
        memcpy(bad_classes, job_classes, sizeof bad_classes);
        memcpy(bad_types, job_via_types, sizeof bad_types);
        bad_plane = job_planes[0];
        bad_area = job_keepouts[0];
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
    test_false_locked();
    test_missing_locked();
    test_unlocked();
    test_count();
    test_stubs();
    test_two_stubs();
    test_two_shapes();
    test_split_stub();
    test_oval_shape();
    test_round_oval();
    test_oval_stub();
    test_row();
    test_tolerance();
    test_edge_pads();
    test_touch();
    test_pad_over_zone();
    test_no_net();
    test_zone_edge();
    test_origin();
    test_same_locked();
    test_joined_centre();
    test_nets();
    test_layers();
    test_zone_tracks();
    test_outline();
    test_far_tracks();
    test_keepouts();
    test_area_on_pad();
    test_unused_copper();
    test_rings();
    test_ring_forms();
    test_ring_places();
    test_near_holes();
    test_complete();
    test_work();
    test_trial();
    test_ring_pairs();
    test_ring_doubts();
    test_sure_joins();
    test_arc_parts();
    test_vague_joins();
    test_vague_polygons();
    test_polygon_joins();
    test_ring_margin();
    test_ring_areas();
    test_ring_changes();
    test_ring_sides();
    test_ring_limits();
    test_refill();
    test_hole_limits();
    test_other_locked();
    test_counted_work();
    test_board_short();
    test_trial_room();
    test_small_work();
    test_values();
    test_rules();
    test_partial();
    test_syntax();
    test_limits();
    test_jobs();
    test_geometry();
    printf("%s: %d failures\n", failures == 0 ? "PASS" : "FAIL", failures);
    return failures == 0 ? 0 : 1;
}
