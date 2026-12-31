#include "handoff_internal.h"
#include "json_pull.h"
#include "text.h"

/* The reader of the list of a package. Copperline wrote this file, so each
 * difference from its form is an error. */

/* Too large for the stack. The engine has one thread. */
static CpJsonPull pull; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

typedef struct {
    const char *name;
    char *out;
    size_t cap;
} TextMember;

static bool take_text(char *out, size_t cap)
{
    return (bool)(cp_json_pull_string(&pull)
                  && cp_text_clean(pull.text, cap, CP_TEXT_NAME)
                  && cp_copy(out, cap, pull.text));
}

/* Read the value of the open member if its name is in the table. Set found. */
static bool take_named(const TextMember *members, size_t count,
                       unsigned *seen, bool *found)
{
    size_t i = 0U;
    while (i < count && !cp_text_is(pull.text, members[i].name)) {
        i++;
    }
    *found = (bool)(i < count);
    return (bool)(!*found
                  || (cp_json_pull_once(&pull, seen, 1U << i)
                      && cp_json_pull_value(&pull)
                      && take_text(members[i].out, members[i].cap)));
}

/* Files */

static bool read_file(CpHandoffList *list)
{
    enum { TEXTS = 4 };
    const unsigned all = (1U << (unsigned)TEXTS << 1U) - 1U;
    if (list->files.count >= (size_t)CP_HANDOFF_MAX_FILES
        || !cp_json_pull_object(&pull)) {
        return false;
    }
    CpHandoffFile *file = &list->files.files[list->files.count];
    const TextMember members[TEXTS] = {
        {"path", file->path, sizeof file->path},
        {"role", file->role, sizeof file->role},
        {"id", file->id, sizeof file->id},
        {"sha256", file->hash, sizeof file->hash}};
    unsigned seen = 0U;
    unsigned bytes = 0U;
    cp_zero_bytes(file, sizeof *file);
    while (cp_json_pull_member(&pull)) {
        const bool size = cp_text_is(pull.text, "bytes");
        bool found = false;
        if (!take_named(members, (size_t)TEXTS, &seen, &found)
            || (!found && !size)
            || (size && !(cp_json_pull_once(&pull, &seen, 1U << (unsigned)TEXTS)
                          && cp_json_pull_value(&pull)
                          && cp_json_pull_unsigned(&pull, &bytes)))) {
            return false;
        }
    }
    file->bytes = bytes;
    if (pull.failed || seen != all || !cp_is_relative_name(file->path)
        || !cp_sha256_text_ok(file->hash)
        || cp_handoff_find(&list->files, file->path) < list->files.count) {
        return false;
    }
    list->files.count++;
    return true;
}

static bool read_files(CpHandoffList *list)
{
    bool good = cp_json_pull_array(&pull);
    while (good && cp_json_pull_item(&pull)) {
        good = read_file(list);
    }
    return (bool)(good && !pull.failed);
}

/* Document */

/* The members that a check does not use. It makes the complete list again and
 * compares the bytes, so a changed one is found there. */
static bool is_other(const char *name)
{
    static const char *const names[] = {"scope", "missing", "blocking",
        "decisions", "later"};
    size_t i = 0U;
    while (i < sizeof names / sizeof names[0] && !cp_text_is(name, names[i])) {
        i++;
    }
    return (bool)(i < sizeof names / sizeof names[0]);
}

static bool read_member(CpHandoffList *list, const TextMember *members,
                        size_t count, unsigned *seen)
{
    const unsigned complete = 1U << count;
    const unsigned files = complete << 1U;
    const bool is_complete = cp_text_is(pull.text, "complete");
    const bool is_files = cp_text_is(pull.text, "files");
    const bool other = is_other(pull.text);
    bool found = false;
    const bool good = take_named(members, count, seen, &found);
    if (!good || found) {
        return good;
    }
    if (is_complete) {
        return (bool)(cp_json_pull_once(&pull, seen, complete)
                      && cp_json_pull_value(&pull)
                      && cp_json_pull_boolean(&pull, &list->complete));
    }
    if (is_files) {
        return (bool)(cp_json_pull_once(&pull, seen, files)
                      && cp_json_pull_value(&pull) && read_files(list));
    }
    return (bool)(other && cp_json_pull_value(&pull)
                  && cp_json_pull_skip(&pull));
}

static bool read_document(CpHandoffList *list)
{
    enum { TEXTS = 6 };
    char schema[CP_NAME_CAP] = {0};
    char mark[CP_NAME_CAP] = {0};
    const unsigned all = (1U << (unsigned)TEXTS << 2U) - 1U;
    const TextMember members[TEXTS] = {
        {"schema", schema, sizeof schema},
        {"engine_version", list->engine, sizeof list->engine},
        {"review", list->review, sizeof list->review},
        {"project", list->project, sizeof list->project},
        {"manifest", list->manifest, sizeof list->manifest},
        {"mark", mark, sizeof mark}};
    unsigned seen = 0U;
    if (!cp_json_pull_object(&pull)) {
        return false;
    }
    while (cp_json_pull_member(&pull)) {
        if (!read_member(list, members, (size_t)TEXTS, &seen)) {
            return false;
        }
    }
    list->approved = cp_text_is(mark, "approved");
    return (bool)(cp_json_pull_finish(&pull) && seen == all
                  && cp_text_is(schema, CP_HANDOFF_SCHEMA)
                  && (list->approved || cp_text_is(mark, "draft"))
                  && cp_is_relative_name(list->review)
                  && cp_sha256_text_ok(list->manifest));
}

bool cp_handoff_parse(const char *text, size_t length, CpHandoffList *list,
                      CpError *error)
{
    if (text == NULL || list == NULL || error == NULL) {
        return false;
    }
    list->files.count = 0U;
    list->review[0] = '\0';
    list->project[0] = '\0';
    list->manifest[0] = '\0';
    list->engine[0] = '\0';
    list->approved = false;
    list->complete = false;
    if (cp_json_pull_init(&pull, text, length) && read_document(list)) {
        return true;
    }
    list->files.count = 0U;
    list->approved = false;
    list->complete = false;
    cp_error_set(error, CP_STATUS_GATE, "failed_gate", "invalid_list",
        "The file " CP_HANDOFF_LIST " is not one that Copperline wrote.",
        "Write a new package with 'copperline generate handoff'.");
    return false;
}
