#include "json_write.h"
#include "drawings.h"
#include "schem_expect.h"
#include "text.h"

/* The report has no score. The electrical result and the findings about the
 * drawing are separate, and the overall result is the worse one. */

typedef struct {
    const char *code;
    const char *message;
} Limit;

static const Limit limits[] = {
    {"approval", "The drawings are drafts. A person must trace the signals and approve the circuit."},
    {"overview_paths", "The table of paths and the notes on an overview are not compared with the netlist."},
    {"stated_facts", "The facts file has statements of a person. Copperline compares only the pins, the nets and the test points."},
    {"text_areas", "The areas of texts are estimates of the KiCad font. The content of text boxes, tables, rule areas and pictures is not measured."},
    {"index_functions", "The column Function of a pin index on a sheet is not compared, because a part record can have another name than the symbol."},
    {"project_rules", "The rules check of KiCad uses the severities, the exclusions and the pin conflict map of the project."},
    {"circuit_function", "A clean rules check and a clear drawing do not prove that the circuit works."}};

size_t cp_drawings_limit_count(void)
{
    return sizeof limits / sizeof limits[0];
}

const char *cp_drawings_limit_message(size_t index)
{
    return index < cp_drawings_limit_count() ? limits[index].message : "";
}

const char *cp_drawings_electrical_result(const CpDrawings *drawings)
{
    if (!drawings->has_netlist || !drawings->has_rules) {
        return "incomplete";
    }
    if (drawings->rule_errors > 0U) {
        return "errors";
    }
    /* A rule that is off can hide an error, and a unit an unfitted part. */
    return drawings->rules_off > 0U || drawings->units.status != CP_STATUS_OK
        ? "incomplete" : "no_errors";
}

const char *cp_drawings_drawing_result(const CpDrawings *drawings)
{
    if (drawings->error_total > 0U) {
        return "errors";
    }
    if (drawings->drawing.status != CP_STATUS_OK || !drawings->has_netlist) {
        return "incomplete";
    }
    return drawings->warning_total > 0U ? "warnings" : "no_findings";
}

const char *cp_drawings_result(const CpDrawings *drawings)
{
    if (drawings->rule_errors > 0U || drawings->error_total > 0U) {
        return "errors";
    }
    return drawings->complete ? "no_errors" : "incomplete";
}

void cp_drawings_finding_label(const CpDrawings *drawings, size_t position,
                               char out[CP_RV_ZONE_CAP])
{
    CpText text;
    (void)drawings;
    cp_text_init(&text, out, (size_t)CP_RV_ZONE_CAP);
    cp_text_char(&text, 'D');
    cp_text_uint(&text, (unsigned long long)position + 1ULL);
}

static void write_error(CpJsonWriter *w, const char *key, const CpError *error)
{
    if (error->status == CP_STATUS_OK) {
        cp_json_write_null(w, key);
        return;
    }
    cp_json_write_object(w, key);
    cp_json_write_text(w, "category", error->category);
    cp_json_write_uint(w, "code", (unsigned long long)error->status);
    cp_json_write_text(w, "reason", error->reason);
    cp_json_write_text(w, "message", error->message);
    cp_json_write_text(w, "recovery", error->recovery);
    cp_json_write_end(w);
}

static void write_word(CpJsonWriter *w, const CpDrawings *r, const char *key,
                       CpRvName name)
{
    cp_json_write_optional(w, key, cp_drawings_word(r, name));
}

/* Findings */

static void write_pages(CpJsonWriter *w, const CpDrawings *r,
                        const CpRvFinding *f)
{
    cp_json_write_array(w, "pages");
    for (size_t i = 0U; i < r->instance_count; ++i) {
        if (cp_drawings_finding_here(r, f, i)) {
            cp_json_write_text(w, NULL, cp_drawings_page(r, i));
        }
    }
    cp_json_write_end(w);
}

static void write_finding(CpJsonWriter *w, const CpDrawings *r, size_t position)
{
    const CpRvFinding *f = &r->findings[r->finding_order[position]];
    const CpRvRuleText *rule = cp_drawings_rule(f->rule);
    char label[CP_RV_ZONE_CAP];
    char zone[CP_RV_ZONE_CAP];
    cp_drawings_finding_label(r, position, label);
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "id", label);
    cp_json_write_text(w, "rule", rule->code);
    cp_json_write_text(w, "severity", rule->error ? "error" : "warning");
    write_word(w, r, "object", f->object);
    write_word(w, r, "other", f->other);
    cp_json_write_text(w, "message", rule->message);
    if (f->placed) {
        cp_drawings_zone(&r->files[f->file], f->x, f->y, zone);
        write_pages(w, r, f);
        cp_json_write_text(w, "file", r->files[f->file].name);
        write_word(w, r, "uuid", f->uuid);
        cp_json_write_optional(w, "zone", zone);
        cp_json_write_micro(w, "x_mm", f->x);
        cp_json_write_micro(w, "y_mm", f->y);
    }
    cp_json_write_end(w);
}

static void write_drawing(CpJsonWriter *w, const CpDrawings *r)
{
    cp_json_write_object(w, "drawing");
    cp_json_write_text(w, "result", cp_drawings_drawing_result(r));
    write_error(w, "problem", &r->drawing);
    cp_json_write_uint(w, "errors", r->error_total);
    cp_json_write_uint(w, "warnings", r->warning_total);
    cp_json_write_text(w, "index_check",
                       r->has_netlist ? "checked" : "not_checked");
    cp_json_write_object(w, "print");
    cp_json_write_optional(w, "paper", r->facts.print_paper);
    /* A colour is a fact. Its absence needs all the drawings. */
    if (r->drawn_monochrome && r->drawn < r->instance_count) {
        cp_json_write_null(w, "drawings_are_black_and_white");
    } else {
        cp_json_write_bool(w, "drawings_are_black_and_white",
                           r->drawn_monochrome);
    }
    cp_json_write_end(w);
    cp_json_write_array(w, "findings");
    for (size_t i = 0U; i < r->finding_count; ++i) {
        write_finding(w, r, i);
    }
    cp_json_write_end(w);
    cp_json_write_uint(w, "omitted_findings",
        r->error_total + r->warning_total - r->finding_count);
    cp_json_write_end(w);
}

/* Electrical result */

static void write_rule(CpJsonWriter *w, const CpDrawings *r, size_t index)
{
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    const CpSnapFinding *f = &s->findings[index];
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "rule", cp_snap_text(s, f->rule));
    cp_json_write_text(w, "severity", cp_snap_text(s, f->severity));
    cp_json_write_bool(w, "excluded", f->excluded);
    /* More than one page: KiCad does not say which use of the sheet it is. */
    cp_json_write_array(w, "pages");
    for (size_t i = 0U; i < r->instance_count; ++i) {
        if (cp_drawings_rule_here(r, index, i)) {
            cp_json_write_text(w, NULL, cp_drawings_page(r, i));
        }
    }
    cp_json_write_end(w);
    cp_json_write_text(w, "text", cp_snap_text(s, f->text));
    cp_json_write_array(w, "items");
    for (size_t i = 0U; i < f->items.count; ++i) {
        const CpSnapItem *item = &s->items[f->items.start + i];
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "text", cp_snap_text(s, item->text));
        cp_json_write_optional(w, "uuid", cp_snap_text(s, item->uuid));
        cp_json_write_micro(w, "x_mm", item->x);
        cp_json_write_micro(w, "y_mm", item->y);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
    cp_json_write_end(w);
}

static void write_ignored(CpJsonWriter *w, const CpDrawings *r)
{
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    if (!r->has_rules) {
        cp_json_write_null(w, "ignored_rules");
        return;
    }
    cp_json_write_array(w, "ignored_rules");
    for (size_t i = 0U; i < s->ignored_count; ++i) {
        const char *rule = cp_snap_text(s, s->ignored[i]);
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "rule", rule);
        cp_json_write_text(w, "ignored_by",
            cp_schem_default_ignored(rule) ? "kicad_default" : "project");
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_place(CpJsonWriter *w, const CpDrawings *r, size_t pin)
{
    const CpRvSpot *spot = &r->spots[pin];
    char zone[CP_RV_ZONE_CAP] = {0};
    if (spot->placed) {
        const CpRvInstance *at = &r->instances[spot->instance];
        cp_drawings_zone(&r->files[at->file], spot->x, spot->y, zone);
    }
    cp_json_write_optional(w, "page",
        spot->placed ? cp_drawings_page(r, (size_t)spot->instance) : "");
    cp_json_write_optional(w, "zone", zone);
}

static const char *component_name(const CpSnapshot *s, size_t component)
{
    return cp_snap_text(s, s->components[component].reference);
}

static void write_function(CpJsonWriter *w, const CpDrawings *r, size_t pin)
{
    char function[CP_NAME_CAP];
    cp_drawings_function(r, pin, function);
    cp_json_write_optional(w, "function", function);
}

/* The units with another state than the first unit of the part. The list can
 * be shorter than the count. */
static void write_units(CpJsonWriter *w, const CpDrawings *r)
{
    const CpComparison *c = &r->check.comparison;
    write_error(w, "unfitted_problem", &r->units);
    cp_json_write_uint(w, "unit_difference_count", c->count);
    cp_json_write_array(w, "unit_differences");
    for (size_t i = 0U; i < c->stored; ++i) {
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "reference", c->items[i].subject);
        cp_json_write_text(w, "path", c->items[i].path);
        cp_json_write_text(w, "first_unit", c->items[i].expected);
        cp_json_write_text(w, "this_unit", c->items[i].actual);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_open_pins(CpJsonWriter *w, const CpDrawings *r)
{
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    if (!r->has_netlist) {
        /* An empty list would say that there are none. */
        cp_json_write_null(w, "open_pins");
        cp_json_write_null(w, "unfitted_parts");
        cp_json_write_null(w, "unfitted_problem");
        cp_json_write_null(w, "unit_difference_count");
        cp_json_write_null(w, "unit_differences");
        return;
    }
    cp_json_write_array(w, "open_pins");
    for (size_t i = 0U; i < r->open_pins; ++i) {
        const size_t pin = r->open_list[i];
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "reference",
                           component_name(s, s->pins[pin].component));
        cp_json_write_text(w, "pin", cp_snap_text(s, s->pins[pin].number));
        write_function(w, r, pin);
        cp_json_write_optional(w, "net",
                               cp_drawings_net_label(r, s->pins[pin].net));
        write_place(w, r, pin);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
    cp_json_write_array(w, "unfitted_parts");
    for (size_t i = 0U; i < s->component_count; ++i) {
        const CpSnapComponent *c = &s->components[r->component_order[i]];
        if (!c->fitted) {
            cp_json_write_object(w, NULL);
            cp_json_write_text(w, "reference", cp_snap_text(s, c->reference));
            cp_json_write_text(w, "value", cp_snap_text(s, c->value));
            cp_json_write_end(w);
        }
    }
    cp_json_write_end(w);
    write_units(w, r);
}

static void write_electrical(CpJsonWriter *w, const CpDrawings *r)
{
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    cp_json_write_object(w, "electrical");
    cp_json_write_text(w, "result", cp_drawings_electrical_result(r));
    write_error(w, "problem", &r->electrical);
    cp_json_write_text(w, "netlist", r->has_netlist ? "read" : "not_checked");
    cp_json_write_text(w, "rules_check", r->has_rules ? "read"
                                                      : "not_checked");
    cp_json_write_uint(w, "errors", r->rule_errors);
    cp_json_write_uint(w, "warnings", r->rule_warnings);
    cp_json_write_uint(w, "excluded", r->rule_excluded);
    write_ignored(w, r);
    cp_json_write_array(w, "findings");
    for (size_t i = 0U; i < s->finding_count && r->has_rules; ++i) {
        write_rule(w, r, i);
    }
    cp_json_write_end(w);
    write_open_pins(w, r);
    cp_json_write_end(w);
}

/* Pin index */

static const char *state_name(const CpRvContact *contact)
{
    static const char *const names[] = {"unknown", "stated", "verified",
                                        "disputed"};
    return contact == NULL ? names[0] : names[(size_t)contact->state];
}

static void write_fact(CpJsonWriter *w, const char *key, const char *value)
{
    cp_json_write_text(w, key, value[0] == '\0' ? "UNKNOWN" : value);
}

static void write_contact(CpJsonWriter *w, const CpDrawings *r, size_t pin)
{
    static const CpRvContact nothing = {.snap_pin = CP_RV_NONE};
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    const size_t net = s->pins[pin].net;
    const CpRvContact *stated = cp_drawings_contact(r, pin);
    const CpRvContact *c = stated == NULL ? &nothing : stated;
    const CpRvNetFact *fact = cp_drawings_net_fact(r, net);
    const int point = cp_drawings_test_point(r, net);
    const char *found = point < 0 ? "" : component_name(s, (size_t)point);
    const char *range = fact == NULL ? "" : fact->range;
    cp_json_write_object(w, "service");
    write_fact(w, "socket", c->socket);
    write_fact(w, "harness", c->harness);
    write_fact(w, "destination", c->destination);
    write_fact(w, "range", c->range[0] == '\0' ? range : c->range);
    write_fact(w, "test_point",
               c->test_point[0] == '\0' ? found : c->test_point);
    cp_json_write_text(w, "status", state_name(stated));
    cp_json_write_optional(w, "source", c->source);
    cp_json_write_optional(w, "dispute", c->dispute);
    cp_json_write_bool(w, "conflict", c->conflict);
    cp_json_write_end(w);
}

static void write_pin(CpJsonWriter *w, const CpDrawings *r, size_t pin,
                      bool service)
{
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    const size_t net = s->pins[pin].net;
    const bool open = cp_drawings_pin_open(r, pin);
    const bool used = (bool)!cp_drawings_net_alone(r, net);
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "pin", cp_snap_text(s, s->pins[pin].number));
    write_function(w, r, pin);
    cp_json_write_text(w, "state",
                       used ? "connected" : (open ? "open" : "not_used"));
    cp_json_write_optional(w, "net",
                           used ? cp_snap_text(s, s->nets[net].name)
                                : cp_drawings_net_label(r, net));
    write_place(w, r, pin);
    if (service) {
        write_contact(w, r, pin);
    }
    cp_json_write_end(w);
}

static void write_components(CpJsonWriter *w, const CpDrawings *r)
{
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    cp_json_write_array(w, "components");
    for (size_t i = 0U; i < s->component_count && r->has_netlist; ++i) {
        const size_t index = r->component_order[i];
        const CpSnapComponent *c = &s->components[index];
        const bool service = cp_drawings_in_service_table(r, index);
        const CpRvConnector *connector = cp_drawings_connector(r, index);
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "reference", cp_snap_text(s, c->reference));
        cp_json_write_optional(w, "value", cp_snap_text(s, c->value));
        cp_json_write_bool(w, "fitted", c->fitted);
        if (service) {
            write_fact(w, "mating_view",
                       connector == NULL ? "" : connector->view);
            write_fact(w, "mate", connector == NULL ? "" : connector->mate);
            cp_json_write_optional(w, "source",
                connector == NULL ? "" : connector->source);
        }
        cp_json_write_array(w, "pins");
        for (size_t k = r->pin_start[index]; k < r->pin_start[index + 1U];
             ++k) {
            write_pin(w, r, r->pin_order[k], service);
        }
        cp_json_write_end(w);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

/* The nets have the lists of pins, so the size of the report grows only with
 * the number of pins. */
static void write_nets(CpJsonWriter *w, const CpDrawings *r)
{
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    cp_json_write_array(w, "nets");
    for (size_t i = 0U; i < s->net_count && r->has_netlist; ++i) {
        const size_t net = r->net_order[i];
        const CpRvNetFact *fact = cp_drawings_net_fact(r, net);
        const int point = cp_drawings_test_point(r, net);
        if (cp_drawings_net_alone(r, net)) {
            continue;
        }
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "name", cp_snap_text(s, s->nets[net].name));
        write_fact(w, "range", fact == NULL ? "" : fact->range);
        cp_json_write_optional(w, "source", fact == NULL ? "" : fact->source);
        write_fact(w, "test_point",
                   point < 0 ? "" : component_name(s, (size_t)point));
        cp_json_write_array(w, "pins");
        for (size_t k = r->net_start[net]; k < r->net_start[net + 1U]; ++k) {
            const CpSnapPin *pin = &s->pins[r->net_pins[k]];
            cp_json_write_object(w, NULL);
            cp_json_write_text(w, "reference",
                               component_name(s, pin->component));
            cp_json_write_text(w, "pin", cp_snap_text(s, pin->number));
            cp_json_write_end(w);
        }
        cp_json_write_end(w);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

/* Document */

static void write_sheets(CpJsonWriter *w, const CpDrawings *r)
{
    cp_json_write_array(w, "sheets");
    for (size_t i = 0U; i < r->instance_count; ++i) {
        const CpRvInstance *at = &r->instances[i];
        const CpRvFile *file = &r->files[at->file];
        char hash[32] = {0};
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "page", cp_drawings_page(r, i));
        write_word(w, r, "path", at->place);
        write_word(w, r, "title", file->title);
        write_word(w, r, "revision", file->revision);
        write_word(w, r, "paper", file->paper);
        cp_json_write_text(w, "file", file->name);
        if (!file->missing && cp_hash_format(hash, file->hash)) {
            cp_json_write_text(w, "file_hash", hash);
        }
        cp_json_write_bool(w, "file_missing", file->missing);
        cp_json_write_optional(w, "drawing_hash", at->drawn ? at->hash : "");
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_head(CpJsonWriter *w, const CpDrawings *r)
{
    const CpCandidate *tool = &r->check.kicad.tool;
    cp_json_write_text(w, "schema", "copperline.review-drawings.v1");
    cp_json_write_text(w, "authority", "draft");
    cp_json_write_text(w, "result", cp_drawings_result(r));
    cp_json_write_bool(w, "complete", r->complete);
    write_error(w, "error", &r->error);
    cp_json_write_optional(w, "subject", r->subject);
    cp_json_write_optional(w, "project", r->project);
    cp_json_write_optional(w, "digest", r->digest);
    cp_json_write_optional(w, "facts_digest", r->facts.digest);
    cp_json_write_optional(w, "kicad", tool->version);
}

bool cp_drawings_report_write(const CpDrawings *drawings, CpSink *sink, bool full)
{
    CpJsonWriter w;
    cp_json_write_init_sink(&w, sink);
    cp_json_write_object(&w, NULL);
    write_head(&w, drawings);
    if (drawings->error.status == CP_STATUS_OK) {
        write_sheets(&w, drawings);
        write_electrical(&w, drawings);
        write_drawing(&w, drawings);
        cp_json_write_object(&w, "service");
        if (drawings->has_netlist) {
            cp_json_write_uint(&w, "unknown", drawings->unknown_facts);
        } else {
            cp_json_write_null(&w, "unknown");
        }
        cp_json_write_uint(&w, "disputed", drawings->disputed_facts);
        cp_json_write_end(&w);
        if (full) {
            write_components(&w, drawings);
            write_nets(&w, drawings);
        }
        cp_json_write_array(&w, "not_checked");
        for (size_t i = 0U; i < cp_drawings_limit_count(); ++i) {
            cp_json_write_object(&w, NULL);
            cp_json_write_text(&w, "id", limits[i].code);
            cp_json_write_text(&w, "message", limits[i].message);
            cp_json_write_end(&w);
        }
        cp_json_write_end(&w);
    }
    cp_json_write_end(&w);
    return (bool)(cp_json_write_finish(&w) && cp_sink_flush(sink));
}
