#include "freerouting_run.h"
#include "freerouting_result.h"
#include "platform/platform.h"
#include "text.h"

enum {
    MS_PER_SECOND = 1000,
    SECONDS_PER_MINUTE = 60,
    ROUTER_ARGS = 14,
    NM_PER_UM = 1000,
    CRASH_CODE = 128
};

static const char stage_name[] = "copperline-route.stage";
static const char design_name[] = "copperline.dsn";
static const char session_name[] = "copperline.ses";
static const char result_name[] = "result.json";
static const char settings_name[] = "freerouting.json";
static const char temporary_name[] = "temporary";

typedef struct {
    CpDirRef parent;
    CpDirRef root;
    CpDirIdentity owned;
    char path[CP_PATH_CAP];
} Stage;

typedef struct {
    const CpDsnJob *job;
    const CpRouterRequest *request;
    CpRouterStorage *storage;
    CpRouterReport *report;
    CpError *error;
} Route;

static bool fail(const Route *route, CpStatus status, const char *reason,
                 const char *message, const char *recovery)
{
    const char *category = "router_failed";
    if (status == CP_STATUS_INPUT) {
        category = "invalid_input";
    } else if (status == CP_STATUS_ENV) {
        category = "environment";
    } else if (status == CP_STATUS_INTERNAL) {
        category = "io_error";
    } else if (status == CP_STATUS_TIMEOUT) {
        category = "timeout";
    }
    cp_error_set(route->error, status, category, reason, message, recovery);
    return false;
}

static bool fail_tool(const Route *route, const char *reason, const char *message)
{
    return fail(route, CP_STATUS_TOOL, reason, message,
        "The board is unchanged. Check the Freerouting " CP_FREEROUTING_VERSION
        " installation, or route this board without the external router.");
}

static const char io_recovery[] = "The board is unchanged. Check the permissions and free space of the temporary directory.";

static bool fail_io(const Route *route, const char *reason, const char *message)
{
    return fail(route, CP_STATUS_INTERNAL, reason, message, io_recovery);
}

/* A step that the stop request ended has an error of its file or of the router, or none. */
static bool fail_stopped(const Route *route)
{
    cp_error_replace(route->error, CP_STATUS_TIMEOUT, "timeout", "router_stopped",
        "The routing was stopped before it was complete.",
        "The board is unchanged. Route again.");
    return false;
}

/* The private directory can stay after an earlier error. */
static bool fail_close(const Route *route)
{
    cp_error_replace(route->error, CP_STATUS_INTERNAL, "io_error", "cleanup_failed",
        "A directory of the router cannot be closed.", io_recovery);
    return false;
}

static void add_json_string(CpText *out, const char *value)
{
    cp_text_char(out, '"');
    for (size_t i = 0U; value[i] != '\0'; ++i) {
        if (value[i] == '"' || value[i] == '\\') {
            cp_text_char(out, '\\');
        }
        if ((unsigned char)value[i] < 0x20U) {
            out->failed = true;
        }
        cp_text_char(out, value[i]);
    }
    cp_text_char(out, '"');
}

static void add_micrometres(CpText *out, const char *name, int32_t nm)
{
    uint32_t rest = (uint32_t)nm % (uint32_t)NM_PER_UM;
    cp_text_add(out, name);
    cp_text_uint(out, (uint32_t)nm / (uint32_t)NM_PER_UM);
    cp_text_char(out, '.');
    cp_text_uint(out, rest / 100U);
    cp_text_uint(out, rest / 10U % 10U);
    cp_text_uint(out, rest % 10U);
}

static void add_two_digits(CpText *out, unsigned value)
{
    cp_text_uint(out, value / 10U);
    cp_text_uint(out, value % 10U);
}

/* The router stops itself after three quarters of the time of its process. */
static void add_time_limit(CpText *out, unsigned timeout_ms)
{
    unsigned seconds = timeout_ms / 4U * 3U / (unsigned)MS_PER_SECOND;
    seconds = seconds == 0U ? 1U : seconds;
    unsigned minutes = seconds / (unsigned)SECONDS_PER_MINUTE;
    cp_text_add(out, "\"job_timeout\":\"");
    add_two_digits(out, minutes / (unsigned)SECONDS_PER_MINUTE % 100U);
    cp_text_char(out, ':');
    add_two_digits(out, minutes % (unsigned)SECONDS_PER_MINUTE);
    cp_text_char(out, ':');
    add_two_digits(out, seconds % (unsigned)SECONDS_PER_MINUTE);
    cp_text_add(out, "\"");
}

/* Freerouting 2.6.0 always asks a server for a newer version. It has no setting
 * against that. The proxy address is this computer and a port without a
 * service, so no request leaves the computer. The router also gets these two
 * settings and the result file as arguments, because a variable has priority
 * over this file.
 * By default it can also use a via of a different net class, and tracks of 150
 * micrometres when a connection stays open. The check refuses both, so the
 * settings turn them off. */
bool cp_freerouting_settings(const CpDsnJob *job, const char *result,
                             unsigned timeout_ms, CpText *out)
{
    bool first = true;
    cp_text_add(out, "{\"version\":\"" CP_FREEROUTING_VERSION "\",\n"
        "\"profile\":{\"id\":\"00000000-0000-0000-0000-000000000000\",\"email\":\"\","
        "\"allow_telemetry\":false,\"allow_contact\":false},\n"
        "\"usage_and_diagnostic_data\":{\"disable_analytics\":true},\n"
        "\"network\":{\"proxy_url\":\"http://127.0.0.1:9\",\"no_proxy\":\"localhost\"},\n"
        "\"gui\":{\"enabled\":false},\"api_server\":{\"enabled\":false},"
        "\"mcp_server\":{\"enabled\":false},\n"
        "\"router\":{\"max_threads\":1,\"automatic_neckdown\":false,"
        "\"fanout\":{\"fallback_to_board_vias\":false,\"bga_escape_enabled\":false},");
    add_time_limit(out, timeout_ms);
    add_micrometres(out, ",\n\"copper_to_edge_clearance_um\":", job->edge_clearance);
    add_micrometres(out, ",\"hole_clearance_um\":", job->hole_clearance);
    add_micrometres(out, ",\"hole_to_hole_um\":", job->hole_to_hole);
    cp_text_add(out, ",\n\"result_json\":");
    add_json_string(out, result);
    cp_text_add(out, ",\n\"autorouter\":{\"start_necked\":false,"
        "\"fallback_strategies\":\"direct-first,fanout-retry,short-escape,open-escape,no-fanout\","
        "\"ignore_net_classes\":[");
    /* The last class is for the pads without a net. */
    for (uint32_t i = 0U; i <= job->class_count; ++i) {
        if (i == job->class_count || !job->classes[i].routed) {
            cp_text_add(out, first ? "\"k" : ",\"k");
            cp_text_uint(out, i);
            cp_text_char(out, '"');
            first = false;
        }
    }
    cp_text_add(out, "]}}}\n");
    return (bool)!out->failed;
}

static bool write_file(const Route *route, const Stage *stage, const char *name,
                       const CpText *text)
{
    CpPlatformFile file = {-1, NULL, false, {0}};
    if (cp_platform_file_create_at(&file, &stage->root, name) != CP_FILE_OK) {
        return fail_io(route, "write_failed", "A file for the router cannot be created.");
    }
    CpFileResult wrote = cp_platform_file_write(&file, text->data, text->len);
    bool closed = cp_platform_file_close(&file);
    if (wrote != CP_FILE_OK || !closed) {
        return fail_io(route, "write_failed",
            "A file for the router cannot be written completely.");
    }
    return true;
}

static bool write_inputs(const Route *route, const Stage *stage)
{
    CpText text;
    char result[CP_PATH_CAP];
    cp_text_init(&text, route->storage->text, route->storage->text_capacity);
    if (!cp_dsn_write(route->job, &route->storage->links, &text, route->error)
        || !write_file(route, stage, design_name, &text)) {
        return false;
    }
    cp_text_init(&text, route->storage->text, route->storage->text_capacity);
    if (!cp_path_join(result, stage->path, result_name)
        || !cp_freerouting_settings(route->job, result, route->request->timeout_ms,
                                    &text)) {
        return fail(route, CP_STATUS_INPUT, "limit_exceeded",
            "The path of the temporary directory for the router is not possible.",
            "Use a shorter directory name without control characters.");
    }
    return write_file(route, stage, settings_name, &text);
}

/* Read a complete output file of the router to storage->text. */
static bool read_output(const Route *route, const Stage *stage, const char *name,
                        size_t *len)
{
    CpPlatformFile file = {-1, NULL, false, {0}};
    size_t capacity = route->storage->text_capacity;
    size_t total = 0U;
    bool complete = false;
    if (cp_platform_file_open_at(&file, &stage->root, name) != CP_FILE_OK) {
        return fail_tool(route, "router_no_result",
            "The router ended without its session or result file.");
    }
    for (size_t i = 0U; i <= capacity && total < capacity; ++i) {
        size_t got = 0U;
        if (cp_platform_file_read(&file, route->storage->text + total, capacity - total,
                                  &got) != CP_FILE_OK) {
            break;
        }
        if (got == 0U) {
            complete = true;
            break;
        }
        total += got;
    }
    bool closed = cp_platform_file_close(&file);
    *len = total;
    if (!complete || !closed) {
        return fail_tool(route, "router_result_unreadable",
            "A file of the router cannot be read, or it is larger than the documented limit.");
    }
    return true;
}

static bool explain_spawn(const Route *route, CpSpawnResult spawned)
{
    int code = route->report->exit_code;
    if (spawned == CP_SPAWN_TIMEOUT) {
        return fail(route, CP_STATUS_TIMEOUT, "router_timeout",
            "The router did not end in time. Copperline stopped it.",
            "The board is unchanged. Use a longer time limit or fewer nets.");
    }
    if (spawned == CP_SPAWN_TOO_LARGE) {
        return fail_tool(route, "router_output",
            "The router wrote more messages than the documented limit.");
    }
    if (spawned != CP_SPAWN_EXIT) {
        return fail_tool(route, "router_start",
            "The router cannot be started, or its end is not certain.");
    }
    if (code < 0 || code >= CRASH_CODE) {
        return fail_tool(route, "router_crashed", "The router ended with a crash.");
    }
    return fail_tool(route, "router_error", "The router ended with an error.");
}

static bool elapsed(uint64_t start, uint64_t *ms)
{
    uint64_t now = 0U;
    if (!cp_platform_clock_ms(&now) || now < start) {
        return false;
    }
    *ms = now - start;
    return true;
}

/* The variables for the router. Copperline limits the address space of a child
 * process (CP_CHILD_MAX_MEMORY_MIB), and with its usual settings the router reserves
 * more than that. JAVA_TOOL_OPTIONS is for a program that starts Java. The native
 * programs do not read it, so they get their limits as arguments (memory_arguments), and
 * the Java program does not use those. MALLOC_ARENA_MAX is for the C library of Linux,
 * which reserves 64 MiB for each thread. */
static const char *const router_variables[] = {"JAVA_TOOL_OPTIONS", "MALLOC_ARENA_MAX"};
static const char java_options[] = "-Xmx2048m -XX:CompressedClassSpaceSize=128m"
    " -XX:ReservedCodeCacheSize=128m -XX:+UseSerialGC -Djava.io.tmpdir=\"";
static const char *const memory_arguments[2] = {
    "-XX:ReservedAddressSpaceSize=3g", "-Xmx2048m"
};

enum { ROUTER_VARIABLES = 2 };

/* Set the variables that this process does not have, and note them in added. */
static bool add_variables(const char *java, bool added[ROUTER_VARIABLES])
{
    const char *const values[ROUTER_VARIABLES] = {java, "2"};
    bool good = true;
    for (size_t i = 0U; i < (size_t)ROUTER_VARIABLES; ++i) {
        char value[2];
        added[i] = (bool)(cp_platform_env_get(router_variables[i], value, sizeof value)
                          == CP_ENV_ABSENT);
        good = (bool)(good && (!added[i] || cp_platform_env_set(router_variables[i],
                                                               values[i])));
    }
    return good;
}

static bool remove_variables(const bool added[ROUTER_VARIABLES])
{
    bool good = true;
    for (size_t i = 0U; i < (size_t)ROUTER_VARIABLES; ++i) {
        good = (bool)((!added[i] || cp_platform_env_set(router_variables[i], NULL)) && good);
    }
    return good;
}

/* The paths for the router. temporary is a property of Java, as a program argument. */
typedef struct {
    char design[CP_PATH_CAP];
    char session[CP_PATH_CAP];
    char data[CP_PATH_CAP];
    char temporary[CP_PATH_CAP];
    char result[CP_PATH_CAP];
    char java[CP_PATH_CAP + 256];
} RouterPaths;

static bool join_text(char *out, size_t cap, const char *const *parts, size_t count)
{
    CpText text;
    cp_text_init(&text, out, cap);
    for (size_t i = 0U; i < count; ++i) {
        cp_text_add(&text, parts[i]);
    }
    return (bool)!text.failed;
}

/* A quotation mark in the path would end the option for Java. */
static bool make_paths(const Stage *stage, RouterPaths *paths)
{
    char private_path[CP_PATH_CAP];
    char result_path[CP_PATH_CAP];
    const char *const data[] = {"--user_data_path=", stage->path};
    const char *const temporary[] = {"-Djava.io.tmpdir=", private_path};
    const char *const result[] = {"--router.result_json=", result_path};
    const char *const java[] = {java_options, private_path, "\""};
    bool good = (bool)(cp_path_join(private_path, stage->path, temporary_name)
        && cp_path_join(result_path, stage->path, result_name)
        && cp_path_join(paths->design, stage->path, design_name)
        && cp_path_join(paths->session, stage->path, session_name)
        && join_text(paths->data, sizeof paths->data, data, 2U)
        && join_text(paths->temporary, sizeof paths->temporary, temporary, 2U)
        && join_text(paths->result, sizeof paths->result, result, 2U)
        && join_text(paths->java, sizeof paths->java, java, 3U));
    for (size_t i = 0U; good && private_path[i] != '\0'; ++i) {
        good = (bool)(private_path[i] != '"');
    }
    return good;
}

static bool run_router(const Route *route, const Stage *stage)
{
    RouterPaths paths;
    const char *argv[ROUTER_ARGS + 1] = {
        route->request->program, "-de", paths.design, "-do", paths.session, paths.data,
        "--usage_and_diagnostic_data.disable_analytics=true",
        "--logging.console.level=ERROR", paths.temporary, memory_arguments[0],
        memory_arguments[1], "--network.proxy_url=http://127.0.0.1:9",
        "--network.no_proxy=localhost", paths.result, NULL
    };
    uint64_t start = 0U;
    size_t length = 0U;
    if (!make_paths(stage, &paths)) {
        return fail(route, CP_STATUS_INPUT, "limit_exceeded",
            "The path of the temporary directory for the router is not possible.",
            "Use a shorter directory name without quotation marks.");
    }
    if (cp_platform_dir_make_at(&stage->root, temporary_name) != CP_DIR_OK) {
        return fail_io(route, "write_failed",
            "The private directory for temporary files of the router cannot be created.");
    }
    if (!cp_platform_clock_ms(&start)) {
        return fail_io(route, "clock_failed", "The clock of the computer cannot be read.");
    }
    CpSpawnResult spawned = CP_SPAWN_FAILED;
    bool added[ROUTER_VARIABLES];
    bool ready = add_variables(paths.java, added);
    if (ready) {
        spawned = cp_platform_spawn_capture(argv, route->request->timeout_ms,
            stage->path, NULL, route->storage->log, route->storage->log_capacity, &length,
            &route->report->exit_code);
    }
    if (!remove_variables(added) || !ready) {
        return fail_io(route, "router_environment",
            "The environment variables for the router cannot be set.");
    }
    if (!elapsed(start, &route->report->router_ms)) {
        return fail_io(route, "clock_failed", "The clock of the computer cannot be read.");
    }
    return spawned == CP_SPAWN_OK ? true : explain_spawn(route, spawned);
}

static bool read_result(const Route *route, const Stage *stage)
{
    CpRouterResult result;
    size_t len = 0U;
    if (!read_output(route, stage, result_name, &len)) {
        return false;
    }
    if (!cp_router_result_read(route->storage->text, len, &result)) {
        return fail_tool(route, "router_result", "The result file of the router is not valid.");
    }
    if (!cp_text_is(result.version, CP_FREEROUTING_VERSION)) {
        return fail_tool(route, "router_version",
            "The router is not Freerouting " CP_FREEROUTING_VERSION ".");
    }
    route->report->stopped = cp_text_is(result.state, "TIMED_OUT");
    if (!result.written
        || (!route->report->stopped && !cp_text_is(result.state, "COMPLETED"))) {
        return fail_tool(route, "router_result", "The router did not complete the board.");
    }
    return true;
}

static bool use_stage(const Route *route, const Stage *stage)
{
    CpRouterStorage *storage = route->storage;
    size_t len = 0U;
    return (bool)(write_inputs(route, stage) && run_router(route, stage)
                  && read_result(route, stage)
                  && read_output(route, stage, session_name, &len)
                  && cp_ses_read(storage->text, len, route->job, &storage->session,
                                 route->error)
                  && cp_ses_check(route->job, &storage->session, &storage->work,
                                  &route->report->copper, route->error));
}

static bool fail_stage(const Route *route, const Stage *stage)
{
    cp_error_cleanup(route->error, "io_error",
        "The directory copperline-route.stage cannot be removed.", stage->path,
        " The board is unchanged.");
    return false;
}

static bool open_stage(const Route *route, Stage *stage)
{
    char parent[CP_PATH_CAP];
    if (!cp_platform_canonical(parent, route->request->directory)
        || !cp_path_join(stage->path, parent, stage_name)
        || !cp_platform_dir_open(&stage->parent, parent)) {
        return fail_io(route, "invalid_directory",
            "The temporary directory for the router cannot be opened.");
    }
    CpDirResult made = cp_platform_stage_create(&stage->parent, stage_name, stage->path,
                                                &stage->root, &stage->owned);
    if (made == CP_DIR_EXISTS) {
        return fail_io(route, "staging_exists",
            "The directory copperline-route.stage already exists. Remove it after checking ownership.");
    }
    if (made == CP_DIR_UNCERTAIN) {
        return fail_stage(route, stage);
    }
    if (made != CP_DIR_OK) {
        return fail_io(route, "write_failed",
            "The directory copperline-route.stage cannot be created.");
    }
    return true;
}

static bool remove_stage(Stage *stage)
{
    return cp_platform_remove_owned_at(&stage->parent, stage_name, stage->path,
                                       &stage->root, &stage->owned);
}

/* A signal ends this process while the router runs. The process ends after this, so an
 * error has no reader. */
static void remove_at_end(void *context)
{
    (void)remove_stage((Stage *)context);
}

static bool route_in_stage(const Route *route)
{
    Stage stage;
    cp_platform_dir_init(&stage.parent);
    cp_platform_dir_init(&stage.root);
    stage.owned.part1 = 0U;
    stage.owned.part2 = 0U;
    stage.path[0] = '\0';
    if (!open_stage(route, &stage)) {
        bool closed = cp_platform_dir_close(&stage.root);
        closed = (bool)(cp_platform_dir_close(&stage.parent) && closed);
        return closed ? false : fail_close(route);
    }
    cp_platform_set_cleanup(remove_at_end, &stage);
    bool routed = use_stage(route, &stage);
    cp_platform_set_cleanup(NULL, NULL);
    /* This is also possible after a stop request. */
    bool removed = remove_stage(&stage);
    bool root_closed = cp_platform_dir_close(&stage.root);
    bool parent_closed = cp_platform_dir_close(&stage.parent);
    if (!removed) {
        return fail_stage(route, &stage);
    }
    if (!root_closed || !parent_closed) {
        return fail_close(route);
    }
    return routed;
}

/* These variables have priority over the settings file, or they change the settings of
 * Java. Freerouting accepts more spellings of its names than this list. The arguments
 * have priority over all of them, so no spelling can change the network settings or the
 * place of the result file (run_router). The list gives a clear error for the usual names. */
static bool environment_ok(const Route *route)
{
    static const char *const names[] = {
        "FREEROUTING__NETWORK__PROXY_URL", "FREEROUTING__NETWORK__PROXYURL",
        "FREEROUTING__NETWORK__NO_PROXY", "FREEROUTING__NETWORK__NOPROXY",
        "FREEROUTING__LOGGING__FILE__LOCATION", "FREEROUTING__LOGGING__FILE__PATTERN",
        "FREEROUTING__ROUTER__RESULT_JSON", "FREEROUTING__ROUTER__RESULTJSON",
        "FREEROUTING__API_SERVER__ENABLED", "FREEROUTING__MCP_SERVER__ENABLED",
        "JAVA_TOOL_OPTIONS", "JDK_JAVA_OPTIONS", "_JAVA_OPTIONS"
    };
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        char value[2];
        if (cp_platform_env_get(names[i], value, sizeof value) != CP_ENV_ABSENT) {
            return fail(route, CP_STATUS_ENV, "router_environment",
                "An environment variable changes the network or file settings of the router.",
                "Remove all variables that start with FREEROUTING__, and JAVA_TOOL_OPTIONS, "
                "JDK_JAVA_OPTIONS and _JAVA_OPTIONS, then route again.");
        }
    }
    return true;
}

static bool request_ok(const Route *route)
{
    const CpRouterRequest *request = route->request;
    if (request->timeout_ms < (unsigned)CP_MIN_TIMEOUT_MS
        || request->timeout_ms > (unsigned)CP_CHILD_MAX_TIMEOUT_MS) {
        return fail(route, CP_STATUS_INPUT, "invalid_timeout",
            "The time limit of the router must be from 100 to 1800000 milliseconds (30 minutes).",
            "Use a time limit in this range.");
    }
    if (!cp_platform_is_absolute(request->program)
        || cp_platform_path_kind(request->program) != CP_FS_FILE) {
        return fail(route, CP_STATUS_ENV, "router_missing",
            "The Freerouting program does not exist at this absolute path.",
            "Install the command line program of Freerouting " CP_FREEROUTING_VERSION ".");
    }
    return environment_ok(route);
}

static bool route_job(const Route *route)
{
    CpRouterReport *report = route->report;
    if (!cp_dsn_job_check(route->job, route->error)
        || !cp_ses_count(route->job, &route->storage->work, &report->copper, route->error)) {
        return false;
    }
    if (report->copper.nets == 0U) {
        return fail(route, CP_STATUS_INPUT, "no_nets",
            "The job has no net with two pads that the router can route.",
            "Select a net for the router, or route the board in a different way.");
    }
    if (report->copper.connections == 0U) {
        report->outcome = CP_ROUTER_NOTHING;
        return true;
    }
    if (!request_ok(route)
        || !cp_ses_trial(route->job, &route->storage->session, &route->storage->work,
                         route->error)
        || !route_in_stage(route)) {
        return false;
    }
    const CpSesResult *copper = &report->copper;
    report->outcome = copper->unrouted == 0U && copper->outside == 0U
            && copper->near_vias == 0U && copper->near_rings == 0U
        ? CP_ROUTER_COMPLETE : CP_ROUTER_PARTIAL;
    return true;
}

bool cp_freerouting_route(const CpDsnJob *job, const CpRouterRequest *request,
                          CpRouterStorage *storage, CpRouterReport *report,
                          CpError *error)
{
    Route route = {job, request, storage, report, error};
    CpRouterReport empty = {CP_ROUTER_FAILED, {0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, false, false,
                             CP_DSN_CUSTOM_UNKNOWN},
                            0U, 0U, 0, false};
    uint64_t start = 0U;
    uint64_t total = 0U;
    *report = empty;
    storage->session.wire_count = 0U;
    storage->session.via_count = 0U;
    storage->session.line = 0U;
    storage->session.net = CP_BOARD_NONE;
    if (!cp_platform_clock_ms(&start)) {
        return fail_io(&route, "clock_failed", "The clock of the computer cannot be read.");
    }
    bool routed = route_job(&route);
    if (cp_platform_interrupted() && !cp_text_is(error->reason, "cleanup_failed")) {
        /* The answer of a stopped operation has no meaning. */
        routed = fail_stopped(&route);
    }
    if (!routed) {
        /* Never leave a refused session for the caller. */
        storage->session.wire_count = 0U;
        storage->session.via_count = 0U;
        report->copper = empty.copper;
        report->outcome = CP_ROUTER_FAILED;
    }
    if (elapsed(start, &total) && total >= report->router_ms) {
        report->engine_ms = total - report->router_ms;
    }
    return routed;
}
