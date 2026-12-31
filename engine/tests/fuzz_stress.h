/* The fuzz mode stress-model. The input is the stress model. The circuit, the
 * plan and the requirements are those of fuzz_rail_board.h, and the rail model
 * below is the seed valid.json of the mode rail-model. */
#ifndef COPPERLINE_FUZZ_STRESS_H
#define COPPERLINE_FUZZ_STRESS_H

#include <stdlib.h>
#include "../src/stress.h"
#include "fuzz_rail_board.h"

static const char stress_rails[] =
    "{\"schema\":\"copperline.rail-model.v1\",\"plan\":\"p\",\"requirements\":\"r\",\"cases\":[\"nominal\"],\"rails\":[{\"net\":\"V5\",\"return\":\"GND\","
    "\"peak_rule\":\"all_coincide\",\"evidence\":\"e\"},{\"net\":\"V3\",\"return\":\"GND\",\"peak_rule\":\"one_at_a_time\",\"requirements\":[\"PWR-1\"],"
    "\"ready_after\":\"V5\",\"ready\":{\"cases\":[\"nominal\"],\"min\":0.5,\"max\":2,\"unit\":\"ms\",\"evidence\":\"e\"},\"evidence\":\"e\"}],"
    "\"returns\":[{\"net\":\"GND\",\"continuous\":{\"cases\":[\"nominal\"],\"min\":2,\"unit\":\"A\",\"evidence\":\"e\"},"
    "\"startup\":{\"cases\":[\"nominal\"],\"min\":2,\"unit\":\"A\",\"evidence\":\"e\"},\"peak\":{\"cases\":[\"nominal\"],\"min\":2,\"unit\":\"A\","
    "\"evidence\":\"e\"}}],\"sources\":[{\"id\":\"host\",\"component\":\"c_j1\",\"kind\":\"external\",\"pins\":[\"1\"],"
    "\"voltage\":{\"cases\":[\"nominal\"],\"min\":4.75,\"max\":5.25,\"unit\":\"V\",\"evidence\":\"e\"},\"evidence\":\"e\","
    "\"continuous\":{\"cases\":[\"nominal\"],\"min\":0.5,\"unit\":\"A\",\"evidence\":\"e\"},\"startup\":{\"cases\":[\"nominal\"],\"min\":0.8,"
    "\"unit\":\"A\",\"evidence\":\"e\"},\"peak\":{\"cases\":[\"nominal\"],\"min\":0.9,\"unit\":\"A\",\"evidence\":\"e\"}},{\"id\":\"ldo\","
    "\"component\":\"c_u1\",\"kind\":\"linear\",\"pins\":[\"3\"],\"input_pins\":[\"1\"],\"supply\":{\"cases\":[\"nominal\"],\"min\":4.5,\"max\":5.5,"
    "\"unit\":\"V\",\"evidence\":\"e\"},\"voltage\":{\"cases\":[\"nominal\"],\"min\":3.2,\"max\":3.4,\"unit\":\"V\",\"evidence\":\"e\"},"
    "\"dropout\":{\"cases\":[\"nominal\"],\"max\":0.3,\"unit\":\"V\",\"evidence\":\"e\"},\"quiescent\":{\"cases\":[\"nominal\"],\"max\":0.005,"
    "\"unit\":\"A\",\"evidence\":\"e\"},\"evidence\":\"e\",\"continuous\":{\"cases\":[\"nominal\"],\"min\":0.3,\"unit\":\"A\",\"evidence\":\"e\"},"
    "\"startup\":{\"cases\":[\"nominal\"],\"min\":0.35,\"unit\":\"A\",\"evidence\":\"e\"},\"peak\":{\"cases\":[\"nominal\"],\"min\":0.35,\"unit\":\"A\","
    "\"evidence\":\"e\"}}],\"loads\":[{\"id\":\"mcu\",\"components\":[\"c_u2\"],\"pins\":[\"1\"],\"supply\":{\"cases\":[\"nominal\"],\"min\":3,\"max\":3.6,"
    "\"unit\":\"V\",\"evidence\":\"e\"},\"continuous\":{\"cases\":[\"nominal\"],\"max\":0.1,\"unit\":\"A\",\"evidence\":\"e\"},"
    "\"startup\":{\"cases\":[\"nominal\"],\"max\":0.12,\"unit\":\"A\",\"evidence\":\"e\"},\"peak\":{\"cases\":[\"nominal\"],\"max\":0.14,\"unit\":\"A\","
    "\"evidence\":\"e\"}},{\"id\":\"pull\",\"components\":[\"c_r1\"],\"pins\":[\"1\"],\"no_load\":\"pull-up\"}],\"interfaces\":[{\"net\":\"TX\","
    "\"evidence\":\"e\"},{\"net\":\"SDA\",\"evidence\":\"e\"}],\"ports\":[{\"id\":\"tx\",\"components\":[\"c_u2\"],\"pins\":[\"3\"],\"role\":\"output\","
    "\"supply_pin\":\"1\",\"voh\":{\"cases\":[\"nominal\"],\"of_supply\":0.8,\"min\":0,\"unit\":\"V\",\"evidence\":\"e\"},\"vol\":{\"cases\":[\"nominal\"],"
    "\"max\":0.4,\"unit\":\"V\",\"evidence\":\"e\"},\"evidence\":\"e\"},{\"id\":\"rx\",\"components\":[\"c_j1\"],\"pins\":[\"3\"],\"role\":\"input\","
    "\"supply_pin\":\"1\",\"vih\":{\"cases\":[\"nominal\"],\"min\":2,\"unit\":\"V\",\"evidence\":\"e\"},\"vil\":{\"cases\":[\"nominal\"],\"max\":0.8,"
    "\"unit\":\"V\",\"evidence\":\"e\"},\"input_max\":{\"cases\":[\"nominal\"],\"max\":5.5,\"unit\":\"V\",\"evidence\":\"e\"},"
    "\"unpowered_max\":{\"cases\":[\"nominal\"],\"max\":3.6,\"unit\":\"V\",\"evidence\":\"e\"},\"evidence\":\"e\"},{\"id\":\"sda\","
    "\"components\":[\"c_u2\",\"c_j1\"],\"pins\":[\"4\"],\"role\":\"open_drain_io\",\"supply_pin\":\"1\",\"vol\":{\"cases\":[\"nominal\"],\"max\":0.4,"
    "\"unit\":\"V\",\"evidence\":\"e\"},\"vih\":{\"cases\":[\"nominal\"],\"of_supply\":0.7,\"min\":0,\"unit\":\"V\",\"evidence\":\"e\"},"
    "\"vil\":{\"cases\":[\"nominal\"],\"of_supply\":0.3,\"max\":0,\"unit\":\"V\",\"evidence\":\"e\"},\"input_max\":{\"cases\":[\"nominal\"],\"max\":5.5,"
    "\"unit\":\"V\",\"evidence\":\"e\"},\"unpowered_max\":{\"cases\":[\"nominal\"],\"max\":3.6,\"unit\":\"V\",\"evidence\":\"e\"},\"evidence\":\"e\"},"
    "{\"id\":\"pu\",\"components\":[\"c_r1\"],\"pins\":[\"2\"],\"role\":\"pull_up\",\"supply_pin\":\"1\",\"drop\":{\"cases\":[\"nominal\"],\"max\":0.02,"
    "\"unit\":\"V\",\"evidence\":\"e\"},\"evidence\":\"e\"}],\"connectors\":[{\"component\":\"c_j1\",\"mating_part\":\"M-1\",\"contacts\":[{\"pin\":\"1\","
    "\"net\":\"V5\",\"role\":\"power_in\",\"mate_pin\":\"1\",\"mate_role\":\"power_out\"},{\"pin\":\"2\",\"net\":\"GND\",\"role\":\"return\","
    "\"mate_pin\":\"2\",\"mate_role\":\"return\"},{\"pin\":\"3\",\"net\":\"TX\",\"role\":\"signal_out\",\"mate_pin\":\"3\",\"mate_role\":\"signal_in\"},"
    "{\"pin\":\"4\",\"net\":\"SDA\",\"role\":\"bidirectional\",\"mate_pin\":\"4\",\"mate_role\":\"bidirectional\"}],\"evidence\":\"e\"}],"
    "\"sequences\":[{\"id\":\"s\",\"first\":\"V5\",\"then\":\"V3\",\"delay\":{\"cases\":[\"nominal\"],\"min\":0,\"max\":2,\"unit\":\"ms\","
    "\"evidence\":\"e\"},\"evidence\":\"e\"}],\"out_of_scope\":[]}";

static CpStressRun fuzz_stress; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

/* Read the fixed sources and evaluate the rail check. */
static bool stress_sources(void)
{
    CpPlanError error;
    CpRailRun *rails = &fuzz_stress.rails;
    CpRailFacts *facts = &rails->facts;
    cp_circuit_graph_init(&facts->graph);
    if (!cp_rail_model_load(stress_rails, sizeof stress_rails - 1U,
                            &rails->work.tree, &facts->model, &error)
        || !cp_schem_plan_load(rail_plan, sizeof rail_plan - 1U,
                               &rails->work.tree, &facts->plan, &error)
        || !cp_circuit_import_json(rail_circuit, sizeof rail_circuit - 1U,
                                   &rails->work.circuit, &facts->graph,
                                   &rails->error.error)
        || cp_requirements_load(rail_requirements,
                                sizeof rail_requirements - 1U,
                                &facts->requirements) != CP_REQ_LOAD_OK
        || !cp_rail_bind(facts, &rails->error)) {
        return false;
    }
    cp_rail_bind_finish(facts);
    for (size_t i = 0U; i < facts->model.count; ++i) {
        facts->model.items[i].review = CP_RAIL_REVIEW_CURRENT;
    }
    cp_rail_evaluate(facts, NULL, &rails->check);
    return true;
}

/* Accept each review, so the input reaches all rules. */
static void fuzz_stress_text(const char *text, size_t len, CpJsonTree *tree,
                             unsigned *sink)
{
    CpPlanError error;
    CpSink report;
    char out[4096];
    if (!cp_stress_model_load(text, len, tree, &fuzz_stress.facts.model,
                              &error)) {
        *sink ^= (unsigned)(unsigned char)error.reason[0];
        return;
    }
    if (!stress_sources()) {
        abort();
    }
    if (!cp_stress_bind(&fuzz_stress.rails.facts, &fuzz_stress.facts,
                        &fuzz_stress.error)) {
        *sink ^= (unsigned)(unsigned char)fuzz_stress.error.path[0];
        return;
    }
    cp_stress_bind_finish(&fuzz_stress.rails.facts, &fuzz_stress.facts);
    for (size_t i = 0U; i < fuzz_stress.facts.model.count; ++i) {
        fuzz_stress.facts.model.items[i].review = CP_RAIL_REVIEW_CURRENT;
    }
    cp_stress_evaluate(&fuzz_stress);
    if (fuzz_stress.check.ok
        && (fuzz_stress.check.counts.fail != 0U
            || fuzz_stress.check.counts.not_checked != 0U
            || fuzz_stress.check.counts.pass == 0U)) {
        abort();
    }
    *sink ^= (unsigned)(fuzz_stress.check.counts.pass & 0xFFU);
    cp_sink_buffer(&report, out, sizeof out);
    *sink ^= (unsigned)cp_stress_report_write_sink(&fuzz_stress, &report);
}

#endif
