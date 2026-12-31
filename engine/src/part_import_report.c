#include "part_import_report.h"
#include "json_write.h"
#include "text.h"

/* The draft record and the report of one import. */

/* Draft */

static void write_present(CpJsonWriter *w, const char *key, const char *value) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (value[0] != '\0') {
        cp_json_write_text(w, key, value);
    }
}

/* The locator keeps the origin of the draft with the record. */
static bool origin_text(const CpPartImport *import, char *out, size_t cap)
{
    const CpImportStatement *statement = &import->statement;
    CpText text;
    cp_text_init(&text, out, cap);
    cp_text_add(&text, "datasheets.md component ");
    cp_text_add(&text, import->part.uuid[0] == '\0' ? "not stated"
                                                    : import->part.uuid);
    if (import->part.revision[0] != '\0') {
        cp_text_add(&text, " revision ");
        cp_text_add(&text, import->part.revision);
    }
    cp_text_add(&text, ", retrieved ");
    cp_text_add(&text, statement->retrieved);
    cp_text_add(&text, ", response ");
    cp_text_add(&text, import->response_hash);
    if (statement->locator[0] != '\0') {
        cp_text_add(&text, "; document ");
        cp_text_add(&text, statement->locator);
    }
    return (bool)!text.failed;
}

static void draft_package(CpJsonWriter *w, const CpImportPackage *package)
{
    cp_json_write_object(w, "package");
    write_present(w, "name", package->name);
    if (package->has_terminals) {
        cp_json_write_uint(w, "terminal_count",
                           (unsigned long long)package->terminals);
    }
    if (package->has_pitch) {
        cp_json_write_micro(w, "pitch_mm", package->pitch);
    }
    if (package->has_body) {
        cp_json_write_array(w, "body_mm");
        cp_json_write_micro(w, NULL, package->body[0]);
        cp_json_write_micro(w, NULL, package->body[1]);
        cp_json_write_end(w);
    }
    write_present(w, "evidence", package->evidence);
    cp_json_write_end(w);
}

static void draft_pins(CpJsonWriter *w, const CpImportPins *pins)
{
    if (pins->count == 0U) {
        return;
    }
    cp_json_write_array(w, "pins");
    for (size_t i = 0U; i < pins->count; ++i) {
        const CpImportPin *pin = &pins->items[i];
        cp_json_write_object(w, NULL);
        write_present(w, "number", pin->number);
        write_present(w, "function", pin->function);
        if (pin->type != CP_PIN_TYPE_NONE) {
            cp_json_write_text(w, "type", cp_pin_type_name(pin->type));
            cp_json_write_bool(w, "no_connect",
                (bool)(pin->type == CP_PIN_NO_CONNECT
                       || pin->type == CP_PIN_FREE));
        }
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void draft_ratings(CpJsonWriter *w, const char *key,
                          const CpImportRatings *ratings)
{
    if (ratings->count == 0U) {
        return;
    }
    cp_json_write_array(w, key);
    for (size_t i = 0U; i < ratings->count; ++i) {
        const CpImportRating *rating = &ratings->items[i];
        cp_json_write_object(w, NULL);
        write_present(w, "parameter", rating->parameter);
        write_present(w, "conditions", rating->conditions);
        if (rating->has_min) {
            cp_json_write_micro(w, "min", rating->min);
        }
        if (rating->has_max) {
            cp_json_write_micro(w, "max", rating->max);
        }
        if (rating->unit != CP_UNIT_NONE) {
            cp_json_write_text(w, "unit", cp_unit_name(rating->unit));
        }
        write_present(w, "evidence", rating->evidence);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

bool cp_part_import_draft_write(const CpPartImport *import, CpSink *sink)
{
    char origin[CP_PART_TEXT_CAP];
    if (import == NULL || sink == NULL
        || !origin_text(import, origin, sizeof origin)) {
        return false;
    }
    const CpImportStatement *statement = &import->statement;
    CpJsonWriter w;
    cp_json_write_init_sink(&w, sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", "copperline.part.v1");
    cp_json_write_text(&w, "manufacturer", statement->manufacturer);
    cp_json_write_text(&w, "orderable_id", statement->part_number);
    cp_json_write_object(&w, "source");
    write_present(&w, "title", statement->title);
    cp_json_write_text(&w, "locator", origin);
    write_present(&w, "revision", statement->revision);
    write_present(&w, "sha256", statement->sha256);
    cp_json_write_end(&w);
    draft_package(&w, &import->part.package);
    write_present(&w, "pin_evidence", import->part.pin_evidence);
    draft_pins(&w, &import->part.pins);
    cp_json_write_object(&w, "ratings");
    draft_ratings(&w, "recommended", &import->part.recommended);
    draft_ratings(&w, "absolute_maximum", &import->part.absolute_maximum);
    cp_json_write_end(&w);
    cp_json_write_end(&w);
    return cp_json_write_finish(&w);
}

/* Report */

typedef struct {
    const char *code;
    const char *message;
} Note;

static const Note review_notes[] = {
    {"libraries", "State the KiCad version of the reviewed libraries."},
    {"symbols", "State the stock symbols. A symbol of the service is not manufacturer evidence."},
    {"footprint", "State the stock footprint. A footprint of the service is not manufacturer evidence."},
    {"model", "State the simulation model or why there is none."},
    {"alternate_packages", "State the pin tables of the other packages, or an empty list."},
    {"package.numbering", "State the direction of the pin numbers from the package drawing."},
    {"pins[].unit", "State the symbol unit of each pin."},
    {"pins[].polarity", "State the polarity of each pin."},
    {"pins[].exposed_pad", "State if the pin is an exposed pad."},
    {"pins[].symbol_names", "Optional: state the other names that a symbol can use for a pin."},
    {"pins[].pads", "State the footprint pads of each pin."}};

static const Note not_checked_notes[] = {
    {"manufacturer_document", "No value was compared with the manufacturer document. The service extracts values automatically."},
    {"retrieval", "The caller states the retrieval date and the import date. Copperline did not use the network or the clock."},
    {"body_orientation", "The response does not say which side of the body is horizontal in the footprint."},
    {"electrical_characteristics", "Characteristics are not operating limits, so the import does not read them."},
    {"response_sections", "The import does not read thermal_characteristics, general, others or any other section of the part data that it does not know. Such a section can have a limit, for example an operating temperature. The notice section_not_read names each one with content. The import also does not read the other members outside the part data."},
    {"package_information_rows", "Of package_information, the import reads only the rows Package / Case and Supplier Device Package."},
    {"ordering_information_columns", "Of ordering_information, the import reads only the column Package / Case of the requested part number. Another column can have a limit, for example temperature_range. Rows without a part number are ignored."},
    {"package_dimensions", "Of package_dimensions, the import reads only the nominal lead count, pitch, body length and body width. It does not read tolerances or other rows."},
    {"other_columns", "The import does not read typical values, pin descriptions or other columns of the rows that it reads."},
    {"distributor_crosscheck", "The service has a summary of its comparison with a distributor, _digikey_crosscheck. The import reads only the marks of the rows that it uses and not this summary."},
    {"availability", "Stock, price and lifecycle are not part evidence."}};

static void write_notes(CpJsonWriter *w, const Note *notes, size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "code", notes[i].code);
        cp_json_write_text(w, "message", notes[i].message);
        cp_json_write_end(w);
    }
}

static void write_not_checked(CpJsonWriter *w, const CpImportStatement *s)
{
    bool stated = (bool)(s->revision[0] != '\0' && s->sha256[0] != '\0');
    const Note document = {"document_hash",
        stated
            ? "The caller states the hash and the revision of the document. Copperline did not read the document."
            : "The caller does not state both the hash and the revision of the document. Copperline did not read the document."};
    cp_json_write_array(w, "not_checked");
    write_notes(w, not_checked_notes,
                sizeof not_checked_notes / sizeof not_checked_notes[0]);
    write_notes(w, &document, 1U);
    cp_json_write_end(w);
}

static const char *outcome_name(CpImportOutcome outcome)
{
    switch (outcome) {
    case CP_IMPORT_DRAFT: return "draft";
    case CP_IMPORT_UNRESOLVED: return "unresolved_evidence";
    case CP_IMPORT_UNAVAILABLE: return "unavailable_evidence";
    case CP_IMPORT_NONE:
    default: return "";
    }
}

static const char *summary(const CpPartImport *import)
{
    switch (import->outcome) {
    case CP_IMPORT_DRAFT:
        return import->comparison.status == CP_COMPARE_AGREES
            ? "The usable values of the response agree with the reviewed record. This is not an approval."
            : "The response was converted to a draft. A reviewer must complete and verify it.";
    case CP_IMPORT_UNRESOLVED:
        return "The evidence is missing, in conflict or expired. No draft was written.";
    case CP_IMPORT_UNAVAILABLE:
        return "No evidence is available for this part. No file was written.";
    case CP_IMPORT_NONE:
    default:
        return "The import did not run.";
    }
}

static void write_findings(CpJsonWriter *w, const char *key,
                           const CpImportFindings *findings, CpImportFindingKind kind)
{
    cp_json_write_array(w, key);
    for (size_t i = 0U; i < findings->stored; ++i) {
        const CpImportFinding *finding = &findings->items[i];
        if (finding->kind != kind) {
            continue;
        }
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "code", finding->code);
        cp_json_write_text(w, "subject", finding->subject);
        cp_json_write_text(w, "message", finding->message);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

/* The conflicts of the draft itself, for example a repeated pin. */
static void write_draft_conflicts(CpJsonWriter *w, const CpPartIssues *issues)
{
    cp_json_write_array(w, "record_conflicts");
    for (size_t i = 0U; i < issues->stored; ++i) {
        const CpPartIssue *issue = &issues->items[i];
        if (issue->kind != CP_PART_ISSUE_CONFLICT) {
            continue;
        }
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "code", issue->code);
        cp_json_write_text(w, "path", issue->path);
        cp_json_write_optional(w, "pin", issue->pin);
        cp_json_write_text(w, "message", issue->message);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_request(CpJsonWriter *w, const CpPartImport *import)
{
    const CpImportStatement *s = &import->statement;
    cp_json_write_object(w, "request");
    cp_json_write_text(w, "manufacturer", s->manufacturer);
    cp_json_write_text(w, "part_number", s->part_number);
    cp_json_write_text(w, "outcome", s->outcome);
    cp_json_write_object(w, "document");
    cp_json_write_optional(w, "title", s->title);
    cp_json_write_optional(w, "locator", s->locator);
    cp_json_write_optional(w, "revision", s->revision);
    cp_json_write_optional(w, "sha256", s->sha256);
    cp_json_write_end(w);
    cp_json_write_end(w);
}

static void write_freshness(CpJsonWriter *w, const CpPartImport *import)
{
    const char *status = "current";
    if (import->age_days < 0) {
        status = "future";
    } else if (import->age_days > (int64_t)import->max_age_days) {
        status = "expired";
    }
    cp_json_write_object(w, "freshness");
    cp_json_write_text(w, "status", status);
    cp_json_write_text(w, "retrieved", import->statement.retrieved);
    cp_json_write_text(w, "as_of", import->as_of);
    cp_json_write_uint(w, "max_age_days",
                       (unsigned long long)import->max_age_days);
    if (import->age_days >= 0) {
        cp_json_write_uint(w, "age_days", (unsigned long long)import->age_days);
    } else {
        cp_json_write_null(w, "age_days");
    }
    cp_json_write_end(w);
}

static void write_source(CpJsonWriter *w, const CpPartImport *import)
{
    cp_json_write_object(w, "source");
    cp_json_write_text(w, "provider", "datasheets.md");
    cp_json_write_optional(w, "component", import->part.uuid);
    cp_json_write_optional(w, "revision", import->part.revision);
    cp_json_write_optional(w, "response_hash", import->response_hash);
    cp_json_write_optional(w, "markdown_hash", import->markdown_hash);
    cp_json_write_end(w);
}

static void write_comparison(CpJsonWriter *w, const CpImportComparison *c)
{
    static const char *const names[] = {"none", "agrees", "differs",
                                        "partial"};
    if (c->status == CP_COMPARE_NONE) {
        cp_json_write_null(w, "reviewed");
        return;
    }
    cp_json_write_object(w, "reviewed");
    cp_json_write_text(w, "status", names[c->status]);
    cp_json_write_optional(w, "content_hash", c->content_hash);
    cp_json_write_uint(w, "pins_agree", (unsigned long long)c->pins);
    cp_json_write_uint(w, "ratings_agree", (unsigned long long)c->ratings);
    cp_json_write_bool(w, "document_compared", c->document);
    cp_json_write_uint(w, "not_compared", (unsigned long long)c->not_compared);
    cp_json_write_end(w);
}

static void write_content(CpJsonWriter *w, const CpPartImport *import)
{
    const CpImportFindings *f = &import->findings;
    const CpImportPart *part = &import->part;
    size_t empty = part->recommended.empty_rows
        + part->absolute_maximum.empty_rows;
    size_t repeated = part->recommended.repeated_rows
        + part->absolute_maximum.repeated_rows;
    size_t conflicts = f->conflicts + import->issues.conflicts;
    write_source(w, import);
    cp_json_write_object(w, "counts");
    cp_json_write_uint(w, "pins", (unsigned long long)part->pins.count);
    cp_json_write_uint(w, "recommended",
                       (unsigned long long)part->recommended.count);
    cp_json_write_uint(w, "absolute_maximum",
                       (unsigned long long)part->absolute_maximum.count);
    cp_json_write_uint(w, "empty_rows", (unsigned long long)empty);
    cp_json_write_uint(w, "repeated_rows", (unsigned long long)repeated);
    cp_json_write_uint(w, "missing", (unsigned long long)f->missing);
    cp_json_write_uint(w, "conflicts", (unsigned long long)conflicts);
    cp_json_write_uint(w, "record_missing",
                       (unsigned long long)import->issues.missing);
    cp_json_write_end(w);
    cp_json_write_bool(w, "findings_truncated",
        (bool)(f->count > f->stored || import->issues.truncated));
    write_findings(w, "missing_information", f, CP_IMPORT_FINDING_MISSING);
    write_findings(w, "conflicts", f, CP_IMPORT_FINDING_CONFLICT);
    write_draft_conflicts(w, &import->issues);
    write_findings(w, "notices", f, CP_IMPORT_FINDING_NOTICE);
    write_comparison(w, &import->comparison);
}

static void write_error(CpJsonWriter *w, const CpPartImport *import)
{
    const CpError *error = &import->error;
    if (error->status == CP_STATUS_OK) {
        cp_json_write_null(w, "error");
        return;
    }
    cp_json_write_object(w, "error");
    cp_json_write_text(w, "category", error->category);
    cp_json_write_text(w, "reason", error->reason);
    cp_json_write_text(w, "message", error->message);
    cp_json_write_optional(w, "path", import->error_path);
    cp_json_write_text(w, "recovery", error->recovery);
    cp_json_write_end(w);
}

/* Leave out the end of the line of the draft. */
static size_t value_length(const char *draft, size_t length)
{
    while (length > 0U && draft[length - 1U] == '\n') {
        length--;
    }
    return length;
}

bool cp_part_import_report_write(const CpPartImport *import, const char *draft,
                                 CpSink *sink)
{
    if (import == NULL || draft == NULL || sink == NULL) {
        return false;
    }
    bool drafted = (bool)(import->outcome == CP_IMPORT_DRAFT);
    CpJsonWriter w;
    cp_json_write_init_sink(&w, sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", "copperline.part-import.v1");
    cp_json_write_text(&w, "operation", "import_part");
    cp_json_write_bool(&w, "ok", drafted);
    cp_json_write_bool(&w, "complete", false);
    cp_json_write_text(&w, "authority", "none");
    cp_json_write_bool(&w, "untrusted_text", true);
    cp_json_write_bool(&w, "changed", import->written);
    cp_json_write_text(&w, "summary", summary(import));
    cp_json_write_optional(&w, "outcome", outcome_name(import->outcome));
    cp_json_write_optional(&w, "reason", import->reason);
    if (import->outcome != CP_IMPORT_NONE) {
        write_request(&w, import);
        write_freshness(&w, import);
        write_content(&w, import);
        if (drafted) {
            cp_json_write_checked(&w, "record", draft,
                                  value_length(draft, import->draft_length));
        } else {
            cp_json_write_null(&w, "record");
        }
        cp_json_write_array(&w, "needs_review");
        write_notes(&w, review_notes,
                    sizeof review_notes / sizeof review_notes[0]);
        cp_json_write_end(&w);
        write_not_checked(&w, &import->statement);
    }
    write_error(&w, import);
    cp_json_write_end(&w);
    return cp_json_write_finish(&w);
}
