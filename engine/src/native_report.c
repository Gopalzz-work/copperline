#include "command_text.h"
#include "json_write.h"
#include "native.h"
#include "part_record.h"
#include "text.h"

/* The reports copperline.lookup.v1 and copperline.native-preview.v1. They have
 * no time and no fact about the cache, so equal projects give equal bytes. */

static const CpNativeNote lookup_open[] = {
    {"kicad_connections", "KiCad did not read the project. Copperline found the pins from the positions in the sheets."},
    {"electrical_rules", "The electrical rules check did not run."}};

static const CpNativeNote value_open[] = {
    {"kicad_connections", "KiCad did not read the edited sheet."},
    {"electrical_rules", "The electrical rules check did not run."},
    {"requirements", "No requirement was compared with the new value."},
    {"simulation", "No simulation used the new value."},
    {"component_stress", "The stress of the parts was not computed with the new value."},
    {"part_evidence", "The part number and its evidence were not compared with the new value."},
    {"drawing", "The space for the new text was not compared with the other elements."}};

static const CpNativeNote block_open[] = {
    {"kicad_connections", "KiCad did not read the edited sheet."},
    {"electrical_rules", "The electrical rules check did not run."},
    {"drawing_review", "No person reviewed the sheet."}};

static const CpNativeNote value_native[] = {
    {"connections", "Each pin has the same net as before."},
    {"symbols", "Only the value of the named part differs."},
    {"names", "All labels and sheet names are equal."},
    {"identifiers", "All identifiers are equal."},
    {"places", "All places are equal."}};

static const CpNativeNote block_native[] = {
    {"connections", "Each pin has the same net as before."},
    {"symbols", "All symbols, fields and definitions are equal."},
    {"names", "All labels and sheet names are equal."},
    {"identifiers", "All identifiers are equal."},
    {"places", "Only elements of the named block moved."},
    {"readability", "No element covers another one, and no crossing is near a connection."}};

static const CpNativeNote value_invalid[] = {
    {"electrical_rules", "A result for the base revision is not a result for this edit."},
    {"requirements", "A measurement of a circuit with the old value is not valid."},
    {"simulation", "A simulation with the old value is not valid."},
    {"component_stress", "A stress result with the old value is not valid."},
    {"part_evidence", "The binding of the part to its part record is not valid."},
    {"approvals", "An approval of the base revision does not include this edit."}};

static const CpNativeNote block_invalid[] = {
    {"electrical_rules", "A result for the base revision is not a result for this edit."},
    {"drawing_review", "A review of the old drawing does not include this edit."},
    {"approvals", "An approval of the base revision does not include this edit."}};

static const struct {
    const CpNativeNote *notes;
    size_t count;
} open_checks[] = {
    {lookup_open, sizeof lookup_open / sizeof lookup_open[0]},
    {value_open, sizeof value_open / sizeof value_open[0]},
    {block_open, sizeof block_open / sizeof block_open[0]}};

size_t cp_native_open_count(CpNativeKind kind)
{
    return open_checks[kind].count;
}

const CpNativeNote *cp_native_open_at(CpNativeKind kind, size_t index)
{
    return &open_checks[kind].notes[index];
}

typedef struct {
    const char *key;
    const char *state;
    const CpNativeNote *notes;
    size_t count;
} Notes;

static void write_notes(CpJsonWriter *w, const Notes *n)
{
    cp_json_write_array(w, n->key);
    for (size_t i = 0U; i < n->count; ++i) {
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "code", n->notes[i].code);
        if (n->state != NULL) {
            cp_json_write_text(w, "status", n->state);
        }
        cp_json_write_text(w, "message", n->notes[i].message);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_error(CpJsonWriter *w, const CpSchemError *error)
{
    if (error->error.status == CP_STATUS_OK) {
        cp_json_write_null(w, "error");
        return;
    }
    cp_json_write_object(w, "error");
    cp_json_write_text(w, "category", error->error.category);
    cp_json_write_text(w, "reason", error->error.reason);
    cp_json_write_optional(w, "subject", error->subject);
    cp_json_write_text(w, "message", error->error.message);
    cp_json_write_text(w, "recovery", error->error.recovery);
    cp_json_write_end(w);
}

static void write_toolchain(CpJsonWriter *w, const CpToolchain *tc)
{
    const CpCandidate *c = &tc->candidates[tc->selected_index];
    cp_json_write_object(w, "toolchain");
    cp_json_write_text(w, "profile_id", cp_adapter_profile_id());
    cp_json_write_text(w, "build", c->exact_build);
    cp_json_write_text(w, "symbols", c->symbols.fingerprint);
    cp_json_write_text(w, "footprints", c->footprints.fingerprint);
    cp_json_write_end(w);
}

static void write_base(CpJsonWriter *w, const CpNative *n)
{
    const CpSession *s = n->session;
    cp_json_write_text(w, "project", s->context.project_name);
    cp_json_write_text(w, "revision", cp_session_model(s)->revision);
    write_toolchain(w, &s->context.toolchain);
}

/* Lookup */

static const char *kind_name(CpPointKind kind)
{
    if (kind == CP_POINT_GLOBAL) {
        return "global_label";
    }
    return kind == CP_POINT_PORT ? "sheet_port" : "label";
}

typedef struct {
    CpReadProject *project;
    unsigned net;
    const char *seen[CP_NATIVE_MAX_NETS];
    CpPointKind kinds[CP_NATIVE_MAX_NETS];
    size_t count;
    bool more;
} Net;

/* Each name of a net one time. */
static void write_name(CpJsonWriter *w, Net *net, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                       CpPointKind kind)
{
    for (size_t i = 0U; i < net->count; ++i) {
        if (net->kinds[i] == kind && cp_text_is(net->seen[i], name)) {
            return;
        }
    }
    if (net->count >= (size_t)CP_NATIVE_MAX_NETS) {
        net->more = true;
        return;
    }
    net->seen[net->count] = name;
    net->kinds[net->count] = kind;
    net->count++;
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "name", name);
    cp_json_write_text(w, "kind", kind == CP_POINT_JUNCTION ? "power_symbol"
                                                            : kind_name(kind));
    cp_json_write_end(w);
}

/* The mark for a junction has no name, so its kind names a power symbol here. */
static void write_sheet_names(CpJsonWriter *w, Net *net, size_t instance)
{
    CpReadProject *p = net->project;
    const CpReadSheet *file = &p->files[p->instances[instance].file];
    for (size_t k = 0U; k < file->points.count; ++k) {
        const size_t at = file->points.start + k;
        if (p->points[at].kind <= CP_POINT_GLOBAL
            && cp_read_point_net(p, instance, at) == net->net) {
            write_name(w, net, p->points[at].name, p->points[at].kind);
        }
    }
    for (size_t k = 0U; k < file->symbols.count; ++k) {
        const size_t at = file->symbols.start + k;
        if (cp_read_names_net(p, &p->symbols[at])
            && cp_read_pin_net(p, instance, at, 0U) == net->net) {
            write_name(w, net, p->symbols[at].value, CP_POINT_JUNCTION);
        }
    }
}

static void write_names(CpJsonWriter *w, Net *net)
{
    cp_json_write_array(w, "names");
    for (size_t i = 0U; i < net->project->instance_count; ++i) {
        write_sheet_names(w, net, i);
    }
    cp_json_write_end(w);
    cp_json_write_bool(w, "names_truncated", net->more);
}

typedef struct {
    size_t instance;
    size_t symbol;
    const char *sheet;
} Place;

static size_t write_symbol_pins(CpJsonWriter *w, const Net *net,
                                const Place *at)
{
    CpReadProject *p = net->project;
    const CpReadSymbol *s = &p->symbols[at->symbol];
    const CpReadDefinition *d = &p->definitions[s->definition];
    const CpReadUse *use = cp_native_use(p, at->instance, at->symbol);
    size_t count = 0U;
    for (size_t i = 0U; i < d->pins.count && !d->power; ++i) {
        const CpReadPin *pin = &p->pins[d->pins.start + i];
        if (!cp_read_pin_used(pin, s->unit)
            || cp_read_pin_net(p, at->instance, at->symbol, i) != net->net) {
            continue;
        }
        count++;
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "reference", use == NULL ? "" : use->reference);
        cp_json_write_uint(w, "unit", s->unit);
        cp_json_write_text(w, "pin", pin->number);
        cp_json_write_text(w, "name", pin->name);
        cp_json_write_text(w, "type", cp_pin_type_name(pin->type));
        cp_json_write_text(w, "sheet", at->sheet);
        cp_json_write_end(w);
    }
    return count;
}

static void write_pins(CpJsonWriter *w, const Net *net)
{
    const CpReadProject *p = net->project;
    size_t count = 0U;
    cp_json_write_array(w, "pins");
    for (size_t i = 0U; i < p->instance_count; ++i) {
        const CpReadRange symbols = p->files[p->instances[i].file].symbols;
        char path[CP_NATIVE_PATH_CAP];
        cp_native_sheet_path(p, i, path);
        for (size_t k = 0U; k < symbols.count; ++k) {
            const Place at = {i, symbols.start + k, path};
            count += write_symbol_pins(w, net, &at);
        }
    }
    cp_json_write_end(w);
    cp_json_write_uint(w, "pin_count", count);
}

static void write_lookup(CpJsonWriter *w, const CpNative *n)
{
    CpSession *s = n->session;
    write_base(w, n);
    cp_json_write_text(w, "net", n->request.name);
    cp_json_write_bool(w, "found", (bool)(n->net_count > 0U));
    cp_json_write_array(w, "nets");
    for (size_t i = 0U; i < n->net_count; ++i) {
        Net net;
        cp_zero_bytes(&net, sizeof net);
        net.project = &s->models[s->current].project;
        net.net = n->nets[i];
        cp_json_write_object(w, NULL);
        write_names(w, &net);
        write_pins(w, &net);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
    const Notes open = {"not_checked", "not_checked",
        open_checks[CP_NATIVE_LOOKUP].notes,
        open_checks[CP_NATIVE_LOOKUP].count};
    write_notes(w, &open);
}

/* Previews */

static void write_sheet(CpJsonWriter *w, const CpNative *n)
{
    const CpSessionModel *before = cp_session_model(n->session);
    const CpSessionModel *after = cp_session_edited(n->session);
    cp_json_write_text(w, "result_revision", after->revision);
    cp_json_write_object(w, "sheet");
    cp_json_write_text(w, "file", n->request.sheet);
    cp_json_write_text(w, "sha256", before->files[n->file].sha256);
    cp_json_write_text(w, "result_sha256", after->files[n->file].sha256);
    cp_json_write_uint(w, "result_bytes", after->files[n->file].length);
    cp_json_write_end(w);
}

/* Each place of the symbol: one for each instance of its sheet. */
static void write_uses(CpJsonWriter *w, const CpNative *n, size_t symbol)
{
    const CpReadProject *p = &cp_session_model(n->session)->project;
    for (size_t i = 0U; i < p->instance_count; ++i) {
        const CpReadUse *use = p->instances[i].file == (size_t)n->file
            ? cp_native_use(p, i, symbol) : NULL;
        if (use == NULL) {
            continue;
        }
        char path[CP_NATIVE_PATH_CAP];
        cp_native_sheet_path(p, i, path);
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "reference", use->reference);
        cp_json_write_uint(w, "unit", use->unit);
        cp_json_write_text(w, "sheet", path);
        cp_json_write_end(w);
    }
}

static void write_value(CpJsonWriter *w, const CpNative *n)
{
    cp_json_write_array(w, "changed_objects");
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "field", "Value");
    cp_json_write_text(w, "before", n->old_value);
    cp_json_write_text(w, "after", n->request.value);
    cp_json_write_array(w, "parts");
    write_uses(w, n, (size_t)n->change.symbol);
    cp_json_write_end(w);
    cp_json_write_end(w);
    cp_json_write_end(w);
}

static void write_point(CpJsonWriter *w, const char *key, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_json_write_object(w, key);
    cp_json_write_micro(w, "x_mm", x);
    cp_json_write_micro(w, "y_mm", y);
    cp_json_write_end(w);
}

static void write_moved(CpJsonWriter *w, const CpNative *n)
{
    const CpReadSheet *file =
        &cp_session_model(n->session)->project.files[n->file];
    cp_json_write_array(w, "changed_objects");
    for (size_t i = 0U; i < n->map.element_count; ++i) {
        const CpMoveElement *e = &n->map.elements[i];
        if (e->kind != CP_MOVE_SYMBOL
            || (e->shift[0].x == 0 && e->shift[0].y == 0)) {
            continue;
        }
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "field", "place");
        write_point(w, "before", e->at[0].x, e->at[0].y);
        write_point(w, "after", e->at[0].x + e->shift[0].x,
                    e->at[0].y + e->shift[0].y);
        cp_json_write_array(w, "parts");
        write_uses(w, n, file->symbols.start + e->order);
        cp_json_write_end(w);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
    cp_json_write_object(w, "block");
    cp_json_write_uint(w, "pieces", n->counts.blocks);
    cp_json_write_uint(w, "symbols", n->counts.parts);
    cp_json_write_uint(w, "elements", n->counts.elements);
    cp_json_write_uint(w, "moved_elements", n->counts.moved_elements);
    cp_json_write_uint(w, "longer_wires", n->counts.longer_wires);
    cp_json_write_end(w);
}

/* The command that makes this edit. */
static void write_next(CpJsonWriter *w, const CpNative *n)
{
    char command[CP_NATIVE_COMMAND_CAP];
    CpText text;
    const bool value = (bool)(n->request.kind == CP_NATIVE_VALUE);
    cp_text_init(&text, command, sizeof command);
    cp_text_add(&text, value ? "copperline eval" : "copperline relayout");
    cp_command_argument(&text, n->session->context.root_dir);
    cp_command_option(&text, value ? "--edit-sheet" : "--sheet",
                      n->request.sheet);
    cp_command_option(&text, value ? "--edit-ref" : "--block",
                      n->request.reference);
    if (value) {
        cp_command_option(&text, "--edit-value", n->request.value);
    } else {
        cp_text_add(&text, " --output <new-directory>");
    }
    cp_json_write_optional(w, "next", text.failed ? "" : command);
}

static void write_preview(CpJsonWriter *w, const CpNative *n)
{
    const bool value = (bool)(n->request.kind == CP_NATIVE_VALUE);
    write_base(w, n);
    write_sheet(w, n);
    if (value) {
        write_value(w, n);
    } else {
        write_moved(w, n);
    }
    const Notes passed = {"native_checks", "pass",
        value ? value_native : block_native,
        value ? sizeof value_native / sizeof value_native[0]
              : sizeof block_native / sizeof block_native[0]};
    const Notes open = {"not_checked", "not_checked",
        open_checks[n->request.kind].notes, open_checks[n->request.kind].count};
    const Notes invalid = {"invalidated", NULL,
        value ? value_invalid : block_invalid,
        value ? sizeof value_invalid / sizeof value_invalid[0]
              : sizeof block_invalid / sizeof block_invalid[0]};
    write_notes(w, &passed);
    write_notes(w, &open);
    write_notes(w, &invalid);
    write_next(w, n);
}

static const char *summary_of(const CpNative *n)
{
    if (n->error.error.status != CP_STATUS_OK) {
        return n->error.error.message;
    }
    if (n->request.kind != CP_NATIVE_LOOKUP) {
        return "The preview passed the native checks. It wrote no file, and the external checks did not run.";
    }
    return n->net_count > 0U
        ? "Copperline found the pins of the net in the project files. KiCad did not check the result."
        : "The project has no net with this name.";
}

bool cp_native_report_write(const CpNative *n, CpSink *sink)
{
    static const char *const names[] = {"lookup_net", "preview_value",
                                        "preview_block"};
    if (n == NULL || sink == NULL) {
        return false;
    }
    const bool ok = (bool)(n->error.error.status == CP_STATUS_OK);
    const bool lookup = (bool)(n->request.kind == CP_NATIVE_LOOKUP);
    CpJsonWriter w;
    cp_json_write_init_sink(&w, sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", lookup ? CP_LOOKUP_SCHEMA
                                            : CP_NATIVE_PREVIEW_SCHEMA);
    cp_json_write_text(&w, "operation", names[n->request.kind]);
    cp_json_write_bool(&w, "ok", ok);
    /* A preview is never complete: the external checks are open. */
    cp_json_write_bool(&w, "complete",
                       (bool)(ok && lookup && n->net_count > 0U));
    cp_json_write_bool(&w, "design_verified", false);
    cp_json_write_text(&w, "summary", summary_of(n));
    if (ok && lookup) {
        write_lookup(&w, n);
    } else if (ok) {
        write_preview(&w, n);
    }
    write_error(&w, &n->error);
    cp_json_write_end(&w);
    return cp_json_write_finish(&w);
}
