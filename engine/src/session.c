#include <stddef.h>
#include <string.h>
#include "command_storage.h"
#include "platform/platform.h"
#include "session.h"
#include "text.h"
#include "toolchain_cache.h"

#ifdef COPPERLINE_TEST_FAULTS
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static void (*test_hook)(void);

void cp_test_session_hook(void (*hook)(void))
{
    test_hook = hook;
}
#endif

/* No operation of the MCP server can write to the kept project. */
_Static_assert(offsetof(CpMcpServerStorage, native) >= sizeof(CpMcpStorage),
               "the session shares its storage with an operation");

/* The source of one read. With an edit, the texts of the known model are the
 * source, and with NULL the files on the disk. */
typedef struct {
    CpSession *session;
    CpSessionModel *model;
    const CpSessionModel *known;
    const CpSessionEdit *edit;
    CpSchemError *error;
    int same;
} Source;

static const char recovery[] =
    "Run the operation again. It then reads the files that are there now.";

static bool refuse(CpSchemError *error, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                   const char *subject, const char *message)
{
    if (error->error.status == CP_STATUS_OK) {
        CpText text;
        cp_error_set(&error->error, CP_STATUS_SCOPE, "stale_or_out_of_scope",
                     reason, message, recovery);
        cp_text_init(&text, error->subject, sizeof error->subject);
        cp_text_add(&text, subject);
    }
    return false;
}

static bool stale(CpSchemError *error, const char *subject)
{
    return refuse(error, "stale_result", subject,
        "A file of the project changed during the operation. Copperline discarded the result.");
}

static bool equal_bytes(const char *left, const char *right, size_t length)
{
    return (bool)(length == 0U || memcmp(left, right, length) == 0);
}

CpSession *cp_session(void)
{
    return &cp_command_storage.mcp.native.session;
}

const CpSessionModel *cp_session_model(const CpSession *session)
{
    return &session->models[session->current];
}

const CpSessionModel *cp_session_edited(const CpSession *session)
{
    return &session->models[1U - session->current];
}

int cp_session_file(const CpSessionModel *model, const char *name)
{
    for (size_t i = 0U; i < model->file_count; ++i) {
        if (cp_text_is(model->project.files[i].name, name)) {
            return (int)i;
        }
    }
    return CP_SCHEM_NONE;
}

void cp_session_forget(CpSession *session)
{
    for (size_t i = 0U; i < (size_t)CP_SESSION_MODELS; ++i) {
        session->models[i].ready = false;
    }
    cp_toolchain_cache_forget();
}

/* Texts */

static bool read_file(CpSession *s, const char *name, char *text, size_t cap,
                      size_t *length)
{
    char path[CP_PATH_CAP];
    return (bool)(cp_path_join(path, s->context.root_dir, name)
                  && cp_project_read_bounded(s->context.root_dir, path, text,
                                             cap, length) == CP_READ_OK);
}

/* Read one sheet from the disk, or take it from the current model for an edit. */
static bool get_text(Source *source, const char *name, char *text, size_t cap,
                     size_t *length)
{
    const CpSessionEdit *edit = source->edit;
    if (edit == NULL) {
        source->session->work.files_compared++;
        return read_file(source->session, name, text, cap, length);
    }
    const bool changed = cp_text_is(edit->file, name);
    const char *from = edit->text;
    *length = edit->length;
    if (!changed) {
        const int index = cp_session_file(source->known, name);
        if (index == CP_SCHEM_NONE) {
            return false;
        }
        from = &source->known->texts[source->known->files[index].start];
        *length = source->known->files[index].length;
    }
    if (*length > cap) {
        return false;
    }
    cp_copy_bytes(text, from, *length);
    text[*length] = '\0';
    return true;
}

static int find_same(const CpSessionModel *known, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                     const char *text, size_t length)
{
    const int index = known == NULL ? CP_SCHEM_NONE
                                    : cp_session_file(known, name);
    if (index == CP_SCHEM_NONE || known->files[index].length != length
        || !equal_bytes(&known->texts[known->files[index].start], text,
                        length)) {
        return CP_SCHEM_NONE;
    }
    return index;
}

/* Keep the text and its digest. A text that did not change keeps its digest. */
static bool keep_text(Source *source, const char *text, size_t length)
{
    CpSessionModel *m = source->model;
    if (m->file_count >= (size_t)CP_READ_MAX_FILES
        || length > sizeof m->texts - m->text_bytes) {
        return cp_schem_limit(source->error, "project");
    }
    CpSessionText *item = &m->files[m->file_count];
    item->start = m->text_bytes;
    item->length = length;
    cp_copy_bytes(&m->texts[item->start], text, length);
    if (source->same != CP_SCHEM_NONE) {
        cp_copy_bytes(item->sha256, source->known->files[source->same].sha256,
                     sizeof item->sha256);
    } else {
        CpSha256 hash;
        cp_sha256_init(&hash);
        cp_sha256_update(&hash, text, length);
        cp_sha256_final(&hash, item->sha256);
    }
    m->text_bytes += length;
    m->file_count++;
    return true;
}

static bool read_source(void *context, const char *name, char *text, size_t cap,
                        size_t *length)
{
    Source *source = context;
    if (!get_text(source, name, text, cap - 1U, length)) {
        return false;
    }
    /* A forced full run parses each sheet, also those without a change. */
    source->same = source->session->work.full
        ? CP_SCHEM_NONE : find_same(source->known, name, text, *length);
    return keep_text(source, text, *length);
}

static int same_source(void *context, const char *name, const char *text, // NOLINT(bugprone-easily-swappable-parameters)
                       size_t length)
{
    Source *source = context;
    (void)name;
    (void)text;
    (void)length;
    source->session->work.files_reused +=
        source->same == CP_SCHEM_NONE ? 0U : 1U;
    source->session->work.files_parsed +=
        source->same == CP_SCHEM_NONE ? 1U : 0U;
    return source->same;
}

/* Models */

static void add_digest(CpSha256 *hash, const char *text, size_t length)
{
    CpSha256 one;
    char digest[CP_SHA256_CAP];
    cp_sha256_init(&one);
    cp_sha256_update(&one, text, length);
    cp_sha256_final(&one, digest);
    cp_sha256_line(hash, digest);
}

static void set_revision(const CpSession *s, CpSessionModel *m)
{
    CpSha256 hash;
    cp_sha256_init(&hash);
    cp_sha256_line(&hash, "copperline.native-revision.v1");
    cp_sha256_line(&hash, s->context.project_name);
    add_digest(&hash, m->settings, m->settings_bytes);
    add_digest(&hash, m->profile, m->profile_bytes);
    for (size_t i = 0U; i < m->file_count; ++i) {
        cp_sha256_line(&hash, m->project.files[i].name);
        cp_sha256_line(&hash, m->files[i].sha256);
    }
    cp_sha256_final(&hash, m->revision);
}

/* The refusals of the reader name the generator in their recovery. */
static bool read_failed(CpSchemError *error)
{
    if (error->error.status == CP_STATUS_OK) {
        return cp_schem_limit(error, "project");
    }
    if (error->error.status == CP_STATUS_INPUT) {
        (void)cp_copy(error->error.recovery, sizeof error->error.recovery,
            "Use a project in the documented KiCad 10 subset. See docs/native-previews.md.");
    }
    return false;
}

static bool build_model(Source *source, CpSchemError *error)
{
    CpSession *s = source->session;
    CpSessionModel *m = source->model;
    const CpReadSource reader = {read_source, source};
    const CpReadPrevious previous = {
        source->known == NULL ? NULL : &source->known->project, same_source,
        source};
    m->ready = false;
    m->file_count = 0U;
    m->text_bytes = 0U;
    if (!cp_read_project_again(&m->project, s->context.project_name, &reader,
                               &previous, error)
        || !cp_read_connect_again(&m->project, previous.project, error)) {
        return read_failed(error);
    }
    set_revision(s, m);
    m->ready = true;
    return true;
}

/* Project */

static bool take_error(CpSchemError *error, const CpError *from)
{
    if (error->error.status == CP_STATUS_OK) {
        error->error = *from;
    }
    return false;
}

/* The text of the last bounded read is still in the buffer of the context. */
static bool same_as_read(const CpSession *s, const char *text, size_t length)
{
    return equal_bytes(s->context.sheet_buffer, text, length + 1U);
}

/* Read the project file and the recorded toolchain into the model. */
static bool read_settings(CpSession *s, CpSessionModel *m, CpSchemError *error)
{
    CpError problem;
    cp_error_clear(&problem);
    CpContext *c = &s->context;
    m->profile_bytes = 0U;
    m->profile[0] = '\0';
    if (!cp_project_load_profile(c, &problem)) {
        return take_error(error, &problem);
    }
    if (c->toolchain.recorded.present
        && (!read_file(s, "copperline-toolchain.json", m->profile,
                       CP_MAX_PROFILE_BYTES, &m->profile_bytes)
            || !same_as_read(s, m->profile, m->profile_bytes))) {
        return stale(error, "copperline-toolchain.json");
    }
    if (!cp_project_load_meta(c, &problem)) {
        return take_error(error, &problem);
    }
    if (!read_file(s, c->project_filename, m->settings, CP_MAX_PROJECT_BYTES,
                   &m->settings_bytes)
        || !same_as_read(s, m->settings, m->settings_bytes)) {
        return stale(error, c->project_filename);
    }
    s->work.files_compared += c->toolchain.recorded.present ? 2U : 1U;
    return true;
}

static bool same_text(CpSession *s, const char *name, const char *text,
                      size_t length)
{
    size_t got = 0U;
    s->work.files_compared++;
    return (bool)(read_file(s, name, s->scratch, sizeof s->scratch - 1U, &got)
                  && got == length && equal_bytes(s->scratch, text, length));
}

/* The first file that differs from the model, or NULL. */
static const char *changed_sheet(CpSession *s, const CpSessionModel *m)
{
    for (size_t i = 0U; i < m->file_count; ++i) {
        if (!same_text(s, m->project.files[i].name, &m->texts[m->files[i].start],
                       m->files[i].length)) {
            return m->project.files[i].name;
        }
    }
    return NULL;
}

static bool same_settings(const CpSessionModel *left,
                          const CpSessionModel *right)
{
    return (bool)(left->settings_bytes == right->settings_bytes
        && left->profile_bytes == right->profile_bytes
        && equal_bytes(left->settings, right->settings, left->settings_bytes)
        && equal_bytes(left->profile, right->profile, left->profile_bytes));
}

/* Make the current model equal to the files. The other model takes the new
 * settings and, when a sheet changed, also the new sheets. */
static bool refresh(CpSession *s, CpSchemError *error)
{
    CpSessionModel *now = &s->models[s->current];
    CpSessionModel *next = &s->models[1U - s->current];
    if (now->ready && changed_sheet(s, now) == NULL) {
        s->work.files_reused = now->file_count;
        if (!same_settings(now, next)) {
            cp_copy_bytes(now->settings, next->settings, sizeof now->settings);
            cp_copy_bytes(now->profile, next->profile, sizeof now->profile);
            now->settings_bytes = next->settings_bytes;
            now->profile_bytes = next->profile_bytes;
            set_revision(s, now);
        }
        return true;
    }
    Source source = {s, next, now->ready ? now : NULL, NULL, error,
                     CP_SCHEM_NONE};
    if (!build_model(&source, error)) {
        return false;
    }
    s->current = 1U - s->current;
    return true;
}

static bool resolve(CpSession *s, CpSchemError *error)
{
    CpError problem;
    cp_error_clear(&problem);
    cp_toolchain_cache_use(true);
    const bool found = cp_toolchain_resolve(&s->context.toolchain,
                                            s->context.root_dir, &problem);
    cp_toolchain_cache_use(false);
    cp_toolchain_cache_counts(&s->work.installations_checked,
                              &s->work.installations_reused);
    return (bool)(found || take_error(error, &problem));
}

static bool select_project(CpSession *s, const CpSessionRequest *request,
                           CpSchemError *error)
{
    CpError problem;
    cp_error_clear(&problem);
    cp_context_init(&s->context);
    s->context.allowed_root = request->allowed_root;
    if (!cp_project_locate(&s->context, request->project, &problem)) {
        return take_error(error, &problem);
    }
    if (!cp_text_is(s->root, s->context.root_dir)
        || !cp_text_is(s->name, s->context.project_name)) {
        s->models[0].ready = false;
        s->models[1].ready = false;
        (void)cp_copy(s->root, sizeof s->root, s->context.root_dir);
        (void)cp_copy(s->name, sizeof s->name, s->context.project_name);
    }
    return true;
}

bool cp_session_open(CpSession *session, const CpSessionRequest *request,
                     CpSchemError *error)
{
    if (session == NULL || request == NULL || request->project == NULL
        || error == NULL) {
        return false;
    }
    cp_zero_bytes(&session->work, sizeof session->work);
    session->processes_before = cp_platform_process_count();
    session->work.full = request->full;
    if (request->full) {
        cp_session_forget(session);
    }
    CpSessionModel *next = &session->models[1U - session->current];
    next->ready = false;
    if (!select_project(session, request, error)
        || !read_settings(session, next, error) || !resolve(session, error)
        || !refresh(session, error)) {
        return false;
    }
    const char *revision = cp_session_model(session)->revision;
    return (bool)(request->revision == NULL
        || cp_text_is(request->revision, revision)
        || refuse(error, "stale_revision", request->revision,
            "The project does not have the revision of this request."));
}

bool cp_session_edit(CpSession *session, const CpSessionEdit *edit,
                     CpSchemError *error)
{
    if (session == NULL || edit == NULL || error == NULL) {
        return false;
    }
    const CpSessionModel *now = cp_session_model(session);
    CpSessionModel *next = &session->models[1U - session->current];
    cp_copy_bytes(next->settings, now->settings, sizeof next->settings);
    cp_copy_bytes(next->profile, now->profile, sizeof next->profile);
    next->settings_bytes = now->settings_bytes;
    next->profile_bytes = now->profile_bytes;
    Source source = {session, next, now, edit, error, CP_SCHEM_NONE};
    const bool done = build_model(&source, error);
    /* The edit is not on the disk, so no later request can start from it. */
    next->ready = false;
    return done;
}

static bool same_profile(CpSession *s, const CpSessionModel *m)
{
    char path[CP_PATH_CAP];
    if (m->profile_bytes > 0U) {
        return same_text(s, "copperline-toolchain.json", m->profile,
                         m->profile_bytes);
    }
    return (bool)(cp_path_join(path, s->context.root_dir,
                               "copperline-toolchain.json")
                  && cp_platform_path_kind(path) == CP_FS_NONE);
}

bool cp_session_confirm(CpSession *session, CpSchemError *error)
{
    if (session == NULL || error == NULL) {
        return false;
    }
#ifdef COPPERLINE_TEST_FAULTS
    if (test_hook != NULL) {
        test_hook();
    }
#endif
    const CpSessionModel *m = cp_session_model(session);
    if (!same_text(session, session->context.project_filename, m->settings,
                   m->settings_bytes)) {
        return stale(error, session->context.project_filename);
    }
    if (!same_profile(session, m)) {
        return stale(error, "copperline-toolchain.json");
    }
    const char *name = changed_sheet(session, m);
    return (bool)(name == NULL || stale(error, name));
}

void cp_session_finish(CpSession *session)
{
    session->work.processes = cp_platform_process_count()
        - session->processes_before;
}
