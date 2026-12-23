#include <limits.h>
#include "circuit.h"
#include "circuit_internal.h"
#include "cp_limits.h"
#include "json_scan.h"
#include "status.h"
#include "text.h"

enum {
    KEY_CAP = 64,
    PATH_CAP = 96
};

static const char *const RECOVERY_FIX =
    "Provide a valid Circuit JSON array matching docs/circuit-json.md.";
static const char *const RECOVERY_LIMIT =
    "Reduce the circuit size, nesting or record count below the limits in docs/circuit-json.md.";

typedef struct {
    bool negative;
    bool integer;
    bool overflow;
    unsigned value;
} NumScan;

typedef enum {
    TO_NONE = 0,
    TO_INVALID,
    TO_IGNORED,
    TO_UNKNOWN,
    TO_GROUP,
    TO_COMPONENT,
    TO_PORT,
    TO_NET,
    TO_TRACE,
    TO_MAPPING,
    TO_NUMBERS
} TypeOutcome;

#define RF_TYPE 0x0001U
#define RF_COMPONENT_ID 0x0002U
#define RF_NAME 0x0004U
#define RF_GROUP_ID 0x0008U
#define RF_PARENT_GROUP_ID 0x0010U
#define RF_UNIT_COUNT 0x0020U
#define RF_PORT_ID 0x0040U
#define RF_PIN_NUMBER 0x0080U
#define RF_NET_ID 0x0100U
#define RF_TRACE_ID 0x0200U
#define RF_CONNECTED_PORTS 0x0400U
#define RF_CONNECTED_NETS 0x0800U
#define RF_MEMBER_GROUPS 0x1000U
#define RF_UNITS 0x2000U
#define RF_ERROR_TYPE 0x4000U
#define RF_SUBCIRCUIT_ID 0x8000U
#define RF_PARENT_SUBCIRCUIT_ID 0x10000U
#define RF_NUMBERS 0x20000U

/* Record types that permit an ignored field. */
#define PR_GROUP 0x01U
#define PR_COMPONENT 0x02U
#define PR_PORT 0x04U
#define PR_NET 0x08U
#define PR_TRACE 0x10U
#define PR_MAPPING 0x20U
#define PR_NUMBERS 0x40U
#define PR_ALL 0x7FU

typedef struct {
    char type[CP_CIRCUIT_TYPE_CAP];
    char component_id[CP_CIRCUIT_ID_CAP];
    char name[CP_CIRCUIT_NAME_CAP];
    char group_id[CP_CIRCUIT_ID_CAP];
    char parent_id[CP_CIRCUIT_ID_CAP];
    bool has_group;
    bool has_parent;
    char subcircuit_id[CP_CIRCUIT_ID_CAP];
    char parent_subcircuit_id[CP_CIRCUIT_ID_CAP];
    char port_id[CP_CIRCUIT_ID_CAP];
    unsigned pin_number;
    char net_id[CP_CIRCUIT_ID_CAP];
    char trace_id[CP_CIRCUIT_ID_CAP];
    unsigned unit_count;
    unsigned connected_port_count;
    char connected_port_id[CP_CIRCUIT_ID_CAP];
    unsigned connected_net_count;
    char connected_net_id[CP_CIRCUIT_ID_CAP];
    unsigned member_group_count;
    unsigned map_unit_count;
    unsigned map_unit_number[CP_CIRCUIT_MAX_UNITS];
    unsigned map_unit_flags[CP_CIRCUIT_MAX_UNITS];
    unsigned map_unit_pin_start[CP_CIRCUIT_MAX_UNITS];
    unsigned map_unit_pin_count[CP_CIRCUIT_MAX_UNITS];
    unsigned map_pins[CP_CIRCUIT_MAX_PINS];
    unsigned map_pin_count;
    unsigned pin_text_count; /* Staged after the entries of the workspace. */
    bool type_has_error;
    TypeOutcome type_outcome;
    unsigned type_observations;
    bool type_ambiguous;
    unsigned permitted_records;
    const char *error_reason;
    const char *error_message;
    const char *error_recovery;
} Record;

typedef struct {
    bool is_object;
    bool capture;
    bool key_ok;
    bool has_item;
    char key[KEY_CAP];
    unsigned seen_mask;
    int map_unit; /* The slot of a units or numbers entry, or -1. */
} PFrame;

typedef struct {
    const char *text;
    size_t len;
    CpJsonScanner scanner;
    size_t steps;
    unsigned depth;
    unsigned record_index;
    unsigned rec_mask;
    CpCircuitWorkspace *workspace;
    CpError *error;
    bool root_first;
    bool after_top_item;
    PFrame frames[CP_MAX_JSON_DEPTH];
    Record rec;
} Parser;

typedef enum {
    SC_IGNORE = 0,
    SC_TYPE,
    SC_COMPONENT_ID,
    SC_NAME,
    SC_GROUP_ID,
    SC_PARENT_GROUP_ID,
    SC_UNIT_COUNT,
    SC_PORT_ID,
    SC_PIN_NUMBER,
    SC_NET_ID,
    SC_TRACE_ID,
    SC_CONN_PORT,
    SC_CONN_NET,
    SC_MEMBER_GROUP,
    SC_UNIT_NUMBER,
    SC_UNIT_PIN,
    SC_TEXT_PIN,
    SC_TEXT_NUMBER,
    SC_ERROR_TYPE,
    SC_SUBCIRCUIT_ID,
    SC_PARENT_SUBCIRCUIT_ID
} ScalarField;

typedef struct {
    ScalarField field;
    unsigned unit_index;
} ScalarPlan;

typedef struct {
    bool capture;
    int map_unit;
} ContainerPlan;

typedef enum {
    TK_OK = 0,
    TK_LIMIT = 1,
    TK_INVALID = 2
} TokenResult;

typedef enum {
    RK_IGNORED = 0,
    RK_UNKNOWN,
    RK_GROUP,
    RK_COMPONENT,
    RK_PORT,
    RK_NET,
    RK_TRACE,
    RK_MAPPING,
    RK_NUMBERS
} RecordKind;

static const struct {
    const char *key;
    unsigned bit;
} record_keys[] = {
    {"type", RF_TYPE},
    {"source_component_id", RF_COMPONENT_ID},
    {"name", RF_NAME},
    {"source_group_id", RF_GROUP_ID},
    {"parent_source_group_id", RF_PARENT_GROUP_ID},
    {"unit_count", RF_UNIT_COUNT},
    {"source_port_id", RF_PORT_ID},
    {"pin_number", RF_PIN_NUMBER},
    {"source_net_id", RF_NET_ID},
    {"source_trace_id", RF_TRACE_ID},
    {"connected_source_port_ids", RF_CONNECTED_PORTS},
    {"connected_source_net_ids", RF_CONNECTED_NETS},
    {"member_source_group_ids", RF_MEMBER_GROUPS},
    {"units", RF_UNITS},
    {"numbers", RF_NUMBERS},
    {"error_type", RF_ERROR_TYPE},
    {"subcircuit_id", RF_SUBCIRCUIT_ID},
    {"parent_subcircuit_id", RF_PARENT_SUBCIRCUIT_ID}
};

/* The one permitted field with a checked value: only [] states nothing. */
#define INTERNAL_CONNECTIONS "internally_connected_source_port_ids"

/* Fields that this parser does not interpret. They cannot change a connection.
   circuit_values.c reads the part numbers and values of them.
   The names come from the circuit-json 0.0.574 types. A field that is not in
   this table or in record_keys rejects the record. See docs/circuit-json.md. */
static const struct {
    const char *key;
    unsigned records;
} permitted_keys[] = {
    {INTERNAL_CONNECTIONS, PR_COMPONENT},
    {"subcircuit_connectivity_map_key", PR_PORT | PR_NET | PR_TRACE},
    {"display_name", PR_COMPONENT | PR_TRACE},
    {"is_subcircuit", PR_GROUP},
    {"default_schematic_length_unit", PR_GROUP},
    {"show_as_schematic_box", PR_GROUP},
    {"was_automatically_named", PR_GROUP},
    {"ftype", PR_COMPONENT},
    {"manufacturer_part_number", PR_COMPONENT},
    {"supplier_part_numbers", PR_COMPONENT},
    {"display_value", PR_COMPONENT},
    {"are_pins_interchangeable", PR_COMPONENT},
    {"capacitance", PR_COMPONENT},
    {"capacity", PR_COMPONENT},
    {"channel_type", PR_COMPONENT},
    {"color", PR_COMPONENT},
    {"current", PR_COMPONENT},
    {"current_rating_amps", PR_COMPONENT},
    {"display_capacitance", PR_COMPONENT},
    {"display_frequency", PR_COMPONENT},
    {"display_inductance", PR_COMPONENT},
    {"display_load_capacitance", PR_COMPONENT},
    {"display_max_resistance", PR_COMPONENT},
    {"display_resistance", PR_COMPONENT},
    {"duty_cycle", PR_COMPONENT},
    {"equivalent_series_resistance", PR_COMPONENT},
    {"fall_time", PR_COMPONENT},
    {"footprint_variant", PR_COMPONENT},
    {"frequency", PR_COMPONENT},
    {"gender", PR_COMPONENT},
    {"height", PR_COMPONENT},
    {"hole_diameter", PR_COMPONENT},
    {"inductance", PR_COMPONENT},
    {"load_capacitance", PR_COMPONENT},
    {"material", PR_COMPONENT},
    {"max_current_rating", PR_COMPONENT},
    {"max_decoupling_trace_length", PR_COMPONENT},
    {"max_resistance", PR_COMPONENT},
    {"max_voltage_rating", PR_COMPONENT},
    {"mosfet_mode", PR_COMPONENT},
    {"pad_diameter", PR_COMPONENT},
    {"pad_shape", PR_COMPONENT},
    {"peak_to_peak_current", PR_COMPONENT},
    {"peak_to_peak_voltage", PR_COMPONENT},
    {"period", PR_COMPONENT},
    {"phase", PR_COMPONENT},
    {"pin_count", PR_COMPONENT},
    {"pin_variant", PR_COMPONENT},
    {"pulse_delay", PR_COMPONENT},
    {"pulse_width", PR_COMPONENT},
    {"resistance", PR_COMPONENT},
    {"rise_time", PR_COMPONENT},
    {"standard", PR_COMPONENT},
    {"transistor_type", PR_COMPONENT},
    {"voltage", PR_COMPONENT},
    {"voltage_rating_volts", PR_COMPONENT},
    {"wave_shape", PR_COMPONENT},
    {"wavelength", PR_COMPONENT},
    {"width", PR_COMPONENT},
    {"port_hints", PR_PORT},
    {"most_frequently_referenced_by_name", PR_PORT},
    {"is_input", PR_PORT},
    {"is_output", PR_PORT},
    {"is_bidirectional", PR_PORT},
    {"is_passive", PR_PORT},
    {"can_use_tri_state", PR_PORT},
    {"is_using_tri_state", PR_PORT},
    {"can_use_open_collector", PR_PORT},
    {"is_using_open_collector", PR_PORT},
    {"can_use_open_emitter", PR_PORT},
    {"is_using_open_emitter", PR_PORT},
    {"is_gpio", PR_PORT},
    {"highlight_color", PR_PORT},
    {"must_be_connected", PR_PORT},
    {"provides_power", PR_PORT},
    {"requires_power", PR_PORT},
    {"provides_ground", PR_PORT},
    {"requires_ground", PR_PORT},
    {"provides_voltage", PR_PORT},
    {"requires_voltage", PR_PORT},
    {"required_voltage_tolerance", PR_PORT},
    {"do_not_connect", PR_PORT},
    {"include_in_board_pinout", PR_PORT},
    {"can_use_internal_pullup", PR_PORT},
    {"is_using_internal_pullup", PR_PORT},
    {"needs_external_pullup", PR_PORT},
    {"can_use_internal_pulldown", PR_PORT},
    {"is_using_internal_pulldown", PR_PORT},
    {"needs_external_pulldown", PR_PORT},
    {"can_use_open_drain", PR_PORT},
    {"is_using_open_drain", PR_PORT},
    {"can_use_push_pull", PR_PORT},
    {"is_using_push_pull", PR_PORT},
    {"should_have_decoupling_capacitor", PR_PORT},
    {"recommended_decoupling_capacitor_capacitance", PR_PORT},
    {"is_configured_for_i2c_sda", PR_PORT},
    {"is_configured_for_i2c_scl", PR_PORT},
    {"is_configured_for_spi_mosi", PR_PORT},
    {"is_configured_for_spi_miso", PR_PORT},
    {"is_configured_for_spi_sck", PR_PORT},
    {"is_configured_for_spi_cs", PR_PORT},
    {"is_configured_for_uart_tx", PR_PORT},
    {"is_configured_for_uart_rx", PR_PORT},
    {"supports_i2c_sda", PR_PORT},
    {"supports_i2c_scl", PR_PORT},
    {"supports_spi_mosi", PR_PORT},
    {"supports_spi_miso", PR_PORT},
    {"supports_spi_sck", PR_PORT},
    {"supports_spi_cs", PR_PORT},
    {"supports_uart_tx", PR_PORT},
    {"supports_uart_rx", PR_PORT},
    {"is_power", PR_NET},
    {"is_ground", PR_NET},
    {"is_digital_signal", PR_NET},
    {"is_analog_signal", PR_NET},
    {"is_positive_voltage_source", PR_NET},
    {"trace_width", PR_NET},
    {"min_trace_clearance", PR_NET},
    {"max_length", PR_TRACE},
    {"max_via_count", PR_TRACE},
    {"min_trace_thickness", PR_TRACE}
};

static void copy_field(char *dst, size_t cap, const char *src)
{
    if (dst == NULL || cap == 0U) {
        return;
    }
    size_t i = 0U;
    while (i + 1U < cap && src[i] != '\0') {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

static bool parser_fail(Parser *p, const char *reason, const char *message,
                        const char *recovery)
{
    cp_error_set(p->error, CP_STATUS_INPUT, "invalid_input", reason, message,
                 recovery);
    return false;
}

static void record_error(Record *rec, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                         const char *message)
{
    if (rec->error_reason != NULL) {
        return;
    }
    rec->error_reason = reason;
    rec->error_message = message;
    rec->error_recovery = RECOVERY_FIX;
}

static void record_limit(Record *rec, const char *message)
{
    if (rec->error_reason != NULL) {
        return;
    }
    rec->error_reason = "limit_exceeded";
    rec->error_message = message;
    rec->error_recovery = RECOVERY_LIMIT;
}

static bool digit_char(char c)
{
    return (bool)(c >= '0' && c <= '9');
}

static bool json_space(char c)
{
    return (bool)(c == ' ' || c == '\t' || c == '\r' || c == '\n');
}

static bool text_prefix(const char *text, const char *prefix)
{
    size_t i = 0U;
    while (prefix[i] != '\0') {
        if (text[i] == '\0' || text[i] != prefix[i]) {
            return false;
        }
        i++;
    }
    return true;
}

static bool text_head_is(const char *text, size_t len, const char *literal)
{
    size_t i = 0U;
    while (literal[i] != '\0') {
        if (i >= len || text[i] != literal[i]) {
            return false;
        }
        i++;
    }
    return (bool)(len == i);
}

static bool text_has_char(const char *text, char value)
{
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        if (text[i] == value) {
            return true;
        }
    }
    return false;
}

static bool token_chars_ok(const char *text, size_t len, bool allow_slash)
{
    if (len == 0U) {
        return false;
    }
    for (size_t i = 0U; i < len; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (c < 33U || c > 126U || c == (unsigned char)'"') {
            return false;
        }
        if (!allow_slash && c == (unsigned char)'/') {
            return false;
        }
    }
    return true;
}

static TokenResult token_copy(char *dst, size_t cap, const char *src,
                              size_t len, bool allow_slash)
{
    if (len >= cap) {
        return TK_LIMIT;
    }
    if (!token_chars_ok(src, len, allow_slash)) {
        return TK_INVALID;
    }
    for (size_t i = 0U; i <= len; ++i) {
        dst[i] = src[i];
    }
    return TK_OK;
}

static bool string_has_error(const char *text, size_t len)
{
    static const char word[] = "error";
    unsigned match = 0U;
    for (size_t i = 0U; i < len; ++i) {
        char c = text[i];
        if (c == word[match]) {
            match++;
        } else {
            match = (unsigned)(c == word[0] ? 1U : 0U);
        }
        if (match == 5U) {
            return true;
        }
    }
    return false;
}

static void accumulate_digit(NumScan *num, unsigned digit)
{
    if (num->negative || num->overflow) {
        return;
    }
    if (num->value > (UINT_MAX - digit) / 10U) {
        num->overflow = true;
        return;
    }
    num->value = num->value * 10U + digit;
}

static void number_from_lexeme(const CpJsonToken *token, NumScan *num)
{
    num->negative = false;
    num->integer = true;
    num->overflow = false;
    num->value = 0U;
    const char *lex = token->lexeme;
    size_t len = token->lexeme_len;
    size_t i = 0U;
    if (i < len && lex[i] == '-') {
        num->negative = true;
        num->integer = false;
        i++;
    }
    while (i < len && digit_char(lex[i])) {
        accumulate_digit(num, (unsigned)(lex[i] - '0'));
        i++;
    }
    if (i < len) {
        num->integer = false;
    }
}

typedef struct {
    size_t units;
    bool ascii_escape;
} StringMetrics;

static unsigned legacy_hex(char c)
{
    if (c >= '0' && c <= '9') {
        return (unsigned)(c - '0');
    }
    if (c >= 'a' && c <= 'f') {
        return (unsigned)(c - 'a') + 10U;
    }
    if (c >= 'A' && c <= 'F') {
        return (unsigned)(c - 'A') + 10U;
    }
    return 0U;
}

static bool legacy_unicode_out(const char *text, size_t start)
{
    unsigned value = 0U;
    for (size_t k = 2U; k < 6U; ++k) {
        value = (value << 4U) | legacy_hex(text[start + k]);
    }
    return (bool)(value < 0x20U || value > 0x7EU);
}

static size_t legacy_escape_skip(const Parser *p, size_t start,
                                 StringMetrics *metrics, size_t end)
{
    if (end - start < 2U) {
        return 0U;
    }
    if (p->text[start + 1U] != 'u') {
        return 2U;
    }
    if (end - start < 6U) {
        return 0U;
    }
    if (legacy_unicode_out(p->text, start)) {
        metrics->ascii_escape = true;
    }
    return 6U;
}

static StringMetrics string_raw_metrics(const Parser *p,
                                        const CpJsonToken *token)
{
    StringMetrics metrics = {0U, false};
    if (token->length < 2U) {
        return metrics;
    }
    size_t end = token->offset + token->length - 1U;
    size_t i = token->offset + 1U;
    while (i < end) {
        if (p->text[i] != '\\') {
            i++;
            metrics.units++;
            continue;
        }
        size_t skip = legacy_escape_skip(p, i, &metrics, end);
        if (skip == 0U) {
            break;
        }
        i += skip;
        metrics.units++;
    }
    return metrics;
}

static unsigned record_key_bit(const char *key)
{
    for (size_t i = 0U; i < sizeof record_keys / sizeof record_keys[0]; ++i) {
        if (cp_text_is(key, record_keys[i].key)) {
            return record_keys[i].bit;
        }
    }
    return 0U;
}

static unsigned permitted_key_records(const char *key)
{
    const size_t count = sizeof permitted_keys / sizeof permitted_keys[0];
    for (size_t i = 0U; i < count; ++i) {
        if (cp_text_is(key, permitted_keys[i].key)) {
            return permitted_keys[i].records;
        }
    }
    return 0U;
}

static bool build_value_path(const Parser *p, char *out, size_t cap)
{
    CpText text;
    cp_text_init(&text, out, cap);
    for (unsigned i = 0U; i < p->depth; ++i) {
        const PFrame *frame = &p->frames[i];
        if (!frame->is_object) {
            continue;
        }
        if (!frame->key_ok) {
            return false;
        }
        if (text.len > 0U) {
            cp_text_char(&text, '\037');
        }
        cp_text_add(&text, frame->key);
    }
    return (bool)(!text.failed);
}

static void record_reset(Record *rec)
{
    rec->type[0] = '\0';
    rec->component_id[0] = '\0';
    rec->name[0] = '\0';
    rec->group_id[0] = '\0';
    rec->parent_id[0] = '\0';
    rec->has_group = false;
    rec->has_parent = false;
    rec->subcircuit_id[0] = '\0';
    rec->parent_subcircuit_id[0] = '\0';
    rec->port_id[0] = '\0';
    rec->pin_number = 0U;
    rec->net_id[0] = '\0';
    rec->trace_id[0] = '\0';
    rec->unit_count = 1U;
    rec->connected_port_count = 0U;
    rec->connected_port_id[0] = '\0';
    rec->connected_net_count = 0U;
    rec->connected_net_id[0] = '\0';
    rec->member_group_count = 0U;
    rec->map_unit_count = 0U;
    rec->map_pin_count = 0U;
    rec->pin_text_count = 0U;
    rec->type_has_error = false;
    rec->type_outcome = TO_NONE;
    rec->type_observations = 0U;
    rec->type_ambiguous = false;
    rec->permitted_records = PR_ALL;
    rec->error_reason = NULL;
    rec->error_message = NULL;
    rec->error_recovery = NULL;
}

static void note_type_outcome(Record *rec, TypeOutcome outcome)
{
    if (rec->type_observations == 0U) {
        rec->type_outcome = outcome;
    } else if (rec->type_outcome != outcome) {
        rec->type_ambiguous = true;
    }
    rec->type_observations++;
}

static void frame_reset(PFrame *frame, bool is_object, bool capture,
                        int map_unit)
{
    frame->is_object = is_object;
    frame->capture = capture;
    frame->key_ok = false;
    frame->has_item = false;
    frame->key[0] = '\0';
    frame->seen_mask = 0U;
    frame->map_unit = map_unit;
}

static unsigned allowed_mask(RecordKind kind)
{
    switch (kind) {
    case RK_GROUP:
        return RF_TYPE | RF_GROUP_ID | RF_NAME | RF_PARENT_GROUP_ID
               | RF_SUBCIRCUIT_ID | RF_PARENT_SUBCIRCUIT_ID;
    case RK_COMPONENT:
        return RF_TYPE | RF_COMPONENT_ID | RF_NAME | RF_GROUP_ID
               | RF_UNIT_COUNT | RF_SUBCIRCUIT_ID;
    case RK_PORT:
        return RF_TYPE | RF_PORT_ID | RF_COMPONENT_ID | RF_NAME
               | RF_PIN_NUMBER | RF_SUBCIRCUIT_ID;
    case RK_NET:
        return RF_TYPE | RF_NET_ID | RF_NAME | RF_MEMBER_GROUPS
               | RF_SUBCIRCUIT_ID;
    case RK_TRACE:
        return RF_TYPE | RF_TRACE_ID | RF_CONNECTED_PORTS
               | RF_CONNECTED_NETS | RF_NAME | RF_SUBCIRCUIT_ID;
    case RK_MAPPING:
        return RF_TYPE | RF_COMPONENT_ID | RF_UNITS;
    case RK_NUMBERS:
        return RF_TYPE | RF_COMPONENT_ID | RF_NUMBERS;
    default:
        return 0U;
    }
}

static unsigned permitted_record_bit(RecordKind kind)
{
    switch (kind) {
    case RK_GROUP:
        return PR_GROUP;
    case RK_COMPONENT:
        return PR_COMPONENT;
    case RK_PORT:
        return PR_PORT;
    case RK_NET:
        return PR_NET;
    case RK_TRACE:
        return PR_TRACE;
    case RK_MAPPING:
        return PR_MAPPING;
    case RK_NUMBERS:
        return PR_NUMBERS;
    default:
        return 0U;
    }
}

static TypeOutcome classify_decoded_type(const char *text, size_t total)
{
    if (total == 0U) {
        return TO_INVALID;
    }
    if (text_head_is(text, total, "source_group")) {
        return TO_GROUP;
    }
    if (text_head_is(text, total, "source_component")) {
        return TO_COMPONENT;
    }
    if (text_head_is(text, total, "source_port")) {
        return TO_PORT;
    }
    if (text_head_is(text, total, "source_net")) {
        return TO_NET;
    }
    if (text_head_is(text, total, "source_trace")) {
        return TO_TRACE;
    }
    if (text_head_is(text, total, "copperline_unit_mapping")) {
        return TO_MAPPING;
    }
    if (text_head_is(text, total, "copperline_pin_numbers")) {
        return TO_NUMBERS;
    }
    if (text_prefix(text, "pcb_") || text_prefix(text, "schematic_")
        || text_head_is(text, total, "source_board")) {
        return TO_IGNORED;
    }
    return TO_UNKNOWN;
}

static RecordKind record_kind(TypeOutcome outcome)
{
    switch (outcome) {
    case TO_IGNORED:
        return RK_IGNORED;
    case TO_GROUP:
        return RK_GROUP;
    case TO_COMPONENT:
        return RK_COMPONENT;
    case TO_PORT:
        return RK_PORT;
    case TO_NET:
        return RK_NET;
    case TO_TRACE:
        return RK_TRACE;
    case TO_MAPPING:
        return RK_MAPPING;
    case TO_NUMBERS:
        return RK_NUMBERS;
    default:
        return RK_UNKNOWN;
    }
}

static bool record_has_builder_error(const Parser *p)
{
    return (bool)((p->rec_mask & RF_ERROR_TYPE) != 0U
                  || p->rec.type_has_error);
}

static bool workspace_has_group(const CpCircuitWorkspace *ws,
                                const char *id)
{
    for (size_t i = 0U; i < ws->group_count; ++i) {
        if (cp_text_is(ws->groups[i].source_group_id, id)) {
            return true;
        }
    }
    return false;
}

static bool workspace_has_component(const CpCircuitWorkspace *ws,
                                    const char *id)
{
    for (size_t i = 0U; i < ws->component_count; ++i) {
        if (cp_text_is(ws->components[i].source_component_id, id)) {
            return true;
        }
    }
    return false;
}

static bool workspace_has_port(const CpCircuitWorkspace *ws, const char *id)
{
    for (size_t i = 0U; i < ws->port_count; ++i) {
        if (cp_text_is(ws->ports[i].source_port_id, id)) {
            return true;
        }
    }
    return false;
}

static bool workspace_has_net_id(const CpCircuitWorkspace *ws,
                                 const char *id)
{
    for (size_t i = 0U; i < ws->net_count; ++i) {
        if (cp_text_is(ws->nets[i].source_net_id, id)) {
            return true;
        }
    }
    return false;
}

static bool workspace_has_net_name(const CpCircuitWorkspace *ws,
                                   const char *name)
{
    for (size_t i = 0U; i < ws->net_count; ++i) {
        if (cp_text_is(ws->nets[i].name, name)) {
            return true;
        }
    }
    return false;
}

static bool workspace_has_trace(const CpCircuitWorkspace *ws, const char *id)
{
    for (size_t i = 0U; i < ws->trace_count; ++i) {
        if (cp_text_is(ws->traces[i].trace_id, id)) {
            return true;
        }
    }
    return false;
}

static void note_direct_key(Parser *p, PFrame *frame)
{
    unsigned bit = frame->key_ok ? record_key_bit(frame->key) : 0U;
    if (bit == 0U) {
        /* The record type can follow, so keep every type that permits it. */
        p->rec.permitted_records &=
            frame->key_ok ? permitted_key_records(frame->key) : 0U;
        return;
    }
    if ((frame->seen_mask & bit) != 0U) {
        record_error(&p->rec, "malformed_field",
                     "A record contains a duplicate known field.");
        return;
    }
    frame->seen_mask |= bit;
    p->rec_mask |= bit;
}

typedef struct {
    const char *first;
    const char *second;
    const char *repeated;
} EntryKeys;

static void note_entry_key(Parser *p, PFrame *frame, const EntryKeys *keys)
{
    unsigned bit = 0U;
    if (frame->key_ok && cp_text_is(frame->key, keys->first)) {
        bit = 1U;
    } else if (frame->key_ok && cp_text_is(frame->key, keys->second)) {
        bit = 2U;
    }
    if (bit == 0U) {
        p->rec.permitted_records = 0U;
        return;
    }
    if ((frame->seen_mask & bit) != 0U) {
        record_error(&p->rec, "malformed_field", keys->repeated);
        return;
    }
    frame->seen_mask |= bit;
}

static void note_record_key(Parser *p)
{
    static const EntryKeys unit_keys = {"unit", "pins",
        "A unit mapping entry contains a duplicate field."};
    static const EntryKeys number_keys = {"pin_number", "number",
        "A numbers entry contains a duplicate field."};
    PFrame *frame = &p->frames[p->depth - 1U];
    if (p->depth == 2U) {
        note_direct_key(p, frame);
    } else if (p->depth == 4U && !p->frames[2].is_object
               && cp_text_is(p->frames[1].key, "units")) {
        note_entry_key(p, frame, &unit_keys);
    } else if (p->depth == 4U && !p->frames[2].is_object
               && cp_text_is(p->frames[1].key, "numbers")) {
        note_entry_key(p, frame, &number_keys);
    }
}

/* Reject each internal connection value except an empty array. */
static void note_internal_connection(Parser *p, bool array_begin)
{
    if (p->depth < 2U || !cp_text_is(p->frames[1].key, INTERNAL_CONNECTIONS)
        || (p->depth == 2U && array_begin)) {
        return;
    }
    p->rec.permitted_records = 0U;
}

static bool required_fields(Parser *p, unsigned required)
{
    if ((p->rec_mask & required) != required) {
        return parser_fail(p, "malformed_field",
            "A record is missing one or more required fields.", RECOVERY_FIX);
    }
    return true;
}

static bool commit_group(Parser *p)
{
    Record *rec = &p->rec;
    if (!required_fields(p, RF_GROUP_ID | RF_NAME)) {
        return false;
    }
    if (rec->group_id[0] == '\0') {
        return parser_fail(p, "malformed_field",
            "A source_group requires a nonempty source_group_id.",
            RECOVERY_FIX);
    }
    if (cp_text_is(rec->name, ".") || cp_text_is(rec->name, "..")
        || text_has_char(rec->name, '/')) {
        return parser_fail(p, "malformed_field",
            "A source_group name cannot be '.' or '..' or contain '/'.",
            RECOVERY_FIX);
    }
    if (rec->parent_subcircuit_id[0] != '\0' && !rec->has_parent) {
        return parser_fail(p, "unsupported_construct",
            "A source_group states a parent_subcircuit_id without a parent_source_group_id.",
            RECOVERY_FIX);
    }
    if (workspace_has_group(p->workspace, rec->group_id)) {
        return parser_fail(p, "duplicate_identity",
            "A source_group_id appears more than once.", RECOVERY_FIX);
    }
    if (p->workspace->group_count >= (size_t)CP_CIRCUIT_MAX_GROUPS) {
        return parser_fail(p, "limit_exceeded", "Too many source_group records.",
                           RECOVERY_LIMIT);
    }
    CpCircuitGroupRecord *group =
        &p->workspace->groups[p->workspace->group_count];
    copy_field(group->source_group_id, sizeof group->source_group_id,
            rec->group_id);
    copy_field(group->name, sizeof group->name, rec->name);
    group->has_parent = rec->has_parent;
    if (rec->has_parent) {
        copy_field(group->parent_id, sizeof group->parent_id, rec->parent_id);
    } else {
        group->parent_id[0] = '\0';
    }
    copy_field(group->subcircuit_id, sizeof group->subcircuit_id,
               rec->subcircuit_id);
    copy_field(group->parent_subcircuit_id,
               sizeof group->parent_subcircuit_id, rec->parent_subcircuit_id);
    group->subcircuit_group = -1;
    group->path[0] = '\0';
    p->workspace->group_count++;
    return true;
}

static bool commit_component(Parser *p)
{
    Record *rec = &p->rec;
    if (!required_fields(p, RF_COMPONENT_ID | RF_NAME)) {
        return false;
    }
    if (rec->subcircuit_id[0] != '\0' && !rec->has_group) {
        return parser_fail(p, "unsupported_construct",
            "A source_component states a subcircuit_id without a source_group_id.",
            RECOVERY_FIX);
    }
    if (workspace_has_component(p->workspace, rec->component_id)) {
        return parser_fail(p, "duplicate_identity",
            "A source_component_id appears more than once.", RECOVERY_FIX);
    }
    if (p->workspace->component_count >= (size_t)CP_CIRCUIT_MAX_COMPONENTS) {
        return parser_fail(p, "limit_exceeded",
                           "Too many source_component records.", RECOVERY_LIMIT);
    }
    CpCircuitComponentRecord *item =
        &p->workspace->components[p->workspace->component_count];
    copy_field(item->source_component_id, sizeof item->source_component_id,
            rec->component_id);
    copy_field(item->name, sizeof item->name, rec->name);
    item->has_group = rec->has_group;
    if (rec->has_group) {
        copy_field(item->group_id, sizeof item->group_id, rec->group_id);
    } else {
        item->group_id[0] = '\0';
    }
    copy_field(item->subcircuit_id, sizeof item->subcircuit_id,
               rec->subcircuit_id);
    item->unit_count = rec->unit_count;
    item->statement_start = 0U;
    item->statement_count = 0U;
    p->workspace->component_count++;
    return true;
}

static bool commit_port(Parser *p)
{
    Record *rec = &p->rec;
    if (!required_fields(p, RF_PORT_ID | RF_COMPONENT_ID | RF_PIN_NUMBER)) {
        return false;
    }
    if (workspace_has_port(p->workspace, rec->port_id)) {
        return parser_fail(p, "duplicate_identity",
            "A source_port_id appears more than once.", RECOVERY_FIX);
    }
    if (p->workspace->port_count >= (size_t)CP_CIRCUIT_MAX_PINS) {
        return parser_fail(p, "limit_exceeded",
                           "Too many source_port records.", RECOVERY_LIMIT);
    }
    CpCircuitPortRecord *port =
        &p->workspace->ports[p->workspace->port_count];
    copy_field(port->source_port_id, sizeof port->source_port_id, rec->port_id);
    copy_field(port->component_id, sizeof port->component_id, rec->component_id);
    copy_field(port->subcircuit_id, sizeof port->subcircuit_id,
               rec->subcircuit_id);
    port->pin_number = rec->pin_number;
    p->workspace->port_count++;
    return true;
}

static bool commit_net(Parser *p)
{
    Record *rec = &p->rec;
    if (!required_fields(p, RF_NET_ID | RF_NAME)) {
        return false;
    }
    if (rec->member_group_count != 0U) {
        return parser_fail(p, "unsupported_construct",
            "Group-scoped source_net membership is not supported.",
            RECOVERY_FIX);
    }
    if (workspace_has_net_id(p->workspace, rec->net_id)
        || workspace_has_net_name(p->workspace, rec->name)) {
        return parser_fail(p, "duplicate_identity",
            "A source_net_id or net name appears more than once.", RECOVERY_FIX);
    }
    if (p->workspace->net_count >= (size_t)CP_CIRCUIT_MAX_NETS) {
        return parser_fail(p, "limit_exceeded",
                           "Too many source_net records.", RECOVERY_LIMIT);
    }
    CpCircuitNetRecord *net = &p->workspace->nets[p->workspace->net_count];
    copy_field(net->source_net_id, sizeof net->source_net_id, rec->net_id);
    copy_field(net->name, sizeof net->name, rec->name);
    p->workspace->net_count++;
    return true;
}

static bool commit_trace(Parser *p)
{
    Record *rec = &p->rec;
    if (!required_fields(p, RF_TRACE_ID | RF_CONNECTED_PORTS
                         | RF_CONNECTED_NETS)) {
        return false;
    }
    if (rec->connected_port_count != 1U
        || rec->connected_net_count != 1U) {
        return parser_fail(p, "unsupported_construct",
            "A source_trace must connect exactly one port to exactly one net.",
            RECOVERY_FIX);
    }
    if (workspace_has_trace(p->workspace, rec->trace_id)) {
        return parser_fail(p, "duplicate_identity",
            "A source_trace_id appears more than once.", RECOVERY_FIX);
    }
    if (p->workspace->trace_count >= (size_t)CP_CIRCUIT_MAX_TRACES) {
        return parser_fail(p, "limit_exceeded",
                           "Too many source_trace records.", RECOVERY_LIMIT);
    }
    CpCircuitTraceRecord *trace =
        &p->workspace->traces[p->workspace->trace_count];
    copy_field(trace->trace_id, sizeof trace->trace_id, rec->trace_id);
    copy_field(trace->port_id, sizeof trace->port_id, rec->connected_port_id);
    copy_field(trace->net_id, sizeof trace->net_id, rec->connected_net_id);
    p->workspace->trace_count++;
    return true;
}

static bool mapping_unit_valid_entry(const Record *rec, unsigned u)
{
    return (bool)((rec->map_unit_flags[u] & 3U) == 3U
                  && rec->map_unit_pin_count[u] > 0U);
}

static bool mapping_unit_repeats(const Record *rec, unsigned u)
{
    for (unsigned v = u + 1U; v < rec->map_unit_count; ++v) {
        if (rec->map_unit_number[u] == rec->map_unit_number[v]) {
            return true;
        }
    }
    return false;
}

static bool validate_mapping_units(Parser *p)
{
    Record *rec = &p->rec;
    if (rec->map_unit_count == 0U) {
        return parser_fail(p, "missing_unit_mapping",
            "A unit mapping does not contain any units.", RECOVERY_FIX);
    }
    for (unsigned u = 0U; u < rec->map_unit_count; ++u) {
        if (!mapping_unit_valid_entry(rec, u)) {
            return parser_fail(p, "malformed_field",
                "A unit mapping entry requires a unit and a nonempty pins list.",
                RECOVERY_FIX);
        }
        if (mapping_unit_repeats(rec, u)) {
            return parser_fail(p, "ambiguous_unit_mapping",
                "A unit mapping record repeats a unit number.", RECOVERY_FIX);
        }
    }
    return true;
}

static bool owner_exists(char (*owners)[CP_CIRCUIT_ID_CAP], size_t count,
                         const char *component_id)
{
    for (size_t i = 0U; i < count; ++i) {
        if (cp_text_is(owners[i], component_id)) {
            return true;
        }
    }
    return false;
}

static bool append_unit_pins(Parser *p, const Record *rec, unsigned u)
{
    unsigned start = rec->map_unit_pin_start[u];
    for (unsigned j = 0U; j < rec->map_unit_pin_count[u]; ++j) {
        if (p->workspace->unit_pin_count
            >= (size_t)CP_CIRCUIT_MAX_UNIT_PINS) {
            return parser_fail(p, "limit_exceeded",
                "Too many mapped unit pins.", RECOVERY_LIMIT);
        }
        CpCircuitUnitPinRecord *entry =
            &p->workspace->unit_pins[p->workspace->unit_pin_count];
        copy_field(entry->component_id, sizeof entry->component_id,
                   rec->component_id);
        entry->unit = rec->map_unit_number[u];
        entry->pin_number = rec->map_pins[start + j];
        p->workspace->unit_pin_count++;
    }
    return true;
}

static bool commit_mapping(Parser *p)
{
    Record *rec = &p->rec;
    if (!required_fields(p, RF_COMPONENT_ID | RF_UNITS)) {
        return false;
    }
    if (!validate_mapping_units(p)) {
        return false;
    }
    if (owner_exists(p->workspace->mapping_ids, p->workspace->mapping_count,
                     rec->component_id)) {
        return parser_fail(p, "duplicate_identity",
            "More than one unit mapping references the same component.",
            RECOVERY_FIX);
    }
    if (p->workspace->mapping_count >= (size_t)CP_CIRCUIT_MAX_COMPONENTS) {
        return parser_fail(p, "limit_exceeded",
                           "Too many copperline_unit_mapping records.",
                           RECOVERY_LIMIT);
    }
    copy_field(p->workspace->mapping_ids[p->workspace->mapping_count],
               CP_CIRCUIT_ID_CAP, rec->component_id);
    p->workspace->mapping_count++;
    for (unsigned u = 0U; u < rec->map_unit_count; ++u) {
        if (!append_unit_pins(p, rec, u)) {
            return false;
        }
    }
    return true;
}

/* The graph builder compares the entries with the pins of the component. */
static bool commit_numbers(Parser *p)
{
    CpCircuitWorkspace *ws = p->workspace;
    const Record *rec = &p->rec;
    if (!required_fields(p, RF_COMPONENT_ID | RF_NUMBERS)) {
        return false;
    }
    if (owner_exists(ws->numbered_ids, ws->numbered_count,
                     rec->component_id)) {
        return parser_fail(p, "duplicate_identity",
            "More than one copperline_pin_numbers record references the same component.",
            RECOVERY_FIX);
    }
    if (ws->numbered_count >= (size_t)CP_CIRCUIT_MAX_COMPONENTS) {
        return parser_fail(p, "limit_exceeded",
                           "Too many copperline_pin_numbers records.",
                           RECOVERY_LIMIT);
    }
    for (unsigned i = 0U; i < rec->pin_text_count; ++i) {
        CpCircuitPinTextRecord *entry = &ws->pin_texts[ws->pin_text_count];
        if (entry->pin_number == 0U || entry->number[0] == '\0') {
            return parser_fail(p, "malformed_field",
                "A numbers entry requires a pin_number and a number.",
                RECOVERY_FIX);
        }
        copy_field(entry->component_id, sizeof entry->component_id,
                   rec->component_id);
        ws->pin_text_count++;
    }
    copy_field(ws->numbered_ids[ws->numbered_count], CP_CIRCUIT_ID_CAP,
               rec->component_id);
    ws->numbered_count++;
    return true;
}

static bool commit_kind(Parser *p, RecordKind kind)
{
    switch (kind) {
    case RK_GROUP:
        return commit_group(p);
    case RK_COMPONENT:
        return commit_component(p);
    case RK_PORT:
        return commit_port(p);
    case RK_NET:
        return commit_net(p);
    case RK_TRACE:
        return commit_trace(p);
    case RK_MAPPING:
        return commit_mapping(p);
    case RK_NUMBERS:
        return commit_numbers(p);
    default:
        return parser_fail(p, "unsupported_construct",
                           "Unsupported record kind.", RECOVERY_FIX);
    }
}

static bool commit_record(Parser *p)
{
    Record *rec = &p->rec;
    if (record_has_builder_error(p)) {
        return parser_fail(p, "builder_error",
            "Circuit JSON contains a builder error record.", RECOVERY_FIX);
    }
    if (rec->type_ambiguous) {
        return parser_fail(p, "malformed_field",
            "A record contains conflicting duplicate type fields.",
            RECOVERY_FIX);
    }
    if (rec->type_outcome == TO_NONE || rec->type_outcome == TO_INVALID) {
        if (rec->error_reason != NULL) {
            return parser_fail(p, rec->error_reason, rec->error_message,
                               rec->error_recovery);
        }
        return parser_fail(p, "malformed_record",
            "A record object must contain a type field.", RECOVERY_FIX);
    }
    RecordKind kind = record_kind(rec->type_outcome);
    if (kind == RK_IGNORED) {
        return true;
    }
    if (kind == RK_UNKNOWN) {
        return parser_fail(p, "unsupported_construct",
            "The record type is not supported by the Circuit JSON subset.",
            RECOVERY_FIX);
    }
    if ((rec->permitted_records & permitted_record_bit(kind)) == 0U) {
        return parser_fail(p, "unsupported_construct",
            "A record contains a field or value that the subset does not support.",
            RECOVERY_FIX);
    }
    if ((p->rec_mask & ~allowed_mask(kind)) != 0U) {
        return parser_fail(p, "malformed_field",
            "A record contains a field that is not valid for its type.",
            RECOVERY_FIX);
    }
    if (rec->error_reason != NULL) {
        return parser_fail(p, rec->error_reason, rec->error_message,
                           rec->error_recovery);
    }
    return commit_kind(p, kind);
}

static void plan_container_plan(ContainerPlan *plan, bool is_obj)
{
    plan->capture = false;
    plan->map_unit = -1;
    (void)is_obj;
}

static bool plan_record_field_container(Parser *p, bool is_obj,
                                        ContainerPlan *plan)
{
    const PFrame *frame = &p->frames[1];
    bool units_field = false;
    bool array_field = false;
    bool known_scalar = false;
    if (frame->key_ok) {
        units_field = (bool)cp_text_is(frame->key, "units");
        array_field = (bool)(cp_text_is(frame->key, "connected_source_port_ids")
            || cp_text_is(frame->key, "connected_source_net_ids")
            || cp_text_is(frame->key, "member_source_group_ids")
            || cp_text_is(frame->key, "numbers")
            || units_field);
        known_scalar = (bool)(cp_text_is(frame->key, "type")
            || cp_text_is(frame->key, "source_component_id")
            || cp_text_is(frame->key, "name")
            || cp_text_is(frame->key, "source_group_id")
            || cp_text_is(frame->key, "parent_source_group_id")
            || cp_text_is(frame->key, "unit_count")
            || cp_text_is(frame->key, "source_port_id")
            || cp_text_is(frame->key, "pin_number")
            || cp_text_is(frame->key, "source_net_id")
            || cp_text_is(frame->key, "source_trace_id")
            || cp_text_is(frame->key, "subcircuit_id")
            || cp_text_is(frame->key, "parent_subcircuit_id"));
    }
    if (units_field || array_field) {
        if (is_obj) {
            record_error(&p->rec, "malformed_field",
                         "A Circuit JSON array field must be an array.");
            return true;
        }
        plan->capture = true;
        return true;
    }
    if (known_scalar) {
        if (cp_text_is(frame->key, "type")) {
            note_type_outcome(&p->rec, TO_INVALID);
        }
        record_error(&p->rec, "malformed_field",
                     "A Circuit JSON scalar field has a container value.");
    }
    return true;
}

/* Stage one entry. The record type and the component can follow, so the entry
 * counts only when the record is complete. */
static void plan_number_entry(Parser *p, bool is_obj, ContainerPlan *plan)
{
    if (!is_obj) {
        record_error(&p->rec, "malformed_field",
                     "Each numbers entry must be a JSON object.");
        return;
    }
    size_t slot = p->workspace->pin_text_count + p->rec.pin_text_count;
    if (slot >= (size_t)CP_CIRCUIT_MAX_PINS) {
        record_limit(&p->rec, "Too many stated pin numbers.");
        return;
    }
    p->workspace->pin_texts[slot].pin_number = 0U;
    p->workspace->pin_texts[slot].number[0] = '\0';
    p->rec.pin_text_count++;
    plan->capture = true;
    plan->map_unit = (int)slot;
}

static bool plan_array_element(Parser *p, bool is_obj, ContainerPlan *plan)
{
    const PFrame *record = &p->frames[1];
    if (!record->key_ok) {
        return true;
    }
    if (cp_text_is(record->key, "numbers")) {
        plan_number_entry(p, is_obj, plan);
        return true;
    }
    if (cp_text_is(record->key, "units")) {
        if (!is_obj) {
            record_error(&p->rec, "malformed_field",
                         "Each units entry must be a JSON object.");
            return true;
        }
        if (p->rec.map_unit_count >= (unsigned)CP_CIRCUIT_MAX_UNITS) {
            record_limit(&p->rec,
                "A component declares more than 32 graphical units.");
            return true;
        }
        unsigned slot = p->rec.map_unit_count;
        p->rec.map_unit_number[slot] = 0U;
        p->rec.map_unit_flags[slot] = 0U;
        p->rec.map_unit_pin_start[slot] = p->rec.map_pin_count;
        p->rec.map_unit_pin_count[slot] = 0U;
        p->rec.map_unit_count++;
        plan->capture = true;
        plan->map_unit = (int)slot;
        return true;
    }
    if (cp_text_is(record->key, "connected_source_port_ids")
        || cp_text_is(record->key, "connected_source_net_ids")
        || cp_text_is(record->key, "member_source_group_ids")) {
        record_error(&p->rec, "malformed_field",
                     "A trace or group array element must be a string.");
    }
    return true;
}

static bool plan_unit_object_field(Parser *p, bool is_obj,
                                   ContainerPlan *plan)
{
    PFrame *frame = &p->frames[3];
    if (cp_text_is(p->frames[1].key, "numbers")) {
        record_error(&p->rec, "malformed_field",
                     "A field of a numbers entry has a container value.");
        return true;
    }
    if (frame->key_ok && cp_text_is(frame->key, "pins")) {
        if (is_obj) {
            record_error(&p->rec, "malformed_field",
                         "The pins field must be an array.");
            return true;
        }
        plan->capture = true;
        plan->map_unit = frame->map_unit;
        return true;
    }
    if (frame->key_ok && cp_text_is(frame->key, "unit")) {
        record_error(&p->rec, "malformed_field",
                     "The unit field must be a number.");
    }
    return true;
}

static bool plan_container(Parser *p, bool is_obj, ContainerPlan *plan)
{
    plan_container_plan(plan, is_obj);
    const PFrame *parent = &p->frames[p->depth - 1U];
    if (!parent->capture) {
        return true;
    }
    if (p->depth == 2U && parent->is_object) {
        return plan_record_field_container(p, is_obj, plan);
    }
    if (p->depth == 3U && !parent->is_object) {
        return plan_array_element(p, is_obj, plan);
    }
    if (p->depth == 4U && parent->is_object && parent->map_unit >= 0) {
        return plan_unit_object_field(p, is_obj, plan);
    }
    if (!parent->is_object) {
        record_error(&p->rec, "malformed_field",
                     "A scalar array element has a container value.");
    }
    return true;
}

static void classify_direct_scalar(Parser *p, const char *path,
                                   ScalarPlan *plan)
{
    if (cp_text_is(path, "type")) {
        plan->field = SC_TYPE;
    } else if (cp_text_is(path, "source_component_id")) {
        plan->field = SC_COMPONENT_ID;
    } else if (cp_text_is(path, "name")) {
        plan->field = SC_NAME;
    } else if (cp_text_is(path, "source_group_id")) {
        plan->field = SC_GROUP_ID;
    } else if (cp_text_is(path, "parent_source_group_id")) {
        plan->field = SC_PARENT_GROUP_ID;
    } else if (cp_text_is(path, "unit_count")) {
        plan->field = SC_UNIT_COUNT;
    } else if (cp_text_is(path, "source_port_id")) {
        plan->field = SC_PORT_ID;
    } else if (cp_text_is(path, "pin_number")) {
        plan->field = SC_PIN_NUMBER;
    } else if (cp_text_is(path, "source_net_id")) {
        plan->field = SC_NET_ID;
    } else if (cp_text_is(path, "source_trace_id")) {
        plan->field = SC_TRACE_ID;
    } else if (cp_text_is(path, "subcircuit_id")) {
        plan->field = SC_SUBCIRCUIT_ID;
    } else if (cp_text_is(path, "parent_subcircuit_id")) {
        plan->field = SC_PARENT_SUBCIRCUIT_ID;
    } else if (cp_text_is(path, "error_type")) {
        plan->field = SC_ERROR_TYPE;
    } else if (cp_text_is(path, "connected_source_port_ids")
               || cp_text_is(path, "connected_source_net_ids")
               || cp_text_is(path, "member_source_group_ids")
               || cp_text_is(path, "numbers")
               || cp_text_is(path, "units")) {
        record_error(&p->rec, "malformed_field",
                     "A Circuit JSON array field must be an array.");
    }
}

static void classify_scalar(Parser *p, ScalarPlan *plan)
{
    plan->field = SC_IGNORE;
    plan->unit_index = 0U;
    if (p->depth < 2U || !p->frames[p->depth - 1U].capture) {
        return;
    }
    char path[PATH_CAP];
    if (!build_value_path(p, path, sizeof path)) {
        return;
    }
    const PFrame *parent = &p->frames[p->depth - 1U];
    if (p->depth == 2U && parent->is_object) {
        classify_direct_scalar(p, path, plan);
        return;
    }
    if (p->depth == 3U && !parent->is_object) {
        if (cp_text_is(path, "connected_source_port_ids")) {
            plan->field = SC_CONN_PORT;
        } else if (cp_text_is(path, "connected_source_net_ids")) {
            plan->field = SC_CONN_NET;
        } else if (cp_text_is(path, "member_source_group_ids")) {
            plan->field = SC_MEMBER_GROUP;
        } else if (cp_text_is(path, "numbers")) {
            record_error(&p->rec, "malformed_field",
                         "Each numbers entry must be a JSON object.");
        } else if (cp_text_is(path, "units")) {
            record_error(&p->rec, "malformed_field",
                         "Each units entry must be a JSON object.");
        }
        return;
    }
    if (p->depth == 4U && parent->is_object && parent->map_unit >= 0) {
        if (cp_text_is(path, "units\037unit")) {
            plan->field = SC_UNIT_NUMBER;
            plan->unit_index = (unsigned)parent->map_unit;
        } else if (cp_text_is(path, "numbers\037pin_number")) {
            plan->field = SC_TEXT_PIN;
            plan->unit_index = (unsigned)parent->map_unit;
        } else if (cp_text_is(path, "numbers\037number")) {
            plan->field = SC_TEXT_NUMBER;
            plan->unit_index = (unsigned)parent->map_unit;
        } else if (cp_text_is(path, "units\037pins")) {
            record_error(&p->rec, "malformed_field",
                         "The pins field must be an array.");
        }
        return;
    }
    if (p->depth == 5U && !parent->is_object && parent->map_unit >= 0) {
        if (cp_text_is(path, "units\037pins")) {
            plan->field = SC_UNIT_PIN;
            plan->unit_index = (unsigned)parent->map_unit;
        }
    }
}

static void set_token_field(Parser *p, char *dst, size_t cap,
                            const char *token, size_t len, bool allow_slash)
{
    TokenResult result = token_copy(dst, cap, token, len, allow_slash);
    if (result == TK_LIMIT) {
        record_limit(&p->rec, "A string field exceeds the documented capacity.");
    } else if (result == TK_INVALID) {
        record_error(&p->rec, "malformed_field",
                     "A string field must be a printable ASCII token.");
    }
}

static bool string_field_is_number(ScalarField field)
{
    return (bool)(field == SC_UNIT_COUNT || field == SC_PIN_NUMBER
                  || field == SC_UNIT_NUMBER || field == SC_UNIT_PIN
                  || field == SC_TEXT_PIN);
}

static void store_list_token(Parser *p, char *first, unsigned *count,
                             const char *token, size_t len, size_t cap);
static void store_member_token(Parser *p, const char *token, size_t len);

static void store_pin_text(Parser *p, unsigned slot, const char *token,
                           size_t len)
{
    char *out = p->workspace->pin_texts[slot].number;
    if (len >= (size_t)CP_CIRCUIT_PIN_TEXT_CAP) {
        record_limit(&p->rec, "A physical pin number has more than 15 bytes.");
        return;
    }
    if (!token_chars_ok(token, len, true) || !cp_text_is_pin_number(token)) {
        record_error(&p->rec, "malformed_field",
            "A physical pin number needs printable ASCII without a space, a quotation mark, a comma or a square bracket.");
        return;
    }
    for (size_t i = 0U; i <= len; ++i) {
        out[i] = token[i];
    }
}

static void store_string_scalar(Parser *p, ScalarPlan plan,
                                const char *token, size_t len)
{
    Record *rec = &p->rec;
    switch (plan.field) {
    case SC_TYPE:
        set_token_field(p, rec->type, sizeof rec->type, token, len, false);
        break;
    case SC_COMPONENT_ID:
        set_token_field(p, rec->component_id, sizeof rec->component_id,
                        token, len, false);
        break;
    case SC_NAME:
        set_token_field(p, rec->name, sizeof rec->name, token, len, true);
        break;
    case SC_GROUP_ID:
        set_token_field(p, rec->group_id, sizeof rec->group_id, token, len,
                        false);
        rec->has_group = true;
        break;
    case SC_PARENT_GROUP_ID:
        set_token_field(p, rec->parent_id, sizeof rec->parent_id, token, len,
                        false);
        rec->has_parent = true;
        break;
    case SC_SUBCIRCUIT_ID:
        set_token_field(p, rec->subcircuit_id, sizeof rec->subcircuit_id,
                        token, len, false);
        break;
    case SC_PARENT_SUBCIRCUIT_ID:
        set_token_field(p, rec->parent_subcircuit_id,
                        sizeof rec->parent_subcircuit_id, token, len, false);
        break;
    case SC_PORT_ID:
        set_token_field(p, rec->port_id, sizeof rec->port_id, token, len,
                        false);
        break;
    case SC_NET_ID:
        set_token_field(p, rec->net_id, sizeof rec->net_id, token, len,
                        false);
        break;
    case SC_TRACE_ID:
        set_token_field(p, rec->trace_id, sizeof rec->trace_id, token, len,
                        false);
        break;
    case SC_CONN_PORT:
        store_list_token(p, rec->connected_port_id, &rec->connected_port_count,
                         token, len, sizeof rec->connected_port_id);
        break;
    case SC_CONN_NET:
        store_list_token(p, rec->connected_net_id, &rec->connected_net_count,
                         token, len, sizeof rec->connected_net_id);
        break;
    case SC_MEMBER_GROUP:
        store_member_token(p, token, len);
        break;
    default:
        record_error(&p->rec, "malformed_field",
                     "A numeric Circuit JSON field has a string value.");
        break;
    }
}

static void store_list_token(Parser *p, char *first, unsigned *count,
                             const char *token, size_t len, size_t cap)
{
    unsigned current = *count;
    if (current == 0U) {
        set_token_field(p, first, cap, token, len, false);
    } else if (len >= cap) {
        record_limit(&p->rec,
            "A trace connection ID exceeds the documented capacity.");
    } else if (!token_chars_ok(token, len, false)) {
        record_error(&p->rec, "malformed_field",
                     "A trace connection ID must be a printable ASCII token.");
    }
    if (current < 2U) {
        *count = current + 1U;
    }
}

static void store_member_token(Parser *p, const char *token, size_t len)
{
    if (len >= (size_t)CP_CIRCUIT_ID_CAP) {
        record_limit(&p->rec,
            "A member_source_group_ids value exceeds the documented capacity.");
        return;
    }
    if (!token_chars_ok(token, len, false)) {
        record_error(&p->rec, "malformed_field",
                     "A member_source_group_ids value must be a token.");
        return;
    }
    if (p->rec.member_group_count == 0U) {
        p->rec.member_group_count = 1U;
    }
}

static void store_number_scalar(Parser *p, ScalarPlan plan, unsigned value)
{
    Record *rec = &p->rec;
    if (plan.field == SC_UNIT_COUNT) {
        rec->unit_count = value;
        return;
    }
    if (plan.field == SC_PIN_NUMBER) {
        rec->pin_number = value;
        return;
    }
    if (plan.field == SC_TEXT_PIN) {
        p->workspace->pin_texts[plan.unit_index].pin_number = value;
        return;
    }
    if (plan.unit_index >= rec->map_unit_count
        || plan.unit_index >= (unsigned)CP_CIRCUIT_MAX_UNITS) {
        record_error(&p->rec, "malformed_field", "Invalid unit mapping slot.");
        return;
    }
    if (plan.field == SC_UNIT_NUMBER) {
        rec->map_unit_number[plan.unit_index] = value;
        rec->map_unit_flags[plan.unit_index] |= 1U;
        return;
    }
    if (plan.field == SC_UNIT_PIN) {
        if (rec->map_pin_count >= (unsigned)CP_CIRCUIT_MAX_PINS) {
            record_limit(&p->rec, "Too many mapped unit pins.");
            return;
        }
        rec->map_pins[rec->map_pin_count] = value;
        rec->map_pin_count++;
        rec->map_unit_pin_count[plan.unit_index]++;
        rec->map_unit_flags[plan.unit_index] |= 2U;
    }
}

static bool parser_scan_error(Parser *p, CpJsonScanStatus status)
{
    if (status == CP_JSON_SCAN_LIMIT_DEPTH) {
        return parser_fail(p, "limit_exceeded",
                           "JSON nesting exceeds 32 levels.", RECOVERY_LIMIT);
    }
    if (status == CP_JSON_SCAN_LIMIT_TOKENS) {
        return parser_fail(p, "limit_exceeded",
                           "The document exceeds the JSON token budget.",
                           RECOVERY_LIMIT);
    }
    if (status == CP_JSON_SCAN_LIMIT_BYTES) {
        return parser_fail(p, "limit_exceeded",
            "The Circuit JSON input exceeds the documented 1 MiB budget.",
            RECOVERY_LIMIT);
    }
    return parser_fail(p, "invalid_json", "Malformed JSON.", RECOVERY_FIX);
}

static bool rescan_type_token(Parser *p, const CpJsonToken *token,
                              CpJsonToken *full)
{
    CpJsonScanLimits limits;
    limits.max_depth = 0U;
    limits.max_tokens = 1U;
    limits.max_bytes = token->length;
    CpJsonScanner scan;
    CpJsonScanStatus status = cp_json_scan_init(&scan,
        p->text + token->offset, token->length, &limits);
    if (status != CP_JSON_SCAN_OK) {
        return parser_scan_error(p, status);
    }
    status = cp_json_scan_next(&scan, full, p->workspace->type_text,
                               (size_t)CP_CIRCUIT_MAX_BYTES + 1U);
    if (status != CP_JSON_SCAN_OK
        || full->kind != CP_JSON_TOKEN_STRING || full->truncated) {
        return parser_fail(p, "invalid_json", "Malformed JSON string.",
                           RECOVERY_FIX);
    }
    return true;
}

static void consume_string_scalar(Parser *p, ScalarPlan plan,
                                  const char *bytes, size_t len,
                                  const StringMetrics *metrics)
{
    if (plan.field == SC_IGNORE || plan.field == SC_ERROR_TYPE) {
        return;
    }
    if (plan.field == SC_TYPE) {
        if (string_has_error(bytes, len)) {
            p->rec.type_has_error = true;
        }
        note_type_outcome(&p->rec, classify_decoded_type(bytes, len));
    }
    if (metrics->units >= (size_t)CP_CIRCUIT_NAME_CAP) {
        record_limit(&p->rec, "A string field exceeds the documented capacity.");
        return;
    }
    if (metrics->ascii_escape) {
        record_error(&p->rec, "malformed_field",
            "Only ASCII string values are supported in captured fields.");
        return;
    }
    if (string_field_is_number(plan.field)) {
        record_error(&p->rec, "malformed_field",
                     "A numeric Circuit JSON field has a string value.");
        return;
    }
    if (plan.field == SC_TEXT_NUMBER) {
        store_pin_text(p, plan.unit_index, bytes, len);
        return;
    }
    store_string_scalar(p, plan, bytes, len);
}

static bool consume_string_value(Parser *p, ScalarPlan plan,
                                 const CpJsonToken *token,
                                 const char *decoded,
                                 const StringMetrics *metrics)
{
    const char *bytes = decoded;
    size_t len = token->decoded_len;
    if (plan.field == SC_TYPE && token->truncated) {
        CpJsonToken full = {0};
        if (!rescan_type_token(p, token, &full)) {
            return false;
        }
        bytes = p->workspace->type_text;
        len = full.decoded_len;
    }
    consume_string_scalar(p, plan, bytes, len, metrics);
    return true;
}

static void check_number_range(Parser *p, ScalarPlan plan,
                               const NumScan *num)
{
    unsigned value = num->value;
    if (plan.field == SC_UNIT_COUNT || plan.field == SC_UNIT_NUMBER) {
        if (value < 1U || value > (unsigned)CP_CIRCUIT_MAX_UNITS) {
            record_error(&p->rec, "malformed_number",
                "A unit number must be an integer from 1 to 32.");
            return;
        }
        return;
    }
    if (value < 1U || value > (unsigned)CP_CIRCUIT_MAX_PIN_NUMBER) {
        record_error(&p->rec, "malformed_number",
            "A pin_number must be an integer from 1 to 9999.");
    }
}

static bool consume_number_value(Parser *p, ScalarPlan plan,
                                 const CpJsonToken *token)
{
    if (plan.field == SC_IGNORE || plan.field == SC_ERROR_TYPE) {
        return true;
    }
    if (plan.field == SC_TYPE) {
        note_type_outcome(&p->rec, TO_INVALID);
    }
    if (!string_field_is_number(plan.field)) {
        record_error(&p->rec, "malformed_field",
                     "A string Circuit JSON field has a number value.");
        return true;
    }
    NumScan num;
    number_from_lexeme(token, &num);
    if (!num.integer || num.negative || num.overflow) {
        record_error(&p->rec, "malformed_number",
                     "A numeric Circuit JSON field must be an unsigned integer.");
        return true;
    }
    check_number_range(p, plan, &num);
    if (p->rec.error_reason == NULL) {
        store_number_scalar(p, plan, num.value);
    }
    return true;
}

static bool consume_literal_value(Parser *p, ScalarPlan plan,
                                  CpJsonTokenKind kind)
{
    if (plan.field == SC_IGNORE || plan.field == SC_ERROR_TYPE) {
        return true;
    }
    if (kind == CP_JSON_TOKEN_NULL && plan.field == SC_GROUP_ID) {
        p->rec.has_group = false;
        return true;
    }
    if (kind == CP_JSON_TOKEN_NULL && plan.field == SC_PARENT_GROUP_ID) {
        p->rec.has_parent = false;
        return true;
    }
    if (kind == CP_JSON_TOKEN_NULL && (plan.field == SC_SUBCIRCUIT_ID
                                       || plan.field == SC_PARENT_SUBCIRCUIT_ID)) {
        return true;
    }
    if (plan.field == SC_TYPE) {
        note_type_outcome(&p->rec, TO_INVALID);
    }
    record_error(&p->rec, "malformed_field",
                 "A Circuit JSON field has an incompatible literal value.");
    return true;
}

static bool key_bytes_ok(const CpJsonToken *token, const char *decoded)
{
    if (token->truncated || token->decoded_len >= (size_t)KEY_CAP) {
        return false;
    }
    for (size_t i = 0U; i < token->decoded_len; ++i) {
        unsigned char c = (unsigned char)decoded[i];
        if (c < 33U || c > 126U) {
            return false;
        }
    }
    return true;
}

static bool consume_key_token(Parser *p, const CpJsonToken *token,
                              const char *decoded)
{
    if (p->depth == 0U || !p->frames[p->depth - 1U].is_object) {
        return parser_fail(p, "invalid_json", "Object key outside an object.",
                           RECOVERY_FIX);
    }
    PFrame *frame = &p->frames[p->depth - 1U];
    size_t len = token->decoded_len;
    bool ok = key_bytes_ok(token, decoded);
    frame->key_ok = ok;
    frame->key[0] = '\0';
    if (ok) {
        for (size_t i = 0U; i < len; ++i) {
            frame->key[i] = decoded[i];
        }
        frame->key[len] = '\0';
    }
    note_record_key(p);
    return true;
}

static bool consume_container_begin(Parser *p, bool is_obj)
{
    if (p->depth == 0U) {
        if (is_obj) {
            return parser_fail(p, "invalid_root",
                "The Circuit JSON document must be an array of records.",
                RECOVERY_FIX);
        }
        frame_reset(&p->frames[0], false, true, -1);
        p->depth = 1U;
        return true;
    }
    if (p->depth == 1U) {
        if (!is_obj) {
            return parser_fail(p, "malformed_record",
                "Each top-level array element must be a JSON object.",
                RECOVERY_FIX);
        }
        if (p->record_index >= (unsigned)CP_CIRCUIT_MAX_RECORDS) {
            return parser_fail(p, "limit_exceeded",
                "The document exceeds 4096 Circuit JSON records.",
                RECOVERY_LIMIT);
        }
        p->record_index++;
        record_reset(&p->rec);
        p->rec_mask = 0U;
        frame_reset(&p->frames[1], true, true, -1);
        p->depth = 2U;
        return true;
    }
    if (p->depth >= (unsigned)CP_MAX_JSON_DEPTH) {
        return parser_fail(p, "limit_exceeded",
                           "JSON nesting exceeds 32 levels.", RECOVERY_LIMIT);
    }
    note_internal_connection(p, (bool)(!is_obj));
    ContainerPlan plan;
    if (!plan_container(p, is_obj, &plan)) {
        return false;
    }
    int map_unit = plan.map_unit;
    if (map_unit < 0) {
        map_unit = p->frames[p->depth - 1U].map_unit;
    }
    frame_reset(&p->frames[p->depth], is_obj, plan.capture, map_unit);
    p->depth++;
    return true;
}

static bool consume_container_end(Parser *p, bool is_obj)
{
    if (p->depth == 0U
        || p->frames[p->depth - 1U].is_object != is_obj) {
        return parser_fail(p, "invalid_json", "Malformed JSON container.",
                           RECOVERY_FIX);
    }
    if (p->depth == 2U && p->frames[1].is_object) {
        if (!commit_record(p)) {
            return false;
        }
    }
    p->depth--;
    return true;
}

static bool token_is_scalar(CpJsonTokenKind kind)
{
    return (bool)(kind == CP_JSON_TOKEN_STRING
                  || kind == CP_JSON_TOKEN_NUMBER
                  || kind == CP_JSON_TOKEN_TRUE
                  || kind == CP_JSON_TOKEN_FALSE
                  || kind == CP_JSON_TOKEN_NULL);
}

static unsigned token_comma_weight(Parser *p, CpJsonTokenKind kind,
                                   bool *mark_parent)
{
    *mark_parent = false;
    if (p->depth == 0U) {
        return 0U;
    }
    PFrame *parent = &p->frames[p->depth - 1U];
    if (kind == CP_JSON_TOKEN_KEY) {
        if (!parent->is_object) {
            return 0U;
        }
        *mark_parent = true;
    } else if ((kind == CP_JSON_TOKEN_OBJECT_BEGIN
                || kind == CP_JSON_TOKEN_ARRAY_BEGIN
                || token_is_scalar(kind))
               && !parent->is_object) {
        *mark_parent = true;
    } else {
        return 0U;
    }
    return parent->has_item ? 1U : 0U;
}

static unsigned token_step_weight(Parser *p, const CpJsonToken *token,
                                  bool *mark_parent)
{
    bool base = (bool)(token->kind == CP_JSON_TOKEN_KEY
                       || token_is_scalar(token->kind));
    return (base ? 2U : 1U)
           + token_comma_weight(p, token->kind, mark_parent);
}

static bool consume_scalar_token(Parser *p, const CpJsonToken *token,
                                 const char *decoded,
                                 const StringMetrics *metrics)
{
    if (p->depth == 0U) {
        return parser_fail(p, "invalid_root",
            "The Circuit JSON document must be an array of records.",
            RECOVERY_FIX);
    }
    if (p->depth == 1U) {
        return parser_fail(p, "malformed_record",
            "Each top-level array element must be a JSON object.",
            RECOVERY_FIX);
    }
    note_internal_connection(p, false);
    ScalarPlan plan;
    classify_scalar(p, &plan);
    switch (token->kind) {
    case CP_JSON_TOKEN_STRING:
        return consume_string_value(p, plan, token, decoded, metrics);
    case CP_JSON_TOKEN_NUMBER:
        return consume_number_value(p, plan, token);
    case CP_JSON_TOKEN_TRUE:
    case CP_JSON_TOKEN_FALSE:
    case CP_JSON_TOKEN_NULL:
        return consume_literal_value(p, plan, token->kind);
    default:
        return parser_fail(p, "invalid_json", "Unexpected JSON value.",
                           RECOVERY_FIX);
    }
}

static size_t skip_json_space(const Parser *p, size_t pos)
{
    while (pos < p->len && json_space(p->text[pos])) {
        pos++;
    }
    return pos;
}

static bool root_precheck(Parser *p)
{
    size_t pos = skip_json_space(p, 0U);
    if (pos >= p->len) {
        return parser_fail(p, "invalid_json",
                           "Unexpected end of JSON input.", RECOVERY_FIX);
    }
    char c = p->text[pos];
    if (c == '}' || c == ']') {
        return parser_fail(p, "invalid_json",
                           "Unexpected closing bracket.", RECOVERY_FIX);
    }
    if (c != '[') {
        return parser_fail(p, "invalid_root",
            "The Circuit JSON document must be an array of records.",
            RECOVERY_FIX);
    }
    return true;
}

static bool first_element_precheck(Parser *p)
{
    size_t pos = skip_json_space(p, p->scanner.pos);
    if (pos >= p->len) {
        return parser_fail(p, "invalid_json",
                           "Unexpected end of JSON input.", RECOVERY_FIX);
    }
    char c = p->text[pos];
    if (c == '}') {
        return parser_fail(p, "invalid_json",
                           "Unexpected closing bracket.", RECOVERY_FIX);
    }
    if (c != '{' && c != ']') {
        return parser_fail(p, "malformed_record",
            "Each top-level array element must be a JSON object.",
            RECOVERY_FIX);
    }
    return true;
}

static bool after_top_item_precheck(Parser *p)
{
    size_t pos = skip_json_space(p, p->scanner.pos);
    if (pos >= p->len || p->text[pos] != ',') {
        return true;
    }
    pos = skip_json_space(p, pos + 1U);
    if (pos >= p->len) {
        return true;
    }
    char c = p->text[pos];
    if (c == ']' || c == '}' || c == '{') {
        return true;
    }
    return parser_fail(p, "malformed_record",
        "Each top-level array element must be a JSON object.",
        RECOVERY_FIX);
}

static bool scanner_init(Parser *p)
{
    CpJsonScanLimits limits;
    limits.max_depth = (size_t)CP_MAX_JSON_DEPTH;
    limits.max_tokens = (size_t)CP_MAX_TOKENS;
    limits.max_bytes = (size_t)CP_CIRCUIT_MAX_BYTES;
    CpJsonScanStatus status = cp_json_scan_init(&p->scanner, p->text,
                                                p->len, &limits);
    if (status != CP_JSON_SCAN_OK) {
        return parser_scan_error(p, status);
    }
    return true;
}

static bool dispatch_token(Parser *p, const CpJsonToken *token,
                           const char *decoded, const StringMetrics *metrics)
{
    switch (token->kind) {
    case CP_JSON_TOKEN_OBJECT_BEGIN:
        return consume_container_begin(p, true);
    case CP_JSON_TOKEN_ARRAY_BEGIN:
        return consume_container_begin(p, false);
    case CP_JSON_TOKEN_OBJECT_END:
        return consume_container_end(p, true);
    case CP_JSON_TOKEN_ARRAY_END:
        return consume_container_end(p, false);
    case CP_JSON_TOKEN_KEY:
        return consume_key_token(p, token, decoded);
    case CP_JSON_TOKEN_STRING:
    case CP_JSON_TOKEN_NUMBER:
    case CP_JSON_TOKEN_TRUE:
    case CP_JSON_TOKEN_FALSE:
    case CP_JSON_TOKEN_NULL:
        return consume_scalar_token(p, token, decoded, metrics);
    default:
        return parser_fail(p, "invalid_json", "Malformed JSON.",
                           RECOVERY_FIX);
    }
}

static bool process_valid_token(Parser *p, const CpJsonToken *token,
                                const char *decoded)
{
    StringMetrics metrics = {0U, false};
    if (token->kind == CP_JSON_TOKEN_KEY
        || token->kind == CP_JSON_TOKEN_STRING) {
        metrics = string_raw_metrics(p, token);
        if (metrics.units >= (size_t)CP_MAX_TOKENS) {
            return parser_fail(p, "limit_exceeded",
                "A JSON string exceeds the token budget.", RECOVERY_LIMIT);
        }
    }
    bool mark_parent = false;
    unsigned weight = token_step_weight(p, token, &mark_parent);
    if ((size_t)weight > (size_t)CP_MAX_TOKENS - p->steps) {
        return parser_fail(p, "limit_exceeded",
            "The document exceeds the JSON token budget.", RECOVERY_LIMIT);
    }
    if (mark_parent) {
        p->frames[p->depth - 1U].has_item = true;
    }
    bool was_root_scope = (bool)(p->depth == 0U);
    if (!dispatch_token(p, token, decoded, &metrics)) {
        return false;
    }
    p->steps += (size_t)weight;
    if (was_root_scope && p->depth == 1U) {
        p->root_first = true;
    }
    if (p->depth == 1U && token->kind == CP_JSON_TOKEN_OBJECT_END) {
        p->after_top_item = true;
    }
    return true;
}

static bool parse_document(Parser *p)
{
    if (!root_precheck(p) || !scanner_init(p)) {
        return false;
    }
    bool done = false;
    p->root_first = false;
    p->after_top_item = false;
    while (!done) {
        if (p->steps >= (size_t)CP_MAX_TOKENS) {
            return parser_fail(p, "limit_exceeded",
                "The document exceeds the JSON token budget.", RECOVERY_LIMIT);
        }
        if (p->root_first && !first_element_precheck(p)) {
            return false;
        }
        if (p->after_top_item && !after_top_item_precheck(p)) {
            return false;
        }
        CpJsonToken token = {0};
        char decoded[CP_CIRCUIT_NAME_CAP] = {0};
        CpJsonScanStatus status = cp_json_scan_next(&p->scanner, &token,
                                                    decoded, sizeof decoded);
        if (status != CP_JSON_SCAN_OK) {
            return parser_scan_error(p, status);
        }
        p->root_first = false;
        p->after_top_item = false;
        if (!process_valid_token(p, &token, decoded)) {
            return false;
        }
        if (p->depth == 0U) {
            done = true;
        }
    }
    CpJsonToken trailing = {0};
    CpJsonScanStatus status = cp_json_scan_next(&p->scanner, &trailing,
                                                NULL, 0U);
    if (status == CP_JSON_SCAN_DONE) {
        return true;
    }
    return parser_scan_error(p, status);
}

void cp_circuit_workspace_init(CpCircuitWorkspace *workspace)
{
    if (workspace == NULL) {
        return;
    }
    workspace->group_count = 0U;
    workspace->component_count = 0U;
    workspace->port_count = 0U;
    workspace->net_count = 0U;
    workspace->trace_count = 0U;
    workspace->unit_pin_count = 0U;
    workspace->mapping_count = 0U;
    workspace->pin_text_count = 0U;
    workspace->numbered_count = 0U;
    workspace->statement_count = 0U;
    workspace->statement_error = false;
    workspace->statement_limit = false;
    workspace->type_text[0] = '\0';
}

bool cp_circuit_import_json(const char *text, size_t len,
                            CpCircuitWorkspace *workspace,
                            CpCircuitGraph *graph, CpError *error)
{
    if (graph != NULL) {
        cp_circuit_graph_init(graph);
    }
    cp_error_clear(error);
    if (workspace == NULL || graph == NULL) {
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "invalid_argument",
            "The importer requires graph and workspace storage.",
            "Provide fixed graph and workspace storage before importing.");
        return false;
    }
    cp_circuit_workspace_init(workspace);
    if (text == NULL || len == 0U) {
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "invalid_json",
            "The Circuit JSON input is empty.",
            RECOVERY_FIX);
        return false;
    }
    if (len > (size_t)CP_CIRCUIT_MAX_BYTES) {
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "limit_exceeded",
            "The Circuit JSON input exceeds the documented 1 MiB budget.",
            RECOVERY_LIMIT);
        return false;
    }
    Parser parser;
    parser.text = text;
    parser.len = len;
    parser.steps = 0U;
    parser.depth = 0U;
    parser.record_index = 0U;
    parser.rec_mask = 0U;
    parser.workspace = workspace;
    parser.error = error;
    parser.root_first = false;
    parser.after_top_item = false;
    record_reset(&parser.rec);
    if (!parse_document(&parser)) {
        cp_circuit_graph_init(graph);
        return false;
    }
    if (!cp_circuit_build_graph(workspace, graph, error)
        || !cp_circuit_read_values(text, len, workspace, graph, error)) {
        cp_circuit_graph_init(graph);
        return false;
    }
    return true;
}
