#include "board_proof_files.h"
#include "sexpr.h"
#include "text.h"

/* The file system gives a block in one or a few parts. This is a limit for the
 * loop only: it permits a file of 256 GB. */
enum { MAX_BLOCKS = 4194304 };

/* A name that is too long is only in the message. */
void cp_proof_file_refuse(CpProofFiles *files, const char *name)
{
    if (!cp_copy(files->refused, sizeof files->refused, name)) {
        files->refused[0] = '\0';
    }
}

static bool input_error(CpProofFiles *files, CpError *error, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *message, const char *name)
{
    char text[CP_ERROR_CAP];
    CpText out;
    cp_proof_file_refuse(files, name);
    cp_text_init(&out, text, sizeof text);
    cp_text_add(&out, message);
    cp_text_add(&out, name);
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", reason,
        out.failed ? message : text,
        "Keep the board, its .kicad_pro file, its rules and its sheets in one project directory that you can read.");
    return false;
}

static bool copy_error(CpError *error)
{
    cp_error_set(error, CP_STATUS_INTERNAL, "internal", "write_failed",
        "A private copy of the project cannot be written.",
        "Check the space and the permissions of the directory for temporary files, and run the command again.");
    return false;
}

static CpProofFile *add_file(CpProofFiles *files, const char *name,
                             CpError *error)
{
    CpProofFile *item = NULL;
    if (files->count < (size_t)CP_PROOF_MAX_FILES) {
        item = &files->items[files->count];
        if (cp_copy(item->name, sizeof item->name, name)) {
            item->hash[0] = '\0';
            files->count++;
            return item;
        }
    }
    (void)input_error(files, error, "limit_exceeded",
        "The project has too many files, or this name is too long: ", name);
    return NULL;
}

/* Make the directories of a sheet such as "power/buck.kicad_sch". */
static bool make_parents(const char *directory, const char *name) // NOLINT(bugprone-easily-swappable-parameters)
{
    char part[CP_SHEET_FILE_CAP];
    char path[CP_PATH_CAP];
    if (!cp_copy(part, sizeof part, name)) {
        return false;
    }
    for (size_t i = 1U; i < sizeof part && part[i] != '\0'; ++i) {
        if (part[i] != '/' && part[i] != '\\') {
            continue;
        }
        const char kept = part[i];
        part[i] = '\0';
        if (!cp_path_join(path, directory, part)
            || cp_platform_mkdir(path) >= CP_DIR_ERROR) {
            return false;
        }
        part[i] = kept;
    }
    return true;
}

static bool open_copy(CpPlatformFile *file, const char *directory, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *name)
{
    char path[CP_PATH_CAP];
    return (bool)(make_parents(directory, name)
                  && cp_path_join(path, directory, name)
                  && cp_platform_file_create(file, directory, path) == CP_FILE_OK);
}

static bool write_all(CpPlatformFile *copies, size_t count, const char *data,
                      size_t len)
{
    for (size_t i = 0U; i < count; ++i) {
        if (cp_platform_file_write(&copies[i], data, len) != CP_FILE_OK) {
            return false;
        }
    }
    return true;
}

typedef enum {
    STREAM_OK = 0,
    STREAM_READ = 1,
    STREAM_WRITE = 2
} StreamResult;

/* Read the file to its end, write each copy, and calculate the hash. */
static StreamResult stream(CpPlatformFile *in, CpPlatformFile *copies, // NOLINT(bugprone-easily-swappable-parameters)
                           size_t count, char hash[CP_SHA256_CAP])
{
    /* Too large for the stack. The engine has one thread, and this function does
     * not call itself. */
    static char block[CP_PROOF_BLOCK];
    CpSha256 sum;
    cp_sha256_init(&sum);
    for (size_t i = 0U; i < (size_t)MAX_BLOCKS; ++i) {
        size_t got = 0U;
        if (cp_platform_file_read(in, block, sizeof block, &got) != CP_FILE_OK) {
            return STREAM_READ;
        }
        if (got == 0U) {
            cp_sha256_final(&sum, hash);
            return STREAM_OK;
        }
        cp_sha256_update(&sum, block, got);
        if (!write_all(copies, count, block, got)) {
            return STREAM_WRITE;
        }
    }
    return STREAM_READ;
}

static bool close_all(CpPlatformFile *copies, size_t count)
{
    bool good = true;
    for (size_t i = 0U; i < count; ++i) {
        good = (bool)(cp_platform_file_close(&copies[i]) && good);
    }
    return good;
}

static StreamResult copy_open(CpPlatformFile *in, const char *name,
                              const CpProofTargets *to, char hash[CP_SHA256_CAP])
{
    CpPlatformFile copies[CP_PROOF_MAX_COPIES];
    size_t opened = 0U;
    while (opened < to->count
           && open_copy(&copies[opened], to->paths[opened], name)) {
        opened++;
    }
    StreamResult result = STREAM_WRITE;
    if (opened == to->count) {
        result = stream(in, copies, opened, hash);
    }
    const bool closed = close_all(copies, opened);
    return closed || result != STREAM_OK ? result : STREAM_WRITE;
}

/* Read the file and write its copies. hash is "" for a missing file. */
static StreamResult copy_file(const char *root, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                              const CpProofTargets *to, char hash[CP_SHA256_CAP])
{
    char path[CP_PATH_CAP];
    CpPlatformFile in;
    hash[0] = '\0';
    if (!cp_path_join(path, root, name)) {
        return STREAM_READ;
    }
    if (cp_platform_path_kind(path) == CP_FS_NONE) {
        return STREAM_OK;
    }
    if (cp_platform_file_open(&in, root, path) != CP_FILE_OK) {
        return STREAM_READ;
    }
    const StreamResult result = copy_open(&in, name, to, hash);
    return cp_platform_file_close(&in) || result != STREAM_OK ? result
                                                              : STREAM_READ;
}

bool cp_proof_file_copy(CpProofFiles *files, const char *name, bool optional,
                        const CpProofTargets *to, CpError *error)
{
    CpProofFile *item = add_file(files, name, error);
    if (item == NULL) {
        return false;
    }
    switch (copy_file(files->root, name, to, item->hash)) {
    case STREAM_OK:
        return item->hash[0] != '\0' || optional ? true
            : input_error(files, error, "missing_file",
                          "The project does not have the file ", name);
    case STREAM_WRITE:
        return copy_error(error);
    case STREAM_READ:
    default:
        return input_error(files, error, "unreadable_file",
            "This file cannot be read, or it is not in the project directory: ",
            name);
    }
}

bool cp_proof_file_note(CpProofFiles *files, const char *name, const char *data, // NOLINT(bugprone-easily-swappable-parameters)
                        size_t len, CpError *error)
{
    CpSha256 sum;
    CpProofFile *item = add_file(files, name, error);
    if (item == NULL) {
        return false;
    }
    cp_sha256_init(&sum);
    cp_sha256_update(&sum, data, len);
    cp_sha256_final(&sum, item->hash);
    return true;
}

bool cp_proof_file_exists(const CpProofFiles *files, const char *name)
{
    for (size_t i = 0U; i < files->count; ++i) {
        if (cp_text_is(files->items[i].name, name)) {
            return (bool)(files->items[i].hash[0] != '\0');
        }
    }
    return false;
}

bool cp_proof_files_same(CpProofFiles *files, CpError *error)
{
    static const CpProofTargets none = {{NULL}, 0U};
    for (size_t i = 0U; i < files->count; ++i) {
        char hash[CP_SHA256_CAP];
        if (copy_file(files->root, files->items[i].name, &none, hash) != STREAM_OK
            || !cp_text_is(hash, files->items[i].hash)) {
            (void)input_error(files, error, "project_changed",
                "This file changed during the proof: ", files->items[i].name);
            (void)cp_copy(error->recovery, sizeof error->recovery,
                "Save the project, wait until no program changes it, and run the command again.");
            return false;
        }
    }
    return true;
}

static bool begins(const char *text, size_t left, const char *word) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t at = 0U;
    while (at < left && word[at] != '\0' && text[at] == word[at]) {
        at++;
    }
    return (bool)(word[at] == '\0');
}

/* Write one part of the table with the directory of the project. Return false if
 * the copy can have another meaning: a path without quotes ends at a blank, and
 * KiCad also knows other forms of the variable, such as "$KIPRJMOD". */
static bool write_part(const char *text, size_t len, bool quoted, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *root, CpSink *sink)
{
    static const char form[] = "${KIPRJMOD}";
    bool good = true;
    size_t at = 0U;
    while (at < len) {
        const size_t left = len - at;
        if (!begins(&text[at], left, form)
            && !begins(&text[at], left, "$(KIPRJMOD)")) {
            good = (bool)(good && !begins(&text[at], left, "KIPRJMOD"));
            cp_sink_char(sink, text[at]);
            at++;
            continue;
        }
        good = (bool)(good && quoted);
        /* KiCad reads a backslash in a text as an escape. */
        for (size_t i = 0U; root[i] != '\0'; ++i) {
            cp_sink_char(sink, (char)(root[i] == '\\' ? '/' : root[i]));
        }
        at += sizeof form - 1U;
    }
    return good;
}

typedef struct {
    CpSexprReader reader;
    CpSexprToken token;
    /* The end of the last token. */
    size_t done;
    /* The last token opened a group, or it was the word "type" of one. */
    bool opened;
    bool type;
} Table;

static bool token_is(const Table *t, const char *word)
{
    char text[CP_NAME_CAP];
    if (t->token.kind == CP_SEXPR_TOKEN_ATOM) {
        return cp_sexpr_token_is(&t->reader, &t->token, word);
    }
    return (bool)(cp_sexpr_token_text(&t->reader, &t->token, text, sizeof text)
                  == CP_SEXPR_OK && cp_text_is(text, word));
}

/* Write one token and the text before it. A nested table has files that this
 * copy does not have. */
static bool write_token(Table *t, const char *root, CpSink *sink) // NOLINT(bugprone-easily-swappable-parameters)
{
    const char *text = t->reader.text;
    const size_t end = t->reader.pos;
    const bool nested = (bool)(t->type && token_is(t, "Table"));
    const bool good = write_part(&text[t->done], end - t->done,
                                 (bool)(t->token.kind == CP_SEXPR_TOKEN_STRING),
                                 root, sink);
    t->type = (bool)(t->opened && token_is(t, "type"));
    t->opened = (bool)(t->token.kind == CP_SEXPR_TOKEN_OPEN);
    t->done = end;
    return (bool)(!nested && good);
}

bool cp_proof_table_write(const char *text, size_t len, const char *root,
                          CpSink *sink, CpError *error)
{
    Table t = {.done = 0U, .opened = false, .type = false};
    bool good = (bool)(cp_text_is_path(root)
        && cp_sexpr_reader_init(&t.reader, text, len, (size_t)CP_MAX_TABLE_BYTES));
    for (size_t i = 0U; good && i <= (size_t)CP_MAX_TABLE_BYTES; ++i) {
        good = cp_sexpr_reader_next(&t.reader, &t.token);
        if (!good || t.token.kind == CP_SEXPR_TOKEN_EOF) {
            break;
        }
        good = write_token(&t, root, sink);
    }
    if (!good || t.reader.depth != 0U) {
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input",
            "unsupported_library_table",
            "The table fp-lib-table of the project cannot be read, it contains another table, or it has the project variable in an unusual form.",
            "Give each library of the project its own row in Manage Footprint Libraries of KiCad, with ${KIPRJMOD} in its path, and run the command again.");
        return false;
    }
    return true;
}

static bool emit(void *context, const char *data, size_t len)
{
    return (bool)(cp_platform_file_write((CpPlatformFile *)context, data, len)
                  == CP_FILE_OK);
}

bool cp_proof_output_open(CpProofOutput *out, const char *directory, // NOLINT(bugprone-easily-swappable-parameters)
                          const char *name, CpError *error)
{
    if (!open_copy(&out->file, directory, name)) {
        return copy_error(error);
    }
    cp_sink_blocks(&out->sink, out->block, sizeof out->block, emit, &out->file);
    return true;
}

bool cp_proof_output_close(CpProofOutput *out, CpError *error)
{
    const bool written = cp_sink_flush(&out->sink);
    const bool closed = cp_platform_file_close(&out->file);
    if (!written || !closed) {
        /* An error before this one has more information. */
        return error->status == CP_STATUS_OK ? copy_error(error) : false;
    }
    return true;
}
