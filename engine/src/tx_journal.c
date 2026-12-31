#include "tx_journal.h"
#include "json_pull.h"
#include "json_write.h"
#include "text.h"
#include "tx_files.h"

/* Too large for the stack. The engine has one thread. */
static char journal_text[CP_TX_JOURNAL_BYTES + 1]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpJsonPull journal_pull; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

const char *cp_tx_action_name(CpTxAction action)
{
    if (action == CP_TX_REPLACE) {
        return "replace";
    }
    return action == CP_TX_CREATE ? "create" : "delete";
}

static int lower(char c)
{
    return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : (int)c;
}

/* Some file systems have one file for both texts. */
static bool same_file_name(const char *left, const char *right)
{
    size_t i = 0U;
    while (left[i] != '\0' && lower(left[i]) == lower(right[i])) {
        i++;
    }
    return (bool)(lower(left[i]) == lower(right[i]));
}

static bool is_parent(const char *dir, const char *path)
{
    size_t i = 0U;
    while (dir[i] != '\0' && dir[i] == path[i]) {
        i++;
    }
    return (bool)(dir[i] == '\0' && path[i] == '/');
}

static bool entry_ok(const CpTxEntry *entry)
{
    const bool before = cp_sha256_text_ok(entry->before);
    const bool after = cp_sha256_text_ok(entry->after);
    if (!cp_is_relative_name(entry->path)
        || cp_project_file_is_local(entry->path)) {
        return false;
    }
    switch (entry->action) {
    case CP_TX_REPLACE:
        return (bool)(before && after
                      && !cp_text_is(entry->before, entry->after));
    case CP_TX_CREATE:
        return (bool)(entry->before[0] == '\0' && after);
    case CP_TX_DELETE:
        return (bool)(before && entry->after[0] == '\0');
    default:
        return false;
    }
}

static bool dir_ok(const CpTxPlan *plan, const char *dir)
{
    for (size_t i = 0U; i < plan->count; ++i) {
        if (plan->entries[i].action == CP_TX_CREATE
            && is_parent(dir, plan->entries[i].path)) {
            return cp_is_relative_name(dir);
        }
    }
    return false;
}

/* The entry has another name than each entry before it. */
static bool name_is_new(const CpTxPlan *plan, size_t index)
{
    for (size_t i = 0U; i < index; ++i) {
        if (same_file_name(plan->entries[i].path, plan->entries[index].path)) {
            return false;
        }
    }
    return true;
}

bool cp_tx_journal_ok(const CpTxJournal *journal)
{
    const CpTxPlan *plan = &journal->plan;
    if (plan->count == 0U || plan->count > (size_t)CP_TX_MAX_ENTRIES
        || journal->dir_count > (size_t)CP_TX_MAX_DIRS
        || !cp_text_is_name(plan->kind)
        || !cp_sha256_text_ok(plan->preview)) {
        return false;
    }
    for (size_t i = 0U; i < plan->count; ++i) {
        if (!entry_ok(&plan->entries[i]) || !name_is_new(plan, i)) {
            return false;
        }
    }
    for (size_t i = 0U; i < journal->dir_count; ++i) {
        if (!dir_ok(plan, journal->dirs[i])) {
            return false;
        }
    }
    return true;
}

bool cp_tx_journal_write(const CpDirRef *dir, const CpTxJournal *journal)
{
    CpSink sink;
    CpJsonWriter w;
    cp_sink_buffer(&sink, journal_text, sizeof journal_text - 1U);
    cp_json_write_init_sink(&w, &sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", CP_TX_JOURNAL_SCHEMA);
    cp_json_write_text(&w, "kind", journal->plan.kind);
    cp_json_write_text(&w, "preview", journal->plan.preview);
    cp_json_write_array(&w, "directories");
    for (size_t i = 0U; i < journal->dir_count; ++i) {
        cp_json_write_text(&w, NULL, journal->dirs[i]);
    }
    cp_json_write_end(&w);
    cp_json_write_array(&w, "files");
    for (size_t i = 0U; i < journal->plan.count; ++i) {
        const CpTxEntry *entry = &journal->plan.entries[i];
        cp_json_write_object(&w, NULL);
        cp_json_write_text(&w, "path", entry->path);
        cp_json_write_text(&w, "action", cp_tx_action_name(entry->action));
        cp_json_write_text(&w, "before", entry->before);
        cp_json_write_text(&w, "after", entry->after);
        cp_json_write_end(&w);
    }
    cp_json_write_end(&w);
    cp_json_write_end(&w);
    return (bool)(cp_json_write_finish(&w) && !cp_sink_overflowed(&sink)
        && cp_tx_file_put(dir, CP_TX_JOURNAL_FILE, journal_text, sink.len));
}

static bool read_text(CpJsonPull *p, char *out, size_t cap)
{
    return (bool)((cp_json_pull_value(p) && cp_json_pull_string(p)
                   && cp_copy(out, cap, p->text)) || cp_json_pull_fail(p));
}

static bool read_action(CpJsonPull *p, CpTxAction *action)
{
    char text[16];
    if (!read_text(p, text, sizeof text)) {
        return false;
    }
    for (unsigned i = 0U; i <= (unsigned)CP_TX_DELETE; ++i) {
        if (cp_text_is(text, cp_tx_action_name((CpTxAction)i))) {
            *action = (CpTxAction)i;
            return true;
        }
    }
    return cp_json_pull_fail(p);
}

static bool read_entry(CpJsonPull *p, CpTxEntry *entry)
{
    unsigned seen = 0U;
    bool good = cp_json_pull_object(p);
    for (size_t i = 0U; i < 5U && good && cp_json_pull_member(p); ++i) {
        if (cp_text_is(p->text, "path")) {
            good = (bool)(cp_json_pull_once(p, &seen, 1U)
                          && read_text(p, entry->path, sizeof entry->path));
        } else if (cp_text_is(p->text, "action")) {
            good = (bool)(cp_json_pull_once(p, &seen, 2U)
                          && read_action(p, &entry->action));
        } else if (cp_text_is(p->text, "before")) {
            good = (bool)(cp_json_pull_once(p, &seen, 4U)
                && read_text(p, entry->before, sizeof entry->before));
        } else if (cp_text_is(p->text, "after")) {
            good = (bool)(cp_json_pull_once(p, &seen, 8U)
                && read_text(p, entry->after, sizeof entry->after));
        } else {
            good = cp_json_pull_fail(p);
        }
    }
    return (bool)(good && !p->failed && seen == 15U);
}

static bool read_files(CpJsonPull *p, CpTxPlan *plan)
{
    bool good = (bool)(cp_json_pull_value(p) && cp_json_pull_array(p));
    while (good && cp_json_pull_item(p)) {
        good = (bool)(plan->count < (size_t)CP_TX_MAX_ENTRIES
                      && read_entry(p, &plan->entries[plan->count]));
        plan->count += good ? 1U : 0U;
    }
    return (bool)(good && !p->failed);
}

static bool read_dirs(CpJsonPull *p, CpTxJournal *journal)
{
    bool good = (bool)(cp_json_pull_value(p) && cp_json_pull_array(p));
    while (good && cp_json_pull_item(p)) {
        good = (bool)(journal->dir_count < (size_t)CP_TX_MAX_DIRS
            && cp_json_pull_string(p)
            && cp_copy(journal->dirs[journal->dir_count],
                       sizeof journal->dirs[0], p->text));
        journal->dir_count += good ? 1U : 0U;
    }
    return (bool)(good && !p->failed);
}

static bool read_member(CpJsonPull *p, CpTxJournal *journal, unsigned *seen)
{
    CpTxPlan *plan = &journal->plan;
    char schema[40];
    if (cp_text_is(p->text, "schema")) {
        return (bool)(cp_json_pull_once(p, seen, 1U)
                      && read_text(p, schema, sizeof schema)
                      && cp_text_is(schema, CP_TX_JOURNAL_SCHEMA));
    }
    if (cp_text_is(p->text, "kind")) {
        return (bool)(cp_json_pull_once(p, seen, 2U)
                      && read_text(p, plan->kind, sizeof plan->kind));
    }
    if (cp_text_is(p->text, "preview")) {
        return (bool)(cp_json_pull_once(p, seen, 4U)
                      && read_text(p, plan->preview, sizeof plan->preview));
    }
    if (cp_text_is(p->text, "directories")) {
        return (bool)(cp_json_pull_once(p, seen, 8U) && read_dirs(p, journal));
    }
    return (bool)(cp_text_is(p->text, "files")
                  && cp_json_pull_once(p, seen, 16U) && read_files(p, plan));
}

static bool load_text(const CpDirRef *dir, size_t *length)
{
    CpPlatformFile file = {-1, NULL, false, {0}};
    bool complete = false;
    bool good = (bool)(cp_platform_file_open_at(&file, dir, CP_TX_JOURNAL_FILE)
                       == CP_FILE_OK);
    if (!good) {
        return false;
    }
    *length = 0U;
    for (size_t i = 0U; i < sizeof journal_text && good && !complete; ++i) {
        size_t got = 0U;
        good = (bool)(cp_platform_file_read(&file, &journal_text[*length],
            sizeof journal_text - *length, &got) == CP_FILE_OK);
        complete = (bool)(got == 0U);
        *length += got;
        good = (bool)(good && *length < sizeof journal_text);
    }
    return (bool)(cp_platform_file_close(&file) && good && complete);
}

bool cp_tx_journal_read(const CpDirRef *dir, CpTxJournal *journal)
{
    size_t length = 0U;
    unsigned seen = 0U;
    cp_zero_bytes(journal, sizeof *journal);
    if (!load_text(dir, &length)
        || !cp_json_pull_init(&journal_pull, journal_text, length)
        || !cp_json_pull_object(&journal_pull)) {
        return false;
    }
    for (size_t i = 0U; i < 6U && cp_json_pull_member(&journal_pull); ++i) {
        if (!read_member(&journal_pull, journal, &seen)) {
            return false;
        }
    }
    return (bool)(cp_json_pull_finish(&journal_pull) && seen == 31U
                  && cp_tx_journal_ok(journal));
}
