#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../src/spice_deck.h"
#include "../src/text.h"

/* A divider R1 and R2 with C1, and a follower U1 behind it. Each negative test
 * changes one text of a valid bench. */
static int failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpJsonTree tree; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpBench bench; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSnapshot snapshot; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSpiceLibrary library; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpDeckCircuit circuit; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSimReport report; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpRequirementSet set; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpError error; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char source[65536]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char deck[65536]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char other[65536]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static const char model_text[] =
    ".subckt follower inp inn out vee vcc\n"
    "e1 out 0 inp inn 1e5\n"
    "r1 inp inn 1e9\n"
    ".ends\n"
    ".model dio d(is=1e-14)\n"
    ".model bip npn(bf=100)\n";

static const char valid[] =
    "{\"schema\":\"copperline.circuit-bench.v1\",\"revision\":\"A\","
    "\"ground\":\"J1.2\",\"assumptions\":[\"The supply is ideal.\"],"
    "\"models\":[{\"id\":\"amp\",\"file\":\"amp.lib\","
    "\"hash\":\"fnv1a64:0123456789abcdef\",\"revision\":\"1\"}],"
    "\"parts\":["
    "{\"reference\":\"R1\",\"path\":\"/a/1\",\"kind\":\"resistor\",\"tolerance_percent\":1},"
    "{\"reference\":\"R2\",\"path\":\"/a/2\",\"kind\":\"resistor\",\"tolerance_percent\":0.5},"
    "{\"reference\":\"C1\",\"path\":\"/a/3\",\"kind\":\"capacitor\"},"
    "{\"reference\":\"U1\",\"path\":\"/a/5\",\"kind\":\"subcircuit\",\"model\":\"amp\",\"name\":\"Follower\",\"terminals\":["
    "{\"pin\":\"1\",\"function\":\"OUT\",\"terminal\":\"OUT\"},"
    "{\"pin\":\"2\",\"function\":\"-\",\"terminal\":\"INN\"},"
    "{\"pin\":\"3\",\"function\":\"+\",\"terminal\":\"INP\"},"
    "{\"pin\":\"4\",\"function\":\"V-\",\"terminal\":\"VEE\"},"
    "{\"pin\":\"5\",\"function\":\"V+\",\"terminal\":\"VCC\"},"
    "{\"pin\":\"8\",\"function\":\"NC\",\"terminal\":null}]},"
    "{\"reference\":\"J1\",\"path\":\"/a/6\",\"kind\":\"omitted\",\"reason\":\"A connector.\"},"
    "{\"reference\":\"R9\",\"path\":\"/a/9\",\"kind\":\"resistor\"}],"
    "\"tests\":["
    "{\"id\":\"dc\",\"requirement\":\"DIV-01\",\"method\":\"ngspice:dc\","
    "\"analysis\":{\"type\":\"operating_point\"},"
    "\"temperature\":{\"condition\":\"ambient\"},"
    "\"stimuli\":[{\"name\":\"vin\",\"kind\":\"voltage_source\",\"plus\":\"J1.1\",\"minus\":\"ground\",\"value\":{\"condition\":\"input\"}},"
    "{\"name\":\"load\",\"kind\":\"current_load\",\"plus\":\"J1.3\",\"minus\":\"ground\",\"value\":{\"value\":1.5,\"unit\":\"mA\"}}],"
    "\"vary\":[\"R1\",\"R2\"],"
    "\"measure\":{\"function\":\"value\",\"voltage\":{\"plus\":\"J1.3\",\"minus\":\"ground\"}}},"
    "{\"id\":\"rise\",\"requirement\":\"DIV-02\",\"method\":\"ngspice:rise\",\"operating_points\":[\"nominal\"],"
    "\"analysis\":{\"type\":\"transient\",\"stop\":{\"value\":10,\"unit\":\"ms\"},\"step\":{\"value\":10,\"unit\":\"us\"}},"
    "\"stimuli\":[{\"name\":\"vin\",\"kind\":\"voltage_source\",\"plus\":\"J1.1\",\"minus\":\"J1.2\",\"value\":{\"condition\":\"input\"},"
    "\"step\":{\"from\":{\"value\":0,\"unit\":\"V\"},\"delay\":{\"value\":1,\"unit\":\"ms\"},\"rise\":{\"value\":1,\"unit\":\"us\"}}}],"
    "\"measure\":{\"function\":\"time_to\",\"level\":{\"value\":2,\"unit\":\"V\"},\"edge\":\"rising\",\"start\":{\"value\":1,\"unit\":\"ms\"},\"voltage\":{\"plus\":\"R1.2\",\"minus\":\"R2.2\"}}},"
    "{\"id\":\"corner\",\"requirement\":\"DIV-03\",\"method\":\"ngspice:ac\","
    "\"analysis\":{\"type\":\"ac\",\"start\":{\"value\":1,\"unit\":\"Hz\"},\"stop\":{\"value\":100,\"unit\":\"kHz\"},\"points_per_decade\":20},"
    "\"stimuli\":[{\"name\":\"vin\",\"kind\":\"voltage_source\",\"plus\":\"J1.1\",\"minus\":\"ground\",\"value\":{\"condition\":\"input\"},\"ac\":{\"value\":1,\"unit\":\"V\"}}],"
    "\"measure\":{\"function\":\"crossing_frequency\",\"level\":{\"value\":353.553,\"unit\":\"mV\"},\"edge\":\"falling\",\"voltage\":{\"plus\":\"R1.2\",\"minus\":\"R1.1\"}}},"
    "{\"id\":\"supply\",\"requirement\":\"DIV-04\",\"method\":\"ngspice:supply\","
    "\"analysis\":{\"type\":\"operating_point\"},"
    "\"stimuli\":[{\"name\":\"vin\",\"kind\":\"voltage_source\",\"plus\":\"J1.1\",\"minus\":\"ground\",\"value\":{\"condition\":\"input\"}}],"
    "\"measure\":{\"function\":\"value\",\"current\":\"vin\"}}]}";

static void check(bool condition, const char *label, const char *detail)
{
    if (!condition) {
        failures++;
        if (fprintf(stderr, "FAIL %s: %s\n", label, detail) < 0) {
            failures++;
        }
    }
}

/* Design */

static size_t add_net(const char *name)
{
    CpSnapNet *net = cp_snap_add_net(&snapshot);
    if (net != NULL) {
        net->name = cp_snap_store(&snapshot, name);
    }
    return snapshot.net_count - 1U;
}

static void add_part(const char *reference, const char *path, const char *value) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpSnapComponent *part = cp_snap_add_component(&snapshot);
    CpSnapUnit *unit = cp_snap_add_unit(&snapshot);
    if (part != NULL && unit != NULL) {
        part->reference = cp_snap_store(&snapshot, reference);
        part->value = cp_snap_store(&snapshot, value);
        part->fitted = true;
        unit->path = cp_snap_store(&snapshot, path);
        unit->number = 1U;
    }
}

static void add_pin(const char *number, const char *function, size_t net) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpSnapPin *pin = cp_snap_add_pin(&snapshot);
    if (pin != NULL) {
        pin->component = snapshot.component_count - 1U;
        pin->net = net;
        pin->number = cp_snap_store(&snapshot, number);
        pin->function = cp_snap_store(&snapshot, function);
        snapshot.nets[net].pins++;
    }
}

static void two_pins(const char *reference, const char *path, const char *value, // NOLINT(bugprone-easily-swappable-parameters)
                     size_t one, size_t two)
{
    add_part(reference, path, value);
    add_pin("1", "", one);
    add_pin("2", "", two);
}

enum { NET_IN = 0, NET_GROUND = 1, NET_OUT = 2, NET_AMP = 3, NET_OPEN = 4 };

/* KiCad writes the function with the number of the pin. */
static void make_design(void)
{
    cp_snap_reset(&snapshot);
    (void)add_net("/IN");
    (void)add_net("GND");
    (void)add_net("/OUT");
    (void)add_net("/AMP");
    (void)add_net("unconnected-(U1-NC-Pad8)");
    two_pins("R1", "/a/1", "10k", NET_IN, NET_OUT);
    two_pins("R2", "/a/2", "4k7", NET_OUT, NET_GROUND);
    two_pins("C1", "/a/3", "100n/50V", NET_OUT, NET_GROUND);
    add_part("U1", "/a/5", "AMP");
    add_pin("1", "OUT_1", NET_AMP);
    add_pin("2", "-_2", NET_AMP);
    add_pin("3", "+_3", NET_OUT);
    add_pin("4", "V-_4", NET_GROUND);
    add_pin("5", "V+_5", NET_IN);
    add_pin("8", "NC", NET_OPEN);
    add_part("J1", "/a/6", "CONN");
    add_pin("1", "Pin_1", NET_IN);
    add_pin("2", "Pin_2", NET_GROUND);
    add_pin("3", "Pin_3", NET_AMP);
    two_pins("R9", "/a/9", "1k", NET_OUT, NET_GROUND);
    snapshot.components[5].fitted = false;
}

static void define(const char *name, CpSpiceType type, size_t count) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpSpiceDefinition *d = &library.definitions[library.definition_count];
    (void)cp_copy(d->name, sizeof d->name, name);
    d->type = type;
    d->first_terminal = 0U;
    d->terminal_count = count;
    library.definition_count++;
}

static void make_library(void)
{
    static const char *const names[] = {"inp", "inn", "out", "vee", "vcc"};
    cp_zero_bytes(&library, sizeof library);
    for (size_t i = 0U; i < 5U; ++i) {
        (void)cp_copy(library.terminals[i], sizeof library.terminals[i],
                      names[i]);
    }
    library.terminal_count = 5U;
    define("follower", CP_SPICE_SUBCIRCUIT, 5U);
    define("dio", CP_SPICE_DIODE, 0U);
    define("bip", CP_SPICE_NPN, 0U);
    (void)cp_copy(library.text, sizeof library.text, model_text);
    library.length = sizeof model_text - 1U;
}

/* Requirements */

static void add_condition(CpOperatingCase *item, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                          int64_t min, int64_t max, CpUnit unit) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpCondition *c = &item->conditions[item->condition_count];
    item->condition_count++;
    (void)cp_copy(c->name, sizeof c->name, name);
    c->kind = CP_CONDITION_QUANTITY;
    c->min = (CpQuantity){min * INT64_C(1000000), unit};
    c->max = (CpQuantity){max * INT64_C(1000000), unit};
}

static CpRequirement *add_requirement(const char *id, const char *method, // NOLINT(bugprone-easily-swappable-parameters)
                                      CpMeasurement measurement, CpUnit unit)
{
    CpRequirement *r = &set.requirements[set.requirement_count];
    set.requirement_count++;
    cp_requirement_init(r);
    (void)cp_copy(r->id, sizeof r->id, id);
    r->measurement = measurement;
    r->limits.has_max = true;
    r->limits.max = (CpQuantity){INT64_C(5000000), unit};
    r->case_count = 1U;
    r->cases[0].point = CP_OPERATING_NOMINAL;
    add_condition(&r->cases[0], "input", 5, 5, CP_UNIT_V);
    r->verification_count = 1U;
    (void)cp_copy(r->verifications[0].name, sizeof r->verifications[0].name,
                  method);
    r->verifications[0].kind = CP_VERIFICATION_SIMULATION;
    return r;
}

static void make_requirements(void)
{
    cp_requirement_set_init(&set);
    CpRequirement *r = add_requirement("DIV-01", "ngspice:dc",
                                       CP_MEASUREMENT_VOLTAGE, CP_UNIT_V);
    add_condition(&r->cases[0], "ambient", 25, 25, CP_UNIT_DEGC);
    r->case_count = 2U;
    r->cases[1].point = CP_OPERATING_WORST_CASE;
    add_condition(&r->cases[1], "input", 4, 6, CP_UNIT_V);
    add_condition(&r->cases[1], "ambient", -40, 85, CP_UNIT_DEGC);
    r = add_requirement("DIV-02", "ngspice:rise", CP_MEASUREMENT_TIME,
                        CP_UNIT_MS);
    /* The test uses only the point nominal, which does not have this one. */
    r->case_count = 2U;
    r->cases[1].point = CP_OPERATING_WORST_CASE;
    add_condition(&r->cases[1], "input", 4, 6, CP_UNIT_V);
    add_condition(&r->cases[1], "sag", 1, 2, CP_UNIT_V);
    (void)add_requirement("DIV-03", "ngspice:ac", CP_MEASUREMENT_FREQUENCY,
                          CP_UNIT_KHZ);
    (void)add_requirement("DIV-04", "ngspice:supply", CP_MEASUREMENT_CURRENT,
                          CP_UNIT_MA);
}

/* Steps */

/* Replace each occurrence of from in the valid bench. */
static bool replace(const char *from, const char *to) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t used = 0U;
    size_t found = 0U;
    const size_t length = strlen(from);
    for (const char *at = valid; *at != '\0' && used + 512U < sizeof source;) {
        if (length > 0U && found == 0U && strncmp(at, from, length) == 0) {
            (void)cp_copy(&source[used], sizeof source - used, to);
            used += strlen(to);
            at += length;
            found++;
            continue;
        }
        source[used] = *at;
        used++;
        at++;
    }
    source[used] = '\0';
    return (bool)(length == 0U || found == 1U);
}

static bool read_source(void)
{
    cp_error_clear(&error);
    return cp_bench_read(source, strlen(source), &tree, &bench, &error);
}

static bool read_changed(const char *from, const char *to) // NOLINT(bugprone-easily-swappable-parameters)
{
    check(replace(from, to), "fixture", from);
    return read_source();
}

static bool bind(void)
{
    cp_error_clear(&error);
    cp_sim_report_reset(&report, "simulate_circuit", "ngspice");
    return cp_deck_bind(&bench, &snapshot, &library, &circuit, &report, &error);
}

static bool bind_changed(const char *from, const char *to) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (!read_changed(from, to)) {
        check(false, from, error.message);
        return false;
    }
    return bind();
}

static bool add_test(size_t index)
{
    const CpBenchTest *t = &bench.tests[index];
    CpSimTolerance tolerances[CP_SIM_MAX_TOLERANCES];
    for (size_t i = 0U; i < t->tolerance_count; ++i) {
        if (!cp_deck_tolerance(&bench, &circuit, t->tolerances[i],
                               &tolerances[i])) {
            return false;
        }
    }
    const CpSimTestRequest request = {
        t->id, cp_bench_requirement(&set, t->requirement), t->method, t->points,
        tolerances, t->tolerance_count};
    return cp_sim_add_test(&report, &request, &error);
}

static bool write_deck(size_t test, size_t run)
{
    size_t length = 0U;
    const bool good = cp_deck_write(&bench, &circuit, &library,
        &bench.tests[test], &report.runs[run], deck, sizeof deck, &length,
        &error);
    return (bool)(good && length == strlen(deck));
}

static bool has_line(const char *line)
{
    char text[512];
    CpText out;
    cp_text_init(&out, text, sizeof text);
    cp_text_char(&out, '\n');
    cp_text_add(&out, line);
    cp_text_char(&out, '\n');
    return (bool)(!out.failed && strstr(deck, text) != NULL);
}

static void check_line(const char *line)
{
    check(has_line(line), line, deck);
}

static bool add_all(void)
{
    for (size_t i = 0U; i < bench.test_count; ++i) {
        if (!add_test(i)) {
            return false;
        }
    }
    return true;
}

static void start(void)
{
    make_design();
    make_library();
    make_requirements();
    check((bool)(read_changed("", "") && cp_bench_check(&bench, &set, &error)
                 && bind() && add_all()), "valid", error.message);
}

/* Tests */

static void test_valid(void)
{
    start();
    check((bool)(bench.part_count == 6U && bench.test_count == 4U
                 && bench.terminal_count == 6U && bench.model_count == 1U
                 && bench.parts[0].tolerance == 10000U
                 && bench.parts[1].tolerance == 5000U
                 && bench.tests[1].points == 1U
                 && bench.tests[2].per_decade == 20U), "valid", "members");
    check((bool)(circuit.problem[0] == '\0' && circuit.ground == NET_GROUND
                 && !circuit.parts[4].used && !circuit.parts[5].used
                 && report.port_count == 11U), "valid", circuit.problem);
    /* The nominal case has one run, and the worst case has two conditions and
     * two tolerances. */
    check((bool)(report.tests[0].run_count == 17U), "valid", "corners");
}

static void test_members(void)
{
    static const struct {
        const char *from;
        const char *to;
        const char *reason;
        const char *path;
    } cases[] = {
        {"\"revision\":\"A\"", "\"revision\":\"A\",\"extra\":1", "unknown_member", "extra"},
        {"\"tolerance_percent\":1}", "\"tolerance\":1}", "unknown_member", "parts[0].tolerance"},
        {"\"kind\":\"capacitor\"", "\"kind\":\"capacitor\",\"model\":\"amp\"", "unknown_member", "parts[2].model"},
        {"\"unit\":\"mA\"", "\"unit\":\"mA\",\"x\":1", "unknown_member", "tests[0].stimuli[1].value.x"},
        {"{\"condition\":\"ambient\"}", "{\"condition\":\"ambient\",\"value\":1}", "unknown_member", "tests[0].temperature.value"},
        {"\"type\":\"operating_point\"", "\"type\":\"operating_point\",\"stop\":1", "unknown_member", "tests[0].analysis.stop"},
        {"\"function\":\"value\",\"voltage\"", "\"function\":\"value\",\"edge\":\"rising\",\"voltage\"", "unknown_member", "tests[0].measure"},
        {"\"revision\":\"A\",", "", "missing_member", "document"},
        {"\"path\":\"/a/3\",", "", "missing_member", "parts[2]"},
        {",\"reason\":\"A connector.\"", "", "missing_member", "parts[4]"},
        {"\"hash\":\"fnv1a64:0123456789abcdef\",", "", "missing_member", "models[0]"},
        {"\"method\":\"ngspice:dc\",", "", "missing_member", "tests[0]"},
        {",\"minus\":\"R2.2\"", "", "missing_member", "tests[1].measure.voltage"},
        {"\"edge\":\"rising\",", "", "missing_member", "tests[1].measure"},
        {"\"function\":\"value\",\"voltage\":{\"plus\":\"J1.3\",\"minus\":\"ground\"}", "\"function\":\"value\"", "missing_member", "tests[0].measure"},
        {",\"rise\":{\"value\":1,\"unit\":\"us\"}", "", "missing_member", "tests[1].stimuli[0].step"},
        {"\"revision\":\"A\"", "\"revision\":\"A\",\"revision\":\"B\"", "repeated_member", "revision"},
        {"\"reference\":\"R2\"", "\"reference\":\"R1\"", "repeated_item", "parts[1]"},
        {"\"id\":\"rise\"", "\"id\":\"dc\"", "repeated_item", "tests[1]"},
        {"\"name\":\"load\"", "\"name\":\"vin\"", "repeated_item", "tests[0].stimuli[1]"},
        {"{\"pin\":\"2\",", "{\"pin\":\"1\",", "repeated_item", "parts[3].terminals[1]"},
        {"[\"R1\",\"R2\"]", "[\"R1\",\"R1\"]", "repeated_item", "tests[0].vary[1]"},
        {"[\"nominal\"]", "[\"nominal\",\"nominal\"]", "repeated_item", "tests[1].operating_points[1]"},
        {"\"revision\":\"A\"", "\"revision\":1", "malformed_member", "revision"},
        {"\"tests\":[", "\"tests\":{},\"x\":[", "unknown_member", "x"},
        {"\"assumptions\":[\"The supply is ideal.\"]", "\"assumptions\":\"x\"", "malformed_member", "assumptions"},
        {"\"value\":1.5", "\"value\":\"1.5\"", "malformed_member", "tests[0].stimuli[1].value.value"}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const bool good = read_changed(cases[i].from, cases[i].to);
        const size_t length = strlen(cases[i].path);
        check((bool)(!good && cp_text_is(error.reason, cases[i].reason)
                     && strncmp(error.message, cases[i].path, length) == 0
                     && error.message[length] == ':'), cases[i].to,
              error.message);
    }
}

static void test_values(void)
{
    static const struct {
        const char *from;
        const char *to;
        const char *reason;
    } cases[] = {
        {"circuit-bench.v1", "circuit-bench.v2", "unsupported_schema"},
        {"amp.lib", "../amp.lib", "invalid_path"},
        {"amp.lib", "/amp.lib", "invalid_path"},
        {"amp.lib", "a/../../amp.lib", "invalid_path"},
        {"fnv1a64:0123456789abcdef", "fnv1a64:0123456789abcde", "invalid_value"},
        {"fnv1a64:0123456789abcdef", "sha256:x0123456789abcdef", "invalid_value"},
        {"\"tolerance_percent\":1}", "\"tolerance_percent\":50.0001}", "invalid_value"},
        {"\"tolerance_percent\":1}", "\"tolerance_percent\":-1}", "invalid_value"},
        {"\"tolerance_percent\":1}", "\"tolerance_percent\":0.00001}", "invalid_value"},
        {"\"value\":1.5", "\"value\":1e3", "invalid_value"},
        {"\"unit\":\"mA\"", "\"unit\":\"mX\"", "unknown_unit"},
        {"\"path\":\"/a/1\"", "\"path\":\"a/1\"", "invalid_value"},
        {"\"path\":\"/a/1\"", "\"path\":\"/a//1\"", "invalid_value"},
        {"\"reference\":\"R1\"", "\"reference\":\"R.1\"", "invalid_value"},
        {"\"ground\":\"J1.2\"", "\"ground\":\"ground\"", "invalid_value"},
        {"\"ground\":\"J1.2\"", "\"ground\":\"J1\"", "invalid_value"},
        {"\"ground\":\"J1.2\"", "\"ground\":\"J7.2\"", "unknown_part"},
        {"\"kind\":\"capacitor\"", "\"kind\":\"memristor\"", "unsupported_value"},
        {"\"model\":\"amp\"", "\"model\":\"ampx\"", "unknown_model"},
        {"\"value\":10,\"unit\":\"us\"", "\"value\":0,\"unit\":\"us\"", "invalid_value"},
        {"\"value\":10,\"unit\":\"us\"", "\"value\":10,\"unit\":\"s\"", "invalid_value"},
        {"\"value\":10,\"unit\":\"us\"", "\"value\":10,\"unit\":\"V\"", "incompatible_unit"},
        {"\"value\":10,\"unit\":\"us\"", "\"value\":99,\"unit\":\"ns\"", "limit_exceeded"},
        {"\"stop\":{\"value\":10,\"unit\":\"ms\"}", "\"stop\":{\"condition\":\"input\"}", "invalid_value"},
        {"\"points_per_decade\":20", "\"points_per_decade\":0", "invalid_value"},
        {"\"points_per_decade\":20", "\"points_per_decade\":1.5", "invalid_value"},
        {"\"points_per_decade\":20", "\"points_per_decade\":20001", "limit_exceeded"},
        {"\"points_per_decade\":20", "\"points_per_decade\":9000000000000", "limit_exceeded"},
        {"\"value\":100,\"unit\":\"kHz\"", "\"value\":1,\"unit\":\"Hz\"", "invalid_value"},
        {"\"value\":100,\"unit\":\"kHz\"},\"points_per_decade\":20", "\"value\":9,\"unit\":\"Hz\"},\"points_per_decade\":1", "invalid_value"},
        {"\"value\":100,\"unit\":\"kHz\"},\"points_per_decade\":20", "\"value\":1.05,\"unit\":\"Hz\"},\"points_per_decade\":20", "invalid_value"},
        {"\"start\":{\"value\":1,\"unit\":\"ms\"}", "\"start\":{\"value\":10,\"unit\":\"ms\"}", "invalid_value"},
        {"\"function\":\"time_to\"", "\"function\":\"value\"", "unsupported_measurement"},
        {"\"function\":\"time_to\"", "\"function\":\"thd\"", "unsupported_measurement"},
        {"\"current\":\"vin\"", "\"current\":\"load\"", "unknown_source"},
        {"\"vary\":[\"R1\",\"R2\"]", "\"vary\":[\"C1\"]", "unknown_part"},
        {",\"ac\":{\"value\":1,\"unit\":\"V\"}", "", "missing_stimulus"},
        {"\"operating_points\":[\"nominal\"]", "\"operating_points\":[]", "invalid_value"},
        {"\"id\":\"dc\"", "\"id\":\"d c\"", "invalid_value"},
        {"\"unit\":\"mA\"}}],\"vary\"", "\"unit\":\"mA\"},\"ac\":{\"value\":1,\"unit\":\"mA\"}}],\"vary\"", "invalid_value"},
        {"\"unit\":\"mA\"}}],\"vary\"", "\"unit\":\"mA\"},\"step\":{\"from\":{\"value\":0,\"unit\":\"mA\"},\"delay\":{\"value\":1,\"unit\":\"ms\"},\"rise\":{\"value\":1,\"unit\":\"us\"}}}],\"vary\"", "invalid_value"},
        {",\"ac\":{\"value\":1,\"unit\":\"V\"}", ",\"step\":{\"from\":{\"value\":0,\"unit\":\"V\"},\"delay\":{\"value\":1,\"unit\":\"ms\"},\"rise\":{\"value\":1,\"unit\":\"us\"}}", "invalid_value"},
        /* A resistor of 100n is 0.1 uohm. */
        {"\"kind\":\"capacitor\"", "\"kind\":\"resistor\"", "wrong_kind"},
        {"\"kind\":\"capacitor\"", "\"kind\":\"inductor\"", "wrong_kind"},
        {"\"kind\":\"resistor\",\"tolerance_percent\":0.5", "\"kind\":\"capacitor\",\"tolerance_percent\":0.5", "wrong_kind"},
        {"\"reference\":\"C1\"", "\"reference\":\"L1\"", "wrong_kind"},
        {"{\"schema\"", "{\"schema", "malformed_json"}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const bool good = read_changed(cases[i].from, cases[i].to);
        check((bool)(!good && cp_text_is(error.reason, cases[i].reason)),
              cases[i].to, error.message);
    }
    check((bool)(read_changed("\"value\":10,\"unit\":\"us\"",
                              "\"value\":100,\"unit\":\"ns\"")), "values",
          "exactly 100000 points");
    check((bool)(read_changed("\"value\":100,\"unit\":\"kHz\"},\"points_per_decade\":20",
                              "\"value\":10,\"unit\":\"Hz\"},\"points_per_decade\":1")),
          "values", "exactly one step");
    check((bool)(read_changed("\"reference\":\"C1\"", "\"reference\":\"CR1\"")
                 && read_changed("\"reference\":\"C1\"", "\"reference\":\"C\"")),
          "values", "only a reference such as R1 states the kind");
}

static void test_requirements(void)
{
    static const struct {
        const char *from;
        const char *to;
        const char *reason;
    } cases[] = {
        {"\"requirement\":\"DIV-01\"", "\"requirement\":\"DIV-09\"", "unknown_requirement"},
        {"\"method\":\"ngspice:dc\"", "\"method\":\"openmodelica:dc\"", "unsupported_method"},
        {"\"requirement\":\"DIV-01\"", "\"requirement\":\"DIV-04\"", "incompatible_measurement"},
        {"\"temperature\":{\"condition\":\"ambient\"},", "", "unbound_condition"},
        {"\"temperature\":{\"condition\":\"ambient\"}", "\"temperature\":{\"condition\":\"input\"}", "incompatible_unit"},
        {"\"temperature\":{\"condition\":\"ambient\"}", "\"temperature\":{\"condition\":\"humidity\"}", "unknown_condition"},
        {"\"from\":{\"value\":0,\"unit\":\"V\"}", "\"from\":{\"condition\":\"sag\"}", "unknown_condition"},
        {"\"operating_points\":[\"nominal\"]", "\"operating_points\":[\"worst_case\"]", "unbound_condition"},
        {"\"value\":1.5,\"unit\":\"mA\"", "\"value\":1.5,\"unit\":\"mV\"", "incompatible_unit"},
        {"\"kind\":\"current_load\"", "\"kind\":\"resistor\"", "incompatible_unit"},
        {"\"kind\":\"current_load\",\"plus\":\"J1.3\",\"minus\":\"ground\",\"value\":{\"value\":1.5,\"unit\":\"mA\"}",
         "\"kind\":\"resistor\",\"plus\":\"J1.3\",\"minus\":\"ground\",\"value\":{\"value\":0,\"unit\":\"ohm\"}", "invalid_value"},
        {"\"level\":{\"value\":2,\"unit\":\"V\"}", "\"level\":{\"value\":2,\"unit\":\"A\"}", "incompatible_unit"},
        {"\"function\":\"time_to\",\"level\":{\"value\":2,\"unit\":\"V\"}",
         "\"function\":\"time_between\",\"level\":{\"value\":2,\"unit\":\"V\"},\"to_level\":{\"value\":1,\"unit\":\"V\"}", "invalid_value"},
        /* A level of the measurement does not apply the condition. */
        {"\"minus\":\"J1.2\",\"value\":{\"condition\":\"input\"},\"step\":{\"from\":{\"value\":0,\"unit\":\"V\"},\"delay\":{\"value\":1,\"unit\":\"ms\"},\"rise\":{\"value\":1,\"unit\":\"us\"}}}],"
         "\"measure\":{\"function\":\"time_to\",\"level\":{\"value\":2,\"unit\":\"V\"}",
         "\"minus\":\"J1.2\",\"value\":{\"value\":5,\"unit\":\"V\"},\"step\":{\"from\":{\"value\":0,\"unit\":\"V\"},\"delay\":{\"value\":1,\"unit\":\"ms\"},\"rise\":{\"value\":1,\"unit\":\"us\"}}}],"
         "\"measure\":{\"function\":\"time_to\",\"level\":{\"condition\":\"input\"}", "unbound_condition"},
        /* A tolerance has no effect at the nominal operating point. */
        {"\"measure\":{\"function\":\"time_to\"", "\"vary\":[\"R1\"],\"measure\":{\"function\":\"time_to\"", "unused_tolerance"},
        {"\"measure\":{\"function\":\"crossing_frequency\"", "\"vary\":[\"R1\"],\"measure\":{\"function\":\"crossing_frequency\"", "unused_tolerance"}};
    make_requirements();
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        check(read_changed(cases[i].from, cases[i].to), cases[i].to,
              error.message);
        check((bool)(!cp_bench_check(&bench, &set, &error)
                     && cp_text_is(error.reason, cases[i].reason)), cases[i].to,
              error.message);
    }
}

/* Replace the value, the step and the measurement of the test rise. */
static bool read_step_test(const char *value, const char *step, // NOLINT(bugprone-easily-swappable-parameters)
                           const char *measure)
{
    static const char from[] =
        "\"minus\":\"J1.2\",\"value\":{\"condition\":\"input\"},"
        "\"step\":{\"from\":{\"value\":0,\"unit\":\"V\"},\"delay\":{\"value\":1,\"unit\":\"ms\"},\"rise\":{\"value\":1,\"unit\":\"us\"}}}],"
        "\"measure\":{\"function\":\"time_to\",\"level\":{\"value\":2,\"unit\":\"V\"},\"edge\":\"rising\",\"start\":{\"value\":1,\"unit\":\"ms\"},";
    char to[2048];
    CpText text;
    cp_text_init(&text, to, sizeof to);
    cp_text_add(&text, "\"minus\":\"J1.2\",\"value\":");
    cp_text_add(&text, value);
    cp_text_add(&text, ",\"step\":{\"from\":");
    cp_text_add(&text, step);
    cp_text_add(&text, "}}],\"measure\":{\"function\":");
    cp_text_add(&text, measure);
    cp_text_char(&text, ',');
    return (bool)(!text.failed && read_changed(from, to));
}

#define MS(number) "{\"value\":" number ",\"unit\":\"ms\"}"
#define VOLT(number) "{\"value\":" number ",\"unit\":\"V\"}"
#define INPUT "{\"condition\":\"input\"}"
#define STEP(from, delay, rise) from ",\"delay\":" MS(delay) ",\"rise\":" MS(rise)
#define PULSE(from, delay, rise, width) STEP(from, delay, rise) ",\"width\":" MS(width)
#define TIME_TO(start) "\"time_to\",\"level\":" VOLT("2") ",\"edge\":\"rising\",\"start\":" MS(start)

typedef struct {
    const char *value;
    const char *step;
    const char *measure;
    /* NULL for a bench without an error. */
    const char *reason;
} StepCase;

static void check_steps(const StepCase *cases, size_t count, // NOLINT(bugprone-easily-swappable-parameters)
                        CpMeasurement measurement)
{
    make_requirements();
    set.requirements[1].measurement = measurement;
    for (size_t i = 0U; i < count; ++i) {
        const StepCase *c = &cases[i];
        check(read_step_test(c->value, c->step, c->measure), c->step,
              error.message);
        const bool good = cp_bench_check(&bench, &set, &error);
        check(c->reason == NULL ? good
              : (bool)(!good && cp_text_is(error.reason, c->reason)),
              c->step, good ? c->measure : error.message);
    }
}

/* Regression: a supply that changes after the measured time gave a pass for
 * each value of its condition. */
static void test_step_time(void)
{
    static const StepCase times[] = {
        {INPUT, STEP(VOLT("0"), "50", "0.001"), TIME_TO("1"), "unused_step"},
        {INPUT, STEP(VOLT("0"), "9.999", "0.001"), TIME_TO("1"), "unused_step"},
        {INPUT, STEP(VOLT("0"), "9.998", "0.001"), TIME_TO("1"), NULL},
        {INPUT, STEP(VOLT("0"), "1", "9"), TIME_TO("1"), "unused_step"},
        {INPUT, PULSE(VOLT("0"), "1", "0.001", "50"), TIME_TO("1"), "unused_step"},
        {INPUT, PULSE(VOLT("0"), "1", "0.001", "8.998"), TIME_TO("1"), "unused_step"},
        {INPUT, PULSE(VOLT("0"), "1", "0.001", "8.997"), TIME_TO("1"), NULL}};
    static const StepCase windows[] = {
        {INPUT, STEP(VOLT("0"), "1", "0.001"), "\"final\"", NULL},
        {INPUT, STEP(VOLT("0"), "1", "0.001"), "\"final\",\"stop\":" MS("0.5"), "unused_step"},
        {INPUT, STEP(VOLT("0"), "1", "0.001"), "\"final\",\"stop\":" MS("1.001"), "unused_step"},
        {INPUT, STEP(VOLT("0"), "1", "0.001"), "\"final\",\"stop\":" MS("1.002"), NULL},
        {INPUT, STEP(VOLT("0"), "1", "0.001"), "\"min\",\"stop\":" MS("1"), "unused_step"},
        {INPUT, STEP(VOLT("0"), "1", "0.001"), "\"max\",\"stop\":" MS("1"), "unused_step"},
        {INPUT, STEP(VOLT("0"), "1", "0.001"), "\"average\",\"stop\":" MS("1"), "unused_step"},
        {INPUT, STEP(VOLT("0"), "1", "0.001"), "\"peak_to_peak\",\"stop\":" MS("1"), "unused_step"},
        {INPUT, STEP(VOLT("0"), "1", "0.001"), "\"max\",\"start\":" MS("5"), NULL}};
    check_steps(times, sizeof times / sizeof times[0], CP_MEASUREMENT_TIME);
    check_steps(windows, sizeof windows / sizeof windows[0],
                CP_MEASUREMENT_VOLTAGE);
    check((bool)(!read_step_test(INPUT, STEP(VOLT("0"), "1", "0.001"),
                                 "\"final\",\"start\":" MS("2"))
                 && cp_text_is(error.reason, "unknown_member")), "step time",
          "final has no start");
}

/* A condition holds in the measured time, or it is not applied. */
static void test_step_condition(void)
{
    static const StepCase times[] = {
        {VOLT("0"), STEP(INPUT, "1", "0.001"), TIME_TO("1"), NULL},
        {VOLT("0"), STEP(INPUT, "1", "0.001"), TIME_TO("1.1"), "unbound_condition"}};
    static const StepCase windows[] = {
        {INPUT, PULSE(VOLT("0"), "1", "0.001", "2"), "\"max\"", NULL},
        {INPUT, PULSE(VOLT("0"), "1", "0.001", "2"), "\"max\",\"start\":" MS("3.001"), NULL},
        {INPUT, PULSE(VOLT("0"), "1", "0.001", "2"), "\"max\",\"start\":" MS("3.1"), "unbound_condition"},
        {INPUT, PULSE(VOLT("0"), "1", "0.001", "2"), "\"final\"", "unbound_condition"},
        {VOLT("0"), STEP(INPUT, "0", "0.001"), "\"max\"", NULL},
        {VOLT("0"), STEP(INPUT, "0", "0.001"), "\"final\"", "unbound_condition"},
        {VOLT("0"), PULSE(INPUT, "0", "0.001", "2"), "\"final\"", NULL},
        /* The condition is 5 V at the nominal point. */
        {INPUT, STEP(VOLT("5"), "1", "0.001"), "\"max\"", "unused_step"},
        {INPUT, STEP(VOLT("5.1"), "1", "0.001"), "\"max\"", NULL},
        {INPUT, STEP(INPUT, "1", "0.001"), "\"max\"", "unused_step"}};
    check_steps(times, sizeof times / sizeof times[0], CP_MEASUREMENT_TIME);
    check_steps(windows, sizeof windows / sizeof windows[0],
                CP_MEASUREMENT_VOLTAGE);
    /* A corner without a change is permitted if another one has it. */
    set.requirements[1].cases[0].conditions[0].min.value_micro = 0;
    check((bool)(read_step_test(INPUT, STEP(VOLT("0"), "1", "0.001"), "\"max\"")
                 && cp_bench_check(&bench, &set, &error)), "step condition",
          error.message);
}

/* An event before a step is not an effect of the step. */
static void test_step_event(void)
{
    start();
    check((bool)(cp_bench_steps_begin(&bench.tests[1], 0.001)
                 && cp_bench_steps_begin(&bench.tests[1], 0.002)
                 && !cp_bench_steps_begin(&bench.tests[1], 0.000999)
                 && cp_bench_steps_begin(&bench.tests[0], 0.0)
                 && !cp_bench_steps_begin(NULL, 1.0)), "step event", "1 ms");
}

/* Levels that come from conditions have the order of the edge in each corner. */
static void test_level_order(void)
{
    static const struct {
        int64_t low;
        int64_t high;
        bool good;
    } cases[] = {{3, 4, true}, {2, 4, false}, {1, 1, false}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        make_requirements();
        CpOperatingCase *point = &set.requirements[1].cases[0];
        add_condition(point, "end", cases[i].low, cases[i].high, CP_UNIT_V);
        check(read_step_test(INPUT,
                  STEP("{\"condition\":\"end\"}", "1", "0.001"),
                  "\"time_between\",\"level\":" VOLT("2")
                  ",\"to_level\":{\"condition\":\"end\"},\"edge\":\"rising\""),
              "level order", error.message);
        check((bool)(cp_bench_check(&bench, &set, &error) == cases[i].good),
              "level order", error.message);
    }
}

/* Regression: with an amplitude of 0, each highest limit gave a pass. */
static void test_amplitude(void)
{
    static const char ac[] = ",\"ac\":{\"value\":1,\"unit\":\"V\"}";
    static const char conditional[] = ",\"ac\":{\"condition\":\"signal\"}";
    make_requirements();
    check((bool)(read_changed(ac, ",\"ac\":{\"value\":0,\"unit\":\"V\"}")
                 && !cp_bench_check(&bench, &set, &error)
                 && cp_text_is(error.reason, "missing_stimulus")), "amplitude",
          "0 V");
    add_condition(&set.requirements[2].cases[0], "signal", 0, 1, CP_UNIT_V);
    check((bool)(read_changed(ac, conditional)
                 && !cp_bench_check(&bench, &set, &error)
                 && cp_text_is(error.reason, "missing_stimulus")), "amplitude",
          "one corner has 0 V");
    set.requirements[2].cases[0].conditions[1].min.value_micro = 1;
    check((bool)(read_changed(ac, conditional)
                 && cp_bench_check(&bench, &set, &error)), "amplitude",
          error.message);
}

static void test_value(void)
{
    double value = 0.0;
    start();
    const CpBenchTest *t = &bench.tests[0];
    /* The first run is nominal. The corners start with the lowest values. */
    check((bool)(cp_bench_value(&t->elements[0].value, &report.runs[0], &value)
                 && fabs(value - 5.0) < 1e-12), "value", "nominal");
    check((bool)(cp_bench_value(&t->elements[0].value, &report.runs[2], &value)
                 && fabs(value - 6.0) < 1e-12), "value", "corner");
    check((bool)(cp_bench_value(&t->elements[1].value, &report.runs[2], &value)
                 && fabs(value - 0.0015) < 1e-15), "value", "fixed");
    check((bool)(!cp_bench_value(&t->elements[0].ac, &report.runs[0], &value)
                 && !cp_bench_value(&t->elements[0].value, NULL, &value)),
          "value", "absent");
}

/* The bench does not agree with the design or the model. */
static void test_binding(void)
{
    static const struct {
        const char *from;
        const char *to;
        const char *reason;
        const char *text;
    } cases[] = {
        {"\"reference\":\"C1\"", "\"reference\":\"C3\"", "unknown_part", "C3"},
        {"\"path\":\"/a/2\"", "\"path\":\"/a/3\"", "other_part", "/a/2"},
        {"\"path\":\"/a/2\"", "\"path\":\"/a/7\"", "other_part", "/a/2"},
        {"\"pin\":\"2\",\"function\":\"-\",\"terminal\":\"INN\"},{\"pin\":\"3\",\"function\":\"+\"",
         "\"pin\":\"3\",\"function\":\"-\",\"terminal\":\"INN\"},{\"pin\":\"2\",\"function\":\"+\"", "other_function", "pin 3: +"},
        {"\"function\":\"OUT\",", "", "other_function", "pin 1: OUT"},
        {"{\"pin\":\"8\",", "{\"pin\":\"9\",", "unknown_pin", "9"},
        {",{\"pin\":\"8\",\"function\":\"NC\",\"terminal\":null}", "", "unbound_pin", "8"},
        {"\"terminal\":\"VCC\"", "\"terminal\":\"VDD\"", "unknown_terminal", "VDD"},
        {"\"terminal\":\"VCC\"", "\"terminal\":null", "missing_terminal", "vcc"},
        {"\"terminal\":\"VCC\"", "\"terminal\":\"VEE\"", "terminal_conflict", "vee"},
        {"\"ground\":\"J1.2\"", "\"ground\":\"J1.7\"", "unknown_pin", "7"},
        {"\"plus\":\"J1.3\"", "\"plus\":\"J1.4\"", "unknown_pin", "4"},
        {"\"plus\":\"J1.3\"", "\"plus\":\"J1.2\"", "same_net", "load"},
        {"\"plus\":\"R1.2\",\"minus\":\"R2.2\"", "\"plus\":\"R2.2\",\"minus\":\"R1.2\"", "same_net", "ground"}};
    start();
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const bool good = bind_changed(cases[i].from, cases[i].to);
        check((bool)(!good && cp_text_is(error.reason, cases[i].reason)
                     && strstr(error.message, cases[i].text) != NULL),
              cases[i].to, error.message);
    }
}

/* After a new annotation, R1 and R2 have exchanged their references. */
static void test_annotation(void)
{
    start();
    const CpSnapText first = snapshot.components[0].reference;
    snapshot.components[0].reference = snapshot.components[1].reference;
    snapshot.components[1].reference = first;
    check((bool)(!bind_changed("", "")
                 && cp_text_is(error.reason, "other_part")), "annotation",
          error.message);
}

/* The order of the terminals in the bench has no effect on the circuit. */
static void test_terminal_order(void)
{
    static const char list[] =
        "{\"pin\":\"1\",\"function\":\"OUT\",\"terminal\":\"OUT\"},"
        "{\"pin\":\"2\",\"function\":\"-\",\"terminal\":\"INN\"},"
        "{\"pin\":\"3\",\"function\":\"+\",\"terminal\":\"INP\"},";
    static const char reversed[] =
        "{\"pin\":\"3\",\"function\":\"+\",\"terminal\":\"inp\"},"
        "{\"pin\":\"2\",\"function\":\"-\",\"terminal\":\"inn\"},"
        "{\"pin\":\"1\",\"function\":\"OUT\",\"terminal\":\"out\"},";
    start();
    check(write_deck(0U, 0U), "terminal order", error.message);
    (void)cp_copy(other, sizeof other, deck);
    check((bool)(bind_changed(list, reversed) && add_all()
                 && write_deck(0U, 0U) && strcmp(deck, other) == 0),
          "terminal order", deck);
    check_line("x_p3 n3 n4 n4 0 n1 follower");
}

/* Two pins with one terminal are correct on one net. */
static void test_parallel_pins(void)
{
    start();
    snapshot.pins[11].net = NET_GROUND;
    check((bool)(bind_changed("\"terminal\":null", "\"terminal\":\"VEE\"")
                 && circuit.parts[3].net_count == 5U
                 && report.port_count == 12U), "parallel pins", error.message);
}

static bool states(const char *text)
{
    for (size_t i = 0U; i < report.assumption_count; ++i) {
        if (strcmp(report.assumptions[i], text) == 0) {
            return true;
        }
    }
    return false;
}

static void test_left_out(void)
{
    start();
    check((bool)(states("The supply is ideal.")
                 && states("Not simulated: J1. A connector.")
                 && states("Not simulated: R9. Not fitted.")
                 && states("A test without a temperature uses 27 degC.")
                 && report.assumption_count == 4U), "left out",
          report.assumptions[0]);
    check((bool)(report.note_count == 2U
                 && strstr(report.notes[0].text, "rise keeps R1") != NULL),
          "left out", report.notes[0].text);
    check((bool)(write_deck(0U, 0U) && strstr(deck, "_p5") == NULL
                 && strstr(deck, "_p4") == NULL), "left out", deck);
}

/* A part that the bench does not state is never silently absent. */
static void test_unlisted(void)
{
    start();
    snapshot.components[5].fitted = true;
    check((bool)(bind_changed(",{\"reference\":\"R9\",\"path\":\"/a/9\",\"kind\":\"resistor\"}", "")
                 && circuit.reason == CP_SIM_REASON_MISSING_MODEL
                 && strstr(circuit.problem, "R9 is on the simulated net /OUT")
                     != NULL), "unlisted", circuit.problem);
    check((bool)!write_deck(0U, 0U), "unlisted", "no input for ngspice");
    snapshot.components[5].fitted = false;
    check((bool)(bind() && circuit.problem[0] == '\0'), "unlisted",
          "not fitted");
    /* A part that has only the ground in common has no effect. */
    two_pins("R8", "/a/8", "1k", NET_GROUND, add_net("/OTHER"));
    check((bool)(bind() && circuit.problem[0] == '\0'), "unlisted", "ground");
    /* A pin without a terminal of the model still connects its net. */
    two_pins("R7", "/a/7", "1k", NET_GROUND, NET_OPEN);
    check((bool)(bind() && circuit.reason == CP_SIM_REASON_MISSING_MODEL
                 && strstr(circuit.problem, "R7 is on the simulated net")
                     != NULL), "unlisted", "pin without a terminal");
}

/* The text of a note, or an empty text. */
static const char *note(const char *code)
{
    for (size_t i = 0U; i < report.note_count; ++i) {
        if (strcmp(report.notes[i].code, code) == 0) {
            return report.notes[i].text;
        }
    }
    return "";
}

/* The limits of the evidence that the netlist shows. */
static void test_notes(void)
{
    start();
    check((bool)(note("ambiguous_pins")[0] == '\0'
                 && note("open_pins")[0] == '\0'
                 && note("not_fitted")[0] == '\0'), "notes", "valid bench");
    check((bool)(bind_changed(",{\"reference\":\"R9\",\"path\":\"/a/9\",\"kind\":\"resistor\"}", "")
                 && circuit.problem[0] == '\0'
                 && strstr(note("not_fitted"), "R9") != NULL), "notes",
          "a part that is not fitted and not in the bench");
    /* The pin 3 of J1 is on the net of the pin 8 of U1. */
    make_design();
    snapshot.pins[14].net = NET_OPEN;
    check((bool)(bind_changed(
        "\"plus\":\"J1.3\",\"minus\":\"ground\",\"value\":{\"value\":1.5,\"unit\":\"mA\"}}],\"vary\":[\"R1\",\"R2\"],\"measure\":{\"function\":\"value\",\"voltage\":{\"plus\":\"J1.3\"",
        "\"plus\":\"R1.2\",\"minus\":\"ground\",\"value\":{\"value\":1.5,\"unit\":\"mA\"}}],\"vary\":[\"R1\",\"R2\"],\"measure\":{\"function\":\"value\",\"voltage\":{\"plus\":\"R1.2\"")
                 && strstr(note("open_pins"), "U1.8") != NULL), "notes",
          "a pin without a terminal and another part");
    /* KiCad gives two pins of U1 the same function. */
    make_design();
    snapshot.pins[7].function = cp_snap_store(&snapshot, "+_2");
    check((bool)(bind_changed("\"function\":\"-\"", "\"function\":\"+\"")
                 && strstr(note("ambiguous_pins"), "U1") != NULL), "notes",
          "equal functions");
    make_design();
    snapshot.pins[7].function = cp_snap_store(&snapshot, "");
    snapshot.pins[8].function = cp_snap_store(&snapshot, "~");
    check((bool)(bind_changed("\"pin\":\"2\",\"function\":\"-\",\"terminal\":\"INN\"},{\"pin\":\"3\",\"function\":\"+\",",
                              "\"pin\":\"2\",\"terminal\":\"INN\"},{\"pin\":\"3\",")
                 && strstr(note("ambiguous_pins"), "U1") != NULL), "notes",
          "no functions");
}

/* The elements of all models together have a limit, because the memory of ngspice
 * has none. */
static void test_circuit_size(void)
{
    start();
    size_t others = 0U;
    for (size_t i = 0U; i < bench.part_count; ++i) {
        others += bench.parts[i].kind == CP_BENCH_SUBCIRCUIT ? 0U : 1U;
    }
    library.definitions[0].expanded = (size_t)CP_DECK_MAX_ELEMENTS - others;
    check(bind(), "circuit size", error.message);
    library.definitions[0].expanded++;
    check((bool)(!bind() && cp_text_is(error.reason, "limit_exceeded")
                 && strstr(error.message, "elements") != NULL), "circuit size",
          error.message);
}

/* A model file with an initial condition of 0 has a note with its name. */
static void test_model_notes(void)
{
    static const char text[] =
        ".subckt s a b\nC1 a b 1u ic=0\nL1 a b 1u ic=0\n.ends\n"
        ".subckt t a b\nC1 a b 1u ic=0\n.ends\n";
    static CpSpiceLibrary models;
    cp_error_clear(&error);
    start();
    check((bool)(bind() && note("initial_condition_unused")[0] == '\0'),
          "model notes", "no condition");
    cp_spice_library_reset(&models);
    check(cp_spice_library_add(&models, 0U, text, sizeof text - 1U, &error),
          "model notes", error.message);
    report.note_count = 0U;
    check((bool)(cp_deck_note_models(&bench, &models, &report)
                 && report.note_count == 1U
                 && strstr(note("initial_condition_unused"),
                           bench.models[0].file) != NULL), "model notes",
          note("initial_condition_unused"));
    /* A long name keeps its end. */
    for (size_t i = 0U; i + 1U < sizeof bench.models[0].file; ++i) {
        bench.models[0].file[i] = 'm';
        bench.models[0].file[i + 1U] = '\0';
    }
    bench.models[0].file[sizeof bench.models[0].file - 2U] = 'z';
    report.note_count = 0U;
    check((bool)(cp_deck_note_models(&bench, &models, &report)
                 && strstr(note("initial_condition_unused"), ": ...mm") != NULL
                 && strstr(note("initial_condition_unused"), "mz.") != NULL),
          "model notes", note("initial_condition_unused"));
    check(!cp_deck_note_models(&bench, NULL, &report), "model notes",
          "no library");
}

static bool note_requirements(void)
{
    cp_sim_report_reset(&report, "simulate_circuit", "ngspice");
    return cp_deck_note_requirements(&bench, &circuit, &set, &report);
}

/* The limits of the evidence that the operating points show. */
static void test_requirement_notes(void)
{
    start();
    check((bool)(note_requirements() && note("load_mode_not_simulated")[0] == '\0'
                 && strstr(note("tolerance_not_stated"), ": C1.") != NULL),
          "requirement notes", note("tolerance_not_stated"));
    /* The test rise does not use the worst case of its requirement. */
    CpOperatingCase *point = &set.requirements[1].cases[1];
    point->conditions[1].kind = CP_CONDITION_LOAD_MODE;
    check((bool)(note_requirements()
                 && note("load_mode_not_simulated")[0] == '\0'),
          "requirement notes", "point of another test");
    point = &set.requirements[1].cases[0];
    add_condition(point, "mode", 0, 0, CP_UNIT_V);
    point->conditions[1].kind = CP_CONDITION_LOAD_MODE;
    check((bool)(cp_bench_check(&bench, &set, &error) && note_requirements()
                 && strstr(note("load_mode_not_simulated"), "rise") != NULL),
          "requirement notes", "load mode");
    /* A stated tolerance of 0 is a statement. */
    check((bool)(bind_changed("\"kind\":\"capacitor\"",
                              "\"kind\":\"capacitor\",\"tolerance_percent\":0")
                 && note_requirements()
                 && note("tolerance_not_stated")[0] == '\0'),
          "requirement notes", "0 percent");
    /* At the nominal point, no tolerance has an effect. */
    start();
    set.requirements[0].case_count = 1U;
    check((bool)(note_requirements()
                 && note("tolerance_not_stated")[0] == '\0'),
          "requirement notes", "nominal");
    check((bool)(!cp_deck_note_requirements(&bench, &circuit, NULL, &report)
                 && !cp_deck_note_pins(&bench, &snapshot, NULL, &report)
                 && !cp_bench_covers(NULL, point)), "requirement notes",
          "no input");
}

/* A note stays short, also with many parts. */
static void test_long_note(void)
{
    start();
    for (size_t i = 0U; i < 60U; ++i) {
        char name[16];
        CpText text;
        cp_text_init(&text, name, sizeof name);
        cp_text_add(&text, "M");
        cp_text_uint(&text, i);
        two_pins(name, "/b/1", "1k", NET_OUT, NET_IN);
        snapshot.components[snapshot.component_count - 1U].fitted = false;
    }
    check((bool)(bind() && strstr(note("not_fitted"), "M0, M1, ") != NULL
                 && strstr(note("not_fitted"), ", and others.") != NULL),
          "long note", note("not_fitted"));
}

/* A stimulus or a measurement on a net without a simulated part has no effect
 * on the circuit. The net of a pin without a terminal is such a net. */
static void test_connected(void)
{
    static const char load[] =
        "\"name\":\"load\",\"kind\":\"current_load\",\"plus\":\"J1.3\",\"minus\":\"ground\"";
    start();
    snapshot.pins[14].net = NET_OPEN;
    check((bool)(!bind_changed("", "")
                 && cp_text_is(error.reason, "unconnected_stimulus")
                 && strstr(error.message, "load") != NULL), "connected",
          error.reason);
    check((bool)(!bind_changed(load,
        "\"name\":\"load\",\"kind\":\"current_load\",\"plus\":\"J1.1\",\"minus\":\"J1.3\"")
                 && cp_text_is(error.reason, "unconnected_stimulus")),
          "connected", error.reason);
    check((bool)(!bind_changed(load,
        "\"name\":\"load\",\"kind\":\"current_load\",\"plus\":\"J1.1\",\"minus\":\"ground\"")
                 && cp_text_is(error.reason, "unconnected_measurement")
                 && strstr(error.message, "dc") != NULL), "connected",
          error.reason);
}

static void check_ground(const char *ground)
{
    check((bool)(!bind_changed("\"ground\":\"J1.2\"", ground)
                 && cp_text_is(error.reason, "unconnected_ground")), ground,
          error.message);
}

/* Regression: the ground was the net of a pin without a terminal, or of an
 * omitted part, and the circuit had no ground. */
static void test_ground(void)
{
    start();
    check_ground("\"ground\":\"U1.8\"");
    snapshot.pins[13].net = add_net("/SHIELD");
    check_ground("\"ground\":\"J1.2\"");
    make_design();
    snapshot.pins[16].net = add_net("/UNFITTED");
    check_ground("\"ground\":\"R9.2\"");
    make_design();
    check(bind_changed("\"ground\":\"J1.2\"", "\"ground\":\"U1.4\""), "ground",
          error.message);
}

/* An ideal source sets the voltage between its ends. A load there, or a
 * measurement of this voltage, says nothing about the circuit. */
static void test_ideal_source(void)
{
    static const char load[] =
        "\"plus\":\"J1.3\",\"minus\":\"ground\",\"value\":{\"value\":1.5";
    static const char voltage[] =
        "\"voltage\":{\"plus\":\"J1.3\",\"minus\":\"ground\"}";
    static const char current[] =
        "\"value\":{\"condition\":\"input\"}}],\"measure\":{\"function\":\"value\",\"current\":\"vin\"";
    start();
    check((bool)(!bind_changed(load,
        "\"plus\":\"R1.1\",\"minus\":\"R2.2\",\"value\":{\"value\":1.5")
                 && cp_text_is(error.reason, "unused_stimulus")
                 && strstr(error.message, "load") != NULL), "ideal source",
          error.message);
    check((bool)(!bind_changed(load,
        "\"plus\":\"ground\",\"minus\":\"R1.1\",\"value\":{\"value\":1.5")
                 && cp_text_is(error.reason, "unused_stimulus")),
          "ideal source", "exchanged ends");
    check((bool)(!bind_changed(voltage,
        "\"voltage\":{\"plus\":\"R1.1\",\"minus\":\"R2.2\"}")
                 && cp_text_is(error.reason, "measured_stimulus")),
          "ideal source", error.message);
    /* The load changes the current of the source. */
    check(bind_changed(current,
        "\"value\":{\"condition\":\"input\"}},{\"name\":\"load\",\"kind\":\"current_load\",\"plus\":\"J1.1\",\"minus\":\"ground\",\"value\":{\"value\":1,\"unit\":\"mA\"}}],\"measure\":{\"function\":\"value\",\"current\":\"vin\""),
          "ideal source", error.message);
    /* It does not change the current of another source. */
    check((bool)(!bind_changed(current,
        "\"value\":{\"condition\":\"input\"}},{\"name\":\"aux\",\"kind\":\"voltage_source\",\"plus\":\"J1.3\",\"minus\":\"ground\",\"value\":{\"value\":1,\"unit\":\"V\"}},{\"name\":\"load\",\"kind\":\"current_load\",\"plus\":\"J1.3\",\"minus\":\"ground\",\"value\":{\"value\":1,\"unit\":\"mA\"}}],\"measure\":{\"function\":\"value\",\"current\":\"vin\"")
                 && cp_text_is(error.reason, "unused_stimulus")
                 && strstr(error.message, "aux") != NULL), "ideal source",
          error.message);
}

/* A function that is the name of another terminal shows exchanged pins. */
static void test_terminal_names(void)
{
    start();
    check((bool)(!bind_changed(
        "\"function\":\"OUT\",\"terminal\":\"OUT\"},{\"pin\":\"2\",\"function\":\"-\",\"terminal\":\"INN\"",
        "\"function\":\"OUT\",\"terminal\":\"INN\"},{\"pin\":\"2\",\"function\":\"-\",\"terminal\":\"OUT\"")
                 && cp_text_is(error.reason, "wrong_terminal")
                 && strstr(error.message, "pin 1") != NULL), "terminal names",
          error.reason);
    /* The pin 8 is INP, but the bench gives this terminal to the pin 3. */
    snapshot.pins[11].function = cp_snap_store(&snapshot, "inp_8");
    check((bool)(!bind_changed("\"function\":\"NC\"", "\"function\":\"inp\"")
                 && cp_text_is(error.reason, "wrong_terminal")
                 && strstr(error.message, "pin 8") != NULL), "terminal names",
          error.message);
    /* Two pins OUT, for example of two units: the bench selects one. */
    snapshot.pins[11].function = cp_snap_store(&snapshot, "OUT_8");
    check((bool)(bind_changed("\"function\":\"NC\"", "\"function\":\"OUT\"")
                 && strstr(note("ambiguous_pins"), "U1") != NULL),
          "terminal names", error.message);
}

/* A person must compare each function that is not the name of a terminal. */
static void test_pin_names(void)
{
    start();
    check(cp_text_is(note("pin_names_differ"),
        "The function of these pins of U1 is not the name of their terminal. Compare them with the datasheet: "
        "2 '-' = INN, 3 '+' = INP, 4 'V-' = VEE, 5 'V+' = VCC, 8 'NC' = none."),
          "pin names", note("pin_names_differ"));
    /* Exchanged inputs are not refused, but the note shows them. */
    check((bool)(bind_changed("\"terminal\":\"INN\"},{\"pin\":\"3\",\"function\":\"+\",\"terminal\":\"INP\"",
                              "\"terminal\":\"INP\"},{\"pin\":\"3\",\"function\":\"+\",\"terminal\":\"INN\"")
                 && strstr(note("pin_names_differ"), "2 '-' = INP, 3 '+' = INN")
                     != NULL), "pin names", note("pin_names_differ"));
    /* Equal names, also in another case, need no comparison. */
    snapshot.pins[7].function = cp_snap_store(&snapshot, "inn_2");
    snapshot.pins[8].function = cp_snap_store(&snapshot, "INP");
    snapshot.pins[9].function = cp_snap_store(&snapshot, "Vee");
    snapshot.pins[10].function = cp_snap_store(&snapshot, "VCC_5");
    snapshot.pins[11].function = cp_snap_store(&snapshot, "vee_8");
    check((bool)(bind_changed(
        "\"function\":\"-\",\"terminal\":\"INN\"},{\"pin\":\"3\",\"function\":\"+\",\"terminal\":\"INP\"},{\"pin\":\"4\",\"function\":\"V-\",\"terminal\":\"VEE\"},{\"pin\":\"5\",\"function\":\"V+\",\"terminal\":\"VCC\"},{\"pin\":\"8\",\"function\":\"NC\"",
        "\"function\":\"inn\",\"terminal\":\"INN\"},{\"pin\":\"3\",\"function\":\"INP\",\"terminal\":\"INP\"},{\"pin\":\"4\",\"function\":\"Vee\",\"terminal\":\"VEE\"},{\"pin\":\"5\",\"function\":\"VCC\",\"terminal\":\"VCC\"},{\"pin\":\"8\",\"function\":\"vee\"")
                 && strstr(note("pin_names_differ"), "U1") != NULL
                 && strstr(note("pin_names_differ"), "8 'vee' = none.") != NULL
                 && strstr(note("pin_names_differ"), "INN") == NULL),
          "pin names", note("pin_names_differ"));
}

/* Each part has its own note, and the report has room for the other notes. */
static void test_many_pin_names(void)
{
    static const char tests[] = "],\"tests\":[";
    size_t used = (size_t)(strstr(valid, tests) - valid);
    size_t count = 0U;
    const char *last = "";
    start();
    (void)cp_copy(source, sizeof source, valid);
    for (size_t i = 0U; i < 20U; ++i) {
        char name[8];
        char path[16];
        CpText text;
        cp_text_init(&text, name, sizeof name);
        cp_text_char(&text, 'D');
        cp_text_uint(&text, i);
        cp_text_init(&text, path, sizeof path);
        cp_text_add(&text, "/d/");
        cp_text_uint(&text, i);
        two_pins(name, path, "x", NET_OUT, NET_GROUND);
        cp_text_init(&text, &source[used], sizeof source - used);
        cp_text_add(&text, ",{\"reference\":\"");
        cp_text_add(&text, name);
        cp_text_add(&text, "\",\"kind\":\"diode\",\"model\":\"amp\",\"name\":\"dio\",\"path\":\"");
        cp_text_add(&text, path);
        cp_text_add(&text, "\",\"terminals\":[{\"pin\":\"1\",\"terminal\":\"A\"},{\"pin\":\"2\",\"terminal\":\"K\"}]}");
        used += text.len;
    }
    (void)cp_copy(&source[used], sizeof source - used, strstr(valid, tests));
    check((bool)(read_source() && bind()), "many pin names", error.message);
    for (size_t i = 0U; i < report.note_count; ++i) {
        if (cp_text_is(report.notes[i].code, "pin_names_differ")) {
            last = report.notes[i].text;
            count++;
        }
    }
    check((bool)(count == 16U
                 && strstr(last, "of D14 is not") != NULL
                 && strstr(last, ": 1 '' = A, 2 '' = K.") != NULL
                 && strstr(note("pin_names_not_listed"), "D15, D16, D17, D18, D19.")
                     != NULL), "many pin names", note("pin_names_not_listed"));
}

/* One note names as many pins as it can, and says that there are more. */
static void test_long_pin_names(void)
{
    static const char longer[] =
        "A_function_with_a_long_name_that_needs_its_room";
    start();
    for (size_t i = 7U; i < 11U; ++i) {
        snapshot.pins[i].function = cp_snap_store(&snapshot, longer);
    }
    check((bool)(bind_changed(
        "\"function\":\"-\",\"terminal\":\"INN\"},{\"pin\":\"3\",\"function\":\"+\",\"terminal\":\"INP\"},{\"pin\":\"4\",\"function\":\"V-\",\"terminal\":\"VEE\"},{\"pin\":\"5\",\"function\":\"V+\"",
        "\"function\":\"A_function_with_a_long_name_that_needs_its_room\",\"terminal\":\"INN\"},{\"pin\":\"3\",\"function\":\"A_function_with_a_long_name_that_needs_its_room\",\"terminal\":\"INP\"},{\"pin\":\"4\",\"function\":\"A_function_with_a_long_name_that_needs_its_room\",\"terminal\":\"VEE\"},{\"pin\":\"5\",\"function\":\"A_function_with_a_long_name_that_needs_its_room\"")
                 && strstr(note("pin_names_differ"), "2 'A_function") != NULL
                 && strstr(note("pin_names_differ"), ", and others.") != NULL),
          "long pin names", error.message);
}

/* The report says which nets a test measured. */
static void test_measured(void)
{
    static const char *const expected[] = {
        "value of the voltage from /AMP to GND. The ground is GND.",
        "time_to of the voltage from /OUT to GND. The ground is GND.",
        "crossing_frequency of the voltage from /OUT to /IN. The ground is GND.",
        "value of the current that vin delivers at /IN. The ground is GND."};
    char text[CP_SIM_DETAIL_CAP];
    char name[CP_NAME_CAP];
    CpText longer;
    start();
    for (size_t i = 0U; i < sizeof expected / sizeof expected[0]; ++i) {
        check((bool)(cp_deck_measured(&bench, &snapshot, &circuit, i, text)
                     && cp_text_is(text, expected[i])), "measured", text);
    }
    check((bool)!cp_deck_measured(&bench, &snapshot, &circuit, 4U, text),
          "measured", "no test");
    /* The end of a long name says more than its start. */
    cp_text_init(&longer, name, sizeof name);
    for (size_t i = 0U; i < 20U; ++i) {
        cp_text_add(&longer, "/\303\251t");
    }
    cp_text_add(&longer, "/END");
    for (size_t i = 0U; i < 3U; ++i) {
        snapshot.nets[i].name = cp_snap_store(&snapshot, name);
    }
    check((bool)(cp_deck_measured(&bench, &snapshot, &circuit, 2U, text)
                 && strstr(text, "from ...") != NULL
                 && strstr(text, "/END to ...") != NULL
                 && strstr(text, "/END.") != NULL
                 && cp_utf8_valid(text, strlen(text))), "measured", text);
}

static void check_problem(const char *value, CpSimReason reason)
{
    make_design();
    snapshot.components[0].value = cp_snap_store(&snapshot, value);
    check((bool)(bind_changed("", "") && circuit.problem[0] != '\0'
                 && circuit.reason == reason), "problem", value);
}

static void test_problems(void)
{
    static const char *const bad[] = {"", "DNP", "10kF", "100nF", "10 mystery",
                                      "NTC", "1 000", "1  000", "1, 000",
                                      "1/4", "1/4 k", "10V", "10 1%", "10uH",
                                      "10 \302\261\065% k\316\251", "10\302\261\065%k",
                                      "10\302\261\061 k", "4.7 +/-5% k", "4.7, kohm",
                                      "10, M", "100 \302\261\061\060% nF", "0402",
                                      "0402 / 10k", "0402 /10k", "0603 / 4k7",
                                      "0805 / 100R", "100 /10k", "1 / 4 W",
                                      "1 /4 k", "4.7/10k", "1/50 V", "1/16 V, 1W",
                                      "1/5 %", "10k0402", "10/0402", "1H", "1F", "10kHz",
                                      "100n", "10u", "22p", "0.9m"};
    start();
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        check_problem(bad[i], CP_SIM_REASON_UNSUPPORTED);
        check((bool)(note("zero_resistance")[0] == '\0'), "problem",
              "a value that cannot be read is not 0 ohm");
    }
    make_design();
    check((bool)(bind_changed("\"name\":\"Follower\"", "\"name\":\"gone\"")
                 && circuit.reason == CP_SIM_REASON_MISSING_MODEL
                 && strstr(circuit.problem, "amp.lib does not define gone")
                     != NULL), "problem", circuit.problem);
    check((bool)(bind_changed("\"name\":\"Follower\"", "\"name\":\"DIO\"")
                 && circuit.reason == CP_SIM_REASON_UNSUPPORTED), "problem",
          circuit.problem);
    /* A resistor network is not one resistor. */
    make_design();
    snapshot.pins[2].component = 0U;
    check((bool)(bind_changed("", "")
                 && circuit.reason == CP_SIM_REASON_UNSUPPORTED), "problem",
          circuit.problem);
}

static void check_quantity(const char *text, int64_t micro, CpUnit unit) // NOLINT(bugprone-easily-swappable-parameters)
{
    make_design();
    snapshot.components[0].value = cp_snap_store(&snapshot, text);
    check((bool)(bind_changed("", "") && circuit.problem[0] == '\0'
                 && circuit.parts[0].value.value_micro == micro
                 && circuit.parts[0].value.unit == unit), "quantity", text);
}

static void test_quantities(void)
{
    CpSimTolerance t;
    check_quantity("10k", INT64_C(10000000), CP_UNIT_KOHM);
    check_quantity("4K7", INT64_C(4700000), CP_UNIT_KOHM);
    check_quantity("2.2M", INT64_C(2200000), CP_UNIT_MEGOHM);
    check_quantity("470", INT64_C(470000000), CP_UNIT_OHM);
    check_quantity("0R05", INT64_C(50000000), CP_UNIT_MOHM);
    check_quantity("1m", INT64_C(1000000), CP_UNIT_MOHM);
    check_quantity("500 uohm", INT64_C(500000000), CP_UNIT_UOHM);
    check_quantity("1.23456789k", INT64_C(1234567890), CP_UNIT_OHM);
    check_quantity("0", INT64_C(0), CP_UNIT_UOHM);
    start();
    check((bool)(circuit.parts[2].value.value_micro == INT64_C(100000000)
                 && circuit.parts[2].value.unit == CP_UNIT_NF), "quantity",
          "100n");
    check((bool)(cp_deck_tolerance(&bench, &circuit, 0, &t)
                 && t.min.value_micro == INT64_C(9900000)
                 && t.nominal.value_micro == INT64_C(10000000)
                 && t.max.value_micro == INT64_C(10100000)
                 && t.max.unit == CP_UNIT_KOHM && cp_text_is(t.name, "R1")),
          "tolerance", "R1");
    check((bool)(cp_deck_tolerance(&bench, &circuit, 1, &t)
                 && t.min.value_micro == INT64_C(4676500)
                 && t.max.value_micro == INT64_C(4723500)), "tolerance", "R2");
    /* The range is never smaller than the tolerance. */
    circuit.parts[0].value.value_micro = 33;
    check((bool)(cp_deck_tolerance(&bench, &circuit, 0, &t)
                 && t.min.value_micro == 32 && t.max.value_micro == 34),
          "tolerance", "rounded outwards");
    circuit.parts[0].value = (CpQuantity){INT64_C(10000000), CP_UNIT_MEGOHM};
    check((bool)!cp_deck_tolerance(&bench, &circuit, 0, &t), "tolerance",
          "too large");
    check((bool)!cp_deck_tolerance(&bench, &circuit, 5, &t), "tolerance",
          "not fitted");
}

static void test_decks(void)
{
    CpDeckNames names;
    start();
    check(write_deck(0U, 0U), "deck", error.message);
    check_line(".options reltol=1e-4 abstol=1e-12 vntol=1e-6");
    check_line(".temp 25000000e-6");
    check_line("r_p0 n1 n3 10000000e-3");
    check_line("r_p1 n3 0 4700000e-3");
    check_line("c_p2 n3 0 100000000e-15");
    check_line("v_s0 0 n1 dc -5000000e-6");
    check_line("i_s1 n4 0 dc 1500000e-9");
    check_line(".save v(n4)");
    check_line(".op");
    check((bool)(strstr(deck, model_text) != NULL
                 && strncmp(deck, "copperline", 10U) == 0
                 && strcmp(&deck[strlen(deck) - 5U], ".end\n") == 0), "deck",
          deck);
    /* The last corner has each highest value. */
    check(write_deck(0U, 16U), "deck", error.message);
    check_line(".temp 85000000e-6");
    check_line("r_p0 n1 n3 10100000e-3");
    check_line("r_p1 n3 0 4723500e-3");
    check_line("v_s0 0 n1 dc -6000000e-6");
    check(write_deck(0U, 1U), "deck", error.message);
    check_line(".temp -40000000e-6");
    check_line("v_s0 0 n1 dc -4000000e-6");

    check(write_deck(1U, report.tests[1].first_run), "deck", error.message);
    check_line(".temp 27");
    check_line("v_s0 0 n1 dc -5000000e-6 pulse( 0 -5000000e-6 1000000e-9 1000000e-12 1000000e-12 1e12 1e13 )");
    check_line(".tran 10000000e-12 10000000e-9 0 10000000e-12");
    check_line(".save v(n3)");

    check(write_deck(2U, report.tests[2].first_run), "deck", error.message);
    check_line("v_s0 0 n1 dc -5000000e-6 ac -1000000e-6");
    check_line(".ac dec 20 1000000e-6 100000000e-3");
    check_line(".save v(n3) v(n1)");
    check((bool)(cp_deck_names(&bench, &circuit, &bench.tests[2], &names,
                               &error)
                 && names.has_minus && cp_text_is(names.plus, "v(n3)")
                 && cp_text_is(names.minus, "v(n1)")), "names", names.plus);

    check(write_deck(3U, report.tests[3].first_run), "deck", error.message);
    check_line(".save i(v_s0)");
    check((bool)(cp_deck_names(&bench, &circuit, &bench.tests[3], &names,
                               &error)
                 && !names.has_minus && cp_text_is(names.plus, "i(v_s0)")),
          "names", names.plus);
}

/* The report shows the value that Copperline read. */
static void test_shown_values(void)
{
    start();
    check((bool)(strcmp(report.ports[0].model, "resistor 10 kohm (r_p0)") == 0
                 && strcmp(report.ports[4].model, "capacitor 100 nF (c_p2)")
                     == 0), "shown values", report.ports[0].model);
}

/* C1 with this value, or an inductor L1 in its place. */
static bool bind_reactance(bool inductor, const char *value) // NOLINT(bugprone-easily-swappable-parameters)
{
    make_design();
    snapshot.components[2].value = cp_snap_store(&snapshot, value);
    if (!inductor) {
        return bind_changed("", "");
    }
    snapshot.components[2].reference = cp_snap_store(&snapshot, "L1");
    return bind_changed("\"reference\":\"C1\",\"path\":\"/a/3\",\"kind\":\"capacitor\"",
                        "\"reference\":\"L1\",\"path\":\"/a/3\",\"kind\":\"inductor\"");
}

/* Without a prefix or a unit, 100 is more probably 100 nF than 100 F. */
static void check_bare(bool inductor, const char *value) // NOLINT(bugprone-easily-swappable-parameters)
{
    check((bool)(bind_reactance(inductor, value)
                 && circuit.reason == CP_SIM_REASON_UNSUPPORTED
                 && strstr(circuit.problem, "unit") != NULL), value,
          circuit.problem);
}

static void test_bare_values(void)
{
    static const char *const values[] = {"100", "10 /50V", "0.1", "1.5", "1M",
                                         "0.1\302\261\065%", "0.1 +/-5%",
                                         "0.1/50V", "10MF", "10kF"};
    static const char *const others[] = {"C10uH", "C4R7", "C10 ohm", "C1Hz",
                                         "L10uF", "L4R7", "L10 mohm", "L1Hz"};
    start();
    for (size_t i = 0U; i < sizeof values / sizeof values[0]; ++i) {
        check_bare(false, values[i]);
    }
    check_bare(true, "10");
    /* A unit of another kind of part. */
    for (size_t i = 0U; i < sizeof others / sizeof others[0]; ++i) {
        check((bool)(bind_reactance(others[i][0] == 'L', &others[i][1])
                     && circuit.reason == CP_SIM_REASON_UNSUPPORTED),
              others[i], circuit.problem);
    }
    check_quantity("10k 1%", INT64_C(10000000), CP_UNIT_KOHM);
    check_quantity("10k/0402", INT64_C(10000000), CP_UNIT_KOHM);
    check_quantity("10k\302\261\061%", INT64_C(10000000), CP_UNIT_KOHM);
    check_quantity("10k, 1%", INT64_C(10000000), CP_UNIT_KOHM);
    check_quantity("10/50V", INT64_C(10000000), CP_UNIT_OHM);
    check_quantity("1/50V", INT64_C(1000000), CP_UNIT_OHM);
    check_quantity("100 ", INT64_C(100000000), CP_UNIT_OHM);
    check_quantity("100/", INT64_C(100000000), CP_UNIT_OHM);
    check_quantity("100 \302\261 1%", INT64_C(100000000), CP_UNIT_OHM);
    check_quantity("100 +/- 5% 1/4W", INT64_C(100000000), CP_UNIT_OHM);
    check_quantity("10 / 50V", INT64_C(10000000), CP_UNIT_OHM);
    check_quantity("10 \302\261\065%, 1/4W", INT64_C(10000000), CP_UNIT_OHM);
    check_quantity("10+/-5% / 50V", INT64_C(10000000), CP_UNIT_OHM);
    check_quantity("4k75", INT64_C(4750000), CP_UNIT_KOHM);
    check_quantity("0R1 0402", INT64_C(100000000), CP_UNIT_MOHM);
    check_quantity("0.5/50V", INT64_C(500000000), CP_UNIT_MOHM);
}

/* The value of C1, or of an inductor in its place, in the input for ngspice. */
static void check_part_line(bool inductor, const char *value, const char *line) // NOLINT(bugprone-easily-swappable-parameters)
{
    check((bool)(bind_reactance(inductor, value)
                 && add_all() && write_deck(3U, report.tests[3].first_run)),
          value, circuit.problem);
    check_line(line);
}

/* An error in the power of ten of one unit makes a result silently wrong. */
static void test_powers(void)
{
    start();
    check_part_line(false, "22p", "c_p2 n3 0 22000000e-18");
    check_part_line(false, "10u", "c_p2 n3 0 10000000e-12");
    check_part_line(false, "10m", "c_p2 n3 0 10000000e-9");
    check_part_line(false, "1.5F", "c_p2 n3 0 1500000e-6");
    check_part_line(false, "100\302\265", "c_p2 n3 0 100000000e-12");
    check_part_line(false, "10\316\274\302\261\065%", "c_p2 n3 0 10000000e-12");
    check_part_line(false, "100n 50V", "c_p2 n3 0 100000000e-15");
    check_part_line(true, "10n", "l_p2 n3 0 10000e-12");
    check_part_line(true, "4u7", "l_p2 n3 0 4700000e-12");
    check_part_line(true, "2.2mH", "l_p2 n3 0 2200000e-9");
    check_part_line(true, "1H", "l_p2 n3 0 1000000e-6");
    check_quantity("2.2M", INT64_C(2200000), CP_UNIT_MEGOHM);
    check((bool)(add_all() && write_deck(3U, report.tests[3].first_run)),
          "powers", error.message);
    check_line("r_p0 n1 n3 2200000e0");
    make_design();
    check((bool)(bind_changed("\"value\":100,\"unit\":\"kHz\"",
                              "\"value\":2,\"unit\":\"MHz\"")
                 && add_all() && write_deck(2U, report.tests[2].first_run)),
          "powers", error.message);
    check_line(".ac dec 20 1000000e-6 2000000e0");
    check((bool)(bind_changed("\"value\":10,\"unit\":\"us\"",
                              "\"value\":500,\"unit\":\"ns\"")
                 && add_all() && write_deck(1U, report.tests[1].first_run)),
          "powers", error.message);
    check_line(".tran 500000000e-15 10000000e-9 0 500000000e-15");
    check((bool)(bind_changed("\"value\":10,\"unit\":\"ms\"",
                              "\"value\":1,\"unit\":\"s\"")
                 && add_all() && write_deck(1U, report.tests[1].first_run)),
          "powers", error.message);
    check_line(".tran 10000000e-12 1000000e-6 0 10000000e-12");
}

static void test_width(void)
{
    start();
    check((bool)(bind_changed("\"rise\":{\"value\":1,\"unit\":\"us\"}",
        "\"rise\":{\"value\":1,\"unit\":\"us\"},\"width\":{\"value\":2,\"unit\":\"ms\"}")
                 && add_all() && write_deck(1U, report.tests[1].first_run)
                 && strstr(deck, " 2000000e-9 1e13 )") != NULL), "width", deck);
}

/* A zero ohm part has a small resistance, and the report states it. */
static void test_zero_ohm(void)
{
    CpSimTolerance t;
    check_quantity("0", INT64_C(0), CP_UNIT_UOHM);
    /* Each corner of this part has 1 mohm. */
    check((bool)!cp_deck_tolerance(&bench, &circuit, 0, &t), "zero ohm",
          "a tolerance without an effect");
    check((bool)(bind_changed("[\"R1\",\"R2\"]", "[\"R2\"]") && add_all()
                 && write_deck(3U, report.tests[3].first_run)),
          "zero ohm", error.message);
    check_line("r_p0 n1 n3 1000000e-9");
    check(cp_text_is(report.notes[0].code, "zero_resistance"), "zero ohm",
          report.notes[0].code);
}

static void test_semiconductors(void)
{
    static const char diode[] =
        "{\"reference\":\"R9\",\"path\":\"/a/9\",\"kind\":\"diode\",\"model\":\"amp\",\"name\":\"DIO\",\"terminals\":["
        "{\"pin\":\"1\",\"function\":\"K\",\"terminal\":\"K\"},"
        "{\"pin\":\"2\",\"function\":\"A\",\"terminal\":\"A\"}]}";
    static const char transistor[] =
        "{\"reference\":\"J1\",\"path\":\"/a/6\",\"kind\":\"bjt\",\"model\":\"amp\",\"name\":\"bip\",\"terminals\":["
        "{\"pin\":\"1\",\"function\":\"Pin\",\"terminal\":\"B\"},"
        "{\"pin\":\"2\",\"function\":\"Pin\",\"terminal\":\"E\"},"
        "{\"pin\":\"3\",\"function\":\"Pin\",\"terminal\":\"C\"}]}";
    start();
    snapshot.components[5].fitted = true;
    snapshot.pins[15].function = cp_snap_store(&snapshot, "K_1");
    snapshot.pins[16].function = cp_snap_store(&snapshot, "A_2");
    check((bool)(bind_changed("{\"reference\":\"R9\",\"path\":\"/a/9\",\"kind\":\"resistor\"}", diode)
                 && add_all() && write_deck(3U, report.tests[3].first_run)),
          "diode", error.message);
    check_line("d_p5 0 n3 dio");
    /* The anode of the model on the pin that KiCad names K. */
    check((bool)(!bind_changed("{\"reference\":\"R9\",\"path\":\"/a/9\",\"kind\":\"resistor\"}",
        "{\"reference\":\"R9\",\"path\":\"/a/9\",\"kind\":\"diode\",\"model\":\"amp\",\"name\":\"DIO\",\"terminals\":["
        "{\"pin\":\"1\",\"function\":\"K\",\"terminal\":\"A\"},"
        "{\"pin\":\"2\",\"function\":\"A\",\"terminal\":\"K\"}]}")
                 && cp_text_is(error.reason, "wrong_terminal")), "diode",
          error.reason);
    make_design();
    check((bool)(bind_changed("{\"reference\":\"J1\",\"path\":\"/a/6\",\"kind\":\"omitted\",\"reason\":\"A connector.\"}", transistor)
                 && add_all() && write_deck(3U, report.tests[3].first_run)),
          "transistor", error.message);
    check_line("q_p4 n4 n1 0 bip");
    check((bool)(strstr(note("ambiguous_pins"), "J1") != NULL), "transistor",
          "each pin has the function Pin");
}

static void test_limits(void)
{
    size_t length = 0U;
    start();
    check(write_deck(0U, 0U), "limits", error.message);
    const size_t full = strlen(deck);
    check(cp_deck_write(&bench, &circuit, &library, &bench.tests[0],
                        &report.runs[0], other, full + 1U, &length, &error),
          "limits", "exact size");
    check((bool)(!cp_deck_write(&bench, &circuit, &library, &bench.tests[0],
                                &report.runs[0], other, full, &length, &error)
                 && cp_text_is(error.reason, "limit_exceeded")), "limits",
          "one byte less");
    /* A run of another requirement does not have the condition. */
    cp_error_clear(&error);
    check((bool)(!cp_deck_write(&bench, &circuit, &library, &bench.tests[0],
                                &report.runs[17], other, sizeof other, &length,
                                &error)
                 && cp_text_is(error.reason, "invalid_value")), "limits",
          "condition of another run");
    /* More pins than ports. */
    for (size_t i = 0U; i < 1100U; ++i) {
        add_pin("77", "", NET_OUT);
    }
    snapshot.pins[snapshot.pin_count - 1U].component = 0U;
    for (size_t i = 17U; i < snapshot.pin_count; ++i) {
        snapshot.pins[i].component = 0U;
    }
    check((bool)(!bind_changed("", "")
                 && cp_text_is(error.reason, "limit_exceeded")), "limits",
          error.message);
}

/* Many omitted parts with one reason need few lines of the report. */
static void test_many_omitted(void)
{
    size_t used = 0U;
    start();
    used = (size_t)(strstr(valid, "\"tests\":[") - valid) - 2U;
    (void)cp_copy(source, sizeof source, valid);
    for (size_t i = 0U; i < 200U; ++i) {
        char path[64];
        char reference[16];
        CpText text;
        cp_text_init(&text, reference, sizeof reference);
        cp_text_add(&text, "M");
        cp_text_uint(&text, i);
        cp_text_init(&text, path, sizeof path);
        cp_text_add(&text, "/b/");
        cp_text_uint(&text, i);
        two_pins(reference, path, "x", NET_IN, NET_GROUND);
        cp_text_init(&text, &source[used], sizeof source - used);
        cp_text_add(&text, ",{\"reference\":\"");
        cp_text_add(&text, reference);
        cp_text_add(&text, "\",\"kind\":\"omitted\",\"reason\":\"Small.\",\"path\":\"");
        cp_text_add(&text, path);
        cp_text_add(&text, "\"}");
        used += text.len;
    }
    (void)cp_copy(&source[used], sizeof source - used,
                  strstr(valid, "\"tests\":[") - 2);
    check((bool)(read_source() && bind() && circuit.problem[0] == '\0'
                 && report.assumption_count > 4U
                 && strstr(report.assumptions[report.assumption_count - 1U],
                           "M199") != NULL), "many omitted", error.message);
}

/* The input for ngspice of each analysis, for a check with the real program. */
static int print_decks(const char *directory)
{
    static const char *const names[] = {"dc.cir", "tran.cir", "ac.cir",
                                        "current.cir"};
    start();
    for (size_t i = 0U; i < 4U; ++i) {
        char path[CP_PATH_CAP];
        if (!cp_path_join(path, directory, names[i])
            || !write_deck(i, report.tests[i].first_run)) {
            return 1;
        }
        FILE *file = fopen(path, "wb");
        if (file == NULL) {
            return 1;
        }
        const bool good = (bool)(fputs(deck, file) != EOF);
        if (fclose(file) != 0 || !good) {
            return 1;
        }
    }
    return failures > 0 ? 1 : 0;
}

int main(int argc, char **argv)
{
    if (argc == 3 && strcmp(argv[1], "--write") == 0) {
        return print_decks(argv[2]);
    }
    test_valid();
    test_members();
    test_values();
    test_requirements();
    test_step_time();
    test_step_condition();
    test_step_event();
    test_level_order();
    test_amplitude();
    test_value();
    test_binding();
    test_annotation();
    test_terminal_order();
    test_parallel_pins();
    test_left_out();
    test_unlisted();
    test_notes();
    test_circuit_size();
    test_model_notes();
    test_requirement_notes();
    test_long_note();
    test_connected();
    test_ground();
    test_ideal_source();
    test_terminal_names();
    test_pin_names();
    test_many_pin_names();
    test_long_pin_names();
    test_measured();
    test_problems();
    test_quantities();
    test_decks();
    test_powers();
    test_shown_values();
    test_bare_values();
    test_width();
    test_zero_ohm();
    test_semiconductors();
    test_limits();
    test_many_omitted();
    if (failures > 0) {
        return 1;
    }
    return puts("Circuit test bench tests passed") < 0 ? 1 : 0;
}
