#include "schem_run.h"
#include "inspect.h"
#include "schem_symbol.h"
#include "text.h"

/* One generation: load the plan and the circuit, resolve the parts, join them
 * and publish the files. */

static bool unreadable(CpSchemRun *run, const char *subject)
{
    return cp_schem_refuse(&run->error, "unreadable_input", subject,
        "The file cannot be read inside the directory of the plan, or it exceeds the documented budget.");
}

static bool find_root(const CpSchemRequest *request, CpSchemRun *run,
                      char path[CP_PATH_CAP])
{
    return (bool)((cp_platform_canonical(path, request->plan)
                   && cp_path_dirname(run->root, path))
                  || unreadable(run, request->plan));
}

static bool load_plan(const CpSchemRequest *request, CpSchemRun *run)
{
    char path[CP_PATH_CAP];
    size_t length = 0U;
    if (!find_root(request, run, path)) {
        return false;
    }
    if (cp_project_read_bounded(run->root, path, run->work.text,
                                (size_t)CP_JSON_TREE_MAX_BYTES, &length)
        != CP_READ_OK) {
        return unreadable(run, request->plan);
    }
    cp_symbol_hash(run->work.text, length, run->plan_hash);
    if (!cp_schem_plan_load(run->work.text, length, &run->work.tree,
                            &run->plan, &run->plan_error)) {
        return cp_schem_refuse(&run->error, run->plan_error.reason,
            run->plan_error.path,
            "The plan does not agree with the schema copperline.schematic-plan.v1.");
    }
    return true;
}

static bool load_circuit(CpSchemRun *run)
{
    char path[CP_PATH_CAP];
    size_t length = 0U;
    CpError *error = &run->error.error;
    if (!cp_path_join(path, run->root, run->plan.circuit)
        || cp_project_read_bounded(run->root, path, run->work.text,
                                   (size_t)CP_CIRCUIT_MAX_BYTES, &length)
            != CP_READ_OK) {
        return unreadable(run, run->plan.circuit);
    }
    cp_symbol_hash(run->work.text, length, run->circuit_hash);
    cp_circuit_workspace_init(&run->circuit);
    cp_circuit_graph_init(&run->design.graph);
    if (!cp_circuit_import_json(run->work.text, length, &run->circuit,
                                &run->design.graph, error)) {
        (void)cp_copy(run->error.subject, sizeof run->error.subject,
                      run->plan.circuit);
        return false;
    }
    return true;
}

static bool load_previous(const CpSchemRequest *request, CpSchemRun *run)
{
    static const char name[] = "copperline-schematic.json";
    char path[CP_PATH_CAP];
    size_t length = 0U;
    if (request->previous == NULL) {
        return true;
    }
    if (!cp_platform_canonical(run->previous, request->previous)
        || !cp_path_join(path, run->previous, name)
        || cp_project_read_bounded(run->previous, path, run->work.text,
                                   (size_t)CP_SCHEM_MANIFEST_BYTES, &length)
            != CP_READ_OK
        || !cp_schem_old_load(run->work.text, length, &run->work.tree,
                              &run->old)) {
        return cp_schem_refuse(&run->error, "invalid_previous",
            request->previous,
            "The previous directory does not have a readable copperline-schematic.json.");
    }
    return true;
}

/* Clear only the state that a new run reads. The large buffers do not need
 * it. */
static void start(CpSchemRun *run)
{
    cp_zero_bytes(&run->plan, sizeof run->plan);
    cp_zero_bytes(&run->plan_error, sizeof run->plan_error);
    cp_zero_bytes(&run->old, sizeof run->old);
    cp_zero_bytes(&run->changes, sizeof run->changes);
    cp_zero_bytes(&run->proof, sizeof run->proof);
    cp_zero_bytes(&run->toolchain, sizeof run->toolchain);
    cp_zero_bytes(&run->error, sizeof run->error);
    cp_zero_bytes(run->design.parts, sizeof run->design.parts);
    cp_zero_bytes(run->design.components, sizeof run->design.components);
    cp_zero_bytes(run->design.no_connect, sizeof run->design.no_connect);
    run->design.project[0] = '\0';
    run->design.part_count = 0U;
    run->design.kept_count = 0U;
    run->design.record_pin_count = 0U;
    run->design.pad_count = 0U;
    run->design.symbol_pin_count = 0U;
    run->design.instance_count = 0U;
    run->design.sheet_count = 0U;
    run->design.net_count = 0U;
    run->design.definition_used = 0U;
    cp_circuit_graph_init(&run->design.graph);
    run->drawings.available = false;
    run->drawings.reason[0] = '\0';
    run->drawings.count = 0U;
    run->file_count = 0U;
    run->timeout_ms = CP_DEFAULT_TIMEOUT_MS;
    run->circuit_hash[0] = '\0';
    run->plan_hash[0] = '\0';
    run->root[0] = '\0';
    run->previous[0] = '\0';
    run->destination[0] = '\0';
    run->local_library = false;
    run->preview = false;
    run->published = false;
}

CpStatus cp_schem_design(const CpSchemRequest *request, CpSchemRun *run)
{
    if (request == NULL || request->plan == NULL || run == NULL) {
        return CP_STATUS_INTERNAL;
    }
    start(run);
    if (load_plan(request, run) && load_circuit(run)
        && cp_schem_resolve_parts(request, run)
        && cp_schem_model_build(&run->design, &run->plan, &run->error)) {
        return CP_STATUS_OK;
    }
    return run->error.error.status == CP_STATUS_OK
        ? CP_STATUS_INTERNAL : run->error.error.status;
}

CpStatus cp_schem_run(const CpSchemRequest *request, CpSchemRun *run)
{
    if (request == NULL || request->plan == NULL || request->output == NULL
        || run == NULL) {
        return CP_STATUS_INTERNAL;
    }
    start(run);
    if (!load_plan(request, run) || !load_circuit(run)
        || !load_previous(request, run)
        || !cp_schem_destination_check(request, run)
        || !cp_schem_resolve_parts(request, run)
        || (!run->preview
            && (!cp_schem_model_build(&run->design, &run->plan, &run->error)
                || !cp_schem_manifest_fits(run,
                       (size_t)CP_SCHEM_MANIFEST_BYTES)))) {
        return run->error.error.status == CP_STATUS_OK
            ? CP_STATUS_INTERNAL : run->error.error.status;
    }
    if (run->preview) {
        return CP_STATUS_GATE;
    }
    if (!cp_schem_publish(request, run)) {
        return run->error.error.status == CP_STATUS_OK
            ? CP_STATUS_INTERNAL : run->error.error.status;
    }
    return CP_STATUS_OK;
}
