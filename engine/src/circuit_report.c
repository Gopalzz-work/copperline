#include "circuit_report.h"
#include "text.h"

typedef struct {
    FILE *out;
    bool failed;
} Cw;

typedef struct {
    const char *key;
    const char *value;
    size_t cap;
} CwStrField;

static void cw_char(Cw *w, char value)
{
    if (w == NULL || w->out == NULL || w->failed) {
        return;
    }
    if (fputc((int)(unsigned char)value, w->out) == EOF) {
        w->failed = true;
    }
}

static void cw_raw(Cw *w, const char *text)
{
    if (w == NULL || w->out == NULL || w->failed || text == NULL) {
        return;
    }
    if (fputs(text, w->out) == EOF) {
        w->failed = true;
    }
}

static void cw_json_str(Cw *w, const char *text, size_t cap)
{
    static const char hex[] = "0123456789abcdef";
    if (w == NULL || text == NULL || w->failed) {
        return;
    }
    cw_char(w, '"');
    for (size_t i = 0U; i < cap && !w->failed; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (c == 0U) {
            break;
        }
        if (c == (unsigned char)'"' || c == (unsigned char)'\\') {
            cw_char(w, '\\');
            cw_char(w, (char)c);
        } else if (c < 32U) {
            cw_raw(w, "\\u00");
            cw_char(w, hex[((unsigned int)c >> 4U) & 0x0FU]);
            cw_char(w, hex[(unsigned int)c & 0x0FU]);
        } else {
            cw_char(w, (char)c);
        }
    }
    cw_char(w, '"');
}

static void cw_uint(Cw *w, unsigned long long value)
{
    char digits[21] = {0};
    size_t start = sizeof digits - 1U;
    if (w == NULL || w->failed) {
        return;
    }
    if (value == 0ULL) {
        cw_char(w, '0');
        return;
    }
    while (value > 0ULL && start > 0U) {
        start--;
        digits[start] = (char)('0' + (int)(value % 10ULL));
        value /= 10ULL;
    }
    cw_raw(w, &digits[start]);
}

static void cw_comma(Cw *w, bool *first)
{
    if (!*first) {
        cw_char(w, ',');
    }
    *first = false;
}

static void cw_str_field(Cw *w, bool *first, const CwStrField *field)
{
    cw_comma(w, first);
    cw_char(w, '"');
    cw_raw(w, field->key);
    cw_raw(w, "\":");
    cw_json_str(w, field->value, field->cap);
}

static void cw_uint_field(Cw *w, bool *first, const char *key,
                          unsigned long long value)
{
    cw_comma(w, first);
    cw_char(w, '"');
    cw_raw(w, key);
    cw_raw(w, "\":");
    cw_uint(w, value);
}

static bool graph_counts_ok(const CpCircuitGraph *graph)
{
    return (bool)(graph->component_count <= (size_t)CP_CIRCUIT_MAX_COMPONENTS
                  && graph->pin_count <= (size_t)CP_CIRCUIT_MAX_PINS
                  && graph->net_count <= (size_t)CP_CIRCUIT_MAX_NETS
                  && graph->net_pin_count <= (size_t)CP_CIRCUIT_MAX_PINS);
}

static bool pin_links_ok(const CpCircuitGraph *graph)
{
    for (size_t i = 0U; i < graph->pin_count; ++i) {
        const CpCircuitPin *pin = &graph->pins[i];
        if (pin->component_index >= graph->component_count) {
            return false;
        }
        if (pin->net_index < -1) {
            return false;
        }
        if (pin->net_index >= 0
            && (size_t)pin->net_index >= graph->net_count) {
            return false;
        }
    }
    return true;
}

static bool net_range_ok(const CpCircuitNet *net, size_t available)
{
    size_t start = (size_t)net->pin_start;
    size_t count = (size_t)net->pin_count;
    return (bool)(start <= available && count <= available - start);
}

static bool net_pins_ok(const CpCircuitGraph *graph, size_t net_index)
{
    const CpCircuitNet *net = &graph->nets[net_index];
    for (size_t pos = 0U; pos < (size_t)net->pin_count; ++pos) {
        int pi = cp_circuit_net_pin(graph, net_index, pos);
        if (pi < 0 || (size_t)pi >= graph->pin_count
            || graph->pins[(size_t)pi].net_index != (int)net_index) {
            return false;
        }
    }
    return true;
}

static bool net_ranges_ok(const CpCircuitGraph *graph)
{
    for (size_t i = 0U; i < graph->net_count; ++i) {
        if (!net_range_ok(&graph->nets[i], graph->net_pin_count)
            || !net_pins_ok(graph, i)) {
            return false;
        }
    }
    return true;
}

static bool graph_ok(const CpCircuitGraph *graph)
{
    return (bool)(graph_counts_ok(graph) && pin_links_ok(graph)
                  && net_ranges_ok(graph));
}

static void write_component(Cw *w, const CpCircuitComponent *part)
{
    bool first = true;
    cw_char(w, '{');
    cw_str_field(w, &first, &(CwStrField){"instance_path",
        part->instance_path, sizeof part->instance_path});
    cw_str_field(w, &first, &(CwStrField){"source_component_id",
        part->source_component_id, sizeof part->source_component_id});
    cw_str_field(w, &first, &(CwStrField){"display_reference",
        part->display_reference, sizeof part->display_reference});
    cw_uint_field(w, &first, "unit_count",
                  (unsigned long long)part->unit_count);
    cw_char(w, '}');
}

static void write_components(Cw *w, const CpCircuitGraph *graph)
{
    for (size_t i = 0U; i < graph->component_count && !w->failed; ++i) {
        if (i > 0U) {
            cw_char(w, ',');
        }
        write_component(w, &graph->components[i]);
    }
}

static void write_pin_net(Cw *w, const CpCircuitGraph *graph, int net_index)
{
    if (net_index < 0) {
        cw_raw(w, "null");
        return;
    }
    const CpCircuitNet *net = &graph->nets[(size_t)net_index];
    cw_json_str(w, net->name, sizeof net->name);
}

static void write_pin(Cw *w, const CpCircuitGraph *graph,
                      const CpCircuitPin *pin)
{
    const CpCircuitComponent *part =
        &graph->components[pin->component_index];
    bool first = true;
    cw_char(w, '{');
    cw_str_field(w, &first, &(CwStrField){"instance_path",
        part->instance_path, sizeof part->instance_path});
    cw_str_field(w, &first, &(CwStrField){"source_component_id",
        part->source_component_id, sizeof part->source_component_id});
    cw_uint_field(w, &first, "pin_number",
                  (unsigned long long)pin->pin_number);
    cw_str_field(w, &first, &(CwStrField){"source_port_id",
        pin->source_port_id, sizeof pin->source_port_id});
    cw_uint_field(w, &first, "unit", (unsigned long long)pin->unit);
    cw_raw(w, ",\"net\":");
    write_pin_net(w, graph, pin->net_index);
    cw_char(w, '}');
}

static void write_pins(Cw *w, const CpCircuitGraph *graph)
{
    for (size_t i = 0U; i < graph->pin_count && !w->failed; ++i) {
        if (i > 0U) {
            cw_char(w, ',');
        }
        write_pin(w, graph, &graph->pins[i]);
    }
}

static void write_pin_ref(Cw *w, const CpCircuitGraph *graph,
                          const CpCircuitPin *pin)
{
    const CpCircuitComponent *part =
        &graph->components[pin->component_index];
    bool first = true;
    cw_char(w, '{');
    cw_str_field(w, &first, &(CwStrField){"instance_path",
        part->instance_path, sizeof part->instance_path});
    cw_str_field(w, &first, &(CwStrField){"source_component_id",
        part->source_component_id, sizeof part->source_component_id});
    cw_uint_field(w, &first, "pin_number",
                  (unsigned long long)pin->pin_number);
    cw_char(w, '}');
}

static void write_net(Cw *w, const CpCircuitGraph *graph, size_t net_index)
{
    const CpCircuitNet *net = &graph->nets[net_index];
    bool first = true;
    cw_char(w, '{');
    cw_str_field(w, &first, &(CwStrField){"source_net_id",
        net->source_net_id, sizeof net->source_net_id});
    cw_str_field(w, &first, &(CwStrField){"name",
        net->name, sizeof net->name});
    cw_raw(w, ",\"pins\":[");
    for (size_t pos = 0U; pos < (size_t)net->pin_count && !w->failed; ++pos) {
        if (pos > 0U) {
            cw_char(w, ',');
        }
        int pi = cp_circuit_net_pin(graph, net_index, pos);
        if (pi < 0 || (size_t)pi >= graph->pin_count) {
            w->failed = true;
            return;
        }
        write_pin_ref(w, graph, &graph->pins[(size_t)pi]);
    }
    cw_raw(w, "]}");
}

static void write_nets(Cw *w, const CpCircuitGraph *graph)
{
    for (size_t i = 0U; i < graph->net_count && !w->failed; ++i) {
        if (i > 0U) {
            cw_char(w, ',');
        }
        write_net(w, graph, i);
    }
}

static void write_graph(Cw *w, const CpCircuitGraph *graph)
{
    cw_raw(w, "{\"component_count\":");
    cw_uint(w, (unsigned long long)graph->component_count);
    cw_raw(w, ",\"pin_count\":");
    cw_uint(w, (unsigned long long)graph->pin_count);
    cw_raw(w, ",\"net_count\":");
    cw_uint(w, (unsigned long long)graph->net_count);
    cw_raw(w, ",\"connected_pin_count\":");
    cw_uint(w, (unsigned long long)graph->net_pin_count);
    cw_raw(w, ",\"components\":[");
    write_components(w, graph);
    cw_raw(w, "],\"pins\":[");
    write_pins(w, graph);
    cw_raw(w, "],\"nets\":[");
    write_nets(w, graph);
    cw_raw(w, "]}");
}

static void build_summary(const CpCircuitGraph *graph, char *out, size_t cap)
{
    CpText text;
    cp_text_init(&text, out, cap);
    cp_text_add(&text, "Circuit JSON: ");
    cp_text_uint(&text, (unsigned long long)graph->component_count);
    cp_text_add(&text, " components, ");
    cp_text_uint(&text, (unsigned long long)graph->pin_count);
    cp_text_add(&text, " pins, ");
    cp_text_uint(&text, (unsigned long long)graph->net_count);
    cp_text_add(&text, " nets, ");
    cp_text_uint(&text, (unsigned long long)graph->net_pin_count);
    cp_text_add(&text, " connected pins.");
    if (text.failed) {
        out[0] = '\0';
    }
}

static void write_error(Cw *w, const CpError *error)
{
    bool first = true;
    cw_char(w, '{');
    cw_str_field(w, &first, &(CwStrField){"category", error->category,
        sizeof error->category});
    cw_uint_field(w, &first, "code", (unsigned long long)error->status);
    cw_str_field(w, &first, &(CwStrField){"reason", error->reason,
        sizeof error->reason});
    cw_str_field(w, &first, &(CwStrField){"message", error->message,
        sizeof error->message});
    cw_str_field(w, &first, &(CwStrField){"recovery", error->recovery,
        sizeof error->recovery});
    cw_char(w, '}');
}

static void write_success(Cw *w, const CpCircuitInspect *inspect)
{
    char summary[CP_SUMMARY_CAP] = {0};
    build_summary(&inspect->graph, summary, sizeof summary);
    cw_raw(w, ",\"graph\":");
    write_graph(w, &inspect->graph);
    cw_raw(w, ",\"summary\":");
    cw_json_str(w, summary, sizeof summary);
}

bool cp_circuit_report_write(const CpCircuitInspect *inspect, FILE *out)
{
    if (inspect == NULL || out == NULL) {
        return false;
    }
    bool ok = (bool)(inspect->error.status == CP_STATUS_OK);
    if (ok && !graph_ok(&inspect->graph)) {
        return false;
    }
    Cw w = {out, false};
    cw_raw(&w, "{\"schema\":\"copperline.circuit-json.v1\",\"ok\":");
    cw_raw(&w, ok ? "true" : "false");
    cw_raw(&w, ",\"operation\":\"inspect_circuit_json\"");
    if (ok) {
        write_success(&w, inspect);
    } else {
        cw_raw(&w, ",\"error\":");
        write_error(&w, &inspect->error);
    }
    cw_raw(&w, "}\n");
    if (w.failed) {
        return false;
    }
    return true;
}
