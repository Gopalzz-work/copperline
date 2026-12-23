#include "decision.h"
#include "platform/platform.h"
#include "review.h"
#include "text.h"
#include "tx_run.h"

/* The history of the decisions about one review file. "0001.json" and the
 * numbers after it are the records. Each one has the hash of the record before
 * it. "0001.json.<suffix>" is a proof of a record, and "0001.new-<digit>" is
 * what an interrupted command left. Another entry damages the history.
 *
 * A new record is complete and flushed under its temporary name first. Then it
 * moves to its number, and the move refuses an existing destination. Thus a
 * number never has a part of a record, and only one of two commands gets it. A
 * temporary file for a number that has a record can never move, so a later
 * command can remove it safely. */

#define DIRECTORY_SUFFIX ".decisions"
#define RECORD_SUFFIX ".json"
#define UNFINISHED_SUFFIX ".new-"

enum {
    DIGITS = 4,
    SLOTS = 10,
    RECORD_NAME_CAP = 16,
    /* Records, their proofs and unfinished files. */
    MAX_ENTRIES = 4096
};

typedef enum {
    NAME_OTHER = 0,
    NAME_RECORD = 1,
    NAME_PROOF = 2,
    NAME_UNFINISHED = 3
} NameKind;

typedef enum {
    LOAD_OK = 0,
    LOAD_TOO_LARGE = 1,
    LOAD_FAILED = 2
} LoadResult;

typedef struct {
    char parent[CP_PATH_CAP];
    char name[CP_NAME_CAP];
    /* The canonical path. It is empty while there is no directory. */
    char path[CP_PATH_CAP];
    char review[CP_NAME_CAP];
    CpDirRef dir;
    size_t entry_count;
    /* The good records from the start, and the hash of the last one. */
    unsigned count;
    char hash[CP_SHA256_CAP];
    bool damaged;
    char problem[CP_NAME_CAP];
} History;

/* Too large for the stack. The engine has one thread. */
static char entry_names[MAX_ENTRIES][CP_NAME_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static bool present[CP_DECISION_MAX + 1]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char record_text[CP_DECISION_BYTES + 1]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpDecisionEntry scratch; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static bool unreadable(CpError *error)
{
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input",
        "unreadable_history", "The history of the decisions cannot be read.",
        "Check the path and the rights of the '.decisions' directory, and run the command again.");
    return false;
}

static bool too_many(CpError *error)
{
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "limit_exceeded",
        "The history has more than 999 records or too many files, or the name of a file is too long.",
        "Keep this history, and continue with a new review file.");
    return false;
}

static bool not_written(CpError *error)
{
    cp_error_set(error, CP_STATUS_INTERNAL, "io_error", "write_failed",
        "The record of the decision cannot be written. The history is as it was.",
        "Make the '.decisions' directory writable. If no other command runs, delete its '*.new-*' files. Then run the command again.");
    return false;
}

static bool not_confirmed(CpError *error)
{
    cp_error_set(error, CP_STATUS_INTERNAL, "io_error", "not_confirmed",
        "The record is in the history, but the storage device did not confirm it.",
        "Read the review again before you repeat the decision.");
    return false;
}

/* Names */

/* Give the start of the text before the suffix, with another suffix. */
static bool change_suffix(const char *text, const char *from, const char *to, // NOLINT(bugprone-easily-swappable-parameters)
                          char *out, size_t cap)
{
    size_t length = 0U;
    size_t end = 0U;
    CpText result;
    while (length < (size_t)CP_PATH_CAP && text[length] != '\0') {
        length++;
    }
    while (from[end] != '\0') {
        end++;
    }
    if (length <= end || !cp_text_is(&text[length - end], from)
        || cp_platform_is_path_separator(text[length - end - 1U])) {
        return false;
    }
    cp_text_init(&result, out, cap);
    for (size_t i = 0U; i < length - end; ++i) {
        cp_text_char(&result, text[i]);
    }
    cp_text_add(&result, to);
    return (bool)!result.failed;
}

bool cp_decision_directory(const char *review, char out[CP_PATH_CAP])
{
    return (bool)(review != NULL && out != NULL
                  && change_suffix(review, CP_REVIEW_SUFFIX, DIRECTORY_SUFFIX,
                                   out, CP_PATH_CAP));
}

/* "0012" and the suffix. */
static void record_name(unsigned number, const char *suffix,
                        char out[RECORD_NAME_CAP])
{
    CpText text;
    cp_text_init(&text, out, RECORD_NAME_CAP);
    for (unsigned scale = 1000U; scale > 0U; scale /= 10U) {
        cp_text_char(&text, (char)('0' + (int)(number / scale % 10U)));
    }
    cp_text_add(&text, suffix);
}

static bool starts(const char *text, const char *start)
{
    size_t i = 0U;
    while (start[i] != '\0' && text[i] == start[i]) {
        i++;
    }
    return (bool)(start[i] == '\0');
}

static NameKind name_kind(const char *name, unsigned *number)
{
    const size_t suffix = sizeof RECORD_SUFFIX - 1U;
    unsigned value = 0U;
    for (size_t i = 0U; i < (size_t)DIGITS; ++i) {
        if (name[i] < '0' || name[i] > '9') {
            return NAME_OTHER;
        }
        value = value * 10U + (unsigned)(name[i] - '0');
    }
    *number = value;
    const char *rest = &name[DIGITS];
    if (value == 0U) {
        return NAME_OTHER;
    }
    if (starts(rest, UNFINISHED_SUFFIX)) {
        const char *slot = &rest[sizeof UNFINISHED_SUFFIX - 1U];
        return slot[0] >= '0' && slot[0] <= '9' && slot[1] == '\0'
            ? NAME_UNFINISHED : NAME_OTHER;
    }
    if (!starts(rest, RECORD_SUFFIX)) {
        return NAME_OTHER;
    }
    if (rest[suffix] == '\0') {
        return NAME_RECORD;
    }
    return rest[suffix] == '.' && rest[suffix + 1U] != '\0' ? NAME_PROOF
                                                            : NAME_OTHER;
}

/* Keep the first name in the order of the names. */
static void damage(History *h, const char *name)
{
    if (!h->damaged || cp_string_compare(name, h->problem) < 0) {
        (void)cp_copy(h->problem, sizeof h->problem, name);
    }
    h->damaged = true;
}

/* Read */

/* A missing directory is good: path stays empty. */
static bool open_history(History *h, const char *directory, CpError *error)
{
    cp_zero_bytes(h, sizeof *h);
    cp_platform_dir_init(&h->dir);
    if (!cp_path_split_parent(h->parent, h->name, directory)
        || !change_suffix(h->name, DIRECTORY_SUFFIX, CP_REVIEW_SUFFIX,
                          h->review, sizeof h->review)) {
        return unreadable(error);
    }
    const CpEntryKind kind = cp_platform_entry_kind(directory);
    if (kind == CP_ENTRY_NONE) {
        return true;
    }
    if (kind == CP_ENTRY_DIR) {
        return (bool)((cp_platform_dir_open(&h->dir, directory)
                       && cp_platform_canonical(h->path, directory))
                      || unreadable(error));
    }
    if (kind == CP_ENTRY_ERROR) {
        return unreadable(error);
    }
    damage(h, h->name);
    return true;
}

/* A record, a proof and an unfinished file must be a regular file. An
 * unfinished file can go away while its command runs. */
static bool scan_entry(History *h, const char *name, CpError *error)
{
    unsigned number = 0U;
    const NameKind kind = name_kind(name, &number);
    if (kind == NAME_OTHER) {
        damage(h, name);
        return true;
    }
    const CpEntryKind entry = cp_platform_entry_kind_at(&h->dir, name);
    if (entry == CP_ENTRY_ERROR) {
        return unreadable(error);
    }
    if (kind == NAME_UNFINISHED && entry == CP_ENTRY_NONE) {
        return true;
    }
    if (entry != CP_ENTRY_FILE) {
        damage(h, name);
        return true;
    }
    if (kind == NAME_RECORD) {
        if (number > (unsigned)CP_DECISION_MAX) {
            return too_many(error);
        }
        present[number] = true;
    }
    return true;
}

/* List the directory. count is then the number of records without a gap. */
static bool scan(History *h, CpError *error)
{
    unsigned last = 0U;
    const CpScanStatus status = cp_platform_list_names_at(&h->dir, entry_names,
        (size_t)MAX_ENTRIES, &h->entry_count);
    if (status != CP_SCAN_OK) {
        return status == CP_SCAN_TRUNCATED ? too_many(error)
                                           : unreadable(error);
    }
    cp_zero_bytes(present, sizeof present);
    for (size_t i = 0U; i < h->entry_count; ++i) {
        if (!scan_entry(h, entry_names[i], error)) {
            return false;
        }
    }
    /* A proof needs its record. */
    for (size_t i = 0U; i < h->entry_count; ++i) {
        unsigned number = 0U;
        if (name_kind(entry_names[i], &number) == NAME_PROOF
            && (number > (unsigned)CP_DECISION_MAX || !present[number])) {
            damage(h, entry_names[i]);
        }
    }
    for (unsigned n = 1U; n <= (unsigned)CP_DECISION_MAX; ++n) {
        last = present[n] ? n : last;
    }
    while (h->count < last && present[h->count + 1U]) {
        h->count++;
    }
    if (h->count < last) {
        char missing[RECORD_NAME_CAP];
        record_name(h->count + 1U, RECORD_SUFFIX, missing);
        damage(h, missing);
    }
    return true;
}

static LoadResult load(const History *h, const char *name, size_t *length)
{
    CpPlatformFile file = {-1, NULL, false, {0}};
    bool good = true;
    bool complete = false;
    *length = 0U;
    if (cp_platform_file_open_at(&file, &h->dir, name) != CP_FILE_OK) {
        return LOAD_FAILED;
    }
    for (size_t i = 0U; i < sizeof record_text && good && !complete
         && *length < sizeof record_text; ++i) {
        size_t got = 0U;
        good = (bool)(cp_platform_file_read(&file, &record_text[*length],
            sizeof record_text - *length, &got) == CP_FILE_OK);
        complete = (bool)(got == 0U);
        *length += got;
    }
    if (!cp_platform_file_close(&file) || !good) {
        return LOAD_FAILED;
    }
    return complete ? LOAD_OK : LOAD_TOO_LARGE;
}

static bool belongs(const History *h, const CpDecision *d, unsigned number)
{
    return (bool)(d->sequence == number && cp_text_is(d->previous, h->hash)
                  && cp_text_is(d->review, h->review));
}

static void find_authority(const CpAuthoritySource *source, const char *path,
                           size_t length, CpAuthority *authority)
{
    (void)cp_copy(authority->reason, sizeof authority->reason, "no_proof");
    if (source != NULL && source->check != NULL) {
        cp_zero_bytes(authority, sizeof *authority);
        source->check(source->context, path, record_text, length, authority);
    }
}

/* Read the record after those that are good. */
static bool read_next(History *h, unsigned number,
                      const CpAuthoritySource *source, CpDecisionEntry *entry,
                      CpError *error)
{
    char name[RECORD_NAME_CAP];
    char path[CP_PATH_CAP];
    CpError ignored;
    CpSha256 hash;
    size_t length = 0U;
    cp_zero_bytes(entry, sizeof *entry);
    record_name(number, RECORD_SUFFIX, name);
    const LoadResult loaded = load(h, name, &length);
    if (loaded == LOAD_FAILED || !cp_path_join(path, h->path, name)) {
        return unreadable(error);
    }
    if (loaded == LOAD_TOO_LARGE
        || !cp_decision_parse(record_text, length, &entry->decision, &ignored)
        || !belongs(h, &entry->decision, number)) {
        damage(h, name);
        return true;
    }
    cp_sha256_init(&hash);
    cp_sha256_update(&hash, record_text, length);
    cp_sha256_final(&hash, entry->hash);
    find_authority(source, path, length, &entry->authority);
    h->count = number;
    return cp_copy(h->hash, sizeof h->hash, entry->hash);
}

/* Read all records. log is NULL if only the end of the chain is necessary. */
static bool read_history(History *h, const char *directory,
                         const CpAuthoritySource *source, CpDecisionLog *log,
                         CpError *error)
{
    if (!open_history(h, directory, error)) {
        return false;
    }
    if (h->path[0] == '\0') {
        return true;
    }
    if (!scan(h, error)) {
        return false;
    }
    const unsigned count = h->count;
    h->count = 0U;
    for (unsigned n = 1U; n <= count && h->count + 1U == n; ++n) {
        if (!read_next(h, n, source,
                       log == NULL ? &scratch : &log->entries[n - 1U], error)) {
            return false;
        }
    }
    return true;
}

bool cp_decision_log_read(const char *directory,
                          const CpAuthoritySource *source, CpDecisionLog *log,
                          CpError *error)
{
    History h;
    if (directory == NULL || log == NULL || error == NULL) {
        return false;
    }
    /* After a failure, nothing in the log has an effect. */
    log->count = 0U;
    log->damaged = true;
    log->problem[0] = '\0';
    const bool good = read_history(&h, directory, source, log, error);
    if (!cp_platform_dir_close(&h.dir)) {
        return good ? unreadable(error) : false;
    }
    if (good) {
        log->count = h.count;
        log->damaged = h.damaged;
        (void)cp_copy(log->problem, sizeof log->problem, h.problem);
    }
    return good;
}

/* The record has an effect, and it is for this target. */
static bool acts_on(const CpDecisionEntry *entry, const char *id)
{
    const CpDecision *d = &entry->decision;
    if (!entry->authority.proved && d->action != CP_DECISION_REJECT
        && d->action != CP_DECISION_REOPEN) {
        return false;
    }
    for (size_t i = 0U; i < d->target_count; ++i) {
        if (cp_text_is(d->targets[i].id, id)) {
            return true;
        }
    }
    return false;
}

const CpDecisionEntry *cp_decision_last(const CpDecisionLog *log,
                                        const char *id)
{
    if (log == NULL || id == NULL || log->damaged) {
        return NULL;
    }
    for (size_t i = log->count; i > 0U; --i) {
        if (acts_on(&log->entries[i - 1U], id)) {
            return &log->entries[i - 1U];
        }
    }
    return NULL;
}

/* Add */

static bool refuse_damaged(const History *h, CpError *error)
{
    char message[CP_ERROR_CAP];
    CpText text;
    cp_text_init(&text, message, sizeof message);
    cp_text_add(&text, "The history of the decisions is damaged. The first problem is at: ");
    cp_text_add(&text, h->problem);
    cp_error_set(error, CP_STATUS_GATE, "history_damaged", "history_damaged",
        message,
        "Restore the complete '.decisions' directory from your version control. Copperline does not repair a history.");
    return false;
}

/* The record gets its place in the chain, and its bytes go to record_text. */
static bool prepare(const History *h, CpDecision *decision, size_t *length,
                    CpError *error)
{
    if (h->damaged) {
        return refuse_damaged(h, error);
    }
    if (h->count >= (unsigned)CP_DECISION_MAX) {
        return too_many(error);
    }
    if (!cp_text_is(decision->review, h->review)) {
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "other_review",
            "The decision is for another review file than the history.",
            "Give the review file of this history.");
        return false;
    }
    decision->sequence = h->count + 1U;
    return (bool)(cp_copy(decision->previous, sizeof decision->previous,
                          h->hash)
                  && cp_decision_write(decision, record_text,
                                       (size_t)CP_DECISION_BYTES, length,
                                       error));
}

static bool make_directory(History *h, const char *directory)
{
    CpDirRef parent;
    cp_platform_dir_init(&parent);
    const bool made = (bool)(cp_tx_step()
        && cp_platform_dir_open(&parent, h->parent)
        && cp_tx_dir_make(&parent, h->name));
    return (bool)(cp_platform_dir_close(&parent) && made
                  && cp_platform_dir_open(&h->dir, directory)
                  && cp_platform_canonical(h->path, directory));
}

/* Take the first free temporary name. What another command or an interruption
 * left stays there. */
static bool create_unfinished(const History *h, char name[RECORD_NAME_CAP],
                              CpPlatformFile *file)
{
    char suffix[] = UNFINISHED_SUFFIX "0";
    for (int slot = 0; slot < SLOTS; ++slot) {
        suffix[sizeof suffix - 2U] = (char)('0' + slot);
        record_name(h->count + 1U, suffix, name);
        if (cp_platform_entry_kind_at(&h->dir, name) == CP_ENTRY_NONE
            && cp_platform_file_create_at(file, &h->dir, name) == CP_FILE_OK) {
            return true;
        }
    }
    return false;
}

static bool write_unfinished(const History *h, char name[RECORD_NAME_CAP],
                             size_t length)
{
    CpPlatformFile file = {-1, NULL, false, {0}};
    if (!cp_tx_step() || !create_unfinished(h, name, &file)) {
        name[0] = '\0';
        return false;
    }
    const bool good = (bool)(cp_tx_step()
        && cp_platform_file_write(&file, record_text, length) == CP_FILE_OK
        && cp_platform_file_flush(&file));
    return (bool)(cp_platform_file_close(&file) && good);
}

/* Move the complete file to its number. */
static bool publish(const History *h, const char *from, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                    CpError *error)
{
    if (cp_tx_step() && cp_platform_file_move_at(&h->dir, from, &h->dir,
                                                 name)) {
        return true;
    }
    if (cp_platform_entry_kind_at(&h->dir, name) == CP_ENTRY_NONE) {
        return not_written(error);
    }
    cp_error_set(error, CP_STATUS_SCOPE, "history_changed", "history_changed",
        "Another command added a record at the same time. This decision is not in the history.",
        "Read the review again, and then decide again.");
    return false;
}

/* The numbers up to this one have a record, so their unfinished files have no
 * use. A file that stays does no harm. */
static void remove_unfinished(const History *h, unsigned last)
{
    for (size_t i = 0U; i < h->entry_count; ++i) {
        unsigned number = 0U;
        if (name_kind(entry_names[i], &number) == NAME_UNFINISHED
            && number <= last && cp_tx_step()) {
            (void)cp_platform_unlink_at(&h->dir, entry_names[i]);
        }
    }
}

static bool add_record(const History *h, size_t length,
                       char file[CP_PATH_CAP], CpError *error)
{
    char name[RECORD_NAME_CAP];
    char unfinished[RECORD_NAME_CAP];
    record_name(h->count + 1U, RECORD_SUFFIX, name);
    if (!cp_path_join(file, h->path, name)) {
        return not_written(error);
    }
    const bool wrote = write_unfinished(h, unfinished, length);
    if (!wrote || !publish(h, unfinished, name, error)) {
        if (unfinished[0] != '\0' && !cp_tx_stopped()) {
            (void)cp_platform_unlink_at(&h->dir, unfinished);
        }
        return wrote ? false : not_written(error);
    }
    if (!cp_tx_step() || !cp_platform_dir_flush(&h->dir)) {
        return not_confirmed(error);
    }
    remove_unfinished(h, h->count + 1U);
    return true;
}

bool cp_decision_log_add(const char *directory, CpDecision *decision,
                         char file[CP_PATH_CAP], CpError *error)
{
    History h;
    size_t length = 0U;
    if (directory == NULL || decision == NULL || file == NULL
        || error == NULL) {
        return false;
    }
    file[0] = '\0';
    bool good = (bool)(read_history(&h, directory, NULL, NULL, error)
                       && prepare(&h, decision, &length, error));
    if (good && h.path[0] == '\0' && !make_directory(&h, directory)) {
        good = not_written(error);
    }
    good = (bool)(good && add_record(&h, length, file, error));
    if (!cp_platform_dir_close(&h.dir) && good) {
        good = not_confirmed(error);
    }
    if (!good) {
        file[0] = '\0';
    }
    return good;
}
