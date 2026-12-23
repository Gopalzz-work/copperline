#include <stdio.h>
#include <string.h>
#include "../src/circuit_inspect.h"
#include "../src/circuit_report.h"
#include "../src/cp_limits.h"
#include "../src/platform/platform.h"
#include "../src/status.h"
#include "../src/text.h"

enum {
    REPORT_CAP = 2 * 1024 * 1024,
    ORACLE_CAP = 32768,
    BLOCK_CAP = 4096,
    STORAGE_ATTEMPTS = 1024
};

typedef struct {
    CpCircuitInspect inspect;
    char report[REPORT_CAP];
    size_t report_len;
    char scratch[CP_CIRCUIT_MAX_BYTES + 2U];
    char expected[ORACLE_CAP];
} TestEnv;

/* Temporary storage owned by one test invocation. */
typedef struct {
    char dir[CP_PATH_CAP];
    char path[CP_PATH_CAP];
} TempStorage;

typedef struct {
    const char *path;
    const char *id;
    const char *ref;
    unsigned units;
} OracleComponent;

typedef struct {
    const char *path;
    const char *id;
    const char *port;
    const char *net;
    unsigned pin;
    unsigned unit;
} OraclePin;

typedef struct {
    const char *id;
    const char *name;
    const char *pins[4];
    unsigned pin_count;
} OracleNet;

typedef struct {
    const OracleComponent *components;
    size_t component_count;
    const OraclePin *pins;
    size_t pin_count;
    const OracleNet *nets;
    size_t net_count;
    unsigned connected_pins;
} OracleGraph;

static const OracleComponent base_components[] = {
    {"/", "c_u1", "U1", 3U},
    {"/LEFT", "c_left_r1", "R1", 1U},
    {"/LEFT", "c_left_r2", "R2", 1U},
    {"/RIGHT", "c_right_r1", "R1", 1U},
    {"/RIGHT", "c_right_r2", "R2", 1U}
};

static const OraclePin base_pins[] = {
    {"/", "c_u1", "p_u1_1", "OUT_A", 1U, 1U},
    {"/", "c_u1", "p_u1_2", "OUT_A", 2U, 1U},
    {"/", "c_u1", "p_u1_3", "BIAS_A", 3U, 1U},
    {"/", "c_u1", "p_u1_4", "GND", 4U, 3U},
    {"/", "c_u1", "p_u1_5", "BIAS_B", 5U, 2U},
    {"/", "c_u1", "p_u1_6", "OUT_B", 6U, 2U},
    {"/", "c_u1", "p_u1_7", "OUT_B", 7U, 2U},
    {"/", "c_u1", "p_u1_8", "V5", 8U, 3U},
    {"/LEFT", "c_left_r1", "p_left_r1_1", "V5", 1U, 1U},
    {"/LEFT", "c_left_r1", "p_left_r1_2", "BIAS_A", 2U, 1U},
    {"/LEFT", "c_left_r2", "p_left_r2_1", "BIAS_A", 1U, 1U},
    {"/LEFT", "c_left_r2", "p_left_r2_2", "GND", 2U, 1U},
    {"/RIGHT", "c_right_r1", "p_right_r1_1", "V5", 1U, 1U},
    {"/RIGHT", "c_right_r1", "p_right_r1_2", "BIAS_B", 2U, 1U},
    {"/RIGHT", "c_right_r2", "p_right_r2_1", "BIAS_B", 1U, 1U},
    {"/RIGHT", "c_right_r2", "p_right_r2_2", "GND", 2U, 1U}
};

static const OracleNet base_nets[] = {
    {"n_bias_a", "BIAS_A", {"/|c_u1|3", "/LEFT|c_left_r1|2", "/LEFT|c_left_r2|1"}, 3U},
    {"n_bias_b", "BIAS_B", {"/|c_u1|5", "/RIGHT|c_right_r1|2", "/RIGHT|c_right_r2|1"}, 3U},
    {"n_gnd", "GND", {"/|c_u1|4", "/LEFT|c_left_r2|2", "/RIGHT|c_right_r2|2"}, 3U},
    {"n_out_a", "OUT_A", {"/|c_u1|1", "/|c_u1|2"}, 2U},
    {"n_out_b", "OUT_B", {"/|c_u1|6", "/|c_u1|7"}, 2U},
    {"n_v5", "V5", {"/|c_u1|8", "/LEFT|c_left_r1|1", "/RIGHT|c_right_r1|1"}, 3U}
};

static const OraclePin changed_pins[] = {
    {"/", "c_u1", "p_u1_1", "OUT_A", 1U, 1U},
    {"/", "c_u1", "p_u1_2", "OUT_A", 2U, 1U},
    {"/", "c_u1", "p_u1_3", "BIAS_A", 3U, 1U},
    {"/", "c_u1", "p_u1_4", "GND", 4U, 3U},
    {"/", "c_u1", "p_u1_5", "BIAS_B", 5U, 2U},
    {"/", "c_u1", "p_u1_6", "OUT_B", 6U, 2U},
    {"/", "c_u1", "p_u1_7", "OUT_B", 7U, 2U},
    {"/", "c_u1", "p_u1_8", "V5", 8U, 3U},
    {"/LEFT", "c_left_r1", "p_left_r1_1", "V5", 1U, 1U},
    {"/LEFT", "c_left_r1", "p_left_r1_2", "BIAS_A", 2U, 1U},
    {"/LEFT", "c_left_r2", "p_left_r2_1", "BIAS_A", 1U, 1U},
    {"/LEFT", "c_left_r2", "p_left_r2_2", "GND", 2U, 1U},
    {"/RIGHT", "c_right_r1", "p_right_r1_1", "V5", 1U, 1U},
    {"/RIGHT", "c_right_r1", "p_right_r1_2", "BIAS_B", 2U, 1U},
    {"/RIGHT", "c_right_r2", "p_right_r2_1", "BIAS_A", 1U, 1U},
    {"/RIGHT", "c_right_r2", "p_right_r2_2", "GND", 2U, 1U}
};

static const OracleNet changed_nets[] = {
    {"n_bias_a", "BIAS_A",
     {"/|c_u1|3", "/LEFT|c_left_r1|2", "/LEFT|c_left_r2|1", "/RIGHT|c_right_r2|1"}, 4U},
    {"n_bias_b", "BIAS_B", {"/|c_u1|5", "/RIGHT|c_right_r1|2"}, 2U},
    {"n_gnd", "GND", {"/|c_u1|4", "/LEFT|c_left_r2|2", "/RIGHT|c_right_r2|2"}, 3U},
    {"n_out_a", "OUT_A", {"/|c_u1|1", "/|c_u1|2"}, 2U},
    {"n_out_b", "OUT_B", {"/|c_u1|6", "/|c_u1|7"}, 2U},
    {"n_v5", "V5", {"/|c_u1|8", "/LEFT|c_left_r1|1", "/RIGHT|c_right_r1|1"}, 3U}
};

static const OracleGraph base_oracle = {
    base_components, sizeof base_components / sizeof base_components[0],
    base_pins, sizeof base_pins / sizeof base_pins[0],
    base_nets, sizeof base_nets / sizeof base_nets[0],
    16U
};

static const OracleGraph changed_oracle = {
    base_components, sizeof base_components / sizeof base_components[0],
    changed_pins, sizeof changed_pins / sizeof changed_pins[0],
    changed_nets, sizeof changed_nets / sizeof changed_nets[0],
    16U
};

static int fail_text(const char *label, const char *what)
{
    if (fputs("FAIL ", stderr) == EOF || fputs(label, stderr) == EOF
        || fputs(": ", stderr) == EOF || fputs(what, stderr) == EOF
        || fputc('\n', stderr) == EOF) {
        return 1;
    }
    return 1;
}

static int fail_import(const char *label, const CpError *error)
{
    char detail[CP_ERROR_CAP + 64U];
    CpText text;
    cp_text_init(&text, detail, sizeof detail);
    cp_text_add(&text, "inspection failed: ");
    cp_text_add(&text, error->reason);
    cp_text_add(&text, " - ");
    cp_text_add(&text, error->message);
    if (text.failed) {
        return fail_text(label, "inspection failed");
    }
    return fail_text(label, detail);
}

static int fixture_path(char out[CP_PATH_CAP], const char *dir, // NOLINT(bugprone-easily-swappable-parameters)
                           const char *name)
{
    CpText joined;
    cp_text_init(&joined, out, CP_PATH_CAP);
    cp_text_add(&joined, dir);
    cp_text_char(&joined, '/');
    cp_text_add(&joined, name);
    if (joined.failed) {
        return fail_text(name, "fixture path too long");
    }
    return 0;
}

static bool graph_is_empty(const CpCircuitGraph *graph)
{
    return (bool)(graph->component_count == 0U && graph->pin_count == 0U
                  && graph->net_count == 0U && graph->net_pin_count == 0U);
}

static void oracle_str(CpText *text, const char *value)
{
    cp_text_char(text, '"');
    cp_text_add(text, value);
    cp_text_char(text, '"');
}

static void oracle_str_field(CpText *text, bool *first, const char *key, // NOLINT(bugprone-easily-swappable-parameters)
                             const char *value)
{
    if (!*first) {
        cp_text_char(text, ',');
    }
    *first = false;
    oracle_str(text, key);
    cp_text_char(text, ':');
    oracle_str(text, value);
}

static void oracle_uint_field(CpText *text, bool *first, const char *key,
                              unsigned value)
{
    if (!*first) {
        cp_text_char(text, ',');
    }
    *first = false;
    oracle_str(text, key);
    cp_text_char(text, ':');
    cp_text_uint(text, (unsigned long long)value);
}

static void oracle_component(CpText *text, const OracleComponent *item)
{
    bool first = true;
    cp_text_char(text, '{');
    oracle_str_field(text, &first, "instance_path", item->path);
    oracle_str_field(text, &first, "source_component_id", item->id);
    oracle_str_field(text, &first, "display_reference", item->ref);
    oracle_uint_field(text, &first, "unit_count", item->units);
    cp_text_char(text, '}');
}

static void oracle_pin(CpText *text, const OraclePin *item)
{
    bool first = true;
    cp_text_char(text, '{');
    oracle_str_field(text, &first, "instance_path", item->path);
    oracle_str_field(text, &first, "source_component_id", item->id);
    oracle_uint_field(text, &first, "pin_number", item->pin);
    oracle_str_field(text, &first, "source_port_id", item->port);
    oracle_uint_field(text, &first, "unit", item->unit);
    cp_text_add(text, ",\"net\":");
    oracle_str(text, item->net);
    cp_text_char(text, '}');
}

static void oracle_pin_ref(CpText *text, const char *key)
{
    const char *first = strchr(key, '|');
    const char *second = first == NULL ? NULL : strchr(first + 1, '|');
    if (first == NULL || second == NULL) {
        cp_text_add(text, "{\"bad\":true}");
        return;
    }
    cp_text_add(text, "{\"instance_path\":");
    cp_text_char(text, '"');
    for (const char *p = key; p < first; ++p) {
        cp_text_char(text, *p);
    }
    cp_text_add(text, "\",\"source_component_id\":\"");
    for (const char *p = first + 1; p < second; ++p) {
        cp_text_char(text, *p);
    }
    cp_text_add(text, "\",\"pin_number\":");
    cp_text_add(text, second + 1);
    cp_text_char(text, '}');
}

static void oracle_net(CpText *text, const OracleNet *item)
{
    bool first = true;
    cp_text_char(text, '{');
    oracle_str_field(text, &first, "source_net_id", item->id);
    oracle_str_field(text, &first, "name", item->name);
    cp_text_add(text, ",\"pins\":[");
    for (unsigned i = 0U; i < item->pin_count; ++i) {
        if (i > 0U) {
            cp_text_char(text, ',');
        }
        oracle_pin_ref(text, item->pins[i]);
    }
    cp_text_add(text, "]}");
}

static void oracle_graph(CpText *text, const OracleGraph *graph)
{
    cp_text_add(text, "{\"component_count\":");
    cp_text_uint(text, (unsigned long long)graph->component_count);
    cp_text_add(text, ",\"pin_count\":");
    cp_text_uint(text, (unsigned long long)graph->pin_count);
    cp_text_add(text, ",\"net_count\":");
    cp_text_uint(text, (unsigned long long)graph->net_count);
    cp_text_add(text, ",\"connected_pin_count\":");
    cp_text_uint(text, (unsigned long long)graph->connected_pins);
    cp_text_add(text, ",\"components\":[");
    for (size_t i = 0U; i < graph->component_count; ++i) {
        if (i > 0U) {
            cp_text_char(text, ',');
        }
        oracle_component(text, &graph->components[i]);
    }
    cp_text_add(text, "],\"pins\":[");
    for (size_t i = 0U; i < graph->pin_count; ++i) {
        if (i > 0U) {
            cp_text_char(text, ',');
        }
        oracle_pin(text, &graph->pins[i]);
    }
    cp_text_add(text, "],\"nets\":[");
    for (size_t i = 0U; i < graph->net_count; ++i) {
        if (i > 0U) {
            cp_text_char(text, ',');
        }
        oracle_net(text, &graph->nets[i]);
    }
    cp_text_add(text, "]}");
}

static void oracle_report(CpText *text, const OracleGraph *graph)
{
    cp_text_add(text, "{\"schema\":\"copperline.circuit-json.v1\",\"ok\":true,"
        "\"operation\":\"inspect_circuit_json\",\"graph\":");
    oracle_graph(text, graph);
    cp_text_add(text, ",\"summary\":\"Circuit JSON: ");
    cp_text_uint(text, (unsigned long long)graph->component_count);
    cp_text_add(text, " components, ");
    cp_text_uint(text, (unsigned long long)graph->pin_count);
    cp_text_add(text, " pins, ");
    cp_text_uint(text, (unsigned long long)graph->net_count);
    cp_text_add(text, " nets, ");
    cp_text_uint(text, (unsigned long long)graph->connected_pins);
    cp_text_add(text, " connected pins.\"}\n");
}

static int build_oracle(TestEnv *env, const OracleGraph *graph)
{
    CpText text;
    cp_text_init(&text, env->expected, sizeof env->expected);
    oracle_report(&text, graph);
    if (text.failed) {
        return fail_text("oracle", "expected report exceeds buffer");
    }
    return 0;
}

static int check_report_shape(const char *report, size_t len, const char *label)
{
    if (len == 0U || report[len - 1U] != '\n') {
        return fail_text(label, "report lacks a final newline");
    }
    for (size_t i = 0U; i + 1U < len; ++i) {
        if ((unsigned char)report[i] < 0x20U) {
            return fail_text(label, "report contains a raw control byte");
        }
    }
    return 0;
}

static int capture_step(FILE *file, TestEnv *env, size_t *total)
{
    if (*total + 1U >= sizeof env->report) {
        return -1;
    }
    size_t got = fread(env->report + *total, 1U,
                       sizeof env->report - 1U - *total, file);
    *total += got;
    if (got > 0U) {
        return 1;
    }
    return ferror(file) == 0 ? 0 : -1;
}

static void read_capture(FILE *file, TestEnv *env, bool *read_ok)
{
    size_t total = 0U;
    bool eof = false;
    for (unsigned step = 0U; step < 4096U && *read_ok && !eof; ++step) {
        int step_result = capture_step(file, env, &total);
        if (step_result < 0) {
            *read_ok = false;
        } else if (step_result == 0) {
            eof = true;
        }
    }
    env->report[total] = '\0';
    env->report_len = total;
    if (!eof) {
        *read_ok = false;
    }
}

static int capture_report(const CpCircuitInspect *inspect, TestEnv *env,
                          const char *label)
{
    FILE *file = tmpfile();
    if (file == NULL) {
        return fail_text(label, "tmpfile failed");
    }
    bool ok = cp_circuit_report_write(inspect, file);
    if (ok && fflush(file) != 0) {
        ok = false;
    }
    if (ok && fseek(file, 0L, SEEK_SET) != 0) {
        ok = false;
    }
    if (ok) {
        read_capture(file, env, &ok);
    }
    if (fclose(file) != 0 && ok) {
        ok = false;
    }
    if (!ok) {
        return fail_text(label, "report write or capture failed");
    }
    return check_report_shape(env->report, env->report_len, label);
}

static int expect_report_match(const TestEnv *env, const char *label)
{
    if (strcmp(env->report, env->expected) == 0) {
        return 0;
    }
    size_t index = 0U;
    while (env->report[index] != '\0' && env->expected[index] != '\0'
           && env->report[index] == env->expected[index]) {
        index++;
    }
    char detail[160];
    CpText text;
    cp_text_init(&text, detail, sizeof detail);
    cp_text_add(&text, "report mismatch at byte ");
    cp_text_uint(&text, (unsigned long long)index);
    cp_text_add(&text, " (actual ");
    cp_text_uint(&text, (unsigned long long)env->report_len);
    cp_text_add(&text, " bytes, expected ");
    cp_text_uint(&text, (unsigned long long)strlen(env->expected));
    cp_text_add(&text, " bytes)");
    if (text.failed) {
        return fail_text(label, "serialized report mismatch");
    }
    return fail_text(label, detail);
}

static int inspect_fixture(TestEnv *env, const char *dir, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                           bool with_root, const char *label)
{
    char path[CP_PATH_CAP] = {0};
    if (fixture_path(path, dir, name) != 0) {
        return 1;
    }
    CpCircuitInspectRequest request;
    request.path = path;
    request.root = with_root ? dir : NULL;
    if (!cp_circuit_inspect_file(&request, &env->inspect)) {
        return fail_import(label, &env->inspect.error);
    }
    if (env->inspect.error.status != CP_STATUS_OK) {
        return fail_text(label, "success left an error status");
    }
    return 0;
}

static int inspect_text(TestEnv *env, const char *text, size_t len,
                        const char *label)
{
    if (!cp_circuit_inspect_text(text, len, &env->inspect)) {
        return fail_import(label, &env->inspect.error);
    }
    if (env->inspect.error.status != CP_STATUS_OK) {
        return fail_text(label, "success left an error status");
    }
    return 0;
}

static int check_error_state(TestEnv *env, const char *label, // NOLINT(bugprone-easily-swappable-parameters)
                             const char *reason)
{
    const CpError *error = &env->inspect.error;
    if (error->status != CP_STATUS_INPUT
        || strcmp(error->category, "invalid_input") != 0
        || strcmp(error->reason, reason) != 0) {
        return fail_import(label, error);
    }
    if (error->message[0] == '\0' || error->recovery[0] == '\0') {
        return fail_text(label, "error lacks message or recovery");
    }
    if (!graph_is_empty(&env->inspect.graph)) {
        return fail_text(label, "rejected inspection left a partial graph");
    }
    if (capture_report(&env->inspect, env, label) != 0) {
        return 1;
    }
    static const char prefix[] =
        "{\"schema\":\"copperline.circuit-json.v1\",\"ok\":false,"
        "\"operation\":\"inspect_circuit_json\",\"error\":{"
        "\"category\":\"invalid_input\",\"code\":2,\"reason\":\"";
    if (strncmp(env->report, prefix, strlen(prefix)) != 0
        || strstr(env->report, "\",\"message\":\"") == NULL
        || strstr(env->report, "\",\"recovery\":\"") == NULL
        || strstr(env->report, "\"graph\"") != NULL
        || strchr(env->report, '\n') != &env->report[env->report_len - 1U]) {
        return fail_text(label, "error report shape mismatch");
    }
    char needle[96] = {0};
    CpText text;
    cp_text_init(&text, needle, sizeof needle);
    cp_text_add(&text, "\"reason\":\"");
    cp_text_add(&text, reason);
    cp_text_add(&text, "\"");
    if (text.failed || strstr(env->report, needle) == NULL) {
        return fail_text(label, "error report reason mismatch");
    }
    return 0;
}

static int expect_text_error(TestEnv *env, const char *label, // NOLINT(bugprone-easily-swappable-parameters)
                             const char *reason, const char *text, // NOLINT(bugprone-easily-swappable-parameters)
                             size_t len)
{
    if (cp_circuit_inspect_text(text, len, &env->inspect)) {
        return fail_text(label, "unexpected inspection success");
    }
    return check_error_state(env, label, reason);
}

static int expect_file_error(TestEnv *env, const char *label, // NOLINT(bugprone-easily-swappable-parameters)
                             const char *reason, const char *path, // NOLINT(bugprone-easily-swappable-parameters)
                             const char *root) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpCircuitInspectRequest request;
    request.path = path;
    request.root = root;
    if (cp_circuit_inspect_file(&request, &env->inspect)) {
        return fail_text(label, "unexpected file inspection success");
    }
    return check_error_state(env, label, reason);
}

static int run_base_fixture(TestEnv *env, const char *dir)
{
    if (inspect_fixture(env, dir, "dual-follower.json", true,
                        "base fixture") != 0) {
        return 1;
    }
    if (env->inspect.graph.component_count != 5U
        || env->inspect.graph.pin_count != 16U
        || env->inspect.graph.net_count != 6U
        || env->inspect.graph.net_pin_count != 16U) {
        return fail_text("base fixture", "unexpected graph counts");
    }
    if (build_oracle(env, &base_oracle) != 0) {
        return 1;
    }
    if (capture_report(&env->inspect, env, "base fixture") != 0
        || expect_report_match(env, "base fixture serialized oracle") != 0) {
        return 1;
    }
    if (inspect_fixture(env, dir, "dual-follower.json", false,
                        "base without root") != 0
        || capture_report(&env->inspect, env, "base without root") != 0) {
        return 1;
    }
    return expect_report_match(env, "base without root oracle");
}

static int run_reordered_same(TestEnv *env, const char *dir)
{
    if (inspect_fixture(env, dir, "dual-follower.json", true,
                        "reordered base") != 0) {
        return 1;
    }
    if (capture_report(&env->inspect, env, "reordered base") != 0) {
        return 1;
    }
    char base_report[ORACLE_CAP] = {0};
    if (!cp_copy(base_report, sizeof base_report, env->report)) {
        return fail_text("reordered base", "base report too large");
    }
    if (inspect_fixture(env, dir, "dual-follower-reordered.json", true,
                        "reordered fixture") != 0) {
        return 1;
    }
    if (build_oracle(env, &base_oracle) != 0
        || capture_report(&env->inspect, env, "reordered fixture") != 0) {
        return 1;
    }
    if (strcmp(base_report, env->expected) != 0) {
        return fail_text("reordered fixture", "base report differs from oracle");
    }
    if (strcmp(base_report, env->report) != 0) {
        return fail_text("reordered fixture",
                         "reordered records changed serialized graph");
    }
    return 0;
}

static int count_occurrences(const char *text, const char *needle) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t needle_len = strlen(needle);
    int count = 0;
    if (needle_len == 0U) {
        return 0;
    }
    const char *cursor = text;
    for (unsigned step = 0U; step < 64U; ++step) {
        const char *found = strstr(cursor, needle);
        if (found == NULL) {
            break;
        }
        count++;
        cursor = found + needle_len;
    }
    return count;
}

static int run_changed_pin(TestEnv *env, const char *dir)
{
    if (inspect_fixture(env, dir, "dual-follower.json", true,
                        "changed base") != 0
        || capture_report(&env->inspect, env, "changed base") != 0) {
        return 1;
    }
    char base_report[ORACLE_CAP] = {0};
    if (!cp_copy(base_report, sizeof base_report, env->report)) {
        return fail_text("changed base", "base report too large");
    }
    if (build_oracle(env, &base_oracle) != 0
        || expect_report_match(env, "changed base oracle") != 0) {
        return 1;
    }
    if (inspect_fixture(env, dir, "dual-follower-right-r2-pin1.json",
                        true, "changed pin fixture") != 0) {
        return 1;
    }
    if (build_oracle(env, &changed_oracle) != 0
        || capture_report(&env->inspect, env, "changed pin fixture") != 0
        || expect_report_match(env, "changed pin oracle") != 0) {
        return 1;
    }
    if (strcmp(base_report, env->report) == 0) {
        return fail_text("changed pin", "changed fixture report did not change");
    }
    if (count_occurrences(base_report, "\"display_reference\":\"R1\"") != 2
        || count_occurrences(base_report, "\"display_reference\":\"R2\"") != 2) {
        return fail_text("repeated refs", "repeated references not preserved");
    }
    if (strstr(env->report,
               "\"source_port_id\":\"p_right_r2_1\",\"unit\":1,\"net\":\"BIAS_A\"}")
            == NULL
        || strstr(base_report,
                  "\"source_port_id\":\"p_right_r2_1\",\"unit\":1,\"net\":\"BIAS_B\"}")
            == NULL) {
        return fail_text("changed pin", "intended pin net change missing");
    }
    return 0;
}

static int check_multi_unit_serialized(const TestEnv *env)
{
    static const char component[] =
        "{\"instance_path\":\"/\",\"source_component_id\":\"c_u1\","
        "\"display_reference\":\"U1\",\"unit_count\":3}";
    static const char *const pins[] = {
        "\"source_port_id\":\"p_u1_1\",\"unit\":1,\"net\":\"OUT_A\"",
        "\"source_port_id\":\"p_u1_2\",\"unit\":1,\"net\":\"OUT_A\"",
        "\"source_port_id\":\"p_u1_3\",\"unit\":1,\"net\":\"BIAS_A\"",
        "\"source_port_id\":\"p_u1_4\",\"unit\":3,\"net\":\"GND\"",
        "\"source_port_id\":\"p_u1_5\",\"unit\":2,\"net\":\"BIAS_B\"",
        "\"source_port_id\":\"p_u1_6\",\"unit\":2,\"net\":\"OUT_B\"",
        "\"source_port_id\":\"p_u1_7\",\"unit\":2,\"net\":\"OUT_B\"",
        "\"source_port_id\":\"p_u1_8\",\"unit\":3,\"net\":\"V5\""
    };
    if (strstr(env->report, component) == NULL) {
        return fail_text("multi-unit", "single physical component missing");
    }
    for (size_t i = 0U; i < sizeof pins / sizeof pins[0]; ++i) {
        if (strstr(env->report, pins[i]) == NULL) {
            return fail_text("multi-unit", "serialized pin unit mismatch");
        }
    }
    return 0;
}

static int run_multi_unit(TestEnv *env, const char *dir)
{
    if (inspect_fixture(env, dir, "dual-follower.json", true,
                        "multi-unit fixture") != 0
        || capture_report(&env->inspect, env, "multi-unit fixture") != 0) {
        return 1;
    }
    if (env->inspect.graph.component_count != 5U
        || count_occurrences(env->report,
            "\"source_component_id\":\"c_u1\",\"display_reference\"") != 1) {
        return fail_text("multi-unit", "unexpected serialized component count");
    }
    if (check_multi_unit_serialized(env) != 0) {
        return 1;
    }
    static const char missing_mapping[] =
        "[{\"type\":\"source_component\",\"source_component_id\":\"u1\","
        "\"name\":\"U1\",\"unit_count\":2},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p1\","
        "\"source_component_id\":\"u1\",\"pin_number\":1}]";
    return expect_text_error(env, "multi-unit missing mapping",
                             "missing_unit_mapping", missing_mapping,
                             strlen(missing_mapping));
}

static int run_open_pin(TestEnv *env, const char *dir)
{
    (void)dir;
    static const char text[] =
        "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p2\",\"source_component_id\":\"c1\",\"pin_number\":2},"
        "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"},"
        "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]}]";
    if (inspect_text(env, text, strlen(text), "open pin control") != 0
        || capture_report(&env->inspect, env, "open pin control") != 0) {
        return 1;
    }
    if (strstr(env->report,
               "\"component_count\":1,\"pin_count\":2,\"net_count\":1,"
               "\"connected_pin_count\":1") == NULL
        || strstr(env->report,
                  "\"source_port_id\":\"p1\",\"unit\":1,\"net\":\"V1\"") == NULL
        || strstr(env->report,
                  "\"source_port_id\":\"p2\",\"unit\":1,\"net\":null") == NULL
        || strstr(env->report,
                  "\"summary\":\"Circuit JSON: 1 components, 2 pins, 1 nets, 1 connected pins.\"")
            == NULL) {
        return fail_text("open pin control", "serialized open pin mismatch");
    }
    return 0;
}

/* Each pin of a component with stated numbers has the number, also in a net. */
static int run_stated_numbers(TestEnv *env, const char *dir)
{
    static const char text[] =
        "[{\"type\":\"source_component\",\"source_component_id\":\"u1\",\"name\":\"U1\"},"
        "{\"type\":\"source_component\",\"source_component_id\":\"u2\",\"name\":\"U2\"},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"u1\",\"pin_number\":7},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p2\",\"source_component_id\":\"u2\",\"pin_number\":7},"
        "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"N\"},"
        "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]},"
        "{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\",\"numbers\":[{\"pin_number\":7,\"number\":\"A\\\\7\"}]}]";
    (void)dir;
    if (inspect_text(env, text, strlen(text), "stated numbers") != 0
        || capture_report(&env->inspect, env, "stated numbers") != 0) {
        return 1;
    }
    if (count_occurrences(env->report,
                          "\"pin_number\":7,\"number\":\"A\\\\7\"") != 2
        || count_occurrences(env->report, "\"number\":") != 2) {
        return fail_text("stated numbers", "unexpected members");
    }
    return 0;
}

static int invalid_text_cases(TestEnv *env)
{
    static const char malformed[] = "[{\"type\":";
    static const char duplicate[] =
        "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
        "{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R2\"}]";
    static const char missing_port[] =
        "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"}]";
    static const char ambiguous[] =
        "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p2\",\"source_component_id\":\"c1\",\"pin_number\":1}]";
    static const char builder[] = "[{\"type\":\"source_error\"}]";
    if (expect_text_error(env, "malformed json", "invalid_json", malformed,
                          strlen(malformed)) != 0
        || expect_text_error(env, "duplicate identity", "duplicate_identity",
                             duplicate, strlen(duplicate)) != 0
        || expect_text_error(env, "missing port", "missing_port",
                             missing_port, strlen(missing_port)) != 0
        || expect_text_error(env, "ambiguous port", "ambiguous_port",
                             ambiguous, strlen(ambiguous)) != 0
        || expect_text_error(env, "builder error", "builder_error", builder,
                             strlen(builder)) != 0) {
        return 1;
    }
    return 0;
}

static int build_component_overflow(TestEnv *env, size_t *len)
{
    CpText text;
    cp_text_init(&text, env->scratch, sizeof env->scratch);
    cp_text_char(&text, '[');
    for (unsigned i = 0U; i <= (unsigned)CP_CIRCUIT_MAX_COMPONENTS; ++i) {
        if (i > 0U) {
            cp_text_char(&text, ',');
        }
        cp_text_add(&text, "{\"type\":\"source_component\","
            "\"source_component_id\":\"c");
        cp_text_uint(&text, (unsigned long long)i);
        cp_text_add(&text, "\",\"name\":\"R1\"}");
    }
    cp_text_char(&text, ']');
    if (text.failed) {
        return fail_text("component capacity", "generated input too large");
    }
    *len = text.len;
    return 0;
}

static int build_record_overflow(TestEnv *env, size_t *len)
{
    CpText text;
    cp_text_init(&text, env->scratch, sizeof env->scratch);
    cp_text_char(&text, '[');
    for (unsigned i = 0U; i <= (unsigned)CP_CIRCUIT_MAX_RECORDS; ++i) {
        if (i > 0U) {
            cp_text_char(&text, ',');
        }
        cp_text_add(&text, "{\"type\":\"source_board\"}");
    }
    cp_text_char(&text, ']');
    if (text.failed) {
        return fail_text("record capacity", "generated input too large");
    }
    *len = text.len;
    return 0;
}

static int capacity_text_cases(TestEnv *env)
{
    size_t i = 0U;
    while (i <= (size_t)CP_CIRCUIT_MAX_BYTES) {
        env->scratch[i] = ' ';
        i++;
    }
    env->scratch[CP_CIRCUIT_MAX_BYTES + 1U] = '\0';
    if (expect_text_error(env, "bytes over budget", "limit_exceeded",
                          env->scratch,
                          (size_t)CP_CIRCUIT_MAX_BYTES + 1U) != 0) {
        return 1;
    }
    size_t len = 0U;
    if (build_component_overflow(env, &len) != 0
        || expect_text_error(env, "component capacity", "limit_exceeded",
                             env->scratch, len) != 0) {
        return 1;
    }
    if (build_record_overflow(env, &len) != 0
        || expect_text_error(env, "record capacity", "limit_exceeded",
                             env->scratch, len) != 0) {
        return 1;
    }
    return 0;
}

static int temp_base_path(char base[CP_PATH_CAP])
{
    CpEnvResult found = cp_platform_env_get("TMPDIR", base, CP_PATH_CAP);
    if (found == CP_ENV_ABSENT) {
        found = cp_platform_env_get("TEMP", base, CP_PATH_CAP);
    }
    if (found == CP_ENV_ABSENT) {
        found = cp_platform_env_get("TMP", base, CP_PATH_CAP);
    }
    if (found == CP_ENV_OVER_LIMIT) {
        return fail_text("temp path", "temp directory variable too long");
    }
    if (found == CP_ENV_ABSENT) {
        const char *fallback = cp_platform_path_kind("/tmp") == CP_FS_DIR
            ? "/tmp" : ".";
        if (!cp_copy(base, CP_PATH_CAP, fallback)) {
            return fail_text("temp path", "temp fallback failed");
        }
    }
    return 0;
}

/* Windows rejects these characters in a file or directory name, and treats a
 * colon as an alternate data stream. Check on every platform so a POSIX run
 * finds the defect. */
static bool portable_name(const char *name)
{
    static const char reserved[] = "<>:\"/\\|?*";
    size_t len = strlen(name);
    for (size_t i = 0U; i < len; ++i) {
        unsigned char value = (unsigned char)name[i];
        if (value < 0x20U || value == 0x7FU
            || strchr(reserved, (int)value) != NULL) {
            return false;
        }
    }
    return len > 0U;
}

static int storage_name(char name[CP_NAME_CAP], const char *dir,
                        unsigned attempt)
{
    uint64_t hash = 14695981039346656037ULL;
    cp_hash_fnv1a_text(&hash, dir);
    char suffix[32] = {0};
    if (!cp_hash_format(suffix, hash)) {
        return fail_text("temp storage", "hash format failed");
    }
    char *separator = strchr(suffix, ':');
    if (separator != NULL) {
        *separator = '-';
    }
    CpText text;
    cp_text_init(&text, name, CP_NAME_CAP);
    cp_text_add(&text, "copperline-circuit-inspect-");
    cp_text_add(&text, suffix);
    cp_text_char(&text, '-');
    cp_text_uint(&text, (unsigned long long)attempt);
    if (text.failed) {
        return fail_text("temp storage", "temp name too long");
    }
    return portable_name(name) ? 0
        : fail_text("temp storage", "temp name is not portable");
}

/* Each reserved character must be rejected, and each generated name must be
 * accepted for any fixture directory and attempt. */
static int run_storage_names(TestEnv *env, const char *dir)
{
    (void)env;
    static const char *const bad[] = {
        "", "a<b", "a>b", "a:b", "a\"b", "a/b", "a\\b", "a|b", "a?b", "a*b",
        "a\001b", "a\nb", "a\037b", "a\177b",
        "copperline-circuit-inspect-fnv1a64:0123456789abcdef-0"
    };
    int failures = 0;
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        if (portable_name(bad[i])) {
            failures += fail_text("storage names", "reserved name accepted");
        }
    }
    const char *const dirs[] = {
        dir, "fixtures/circuit-json", "C:\\RUNNER~1\\Temp\\", "a b?*", ""
    };
    static const unsigned attempts[] = {0U, 1U, STORAGE_ATTEMPTS - 1U};
    for (size_t i = 0U; i < sizeof dirs / sizeof dirs[0]; ++i) {
        for (size_t j = 0U; j < sizeof attempts / sizeof attempts[0]; ++j) {
            char name[CP_NAME_CAP] = {0};
            failures += storage_name(name, dirs[i], attempts[j]);
        }
    }
    return failures;
}

/* Create one directory that belongs to this invocation. Directory creation is
 * exclusive on POSIX and Windows: an existing entry, from a concurrent run or
 * an interrupted one, moves to the next bounded name and is never reused. */
static int storage_acquire(TempStorage *storage, const char *dir)
{
    *storage = (TempStorage){{0}, {0}};
    char base[CP_PATH_CAP] = {0};
    if (temp_base_path(base) != 0) {
        return 1;
    }
    for (unsigned attempt = 0U; attempt < STORAGE_ATTEMPTS; ++attempt) {
        char name[CP_NAME_CAP] = {0};
        if (storage_name(name, dir, attempt) != 0) {
            return 1;
        }
        if (!cp_path_join(storage->dir, base, name)
            || !cp_path_join(storage->path, storage->dir, "input.json")) {
            return fail_text("temp storage", "temp path join failed");
        }
        CpDirResult made = cp_platform_mkdir(storage->dir);
        if (made == CP_DIR_OK) {
            return 0;
        }
        if (made != CP_DIR_EXISTS) {
            return fail_text("temp storage", "temp directory create failed");
        }
    }
    return fail_text("temp storage", "no free temp directory name");
}

/* Remove only the file and directory of this invocation. */
static int storage_release(const TempStorage *storage)
{
    bool removed = cp_platform_unlink(storage->path);
    if (!cp_platform_rmdir(storage->dir) || !removed) {
        return fail_text("temp storage", "temp storage remove failed");
    }
    return 0;
}

static int write_capacity_temp(const char *path, size_t total)
{
    static const char prefix[] =
        "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]";
    size_t prefix_len = strlen(prefix);
    if (total < prefix_len) {
        return fail_text("capacity temp file", "target size too small");
    }
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        return fail_text("capacity temp file", "cannot create temp file");
    }
    bool ok = fwrite(prefix, 1U, prefix_len, file) == prefix_len;
    char block[BLOCK_CAP];
    for (size_t i = 0U; i < sizeof block; ++i) {
        block[i] = ' ';
    }
    size_t remaining = total - prefix_len;
    for (unsigned step = 0U; step < 300U && remaining > 0U && ok; ++step) {
        size_t chunk = remaining > sizeof block ? sizeof block : remaining;
        if (fwrite(block, 1U, chunk, file) != chunk) {
            ok = false;
        } else {
            remaining -= chunk;
        }
    }
    /* Always close the file: Windows cannot delete a file that is open. */
    bool closed = (bool)(fclose(file) == 0);
    ok = (bool)(ok && remaining == 0U && closed);
    if (!ok) {
        return fail_text("capacity temp file", "temp write failed");
    }
    return 0;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static int expect_file_at_budget(TestEnv *env, const char *path,
                                 const char *label)
{
    CpCircuitInspectRequest request;
    request.path = path;
    request.root = NULL;
    if (!cp_circuit_inspect_file(&request, &env->inspect)) {
        return fail_import(label, &env->inspect.error);
    }
    if (env->inspect.graph.component_count != 1U
        || env->inspect.graph.pin_count != 1U) {
        return fail_text(label, "unexpected graph");
    }
    return 0;
}

static int capacity_file_case(TestEnv *env, const char *dir)
{
    TempStorage storage;
    if (storage_acquire(&storage, dir) != 0) {
        return 1;
    }
    int status = write_capacity_temp(storage.path,
                                     (size_t)CP_CIRCUIT_MAX_BYTES);
    if (status == 0) {
        status = expect_file_at_budget(env, storage.path,
                                       "file at byte budget");
    }
    if (status == 0) {
        status = write_capacity_temp(storage.path,
                                     (size_t)CP_CIRCUIT_MAX_BYTES + 1U);
    }
    if (status == 0) {
        status = expect_file_error(env, "file over byte budget",
                                   "limit_exceeded", storage.path, NULL);
    }
    int released = storage_release(&storage);
    return status != 0 ? status : released;
}

/* Interleave two invocations that share the temporary directory and the
 * fixture directory. Neither may see, replace or remove the other's input. */
static int run_storage_isolation(TestEnv *env, const char *dir)
{
    TempStorage first;
    TempStorage second;
    if (storage_acquire(&first, dir) != 0) {
        return 1;
    }
    if (storage_acquire(&second, dir) != 0) {
        return 1 + storage_release(&first);
    }
    int failures = 0;
    if (strcmp(first.path, second.path) == 0) {
        failures += fail_text("storage isolation",
                              "concurrent runs share one input path");
    }
    failures += write_capacity_temp(first.path, (size_t)CP_CIRCUIT_MAX_BYTES);
    failures += write_capacity_temp(second.path,
                                    (size_t)CP_CIRCUIT_MAX_BYTES + 1U);
    failures += expect_file_at_budget(env, first.path,
                                      "first run after second write");
    failures += expect_file_error(env, "second run over budget",
                                  "limit_exceeded", second.path, NULL);
    failures += storage_release(&second);
    failures += expect_file_at_budget(env, first.path,
                                      "first run after second cleanup");
    failures += storage_release(&first);
    /* A concurrent run may take a released name at once, so do not test the
     * released paths here. storage_release checks its own removal. */
    return failures;
}

static int null_request_pointer_case(TestEnv *env)
{
    if (cp_circuit_inspect_file(NULL, &env->inspect)) {
        return fail_text("null request pointer", "null request accepted");
    }
    return check_error_state(env, "null request pointer", "invalid_argument");
}

static int file_error_cases(TestEnv *env, const char *dir)
{
    char root_path[CP_PATH_CAP] = {0};
    char missing[CP_PATH_CAP] = {0};
    char escaped[CP_PATH_CAP] = {0};
    if (fixture_path(root_path, dir, "dual-follower.json") != 0
        || fixture_path(missing, dir, "does-not-exist.json") != 0) {
        return 1;
    }
    CpText escape;
    cp_text_init(&escape, escaped, sizeof escaped);
    cp_text_add(&escape, dir);
    cp_text_add(&escape, "/../../README.md");
    if (escape.failed) {
        return fail_text("path escape", "generated path too long");
    }
    if (expect_file_error(env, "missing input file", "missing_input",
                          missing, dir) != 0
        || expect_file_error(env, "directory input", "unreadable_input",
                             dir, NULL) != 0
        || expect_file_error(env, "path escape", "path_escape",
                             escaped, dir) != 0
        || expect_file_error(env, "invalid root", "invalid_path",
                             root_path, root_path) != 0
        || expect_file_error(env, "empty path", "invalid_path", "", NULL) != 0
        || expect_file_error(env, "null request", "invalid_argument",
                             NULL, NULL) != 0
        || null_request_pointer_case(env) != 0) {
        return 1;
    }
    return 0;
}

static int run_invalid_capacity(TestEnv *env, const char *dir)
{
    if (invalid_text_cases(env) != 0
        || capacity_text_cases(env) != 0
        || file_error_cases(env, dir) != 0
        || capacity_file_case(env, dir) != 0) {
        return 1;
    }
    if (cp_circuit_inspect_text("[", 1U, NULL)) {
        return fail_text("null inspect", "null result accepted");
    }
    return 0;
}

static int run_json_escaping(TestEnv *env, const char *dir)
{
    (void)dir;
    static const char escaped_text[] =
        "[{\"type\":\"source_group\",\"source_group_id\":\"g0\",\"name\":\"root\"},"
        "{\"type\":\"source_group\",\"source_group_id\":\"g\\\\1\",\"name\":\"G\\\\1\",\"parent_source_group_id\":\"g0\"},"
        "{\"type\":\"source_component\",\"source_component_id\":\"c\\\\1\",\"name\":\"R\\\\1\",\"source_group_id\":\"g\\\\1\",\"unit_count\":2},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p\\\\1\",\"source_component_id\":\"c\\\\1\",\"pin_number\":1},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p\\\\2\",\"source_component_id\":\"c\\\\1\",\"pin_number\":2},"
        "{\"type\":\"copperline_unit_mapping\",\"source_component_id\":\"c\\\\1\",\"units\":[{\"unit\":1,\"pins\":[1]},{\"unit\":2,\"pins\":[2]}]},"
        "{\"type\":\"source_net\",\"source_net_id\":\"n\\\\1\",\"name\":\"V\\\\1\"},"
        "{\"type\":\"source_trace\",\"source_trace_id\":\"t\\\\1\",\"connected_source_port_ids\":[\"p\\\\1\"],\"connected_source_net_ids\":[\"n\\\\1\"]}]";
    if (inspect_text(env, escaped_text, strlen(escaped_text),
                     "json escaping") != 0
        || capture_report(&env->inspect, env, "json escaping") != 0) {
        return 1;
    }
    if (strstr(env->report, "\"instance_path\":\"/G\\\\1\"") == NULL
        || strstr(env->report, "\"source_component_id\":\"c\\\\1\"") == NULL
        || strstr(env->report, "\"display_reference\":\"R\\\\1\"") == NULL
        || strstr(env->report, "\"source_port_id\":\"p\\\\1\"") == NULL
        || strstr(env->report, "\"source_net_id\":\"n\\\\1\"") == NULL
        || strstr(env->report, "\"name\":\"V\\\\1\"") == NULL
        || strstr(env->report, "\"/G\\1\"") != NULL
        || strstr(env->report,
                  "\"summary\":\"Circuit JSON: 1 components, 2 pins, 1 nets, 1 connected pins.\"")
            == NULL) {
        return fail_text("json escaping", "serialized escaping mismatch");
    }
    cp_circuit_inspect_init(&env->inspect);
    cp_error_set(&env->inspect.error, CP_STATUS_INPUT, "invalid_input",
                 "bad\"x", "line\n\t\x01\\end", "fix\"\\\x02");
    if (capture_report(&env->inspect, env, "error escaping") != 0) {
        return 1;
    }
    if (strstr(env->report, "\"reason\":\"bad\\\"x\"") == NULL
        || strstr(env->report,
                  "\"message\":\"line\\u000a\\u0009\\u0001\\\\end\"")
            == NULL
        || strstr(env->report, "\"recovery\":\"fix\\\"\\\\\\u0002\"")
            == NULL) {
        return fail_text("error escaping", "error JSON escaping mismatch");
    }
    return 0;
}

static int check_graph_rejected(TestEnv *env, FILE *file, const char *label)
{
    bool wrote = cp_circuit_report_write(&env->inspect, file);
    long position = ftell(file);
    if (wrote || position != 0L) {
        return fail_text(label, "invalid graph emitted bytes");
    }
    return 0;
}

static int overflow_counts_case(TestEnv *env, FILE *file)
{
    CpCircuitGraph *graph = &env->inspect.graph;
    int failures = 0;
    size_t saved = graph->component_count;
    graph->component_count = CP_CIRCUIT_MAX_COMPONENTS + 1U;
    failures += check_graph_rejected(env, file, "component count overflow");
    graph->component_count = saved;
    saved = graph->pin_count;
    graph->pin_count = CP_CIRCUIT_MAX_PINS + 1U;
    failures += check_graph_rejected(env, file, "pin count overflow");
    graph->pin_count = saved;
    saved = graph->net_count;
    graph->net_count = CP_CIRCUIT_MAX_NETS + 1U;
    failures += check_graph_rejected(env, file, "net count overflow");
    graph->net_count = saved;
    saved = graph->net_pin_count;
    graph->net_pin_count = CP_CIRCUIT_MAX_PINS + 1U;
    failures += check_graph_rejected(env, file, "net pin count overflow");
    graph->net_pin_count = saved;
    return failures;
}

static int bad_pin_links_case(TestEnv *env, FILE *file)
{
    CpCircuitGraph *graph = &env->inspect.graph;
    CpCircuitPin *pin = &graph->pins[0];
    int failures = 0;
    unsigned saved_component = pin->component_index;
    int saved_net = pin->net_index;
    pin->component_index = (unsigned)graph->component_count;
    failures += check_graph_rejected(env, file, "pin component link");
    pin->component_index = saved_component;
    pin->net_index = -2;
    failures += check_graph_rejected(env, file, "pin net below range");
    pin->net_index = (int)graph->net_count;
    failures += check_graph_rejected(env, file, "pin net above range");
    pin->net_index = saved_net;
    return failures;
}

static size_t find_other_net_pin(const CpCircuitGraph *graph)
{
    for (size_t i = 0U; i < graph->pin_count; ++i) {
        if (graph->pins[i].net_index != 0) {
            return i;
        }
    }
    return graph->pin_count;
}

static int bad_net_links_case(TestEnv *env, FILE *file)
{
    CpCircuitGraph *graph = &env->inspect.graph;
    CpCircuitNet *net = &graph->nets[0];
    int failures = 0;
    unsigned saved_start = net->pin_start;
    unsigned saved_count = net->pin_count;
    net->pin_start = (unsigned)graph->net_pin_count;
    net->pin_count = 1U;
    failures += check_graph_rejected(env, file, "net pin start range");
    net->pin_start = saved_start;
    net->pin_count = saved_count;
    net->pin_start = (unsigned)graph->net_pin_count + 1U;
    net->pin_count = 0U;
    failures += check_graph_rejected(env, file, "net pin slice range");
    net->pin_start = saved_start;
    net->pin_count = saved_count;
    size_t other = find_other_net_pin(graph);
    if (other >= graph->pin_count) {
        return fail_text("net pin membership", "no other net pin found");
    }
    unsigned saved_entry = graph->net_pins[saved_start];
    graph->net_pins[saved_start] = (unsigned)other;
    failures += check_graph_rejected(env, file, "net pin membership");
    graph->net_pins[saved_start] = saved_entry;
    return failures;
}

static int invalid_graph_links_case(TestEnv *env)
{
    FILE *file = tmpfile();
    if (file == NULL) {
        return fail_text("invalid graph links", "tmpfile failed");
    }
    int failures = overflow_counts_case(env, file);
    failures += bad_pin_links_case(env, file);
    failures += bad_net_links_case(env, file);
    if (fclose(file) != 0 && failures == 0) {
        failures = fail_text("invalid graph links", "tmpfile close failed");
    }
    return failures;
}

static int run_output_failure(TestEnv *env, const char *dir)
{
    char readme[CP_PATH_CAP] = {0};
    if (inspect_fixture(env, dir, "dual-follower.json", true,
                        "output failure setup") != 0
        || fixture_path(readme, dir, "README.md") != 0) {
        return 1;
    }
    FILE *read_only = fopen(readme, "rb");
    if (read_only == NULL) {
        return fail_text("output failure", "read-only fixture cannot open");
    }
    bool wrote = cp_circuit_report_write(&env->inspect, read_only);
    if (fclose(read_only) != 0) {
        return fail_text("output failure", "read-only fixture close failed");
    }
    if (wrote) {
        return fail_text("output failure", "read-only stream accepted output");
    }
    if (cp_circuit_report_write(NULL, stdout)
        || cp_circuit_report_write(&env->inspect, NULL)) {
        return fail_text("output failure", "null report argument accepted");
    }
    if (invalid_graph_links_case(env) != 0) {
        return 1;
    }
    if (cp_circuit_inspect_text("[", 1U, &env->inspect)) {
        return fail_text("error output failure", "invalid text accepted");
    }
    read_only = fopen(readme, "rb");
    if (read_only == NULL) {
        return fail_text("error output failure",
                         "read-only fixture cannot open");
    }
    wrote = cp_circuit_report_write(&env->inspect, read_only);
    if (fclose(read_only) != 0) {
        return fail_text("error output failure", "read-only close failed");
    }
    if (wrote || cp_circuit_report_write(&env->inspect, NULL)) {
        return fail_text("error output failure",
                         "error report output failure accepted");
    }
    return 0;
}

typedef int (*GroupRunner)(TestEnv *env, const char *dir);

static int report_summary(int checks)
{
    char summary[64];
    CpText text;
    cp_text_init(&text, summary, sizeof summary);
    cp_text_add(&text, "PASS Circuit JSON inspection tests (");
    cp_text_uint(&text, (unsigned long long)checks);
    cp_text_add(&text, " groups)\n");
    if (text.failed || fputs(summary, stdout) == EOF) {
        return 1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    static TestEnv env;
    if (argc > 2) {
        return fail_text("usage", "pass the fixture directory only");
    }
    const char *dir = argc == 2 ? argv[1] : "fixtures/circuit-json";
    const GroupRunner groups[] = {
        run_base_fixture,
        run_reordered_same,
        run_changed_pin,
        run_multi_unit,
        run_open_pin,
        run_stated_numbers,
        run_invalid_capacity,
        run_storage_names,
        run_storage_isolation,
        run_json_escaping,
        run_output_failure
    };
    int failures = 0;
    int checks = 0;
    for (size_t i = 0U; i < sizeof groups / sizeof groups[0]; ++i) {
        failures += groups[i](&env, dir);
        checks++;
    }
    if (failures != 0) {
        if (fputs("FAIL Circuit JSON inspection tests\n", stderr) == EOF) {
            return 1;
        }
        return 1;
    }
    return report_summary(checks);
}
