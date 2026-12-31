/* The preview of a board batch on the disk, its apply and undo with the project
 * transactions, and the difference to a board that somebody else changed.
 * Usage: copperline-board-save-tests <empty directory> */
#include <stdio.h>
#include <string.h>
#include "../src/board_batch_save.h"
#include "../src/platform/platform.h"
#include "../src/preview_files.h"
#include "../src/project_tx.h"
#include "../src/roundtrip.h"
#include "../src/text.h"

#define ID "0a0b0c0d-0000-4000-8000-0000000000"
#define SEGMENT(n, x) "\t(segment\n\t\t(start " x " 0)\n\t\t(end 9 0)\n\t\t(width 0.2)\n" \
    "\t\t(layer \"F.Cu\")\n\t\t(net \"A\")\n\t\t(uuid \"" ID n "\")\n\t)\n"
#define HEAD "(kicad_pcb\n\t(version 20260206)\n\t(generator \"pcbnew\")\n" \
    "\t(generator_version \"10.0\")\n\t(general\n\t\t(thickness 1.6)\n\t\t(legacy_teardrops no)\n\t)\n" \
    "\t(paper \"A4\")\n\t(layers\n\t\t(0 \"F.Cu\" signal)\n\t\t(2 \"B.Cu\" signal)\n\t\t(25 \"Edge.Cuts\" user)\n\t)\n" \
    "\t(setup\n\t\t(pad_to_mask_clearance 0)\n\t)\n"

enum {
    MM = 1000000,
    TEXT_CAP = 65536,
    MEMORY_CAP = 16777216,
    MANY = 65600,
    /* More than each other file of a project can have */
    LARGE = CP_MAX_TREE_FILE_BYTES + 1048576
};

static const char board_text[] = HEAD SEGMENT("01", "1") SEGMENT("02", "2") SEGMENT("03", "3")
    SEGMENT("04", "4") "\t(embedded_fonts no)\n)\n";
static const char project_text[] = "{\n  \"board\": {\n    \"design_settings\": {\n"
    "      \"rules\": {\n        \"min_clearance\": 0.1\n      }\n    }\n  },\n"
    "  \"meta\": {\n    \"version\": 3\n  }\n}\n";

static int failures;
static char root[CP_PATH_CAP];
static char directory[CP_PATH_CAP];
static char preview[CP_PATH_CAP];
static CpContext context;
static CpToolchain toolchain;
static CpBoardWorkspace board;
static CpBoardInfo info;
static CpBoardBatch batch;
static CpBoardSave save;
static CpBoardSaveCheck work;
static CpBoardDifference difference;
static CpBoardDigest digests[2];
static CpTxPlan plan;
static CpTxView view;
static CpError error;
static char memory[MEMORY_CAP];
static char file_text[TEXT_CAP];
static char many[MANY * 80];
static CpBoardSaveRequest request;
/* The plan gets the text of the project file. */
static bool with_project = true;

static void check(bool condition, const char *label)
{
    if (!condition) {
        failures++;
        printf("FAIL %s (%s: %s)\n", label, error.reason, error.message);
    }
}

static void put(const char *name, const char *text, size_t len)
{
    check(cp_preview_put(root, name, text, len, &error), name);
}

/* Only the last byte is written, so this is fast. */
static void put_sparse(const char *name, long len)
{
    char path[CP_PATH_CAP];
    check(cp_path_join(path, root, name), name);
    FILE *file = fopen(path, "wb");
    check(file != NULL, name);
    if (file != NULL) {
        const bool good = (bool)(fseek(file, len - 1L, SEEK_SET) == 0 && fputc(' ', file) == ' ');
        check(fclose(file) == 0 && good, name);
    }
}

static void put_text(const char *name, const char *text)
{
    put(name, text, strlen(text));
}

static const char *get(const char *name)
{
    char path[CP_PATH_CAP];
    size_t len = 0U;
    file_text[0] = '\0';
    check(cp_path_join(path, root, name)
              && cp_project_read_bounded(root, path, file_text, sizeof file_text - 1U, &len)
                  == CP_READ_OK, name);
    file_text[len] = '\0';
    return file_text;
}

static void clear(const char *path)
{
    CpDirIdentity owned = {0U, 0U};
    if (cp_platform_entry_kind(path) == CP_ENTRY_DIR) {
        check(cp_platform_dir_identity(path, &owned)
                  && cp_platform_remove_owned_tree(path, &owned), path);
    }
}

static bool exists(const char *path)
{
    return cp_platform_entry_kind(path) != CP_ENTRY_NONE;
}

/* A project with a board, a file in a directory and no earlier preview. */
static void start(const char *text)
{
    char state[CP_PATH_CAP];
    check(cp_path_join(state, root, "p.copperline"), "path");
    clear(directory);
    clear(preview);
    clear(state);
    put_text("p/p.kicad_pro", project_text);
    put_text("p/p.kicad_sch", "(kicad_sch)\n");
    put_text("p/sub/deep/notes.txt", "notes\n");
    put_text("p/p.kicad_pcb", text);
}

static CpBoardOp edit_of(CpBoardEditKind kind, const char *uuid)
{
    CpBoardOp edit = {0};
    edit.kind = kind;
    edit.uuid = uuid;
    edit.point.x = MM;
    return edit;
}

/* Open the board and apply the edits in memory. */
static bool run(const CpBoardOp *edits, size_t count)
{
    char path[CP_PATH_CAP];
    CpBatchRequest ask = {&board, 0U, &info, edits, count, {project_text, sizeof project_text - 1U}};
    cp_board_workspace_release(&board);
    cp_error_clear(&error);
    cp_board_batch_init(&batch, memory, sizeof memory);
    if (!cp_path_join(path, directory, "p.kicad_pcb")
        || !cp_board_workspace_open_indexed(&board, path, TEXT_CAP, &error)
        || !cp_board_read(board.data, board.len, NULL, &info, &error)) {
        return false;
    }
    ask.base = board.hash;
    ask.project.data = with_project ? project_text : NULL;
    request.project = directory;
    request.preview = NULL;
    request.toolchain = &toolchain;
    request.board = &board;
    request.batch = &batch;
    return (bool)(cp_board_batch_plan(&batch, &ask, &error)
                  && cp_board_batch_apply(&batch, &board, &info, &error));
}

static bool store(void)
{
    cp_error_clear(&error);
    return cp_board_save_preview(&request, &context, &save, &error);
}

/* Four edits: a changed, a new and a deleted track, and a limit. */
static bool four_edits(void)
{
    static const CpBoardPoint points[2] = {{0, 5 * MM}, {MM, 5 * MM}};
    static CpObjectSpec spec;
    CpBoardOp edits[4] = {edit_of(CP_EDIT_MOVE, ID "01"), edit_of(CP_EDIT_CREATE, NULL),
                          edit_of(CP_EDIT_DELETE, ID "02"), edit_of(CP_EDIT_SET_LIMIT, NULL)};
    spec.type = CP_NAME_SEGMENT;
    spec.points = points;
    spec.point_count = 2U;
    spec.layer = "F.Cu";
    spec.net = "A";
    spec.width = 200000;
    edits[1].create = &spec;
    edits[3].limit = CP_LIMIT_MIN_CLEARANCE;
    edits[3].width = 150000;
    return run(edits, 4U);
}

static void test_preview(void)
{
    CpPreviewBinding binding;
    char digest[CP_SHA256_CAP];
    start(board_text);
    check(four_edits(), "four edits");
    check(store(), "preview");
    check(strcmp(get("p/p.kicad_pcb"), board_text) == 0, "the board of the project stays");
    check(strcmp(get("p/p.kicad_pro"), project_text) == 0, "the project file stays");
    check(strlen(get("p.copperline-preview/project/p.kicad_pcb")) == board.len
              && memcmp(file_text, board.data, board.len) == 0, "the staged board");
    check(strstr(get("p.copperline-preview/project/p.kicad_pro"), "0.15") != NULL,
          "the staged project file");
    check(strcmp(get("p.copperline-preview/project/sub/deep/notes.txt"), "notes\n") == 0,
          "the other files are in the preview");
    check(cp_preview_load(preview, &binding, &error), "binding");
    cp_preview_digest(&binding, digest);
    check(strcmp(digest, save.digest) == 0 && strcmp(binding.kind, "edit") == 0
              && strcmp(binding.state, "ready_for_confirmation") == 0
              && strcmp(binding.project, "p") == 0, "the binding is that of the preview");
    (void)get("p.copperline-preview/report.json");
    check(strstr(file_text, "\"changed\":1,\"created\":1,\"deleted\":1") != NULL
              && strstr(file_text, "\"project_file_changed\":true") != NULL
              && strstr(file_text, "\"action\":\"deleted\",\"type\":\"segment\",\"type_before\":\"segment\",\"uuid\":\"" ID "02\"")
                  != NULL, "the report lists the changes");
    /* A second preview replaces the first one, but not one that a person changed. */
    check(store(), "second preview");
    put_text("p.copperline-preview/project/sub/deep/notes.txt", "mine\n");
    check(!store() && strcmp(error.reason, "preview_in_use") == 0, "a changed preview stays");
}

/* The apply of "eval" uses the same function with the same content. */
static bool apply(char name[CP_TX_NAME_CAP])
{
    cp_error_clear(&error);
    return (bool)(cp_tx_plan(&save.current, &save.merged, &plan, &error)
        && cp_copy(plan.kind, sizeof plan.kind, "edit")
        && cp_copy(plan.preview, sizeof plan.preview, save.digest)
        && cp_tx_apply(save.directory, save.staged, &plan, name, &error));
}

static bool undo(const char *name)
{
    char digest[CP_SHA256_CAP];
    cp_error_clear(&error);
    return (bool)(cp_tx_view(directory, name, &view, &error)
                  && cp_copy(digest, sizeof digest, view.digest)
                  && cp_tx_recover(directory, name, digest, NULL, &view, &error));
}

static void test_apply(const char *text)
{
    char name[CP_TX_NAME_CAP];
    start(text);
    check(four_edits() && store(), "preview before the apply");
    check(apply(name) && plan.count == 2U, "apply changes two files");
    check(strlen(get("p/p.kicad_pcb")) == board.len
              && memcmp(file_text, board.data, board.len) == 0, "the new board is in the project");
    check((strstr(file_text, "\r\n") != NULL) == (strstr(text, "\r\n") != NULL), "line endings");
    /* The next batch starts from the saved board. */
    CpBoardOp next = edit_of(CP_EDIT_MOVE, ID "03");
    with_project = false;
    check(run(&next, 1U), "the next batch");
    with_project = true;
    check(store(), "the next preview without the text of the project file");
    check(undo(name), "undo");
    check(strcmp(get("p/p.kicad_pcb"), text) == 0, "the undo gives the old board");
    check(strcmp(get("p/p.kicad_pro"), project_text) == 0, "the undo gives the old project file");
}

static void test_line_endings(void)
{
    static char text[2U * sizeof board_text];
    size_t len = 0U;
    for (size_t i = 0U; i < sizeof board_text; ++i) {
        if (board_text[i] == '\n') {
            text[len] = '\r';
            len++;
        }
        text[len] = board_text[i];
        len++;
    }
    test_apply(board_text);
    test_apply(text);
}

static void refused(const char *reason)
{
    char path[CP_PATH_CAP];
    check(cp_path_join(path, preview, CP_PREVIEW_FILE), "path");
    clear(preview);
    check(!store() && strcmp(error.reason, reason) == 0, reason);
    check(!exists(path), "a refusal leaves no preview");
}

static void test_refusals(void)
{
    char inside[CP_PATH_CAP];
    CpBoardOp edit = edit_of(CP_EDIT_MOVE, ID "01");
    start(board_text);
    check(run(&edit, 1U), "one edit");
    toolchain.selected_index = -1;
    refused("no_toolchain");
    toolchain.selected_index = 1;
    refused("no_toolchain");
    toolchain.selected_index = 0;
    request.project = root;
    check(!store(), "a directory without a project");
    request.project = directory;
    check(cp_path_join(inside, directory, "preview"), "path");
    request.preview = inside;
    refused("invalid_preview");
    request.preview = NULL;
    size_t len = batch.result_len;
    batch.result_len = (size_t)CP_BOARD_SAVE_MAX_BYTES + 1U;
    refused("batch_not_applied");
    batch.result_len = len;
    len = batch.base_len;
    batch.base_len = (size_t)CP_BOARD_SAVE_MAX_BYTES + 1U;
    refused("board_too_large");
    check(strstr(error.message, "134217728") != NULL, "the error names the limit");
    batch.base_len = len;
    check(cp_copy(toolchain.candidates[0].library_root,
                  sizeof toolchain.candidates[0].library_root, root), "path");
    toolchain.has_explicit_share = true;
    refused("invalid_preview");
    toolchain.has_explicit_share = false;
    toolchain.candidates[0].library_root[0] = '\0';
    toolchain.limit_exceeded = true;
    refused("limit_exceeded");
    toolchain.limit_exceeded = false;
    toolchain.search_failed = true;
    refused("unreadable_directory");
    toolchain.search_failed = false;
    put_text("p.copperline/pending/journal.json", "{}\n");
    refused("transaction_pending");
    check(cp_path_join(inside, root, "p.copperline"), "path");
    clear(inside);
    check(cp_preview_take(root, "p/p.kicad_pro", &error), "take the project file");
    check(!store(), "no project file");
    put_text("p/p.kicad_pro", "{}\n");
    refused("project_changed");
    put_text("p/p.kicad_pro", project_text);
    put_text("p/p.kicad_pcb", HEAD "\t(embedded_fonts no)\n)\n");
    refused("board_changed");
    check(cp_preview_take(root, "p/p.kicad_pcb", &error), "take");
    refused("board_not_found");
    put_text("p/p.kicad_pcb", board_text);
    check(cp_board_batch_undo(&batch, &board, &error), "undo in memory");
    refused("batch_not_applied");
    start(board_text);
    CpBoardOp back[2] = {edit, edit};
    back[1].point.x = -MM;
    check(run(back, 2U) && batch.count == 0U, "two edits without a result");
    refused("no_change");
}

static bool save_with(const char *name, const char *text, const char *base)
{
    const CpBoardSaveRecord record = {name, text, strlen(text), base};
    request.record = &record;
    const bool good = store();
    request.record = NULL;
    return good;
}

static void hash_text(const char *text, char out[CP_SHA256_CAP])
{
    CpSha256 hash;
    cp_sha256_init(&hash);
    cp_sha256_update(&hash, text, strlen(text));
    cp_sha256_final(&hash, out);
}

/* A record beside the board goes into the same preview and the same transaction. */
static void test_record(void)
{
    static char large[(size_t)CP_MAX_TREE_FILE_BYTES + 2U];
    static const char *const place = "p/p.routes.json";
    static const char *const names[] = {"p.json", "p.kicad_pcb", "p.kicad_pro", "../p.routes.json",
                                        "/p.routes.json", "", "p.kicad_prl", "sub/deep/notes.txt"};
    char first[CP_SHA256_CAP];
    char digest[CP_SHA256_CAP];
    char name[CP_TX_NAME_CAP];
    start(board_text);
    check(four_edits(), "four edits with a record");
    hash_text("{1}\n", first);
    check(store() && cp_copy(digest, sizeof digest, save.binding.request)
              && strstr(get("p.copperline-preview/report.json"), "\"record\"") == NULL, "a preview without a record");
    check(save_with("p.routes.json", "{1}\n", ""), "a new record");
    check(strcmp(get("p.copperline-preview/project/p.routes.json"), "{1}\n") == 0
              && save.merged.count == save.current.count + 1U, "the record is in the preview");
    check(strstr(get("p.copperline-preview/report.json"), "\"record\":\"p.routes.json\"") != NULL,
          "the report names the record");
    check(strcmp(digest, save.binding.request) != 0, "the record is in the digest of the request");
    check(cp_copy(digest, sizeof digest, save.binding.request) && save_with("p.routes.json", "{2}\n", "")
              && strcmp(digest, save.binding.request) != 0, "the digest has the text of the record");
    check(save_with("q.routes.json", "{1}\n", "") && strcmp(digest, save.binding.request) != 0,
          "the digest has the name of the record");
    check(save_with("p.routes.json", "{1}\n", "") && strcmp(digest, save.binding.request) == 0,
          "the same record has the same digest");
    char state[CP_PATH_CAP];
    check(cp_path_join(state, root, place) && !exists(state), "the project has no record yet");
    check(apply(name) && plan.count == 3U && strcmp(get(place), "{1}\n") == 0,
          "the board, the project file and the record change together");
    check(undo(name) && !exists(state) && strcmp(get("p/p.kicad_pcb"), board_text) == 0,
          "the undo removes the record too");
    put_text(place, "{1}\n");
    check(save_with("p.routes.json", "{2}\n", first) && apply(name)
              && strcmp(get(place), "{2}\n") == 0 && undo(name) && strcmp(get(place), "{1}\n") == 0,
          "a changed record, and its undo");
    check(!save_with("p.routes.json", "{2}\n", "") && strcmp(error.reason, "record_changed") == 0,
          "a record that somebody made");
    put_text(place, "{3}\n");
    check(!save_with("p.routes.json", "{2}\n", first) && strcmp(error.reason, "record_changed") == 0,
          "a record that somebody changed");
    check(cp_preview_take(root, place, &error) && !save_with("p.routes.json", "{2}\n", first)
              && strcmp(error.reason, "record_changed") == 0, "a record that somebody removed");
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        check(!save_with(names[i], "{}\n", "") && strcmp(error.reason, "invalid_record") == 0, names[i]);
    }
    (void)memset(large, 'x', sizeof large - 1U);
    check(!save_with("p.routes.json", large, "") && strcmp(error.reason, "invalid_record") == 0,
          "a record above the limit");
}

/* A project that changes while the preview is written. */
static void test_source_changed(void)
{
    static const char *const notes = "p/sub/deep/notes.txt";
    static char grown[LARGE];
    CpBoardOp edit = edit_of(CP_EDIT_MOVE, ID "01");
    for (size_t i = 0U; i < 7U; ++i) {
        start(board_text);
        check(run(&edit, 1U), "one edit");
        cp_error_clear(&error);
        check(cp_board_save_start(&request, &context, &save, &error), "the first step");
        const size_t at = cp_project_files_find(&save.current, "sub/deep/notes.txt");
        check(at < save.current.count, "the notes are in the list");
        if (i == 0U) {
            check(cp_preview_take(root, notes, &error), "take the notes");
        } else if (i == 1U) {
            put_text(notes, "others\n");
        } else if (i == 2U) {
            put_text("p/new.txt", "new\n");
        } else if (i == 3U && at < save.current.count) {
            /* The file changed back before the last look. */
            save.current.hashes[at][0] = 'x';
        } else if (i == 4U) {
            put(notes, grown, sizeof grown);
        } else if (i == 6U) {
            /* Without its marker, the directory of the preview stays. */
            put_text(notes, "others\n");
            check(cp_preview_take(save.preview, CP_PREVIEW_MARKER, &error), "take the marker");
        }
        const bool good = cp_board_save_finish(&request, &save, &error);
        check(good == (i == 5U), "a changed project is refused");
        check(good || (strcmp(error.reason, "source_changed") == 0
                       && exists(preview) == (i == 6U)
                       && (strstr(error.recovery, save.preview) != NULL) == (i == 6U)),
              "source_changed without a preview, or with the name of one that stays");
    }
}

/* A board can have more bytes than the other files. All boards of the project
 * together have a limit too. */
static void test_size(void)
{
    static char large[LARGE + 1];
    static const char tail[] = "\t(embedded_fonts no)\n)\n";
    static const char head[] = HEAD SEGMENT("01", "1");
    const size_t end = (size_t)LARGE - (sizeof tail - 1U);
    CpBoardOp edits[1] = {edit_of(CP_EDIT_MOVE, ID "01")};
    memset(large, ' ', sizeof large);
    memcpy(large, head, sizeof head - 1U);
    memcpy(large + end, tail, sizeof tail);
    start(large);
    check(run(edits, 1U) && batch.base_len == (size_t)LARGE && store(), "a large board");
}

/* A board grows over the limit after a preview, and after its apply. Copperline
 * changes nothing until the boards are smaller again. */
static void test_growth(void)
{
    static const char *const name = "p/p.kicad_pcb";
    const long above = (long)CP_MAX_TREE_BOARD_BYTES + 1L;
    const CpBoardOp edit = edit_of(CP_EDIT_MOVE, ID "01");
    char number[CP_TX_NAME_CAP];
    char path[CP_PATH_CAP];
    unsigned long long size = 0ULL;
    check(cp_path_join(path, root, name), "path");
    start(board_text);
    /* The preview has a copy of a second board that is large. */
    put_sparse("p/z.kicad_pcb", (long)CP_MAX_TREE_FILE_BYTES + 1L);
    check(run(&edit, 1U) && store(), "a preview with a second large board");
    start(board_text);
    check(run(&edit, 1U) && store(), "a preview of a small board");
    put_sparse(name, above);
    check(!apply(number) && strcmp(error.reason, "limit_exceeded") == 0
              && !cp_tx_is_pending(directory), "no apply to a board above the limit");
    check(cp_platform_file_size(path, &size) && size == (unsigned long long)above,
          "the board above the limit stays");
    put_text(name, board_text);
    check(apply(number), "the apply to the board of the preview");
    /* The other board grows, so its size stops the undo before a hash of it. */
    put_sparse("p/z.kicad_pcb", above);
    check(!undo(number) && strcmp(error.reason, "limit_exceeded") == 0
              && !cp_tx_is_pending(directory), "no undo with a board above the limit");
    check(strlen(get(name)) == board.len && memcmp(file_text, board.data, board.len) == 0,
          "the new board stays after the refusal");
    check(cp_preview_take(root, "p/z.kicad_pcb", &error), "take the large board");
    check(undo(number) && strcmp(get(name), board_text) == 0, "the undo without the large board");
}

static bool list_files(void)
{
    cp_error_clear(&error);
    return cp_project_files_read(directory, &save.current, &error);
}

/* The boards have a limit together, and are not in the total of the other files. */
static void test_size_limits(void)
{
    const long rest = (long)CP_MAX_TREE_BOARD_BYTES - (long)strlen(board_text);
    start(board_text);
    put_sparse("p/z.kicad_pcb", rest);
    check(list_files(), "boards of the limit");
    put_sparse("p/z.kicad_pcb", rest + 1L);
    check(!list_files() && strcmp(error.reason, "limit_exceeded") == 0, "one byte more");
    put_sparse("p/p.kicad_pcb", (long)CP_MAX_TREE_BOARD_BYTES + 1L);
    check(cp_preview_take(root, "p/z.kicad_pcb", &error) && !list_files()
              && strcmp(error.reason, "limit_exceeded") == 0, "one board above the limit");
}

/* The other files keep their limits. */
static void test_other_limits(void)
{
    static const char *const names[] = {"p/a.txt", "p/b.txt", "p/c.txt", "p/d.txt"};
    start(board_text);
    put_sparse(names[0], (long)CP_MAX_TREE_FILE_BYTES + 1L);
    check(!list_files() && strcmp(error.reason, "limit_exceeded") == 0, "a large other file");
    for (size_t i = 0U; i < 4U; ++i) {
        put_sparse(names[i], (long)CP_MAX_TREE_FILE_BYTES);
    }
    check(!list_files() && strcmp(error.reason, "limit_exceeded") == 0, "too many other bytes");
}

/* A command that copies the project names its limit, the file and the size. */
static void test_copy_limits(void)
{
    const unsigned long long one = (unsigned long long)CP_MAX_TREE_FILE_BYTES;
    const unsigned long long all = (unsigned long long)CP_MAX_TREE_TOTAL_BYTES;
    cp_error_clear(&error);
    check(cp_project_copy_permits("a.kicad_pcb", one, all, &error)
              && error.status == CP_STATUS_OK, "a copy of the limits");
    check(!cp_project_copy_permits("a.kicad_pcb", one + 1ULL, one + 1ULL, &error)
              && strcmp(error.reason, "limit_exceeded") == 0
              && strstr(error.message, "'a.kicad_pcb' has 16777217 bytes") != NULL
              && strstr(error.message, "16 MiB") != NULL
              && strstr(error.message, "64 MiB") == NULL, "one file above the limit");
    check(!cp_project_copy_permits("b.txt", 7ULL, all + 1ULL, &error)
              && strcmp(error.reason, "limit_exceeded") == 0
              && strstr(error.message, "'b.txt' with 7 bytes") != NULL
              && strstr(error.message, "64 MiB") != NULL
              && strstr(error.message, "16 MiB") == NULL, "all files above the limit");
}

/* The state and the report of a preview. */
static void test_state(void)
{
    static const char zone[] = "\t(zone\n\t\t(net \"B\")\n\t\t(layer \"F.Cu\")\n"
        "\t\t(uuid \"" ID "60\")\n\t\t(hatch edge 0.5)\n\t\t(connect_pads\n\t\t\t(clearance 0.2)\n\t\t)\n"
        "\t\t(min_thickness 0.25)\n\t\t(fill yes\n\t\t\t(thermal_gap 0.3)\n"
        "\t\t\t(thermal_bridge_width 0.3)\n\t\t)\n"
        "\t\t(polygon\n\t\t\t(pts\n\t\t\t\t(xy 0 0) (xy 9 0) (xy 9 9)\n\t\t\t)\n\t\t)\n"
        "\t\t(filled_polygon\n\t\t\t(layer \"F.Cu\")\n\t\t\t(pts\n"
        "\t\t\t\t(xy 0 0) (xy 9 0) (xy 9 9)\n\t\t\t)\n\t\t)\n\t)\n";
    static char text[TEXT_CAP];
    CpBoardOp edits[2] = {edit_of(CP_EDIT_MOVE, ID "01"), edit_of(CP_EDIT_MOVE, ID "01")};
    (void)snprintf(text, sizeof text, "%s%s\t(embedded_fonts no)\n)\n", HEAD SEGMENT("01", "1"),
                   zone);
    start(text);
    check(run(edits, 2U) && batch.refill_needed && store()
              && strcmp(save.binding.state, "needs_review") == 0, "zones need a fill");
    (void)get("p.copperline-preview/report.json");
    check(strstr(file_text, "\"state\":\"needs_review\"") != NULL
              && strstr(file_text, "\"refill_needed\":true") != NULL
              && strstr(file_text, "\"first_edit\":0,\"last_edit\":1,") != NULL,
          "the report has the state and the edits");
}

/* The person changed the board after the preview. The changes of the batch are
 * not in the difference. */
static bool compare(const char *text)
{
    put_text("p/p.kicad_pcb", text);
    cp_error_clear(&error);
    return cp_board_save_difference(directory, NULL, &context, &work, &difference, &error);
}

static bool lists(size_t at, CpBatchAction action, const char *uuid)
{
    return (bool)(at < difference.listed && difference.items[at].action == action
                  && strcmp(difference.items[at].uuid, uuid) == 0);
}

static void test_difference(void)
{
    char name[CP_TX_NAME_CAP];
    start(board_text);
    check(four_edits() && store(), "preview before the difference");
    check(compare(board_text) && difference.listed == 0U && !difference.only_layout
              && difference.complete, "no difference");
    check(compare(HEAD SEGMENT("01", "1") SEGMENT("02", "2.5") SEGMENT("04", "4")
                  SEGMENT("05", "5") "\t(embedded_fonts no)\n)\n")
              && difference.listed == 3U && lists(0U, CP_BATCH_CHANGED, ID "02")
              && lists(1U, CP_BATCH_DELETED, ID "03")
              && lists(2U, CP_BATCH_CREATED, ID "05"), "the changes of the person");
    check(!apply(name) && !cp_tx_is_pending(directory), "the apply is refused");
    check(strstr(get("p/p.kicad_pcb"), ID "05") != NULL, "the board of the person stays");
    check(compare(HEAD SEGMENT("02", "2") SEGMENT("01", "1") SEGMENT("03", "3")
                  SEGMENT("04", "4") "\t(embedded_fonts no)\n)\n")
              && difference.listed == 0U && difference.only_layout, "only another order");
    check(!compare("(kicad_pcb"), "a damaged board is refused");
    put_text("p/p.kicad_pcb", board_text);
    put_text("p.copperline-preview/project/sub/deep/notes.txt", "mine\n");
    check(!compare(board_text) && strcmp(error.reason, "preview_changed") == 0,
          "a changed preview gives no difference");
    clear(preview);
    check(four_edits() && store(), "preview with another report");
    put_text("p.copperline-preview/report.json", "{}\n");
    check(!compare(board_text) && strcmp(error.reason, "preview_changed") == 0,
          "a changed report gives no difference");
    check(four_edits(), "four edits for another project");
    clear(preview);
    check(store(), "preview of another project");
    char other[CP_PATH_CAP];
    put_text("q/q.kicad_pro", project_text);
    put_text("q/q.kicad_pcb", board_text);
    cp_error_clear(&error);
    check(cp_path_join(other, root, "q")
              && !cp_board_save_difference(other, preview, &context, &work, &difference, &error)
              && strcmp(error.reason, "other_preview") == 0, "the preview of another project");
    clear(other);
    check(cp_preview_take(root, "p/p.kicad_pcb", &error), "take the board");
    check(!cp_board_save_difference(directory, NULL, &context, &work, &difference, &error)
              && strcmp(error.reason, "board_not_found") == 0, "no board");
    clear(preview);
    check(!compare(board_text) && strcmp(error.reason, "preview_incomplete") == 0,
          "no preview");
}

/* Remove the object from the text. */
static void drop(char *text, const char *uuid)
{
    char *at = strstr(text, uuid);
    char *start = at;
    while (at != NULL && start > text && strncmp(start, "\n\t(", 3U) != 0) {
        start--;
    }
    const char *end = at == NULL ? NULL : strstr(at, "\n\t)\n");
    check(end != NULL, uuid);
    if (end != NULL) {
        memmove(start, end + 3, strlen(end + 3) + 1U);
    }
}

/* The project has the changes of the batch, and then the person changed it. */
static void test_difference_after_apply(void)
{
    static char text[TEXT_CAP];
    char name[CP_TX_NAME_CAP];
    char made[CP_OBJECT_UUID_CAP] = {0};
    start(board_text);
    check(four_edits() && store() && apply(name), "apply before the difference");
    for (size_t i = 0U; i < batch.count; ++i) {
        if (batch.patches[i].action == CP_BATCH_CREATED) {
            (void)cp_copy(made, sizeof made, batch.patches[i].uuid);
        }
    }
    (void)snprintf(text, sizeof text, "%s", get("p/p.kicad_pcb"));
    check(compare(text) && work.applied && difference.listed == 0U && !difference.only_layout,
          "the changes of the batch are not a difference");
    drop(text, made);
    drop(text, ID "03");
    check(compare(text) && work.applied && difference.listed == 2U && difference.deleted == 2U
              && (lists(0U, CP_BATCH_DELETED, made) || lists(1U, CP_BATCH_DELETED, made))
              && (lists(0U, CP_BATCH_DELETED, ID "03") || lists(1U, CP_BATCH_DELETED, ID "03")),
          "the person deleted an object of the batch");
    check(undo(name) && strcmp(view.state, "review") == 0, "an undo that leaves the board");
    check(!compare(text) && strcmp(error.reason, "undo_incomplete") == 0,
          "no difference after a part of an undo");
    start(board_text);
    check(four_edits() && store() && apply(name) && undo(name), "a complete undo");
    check(compare(HEAD SEGMENT("01", "1") SEGMENT("02", "2") SEGMENT("03", "3")
                  "\t(embedded_fonts no)\n)\n")
              && !work.applied && difference.listed == 1U && lists(0U, CP_BATCH_DELETED, ID "04"),
          "the difference after an undo");
    put_text("p.copperline/0009/journal.json", "{}\n");
    check(!compare(board_text) && strcmp(error.reason, "damaged_transaction") == 0,
          "a damaged checkpoint can be that of the preview");
    put_text("p/p.kicad_pcb", board_text);
    check(four_edits() && store() && apply(name), "a damaged checkpoint before the preview");
    (void)get("p/p.kicad_pcb");
    check(cp_board_save_difference(directory, NULL, &context, &work, &difference, &error)
              && work.applied && difference.listed == 0U,
          "the newer checkpoint is found before the damaged one");
}

/* The person puts the old files back without an undo. */
static void put_back(void)
{
    put_text("p/p.kicad_pcb", board_text);
    put_text("p/p.kicad_pro", project_text);
}

/* The same preview is applied two times, or the same edit has two previews. */
static void test_difference_again(void)
{
    char name[2][CP_TX_NAME_CAP];
    char digest[CP_SHA256_CAP];
    start(board_text);
    check(four_edits() && store() && apply(name[0]), "the first apply");
    put_back();
    check(apply(name[1]), "the same preview again");
    check(undo(name[1]) && strcmp(view.state, "restored") == 0, "undo of the second apply");
    check(compare(board_text) && !work.applied && difference.listed == 0U,
          "the newest checkpoint tells the state");
    check(apply(name[1]) && cp_tx_view(directory, name[1], &view, &error)
              && strcmp(view.state, "applied") == 0, "the third apply");
    (void)get("p.copperline-preview/project/p.kicad_pcb");
    check(cp_board_save_difference(directory, NULL, &context, &work, &difference, &error)
              && work.applied && difference.listed == 0U, "the third apply tells the state");
    /* The person changes the board, so an undo leaves it. */
    put_text("p/p.kicad_pcb", HEAD "\t(embedded_fonts no)\n)\n");
    check(undo(name[1]) && strcmp(view.state, "review") == 0, "a part of an undo");
    put_back();
    (void)cp_copy(digest, sizeof digest, save.digest);
    check(four_edits() && store() && strcmp(digest, save.digest) != 0,
          "the same edit has another digest");
    check(compare(board_text) && !work.applied && difference.listed == 0U,
          "the old checkpoints are not those of the new preview");
}

#define RECT(uuid) "\t(gr_rect\n\t\t(start 0 0)\n\t\t(end 9 5)\n\t\t(stroke\n\t\t\t(width 0.2)\n" \
    "\t\t\t(type solid)\n\t\t)\n\t\t(fill no)\n\t\t(layer \"Edge.Cuts\")\n\t\t(uuid \"" uuid \
    "\")\n\t)\n"

static bool one_edit(const char *uuid)
{
    CpBoardOp edit = edit_of(CP_EDIT_MOVE, uuid);
    return (bool)(run(&edit, 1U) && store());
}

static bool same(void)
{
    cp_error_clear(&error);
    return (bool)(cp_board_save_difference(directory, NULL, &context, &work, &difference,
                                           &error)
                  && difference.listed == 0U);
}

/* A person deletes a checkpoint, and the next one gets its number. */
static void test_deleted_checkpoint(void)
{
    static char old[TEXT_CAP];
    char name[CP_TX_NAME_CAP];
    char first[CP_PATH_CAP];
    char digest[CP_SHA256_CAP];
    check(cp_path_join(first, root, "p.copperline/0001"), "path");
    start(board_text);
    check(one_edit(ID "01") && apply(name) && one_edit(ID "02"), "a preview after an apply");
    (void)snprintf(old, sizeof old, "%s", get("p/p.kicad_pcb"));
    clear(first);
    check(apply(name) && strcmp(name, "0001") == 0, "the number is used again");
    check(same() && work.applied, "the checkpoint with the same number");
    (void)cp_copy(digest, sizeof digest, save.digest);
    put_text("p/p.kicad_pcb", old);
    check(one_edit(ID "02") && strcmp(digest, save.digest) != 0 && same() && !work.applied,
          "the same edit again has another digest");
    start(board_text);
    check(one_edit(ID "01") && apply(name) && one_edit(ID "02") && apply(name)
              && strcmp(name, "0002") == 0, "two checkpoints");
    clear(first);
    check(same() && work.applied, "the first checkpoint is deleted");
    put_text("p/p.kicad_pcb", board_text);
    check(undo(name) && strcmp(view.name, "0001") == 0 && strcmp(view.state, "review") == 0,
          "an undo with the number of the deleted checkpoint");
    check(!same() && strcmp(error.reason, "undo_incomplete") == 0, "the undo is refused");
}

/* A turned rectangle becomes a polygon. The board of the person had a rectangle. */
static void test_difference_type(void)
{
    static const char *const short_id = HEAD RECT("abc") SEGMENT("01", "1")
        "\t(embedded_fonts no)\n)\n";
    CpBoardOp edit = edit_of(CP_EDIT_ROTATE, ID "70");
    edit.angle = 450000000000;
    edit.has_center = true;
    start(HEAD RECT(ID "70") SEGMENT("01", "1") "\t(embedded_fonts no)\n)\n");
    check(run(&edit, 1U) && store(), "turn a rectangle");
    check(strstr(get("p.copperline-preview/report.json"),
                 "\"type\":\"gr_poly\",\"type_before\":\"gr_rect\"") != NULL, "both types");
    check(compare(HEAD SEGMENT("01", "1") "\t(embedded_fonts no)\n)\n")
              && difference.listed == 1U && lists(0U, CP_BATCH_DELETED, ID "70")
              && difference.items[0].type == CP_NAME_GR_RECT, "the type on the board");
    /* An object without a complete UUID has the type as its identity. */
    edit.uuid = "abc";
    start(short_id);
    check(run(&edit, 1U) && store() && compare(short_id) && difference.listed == 0U,
          "a rectangle with a short UUID");
}

/* A report must have exactly the form that Copperline writes. */
#define OBJECTS "\"objects\":["
#define ROW(action, type, uuid, before, after) "{\"action\":" action ",\"type\":\"segment\"," \
    "\"type_before\":" type ",\"uuid\":" uuid ",\"before\":" before ",\"after\":" after "}"
#define TYPE "\"segment\""
#define UUID "\"0a0b0c0d-0000-4000-8000-000000000001\""
#define SCHEMA "{\"schema\":\"copperline.board-edit.v1\",\"base\":\"fnv1a64:00000000000000ff\","
#define BASE SCHEMA "\"checkpoints\":\"x\","
#define ONE "\"fnv1a64:0123456789abcdef\""
#define GOOD ROW("\"changed\"", TYPE, UUID, ONE, ONE)

static bool parse(size_t len)
{
    return cp_board_save_parse(&work, len);
}

static void test_report(void)
{
    static const struct {
        const char *text;
        bool good;
    } rows[] = {
        {GOOD, true},
        {GOOD "," GOOD, true},
        {ROW("\"created\"", "null", UUID, "null", ONE), true},
        {ROW("\"deleted\"", TYPE, UUID, ONE, "null"), true},
        {ROW("\"changed\"", TYPE, "null", ONE, ONE), true},
        {ROW("\"changed\"", "\"gr_rect\"", UUID, ONE, ONE), true},
        {ROW("\"created\"", TYPE, UUID, "null", ONE), false},
        {ROW("\"created\"", TYPE, UUID, ONE, ONE), false},
        {ROW("\"deleted\"", "null", UUID, "null", "null"), false},
        {ROW("\"deleted\"", TYPE, UUID, ONE, ONE), false},
        {ROW("\"changed\"", "null", UUID, "null", ONE), false},
        {ROW("\"changed\"", "null", UUID, ONE, ONE), false},
        {ROW("\"changed\"", "\"\"", UUID, ONE, ONE), false},
        {ROW("\"changed\"", "\"unknown_list\"", UUID, ONE, ONE), false},
        {ROW("\"changed\"", "1", UUID, ONE, ONE), false},
        {ROW("\"moved\"", TYPE, UUID, ONE, ONE), false},
        {ROW("\"changed\"", TYPE, UUID, "\"fnv1a64:0123\"", ONE), false},
        {ROW("\"changed\"", TYPE, UUID, "\"fnv1a64:0123456789ABCDEF\"", ONE), false},
        {ROW("\"changed\"", TYPE, UUID, "\"\"", ONE), false},
        {ROW("\"changed\"", TYPE, UUID, "1", ONE), false},
        {ROW("\"created\"", "null", UUID, "1", ONE), false},
        {ROW("\"deleted\"", TYPE, UUID, ONE, "false"), false},
        {ROW("\"changed\"", TYPE, "\"\"", ONE, ONE), false},
        {ROW("\"changed\"", TYPE, "1", ONE, ONE), false},
        {ROW("\"changed\"", TYPE, "\"12\"", ONE, ONE), false},
        {ROW("\"changed\"", TYPE, "\"0A0B0C0D-0000-4000-8000-000000000001\"", ONE, ONE), false},
        {ROW("\"changed\"", TYPE, "\"0a0b0c0d000040008000000000000001\"", ONE, ONE), false},
        {ROW("\"changed\"", TYPE, "\"0a0b0c0d-0000-4000-8000-000000000001-\"", ONE, ONE), false},
        {"{\"action\":\"changed\"}", false},
        {"{\"action\":\"changed\",\"action\":\"changed\"}", false},
        {"1", false}
    };
    static const struct {
        const char *text;
        bool good;
    } reports[] = {
        {BASE "\"other\":{\"a\":[1]}," OBJECTS "]}", true},
        {BASE OBJECTS "]", false},
        {BASE OBJECTS "]} x", false},
        {BASE "\"objects\":1}", false},
        {"{" OBJECTS "]}", false},
        {"[]", false},
        {"{\"schema\":\"copperline.eval.v1\"}", false}
    };
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        int len = snprintf(work.report, sizeof work.report, "%s%s]}", BASE OBJECTS, rows[i].text);
        if (len < 0 || parse((size_t)len) != rows[i].good) {
            failures++;
            printf("FAIL row %lu\n", (unsigned long)i);
        }
    }
    for (size_t i = 0U; i < sizeof reports / sizeof reports[0]; ++i) {
        size_t len = strlen(reports[i].text);
        memcpy(work.report, reports[i].text, len + 1U);
        if (parse(len) != reports[i].good) {
            failures++;
            printf("FAIL report %lu\n", (unsigned long)i);
        }
    }
    check(work.base == 0U, "a refused report has no base");
}

/* A report cannot have more objects than a batch. */
static void test_report_size(void)
{
    static const char row[] = GOOD ",";
    const size_t start_len = sizeof BASE OBJECTS - 1U;
    const size_t most = (size_t)CP_BATCH_MAX_EDITS;
    memcpy(work.report, BASE OBJECTS, start_len);
    for (size_t i = 0U; i <= most; ++i) {
        memcpy(work.report + start_len + i * (sizeof row - 1U), row, sizeof row - 1U);
    }
    for (size_t extra = 0U; extra < 2U; ++extra) {
        const size_t len = start_len + (most + extra) * (sizeof row - 1U) - 1U;
        char old[3];
        memcpy(old, work.report + len, sizeof old);
        memcpy(work.report + len, "]}", sizeof old);
        check(parse(len + 2U) == (extra == 0U), "the largest report");
        memcpy(work.report + len, old, sizeof old);
    }
    check(work.change_count == most, "the number of the objects");
}

/* The first object of write_many. */
static size_t many_start;

/* The text of a board with many objects. skip and other name one object. */
static void write_many(size_t count, size_t skip, size_t other)
{
    int len = snprintf(many, sizeof many, "(kicad_pcb");
    for (size_t i = many_start; i < count && len > 0; ++i) {
        size_t at = i;
        if (i != skip) {
            len += snprintf(many + len, sizeof many - (size_t)len,
                            "(via(uuid \"%08lx-0000-4000-8000-000000000000\")(size %d))",
                            (unsigned long)at, i == other ? 2 : 1);
        }
    }
    (void)snprintf(many + len, sizeof many - (size_t)len, ")");
}

static void digest_many(CpBoardDigest *digest)
{
    CpBoardWorkspace all = {many, sizeof many, strlen(many), 0U, NULL, 0U};
    cp_board_digest(digest, &all);
}

/* The object with this number: its digest item. */
static CpDigestItem item_of(const CpBoardDigest *digest, size_t at)
{
    CpDigestItem item = {{(uint64_t)at << 32U | 0x4000U, 0x8000000000000000ULL}, 0U,
                         CP_NAME_VIA, true};
    for (size_t i = 0U; i < digest->count; ++i) {
        if (digest->items[i].identity[0] == item.identity[0]) {
            item.content = digest->items[i].content;
        }
    }
    return item;
}

/* A batch deleted the object gone, changed the object other, and created the
 * object made. The undo gives the digest of the board before it, also when a
 * digest cannot have all objects. */
static void undo_many(size_t count, size_t made, bool last)
{
    static CpDigestUndo changes[3];
    size_t gone = last ? count - 2U : 7U;
    size_t other = 9U;
    write_many(count, made, count);
    digest_many(&digests[0]);
    changes[0].action = CP_BATCH_DELETED;
    changes[0].item = item_of(&digests[0], gone);
    changes[0].before = changes[0].item;
    changes[1].action = CP_BATCH_CHANGED;
    changes[1].before = item_of(&digests[0], other);
    changes[2].action = CP_BATCH_CREATED;
    write_many(count, gone, other);
    digest_many(&digests[1]);
    changes[1].item = item_of(&digests[1], other);
    changes[2].item = item_of(&digests[1], made);
    check(cp_board_digest_undo(&digests[1], changes, 3U, digests[0].board), "undo of a digest");
    cp_board_digest_compare(&digests[0], &digests[1], &difference);
    check(digests[0].total == digests[1].total && digests[0].board == digests[1].board
              && difference.created + difference.changed + difference.deleted == 0U,
          "the digest of the board before the batch");
    changes[1].item.content++;
    digest_many(&digests[1]);
    check(!cp_board_digest_undo(&digests[1], &changes[1], 1U, 0U), "an unknown object");
}

/* The batch deleted the last object, which the digest does not know, and created
 * the object 50. Then a person deleted the first hundred, so the new digest knows all objects. */
static void undo_unknown(void)
{
    static CpDigestUndo changes[2];
    const size_t count = (size_t)MANY;
    write_many(count, 50U, count);
    digest_many(&digests[0]);
    changes[0].action = CP_BATCH_DELETED;
    changes[0].item = item_of(&digests[0], count - 1U);
    changes[0].before = changes[0].item;
    changes[1].action = CP_BATCH_CREATED;
    write_many(count - 1U, count, count);
    digest_many(&digests[1]);
    changes[1].item = item_of(&digests[1], 50U);
    check(cp_board_digest_undo(&digests[1], changes, 2U, digests[0].board),
          "undo of the last object");
    many_start = 100U;
    write_many(count, count, count);
    many_start = 0U;
    digest_many(&digests[0]);
    cp_board_digest_compare(&digests[1], &digests[0], &difference);
    check(digests[1].total == count - 1U && difference.deleted == 99U
              && difference.created == 0U && difference.changed == 0U && !difference.complete,
          "objects that a digest does not know");
}

static void test_digest_undo(void)
{
    const size_t most = (size_t)CP_DIGEST_MAX_OBJECTS;
    undo_unknown();
    undo_many(100U, 50U, false);
    undo_many(most, 50U, false);
    undo_many(most + 1U, 50U, false);
    undo_many(most + 1U, 50U, true);
    undo_many((size_t)MANY, 50U, true);
    undo_many((size_t)MANY, (size_t)MANY - 1U, false);
    check(strcmp(cp_object_name_text(CP_NAME_VIA), "via") == 0
              && cp_object_name_text(CP_NAME_COUNT)[0] == '\0', "the name of a type");
}

int main(int argc, char **argv)
{
    /* Three cases, because a hash of a large file is slow with the sanitizers. */
    const bool sizes = (bool)(argc == 3 && strcmp(argv[2], "sizes") == 0);
    const bool limits = (bool)(argc == 3 && strcmp(argv[2], "limits") == 0);
    const bool growth = (bool)(argc == 3 && strcmp(argv[2], "growth") == 0);
    if ((argc != 2 && !sizes && !limits && !growth) || !cp_platform_canonical(root, argv[1])
        || !cp_path_join(directory, root, "p")
        || !cp_path_join(preview, root, "p.copperline-preview")) {
        printf("usage: copperline-board-save-tests <directory> [sizes|limits|growth]\n");
        return 2;
    }
    toolchain.candidate_count = 1U;
    if (argc == 3) {
        if (sizes) {
            test_size();
            test_other_limits();
            test_copy_limits();
        } else if (limits) {
            test_size_limits();
        } else {
            test_growth();
        }
        cp_board_workspace_release(&board);
        printf("%d failures\n", failures);
        return failures == 0 ? 0 : 1;
    }
    test_preview();
    test_line_endings();
    test_refusals();
    test_record();
    test_source_changed();
    test_state();
    test_difference();
    test_difference_after_apply();
    test_difference_again();
    test_deleted_checkpoint();
    test_difference_type();
    test_report();
    test_report_size();
    test_digest_undo();
    cp_board_workspace_release(&board);
    printf("%d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
