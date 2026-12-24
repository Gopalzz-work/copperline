#include "expectation.h"
#include "erc_report.h"
#include "index_sort.h"
#include "json_write.h"
#include "schem_symbol.h"
#include "text.h"

static const char schema[] = CP_EXPECTATION_SCHEMA;

void cp_expect_reset(CpExpectation *e)
{
    e->kind[0] = '\0';
    e->project[0] = '\0';
    e->version[0] = '\0';
    e->commit[0] = '\0';
    e->symbols[0] = '\0';
    e->footprints[0] = '\0';
    e->digest[0] = '\0';
    e->input_count = 0U;
}

bool cp_expect_add_input(CpExpectation *e, const char *name, const char *hash) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (e->input_count >= (size_t)CP_EXPECT_MAX_INPUTS) {
        return false;
    }
    CpExpectInput *item = &e->inputs[e->input_count];
    e->input_count++;
    return (bool)(cp_copy(item->name, sizeof item->name, name)
                  && cp_copy(item->hash, sizeof item->hash, hash));
}

/* Writer */

typedef struct {
    const CpSnapshot *s;
    const CpExpectation *e;
    CpExpectWork *work;
    CpJsonWriter *w;
    CpSink *sink;
} Write;

/* End one item. A review and a comparison of two files need short lines. */
static void end_item(const Write *x)
{
    cp_json_write_end(x->w);
    cp_sink_char(x->sink, '\n');
}

static void put(const Write *x, const char *key, CpSnapText text)
{
    cp_json_write_text(x->w, key, cp_snap_text(x->s, text));
}

static void write_origin(const Write *x)
{
    const CpExpectation *e = x->e;
    CpJsonWriter *w = x->w;
    cp_json_write_object(w, "origin");
    cp_json_write_text(w, "kind", e->kind);
    cp_json_write_text(w, "project", e->project);
    cp_json_write_array(w, "inputs");
    for (size_t i = 0U; i < e->input_count; ++i) {
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "file", e->inputs[i].name);
        cp_json_write_text(w, "hash", e->inputs[i].hash);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
    cp_json_write_object(w, "toolchain");
    cp_json_write_text(w, "version", e->version);
    cp_json_write_text(w, "commit", e->commit);
    cp_json_write_text(w, "symbols", e->symbols);
    cp_json_write_text(w, "footprints", e->footprints);
    cp_json_write_end(w);
    cp_json_write_end(w);
}

static void write_sheets(const Write *x)
{
    cp_json_write_array(x->w, "sheets");
    for (size_t i = 0U; i < x->s->sheet_count; ++i) {
        const CpSnapSheet *sheet = &x->s->sheets[i];
        cp_json_write_object(x->w, NULL);
        put(x, "path", sheet->path);
        put(x, "name", sheet->name);
        put(x, "file", sheet->file);
        end_item(x);
    }
    cp_json_write_end(x->w);
}

static void write_component(const Write *x, const CpSnapComponent *item)
{
    CpJsonWriter *w = x->w;
    cp_json_write_object(w, NULL);
    put(x, "reference", item->reference);
    put(x, "value", item->value);
    put(x, "footprint", item->footprint);
    put(x, "library", item->library);
    cp_json_write_bool(w, "fitted", item->fitted);
    cp_json_write_bool(w, "in_bom", item->in_bom);
    cp_json_write_bool(w, "on_board", item->on_board);
    cp_json_write_array(w, "units");
    for (size_t i = 0U; i < item->units.count; ++i) {
        const CpSnapUnit *unit = &x->s->units[item->units.start + i];
        cp_json_write_object(w, NULL);
        put(x, "path", unit->path);
        cp_json_write_uint(w, "unit", unit->number);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
    cp_json_write_array(w, "fields");
    for (size_t i = 0U; i < item->fields.count; ++i) {
        const CpSnapField *field = &x->s->fields[item->fields.start + i];
        cp_json_write_object(w, NULL);
        put(x, "name", field->name);
        put(x, "value", field->value);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
    end_item(x);
}

/* The pins in the order of their nets. */
static int order_net_pin(const void *context, size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSnapshot *s = context;
    if (s->pins[left].net != s->pins[right].net) {
        return s->pins[left].net < s->pins[right].net ? -1 : 1;
    }
    return left < right ? -1 : (left > right ? 1 : 0); // NOLINT(readability-avoid-nested-conditional-operator)
}

static void write_pin(const Write *x, const CpSnapPin *pin)
{
    cp_json_write_object(x->w, NULL);
    put(x, "part", x->s->components[pin->component].reference);
    put(x, "number", pin->number);
    put(x, "type", pin->type);
    put(x, "function", pin->function);
    cp_json_write_bool(x->w, "no_connect", pin->no_connect);
    end_item(x);
}

static void write_nets(const Write *x)
{
    const CpSnapshot *s = x->s;
    size_t next = 0U;
    cp_index_order(x->work->pins, s->pin_count, order_net_pin, s);
    cp_json_write_array(x->w, "nets");
    for (size_t i = 0U; i < s->net_count; ++i) {
        cp_json_write_object(x->w, NULL);
        put(x, "name", s->nets[i].name);
        put(x, "class", s->nets[i].net_class);
        cp_json_write_array(x->w, "pins");
        while (next < s->pin_count
               && s->pins[x->work->pins[next]].net == i) {
            write_pin(x, &s->pins[x->work->pins[next]]);
            next++;
        }
        cp_json_write_end(x->w);
        end_item(x);
    }
    cp_json_write_end(x->w);
}

static void write_finding(const Write *x, const CpSnapFinding *finding)
{
    CpJsonWriter *w = x->w;
    cp_json_write_object(w, NULL);
    put(x, "rule", finding->rule);
    put(x, "severity", finding->severity);
    put(x, "sheet", finding->sheet);
    put(x, "text", finding->text);
    cp_json_write_bool(w, "excluded", finding->excluded);
    if (finding->state != 0U) {
        put(x, "connections", finding->state);
    }
    cp_json_write_array(w, "items");
    for (size_t i = 0U; i < finding->items.count; ++i) {
        const CpSnapItem *item = &x->s->items[finding->items.start + i];
        cp_json_write_object(w, NULL);
        put(x, "uuid", item->uuid);
        put(x, "text", item->text);
        cp_json_write_micro(w, "x", item->x);
        cp_json_write_micro(w, "y", item->y);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
    end_item(x);
}

/* null says that the statement has no findings, and not that there are none. */
static void write_findings(const Write *x)
{
    CpJsonWriter *w = x->w;
    if (!x->s->has_findings) {
        cp_json_write_null(w, "findings");
        return;
    }
    cp_json_write_array(w, "findings");
    for (size_t i = 0U; i < x->s->finding_count; ++i) {
        write_finding(x, &x->s->findings[i]);
    }
    cp_json_write_end(w);
}

static void write_content(const Write *x)
{
    CpJsonWriter *w = x->w;
    cp_json_write_object(w, NULL);
    write_origin(x);
    cp_json_write_bool(w, "all_fields", x->s->all_fields);
    write_sheets(x);
    cp_json_write_array(w, "components");
    for (size_t i = 0U; i < x->s->component_count; ++i) {
        write_component(x, &x->s->components[i]);
    }
    cp_json_write_end(w);
    write_nets(x);
    write_findings(x);
    cp_json_write_array(w, "ignored_checks");
    for (size_t i = 0U; i < x->s->ignored_count; ++i) {
        put(x, NULL, x->s->ignored[i]);
    }
    cp_json_write_end(w);
    cp_json_write_array(w, "rule_settings");
    for (size_t i = 0U; i < x->s->setting_count; ++i) {
        cp_json_write_object(w, NULL);
        put(x, "name", x->s->settings[i].name);
        put(x, "value", x->s->settings[i].value);
        end_item(x);
    }
    cp_json_write_end(w);
    cp_json_write_array(w, "drawings");
    for (size_t i = 0U; i < x->s->drawing_count; ++i) {
        cp_json_write_object(w, NULL);
        put(x, "file", x->s->drawings[i].name);
        put(x, "hash", x->s->drawings[i].hash);
        end_item(x);
    }
    cp_json_write_end(w);
    cp_json_write_end(w);
}

/* The digest stands before the content, so its place has a fixed length. */
bool cp_expect_write(const CpSnapshot *snapshot, CpExpectation *e, // NOLINT(readability-non-const-parameter)
                     CpExpectWork *work, char *buffer, size_t cap,
                     size_t *length)
{
    static const char head[] = "{\"schema\":\"" CP_EXPECTATION_SCHEMA "\",\n"
        "\"digest\":\"fnv1a64:0000000000000000\",\n\"content\":";
    const size_t start = sizeof head - 1U;
    const size_t digest = start - 37U;
    CpSink sink;
    CpJsonWriter w;
    if (snapshot == NULL || e == NULL || work == NULL || buffer == NULL
        || length == NULL || cap <= start || snapshot->overflow) {
        return false;
    }
    cp_sink_buffer(&sink, buffer, cap);
    cp_sink_text(&sink, head);
    cp_json_write_init_sink(&w, &sink);
    const Write x = {snapshot, e, work, &w, &sink};
    write_content(&x);
    const size_t end = sink.len;
    if (!cp_json_write_finish(&w) || cp_sink_overflowed(&sink)) {
        return false;
    }
    cp_symbol_hash(&buffer[start], end - start, e->digest);
    for (size_t i = 0U; i < 24U; ++i) {
        buffer[digest + i] = e->digest[i];
    }
    cp_sink_text(&sink, "}\n");
    *length = sink.len;
    return (bool)!cp_sink_overflowed(&sink);
}

/* Reader */

typedef struct {
    CpSnapshot *s;
    CpExpectation *e;
    CpExpectWork *work;
    CpJsonPull *p;
} Read;

/* Read one member. The value is the current token. */
typedef bool (*MemberRead)(const Read *r, void *target);

typedef struct {
    const char *name;
    MemberRead read;
} Member;

/* Each member of the table must be there one time, and no other one. */
/* The first members are necessary. */
static bool read_some(const Read *r, const Member *members, size_t count, // NOLINT(bugprone-easily-swappable-parameters)
                      size_t needed, void *const *targets)
{
    unsigned seen = 0U;
    if (!cp_json_pull_object(r->p)) {
        return false;
    }
    while (cp_json_pull_member(r->p)) {
        size_t at = 0U;
        while (at < count && !cp_text_is(r->p->text, members[at].name)) {
            at++;
        }
        if (at == count) {
            return cp_json_pull_fail(r->p);
        }
        if (!cp_json_pull_once(r->p, &seen, 1U << at)
            || !cp_json_pull_value(r->p)
            || !members[at].read(r, targets[at])) {
            return false;
        }
    }
    const unsigned all = (1U << needed) - 1U;
    return (bool)(!r->p->failed && ((seen & all) == all
                                    || cp_json_pull_fail(r->p)));
}

static bool read_members(const Read *r, const Member *members, size_t count,
                         void *const *targets)
{
    return read_some(r, members, count, count, targets);
}

static bool read_text(const Read *r, void *target)
{
    CpSnapText *text = target;
    if (!cp_json_pull_string(r->p)) {
        return false;
    }
    *text = cp_snap_store(r->s, r->p->text);
    return true;
}

static bool read_flag(const Read *r, void *target)
{
    bool *flag = target;
    return cp_json_pull_boolean(r->p, flag);
}

static bool read_count(const Read *r, void *target)
{
    unsigned *number = target;
    return cp_json_pull_unsigned(r->p, number);
}

static bool read_length(const Read *r, void *target)
{
    int64_t *length = target;
    return (bool)((r->p->token.kind == CP_JSON_TOKEN_NUMBER
                   && cp_erc_position(r->p->token.lexeme,
                                      r->p->token.lexeme_len, length))
                  || cp_json_pull_fail(r->p));
}

static bool read_list(const Read *r, MemberRead item, void *target)
{
    if (!cp_json_pull_array(r->p)) {
        return false;
    }
    while (cp_json_pull_item(r->p)) {
        if (!item(r, target)) {
            return false;
        }
    }
    return (bool)!r->p->failed;
}

/* A text of the origin with a small fixed buffer. */
#define READ_FIXED(name, member) \
    static bool name(const Read *r, void *target) \
    { \
        (void)target; \
        return (bool)(cp_json_pull_string(r->p) \
                      && (cp_copy(r->e->member, sizeof r->e->member, \
                                  r->p->text) || cp_json_pull_fail(r->p))); \
    }

READ_FIXED(read_kind, kind)
READ_FIXED(read_project, project)
READ_FIXED(read_version, version)
READ_FIXED(read_commit, commit)
READ_FIXED(read_symbols, symbols)
READ_FIXED(read_footprints, footprints)
READ_FIXED(read_digest, digest)

static bool read_input(const Read *r, void *target)
{
    (void)target;
    static const Member members[] = {{"file", read_text}, {"hash", read_text}};
    CpSnapText name = 0U;
    CpSnapText hash = 0U;
    void *const targets[] = {&name, &hash};
    return (bool)(read_members(r, members, 2U, targets)
                  && (cp_expect_add_input(r->e, cp_snap_text(r->s, name),
                                          cp_snap_text(r->s, hash))
                      || cp_json_pull_fail(r->p)));
}

static bool read_inputs(const Read *r, void *target)
{
    return read_list(r, read_input, target);
}

static bool read_toolchain(const Read *r, void *target)
{
    static const Member members[] = {{"version", read_version},
        {"commit", read_commit}, {"symbols", read_symbols},
        {"footprints", read_footprints}};
    (void)target;
    void *const targets[4] = {NULL, NULL, NULL, NULL};
    return read_members(r, members, 4U, targets);
}

static bool read_origin(const Read *r, void *target)
{
    static const Member members[] = {{"kind", read_kind},
        {"project", read_project}, {"inputs", read_inputs},
        {"toolchain", read_toolchain}};
    (void)target;
    void *const targets[4] = {NULL, NULL, NULL, NULL};
    return (bool)(read_members(r, members, 4U, targets)
                  && (cp_text_is(r->e->kind, "design")
                      || cp_text_is(r->e->kind, "project")
                      || cp_json_pull_fail(r->p)));
}

static bool read_sheet(const Read *r, void *target)
{
    static const Member members[] = {{"path", read_text}, {"name", read_text},
                                     {"file", read_text}};
    (void)target;
    CpSnapSheet *sheet = cp_snap_add_sheet(r->s);
    if (sheet == NULL) {
        return false;
    }
    void *const targets[] = {&sheet->path, &sheet->name, &sheet->file};
    return read_members(r, members, 3U, targets);
}

static bool read_sheets(const Read *r, void *target)
{
    return read_list(r, read_sheet, target);
}

static bool read_unit(const Read *r, void *target)
{
    static const Member members[] = {{"path", read_text},
                                     {"unit", read_count}};
    (void)target;
    CpSnapUnit *unit = cp_snap_add_unit(r->s);
    if (unit == NULL) {
        return false;
    }
    void *const targets[] = {&unit->path, &unit->number};
    return read_members(r, members, 2U, targets);
}

static bool read_units(const Read *r, void *target)
{
    return read_list(r, read_unit, target);
}

static bool read_field(const Read *r, void *target)
{
    static const Member members[] = {{"name", read_text},
                                     {"value", read_text}};
    (void)target;
    CpSnapField *field = cp_snap_add_field(r->s);
    if (field == NULL) {
        return false;
    }
    void *const targets[] = {&field->name, &field->value};
    return read_members(r, members, 2U, targets);
}

static bool read_fields(const Read *r, void *target)
{
    return read_list(r, read_field, target);
}

static bool read_component(const Read *r, void *target)
{
    static const Member members[] = {{"reference", read_text},
        {"value", read_text}, {"footprint", read_text}, {"library", read_text},
        {"fitted", read_flag}, {"in_bom", read_flag}, {"on_board", read_flag},
        {"units", read_units}, {"fields", read_fields}};
    (void)target;
    CpSnapComponent *item = cp_snap_add_component(r->s);
    if (item == NULL) {
        return false;
    }
    void *const targets[] = {&item->reference, &item->value, &item->footprint,
        &item->library, &item->fitted, &item->in_bom, &item->on_board, NULL,
        NULL};
    return (bool)(read_members(r, members, 9U, targets)
                  && (item->units.count > 0U || cp_json_pull_fail(r->p)));
}

static bool read_components(const Read *r, void *target)
{
    const bool good = read_list(r, read_component, target);
    cp_index_order(r->work->order, r->s->component_count,
                   cp_snap_order_reference, r->s);
    for (size_t i = 1U; i < r->s->component_count && good; ++i) {
        if (cp_text_is(
                cp_snap_text(r->s, r->s->components[r->work->order[i - 1U]]
                                       .reference),
                cp_snap_text(r->s, r->s->components[r->work->order[i]]
                                       .reference))) {
            return cp_json_pull_fail(r->p);
        }
    }
    return good;
}

static bool read_pin(const Read *r, void *target)
{
    static const Member members[] = {{"part", read_text},
        {"number", read_text}, {"type", read_text}, {"function", read_text},
        {"no_connect", read_flag}};
    (void)target;
    CpSnapText part = 0U;
    CpSnapPin *pin = cp_snap_add_pin(r->s);
    if (pin == NULL) {
        return false;
    }
    void *const targets[] = {&part, &pin->number, &pin->type, &pin->function,
                             &pin->no_connect};
    if (!read_members(r, members, 5U, targets)) {
        return false;
    }
    const int component = cp_snap_find_reference(r->s, r->work->order,
        cp_snap_text(r->s, part));
    if (component < 0 || pin->number == 0U) {
        return cp_json_pull_fail(r->p);
    }
    pin->component = (size_t)component;
    pin->net = r->s->net_count - 1U;
    r->s->nets[pin->net].pins++;
    return true;
}

static bool read_pins(const Read *r, void *target)
{
    return read_list(r, read_pin, target);
}

static bool read_net(const Read *r, void *target)
{
    static const Member members[] = {{"name", read_text}, {"class", read_text},
                                     {"pins", read_pins}};
    (void)target;
    CpSnapNet *net = cp_snap_add_net(r->s);
    if (net == NULL) {
        return false;
    }
    void *const targets[] = {&net->name, &net->net_class, NULL};
    return read_members(r, members, 3U, targets);
}

/* One pin with two nets has no single place in a comparison. */
static bool check_pins(const Read *r)
{
    const CpSnapshot *s = r->s;
    cp_index_order(r->work->pins, s->pin_count, cp_snap_order_pin, s);
    for (size_t i = 1U; i < s->pin_count; ++i) {
        const CpSnapPin *left = &s->pins[r->work->pins[i - 1U]];
        const CpSnapPin *right = &s->pins[r->work->pins[i]];
        if (left->component == right->component
            && cp_text_is(cp_snap_text(s, left->number),
                          cp_snap_text(s, right->number))) {
            return cp_json_pull_fail(r->p);
        }
    }
    return true;
}

static bool read_nets(const Read *r, void *target)
{
    return (bool)(read_list(r, read_net, target) && check_pins(r));
}

static bool read_item(const Read *r, void *target)
{
    static const Member members[] = {{"uuid", read_text}, {"text", read_text},
                                     {"x", read_length}, {"y", read_length}};
    (void)target;
    CpSnapItem *item = cp_snap_add_item(r->s);
    if (item == NULL) {
        return false;
    }
    void *const targets[] = {&item->uuid, &item->text, &item->x, &item->y};
    return read_members(r, members, 4U, targets);
}

static bool read_items(const Read *r, void *target)
{
    return read_list(r, read_item, target);
}

static bool read_finding(const Read *r, void *target)
{
    static const Member members[] = {{"rule", read_text},
        {"severity", read_text}, {"sheet", read_text}, {"text", read_text},
        {"excluded", read_flag}, {"items", read_items},
        {"connections", read_text}};
    (void)target;
    CpSnapFinding *finding = cp_snap_add_finding(r->s);
    if (finding == NULL) {
        return false;
    }
    void *const targets[] = {&finding->rule, &finding->severity,
        &finding->sheet, &finding->text, &finding->excluded, NULL,
        &finding->state};
    return read_some(r, members, 7U, 6U, targets);
}

static bool read_findings(const Read *r, void *target)
{
    if (r->p->token.kind == CP_JSON_TOKEN_NULL) {
        return true;
    }
    r->s->has_findings = true;
    return read_list(r, read_finding, target);
}

static bool read_ignored_key(const Read *r, void *target)
{
    (void)target;
    return (bool)(cp_json_pull_string(r->p)
                  && cp_snap_add_ignored(r->s, r->p->text));
}

static bool read_ignored(const Read *r, void *target)
{
    return read_list(r, read_ignored_key, target);
}

static bool read_setting(const Read *r, void *target)
{
    static const Member members[] = {{"name", read_text},
                                     {"value", read_text}};
    (void)target;
    CpSnapText name = 0U;
    CpSnapText value = 0U;
    void *const targets[] = {&name, &value};
    return (bool)(read_members(r, members, 2U, targets)
                  && cp_snap_add_setting(r->s, cp_snap_text(r->s, name),
                                         cp_snap_text(r->s, value)));
}

static bool read_settings(const Read *r, void *target)
{
    return read_list(r, read_setting, target);
}

static bool read_drawing(const Read *r, void *target)
{
    static const Member members[] = {{"file", read_text}, {"hash", read_text}};
    (void)target;
    CpSnapText name = 0U;
    CpSnapText hash = 0U;
    void *const targets[] = {&name, &hash};
    return (bool)(read_members(r, members, 2U, targets)
                  && cp_snap_add_drawing(r->s, cp_snap_text(r->s, name),
                                         cp_snap_text(r->s, hash)));
}

static bool read_drawings(const Read *r, void *target)
{
    return read_list(r, read_drawing, target);
}

/* The parts must stand before the nets that name them. */
static bool read_content(const Read *r, void *target)
{
    static const Member members[] = {{"origin", read_origin},
        {"all_fields", read_flag}, {"sheets", read_sheets},
        {"components", read_components}, {"nets", read_nets},
        {"findings", read_findings}, {"ignored_checks", read_ignored},
        {"rule_settings", read_settings}, {"drawings", read_drawings}};
    size_t *const range = target;
    void *const targets[] = {NULL, &r->s->all_fields, NULL, NULL, NULL, NULL,
                             NULL, NULL, NULL};
    range[0] = r->p->token.offset;
    const bool good = read_members(r, members, 9U, targets);
    range[1] = r->p->scanner.pos;
    return good;
}

static bool read_schema(const Read *r, void *target)
{
    (void)target;
    return (bool)(cp_json_pull_string(r->p)
                  && (cp_text_is(r->p->text, schema)
                      || cp_json_pull_fail(r->p)));
}

static bool input_error(CpError *error, const char *reason, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", reason, message,
        "Use a file that 'copperline generate expectation' wrote, without a change. Make a new one after a review of the design.");
    return false;
}

bool cp_expect_read(const char *text, size_t length, CpSnapshot *snapshot,
                    CpExpectation *e, CpExpectWork *work, CpError *error)
{
    static const Member members[] = {{"schema", read_schema},
        {"digest", read_digest}, {"content", read_content}};
    size_t range[2] = {0U, 0U};
    char digest[32];
    if (text == NULL || snapshot == NULL || e == NULL || work == NULL
        || error == NULL) {
        return false;
    }
    cp_snap_reset(snapshot);
    cp_expect_reset(e);
    const Read r = {.s = snapshot, .e = e, .work = work, .p = &work->pull};
    void *const targets[] = {NULL, NULL, range};
    const bool good = (bool)(cp_json_pull_init(r.p, text, length)
                             && read_members(&r, members, 3U, targets)
                             && cp_json_pull_finish(r.p));
    if (snapshot->overflow || r.p->limit) {
        return input_error(error, "limit_exceeded",
            "The expectation file exceeds a documented budget.");
    }
    if (!good) {
        return input_error(error, "invalid_expectation",
            "The expectation file does not agree with the schema copperline.expectation.v1.");
    }
    cp_symbol_hash(&text[range[0]], range[1] - range[0], digest);
    if (!cp_text_is(digest, e->digest)) {
        return input_error(error, "expectation_changed",
            "The content of the expectation file does not have the digest of the file.");
    }
    return true;
}
