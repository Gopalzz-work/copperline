#include "schem_overview.h"
#include "schem_run.h"
#include "schem_symbol.h"
#include "text.h"

/* The report, the manifest and the pin comparison use the same writers. No
 * file of the project has an absolute path or a time. */

typedef struct {
    const char *code;
    const char *message;
} Limit;

static const Limit limits[] = {
    {"reviewer", "Copperline did not check who wrote a reviewed statement. The statement is not an approval."},
    {"circuit_statements", "A statement of the circuit with the result not_compared has no counterpart in the plan or the part record. These are supplier numbers, ratings and secondary values. For the result amount_only the amounts are equal, but only one side has the text in the list amount_only, for example a tolerance."},
    {"circuit_attributes", "The other fields of the circuit are not read and not compared, for example do_not_connect, must_be_connected and ftype. See docs/circuit-json.md."},
    {"alternate_functions", "The part record does not state alternate pin functions. A generated symbol has none."},
    {"earlier_sheet_edits", "Edits in the sheets of the previous revision were not read and are not in the new project."},
    {"electrical_rules", "Copperline did not run the electrical rules check. Run it in KiCad."},
    {"readability", "The placement is simple. No person reviewed the sheets."}};

const char *cp_schem_origin_name(CpSchemOrigin origin)
{
    switch (origin) {
    case CP_ORIGIN_STOCK:
        return "stock";
    case CP_ORIGIN_GENERATED:
        return "generated";
    case CP_ORIGIN_KEPT:
        return "kept";
    case CP_ORIGIN_NONE:
    default:
        return "none";
    }
}

/* Parts */

static void write_statement(CpJsonWriter *w, const CpSchemPart *p)
{
    if (!cp_text_is(p->miss_basis, "reviewed_rejection")) {
        cp_json_write_null(w, "reviewed_statement");
        return;
    }
    cp_json_write_object(w, "reviewed_statement");
    cp_json_write_text(w, "reviewer", p->reviewer);
    cp_json_write_text(w, "date", p->review_date);
    cp_json_write_text(w, "reason", p->review_reason);
    cp_json_write_text(w, "identity", "not_verified");
    cp_json_write_end(w);
}

static void write_source(CpJsonWriter *w, const CpSchemPart *p)
{
    cp_json_write_object(w, "evidence");
    cp_json_write_text(w, "title", p->source_title);
    cp_json_write_text(w, "locator", p->source_locator);
    cp_json_write_text(w, "revision", p->source_revision);
    cp_json_write_text(w, "sha256", p->source_sha256);
    cp_json_write_text(w, "pins", p->pin_evidence);
    cp_json_write_end(w);
}

static void write_part(CpJsonWriter *w, const CpSchemRun *run,
                       const CpSchemPart *p)
{
    bool local = (bool)(p->local.length > 0U);
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "id", p->id);
    cp_json_write_text(w, "manufacturer", p->manufacturer);
    cp_json_write_text(w, "orderable_id", p->orderable_id);
    cp_json_write_text(w, "outcome", p->outcome);
    cp_json_write_text(w, "reason", p->reason);
    cp_json_write_optional(w, "miss_basis", p->miss_basis);
    write_statement(w, p);
    cp_json_write_text(w, "origin", cp_schem_origin_name(p->origin));
    cp_json_write_bool(w, "edited_after_generation", p->hand_edited);
    cp_json_write_text(w, "library_id", p->library_id);
    cp_json_write_text(w, "library_revision", run->toolchain.exact_build);
    cp_json_write_optional(w, "library_hash", local ? "" : p->library_hash);
    cp_json_write_text(w, "definition_hash", p->definition_hash);
    cp_json_write_optional(w, "generated_hash", p->generated_hash);
    cp_json_write_text(w, "footprint", p->footprint);
    cp_json_write_text(w, "package", p->package);
    cp_json_write_text(w, "record_hash", p->record_hash);
    cp_json_write_text(w, "content_hash", p->content_hash);
    cp_json_write_text(w, "binding", p->binding_digest);
    write_source(w, p);
    cp_json_write_uint(w, "units", (unsigned long long)p->unit_count);
    cp_json_write_uint(w, "pins", (unsigned long long)p->record_pin_count);
    cp_json_write_end(w);
}

static void write_parts(CpJsonWriter *w, const CpSchemRun *run)
{
    cp_json_write_array(w, "parts");
    for (size_t i = 0U; i < run->design.part_count; ++i) {
        write_part(w, run, &run->design.parts[i]);
    }
    cp_json_write_end(w);
}

/* Local symbols without a part, which stay in the project library. */
static void write_kept(CpJsonWriter *w, const CpSchematic *d)
{
    cp_json_write_array(w, "kept_symbols");
    for (size_t i = 0U; i < d->kept_count; ++i) {
        const CpSchemKeptSymbol *k = &d->kept[i];
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "id", k->id);
        cp_json_write_text(w, "manufacturer", k->manufacturer);
        cp_json_write_text(w, "orderable_id", k->orderable_id);
        cp_json_write_text(w, "origin", cp_schem_origin_name(CP_ORIGIN_KEPT));
        cp_json_write_bool(w, "edited_after_generation", k->hand_edited);
        cp_json_write_text(w, "library_id", k->library_id);
        cp_json_write_text(w, "content_hash", k->content_hash);
        cp_json_write_text(w, "definition_hash", k->definition_hash);
        cp_json_write_optional(w, "generated_hash", k->generated_hash);
        cp_json_write_optional(w, "miss_basis", k->miss_basis);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

/* The symbol was accepted only when each pin agrees with the record, so the
 * list shows both sides and gives no separate result. */
static void write_symbol_pins(CpJsonWriter *w, const CpSchematic *d,
                              const CpSchemPart *p, size_t record)
{
    cp_json_write_array(w, "symbol");
    for (size_t i = 0U; i < p->symbol_pin_count; ++i) {
        const CpSchemSymbolPin *pin = &d->symbol_pins[p->symbol_pin_start + i];
        if (pin->record != record) {
            continue;
        }
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "number", pin->number);
        cp_json_write_text(w, "name", pin->name);
        cp_json_write_text(w, "type", cp_pin_type_name(pin->type));
        cp_json_write_uint(w, "unit", (unsigned long long)pin->unit);
        cp_json_write_bool(w, "hidden", pin->hidden);
        cp_json_write_bool(w, "alternates", pin->alternates);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_pins(CpJsonWriter *w, const CpSchematic *d,
                       const CpSchemPart *p)
{
    cp_json_write_array(w, "pins");
    for (size_t i = 0U; i < p->record_pin_count; ++i) {
        size_t record = p->record_pin_start + i;
        const CpSchemRecordPin *pin = &d->record_pins[record];
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "number", pin->number);
        cp_json_write_text(w, "function", pin->function);
        cp_json_write_text(w, "type", cp_pin_type_name(pin->type));
        cp_json_write_uint(w, "unit", (unsigned long long)pin->unit);
        cp_json_write_text(w, "polarity", cp_polarity_name(pin->polarity));
        cp_json_write_bool(w, "exposed_pad", pin->exposed_pad);
        cp_json_write_bool(w, "no_connect", pin->no_connect);
        write_symbol_pins(w, d, p, record);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_comparison(CpJsonWriter *w, const CpSchemRun *run)
{
    cp_json_write_array(w, "pin_comparison");
    for (size_t i = 0U; i < run->design.part_count; ++i) {
        const CpSchemPart *p = &run->design.parts[i];
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "part", p->id);
        cp_json_write_text(w, "library_id", p->library_id);
        cp_json_write_text(w, "origin", cp_schem_origin_name(p->origin));
        write_pins(w, &run->design, p);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

/* Design */

static const char *source_name(CpValueSource source)
{
    if (source == CP_VALUE_PLAN) {
        return "plan";
    }
    return source == CP_VALUE_CIRCUIT ? "circuit" : "part";
}

static const char *result_name(CpStatementResult result)
{
    switch (result) {
    case CP_STATEMENT_EQUAL:
        return "equal";
    case CP_STATEMENT_USED:
        return "used";
    case CP_STATEMENT_OVERRIDDEN:
        return "overridden";
    case CP_STATEMENT_AMOUNT_ONLY:
        return "amount_only";
    case CP_STATEMENT_NOT_COMPARED:
    default:
        return "not_compared";
    }
}

/* The part numbers and values that the circuit states for one component. */
static void write_statements(CpJsonWriter *w, const CpSchematic *d,
                             const CpCircuitComponent *c)
{
    cp_json_write_array(w, "circuit");
    for (size_t i = 0U; i < c->statement_count; ++i) {
        size_t at = c->statement_start + i;
        const CpCircuitStatement *s = &d->graph.statements[at];
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "field", cp_circuit_field_name(s->field));
        if (s->supplier[0] != '\0') {
            cp_json_write_text(w, "supplier", s->supplier);
        }
        cp_json_write_text(w, "value", s->text);
        cp_json_write_text(w, "result", result_name(d->statements[at].result));
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_override(CpJsonWriter *w, const CpSchemRun *run,
                           size_t component, size_t at) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSchematic *d = &run->design;
    const CpCircuitStatement *s = &d->graph.statements[at];
    const CpSchemComponent *own = &d->components[component];
    if (d->statements[at].result != CP_STATEMENT_OVERRIDDEN) {
        return;
    }
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "component",
                       d->graph.components[component].source_component_id);
    cp_json_write_text(w, "field", cp_circuit_field_name(s->field));
    cp_json_write_text(w, "circuit", s->text);
    cp_json_write_text(w, "project", s->field == CP_FIELD_PART_NUMBER
        ? d->parts[own->part].orderable_id : own->value);
    cp_json_write_text(w, "reason",
        run->plan.overrides[d->statements[at].override].reason);
    cp_json_write_end(w);
}

static void write_partial(CpJsonWriter *w, const CpSchematic *d,
                          size_t component, size_t at) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpCircuitStatement *s = &d->graph.statements[at];
    const CpSchemStatement *own = &d->statements[at];
    const char *value = d->components[component].value;
    if (own->result != CP_STATEMENT_AMOUNT_ONLY) {
        return;
    }
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "component",
                       d->graph.components[component].source_component_id);
    cp_json_write_text(w, "field", cp_circuit_field_name(s->field));
    cp_json_write_text(w, "circuit", s->text);
    cp_json_write_text(w, "project", value);
    cp_json_write_text(w, "only_in", own->rest_in_value ? "project"
                                                        : "circuit");
    cp_json_write_text(w, "text", own->rest_in_value ? &value[own->rest]
                                                     : &s->text[own->rest]);
    cp_json_write_end(w);
}

/* Each statement with an equal amount and with a text that nothing compared,
 * because only the circuit or only the project has it. */
static void write_amount_only(CpJsonWriter *w, const CpSchematic *d)
{
    cp_json_write_array(w, "amount_only");
    for (size_t i = 0U; i < d->graph.component_count; ++i) {
        const CpCircuitComponent *c = &d->graph.components[i];
        for (size_t k = 0U; k < c->statement_count; ++k) {
            write_partial(w, d, i, c->statement_start + k);
        }
    }
    cp_json_write_end(w);
}

/* Each value of the circuit that the project does not have, with the value of
 * the project and the reason of the plan. */
static void write_overrides(CpJsonWriter *w, const CpSchemRun *run)
{
    const CpSchematic *d = &run->design;
    cp_json_write_array(w, "overrides");
    for (size_t i = 0U; i < d->graph.component_count; ++i) {
        const CpCircuitComponent *c = &d->graph.components[i];
        for (size_t k = 0U; k < c->statement_count; ++k) {
            write_override(w, run, i, c->statement_start + k);
        }
    }
    cp_json_write_end(w);
}

static void write_components(CpJsonWriter *w, const CpSchematic *d)
{
    cp_json_write_array(w, "components");
    for (size_t i = 0U; i < d->graph.component_count; ++i) {
        const CpSchemComponent *c = &d->components[i];
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "component",
                           d->graph.components[i].source_component_id);
        cp_json_write_text(w, "instance", d->instances[c->instance].path);
        cp_json_write_text(w, "name", d->graph.components[i].display_reference);
        cp_json_write_text(w, "reference", c->reference);
        cp_json_write_text(w, "part", d->parts[c->part].id);
        cp_json_write_text(w, "value", c->value);
        cp_json_write_text(w, "value_source", source_name(c->value_source));
        cp_json_write_bool(w, "fitted", c->fitted);
        write_statements(w, d, &d->graph.components[i]);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

/* The budget of the manifest is checked before the layout, and the state is then
 * the one with the longest name. */
static const char *index_name(CpPinIndex state)
{
    switch (state) {
    case CP_INDEX_ON_SHEET:
        return "on_sheet";
    case CP_INDEX_OMITTED:
        return "omitted";
    case CP_INDEX_NOT_APPLICABLE:
    default:
        return "not_applicable";
    }
}

static void write_sheets(CpJsonWriter *w, const CpSchematic *d)
{
    cp_json_write_array(w, "sheets");
    for (size_t i = 0U; i < d->instance_count; ++i) {
        const CpSchemInstance *instance = &d->instances[i];
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "instance", instance->path);
        cp_json_write_text(w, "file", d->sheets[instance->sheet].file);
        cp_json_write_text(w, "uuid", instance->uuid);
        cp_json_write_text(w, "pin_index",
                           index_name(d->sheets[instance->sheet].pin_index));
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static const char *route_name(CpOverviewRoute route)
{
    static const char *const names[] = {"none", "straight_wire", "power_lane",
        "forward_lane", "feedback_lane", "labels", "labels", "labels",
        "labels"};
    return names[(size_t)route];
}

/* Why a path has labels, or an empty text. */
static const char *route_reason(CpOverviewRoute route)
{
    static const char *const names[] = {"", "", "", "", "", "part_on_sheet",
        "more_than_one_row", "too_many_lanes", "paper_too_small"};
    return names[(size_t)route];
}

static void write_overview(CpJsonWriter *w, const CpSchematic *d, size_t sheet)
{
    const CpSchemSheet *s = &d->sheets[sheet];
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "file", s->file);
    cp_json_write_text(w, "order_search", cp_overview_order_complete(sheet)
                                              ? "complete" : "budget_reached");
    cp_json_write_array(w, "paths");
    for (size_t i = 0U; i < s->net_count; ++i) {
        CpOverviewRoute route = cp_overview_route(s->net_start + i);
        if (route == CP_ROUTE_NONE) {
            continue;
        }
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "net", d->nets[s->net_start + i].name);
        cp_json_write_text(w, "path", route_name(route));
        cp_json_write_optional(w, "reason", route_reason(route));
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
    cp_json_write_end(w);
}

/* How each overview shows its paths. A path with labels is a long jump. */
static void write_overviews(CpJsonWriter *w, const CpSchematic *d)
{
    cp_json_write_array(w, "overviews");
    for (size_t i = 0U; i < d->sheet_count; ++i) {
        if (d->sheets[i].style == CP_STYLE_OVERVIEW) {
            write_overview(w, d, i);
        }
    }
    cp_json_write_end(w);
}

/* Pins without a net: the ones with a mark, or the ones that stay visible as
 * open. */
static void write_open(CpJsonWriter *w, const char *key, const CpSchematic *d,
                       bool marked)
{
    cp_json_write_array(w, key);
    for (size_t i = 0U; i < d->graph.pin_count; ++i) {
        const CpCircuitPin *pin = &d->graph.pins[i];
        if (pin->net_index >= 0 || d->no_connect[i] != marked) {
            continue;
        }
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "port", pin->source_port_id);
        cp_json_write_text(w, "reference",
                           d->components[pin->component_index].reference);
        if (d->graph.components[pin->component_index].stated_numbers) {
            cp_json_write_text(w, "pin", pin->number);
        } else {
            cp_json_write_uint(w, "pin", (unsigned long long)pin->pin_number);
        }
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_toolchain(CpJsonWriter *w, const CpSchemRun *run)
{
    cp_json_write_object(w, "toolchain");
    cp_json_write_text(w, "adapter", "kicad");
    cp_json_write_text(w, "profile_id", cp_adapter_profile_id());
    cp_json_write_text(w, "build", run->toolchain.exact_build);
    cp_json_write_text(w, "symbols", run->toolchain.symbols.fingerprint);
    cp_json_write_text(w, "footprints", run->toolchain.footprints.fingerprint);
    cp_json_write_end(w);
}

static void write_checks(CpJsonWriter *w, const CpSchemProof *proof)
{
    cp_json_write_object(w, "readback");
    cp_json_write_text(w, "status", "equal");
    cp_json_write_uint(w, "instances", (unsigned long long)proof->instances);
    cp_json_write_uint(w, "components", (unsigned long long)proof->components);
    cp_json_write_uint(w, "units", (unsigned long long)proof->units);
    cp_json_write_uint(w, "pins", (unsigned long long)proof->pins);
    cp_json_write_uint(w, "nets", (unsigned long long)proof->nets);
    cp_json_write_uint(w, "open_pins", (unsigned long long)proof->open_pins);
    cp_json_write_uint(w, "no_connects",
                       (unsigned long long)proof->no_connects);
    cp_json_write_uint(w, "power_flags",
                       (unsigned long long)proof->power_flags);
    cp_json_write_uint(w, "definitions",
                       (unsigned long long)proof->definitions);
    cp_json_write_uint(w, "identifiers",
                       (unsigned long long)proof->identifiers);
    cp_json_write_end(w);
}

static void write_drawings(CpJsonWriter *w, const CpSchemDrawings *d)
{
    cp_json_write_object(w, "drawings");
    cp_json_write_text(w, "status", d->available ? "available"
                                                 : "not_available");
    cp_json_write_optional(w, "reason", d->reason);
    cp_json_write_optional(w, "directory", d->available ? "copperline-review"
                                                        : "");
    cp_json_write_array(w, "files");
    for (size_t i = 0U; i < d->count; ++i) {
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "name", d->names[i]);
        cp_json_write_text(w, "hash", d->hashes[i]);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
    cp_json_write_end(w);
}

static void write_files(CpJsonWriter *w, const CpSchemRun *run)
{
    cp_json_write_array(w, "files");
    for (size_t i = 0U; i < run->file_count; ++i) {
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "name", run->files[i].name);
        cp_json_write_text(w, "hash", run->files[i].hash);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_differences(CpJsonWriter *w, const char *key,
                              const CpSymbolDifferences *list)
{
    cp_json_write_object(w, key);
    cp_json_write_uint(w, "count", (unsigned long long)list->count);
    cp_json_write_bool(w, "complete", list->complete);
    cp_json_write_array(w, "items");
    for (size_t i = 0U; i < list->stored; ++i) {
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "item", list->items[i].item);
        cp_json_write_optional(w, "before", list->items[i].before);
        cp_json_write_optional(w, "after", list->items[i].after);
        cp_json_write_bool(w, "excerpt", list->items[i].excerpt);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
    cp_json_write_end(w);
}

/* The manifest has the hashes only. The report also has each difference. */
static void write_symbols(CpJsonWriter *w, const CpSchemChanges *changes,
                          bool details)
{
    cp_json_write_array(w, "symbols");
    for (size_t i = 0U; i < changes->symbol_count; ++i) {
        const CpSchemSymbolReview *s = &changes->symbols[i];
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "part", s->part);
        cp_json_write_text(w, "library_id", s->library_id);
        cp_json_write_optional(w, "current_hash", s->current_hash);
        cp_json_write_optional(w, "generated_hash", s->generated_hash);
        cp_json_write_bool(w, "edited_after_generation", s->edited);
        cp_json_write_optional(w, "replacement_id", s->replacement_id);
        cp_json_write_optional(w, "replacement_hash", s->replacement_hash);
        if (details && s->edit_known) {
            write_differences(w, "edit", &s->edit);
        } else if (details) {
            cp_json_write_null(w, "edit");
        }
        if (details && s->replacement_known) {
            write_differences(w, "replacement", &s->difference);
        } else if (details) {
            cp_json_write_null(w, "replacement");
        }
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_changes(CpJsonWriter *w, const CpSchemChanges *changes,
                          bool details)
{
    if (changes->count == 0U) {
        cp_json_write_null(w, "changes");
        return;
    }
    cp_json_write_object(w, "changes");
    cp_json_write_text(w, "digest", changes->digest);
    cp_json_write_array(w, "items");
    for (size_t i = 0U; i < changes->count; ++i) {
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "part", changes->items[i].part);
        cp_json_write_text(w, "item", changes->items[i].item);
        cp_json_write_optional(w, "previous", changes->items[i].before);
        cp_json_write_optional(w, "current", changes->items[i].after);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
    write_symbols(w, changes, details);
    cp_json_write_end(w);
}

static void write_limits(CpJsonWriter *w)
{
    cp_json_write_array(w, "not_checked");
    for (size_t i = 0U; i < sizeof limits / sizeof limits[0]; ++i) {
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "code", limits[i].code);
        cp_json_write_text(w, "message", limits[i].message);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_project(CpJsonWriter *w, const CpSchemRun *run)
{
    cp_json_write_text(w, "authority", "draft");
    cp_json_write_text(w, "project", run->design.project);
    cp_json_write_optional(w, "revision", run->design.revision);
    cp_json_write_object(w, "input");
    cp_json_write_text(w, "plan_hash", run->plan_hash);
    cp_json_write_text(w, "circuit_hash", run->circuit_hash);
    cp_json_write_end(w);
    write_toolchain(w, run);
    write_parts(w, run);
    write_kept(w, &run->design);
    write_components(w, &run->design);
    write_overrides(w, run);
    write_amount_only(w, &run->design);
    write_sheets(w, &run->design);
    write_overviews(w, &run->design);
    write_open(w, "no_connects", &run->design, true);
    write_open(w, "open_pins", &run->design, false);
    write_checks(w, &run->proof);
    write_drawings(w, &run->drawings);
    write_files(w, run);
    write_limits(w);
}

bool cp_schem_manifest_write(const CpSchemRun *run, CpSink *sink)
{
    if (run == NULL || sink == NULL) {
        return false;
    }
    CpJsonWriter w;
    cp_json_write_init_sink(&w, sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", "copperline.schematic-manifest.v1");
    write_project(&w, run);
    write_changes(&w, &run->changes, false);
    cp_json_write_end(&w);
    return cp_json_write_finish(&w);
}

bool cp_schem_pins_write(const CpSchemRun *run, CpSink *sink)
{
    if (run == NULL || sink == NULL) {
        return false;
    }
    CpJsonWriter w;
    cp_json_write_init_sink(&w, sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", "copperline.pin-comparison.v1");
    write_comparison(&w, run);
    cp_json_write_end(&w);
    return cp_json_write_finish(&w);
}

/* Report */

static void write_error(CpJsonWriter *w, const CpSchemRun *run)
{
    const CpError *error = &run->error.error;
    if (error->status == CP_STATUS_OK) {
        cp_json_write_null(w, "error");
        return;
    }
    cp_json_write_object(w, "error");
    cp_json_write_text(w, "category", error->category);
    cp_json_write_text(w, "reason", error->reason);
    cp_json_write_optional(w, "subject", run->error.subject);
    cp_json_write_text(w, "message", error->message);
    cp_json_write_text(w, "recovery", error->recovery);
    cp_json_write_end(w);
}

static const char *status_name(const CpSchemRun *run)
{
    if (run->published) {
        return "generated";
    }
    return run->preview ? "review_required" : "refused";
}

static const char *summary(const CpSchemRun *run)
{
    if (run->published) {
        return "The project is a draft. The files have the components, pins, nets and values of this report. See overrides, amount_only and not_checked for the statements of the input that differ or were not compared.";
    }
    return run->preview
        ? "The symbols of the previous revision need a decision. Nothing was written."
        : "No project was written.";
}

bool cp_schem_report_write(const CpSchemRun *run, FILE *out)
{
    if (run == NULL || out == NULL) {
        return false;
    }
    CpJsonWriter w;
    cp_json_write_init(&w, out);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", "copperline.schematic.v1");
    cp_json_write_text(&w, "operation", "generate_schematic");
    cp_json_write_bool(&w, "ok", (bool)(run->published
        && run->error.error.status == CP_STATUS_OK));
    cp_json_write_text(&w, "status", status_name(run));
    cp_json_write_text(&w, "summary", summary(run));
    if (run->published) {
        cp_json_write_text(&w, "destination", run->destination);
        write_project(&w, run);
        write_comparison(&w, run);
    }
    write_changes(&w, &run->changes, true);
    write_error(&w, run);
    cp_json_write_end(&w);
    return cp_json_write_finish(&w);
}
