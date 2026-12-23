#include "fuzz_vary.h"
#include <string.h>
#include "../src/text.h"
#include "../src/vary_study.h"

static CpJsonTree tree; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpBench bench; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpRequirementsDocument document; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpRequirementsDocument unchanged; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpRequirementReport problems; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpDeckCircuit circuit; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpVaryStudy study; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpVaryRun run; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpVaryEarlier earlier; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char table[CP_VARY_CSV_CAP + 4096]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static const unsigned broken = 0xFFFFFFFFU;

static const char bench_text[] =
    "{\"schema\":\"copperline.circuit-bench.v1\",\"revision\":\"A\","
    "\"ground\":\"R2.2\",\"parts\":["
    "{\"reference\":\"R1\",\"path\":\"/a/1\",\"kind\":\"resistor\",\"tolerance_percent\":1},"
    "{\"reference\":\"R2\",\"path\":\"/a/2\",\"kind\":\"resistor\",\"tolerance_percent\":1}],"
    "\"tests\":[{\"id\":\"dc\",\"requirement\":\"DIV-01\",\"method\":\"ngspice:dc\","
    "\"analysis\":{\"type\":\"operating_point\"},"
    "\"temperature\":{\"condition\":\"ambient\"},"
    "\"stimuli\":[{\"name\":\"vin\",\"kind\":\"voltage_source\",\"plus\":\"R1.1\","
    "\"minus\":\"ground\",\"value\":{\"condition\":\"supply\"}}],\"vary\":[\"R1\"],"
    "\"measure\":{\"function\":\"value\",\"voltage\":{\"plus\":\"R1.2\",\"minus\":\"ground\"}}}]}";

static const char requirements[] =
    "{\"schema\":\"copperline.requirements/1\",\"brief\":\"b\",\"requirements\":["
    "{\"id\":\"DIV-01\",\"sources\":[{\"reference\":\"b#1\"}],\"subject\":\"OUT\","
    "\"measurement\":\"voltage\",\"limits\":{\"max\":{\"value\":3,\"unit\":\"V\"}},"
    "\"operating_points\":[{\"point\":\"worst_case\",\"conditions\":["
    "{\"name\":\"supply\",\"min\":4.5,\"max\":5.5,\"unit\":\"V\"},"
    "{\"name\":\"ambient\",\"min\":-10,\"max\":70,\"unit\":\"degC\"}]}],"
    "\"verification\":[{\"name\":\"ngspice:dc\",\"kind\":\"simulation\",\"required_at\":[\"schematic\"]}],"
    "\"mandatory\":true}]}";

/* Study */

static bool make_basis(void)
{
    static const CpQuantity value = {INT64_C(10000000), CP_UNIT_KOHM};
    CpError error;
    cp_error_clear(&error);
    if (!cp_bench_read(bench_text, sizeof bench_text - 1U, &tree, &bench,
                       &error)
        || cp_requirements_load_report(requirements, sizeof requirements - 1U,
                                       &document, &problems)
               != CP_REQ_LOAD_OK) {
        return false;
    }
    cp_zero_bytes(&circuit, sizeof circuit);
    for (size_t i = 0U; i < bench.part_count; ++i) {
        circuit.parts[i].used = true;
        circuit.parts[i].has_value = true;
        circuit.parts[i].value = value;
    }
    (void)memcpy(&unchanged, &document, sizeof unchanged);
    return true;
}

/* No sample is outside the bounds of an accepted study. */
static bool samples_are_inside(void)
{
    static CpVaryFactor factor; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    CpQuantity values[CP_VARY_MAX_PARAMETERS];
    if (!cp_vary_factor(study.pairs, study.pair_count, study.parameter_count,
                        &factor)) {
        return false;
    }
    for (size_t sample = 0U; sample < 8U; ++sample) {
        if (!cp_vary_sample(&study, &factor, sample, values)) {
            return false;
        }
        for (size_t i = 0U; i < study.parameter_count; ++i) {
            const CpVaryParameter *p = &study.parameters[i];
            if (values[i].unit != p->nominal.unit
                || values[i].value_micro < p->min.value_micro
                || values[i].value_micro > p->max.value_micro) {
                return false;
            }
        }
    }
    return true;
}

static bool study_is_right(void)
{
    const bool same = cp_text_is(study.digest, study.stated_digest);
    return study.runs > 0U && study.runs <= (size_t)CP_VARY_MAX_RUNS
        && study.parameter_count > 0U
        && (study.review == CP_VARY_REVIEW_CURRENT) == same
        && samples_are_inside();
}

/* Each refusal states its reason. */
static bool refusal_is_right(const CpError *error)
{
    return error->status != CP_STATUS_OK && error->reason[0] != '\0'
        && error->message[0] != '\0';
}

static void fuzz_study(const char *text, size_t length, unsigned *sink)
{
    CpError error;
    size_t test = 0U;
    const CpVaryBasis basis = {&bench, study.bench_hash,
                               &document.requirements, &circuit};
    if (!make_basis()) {
        *sink = broken;
        return;
    }
    cp_error_clear(&error);
    if (!cp_vary_study_read(text, length, &tree, &study, &error)) {
        *sink = refusal_is_right(&error) ? *sink ^ (unsigned)error.status
                                         : broken;
        return;
    }
    const bool good = cp_vary_study_check(&study, &basis, &test, &error);
    if (!study_is_right() || (good ? test != 0U : !refusal_is_right(&error))
        || memcmp(&document, &unchanged, sizeof document) != 0) {
        *sink = broken;
        return;
    }
    *sink ^= (unsigned)good;
}

/* Samples */

/* The unit of a parameter: a sample that did not run can have no value. */
static CpUnit parameter_unit(size_t index)
{
    for (size_t i = 0U; i < earlier.requested; ++i) {
        if (earlier.samples[i].values[index].unit != CP_UNIT_NONE) {
            return earlier.samples[i].values[index].unit;
        }
    }
    return CP_UNIT_V;
}

/* A study has one unit for all measured values. The reader does not know it. */
static bool one_unit(CpUnit *unit)
{
    *unit = CP_UNIT_NONE;
    for (size_t i = 0U; i < earlier.requested; ++i) {
        const CpVaryResult *r = &earlier.samples[i];
        if (r->has_measured && *unit == CP_UNIT_NONE) {
            *unit = r->measured.unit;
        } else if (r->has_measured && r->measured.unit != *unit) {
            return false;
        }
    }
    return true;
}

/* The names of the parameters are not in earlier, so they are new here. */
static void make_run(void)
{
    cp_zero_bytes(&run, sizeof run);
    run.identity = earlier.identity;
    run.executed = earlier.executed;
    run.study.runs = earlier.requested;
    run.study.parameter_count = earlier.parameter_count;
    (void)memcpy(run.samples, earlier.samples, sizeof run.samples);
    for (size_t i = 0U; i < run.study.parameter_count; ++i) {
        CpVaryParameter *p = &run.study.parameters[i];
        p->component[0] = (char)('A' + (int)i);
        p->nominal.unit = parameter_unit(i);
    }
}

/* The text after the two lines of the head. */
static const char *lines(const char *text)
{
    const char *first = strchr(text, '\n');
    const char *second = first == NULL ? NULL : strchr(first + 1, '\n');
    return second == NULL ? "" : second;
}

/* A table is equal to itself. */
static bool is_equal(void)
{
    const CpVaryReplayState state = run.executed == run.study.runs
        ? CP_VARY_REPLAY_EQUAL : CP_VARY_REPLAY_INCOMPLETE;
    if (!one_unit(&run.study.replay_tolerance.unit)) {
        return true;
    }
    cp_vary_compare(&earlier, &run);
    return run.replay.state == state && run.replay.different == 0U
        && run.replay.compared == earlier.executed;
}

static void fuzz_samples(const char *text, size_t length, unsigned *sink)
{
    CpError error;
    CpSink out;
    cp_error_clear(&error);
    if (!cp_vary_samples_read(text, length, &earlier, &error)) {
        *sink = refusal_is_right(&error) ? *sink ^ (unsigned)error.status
                                         : broken;
        return;
    }
    make_run();
    cp_sink_buffer(&out, table, sizeof table);
    /* Each sample has one text only. */
    if (!cp_vary_samples_write(&run, &out)
        || strcmp(lines(table), lines(text)) != 0 || !is_equal()) {
        *sink = broken;
        return;
    }
    *sink ^= (unsigned)run.executed;
}

bool fuzz_vary(const char *mode, const char *text, size_t length, // NOLINT(bugprone-easily-swappable-parameters)
               unsigned *sink)
{
    if (strcmp(mode, "variation-study") == 0) {
        fuzz_study(text, length, sink);
    } else if (strcmp(mode, "variation-samples") == 0) {
        fuzz_samples(text, length, sink);
    } else {
        return false;
    }
    return true;
}
