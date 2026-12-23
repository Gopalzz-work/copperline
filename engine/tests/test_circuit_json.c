#include <stdio.h>
#include <string.h>
#include "../src/circuit.h"
#include "../src/cp_limits.h"
#include "../src/status.h"

typedef struct {
    CpCircuitWorkspace workspace;
    CpCircuitGraph graph_a;
    CpCircuitGraph graph_b;
    char input[CP_CIRCUIT_MAX_BYTES + 2U];
} TestEnv;

typedef struct {
    const char *path;
    const char *id;
    const char *ref;
    unsigned units;
} ExpectedComponent;

typedef struct {
    const char *name;
    const char *id;
    const char *pins[4];
    unsigned pin_count;
} ExpectedNet;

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
    cp_text_add(&text, "import failed: ");
    cp_text_add(&text, error->reason);
    cp_text_add(&text, " - ");
    cp_text_add(&text, error->message);
    if (text.failed) {
        return fail_text(label, "import failed");
    }
    return fail_text(label, detail);
}

static int fixture_path(char *path, size_t cap, const char *dir,
                        const char *name)
{
    CpText joined;
    cp_text_init(&joined, path, cap);
    cp_text_add(&joined, dir);
    cp_text_char(&joined, '/');
    cp_text_add(&joined, name);
    if (joined.failed) {
        return fail_text(name, "fixture path too long");
    }
    return 0;
}

static int read_step(FILE *file, char *dst, size_t cap, size_t *total,
                     const char *name, bool *done)
{
    if (*total + 1U >= cap) {
        return fail_text(name, "fixture exceeds read buffer");
    }
    size_t got = fread(dst + *total, 1U, cap - 1U - *total, file);
    if (got > 0U) {
        *total += got;
        *done = false;
        return 0;
    }
    *done = true;
    if (ferror(file) != 0) {
        return fail_text(name, "fixture read failed");
    }
    if (feof(file) == 0) {
        return fail_text(name, "fixture read did not finish");
    }
    return 0;
}

static int read_loop(FILE *file, char *dst, size_t cap, size_t *len,
                     const char *name)
{
    size_t total = 0U;
    bool done = false;
    for (size_t step = 0U; step < 16U && !done; ++step) {
        if (read_step(file, dst, cap, &total, name, &done) != 0) {
            return 1;
        }
    }
    dst[total] = '\0';
    *len = total;
    return 0;
}

static int read_fixture(char *dst, size_t cap, size_t *len, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *dir, const char *name)
{
    char path[CP_PATH_CAP];
    if (fixture_path(path, sizeof path, dir, name) != 0) {
        return 1;
    }
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return fail_text(name, "fixture cannot be opened");
    }
    int status = read_loop(file, dst, cap, len, name);
    if (fclose(file) != 0 && status == 0) {
        status = fail_text(name, "fixture close failed");
    }
    return status;
}

static int import_text(TestEnv *env, const char *text, size_t len,
                       CpCircuitGraph *graph, const char *label)
{
    cp_circuit_workspace_init(&env->workspace);
    cp_circuit_graph_init(graph);
    CpError error;
    cp_error_clear(&error);
    if (!cp_circuit_import_json(text, len, &env->workspace, graph, &error)) {
        return fail_import(label, &error);
    }
    if (error.status != CP_STATUS_OK) {
        return fail_text(label, "success left an error status");
    }
    return 0;
}

static int import_fixture(TestEnv *env, const char *dir, const char *name,
                          CpCircuitGraph *graph, const char *label)
{
    size_t len = 0U;
    if (read_fixture(env->input, sizeof env->input, &len, dir, name) != 0) {
        return 1;
    }
    return import_text(env, env->input, len, graph, label);
}

static void build_pin_key(const CpCircuitGraph *graph, size_t pin_index,
                          char *out, size_t cap)
{
    CpText text;
    cp_text_init(&text, out, cap);
    if (pin_index >= graph->pin_count) {
        cp_text_add(&text, "<missing>");
        return;
    }
    const CpCircuitPin *pin = &graph->pins[pin_index];
    if (pin->component_index >= graph->component_count) {
        cp_text_add(&text, "<bad-component>");
        return;
    }
    const CpCircuitComponent *part = &graph->components[pin->component_index];
    cp_text_add(&text, part->instance_path);
    cp_text_char(&text, '|');
    cp_text_add(&text, part->source_component_id);
    cp_text_char(&text, '|');
    cp_text_uint(&text, (unsigned long long)pin->pin_number);
}

static int expect_pin_key(const CpCircuitGraph *graph, size_t pin_index,
                          const char *label, const char *const *expected)
{
    char key[CP_INSTANCE_CAP + CP_CIRCUIT_ID_CAP + 16U];
    build_pin_key(graph, pin_index, key, sizeof key);
    if (strcmp(key, *expected) != 0) {
        char detail[CP_INSTANCE_CAP + CP_CIRCUIT_ID_CAP + 64U];
        CpText text;
        cp_text_init(&text, detail, sizeof detail);
        cp_text_add(&text, "pin order: expected ");
        cp_text_add(&text, *expected);
        cp_text_add(&text, ", got ");
        cp_text_add(&text, key);
        if (text.failed) {
            return fail_text(label, "pin order mismatch");
        }
        return fail_text(label, detail);
    }
    return 0;
}

static int check_components(const CpCircuitGraph *graph, const char *label)
{
    static const ExpectedComponent expected[] = {
        {"/", "c_u1", "U1", 3U},
        {"/LEFT", "c_left_r1", "R1", 1U},
        {"/LEFT", "c_left_r2", "R2", 1U},
        {"/RIGHT", "c_right_r1", "R1", 1U},
        {"/RIGHT", "c_right_r2", "R2", 1U}
    };
    const size_t count = sizeof expected / sizeof expected[0];
    if (graph->component_count != count) {
        return fail_text(label, "component count mismatch");
    }
    for (size_t i = 0U; i < count; ++i) {
        const CpCircuitComponent *part = &graph->components[i];
        if (strcmp(part->instance_path, expected[i].path) != 0
            || strcmp(part->source_component_id, expected[i].id) != 0
            || strcmp(part->display_reference, expected[i].ref) != 0
            || part->unit_count != expected[i].units) {
            return fail_text(label, "component record mismatch");
        }
    }
    return 0;
}

static int check_pins(const CpCircuitGraph *graph, const char *label)
{
    static const char *const expected[] = {
        "/|c_u1|1", "/|c_u1|2", "/|c_u1|3", "/|c_u1|4",
        "/|c_u1|5", "/|c_u1|6", "/|c_u1|7", "/|c_u1|8",
        "/LEFT|c_left_r1|1", "/LEFT|c_left_r1|2",
        "/LEFT|c_left_r2|1", "/LEFT|c_left_r2|2",
        "/RIGHT|c_right_r1|1", "/RIGHT|c_right_r1|2",
        "/RIGHT|c_right_r2|1", "/RIGHT|c_right_r2|2"
    };
    static const unsigned expected_units[] = {
        1U, 1U, 1U, 3U, 2U, 2U, 2U, 3U,
        1U, 1U, 1U, 1U, 1U, 1U, 1U, 1U
    };
    const size_t count = sizeof expected / sizeof expected[0];
    if (graph->pin_count != count) {
        return fail_text(label, "pin count mismatch");
    }
    for (size_t i = 0U; i < count; ++i) {
        if (expect_pin_key(graph, i, label, &expected[i]) != 0) {
            return 1;
        }
        if (graph->pins[i].unit != expected_units[i]) {
            return fail_text(label, "pin unit mapping mismatch");
        }
    }
    return 0;
}

static int check_net_pins(const CpCircuitGraph *graph, size_t net_index,
                          const ExpectedNet *expected, const char *label)
{
    const CpCircuitNet *net = &graph->nets[net_index];
    if (strcmp(net->name, expected->name) != 0
        || strcmp(net->source_net_id, expected->id) != 0
        || net->pin_count != expected->pin_count) {
        return fail_text(label, "net record mismatch");
    }
    for (size_t pos = 0U; pos < net->pin_count; ++pos) {
        int pin_index = cp_circuit_net_pin(graph, net_index, pos);
        if (pin_index < 0
            || graph->pins[(size_t)pin_index].net_index != (int)net_index) {
            return fail_text(label, "net pin link mismatch");
        }
        if (expect_pin_key(graph, (size_t)pin_index,
                           label, &expected->pins[pos]) != 0) {
            return 1;
        }
    }
    return 0;
}

static int check_nets(const CpCircuitGraph *graph, const char *label)
{
    static const ExpectedNet expected[] = {
        {"BIAS_A", "n_bias_a",
         {"/|c_u1|3", "/LEFT|c_left_r1|2", "/LEFT|c_left_r2|1"}, 3U},
        {"BIAS_B", "n_bias_b",
         {"/|c_u1|5", "/RIGHT|c_right_r1|2", "/RIGHT|c_right_r2|1"}, 3U},
        {"GND", "n_gnd",
         {"/|c_u1|4", "/LEFT|c_left_r2|2", "/RIGHT|c_right_r2|2"}, 3U},
        {"OUT_A", "n_out_a", {"/|c_u1|1", "/|c_u1|2"}, 2U},
        {"OUT_B", "n_out_b", {"/|c_u1|6", "/|c_u1|7"}, 2U},
        {"V5", "n_v5",
         {"/|c_u1|8", "/LEFT|c_left_r1|1", "/RIGHT|c_right_r1|1"}, 3U}
    };
    const size_t count = sizeof expected / sizeof expected[0];
    if (graph->net_count != count || graph->net_pin_count != 16U) {
        return fail_text(label, "net counts mismatch");
    }
    for (size_t i = 0U; i < count; ++i) {
        if (check_net_pins(graph, i, &expected[i], label) != 0) {
            return 1;
        }
    }
    return 0;
}

static int graphs_equal(const CpCircuitGraph *left, const CpCircuitGraph *right)
{
    if (left->component_count != right->component_count
        || left->pin_count != right->pin_count
        || left->net_count != right->net_count
        || left->net_pin_count != right->net_pin_count) {
        return 0;
    }
    for (size_t i = 0U; i < left->component_count; ++i) {
        const CpCircuitComponent *a = &left->components[i];
        const CpCircuitComponent *b = &right->components[i];
        if (strcmp(a->source_component_id, b->source_component_id) != 0
            || strcmp(a->instance_path, b->instance_path) != 0
            || strcmp(a->display_reference, b->display_reference) != 0
            || a->unit_count != b->unit_count) {
            return 0;
        }
    }
    for (size_t i = 0U; i < left->pin_count; ++i) {
        const CpCircuitPin *a = &left->pins[i];
        const CpCircuitPin *b = &right->pins[i];
        if (strcmp(a->source_port_id, b->source_port_id) != 0
            || a->pin_number != b->pin_number || a->unit != b->unit
            || a->component_index != b->component_index
            || a->net_index != b->net_index) {
            return 0;
        }
    }
    for (size_t i = 0U; i < left->net_count; ++i) {
        const CpCircuitNet *a = &left->nets[i];
        const CpCircuitNet *b = &right->nets[i];
        if (strcmp(a->source_net_id, b->source_net_id) != 0
            || strcmp(a->name, b->name) != 0
            || a->pin_start != b->pin_start || a->pin_count != b->pin_count) {
            return 0;
        }
    }
    for (size_t i = 0U; i < left->net_pin_count; ++i) {
        if (left->net_pins[i] != right->net_pins[i]) {
            return 0;
        }
    }
    return 1;
}

static int check_accessors(TestEnv *env)
{
    const CpCircuitGraph *graph = &env->graph_a;
    int left_r1 = cp_circuit_find_component(graph, "/LEFT", "c_left_r1");
    int right_r1 = cp_circuit_find_component(graph, "/RIGHT", "c_right_r1");
    if (left_r1 < 0 || right_r1 < 0 || left_r1 == right_r1) {
        return fail_text("AC2 accessors", "repeated local reference not distinct");
    }
    if (strcmp(graph->components[(size_t)left_r1].display_reference, "R1") != 0
        || strcmp(graph->components[(size_t)right_r1].display_reference, "R1") != 0) {
        return fail_text("AC2 accessors", "display reference was not preserved");
    }
    int pin = cp_circuit_find_pin(graph, "/RIGHT", "c_right_r2", 1U);
    if (pin < 0 || strcmp(graph->pins[(size_t)pin].source_port_id,
                          "p_right_r2_1") != 0) {
        return fail_text("AC2 accessors", "physical pin lookup failed");
    }
    int port = cp_circuit_find_port(graph, "p_right_r2_1");
    int net = cp_circuit_find_net(graph, "BIAS_B");
    if (port != pin || net < 0
        || graph->pins[(size_t)pin].net_index != net) {
        return fail_text("AC2 accessors", "port or net lookup failed");
    }
    if (cp_circuit_find_component_id(graph, "c_u1") != 0
        || cp_circuit_find_component(graph, "/", "absent") >= 0) {
        return fail_text("AC2 accessors", "component identity lookup failed");
    }
    return 0;
}

static int run_ac1_known_fixture(TestEnv *env, const char *dir)
{
    if (import_fixture(env, dir, "dual-follower.json", &env->graph_a,
                       "AC1 known fixture") != 0) {
        return 1;
    }
    if (check_components(&env->graph_a, "AC1 known fixture") != 0
        || check_pins(&env->graph_a, "AC1 known fixture") != 0
        || check_nets(&env->graph_a, "AC1 known fixture") != 0) {
        return 1;
    }
    if (check_accessors(env) != 0) {
        return 1;
    }
    if (import_fixture(env, dir, "dual-follower-reordered.json",
                       &env->graph_b, "AC1 reordered fixture") != 0) {
        return 1;
    }
    if (!graphs_equal(&env->graph_a, &env->graph_b)) {
        return fail_text("AC1 reordered fixture",
                         "normalized graphs differ for reordered records");
    }
    return 0;
}


typedef struct {
    const char *label;
    const char *reason;
    const char *text;
    size_t len;
} RejectCase;

static int graph_is_empty(const CpCircuitGraph *graph)
{
    return (graph->component_count == 0U && graph->pin_count == 0U
            && graph->net_count == 0U && graph->net_pin_count == 0U) ? 1 : 0;
}

static int expect_reject(TestEnv *env, const RejectCase *item)
{
    size_t len = item->len != 0U ? item->len : strlen(item->text);
    cp_circuit_workspace_init(&env->workspace);
    cp_circuit_graph_init(&env->graph_a);
    CpError error;
    cp_error_clear(&error);
    bool ok = cp_circuit_import_json(item->text, len, &env->workspace,
                                     &env->graph_a, &error);
    if (ok) {
        return fail_text(item->label, "unexpected import success");
    }
    if (error.status != CP_STATUS_INPUT
        || strcmp(error.category, "invalid_input") != 0) {
        return fail_text(item->label, "unexpected error category");
    }
    if (strcmp(error.reason, item->reason) != 0) {
        char detail[128];
        CpText text;
        cp_text_init(&text, detail, sizeof detail);
        cp_text_add(&text, "expected ");
        cp_text_add(&text, item->reason);
        cp_text_add(&text, ", got ");
        cp_text_add(&text, error.reason);
        if (text.failed) {
            return fail_text(item->label, "error reason mismatch");
        }
        return fail_text(item->label, detail);
    }
    if (error.message[0] == '\0' || error.recovery[0] == '\0') {
        return fail_text(item->label, "error lacks message or recovery");
    }
    if (graph_is_empty(&env->graph_a) == 0) {
        return fail_text(item->label, "rejected input left a partial graph");
    }
    return 0;
}

static int reject_sequence(TestEnv *env, const RejectCase *cases, size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        if (expect_reject(env, &cases[i]) != 0) {
            return 1;
        }
    }
    return 0;
}

static const char *pin_net_name(const CpCircuitGraph *graph, size_t pin_index)
{
    int ni = graph->pins[pin_index].net_index;
    if (ni < 0 || (size_t)ni >= graph->net_count) {
        return "<open>";
    }
    return graph->nets[(size_t)ni].name;
}

static int check_net_pin_name(const CpCircuitGraph *graph, const char *label, // NOLINT(bugprone-easily-swappable-parameters)
                              const char *path, const char *id,
                              unsigned pin_number, const char *expected)
{
    int pi = cp_circuit_find_pin(graph, path, id, pin_number);
    if (pi < 0 || strcmp(pin_net_name(graph, (size_t)pi), expected) != 0) {
        return fail_text(label, "unexpected pin-to-net assignment");
    }
    return 0;
}

static int check_ac2_pin_pair(const CpCircuitGraph *left,
                              const CpCircuitGraph *right, size_t index,
                              unsigned *changed)
{
    char key_a[CP_INSTANCE_CAP + CP_CIRCUIT_ID_CAP + 16U];
    char key_b[CP_INSTANCE_CAP + CP_CIRCUIT_ID_CAP + 16U];
    build_pin_key(left, index, key_a, sizeof key_a);
    build_pin_key(right, index, key_b, sizeof key_b);
    if (strcmp(key_a, key_b) != 0) {
        return fail_text("AC2 difference", "pin identities changed");
    }
    const char *net_a = pin_net_name(left, index);
    const char *net_b = pin_net_name(right, index);
    if (strcmp(net_a, net_b) == 0) {
        return 0;
    }
    (*changed)++;
    if (strcmp(key_a, "/RIGHT|c_right_r2|1") != 0
        || strcmp(net_a, "BIAS_B") != 0 || strcmp(net_b, "BIAS_A") != 0) {
        return fail_text("AC2 difference", "unexpected changed pin");
    }
    return 0;
}

static int run_ac2_repeated_instances(TestEnv *env, const char *dir)
{
    if (import_fixture(env, dir, "dual-follower.json", &env->graph_a,
                       "AC2 base fixture") != 0
        || import_fixture(env, dir, "dual-follower-right-r2-pin1.json",
                          &env->graph_b, "AC2 changed fixture") != 0) {
        return 1;
    }
    int left_r1 = cp_circuit_find_component(&env->graph_a, "/LEFT", "c_left_r1");
    int right_r1 = cp_circuit_find_component(&env->graph_a, "/RIGHT", "c_right_r1");
    int left_r2 = cp_circuit_find_component(&env->graph_a, "/LEFT", "c_left_r2");
    int right_r2 = cp_circuit_find_component(&env->graph_a, "/RIGHT", "c_right_r2");
    if (left_r1 < 0 || right_r1 < 0 || left_r2 < 0 || right_r2 < 0
        || left_r1 == right_r1 || left_r2 == right_r2) {
        return fail_text("AC2 identity", "repeated local references not distinct");
    }
    if (strcmp(env->graph_a.components[(size_t)left_r1].display_reference, "R1") != 0
        || strcmp(env->graph_a.components[(size_t)right_r1].display_reference, "R1") != 0) {
        return fail_text("AC2 identity", "display references differ");
    }
    if (env->graph_a.pin_count != env->graph_b.pin_count) {
        return fail_text("AC2 difference", "pin counts differ after pin change");
    }
    unsigned changed = 0U;
    for (size_t i = 0U; i < env->graph_a.pin_count; ++i) {
        if (check_ac2_pin_pair(&env->graph_a, &env->graph_b, i,
                               &changed) != 0) {
            return 1;
        }
    }
    if (changed != 1U) {
        return fail_text("AC2 difference", "expected exactly one intended difference");
    }
    if (check_net_pin_name(&env->graph_b, "AC2 difference", "/LEFT",
                           "c_left_r2", 1U, "BIAS_A") != 0) {
        return 1;
    }
    return 0;
}

static int run_ac3_multi_unit(TestEnv *env, const char *dir)
{
    static const unsigned expected_units[] = {1U, 1U, 1U, 3U, 2U, 2U, 2U, 3U};
    if (import_fixture(env, dir, "dual-follower.json", &env->graph_a,
                       "AC3 multi-unit fixture") != 0) {
        return 1;
    }
    if (env->graph_a.component_count != 5U) {
        return fail_text("AC3 multi-unit", "multi-unit device split into parts");
    }
    int ci = cp_circuit_find_component_id(&env->graph_a, "c_u1");
    if (ci < 0 || env->graph_a.components[(size_t)ci].unit_count != 3U) {
        return fail_text("AC3 multi-unit", "one physical part with unit_count 3 expected");
    }
    for (unsigned pin = 1U; pin <= 8U; ++pin) {
        int pi = cp_circuit_find_pin(&env->graph_a, "/", "c_u1", pin);
        if (pi < 0 || env->graph_a.pins[(size_t)pi].component_index != (unsigned)ci
            || env->graph_a.pins[(size_t)pi].unit != expected_units[pin - 1U]) {
            return fail_text("AC3 multi-unit", "graphical unit assignment mismatch");
        }
    }
    return 0;
}

static int run_open_pin_control(TestEnv *env)
{
    static const char text[] =
        "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p2\",\"source_component_id\":\"c1\",\"pin_number\":2},"
        "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"},"
        "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]}]";
    cp_circuit_workspace_init(&env->workspace);
    cp_circuit_graph_init(&env->graph_a);
    CpError error;
    cp_error_clear(&error);
    if (!cp_circuit_import_json(text, strlen(text), &env->workspace,
                                &env->graph_a, &error)) {
        return fail_import("open pin control", &error);
    }
    if (env->graph_a.component_count != 1U || env->graph_a.pin_count != 2U
        || env->graph_a.net_count != 1U || env->graph_a.net_pin_count != 1U) {
        return fail_text("open pin control", "unexpected graph counts");
    }
    int p1 = cp_circuit_find_port(&env->graph_a, "p1");
    int p2 = cp_circuit_find_port(&env->graph_a, "p2");
    if (p1 < 0 || p2 < 0 || env->graph_a.pins[(size_t)p1].net_index != 0
        || env->graph_a.pins[(size_t)p2].net_index != -1
        || cp_circuit_net_pin(&env->graph_a, 0U, 0U) != p1) {
        return fail_text("open pin control", "open pin was treated as connected");
    }
    return 0;
}

static const RejectCase reject_core_cases[] = {
    {"malformed json", "invalid_json", "[{\"type\":", 0U},
    {"trailing comma", "invalid_json",
     "[{\"type\":\"source_board\"},]", 0U},
    {"trailing text", "invalid_json",
     "[{\"type\":\"source_board\"}]x", 0U},
    {"leading zero number", "invalid_json",
     "[{\"type\":\"source_board\",\"x\":01}]", 0U},
    {"empty document", "missing_component", "[]", 0U},
    {"root object", "invalid_root", "{}", 0U},
    {"root scalar", "invalid_root", "null", 0U},
    {"record scalar", "malformed_record", "[1]", 0U},
    {"record scalar after comma", "malformed_record",
     "[{\"type\":\"source_board\"},1]", 0U},
    {"record malformed scalar after comma", "malformed_record",
     "[{\"type\":\"source_board\"},tru]", 0U},
    {"record array after comma", "malformed_record",
     "[{\"type\":\"source_board\"},[]]", 0U},
    {"record missing type", "malformed_record",
     "[{\"source_component_id\":\"c1\"}]", 0U},
    {"duplicate known field", "malformed_field",
     "[{\"type\":\"source_net\",\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"}]", 0U},
    {"component missing name", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\"}]", 0U},
    {"pin number string", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":\"1\"}]", 0U},
    {"pin number fraction", "malformed_number",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1.5}]", 0U},
    {"pin number zero", "malformed_number",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":0}]", 0U},
    {"pin number negative", "malformed_number",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":-1}]", 0U},
    {"pin number exponent", "malformed_number",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1e2}]", 0U},
    {"pin number too large", "malformed_number",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":10000}]", 0U},
    {"duplicate component id", "duplicate_identity",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R2\"}]", 0U},
    {"duplicate port id", "duplicate_identity",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":2}]", 0U},
    {"duplicate net id", "duplicate_identity",
     "[{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"},"
     "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V2\"}]", 0U},
    {"duplicate net name", "duplicate_identity",
     "[{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"},"
     "{\"type\":\"source_net\",\"source_net_id\":\"n2\",\"name\":\"V1\"}]", 0U},
    {"duplicate trace id", "duplicate_identity",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"},"
     "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]},"
     "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]}]", 0U},
    {"duplicate group id", "duplicate_identity",
     "[{\"type\":\"source_group\",\"source_group_id\":\"g1\",\"name\":\"A\"},"
     "{\"type\":\"source_group\",\"source_group_id\":\"g1\",\"name\":\"B\"}]", 0U},
    {"identifier slash", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c/1\",\"name\":\"R1\"}]", 0U},
    {"scope identifier escaped slash", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c\\/1\",\"name\":\"R1\"}]", 0U},
    {"multiple root groups", "ambiguous_group",
     "[{\"type\":\"source_group\",\"source_group_id\":\"g1\",\"name\":\"A\"},"
     "{\"type\":\"source_group\",\"source_group_id\":\"g2\",\"name\":\"B\"}]", 0U},
    {"missing parent group", "missing_group",
     "[{\"type\":\"source_group\",\"source_group_id\":\"g1\",\"name\":\"A\",\"parent_source_group_id\":\"g0\"}]", 0U},
    {"group cycle", "invalid_hierarchy",
     "[{\"type\":\"source_group\",\"source_group_id\":\"g1\",\"name\":\"A\",\"parent_source_group_id\":\"g2\"},"
     "{\"type\":\"source_group\",\"source_group_id\":\"g2\",\"name\":\"B\",\"parent_source_group_id\":\"g1\"}]", 0U},
    {"group path collision", "ambiguous_group",
     "[{\"type\":\"source_group\",\"source_group_id\":\"g0\",\"name\":\"root\"},"
     "{\"type\":\"source_group\",\"source_group_id\":\"g1\",\"name\":\"L\",\"parent_source_group_id\":\"g0\"},"
     "{\"type\":\"source_group\",\"source_group_id\":\"g2\",\"name\":\"L\",\"parent_source_group_id\":\"g0\"}]", 0U},
    {"component missing group", "missing_group",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\",\"source_group_id\":\"g9\"}]", 0U},
    {"trace missing port", "missing_port",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"},"
     "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p9\"],\"connected_source_net_ids\":[\"n1\"]}]", 0U},
    {"port missing component", "missing_component",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c9\",\"pin_number\":1}]", 0U},
    {"trace missing net", "missing_net",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n9\"]}]", 0U},
    {"duplicate pin number", "ambiguous_port",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p2\",\"source_component_id\":\"c1\",\"pin_number\":1}]", 0U},
    {"port two traces", "ambiguous_port",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"},"
     "{\"type\":\"source_net\",\"source_net_id\":\"n2\",\"name\":\"V2\"},"
     "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]},"
     "{\"type\":\"source_trace\",\"source_trace_id\":\"t2\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n2\"]}]", 0U},
    {"component without ports", "missing_port",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"}]", 0U},
    {"trace two ports", "unsupported_construct",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p2\",\"source_component_id\":\"c1\",\"pin_number\":2},"
     "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"},"
     "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\",\"p2\"],\"connected_source_net_ids\":[\"n1\"]}]", 0U},
    {"trace zero nets", "unsupported_construct",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[]}]", 0U},
    {"net group scoping", "unsupported_construct",
     "[{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\",\"member_source_group_ids\":[\"g1\"]}]", 0U},
    {"unknown source record", "unsupported_construct",
     "[{\"type\":\"source_pin\"}]", 0U},
    {"builder error type", "builder_error",
     "[{\"type\":\"source_trace_not_connected_error\",\"message\":\"unconnected\"}]", 0U},
    {"builder error field", "builder_error",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\",\"error_type\":\"pcb_error\"}]", 0U},
    {"ignored prefix builder error", "builder_error",
     "[{\"type\":\"pcb_trace_error\"}]", 0U},
    {"builder error missing type", "builder_error",
     "[{\"error_type\":\"pcb_error\"}]", 0U},
    {"builder error type null", "builder_error",
     "[{\"type\":null,\"error_type\":\"x\"}]", 0U},
    {"builder error null type key order", "builder_error",
     "[{\"error_type\":\"x\",\"type\":null}]", 0U},
    {"builder error type number", "builder_error",
     "[{\"type\":1,\"error_type\":\"x\"}]", 0U},
    {"builder error type empty", "builder_error",
     "[{\"type\":\"\",\"error_type\":\"x\"}]", 0U},
    {"builder error invalid type token", "builder_error",
     "[{\"type\":\"bad error token\"}]", 0U},
    {"builder error before field error", "builder_error",
     "[{\"unit_count\":\"bad\",\"type\":\"source_error\"}]", 0U},
    {"builder error before duplicate field", "builder_error",
     "[{\"type\":\"source_error\",\"name\":\"a\",\"name\":\"b\"}]", 0U},
    {"builder error ignored prefix null type", "builder_error",
     "[{\"type\":null,\"error_type\":\"pcb_error\"}]", 0U},
    {"missing type without builder error", "malformed_record",
     "[{}]", 0U},
    {"type null without builder error", "malformed_field",
     "[{\"type\":null}]", 0U},
    {"type empty without builder error", "malformed_field",
     "[{\"type\":\"\"}]", 0U},
    {"port missing pin number", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\"}]", 0U},
    {"trace two nets", "unsupported_construct",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"},"
     "{\"type\":\"source_net\",\"source_net_id\":\"n2\",\"name\":\"V2\"},"
     "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\",\"n2\"]}]", 0U},
    {"trace missing net list", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"]}]", 0U},
    {"trace missing port list", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"},"
     "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_net_ids\":[\"n1\"]}]", 0U}
};

static int group_name_case(TestEnv *env, const char *label, // NOLINT(bugprone-easily-swappable-parameters)
                           const char *name_json, bool name_first)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_add(&text, "[{\"type\":\"source_group\",\"source_group_id\":\"g0\",\"name\":\"root\"},");
    if (name_first) {
        cp_text_add(&text, "{\"name\":");
        cp_text_add(&text, name_json);
        cp_text_add(&text, ",\"parent_source_group_id\":\"g0\",\"source_group_id\":\"g1\",\"type\":\"source_group\"},");
    } else {
        cp_text_add(&text, "{\"type\":\"source_group\",\"source_group_id\":\"g1\",\"name\":");
        cp_text_add(&text, name_json);
        cp_text_add(&text, ",\"parent_source_group_id\":\"g0\"},");
    }
    cp_text_add(&text, "{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\",\"source_group_id\":\"g1\"},");
    cp_text_add(&text, "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]");
    if (text.failed) {
        return fail_text(label, "generated input too large");
    }
    RejectCase item = {label, "malformed_field", env->input, text.len};
    return expect_reject(env, &item);
}

static int expect_success_text(TestEnv *env, const char *text, size_t len,
                               const char *label);

static int boundary_escaped_group_dot_control(TestEnv *env)
{
    static const char text[] =
        "[{\"type\":\"source_group\",\"source_group_id\":\"gr\",\"name\":\"root\"},"
        "{\"type\":\"source_group\",\"source_group_id\":\"g0\",\"name\":\"A\\u002eB\",\"parent_source_group_id\":\"gr\"},"
        "{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\",\"source_group_id\":\"g0\"},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]";
    if (expect_success_text(env, text, strlen(text),
                            "escaped dot group control") != 0) {
        return 1;
    }
    if (env->graph_a.component_count != 1U || env->graph_a.pin_count != 1U
        || cp_circuit_find_component(&env->graph_a, "/A.B", "c1") < 0) {
        return fail_text("escaped dot group control", "unexpected graph");
    }
    return 0;
}

static int run_group_name_cases(TestEnv *env)
{
    if (group_name_case(env, "group name slash", "\"A/B\"", false) != 0
        || group_name_case(env, "group name slash key order", "\"A/B\"",
                           true) != 0
        || group_name_case(env, "group name escaped slash", "\"A\\/B\"",
                           false) != 0
        || group_name_case(env, "group name unicode slash",
                           "\"A\\u002fB\"", false) != 0
        || group_name_case(env, "group name dot", "\".\"", false) != 0
        || group_name_case(env, "group name dotdot", "\"..\"", false) != 0
        || group_name_case(env, "group name escaped dot",
                           "\"\\u002e\"", false) != 0
        || group_name_case(env, "group name escaped dotdot",
                           "\"\\u002e\\u002e\"", false) != 0
        || group_name_case(env, "group name mixed dotdot",
                           "\".\\u002e\"", false) != 0
        || group_name_case(env, "group name reverse dotdot",
                           "\"\\u002e.\"", false) != 0
        || boundary_escaped_group_dot_control(env) != 0) {
        return 1;
    }
    return 0;
}

static int run_reject_core_cases(TestEnv *env)
{
    const size_t count = sizeof reject_core_cases / sizeof reject_core_cases[0];
    return reject_sequence(env, reject_core_cases, count);
}

static const RejectCase reject_mapping_cases[] = {
    {"missing unit mapping", "missing_unit_mapping",
     "[{\"type\":\"source_component\",\"source_component_id\":\"u1\",\"name\":\"U1\",\"unit_count\":2},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"u1\",\"pin_number\":1},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p2\",\"source_component_id\":\"u1\",\"pin_number\":2}]", 0U},
    {"mapping missing pin", "missing_unit_mapping",
     "[{\"type\":\"source_component\",\"source_component_id\":\"u1\",\"name\":\"U1\",\"unit_count\":2},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"u1\",\"pin_number\":1},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p2\",\"source_component_id\":\"u1\",\"pin_number\":2},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p3\",\"source_component_id\":\"u1\",\"pin_number\":3},"
     "{\"type\":\"copperline_unit_mapping\",\"source_component_id\":\"u1\",\"units\":[{\"unit\":1,\"pins\":[1]},{\"unit\":2,\"pins\":[2]}]}]", 0U},
    {"mapping missing unit", "missing_unit_mapping",
     "[{\"type\":\"source_component\",\"source_component_id\":\"u1\",\"name\":\"U1\",\"unit_count\":2},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"u1\",\"pin_number\":1},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p2\",\"source_component_id\":\"u1\",\"pin_number\":2},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p3\",\"source_component_id\":\"u1\",\"pin_number\":3},"
     "{\"type\":\"copperline_unit_mapping\",\"source_component_id\":\"u1\",\"units\":[{\"unit\":1,\"pins\":[1,2,3]}]}]", 0U},
    {"mapping duplicate pin", "ambiguous_unit_mapping",
     "[{\"type\":\"source_component\",\"source_component_id\":\"u1\",\"name\":\"U1\",\"unit_count\":2},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"u1\",\"pin_number\":1},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p2\",\"source_component_id\":\"u1\",\"pin_number\":2},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p3\",\"source_component_id\":\"u1\",\"pin_number\":3},"
     "{\"type\":\"copperline_unit_mapping\",\"source_component_id\":\"u1\",\"units\":[{\"unit\":1,\"pins\":[1,2,3]},{\"unit\":2,\"pins\":[2,3]}]}]", 0U},
    {"mapping unit out of range", "ambiguous_unit_mapping",
     "[{\"type\":\"source_component\",\"source_component_id\":\"u1\",\"name\":\"U1\",\"unit_count\":2},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"u1\",\"pin_number\":1},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p2\",\"source_component_id\":\"u1\",\"pin_number\":2},"
     "{\"type\":\"copperline_unit_mapping\",\"source_component_id\":\"u1\",\"units\":[{\"unit\":1,\"pins\":[1]},{\"unit\":3,\"pins\":[2]}]}]", 0U},
    {"mapping unknown pin", "ambiguous_unit_mapping",
     "[{\"type\":\"source_component\",\"source_component_id\":\"u1\",\"name\":\"U1\",\"unit_count\":2},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"u1\",\"pin_number\":1},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p2\",\"source_component_id\":\"u1\",\"pin_number\":2},"
     "{\"type\":\"copperline_unit_mapping\",\"source_component_id\":\"u1\",\"units\":[{\"unit\":1,\"pins\":[1]},{\"unit\":2,\"pins\":[2,9]}]}]", 0U},
    {"mapping duplicate unit", "ambiguous_unit_mapping",
     "[{\"type\":\"source_component\",\"source_component_id\":\"u1\",\"name\":\"U1\",\"unit_count\":2},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"u1\",\"pin_number\":1},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p2\",\"source_component_id\":\"u1\",\"pin_number\":2},"
     "{\"type\":\"copperline_unit_mapping\",\"source_component_id\":\"u1\",\"units\":[{\"unit\":1,\"pins\":[1]},{\"unit\":1,\"pins\":[2]}]}]", 0U},
    {"mapping unknown component", "missing_component",
     "[{\"type\":\"source_component\",\"source_component_id\":\"u1\",\"name\":\"U1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"u1\",\"pin_number\":1},"
     "{\"type\":\"copperline_unit_mapping\",\"source_component_id\":\"u9\",\"units\":[{\"unit\":1,\"pins\":[1]}]}]", 0U},
    {"mapping single unit with unit 2", "ambiguous_unit_mapping",
     "[{\"type\":\"source_component\",\"source_component_id\":\"u1\",\"name\":\"U1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"u1\",\"pin_number\":1},"
     "{\"type\":\"copperline_unit_mapping\",\"source_component_id\":\"u1\",\"units\":[{\"unit\":2,\"pins\":[1]}]}]", 0U},
    {"mapping empty units", "missing_unit_mapping",
     "[{\"type\":\"source_component\",\"source_component_id\":\"u1\",\"name\":\"U1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"u1\",\"pin_number\":1},"
     "{\"type\":\"copperline_unit_mapping\",\"source_component_id\":\"u1\",\"units\":[]}]", 0U},
    {"mapping empty units multi-unit", "missing_unit_mapping",
     "[{\"type\":\"source_component\",\"source_component_id\":\"u1\",\"name\":\"U1\",\"unit_count\":2},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"u1\",\"pin_number\":1},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p2\",\"source_component_id\":\"u1\",\"pin_number\":2},"
     "{\"type\":\"copperline_unit_mapping\",\"source_component_id\":\"u1\",\"units\":[]}]", 0U},
    {"mapping empty units key order", "missing_unit_mapping",
     "[{\"units\":[],\"source_component_id\":\"u1\",\"type\":\"copperline_unit_mapping\"},"
     "{\"type\":\"source_component\",\"source_component_id\":\"u1\",\"name\":\"U1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"u1\",\"pin_number\":1}]", 0U},
    {"mapping duplicate record", "duplicate_identity",
     "[{\"type\":\"source_component\",\"source_component_id\":\"u1\",\"name\":\"U1\"},"
     "{\"type\":\"copperline_unit_mapping\",\"source_component_id\":\"u1\",\"units\":[{\"unit\":1,\"pins\":[1]}]},"
     "{\"type\":\"copperline_unit_mapping\",\"source_component_id\":\"u1\",\"units\":[{\"unit\":1,\"pins\":[1]}]}]", 0U},
    {"mapping unit field missing", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"u1\",\"name\":\"U1\",\"unit_count\":2},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"u1\",\"pin_number\":1},"
     "{\"type\":\"copperline_unit_mapping\",\"source_component_id\":\"u1\",\"units\":[{\"pins\":[1]}]}]", 0U},
    {"mapping pins empty", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"u1\",\"name\":\"U1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"u1\",\"pin_number\":1},"
     "{\"type\":\"copperline_unit_mapping\",\"source_component_id\":\"u1\",\"units\":[{\"unit\":1,\"pins\":[]}]}]", 0U},
    {"mapping unit zero", "malformed_number",
     "[{\"type\":\"source_component\",\"source_component_id\":\"u1\",\"name\":\"U1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"u1\",\"pin_number\":1},"
     "{\"type\":\"copperline_unit_mapping\",\"source_component_id\":\"u1\",\"units\":[{\"unit\":0,\"pins\":[1]}]}]", 0U}
};

static int run_reject_mapping_cases(TestEnv *env)
{
    const size_t count = sizeof reject_mapping_cases
        / sizeof reject_mapping_cases[0];
    return reject_sequence(env, reject_mapping_cases, count);
}

static int build_repeated_records(TestEnv *env, const char *record,
                                  size_t count, size_t *len)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_char(&text, '[');
    for (size_t i = 0U; i < count; ++i) {
        if (i > 0U) {
            cp_text_char(&text, ',');
        }
        cp_text_add(&text, record);
    }
    cp_text_char(&text, ']');
    if (text.failed) {
        return fail_text("limit generator", "generated input too large");
    }
    *len = text.len;
    return 0;
}

static void append_repeat(CpText *text, char value, unsigned count) // NOLINT(bugprone-easily-swappable-parameters)
{
    for (unsigned i = 0U; i < count; ++i) {
        cp_text_char(text, value);
    }
}

static int expect_limit_case(TestEnv *env, const char *label,
                             const char *text, size_t len)
{
    RejectCase item = {label, "limit_exceeded", text, len};
    return expect_reject(env, &item);
}

static int limit_bytes_case(TestEnv *env)
{
    for (size_t i = 0U; i <= (size_t)CP_CIRCUIT_MAX_BYTES; ++i) {
        env->input[i] = ' ';
    }
    env->input[CP_CIRCUIT_MAX_BYTES + 1U] = '\0';
    return expect_limit_case(env, "input bytes limit", env->input,
                             (size_t)CP_CIRCUIT_MAX_BYTES + 1U);
}

static int limit_record_count_case(TestEnv *env)
{
    size_t len = 0U;
    if (build_repeated_records(env, "{\"type\":\"source_board\"}",
                               (size_t)CP_CIRCUIT_MAX_RECORDS + 1U,
                               &len) != 0) {
        return 1;
    }
    return expect_limit_case(env, "record count limit", env->input, len);
}

static int limit_component_count_case(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_char(&text, '[');
    for (unsigned i = 0U; i <= (unsigned)CP_CIRCUIT_MAX_COMPONENTS; ++i) {
        if (i > 0U) {
            cp_text_char(&text, ',');
        }
        cp_text_add(&text, "{\"type\":\"source_component\",\"source_component_id\":\"c");
        cp_text_uint(&text, (unsigned long long)i);
        cp_text_add(&text, "\",\"name\":\"R1\"}");
    }
    cp_text_char(&text, ']');
    if (text.failed) {
        return fail_text("component limit", "generated input too large");
    }
    return expect_limit_case(env, "component count limit", env->input, text.len);
}

static int limit_port_count_case(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_add(&text, "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"}");
    for (unsigned i = 0U; i <= (unsigned)CP_CIRCUIT_MAX_PINS; ++i) {
        cp_text_add(&text, ",{\"type\":\"source_port\",\"source_port_id\":\"p");
        cp_text_uint(&text, (unsigned long long)i);
        cp_text_add(&text, "\",\"source_component_id\":\"c1\",\"pin_number\":1}");
    }
    cp_text_char(&text, ']');
    if (text.failed) {
        return fail_text("port limit", "generated input too large");
    }
    return expect_limit_case(env, "port count limit", env->input, text.len);
}

static int limit_trace_count_case(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_add(&text, "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
        "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"}");
    for (unsigned i = 0U; i <= (unsigned)CP_CIRCUIT_MAX_TRACES; ++i) {
        cp_text_add(&text, ",{\"type\":\"source_trace\",\"source_trace_id\":\"t");
        cp_text_uint(&text, (unsigned long long)i);
        cp_text_add(&text, "\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]}");
    }
    cp_text_char(&text, ']');
    if (text.failed) {
        return fail_text("trace limit", "generated input too large");
    }
    return expect_limit_case(env, "trace count limit", env->input, text.len);
}

static int limit_json_depth_case(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_add(&text, "[{\"type\":\"source_board\",\"x\":");
    for (unsigned i = 0U; i < 32U; ++i) {
        cp_text_char(&text, '[');
    }
    for (unsigned i = 0U; i < 32U; ++i) {
        cp_text_char(&text, ']');
    }
    cp_text_add(&text, "}]");
    if (text.failed) {
        return fail_text("depth limit", "generated input too large");
    }
    return expect_limit_case(env, "json depth limit", env->input, text.len);
}

static int limit_hierarchy_case(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_char(&text, '[');
    for (unsigned i = 0U; i <= 33U; ++i) {
        if (i > 0U) {
            cp_text_char(&text, ',');
        }
        cp_text_add(&text, "{\"type\":\"source_group\",\"source_group_id\":\"g");
        cp_text_uint(&text, (unsigned long long)i);
        cp_text_add(&text, "\",\"name\":\"G");
        cp_text_uint(&text, (unsigned long long)i);
        cp_text_add(&text, "\"");
        if (i > 0U) {
            cp_text_add(&text, ",\"parent_source_group_id\":\"g");
            cp_text_uint(&text, (unsigned long long)(i - 1U));
            cp_text_add(&text, "\"");
        }
        cp_text_char(&text, '}');
    }
    cp_text_char(&text, ']');
    if (text.failed) {
        return fail_text("hierarchy limit", "generated input too large");
    }
    return expect_limit_case(env, "hierarchy depth limit", env->input,
                             text.len);
}

static int limit_field_capacity_case(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_add(&text, "[{\"type\":\"source_component\",\"source_component_id\":\"");
    for (unsigned i = 0U; i < (unsigned)CP_CIRCUIT_ID_CAP; ++i) {
        cp_text_char(&text, 'a');
    }
    cp_text_add(&text, "\",\"name\":\"R1\"}]");
    if (text.failed) {
        return fail_text("field capacity", "generated input too large");
    }
    return expect_limit_case(env, "field capacity limit", env->input,
                             text.len);
}

static int limit_group_count_case(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_char(&text, '[');
    for (unsigned i = 0U; i <= (unsigned)CP_CIRCUIT_MAX_GROUPS; ++i) {
        if (i > 0U) {
            cp_text_char(&text, ',');
        }
        cp_text_add(&text, "{\"type\":\"source_group\",\"source_group_id\":\"g");
        cp_text_uint(&text, (unsigned long long)i);
        cp_text_add(&text, "\",\"name\":\"G");
        cp_text_uint(&text, (unsigned long long)i);
        if (i > 0U) {
            cp_text_add(&text, "\",\"parent_source_group_id\":\"g0\"}");
        } else {
            cp_text_add(&text, "\"}");
        }
    }
    cp_text_char(&text, ']');
    if (text.failed) {
        return fail_text("group limit", "generated input too large");
    }
    return expect_limit_case(env, "group count limit", env->input, text.len);
}

static int limit_net_count_case(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_char(&text, '[');
    for (unsigned i = 0U; i <= (unsigned)CP_CIRCUIT_MAX_NETS; ++i) {
        if (i > 0U) {
            cp_text_char(&text, ',');
        }
        cp_text_add(&text, "{\"type\":\"source_net\",\"source_net_id\":\"n");
        cp_text_uint(&text, (unsigned long long)i);
        cp_text_add(&text, "\",\"name\":\"V");
        cp_text_uint(&text, (unsigned long long)i);
        cp_text_add(&text, "\"}");
    }
    cp_text_char(&text, ']');
    if (text.failed) {
        return fail_text("net limit", "generated input too large");
    }
    return expect_limit_case(env, "net count limit", env->input, text.len);
}

static int limit_name_capacity_case(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_add(&text, "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"");
    append_repeat(&text, 'a', (unsigned)CP_CIRCUIT_NAME_CAP);
    cp_text_add(&text, "\"}]");
    if (text.failed) {
        return fail_text("name capacity", "generated input too large");
    }
    return expect_limit_case(env, "name capacity limit", env->input,
                             text.len);
}

static int type_capacity_unknown_case(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_add(&text, "[{\"type\":\"");
    append_repeat(&text, 'a', (unsigned)CP_CIRCUIT_NAME_CAP);
    cp_text_add(&text, "\"}]");
    if (text.failed) {
        return fail_text("type capacity unknown", "generated input too large");
    }
    RejectCase item = {"type capacity unknown", "unsupported_construct",
                       env->input, text.len};
    return expect_reject(env, &item);
}

static int limit_instance_path_case(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_add(&text, "[{\"type\":\"source_group\",\"source_group_id\":\"g0\",\"name\":\"R\"}");
    static const char fills[] = "abcd";
    for (unsigned i = 0U; i < 4U; ++i) {
        cp_text_add(&text, ",{\"type\":\"source_group\",\"source_group_id\":\"g");
        cp_text_uint(&text, (unsigned long long)i + 1ULL);
        cp_text_add(&text, "\",\"name\":\"");
        append_repeat(&text, fills[i], 127U);
        cp_text_add(&text, "\",\"parent_source_group_id\":\"g");
        cp_text_uint(&text, (unsigned long long)i);
        cp_text_add(&text, "\"}");
    }
    cp_text_add(&text, ",{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\",\"source_group_id\":\"g4\"},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]");
    if (text.failed) {
        return fail_text("instance path limit", "generated input too large");
    }
    return expect_limit_case(env, "instance path limit", env->input,
                             text.len);
}

static int limit_json_token_budget_case(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_add(&text, "[{\"type\":\"source_board\",\"x\":[");
    for (unsigned i = 0U; i < 100000U; ++i) {
        if (i > 0U) {
            cp_text_char(&text, ',');
        }
        cp_text_add(&text, "[]");
    }
    cp_text_add(&text, "]}]");
    if (text.failed) {
        return fail_text("token budget", "generated input too large");
    }
    return expect_limit_case(env, "json token budget", env->input,
                             text.len);
}

static int limit_string_budget_case(TestEnv *env, unsigned length,
                                    const char *reason, const char *label) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_add(&text, "[{\"type\":\"source_board\",\"x\":\"");
    append_repeat(&text, 'a', length);
    cp_text_add(&text, "\"},{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]");
    if (text.failed) {
        return fail_text(label, "generated input too large");
    }
    if (strcmp(reason, "limit_exceeded") == 0) {
        return expect_limit_case(env, label, env->input, text.len);
    }
    if (expect_success_text(env, env->input, text.len, label) != 0) {
        return 1;
    }
    if (env->graph_a.component_count != 1U || env->graph_a.pin_count != 1U) {
        return fail_text(label, "unexpected graph");
    }
    return 0;
}

static int run_limit_cases(TestEnv *env)
{
    if (limit_bytes_case(env) != 0 || limit_record_count_case(env) != 0
        || limit_component_count_case(env) != 0
        || limit_port_count_case(env) != 0
        || limit_trace_count_case(env) != 0
        || limit_json_depth_case(env) != 0
        || limit_hierarchy_case(env) != 0
        || limit_field_capacity_case(env) != 0
        || limit_group_count_case(env) != 0
        || limit_net_count_case(env) != 0
        || limit_name_capacity_case(env) != 0
        || type_capacity_unknown_case(env) != 0
        || limit_instance_path_case(env) != 0
        || limit_json_token_budget_case(env) != 0
        || limit_string_budget_case(env, (unsigned)CP_MAX_TOKENS - 1U,
                                    "accepted", "json string budget boundary") != 0
        || limit_string_budget_case(env, (unsigned)CP_MAX_TOKENS,
                                    "limit_exceeded", "json string budget limit") != 0) {
        return 1;
    }
    return 0;
}


static int expect_success_text(TestEnv *env, const char *text, size_t len,
                               const char *label)
{
    cp_circuit_workspace_init(&env->workspace);
    cp_circuit_graph_init(&env->graph_a);
    CpError error;
    cp_error_clear(&error);
    if (!cp_circuit_import_json(text, len, &env->workspace, &env->graph_a,
                                &error)) {
        return fail_import(label, &error);
    }
    if (error.status != CP_STATUS_OK) {
        return fail_text(label, "success left an error status");
    }
    return 0;
}

static int run_name_and_group_control(TestEnv *env)
{
    static const char text[] =
        "[{\"type\":\"source_group\",\"source_group_id\":\"g0\",\"name\":\"root\"},"
        "{\"type\":\"source_group\",\"source_group_id\":\"g1\",\"name\":\"A.B\",\"parent_source_group_id\":\"g0\"},"
        "{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1/A\",\"source_group_id\":\"g1\"},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
        "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"VCC/IO\"}]";
    if (expect_success_text(env, text, strlen(text),
                            "name slash control") != 0) {
        return 1;
    }
    if (env->graph_a.component_count != 1U || env->graph_a.pin_count != 1U
        || env->graph_a.net_count != 1U) {
        return fail_text("name slash control", "unexpected graph counts");
    }
    if (cp_circuit_find_component(&env->graph_a, "/A.B", "c1") < 0
        || strcmp(env->graph_a.components[0].display_reference, "R1/A") != 0
        || cp_circuit_find_net(&env->graph_a, "VCC/IO") < 0) {
        return fail_text("name slash control",
                         "names with slash were not preserved");
    }
    return 0;
}

typedef struct {
    const char *label;
    const char *type_name;
    const char *reason;
    bool units_first;
    unsigned unit_count;
    unsigned pin_count;
} RecordScopeCase;

static void append_test_token(CpText *text, unsigned token_len, bool invalid)
{
    if (invalid) {
        cp_text_add(text, "\"bad token\"");
        return;
    }
    cp_text_char(text, '"');
    for (unsigned i = 0U; i < token_len; ++i) {
        cp_text_char(text, 'a');
    }
    cp_text_char(text, '"');
}

static void append_trace_base(CpText *text)
{
    cp_text_add(text, "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},");
    cp_text_add(text, "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},");
    cp_text_add(text, "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"},");
    cp_text_add(text, "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",");
}

static int member_array_case(TestEnv *env, const char *label, // NOLINT(bugprone-easily-swappable-parameters)
                             const char *reason, unsigned len,
                             bool invalid)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_add(&text, "[{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\",\"member_source_group_ids\":[");
    append_test_token(&text, len, invalid);
    cp_text_add(&text, "]}]");
    if (text.failed) {
        return fail_text(label, "generated input too large");
    }
    RejectCase item = {label, reason, env->input, text.len};
    return expect_reject(env, &item);
}

static int trace_list_token_case(TestEnv *env, const char *label, // NOLINT(bugprone-easily-swappable-parameters)
                                 const char *reason, bool target_net,
                                 bool second, unsigned len, bool invalid)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    append_trace_base(&text);
    cp_text_add(&text, "\"connected_source_port_ids\":");
    if (target_net || second) {
        cp_text_add(&text, second && !target_net ? "[\"p1\"," : "[\"p1\"]");
        if (second && !target_net) {
            append_test_token(&text, len, invalid);
            cp_text_char(&text, ']');
        }
    } else {
        cp_text_char(&text, '[');
        append_test_token(&text, len, invalid);
        cp_text_char(&text, ']');
    }
    cp_text_add(&text, ",\"connected_source_net_ids\":");
    if (target_net) {
        if (second) {
            cp_text_add(&text, "[\"n1\",");
            append_test_token(&text, len, invalid);
            cp_text_char(&text, ']');
        } else {
            cp_text_char(&text, '[');
            append_test_token(&text, len, invalid);
            cp_text_char(&text, ']');
        }
    } else {
        cp_text_add(&text, "[\"n1\"]");
    }
    cp_text_add(&text, "}]");
    if (text.failed) {
        return fail_text(label, "generated input too large");
    }
    RejectCase item = {label, reason, env->input, text.len};
    return expect_reject(env, &item);
}

static int array_identifier_boundary_control(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_add(&text, "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},");
    cp_text_add(&text, "{\"type\":\"source_port\",\"source_port_id\":");
    append_test_token(&text, 63U, false);
    cp_text_add(&text, ",\"source_component_id\":\"c1\",\"pin_number\":1},");
    cp_text_add(&text, "{\"type\":\"source_net\",\"source_net_id\":");
    append_test_token(&text, 63U, false);
    cp_text_add(&text, ",\"name\":\"V1\"},");
    cp_text_add(&text, "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[");
    append_test_token(&text, 63U, false);
    cp_text_add(&text, "],\"connected_source_net_ids\":[");
    append_test_token(&text, 63U, false);
    cp_text_add(&text, "]}]");
    if (text.failed) {
        return fail_text("array identifier boundary", "generated input too large");
    }
    if (expect_success_text(env, env->input, text.len,
                            "array identifier boundary") != 0) {
        return 1;
    }
    if (env->graph_a.component_count != 1U || env->graph_a.pin_count != 1U
        || env->graph_a.net_count != 1U || env->graph_a.net_pin_count != 1U) {
        return fail_text("array identifier boundary", "unexpected graph counts");
    }
    return 0;
}

static int run_array_identifier_cases(TestEnv *env)
{
    if (member_array_case(env, "member token over capacity", "limit_exceeded",
                          64U, false) != 0
        || member_array_case(env, "member token at capacity",
                             "unsupported_construct", 63U, false) != 0
        || member_array_case(env, "member token invalid", "malformed_field",
                             0U, true) != 0
        || trace_list_token_case(env, "trace port first over capacity",
                                 "limit_exceeded", false, false, 64U,
                                 false) != 0
        || trace_list_token_case(env, "trace net first over capacity",
                                 "limit_exceeded", true, false, 64U,
                                 false) != 0
        || trace_list_token_case(env, "trace port second over capacity",
                                 "limit_exceeded", false, true, 64U,
                                 false) != 0
        || trace_list_token_case(env, "trace net second over capacity",
                                 "limit_exceeded", true, true, 64U,
                                 false) != 0
        || trace_list_token_case(env, "trace port second at capacity",
                                 "unsupported_construct", false, true, 63U,
                                 false) != 0
        || trace_list_token_case(env, "trace net second at capacity",
                                 "unsupported_construct", true, true, 63U,
                                 false) != 0
        || trace_list_token_case(env, "trace port second invalid token",
                                 "malformed_field", false, true, 0U,
                                 true) != 0
        || trace_list_token_case(env, "trace net second invalid token",
                                 "malformed_field", true, true, 0U,
                                 true) != 0
        || array_identifier_boundary_control(env) != 0) {
        return 1;
    }
    return 0;
}

static void append_empty_objects(CpText *text, unsigned count)
{
    for (unsigned i = 0U; i < count; ++i) {
        if (i > 0U) {
            cp_text_char(text, ',');
        }
        cp_text_add(text, "{}");
    }
}

static void append_pin_numbers(CpText *text, unsigned count)
{
    for (unsigned i = 1U; i <= count; ++i) {
        if (i > 1U) {
            cp_text_char(text, ',');
        }
        cp_text_uint(text, (unsigned long long)i);
    }
}

static void append_large_record(CpText *text, const RecordScopeCase *item)
{
    cp_text_char(text, '{');
    if (!item->units_first) {
        cp_text_add(text, "\"type\":\"");
        cp_text_add(text, item->type_name);
        cp_text_add(text, "\",");
    }
    cp_text_add(text, "\"units\":[");
    if (item->pin_count == 0U) {
        append_empty_objects(text, item->unit_count);
    } else {
        cp_text_add(text, "{\"unit\":1,\"pins\":[");
        append_pin_numbers(text, item->pin_count);
        cp_text_add(text, "]}");
    }
    cp_text_char(text, ']');
    if (item->units_first) {
        cp_text_add(text, ",\"type\":\"");
        cp_text_add(text, item->type_name);
        cp_text_char(text, '"');
    }
    cp_text_char(text, '}');
}

static int record_scope_case(TestEnv *env, const RecordScopeCase *item)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_char(&text, '[');
    if (item->reason == NULL) {
        cp_text_add(&text, "{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},");
        cp_text_add(&text, "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},");
    }
    append_large_record(&text, item);
    cp_text_char(&text, ']');
    if (text.failed) {
        return fail_text(item->label, "generated input too large");
    }
    if (item->reason != NULL) {
        RejectCase reject = {item->label, item->reason, env->input, text.len};
        return expect_reject(env, &reject);
    }
    if (expect_success_text(env, env->input, text.len, item->label) != 0) {
        return 1;
    }
    if (env->graph_a.component_count != 1U || env->graph_a.pin_count != 1U
        || env->graph_a.net_count != 0U) {
        return fail_text(item->label, "ignored record changed the graph");
    }
    return 0;
}

static const RecordScopeCase record_scope_cases[] = {
    {"ignored pcb units over limit", "pcb_component", NULL, false, 33U, 0U},
    {"ignored pcb units before type", "pcb_component", NULL, true, 33U, 0U},
    {"ignored schematic units over limit", "schematic_symbol", NULL, false, 33U, 0U},
    {"ignored board units before type", "source_board", NULL, true, 33U, 0U},
    {"ignored pcb pins over limit", "pcb_component", NULL, false, 1U, 2049U},
    {"ignored schematic pins before type", "schematic_symbol", NULL, true, 1U, 2049U},
    {"unknown units over limit", "unknown_component", "unsupported_construct", false, 33U, 0U},
    {"unknown units before type", "unknown_component", "unsupported_construct", true, 33U, 0U},
    {"unknown pins over limit", "unknown_component", "unsupported_construct", false, 1U, 2049U},
    {"unknown pins before type", "unknown_component", "unsupported_construct", true, 1U, 2049U},
    {"mapping units before type limit", "copperline_unit_mapping", "limit_exceeded", true, 33U, 0U},
    {"mapping pins over limit", "copperline_unit_mapping", "limit_exceeded", false, 1U, 2049U}
};

static int run_record_scope_cases(TestEnv *env)
{
    const size_t count = sizeof record_scope_cases / sizeof record_scope_cases[0];
    for (size_t i = 0U; i < count; ++i) {
        if (record_scope_case(env, &record_scope_cases[i]) != 0) {
            return 1;
        }
    }
    return 0;
}

static int boundary_pin_and_id(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_add(&text, "[{\"type\":\"source_component\",\"source_component_id\":\"");
    for (unsigned i = 0U; i < (unsigned)(CP_CIRCUIT_ID_CAP - 1U); ++i) {
        cp_text_char(&text, 'a');
    }
    cp_text_add(&text, "\",\"name\":\"R1\"},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"");
    for (unsigned i = 0U; i < (unsigned)(CP_CIRCUIT_ID_CAP - 1U); ++i) {
        cp_text_char(&text, 'a');
    }
    cp_text_add(&text, "\",\"pin_number\":9999},"
        "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"},"
        "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]}]");
    if (text.failed) {
        return fail_text("boundary pin and id", "generated input too large");
    }
    if (expect_success_text(env, env->input, text.len,
                            "boundary pin and id") != 0) {
        return 1;
    }
    if (env->graph_a.component_count != 1U || env->graph_a.pin_count != 1U
        || env->graph_a.pins[0].pin_number != 9999U) {
        return fail_text("boundary pin and id", "boundary values not preserved");
    }
    return 0;
}

static int boundary_record_count(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_char(&text, '[');
    for (unsigned i = 0U; i < 4092U; ++i) {
        if (i > 0U) {
            cp_text_char(&text, ',');
        }
        cp_text_add(&text, "{\"type\":\"source_board\"}");
    }
    cp_text_add(&text, ",{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
        "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"},"
        "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]}]");
    if (text.failed) {
        return fail_text("boundary record count", "generated input too large");
    }
    if (expect_success_text(env, env->input, text.len,
                            "boundary record count") != 0) {
        return 1;
    }
    if (env->graph_a.component_count != 1U || env->graph_a.net_count != 1U) {
        return fail_text("boundary record count", "boundary graph mismatch");
    }
    return 0;
}

static int boundary_json_depth(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_add(&text, "[{\"type\":\"source_board\",\"x\":");
    for (unsigned i = 0U; i < 30U; ++i) {
        cp_text_char(&text, '[');
    }
    for (unsigned i = 0U; i < 30U; ++i) {
        cp_text_char(&text, ']');
    }
    cp_text_add(&text, "},{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]");
    if (text.failed) {
        return fail_text("boundary json depth", "generated input too large");
    }
    if (expect_success_text(env, env->input, text.len,
                            "boundary json depth") != 0) {
        return 1;
    }
    if (env->graph_a.component_count != 1U || env->graph_a.pin_count != 1U) {
        return fail_text("boundary json depth", "boundary graph mismatch");
    }
    return 0;
}

static int run_boundary_controls(TestEnv *env)
{
    if (boundary_pin_and_id(env) != 0 || boundary_record_count(env) != 0
        || boundary_json_depth(env) != 0) {
        return 1;
    }
    return 0;
}

static void append_unit_port(CpText *text, unsigned index)
{
    cp_text_add(text, ",{\"type\":\"source_port\",\"source_port_id\":\"p");
    cp_text_uint(text, (unsigned long long)index);
    cp_text_add(text, "\",\"source_component_id\":\"u1\",\"pin_number\":");
    cp_text_uint(text, (unsigned long long)index);
    cp_text_char(text, '}');
}

static int boundary_mapping_units(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_add(&text, "[{\"type\":\"source_component\",\"source_component_id\":\"u1\",\"name\":\"U1\",\"unit_count\":32}");
    for (unsigned i = 1U; i <= (unsigned)CP_CIRCUIT_MAX_UNITS; ++i) {
        append_unit_port(&text, i);
    }
    cp_text_add(&text, ",{\"type\":\"copperline_unit_mapping\",\"source_component_id\":\"u1\",\"units\":[");
    for (unsigned i = 1U; i <= (unsigned)CP_CIRCUIT_MAX_UNITS; ++i) {
        if (i > 1U) {
            cp_text_char(&text, ',');
        }
        cp_text_add(&text, "{\"unit\":");
        cp_text_uint(&text, (unsigned long long)i);
        cp_text_add(&text, ",\"pins\":[");
        cp_text_uint(&text, (unsigned long long)i);
        cp_text_add(&text, "]}");
    }
    cp_text_add(&text, "]}]");
    if (text.failed) {
        return fail_text("mapping units boundary", "generated input too large");
    }
    if (expect_success_text(env, env->input, text.len,
                            "mapping units boundary") != 0) {
        return 1;
    }
    if (env->graph_a.component_count != 1U || env->graph_a.pin_count != 32U
        || env->graph_a.components[0].unit_count != 32U) {
        return fail_text("mapping units boundary", "unexpected graph counts");
    }
    for (unsigned i = 0U; i < 32U; ++i) {
        if (env->graph_a.pins[i].unit != i + 1U
            || env->graph_a.pins[i].pin_number != i + 1U) {
            return fail_text("mapping units boundary",
                             "unit assignment mismatch");
        }
    }
    return 0;
}

static int boundary_mapping_pins(TestEnv *env)
{
    const unsigned pin_count = (unsigned)CP_CIRCUIT_MAX_PINS;
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_add(&text, "[{\"type\":\"source_component\",\"source_component_id\":\"u1\",\"name\":\"U1\"}");
    for (unsigned i = 1U; i <= pin_count; ++i) {
        append_unit_port(&text, i);
    }
    cp_text_add(&text, ",{\"type\":\"copperline_unit_mapping\",\"source_component_id\":\"u1\",\"units\":[{\"unit\":1,\"pins\":[");
    for (unsigned i = 1U; i <= pin_count; ++i) {
        if (i > 1U) {
            cp_text_char(&text, ',');
        }
        cp_text_uint(&text, (unsigned long long)i);
    }
    cp_text_add(&text, "]}]}]");
    if (text.failed) {
        return fail_text("mapping pins boundary", "generated input too large");
    }
    if (expect_success_text(env, env->input, text.len,
                            "mapping pins boundary") != 0) {
        return 1;
    }
    if (env->graph_a.component_count != 1U
        || env->graph_a.pin_count != (size_t)pin_count
        || env->graph_a.pins[0].unit != 1U
        || env->graph_a.pins[pin_count - 1U].pin_number != pin_count) {
        return fail_text("mapping pins boundary", "unexpected graph counts");
    }
    return 0;
}

static int boundary_group_count(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_char(&text, '[');
    for (unsigned i = 0U; i < (unsigned)CP_CIRCUIT_MAX_GROUPS; ++i) {
        if (i > 0U) {
            cp_text_char(&text, ',');
        }
        cp_text_add(&text, "{\"type\":\"source_group\",\"source_group_id\":\"g");
        cp_text_uint(&text, (unsigned long long)i);
        cp_text_add(&text, "\",\"name\":\"G");
        cp_text_uint(&text, (unsigned long long)i);
        if (i > 0U) {
            cp_text_add(&text, "\",\"parent_source_group_id\":\"g0\"}");
        } else {
            cp_text_add(&text, "\"}");
        }
    }
    cp_text_add(&text, ",{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\",\"source_group_id\":\"g127\"},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]");
    if (text.failed) {
        return fail_text("group count boundary", "generated input too large");
    }
    if (expect_success_text(env, env->input, text.len,
                            "group count boundary") != 0) {
        return 1;
    }
    if (env->graph_a.component_count != 1U || env->graph_a.pin_count != 1U
        || cp_circuit_find_component(&env->graph_a, "/G127", "c1") < 0) {
        return fail_text("group count boundary", "unexpected graph");
    }
    return 0;
}

static int boundary_net_count(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_add(&text, "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}");
    for (unsigned i = 0U; i < (unsigned)CP_CIRCUIT_MAX_NETS; ++i) {
        cp_text_add(&text, ",{\"type\":\"source_net\",\"source_net_id\":\"n");
        cp_text_uint(&text, (unsigned long long)i);
        cp_text_add(&text, "\",\"name\":\"V");
        cp_text_uint(&text, (unsigned long long)i);
        cp_text_add(&text, "\"}");
    }
    cp_text_char(&text, ']');
    if (text.failed) {
        return fail_text("net count boundary", "generated input too large");
    }
    if (expect_success_text(env, env->input, text.len,
                            "net count boundary") != 0) {
        return 1;
    }
    if (env->graph_a.component_count != 1U || env->graph_a.pin_count != 1U
        || env->graph_a.net_count != (size_t)CP_CIRCUIT_MAX_NETS
        || env->graph_a.net_pin_count != 0U
        || cp_circuit_find_net(&env->graph_a, "V511") < 0) {
        return fail_text("net count boundary", "unexpected graph");
    }
    return 0;
}

static int boundary_hierarchy_depth(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    char expected[CP_CIRCUIT_INSTANCE_CAP];
    CpText path;
    cp_text_init(&path, expected, sizeof expected);
    cp_text_add(&text, "[{\"type\":\"source_group\",\"source_group_id\":\"g0\",\"name\":\"R\"}");
    for (unsigned i = 1U; i <= (unsigned)CP_CIRCUIT_MAX_HIERARCHY; ++i) {
        cp_text_add(&text, ",{\"type\":\"source_group\",\"source_group_id\":\"g");
        cp_text_uint(&text, (unsigned long long)i);
        cp_text_add(&text, "\",\"name\":\"G");
        cp_text_uint(&text, (unsigned long long)i);
        cp_text_add(&text, "\",\"parent_source_group_id\":\"g");
        cp_text_uint(&text, (unsigned long long)i - 1ULL);
        cp_text_add(&text, "\"}");
        cp_text_char(&path, '/');
        cp_text_add(&path, "G");
        cp_text_uint(&path, (unsigned long long)i);
    }
    cp_text_add(&text, ",{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\",\"source_group_id\":\"g32\"},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]");
    if (text.failed || path.failed) {
        return fail_text("hierarchy depth boundary", "generated input too large");
    }
    if (expect_success_text(env, env->input, text.len,
                            "hierarchy depth boundary") != 0) {
        return 1;
    }
    if (env->graph_a.component_count != 1U || env->graph_a.pin_count != 1U
        || cp_circuit_find_component(&env->graph_a, expected, "c1") < 0) {
        return fail_text("hierarchy depth boundary", "unexpected graph");
    }
    return 0;
}

static int boundary_instance_path(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    char expected[CP_CIRCUIT_INSTANCE_CAP];
    CpText path;
    cp_text_init(&path, expected, sizeof expected);
    cp_text_add(&text, "[{\"type\":\"source_group\",\"source_group_id\":\"g0\",\"name\":\"R\"}");
    static const char fills[] = "abcd";
    static const unsigned lengths[] = {127U, 127U, 127U, 126U};
    for (unsigned i = 0U; i < 4U; ++i) {
        cp_text_add(&text, ",{\"type\":\"source_group\",\"source_group_id\":\"g");
        cp_text_uint(&text, (unsigned long long)i + 1ULL);
        cp_text_add(&text, "\",\"name\":\"");
        append_repeat(&text, fills[i], lengths[i]);
        cp_text_add(&text, "\",\"parent_source_group_id\":\"g");
        cp_text_uint(&text, (unsigned long long)i);
        cp_text_add(&text, "\"}");
        cp_text_char(&path, '/');
        append_repeat(&path, fills[i], lengths[i]);
    }
    cp_text_add(&text, ",{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\",\"source_group_id\":\"g4\"},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]");
    if (text.failed || path.failed
        || path.len != (size_t)CP_CIRCUIT_INSTANCE_CAP - 1U) {
        return fail_text("instance path boundary", "generated input too large");
    }
    if (expect_success_text(env, env->input, text.len,
                            "instance path boundary") != 0) {
        return 1;
    }
    const CpCircuitComponent *part = &env->graph_a.components[0];
    if (env->graph_a.component_count != 1U || env->graph_a.pin_count != 1U
        || cp_circuit_find_component(&env->graph_a, expected, "c1") < 0
        || strlen(part->instance_path)
           != (size_t)CP_CIRCUIT_INSTANCE_CAP - 1U
        || strcmp(part->instance_path, expected) != 0
        || part->instance_path[CP_CIRCUIT_INSTANCE_CAP - 1U] != '\0') {
        return fail_text("instance path boundary", "unexpected graph");
    }
    return 0;
}

static int boundary_input_bytes(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_add(&text, "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]");
    while (text.len < (size_t)CP_CIRCUIT_MAX_BYTES) {
        cp_text_char(&text, ' ');
    }
    if (text.failed || text.len != (size_t)CP_CIRCUIT_MAX_BYTES) {
        return fail_text("input bytes boundary", "generated input too large");
    }
    if (expect_success_text(env, env->input, text.len,
                            "input bytes boundary") != 0) {
        return 1;
    }
    if (env->graph_a.component_count != 1U || env->graph_a.pin_count != 1U) {
        return fail_text("input bytes boundary", "unexpected graph");
    }
    return 0;
}

static int boundary_name_capacity(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_add(&text, "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"");
    append_repeat(&text, 'a', (unsigned)CP_CIRCUIT_NAME_CAP - 1U);
    cp_text_add(&text, "\"},{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]");
    if (text.failed) {
        return fail_text("name capacity boundary", "generated input too large");
    }
    if (expect_success_text(env, env->input, text.len,
                            "name capacity boundary") != 0) {
        return 1;
    }
    if (env->graph_a.component_count != 1U || env->graph_a.pin_count != 1U
        || strlen(env->graph_a.components[0].display_reference)
           != (size_t)CP_CIRCUIT_NAME_CAP - 1U) {
        return fail_text("name capacity boundary", "name was not preserved");
    }
    return 0;
}

static int boundary_type_capacity(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_add(&text, "[{\"type\":\"");
    append_repeat(&text, 'a', (unsigned)CP_CIRCUIT_NAME_CAP - 1U);
    cp_text_add(&text, "\"}]");
    if (text.failed) {
        return fail_text("type capacity boundary", "generated input too large");
    }
    RejectCase item = {"type capacity boundary", "unsupported_construct",
                       env->input, text.len};
    return expect_reject(env, &item);
}

static int boundary_ignored_string_control(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_add(&text, "[{\"type\":\"pcb_component\",\"name\":\"");
    append_repeat(&text, 'a', 200U);
    cp_text_add(&text, "\",\"description\":\"");
    append_repeat(&text, 'b', 200U);
    cp_text_add(&text, "\"},{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]");
    if (text.failed) {
        return fail_text("ignored string control", "generated input too large");
    }
    if (expect_success_text(env, env->input, text.len,
                            "ignored string control") != 0) {
        return 1;
    }
    if (env->graph_a.component_count != 1U || env->graph_a.pin_count != 1U) {
        return fail_text("ignored string control", "unexpected graph");
    }
    return 0;
}

static int boundary_component_count(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_char(&text, '[');
    for (unsigned i = 0U; i < (unsigned)CP_CIRCUIT_MAX_COMPONENTS; ++i) {
        if (i > 0U) {
            cp_text_char(&text, ',');
        }
        cp_text_add(&text, "{\"type\":\"source_component\",\"source_component_id\":\"c");
        cp_text_uint(&text, (unsigned long long)i);
        cp_text_add(&text, "\",\"name\":\"R1\"},");
        cp_text_add(&text, "{\"type\":\"source_port\",\"source_port_id\":\"p");
        cp_text_uint(&text, (unsigned long long)i);
        cp_text_add(&text, "\",\"source_component_id\":\"c");
        cp_text_uint(&text, (unsigned long long)i);
        cp_text_add(&text, "\",\"pin_number\":1}");
    }
    cp_text_char(&text, ']');
    if (text.failed) {
        return fail_text("component count boundary", "generated input too large");
    }
    if (expect_success_text(env, env->input, text.len,
                            "component count boundary") != 0) {
        return 1;
    }
    if (env->graph_a.component_count != (size_t)CP_CIRCUIT_MAX_COMPONENTS
        || env->graph_a.pin_count != (size_t)CP_CIRCUIT_MAX_COMPONENTS
        || cp_circuit_find_component_id(&env->graph_a, "c511") < 0) {
        return fail_text("component count boundary", "unexpected graph");
    }
    return 0;
}

static int mapping_owner_overflow_case(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_char(&text, '[');
    for (unsigned i = 0U; i <= (unsigned)CP_CIRCUIT_MAX_COMPONENTS; ++i) {
        if (i > 0U) {
            cp_text_char(&text, ',');
        }
        cp_text_add(&text, "{\"type\":\"copperline_unit_mapping\",\"source_component_id\":\"m");
        cp_text_uint(&text, (unsigned long long)i);
        cp_text_add(&text, "\",\"units\":[{\"unit\":1,\"pins\":[1]}]}");
    }
    cp_text_char(&text, ']');
    if (text.failed) {
        return fail_text("mapping owners overflow", "generated input too large");
    }
    RejectCase item = {"mapping owners overflow", "limit_exceeded",
                      env->input, text.len};
    return expect_reject(env, &item);
}

static int boundary_mapping_owners(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_char(&text, '[');
    for (unsigned i = 0U; i < (unsigned)CP_CIRCUIT_MAX_COMPONENTS; ++i) {
        if (i > 0U) {
            cp_text_char(&text, ',');
        }
        cp_text_add(&text, "{\"type\":\"source_component\",\"source_component_id\":\"c");
        cp_text_uint(&text, (unsigned long long)i);
        cp_text_add(&text, "\",\"name\":\"R1\"}");
        cp_text_add(&text, ",{\"type\":\"source_port\",\"source_port_id\":\"p");
        cp_text_uint(&text, (unsigned long long)i);
        cp_text_add(&text, "\",\"source_component_id\":\"c");
        cp_text_uint(&text, (unsigned long long)i);
        cp_text_add(&text, "\",\"pin_number\":1}");
        cp_text_add(&text, ",{\"type\":\"copperline_unit_mapping\",\"source_component_id\":\"c");
        cp_text_uint(&text, (unsigned long long)i);
        cp_text_add(&text, "\",\"units\":[{\"unit\":1,\"pins\":[1]}]}");
    }
    cp_text_char(&text, ']');
    if (text.failed) {
        return fail_text("mapping owners boundary", "generated input too large");
    }
    if (expect_success_text(env, env->input, text.len,
                            "mapping owners boundary") != 0) {
        return 1;
    }
    if (env->workspace.mapping_count != (size_t)CP_CIRCUIT_MAX_COMPONENTS
        || env->workspace.unit_pin_count != (size_t)CP_CIRCUIT_MAX_COMPONENTS
        || env->graph_a.component_count != (size_t)CP_CIRCUIT_MAX_COMPONENTS
        || env->graph_a.pin_count != (size_t)CP_CIRCUIT_MAX_COMPONENTS
        || env->graph_a.pins[0].unit != 1U) {
        return fail_text("mapping owners boundary", "unexpected graph");
    }
    return mapping_owner_overflow_case(env);
}

static void append_component_port(CpText *text, const char *component,
                                  unsigned pin)
{
    cp_text_add(text, ",{\"type\":\"source_port\",\"source_port_id\":\"p");
    cp_text_add(text, component);
    cp_text_char(text, '_');
    cp_text_uint(text, (unsigned long long)pin);
    cp_text_add(text, "\",\"source_component_id\":\"");
    cp_text_add(text, component);
    cp_text_add(text, "\",\"pin_number\":");
    cp_text_uint(text, (unsigned long long)pin);
    cp_text_char(text, '}');
}

static void append_multi_component(CpText *text, const char *component, bool first)
{
    if (!first) {
        cp_text_char(text, ',');
    }
    cp_text_add(text, "{\"type\":\"source_component\",\"source_component_id\":\"");
    cp_text_add(text, component);
    cp_text_add(text, "\",\"name\":\"U\"}");
    for (unsigned pin = 1U; pin <= 1024U; ++pin) {
        append_component_port(text, component, pin);
    }
}

static void append_multi_mapping(CpText *text, const char *component)
{
    cp_text_add(text, ",{\"type\":\"copperline_unit_mapping\",\"source_component_id\":\"");
    cp_text_add(text, component);
    cp_text_add(text, "\",\"units\":[{\"unit\":1,\"pins\":[");
    for (unsigned pin = 1U; pin <= 1024U; ++pin) {
        if (pin > 1U) {
            cp_text_char(text, ',');
        }
        cp_text_uint(text, (unsigned long long)pin);
    }
    cp_text_add(text, "]}]}");
}

static void append_mapping_pin_list(CpText *text, unsigned count)
{
    for (unsigned pin = 1U; pin <= count; ++pin) {
        if (pin > 1U) {
            cp_text_char(text, ',');
        }
        cp_text_uint(text, (unsigned long long)pin);
    }
}

static int mapping_pin_overflow_case(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_char(&text, '[');
    for (unsigned record = 0U; record < 3U; ++record) {
        if (record > 0U) {
            cp_text_char(&text, ',');
        }
        cp_text_add(&text, "{\"type\":\"copperline_unit_mapping\",\"source_component_id\":\"u");
        cp_text_uint(&text, (unsigned long long)record);
        cp_text_add(&text, "\",\"units\":[{\"unit\":1,\"pins\":[");
        append_mapping_pin_list(&text, 700U);
        cp_text_add(&text, "]}]}");
    }
    cp_text_char(&text, ']');
    if (text.failed) {
        return fail_text("mapping pins overflow", "generated input too large");
    }
    RejectCase item = {"mapping pins overflow records", "limit_exceeded",
                      env->input, text.len};
    return expect_reject(env, &item);
}

static int boundary_mapping_pins_multi(TestEnv *env)
{
    static const char *const names[2] = {"u0", "u1"};
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_char(&text, '[');
    for (unsigned c = 0U; c < 2U; ++c) {
        append_multi_component(&text, names[c], c == 0U);
    }
    for (unsigned c = 0U; c < 2U; ++c) {
        append_multi_mapping(&text, names[c]);
    }
    cp_text_char(&text, ']');
    if (text.failed) {
        return fail_text("mapping pins multi boundary", "generated input too large");
    }
    if (expect_success_text(env, env->input, text.len,
                            "mapping pins multi boundary") != 0) {
        return 1;
    }
    if (env->workspace.unit_pin_count != (size_t)CP_CIRCUIT_MAX_UNIT_PINS
        || env->graph_a.component_count != 2U
        || env->graph_a.pin_count != (size_t)CP_CIRCUIT_MAX_PINS
        || env->graph_a.pins[0].unit != 1U
        || env->graph_a.pins[env->graph_a.pin_count - 1U].unit != 1U
        || cp_circuit_find_pin(&env->graph_a, "/", "u1", 1024U) < 0) {
        return fail_text("mapping pins multi boundary", "unexpected graph");
    }
    return mapping_pin_overflow_case(env);
}

static void append_full_trace_port(CpText *text, unsigned index)
{
    cp_text_add(text, ",{\"type\":\"source_port\",\"source_port_id\":\"p");
    cp_text_uint(text, (unsigned long long)index);
    cp_text_add(text, "\",\"source_component_id\":\"c1\",\"pin_number\":");
    cp_text_uint(text, (unsigned long long)index);
    cp_text_char(text, '}');
}

static void append_full_trace(CpText *text, unsigned index)
{
    cp_text_add(text, ",{\"type\":\"source_trace\",\"source_trace_id\":\"t");
    cp_text_uint(text, (unsigned long long)index);
    cp_text_add(text, "\",\"connected_source_port_ids\":[\"p");
    cp_text_uint(text, (unsigned long long)index);
    cp_text_add(text, "\"],\"connected_source_net_ids\":[\"n1\"]}");
}

static int boundary_trace_count_full(TestEnv *env)
{
    const unsigned trace_count =
        ((unsigned)CP_CIRCUIT_MAX_RECORDS - 2U) / 2U;
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_add(&text, "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
        "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"}");
    for (unsigned i = 1U; i <= trace_count; ++i) {
        append_full_trace_port(&text, i);
    }
    for (unsigned i = 1U; i <= trace_count; ++i) {
        append_full_trace(&text, i);
    }
    cp_text_char(&text, ']');
    if (text.failed) {
        return fail_text("trace count full boundary", "generated input too large");
    }
    if (expect_success_text(env, env->input, text.len,
                            "trace count full boundary") != 0) {
        return 1;
    }
    if (env->workspace.trace_count != (size_t)trace_count
        || env->workspace.port_count != (size_t)trace_count
        || env->graph_a.pin_count != (size_t)trace_count
        || env->graph_a.net_pin_count != (size_t)trace_count
        || cp_circuit_net_pin(&env->graph_a, 0U,
                              (size_t)trace_count - 1U) < 0) {
        return fail_text("trace count full boundary", "unexpected graph");
    }
    return 0;
}

static int boundary_trace_capacity_2048(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_add(&text, "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
        "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"}");
    for (unsigned i = 0U; i < (unsigned)CP_CIRCUIT_MAX_TRACES; ++i) {
        cp_text_add(&text, ",{\"type\":\"source_trace\",\"source_trace_id\":\"t");
        cp_text_uint(&text, (unsigned long long)i);
        cp_text_add(&text, "\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]}");
    }
    cp_text_char(&text, ']');
    if (text.failed) {
        return fail_text("trace capacity 2048", "generated input too large");
    }
    RejectCase item = {"trace capacity 2048", "ambiguous_port",
                       env->input, text.len};
    return expect_reject(env, &item);
}

static int boundary_unit_values(TestEnv *env)
{
    static const RejectCase cases[] = {
        {"unit_count zero", "malformed_number",
         "[{\"type\":\"source_component\",\"source_component_id\":\"u1\",\"name\":\"U1\",\"unit_count\":0},"
         "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"u1\",\"pin_number\":1}]", 0U},
        {"unit_count 33", "malformed_number",
         "[{\"type\":\"source_component\",\"source_component_id\":\"u1\",\"name\":\"U1\",\"unit_count\":33},"
         "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"u1\",\"pin_number\":1}]", 0U},
        {"mapping unit 33", "malformed_number",
         "[{\"type\":\"source_component\",\"source_component_id\":\"u1\",\"name\":\"U1\"},"
         "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"u1\",\"pin_number\":1},"
         "{\"type\":\"copperline_unit_mapping\",\"source_component_id\":\"u1\",\"units\":[{\"unit\":33,\"pins\":[1]}]}]", 0U}
    };
    const size_t count = sizeof cases / sizeof cases[0];
    return reject_sequence(env, cases, count);
}

static int boundary_raw_utf8_fields(TestEnv *env)
{
    static const RejectCase cases[] = {
        {"component name raw utf8", "malformed_field",
         "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R\xc3\xa9\"}]", 0U},
        {"component id raw utf8", "malformed_field",
         "[{\"type\":\"source_component\",\"source_component_id\":\"c\xc3\xa9\",\"name\":\"R1\"}]", 0U},
        {"group name raw utf8", "malformed_field",
         "[{\"type\":\"source_group\",\"source_group_id\":\"g0\",\"name\":\"G\xc3\xa9\"}]", 0U},
        {"port id raw utf8", "malformed_field",
         "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
         "{\"type\":\"source_port\",\"source_port_id\":\"p\xc3\xa9\",\"source_component_id\":\"c1\",\"pin_number\":1}]", 0U},
        {"net name raw utf8", "malformed_field",
         "[{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V\xc3\xa9\"}]", 0U},
        {"trace connection raw utf8", "malformed_field",
         "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
         "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
         "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"},"
         "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p\xc3\xa9\"],\"connected_source_net_ids\":[\"n1\"]}]", 0U}
    };
    const size_t count = sizeof cases / sizeof cases[0];
    return reject_sequence(env, cases, count);
}

static int number_lexeme_cases(TestEnv *env)
{
    static const RejectCase reject[] = {
        {"unit_count fraction", "malformed_number",
         "[{\"type\":\"source_component\",\"source_component_id\":\"u1\",\"name\":\"U1\",\"unit_count\":1.5},"
         "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"u1\",\"pin_number\":1}]", 0U},
        {"unit_count exponent", "malformed_number",
         "[{\"type\":\"source_component\",\"source_component_id\":\"u1\",\"name\":\"U1\",\"unit_count\":1e1},"
         "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"u1\",\"pin_number\":1}]", 0U},
        {"unit_count negative zero", "malformed_number",
         "[{\"type\":\"source_component\",\"source_component_id\":\"u1\",\"name\":\"U1\",\"unit_count\":-0},"
         "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"u1\",\"pin_number\":1}]", 0U},
        {"unit_count uint overflow", "malformed_number",
         "[{\"type\":\"source_component\",\"source_component_id\":\"u1\",\"name\":\"U1\",\"unit_count\":4294967296},"
         "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"u1\",\"pin_number\":1}]", 0U},
        {"pin number huge", "malformed_number",
         "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
         "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":999999999999999999999}]", 0U}
    };
    const size_t count = sizeof reject / sizeof reject[0];
    if (reject_sequence(env, reject, count) != 0) {
        return 1;
    }
    static const char ignored_numbers[] =
        "[{\"type\":\"source_board\",\"scale\":1.5e+10,\"big\":999999999999999999999999},"
        "{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]";
    if (expect_success_text(env, ignored_numbers, strlen(ignored_numbers),
                            "ignored number lexemes") != 0) {
        return 1;
    }
    if (env->graph_a.component_count != 1U || env->graph_a.pin_count != 1U) {
        return fail_text("ignored number lexemes", "unexpected graph");
    }
    return 0;
}

static int run_extended_boundaries(TestEnv *env)
{
    if (number_lexeme_cases(env) != 0
        || boundary_mapping_units(env) != 0
        || boundary_mapping_pins(env) != 0
        || boundary_group_count(env) != 0
        || boundary_net_count(env) != 0
        || boundary_hierarchy_depth(env) != 0
        || boundary_instance_path(env) != 0
        || boundary_input_bytes(env) != 0
        || boundary_name_capacity(env) != 0
        || boundary_type_capacity(env) != 0
        || boundary_ignored_string_control(env) != 0
        || boundary_component_count(env) != 0
        || boundary_mapping_owners(env) != 0
        || boundary_mapping_pins_multi(env) != 0
        || boundary_trace_count_full(env) != 0
        || boundary_trace_capacity_2048(env) != 0
        || boundary_unit_values(env) != 0
        || boundary_raw_utf8_fields(env) != 0) {
        return 1;
    }
    return 0;
}

static int run_no_partial_graph(TestEnv *env, const char *dir)
{
    if (import_fixture(env, dir, "dual-follower.json", &env->graph_a,
                       "no partial graph setup") != 0) {
        return 1;
    }
    RejectCase bad = {"no partial graph case", "duplicate_identity",
        "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
        "{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R2\"}]", 0U};
    CpError error;
    cp_error_clear(&error);
    bool ok = cp_circuit_import_json(bad.text, strlen(bad.text),
                                     &env->workspace, &env->graph_a, &error);
    if (ok || strcmp(error.reason, bad.reason) != 0) {
        return fail_text("no partial graph", "invalid import was not rejected");
    }
    if (graph_is_empty(&env->graph_a) == 0) {
        return fail_text("no partial graph", "graph was not cleared after failure");
    }
    if (cp_circuit_find_component_id(&env->graph_a, "c_u1") >= 0
        || cp_circuit_find_net(&env->graph_a, "V5") >= 0) {
        return fail_text("no partial graph", "stale graph entries remain visible");
    }
    return 0;
}

static const char raw_nul_in_type_json[] = "[{\"type\":\"source_error\0\"}]";

static const RejectCase builder_encoding_cases[] = {
    {"builder error raw", "builder_error",
     "[{\"type\":\"source_error\"}]", 0U},
    {"builder error unicode letters", "builder_error",
     "[{\"type\":\"source_\\u0065rror\"}]", 0U},
    {"builder error escaped non-ascii", "builder_error",
     "[{\"type\":\"source_error\\u00e9\"}]", 0U},
    {"builder error escaped U+0080", "builder_error",
     "[{\"type\":\"source_error\\u0080\"}]", 0U},
    {"builder error raw utf8 non-ascii", "builder_error",
     "[{\"type\":\"source_error\xc3\xa9\"}]", 0U},
    {"builder error raw utf8 U+0080", "builder_error",
     "[{\"type\":\"source_error\xc2\x80\"}]", 0U},
    {"builder error escaped DEL", "builder_error",
     "[{\"type\":\"source_error\\u007f\"}]", 0U},
    {"builder error raw DEL", "builder_error",
     "[{\"type\":\"source_error\x7f\"}]", 0U},
    {"builder error escaped NUL after", "builder_error",
     "[{\"type\":\"source_error\\u0000\"}]", 0U},
    {"builder error escaped NUL before", "builder_error",
     "[{\"type\":\"source\\u0000error\"}]", 0U},
    {"builder error escaped control 1f", "builder_error",
     "[{\"type\":\"source_error\\u001f\"}]", 0U},
    {"builder error escaped tab simple", "builder_error",
     "[{\"type\":\"source_error\\t\"}]", 0U},
    {"builder error escaped tab unicode", "builder_error",
     "[{\"type\":\"source_error\\u0009\"}]", 0U},
    {"builder error escaped newline simple", "builder_error",
     "[{\"type\":\"source_error\\n\"}]", 0U},
    {"builder error escaped newline unicode", "builder_error",
     "[{\"type\":\"source_error\\u000a\"}]", 0U},
    {"builder error escaped space", "builder_error",
     "[{\"type\":\"source_error\\u0020\"}]", 0U},
    {"builder error escaped slash", "builder_error",
     "[{\"type\":\"source_error\\/\"}]", 0U},
    {"builder error escaped non-ascii key order", "builder_error",
     "[{\"name\":\"a\",\"name\":\"b\",\"type\":\"source_error\\u00e9\"}]", 0U},
    {"builder error escaped non-ascii before limit", "builder_error",
     "[{\"unit_count\":\"bad\",\"type\":\"source_error\\u00e9\"}]", 0U},
    {"builder error ignored prefix escaped", "builder_error",
     "[{\"type\":\"pcb_error\\u00e9\"}]", 0U},
    {"builder error unknown type escaped", "builder_error",
     "[{\"type\":\"unknown_error\\u00e9\"}]", 0U},
    {"builder error noncontiguous NUL unknown type", "unsupported_construct",
     "[{\"type\":\"source_err\\u0000or\"}]", 0U},
    {"escaped non-ascii name field", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R\\u00e9\"}]", 0U},
    {"escaped NUL name field", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R\\u0000\"}]", 0U},
    {"escaped control name field", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R\\u001f\"}]", 0U},
    {"simple newline name field", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R\\n\"}]", 0U}
};

static const RejectCase invalid_encoding_cases[] = {
    {"invalid utf8 raw type", "invalid_json",
     "[{\"type\":\"source_error\xff\"}]", 0U},
    {"invalid utf8 truncated type", "invalid_json",
     "[{\"type\":\"source_error\xc3\x28\"}]", 0U},
    {"invalid utf8 ignored field", "invalid_json",
     "[{\"type\":\"pcb_component\",\"name\":\"bad\xff\"}]", 0U},
    {"raw control type", "invalid_json",
     "[{\"type\":\"source_error\x01\"}]", 0U},
    {"raw newline type", "invalid_json",
     "[{\"type\":\"source_error\n\"}]", 0U},
    {"raw tab type", "invalid_json",
     "[{\"type\":\"source_error\t\"}]", 0U},
    {"raw control ignored field", "invalid_json",
     "[{\"type\":\"pcb_component\",\"name\":\"bad\x1f\"}]", 0U},
    {"raw nul type", "invalid_json",
     raw_nul_in_type_json, sizeof raw_nul_in_type_json - 1U},
    {"bad escape type", "invalid_json",
     "[{\"type\":\"source_error\\q\"}]", 0U},
    {"truncated unicode escape type", "invalid_json",
     "[{\"type\":\"source_error\\u00\"}]", 0U},
    {"bad unicode hex type", "invalid_json",
     "[{\"type\":\"source_error\\u00G0\"}]", 0U},
    {"lone high surrogate ignored type", "invalid_json",
     "[{\"type\":\"pcb_component\\uD800\"}]", 0U},
    {"lone low surrogate name field", "invalid_json",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R\\uDC00\"}]", 0U},
    {"high surrogate nonlow escape", "invalid_json",
     "[{\"type\":\"pcb_component\\uD800\\u0041\"}]", 0U}
};

static int builder_error_over_capacity_case(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_add(&text, "[{\"type\":\"");
    append_repeat(&text, 'a', (unsigned)CP_CIRCUIT_NAME_CAP - 5U);
    cp_text_add(&text, "error\"}]");
    if (text.failed) {
        return fail_text("builder error over capacity",
                         "generated input too large");
    }
    RejectCase item = {"builder error over capacity", "builder_error",
                       env->input, text.len};
    return expect_reject(env, &item);
}

static int builder_error_far_case(TestEnv *env, const char *label, // NOLINT(bugprone-easily-swappable-parameters)
                                  const char *suffix, unsigned repeat)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_add(&text, "[{\"type\":\"");
    append_repeat(&text, 'a', repeat);
    cp_text_add(&text, suffix);
    cp_text_add(&text, "\"}]");
    if (text.failed) {
        return fail_text(label, "generated input too large");
    }
    RejectCase item = {label, "builder_error", env->input, text.len};
    return expect_reject(env, &item);
}

static int legacy_escape_precedence_case(TestEnv *env, const char *label,
                                         bool identifier, unsigned repeat,
                                         const char *suffix, // NOLINT(bugprone-easily-swappable-parameters)
                                         const char *reason)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_add(&text, "[{\"type\":\"source_component\",\"source_component_id\":\"");
    if (!identifier) {
        cp_text_add(&text, "c1");
    } else {
        append_repeat(&text, 'a', repeat);
        cp_text_add(&text, suffix);
    }
    cp_text_add(&text, "\",\"name\":\"");
    if (identifier) {
        cp_text_add(&text, "R1");
    } else {
        append_repeat(&text, 'a', repeat);
        cp_text_add(&text, suffix);
    }
    cp_text_add(&text, "\"},{\"type\":\"source_port\",\"source_port_id\":\"p1\","
        "\"source_component_id\":\"c1\",\"pin_number\":1}]");
    if (text.failed) {
        return fail_text(label, "generated input too large");
    }
    RejectCase item = {label, reason, env->input, text.len};
    return expect_reject(env, &item);
}

static int ignored_escaped_prefix_case(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_add(&text, "[{\"type\":\"p\\u0063b_");
    append_repeat(&text, 'a', 300U);
    cp_text_add(&text, "\\u00e9\"},{\"type\":\"source_component\","
        "\"source_component_id\":\"c1\",\"name\":\"R1\"},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p1\","
        "\"source_component_id\":\"c1\",\"pin_number\":1}]");
    if (text.failed) {
        return fail_text("ignored escaped overlong prefix",
                         "generated input too large");
    }
    if (expect_success_text(env, env->input, text.len,
                            "ignored escaped overlong prefix") != 0) {
        return 1;
    }
    if (env->graph_a.component_count != 1U || env->graph_a.pin_count != 1U) {
        return fail_text("ignored escaped overlong prefix", "unexpected graph");
    }
    return 0;
}

static int run_builder_encoding_cases(TestEnv *env)
{
    const size_t builder_count = sizeof builder_encoding_cases
        / sizeof builder_encoding_cases[0];
    const size_t invalid_count = sizeof invalid_encoding_cases
        / sizeof invalid_encoding_cases[0];
    if (reject_sequence(env, builder_encoding_cases, builder_count) != 0
        || reject_sequence(env, invalid_encoding_cases, invalid_count) != 0
        || builder_error_over_capacity_case(env) != 0
        || builder_error_far_case(env, "builder error far beyond capacity",
                                  "error", 500U) != 0
        || builder_error_far_case(env,
                                  "builder error escaped letters beyond capacity",
                                  "\\u0065rror", 500U) != 0
        || builder_error_far_case(env,
                                  "builder error after NUL beyond capacity",
                                  "\\u0000error", 500U) != 0
        || ignored_escaped_prefix_case(env) != 0
        || legacy_escape_precedence_case(env,
               "legacy escaped newline id capacity", true, 63U, "\\n",
               "limit_exceeded") != 0
        || legacy_escape_precedence_case(env,
               "legacy unicode control id precedence", true, 63U,
               "\\u0009", "malformed_field") != 0
        || legacy_escape_precedence_case(env,
               "legacy escaped nonascii name fit", false, 126U,
               "\\u00e9", "malformed_field") != 0
        || legacy_escape_precedence_case(env,
               "legacy escaped nonascii name limit", false, 127U,
               "\\u00e9", "limit_exceeded") != 0
        || legacy_escape_precedence_case(env,
               "legacy escaped NUL name limit", false, 127U,
               "\\u0000", "limit_exceeded") != 0) {
        return 1;
    }
    return 0;
}

static int check_error_fields(const char *label, const CpError *error,
                              const char *reason)
{
    if (error->status != CP_STATUS_INPUT
        || strcmp(error->category, "invalid_input") != 0
        || strcmp(error->reason, reason) != 0
        || error->message[0] == '\0' || error->recovery[0] == '\0') {
        return fail_text(label, "unexpected error fields");
    }
    return 0;
}

static const RejectCase precedence_cases[] = {
    {"disallowed pin zero on component", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\",\"pin_number\":0}]", 0U},
    {"disallowed pin on component key order", "malformed_field",
     "[{\"pin_number\":1,\"source_component_id\":\"c1\",\"name\":\"R1\",\"type\":\"source_component\"}]", 0U},
    {"disallowed member groups on component", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\",\"member_source_group_ids\":[\"g1\"]}]", 0U},
    {"disallowed units empty on component", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\",\"units\":[]}]", 0U},
    {"disallowed units object on component", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\",\"units\":{}}]", 0U},
    {"unknown type beats duplicate field", "unsupported_construct",
     "[{\"type\":\"unknown_thing\",\"name\":\"a\",\"name\":\"b\",\"unit_count\":\"bad\"}]", 0U},
    {"ignored builder error beats field errors", "builder_error",
     "[{\"type\":\"pcb_component\",\"name\":\"bad token\",\"error_type\":12}]", 0U},
    {"ignored bad escape stays invalid", "invalid_json",
     "[{\"type\":\"pcb_component\",\"name\":\"bad\\q\"}]", 0U}
};

static int disallowed_units_case(TestEnv *env, const char *label,
                                 bool units_first)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_add(&text, "[");
    cp_text_char(&text, '{');
    if (!units_first) {
        cp_text_add(&text, "\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\",");
    }
    cp_text_add(&text, "\"units\":[");
    append_empty_objects(&text, 33U);
    cp_text_char(&text, ']');
    if (units_first) {
        cp_text_add(&text, ",\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"");
    }
    cp_text_add(&text, "}]");
    if (text.failed) {
        return fail_text(label, "generated input too large");
    }
    RejectCase item = {label, "malformed_field", env->input, text.len};
    return expect_reject(env, &item);
}

static int ignored_semantic_case(TestEnv *env)
{
    static const char record[] =
        "{\"type\":\"pcb_component\",\"name\":\"a\",\"name\":\"b\","
        "\"unit_count\":\"bad\",\"source_component_id\":{},"
        "\"source_port_id\":\"bad token\"}";
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_char(&text, '[');
    cp_text_add(&text, record);
    cp_text_add(&text, ",{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]");
    if (text.failed) {
        return fail_text("ignored semantic fields", "generated input too large");
    }
    if (expect_success_text(env, env->input, text.len,
                            "ignored semantic fields") != 0) {
        return 1;
    }
    if (env->graph_a.component_count != 1U || env->graph_a.pin_count != 1U
        || env->graph_a.net_count != 0U) {
        return fail_text("ignored semantic fields", "unexpected graph");
    }
    return 0;
}

static int ignored_units_limit_case(TestEnv *env)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_add(&text, "[{\"type\":\"source_board\",\"type\":\"source_board\",\"units\":[");
    append_empty_objects(&text, 33U);
    cp_text_add(&text, "]},{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]");
    if (text.failed) {
        return fail_text("ignored duplicate type limit", "generated input too large");
    }
    if (expect_success_text(env, env->input, text.len,
                            "ignored duplicate type limit") != 0) {
        return 1;
    }
    if (env->graph_a.component_count != 1U || env->graph_a.pin_count != 1U) {
        return fail_text("ignored duplicate type limit", "unexpected graph");
    }
    return 0;
}

static int run_precedence_cases(TestEnv *env)
{
    const size_t count = sizeof precedence_cases / sizeof precedence_cases[0];
    if (reject_sequence(env, precedence_cases, count) != 0
        || disallowed_units_case(env, "disallowed units over limit on component",
                                 false) != 0
        || disallowed_units_case(env, "disallowed units over limit key order",
                                 true) != 0
        || ignored_semantic_case(env) != 0
        || ignored_units_limit_case(env) != 0) {
        return 1;
    }
    return 0;
}

typedef struct {
    const char *label;
    const char *reason;
    const char *prefix;
    char repeat;
    unsigned repeat_count;
    const char *suffix;
} TypeTextCase;

typedef struct {
    const char *label;
    const char *value;
    bool bad_name;
    const char *reason;
} RawTypeCase;

typedef struct {
    const char *label;
    const char *first_value;
    const char *second_value;
    const char *reason;
} DuplicateTypeCase;

static const TypeTextCase type_text_cases[] = {
    {"ignored pcb space", NULL, "pcb_component bad", 'a', 0U, ""},
    {"ignored schematic space", NULL, "schematic_symbol bad", 'a', 0U, ""},
    {"ignored pcb escaped nonascii", NULL, "pcb_component\\u00e9", 'a', 0U, ""},
    {"ignored schematic escaped U+0080", NULL, "schematic_symbol\\u0080", 'a', 0U, ""},
    {"ignored pcb raw utf8 nonascii", NULL, "pcb_component\xc3\xa9", 'a', 0U, ""},
    {"ignored schematic raw utf8 nonascii", NULL, "schematic_symbol\xc3\xa9", 'a', 0U, ""},
    {"ignored pcb escaped NUL", NULL, "pcb_component\\u0000", 'a', 0U, ""},
    {"ignored schematic escaped control", NULL, "schematic_symbol\\u001f", 'a', 0U, ""},
    {"ignored pcb simple escapes", NULL, "pcb_component\\n\\t", 'a', 0U, ""},
    {"ignored pcb escaped quote", NULL, "pcb_component\\\"x", 'a', 0U, ""},
    {"ignored pcb slash", NULL, "pcb_component/A", 'a', 0U, ""},
    {"ignored pcb overlong", NULL, "pcb_component", 'a', 140U, ""},
    {"ignored schematic overlong", NULL, "schematic_symbol", 'b', 200U, ""},
    {"ignored pcb prefix only", NULL, "pcb_", 'a', 0U, ""},
    {"ignored schematic prefix only", NULL, "schematic_", 'a', 0U, ""},
    {"ignored exact source_board", NULL, "source_board", 'a', 0U, ""},
    {"ignored escaped source_board", NULL, "source_\\u0062oard", 'a', 0U, ""},
    {"unknown source type", "unsupported_construct", "source_pin", 'a', 0U, ""},
    {"unknown invalid token", "unsupported_construct", "bad token", 'a', 0U, ""},
    {"unknown known suffix", "unsupported_construct", "source_componentX", 'a', 0U, ""},
    {"unknown trailing space", "unsupported_construct", "source_component ", 'a', 0U, ""},
    {"board suffix unsupported", "unsupported_construct", "source_board2", 'a', 0U, ""},
    {"board space suffix unsupported", "unsupported_construct", "source_board extra", 'a', 0U, ""},
    {"board escaped nonascii unsupported", "unsupported_construct", "source_board\\u00e9", 'a', 0U, ""},
    {"board escaped control unsupported", "unsupported_construct", "source_board\\u0000", 'a', 0U, ""},
    {"unknown raw utf8", "unsupported_construct", "unknown_thing\xc3\xa9", 'a', 0U, ""},
    {"unknown escaped nonascii", "unsupported_construct", "unknown_thing\\u00e9", 'a', 0U, ""},
    {"unknown escaped NUL", "unsupported_construct", "unknown_thing\\u0000", 'a', 0U, ""},
    {"unknown escaped control", "unsupported_construct", "unknown_thing\\u001f", 'a', 0U, ""},
    {"unknown simple newline", "unsupported_construct", "unknown_thing\\n", 'a', 0U, ""},
    {"unknown overlong", "unsupported_construct", "unknown_", 'c', 140U, ""},
    {"unknown capacity boundary", "unsupported_construct", "", 'a', 127U, ""},
    {"unknown capacity plus one", "unsupported_construct", "", 'a', 128U, ""},
    {"unknown noncontiguous error", "unsupported_construct", "source_err\\u0000or", 'a', 0U, ""},
    {"empty type string", "malformed_field", "", 'a', 0U, ""},
    {"builder pcb error", "builder_error", "pcb_error", 'a', 0U, ""},
    {"builder pcb escaped nonascii error", "builder_error", "pcb_error\\u00e9", 'a', 0U, ""},
    {"builder pcb raw utf8 error", "builder_error", "pcb_error\xc3\xa9", 'a', 0U, ""},
    {"builder schematic NUL error", "builder_error", "schematic_error\\u0000", 'a', 0U, ""},
    {"builder source NUL after error", "builder_error", "source_error\\u0000", 'a', 0U, ""},
    {"builder source NUL before error", "builder_error", "source\\u0000error", 'a', 0U, ""},
    {"builder pcb space error", "builder_error", "pcb_component bad error", 'a', 0U, ""},
    {"builder pcb overlong error", "builder_error", "pcb_component", 'a', 140U, "error"},
    {"builder schematic overlong error", "builder_error", "schematic_symbol", 'b', 140U, "error"},
    {"builder unknown overlong error", "builder_error", "unknown_", 'c', 140U, "error"},
    {"builder board suffix error", "builder_error", "source_board", 'd', 140U, "error"},
    {"builder escaped control then error", "builder_error", "pcb_component\\u0000", 'a', 0U, "error"},
    {"builder pcb far error", "builder_error", "pcb_", 'a', 400U, "error"},
    {"builder pcb far escaped error", "builder_error", "pcb_", 'a', 400U, "\\u0065rror"},
    {"builder unknown far escaped error", "builder_error", "unknown_", 'c', 400U, "\\u0065rror"},
    {"builder pcb far NUL then error", "builder_error", "pcb_", 'a', 400U, "\\u0000error"},
    {"ignored pcb overlong escaped nonascii", NULL, "pcb_component", 'a', 300U, "\\u00e9"},
    {"ignored pcb escaped prefix overlong", NULL, "p\\u0063b_", 'a', 300U, ""},
    {"ignored schematic escaped prefix overlong", NULL, "schematic\\u005f", 'b', 300U, ""},
    {"unknown far escaped error", "builder_error", "unknown_", 'd', 300U, "\\u0065rror"}
};

static const RawTypeCase raw_type_cases[] = {
    {"missing type", NULL, false, "malformed_record"},
    {"missing type with field error", NULL, true, "malformed_field"},
    {"null type", "null", true, "malformed_field"},
    {"number type", "1", true, "malformed_field"},
    {"boolean true type", "true", true, "malformed_field"},
    {"boolean false type", "false", true, "malformed_field"},
    {"array type", "[]", true, "malformed_field"},
    {"object type", "{}", true, "malformed_field"}
};

static const DuplicateTypeCase duplicate_type_cases[] = {
    {"duplicate identical ignored source_board", "\"source_board\"", "\"source_board\"", NULL},
    {"duplicate identical ignored pcb invalid", "\"pcb_component bad\"", "\"pcb_component bad\"", NULL},
    {"duplicate two ignored prefixes", "\"pcb_component\"", "\"schematic_symbol\"", NULL},
    {"duplicate ignored and known", "\"pcb_component\"", "\"source_component\"", "malformed_field"},
    {"duplicate known and ignored", "\"source_component\"", "\"pcb_component\"", "malformed_field"},
    {"duplicate ignored and unknown", "\"pcb_component\"", "\"unknown_thing\"", "malformed_field"},
    {"duplicate unknown and ignored", "\"unknown_thing\"", "\"pcb_component\"", "malformed_field"},
    {"duplicate exact board and suffix", "\"source_board\"", "\"source_board_extra\"", "malformed_field"},
    {"duplicate suffix and exact board", "\"source_board_extra\"", "\"source_board\"", "malformed_field"},
    {"duplicate ignored and null", "\"pcb_component\"", "null", "malformed_field"},
    {"duplicate ignored and number", "\"pcb_component\"", "1", "malformed_field"},
    {"duplicate ignored and array", "\"pcb_component\"", "[]", "malformed_field"},
    {"duplicate ignored and object", "\"pcb_component\"", "{}", "malformed_field"},
    {"duplicate ignored builder error", "\"pcb_component\"", "\"source_error\"", "builder_error"},
    {"duplicate builder error ignored", "\"source_error\"", "\"pcb_component\"", "builder_error"},
    {"duplicate two unknown", "\"unknown_a\"", "\"unknown_b\"", "unsupported_construct"},
    {"duplicate identical known", "\"source_net\"", "\"source_net\"", "malformed_field"}
};

static void append_neighbor_component(CpText *text)
{
    cp_text_add(text, "{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"}");
}

static void append_neighbor_port(CpText *text)
{
    cp_text_add(text, "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}");
}

static void append_type_literal(CpText *text, const TypeTextCase *item)
{
    cp_text_char(text, '"');
    cp_text_add(text, item->prefix);
    for (unsigned i = 0U; i < item->repeat_count; ++i) {
        cp_text_char(text, item->repeat);
    }
    cp_text_add(text, item->suffix);
    cp_text_char(text, '"');
}

static int check_neighbor_graph(TestEnv *env, const char *label)
{
    if (env->graph_a.component_count != 1U || env->graph_a.pin_count != 1U
        || env->graph_a.net_count != 0U || env->graph_a.net_pin_count != 0U
        || cp_circuit_find_component_id(&env->graph_a, "c1") != 0
        || cp_circuit_find_port(&env->graph_a, "p1") != 0
        || strcmp(env->graph_a.components[0].source_component_id, "c1") != 0
        || strcmp(env->graph_a.components[0].instance_path, "/") != 0
        || strcmp(env->graph_a.pins[0].source_port_id, "p1") != 0
        || env->graph_a.pins[0].pin_number != 1U
        || env->graph_a.pins[0].net_index != -1) {
        return fail_text(label, "valid neighboring graph changed");
    }
    return 0;
}

static int build_type_record_text(CpText *text, const TypeTextCase *item,
                                  bool type_first)
{
    cp_text_char(text, '[');
    append_neighbor_component(text);
    cp_text_add(text, ",{");
    if (type_first) {
        cp_text_add(text, "\"type\":");
        append_type_literal(text, item);
        cp_text_add(text, ",\"name\":\"bad token\",\"name\":\"dup\"");
    } else {
        cp_text_add(text, "\"name\":\"bad token\",\"name\":\"dup\",\"type\":");
        append_type_literal(text, item);
    }
    cp_text_add(text, "},");
    append_neighbor_port(text);
    cp_text_char(text, ']');
    return text->failed ? fail_text(item->label, "generated input too large") : 0;
}

static int run_type_text_case(TestEnv *env, const TypeTextCase *item,
                              bool type_first)
{
    char label[192];
    CpText name;
    cp_text_init(&name, label, sizeof label);
    cp_text_add(&name, item->label);
    cp_text_add(&name, type_first ? " (type first)" : " (type last)");
    if (name.failed) {
        return fail_text(item->label, "type case label too long");
    }
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    if (build_type_record_text(&text, item, type_first) != 0) {
        return 1;
    }
    if (item->reason != NULL) {
        RejectCase reject = {label, item->reason, env->input, text.len};
        return expect_reject(env, &reject);
    }
    if (expect_success_text(env, env->input, text.len, label) != 0) {
        return 1;
    }
    return check_neighbor_graph(env, label);
}

static int run_type_text_matrix(TestEnv *env)
{
    const size_t count = sizeof type_text_cases / sizeof type_text_cases[0];
    int failed = 0;
    for (size_t i = 0U; i < count; ++i) {
        if (run_type_text_case(env, &type_text_cases[i], true) != 0) {
            failed = 1;
        }
        if (run_type_text_case(env, &type_text_cases[i], false) != 0) {
            failed = 1;
        }
    }
    return failed;
}

static void append_bad_name_fields(CpText *text, bool leading_comma)
{
    if (leading_comma) {
        cp_text_char(text, ',');
    }
    cp_text_add(text, "\"name\":\"bad token\",\"name\":\"dup\"");
}

static void append_raw_type_fields(CpText *text, const RawTypeCase *item,
                                   bool type_first)
{
    if (type_first) {
        if (item->value != NULL) {
            cp_text_add(text, "\"type\":");
            cp_text_add(text, item->value);
        }
        if (item->bad_name) {
            append_bad_name_fields(text, item->value != NULL);
        }
        return;
    }
    if (item->bad_name) {
        append_bad_name_fields(text, false);
    }
    if (item->value != NULL) {
        if (item->bad_name) {
            cp_text_char(text, ',');
        }
        cp_text_add(text, "\"type\":");
        cp_text_add(text, item->value);
    }
}

static int build_raw_type_record(CpText *text, const RawTypeCase *item,
                                 bool type_first)
{
    cp_text_char(text, '[');
    append_neighbor_component(text);
    cp_text_add(text, ",{");
    append_raw_type_fields(text, item, type_first);
    cp_text_add(text, "},");
    append_neighbor_port(text);
    cp_text_char(text, ']');
    return text->failed ? fail_text(item->label, "generated input too large") : 0;
}

static int run_raw_type_case(TestEnv *env, const RawTypeCase *item,
                             bool type_first)
{
    char label[160];
    CpText name;
    cp_text_init(&name, label, sizeof label);
    cp_text_add(&name, item->label);
    cp_text_add(&name, type_first ? " (type first)" : " (type last)");
    if (name.failed) {
        return fail_text(item->label, "raw type label too long");
    }
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    if (build_raw_type_record(&text, item, type_first) != 0) {
        return 1;
    }
    RejectCase reject = {label, item->reason, env->input, text.len};
    return expect_reject(env, &reject);
}

static int run_raw_type_matrix(TestEnv *env)
{
    const size_t count = sizeof raw_type_cases / sizeof raw_type_cases[0];
    int failed = 0;
    for (size_t i = 0U; i < count; ++i) {
        if (run_raw_type_case(env, &raw_type_cases[i], true) != 0) {
            failed = 1;
        }
        if (run_raw_type_case(env, &raw_type_cases[i], false) != 0) {
            failed = 1;
        }
    }
    return failed;
}

static int build_duplicate_record(CpText *text, const DuplicateTypeCase *item,
                                  bool reversed)
{
    cp_text_char(text, '[');
    append_neighbor_component(text);
    cp_text_add(text, ",{");
    if (!reversed) {
        cp_text_add(text, "\"type\":");
        cp_text_add(text, item->first_value);
        cp_text_add(text, ",\"type\":");
        cp_text_add(text, item->second_value);
        cp_text_add(text, ",\"name\":\"bad token\"");
    } else {
        cp_text_add(text, "\"name\":\"bad token\",\"type\":");
        cp_text_add(text, item->second_value);
        cp_text_add(text, ",\"type\":");
        cp_text_add(text, item->first_value);
    }
    cp_text_add(text, "},");
    append_neighbor_port(text);
    cp_text_char(text, ']');
    return text->failed ? fail_text(item->label, "generated input too large") : 0;
}

static int run_duplicate_type_case(TestEnv *env,
                                   const DuplicateTypeCase *item, bool reversed)
{
    char label[192];
    CpText name;
    cp_text_init(&name, label, sizeof label);
    cp_text_add(&name, item->label);
    cp_text_add(&name, reversed ? " (reversed)" : " (forward)");
    if (name.failed) {
        return fail_text(item->label, "duplicate type label too long");
    }
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    if (build_duplicate_record(&text, item, reversed) != 0) {
        return 1;
    }
    if (item->reason != NULL) {
        RejectCase reject = {label, item->reason, env->input, text.len};
        return expect_reject(env, &reject);
    }
    if (expect_success_text(env, env->input, text.len, label) != 0) {
        return 1;
    }
    return check_neighbor_graph(env, label);
}

static int run_duplicate_type_matrix(TestEnv *env)
{
    const size_t count = sizeof duplicate_type_cases
        / sizeof duplicate_type_cases[0];
    int failed = 0;
    for (size_t i = 0U; i < count; ++i) {
        if (run_duplicate_type_case(env, &duplicate_type_cases[i], false) != 0) {
            failed = 1;
        }
        if (run_duplicate_type_case(env, &duplicate_type_cases[i], true) != 0) {
            failed = 1;
        }
    }
    return failed;
}

static int type_error_field_case(TestEnv *env, const char *label, // NOLINT(bugprone-easily-swappable-parameters)
                                 bool type_first, bool overlong)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_char(&text, '[');
    append_neighbor_component(&text);
    cp_text_add(&text, ",{");
    if (type_first) {
        cp_text_add(&text, "\"type\":\"");
        if (overlong) {
            cp_text_add(&text, "pcb_");
            append_repeat(&text, 'a', 140U);
        } else {
            cp_text_add(&text, "pcb_component bad");
        }
        cp_text_add(&text, "\",\"error_type\":12}");
    } else {
        cp_text_add(&text, "\"error_type\":12,\"type\":\"");
        if (overlong) {
            cp_text_add(&text, "pcb_");
            append_repeat(&text, 'a', 140U);
        } else {
            cp_text_add(&text, "pcb_component bad");
        }
        cp_text_add(&text, "\"}");
    }
    cp_text_add(&text, ",");
    append_neighbor_port(&text);
    cp_text_char(&text, ']');
    if (text.failed) {
        return fail_text(label, "generated input too large");
    }
    RejectCase reject = {label, "builder_error", env->input, text.len};
    return expect_reject(env, &reject);
}

static int run_type_syntax_cases(TestEnv *env)
{
    static const RejectCase syntax_cases[] = {
        {"ignored type raw control", "invalid_json",
         "[{\"type\":\"pcb_component\x01\"}]", 0U},
        {"ignored type raw unit separator", "invalid_json",
         "[{\"type\":\"schematic_symbol\x1f\"}]", 0U},
        {"ignored type raw newline", "invalid_json",
         "[{\"type\":\"pcb_component\x0a\"}]", 0U},
        {"ignored type invalid utf8", "invalid_json",
         "[{\"type\":\"pcb_component\xff\"}]", 0U},
        {"ignored type truncated utf8", "invalid_json",
         "[{\"type\":\"pcb_component\xc3\x28\"}]", 0U},
        {"ignored type bad escape", "invalid_json",
         "[{\"type\":\"pcb_component\\q\"}]", 0U},
        {"ignored type trailing comma", "invalid_json",
         "[{\"type\":\"pcb_component\",}]", 0U}
    };
    const size_t count = sizeof syntax_cases / sizeof syntax_cases[0];
    if (reject_sequence(env, syntax_cases, count) != 0) {
        return 1;
    }
    static const char raw_nul_pcb[] = "[{\"type\":\"pcb_component\0\"}]";
    RejectCase nul_case = {"ignored type raw NUL", "invalid_json",
                           raw_nul_pcb, sizeof raw_nul_pcb - 1U};
    return expect_reject(env, &nul_case);
}

static int type_record_limit_case(TestEnv *env)
{
    size_t len = 0U;
    if (build_repeated_records(env, "{\"type\":\"pcb_component bad\"}",
                               (size_t)CP_CIRCUIT_MAX_RECORDS + 1U,
                               &len) != 0) {
        return 1;
    }
    return expect_limit_case(env, "record count limit invalid ignored type",
                             env->input, len);
}

static int run_type_classification_cases(TestEnv *env)
{
    int failed = 0;
    if (run_type_text_matrix(env) != 0) {
        failed = 1;
    }
    if (run_raw_type_matrix(env) != 0) {
        failed = 1;
    }
    if (run_duplicate_type_matrix(env) != 0) {
        failed = 1;
    }
    if (type_error_field_case(env, "type error_type invalid first",
                              true, false) != 0) {
        failed = 1;
    }
    if (type_error_field_case(env, "type error_type invalid last",
                              false, false) != 0) {
        failed = 1;
    }
    if (type_error_field_case(env, "type error_type overlong first",
                              true, true) != 0) {
        failed = 1;
    }
    if (type_error_field_case(env, "type error_type overlong last",
                              false, true) != 0) {
        failed = 1;
    }
    if (run_type_syntax_cases(env) != 0) {
        failed = 1;
    }
    if (type_record_limit_case(env) != 0) {
        failed = 1;
    }
    return failed;
}

static const RejectCase required_identity_cases[] = {
    {"group id null type first", "malformed_field",
     "[{\"type\":\"source_group\",\"source_group_id\":null,\"name\":\"A\"},"
     "{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]", 0U},
    {"group id null type last", "malformed_field",
     "[{\"source_group_id\":null,\"name\":\"A\",\"type\":\"source_group\"},"
     "{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]", 0U},
    {"group id missing type first", "malformed_field",
     "[{\"type\":\"source_group\",\"name\":\"A\"},"
     "{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]", 0U},
    {"group id missing type last", "malformed_field",
     "[{\"name\":\"A\",\"type\":\"source_group\"},"
     "{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]", 0U},
    {"group id empty type first", "malformed_field",
     "[{\"type\":\"source_group\",\"source_group_id\":\"\",\"name\":\"A\"},"
     "{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]", 0U},
    {"group id empty type last", "malformed_field",
     "[{\"name\":\"A\",\"source_group_id\":\"\",\"type\":\"source_group\"},"
     "{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]", 0U},
    {"group id wrong type type first", "malformed_field",
     "[{\"type\":\"source_group\",\"source_group_id\":1,\"name\":\"A\"},"
     "{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]", 0U},
    {"group id wrong type type last", "malformed_field",
     "[{\"name\":\"A\",\"source_group_id\":1,\"type\":\"source_group\"},"
     "{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]", 0U},
    {"group id boolean wrong type", "malformed_field",
     "[{\"type\":\"source_group\",\"source_group_id\":true,\"name\":\"A\"},"
     "{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]", 0U},
    {"group id object wrong type", "malformed_field",
     "[{\"type\":\"source_group\",\"source_group_id\":{},\"name\":\"A\"},"
     "{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]", 0U},
    {"component id null", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":null,\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"},"
     "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]}]", 0U},
    {"component id missing", "malformed_field",
     "[{\"type\":\"source_component\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"},"
     "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]}]", 0U},
    {"component id empty", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"},"
     "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]}]", 0U},
    {"component id wrong type", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":1,\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"},"
     "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]}]", 0U},
    {"port id null", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":null,\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"},"
     "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]}]", 0U},
    {"port id missing", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"},"
     "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]}]", 0U},
    {"port id empty", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"\",\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"},"
     "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]}]", 0U},
    {"port id wrong type", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":1,\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"},"
     "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]}]", 0U},
    {"port component id null", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":null,\"pin_number\":1},"
     "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"},"
     "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]}]", 0U},
    {"port component id missing", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"pin_number\":1},"
     "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"},"
     "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]}]", 0U},
    {"port component id empty", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"\",\"pin_number\":1},"
     "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"},"
     "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]}]", 0U},
    {"port component id wrong type", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":1,\"pin_number\":1},"
     "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"},"
     "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]}]", 0U},
    {"net id null", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"source_net\",\"source_net_id\":null,\"name\":\"V1\"},"
     "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]}]", 0U},
    {"net id missing", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"source_net\",\"name\":\"V1\"},"
     "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]}]", 0U},
    {"net id empty", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"source_net\",\"source_net_id\":\"\",\"name\":\"V1\"},"
     "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]}]", 0U},
    {"net id wrong type", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"source_net\",\"source_net_id\":1,\"name\":\"V1\"},"
     "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]}]", 0U},
    {"trace id null", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"},"
     "{\"type\":\"source_trace\",\"source_trace_id\":null,\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]}]", 0U},
    {"trace id missing", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"},"
     "{\"type\":\"source_trace\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]}]", 0U},
    {"trace id empty", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"},"
     "{\"type\":\"source_trace\",\"source_trace_id\":\"\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]}]", 0U},
    {"trace id wrong type", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"},"
     "{\"type\":\"source_trace\",\"source_trace_id\":1,\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]}]", 0U},
    {"mapping component id null", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"copperline_unit_mapping\",\"source_component_id\":null,\"units\":[{\"unit\":1,\"pins\":[1]}]}]", 0U},
    {"mapping component id missing", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"copperline_unit_mapping\",\"units\":[{\"unit\":1,\"pins\":[1]}]}]", 0U},
    {"mapping component id empty", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"copperline_unit_mapping\",\"source_component_id\":\"\",\"units\":[{\"unit\":1,\"pins\":[1]}]}]", 0U},
    {"mapping component id wrong type", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"copperline_unit_mapping\",\"source_component_id\":1,\"units\":[{\"unit\":1,\"pins\":[1]}]}]", 0U},
    {"component group id empty", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\",\"source_group_id\":\"\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]", 0U},
    {"component group id wrong type", "malformed_field",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\",\"source_group_id\":1},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]", 0U},
    {"parent group id empty", "malformed_field",
     "[{\"type\":\"source_group\",\"source_group_id\":\"g0\",\"name\":\"A\",\"parent_source_group_id\":\"\"},"
     "{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]", 0U},
    {"parent group id wrong type", "malformed_field",
     "[{\"type\":\"source_group\",\"source_group_id\":\"g0\",\"name\":\"A\",\"parent_source_group_id\":1},"
     "{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]", 0U}
};

static int run_valid_identity_controls(TestEnv *env)
{
    static const char complete[] =
        "[{\"type\":\"source_group\",\"source_group_id\":\"g0\",\"name\":\"A\",\"parent_source_group_id\":null},"
        "{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\",\"source_group_id\":\"g0\"},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
        "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"},"
        "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]},"
        "{\"type\":\"copperline_unit_mapping\",\"source_component_id\":\"c1\",\"units\":[{\"unit\":1,\"pins\":[1]}]}]";
    static const char component_null[] =
        "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\",\"source_group_id\":null},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]";
    static const char parent_null[] =
        "[{\"type\":\"source_group\",\"source_group_id\":\"g0\",\"name\":\"root\",\"parent_source_group_id\":null},"
        "{\"type\":\"source_group\",\"source_group_id\":\"g1\",\"name\":\"A\",\"parent_source_group_id\":\"g0\"},"
        "{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\",\"source_group_id\":\"g1\"},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]";
    if (expect_success_text(env, complete, strlen(complete),
                            "valid identity fields control") != 0) {
        return 1;
    }
    int ci = cp_circuit_find_component_id(&env->graph_a, "c1");
    if (ci < 0
        || strcmp(env->graph_a.components[(size_t)ci].instance_path, "/") != 0
        || env->graph_a.component_count != 1U
        || env->graph_a.pin_count != 1U
        || env->graph_a.net_count != 1U
        || env->graph_a.net_pin_count != 1U
        || cp_circuit_find_port(&env->graph_a, "p1") != 0
        || cp_circuit_find_net(&env->graph_a, "V1") != 0
        || env->graph_a.pins[0].unit != 1U) {
        return fail_text("valid identity fields control",
                         "complete control graph mismatch");
    }
    if (expect_success_text(env, component_null, strlen(component_null),
                            "component null group control") != 0) {
        return 1;
    }
    ci = cp_circuit_find_component_id(&env->graph_a, "c1");
    if (ci < 0
        || strcmp(env->graph_a.components[(size_t)ci].instance_path, "/") != 0
        || env->graph_a.pin_count != 1U) {
        return fail_text("component null group control",
                         "null component group id was not accepted at root");
    }
    if (expect_success_text(env, parent_null, strlen(parent_null),
                            "parent null group control") != 0) {
        return 1;
    }
    ci = cp_circuit_find_component_id(&env->graph_a, "c1");
    if (ci < 0
        || strcmp(env->graph_a.components[(size_t)ci].instance_path, "/A") != 0
        || env->graph_a.pin_count != 1U) {
        return fail_text("parent null group control",
                         "null parent did not make a top-level group");
    }
    return 0;
}

static int run_required_identity_cases(TestEnv *env)
{
    const size_t count = sizeof required_identity_cases
        / sizeof required_identity_cases[0];
    if (reject_sequence(env, required_identity_cases, count) != 0
        || run_valid_identity_controls(env) != 0) {
        return 1;
    }
    return 0;
}

static int null_storage_arguments_case(TestEnv *env, const char *valid)
{
    size_t len = strlen(valid);
    CpError error;
    if (expect_success_text(env, valid, len, "null storage setup") != 0
        || env->graph_a.component_count != 1U
        || env->graph_a.pin_count != 1U) {
        return 1;
    }
    cp_error_clear(&error);
    if (cp_circuit_import_json(valid, len, NULL, &env->graph_a, &error)
        || check_error_fields("null workspace", &error,
                              "invalid_argument") != 0
        || graph_is_empty(&env->graph_a) == 0) {
        return 1;
    }
    cp_error_clear(&error);
    if (cp_circuit_import_json(valid, len, &env->workspace, NULL, &error)
        || check_error_fields("null graph", &error,
                              "invalid_argument") != 0) {
        return 1;
    }
    cp_error_clear(&error);
    if (cp_circuit_import_json(valid, len, NULL, NULL, &error)
        || check_error_fields("null storage both", &error,
                              "invalid_argument") != 0) {
        return 1;
    }
    if (cp_circuit_import_json(valid, len, NULL, &env->graph_a, NULL)
        || graph_is_empty(&env->graph_a) == 0) {
        return fail_text("null error storage", "null storage not rejected");
    }
    if (!cp_circuit_import_json(valid, len, &env->workspace,
                                &env->graph_a, NULL)
        || env->graph_a.component_count != 1U
        || env->graph_a.pin_count != 1U) {
        return fail_text("null error success", "valid import failed");
    }
    if (cp_circuit_import_json("[", 1U, &env->workspace, &env->graph_a, NULL)
        || graph_is_empty(&env->graph_a) == 0) {
        return fail_text("null error failure", "rejected import mishandled");
    }
    return 0;
}

static int null_text_case(TestEnv *env, const char *valid)
{
    CpError error;
    cp_error_clear(&error);
    if (cp_circuit_import_json(NULL, 0U, &env->workspace, &env->graph_a,
                               &error)
        || check_error_fields("null text", &error, "invalid_json") != 0
        || graph_is_empty(&env->graph_a) == 0) {
        return 1;
    }
    cp_error_clear(&error);
    if (cp_circuit_import_json(NULL, 1U, &env->workspace, &env->graph_a,
                               &error)
        || check_error_fields("null text nonzero", &error,
                              "invalid_json") != 0) {
        return 1;
    }
    cp_error_clear(&error);
    if (cp_circuit_import_json(valid, 0U, &env->workspace, &env->graph_a,
                               &error)
        || check_error_fields("zero length", &error, "invalid_json") != 0) {
        return 1;
    }
    return 0;
}

static int null_accessor_cases(TestEnv *env)
{
    cp_circuit_graph_init(&env->graph_a);
    if (cp_circuit_find_component(NULL, "/", "c1") != -1
        || cp_circuit_find_component(&env->graph_a, NULL, "c1") != -1
        || cp_circuit_find_component(&env->graph_a, "/", NULL) != -1
        || cp_circuit_find_component_id(NULL, "c1") != -1
        || cp_circuit_find_component_id(&env->graph_a, NULL) != -1
        || cp_circuit_find_pin(NULL, "/", "c1", 1U) != -1
        || cp_circuit_find_pin(&env->graph_a, NULL, "c1", 1U) != -1
        || cp_circuit_find_pin(&env->graph_a, "/", NULL, 1U) != -1
        || cp_circuit_find_port(NULL, "p1") != -1
        || cp_circuit_find_port(&env->graph_a, NULL) != -1
        || cp_circuit_find_net(NULL, "V1") != -1
        || cp_circuit_find_net(&env->graph_a, NULL) != -1
        || cp_circuit_net_pin(NULL, 0U, 0U) != -1
        || cp_circuit_net_pin(&env->graph_a, 0U, 0U) != -1) {
        return fail_text("null accessor", "NULL accessor did not return -1");
    }
    return 0;
}

static int run_null_storage_cases(TestEnv *env)
{
    static const char valid[] =
        "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
        "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]";
    cp_circuit_workspace_init(NULL);
    cp_circuit_graph_init(NULL);
    if (null_storage_arguments_case(env, valid) != 0
        || null_text_case(env, valid) != 0
        || null_accessor_cases(env) != 0) {
        return 1;
    }
    return 0;
}

static const RejectCase populated_failure_cases[] = {
    {"populated group id null type first", "malformed_field",
     "[{\"type\":\"source_group\",\"source_group_id\":null,\"name\":\"A\"},"
     "{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]", 0U},
    {"populated group id null type last", "malformed_field",
     "[{\"source_group_id\":null,\"name\":\"A\",\"type\":\"source_group\"},"
     "{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]", 0U},
    {"populated builder error escaped", "builder_error",
     "[{\"type\":\"source_error\\u00e9\"}]", 0U},
    {"populated invalid utf8 ignored", "invalid_json",
     "[{\"type\":\"pcb_component\",\"name\":\"bad\xff\"}]", 0U},
    {"populated build missing port", "missing_port",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"}]", 0U},
    {"populated build missing component", "missing_component",
     "[{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]", 0U},
    {"populated build missing group", "missing_group",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\",\"source_group_id\":\"g9\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]", 0U},
    {"populated build ambiguous port", "ambiguous_port",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p2\",\"source_component_id\":\"c1\",\"pin_number\":1}]", 0U},
    {"populated build missing unit mapping", "missing_unit_mapping",
     "[{\"type\":\"source_component\",\"source_component_id\":\"u1\",\"name\":\"U1\",\"unit_count\":2},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"u1\",\"pin_number\":1}]", 0U},
    {"populated build missing net", "missing_net",
     "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
     "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1},"
     "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n9\"]}]", 0U}
};

static int populated_failure_case(TestEnv *env, const char *dir,
                                  const RejectCase *item)
{
    size_t len = item->len != 0U ? item->len : strlen(item->text);
    if (import_fixture(env, dir, "dual-follower.json", &env->graph_a,
                       "populated failure setup") != 0) {
        return 1;
    }
    CpError error;
    cp_error_clear(&error);
    bool ok = cp_circuit_import_json(item->text, len, &env->workspace,
                                     &env->graph_a, &error);
    if (ok) {
        return fail_text(item->label, "unexpected import success");
    }
    if (check_error_fields(item->label, &error, item->reason) != 0) {
        return 1;
    }
    if (graph_is_empty(&env->graph_a) == 0
        || cp_circuit_find_component_id(&env->graph_a, "c_u1") >= 0
        || cp_circuit_find_net(&env->graph_a, "V5") >= 0) {
        return fail_text(item->label, "failure did not clear graph");
    }
    return 0;
}

static int run_populated_failure_cases(TestEnv *env, const char *dir)
{
    const size_t count = sizeof populated_failure_cases
        / sizeof populated_failure_cases[0];
    for (size_t i = 0U; i < count; ++i) {
        if (populated_failure_case(env, dir, &populated_failure_cases[i]) != 0) {
            return 1;
        }
    }
    return 0;
}

/* Field policy: each accepted record and unit mapping entry is a target. The
   base document connects both pins of a two-unit component, so a changed
   component, pin, net or unit shows in the graph comparison. */
typedef enum {
    TG_GROUP = 0,
    TG_COMPONENT,
    TG_PORT,
    TG_NET,
    TG_TRACE,
    TG_MAPPING,
    TG_UNIT,
    TG_IGNORED,
    TG_NONE
} FieldTarget;

#define TB(target) (1U << (unsigned)(target))

typedef struct {
    const char *name;
    const char *value;
    unsigned targets;
} PermittedField;

typedef struct {
    FieldTarget target;
    const char *before;
    const char *after;
} FieldProbe;

typedef struct {
    FieldTarget target;
    const char *name;
} NearMissField;

typedef struct {
    const char *label;
    const char *reason;
    FieldProbe probe;
} FieldPrecedenceCase;

/* Independent copy of the documented lists in docs/circuit-json.md. */
static const PermittedField permitted_fields[] = {
    {"internally_connected_source_port_ids", "[]", TB(TG_COMPONENT)},
    {"subcircuit_connectivity_map_key", "\"some value\"", TB(TG_PORT) | TB(TG_NET) | TB(TG_TRACE)},
    {"display_name", "\"some value\"", TB(TG_COMPONENT) | TB(TG_TRACE)},
    {"is_subcircuit", "true", TB(TG_GROUP)},
    {"default_schematic_length_unit", "\"some value\"", TB(TG_GROUP)},
    {"show_as_schematic_box", "true", TB(TG_GROUP)},
    {"was_automatically_named", "true", TB(TG_GROUP)},
    {"ftype", "\"some value\"", TB(TG_COMPONENT)},
    {"manufacturer_part_number", "\"some value\"", TB(TG_COMPONENT)},
    {"supplier_part_numbers", "{\"jlcpcb\":[\"C1\",\"C2\"]}", TB(TG_COMPONENT)},
    {"display_value", "\"some value\"", TB(TG_COMPONENT)},
    {"are_pins_interchangeable", "true", TB(TG_COMPONENT)},
    {"capacitance", "-1.5e-3", TB(TG_COMPONENT)},
    {"capacity", "-1.5e-3", TB(TG_COMPONENT)},
    {"channel_type", "\"some value\"", TB(TG_COMPONENT)},
    {"color", "\"some value\"", TB(TG_COMPONENT)},
    {"current", "-1.5e-3", TB(TG_COMPONENT)},
    {"current_rating_amps", "-1.5e-3", TB(TG_COMPONENT)},
    {"display_capacitance", "\"some value\"", TB(TG_COMPONENT)},
    {"display_frequency", "\"some value\"", TB(TG_COMPONENT)},
    {"display_inductance", "\"some value\"", TB(TG_COMPONENT)},
    {"display_load_capacitance", "\"some value\"", TB(TG_COMPONENT)},
    {"display_max_resistance", "\"some value\"", TB(TG_COMPONENT)},
    {"display_resistance", "\"some value\"", TB(TG_COMPONENT)},
    {"duty_cycle", "-1.5e-3", TB(TG_COMPONENT)},
    {"equivalent_series_resistance", "-1.5e-3", TB(TG_COMPONENT)},
    {"fall_time", "-1.5e-3", TB(TG_COMPONENT)},
    {"footprint_variant", "\"some value\"", TB(TG_COMPONENT)},
    {"frequency", "-1.5e-3", TB(TG_COMPONENT)},
    {"gender", "\"some value\"", TB(TG_COMPONENT)},
    {"height", "-1.5e-3", TB(TG_COMPONENT)},
    {"hole_diameter", "-1.5e-3", TB(TG_COMPONENT)},
    {"inductance", "-1.5e-3", TB(TG_COMPONENT)},
    {"load_capacitance", "-1.5e-3", TB(TG_COMPONENT)},
    {"material", "\"some value\"", TB(TG_COMPONENT)},
    {"max_current_rating", "-1.5e-3", TB(TG_COMPONENT)},
    {"max_decoupling_trace_length", "-1.5e-3", TB(TG_COMPONENT)},
    {"max_resistance", "-1.5e-3", TB(TG_COMPONENT)},
    {"max_voltage_rating", "-1.5e-3", TB(TG_COMPONENT)},
    {"mosfet_mode", "\"some value\"", TB(TG_COMPONENT)},
    {"pad_diameter", "-1.5e-3", TB(TG_COMPONENT)},
    {"pad_shape", "\"some value\"", TB(TG_COMPONENT)},
    {"peak_to_peak_current", "-1.5e-3", TB(TG_COMPONENT)},
    {"peak_to_peak_voltage", "-1.5e-3", TB(TG_COMPONENT)},
    {"period", "-1.5e-3", TB(TG_COMPONENT)},
    {"phase", "-1.5e-3", TB(TG_COMPONENT)},
    {"pin_count", "-1.5e-3", TB(TG_COMPONENT)},
    {"pin_variant", "\"some value\"", TB(TG_COMPONENT)},
    {"pulse_delay", "-1.5e-3", TB(TG_COMPONENT)},
    {"pulse_width", "-1.5e-3", TB(TG_COMPONENT)},
    {"resistance", "-1.5e-3", TB(TG_COMPONENT)},
    {"rise_time", "-1.5e-3", TB(TG_COMPONENT)},
    {"standard", "\"some value\"", TB(TG_COMPONENT)},
    {"transistor_type", "\"some value\"", TB(TG_COMPONENT)},
    {"voltage", "-1.5e-3", TB(TG_COMPONENT)},
    {"voltage_rating_volts", "-1.5e-3", TB(TG_COMPONENT)},
    {"wave_shape", "\"some value\"", TB(TG_COMPONENT)},
    {"wavelength", "\"some value\"", TB(TG_COMPONENT)},
    {"width", "-1.5e-3", TB(TG_COMPONENT)},
    {"port_hints", "[\"pin1\",\"A\"]", TB(TG_PORT)},
    {"most_frequently_referenced_by_name", "\"some value\"", TB(TG_PORT)},
    {"is_input", "true", TB(TG_PORT)},
    {"is_output", "true", TB(TG_PORT)},
    {"is_bidirectional", "true", TB(TG_PORT)},
    {"is_passive", "true", TB(TG_PORT)},
    {"can_use_tri_state", "true", TB(TG_PORT)},
    {"is_using_tri_state", "true", TB(TG_PORT)},
    {"can_use_open_collector", "true", TB(TG_PORT)},
    {"is_using_open_collector", "true", TB(TG_PORT)},
    {"can_use_open_emitter", "true", TB(TG_PORT)},
    {"is_using_open_emitter", "true", TB(TG_PORT)},
    {"is_gpio", "true", TB(TG_PORT)},
    {"highlight_color", "\"some value\"", TB(TG_PORT)},
    {"must_be_connected", "true", TB(TG_PORT)},
    {"provides_power", "true", TB(TG_PORT)},
    {"requires_power", "true", TB(TG_PORT)},
    {"provides_ground", "true", TB(TG_PORT)},
    {"requires_ground", "true", TB(TG_PORT)},
    {"provides_voltage", "-1.5e-3", TB(TG_PORT)},
    {"requires_voltage", "-1.5e-3", TB(TG_PORT)},
    {"required_voltage_tolerance", "-1.5e-3", TB(TG_PORT)},
    {"do_not_connect", "true", TB(TG_PORT)},
    {"include_in_board_pinout", "true", TB(TG_PORT)},
    {"can_use_internal_pullup", "true", TB(TG_PORT)},
    {"is_using_internal_pullup", "true", TB(TG_PORT)},
    {"needs_external_pullup", "true", TB(TG_PORT)},
    {"can_use_internal_pulldown", "true", TB(TG_PORT)},
    {"is_using_internal_pulldown", "true", TB(TG_PORT)},
    {"needs_external_pulldown", "true", TB(TG_PORT)},
    {"can_use_open_drain", "true", TB(TG_PORT)},
    {"is_using_open_drain", "true", TB(TG_PORT)},
    {"can_use_push_pull", "true", TB(TG_PORT)},
    {"is_using_push_pull", "true", TB(TG_PORT)},
    {"should_have_decoupling_capacitor", "true", TB(TG_PORT)},
    {"recommended_decoupling_capacitor_capacitance", "-1.5e-3", TB(TG_PORT)},
    {"is_configured_for_i2c_sda", "true", TB(TG_PORT)},
    {"is_configured_for_i2c_scl", "true", TB(TG_PORT)},
    {"is_configured_for_spi_mosi", "true", TB(TG_PORT)},
    {"is_configured_for_spi_miso", "true", TB(TG_PORT)},
    {"is_configured_for_spi_sck", "true", TB(TG_PORT)},
    {"is_configured_for_spi_cs", "true", TB(TG_PORT)},
    {"is_configured_for_uart_tx", "true", TB(TG_PORT)},
    {"is_configured_for_uart_rx", "true", TB(TG_PORT)},
    {"supports_i2c_sda", "true", TB(TG_PORT)},
    {"supports_i2c_scl", "true", TB(TG_PORT)},
    {"supports_spi_mosi", "true", TB(TG_PORT)},
    {"supports_spi_miso", "true", TB(TG_PORT)},
    {"supports_spi_sck", "true", TB(TG_PORT)},
    {"supports_spi_cs", "true", TB(TG_PORT)},
    {"supports_uart_tx", "true", TB(TG_PORT)},
    {"supports_uart_rx", "true", TB(TG_PORT)},
    {"is_power", "true", TB(TG_NET)},
    {"is_ground", "true", TB(TG_NET)},
    {"is_digital_signal", "true", TB(TG_NET)},
    {"is_analog_signal", "true", TB(TG_NET)},
    {"is_positive_voltage_source", "true", TB(TG_NET)},
    {"trace_width", "-1.5e-3", TB(TG_NET)},
    {"min_trace_clearance", "-1.5e-3", TB(TG_NET)},
    {"max_length", "-1.5e-3", TB(TG_TRACE)},
    {"max_via_count", "-1.5e-3", TB(TG_TRACE)},
    {"min_trace_thickness", "-1.5e-3", TB(TG_TRACE)}
};

static const NearMissField near_miss_fields[] = {
    {TG_GROUP, "\"source_groupid\""},
    {TG_GROUP, "\"parent_group_id\""},
    {TG_GROUP, "\"parent_source_group_ids\""},
    {TG_COMPONENT, "\"source_groupid\""},
    {TG_COMPONENT, "\"unitcount\""},
    {TG_COMPONENT, "\"Unit_count\""},
    {TG_COMPONENT, "\"internally_connected_source_port_id\""},
    {TG_COMPONENT, "\"internally_connected_source_port_ids \""},
    {TG_COMPONENT, "\"ftypes\""},
    {TG_COMPONENT, "\"ftype\\u0000\""},
    {TG_PORT, "\"pin_numbers\""},
    {TG_PORT, "\"source_net_ids\""},
    {TG_PORT, "\"do_not_connects\""},
    {TG_NET, "\"member_source_group_id\""},
    {TG_NET, "\"connected_source_port_id\""},
    {TG_TRACE, "\"connected_source_net_id\""},
    {TG_TRACE, "\"connected_source_port_ids2\""},
    {TG_MAPPING, "\"unit\""},
    {TG_MAPPING, "\"unit_mapping\""},
    {TG_UNIT, "\"pin\""},
    {TG_UNIT, "\"units\""},
    {TG_UNIT, "\"name\""},
    {TG_UNIT, "\"unit \""}
};

static const char *const unlisted_names[] = {
    "\"x\"", "\"\"", "\"types\"", "\"Name\"", "\"\\u00e9\"", "\"bad key\"",
    "\"a_field_name_that_is_longer_than_the_sixty_three_byte_key_storage_of_the_importer\""
};

static const char *const unlisted_values[] = {
    "\"text\"", "\"\"", "\"bad \\u00e9 token\"", "1", "-1.5e3", "true",
    "false", "null", "[]", "{}", "[\"p1\",\"p2\"]", "[[\"p1\",\"p2\"]]",
    "{\"type\":\"pcb_x\",\"unit\":[1]}"
};

static const char *const stated_connections[] = {
    "[[\"p1\",\"p2\"]]", "[[\"p1\"]]", "[\"p1\",\"p2\"]", "[[]]", "[{}]",
    "[1]", "[null]", "[false]", "{}", "{\"a\":[]}", "\"\"", "\"p1\"", "0",
    "true", "null"
};

static void append_probe_open(CpText *text, const FieldProbe *probe,
                              FieldTarget target, const char *open)
{
    cp_text_add(text, open);
    if (probe->target == target) {
        cp_text_add(text, probe->before);
    }
}

static void append_probe_close(CpText *text, const FieldProbe *probe,
                               FieldTarget target, const char *close)
{
    if (probe->target == target) {
        cp_text_add(text, probe->after);
    }
    cp_text_add(text, close);
}

static int build_probe_text(TestEnv *env, const FieldProbe *probe, size_t *len)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    append_probe_open(&text, probe, TG_IGNORED, "[{");
    cp_text_add(&text, "\"type\":\"source_board\"");
    append_probe_close(&text, probe, TG_IGNORED, "},{");
    append_probe_open(&text, probe, TG_GROUP, "");
    cp_text_add(&text, "\"type\":\"source_group\",\"source_group_id\":\"g1\",\"name\":\"A\"");
    append_probe_close(&text, probe, TG_GROUP, "},{");
    append_probe_open(&text, probe, TG_COMPONENT, "");
    cp_text_add(&text, "\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"U1\",\"source_group_id\":\"g1\",\"unit_count\":2");
    append_probe_close(&text, probe, TG_COMPONENT, "},{");
    append_probe_open(&text, probe, TG_PORT, "");
    cp_text_add(&text, "\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1");
    append_probe_close(&text, probe, TG_PORT,
        "},{\"type\":\"source_port\",\"source_port_id\":\"p2\",\"source_component_id\":\"c1\",\"pin_number\":2},{");
    append_probe_open(&text, probe, TG_NET, "");
    cp_text_add(&text, "\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\"");
    append_probe_close(&text, probe, TG_NET, "},{");
    append_probe_open(&text, probe, TG_TRACE, "");
    cp_text_add(&text, "\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]");
    append_probe_close(&text, probe, TG_TRACE, "},{");
    append_probe_open(&text, probe, TG_MAPPING, "");
    cp_text_add(&text, "\"type\":\"copperline_unit_mapping\",\"source_component_id\":\"c1\",\"units\":[{\"unit\":1,\"pins\":[1]},{");
    append_probe_open(&text, probe, TG_UNIT, "");
    cp_text_add(&text, "\"unit\":2,\"pins\":[2]");
    append_probe_close(&text, probe, TG_UNIT, "}]");
    append_probe_close(&text, probe, TG_MAPPING, "}]");
    if (text.failed) {
        return fail_text("field probe", "generated input too large");
    }
    *len = text.len;
    return 0;
}

static int expect_probe(TestEnv *env, const FieldProbe *probe,
                        const char *reason, const char *label)
{
    size_t len = 0U;
    if (build_probe_text(env, probe, &len) != 0) {
        return 1;
    }
    if (reason != NULL) {
        RejectCase item = {label, reason, env->input, len};
        return expect_reject(env, &item);
    }
    if (expect_success_text(env, env->input, len, label) != 0) {
        return 1;
    }
    if (graphs_equal(&env->graph_a, &env->graph_b) == 0) {
        return fail_text(label, "an ignored field changed the graph");
    }
    return 0;
}

/* Put one member first and then last in the target object. */
static int expect_member(TestEnv *env, FieldTarget target, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                         const char *value, const char *reason) // NOLINT(bugprone-easily-swappable-parameters)
{
    char before[256];
    char after[256];
    CpText text;
    cp_text_init(&text, before, sizeof before);
    cp_text_add(&text, name);
    cp_text_char(&text, ':');
    cp_text_add(&text, value);
    cp_text_char(&text, ',');
    CpText tail;
    cp_text_init(&tail, after, sizeof after);
    cp_text_char(&tail, ',');
    cp_text_add(&tail, name);
    cp_text_char(&tail, ':');
    cp_text_add(&tail, value);
    if (text.failed || tail.failed) {
        return fail_text(name, "generated member too large");
    }
    const FieldProbe first = {target, before, ""};
    const FieldProbe last = {target, "", after};
    if (expect_probe(env, &first, reason, before) != 0) {
        return 1;
    }
    return expect_probe(env, &last, reason, after);
}

static int check_probe_base(TestEnv *env)
{
    const FieldProbe none = {TG_NONE, "", ""};
    size_t len = 0U;
    if (build_probe_text(env, &none, &len) != 0
        || import_text(env, env->input, len, &env->graph_b,
                       "field probe base") != 0) {
        return 1;
    }
    const CpCircuitGraph *graph = &env->graph_b;
    int p1 = cp_circuit_find_port(graph, "p1");
    int p2 = cp_circuit_find_port(graph, "p2");
    if (graph->component_count != 1U || graph->pin_count != 2U
        || graph->net_count != 1U || graph->net_pin_count != 1U
        || cp_circuit_find_component(graph, "/", "c1") != 0
        || p1 < 0 || p2 < 0 || graph->pins[(size_t)p1].net_index != 0
        || graph->pins[(size_t)p2].net_index != -1
        || graph->pins[(size_t)p1].unit != 1U
        || graph->pins[(size_t)p2].unit != 2U) {
        return fail_text("field probe base", "unexpected graph");
    }
    return 0;
}

/* A listed field imports in its own records and rejects in all others. */
static int permitted_field_case(TestEnv *env, const PermittedField *field)
{
    char name[CP_CIRCUIT_ID_CAP + 2U];
    CpText text;
    cp_text_init(&text, name, sizeof name);
    cp_text_char(&text, '"');
    cp_text_add(&text, field->name);
    cp_text_char(&text, '"');
    if (text.failed) {
        return fail_text(field->name, "generated name too large");
    }
    int failures = 0;
    for (unsigned t = 0U; t <= (unsigned)TG_IGNORED; ++t) {
        bool allowed = (bool)(t == (unsigned)TG_IGNORED
                              || (field->targets & TB(t)) != 0U);
        failures += expect_member(env, (FieldTarget)t, name, field->value,
                                  allowed ? NULL : "unsupported_construct");
    }
    return failures == 0 ? 0 : 1;
}

static int permitted_field_matrix(TestEnv *env)
{
    const size_t count = sizeof permitted_fields / sizeof permitted_fields[0];
    int failures = 0;
    for (size_t i = 0U; i < count; ++i) {
        failures += permitted_field_case(env, &permitted_fields[i]);
    }
    return failures == 0 ? 0 : 1;
}

static int unlisted_field_matrix(TestEnv *env, const char *name,
                                 FieldTarget target)
{
    const size_t count = sizeof unlisted_values / sizeof unlisted_values[0];
    for (size_t v = 0U; v < count; ++v) {
        if (expect_member(env, target, name, unlisted_values[v],
                          "unsupported_construct") != 0
            || expect_member(env, TG_IGNORED, name, unlisted_values[v],
                             NULL) != 0) {
            return 1;
        }
    }
    return 0;
}

static int run_unlisted_field_cases(TestEnv *env)
{
    int failures = check_probe_base(env);
    for (unsigned t = 0U; t <= (unsigned)TG_UNIT; ++t) {
        for (size_t n = 0U;
             n < sizeof unlisted_names / sizeof unlisted_names[0]; ++n) {
            failures += unlisted_field_matrix(env, unlisted_names[n],
                                              (FieldTarget)t);
        }
    }
    for (size_t n = 0U;
         n < sizeof near_miss_fields / sizeof near_miss_fields[0]; ++n) {
        failures += unlisted_field_matrix(env, near_miss_fields[n].name,
                                          near_miss_fields[n].target);
    }
    return failures == 0 ? 0 : 1;
}

static int run_permitted_field_cases(TestEnv *env)
{
    if (check_probe_base(env) != 0 || permitted_field_matrix(env) != 0) {
        return 1;
    }
    for (size_t v = 0U;
         v < sizeof unlisted_values / sizeof unlisted_values[0]; ++v) {
        /* A permitted field is not interpreted, whatever its value type is. */
        if (expect_member(env, TG_COMPONENT, "\"ftype\"", unlisted_values[v],
                          NULL) != 0
            || expect_member(env, TG_PORT, "\"port\\u005fhints\"",
                             unlisted_values[v], NULL) != 0) {
            return 1;
        }
    }
    return 0;
}

typedef struct {
    const char *members; /* The members of the component c1. */
    const char *reason;  /* NULL when the document is valid. */
    const char *expected; /* One line for each statement. */
} StatementCase;

static const StatementCase statement_cases[] = {
    {"\"display_value\":\"10k \xCE\xA9\",\"resistance\":1.0e4,", NULL,
     "resistance::1.0e4\ndisplay_value::10k \xCE\xA9\n"},
    {"\"supplier_part_numbers\":{\"z\":[\"9\",\"1\"],\"a\":[],\"b\":[\"2\"]},"
     "\"manufacturer_part_number\":\"P\\u0041\",", NULL,
     "manufacturer_part_number::PA\nsupplier_part_numbers:b:2\n"
     "supplier_part_numbers:z:9\nsupplier_part_numbers:z:1\n"},
    {"\"resistance\":null,\"supplier_part_numbers\":null,", NULL, ""},
    {"\"supplier_part_numbers\":{},", NULL, ""},
    {"\"voltage_rating_volts\":50,\"ftype\":{\"resistance\":\"x\"},", NULL,
     "voltage_rating_volts::50\n"},
    {"\"resistance\":\"10k\",", "malformed_field", NULL},
    {"\"resistance\":[1],", "malformed_field", NULL},
    {"\"resistance\":true,", "malformed_field", NULL},
    {"\"resistance\":1,\"resistance\":1,", "malformed_field", NULL},
    {"\"display_value\":1,", "malformed_field", NULL},
    {"\"display_value\":\"\",", "malformed_field", NULL},
    {"\"display_value\":\"a\\nb\",", "malformed_field", NULL},
    {"\"display_value\":\"a\\u0000b\",", "malformed_field", NULL},
    {"\"manufacturer_part_number\":{},", "malformed_field", NULL},
    {"\"supplier_part_numbers\":[\"a\"],", "malformed_field", NULL},
    {"\"supplier_part_numbers\":\"a\",", "malformed_field", NULL},
    {"\"supplier_part_numbers\":{\"a\":\"1\"},", "malformed_field", NULL},
    {"\"supplier_part_numbers\":{\"a\":[1]},", "malformed_field", NULL},
    {"\"supplier_part_numbers\":{\"a\":[[\"1\"]]},", "malformed_field", NULL},
    {"\"supplier_part_numbers\":{\"a\":{\"b\":\"1\"}},", "malformed_field", NULL},
    {"\"supplier_part_numbers\":{\"\":[\"1\"]},", "malformed_field", NULL},
    {"\"supplier_part_numbers\":{\"a\":[\"1\"],\"a\":[\"1\"]},",
     "malformed_field", NULL}};

static int statement_case(TestEnv *env, const StatementCase *item)
{
    const FieldProbe probe = {TG_COMPONENT, item->members, ""};
    char actual[512];
    CpText text;
    if (item->reason != NULL) {
        return expect_probe(env, &probe, item->reason, item->members);
    }
    size_t len = 0U;
    if (build_probe_text(env, &probe, &len) != 0
        || import_text(env, env->input, len, &env->graph_a,
                       item->members) != 0) {
        return 1;
    }
    cp_text_init(&text, actual, sizeof actual);
    for (size_t i = 0U; i < env->graph_a.statement_count; ++i) {
        const CpCircuitStatement *s = &env->graph_a.statements[i];
        cp_text_add(&text, cp_circuit_field_name(s->field));
        cp_text_add(&text, ":");
        cp_text_add(&text, s->supplier);
        cp_text_add(&text, ":");
        cp_text_add(&text, s->text);
        cp_text_add(&text, "\n");
    }
    return text.failed || strcmp(actual, item->expected) != 0
        ? fail_text(item->members, actual) : 0;
}

/* More statements than one component can have, and a text at each limit. */
static int statement_limit_case(TestEnv *env, size_t count, size_t length,
                                const char *reason)
{
    static char members[16384];
    char value[160];
    CpText text;
    for (size_t i = 0U; i < length; ++i) {
        value[i] = 'x';
    }
    value[length] = '\0';
    cp_text_init(&text, members, sizeof members);
    cp_text_add(&text, "\"supplier_part_numbers\":{\"a\":[\"");
    for (size_t i = 0U; i < count; ++i) {
        cp_text_add(&text, value);
        cp_text_add(&text, i + 1U < count ? "\",\"" : "\"]},");
    }
    const FieldProbe probe = {TG_COMPONENT, members, ""};
    return text.failed ? fail_text("statement limit", "too large")
        : expect_probe(env, &probe, reason, "statement limit");
}

static int run_statement_cases(TestEnv *env)
{
    int failures = check_probe_base(env);
    for (size_t i = 0U;
         i < sizeof statement_cases / sizeof statement_cases[0]; ++i) {
        failures += statement_case(env, &statement_cases[i]);
    }
    failures += statement_limit_case(env, 64U, 127U, NULL);
    failures += statement_limit_case(env, 65U, 1U, "limit_exceeded");
    failures += statement_limit_case(env, 1U, 128U, "malformed_field");
    return failures == 0 ? 0 : 1;
}

static int run_internal_connection_cases(TestEnv *env)
{
    static const char name[] = "\"internally_connected_source_port_ids\"";
    static const char stated_first[] =
        "\"internally_connected_source_port_ids\":[[\"p1\",\"p2\"]],"
        "\"internally_connected_source_port_ids\":[],";
    int failures = check_probe_base(env);
    failures += expect_member(env, TG_COMPONENT, name, "[]", NULL);
    failures += expect_member(env, TG_COMPONENT, name, "[ \n]", NULL);
    for (size_t v = 0U;
         v < sizeof stated_connections / sizeof stated_connections[0]; ++v) {
        failures += expect_member(env, TG_COMPONENT, name,
                                  stated_connections[v],
                                  "unsupported_construct");
        failures += expect_member(env, TG_IGNORED, name,
                                  stated_connections[v], NULL);
    }
    const FieldProbe repeated = {TG_COMPONENT, stated_first, ""};
    failures += expect_probe(env, &repeated, "unsupported_construct",
                             "repeated internal connection");
    return failures == 0 ? 0 : 1;
}

static const FieldPrecedenceCase field_precedence_cases[] = {
    {"unlisted before builder error", "builder_error",
     {TG_COMPONENT, "\"x\":1,", ",\"error_type\":\"e\""}},
    {"unlisted after builder error", "builder_error",
     {TG_COMPONENT, "\"error_type\":\"e\",", ",\"x\":1"}},
    {"unlisted before bad JSON", "invalid_json",
     {TG_COMPONENT, "\"x\":1,", ",\"ftype\":01"}},
    {"unlisted before bad UTF-8", "invalid_json",
     {TG_COMPONENT, "\"x\":1,", ",\"ftype\":\"\xff\""}},
    {"unlisted before depth limit", "limit_exceeded",
     {TG_COMPONENT, "\"x\":1,",
      ",\"ftype\":[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]"}},
    {"unlisted with conflicting types", "malformed_field",
     {TG_COMPONENT, "\"x\":1,\"type\":\"source_net\",", ""}},
    {"unlisted before wrong-record field", "unsupported_construct",
     {TG_COMPONENT, "\"x\":1,", ",\"pin_number\":1"}},
    {"unlisted after wrong-record field", "unsupported_construct",
     {TG_COMPONENT, "\"pin_number\":1,", ",\"x\":1"}},
    {"unlisted before duplicate field", "unsupported_construct",
     {TG_COMPONENT, "\"x\":1,", ",\"name\":\"U2\""}},
    {"unlisted after bad field value", "unsupported_construct",
     {TG_PORT, "\"name\":\"bad token\",", ",\"x\":1"}},
    {"unlisted unit field after bad unit", "unsupported_construct",
     {TG_UNIT, "\"unit\":\"bad\",", ",\"x\":1"}},
    {"port group identity stays rejected", "malformed_field",
     {TG_PORT, "", ",\"source_group_id\":\"g1\""}}
};

/* An unlisted field wins over the unit limit at each entry position. */
static int unlisted_unit_over_limit_case(TestEnv *env, bool field_first)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    cp_text_add(&text, "[{\"type\":\"copperline_unit_mapping\",\"source_component_id\":\"c1\",\"units\":[");
    cp_text_add(&text, field_first ? "{\"x\":1}," : "");
    append_empty_objects(&text, 33U);
    cp_text_add(&text, field_first ? "]}]" : ",{\"x\":1}]}]");
    if (text.failed) {
        return fail_text("unit limit and field", "generated input too large");
    }
    RejectCase item = {"unit limit and field", "unsupported_construct",
                       env->input, text.len};
    return expect_reject(env, &item);
}

static int run_field_precedence_cases(TestEnv *env)
{
    static const RejectCase no_type = {
        "unlisted without type", "malformed_record", "[{\"x\":1}]", 0U};
    for (size_t i = 0U; i < sizeof field_precedence_cases
         / sizeof field_precedence_cases[0]; ++i) {
        const FieldPrecedenceCase *item = &field_precedence_cases[i];
        if (expect_probe(env, &item->probe, item->reason, item->label) != 0) {
            return 1;
        }
    }
    if (expect_reject(env, &no_type) != 0
        || unlisted_unit_over_limit_case(env, true) != 0
        || unlisted_unit_over_limit_case(env, false) != 0) {
        return 1;
    }
    return 0;
}

/* Subcircuit ownership. Each case runs with its records in the given order and
   in the reverse order. A NULL reason expects an import with c1 at path. */
enum { SUB_RECORDS = 6 };

typedef struct {
    const char *label;
    const char *reason;
    const char *path;
    const char *records[SUB_RECORDS];
} SubcircuitCase;

#define SUB_GROUP(id, name, more) \
    "{\"type\":\"source_group\",\"source_group_id\":\"" id "\",\"name\":\"" name "\"" more "}"
#define SUB_UNDER(id) ",\"parent_source_group_id\":\"" id "\""
#define SUB_ID(id) ",\"subcircuit_id\":\"" id "\""
#define SUB_PARENT_ID(id) ",\"parent_subcircuit_id\":\"" id "\""
#define SUB_COMPONENT(more) \
    "{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"" more "}"
#define SUB_IN(id) ",\"source_group_id\":\"" id "\""
#define SUB_PORT(more) \
    "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1" more "}"
#define SUB_ROOT SUB_GROUP("gr", "root", SUB_ID("s_root") ",\"is_subcircuit\":true")
#define SUB_LEFT SUB_GROUP("gl", "LEFT", SUB_UNDER("gr") SUB_ID("s_left") SUB_PARENT_ID("s_root") ",\"is_subcircuit\":true")
#define SUB_RIGHT SUB_GROUP("gt", "RIGHT", SUB_UNDER("gr") SUB_ID("s_right") SUB_PARENT_ID("s_root") ",\"is_subcircuit\":true")
#define SUB_PLAIN SUB_GROUP("gp", "PLAIN", SUB_UNDER("gl"))
#define SUB_PLAIN_ROOT SUB_GROUP("gr", "root", "")

static const SubcircuitCase subcircuit_cases[] = {
    /* Components. */
    {"component matches its group", NULL, "/LEFT",
     {SUB_ROOT, SUB_LEFT, SUB_RIGHT, SUB_COMPONENT(SUB_IN("gl") SUB_ID("s_left")), SUB_PORT("")}},
    {"component matches the root", NULL, "/",
     {SUB_ROOT, SUB_LEFT, SUB_COMPONENT(SUB_IN("gr") SUB_ID("s_root")), SUB_PORT("")}},
    {"component inherits through a plain group", NULL, "/LEFT/PLAIN",
     {SUB_ROOT, SUB_LEFT, SUB_PLAIN, SUB_COMPONENT(SUB_ID("s_left") SUB_IN("gp")), SUB_PORT("")}},
    {"component states no owner ID", NULL, "/LEFT",
     {SUB_ROOT, SUB_LEFT, SUB_COMPONENT(SUB_IN("gl")), SUB_PORT("")}},
    {"component has null owners", NULL, "/",
     {SUB_ROOT, SUB_LEFT, SUB_COMPONENT(",\"source_group_id\":null,\"subcircuit_id\":null"), SUB_PORT("")}},
    {"component conflicts with its group", "ambiguous_group", NULL,
     {SUB_ROOT, SUB_LEFT, SUB_RIGHT, SUB_COMPONENT(SUB_IN("gl") SUB_ID("s_right")), SUB_PORT("")}},
    {"component states an outer subcircuit", "ambiguous_group", NULL,
     {SUB_ROOT, SUB_LEFT, SUB_COMPONENT(SUB_IN("gl") SUB_ID("s_root")), SUB_PORT("")}},
    {"component states an inner subcircuit", "ambiguous_group", NULL,
     {SUB_ROOT, SUB_LEFT, SUB_COMPONENT(SUB_IN("gr") SUB_ID("s_left")), SUB_PORT("")}},
    {"component conflicts through a plain group", "ambiguous_group", NULL,
     {SUB_ROOT, SUB_LEFT, SUB_RIGHT, SUB_PLAIN, SUB_COMPONENT(SUB_IN("gp") SUB_ID("s_right")), SUB_PORT("")}},
    {"component states an unknown ID", "ambiguous_group", NULL,
     {SUB_ROOT, SUB_LEFT, SUB_COMPONENT(SUB_IN("gl") SUB_ID("s_none")), SUB_PORT("")}},
    {"component ID is not in the chain", "unsupported_construct", NULL,
     {SUB_PLAIN_ROOT, SUB_GROUP("ga", "A", SUB_UNDER("gr")), SUB_GROUP("gl", "LEFT", SUB_UNDER("gr") SUB_ID("s_left")), SUB_COMPONENT(SUB_IN("ga") SUB_ID("s_left")), SUB_PORT("")}},
    {"component has an ID only", "unsupported_construct", NULL,
     {SUB_ROOT, SUB_LEFT, SUB_COMPONENT(SUB_ID("s_left")), SUB_PORT("")}},
    {"component has an ID and a null group", "unsupported_construct", NULL,
     {SUB_ROOT, SUB_LEFT, SUB_COMPONENT(SUB_ID("s_left") ",\"source_group_id\":null"), SUB_PORT("")}},
    {"component has the root ID only", "unsupported_construct", NULL,
     {SUB_ROOT, SUB_COMPONENT(SUB_ID("s_root")), SUB_PORT("")}},
    {"component has an ID and no groups exist", "unsupported_construct", NULL,
     {SUB_COMPONENT(SUB_ID("s_left")), SUB_PORT("")}},
    {"component group is missing", "missing_group", NULL,
     {SUB_ROOT, SUB_LEFT, SUB_COMPONENT(SUB_IN("gx") SUB_ID("s_left")), SUB_PORT("")}},
    /* Groups. */
    {"plain group repeats the inherited ID", NULL, "/LEFT/P",
     {SUB_ROOT, SUB_LEFT, SUB_GROUP("gp", "P", SUB_UNDER("gl") SUB_ID("s_left") SUB_PARENT_ID("s_left")), SUB_COMPONENT(SUB_IN("gp") SUB_ID("s_left")), SUB_PORT("")}},
    {"nested parent skips a plain group", NULL, "/LEFT/PLAIN/IN",
     {SUB_ROOT, SUB_LEFT, SUB_PLAIN, SUB_GROUP("gi", "IN", SUB_UNDER("gp") SUB_ID("s_in") SUB_PARENT_ID("s_left")), SUB_COMPONENT(SUB_IN("gi") SUB_ID("s_in")), SUB_PORT("")}},
    {"root group has null parents", NULL, "/",
     {SUB_GROUP("gr", "root", ",\"parent_source_group_id\":null,\"parent_subcircuit_id\":null" SUB_ID("s_root")), SUB_COMPONENT(SUB_IN("gr") SUB_ID("s_root")), SUB_PORT("")}},
    {"group parent IDs conflict", "ambiguous_group", NULL,
     {SUB_ROOT, SUB_LEFT, SUB_RIGHT, SUB_GROUP("gi", "IN", SUB_UNDER("gl") SUB_ID("s_in") SUB_PARENT_ID("s_right")), SUB_COMPONENT(SUB_IN("gi")), SUB_PORT("")}},
    {"group parent ID skips a level", "ambiguous_group", NULL,
     {SUB_ROOT, SUB_LEFT, SUB_GROUP("gi", "IN", SUB_UNDER("gl") SUB_ID("s_in") SUB_PARENT_ID("s_root")), SUB_COMPONENT(SUB_IN("gi")), SUB_PORT("")}},
    {"group parent ID is its own ID", "ambiguous_group", NULL,
     {SUB_ROOT, SUB_GROUP("gi", "IN", SUB_UNDER("gr") SUB_ID("s_in") SUB_PARENT_ID("s_in")), SUB_COMPONENT(SUB_IN("gi")), SUB_PORT("")}},
    {"group parent ID is unresolved", "unsupported_construct", NULL,
     {SUB_PLAIN_ROOT, SUB_LEFT, SUB_COMPONENT(SUB_IN("gl")), SUB_PORT("")}},
    {"group has a parent ID only", "unsupported_construct", NULL,
     {SUB_GROUP("gl", "LEFT", SUB_ID("s_left") SUB_PARENT_ID("s_root")), SUB_COMPONENT(SUB_IN("gl")), SUB_PORT("")}},
    {"group has a parent ID only beside a root", "unsupported_construct", NULL,
     {SUB_ROOT, SUB_GROUP("gl", "LEFT", SUB_ID("s_left") SUB_PARENT_ID("s_root")), SUB_COMPONENT(SUB_IN("gl")), SUB_PORT("")}},
    {"group has a parent ID and a null parent", "unsupported_construct", NULL,
     {SUB_GROUP("gl", "LEFT", SUB_PARENT_ID("s_root") ",\"parent_source_group_id\":null"), SUB_COMPONENT(SUB_IN("gl")), SUB_PORT("")}},
    {"sibling groups state one ID", "ambiguous_group", NULL,
     {SUB_ROOT, SUB_LEFT, SUB_GROUP("gt", "RIGHT", SUB_UNDER("gr") SUB_ID("s_left")), SUB_COMPONENT(SUB_IN("gt") SUB_ID("s_left")), SUB_PORT("")}},
    {"nested group states an outer ID again", "ambiguous_group", NULL,
     {SUB_ROOT, SUB_LEFT, SUB_GROUP("gi", "IN", SUB_UNDER("gl") SUB_ID("s_root")), SUB_COMPONENT(SUB_IN("gi") SUB_ID("s_root")), SUB_PORT("")}},
    {"group cycle with IDs", "invalid_hierarchy", NULL,
     {SUB_ROOT, SUB_GROUP("ga", "A", SUB_UNDER("gb") SUB_PARENT_ID("s_b")), SUB_GROUP("gb", "B", SUB_UNDER("ga") SUB_ID("s_b")), SUB_COMPONENT(SUB_IN("ga")), SUB_PORT("")}},
    /* Ports. */
    {"port matches a component without an ID", NULL, "/LEFT/PLAIN",
     {SUB_ROOT, SUB_LEFT, SUB_PLAIN, SUB_COMPONENT(SUB_IN("gp")), SUB_PORT(SUB_ID("s_left"))}},
    {"port conflicts with its component", "ambiguous_group", NULL,
     {SUB_ROOT, SUB_LEFT, SUB_RIGHT, SUB_COMPONENT(SUB_IN("gl") SUB_ID("s_left")), SUB_PORT(SUB_ID("s_right"))}},
    {"port component states no group", "unsupported_construct", NULL,
     {SUB_ROOT, SUB_LEFT, SUB_COMPONENT(""), SUB_PORT(SUB_ID("s_left"))}},
    {"port ID is not in the chain", "unsupported_construct", NULL,
     {SUB_PLAIN_ROOT, SUB_COMPONENT(SUB_IN("gr")), SUB_PORT(SUB_ID("s_left"))}},
    {"port component is missing", "missing_component", NULL,
     {SUB_ROOT, SUB_COMPONENT(SUB_IN("gr")), SUB_PORT(""),
      "{\"type\":\"source_port\",\"source_port_id\":\"p2\",\"source_component_id\":\"cx\",\"pin_number\":1,\"subcircuit_id\":\"s_root\"}"}},
    /* Nets and traces have no owner in the graph, so any ID imports. */
    {"net and trace owners are not checked", NULL, "/",
     {SUB_ROOT, SUB_COMPONENT(SUB_IN("gr")), SUB_PORT(""),
      "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"V1\",\"subcircuit_id\":\"s_none\",\"subcircuit_connectivity_map_key\":\"k1\"}",
      "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"],\"subcircuit_id\":\"s_other\"}"}}
};

static int subcircuit_text(TestEnv *env, const SubcircuitCase *item,
                           bool reverse, size_t *len)
{
    CpText text;
    cp_text_init(&text, env->input, sizeof env->input);
    char separator = '[';
    for (size_t i = 0U; i < (size_t)SUB_RECORDS; ++i) {
        const char *record =
            item->records[reverse ? (size_t)SUB_RECORDS - 1U - i : i];
        if (record != NULL) {
            cp_text_char(&text, separator);
            cp_text_add(&text, record);
            separator = ',';
        }
    }
    cp_text_char(&text, ']');
    if (text.failed) {
        return fail_text(item->label, "generated input too large");
    }
    *len = text.len;
    return 0;
}

static int subcircuit_case(TestEnv *env, const SubcircuitCase *item,
                           bool reverse)
{
    size_t len = 0U;
    if (subcircuit_text(env, item, reverse, &len) != 0) {
        return 1;
    }
    if (item->reason != NULL) {
        RejectCase rejected = {item->label, item->reason, env->input, len};
        return expect_reject(env, &rejected);
    }
    if (expect_success_text(env, env->input, len, item->label) != 0) {
        return 1;
    }
    if (env->graph_a.component_count != 1U || env->graph_a.pin_count != 1U
        || cp_circuit_find_component(&env->graph_a, item->path, "c1") != 0) {
        return fail_text(item->label, "unexpected instance path");
    }
    return 0;
}

static int run_subcircuit_owner_cases(TestEnv *env)
{
    int failures = 0;
    for (size_t i = 0U;
         i < sizeof subcircuit_cases / sizeof subcircuit_cases[0]; ++i) {
        failures += subcircuit_case(env, &subcircuit_cases[i], false);
        failures += subcircuit_case(env, &subcircuit_cases[i], true);
    }
    return failures == 0 ? 0 : 1;
}

/* An ID states an owner, so its value is checked in each record that has it. */
static int subcircuit_value_cases(TestEnv *env, const char *name,
                                  FieldTarget target)
{
    static const char *const bad_values[] = {
        "1", "true", "[]", "{}", "[\"s1\"]", "\"\"", "\"bad token\"",
        "\"a/b\"", "\"\\u00e9\""
    };
    int failures = expect_member(env, target, name, "null", NULL);
    for (size_t v = 0U; v < sizeof bad_values / sizeof bad_values[0]; ++v) {
        failures += expect_member(env, target, name, bad_values[v],
                                  "malformed_field");
    }
    failures += expect_member(env, target, name,
        "\"a123456789012345678901234567890123456789012345678901234567890123\"",
        "limit_exceeded");
    return failures;
}

static int run_subcircuit_field_cases(TestEnv *env)
{
    static const char id[] = "\"subcircuit_id\"";
    static const char parent[] = "\"parent_subcircuit_id\"";
    static const FieldProbe repeated[] = {
        {TG_GROUP, "\"subcircuit_id\":\"s1\",", ",\"subcircuit_id\":\"s1\""},
        {TG_NET, "\"subcircuit_id\":\"s1\",", ",\"subcircuit_id\":null"},
        {TG_GROUP, "\"parent_subcircuit_id\":null,",
         ",\"parent_subcircuit_id\":null"}
    };
    static const FieldProbe repeated_ignored = {
        TG_COMPONENT, "\"ftype\":\"a\",", ",\"ftype\":1"};
    int failures = check_probe_base(env);
    for (unsigned t = 0U; t <= (unsigned)TG_TRACE; ++t) {
        failures += subcircuit_value_cases(env, id, (FieldTarget)t);
        if (t != (unsigned)TG_GROUP) {
            failures += expect_member(env, (FieldTarget)t, parent, "null",
                                      "malformed_field");
        }
    }
    failures += subcircuit_value_cases(env, parent, TG_GROUP);
    failures += expect_member(env, TG_GROUP, id, "\"s1\"", NULL);
    failures += expect_member(env, TG_NET, id, "\"s1\"", NULL);
    failures += expect_member(env, TG_TRACE, id, "\"s1\"", NULL);
    failures += expect_member(env, TG_MAPPING, id, "\"s1\"", "malformed_field");
    failures += expect_member(env, TG_UNIT, id, "\"s1\"",
                              "unsupported_construct");
    failures += expect_member(env, TG_IGNORED, id, "1", NULL);
    failures += expect_member(env, TG_IGNORED, parent, "1", NULL);
    for (size_t i = 0U; i < sizeof repeated / sizeof repeated[0]; ++i) {
        failures += expect_probe(env, &repeated[i], "malformed_field",
                                 "repeated subcircuit field");
    }
    failures += expect_probe(env, &repeated_ignored, NULL,
                             "repeated ignored field");
    return failures == 0 ? 0 : 1;
}

#define NUMBERS_HEAD \
    "[{\"type\":\"source_component\",\"source_component_id\":\"u1\",\"name\":\"U1\"}," \
    "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"u1\",\"pin_number\":1}," \
    "{\"type\":\"source_port\",\"source_port_id\":\"p2\",\"source_component_id\":\"u1\",\"pin_number\":2}," \
    "{\"type\":\"source_port\",\"source_port_id\":\"p3\",\"source_component_id\":\"u1\",\"pin_number\":3},"

static const RejectCase number_cases[] = {
    {"numbers repeated text", "ambiguous_port",
     NUMBERS_HEAD "{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\",\"numbers\":[{\"pin_number\":1,\"number\":\"A1\"},{\"pin_number\":2,\"number\":\"B1\"},{\"pin_number\":3,\"number\":\"A1\"}]}]", 0U},
    {"numbers missing pin", "missing_pin_number",
     NUMBERS_HEAD "{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\",\"numbers\":[{\"pin_number\":1,\"number\":\"A10\"},{\"pin_number\":2,\"number\":\"B1\"}]}]", 0U},
    {"numbers empty", "missing_pin_number",
     NUMBERS_HEAD "{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\",\"numbers\":[]}]", 0U},
    {"numbers unknown pin", "ambiguous_pin_number",
     NUMBERS_HEAD "{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\",\"numbers\":[{\"pin_number\":1,\"number\":\"A10\"},{\"pin_number\":2,\"number\":\"B1\"},{\"pin_number\":3,\"number\":\"A2\"},{\"pin_number\":4,\"number\":\"C1\"}]}]", 0U},
    {"numbers pin twice", "ambiguous_pin_number",
     NUMBERS_HEAD "{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\",\"numbers\":[{\"pin_number\":1,\"number\":\"A10\"},{\"pin_number\":2,\"number\":\"B1\"},{\"pin_number\":3,\"number\":\"A2\"},{\"pin_number\":1,\"number\":\"C1\"}]}]", 0U},
    {"numbers second record", "duplicate_identity",
     NUMBERS_HEAD "{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\",\"numbers\":[{\"pin_number\":1,\"number\":\"A10\"},{\"pin_number\":2,\"number\":\"B1\"},{\"pin_number\":3,\"number\":\"A2\"}]},{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\",\"numbers\":[{\"pin_number\":1,\"number\":\"A10\"},{\"pin_number\":2,\"number\":\"B1\"},{\"pin_number\":3,\"number\":\"A2\"}]}]", 0U},
    {"numbers unknown component", "missing_component",
     NUMBERS_HEAD "{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u9\",\"numbers\":[{\"pin_number\":1,\"number\":\"A10\"},{\"pin_number\":2,\"number\":\"B1\"},{\"pin_number\":3,\"number\":\"A2\"}]}]", 0U},
    {"numbers without component", "malformed_field",
     NUMBERS_HEAD "{\"type\":\"copperline_pin_numbers\",\"numbers\":[{\"pin_number\":1,\"number\":\"A10\"},{\"pin_number\":2,\"number\":\"B1\"},{\"pin_number\":3,\"number\":\"A2\"}]}]", 0U},
    {"numbers without entries", "malformed_field",
     NUMBERS_HEAD "{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\"}]", 0U},
    {"numbers not an array", "malformed_field",
     NUMBERS_HEAD "{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\",\"numbers\":{}}]", 0U},
    {"numbers scalar", "malformed_field",
     NUMBERS_HEAD "{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\",\"numbers\":1}]", 0U},
    {"numbers entry scalar", "malformed_field",
     NUMBERS_HEAD "{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\",\"numbers\":[\"A1\"]}]", 0U},
    {"numbers entry array", "malformed_field",
     NUMBERS_HEAD "{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\",\"numbers\":[[\"A1\"]]}]", 0U},
    {"numbers entry without number", "malformed_field",
     NUMBERS_HEAD "{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\",\"numbers\":[{\"pin_number\":1}]}]", 0U},
    {"numbers entry without pin", "malformed_field",
     NUMBERS_HEAD "{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\",\"numbers\":[{\"number\":\"A1\"}]}]", 0U},
    {"numbers entry repeated field", "malformed_field",
     NUMBERS_HEAD "{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\",\"numbers\":[{\"pin_number\":1,\"number\":\"A1\",\"number\":\"A2\"}]}]", 0U},
    {"numbers entry unlisted field", "unsupported_construct",
     NUMBERS_HEAD "{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\",\"numbers\":[{\"pin_number\":1,\"number\":\"A1\",\"pad\":\"A1\"}]}]", 0U},
    {"numbers entry container", "malformed_field",
     NUMBERS_HEAD "{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\",\"numbers\":[{\"pin_number\":1,\"number\":[\"A1\"]}]}]", 0U},
    {"numbers entry number value", "malformed_field",
     NUMBERS_HEAD "{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\",\"numbers\":[{\"pin_number\":1,\"number\":1}]}]", 0U},
    {"numbers entry null", "malformed_field",
     NUMBERS_HEAD "{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\",\"numbers\":[{\"pin_number\":1,\"number\":null}]}]", 0U},
    {"numbers entry text pin", "malformed_field",
     NUMBERS_HEAD "{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\",\"numbers\":[{\"pin_number\":\"1\",\"number\":\"A1\"}]}]", 0U},
    {"numbers entry pin zero", "malformed_number",
     NUMBERS_HEAD "{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\",\"numbers\":[{\"pin_number\":0,\"number\":\"A1\"}]}]", 0U},
    {"numbers entry pin over limit", "malformed_number",
     NUMBERS_HEAD "{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\",\"numbers\":[{\"pin_number\":10000,\"number\":\"A1\"}]}]", 0U},
    {"numbers entry empty text", "malformed_field",
     NUMBERS_HEAD "{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\",\"numbers\":[{\"pin_number\":1,\"number\":\"\"}]}]", 0U},
    {"numbers entry blank", "malformed_field",
     NUMBERS_HEAD "{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\",\"numbers\":[{\"pin_number\":1,\"number\":\"A 1\"}]}]", 0U},
    {"numbers entry comma", "malformed_field",
     NUMBERS_HEAD "{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\",\"numbers\":[{\"pin_number\":1,\"number\":\"A,1\"}]}]", 0U},
    {"numbers entry bracket", "malformed_field",
     NUMBERS_HEAD "{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\",\"numbers\":[{\"pin_number\":1,\"number\":\"[A1]\"}]}]", 0U},
    {"numbers entry quotation mark", "malformed_field",
     NUMBERS_HEAD "{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\",\"numbers\":[{\"pin_number\":1,\"number\":\"A\\\"\"}]}]", 0U},
    {"numbers entry non-ASCII", "malformed_field",
     NUMBERS_HEAD "{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\",\"numbers\":[{\"pin_number\":1,\"number\":\"\xCE\xA9""\"}]}]", 0U},
    {"numbers entry zero byte", "malformed_field",
     NUMBERS_HEAD "{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\",\"numbers\":[{\"pin_number\":1,\"number\":\"A\\u0000B\"}]}]", 0U},
    {"numbers entry over limit", "limit_exceeded",
     NUMBERS_HEAD "{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\",\"numbers\":[{\"pin_number\":1,\"number\":\"A123456789012345\"}]}]", 0U},
    {"numbers field on a component", "malformed_field",
     NUMBERS_HEAD "{\"type\":\"source_component\",\"source_component_id\":\"u2\",\"name\":\"U2\",\"numbers\":[]}]", 0U},
    {"text pin_number", "malformed_field",
     NUMBERS_HEAD "{\"type\":\"source_port\",\"source_port_id\":\"p4\",\"source_component_id\":\"u1\",\"pin_number\":\"A1\"}]", 0U}
};

static int check_numbers(const CpCircuitGraph *graph, const char *label)
{
    static const char *const texts[3] = {"A2", "A10", "B1"};
    static const unsigned pins[3] = {3U, 1U, 2U};
    if (graph->pin_count != 3U || !graph->components[0].stated_numbers) {
        return fail_text(label, "unexpected graph");
    }
    for (size_t i = 0U; i < 3U; ++i) {
        if (strcmp(graph->pins[i].number, texts[i]) != 0
            || graph->pins[i].pin_number != pins[i]) {
            return fail_text(label, "A2 is not before A10");
        }
    }
    if (cp_circuit_find_pin(graph, "/", "u1", 1U) != 1
        || graph->net_pins[0] != 0U || graph->net_pins[1] != 1U) {
        return fail_text(label, "the pins of the net moved");
    }
    return 0;
}

/* The record names the pins, before or after the records that it needs. A
 * component without the record has the decimal texts. */
static int run_number_cases(TestEnv *env)
{
    static const char net[] =
        "{\"type\":\"source_net\",\"source_net_id\":\"n1\",\"name\":\"N\"},"
        "{\"type\":\"source_trace\",\"source_trace_id\":\"t1\",\"connected_source_port_ids\":[\"p1\"],\"connected_source_net_ids\":[\"n1\"]},"
        "{\"type\":\"source_trace\",\"source_trace_id\":\"t2\",\"connected_source_port_ids\":[\"p3\"],\"connected_source_net_ids\":[\"n1\"]}";
    static const char record[] = "{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\",\"numbers\":[{\"pin_number\":1,\"number\":\"A10\"},{\"pin_number\":2,\"number\":\"B1\"},{\"pin_number\":3,\"number\":\"A2\"}]}";
    const size_t count = sizeof number_cases / sizeof number_cases[0];
    for (unsigned first = 0U; first < 2U; ++first) {
        CpText text;
        cp_text_init(&text, env->input, sizeof env->input);
        cp_text_char(&text, '[');
        cp_text_add(&text, first == 0U ? "" : record);
        cp_text_add(&text, first == 0U ? "" : ",");
        cp_text_add(&text, &NUMBERS_HEAD[1]);
        cp_text_add(&text, net);
        cp_text_add(&text, first == 0U ? "," : "");
        cp_text_add(&text, first == 0U ? record : "");
        cp_text_char(&text, ']');
        if (text.failed
            || expect_success_text(env, env->input, text.len, "numbers") != 0
            || check_numbers(&env->graph_a, "numbers") != 0) {
            return 1;
        }
    }
    static const char plain[] = NUMBERS_HEAD
        "{\"type\":\"source_board\"}]";
    if (expect_success_text(env, plain, sizeof plain - 1U, "decimal") != 0
        || env->graph_a.components[0].stated_numbers
        || strcmp(env->graph_a.pins[2].number, "3") != 0) {
        return fail_text("decimal numbers", "unexpected graph");
    }
    return reject_sequence(env, number_cases, count);
}

/* 2048 names of one component, and one name more. */
static int run_number_limits(TestEnv *env)
{
    for (unsigned extra = 0U; extra < 2U; ++extra) {
        const unsigned pins = (unsigned)CP_CIRCUIT_MAX_PINS;
        CpText text;
        cp_text_init(&text, env->input, sizeof env->input);
        cp_text_add(&text, "[{\"type\":\"source_component\",\"source_component_id\":\"u1\",\"name\":\"U1\"}");
        for (unsigned i = 1U; i <= pins; ++i) {
            append_unit_port(&text, i);
        }
        cp_text_add(&text, ",{\"type\":\"copperline_pin_numbers\",\"source_component_id\":\"u1\",\"numbers\":[");
        for (unsigned i = 1U; i <= pins + extra; ++i) {
            cp_text_add(&text, i > 1U ? ",{\"pin_number\":" : "{\"pin_number\":");
            cp_text_uint(&text, (unsigned long long)i);
            cp_text_add(&text, ",\"number\":\"A");
            cp_text_uint(&text, (unsigned long long)(pins + 1U - i));
            cp_text_add(&text, "\"}");
        }
        cp_text_add(&text, "]}]");
        if (text.failed) {
            return fail_text("numbers limit", "generated input too large");
        }
        if (extra == 1U) {
            const RejectCase over = {"numbers over limit", "limit_exceeded",
                                     env->input, text.len};
            return reject_sequence(env, &over, 1U);
        }
        if (expect_success_text(env, env->input, text.len, "numbers limit") != 0
            || strcmp(env->graph_a.pins[0].number, "A1") != 0
            || env->graph_a.pins[0].pin_number != pins) {
            return fail_text("numbers limit", "unexpected order");
        }
    }
    return 0;
}

typedef int (*EnvGroupRunner)(TestEnv *env);

static int run_env_groups(TestEnv *env, int *checks)
{
    static const EnvGroupRunner groups[] = {
        run_open_pin_control,
        run_group_name_cases,
        run_reject_core_cases,
        run_reject_mapping_cases,
        run_limit_cases,
        run_name_and_group_control,
        run_record_scope_cases,
        run_array_identifier_cases,
        run_boundary_controls,
        run_extended_boundaries,
        run_builder_encoding_cases,
        run_precedence_cases,
        run_type_classification_cases,
        run_required_identity_cases,
        run_null_storage_cases,
        run_unlisted_field_cases,
        run_permitted_field_cases,
        run_statement_cases,
        run_internal_connection_cases,
        run_field_precedence_cases,
        run_subcircuit_owner_cases,
        run_subcircuit_field_cases,
        run_number_cases,
        run_number_limits
    };
    int failures = 0;
    for (size_t i = 0U; i < sizeof groups / sizeof groups[0]; ++i) {
        failures += groups[i](env);
        (*checks)++;
    }
    return failures;
}

static int report_summary(int checks)
{
    char summary[64];
    CpText text;
    cp_text_init(&text, summary, sizeof summary);
    cp_text_add(&text, "PASS Circuit JSON focused tests (");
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
    int failures = 0;
    int checks = 0;
    failures += run_ac1_known_fixture(&env, dir); checks++;
    failures += run_ac2_repeated_instances(&env, dir); checks++;
    failures += run_ac3_multi_unit(&env, dir); checks++;
    failures += run_env_groups(&env, &checks);
    failures += run_populated_failure_cases(&env, dir); checks++;
    failures += run_no_partial_graph(&env, dir); checks++;
    if (failures != 0) {
        if (fputs("FAIL Circuit JSON focused tests\n", stderr) == EOF) {
            return 1;
        }
        return 1;
    }
    return report_summary(checks);
}
