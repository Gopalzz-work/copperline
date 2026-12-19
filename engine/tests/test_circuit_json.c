#include <stdio.h>
#include <string.h>
#include "../src/circuit.h"
#include "../src/cp_limits.h"
#include "../src/status.h"
#include "../src/text.h"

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

int main(int argc, char **argv)
{
    static TestEnv env;
    if (argc > 2) {
        return fail_text("usage", "pass the fixture directory only");
    }
    const char *dir = argc == 2 ? argv[1] : "fixtures/circuit-json";
    int failures = 0;
    failures += run_ac1_known_fixture(&env, dir);
    if (failures != 0) {
        if (fputs("FAIL Circuit JSON focused tests\n", stderr) == EOF) {
            return 1;
        }
        return 1;
    }
    if (fputs("PASS Circuit JSON focused tests (AC1)\n", stdout) == EOF) {
        return 1;
    }
    return 0;
}
