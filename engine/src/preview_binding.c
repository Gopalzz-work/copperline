#include "preview_binding.h"
#include "inspect.h"
#include "json_pull.h"
#include "json_write.h"
#include "text.h"

enum { MEMBERS = 17, FILE_BYTES = 8192 };

/* One text member of the binding in the fixed order of the digest. */
typedef struct {
    const char *name;
    char *text;
    size_t cap;
} Member;

static bool refuse(CpError *error, CpStatus status, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                   const char *message)
{
    cp_error_set(error, status, status == CP_STATUS_SCOPE ? "stale_preview"
        : (status == CP_STATUS_INPUT ? "invalid_input" : "io_error"),
        reason, message, "Make a new preview, review it, and use its digest.");
    return false;
}

static void list_tool(Member members[4], const char *const names[4],
                      CpPreviewTool *tool)
{
    members[0] = (Member){names[0], tool->version, sizeof tool->version};
    members[1] = (Member){names[1], tool->commit, sizeof tool->commit};
    members[2] = (Member){names[2], tool->symbols, sizeof tool->symbols};
    members[3] = (Member){names[3], tool->footprints, sizeof tool->footprints};
}

static void list_members(CpPreviewBinding *b, Member members[MEMBERS])
{
    static const char *const source[4] = {"source_version", "source_commit",
        "source_symbols", "source_footprints"};
    static const char *const target[4] = {"target_version", "target_commit",
        "target_symbols", "target_footprints"};
    const Member first[9] = {
        {"kind", b->kind, sizeof b->kind},
        {"project", b->project, sizeof b->project},
        {"source", b->source, sizeof b->source},
        {"baseline", b->baseline, sizeof b->baseline},
        {"proposed", b->proposed, sizeof b->proposed},
        {"request", b->request, sizeof b->request},
        {"output", b->output, sizeof b->output},
        {"report", b->report, sizeof b->report},
        {"state", b->state, sizeof b->state}};
    for (size_t i = 0U; i < 9U; ++i) {
        members[i] = first[i];
    }
    list_tool(&members[9], source, &b->source_tool);
    list_tool(&members[13], target, &b->target_tool);
}

void cp_preview_tool_set(CpPreviewTool *tool, const CpCandidate *candidate)
{
    if (tool == NULL || candidate == NULL) {
        return;
    }
    (void)cp_copy(tool->version, sizeof tool->version, candidate->version);
    (void)cp_copy(tool->commit, sizeof tool->commit, candidate->commit);
    (void)cp_copy(tool->symbols, sizeof tool->symbols,
                  candidate->symbols.fingerprint);
    (void)cp_copy(tool->footprints, sizeof tool->footprints,
                  candidate->footprints.fingerprint);
}

bool cp_preview_tool_equal(const CpPreviewTool *left,
                           const CpPreviewTool *right)
{
    return (bool)(cp_text_is(left->version, right->version)
                  && cp_hex_equals_ci(left->commit, right->commit)
                  && cp_text_is(left->symbols, right->symbols)
                  && cp_text_is(left->footprints, right->footprints));
}

/* Names and texts have no line feed, so the lines have one meaning only. */
void cp_preview_digest(const CpPreviewBinding *binding,
                       char out[CP_SHA256_CAP])
{
    CpPreviewBinding copy = *binding;
    Member members[MEMBERS];
    CpSha256 hash;
    list_members(&copy, members);
    cp_sha256_init(&hash);
    cp_sha256_line(&hash, CP_PREVIEW_SCHEMA);
    for (size_t i = 0U; i < (size_t)MEMBERS; ++i) {
        cp_sha256_line(&hash, members[i].name);
        cp_sha256_line(&hash, members[i].text);
    }
    cp_sha256_final(&hash, out);
}

static bool render(const CpPreviewBinding *binding, char *text, size_t cap,
                   size_t *length)
{
    CpPreviewBinding copy = *binding;
    Member members[MEMBERS];
    char digest[CP_SHA256_CAP];
    CpSink sink;
    CpJsonWriter w;
    list_members(&copy, members);
    cp_preview_digest(binding, digest);
    cp_sink_buffer(&sink, text, cap);
    cp_json_write_init_sink(&w, &sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", CP_PREVIEW_SCHEMA);
    cp_json_write_text(&w, "digest", digest);
    for (size_t i = 0U; i < (size_t)MEMBERS; ++i) {
        cp_json_write_text(&w, members[i].name, members[i].text);
    }
    cp_json_write_end(&w);
    *length = sink.len;
    return (bool)(cp_json_write_finish(&w) && !cp_sink_overflowed(&sink));
}

bool cp_preview_store(const char *directory, const CpPreviewBinding *binding,
                      CpError *error)
{
    char text[FILE_BYTES];
    char path[CP_PATH_CAP];
    size_t length = 0U;
    CpPlatformFile file = {-1, NULL, false, {0}};
    if (directory == NULL || binding == NULL || error == NULL) {
        return false;
    }
    if (!render(binding, text, sizeof text, &length)
        || !cp_path_join(path, directory, CP_PREVIEW_FILE)
        || cp_platform_file_create(&file, directory, path) != CP_FILE_OK) {
        return refuse(error, CP_STATUS_INTERNAL, "write_failed",
                      "The binding of the preview cannot be made.");
    }
    const CpFileResult wrote = cp_platform_file_write(&file, text, length);
    if (!cp_platform_file_close(&file) || wrote != CP_FILE_OK) {
        (void)cp_platform_unlink(path);
        return refuse(error, CP_STATUS_INTERNAL, "write_failed",
                      "The binding of the preview cannot be written.");
    }
    return true;
}

static bool read_member(CpJsonPull *pull, CpPreviewBinding *binding,
                        char digest[CP_SHA256_CAP], unsigned *seen)
{
    Member members[MEMBERS + 2];
    char schema[40] = {0};
    list_members(binding, members);
    members[MEMBERS] = (Member){"digest", digest, CP_SHA256_CAP};
    members[MEMBERS + 1] = (Member){"schema", schema, sizeof schema};
    for (unsigned i = 0U; i < (unsigned)MEMBERS + 2U; ++i) {
        if (cp_text_is(pull->text, members[i].name)) {
            const bool good = (bool)(cp_json_pull_once(pull, seen, 1U << i)
                && cp_json_pull_value(pull) && cp_json_pull_string(pull)
                && cp_text_clean(pull->text, members[i].cap, CP_TEXT_NAME)
                && cp_copy(members[i].text, members[i].cap, pull->text));
            return (bool)(good && (i != (unsigned)MEMBERS + 1U
                                   || cp_text_is(schema, CP_PREVIEW_SCHEMA)));
        }
    }
    return false;
}

static bool parse(const char *text, size_t length, CpPreviewBinding *binding,
                  char digest[CP_SHA256_CAP])
{
    /* Too large for the stack. The engine has one thread. */
    static CpJsonPull pull; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    const unsigned all = (1U << ((unsigned)MEMBERS + 2U)) - 1U;
    unsigned seen = 0U;
    if (!cp_json_pull_init(&pull, text, length)
        || !cp_json_pull_object(&pull)) {
        return false;
    }
    for (size_t i = 0U; i <= (size_t)MEMBERS + 2U
         && cp_json_pull_member(&pull); ++i) {
        if (!read_member(&pull, binding, digest, &seen)) {
            return false;
        }
    }
    return (bool)(cp_json_pull_finish(&pull) && seen == all);
}

bool cp_preview_load(const char *directory, CpPreviewBinding *binding,
                     CpError *error)
{
    char text[FILE_BYTES + 1];
    char path[CP_PATH_CAP];
    char stored[CP_SHA256_CAP] = {0};
    char digest[CP_SHA256_CAP];
    size_t length = 0U;
    if (directory == NULL || binding == NULL || error == NULL) {
        return false;
    }
    cp_zero_bytes(binding, sizeof *binding);
    if (!cp_path_join(path, directory, CP_PREVIEW_FILE)
        || cp_project_read_bounded(directory, path, text, (size_t)FILE_BYTES,
                                   &length) != CP_READ_OK) {
        return refuse(error, CP_STATUS_INPUT, "preview_incomplete",
            "The directory has no complete preview.");
    }
    if (!parse(text, length, binding, stored)) {
        return refuse(error, CP_STATUS_INPUT, "invalid_preview",
                      "The binding of the preview is not valid.");
    }
    cp_preview_digest(binding, digest);
    return (bool)(cp_text_is(stored, digest)
                  || refuse(error, CP_STATUS_SCOPE, "preview_changed",
                            "The binding of the preview was changed."));
}
