/* TEMPORARY. The join of ticket #25 replaces this file with
 * engine/src/decision_record.c and engine/src/decision_log.c.
 *
 * It has the behaviour of engine/src/decision.h that the review needs, with a
 * private format: a record is the bytes of a CpDecision, and not JSON. The tests
 * use only the functions of decision.h, so they do not depend on the format. */
#include <stdio.h>
#include <time.h>
#include "../src/decision.h"
#include "../src/inspect.h"
#include "../src/platform/platform.h"
#include "../src/text.h"

enum { NAMES = CP_DECISION_MAX + 1 };

const char *cp_decision_action_name(CpDecisionAction action)
{
    static const char *const names[] = {"approve", "reject", "waive",
                                        "reopen"};
    return names[action];
}

bool cp_decision_directory(const char *review, char out[CP_PATH_CAP])
{
    static const char tail[] = ".review.json";
    size_t length = 0U;
    while (review[length] != '\0') {
        length++;
    }
    if (length < sizeof tail || length >= (size_t)CP_PATH_CAP
        || !cp_text_is(&review[length - (sizeof tail - 1U)], tail)
        || !cp_copy(out, CP_PATH_CAP, review)) {
        return false;
    }
    out[length - (sizeof tail - 1U)] = '\0';
    return cp_append(out, CP_PATH_CAP, ".decisions");
}

static bool record_path(const char *directory, size_t number,
                        char out[CP_PATH_CAP])
{
    char name[16];
    CpText text;
    cp_text_init(&text, name, sizeof name);
    cp_text_add(&text, number < 10U ? "000" : (number < 100U ? "00" : "0"));
    cp_text_uint(&text, number);
    cp_text_add(&text, ".json");
    return (bool)(!text.failed && cp_path_join(out, directory, name));
}

static bool read_entry(const char *directory, size_t number,
                       const CpAuthoritySource *source, CpDecisionLog *log)
{
    static union {
        CpDecision decision;
        char bytes[sizeof(CpDecision) + 1U];
    } record;
    char path[CP_PATH_CAP];
    size_t length = 0U;
    CpDecisionEntry *entry = &log->entries[number - 1U];
    CpSha256 hash;
    if (!record_path(directory, number, path)
        || cp_project_read_bounded(directory, path, record.bytes,
               sizeof(CpDecision), &length) != CP_READ_OK
        || length != sizeof(CpDecision)
        || record.decision.sequence != (unsigned)number
        || !cp_text_is(record.decision.previous,
                       number == 1U ? "" : log->entries[number - 2U].hash)) {
        return false;
    }
    entry->decision = record.decision;
    cp_sha256_init(&hash);
    cp_sha256_update(&hash, record.bytes, length);
    cp_sha256_final(&hash, entry->hash);
    cp_zero_bytes(&entry->authority, sizeof entry->authority);
    if (source != NULL) {
        source->check(source->context, path, record.bytes, length,
                      &entry->authority);
    } else {
        (void)cp_copy(entry->authority.reason, sizeof entry->authority.reason,
                      "no_proof");
    }
    return true;
}

bool cp_decision_log_read(const char *directory,
                          const CpAuthoritySource *source, CpDecisionLog *log,
                          CpError *error)
{
    static char names[NAMES][CP_NAME_CAP];
    size_t listed = 0U;
    (void)error;
    log->count = 0U;
    log->damaged = false;
    log->problem[0] = '\0';
    if (cp_platform_entry_kind(directory) == CP_ENTRY_NONE) {
        return true;
    }
    if (cp_platform_list_names(directory, names, (size_t)NAMES, &listed)
        != CP_SCAN_OK) {
        log->damaged = true;
        return true;
    }
    cp_name_sort(names, listed);
    while (log->count < listed && log->count < (size_t)CP_DECISION_MAX) {
        if (!read_entry(directory, log->count + 1U, source, log)) {
            log->damaged = true;
            (void)cp_copy(log->problem, sizeof log->problem,
                          names[log->count]);
            return true;
        }
        log->count++;
    }
    return true;
}

bool cp_decision_log_add(const char *directory, CpDecision *decision,
                         char file[CP_PATH_CAP], CpError *error)
{
    static CpDecisionLog log;
    if (!cp_decision_log_read(directory, NULL, &log, error) || log.damaged
        || log.count >= (size_t)CP_DECISION_MAX) {
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input",
                     "history_damaged", "The history is damaged.", "-");
        return false;
    }
    (void)cp_platform_mkdir(directory);
    decision->sequence = (unsigned)log.count + 1U;
    (void)cp_copy(decision->previous, sizeof decision->previous,
                  log.count == 0U ? "" : log.entries[log.count - 1U].hash);
    if (!record_path(directory, log.count + 1U, file)) {
        return false;
    }
    FILE *out = fopen(file, "wb");
    if (out == NULL) {
        return false;
    }
    const bool wrote = (bool)(fwrite(decision, sizeof *decision, 1U, out)
                              == 1U);
    return (bool)(fclose(out) == 0 && wrote);
}

bool cp_decision_today(char out[CP_DECISION_DATE_CAP])
{
    const time_t now = time(NULL);
    const struct tm *utc = gmtime(&now);
    return (bool)(utc != NULL
                  && strftime(out, CP_DECISION_DATE_CAP, "%Y-%m-%d", utc)
                     == 10U);
}

bool cp_decision_expired(const CpDecision *decision, const char *manifest, // NOLINT(bugprone-easily-swappable-parameters)
                         const char *today)
{
    return cp_text_is(decision->expires, "revision")
        ? (bool)!cp_text_is(decision->manifest, manifest)
        : (bool)(cp_string_compare(today, decision->expires) > 0);
}

const CpDecisionEntry *cp_decision_last(const CpDecisionLog *log,
                                        const char *id)
{
    const CpDecisionEntry *last = NULL;
    for (size_t i = 0U; !log->damaged && i < log->count; ++i) {
        const CpDecisionEntry *entry = &log->entries[i];
        const CpDecisionAction action = entry->decision.action;
        const bool effect = (bool)(entry->authority.proved
            || action == CP_DECISION_REJECT || action == CP_DECISION_REOPEN);
        for (size_t k = 0U; effect && k < entry->decision.target_count; ++k) {
            last = cp_text_is(entry->decision.targets[k].id, id) ? entry
                                                                : last;
        }
    }
    return last;
}
