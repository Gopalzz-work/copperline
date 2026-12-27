/* Tests of the router process (R2).
 * Usage: copperline-router-tests <router> <router-fixtures> <work-directory>
 *        [real|environment|uncertain]
 * With "real" the router is Freerouting itself, and only the complete routes of
 * the test board and of a board with two net classes are tested. With "environment" one of the variables that change
 * the network settings of the router must be set, and no router can start. With
 * "uncertain" the program has the test faults: the identity of the private directory
 * is not known, and no directory handle closes. */
#ifndef COPPERLINE_TEST_WINDOWS
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/freerouting_result.h"
#include "../src/freerouting_run.h"
#include "../src/platform/platform.h"
#include "../src/text.h"
#include "test_ses_job.h"

enum {
    TEXT_CAP = 262144,
    SES_CAP = 1024,
    ITEM_CAP = 4096,
    FINE_PADS = 41,
    FINE_NETS = 17,
    NAMES = 16
};

static int failures = 0;
static char text[TEXT_CAP];
static char log_text[65536];
static char session_text[65536];
static char changed[65536];
static CpSesWire wires[SES_CAP];
static CpSesVia vias[SES_CAP];
static unsigned char components[SES_CAP];
static CpSesItem items[ITEM_CAP];
static uint32_t order[ITEM_CAP];
static uint32_t open_nets[SES_CAP];
static uint32_t links[ITEM_CAP];
static CpRouterStorage storage;
static CpRouterReport report;
static CpError error;
static const char *work_dir;
static CpRouterRequest request;
/* The work limit of the check, or 0 for the usual one. */
static uint64_t work_steps;

static void check(bool ok, const char *label)
{
    if (!ok) {
        failures++;
        printf("FAIL %s (reason %s: %s)\n%.400s\n", label, error.reason, error.message,
               log_text);
    }
}

static bool path_of(char *out, const char *dir, const char *name)
{
    int written = snprintf(out, CP_PATH_CAP, "%s/%s", dir, name);
    return (bool)(written > 0 && written < CP_PATH_CAP);
}

static size_t load(const char *dir, const char *name, char *out, size_t cap)
{
    char path[CP_PATH_CAP];
    FILE *file = path_of(path, dir, name) ? fopen(path, "rb") : NULL;
    size_t len = file == NULL ? 0U : fread(out, 1U, cap - 1U, file);
    out[len] = '\0';
    return file != NULL && fclose(file) == 0 ? len : 0U;
}

static void save(const char *name, const char *value)
{
    char path[CP_PATH_CAP];
    FILE *file = path_of(path, work_dir, name) ? fopen(path, "wb") : NULL;
    if (file == NULL || fputs(value, file) < 0 || fclose(file) != 0) {
        printf("FAIL cannot write %s\n", name);
        exit(1);
    }
}

static bool route(const CpDsnJob *job)
{
    const CpRouterStorage fresh = {
        text, sizeof text, log_text, sizeof log_text, {links, ITEM_CAP},
        {items, order, ITEM_CAP, open_nets, SES_CAP, work_steps},
        {wires, SES_CAP, 0U, vias, SES_CAP, 0U, components, SES_CAP, 0U, 0U}
    };
    storage = fresh;
    storage.session.line = 777U;
    storage.session.net = 3U;
    log_text[0] = '\0';
    cp_error_clear(&error);
    return cp_freerouting_route(job, &request, &storage, &report, &error);
}

/* Nothing of the router stays: only the files that the test made. */
static bool only(size_t expected)
{
    char names[NAMES][CP_NAME_CAP];
    size_t count = 0U;
    return (bool)(cp_platform_list_names(work_dir, names, NAMES, &count) == CP_SCAN_OK
                  && count == expected);
}

static void expect_failure(const char *mode, CpStatus status, const char *reason)
{
    CpDsnJob job = test_job();
    save("router-mode.txt", mode);
    bool routed = route(&job);
    check((bool)(!routed && error.status == status && cp_text_is(error.reason, reason)), mode);
    check((bool)(report.outcome == CP_ROUTER_FAILED && storage.session.wire_count == 0U
                 && storage.session.via_count == 0U && report.copper.nets == 0U
                 && report.copper.connections == 0U
                 && report.copper.custom_rules == CP_DSN_CUSTOM_UNKNOWN), "no tracks after a failure");
    check((bool)(status != CP_STATUS_TOOL || strncmp(reason, "router_", 7U) != 0
                 || (storage.session.line == 0U && storage.session.net == CP_BOARD_NONE)),
          "no position without a session");
    check(only(2U), "no file stays after a failure");
}

static void test_success(void)
{
    CpDsnJob job = test_job();
    save("session.ses", session_text);
    save("router-mode.txt", "complete");
    check(route(&job), "a complete route");
    check((bool)(report.outcome == CP_ROUTER_COMPLETE && !report.stopped
                 && report.copper.connections == 3U && report.copper.wires == 9U
                 && report.copper.vias == 4U
                 && report.copper.custom_rules == CP_DSN_CUSTOM_UNKNOWN), "the report of a complete route");
    /* L3 of the eighth review: the report says that the project has custom rules. */
    job.custom_rules = CP_DSN_CUSTOM_NOT_USED;
    check((bool)(route(&job) && report.copper.custom_rules == CP_DSN_CUSTOM_NOT_USED),
          "the report of a project with custom rules");
    job.custom_rules = CP_DSN_CUSTOM_NONE;
    check((bool)(route(&job) && report.copper.custom_rules == CP_DSN_CUSTOM_NONE),
          "the report of a project without custom rules");
    check(only(2U), "no file stays after a route");
    /* The variables for the router do not stay in this process. */
    char value[64];
    check((bool)(cp_platform_env_get("JAVA_TOOL_OPTIONS", value, sizeof value) == CP_ENV_ABSENT
                 && cp_platform_env_get("MALLOC_ARENA_MAX", value, sizeof value)
                        == CP_ENV_ABSENT), "the variables after a route");
    save("router-mode.txt", "stopped");
    check((bool)(route(&job) && report.stopped), "the router reached its own time limit");
}

static void test_partial(void)
{
    static const char via[] = "(via v0 258267 -100000\n        )";
    CpDsnJob job = test_job();
    const char *at = strstr(session_text, via);
    if (at == NULL) {
        check(false, "the session has the expected via");
        return;
    }
    int written = snprintf(changed, sizeof changed, "%.*s%s", (int)(at - session_text),
                           session_text, at + strlen(via));
    check(written > 0, "make a partial session");
    save("session.ses", changed);
    save("router-mode.txt", "stopped");
    check(route(&job), "a partial route");
    check((bool)(report.outcome == CP_ROUTER_PARTIAL && report.stopped
                 && report.copper.unrouted == 1U && storage.work.open[1] == 1U),
          "the report of a partial route");
}

/* A result with copper over the edge is refused, or it is never complete, also
 * when all connections are there. */
static void test_outside(void)
{
    static const char net[] = "(net n0";
    CpDsnJob job = test_job();
    const char *at = strstr(session_text, net);
    if (at == NULL) {
        check(false, "the session has the expected net");
        return;
    }
    int written = snprintf(changed, sizeof changed, "%.*s%s (via v0 300000 -100000)%s",
                           (int)(at - session_text), session_text, net, at + strlen(net));
    check(written > 0, "make a session with a via at the edge");
    save("session.ses", changed);
    expect_failure("complete", CP_STATUS_TOOL, "session_outline");
    job.drop_outside = true;
    check(route(&job), "a route with a via at the edge");
    check((bool)(report.outcome == CP_ROUTER_PARTIAL && report.copper.outside == 1U
                 && report.copper.unrouted == 0U && report.copper.connections == 3U
                 && report.copper.vias == 4U), "the report without the via");
}

/* L1 of the fifth review: a result with an error that Copperline knows is never complete,
 * and each result says that KiCad must check the other distances. */
static void test_distances(void)
{
    static const char via[] = "(via v0 258267 -100000\n        )";
    CpDsnJob job = test_job();
    const char *at = strstr(session_text, via);
    if (at == NULL) {
        check(false, "the session has the expected via");
        return;
    }
    save("session.ses", session_text);
    save("router-mode.txt", "complete");
    check((bool)(route(&job) && report.outcome == CP_ROUTER_COMPLETE && report.copper.distances_open
                 && report.copper.near_vias == 0U && report.copper.refill_zones),
          "a complete result has distances to check");
    int written = snprintf(changed, sizeof changed, "%.*s%s (via v0 262000 -100000)%s",
                           (int)(at - session_text), session_text, via, at + strlen(via));
    check(written > 0, "make a session with two near vias");
    save("session.ses", changed);
    check((bool)(route(&job) && report.outcome == CP_ROUTER_PARTIAL
                 && report.copper.unrouted == 0U && report.copper.near_vias == 2U),
          "two new vias that are too near");
    /* KiCad brings the copper of pad 6 back, 0.15 mm from drawn copper. */
    static CpBoardPoint points[COUNT_OF(job_points) + 1U];
    static CpDsnCopper copper[COUNT_OF(job_copper)];
    static CpDsnPad pads[JOB_PADS];
    const CpDsnKeepout area = {{{1U, 0U}}, {COUNT_OF(job_points), 1U, MM(0.6), false}, true, true,
                               MM(0.1), 0, AREA_REST};
    memcpy(points, job_points, sizeof job_points);
    points[COUNT_OF(job_points)] = (CpBoardPoint){MM(26.2), MM(15)};
    memcpy(copper, job_copper, sizeof copper);
    copper[6].hole_only = true;
    memcpy(pads, job_pads, sizeof pads);
    pads[6].hole = copper[6].shape;
    pads[6].hole.width = MM(0.4);
    pads[6].span.bits[0] = 7U;
    pads[6].removes = true;
    job.points = points;
    job.point_count = COUNT_OF(points);
    job.copper = copper;
    job.pads = pads;
    job.keepouts = &area;
    save("session.ses", session_text);
    save("router-mode.txt", "complete");
    /* The stub looks at the settings only. */
    check((bool)(route(&job) && report.outcome == CP_ROUTER_PARTIAL
                 && report.copper.unrouted == 0U && report.copper.near_rings == 1U),
          "copper that comes back too near");
}

/* L5 of the sixth review: a board with a short circuit never starts the router. */
static void test_shorted_board(void)
{
    CpDsnJob job = test_job();
    CpDsnWire crossing[JOB_WIRES];
    memcpy(crossing, job_wires, sizeof crossing);
    crossing[4].ends[1] = job_pads[1].position;
    job.wires = crossing;
    save("session.ses", session_text);
    save("router-mode.txt", "complete");
    check((bool)(!route(&job) && cp_text_is(error.reason, "board_short")
                 && error.status == CP_STATUS_INPUT && report.outcome == CP_ROUTER_FAILED
                 && report.router_ms == 0U && storage.session.net < JOB_NETS),
          "a board with a short circuit");
    check(only(2U), "no file stays after a short circuit");
}

/* L3 of the fifth review: a board that is too large for the check never starts the router. */
static void test_large_board(void)
{
    CpDsnJob job = test_job();
    uint32_t refused = 0U;
    save("session.ses", session_text);
    save("router-mode.txt", "complete");
    bool routed = false;
    for (work_steps = 64U; !routed && work_steps < 100000000U; work_steps += work_steps / 4U) {
        routed = route(&job);
        check((bool)(routed || (cp_text_is(error.reason, "limit_exceeded")
                                && error.status == CP_STATUS_INPUT && report.router_ms == 0U)
                     || cp_text_is(error.reason, "session_limit")), "a small work limit");
        refused += !routed && strstr(error.message, "did not start") != NULL ? 1U : 0U;
        check(only(2U), "no file stays after a small work limit");
    }
    work_steps = 0U;
    check((bool)(routed && refused > 0U), "the router did not start for some limits");
}

static void test_failures(void)
{
    char *moved = strstr(session_text, "130001 -130001");
    save("session.ses", session_text);
    expect_failure("crash", CP_STATUS_TOOL, "router_crashed");
    expect_failure("error", CP_STATUS_TOOL, "router_error");
    expect_failure("flood", CP_STATUS_TOOL, "router_output");
    expect_failure("no-session", CP_STATUS_TOOL, "router_no_result");
    expect_failure("no-result", CP_STATUS_TOOL, "router_no_result");
    expect_failure("version", CP_STATUS_TOOL, "router_version");
    expect_failure("broken", CP_STATUS_TOOL, "router_result");
    expect_failure("long", CP_STATUS_TOOL, "router_result_unreadable");
    expect_failure("unwritten", CP_STATUS_TOOL, "router_result");
    expect_failure("other-state", CP_STATUS_TOOL, "router_result");
    expect_failure("cancelled", CP_STATUS_TOOL, "router_result");
    if (moved != NULL) {
        moved[3] = '9';
        save("session.ses", session_text);
        moved[3] = '0';
    }
    expect_failure("complete", CP_STATUS_TOOL, "session_locked");
    save("session.ses", "(session copperline (base_design copperline)");
    expect_failure("complete", CP_STATUS_TOOL, "session_syntax");
}

static size_t alive_size(void)
{
    static char marks[4096];
    return load(work_dir, "alive.txt", marks, sizeof marks);
}

/* R2: after the time limit, the router and its child process are gone. */
static void test_timeout(void)
{
    CpDsnJob job = test_job();
    char path[CP_PATH_CAP];
    save("router-mode.txt", "hang");
    request.timeout_ms = 1500U;
    bool routed = route(&job);
    size_t before = alive_size();
    check((bool)(!routed && error.status == CP_STATUS_TIMEOUT
                 && cp_text_is(error.reason, "router_timeout")), "time limit");
    check((bool)(before > 0U && report.router_ms >= 1500U), "the child process was alive");
    check(report.engine_ms < 1500U, "the time of the router is not in the time of the engine");
    cp_platform_sleep_ms(400U);
    check(alive_size() == before, "the child process ended");
    check(only(3U), "no file stays after the time limit");
    check((bool)(path_of(path, work_dir, "alive.txt") && remove(path) == 0), "remove the mark");
    request.timeout_ms = 20000U;
}

/* The number of looks before a stop request. */
typedef struct {
    unsigned looks;
    unsigned stop;
} Stop;

static bool stop_after(void *context)
{
    Stop *stop = context;
    stop->looks++;
    return (bool)(stop->looks >= stop->stop);
}

/* Stop when the child process of the router is alive. */
static bool stop_alive(void *context)
{
    (void)context;
    return (bool)(alive_size() > 0U);
}

/* Stop when the router wrote its result file. */
static bool stop_result(void *context)
{
    char path[CP_PATH_CAP];
    (void)context;
    return (bool)(path_of(path, work_dir, "copperline-route.stage/result.json")
                  && cp_platform_entry_kind(path) == CP_ENTRY_FILE);
}

static void expect_stopped(bool routed, const char *label)
{
    check((bool)(!routed && error.status == CP_STATUS_TIMEOUT
                 && cp_text_is(error.category, "timeout")
                 && cp_text_is(error.reason, "router_stopped")
                 && report.outcome == CP_ROUTER_FAILED && storage.session.wire_count == 0U
                 && storage.session.via_count == 0U && report.copper.connections == 0U), label);
}

/* R2: a stop request ends the router and its child process at each moment. No file stays,
 * and there is no result. The longest time limit is much longer than the test. */
static void test_stop(void)
{
    CpDsnJob job = test_job();
    char path[CP_PATH_CAP];
    save("router-mode.txt", "hang");
    request.timeout_ms = CP_CHILD_MAX_TIMEOUT_MS;
    cp_platform_set_interrupt(stop_alive, NULL);
    bool routed = route(&job);
    cp_platform_set_interrupt(NULL, NULL);
    size_t before = alive_size();
    expect_stopped(routed, "a stop while the router runs");
    check((bool)(before > 0U && report.router_ms > 0U && report.router_ms < 60000U),
          "the child process was alive before the stop");
    cp_platform_sleep_ms(400U);
    check(alive_size() == before, "the child process ended after the stop");
    check(only(3U), "no file stays after the stop");
    check((bool)(path_of(path, work_dir, "alive.txt") && remove(path) == 0), "remove the mark");
    request.timeout_ms = 20000U;
    save("session.ses", session_text);
    save("router-mode.txt", "complete");
    cp_platform_set_interrupt(stop_result, NULL);
    routed = route(&job);
    cp_platform_set_interrupt(NULL, NULL);
    expect_stopped(routed, "a stop after the router wrote its result");
    check(only(2U), "no file stays after a late stop");
    /* Each moment, until the route is complete before the stop. */
    unsigned stopped = 0U;
    routed = false;
    for (unsigned stop = 1U; stop < 100000U && !routed; stop += 1U + stop / 4U) {
        Stop at = {0U, stop};
        cp_platform_set_interrupt(stop_after, &at);
        routed = route(&job);
        cp_platform_set_interrupt(NULL, NULL);
        if (routed) {
            check((bool)(report.outcome == CP_ROUTER_COMPLETE && at.looks < stop),
                  "a complete route before the stop");
        } else {
            expect_stopped(routed, "a stop at one moment");
            stopped++;
        }
        check(only(2U), "no file stays after a stop at one moment");
    }
    check((bool)(routed && stopped > 3U), "the moments of the stop");
}

#ifndef COPPERLINE_TEST_WINDOWS
/* R2: a signal ends this process while the router runs, for example Ctrl+C. */
static void test_signal(int number)
{
    CpDsnJob job = test_job();
    char path[CP_PATH_CAP];
    int status = 0;
    save("router-mode.txt", "hang");
    (void)fflush(stdout);
    const pid_t child = fork();
    if (child == 0) {
        (void)route(&job);
        _exit(3);
    }
    for (unsigned i = 0U; i < 1000U && alive_size() == 0U; ++i) {
        cp_platform_sleep_ms(10U);
    }
    check((bool)(child > 0 && kill(child, number) == 0 && waitpid(child, &status, 0) == child
                 && WIFSIGNALED(status) && WTERMSIG(status) == number), "a signal ends the route");
    const size_t before = alive_size();
    cp_platform_sleep_ms(400U);
    check((bool)(before > 0U && alive_size() == before), "the router ended after the signal");
    check(only(3U), "no file stays after the signal");
    check((bool)(path_of(path, work_dir, "alive.txt") && remove(path) == 0), "remove the mark");
}
#endif

/* A directory of a different run stays as it is. */
static void test_existing_stage(void)
{
    CpDsnJob job = test_job();
    char path[CP_PATH_CAP];
    save("router-mode.txt", "complete");
    if (!path_of(path, work_dir, "copperline-route.stage")
        || cp_platform_mkdir(path) != CP_DIR_OK) {
        check(false, "make the directory of a different run");
        return;
    }
    check((bool)(!route(&job) && cp_text_is(error.reason, "staging_exists")
                 && report.outcome == CP_ROUTER_FAILED), "the directory of a different run");
    check((bool)(only(3U) && cp_platform_rmdir(path)), "that directory is unchanged");
}

/* Another program moves the directory during the route. The error names it. */
static void test_moved_stage(void)
{
    CpDsnJob job = test_job();
    CpDirIdentity owned = {0U, 0U};
    char moved[CP_PATH_CAP];
    save("router-mode.txt", "move");
    if (!path_of(moved, work_dir, "moved")) {
        check(false, "the path of the moved directory");
        return;
    }
    check((bool)!route(&job), "a moved directory");
    const bool left = (bool)(cp_platform_entry_kind(moved) == CP_ENTRY_DIR);
#ifdef __linux__
    check(left, "Linux moves the directory");
#endif
    check(cp_text_is(error.reason, left ? "cleanup_failed" : "router_error"),
          "the reason for a moved directory");
    check((bool)(!left || strstr(error.recovery, "/copperline-route.stage' after") != NULL),
          "the name of a moved directory");
    check((bool)(!left || (cp_platform_dir_identity(moved, &owned)
                           && cp_platform_remove_owned_tree(moved, &owned))),
          "remove the moved directory");
    check(only(2U), "no file stays after the move");
}

static void test_settings(void)
{
    static char small[64];
    CpDsnJob job = test_job();
    CpText out;
    cp_text_init(&out, text, sizeof text);
    check((bool)(cp_freerouting_settings(&job, "C:\\a\"b\\result.json", 60000U, &out)
                 && strstr(text, "\"C:\\\\a\\\"b\\\\result.json\"") != NULL
                 && strstr(text, "\"job_timeout\":\"00:00:45\"") != NULL), "settings");
    cp_text_init(&out, text, sizeof text);
    check((bool)(cp_freerouting_settings(&job, "/a", CP_CHILD_MAX_TIMEOUT_MS, &out)
                 && strstr(text, "\"job_timeout\":\"00:22:30\"") != NULL), "the longest time");
    cp_text_init(&out, text, sizeof text);
    check((bool)!cp_freerouting_settings(&job, "/a\nb", 60000U, &out), "a control character");
    cp_text_init(&out, small, sizeof small);
    check((bool)!cp_freerouting_settings(&job, "/a", 60000U, &out), "small settings memory");
}

static CpDsnNet closed_nets[JOB_NETS];

static void test_requests(void)
{
    CpDsnJob job = test_job();
    CpRouterRequest good = request;
    save("router-mode.txt", "complete");
    request.program = "freerouting";
    check((bool)(!route(&job) && cp_text_is(error.reason, "router_missing")), "relative path");
    request = good;
    request.program = work_dir;
    check((bool)(!route(&job) && cp_text_is(error.reason, "router_missing")), "no program");
    request = good;
    request.timeout_ms = (unsigned)CP_CHILD_MAX_TIMEOUT_MS + 1U;
    check((bool)(!route(&job) && cp_text_is(error.reason, "invalid_timeout")), "long time");
    request = good;
    request.directory = request.program;
    check((bool)(!route(&job) && cp_text_is(error.reason, "invalid_directory")), "no directory");
    request = good;
    job.layer_count = 0U;
    check((bool)(!route(&job) && error.status == CP_STATUS_INPUT), "a bad job");
    request.timeout_ms = 99U;
    check((bool)(!route(&job) && error.status == CP_STATUS_INPUT), "a bad job and a short time");
    job = test_job();
    check((bool)(!route(&job) && cp_text_is(error.reason, "invalid_timeout")), "short time");
    request = good;
    /* No net is for the router: nothing was examined, so that is not a success. */
    for (size_t i = 0U; i < (size_t)JOB_NETS; ++i) {
        closed_nets[i].net_class = 1U;
    }
    job.nets = closed_nets;
    job.wire_count--;
    request.program = "freerouting";
    check((bool)(!route(&job) && cp_text_is(error.reason, "no_nets")
                 && report.outcome == CP_ROUTER_FAILED), "no net for the router");
    /* The only net for the router is complete. It needs no router. */
    CpDsnWire tracks[JOB_WIRES];
    memcpy(tracks, job_wires, sizeof tracks);
    tracks[4].net = 0U;
    tracks[4].ends[0] = job_pads[0].position;
    tracks[4].ends[1] = job_pads[6].position;
    tracks[4].locked = true;
    closed_nets[0].net_class = 0U;
    job.wires = tracks;
    job.wire_count++;
    check((bool)(route(&job) && report.outcome == CP_ROUTER_NOTHING
                 && report.copper.connections == 0U && report.copper.nets == 1U
                 && report.copper.skipped_nets == 3U), "nothing to route");
    request = good;
    check(only(2U), "no file stays after a refused request");
}

static bool result_ok(const char *value)
{
    CpRouterResult result;
    return cp_router_result_read(value, strlen(value), &result);
}

static void test_result_file(void)
{
    static const char good[] = "{\"app_version\":\"2.6.0\",\"final_state\":\"COMPLETED\","
                               "\"output_written\":true}";
    static const char *const bad[] = {
        "", "[]", "{}", "{\"app_version\":\"2.6.0\"}",
        "[{\"app_version\":\"2.6.0\",\"final_state\":\"COMPLETED\",\"output_written\":true}]",
        "{\"a\":{\"app_version\":\"2.6.0\",\"final_state\":\"COMPLETED\",\"output_written\":true}}",
        "{\"app_version\":2.6,\"final_state\":\"COMPLETED\",\"output_written\":true}",
        ("{\"app_version\":\"2.6.0\",\"app_version\":\"2.6.0\",\"final_state\":\"COMPLETED\","
         "\"output_written\":true}"),
        "{\"app_version\":\"2.6.0\",\"final_state\":\"COMPLETED\",\"output_written\":true} x",
        "{\"app_version\":\"2.6.0\",\"final_state\":\"COMPLETED\",\"output_written\":true]",
        "{\"a\":[1},\"app_version\":\"2.6.0\",\"final_state\":\"COMPLETED\",\"output_written\":true}"
    };
    check(result_ok(good), "a good result file");
    for (size_t i = 0U; i + 1U < sizeof good; ++i) {
        CpRouterResult result;
        check((bool)!cp_router_result_read(good, i, &result), "a cut result file");
    }
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        check((bool)!result_ok(bad[i]), bad[i]);
    }
    /* The reader permits 60 levels. The first level is the object. */
    for (size_t levels = 59U; levels <= 60U; ++levels) {
        char deep[256] = "{\"a\":";
        size_t at = strlen(deep);
        memset(&deep[at], '[', levels);
        memset(&deep[at + levels], ']', levels);
        (void)snprintf(&deep[at + 2U * levels], sizeof deep - at - 2U * levels, ",%s",
                       &good[1]);
        check((bool)(result_ok(deep) == (levels == 59U)), "a deep result file");
    }
}

static void test_real(void)
{
    CpDsnJob job = test_job();
    request.timeout_ms = 60000U;
    check(route(&job), "Freerouting routes the test board");
    check((bool)(report.outcome == CP_ROUTER_COMPLETE && report.copper.connections == 3U
                 && !report.stopped && report.copper.vias >= 1U), "the board is complete");
    check(only(0U), "no file stays after Freerouting");
    printf("Freerouting: %lu ms, engine: %lu ms, %lu tracks, %lu vias\n",
           (unsigned long)report.router_ms, (unsigned long)report.engine_ms,
           (unsigned long)report.copper.wires, (unsigned long)report.copper.vias);
}

/* A board with fine-pitch pads and two routed net classes. Each class has its own
 * via. With its default settings Freerouting used the via of the first class for
 * nets of the second class, and tracks of 150 micrometres when a wide track did
 * not fit. The last pad is alone in an area without tracks between the others.
 * Freerouting removed that area when it had no name. All these sessions were
 * refused. */
static void test_real_classes(int32_t width)
{
    static const uint32_t pad_nets[FINE_PADS] = {
        8U, 0U, 15U, 7U, 8U, 1U, 2U, 1U, 10U, 10U,
        8U, 1U, 3U, 1U, 11U, 4U, 10U, 4U, 8U, 10U,
        0U, 1U, 1U, 12U, 13U, 9U, 2U, 3U, 1U, 3U,
        14U, 9U, 3U, 13U, 0U, 11U, 14U, 2U, 12U, 8U,
        16U
    };
    const CpDsnClass classes[] = {
        {width, MM(0.15), 0U, true}, {width + MM(0.05), MM(0.2), 1U, true}
    };
    static const CpDsnViaType types[] = {
        {MM(0.6), {{3U, 0U}}, MM(0.3)}, {MM(0.8), {{3U, 0U}}, MM(0.4)}
    };
    static const CpDsnContour outline = {0U, 4U, false};
    static CpBoardPoint points[8 + 4 * FINE_PADS] = {
        {0, 0}, {MM(40), 0}, {MM(40), MM(40)}, {0, MM(40)},
        {MM(19), MM(8)}, {MM(23), MM(8)}, {MM(23), MM(25)}, {MM(19), MM(25)}
    };
    static CpDsnPad pads[FINE_PADS];
    static CpDsnCopper copper[FINE_PADS];
    static CpDsnComponent parts[FINE_PADS];
    static CpDsnNet nets[FINE_NETS];
    for (uint32_t i = 0U; i < (uint32_t)FINE_PADS; ++i) {
        CpBoardPoint at = {MM(12) + (int32_t)(i % 10U) * MM(0.65)
                               + (int32_t)(i / 20U) * MM(12),
                           MM(12) + (int32_t)(i / 10U % 2U) * MM(6) + (int32_t)(i / 20U) * MM(3)};
        if (i == (uint32_t)FINE_PADS - 1U) {
            at.x = MM(21);
            at.y = MM(16);
        }
        CpDsnPad pad = {pad_nets[i], at, i, 1U, 0, false, NO_HOLE};
        CpDsnCopper shape = {{{1U, 0U}}, {8U + 4U * i, 4U, 0, true}, false};
        CpDsnComponent part = {i, 1U};
        for (uint32_t k = 0U; k < 4U; ++k) {
            CpBoardPoint corner = {at.x + (k == 0U || k == 3U ? -MM(0.175) : MM(0.175)),
                                   at.y + (k < 2U ? -MM(0.6) : MM(0.6))};
            points[8U + 4U * i + k] = corner;
        }
        pads[i] = pad;
        copper[i] = shape;
        parts[i] = part;
        nets[pad.net].net_class = pad.net % 2U;
    }
    static const CpDsnKeepout area = {{{3U, 0U}}, {4U, 4U, 0, true}, true, true, 0, 0,
                                      AREA_REST};
    CpDsnJob job = {
        2U, {{3U, 0U}}, {0, 0}, MM(0.3), MM(0.2), MM(0.25), classes, 2U, 0U, nets, FINE_NETS,
        types, 2U, parts, FINE_PADS, pads, FINE_PADS, copper, FINE_PADS, NULL, 0U,
        NULL, 0U, &area, 1U, &outline, 1U, NULL, 0U, points, COUNT_OF(points), false,
        0, CP_BOARD_NONE, CP_DSN_CUSTOM_UNKNOWN
    };
    request.timeout_ms = 60000U;
    check(route(&job), "Freerouting routes a board with two net classes");
    check((bool)(report.outcome != CP_ROUTER_FAILED && report.copper.connections > 20U),
          "the board has connections, and the session is accepted");
    printf("Two net classes: %lu ms, %lu vias, %lu of %lu connections missing\n",
           (unsigned long)report.router_ms, (unsigned long)report.copper.vias,
           (unsigned long)report.copper.unrouted, (unsigned long)report.copper.connections);
}

static void test_environment(void)
{
    CpDsnJob job = test_job();
    check((bool)(!route(&job) && error.status == CP_STATUS_ENV
                 && cp_text_is(error.reason, "router_environment")
                 && report.router_ms == 0U), "a variable that changes the network");
    check(only(0U), "no file stays after the refusal");
}

/* The directory stays, so the error of a handle that does not close names it. */
static void test_uncertain_stage(void)
{
    CpDsnJob job = test_job();
    char stage[CP_PATH_CAP];
    check((bool)(!route(&job) && cp_text_is(error.reason, "cleanup_failed")),
          "an unknown identity and an open handle");
    check((bool)(path_of(stage, work_dir, "copperline-route.stage")
                 && cp_platform_entry_kind(stage) == CP_ENTRY_DIR),
          "the directory stays");
    check(strstr(error.recovery, "/copperline-route.stage' after") != NULL,
          "the name of the directory that stays");
}

int main(int argc, char **argv)
{
    static char program[CP_PATH_CAP];
    if (argc < 4 || !cp_platform_canonical(program, argv[1])
        || load(argv[2], "freerouting-2.6.0.ses", session_text, sizeof session_text) == 0U) {
        printf("FAIL the router or its fixtures cannot be read\n");
        return 1;
    }
    work_dir = argv[3];
    CpRouterRequest good = {program, work_dir, 20000U};
    request = good;
    if (argc == 5 && strcmp(argv[4], "real") == 0) {
        test_real();
        test_real_classes(MM(0.2));
        test_real_classes(MM(0.7));
    } else if (argc == 5 && strcmp(argv[4], "uncertain") == 0) {
        test_uncertain_stage();
    } else if (argc == 5) {
        test_environment();
    } else {
        test_success();
        test_partial();
        test_outside();
        test_distances();
        test_large_board();
        test_shorted_board();
        test_failures();
        test_timeout();
        test_stop();
#ifndef COPPERLINE_TEST_WINDOWS
        test_signal(SIGTERM);
        test_signal(SIGINT);
#endif
        test_existing_stage();
        test_moved_stage();
        test_settings();
        test_requests();
        test_result_file();
    }
    printf("%s: %d failures\n", failures == 0 ? "PASS" : "FAIL", failures);
    return failures == 0 ? 0 : 1;
}
