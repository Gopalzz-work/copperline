#include "erc_report.h"
#include "text.h"

typedef struct {
    CpErcWork *w;
    CpJsonPull *p;
    CpSnapshot *s;
    CpError *error;
    const char *version;
    size_t sheets;
} Erc;

static bool tool_error(CpError *error, const char *reason, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (error->status == CP_STATUS_OK) {
        cp_error_set(error, CP_STATUS_TOOL, "external_tool_failure", reason,
            message,
            "Run the command again. If the result is the same, open the project in KiCad and run the electrical rules check there.");
    }
    return false;
}

static bool limit_error(CpError *error)
{
    if (error->status == CP_STATUS_OK) {
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "limit_exceeded",
            "The report of the electrical rules check exceeds a documented budget.",
            "Read the limits in docs/schematic-check.md.");
    }
    return false;
}

/* Numbers */

typedef struct {
    uint64_t digits;
    int exponent;
    bool negative;
} Decimal;

static bool is_digit(char c)
{
    return (bool)(c >= '0' && c <= '9');
}

/* Digits after the seventeenth have no effect on a position. */
static void add_digit(Decimal *d, char c, bool fraction)
{
    if (d->digits < 10000000000000000ULL) {
        d->digits = d->digits * 10U + (uint64_t)(c - '0');
        d->exponent -= fraction ? 1 : 0;
    } else {
        d->exponent += fraction ? 0 : 1;
    }
}

static bool read_exponent(const char *text, size_t length, int *out)
{
    int value = 0;
    size_t i = 0U;
    const bool negative = (bool)(length > 0U && text[0] == '-');
    if (length > 0U && (text[0] == '-' || text[0] == '+')) {
        i++;
    }
    if (i == length || length - i > 3U) {
        return false;
    }
    for (; i < length; ++i) {
        if (!is_digit(text[i])) {
            return false;
        }
        value = value * 10 + (text[i] - '0');
    }
    *out += negative ? -value : value;
    return true;
}

static bool read_decimal(const char *text, size_t length, Decimal *d)
{
    bool fraction = false;
    size_t i = 0U;
    d->negative = (bool)(length > 0U && text[0] == '-');
    i += d->negative ? 1U : 0U;
    if (i == length) {
        return false;
    }
    for (; i < length; ++i) {
        if (is_digit(text[i])) {
            add_digit(d, text[i], fraction);
        } else if (text[i] == '.' && !fraction) {
            fraction = true;
        } else if (text[i] == 'e' || text[i] == 'E') {
            return read_exponent(&text[i + 1U], length - i - 1U,
                                 &d->exponent);
        } else {
            return false;
        }
    }
    return true;
}

bool cp_erc_position(const char *number, size_t length, int64_t *out)
{
    /* One kilometre in units of 100 nm. */
    const uint64_t limit = 10000000000ULL;
    Decimal d = {0U, 4, false};
    if (number == NULL || out == NULL || !read_decimal(number, length, &d)) {
        return false;
    }
    while (d.exponent < 0 && d.digits > 0U) {
        const uint64_t half = d.exponent == -1 ? 5U : 0U;
        d.digits = (d.digits + half) / 10U;
        d.exponent++;
    }
    while (d.exponent > 0 && d.digits > 0U && d.digits <= limit) {
        d.digits *= 10U;
        d.exponent--;
    }
    if (d.digits > limit) {
        return false;
    }
    const int64_t value = (int64_t)d.digits * 100;
    *out = d.negative ? -value : value;
    return true;
}

/* Items */

static bool read_coordinate(const Erc *e, int64_t *out)
{
    return (bool)((e->p->token.kind == CP_JSON_TOKEN_NUMBER
                   && cp_erc_position(e->p->token.lexeme,
                                      e->p->token.lexeme_len, out))
                  || cp_json_pull_fail(e->p));
}

static bool read_position(const Erc *e, CpSnapItem *item)
{
    unsigned seen = 0U;
    if (!cp_json_pull_object(e->p)) {
        return false;
    }
    while (cp_json_pull_member(e->p)) {
        const bool x = cp_text_is(e->p->text, "x");
        const bool y = cp_text_is(e->p->text, "y");
        if (!cp_json_pull_value(e->p)) {
            return false;
        }
        const bool good = (x || y)
            ? (bool)(cp_json_pull_once(e->p, &seen, x ? 1U : 2U)
                     && read_coordinate(e, x ? &item->x : &item->y))
            : cp_json_pull_skip(e->p);
        if (!good) {
            return false;
        }
    }
    return (bool)(!e->p->failed && (seen == 3U || cp_json_pull_fail(e->p)));
}

static bool read_item(const Erc *e)
{
    unsigned seen = 0U;
    CpSnapItem *item = cp_snap_add_item(e->s);
    if (item == NULL) {
        return false;
    }
    if (!cp_json_pull_object(e->p)) {
        return false;
    }
    while (cp_json_pull_member(e->p)) {
        const bool uuid = cp_text_is(e->p->text, "uuid");
        const bool pos = cp_text_is(e->p->text, "pos");
        const bool text = cp_text_is(e->p->text, "description");
        bool good = cp_json_pull_value(e->p);
        if (good && uuid) {
            good = (bool)(cp_json_pull_once(e->p, &seen, 1U)
                          && cp_json_pull_string(e->p));
            item->uuid = good ? cp_snap_store(e->s, e->p->text) : 0U;
        } else if (good && pos) {
            good = (bool)(cp_json_pull_once(e->p, &seen, 2U)
                          && read_position(e, item));
        } else if (good && text) {
            good = (bool)(cp_json_pull_once(e->p, &seen, 4U)
                          && cp_json_pull_string(e->p));
            item->text = good ? cp_snap_store(e->s, e->p->text) : 0U;
        } else if (good) {
            good = cp_json_pull_skip(e->p);
        }
        if (!good) {
            return false;
        }
    }
    return (bool)(!e->p->failed
                  && ((seen & 3U) == 3U || cp_json_pull_fail(e->p)));
}

static bool read_items(const Erc *e)
{
    if (!cp_json_pull_array(e->p)) {
        return false;
    }
    while (cp_json_pull_item(e->p)) {
        if (!read_item(e)) {
            return false;
        }
    }
    return (bool)!e->p->failed;
}

/* Findings */

static bool read_severity(const Erc *e, CpSnapFinding *finding)
{
    if (!cp_json_pull_string(e->p)
        || (!cp_text_is(e->p->text, "error")
            && !cp_text_is(e->p->text, "warning"))) {
        return cp_json_pull_fail(e->p);
    }
    finding->severity = cp_snap_store(e->s, e->p->text);
    return true;
}

static bool store_string(const Erc *e, CpSnapText *target)
{
    if (!cp_json_pull_string(e->p)) {
        return false;
    }
    *target = cp_snap_store(e->s, e->p->text);
    return true;
}

typedef enum {
    MEMBER_OTHER = 0,
    MEMBER_TYPE = 1,
    MEMBER_SEVERITY = 2,
    MEMBER_ITEMS = 4,
    MEMBER_EXCLUDED = 8,
    MEMBER_TEXT = 16
} FindingMember;

static FindingMember finding_member(const char *name)
{
    static const struct {
        const char *name;
        FindingMember member;
    } names[] = {{"type", MEMBER_TYPE}, {"severity", MEMBER_SEVERITY},
                 {"items", MEMBER_ITEMS}, {"excluded", MEMBER_EXCLUDED},
                 {"description", MEMBER_TEXT}};
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        if (cp_text_is(name, names[i].name)) {
            return names[i].member;
        }
    }
    return MEMBER_OTHER;
}

static bool read_finding_member(const Erc *e, FindingMember member,
                                CpSnapFinding *finding)
{
    switch (member) {
    case MEMBER_TYPE:
        return (bool)(store_string(e, &finding->rule)
                      && (e->p->text[0] != '\0' || cp_json_pull_fail(e->p)));
    case MEMBER_SEVERITY:
        return read_severity(e, finding);
    case MEMBER_ITEMS:
        return read_items(e);
    case MEMBER_EXCLUDED:
        return cp_json_pull_boolean(e->p, &finding->excluded);
    case MEMBER_TEXT:
        return store_string(e, &finding->text);
    case MEMBER_OTHER:
    default:
        return cp_json_pull_skip(e->p);
    }
}

static bool read_finding(const Erc *e)
{
    unsigned seen = 0U;
    CpSnapFinding *finding = cp_snap_add_finding(e->s);
    if (finding == NULL || !cp_json_pull_object(e->p)) {
        return false;
    }
    while (cp_json_pull_member(e->p)) {
        const FindingMember member = finding_member(e->p->text);
        if (!cp_json_pull_value(e->p)
            || (member != MEMBER_OTHER
                && !cp_json_pull_once(e->p, &seen, (unsigned)member))
            || !read_finding_member(e, member, finding)) {
            return false;
        }
    }
    return (bool)(!e->p->failed
                  && ((seen & 7U) == 7U || cp_json_pull_fail(e->p)));
}

static bool read_findings(const Erc *e)
{
    if (!cp_json_pull_array(e->p)) {
        return false;
    }
    while (cp_json_pull_item(e->p)) {
        if (!read_finding(e)) {
            return false;
        }
    }
    return (bool)!e->p->failed;
}

/* Sheets */

static int find_sheet(const Erc *e)
{
    for (size_t i = 0U; i < e->s->sheet_count; ++i) {
        if (cp_text_is(cp_snap_text(e->s, e->s->sheets[i].path), e->w->path)) {
            return (int)i;
        }
    }
    return CP_SNAP_NONE;
}

/* The path can follow the findings in the file, so set it after the object. */
static bool finish_sheet(Erc *e, size_t first) // NOLINT(bugprone-easily-swappable-parameters)
{
    const int at = find_sheet(e);
    if (at < 0 || e->w->sheet_seen[at]) {
        return tool_error(e->error, "erc_sheets_differ",
            "The report of KiCad has another sheet than the project files.");
    }
    e->w->sheet_seen[at] = true;
    e->sheets++;
    for (size_t i = first; i < e->s->finding_count; ++i) {
        e->s->findings[i].sheet = e->s->sheets[at].path;
    }
    return true;
}

static bool read_sheet(Erc *e)
{
    unsigned seen = 0U;
    const size_t first = e->s->finding_count;
    if (!cp_json_pull_object(e->p)) {
        return false;
    }
    while (cp_json_pull_member(e->p)) {
        const bool path = cp_text_is(e->p->text, "uuid_path");
        const bool list = cp_text_is(e->p->text, "violations");
        bool good = cp_json_pull_value(e->p);
        if (good && path) {
            good = (bool)(cp_json_pull_once(e->p, &seen, 1U)
                          && cp_json_pull_string(e->p)
                          && (cp_copy(e->w->path, sizeof e->w->path,
                                      e->p->text)
                              || cp_json_pull_fail(e->p)));
        } else if (good && list) {
            good = (bool)(cp_json_pull_once(e->p, &seen, 2U)
                          && read_findings(e));
        } else if (good) {
            good = cp_json_pull_skip(e->p);
        }
        if (!good) {
            return false;
        }
    }
    return (bool)(!e->p->failed && (seen == 3U || cp_json_pull_fail(e->p))
                  && finish_sheet(e, first));
}

static bool read_sheets(Erc *e)
{
    if (!cp_json_pull_array(e->p)) {
        return false;
    }
    while (cp_json_pull_item(e->p)) {
        if (!read_sheet(e)) {
            return false;
        }
    }
    return (bool)!e->p->failed;
}

/* Header */

static bool read_ignored_rule(const Erc *e)
{
    unsigned seen = 0U;
    if (!cp_json_pull_object(e->p)) {
        return false;
    }
    while (cp_json_pull_member(e->p)) {
        const bool key = cp_text_is(e->p->text, "key");
        if (!cp_json_pull_value(e->p)) {
            return false;
        }
        const bool good = key
            ? (bool)(cp_json_pull_once(e->p, &seen, 1U)
                     && cp_json_pull_string(e->p)
                     && cp_snap_add_ignored(e->s, e->p->text))
            : cp_json_pull_skip(e->p);
        if (!good) {
            return false;
        }
    }
    return (bool)(!e->p->failed && (seen == 1U || cp_json_pull_fail(e->p)));
}

static bool read_ignored(const Erc *e)
{
    if (!cp_json_pull_array(e->p)) {
        return false;
    }
    while (cp_json_pull_item(e->p)) {
        if (!read_ignored_rule(e)) {
            return false;
        }
    }
    return (bool)!e->p->failed;
}

/* The check runs with all severities. A report with fewer is partial. */
static bool read_severities(const Erc *e)
{
    static const char *const names[] = {"error", "warning", "exclusion"};
    unsigned seen = 0U;
    if (!cp_json_pull_array(e->p)) {
        return false;
    }
    while (cp_json_pull_item(e->p)) {
        if (!cp_json_pull_string(e->p)) {
            return false;
        }
        for (unsigned i = 0U; i < 3U; ++i) {
            seen |= cp_text_is(e->p->text, names[i]) ? 1U << i : 0U;
        }
    }
    if (!e->p->failed && seen != 7U) {
        return tool_error(e->error, "erc_partial",
            "The report of KiCad does not have all severities and exclusions.");
    }
    return (bool)!e->p->failed;
}

/* A header text must have one value. */
static bool read_fixed(const Erc *e, const char *expected, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *message)
{
    if (!cp_json_pull_string(e->p)) {
        return false;
    }
    return cp_text_is(e->p->text, expected)
        ? true : tool_error(e->error, reason, message);
}

typedef enum {
    HEAD_OTHER = 0,
    HEAD_SCHEMA = 1,
    HEAD_UNITS = 2,
    HEAD_VERSION = 4,
    HEAD_SOURCE = 8,
    HEAD_SEVERITIES = 16,
    HEAD_IGNORED = 32,
    HEAD_SHEETS = 64,
    HEAD_ALL = 127
} HeadMember;

static HeadMember head_member(const char *name)
{
    static const struct {
        const char *name;
        HeadMember member;
    } names[] = {{"$schema", HEAD_SCHEMA}, {"coordinate_units", HEAD_UNITS},
                 {"kicad_version", HEAD_VERSION}, {"source", HEAD_SOURCE},
                 {"included_severities", HEAD_SEVERITIES},
                 {"ignored_checks", HEAD_IGNORED}, {"sheets", HEAD_SHEETS}};
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        if (cp_text_is(name, names[i].name)) {
            return names[i].member;
        }
    }
    return HEAD_OTHER;
}

static bool read_head(Erc *e, HeadMember member)
{
    switch (member) {
    case HEAD_SCHEMA:
        return read_fixed(e, "https://schemas.kicad.org/erc.v1.json",
            "erc_schema", "The report of KiCad has a schema that Copperline does not know.");
    case HEAD_UNITS:
        return read_fixed(e, "mm", "erc_schema",
            "The report of KiCad does not use millimetres.");
    case HEAD_VERSION:
        return read_fixed(e, e->version, "erc_other_release",
            "The report was not written by the selected KiCad release.");
    case HEAD_SOURCE:
        return read_fixed(e, cp_snap_text(e->s, e->s->sheets[0].file),
            "erc_other_source",
            "The report of KiCad names another root sheet.");
    case HEAD_SEVERITIES:
        return read_severities(e);
    case HEAD_IGNORED:
        return read_ignored(e);
    case HEAD_SHEETS:
        return read_sheets(e);
    case HEAD_OTHER:
    case HEAD_ALL:
    default:
        return cp_json_pull_skip(e->p);
    }
}

static bool read_document(Erc *e)
{
    unsigned seen = 0U;
    if (!cp_json_pull_object(e->p)) {
        return false;
    }
    while (cp_json_pull_member(e->p)) {
        const HeadMember member = head_member(e->p->text);
        if (!cp_json_pull_value(e->p)
            || (member != HEAD_OTHER
                && !cp_json_pull_once(e->p, &seen, (unsigned)member))
            || !read_head(e, member)) {
            return false;
        }
    }
    if (e->p->failed || !cp_json_pull_finish(e->p)) {
        return false;
    }
    if (seen != (unsigned)HEAD_ALL) {
        return tool_error(e->error, "erc_partial",
            "The report of KiCad has no complete header or no list of sheets.");
    }
    return e->sheets == e->s->sheet_count ? true
        : tool_error(e->error, "erc_partial",
            "The report of KiCad does not have each sheet of the project files.");
}

bool cp_erc_read(const char *text, size_t length, const char *version,
                 CpSnapshot *snapshot, CpErcWork *work, CpError *error)
{
    if (text == NULL || version == NULL || version[0] == '\0'
        || snapshot == NULL || work == NULL || error == NULL
        || snapshot->sheet_count == 0U) {
        return false;
    }
    Erc e = {.w = work, .p = &work->pull, .s = snapshot, .error = error,
             .version = version};
    cp_zero_bytes(work->sheet_seen, sizeof work->sheet_seen);
    const bool good = (bool)(cp_json_pull_init(e.p, text, length)
                             && read_document(&e));
    if (snapshot->overflow || e.p->limit) {
        return limit_error(error);
    }
    if (!good) {
        return tool_error(error, "erc_malformed",
            "KiCad wrote a report that is malformed or that Copperline does not know.");
    }
    snapshot->has_findings = true;
    return true;
}

/* Settings. The defaults are those that KiCad 10.0.8 writes to a new project. */

enum {
    PIN_TYPES = 12,
    SETTING_CAP = 128,
    SEVERITY_CAP = 16
};

static const struct {
    const char *rule;
    const char *severity;
} default_severities[] = {
    {"bus_definition_conflict", "error"},
    {"bus_entry_needed", "error"},
    {"bus_to_bus_conflict", "error"},
    {"bus_to_net_conflict", "error"},
    {"different_unit_footprint", "error"},
    {"different_unit_net", "error"},
    {"duplicate_reference", "error"},
    {"duplicate_sheet_names", "error"},
    {"endpoint_off_grid", "warning"},
    {"extra_units", "error"},
    {"field_name_whitespace", "warning"},
    {"footprint_filter", "ignore"},
    {"footprint_link_issues", "warning"},
    {"four_way_junction", "ignore"},
    {"ground_pin_not_ground", "warning"},
    {"hier_label_mismatch", "error"},
    {"isolated_pin_label", "warning"},
    {"label_dangling", "error"},
    {"label_multiple_wires", "warning"},
    {"lib_symbol_issues", "warning"},
    {"lib_symbol_mismatch", "warning"},
    {"missing_bidi_pin", "warning"},
    {"missing_input_pin", "warning"},
    {"missing_power_pin", "error"},
    {"missing_unit", "warning"},
    {"multiple_net_names", "warning"},
    {"net_not_bus_member", "warning"},
    {"no_connect_connected", "warning"},
    {"no_connect_dangling", "warning"},
    {"pin_not_connected", "error"},
    {"pin_not_driven", "error"},
    {"pin_to_pin", "warning"},
    {"power_pin_not_driven", "error"},
    {"same_local_global_label", "warning"},
    {"same_local_global_power", "warning"},
    {"similar_label_and_power", "warning"},
    {"similar_labels", "warning"},
    {"similar_power", "warning"},
    {"simulation_model_issue", "ignore"},
    {"single_global_label", "ignore"},
    {"stacked_pin_name", "warning"},
    {"unannotated", "error"},
    {"unconnected_wire_endpoint", "warning"},
    {"undefined_netclass", "error"},
    {"unit_value_mismatch", "error"},
    {"unresolved_variable", "error"},
    {"wire_dangling", "error"}
};

static const char *const pin_types[PIN_TYPES] = {"input", "output",
    "bidirectional", "tri_state", "passive", "free", "unspecified", "power_in",
    "power_out", "open_collector", "open_emitter", "no_connect"};

static const char *const pin_results[] = {"ok", "warning", "error"};

static const unsigned default_pin_map[PIN_TYPES][PIN_TYPES] = {
    {0U, 0U, 0U, 0U, 0U, 0U, 1U, 0U, 0U, 0U, 0U, 2U},
    {0U, 2U, 0U, 1U, 0U, 0U, 1U, 0U, 2U, 2U, 2U, 2U},
    {0U, 0U, 0U, 0U, 0U, 0U, 1U, 0U, 1U, 0U, 1U, 2U},
    {0U, 1U, 0U, 0U, 0U, 0U, 1U, 1U, 2U, 1U, 1U, 2U},
    {0U, 0U, 0U, 0U, 0U, 0U, 1U, 0U, 0U, 0U, 0U, 2U},
    {0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 2U},
    {1U, 1U, 1U, 1U, 1U, 0U, 1U, 1U, 1U, 1U, 1U, 2U},
    {0U, 0U, 0U, 1U, 0U, 0U, 1U, 0U, 0U, 0U, 0U, 2U},
    {0U, 2U, 1U, 2U, 0U, 0U, 1U, 0U, 2U, 2U, 2U, 2U},
    {0U, 2U, 0U, 1U, 0U, 0U, 1U, 0U, 2U, 0U, 0U, 2U},
    {0U, 2U, 1U, 1U, 0U, 0U, 1U, 0U, 2U, 0U, 0U, 2U},
    {2U, 2U, 2U, 2U, 2U, 2U, 2U, 2U, 2U, 2U, 2U, 2U}
};

typedef struct {
    CpJsonPull *p;
    CpSnapshot *s;
} Settings;

static bool add_setting(const Settings *x, const char *const words[3],
                        const char *value)
{
    char name[SETTING_CAP];
    CpText text;
    cp_text_init(&text, name, sizeof name);
    for (size_t i = 0U; i < 3U && words[i] != NULL; ++i) {
        cp_text_add(&text, i == 0U ? "" : ".");
        cp_text_add(&text, words[i]);
    }
    return (bool)((!text.failed || cp_json_pull_fail(x->p))
                  && cp_snap_add_setting(x->s, name, value));
}

static bool read_pin_result(const Settings *x, size_t row, size_t column) // NOLINT(bugprone-easily-swappable-parameters)
{
    unsigned value = 0U;
    if (column >= (size_t)PIN_TYPES || !cp_json_pull_unsigned(x->p, &value)
        || value > 2U) {
        return cp_json_pull_fail(x->p);
    }
    const char *const words[3] = {"pin_map", pin_types[row],
                                  pin_types[column]};
    return value == default_pin_map[row][column]
        ? true : add_setting(x, words, pin_results[value]);
}

static bool read_pin_row(const Settings *x, size_t row)
{
    size_t column = 0U;
    if (row >= (size_t)PIN_TYPES || !cp_json_pull_array(x->p)) {
        return cp_json_pull_fail(x->p);
    }
    while (cp_json_pull_item(x->p)) {
        if (!read_pin_result(x, row, column)) {
            return false;
        }
        column++;
    }
    return (bool)(!x->p->failed && (column == (size_t)PIN_TYPES
                                    || cp_json_pull_fail(x->p)));
}

static bool read_pin_map(const Settings *x)
{
    size_t row = 0U;
    if (!cp_json_pull_array(x->p)) {
        return false;
    }
    while (cp_json_pull_item(x->p)) {
        if (!read_pin_row(x, row)) {
            return false;
        }
        row++;
    }
    return (bool)(!x->p->failed && (row == (size_t)PIN_TYPES
                                    || cp_json_pull_fail(x->p)));
}

/* A rule that this list does not have is always a setting. */
static bool is_default_severity(const char *rule, const char *severity, // NOLINT(bugprone-easily-swappable-parameters)
                                uint64_t *seen, bool *repeated)
{
    const size_t count =
        sizeof default_severities / sizeof default_severities[0];
    for (size_t i = 0U; i < count; ++i) {
        if (cp_text_is(rule, default_severities[i].rule)) {
            const uint64_t bit = (uint64_t)1U << i;
            *repeated = (bool)((*seen & bit) != 0U);
            *seen |= bit;
            return cp_text_is(severity, default_severities[i].severity);
        }
    }
    return false;
}

static bool read_rule_severity(const Settings *x, uint64_t *seen)
{
    char rule[SETTING_CAP];
    char severity[SEVERITY_CAP];
    bool repeated = false;
    if (!cp_copy(rule, sizeof rule, x->p->text) || !cp_json_pull_value(x->p)
        || !cp_json_pull_string(x->p)
        || !cp_copy(severity, sizeof severity, x->p->text)
        || (!cp_text_is(severity, "error") && !cp_text_is(severity, "warning")
            && !cp_text_is(severity, "ignore"))) {
        return cp_json_pull_fail(x->p);
    }
    const bool standard = is_default_severity(rule, severity, seen, &repeated);
    if (repeated) {
        return cp_json_pull_fail(x->p);
    }
    const char *const words[3] = {"rule_severities", rule, NULL};
    return standard ? true : add_setting(x, words, severity);
}

static bool read_rule_severities(const Settings *x)
{
    uint64_t seen = 0U;
    if (!cp_json_pull_object(x->p)) {
        return false;
    }
    while (cp_json_pull_member(x->p)) {
        if (!read_rule_severity(x, &seen)) {
            return false;
        }
    }
    return (bool)!x->p->failed;
}

/* Another form of one number is not another setting. The number is in mils. */
static bool read_grid(const Settings *x)
{
    const char *const words[3] = {"connection_grid_size", NULL, NULL};
    char value[SEVERITY_CAP];
    int64_t size = 0;
    if (x->p->token.kind != CP_JSON_TOKEN_NUMBER
        || !cp_erc_position(x->p->token.lexeme, x->p->token.lexeme_len, &size)
        || size <= 0) {
        return cp_json_pull_fail(x->p);
    }
    if (size == 50000000) {
        return true;
    }
    CpText text;
    cp_text_init(&text, value, sizeof value);
    cp_text_uint(&text, (unsigned long long)size / 1000000U);
    uint64_t rest = (uint64_t)size % 1000000U;
    cp_text_add(&text, rest > 0U ? "." : "");
    for (uint64_t scale = 100000U; rest > 0U; scale /= 10U) {
        cp_text_uint(&text, rest / scale);
        rest %= scale;
    }
    return add_setting(x, words, value);
}

typedef bool (*SettingRead)(const Settings *x);

typedef struct {
    const char *name;
    SettingRead read;
} SettingGroup;

/* Read the named members of an object, and skip each other one. */
static bool read_groups(const Settings *x, const SettingGroup *groups,
                        size_t count)
{
    unsigned seen = 0U;
    if (!cp_json_pull_object(x->p)) {
        return false;
    }
    while (cp_json_pull_member(x->p)) {
        size_t at = 0U;
        while (at < count && !cp_text_is(x->p->text, groups[at].name)) {
            at++;
        }
        if (!cp_json_pull_value(x->p)
            || (at < count && !cp_json_pull_once(x->p, &seen, 1U << at))
            || !(at < count ? groups[at].read(x)
                            : cp_json_pull_skip(x->p))) {
            return false;
        }
    }
    return (bool)!x->p->failed;
}

static bool read_erc_group(const Settings *x)
{
    static const SettingGroup groups[] = {{"pin_map", read_pin_map},
        {"rule_severities", read_rule_severities}};
    return read_groups(x, groups, 2U);
}

/* The order of the members has no effect: a bus joins them by name. KiCad ignores a
 * value that is not a list of texts. */
static bool read_alias(const Settings *x, uint64_t *sum)
{
    uint64_t name = CP_HASH_START;
    uint64_t members = 0U;
    cp_hash_fnv1a_text(&name, x->p->text);
    if (!cp_json_pull_value(x->p)) {
        return false;
    }
    if (x->p->token.kind != CP_JSON_TOKEN_ARRAY_BEGIN) {
        return cp_json_pull_skip(x->p);
    }
    (void)cp_json_pull_array(x->p);
    while (cp_json_pull_item(x->p)) {
        uint64_t member = CP_HASH_START;
        const bool text = (bool)(x->p->token.kind == CP_JSON_TOKEN_STRING);
        if (!(text ? cp_json_pull_string(x->p) : cp_json_pull_skip(x->p))) {
            return false;
        }
        cp_hash_fnv1a_text(&member, text ? x->p->text : "");
        cp_hash_add(&members, member);
    }
    cp_hash_fnv1a_update(&name, (const unsigned char *)"\n", 1U);
    for (size_t i = 0U; i < sizeof members; ++i) {
        const unsigned char byte =
            (unsigned char)((members >> (8U * i)) & 0xFFU);
        cp_hash_fnv1a_update(&name, &byte, 1U);
    }
    cp_hash_add(sum, name);
    return (bool)!x->p->failed;
}

/* The members of a bus with an alias are in this group. A rule of the buses needs
 * them, and the sheets do not have them. The order and the spaces of the file say
 * nothing. */
static bool read_aliases(const Settings *x)
{
    const char *const words[3] = {"bus_aliases", NULL, NULL};
    uint64_t sum = 0U;
    bool any = false;
    char value[32];
    if (x->p->token.kind != CP_JSON_TOKEN_OBJECT_BEGIN) {
        return cp_json_pull_skip(x->p);
    }
    (void)cp_json_pull_object(x->p);
    while (cp_json_pull_member(x->p)) {
        any = true;
        if (!read_alias(x, &sum)) {
            return false;
        }
    }
    return (bool)(!x->p->failed && (!any || !cp_hash_format(value, sum)
                                    || add_setting(x, words, value)));
}

static bool read_schematic_group(const Settings *x)
{
    static const SettingGroup groups[] = {{"connection_grid_size", read_grid},
        {"bus_aliases", read_aliases}};
    return read_groups(x, groups, 2U);
}

bool cp_erc_settings(const char *text, size_t length, CpSnapshot *snapshot,
                     CpErcWork *work, CpError *error)
{
    static const SettingGroup groups[] = {{"erc", read_erc_group},
        {"schematic", read_schematic_group}};
    if (text == NULL || snapshot == NULL || work == NULL || error == NULL) {
        return false;
    }
    const Settings x = {&work->pull, snapshot};
    snapshot->setting_count = 0U;
    if (cp_json_pull_init(x.p, text, length) && read_groups(&x, groups, 2U)
        && cp_json_pull_finish(x.p)) {
        return true;
    }
    if (snapshot->overflow || x.p->limit) {
        return limit_error(error);
    }
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input",
        "rule_settings_malformed",
        "The project file has settings of the electrical rules check that Copperline cannot compare. A setting can hide a finding.",
        "Open Schematic Setup in KiCad 10, correct the settings of the electrical rules, and save the project.");
    return false;
}
