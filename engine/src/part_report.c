#include "part_report.h"
#include "json_write.h"
#include "text.h"

/* The shared writer keeps the output error until cp_json_write_finish. */

static void write_unit(CpJsonWriter *w, const char *key, bool stated,
                       unsigned value)
{
    if (stated) {
        cp_json_write_uint(w, key, (unsigned long long)value);
    } else {
        cp_json_write_null(w, key);
    }
}

static void write_length(CpJsonWriter *w, const char *key, bool stated,
                         int64_t value)
{
    if (stated) {
        cp_json_write_micro(w, key, value);
    } else {
        cp_json_write_null(w, key);
    }
}

static void write_package(CpJsonWriter *w, const CpPartPackage *package)
{
    cp_json_write_object(w, "package");
    cp_json_write_optional(w, "name", package->name);
    write_unit(w, "terminal_count", package->has_terminals, package->terminals);
    write_length(w, "pitch_mm", package->has_pitch, package->pitch);
    if (package->has_body) {
        cp_json_write_array(w, "body_mm");
        cp_json_write_micro(w, NULL, package->body[0]);
        cp_json_write_micro(w, NULL, package->body[1]);
        cp_json_write_end(w);
    } else {
        cp_json_write_null(w, "body_mm");
    }
    cp_json_write_optional(w, "numbering",
                           cp_numbering_name(package->numbering));
    cp_json_write_optional(w, "evidence", package->evidence);
    cp_json_write_end(w);
}

static void write_model(CpJsonWriter *w, const CpPartModel *model)
{
    cp_json_write_object(w, "model");
    cp_json_write_bool(w, "applicable", model->applicable);
    if (model->applicable) {
        cp_json_write_optional(w, "name", model->name);
        cp_json_write_optional(w, "revision", model->revision);
        cp_json_write_optional(w, "sha256", model->sha256);
    } else {
        cp_json_write_optional(w, "reason", model->reason);
    }
    cp_json_write_end(w);
}

static void write_pins(CpJsonWriter *w, const CpPartRecord *r)
{
    cp_json_write_array(w, "pins");
    for (size_t i = 0U; i < r->pin_count; ++i) {
        const CpPartPin *pin = &r->pins[i];
        cp_json_write_object(w, NULL);
        cp_json_write_optional(w, "number", pin->number);
        cp_json_write_optional(w, "function", pin->function);
        cp_json_write_optional(w, "type", cp_pin_type_name(pin->type));
        write_unit(w, "unit", pin->has_unit, pin->unit);
        cp_json_write_optional(w, "polarity", cp_polarity_name(pin->polarity));
        cp_json_write_bool(w, "exposed_pad", pin->exposed_pad);
        cp_json_write_bool(w, "no_connect", pin->no_connect);
        cp_json_write_array(w, "pads");
        for (size_t k = 0U; k < pin->pad_count; ++k) {
            cp_json_write_text(w, NULL, r->pads[pin->pad_start + k].number);
        }
        cp_json_write_end(w);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_quantity(CpJsonWriter *w, const char *key, bool stated,
                           const CpQuantity *value)
{
    char text[64] = {0};
    if (stated && cp_quantity_format(value, text, sizeof text)) {
        cp_json_write_text(w, key, text);
    } else {
        cp_json_write_null(w, key);
    }
}

static void write_rating_list(CpJsonWriter *w, const char *key,
                              const CpPartRatings *ratings)
{
    cp_json_write_array(w, key);
    for (size_t i = 0U; i < ratings->count; ++i) {
        const CpPartRating *rating = &ratings->items[i];
        cp_json_write_object(w, NULL);
        cp_json_write_optional(w, "parameter", rating->parameter);
        cp_json_write_optional(w, "conditions", rating->conditions);
        write_quantity(w, "min", rating->has_min, &rating->min);
        write_quantity(w, "max", rating->has_max, &rating->max);
        cp_json_write_optional(w, "evidence", rating->evidence);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_alternates(CpJsonWriter *w, const CpPartRecord *r)
{
    cp_json_write_array(w, "alternate_packages");
    for (size_t i = 0U; i < r->alternate_count; ++i) {
        cp_json_write_object(w, NULL);
        cp_json_write_optional(w, "name", r->alternates[i].name);
        cp_json_write_optional(w, "evidence", r->alternates[i].evidence);
        cp_json_write_uint(w, "pin_count",
                           (unsigned long long)r->alternates[i].pin_count);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_part(CpJsonWriter *w, const CpPartRecord *r)
{
    if (r->hash[0] == '\0') {
        cp_json_write_null(w, "part");
        return;
    }
    cp_json_write_object(w, "part");
    cp_json_write_optional(w, "manufacturer", r->manufacturer);
    cp_json_write_optional(w, "orderable_id", r->orderable_id);
    cp_json_write_text(w, "record_hash", r->hash);
    cp_json_write_object(w, "source");
    cp_json_write_optional(w, "title", r->source_title);
    cp_json_write_optional(w, "locator", r->source_locator);
    cp_json_write_optional(w, "revision", r->source_revision);
    cp_json_write_optional(w, "sha256", r->source_sha256);
    cp_json_write_optional(w, "pin_evidence", r->pin_evidence);
    cp_json_write_end(w);
    cp_json_write_object(w, "libraries");
    cp_json_write_optional(w, "symbols", r->symbols_revision);
    cp_json_write_optional(w, "footprints", r->footprints_revision);
    cp_json_write_end(w);
    write_package(w, &r->package);
    write_model(w, &r->model);
    write_pins(w, r);
    write_alternates(w, r);
    cp_json_write_object(w, "ratings");
    write_rating_list(w, "recommended", &r->recommended);
    write_rating_list(w, "absolute_maximum", &r->absolute_maximum);
    cp_json_write_end(w);
    cp_json_write_end(w);
}

static void write_issues(CpJsonWriter *w, const char *key,
                         const CpPartIssues *issues, CpPartIssueKind kind)
{
    cp_json_write_array(w, key);
    for (size_t i = 0U; i < issues->stored; ++i) {
        const CpPartIssue *issue = &issues->items[i];
        if (issue->kind != kind) {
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

static void write_toolchain(CpJsonWriter *w, const CpPartCheck *check)
{
    const CpToolchain *tc = &check->toolchain;
    cp_json_write_object(w, "toolchain");
    cp_json_write_text(w, "adapter", "kicad");
    cp_json_write_text(w, "profile_id", cp_adapter_profile_id());
    cp_json_write_text(w, "selection_reason", tc->selection_reason);
    if (!check->toolchain_ok || tc->selected_index < 0) {
        cp_json_write_null(w, "selected");
    } else {
        const CpCandidate *c = &tc->candidates[tc->selected_index];
        cp_json_write_object(w, "selected");
        cp_json_write_text(w, "path", c->path);
        cp_json_write_text(w, "library_root", c->library_root);
        cp_json_write_text(w, "source", c->source);
        cp_json_write_text(w, "version", c->version);
        cp_json_write_text(w, "commit", c->commit);
        cp_json_write_text(w, "exact_build", c->exact_build);
        cp_json_write_text(w, "compatibility", c->compatibility);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_notes(CpJsonWriter *w, const char *key,
                        const CpPartNotes *notes)
{
    cp_json_write_array(w, key);
    for (size_t i = 0U; i < notes->stored; ++i) {
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "code", notes->items[i].code);
        cp_json_write_text(w, "subject", notes->items[i].subject);
        cp_json_write_text(w, "message", notes->items[i].message);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_unlisted(CpJsonWriter *w, const char *count_key, // NOLINT(bugprone-easily-swappable-parameters)
                           const char *key, const CpPartUnlisted *list)
{
    cp_json_write_uint(w, count_key, (unsigned long long)list->count);
    cp_json_write_array(w, key);
    for (size_t i = 0U; i < list->count
                        && i < (size_t)CP_PART_MAX_UNLISTED; ++i) {
        cp_json_write_text(w, NULL, list->ids[i]);
    }
    cp_json_write_end(w);
}

static void write_search(CpJsonWriter *w, const CpPartSearch *search)
{
    cp_json_write_object(w, "search");
    cp_json_write_text(w, "status", cp_search_status_name(search->status));
    cp_json_write_uint(w, "libraries", (unsigned long long)search->libraries);
    cp_json_write_uint(w, "libraries_read",
                       (unsigned long long)search->libraries_read);
    cp_json_write_uint(w, "symbols", (unsigned long long)search->symbols);
    cp_json_write_uint(w, "aliases", (unsigned long long)search->aliases);
    cp_json_write_optional(w, "symbol_table_hash", search->symbol_table_hash);
    cp_json_write_optional(w, "symbols_hash", search->symbols_hash);
    cp_json_write_uint(w, "problem_count",
                       (unsigned long long)search->problems.count);
    write_notes(w, "problems", &search->problems);
    write_unlisted(w, "compatible_unlisted_count", "compatible_unlisted",
                   &search->unlisted);
    write_unlisted(w, "excluded_unlisted_count", "excluded_unlisted",
                   &search->excluded);
    write_unlisted(w, "unconfirmed_unlisted_count", "unconfirmed_unlisted",
                   &search->unconfirmed);
    write_unlisted(w, "type_or_unit_unlisted_count", "type_or_unit_unlisted",
                   &search->type_or_unit);
    cp_json_write_end(w);
}

/* Each symbol that no proof rules out, with the best agreement first. */
static void write_open(CpJsonWriter *w, const CpPartCheck *check)
{
    const CpPartOpenList *open = &check->search.open;
    cp_json_write_object(w, "open_symbols");
    cp_json_write_uint(w, "count", (unsigned long long)open->count);
    cp_json_write_uint(w, "limit", (unsigned long long)CP_PART_MAX_OPEN);
    cp_json_write_bool(w, "complete", (bool)(open->digest[0] != '\0'));
    cp_json_write_uint(w, "named_required", (unsigned long long)open->required);
    cp_json_write_uint(w, "named_limit", (unsigned long long)CP_PART_MAX_NAMED);
    cp_json_write_optional(w, "digest", open->digest);
    if (!check->list_open) {
        cp_json_write_null(w, "symbols");
        cp_json_write_end(w);
        return;
    }
    cp_json_write_array(w, "symbols");
    for (size_t i = 0U; i < open->count && i < (size_t)CP_PART_MAX_OPEN; ++i) {
        const CpPartOpen *item = &open->items[open->order[i]];
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "library_id", item->library_id);
        cp_json_write_text(w, "definition_hash", item->definition_hash);
        cp_json_write_text(w, "reason", item->reason);
        cp_json_write_uint(w, "differences",
                           (unsigned long long)item->differences);
        cp_json_write_uint(w, "number_differences",
                           (unsigned long long)item->numbers);
        cp_json_write_bool(w, "named_required", cp_part_needs_entry(item));
        cp_json_write_text(w, "package_fit", cp_package_fit_name(item->fit));
        cp_json_write_text(w, "basis", item->basis);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
    cp_json_write_end(w);
}

static void write_rejection(CpJsonWriter *w, const CpPartCheck *check)
{
    const CpPartRejection *rejection = &check->record.rejection;
    if (!rejection->stated) {
        cp_json_write_null(w, "reviewed_rejection");
        return;
    }
    cp_json_write_object(w, "reviewed_rejection");
    cp_json_write_text(w, "status",
                       cp_rejection_status_name(check->search.rejection));
    cp_json_write_optional(w, "reviewer", rejection->reviewer);
    cp_json_write_optional(w, "date", rejection->date);
    cp_json_write_optional(w, "reason", rejection->reason);
    cp_json_write_uint(w, "symbol_count", (unsigned long long)rejection->count);
    cp_json_write_optional(w, "digest", rejection->digest);
    cp_json_write_array(w, "named_symbols");
    for (size_t i = 0U; i < rejection->named_count; ++i) {
        cp_json_write_text(w, NULL, rejection->named[i]);
    }
    cp_json_write_end(w);
    cp_json_write_end(w);
}

static void write_findings(CpJsonWriter *w, const CpFindings *findings)
{
    cp_json_write_uint(w, "finding_count",
                       (unsigned long long)findings->count);
    cp_json_write_array(w, "findings");
    for (size_t i = 0U; i < findings->stored; ++i) {
        const CpFinding *item = &findings->items[i];
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "code", item->code);
        cp_json_write_optional(w, "number", item->number);
        cp_json_write_text(w, "expected", item->expected);
        cp_json_write_text(w, "actual", item->actual);
        write_unit(w, "body_style", (bool)(item->style > 0U), item->style);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_identity(CpJsonWriter *w, const CpPartCandidate *c)
{
    cp_json_write_text(w, "library_id", c->library_id);
    cp_json_write_optional(w, "extends", c->base);
    cp_json_write_text(w, "basis", c->basis);
    cp_json_write_text(w, "package_fit", cp_package_fit_name(c->fit));
    cp_json_write_text(w, "library_hash", c->library_hash);
    cp_json_write_text(w, "definition_hash", c->definition_hash);
}

static void write_candidates(CpJsonWriter *w, const CpPartSearch *search)
{
    cp_json_write_array(w, "candidates");
    for (size_t i = 0U; i < search->candidate_count; ++i) {
        const CpPartCandidate *c = &search->candidates[i];
        cp_json_write_object(w, NULL);
        write_identity(w, c);
        cp_json_write_text(w, "status", cp_match_status_name(c->match.status));
        cp_json_write_optional(w, "alternate_package", c->match.alternate);
        write_findings(w, &c->match.findings);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void write_pin_map(CpJsonWriter *w, const CpBindingPin *pins,
                          size_t count)
{
    cp_json_write_array(w, "pin_map");
    for (size_t i = 0U; i < count; ++i) {
        const CpBindingPin *pin = &pins[i];
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "pad", pin->pad);
        cp_json_write_text(w, "number", pin->number);
        cp_json_write_text(w, "function", pin->function);
        cp_json_write_text(w, "symbol_name", pin->name);
        cp_json_write_text(w, "type", pin->type);
        cp_json_write_uint(w, "symbol_unit", (unsigned long long)pin->unit);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_selection(CpJsonWriter *w, const CpPartCheck *check)
{
    const CpPartCandidate *c = check->selected;
    if (c == NULL || check->toolchain.selected_index < 0) {
        cp_json_write_null(w, "selection");
        return;
    }
    cp_json_write_object(w, "selection");
    write_identity(w, c);
    cp_json_write_text(w, "library_revision",
        check->toolchain.candidates[check->toolchain.selected_index].exact_build);
    cp_json_write_text(w, "footprint", check->record.footprint);
    write_pin_map(w, c->pins, c->pin_count);
    cp_json_write_array(w, "hidden_pins");
    for (size_t i = 0U; i < c->pin_count; ++i) {
        if (c->pins[i].hidden) {
            cp_json_write_text(w, NULL, c->pins[i].pad);
        }
    }
    cp_json_write_end(w);
    cp_json_write_end(w);
}

static void write_footprint(CpJsonWriter *w, const CpPartCheck *check)
{
    const CpPartFootprint *f = &check->footprint;
    cp_json_write_object(w, "footprint");
    cp_json_write_optional(w, "library_id", check->record.footprint);
    cp_json_write_bool(w, "found", f->found);
    cp_json_write_optional(w, "table_hash", f->table_hash);
    cp_json_write_optional(w, "definition_hash", f->definition_hash);
    cp_json_write_object(w, "checks");
    cp_json_write_text(w, "pads", cp_check_state_name(f->match.pads));
    cp_json_write_text(w, "pitch", cp_check_state_name(f->match.pitch_state));
    cp_json_write_text(w, "body", cp_check_state_name(f->match.body));
    cp_json_write_text(w, "pad_order", cp_check_state_name(f->match.pad_order));
    cp_json_write_text(w, "exposed_pad",
                       cp_check_state_name(f->match.exposed_pad));
    cp_json_write_end(w);
    write_length(w, "measured_pitch_mm", f->match.has_pitch, f->match.pitch);
    cp_json_write_uint(w, "unnumbered_copper_pads",
                       (unsigned long long)f->match.unnumbered);
    write_findings(w, &f->match.findings);
    cp_json_write_end(w);
}

typedef struct {
    CpPartLimit *items;
    size_t count;
} Limits;

static void limit_add(Limits *limits, bool show, const char *code, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *message)
{
    if (show && limits->count < (size_t)CP_PART_MAX_LIMITS) {
        limits->items[limits->count].code = code;
        limits->items[limits->count].message = message;
        limits->count++;
    }
}

static bool has_hidden_pin(const CpPartCandidate *c)
{
    bool hidden = false;
    for (size_t i = 0U; c != NULL && i < c->pin_count; ++i) {
        hidden = (bool)(hidden || c->pins[i].hidden);
    }
    return hidden;
}

static bool rests_on_review(const CpPartCheck *check)
{
    return (bool)(check->outcome == CP_OUTCOME_CONFIRMED_MISS
                  && check->search.rejection == CP_REJECTION_ACCEPTED);
}

size_t cp_part_report_limits(const CpPartCheck *check,
                             CpPartLimit limits[CP_PART_MAX_LIMITS])
{
    if (check == NULL || limits == NULL || check->outcome == CP_OUTCOME_NONE) {
        return 0U;
    }
    Limits list = {limits, 0U};
    const CpFootprintMatch *m = &check->footprint.match;
    bool found = check->footprint.found;
    limit_add(&list, true, "source_document",
        "Copperline did not read the source document. The record states its hash.");
    limit_add(&list, check->record.model.applicable, "model",
        "Copperline did not read the model. The record states its identity.");
    limit_add(&list, true, "footprint_marks",
        "The pin 1 mark and the polarity mark of the footprint graphics were not checked.");
    limit_add(&list, (bool)(found && m->pitch_state == CP_CHECK_NOT_CHECKED),
        "pitch", "The record states no pitch.");
    limit_add(&list, (bool)(found && m->body == CP_CHECK_NOT_CHECKED),
        "body", "The record states no body size.");
    limit_add(&list, (bool)(found && m->pad_order == CP_CHECK_NOT_CHECKED),
        "pad_order", "The position order of the footprint pads was not checked.");
    limit_add(&list, (bool)(found && m->pad_order == CP_CHECK_PASS),
        "pad_rotation",
        "A shift of all pad numbers around the package is not detected. Compare the position of pad 1 with the package drawing.");
    limit_add(&list, (bool)(found && m->unnumbered > 0U), "unnumbered_pads",
        "The footprint has copper pads without a number. Copperline counted them and did not find their function.");
    limit_add(&list, (bool)(found && m->unnumbered == 0U
                          && m->exposed_pad == CP_CHECK_NOT_CHECKED),
        "exposed_pad",
        "The footprint has a large pad between the terminals, and the record states no exposed pad. Compare it with the package drawing.");
    limit_add(&list, rests_on_review(check), "reviewed_rejection",
        "No proof rules out the open symbols. The miss rests on the statement of the reviewer in reviewed_rejection. Copperline did not check who wrote it. The digest is not a signature, and the statement is not an approval.");
    limit_add(&list, has_hidden_pin(check->selected), "hidden_pins",
        "The symbol has hidden pins. A sheet does not show them, and the connections that they cause were not checked.");
    limit_add(&list, (bool)!found, "footprint",
        "The footprint was not compared with the package data.");
    return list.count;
}

static void write_not_checked(CpJsonWriter *w, const CpPartCheck *check)
{
    CpPartLimit limits[CP_PART_MAX_LIMITS];
    size_t count = cp_part_report_limits(check, limits);
    cp_json_write_array(w, "not_checked");
    for (size_t i = 0U; i < count; ++i) {
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "code", limits[i].code);
        cp_json_write_text(w, "message", limits[i].message);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_changes(CpJsonWriter *w, const char *key,
                          const CpBindingChanges *changes)
{
    cp_json_write_array(w, key);
    for (size_t i = 0U; i < changes->stored; ++i) {
        const CpBindingChange *item = &changes->items[i];
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "item", item->item);
        cp_json_write_optional(w, "pad", item->pad);
        cp_json_write_text(w, "reviewed", item->reviewed);
        cp_json_write_text(w, "target", item->target);
        cp_json_write_bool(w, "stale", item->stale);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_review(CpJsonWriter *w, const CpPartCheck *check)
{
    const CpPartReview *review = &check->review;
    if (review->status == CP_REVIEW_NONE) {
        cp_json_write_null(w, "review");
        return;
    }
    cp_json_write_object(w, "review");
    cp_json_write_text(w, "status", cp_review_status_name(review->status));
    cp_json_write_text(w, "reviewed_outcome", review->binding.outcome);
    cp_json_write_optional(w, "reviewed_symbol", review->binding.symbol);
    cp_json_write_optional(w, "reviewed_footprint", review->binding.footprint);
    cp_json_write_text(w, "reviewed_build", review->binding.build);
    cp_json_write_text(w, "reviewed_digest", review->binding.digest);
    cp_json_write_uint(w, "change_count",
                       (unsigned long long)review->changes.count);
    write_changes(w, "changes", &review->changes);
    if (review->substitution < 0) {
        cp_json_write_null(w, "possible_substitution");
    } else {
        cp_json_write_object(w, "possible_substitution");
        write_identity(w, &check->search.candidates[review->substitution]);
        cp_json_write_bool(w, "applied", false);
        write_changes(w, "pin_changes", &review->substitution_changes);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_binding(CpJsonWriter *w, const CpPartCheck *check)
{
    const CpPartBinding *b = &check->binding;
    if (!check->has_binding) {
        cp_json_write_null(w, "binding");
        return;
    }
    cp_json_write_object(w, "binding");
    cp_json_write_text(w, "schema", "copperline.part-binding.v1");
    cp_json_write_text(w, "checker", b->checker);
    cp_json_write_text(w, "outcome", b->outcome);
    if (b->miss_basis[0] != '\0') {
        cp_json_write_text(w, "miss_basis", b->miss_basis);
    }
    cp_json_write_text(w, "orderable_id", b->orderable_id);
    cp_json_write_text(w, "record_hash", b->record_hash);
    cp_json_write_text(w, "profile", b->profile);
    cp_json_write_text(w, "build", b->build);
    cp_json_write_text(w, "symbol_table_hash", b->symbol_table_hash);
    cp_json_write_text(w, "footprint_table_hash", b->footprint_table_hash);
    cp_json_write_text(w, "symbols_hash", b->symbols_hash);
    cp_json_write_text(w, "footprint", b->footprint);
    cp_json_write_text(w, "footprint_hash", b->footprint_hash);
    cp_json_write_text(w, "symbol", b->symbol);
    cp_json_write_text(w, "library_hash", b->library_hash);
    cp_json_write_text(w, "definition_hash", b->definition_hash);
    write_pin_map(w, b->pins, b->pin_count);
    cp_json_write_text(w, "digest", b->digest);
    cp_json_write_end(w);
}

static void write_error(CpJsonWriter *w, const CpPartCheck *check)
{
    const CpError *error = &check->error;
    if (error->status == CP_STATUS_OK) {
        cp_json_write_null(w, "error");
        return;
    }
    cp_json_write_object(w, "error");
    cp_json_write_text(w, "category", error->category);
    cp_json_write_text(w, "reason", error->reason);
    cp_json_write_text(w, "message", error->message);
    cp_json_write_optional(w, "path", check->error_path);
    cp_json_write_text(w, "recovery", error->recovery);
    cp_json_write_end(w);
}

const char *cp_part_report_summary(const CpPartCheck *check)
{
    switch (check->outcome) {
    case CP_OUTCOME_VERIFIED_MATCH:
        return "A stock symbol and the footprint agree with the part record.";
    case CP_OUTCOME_CONFIRMED_MISS:
        return rests_on_review(check)
            ? "No stock symbol is compatible. A reviewer rejected the open symbols, and no proof rules them out. Generation can be requested."
            : "The complete search found no compatible stock symbol. Generation can be requested.";
    case CP_OUTCOME_UNRESOLVED:
        return "The evidence is not resolved. Approval and generation are blocked.";
    case CP_OUTCOME_UNAVAILABLE:
        return "A supported KiCad installation is not available. No symbol was selected or replaced.";
    case CP_OUTCOME_NONE:
    default:
        return "The part check did not run.";
    }
}

static void write_body(CpJsonWriter *w, const CpPartCheck *check)
{
    write_part(w, &check->record);
    write_issues(w, "missing_information", &check->issues,
                 CP_PART_ISSUE_MISSING);
    write_issues(w, "conflicts", &check->issues, CP_PART_ISSUE_CONFLICT);
    cp_json_write_uint(w, "issue_count",
                       (unsigned long long)check->issues.count);
    cp_json_write_uint(w, "missing_count",
                       (unsigned long long)check->issues.missing);
    cp_json_write_uint(w, "conflict_count",
                       (unsigned long long)check->issues.conflicts);
    cp_json_write_bool(w, "issues_truncated", check->issues.truncated);
    write_toolchain(w, check);
    write_search(w, &check->search);
    write_open(w, check);
    write_rejection(w, check);
    write_candidates(w, &check->search);
    write_selection(w, check);
    write_footprint(w, check);
    cp_json_write_uint(w, "blocker_count",
                       (unsigned long long)check->blockers.count);
    write_notes(w, "blockers", &check->blockers);
    write_not_checked(w, check);
    write_review(w, check);
    write_binding(w, check);
}

bool cp_part_report_write(const CpPartCheck *check, FILE *out)
{
    CpSink sink;
    cp_sink_file(&sink, out);
    return cp_part_report_write_sink(check, &sink);
}

bool cp_part_report_write_sink(const CpPartCheck *check, CpSink *sink)
{
    if (check == NULL || sink == NULL) {
        return false;
    }
    CpJsonWriter w;
    cp_json_write_init_sink(&w, sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", "copperline.part-check.v1");
    cp_json_write_text(&w, "operation", "check_part");
    cp_json_write_text(&w, "checker", cp_part_checker_id());
    cp_json_write_bool(&w, "ok",
                       (bool)(check->outcome == CP_OUTCOME_VERIFIED_MATCH));
    cp_json_write_bool(&w, "complete", check->complete);
    cp_json_write_bool(&w, "changed", false);
    cp_json_write_text(&w, "summary", cp_part_report_summary(check));
    cp_json_write_optional(&w, "outcome", cp_part_outcome_name(check->outcome));
    cp_json_write_optional(&w, "reason", check->reason);
    cp_json_write_bool(&w, "generation_request_permitted",
                       check->generation_permitted);
    if (check->outcome != CP_OUTCOME_NONE) {
        write_body(&w, check);
    }
    write_error(&w, check);
    cp_json_write_end(&w);
    return cp_json_write_finish(&w);
}
