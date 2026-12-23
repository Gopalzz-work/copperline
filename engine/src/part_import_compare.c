#include "part_import.h"
#include "text.h"

/* Comparison of the converted part with a completed record. The record is
 * never changed. Each difference is a conflict for a reviewer. */

static void differs(CpImportFindings *findings, const char *code,
                    const char *subject, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_import_note(findings, CP_IMPORT_FINDING_CONFLICT, code, subject, message);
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

static void compare_pins(const CpImportPins *pins, const CpPartRecord *record,
                         CpImportComparison *out, CpImportFindings *findings)
{
    for (size_t i = 0U; i < pins->count; ++i) {
        const CpImportPin *pin = &pins->items[i];
        const CpPartPin *known = record_pin(record, pin->number);
        if (pin->number[0] == '\0' || pin->function[0] == '\0'
            || pin->type == CP_PIN_TYPE_NONE) {
            out->not_compared++;
        } else if (known == NULL) {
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
    }
    for (size_t i = 0U; i < record->pin_count; ++i) {
        const char *number = record->pins[i].number;
        if (pins->count > 0U && !part_has_pin(pins, number)) {
            differs(findings, "reviewed_pin_differs", number,
                    "Only the reviewed record has this pin.");
        }
    }
}

static char small(char c)
{
    return (char)(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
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

/* A supplier row without a condition agrees with each condition of the same
 * parameter that has the same limits. */
static void compare_rating(const CpImportRating *stated,
                           const CpPartRatings *known, CpImportComparison *out,
                           CpImportFindings *findings)
{
    bool named = false;
    if (stated->parameter[0] == '\0'
        || (!stated->has_min && !stated->has_max)) {
        out->not_compared++;
        return;
    }
    for (size_t i = 0U; i < known->count; ++i) {
        const CpPartRating *item = &known->items[i];
        if (!same_words(stated->parameter, item->parameter)
            || (stated->conditions[0] != '\0'
                && !same_words(stated->conditions, item->conditions))) {
            continue;
        }
        named = true;
        if (same_rating(stated, item)) {
            out->ratings++;
            return;
        }
    }
    differs(findings, "reviewed_rating_differs", stated->parameter,
            named ? "The reviewed record gives other limits for this parameter."
                  : "The reviewed record does not have this parameter and condition.");
}

static bool names_rating(const CpImportRatings *stated,
                         const CpPartRating *known)
{
    for (size_t i = 0U; i < stated->count; ++i) {
        if (same_words(stated->items[i].parameter, known->parameter)) {
            return true;
        }
    }
    return false;
}

static void compare_ratings(const CpImportRatings *stated,
                            const CpPartRatings *known, CpImportComparison *out,
                            CpImportFindings *findings)
{
    for (size_t i = 0U; i < stated->count; ++i) {
        compare_rating(&stated->items[i], known, out, findings);
    }
    for (size_t i = 0U; i < known->count; ++i) {
        out->not_compared += names_rating(stated, &known->items[i]) ? 0U : 1U;
    }
}

/* The response does not say which side of the body is the length. */
static bool same_body(const int64_t left[2], const int64_t right[2])
{
    return (bool)((left[0] == right[0] && left[1] == right[1])
                  || (left[0] == right[1] && left[1] == right[0]));
}

static void compare_package(const CpImportPackage *stated,
                            const CpPartPackage *known, CpImportFindings *findings)
{
    if (stated->has_terminals && stated->terminals != known->terminals) {
        differs(findings, "reviewed_package_differs", "terminal_count",
                "The reviewed record gives another terminal count.");
    }
    if (stated->has_pitch && known->has_pitch
        && stated->pitch != known->pitch) {
        differs(findings, "reviewed_package_differs", "pitch_mm",
                "The reviewed record gives another pitch.");
    }
    if (stated->has_body && known->has_body
        && !same_body(stated->body, known->body)) {
        differs(findings, "reviewed_package_differs", "body_mm",
                "The reviewed record gives another body size.");
    }
}

static void compare_document(const CpImportStatement *statement,
                             const CpPartRecord *record,
                             CpImportComparison *out, CpImportFindings *findings)
{
    bool revision = (bool)(statement->revision[0] != '\0');
    bool hash = (bool)(statement->sha256[0] != '\0');
    out->document = (bool)(revision && hash);
    if (!out->document) {
        cp_import_note(findings, CP_IMPORT_FINDING_MISSING, "document_not_stated",
            "document",
            "The request does not state the revision and the hash of the manufacturer document.");
    }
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
    compare_package(&part->package, &record->package, findings);
    /* Agreement needs each reviewed pin, a rating and the document. */
    bool content = (bool)(comparison->pins > 0U
                          && comparison->pins == record->pin_count
                          && comparison->ratings > 0U && comparison->document);
    if (findings->conflicts > before) {
        comparison->status = CP_COMPARE_DIFFERS;
    } else {
        comparison->status = content ? CP_COMPARE_AGREES : CP_COMPARE_PARTIAL;
    }
}
