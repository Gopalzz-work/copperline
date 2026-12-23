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
