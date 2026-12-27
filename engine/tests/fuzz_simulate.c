#include "fuzz_simulate.h"
#include <string.h>
#include "../src/spice_deck.h"
#include "../src/text.h"

static CpJsonTree tree; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpBench bench; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpRequirementsDocument document; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpRequirementReport problems; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSnapshot snapshot; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSpiceLibrary library; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSpiceLibrary again; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpDeckCircuit circuit; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSimReport report; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSpiceWave wave; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char deck[CP_DECK_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static const unsigned broken = 0xFFFFFFFFU;

static const char model[] =
    ".subckt amp inp inn out vee vcc\ne1 out vee inp inn 1e5\n"
    "r1 inp inn 1e7\nr2 vcc vee 1e4\n.ends\n";

static const char requirements[] =
    "{\"schema\":\"copperline.requirements/1\",\"brief\":\"b\",\"requirements\":["
    "{\"id\":\"A-1\",\"sources\":[{\"reference\":\"b#1\"}],\"subject\":\"OUT\","
    "\"measurement\":\"voltage\",\"limits\":{\"min\":{\"value\":1,\"unit\":\"V\"}},"
    "\"operating_points\":[{\"point\":\"nominal\",\"conditions\":["
    "{\"name\":\"input\",\"min\":4,\"max\":5,\"unit\":\"V\"}]}],"
    "\"verification\":[{\"name\":\"ngspice:a\",\"kind\":\"simulation\",\"required_at\":[\"schematic\"]}],"
    "\"mandatory\":true}]}";

/* ngspice runs commands in these forms. No output of Copperline has one. An
 * element can have a name with a point, for example r1.lib. */
static bool has_command(const char *text)
{
    return strstr(text, "*#") != NULL || strstr(text, "\n*") != NULL
        || strstr(text, "\n.control") != NULL
        || strstr(text, "\n.include") != NULL
        || strstr(text, "\n.inc ") != NULL || strstr(text, "\n.lib") != NULL;
}

/* Model */

static void fuzz_model(const char *text, size_t length, unsigned *sink)
{
    CpError error;
    cp_error_clear(&error);
    cp_spice_library_reset(&library);
    if (!cp_spice_library_add(&library, 0U, text, length, &error)) {
        *sink ^= (unsigned)error.status;
        return;
    }
    /* The reader accepts its own text, and it does not change it again. */
    cp_spice_library_reset(&again);
    if (library.text[0] == '*' || has_command(library.text)
        || !cp_spice_library_add(&again, 0U, library.text, library.length,
                                 &error)
        || again.definition_count != library.definition_count
        || again.length != library.length
        || memcmp(again.text, library.text, library.length) != 0) {
        *sink = broken;
    }
}

/* Raw result */

static void measure_all(CpBenchAnalysis analysis, unsigned *sink)
{
    for (int f = (int)CP_BENCH_VALUE; f <= (int)CP_BENCH_CROSSING_FREQUENCY;
         ++f) {
        const CpSpiceMeasure measure = {(CpBenchFunction)f, true, 1.0, 2.0,
            100.0, 0.0, analysis == CP_BENCH_AC ? 1000.0 : 1e-3};
        double value = 0.0;
        const CpMeasureStatus status = cp_spice_measure(&wave, &measure,
                                                        &value);
        *sink ^= (unsigned)status;
        if (status == CP_MEASURE_OK && !(value - value == 0.0)) {
            *sink = broken;
            return;
        }
    }
}

static void read_raw(const char *text, size_t length, // NOLINT(bugprone-easily-swappable-parameters)
                     const CpRawRequest *request, unsigned *sink)
{
    const CpRawStatus status = cp_spice_raw_read(text, length, request, &wave);
    *sink ^= (unsigned)status;
    if (status != CP_RAW_OK) {
        return;
    }
    if (wave.count == 0U || wave.count > (size_t)CP_RAW_MAX_POINTS) {
        *sink = broken;
        return;
    }
    measure_all(request->analysis, sink);
}

static void fuzz_raw(const char *text, size_t length, unsigned *sink)
{
    static const CpRawRequest requests[] = {
        {CP_BENCH_OPERATING_POINT, "v(n1)", NULL},
        {CP_BENCH_OPERATING_POINT, "v(n1)", "v(n2)"},
        {CP_BENCH_TRANSIENT, "v(n1)", NULL},
        {CP_BENCH_TRANSIENT, "v(n1)", "v(n2)"},
        {CP_BENCH_AC, "v(n1)", NULL}, {CP_BENCH_AC, "v(n1)", "v(n2)"}};
    for (size_t i = 0U; i < sizeof requests / sizeof requests[0]
                        && *sink != broken; ++i) {
        read_raw(text, length, &requests[i], sink);
    }
}

/* Bench */

static bool add_part(const char *reference, const char *path, const char *value) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpSnapComponent *part = cp_snap_add_component(&snapshot);
    CpSnapUnit *unit = cp_snap_add_unit(&snapshot);
    if (part == NULL || unit == NULL) {
        return false;
    }
    part->reference = cp_snap_store(&snapshot, reference);
    part->value = cp_snap_store(&snapshot, value);
    part->fitted = true;
    unit->path = cp_snap_store(&snapshot, path);
    unit->number = 1U;
    return true;
}

static bool add_pin(const char *number, const char *function, size_t net) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpSnapPin *pin = cp_snap_add_pin(&snapshot);
    if (pin == NULL) {
        return false;
    }
    pin->component = snapshot.component_count - 1U;
    pin->net = net;
    pin->number = cp_snap_store(&snapshot, number);
    pin->function = cp_snap_store(&snapshot, function);
    snapshot.nets[net].pins++;
    return true;
}

/* A divider from the net 0 to the net 1, and a follower from 2 to 3. */
static bool make_design(void)
{
    static const char *const names[] = {"/IN", "/GND", "/MID", "/OUT"};
    cp_snap_reset(&snapshot);
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        CpSnapNet *net = cp_snap_add_net(&snapshot);
        if (net == NULL) {
            return false;
        }
        net->name = cp_snap_store(&snapshot, names[i]);
    }
    return add_part("R1", "/a/1", "10k") && add_pin("1", "", 0U)
        && add_pin("2", "", 2U) && add_part("R2", "/a/2", "10k")
        && add_pin("1", "", 2U) && add_pin("2", "", 1U)
        && add_part("U1", "/a/3", "AMP") && add_pin("1", "OUT_1", 3U)
        && add_pin("2", "-_2", 3U) && add_pin("3", "+_3", 2U)
        && add_pin("4", "V-_4", 1U) && add_pin("5", "V+_5", 0U);
}

static bool make_inputs(CpError *error)
{
    cp_spice_library_reset(&library);
    return make_design()
        && cp_requirements_load_report(requirements, sizeof requirements - 1U,
                                       &document, &problems) == CP_REQ_LOAD_OK
        && cp_spice_library_add(&library, 0U, model, sizeof model - 1U, error);
}

static bool add_test(const CpBenchTest *test, CpError *error)
{
    CpSimTolerance tolerances[CP_SIM_MAX_TOLERANCES];
    const CpSimTestRequest request = {test->id,
        cp_bench_requirement(&document.requirements, test->requirement),
        test->method, test->points, tolerances, test->tolerance_count};
    for (size_t i = 0U; i < test->tolerance_count; ++i) {
        if (!cp_deck_tolerance(&bench, &circuit, test->tolerances[i],
                               &tolerances[i])) {
            return false;
        }
    }
    return cp_sim_add_test(&report, &request, error);
}

static void write_decks(unsigned *sink)
{
    for (size_t i = 0U; i < report.run_count; ++i) {
        const CpBenchTest *test = &bench.tests[report.runs[i].test];
        size_t length = 0U;
        CpDeckNames names;
        CpError error;
        cp_error_clear(&error);
        if (!cp_deck_write(&bench, &circuit, &library, test, &report.runs[i],
                           deck, sizeof deck, &length, &error)) {
            *sink ^= (unsigned)error.status;
        } else if (has_command(deck) || length != strlen(deck)
                   || !cp_deck_names(&bench, &circuit, test, &names, &error)) {
            *sink = broken;
            return;
        }
    }
}

static void fuzz_bench(const char *text, size_t length, unsigned *sink)
{
    CpError error;
    cp_error_clear(&error);
    if (!make_inputs(&error)) {
        *sink = broken;
        return;
    }
    cp_sim_report_reset(&report, "simulate_circuit", "ngspice");
    if (!cp_bench_read(text, length, &tree, &bench, &error)
        || !cp_bench_check(&bench, &document.requirements, &error)
        || !cp_deck_bind(&bench, &snapshot, &library, &circuit, &report,
                         &error)) {
        /* Each refusal states its reason. */
        *sink = error.status == CP_STATUS_OK || error.reason[0] == '\0'
            ? broken : *sink ^ (unsigned)error.status;
        return;
    }
    if (!cp_deck_note_requirements(&bench, &circuit, &document.requirements,
                                   &report)) {
        *sink = broken;
        return;
    }
    if (circuit.problem[0] != '\0') {
        return;
    }
    for (size_t i = 0U; i < bench.test_count; ++i) {
        if (!add_test(&bench.tests[i], &error)) {
            return;
        }
    }
    write_decks(sink);
}

bool fuzz_simulate(const char *mode, const char *text, size_t length, // NOLINT(bugprone-easily-swappable-parameters)
                   unsigned *sink)
{
    if (strcmp(mode, "circuit-bench") == 0) {
        fuzz_bench(text, length, sink);
    } else if (strcmp(mode, "spice-model") == 0) {
        fuzz_model(text, length, sink);
    } else if (strcmp(mode, "spice-raw") == 0) {
        fuzz_raw(text, length, sink);
    } else {
        return false;
    }
    return true;
}
