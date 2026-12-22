#include "part_resolve.h"
#include "inspect.h"
#include "platform/platform.h"
#include "text.h"

enum {
    LAST_LISTED_TIER = 63,
    UNLISTED_NOTES = 4
};

static const uint64_t hash_start = 14695981039346656037ULL;

const char *cp_part_outcome_name(CpPartOutcome outcome)
{
    static const char *const names[] = {"", "verified_match", "confirmed_miss",
        "unresolved_evidence", "unavailable_installation"};
    size_t index = (size_t)outcome;
    return index < sizeof names / sizeof names[0] ? names[index] : "";
}

const char *cp_search_status_name(CpSearchStatus status)
{
    if (status == CP_SEARCH_COMPLETE) {
        return "complete";
    }
    return status == CP_SEARCH_INCOMPLETE ? "incomplete" : "not_run";
}

const char *cp_review_status_name(CpReviewStatus status)
{
    static const char *const names[] = {"", "current", "stale", "not_compared"};
    size_t index = (size_t)status;
    return index < sizeof names / sizeof names[0] ? names[index] : "";
}

const char *cp_rejection_status_name(CpRejectionStatus status)
{
    static const char *const names[] = {"", "accepted", "stale", "partial",
        "contradictory", "limit_exceeded", "not_compared",
        "named_limit_exceeded"};
    size_t index = (size_t)status;
    return index < sizeof names / sizeof names[0] ? names[index] : "";
}

static void put(char *out, size_t cap, const char *text)
{
    CpText writer;
    cp_text_init(&writer, out, cap);
    cp_text_add(&writer, text);
}

/* Footprint */

typedef struct {
    CpPartWork *work;
    CpPartFootprint *footprint;
    CpPartNotes *blockers;
    const char *id;
} FootprintStep;

static bool footprint_fail(const FootprintStep *f, const char *code,
                           const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_part_note(f->blockers, code, f->id, message);
    return false;
}

static bool footprint_table(const FootprintStep *f, const char *path)
{
    size_t length = 0U;
    CpPartWork *work = f->work;
    if (cp_project_read_bounded(NULL, path, work->text, CP_MAX_TABLE_BYTES,
                                &length) != CP_READ_OK
        || cp_klib_table_parse(work->text, length, false, &work->table)
            != CP_KLIB_OK) {
        return footprint_fail(f, "footprint_table_unreadable",
            "The installed footprint library table cannot be read.");
    }
    uint64_t hash = hash_start;
    cp_hash_fnv1a_update(&hash, (const unsigned char *)work->text, length);
    return cp_hash_format(f->footprint->table_hash, hash);
}

static const char *footprint_name(const char *id)
{
    size_t i = 0U;
    while (id[i] != '\0' && id[i] != ':') {
        i++;
    }
    return id[i] == ':' ? &id[i + 1U] : id;
}

/* Find the installed file of the reviewed footprint. */
static bool footprint_path(const FootprintStep *f, const char *share,
                           char path[CP_PATH_CAP])
{
    char library[CP_FOOTPRINT_CAP] = {0};
    size_t colon = 0U;
    while (f->id[colon] != '\0' && f->id[colon] != ':') {
        library[colon] = f->id[colon];
        colon++;
    }
    size_t row = f->id[colon] == ':'
        ? cp_klib_table_find(&f->work->table, library) : CP_KLIB_MAX_ROWS;
    if (row >= (size_t)CP_KLIB_MAX_ROWS) {
        return footprint_fail(f, "missing_footprint_library",
            "The installed table does not have the reviewed footprint library.");
    }
    if (!f->work->table.rows[row].supported) {
        return footprint_fail(f, "unsupported_library_row",
            "Copperline cannot resolve the row of the footprint library.");
    }
    char name[CP_PATH_CAP];
    CpText text;
    cp_text_init(&text, name, sizeof name);
    cp_text_add(&text, "footprints/");
    cp_text_add(&text, f->work->table.rows[row].file);
    cp_text_char(&text, '/');
    cp_text_add(&text, &f->id[colon + 1U]);
    cp_text_add(&text, ".kicad_mod");
    if (text.failed || !cp_path_join(path, share, name)) {
        return footprint_fail(f, "footprint_limit",
            "The footprint path exceeds the documented path budget.");
    }
    return true;
}

static bool footprint_read(const FootprintStep *f, const char *path)
{
    size_t length = 0U;
    CpPartWork *work = f->work;
    CpReadStatus read = cp_project_read_bounded(NULL, path, work->text,
                                                CP_MAX_SAMPLE_BYTES, &length);
    if (read == CP_READ_MISSING) {
        return footprint_fail(f, "missing_footprint",
            "The installed library does not have the reviewed footprint.");
    }
    if (read != CP_READ_OK) {
        return footprint_fail(f, "unreadable_footprint",
            "The installed footprint cannot be read in the documented budget.");
    }
    if (cp_klib_footprint_parse(work->text, length, &f->footprint->definition)
        != CP_KLIB_OK) {
        return footprint_fail(f, "malformed_footprint",
            "The installed footprint is malformed or is not in the KiCad 10 format.");
    }
    uint64_t hash = hash_start;
    cp_hash_fnv1a_update(&hash, (const unsigned char *)work->text, length);
    return cp_hash_format(f->footprint->definition_hash, hash);
}

void cp_part_footprint_run(const CpPartRecord *record, const char *share,
                           CpPartWork *work, CpPartFootprint *footprint,
                           CpPartNotes *blockers)
{
    if (record == NULL || share == NULL || work == NULL || footprint == NULL
        || blockers == NULL) {
        return;
    }
    const FootprintStep f = {work, footprint, blockers, record->footprint};
    char table[CP_PATH_CAP];
    char path[CP_PATH_CAP];
    if (!cp_adapter_footprint_paths(share, table, path)
        || !footprint_table(&f, table) || !footprint_path(&f, share, path)
        || !footprint_read(&f, path)) {
        return;
    }
    /* A file system that ignores case also finds a file of another name. */
    if (!cp_text_is(footprint->definition.name,
                    footprint_name(record->footprint))) {
        (void)footprint_fail(&f, "footprint_name_mismatch",
            "The installed footprint file defines a footprint with another name.");
        return;
    }
    footprint->found = true;
    cp_part_match_footprint(record, &footprint->definition, &footprint->match);
    if (footprint->match.findings.count > 0U) {
        cp_part_note(blockers, "footprint_mismatch", record->footprint,
            "The footprint does not agree with the reviewed package data.");
    }
}

/* Selection */

static bool usable(const CpPartCandidate *c)
{
    return (bool)(c->match.status == CP_MATCH_COMPATIBLE
                  && c->fit != CP_FIT_EXCLUDED);
}

static bool listed_exactly(const CpPartRecord *record, const char *id)
{
    for (size_t i = 0U; i < record->generic_count; ++i) {
        if (cp_text_is(record->generic[i], id)) {
            return true;
        }
    }
    return false;
}

/* Two libraries can define the same name. Only a full identifier in the record
 * selects one of them. */
static int resolve_tier(const CpPartRecord *record, const CpPartSearch *search,
                        unsigned tier, CpPartNotes *blockers)
{
    int exact = -1;
    int any = -1;
    size_t exact_count = 0U;
    size_t count = 0U;
    for (size_t i = 0U; i < search->candidate_count; ++i) {
        const CpPartCandidate *c = &search->candidates[i];
        if (c->tier != tier || !usable(c)) {
            continue;
        }
        any = (int)i;
        count++;
        if (listed_exactly(record, c->library_id)) {
            exact = (int)i;
            exact_count++;
        }
    }
    if (count == 1U) {
        return any;
    }
    if (exact_count == 1U) {
        return exact;
    }
    if (any < 0) {
        return -1;
    }
    cp_part_note(blockers, "ambiguous_symbol", search->candidates[any].library_id,
        "More than one library has a compatible symbol with this name. State the full library identifier in symbols.generic.");
    return -1;
}

/* Tell why the statement of the reviewer does not permit a miss. */
static void note_rejection(const CpPartRecord *record,
                           CpRejectionStatus status, CpPartNotes *blockers)
{
    typedef struct {
        CpRejectionStatus status;
        const char *code;
        const char *message;
    } Refusal;
    static const Refusal refusals[] = {
        {CP_REJECTION_STALE, "stale_rejection",
         "The digest of the reviewed rejection is not the digest of this record, these libraries and these open symbols. Review the list again."},
        {CP_REJECTION_PARTIAL, "partial_rejection",
         "The reviewed rejection does not name each open symbol that needs its own statement. See named_symbols in docs/part-evidence.md."},
        {CP_REJECTION_CONTRADICTORY, "contradictory_rejection",
         "The reviewed rejection does not agree with the search. A symbol is compatible, a named symbol is not open, or the count differs."},
        {CP_REJECTION_LIMIT, "rejection_limit",
         "More symbols are open than the documented budget. A reviewer cannot read the complete list, so a rejection is not accepted."},
        {CP_REJECTION_NAMED_LIMIT, "named_rejection_limit",
         "More open symbols need their own entry than named_symbols can hold, so a rejection is not accepted. State the names or the footprint of the part more exactly."}};
    for (size_t i = 0U; i < sizeof refusals / sizeof refusals[0]; ++i) {
        if (refusals[i].status == status) {
            cp_part_note(blockers, refusals[i].code, record->orderable_id,
                         refusals[i].message);
        }
    }
}

/* Many symbols can stay open, for example each passive symbol with two pins.
 * The search report has the full count. */
static void note_unlisted(const CpPartUnlisted *list, const char *code, // NOLINT(bugprone-easily-swappable-parameters)
                          const char *message, CpPartNotes *blockers)
{
    for (size_t i = 0U; i < list->count && i < (size_t)UNLISTED_NOTES; ++i) {
        cp_part_note(blockers, code, list->ids[i], message);
    }
}

static void note_open(const CpPartSearch *search, CpPartNotes *blockers)
{
    for (size_t i = 0U; i < search->candidate_count; ++i) {
        const CpPartCandidate *c = &search->candidates[i];
        if (c->match.status == CP_MATCH_UNCONFIRMED && c->match.type_or_unit) {
            cp_part_note(blockers, "type_or_unit_conflict", c->library_id,
                "An electrical type or a unit differs, but no pin number or function proves another part. Compare the record and the symbol.");
        } else if (c->match.status == CP_MATCH_UNCONFIRMED) {
            cp_part_note(blockers, "unconfirmed_functions", c->library_id,
                "No proof rules the symbol out. The record does not confirm each pin name or pin number, or one body style differs.");
        } else if (c->match.status == CP_MATCH_COMPATIBLE) {
            cp_part_note(blockers,
                c->fit == CP_FIT_EXCLUDED ? "package_filter_conflict"
                                          : "unlisted_compatible_symbol",
                c->library_id,
                c->fit == CP_FIT_EXCLUDED
                    ? "The pins agree, but the footprint statements of the symbol exclude the reviewed footprint."
                    : "The pins agree, but the record does not name this symbol.");
        }
    }
    note_unlisted(&search->unlisted, "unlisted_compatible_symbol",
        "The pins agree, but the record does not name this symbol.", blockers);
    note_unlisted(&search->excluded, "package_filter_conflict",
        "The record does not name this symbol. The pins agree, but its footprint statements exclude the reviewed footprint.",
        blockers);
    note_unlisted(&search->unconfirmed, "unconfirmed_functions",
        "The record does not name this symbol. No proof rules it out, but the record does not confirm each pin name or pin number.",
        blockers);
    note_unlisted(&search->type_or_unit, "type_or_unit_conflict",
        "The record does not name this symbol. An electrical type or a unit differs. This is not a proof.",
        blockers);
}

int cp_part_select(const CpPartRecord *record, const CpPartSearch *search,
                   CpPartNotes *blockers)
{
    if (record == NULL || search == NULL || blockers == NULL) {
        return -1;
    }
    note_rejection(record, search->rejection, blockers);
    unsigned best = LAST_LISTED_TIER + 1U;
    for (size_t i = 0U; i < search->candidate_count; ++i) {
        const CpPartCandidate *c = &search->candidates[i];
        if (usable(c) && c->tier < best) {
            best = c->tier;
        }
    }
    if (best <= (unsigned)LAST_LISTED_TIER) {
        return resolve_tier(record, search, best, blockers);
    }
    /* An accepted rejection covers each open symbol. */
    if (search->rejection != CP_REJECTION_ACCEPTED) {
        note_open(search, blockers);
    }
    return -1;
}

/* Binding and review */

static const CpCandidate *installation(const CpPartCheck *check)
{
    int index = check->toolchain.selected_index;
    return index >= 0 && (size_t)index < check->toolchain.candidate_count
        ? &check->toolchain.candidates[index] : NULL;
}

/* Bind the list to the rules, the record, the installation and each open
 * symbol in order. */
static void digest_open(CpPartCheck *check)
{
    CpPartOpenList *open = &check->search.open;
    open->digest[0] = '\0';
    if (check->search.status != CP_SEARCH_COMPLETE
        || open->count > (size_t)CP_PART_MAX_OPEN) {
        return;
    }
    const CpCandidate *installed = installation(check);
    const char *const head[] = {"copperline.open-symbols.v1",
        cp_part_checker_id(), check->record.content_hash,
        cp_adapter_profile_id(), installed == NULL ? "" : installed->exact_build,
        check->search.symbol_table_hash, check->search.symbols_hash,
        check->footprint.table_hash, check->footprint.definition_hash};
    uint64_t hash = hash_start;
    for (size_t i = 0U; i < sizeof head / sizeof head[0]; ++i) {
        cp_part_digest_text(&hash, head[i]);
    }
    for (size_t i = 0U; i < open->count; ++i) {
        const CpPartOpen *item = &open->items[open->order[i]];
        cp_part_digest_text(&hash, item->library_id);
        cp_part_digest_text(&hash, item->definition_hash);
        cp_part_digest_text(&hash, item->reason);
        cp_part_digest_text(&hash, cp_package_fit_name(item->fit));
    }
    if (!cp_hash_format(open->digest, hash)) {
        open->digest[0] = '\0';
    }
}

static const CpPartOpen *find_open(const CpPartOpenList *open, const char *id)
{
    for (size_t i = 0U; i < open->count; ++i) {
        if (cp_text_is(open->items[i].library_id, id)) {
            return &open->items[i];
        }
    }
    return NULL;
}

static bool is_named(const CpPartRejection *rejection, const char *id)
{
    for (size_t i = 0U; i < rejection->named_count; ++i) {
        if (cp_text_is(rejection->named[i], id)) {
            return true;
        }
    }
    return false;
}

/* A symbol that the name points to, or whose pins all agree, needs its own
 * entry in named_symbols. */
bool cp_part_needs_entry(const CpPartOpen *item)
{
    return (bool)(item != NULL && (item->compatible || item->named));
}

static void count_required(CpPartOpenList *open)
{
    open->required = 0U;
    for (size_t i = 0U; i < open->count && i < (size_t)CP_PART_MAX_OPEN; ++i) {
        open->required += cp_part_needs_entry(&open->items[i]) ? 1U : 0U;
    }
}

/* A statement never rejects a compatible symbol. The caller can stop the
 * comparison of a long list. Then the statement is not accepted. */
static CpRejectionStatus judge_symbols(const CpPartRejection *rejection,
                                       const CpPartOpenList *open)
{
    for (size_t i = 0U; i < rejection->named_count; ++i) {
        if (cp_platform_interrupted()) {
            return CP_REJECTION_NOT_COMPARED;
        }
        if (find_open(open, rejection->named[i]) == NULL) {
            return CP_REJECTION_CONTRADICTORY;
        }
    }
    CpRejectionStatus status = CP_REJECTION_ACCEPTED;
    for (size_t i = 0U; i < open->count; ++i) {
        const CpPartOpen *item = &open->items[i];
        if (item->compatible && item->fit != CP_FIT_EXCLUDED) {
            return CP_REJECTION_CONTRADICTORY;
        }
        if (!cp_part_needs_entry(item)) {
            continue;
        }
        if (cp_platform_interrupted()) {
            return CP_REJECTION_NOT_COMPARED;
        }
        if (!is_named(rejection, item->library_id)) {
            status = CP_REJECTION_PARTIAL;
        }
    }
    return status;
}

static CpRejectionStatus judge_rejection(const CpPartCheck *check)
{
    const CpPartRejection *rejection = &check->record.rejection;
    const CpPartOpenList *open = &check->search.open;
    if (!rejection->stated) {
        return CP_REJECTION_NONE;
    }
    if (check->search.status != CP_SEARCH_COMPLETE) {
        return CP_REJECTION_NOT_COMPARED;
    }
    if (open->count > (size_t)CP_PART_MAX_OPEN) {
        return CP_REJECTION_LIMIT;
    }
    if (open->required > (size_t)CP_PART_MAX_NAMED) {
        return CP_REJECTION_NAMED_LIMIT;
    }
    if (open->digest[0] == '\0'
        || !cp_text_is(open->digest, rejection->digest)) {
        return CP_REJECTION_STALE;
    }
    if ((size_t)rejection->count != open->count) {
        return CP_REJECTION_CONTRADICTORY;
    }
    return judge_symbols(rejection, open);
}

/* What a miss rests on. The text is empty unless the search is complete and
 * its result is a miss. An open symbol without an accepted statement, an
 * incomplete search and a blocker prove nothing. */
static const char *miss_basis(const CpPartCheck *check)
{
    const CpPartSearch *search = &check->search;
    if (search->status != CP_SEARCH_COMPLETE || check->blockers.count > 0U) {
        return "";
    }
    if (search->rejection == CP_REJECTION_ACCEPTED) {
        return "reviewed_rejection";
    }
    return search->rejection == CP_REJECTION_NONE && search->open.count == 0U
        ? "proved_differences" : "";
}

static void build_binding(const CpPartCheck *check, const CpPartCandidate *c,
                          CpPartBinding *b)
{
    const CpCandidate *installed = installation(check);
    cp_zero_bytes(b, sizeof *b);
    put(b->checker, sizeof b->checker, cp_part_checker_id());
    put(b->outcome, sizeof b->outcome,
        cp_part_outcome_name(c == NULL ? CP_OUTCOME_CONFIRMED_MISS
                                       : CP_OUTCOME_VERIFIED_MATCH));
    put(b->orderable_id, sizeof b->orderable_id, check->record.orderable_id);
    put(b->record_hash, sizeof b->record_hash, check->record.hash);
    put(b->profile, sizeof b->profile, cp_adapter_profile_id());
    put(b->build, sizeof b->build,
        installed == NULL ? "" : installed->exact_build);
    put(b->symbol_table_hash, sizeof b->symbol_table_hash,
        check->search.symbol_table_hash);
    put(b->footprint_table_hash, sizeof b->footprint_table_hash,
        check->footprint.table_hash);
    put(b->symbols_hash, sizeof b->symbols_hash, check->search.symbols_hash);
    put(b->footprint, sizeof b->footprint, check->record.footprint);
    put(b->footprint_hash, sizeof b->footprint_hash,
        check->footprint.definition_hash);
    if (c == NULL) {
        put(b->miss_basis, sizeof b->miss_basis, miss_basis(check));
    } else {
        put(b->symbol, sizeof b->symbol, c->library_id);
        put(b->library_hash, sizeof b->library_hash, c->library_hash);
        put(b->definition_hash, sizeof b->definition_hash, c->definition_hash);
        for (size_t i = 0U; i < c->pin_count; ++i) {
            b->pins[i] = c->pins[i];
        }
        b->pin_count = c->pin_count;
    }
}

static void changed(CpPartCheck *check, const char *item, const char *reviewed, // NOLINT(bugprone-easily-swappable-parameters)
                    const char *target)
{
    CpBindingChange change;
    cp_zero_bytes(&change, sizeof change);
    put(change.item, sizeof change.item, item);
    put(change.reviewed, sizeof change.reviewed, reviewed);
    put(change.target, sizeof change.target, target);
    change.stale = true;
    cp_part_binding_change(&check->review.changes, &change);
}

static void lost(CpPartCheck *check, const char *item, const char *reviewed) // NOLINT(bugprone-easily-swappable-parameters)
{
    changed(check, item, reviewed, "(not available)");
}

/* The reviewed symbol must exist in the target library. Nothing replaces it. */
static void compare_symbol(CpPartCheck *check, const CpPartBinding *target)
{
    CpPartReview *review = &check->review;
    const char *symbol = review->binding.symbol;
    if (symbol[0] == '\0') {
        return;
    }
    if (check->search.reviewed_found) {
        cp_part_binding_compare_pins(&review->binding, target,
                                     &review->changes);
        return;
    }
    if (!check->search.reviewed_library_found) {
        lost(check, "symbol_library", review->binding.library_hash);
        cp_part_note(&check->blockers, "reviewed_library_missing", symbol,
            "The library of the reviewed symbol is not available. Copperline does not replace the symbol.");
        return;
    }
    if (!check->search.reviewed_library_read) {
        lost(check, "symbol_library", review->binding.library_hash);
        cp_part_note(&check->blockers, "reviewed_library_unreadable", symbol,
            "The library of the reviewed symbol cannot be read in full. Copperline does not replace the symbol.");
        return;
    }
    lost(check, "symbol_id", symbol);
    cp_part_note(&check->blockers, "reviewed_symbol_missing", symbol,
        "The target library does not have the reviewed symbol. Copperline does not replace the symbol.");
}

/* The digest is not a signature, and equal hashes do not prove the stated
 * result. Compare the reviewed outcome and symbol with the result of this
 * search. compare_symbol compares the pin map. */
static void compare_result(CpPartCheck *check, CpPartWork *work)
{
    const CpPartSearch *search = &check->search;
    const CpPartBinding *reviewed = &check->review.binding;
    if (search->status != CP_SEARCH_COMPLETE) {
        return;
    }
    cp_zero_bytes(&work->notes, sizeof work->notes);
    int index = cp_part_select(&check->record, search, &work->notes);
    CpPartOutcome outcome = index >= 0 ? CP_OUTCOME_VERIFIED_MATCH
                                       : CP_OUTCOME_CONFIRMED_MISS;
    if (check->blockers.count > 0U || work->notes.count > 0U) {
        outcome = CP_OUTCOME_UNRESOLVED;
    }
    if (!cp_text_is(reviewed->outcome, cp_part_outcome_name(outcome))) {
        changed(check, "outcome", reviewed->outcome,
                cp_part_outcome_name(outcome));
    }
    if (index >= 0 && !cp_text_is(reviewed->symbol,
                                  search->candidates[index].library_id)) {
        changed(check, "symbol_selection", reviewed->symbol,
                search->candidates[index].library_id);
    }
}

static void compare_review(CpPartCheck *check, CpPartWork *work)
{
    CpPartReview *review = &check->review;
    if (review->status == CP_REVIEW_NONE) {
        return;
    }
    const CpPartSearch *search = &check->search;
    build_binding(check, search->reviewed_found ? &search->reviewed : NULL,
                  &work->target);
    cp_part_binding_compare(&review->binding, &work->target, &review->changes);
    if (check->search.status == CP_SEARCH_NOT_RUN) {
        review->status = review->changes.stale > 0U ? CP_REVIEW_STALE
                                                    : CP_REVIEW_NOT_COMPARED;
        return;
    }
    if (work->target.footprint_hash[0] == '\0') {
        lost(check, "footprint_definition", review->binding.footprint_hash);
    }
    compare_symbol(check, &work->target);
    compare_result(check, work);
    if (review->changes.stale > 0U) {
        review->status = CP_REVIEW_STALE;
        cp_part_note(&check->blockers, "stale_review",
            review->binding.symbol[0] == '\0' ? check->record.orderable_id
                                              : review->binding.symbol,
            "The reviewed content or result changed. Review the listed changes again.");
        return;
    }
    review->status = search->status == CP_SEARCH_COMPLETE
        ? CP_REVIEW_CURRENT : CP_REVIEW_NOT_COMPARED;
}

/* A current review has the selected symbol. A stale review only shows a
 * possible substitution; the check does not select it. */
static void apply_selection(CpPartCheck *check, CpPartWork *work)
{
    CpPartReview *review = &check->review;
    int index = cp_part_select(&check->record, &check->search,
                               &check->blockers);
    if (index < 0) {
        return;
    }
    const CpPartCandidate *c = &check->search.candidates[index];
    if (review->status == CP_REVIEW_NONE
        || review->status == CP_REVIEW_CURRENT) {
        check->selected = c;
        return;
    }
    if (!cp_text_is(c->library_id, review->binding.symbol)) {
        review->substitution = index;
        build_binding(check, c, &work->target);
        cp_part_binding_compare_pins(&review->binding, &work->target,
                                     &review->substitution_changes);
    }
}

static void check_revision(CpPartCheck *check)
{
    const CpCandidate *installed = installation(check);
    const char *version = installed == NULL ? "" : installed->version;
    if (!cp_text_is(check->record.symbols_revision, version)) {
        cp_part_note(&check->blockers, "library_revision_changed",
            check->record.symbols_revision,
            "The installed symbol library revision is not the reviewed revision.");
    }
    if (!cp_text_is(check->record.footprints_revision, version)) {
        cp_part_note(&check->blockers, "library_revision_changed",
            check->record.footprints_revision,
            "The installed footprint library revision is not the reviewed revision.");
    }
}

void cp_part_decide(CpPartCheck *check, CpPartWork *work)
{
    if (check == NULL || work == NULL) {
        return;
    }
    check_revision(check);
    if (check->search.status != CP_SEARCH_COMPLETE) {
        cp_part_note(&check->blockers, "incomplete_search",
            "installed symbol libraries",
            "The search did not read each installed symbol library.");
    }
    digest_open(check);
    count_required(&check->search.open);
    check->search.rejection = judge_rejection(check);
    compare_review(check, work);
    apply_selection(check, work);
    /* A complete check has a result: a match or a miss. search.status says
     * separately if the search read each library. */
    check->complete = false;
    if (check->blockers.count > 0U) {
        check->selected = NULL;
        check->outcome = CP_OUTCOME_UNRESOLVED;
        put(check->reason, sizeof check->reason, check->blockers.items[0].code);
        return;
    }
    check->complete = true;
    check->outcome = check->selected == NULL ? CP_OUTCOME_CONFIRMED_MISS
                                             : CP_OUTCOME_VERIFIED_MATCH;
    /* Only a complete search without a compatible symbol, with a verified pin
     * table and footprint, gets here without a selection. Each symbol is ruled
     * out by a proof or by an accepted statement of a reviewer. */
    check->generation_permitted =
        (bool)(check->outcome == CP_OUTCOME_CONFIRMED_MISS);
    put(check->reason, sizeof check->reason,
        check->selected != NULL ? "compatible_symbol"
        : check->search.rejection == CP_REJECTION_ACCEPTED
            ? "reviewed_rejection" : "no_compatible_symbol");
    build_binding(check, check->selected, &check->binding);
    check->has_binding = cp_part_binding_digest(&check->binding,
                                                check->binding.digest);
}

/* Run */

typedef struct {
    const char *path;
    const char *missing;
    const char *unreadable;
    const char *root;
} InputFile;

static bool input_error(CpPartCheck *check, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *message)
{
    cp_error_set(&check->error, CP_STATUS_INPUT, "invalid_input", reason,
        message,
        "Correct the file and run the check again. See docs/part-evidence.md.");
    return false;
}

static bool read_input(CpPartCheck *check, const InputFile *input,
                       CpPartWork *work, size_t *length)
{
    CpReadStatus status = cp_project_read_bounded(input->root, input->path,
        work->text, CP_PART_MAX_BYTES, length);
    if (status == CP_READ_OK) {
        return true;
    }
    if (status == CP_READ_MISSING) {
        return input_error(check, "missing_file", input->missing);
    }
    return input_error(check, status == CP_READ_LIMIT ? "limit_exceeded"
                                                      : "unreadable_file",
                       input->unreadable);
}

static bool load_error(CpPartCheck *check, const CpPartLoadError *error,
                       const char *message)
{
    put(check->error_path, sizeof check->error_path, error->path);
    return input_error(check, error->reason, message);
}

static bool load_inputs(const CpPartRequest *request, CpPartWork *work,
                        CpPartCheck *check)
{
    size_t length = 0U;
    CpPartLoadError error;
    const InputFile record = {request->record_path,
        "The part record does not exist.",
        "The part record cannot be read in the documented budget.",
        request->root};
    if (!read_input(check, &record, work, &length)) {
        return false;
    }
    if (cp_part_record_load(work->text, length, &work->tree, &check->record,
                            &check->issues, &error) != CP_PART_LOAD_OK) {
        return load_error(check, &error, "The part record is not valid.");
    }
    if (request->reviewed_path == NULL) {
        return true;
    }
    const InputFile reviewed = {request->reviewed_path,
        "The reviewed binding does not exist.",
        "The reviewed binding cannot be read in the documented budget.",
        request->root};
    if (!read_input(check, &reviewed, work, &length)) {
        return false;
    }
    if (!cp_part_binding_load(work->text, length, &work->tree,
                              &check->review.binding, &error)) {
        return load_error(check, &error, "The reviewed binding is not valid.");
    }
    check->review.status = CP_REVIEW_NOT_COMPARED;
    return true;
}

static void unavailable(CpPartCheck *check, CpPartWork *work)
{
    check->outcome = CP_OUTCOME_UNAVAILABLE;
    put(check->reason, sizeof check->reason, check->error.reason);
    compare_review(check, work);
}

CpStatus cp_part_check_run(const CpPartRequest *request, CpPartWork *work,
                           CpPartCheck *check)
{
    if (request == NULL || request->record_path == NULL || work == NULL
        || check == NULL) {
        return CP_STATUS_INTERNAL;
    }
    cp_zero_bytes(check, sizeof *check);
    check->toolchain.selected_index = -1;
    check->toolchain.timeout_ms = CP_DEFAULT_TIMEOUT_MS;
    check->review.substitution = -1;
    check->list_open = request->list_open;
    if (!load_inputs(request, work, check)) {
        return check->error.status;
    }
    if (check->record.rejection.stated) {
        check->search.rejection = CP_REJECTION_NOT_COMPARED;
    }
    if (check->issues.count > 0U) {
        check->outcome = CP_OUTCOME_UNRESOLVED;
        put(check->reason, sizeof check->reason, check->issues.conflicts > 0U
            ? "conflicting_evidence" : "missing_evidence");
        compare_review(check, work);
        return CP_STATUS_GATE;
    }
    if (!cp_toolchain_resolve(&check->toolchain, NULL, &check->error)) {
        unavailable(check, work);
        return check->error.status;
    }
    check->toolchain_ok = true;
    const char *share = installation(check)->library_root;
    cp_part_footprint_run(&check->record, share, work, &check->footprint,
                          &check->blockers);
    cp_part_search_run(&check->record, share, check->review.binding.symbol,
                       work, &check->search);
    cp_part_decide(check, work);
    return check->outcome == CP_OUTCOME_VERIFIED_MATCH ? CP_STATUS_OK
                                                       : CP_STATUS_GATE;
}
