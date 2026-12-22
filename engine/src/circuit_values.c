#include "circuit.h"
#include "circuit_internal.h"
#include "json_scan.h"
#include "status.h"
#include "text.h"

/* The part numbers and values that a source_component states. The connectivity
 * parser accepts these fields and does not interpret them. This module reads
 * the same document again and keeps their exact text in the graph. */

typedef enum { KIND_TEXT = 0, KIND_NUMBER = 1, KIND_SUPPLIERS = 2 } FieldKind;

static const struct {
    const char *key;
    FieldKind kind;
} stated_fields[CP_CIRCUIT_FIELD_COUNT] = {
    [CP_FIELD_PART_NUMBER] = {"manufacturer_part_number", KIND_TEXT},
    [CP_FIELD_SUPPLIER_NUMBER] = {"supplier_part_numbers", KIND_SUPPLIERS},
    [CP_FIELD_RESISTANCE] = {"resistance", KIND_NUMBER},
    [CP_FIELD_CAPACITANCE] = {"capacitance", KIND_NUMBER},
    [CP_FIELD_INDUCTANCE] = {"inductance", KIND_NUMBER},
    [CP_FIELD_FREQUENCY] = {"frequency", KIND_NUMBER},
    [CP_FIELD_DISPLAY_RESISTANCE] = {"display_resistance", KIND_TEXT},
    [CP_FIELD_DISPLAY_CAPACITANCE] = {"display_capacitance", KIND_TEXT},
    [CP_FIELD_DISPLAY_INDUCTANCE] = {"display_inductance", KIND_TEXT},
    [CP_FIELD_DISPLAY_FREQUENCY] = {"display_frequency", KIND_TEXT},
    [CP_FIELD_DISPLAY_VALUE] = {"display_value", KIND_TEXT},
    [CP_FIELD_VOLTAGE] = {"voltage", KIND_NUMBER},
    [CP_FIELD_CURRENT] = {"current", KIND_NUMBER},
    [CP_FIELD_CAPACITY] = {"capacity", KIND_NUMBER},
    [CP_FIELD_VOLTAGE_RATING] = {"voltage_rating_volts", KIND_NUMBER},
    [CP_FIELD_CURRENT_RATING] = {"current_rating_amps", KIND_NUMBER},
    [CP_FIELD_MAX_VOLTAGE_RATING] = {"max_voltage_rating", KIND_NUMBER},
    [CP_FIELD_MAX_CURRENT_RATING] = {"max_current_rating", KIND_NUMBER},
    [CP_FIELD_MAX_RESISTANCE] = {"max_resistance", KIND_NUMBER},
    [CP_FIELD_LOAD_CAPACITANCE] = {"load_capacitance", KIND_NUMBER},
    [CP_FIELD_SERIES_RESISTANCE] =
        {"equivalent_series_resistance", KIND_NUMBER},
    [CP_FIELD_DISPLAY_MAX_RESISTANCE] = {"display_max_resistance", KIND_TEXT},
    [CP_FIELD_DISPLAY_LOAD_CAPACITANCE] =
        {"display_load_capacitance", KIND_TEXT}};

typedef struct {
    CpJsonScanner scanner;
    CpCircuitWorkspace *workspace;
    CpError *error;
    unsigned depth;
    int field;              /* The field of the last key in a record, or -1. */
    bool type_key;
    bool id_key;
    bool component;         /* The record is a source_component. */
    char id[CP_CIRCUIT_ID_CAP];
    unsigned seen;
    char supplier[CP_CIRCUIT_ID_CAP];
    size_t start;
} Reader;

const char *cp_circuit_field_name(CpCircuitField field)
{
    return field >= 0 && field < CP_CIRCUIT_FIELD_COUNT
        ? stated_fields[field].key : "";
}

static bool fail(const Reader *r, const char *reason, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_error_set(r->error, CP_STATUS_INPUT, "invalid_input", reason, message,
                 "Provide a valid Circuit JSON array matching docs/circuit-json.md.");
    return false;
}

static bool malformed(const Reader *r)
{
    /* The fields of an ignored record have no rule. The type can follow, so
     * the record keeps the error until its end. */
    return fail(r, "malformed_field",
        "A part number, a supplier number or a value of a source_component has a wrong type or is not clean text.");
}

static void note_error(Reader *r)
{
    r->workspace->statement_error = true;
}

static void add_statement(Reader *r, const char *text)
{
    CpCircuitWorkspace *ws = r->workspace;
    if (ws->statement_count >= (size_t)CP_CIRCUIT_MAX_STATEMENTS
        || ws->statement_count - r->start
            >= (size_t)CP_CIRCUIT_MAX_COMPONENT_STATEMENTS) {
        ws->statement_limit = true;
        return;
    }
    CpCircuitStatement *s = &ws->statements[ws->statement_count];
    cp_zero_bytes(s, sizeof *s);
    s->field = (CpCircuitField)r->field;
    if (text[0] == '\0' || !cp_text_clean(text, sizeof s->text, CP_TEXT_NAME)
        || !cp_copy(s->text, sizeof s->text, text)
        || !cp_copy(s->supplier, sizeof s->supplier, r->supplier)) {
        note_error(r);
        return;
    }
    ws->statement_count++;
}

static bool copy_number(char out[CP_CIRCUIT_NAME_CAP], const CpJsonToken *token)
{
    if (token->lexeme_len >= (size_t)CP_CIRCUIT_NAME_CAP) {
        return false;
    }
    for (size_t i = 0U; i < token->lexeme_len; ++i) {
        out[i] = token->lexeme[i];
    }
    out[token->lexeme_len] = '\0';
    return true;
}

/* A value of a record. */
static void take_value(Reader *r, const CpJsonToken *token, const char *text)
{
    char number[CP_CIRCUIT_NAME_CAP] = {0};
    if (r->type_key) {
        r->component = (bool)(token->kind == CP_JSON_TOKEN_STRING
                              && cp_text_is(text, "source_component"));
    } else if (r->id_key) {
        (void)cp_copy(r->id, sizeof r->id, text);
    }
    if (r->field < 0 || token->kind == CP_JSON_TOKEN_NULL) {
        return;
    }
    FieldKind kind = stated_fields[r->field].kind;
    if (kind == KIND_TEXT && token->kind == CP_JSON_TOKEN_STRING
        && !token->truncated && !token->has_nul) {
        add_statement(r, text);
    } else if (kind == KIND_NUMBER && token->kind == CP_JSON_TOKEN_NUMBER
               && copy_number(number, token)) {
        add_statement(r, number);
    } else {
        note_error(r);
    }
}

static void select_field(Reader *r, unsigned index)
{
    r->field = (int)index;
    if ((r->seen & (1U << index)) != 0U) {
        note_error(r);
    }
    r->seen |= 1U << index;
}

static void take_key(Reader *r, const CpJsonToken *token, const char *key)
{
    r->field = -1;
    r->supplier[0] = '\0';
    r->type_key = (bool)(!token->truncated && cp_text_is(key, "type"));
    r->id_key = (bool)(!token->truncated
                       && cp_text_is(key, "source_component_id"));
    for (int i = 0; i < CP_CIRCUIT_FIELD_COUNT && !token->truncated; ++i) {
        if (cp_text_is(key, stated_fields[i].key)) {
            select_field(r, (unsigned)i);
        }
    }
}

/* supplier_part_numbers has one array of texts for each supplier. */
static bool supplier_repeats(const Reader *r)
{
    const CpCircuitWorkspace *ws = r->workspace;
    for (size_t i = r->start; i < ws->statement_count; ++i) {
        if (ws->statements[i].field == CP_FIELD_SUPPLIER_NUMBER
            && cp_text_is(ws->statements[i].supplier, r->supplier)) {
            return true;
        }
    }
    return false;
}

static void take_supplier(Reader *r, const CpJsonToken *token, const char *text)
{
    if (r->depth == 3U && token->kind == CP_JSON_TOKEN_KEY) {
        if (token->truncated || token->has_nul || text[0] == '\0'
            || !cp_text_clean(text, sizeof r->supplier, CP_TEXT_NAME)
            || !cp_copy(r->supplier, sizeof r->supplier, text)
            || supplier_repeats(r)) {
            note_error(r);
        }
    } else if (r->depth == 4U && token->kind == CP_JSON_TOKEN_STRING
               && !token->truncated && !token->has_nul) {
        add_statement(r, text);
    } else {
        note_error(r);
    }
}

/* The record is complete. Keep the statements of a component only. */
static bool end_record(Reader *r)
{
    CpCircuitWorkspace *ws = r->workspace;
    if (!r->component) {
        ws->statement_count = r->start;
        ws->statement_error = false;
        ws->statement_limit = false;
        return true;
    }
    if (ws->statement_error) {
        return malformed(r);
    }
    if (ws->statement_limit) {
        return fail(r, "limit_exceeded",
                    "The components state too many part numbers and values.");
    }
    for (size_t i = 0U; i < ws->component_count; ++i) {
        if (cp_text_is(ws->components[i].source_component_id, r->id)) {
            ws->components[i].statement_start = r->start;
            ws->components[i].statement_count = ws->statement_count - r->start;
        }
    }
    return true;
}

static void start_record(Reader *r)
{
    r->component = false;
    r->id[0] = '\0';
    r->seen = 0U;
    r->field = -1;
    r->start = r->workspace->statement_count;
}

static void open_container(Reader *r, CpJsonTokenKind kind)
{
    r->depth++;
    bool object = (bool)(kind == CP_JSON_TOKEN_OBJECT_BEGIN);
    if (r->depth == 2U) {
        start_record(r);
    } else if (r->depth >= 3U && r->field >= 0
               && (stated_fields[r->field].kind != KIND_SUPPLIERS
                   || r->depth > 4U || object != (r->depth == 3U))) {
        note_error(r);
    }
}

static bool take_token(Reader *r, const CpJsonToken *token, const char *text)
{
    switch (token->kind) {
    case CP_JSON_TOKEN_OBJECT_BEGIN:
    case CP_JSON_TOKEN_ARRAY_BEGIN:
        open_container(r, token->kind);
        return true;
    case CP_JSON_TOKEN_OBJECT_END:
    case CP_JSON_TOKEN_ARRAY_END:
        r->depth--;
        return r->depth == 1U ? end_record(r) : true;
    case CP_JSON_TOKEN_KEY:
    case CP_JSON_TOKEN_STRING:
    case CP_JSON_TOKEN_NUMBER:
    case CP_JSON_TOKEN_TRUE:
    case CP_JSON_TOKEN_FALSE:
    case CP_JSON_TOKEN_NULL:
    default:
        break;
    }
    if (r->depth == 2U && token->kind == CP_JSON_TOKEN_KEY) {
        take_key(r, token, text);
    } else if (r->depth == 2U) {
        take_value(r, token, text);
    } else if (r->depth > 2U && r->field >= 0) {
        take_supplier(r, token, text);
    }
    return true;
}

/* Field, supplier and then the order of the document. */
static bool statement_before(const CpCircuitStatement *a,
                             const CpCircuitStatement *b)
{
    if (a->field != b->field) {
        return (bool)(a->field < b->field);
    }
    return (bool)(cp_string_compare(a->supplier, b->supplier) < 0);
}

static void place(CpCircuitGraph *graph, size_t first,
                  const CpCircuitStatement *item)
{
    size_t at = graph->statement_count;
    while (at > first && statement_before(item, &graph->statements[at - 1U])) {
        graph->statements[at] = graph->statements[at - 1U];
        at--;
    }
    graph->statements[at] = *item;
    graph->statement_count++;
}

static void take_record(const CpCircuitWorkspace *ws, CpCircuitGraph *graph,
                        const CpCircuitComponent *component,
                        const CpCircuitComponentRecord *record)
{
    if (!cp_text_is(record->source_component_id,
                    component->source_component_id)) {
        return;
    }
    for (size_t k = 0U; k < record->statement_count; ++k) {
        place(graph, component->statement_start,
              &ws->statements[record->statement_start + k]);
    }
}

/* The components of the graph have their final order. */
static void take_statements(const CpCircuitWorkspace *ws, CpCircuitGraph *graph)
{
    for (size_t c = 0U; c < graph->component_count; ++c) {
        CpCircuitComponent *component = &graph->components[c];
        component->statement_start = graph->statement_count;
        for (size_t i = 0U; i < ws->component_count; ++i) {
            take_record(ws, graph, component, &ws->components[i]);
        }
        component->statement_count =
            graph->statement_count - component->statement_start;
    }
}

bool cp_circuit_read_values(const char *text, size_t len,
                            CpCircuitWorkspace *workspace,
                            CpCircuitGraph *graph, CpError *error)
{
    if (text == NULL || workspace == NULL || graph == NULL) {
        return false;
    }
    Reader r;
    CpJsonScanLimits limits;
    cp_zero_bytes(&r, sizeof r);
    r.workspace = workspace;
    r.error = error;
    r.field = -1;
    cp_json_scan_limits_default(&limits);
    CpJsonScanStatus status = cp_json_scan_init(&r.scanner, text, len, &limits);
    for (size_t i = 0U; i < (size_t)CP_JSON_SCAN_TOKEN_CAP
                        && status == CP_JSON_SCAN_OK; ++i) {
        CpJsonToken token = {0};
        char decoded[CP_CIRCUIT_NAME_CAP] = {0};
        status = cp_json_scan_next(&r.scanner, &token, decoded, sizeof decoded);
        if (status == CP_JSON_SCAN_OK && !take_token(&r, &token, decoded)) {
            return false;
        }
    }
    if (status != CP_JSON_SCAN_DONE) {
        return fail(&r, "invalid_json", "Malformed JSON.");
    }
    take_statements(workspace, graph);
    return true;
}
