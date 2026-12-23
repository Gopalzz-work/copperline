#include "json_write.h"
#include "sim_result.h"

static void write_quantity(CpJsonWriter *w, const char *key,
                           const CpQuantity *value, bool present)
{
    if (!present) {
        cp_json_write_null(w, key);
        return;
    }
    cp_json_write_object(w, key);
    cp_json_write_micro(w, "value", value->value_micro);
    cp_json_write_text(w, "unit", cp_unit_name(value->unit));
    cp_json_write_end(w);
}

static void write_solver(CpJsonWriter *w, const CpSimReport *r)
{
    cp_json_write_object(w, "solver");
    cp_json_write_text(w, "name", r->solver);
    cp_json_write_optional(w, "version", r->solver_version);
    cp_json_write_optional(w, "path", r->solver_path);
    cp_json_write_end(w);
}

static void write_inputs(CpJsonWriter *w, const CpSimReport *r)
{
    cp_json_write_array(w, "inputs");
    for (size_t i = 0U; i < r->input_count; ++i) {
        const CpSimInput *item = &r->inputs[i];
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "role", item->role);
        cp_json_write_text(w, "name", item->name);
        cp_json_write_text(w, "hash", item->hash);
        cp_json_write_optional(w, "revision", item->revision);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_ports(CpJsonWriter *w, const CpSimReport *r)
{
    cp_json_write_array(w, "ports");
    for (size_t i = 0U; i < r->port_count; ++i) {
        const CpSimPort *item = &r->ports[i];
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "name", item->name);
        cp_json_write_text(w, "model", item->model);
        cp_json_write_text(w, "variable", item->variable);
        cp_json_write_optional(w, "unit", item->unit);
        cp_json_write_optional(w, "net", item->net);
        cp_json_write_text(w, "pins", item->pins);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_assumptions(CpJsonWriter *w, const CpSimReport *r)
{
    cp_json_write_array(w, "assumptions");
    for (size_t i = 0U; i < r->assumption_count; ++i) {
        cp_json_write_text(w, NULL, r->assumptions[i]);
    }
    cp_json_write_end(w);
}

static const char *setting_name(CpSimSettingKind kind)
{
    if (kind == CP_SIM_SETTING_LOAD_MODE) {
        return "load_mode";
    }
    return kind == CP_SIM_SETTING_TOLERANCE ? "tolerance" : "condition";
}

static void write_settings(CpJsonWriter *w, const CpSimRun *run)
{
    cp_json_write_array(w, "settings");
    for (size_t i = 0U; i < run->setting_count; ++i) {
        const CpSimSetting *item = &run->settings[i];
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "kind", setting_name(item->kind));
        cp_json_write_text(w, "name", item->name);
        if (item->kind == CP_SIM_SETTING_LOAD_MODE) {
            cp_json_write_text(w, "mode", cp_load_mode_name(item->load_mode));
        } else {
            cp_json_write_micro(w, "value", item->value.value_micro);
            cp_json_write_text(w, "unit", cp_unit_name(item->value.unit));
        }
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_files(CpJsonWriter *w, const CpSimRun *run)
{
    cp_json_write_array(w, "files");
    for (size_t i = 0U; i < run->file_count; ++i) {
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "role", run->files[i].role);
        cp_json_write_text(w, "name", run->files[i].name);
        cp_json_write_text(w, "hash", run->files[i].hash);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_run(CpJsonWriter *w, const CpSimRun *run, size_t number)
{
    const bool reason = (bool)(run->reason != CP_SIM_REASON_NONE);
    cp_json_write_object(w, NULL);
    cp_json_write_uint(w, "run", number);
    cp_json_write_text(w, "operating_point",
                       cp_operating_point_name(run->point));
    cp_json_write_text(w, "state", cp_evidence_state_name(run->state));
    cp_json_write_optional(w, "reason",
                           reason ? cp_sim_reason_name(run->reason) : "");
    cp_json_write_optional(w, "detail", run->detail);
    write_settings(w, run);
    write_quantity(w, "measured", &run->measured, run->has_measured);
    if (run->has_measured
        && run->measured.value_micro != run->measured_high.value_micro) {
        write_quantity(w, "measured_high", &run->measured_high, true);
    }
    write_quantity(w, "margin", &run->margin, run->has_margin);
    write_files(w, run);
    cp_json_write_end(w);
}

/* The run numbers are those of the complete report, from 1. */
static void write_test(CpJsonWriter *w, const CpSimReport *r,
                       const CpSimTest *test)
{
    cp_json_write_object(w, NULL);
    cp_json_write_optional(w, "id", test->id);
    cp_json_write_text(w, "requirement", test->requirement);
    cp_json_write_text(w, "method", test->method);
    cp_json_write_text(w, "subject", test->subject);
    cp_json_write_text(w, "measurement",
                       cp_measurement_name(test->measurement));
    cp_json_write_optional(w, "measured_as", test->measured_as);
    cp_json_write_object(w, "limits");
    write_quantity(w, "min", &test->limits.min, test->limits.has_min);
    write_quantity(w, "max", &test->limits.max, test->limits.has_max);
    cp_json_write_end(w);
    cp_json_write_text(w, "state", cp_evidence_state_name(test->state));
    cp_json_write_array(w, "runs");
    for (size_t i = 0U; i < test->run_count; ++i) {
        const size_t index = test->first_run + i;
        write_run(w, &r->runs[index], index + 1U);
    }
    cp_json_write_end(w);
    cp_json_write_end(w);
}

static void write_tests(CpJsonWriter *w, const CpSimReport *r)
{
    cp_json_write_array(w, "tests");
    for (size_t i = 0U; i < r->test_count; ++i) {
        write_test(w, r, &r->tests[i]);
    }
    cp_json_write_end(w);
}

static void write_notes(CpJsonWriter *w, const CpSimReport *r)
{
    cp_json_write_array(w, "not_checked");
    for (size_t i = 0U; i < r->note_count; ++i) {
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "code", r->notes[i].code);
        cp_json_write_text(w, "message", r->notes[i].text);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_error(CpJsonWriter *w, const CpError *error)
{
    if (error->status == CP_STATUS_OK) {
        cp_json_write_null(w, "error");
        return;
    }
    cp_json_write_object(w, "error");
    cp_json_write_text(w, "category", error->category);
    cp_json_write_uint(w, "code", (unsigned long long)error->status);
    cp_json_write_text(w, "reason", error->reason);
    cp_json_write_text(w, "message", error->message);
    cp_json_write_text(w, "recovery", error->recovery);
    cp_json_write_end(w);
}

static const char *verdict(const CpSimReport *r)
{
    if (r->passed) {
        return "pass";
    }
    for (size_t i = 0U; i < r->test_count
                        && r->error.status == CP_STATUS_OK; ++i) {
        if (r->tests[i].state == CP_EVIDENCE_FAIL) {
            return "fail";
        }
    }
    return "incomplete";
}

/* The reviewer decides. No simulator result is an approval. */
bool cp_sim_report_write(const CpSimReport *report, CpSink *sink)
{
    CpJsonWriter w;
    if (report == NULL || sink == NULL) {
        return false;
    }
    cp_json_write_init_sink(&w, sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", "copperline.simulation.v1");
    cp_json_write_text(&w, "operation", report->operation);
    cp_json_write_bool(&w, "ok", (bool)(report->error.status == CP_STATUS_OK));
    cp_json_write_bool(&w, "complete", report->complete);
    cp_json_write_bool(&w, "changed", false);
    cp_json_write_text(&w, "verdict", verdict(report));
    cp_json_write_text(&w, "review", "not_verified");
    cp_json_write_text(&w, "summary", report->summary);
    cp_json_write_optional(&w, "output", report->output);
    write_solver(&w, report);
    write_inputs(&w, report);
    write_ports(&w, report);
    write_assumptions(&w, report);
    write_tests(&w, report);
    write_notes(&w, report);
    cp_json_write_optional(&w, "messages", report->messages);
    write_error(&w, &report->error);
    cp_json_write_end(&w);
    return cp_json_write_finish(&w);
}
