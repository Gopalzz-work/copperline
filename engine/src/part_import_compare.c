#include "part_import.h"
#include "text.h"

/* Comparison of the converted part with a completed record. The record is
 * never changed. Each difference is a conflict for a reviewer. The record agrees
 * only when nothing in it stays without a comparison. */

static void differs(CpImportFindings *findings, const char *code,
                    const char *subject, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_import_note(findings, CP_IMPORT_FINDING_CONFLICT, code, subject, message);
}

/* Names of pins */

static bool plain(char c)
{
    return (bool)((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z')
                  || (c >= 'A' && c <= 'Z'));
}

static bool digit(char c)
{
    return (bool)(c >= '0' && c <= '9');
}

static char small(char c)
{
    return (char)(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
}

/* True for a separator between two letters or digits. A sign at the end of a
 * name, such as IN1-, is not a separator. */
static bool joint(const char *text, size_t at)
{
    char c = text[at];
    return (bool)(at > 0U && (c == '_' || c == '-' || c == '/' || c == ' ')
                  && plain(text[at - 1U]) && plain(text[at + 1U]));
}

/* Between two digits a separator is a part of the name: P1_1 is not P11. */
static bool needed(const char *text, size_t at)
{
    return (bool)(joint(text, at) && digit(text[at - 1U])
                  && digit(text[at + 1U]));
}

size_t cp_import_match_name(const char *text, const char *word)
{
    size_t i = 0U;
    size_t k = 0U;
    if (text == NULL || word == NULL) {
        return 0U;
    }
    while (word[k] != '\0') {
        bool left = joint(text, i);
        bool right = joint(word, k);
        if (left != right && (needed(text, i) || needed(word, k))) {
            return 0U;
        }
        if (!left && !right && small(text[i]) != small(word[k])) {
            return 0U;
        }
        i += left || !right ? 1U : 0U;
        k += right || !left ? 1U : 0U;
    }
    return text[i] == '\0' || joint(text, i) ? i : 0U;
}

bool cp_import_type_covers(CpPinType stated, CpPinType exact)
{
    if (stated == CP_PIN_INPUT) {
        return (bool)(exact == CP_PIN_POWER_IN);
    }
    return (bool)(stated == CP_PIN_OUTPUT
                  && (exact == CP_PIN_POWER_OUT || exact == CP_PIN_TRI_STATE
                      || exact == CP_PIN_OPEN_COLLECTOR
                      || exact == CP_PIN_OPEN_EMITTER));
}

static const CpPartPin *record_pin(const CpPartRecord *record,
                                   const char *number)
{
    for (size_t i = 0U; i < record->pin_count; ++i) {
        if (cp_text_is(record->pins[i].number, number)) {
            return &record->pins[i];
        }
    }
    return NULL;
}

static bool part_has_pin(const CpImportPins *pins, const char *number) // NOLINT(bugprone-easily-swappable-parameters)
{
    for (size_t i = 0U; i < pins->count; ++i) {
        if (cp_text_is(pins->items[i].number, number)) {
            return true;
        }
    }
    return false;
}

/* Return true when the row of the response is usable. */
static bool compare_pin(const CpImportPin *pin, const CpPartRecord *record,
                        CpImportComparison *out, CpImportFindings *findings)
{
    const CpPartPin *known = record_pin(record, pin->number);
    if (pin->number[0] == '\0' || pin->function[0] == '\0'
        || pin->type == CP_PIN_TYPE_NONE) {
        return false;
    }
    if (known == NULL) {
        differs(findings, "reviewed_pin_differs", pin->number,
                "The reviewed record does not have this pin.");
    } else if (!cp_part_pin_accepts(known, pin->function)) {
        differs(findings, "reviewed_pin_differs", pin->number,
                "The reviewed record gives this pin another function.");
    } else if (known->type != pin->type) {
        differs(findings, "reviewed_pin_differs", pin->number,
                "The reviewed record gives this pin another electrical type.");
    } else {
        out->pins++;
    }
    return true;
}

static void compare_pins(const CpImportPins *pins, const CpPartRecord *record,
                         CpImportComparison *out, CpImportFindings *findings)
{
    for (size_t i = 0U; i < pins->count; ++i) {
        out->not_compared += compare_pin(&pins->items[i], record, out, findings)
            ? 0U : 1U;
    }
    if (pins->count == 0U) {
        out->not_compared += record->pin_count;
        return;
    }
    for (size_t i = 0U; i < record->pin_count; ++i) {
        const char *number = record->pins[i].number;
        if (!part_has_pin(pins, number)) {
            differs(findings, "reviewed_pin_differs", number,
                    "Only the reviewed record has this pin.");
        }
    }
}

/* Compare as the record check does: without the case of ASCII letters. */
static bool same_words(const char *left, const char *right)
{
    size_t i = 0U;
    while (left[i] != '\0' && small(left[i]) == small(right[i])) {
        i++;
    }
    return (bool)(left[i] == '\0' && right[i] == '\0');
}

static bool same_limit(bool has, int64_t value, CpUnit unit, bool known, // NOLINT(bugprone-easily-swappable-parameters)
                       const CpQuantity *limit)
{
    const CpQuantity stated = {value, unit};
    int order = 1;
    if (has != known) {
        return false;
    }
    return (bool)(!has || (cp_quantity_compare(&stated, limit, &order)
                           && order == 0));
}

static bool same_rating(const CpImportRating *stated, const CpPartRating *known)
{
    return (bool)(same_limit(stated->has_min, stated->min, stated->unit,
                             known->has_min, &known->min)
                  && same_limit(stated->has_max, stated->max, stated->unit,
                                known->has_max, &known->max));
}

typedef enum {
    MATCH_NONE = 0,
    MATCH_PARAMETER = 1,
    MATCH_CONDITION = 2
} RatingMatch;

static RatingMatch rating_match(const CpImportRating *stated,
                                const CpPartRating *known)
{
    if (stated->parameter[0] == '\0'
        || !same_words(stated->parameter, known->parameter)) {
        return MATCH_NONE;
    }
    return stated->conditions[0] != '\0'
            && same_words(stated->conditions, known->conditions)
        ? MATCH_CONDITION : MATCH_PARAMETER;
}

static bool has_limit(const CpImportRating *stated)
{
    return (bool)(stated->has_min || stated->has_max);
}

/* True when a usable row has the parameter and the condition of the record. */
static bool rating_compared(const CpImportRatings *stated,
                            const CpPartRating *known)
{
    for (size_t i = 0U; i < stated->count; ++i) {
        const CpImportRating *row = &stated->items[i];
        if (has_limit(row) && rating_match(row, known) == MATCH_CONDITION) {
            return true;
        }
    }
    return false;
}

typedef struct {
    bool named; /* The record has the parameter and the condition. */
    bool equal; /* One of these statements has the same limits. */
    bool open;  /* One of these statements has no other usable row. */
} RatingResult;

/* A row without a condition can belong to each statement of its parameter. */
static RatingResult find_rating(const CpImportRatings *rows,
                                const CpImportRating *row,
                                const CpPartRatings *known)
{
    RatingResult result = {false, false, false};
    bool any = (bool)(row->conditions[0] == '\0');
    for (size_t i = 0U; i < known->count; ++i) {
        const CpPartRating *item = &known->items[i];
        RatingMatch match = rating_match(row, item);
        if (match == MATCH_CONDITION || (any && match != MATCH_NONE)) {
            result.named = true;
            result.equal = (bool)(result.equal || same_rating(row, item));
            result.open = (bool)(result.open || !rating_compared(rows, item));
        }
    }
    return result;
}

/* A row without a condition cannot confirm a limit, because the limit can
 * belong to another condition. It can only show that no limit agrees. */
static void compare_rating(const CpImportRatings *rows,
                           const CpImportRating *row,
                           const CpPartRatings *known, CpImportComparison *out,
                           CpImportFindings *findings)
{
    const RatingResult result = find_rating(rows, row, known);
    bool usable = (bool)(row->parameter[0] != '\0' && has_limit(row));
    if (usable && !result.equal) {
        differs(findings, "reviewed_rating_differs", row->parameter,
                result.named
                    ? "The reviewed record gives other limits for this parameter."
                    : "The reviewed record does not have this parameter and condition.");
    } else if (usable && row->conditions[0] != '\0') {
        out->ratings++;
    } else {
        /* An open statement of the record is counted there. */
        out->not_compared += result.open ? 0U : 1U;
    }
}

static void compare_ratings(const CpImportRatings *stated,
                            const CpPartRatings *known, CpImportComparison *out,
                            CpImportFindings *findings)
{
    for (size_t i = 0U; i < stated->count; ++i) {
        compare_rating(stated, &stated->items[i], known, out, findings);
    }
    for (size_t i = 0U; i < known->count; ++i) {
        out->not_compared += rating_compared(stated, &known->items[i]) ? 0U : 1U;
    }
}

/* The response does not say which side of the body is the length. */
static bool same_body(const int64_t left[2], const int64_t right[2])
{
    return (bool)((left[0] == right[0] && left[1] == right[1])
                  || (left[0] == right[1] && left[1] == right[0]));
}

/* A package can count its leads without the exposed pads. */
static bool same_leads(unsigned leads, const CpPartRecord *record)
{
    unsigned pads = 0U;
    for (size_t i = 0U; i < record->pin_count; ++i) {
        pads += record->pins[i].exposed_pad ? 1U : 0U;
    }
    return (bool)(leads == record->package.terminals
                  || leads + pads == record->package.terminals);
}

typedef struct {
    const char *name;
    const char *message;
    bool known;
    bool stated;
    bool same;
} PackageItem;

static void compare_package(const CpImportPackage *stated,
                            const CpPartRecord *record,
                            CpImportComparison *out, CpImportFindings *findings)
{
    const CpPartPackage *known = &record->package;
    const PackageItem items[] = {
        {"name", "The reviewed record gives another package name.", true,
         (bool)(stated->name[0] != '\0'),
         cp_import_same_package(stated->name, known->name)},
        {"terminal_count", "The reviewed record gives another terminal count.",
         true, stated->has_leads, same_leads(stated->leads, record)},
        {"pitch_mm", "The reviewed record gives another pitch.",
         known->has_pitch, stated->has_pitch,
         (bool)(stated->pitch == known->pitch)},
        {"body_mm", "The reviewed record gives another body size.",
         known->has_body, stated->has_body,
         same_body(stated->body, known->body)}};
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        if (!items[i].known) {
            continue;
        }
        if (!items[i].stated) {
            out->not_compared++;
        } else if (!items[i].same) {
            differs(findings, "reviewed_package_differs", items[i].name,
                    items[i].message);
        }
    }
}

static void compare_document(const CpImportStatement *statement,
                             const CpPartRecord *record,
                             CpImportComparison *out, CpImportFindings *findings)
{
    bool revision = (bool)(statement->revision[0] != '\0');
    bool hash = (bool)(statement->sha256[0] != '\0');
    out->document = (bool)(revision && hash);
    out->not_compared += (revision ? 0U : 1U) + (hash ? 0U : 1U);
    if (revision && !cp_text_is(statement->revision, record->source_revision)) {
        differs(findings, "reviewed_document_differs", "revision",
                "The reviewed record uses another revision of the document.");
    }
    if (hash && !cp_text_is(statement->sha256, record->source_sha256)) {
        differs(findings, "reviewed_document_differs", "sha256",
                "The reviewed record uses another file of the document.");
    }
}

void cp_import_compare(const CpImportStatement *statement,
                       const CpImportPart *part, const CpPartRecord *record,
                       CpImportComparison *comparison, CpImportFindings *findings)
{
    if (statement == NULL || part == NULL || record == NULL
        || comparison == NULL || findings == NULL) {
        return;
    }
    size_t before = findings->conflicts;
    cp_zero_bytes(comparison, sizeof *comparison);
    if (!cp_copy(comparison->content_hash, sizeof comparison->content_hash,
                 record->content_hash)
        || !cp_text_is(statement->manufacturer, record->manufacturer)
        || !cp_text_is(statement->part_number, record->orderable_id)) {
        differs(findings, "reviewed_identity_differs", "part_number",
                "The reviewed record describes another part.");
    }
    compare_document(statement, record, comparison, findings);
    compare_pins(&part->pins, record, comparison, findings);
    compare_ratings(&part->recommended, &record->recommended, comparison,
                    findings);
    compare_ratings(&part->absolute_maximum, &record->absolute_maximum,
                    comparison, findings);
    compare_package(&part->package, record, comparison, findings);
    bool content = (bool)(comparison->pins > 0U
                          && comparison->not_compared == 0U);
    if (findings->conflicts > before) {
        comparison->status = CP_COMPARE_DIFFERS;
    } else {
        comparison->status = content ? CP_COMPARE_AGREES : CP_COMPARE_PARTIAL;
    }
}
