#include "review_affected.h"
#include "platform/platform.h"
#include "project_files.h"
#include "review_internal.h"
#include "text.h"

/* Two readings of each review: with the project as it is now, and with the
 * changed files. Thus the digests of the review itself say what applies, and
 * there is no second set of rules. */

/* Too large for the stack. The engine has one thread. */
static CpReview work; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

/* Each item, and each row with its waiver and its result. */
enum { MAX_LIST = CP_REVIEW_MAX_ITEMS + 2 * CP_REVIEW_MAX_ROWS };

/* All entries of one review. The report has places for a part of them, but the
 * statements about the review are for all. */
static struct {
    CpAffectedEntry entries[MAX_LIST];
    size_t count;
} list; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

/* What must be equal in both readings. */
typedef struct {
    char file[CP_SHA256_CAP];
    char history[CP_SHA256_CAP];
    char manifest[CP_SHA256_CAP];
    char design[CP_SHA256_CAP];
    char toolchain[CP_SHA256_CAP];
} Reading;

static void number_line(CpSha256 *hash, size_t number)
{
    char text[24];
    CpText out;
    cp_text_init(&out, text, sizeof text);
    cp_text_uint(&out, (unsigned long long)number);
    cp_sha256_line(hash, text);
}

/* The records have a chain, so the last hash covers each of them. */
static void hash_history(const CpDecisionLog *log, char out[CP_SHA256_CAP])
{
    CpSha256 hash;
    cp_sha256_init(&hash);
    number_line(&hash, log->count);
    cp_sha256_line(&hash, log->count == 0U
        ? "" : log->entries[log->count - 1U].hash);
    cp_sha256_line(&hash, log->damaged ? "damaged" : "complete");
    cp_sha256_line(&hash, log->problem);
    cp_sha256_final(&hash, out);
}

static void note_reading(Reading *r)
{
    (void)cp_copy(r->file, sizeof r->file, work.file_hash);
    (void)cp_copy(r->manifest, sizeof r->manifest, work.manifest);
    (void)cp_copy(r->design, sizeof r->design,
                  work.inputs[CP_REVIEW_IN_DESIGN].hash);
    (void)cp_copy(r->toolchain, sizeof r->toolchain,
                  work.inputs[CP_REVIEW_IN_TOOLCHAIN].hash);
    hash_history(&work.log, r->history);
}

/* Decisions */

static const CpDecisionTarget *find_target(const CpDecisionEntry *entry,
                                           const char *id)
{
    for (size_t i = 0U; i < entry->decision.target_count
         && i < (size_t)CP_DECISION_TARGETS; ++i) {
        if (cp_text_is(entry->decision.targets[i].id, id)) {
            return &entry->decision.targets[i];
        }
    }
    return NULL;
}

/* The approval or waiver with a proof that is in effect. Else the last record,
 * also without a proof. NULL when there is none, or when it is a reopening. */
static const CpDecisionEntry *find_decision(const char *id)
{
    const CpDecisionEntry *last = cp_decision_last(&work.log, id);
    if (last != NULL && last->authority.proved
        && last->decision.action != CP_DECISION_REOPEN) {
        return last;
    }
    for (size_t i = work.log.count; i > 0U; --i) {
        const CpDecisionEntry *entry = &work.log.entries[i - 1U];
        if (find_target(entry, id) != NULL) {
            return entry->decision.action == CP_DECISION_REOPEN ? NULL : entry;
        }
    }
    return NULL;
}

/* True when the record is for exactly this digest, and a waiver is not over. */
static bool is_for(const CpDecisionEntry *entry, const char *id, // NOLINT(bugprone-easily-swappable-parameters)
                   const char *digest)
{
    const CpDecisionTarget *target = find_target(entry, id);
    return (bool)(target != NULL && cp_text_is(target->digest, digest)
        && (entry->decision.action != CP_DECISION_WAIVE
            || !cp_decision_expired(&entry->decision, work.manifest,
                                    work.today)));
}

/* True when the item, waiver or result applies to the files of this reading. */
static bool is_current(const CpAffectedEntry *entry)
{
    const size_t item = cp_review_find_item(&work, entry->id);
    const size_t row = cp_review_find_row(&work, entry->id);
    if (entry->sequence == 0U) {
        return (bool)(row < work.row_count
                      && work.rows[row].original != CP_EVIDENCE_NOT_CHECKED);
    }
    if (entry->sequence > work.log.count) {
        return false;
    }
    const CpDecisionEntry *record = &work.log.entries[entry->sequence - 1U];
    if (item < work.item_count) {
        return is_for(record, entry->id, work.items[item].digest);
    }
    return (bool)(row < work.row_count
                  && is_for(record, entry->id, work.rows[row].digest));
}

/* List */

static void add_entry(const char *id, const CpDecisionEntry *record)
{
    if (list.count >= (size_t)MAX_LIST) {
        return;
    }
    CpAffectedEntry *entry = &list.entries[list.count];
    cp_zero_bytes(entry, sizeof *entry);
    (void)cp_copy(entry->id, sizeof entry->id, id);
    if (record != NULL) {
        entry->sequence = record->decision.sequence;
        entry->action = record->decision.action;
        entry->proved = record->authority.proved;
    }
    entry->effect = is_current(entry) ? CP_EFFECT_UNCHANGED
                                      : CP_EFFECT_NOT_CURRENT;
    list.count++;
}

/* The decisions of a review are before its results. Thus the report omits a
 * decision only when it omits each result of this review. */
static void list_entries(void)
{
    for (size_t i = 0U; i < work.item_count; ++i) {
        const CpDecisionEntry *record = find_decision(work.items[i].id);
        if (record != NULL) {
            add_entry(work.items[i].id, record);
        }
    }
    for (size_t i = 0U; i < work.row_count; ++i) {
        const CpDecisionEntry *record = find_decision(work.rows[i].key);
        if (record != NULL && record->decision.action == CP_DECISION_WAIVE) {
            add_entry(work.rows[i].key, record);
        }
    }
    for (size_t i = 0U; i < work.row_count; ++i) {
        if (!cp_text_is(work.rows[i].reason, "missing_result")) {
            add_entry(work.rows[i].key, NULL);
        }
    }
}

static void compare_entries(void)
{
    for (size_t i = 0U; i < list.count; ++i) {
        CpAffectedEntry *entry = &list.entries[i];
        const bool before = (bool)(entry->effect == CP_EFFECT_UNCHANGED);
        const bool after = is_current(entry);
        if (before != after) {
            entry->effect = before ? CP_EFFECT_OBSOLETE
                                   : CP_EFFECT_CURRENT_AGAIN;
        }
    }
}

/* Count all entries, and copy those that have a place in the report. */
static void store_entries(CpAffected *a, CpAffectedReview *review)
{
    review->first = a->entry_count;
    for (size_t i = 0U; i < list.count; ++i) {
        const CpAffectedEntry *entry = &list.entries[i];
        review->decisions[entry->effect] += entry->sequence > 0U ? 1U : 0U;
        if (a->entry_count >= (size_t)CP_AFFECTED_MAX_ENTRIES) {
            review->omitted++;
            continue;
        }
        a->entries[a->entry_count] = *entry;
        a->entry_count++;
        review->count++;
    }
}

static void set_problem(CpAffectedReview *review, const char *problem)
{
    (void)cp_copy(review->problem, sizeof review->problem, problem);
    list.count = 0U;
}

/* A review without a good reading can still have a history that changes. */
static void hash_unread(const char *path, Reading *r)
{
    char parent[CP_PATH_CAP];
    char name[CP_NAME_CAP];
    char directory[CP_PATH_CAP];
    CpError ignored;
    cp_error_clear(&ignored);
    if (!cp_path_split_parent(parent, name, path)
        || !cp_project_file_hash(parent, path, r->file)) {
        r->file[0] = '\0';
    }
    if (cp_decision_directory(path, directory)
        && cp_decision_log_read(directory, NULL, &work.log, &ignored)) {
        hash_history(&work.log, r->history);
    }
    work.log.count = 0U;
}

/* Read the review two times. The result is the problem, or an empty text. */
static const char *read_two(const char *path, const char *changed, // NOLINT(bugprone-easily-swappable-parameters)
                            const CpAuthoritySource *source,
                            CpAffectedReview *review, Reading r[2])
{
    if (!cp_review_read(path, source, &work)) {
        return work.error.reason;
    }
    note_reading(&r[0]);
    if (work.log.damaged) {
        return "history_damaged";
    }
    list_entries();
    if (!cp_review_read_with(path, changed, source, &work)) {
        return work.error.reason;
    }
    note_reading(&r[1]);
    /* Only the files of the design can be different. */
    if (!cp_text_is(r[0].file, r[1].file)
        || !cp_text_is(r[0].history, r[1].history)) {
        return "review_changed";
    }
    compare_entries();
    review->design_changed = (bool)!cp_text_is(r[0].design, r[1].design);
    review->toolchain_changed = (bool)!cp_text_is(r[0].toolchain,
                                                  r[1].toolchain);
    return "";
}

static void hash_review(CpSha256 *hash, const CpAffectedReview *review,
                        const Reading r[2])
{
    cp_sha256_line(hash, review->file);
    cp_sha256_line(hash, review->problem);
    cp_sha256_line(hash, r[0].file);
    cp_sha256_line(hash, r[0].history);
    cp_sha256_line(hash, r[0].manifest);
    cp_sha256_line(hash, r[1].manifest);
    number_line(hash, review->omitted);
    number_line(hash, list.count);
    for (size_t i = 0U; i < list.count; ++i) {
        const CpAffectedEntry *entry = &list.entries[i];
        cp_sha256_line(hash, entry->id);
        number_line(hash, (size_t)entry->effect);
        number_line(hash, (size_t)entry->sequence);
        cp_sha256_line(hash, entry->proved ? "proved" : "");
    }
}

static void add_review(CpAffected *a, const CpReviewFound *found,
                       const char *changed, const CpAuthoritySource *source,
                       CpSha256 *hash)
{
    CpAffectedReview *review = &a->reviews[a->review_count];
    Reading readings[2];
    const char *problem = found->problem;
    cp_zero_bytes(readings, sizeof readings);
    list.count = 0U;
    a->review_count++;
    if (cp_path_basename(review->file, found->path) != CP_PATH_NAME_OK) {
        problem = "invalid_path";
    }
    if (problem[0] == '\0') {
        problem = read_two(found->path, changed, source, review, readings);
    }
    if (problem[0] != '\0') {
        set_problem(review, problem);
        hash_unread(found->path, &readings[0]);
    }
    store_entries(a, review);
    hash_review(hash, review, readings);
}

void cp_review_affected(const char *project, const char *changed, // NOLINT(bugprone-easily-swappable-parameters)
                        const CpAuthoritySource *source, CpAffected *affected)
{
    static CpReviewFound files[CP_REVIEW_MAX_FILES]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    size_t count = 0U;
    CpError error;
    CpSha256 hash;
    if (project == NULL || changed == NULL || affected == NULL) {
        return;
    }
    cp_error_clear(&error);
    cp_zero_bytes(affected->reviews, sizeof affected->reviews);
    affected->review_count = 0U;
    affected->entry_count = 0U;
    cp_sha256_init(&hash);
    const bool complete = cp_review_find(project, files, &count, &error);
    for (size_t i = 0U; i < count; ++i) {
        add_review(affected, &files[i], changed, source, &hash);
    }
    if (!complete) {
        CpAffectedReview *rest = &affected->reviews[affected->review_count];
        set_problem(rest, error.reason);
        cp_sha256_line(&hash, rest->problem);
        affected->review_count++;
    }
    cp_sha256_final(&hash, affected->digest);
}

/* Report */

size_t cp_review_affected_count(const CpAffected *affected, CpEffect effect)
{
    size_t count = 0U;
    for (size_t i = 0U; affected != NULL && i < affected->review_count; ++i) {
        count += affected->reviews[i].decisions[effect];
    }
    return count;
}

static void write_changed(CpJsonWriter *w, const CpAffectedReview *review)
{
    cp_json_write_array(w, "changed_inputs");
    if (review->design_changed) {
        cp_json_write_text(w, NULL, "design");
    }
    if (review->toolchain_changed) {
        cp_json_write_text(w, NULL, "toolchain");
    }
    cp_json_write_end(w);
}

static void write_entries(CpJsonWriter *w, const CpAffected *a,
                          const CpAffectedReview *review, bool results)
{
    static const char *const effects[] = {"obsolete", "unchanged",
                                          "not_current", "current_again"};
    cp_json_write_array(w, results ? "results" : "decisions");
    for (size_t i = 0U; i < review->count; ++i) {
        const CpAffectedEntry *entry = &a->entries[review->first + i];
        if ((entry->sequence == 0U) != results) {
            continue;
        }
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "id", entry->id);
        cp_json_write_text(w, "effect", effects[entry->effect]);
        if (!results) {
            cp_json_write_text(w, "action",
                               cp_decision_action_name(entry->action));
            cp_json_write_uint(w, "record", entry->sequence);
            cp_json_write_bool(w, "proved", entry->proved);
        }
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_review(CpJsonWriter *w, const CpAffected *a,
                         const CpAffectedReview *review)
{
    const bool known = (bool)(review->problem[0] == '\0');
    const bool obsolete =
        (bool)(review->decisions[CP_EFFECT_OBSOLETE] > 0U);
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "kind", "review");
    cp_json_write_text(w, "result", !known ? "not_known"
        : (obsolete ? "decisions_obsolete" : "no_decision_obsolete"));
    cp_json_write_text(w, "message", !known
        ? "This review or its history cannot be read, so a person must examine its decisions."
        : (obsolete
           ? "The change makes decisions of this review obsolete. A person must decide about them again."
           : "The change makes no decision of this review obsolete."));
    cp_json_write_optional(w, "review", review->file);
    cp_json_write_optional(w, "problem", review->problem);
    write_changed(w, review);
    write_entries(w, a, review, false);
    write_entries(w, a, review, true);
    cp_json_write_uint(w, "omitted", review->omitted);
    cp_json_write_end(w);
}

void cp_review_affected_write(CpJsonWriter *w, const CpAffected *affected)
{
    for (size_t i = 0U; affected != NULL && i < affected->review_count; ++i) {
        write_review(w, affected, &affected->reviews[i]);
    }
}

void cp_review_affected_summary(const CpAffected *affected, CpText *out)
{
    const size_t obsolete = cp_review_affected_count(affected,
                                                     CP_EFFECT_OBSOLETE);
    const size_t again = cp_review_affected_count(affected,
                                                  CP_EFFECT_CURRENT_AGAIN);
    size_t unknown = 0U;
    for (size_t i = 0U; affected != NULL && i < affected->review_count; ++i) {
        unknown += affected->reviews[i].problem[0] != '\0'
            || affected->reviews[i].omitted > 0U ? 1U : 0U;
    }
    if (obsolete > 0U) {
        cp_text_add(out, " Decisions of reviews that become obsolete: ");
        cp_text_uint(out, (unsigned long long)obsolete);
        cp_text_char(out, '.');
    }
    if (again > 0U) {
        cp_text_add(out, " Decisions of reviews that apply again: ");
        cp_text_uint(out, (unsigned long long)again);
        cp_text_char(out, '.');
    }
    if (unknown > 0U) {
        cp_text_add(out, " Reviews that a person must examine, because the report cannot show each decision: ");
        cp_text_uint(out, (unsigned long long)unknown);
        cp_text_char(out, '.');
    }
}
