#include "json_write.h"
#include "reference_report.h"
#include "text.h"

/* The instances as Circuit JSON. Each instance is one group, and each name of
 * a component starts with the name of its instance, so instances stay apart.
 * The output has no values and no orderable identifiers. */

enum { ID_CAP = 64, MAX_PIN_NUMBER = 9999 };

typedef struct {
    CpJsonWriter *w;
    const CpRefPattern *p;
    const CpRefInstance *instance;
    const CpRefResult *result;
} View;

typedef struct {
    const char *prefix;
    const char *first;
    const char *second;
    const char *third;
} Name;

/* Join up to three parts with a point. No part contains a point, except a pin
 * number, which is last. */
static void write_id(CpJsonWriter *w, const char *key, const Name *name)
{
    char text[ID_CAP];
    CpText id;
    cp_text_init(&id, text, sizeof text);
    cp_text_add(&id, name->prefix);
    cp_text_add(&id, name->first);
    if (name->second != NULL) {
        cp_text_char(&id, '.');
        cp_text_add(&id, name->second);
    }
    if (name->third != NULL) {
        cp_text_char(&id, '.');
        cp_text_add(&id, name->third);
    }
    w->failed = (bool)(w->failed || id.failed);
    cp_json_write_text(w, key, text);
}

/* Return the number, or 0 for a text that is not from 1 to 9999. */
static unsigned pin_number(const char *text)
{
    unsigned value = 0U;
    size_t i = 0U;
    for (; i < 5U && text[i] >= '0' && text[i] <= '9'; ++i) {
        value = (value * 10U) + (unsigned)(text[i] - '0');
    }
    return text[i] == '\0' && text[0] != '0' && value <= (unsigned)MAX_PIN_NUMBER
               ? value : 0U;
}

static void begin(CpJsonWriter *w, const char *type)
{
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "type", type);
}

static Name net_id(const View *v, int node)
{
    const CpRefElement *element = &v->p->elements[node];
    if (element->kind == CP_REF_PORT) {
        const CpRefConnection *own = cp_ref_connection_of(v->instance, node);
        const Name name = {"net:", own == NULL ? "" : own->net, NULL, NULL};
        return name;
    }
    const Name name = {"inner:", v->instance->id, element->id, NULL};
    return name;
}

static void write_pin(const View *v, const CpRefElement *part, size_t index)
{
    const CpRefPin *pin = &v->p->pins[index];
    const int node = v->result->pins[index].node;
    const Name port = {"", v->instance->id, part->id, pin->number};
    const Name owner = {"", v->instance->id, part->id, NULL};
    begin(v->w, "source_port");
    write_id(v->w, "source_port_id", &port);
    write_id(v->w, "source_component_id", &owner);
    cp_json_write_uint(v->w, "pin_number",
                       (unsigned long long)pin_number(pin->number));
    cp_json_write_end(v->w);
    if (node < 0) {
        return;
    }
    const Name net = net_id(v, node);
    begin(v->w, "source_trace");
    write_id(v->w, "source_trace_id", &port);
    cp_json_write_array(v->w, "connected_source_port_ids");
    write_id(v->w, NULL, &port);
    cp_json_write_end(v->w);
    cp_json_write_array(v->w, "connected_source_net_ids");
    write_id(v->w, NULL, &net);
    cp_json_write_end(v->w);
    cp_json_write_end(v->w);
}

static unsigned unit_count(const View *v, const CpRefElement *part)
{
    unsigned count = 1U;
    for (size_t i = 0U; i < part->count; ++i) {
        unsigned unit = v->result->pins[part->first + i].unit;
        count = unit > count ? unit : count;
    }
    return count;
}

static void write_unit(const View *v, const CpRefElement *part, unsigned unit)
{
    cp_json_write_object(v->w, NULL);
    cp_json_write_uint(v->w, "unit", (unsigned long long)unit);
    cp_json_write_array(v->w, "pins");
    for (size_t i = part->first; i < part->first + part->count; ++i) {
        if (v->result->pins[i].unit == unit) {
            cp_json_write_uint(v->w, NULL,
                (unsigned long long)pin_number(v->p->pins[i].number));
        }
    }
    cp_json_write_end(v->w);
    cp_json_write_end(v->w);
}

static void write_units(const View *v, const CpRefElement *part, unsigned count)
{
    const Name owner = {"", v->instance->id, part->id, NULL};
    begin(v->w, "copperline_unit_mapping");
    write_id(v->w, "source_component_id", &owner);
    cp_json_write_array(v->w, "units");
    for (unsigned unit = 1U; unit <= count; ++unit) {
        write_unit(v, part, unit);
    }
    cp_json_write_end(v->w);
    cp_json_write_end(v->w);
}

static void write_part(const View *v, const CpRefElement *part)
{
    const Name id = {"", v->instance->id, part->id, NULL};
    unsigned units = unit_count(v, part);
    begin(v->w, "source_component");
    write_id(v->w, "source_component_id", &id);
    cp_json_write_text(v->w, "source_group_id", v->instance->id);
    cp_json_write_text(v->w, "name", part->id);
    cp_json_write_uint(v->w, "unit_count", (unsigned long long)units);
    cp_json_write_end(v->w);
    for (size_t i = 0U; i < part->count; ++i) {
        write_pin(v, part, part->first + i);
    }
    if (units > 1U) {
        write_units(v, part, units);
    }
}

static void write_net(CpJsonWriter *w, const Name *id, const char *name)
{
    begin(w, "source_net");
    write_id(w, "source_net_id", id);
    cp_json_write_text(w, "name", name);
    cp_json_write_end(w);
}

static bool uses_net(const CpRefInstance *instance, const char *net)
{
    for (size_t i = 0U; i < instance->connection_count; ++i) {
        if (cp_text_is(instance->connections[i].net, net)) {
            return true;
        }
    }
    return false;
}

/* An earlier instance can already have written a net of the design. */
static bool net_written(const CpRefDesign *design, size_t index,
                        const char *net)
{
    for (size_t i = 0U; i < index; ++i) {
        if (uses_net(&design->instances[i], net)) {
            return true;
        }
    }
    return false;
}

static void write_nets(const View *v, const CpRefDesign *design, size_t index)
{
    for (size_t i = 0U; i < v->p->element_count; ++i) {
        char name[CP_REF_NAME_CAP * 2];
        if (v->p->elements[i].kind > CP_REF_NET) {
            return;
        }
        bool named = cp_ref_net_name(v->p, v->instance, (int)i, name,
                                     sizeof name);
        if (named && !net_written(design, index, name)) {
            const Name id = net_id(v, (int)i);
            write_net(v->w, &id, name);
        }
    }
}

static void write_instance(CpJsonWriter *w, const CpRefWork *work, size_t index)
{
    const CpRefInstance *instance = &work->design.instances[index];
    const View v = {w, &work->patterns[instance->pattern], instance,
                    &work->results[index]};
    begin(w, "source_group");
    cp_json_write_text(w, "source_group_id", instance->id);
    cp_json_write_text(w, "name", instance->id);
    cp_json_write_text(w, "parent_source_group_id", "root.");
    cp_json_write_end(w);
    write_nets(&v, &work->design, index);
    for (size_t i = 0U; i < v.p->element_count; ++i) {
        const CpRefPartUse *use = cp_ref_use_of(instance, (int)i);
        if (use != NULL && use->fitted) {
            write_part(&v, &v.p->elements[i]);
        }
    }
}

static bool pattern_numbers_ok(const CpRefPattern *pattern)
{
    for (size_t i = 0U; i < pattern->pin_count; ++i) {
        if (pin_number(pattern->pins[i].number) == 0U) {
            return false;
        }
    }
    return true;
}

/* The format has no text for a pin such as A1. */
static bool numbers_ok(const CpRefWork *work)
{
    for (size_t i = 0U; i < work->pattern_count; ++i) {
        if (!pattern_numbers_ok(&work->patterns[i])) {
            return false;
        }
    }
    return true;
}

bool cp_ref_circuit_write(CpRefWork *work, FILE *out)
{
    if (!numbers_ok(work)) {
        cp_error_set(&work->error, CP_STATUS_SCOPE, "unsupported",
            "unsupported_pin_number",
            "Circuit JSON has no text for a pin number such as A1.",
            "Use the report. It has each exact pin number.");
        return false;
    }
    CpJsonWriter writer;
    cp_json_write_init(&writer, out);
    cp_json_write_array(&writer, NULL);
    begin(&writer, "source_group");
    cp_json_write_text(&writer, "source_group_id", "root.");
    cp_json_write_text(&writer, "name", work->design.id);
    cp_json_write_end(&writer);
    for (size_t i = 0U; i < work->design.instance_count; ++i) {
        write_instance(&writer, work, i);
    }
    cp_json_write_end(&writer);
    if (!cp_json_write_finish(&writer)) {
        cp_error_set(&work->error, CP_STATUS_INTERNAL, "internal",
            "output_failed", "The output could not be written.", "Try again.");
        return false;
    }
    return true;
}
