#include <string.h>
#include "board_drc.h"
#include "board_workspace.h"
#include "index_sort.h"
#include "text.h"

typedef struct {
    CpJsonPull *p;
    CpDrcWork *w;
    CpDrcReport *r;
    const CpDrcExpected *expected;
    CpError *error;
    /* The canary rule is named in the text of the current finding. */
    bool names_canary;
    bool names_classes;
    bool names_pairs;
} Drc;

static bool tool_error(CpError *error, const char *reason, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (error->status == CP_STATUS_OK) {
        cp_error_set(error, CP_STATUS_TOOL, "external_tool_failure", reason,
            message,
            "Run the check again. If the result is the same, open the board in KiCad and run the design rules check there.");
    }
    return false;
}

static bool limit_error(CpError *error)
{
    if (error->status == CP_STATUS_OK) {
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "limit_exceeded",
            "The report of the design rules check exceeds a documented budget.",
            "Read the limits in docs/board-proof.md.");
    }
    return false;
}

/* The bytes of the current token. A string has its quotes. */
static CpDrcText raw_text(const CpJsonPull *p)
{
    const CpDrcText text = {p->scanner.text + p->token.offset, p->token.length};
    return text;
}

/* A position or a text in the report can be longer than the decoded text of
 * the reader, but not contain a null character. */
static bool long_string(CpJsonPull *p)
{
    return (bool)(!p->failed
                  && ((p->token.kind == CP_JSON_TOKEN_STRING && !p->token.has_nul)
                      || cp_json_pull_fail(p)));
}

/* Checks */

const char *cp_drc_key(const CpDrcReport *report, size_t check)
{
    const size_t known = cp_drc_check_count();
    if (check < known) {
        return cp_drc_check_at(check)->key;
    }
    return check - known < report->new_count
        ? report->new_keys[check - known] : "";
}

static bool find_check(Drc *d, const char *key, size_t *check)
{
    const size_t known = cp_drc_check_count();
    *check = cp_drc_check_find(key);
    if (*check < known) {
        return true;
    }
    for (size_t i = 0U; i < d->r->new_count; ++i) {
        if (cp_text_is(key, d->r->new_keys[i])) {
            *check = known + i;
            return true;
        }
    }
    if (d->r->new_count == (size_t)CP_DRC_MAX_NEW_CHECKS) {
        return limit_error(d->error);
    }
    if (key[0] == '\0'
        || !cp_copy(d->r->new_keys[d->r->new_count], CP_DRC_KEY_CAP, key)) {
        return cp_json_pull_fail(d->p);
    }
    *check = known + d->r->new_count;
    d->r->new_count++;
    return true;
}

/* Objects */

static unsigned hex_value(char c)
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
    return 16U;
}

bool cp_drc_uuid(const char *text, unsigned char out[CP_DRC_ID_BYTES])
{
    size_t digits = 0U;
    size_t at = 0U;
    for (; at < 36U && text[at] != '\0'; ++at) {
        const bool dash = (bool)(at == 8U || at == 13U || at == 18U || at == 23U);
        const unsigned value = hex_value(text[at]);
        if (dash ? text[at] != '-' : value > 15U) {
            return false;
        }
        if (!dash) {
            const unsigned high = digits % 2U == 0U ? 0U : out[digits / 2U];
            out[digits / 2U] = (unsigned char)((high << 4U) | value);
            digits++;
        }
    }
    return (bool)(at == 36U && text[at] == '\0');
}

static bool is_nil(const unsigned char id[CP_DRC_ID_BYTES])
{
    unsigned all = 0U;
    for (size_t i = 0U; i < (size_t)CP_DRC_ID_BYTES; ++i) {
        all |= id[i];
    }
    return (bool)(all == 0U);
}

/* A UUID of a copied teardrop is not in the board of the user. */
static bool is_copy(const unsigned char id[CP_DRC_ID_BYTES])
{
    unsigned char copy[CP_DRC_ID_BYTES] = {0U};
    return (bool)(cp_drc_uuid(CP_DRC_COPY_UUID "0000-000000000000", copy)
                  && memcmp(id, copy, 8U) == 0);
}

static bool read_position(const Drc *d, CpDrcText *x, CpDrcText *y)
{
    unsigned seen = 0U;
    if (!cp_json_pull_object(d->p)) {
        return false;
    }
    while (cp_json_pull_member(d->p)) {
        const bool is_x = cp_text_is(d->p->text, "x");
        const bool is_y = cp_text_is(d->p->text, "y");
        if ((!is_x && !is_y) || !cp_json_pull_value(d->p)
            || !cp_json_pull_once(d->p, &seen, is_x ? 1U : 2U)
            || d->p->token.kind != CP_JSON_TOKEN_NUMBER) {
            return cp_json_pull_fail(d->p);
        }
        *(is_x ? x : y) = raw_text(d->p);
    }
    return (bool)(!d->p->failed && (seen == 3U || cp_json_pull_fail(d->p)));
}

typedef struct {
    CpDrcText text;
    CpDrcText x;
    CpDrcText y;
} ItemText;

static void add_hash(uint64_t *hash, CpDrcText text)
{
    static const unsigned char end = 0U;
    cp_hash_fnv1a_update(hash, (const unsigned char *)text.text, text.len);
    cp_hash_fnv1a_update(hash, &end, 1U);
}

static void hash_id(const ItemText *text, CpDrcItem *item)
{
    uint64_t hash = cp_board_hash_start();
    add_hash(&hash, text->text);
    add_hash(&hash, text->x);
    add_hash(&hash, text->y);
    for (size_t i = 0U; i < (size_t)CP_DRC_ID_BYTES; ++i) {
        item->id[i] = i < 8U ? (unsigned char)((hash >> (8U * i)) & 255U) : 0U;
    }
}

/* A board file has no UUID for a teardrop, so KiCad makes a new one each time
 * that it reads the file. */
static bool is_teardrop(CpDrcText text)
{
    static const char name[] = "\"Teardrop ";
    return (bool)(text.len >= sizeof name - 1U
                  && memcmp(text.text, name, sizeof name - 1U) == 0);
}

/* KiCad writes a zero UUID for an object that is not on the board. */
static bool read_uuid(const Drc *d, CpDrcItem *item)
{
    if (!cp_json_pull_string(d->p) || !cp_drc_uuid(d->p->text, item->id)) {
        return cp_json_pull_fail(d->p);
    }
    item->has_uuid = (bool)!is_nil(item->id);
    return true;
}

static bool read_item(const Drc *d, CpDrcFinding *finding)
{
    unsigned seen = 0U;
    ItemText text = {{NULL, 0U}, {NULL, 0U}, {NULL, 0U}};
    if (d->r->item_count == (size_t)CP_DRC_MAX_ITEMS) {
        return limit_error(d->error);
    }
    CpDrcItem *item = &d->r->items[d->r->item_count];
    item->has_uuid = false;
    if (!cp_json_pull_object(d->p)) {
        return false;
    }
    while (cp_json_pull_member(d->p)) {
        const bool uuid = cp_text_is(d->p->text, "uuid");
        const bool pos = cp_text_is(d->p->text, "pos");
        const bool name = cp_text_is(d->p->text, "description");
        const unsigned bit = uuid ? 1U : (pos ? 2U : 4U);
        if ((!uuid && !pos && !name) || !cp_json_pull_value(d->p)
            || !cp_json_pull_once(d->p, &seen, bit)) {
            return cp_json_pull_fail(d->p);
        }
        if (uuid ? !read_uuid(d, item)
                 : (pos ? !read_position(d, &text.x, &text.y)
                        : !long_string(d->p))) {
            return false;
        }
        text.text = name ? raw_text(d->p) : text.text;
    }
    if (d->p->failed || seen != 7U) {
        return cp_json_pull_fail(d->p);
    }
    if (!item->has_uuid || is_teardrop(text.text)) {
        hash_id(&text, item);
        item->has_uuid = false;
    }
    item->has_uuid = (bool)(item->has_uuid && !is_copy(item->id));
    if (finding->item_count == 0U) {
        finding->x = text.x;
        finding->y = text.y;
    }
    finding->item_count++;
    d->r->item_count++;
    return true;
}

static bool read_items(const Drc *d, CpDrcFinding *finding)
{
    if (!cp_json_pull_array(d->p)) {
        return false;
    }
    while (cp_json_pull_item(d->p)) {
        if (!read_item(d, finding)) {
            return false;
        }
    }
    return (bool)!d->p->failed;
}

static int item_order(const void *context, size_t left, size_t right)
{
    const CpDrcItem *items = (const CpDrcItem *)context;
    return memcmp(items[left].id, items[right].id, sizeof items[left].id);
}

/* KiCad gives the two objects of a finding in no defined order. */
static void sort_items(const Drc *d, const CpDrcFinding *finding)
{
    CpDrcItem *items = &d->r->items[finding->first_item];
    cp_index_order(d->w->order, finding->item_count, item_order, items);
    for (size_t i = 0U; i < finding->item_count; ++i) {
        d->w->items[i] = items[d->w->order[i]];
    }
    for (size_t i = 0U; i < finding->item_count; ++i) {
        items[i] = d->w->items[i];
    }
}

/* The texts of the canary footprint have the same UUID, but for the last byte. */
static bool has_canary(const CpDrcReport *report, const CpDrcFinding *finding)
{
    unsigned char canary[CP_DRC_ID_BYTES] = {0U};
    bool found = false;
    const bool valid = cp_drc_uuid(CP_DRC_CANARY_UUID, canary);
    for (size_t i = 0U; valid && i < finding->item_count; ++i) {
        const CpDrcItem *item = &report->items[finding->first_item + i];
        found = (bool)(found
                       || (item->has_uuid
                           && memcmp(item->id, canary, sizeof canary - 1U) == 0));
    }
    return found;
}

/* Findings */

typedef enum {
    MEMBER_NONE = 0,
    MEMBER_TYPE = 1,
    MEMBER_SEVERITY = 2,
    MEMBER_ITEMS = 4,
    MEMBER_TEXT = 8,
    MEMBER_REQUIRED = 15,
    MEMBER_EXCLUDED = 16,
    MEMBER_COMMENT = 32
} Member;

typedef struct {
    const char *name;
    unsigned member;
} MemberName;

static unsigned find_member(const MemberName *names, size_t count,
                            const char *name)
{
    for (size_t i = 0U; i < count; ++i) {
        if (cp_text_is(name, names[i].name)) {
            return names[i].member;
        }
    }
    return (unsigned)MEMBER_NONE;
}

static bool read_severity(const Drc *d, CpDrcFinding *finding)
{
    if (!cp_json_pull_string(d->p)) {
        return false;
    }
    finding->severity = cp_text_is(d->p->text, "error")
        ? CP_DRC_ERROR : CP_DRC_WARNING;
    return (bool)(finding->severity == CP_DRC_ERROR
                  || cp_text_is(d->p->text, "warning")
                  || cp_json_pull_fail(d->p));
}

static bool read_description(Drc *d, CpDrcFinding *finding)
{
    if (!long_string(d->p)) {
        return false;
    }
    finding->description = raw_text(d->p);
    d->names_canary = (bool)(strstr(d->p->text, "rule '" CP_DRC_CANARY_NAME "'")
                             != NULL);
    d->names_classes = (bool)(strstr(d->p->text, "rule '" CP_DRC_CLASSES_NAME "'")
                              != NULL);
    d->names_pairs = (bool)(strstr(d->p->text, "rule '" CP_DRC_PAIRS_NAME "'") != NULL);
    return true;
}

static bool read_member(Drc *d, unsigned member, CpDrcFinding *finding)
{
    switch (member) {
    case MEMBER_TYPE:
        return (bool)(cp_json_pull_string(d->p)
                      && find_check(d, d->p->text, &finding->check));
    case MEMBER_SEVERITY:
        return read_severity(d, finding);
    case MEMBER_ITEMS:
        return read_items(d, finding);
    case MEMBER_TEXT:
        return read_description(d, finding);
    case MEMBER_EXCLUDED:
        return cp_json_pull_boolean(d->p, &finding->excluded);
    case MEMBER_COMMENT:
        finding->comment = raw_text(d->p);
        return long_string(d->p);
    default:
        return cp_json_pull_fail(d->p);
    }
}

static void finish_finding(const Drc *d, CpDrcFinding *finding, bool parity)
{
    CpDrcReport *report = d->r;
    sort_items(d, finding);
    finding->canary = has_canary(report, finding);
    if (finding->canary) {
        const char *key = cp_drc_key(report, finding->check);
        report->rule_fired = (bool)(report->rule_fired
            || (d->names_canary && cp_text_is(key, "assertion_failure")));
        report->parity_fired = (bool)(report->parity_fired
            || (parity && cp_text_is(key, "extra_footprint")));
    } else if ((d->names_classes || d->names_pairs)
               && cp_text_is(cp_drc_key(report, finding->check), "assertion_failure")) {
        report->classes_fired = (bool)(report->classes_fired || d->names_classes);
        report->pairs_fired = (bool)(report->pairs_fired || d->names_pairs);
        finding->canary = true;
    }
    report->listed[finding->check]++;
    report->count++;
}

static bool read_finding(Drc *d, bool parity)
{
    static const CpDrcFinding none = {0};
    static const MemberName names[] = {
        {"type", MEMBER_TYPE}, {"severity", MEMBER_SEVERITY},
        {"items", MEMBER_ITEMS}, {"description", MEMBER_TEXT},
        {"excluded", MEMBER_EXCLUDED}, {"comment", MEMBER_COMMENT}};
    unsigned seen = 0U;
    if (d->r->count == (size_t)CP_DRC_MAX_FINDINGS) {
        return limit_error(d->error);
    }
    CpDrcFinding *finding = &d->r->findings[d->r->count];
    *finding = none;
    finding->first_item = d->r->item_count;
    d->names_canary = false;
    d->names_classes = false;
    d->names_pairs = false;
    if (!cp_json_pull_object(d->p)) {
        return false;
    }
    while (cp_json_pull_member(d->p)) {
        const unsigned member = find_member(names, sizeof names / sizeof names[0],
                                            d->p->text);
        if (!cp_json_pull_value(d->p)
            || !cp_json_pull_once(d->p, &seen, member)
            || !read_member(d, member, finding)) {
            return false;
        }
    }
    if (d->p->failed || (seen & (unsigned)MEMBER_REQUIRED)
                            != (unsigned)MEMBER_REQUIRED) {
        return cp_json_pull_fail(d->p);
    }
    finish_finding(d, finding, parity);
    return true;
}

static bool read_findings(Drc *d, bool parity)
{
    if (!cp_json_pull_array(d->p)) {
        return false;
    }
    while (cp_json_pull_item(d->p)) {
        if (!read_finding(d, parity)) {
            return false;
        }
    }
    return (bool)!d->p->failed;
}

/* Header */

static bool read_ignored_check(Drc *d)
{
    unsigned seen = 0U;
    if (!cp_json_pull_object(d->p)) {
        return false;
    }
    while (cp_json_pull_member(d->p)) {
        size_t check = 0U;
        const bool key = cp_text_is(d->p->text, "key");
        if (!key && !cp_text_is(d->p->text, "description")) {
            return cp_json_pull_fail(d->p);
        }
        if (!cp_json_pull_value(d->p)
            || !cp_json_pull_once(d->p, &seen, key ? 1U : 2U)
            || !cp_json_pull_string(d->p)
            || (key && !find_check(d, d->p->text, &check))) {
            return false;
        }
        d->r->ignored[check] = (bool)(key || d->r->ignored[check]);
    }
    return (bool)(!d->p->failed
                  && ((seen & 1U) != 0U || cp_json_pull_fail(d->p)));
}

static bool read_ignored(Drc *d)
{
    if (!cp_json_pull_array(d->p)) {
        return false;
    }
    while (cp_json_pull_item(d->p)) {
        if (!read_ignored_check(d)) {
            return false;
        }
    }
    return (bool)!d->p->failed;
}

/* The check runs with all severities. A report with fewer is partial. */
static bool read_severities(const Drc *d)
{
    static const char *const names[] = {"error", "warning", "exclusion"};
    unsigned seen = 0U;
    if (!cp_json_pull_array(d->p)) {
        return false;
    }
    while (cp_json_pull_item(d->p)) {
        if (!cp_json_pull_string(d->p)) {
            return false;
        }
        for (unsigned i = 0U; i < 3U; ++i) {
            seen |= cp_text_is(d->p->text, names[i]) ? 1U << i : 0U;
        }
    }
    if (!d->p->failed && seen != 7U) {
        return tool_error(d->error, "drc_partial",
            "The report of KiCad does not have all severities and exclusions.");
    }
    return (bool)!d->p->failed;
}

static bool read_fixed(const Drc *d, const char *expected, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *message)
{
    if (!cp_json_pull_string(d->p)) {
        return false;
    }
    return cp_text_is(d->p->text, expected)
        ? true : tool_error(d->error, reason, message);
}

typedef enum {
    HEAD_SCHEMA = 1,
    HEAD_UNITS = 2,
    HEAD_VERSION = 4,
    HEAD_SOURCE = 8,
    HEAD_SEVERITIES = 16,
    HEAD_IGNORED = 32,
    HEAD_RULES = 64,
    HEAD_NETS = 128,
    HEAD_PARITY = 256,
    HEAD_REQUIRED = 511,
    HEAD_DATE = 512
} Head;

static bool read_head(Drc *d, unsigned member)
{
    switch (member) {
    case HEAD_SCHEMA:
        return read_fixed(d, "https://schemas.kicad.org/drc.v1.json",
            "drc_schema", "The report of KiCad has a schema that Copperline does not know.");
    case HEAD_UNITS:
        return read_fixed(d, "mm", "drc_schema",
            "The report of KiCad does not use millimetres.");
    case HEAD_VERSION:
        return read_fixed(d, d->expected->version, "drc_other_release",
            "The report was not written by the selected KiCad release.");
    case HEAD_SOURCE:
        return read_fixed(d, d->expected->source, "drc_other_source",
            "The report of KiCad names another board.");
    case HEAD_SEVERITIES:
        return read_severities(d);
    case HEAD_IGNORED:
        return read_ignored(d);
    case HEAD_RULES:
    case HEAD_NETS:
    case HEAD_PARITY:
        return read_findings(d, (bool)(member == (unsigned)HEAD_PARITY));
    case HEAD_DATE:
        return cp_json_pull_string(d->p);
    default:
        /* A member that the reader does not know can be a list of defects. */
        return tool_error(d->error, "drc_schema",
            "The report of KiCad has a part that Copperline does not know.");
    }
}

static bool read_document(Drc *d)
{
    static const MemberName names[] = {
        {"$schema", HEAD_SCHEMA}, {"coordinate_units", HEAD_UNITS},
        {"kicad_version", HEAD_VERSION}, {"source", HEAD_SOURCE},
        {"included_severities", HEAD_SEVERITIES}, {"ignored_checks", HEAD_IGNORED},
        {"violations", HEAD_RULES}, {"unconnected_items", HEAD_NETS},
        {"schematic_parity", HEAD_PARITY}, {"date", HEAD_DATE}};
    unsigned seen = 0U;
    if (!cp_json_pull_object(d->p)) {
        return false;
    }
    while (cp_json_pull_member(d->p)) {
        const unsigned member = find_member(names, sizeof names / sizeof names[0],
                                            d->p->text);
        if (!cp_json_pull_value(d->p)
            || !cp_json_pull_once(d->p, &seen, member)
            || !read_head(d, member)) {
            return false;
        }
    }
    return (bool)(!d->p->failed
                  && ((seen & (unsigned)HEAD_REQUIRED) == (unsigned)HEAD_REQUIRED
                      || cp_json_pull_fail(d->p))
                  && cp_json_pull_finish(d->p));
}

/* The findings and the objects get their values when they are read. */
static void clear_report(CpDrcReport *report)
{
    report->count = 0U;
    report->item_count = 0U;
    report->new_count = 0U;
    report->rule_fired = false;
    report->classes_fired = false;
    report->pairs_fired = false;
    report->parity_fired = false;
    for (size_t i = 0U; i < (size_t)CP_DRC_MAX_CHECKS; ++i) {
        report->listed[i] = 0U;
        report->ignored[i] = false;
    }
}

bool cp_drc_read(const char *text, size_t length, const CpDrcExpected *expected,
                 CpDrcReport *report, CpDrcWork *work, CpError *error)
{
    cp_error_clear(error);
    clear_report(report);
    Drc d = {&work->pull, work, report, expected, error, false, false, false};
    if (cp_json_pull_init(d.p, text, length) && read_document(&d)) {
        return true;
    }
    return d.p->limit
        ? limit_error(error)
        : tool_error(error, "drc_invalid",
            "KiCad did not write a complete report of the design rules check.");
}

/* Use */

bool cp_drc_cut(const CpDrcReport *report, size_t check)
{
    return (bool)(report->listed[check] >= cp_drc_limit(check));
}

bool cp_drc_blocks(const CpDrcFinding *finding)
{
    return (bool)(!finding->canary
                  && (finding->severity == CP_DRC_ERROR || finding->excluded
                      || cp_drc_mandatory(finding->check)));
}

static int order_text(CpDrcText left, CpDrcText right)
{
    const size_t shared = left.len < right.len ? left.len : right.len;
    const int order = shared == 0U ? 0 : memcmp(left.text, right.text, shared);
    if (order != 0 || left.len == right.len) {
        return order;
    }
    return left.len < right.len ? -1 : 1;
}

int cp_drc_text_order(const CpDrcFinding *left, const CpDrcFinding *right)
{
    return order_text(left->description, right->description);
}

/* The next object with another UUID, or the number of the objects. A zone and the
 * copy of its filled area count as one object. */
static size_t next_item(const CpDrcReport *report, const CpDrcFinding *finding,
                        size_t at)
{
    const CpDrcItem *items = &report->items[finding->first_item];
    size_t next = at + 1U;
    while (next < finding->item_count
           && memcmp(items[at].id, items[next].id, sizeof items[at].id) == 0) {
        next++;
    }
    return next;
}

int cp_drc_order(const CpDrcReport *left_report, const CpDrcFinding *left,
                 const CpDrcReport *right_report, const CpDrcFinding *right)
{
    const int key = strcmp(cp_drc_key(left_report, left->check),
                           cp_drc_key(right_report, right->check));
    if (key != 0) {
        return key;
    }
    size_t i = 0U;
    size_t k = 0U;
    while (i < left->item_count && k < right->item_count) {
        const CpDrcItem *a = &left_report->items[left->first_item + i];
        const CpDrcItem *b = &right_report->items[right->first_item + k];
        const int order = memcmp(a->id, b->id, sizeof a->id);
        if (order != 0) {
            return order;
        }
        i = next_item(left_report, left, i);
        k = next_item(right_report, right, k);
    }
    if (i < left->item_count || k < right->item_count) {
        return k < right->item_count ? -1 : 1;
    }
    return left->item_count == 0U ? cp_drc_text_order(left, right) : 0;
}
