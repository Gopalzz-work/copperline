#include "fuzz_system.h"
#include <string.h>
#include "../src/system_sim.h"
#include "system_sim_texts.h"

static const unsigned wrong = 0xFFFFFFFFU;

static CpJsonTree system_tree; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSystemScenario system_scenario; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSystemBinding system_binding; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpCircuitWorkspace system_workspace; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpCircuitGraph system_graph; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpRequirementsDocument system_document; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSystemSeries system_series; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static bool load(const char *text, size_t len, CpError *error)
{
    return cp_system_scenario_load(text, len, &system_tree, &system_scenario,
                                   error);
}

/* Bind the loaded scenario to the small design of the unit test. */
static bool bind(CpError *error)
{
    const CpSystemDigests current = system_scenario.reviewed;
    const CpSystemBindInput input = {&system_scenario, &system_graph,
                                     &system_document, &current};
    return (bool)(cp_circuit_import_json(system_circuit_text,
                                         strlen(system_circuit_text),
                                         &system_workspace, &system_graph,
                                         error)
                  && cp_requirements_load(system_requirements_text,
                                          strlen(system_requirements_text),
                                          &system_document) == CP_REQ_LOAD_OK
                  && cp_system_bind(&input, &system_binding, error));
}

/* A refusal has a reason and a status, and a success has none. */
static bool is_stated(bool good, const CpError *error)
{
    return good ? (bool)(error->status == CP_STATUS_OK)
                : (bool)(error->status != CP_STATUS_OK
                         && error->reason[0] != '\0'
                         && error->message[0] != '\0');
}

void fuzz_system_scenario(const char *text, size_t len, unsigned *sink)
{
    CpError error = {0};
    bool good = load(text, len, &error);
    if (!is_stated(good, &error)) {
        *sink = wrong;
        return;
    }
    if (good) {
        good = bind(&error);
        if (!is_stated(good, &error)) {
            *sink = wrong;
            return;
        }
    }
    *sink ^= (unsigned)good;
}

void fuzz_system_model(const char *text, size_t len, unsigned *sink)
{
    CpError error = {0};
    const bool good = cp_system_source_check(text, len, &error);
    if (!is_stated(good, &error)) {
        *sink = wrong;
        return;
    }
    *sink ^= (unsigned)good;
}

void fuzz_system_variables(const char *text, size_t len, unsigned *sink)
{
    CpError error = {0};
    if (!load(system_scenario_text, strlen(system_scenario_text), &error)
        || !bind(&error)) {
        *sink = wrong;
        return;
    }
    const CpSystemVariablesInput input = {&system_scenario, &system_binding,
                                          text, len};
    const bool good = cp_system_variables_check(&input, &error);
    if (!is_stated(good, &error)) {
        *sink = wrong;
        return;
    }
    *sink ^= (unsigned)good;
}

static bool is_consistent(const CpSystemValue *value)
{
    if (value->outcome == CP_SYSTEM_MEASURED) {
        return (bool)(value->low <= value->high && value->samples > 0U);
    }
    return (bool)(value->reason != CP_SIM_REASON_NONE
                  && (value->outcome != CP_SYSTEM_EVENT_MISSING
                      || value->observed >= 0));
}

/* Measure with each test of the scenario. */
void fuzz_system_series(const char *text, size_t len, unsigned *sink)
{
    CpError error = {0};
    CpSystemValue value;
    if (!load(system_scenario_text, strlen(system_scenario_text), &error)) {
        *sink = wrong;
        return;
    }
    const CpSystemSeriesInput input = {
        system_scenario.ports, system_scenario.port_count,
        system_scenario.solver.stop_steps, text, len};
    for (size_t i = 0U; i < system_scenario.test_count; ++i) {
        cp_system_measure(&system_scenario.tests[i].measure, true, &input,
                          &system_series, &value);
        if (!is_consistent(&value)) {
            *sink = wrong;
            return;
        }
        *sink ^= (unsigned)value.outcome << i;
    }
}
