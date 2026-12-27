#include "handoff_internal.h"
#include <stdlib.h>
#include "inspect.h"
#include "text.h"

/* Write a package. All files go to a staging directory. Copperline reads the
 * review again there, so the package proves the same as its source. The list of
 * the files is the last file, and then the directory gets its name. */

static const char changed_again[] =
    "Stop other programs that change these files, and run the command again. Nothing was written.";

#ifdef COPPERLINE_TEST_FAULTS
/* End the process without a cleanup, as after a loss of power. */
static void test_stop(size_t copied)
{
    char wanted[16];
    char digits[24];
    CpText text;
    cp_text_init(&text, digits, sizeof digits);
    cp_text_uint(&text, (unsigned long long)copied);
    if (cp_platform_env_get("COPPERLINE_TEST_HANDOFF_STOP", wanted,
                            sizeof wanted) == CP_ENV_OK
        && cp_text_is(wanted, digits)) {
        _Exit(9);
    }
}
#endif

static bool read_file(CpHandoff *h, const char *root, const char *path, // NOLINT(bugprone-easily-swappable-parameters)
                      size_t *length)
{
    const CpReadStatus status = cp_project_read_bounded(root, path, h->text,
        (size_t)CP_MAX_TREE_FILE_BYTES, length);
    /* A review can have a larger board. */
    if (status == CP_READ_LIMIT) {
        return cp_handoff_refuse(h, CP_STATUS_INPUT, "limit_exceeded",
            "A file of the review has more than 16 MiB, so a package cannot have it.",
            "Use a review of a copy of the project without this file.");
    }
    return (bool)(status == CP_READ_OK
        || cp_handoff_refuse(h, CP_STATUS_INPUT, "file_changed",
            "A file of the review cannot be read again.", changed_again));
}

/* source_root is the directory of the review that Copperline copies. */
static bool copy_file(CpHandoff *h, const char *source_root, // NOLINT(bugprone-easily-swappable-parameters)
                      const CpHandoffFile *file)
{
    char joined[CP_PATH_CAP];
    char path[CP_PATH_CAP];
    char hash[CP_SHA256_CAP];
    CpSha256 state;
    size_t length = 0U;
    if (!cp_path_join(joined, source_root, file->path)
        || !cp_platform_canonical(path, joined)) {
        return cp_handoff_refuse(h, CP_STATUS_INPUT, "file_changed",
            "A file of the review cannot be read again.", changed_again);
    }
    if (!read_file(h, source_root, path, &length)) {
        return false;
    }
    cp_sha256_init(&state);
    cp_sha256_update(&state, h->text, length);
    cp_sha256_final(&state, hash);
    if (!cp_text_is(hash, file->hash)) {
        return cp_handoff_refuse(h, CP_STATUS_INPUT, "file_changed",
            "A file of the review changed while Copperline copied it.",
            changed_again);
    }
    return cp_output_put(&h->stage, file->path, h->text, length, &h->error);
}

static bool copy_files(CpHandoff *h, const char *source_root)
{
    for (size_t i = 0U; i < h->files.count; ++i) {
        if (!copy_file(h, source_root, &h->files.files[i])) {
            return false;
        }
#ifdef COPPERLINE_TEST_FAULTS
        test_stop(i + 1U);
#endif
    }
    return true;
}

/* Decisions */

/* A record without a signature has no second file. */
static bool copy_record(CpHandoff *h, const char *source_root, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *name, bool required)
{
    char path[CP_PATH_CAP];
    size_t length = 0U;
    if (!cp_path_join(path, source_root, name)) {
        return cp_handoff_refuse(h, CP_STATUS_INPUT, "limit_exceeded",
            "The path of a decision is too long.", "Use a shorter path.");
    }
    if (!required && cp_platform_entry_kind(path) == CP_ENTRY_NONE) {
        return true;
    }
    return (bool)(read_file(h, source_root, path, &length)
                  && cp_output_put(&h->stage, name, h->text, length,
                                   &h->error));
}

static bool copy_decisions(CpHandoff *h, const char *source_root, size_t count) // NOLINT(bugprone-easily-swappable-parameters)
{
    char directory[CP_NAME_CAP];
    char name[CP_SHEET_FILE_CAP];
    if (!cp_handoff_decisions(&h->review, directory)) {
        return false;
    }
    for (size_t i = 1U; i <= count; ++i) {
        CpText text;
        cp_text_init(&text, name, sizeof name);
        cp_text_add(&text, directory);
        cp_text_char(&text, '/');
        for (size_t scale = 1000U; scale > i; scale /= 10U) {
            cp_text_char(&text, '0');
        }
        cp_text_uint(&text, (unsigned long long)i);
        cp_text_add(&text, ".json");
        if (text.failed || !copy_record(h, source_root, name, true)) {
            return false;
        }
        cp_text_add(&text, ".sig");
        if (text.failed || !copy_record(h, source_root, name, false)) {
            return false;
        }
    }
    return true;
}

/* The copy must prove the same as the source, with the same rules. */
static bool read_again(CpHandoff *h, const CpAuthoritySource *source)
{
    char manifest[CP_SHA256_CAP];
    char name[CP_NAME_CAP];
    char path[CP_PATH_CAP];
    const bool approved = h->review.approved;
    if (!cp_copy(manifest, sizeof manifest, h->review.manifest)
        || !cp_copy(name, sizeof name, h->review.name)
        || !cp_path_join(path, h->stage.path, name)) {
        return cp_handoff_refuse(h, CP_STATUS_INPUT, "limit_exceeded",
            "The path of the package is too long.", "Use a shorter path.");
    }
    if (!cp_review_read(path, source, &h->review)
        || !cp_text_is(manifest, h->review.manifest)
        || approved != h->review.approved) {
        return cp_handoff_refuse(h, CP_STATUS_INTERNAL, "copy_differs",
            "The review of the copied files gives another result than the review of the source.",
            changed_again);
    }
    return cp_handoff_collect(h);
}

/* Derived files */

/* Make a file in h->text. */
static bool derive(CpHandoff *h, void (*write)(const CpHandoff *, CpSink *),
                   size_t *length, char hash[CP_SHA256_CAP])
{
    CpSink sink;
    CpSha256 state;
    cp_sink_buffer(&sink, h->text, sizeof h->text);
    write(h, &sink);
    if (sink.failed || cp_sink_overflowed(&sink)) {
        return cp_handoff_refuse(h, CP_STATUS_INPUT, "limit_exceeded",
            "A file of the package is larger than the documented limit.",
            "Use fewer inputs, and run the command again.");
    }
    cp_sha256_init(&state);
    cp_sha256_update(&state, h->text, sink.len);
    cp_sha256_final(&state, hash);
    *length = sink.len;
    return true;
}

typedef struct {
    const char *name;
    void (*write)(const CpHandoff *, CpSink *);
} DerivedFile;

/* The list is the last file, and it has no line for itself. */
static bool derive_one(CpHandoff *h, const DerivedFile *file,
                       CpHandoffTake take)
{
    char hash[CP_SHA256_CAP];
    size_t length = 0U;
    const size_t at = h->files.count;
    if (!derive(h, file->write, &length, hash)
        || !take(h, file->name, length, hash)) {
        return false;
    }
    if (cp_text_is(file->name, CP_HANDOFF_LIST)) {
        return true;
    }
    if (!cp_handoff_add(h, &h->files, file->name, CP_HANDOFF_DERIVED, "",
                        hash)) {
        return false;
    }
    h->files.files[at].bytes = (unsigned long long)length;
    return true;
}

bool cp_handoff_derive_all(CpHandoff *h, CpHandoffTake take)
{
    static const DerivedFile files[] = {
        {CP_HANDOFF_MATRIX, cp_handoff_write_matrix},
        {CP_HANDOFF_DRAFT, cp_handoff_write_draft},
        {CP_HANDOFF_PAGE, cp_handoff_write_page},
        {CP_HANDOFF_LIST, cp_handoff_write_list}};
    for (size_t i = 0U; i < sizeof files / sizeof files[0]; ++i) {
        const bool wanted = (bool)(!h->mark
            || !cp_text_is(files[i].name, CP_HANDOFF_DRAFT));
        if (wanted && !derive_one(h, &files[i], take)) {
            return false;
        }
    }
    return true;
}

static bool put_derived(CpHandoff *h, const char *name, size_t length, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *hash)
{
    (void)hash;
    return cp_output_put(&h->stage, name, h->text, length, &h->error);
}

static bool write_package(CpHandoff *h, const CpAuthoritySource *source)
{
    char source_root[CP_PATH_CAP];
    const size_t records = h->review.log.count;
    return (bool)(cp_copy(source_root, sizeof source_root, h->review.root)
        && copy_files(h, source_root)
        && copy_decisions(h, source_root, records)
        && read_again(h, source)
        && cp_handoff_derive_all(h, put_derived)
        && cp_output_publish(&h->stage, &h->error));
}

static bool read_source(CpHandoff *h, const CpHandoffRequest *request,
                        const CpAuthoritySource *source)
{
    char summary[CP_SUMMARY_CAP];
    if (!cp_review_read(request->input, source, &h->review)) {
        h->error = h->review.error;
        return false;
    }
    if (h->review.log.damaged) {
        return cp_handoff_refuse(h, CP_STATUS_GATE, "history_damaged",
            "The history of the decisions is damaged, so no package can have it.",
            "Run 'copperline review <file>' to see the first damaged file, and restore the history.");
    }
    if (!cp_handoff_collect(h)) {
        return false;
    }
    if (request->require_approved && !h->approved) {
        cp_review_summary(&h->review, summary);
        return cp_handoff_refuse(h, CP_STATUS_GATE, "not_approved",
            h->review.approved ? "The package would be incomplete."
                               : summary,
            "Nothing was written. Without '--require approved' the command writes a draft for the review of a person.");
    }
    return true;
}

CpStatus cp_handoff_generate(const CpHandoffRequest *request,
                             const CpAuthoritySource *source, CpHandoff *h)
{
    if (request == NULL || request->input == NULL || request->output == NULL
        || h == NULL) {
        return CP_STATUS_INTERNAL;
    }
    cp_handoff_start(h, true);
    if (read_source(h, request, source)
        && cp_output_open(&h->stage, request->output, h->review.root,
                          &h->error)) {
        h->written = write_package(h, source);
        (void)cp_copy(h->name, sizeof h->name, h->stage.base);
        (void)cp_output_close(&h->stage, &h->error);
    }
    if (h->written && !h->complete) {
        (void)cp_handoff_refuse(h, CP_STATUS_GATE, "incomplete_handoff",
            "The package was written, but it is not complete. See 'missing' and 'blocking'.",
            "Add each missing file and correct each result, and write a new package.");
    }
    if (!h->written && h->error.status == CP_STATUS_OK) {
        (void)cp_handoff_refuse(h, CP_STATUS_INTERNAL, "internal",
            "The package cannot be written.",
            "Report this defect with the command that you used.");
    }
    return h->error.status;
}
