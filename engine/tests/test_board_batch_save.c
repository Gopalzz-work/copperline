/* The preview of a board batch on the disk, its apply and undo with the project
 * transactions, and the difference to a board that somebody else changed.
 * Usage: copperline-board-save-tests <empty directory> */
#include <stdio.h>
#include <string.h>
#include "../src/board_batch_save.h"
#include "../src/platform/platform.h"
#include "../src/preview_files.h"
#include "../src/project_tx.h"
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
    MANY = 65600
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
    request.project = directory;
    request.preview = NULL;
    request.toolchain = &toolchain;
    request.board = &board;
    request.batch = &batch;
    request.project_text = ask.project;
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
              && strstr(file_text, "\"action\":\"deleted\",\"type\":\"segment\",\"uuid\":\"" ID "02\"")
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

static void test_apply(const char *text)
{
    char name[CP_TX_NAME_CAP];
    char digest[CP_SHA256_CAP];
    start(text);
    check(four_edits() && store(), "preview before the apply");
    check(apply(name) && plan.count == 2U, "apply changes two files");
    check(strlen(get("p/p.kicad_pcb")) == board.len
              && memcmp(file_text, board.data, board.len) == 0, "the new board is in the project");
    check((strstr(file_text, "\r\n") != NULL) == (strstr(text, "\r\n") != NULL), "line endings");
    /* The next batch starts from the saved board. */
    CpBoardOp next = edit_of(CP_EDIT_MOVE, ID "03");
    check(run(&next, 1U), "the next batch");
    request.project_text.data = NULL;
    check(store(), "the next preview without the text of the project file");
    cp_error_clear(&error);
    check(cp_tx_view(directory, name, &view, &error)
              && cp_copy(digest, sizeof digest, view.digest)
              && cp_tx_recover(directory, name, digest, NULL, &view, &error), "undo");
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
    check(strstr(error.message, "16777216") != NULL, "the error names the limit");
    batch.base_len = len;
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
    check(four_edits(), "four edits again");
    request.project_text.data = NULL;
    refused("missing_project_text");
    CpBoardOp back[2] = {edit, edit};
    back[1].point.x = -MM;
    check(run(back, 2U) && batch.count == 0U, "two edits without a result");
    refused("no_change");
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
    check(!compare(board_text) && strcmp(error.reason, "preview_incomplete") == 0,
          "no preview");
}

/* A report must have exactly the form that Copperline writes. */
static void test_report(void)
{
#define OBJECTS "\"objects\":["
#define ROW(action, before, after) "{\"action\":\"" action "\",\"type\":\"segment\",\"uuid\":\"" ID \
    "01\",\"first_edit\":0,\"last_edit\":0,\"before\":" before ",\"after\":" after "}"
#define BASE "{\"schema\":\"copperline.board-edit.v1\",\"base\":\"fnv1a64:00000000000000ff\","
#define ONE "\"fnv1a64:0123456789abcdef\""
    static const struct {
        const char *text;
        bool good;
    } rows[] = {
        {BASE OBJECTS ROW("changed", ONE, ONE) "]}", true},
        {BASE OBJECTS ROW("created", "null", ONE) "," ROW("deleted", ONE, "null") "]}", true},
        {BASE "\"other\":{\"a\":[1]}," OBJECTS "]}", true},
        {BASE OBJECTS ROW("created", ONE, ONE) "]}", false},
        {BASE OBJECTS ROW("deleted", "null", "null") "]}", false},
        {BASE OBJECTS ROW("changed", "null", ONE) "]}", false},
        {BASE OBJECTS ROW("moved", ONE, ONE) "]}", false},
        {BASE OBJECTS ROW("changed", "\"fnv1a64:0123\"", ONE) "]}", false},
        {BASE OBJECTS ROW("changed", "\"fnv1a64:0123456789ABCDEF\"", ONE) "]}", false},
        {BASE OBJECTS ROW("changed", "\"\"", ONE) "]}", false},
        {BASE OBJECTS ROW("changed", "1", ONE) "]}", false},
        {BASE OBJECTS "{\"action\":\"changed\"}]}", false},
        {BASE OBJECTS "1]}", false},
        {BASE OBJECTS "{\"action\":\"changed\",\"action\":\"changed\"}]}", false},
        {BASE OBJECTS "{\"action\":\"changed\",\"type\":\"unknown_list\",\"uuid\":null,"
              "\"before\":" ONE ",\"after\":" ONE "}]}", false},
        {BASE OBJECTS "{\"action\":\"changed\",\"type\":\"setup\",\"uuid\":null,"
              "\"before\":" ONE ",\"after\":" ONE "}]}", true},
        {BASE OBJECTS "{\"action\":\"changed\",\"type\":\"setup\",\"uuid\":\"12\","
              "\"before\":" ONE ",\"after\":" ONE "}]}", false},
        {BASE OBJECTS "]", false},
        {BASE OBJECTS "]} x", false},
        {BASE "\"objects\":1}", false},
        {"{" OBJECTS "]}", false},
        {"[]", false},
        {"{\"schema\":\"copperline.eval.v1\"}", false}
    };
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        size_t len = strlen(rows[i].text);
        memcpy(work.report, rows[i].text, len + 1U);
        if (cp_board_save_parse(&work, len) != rows[i].good) {
            failures++;
            printf("FAIL report %lu\n", (unsigned long)i);
        }
    }
    check(work.base == 0U, "a refused report has no base");
}

/* The text of a board with many objects. skip and other name one object. */
static void write_many(size_t count, size_t skip, size_t other)
{
    int len = snprintf(many, sizeof many, "(kicad_pcb");
    for (size_t i = 0U; i < count && len > 0; ++i) {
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
    changes[1].action = CP_BATCH_CHANGED;
    changes[1].before = item_of(&digests[0], other).content;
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

static void test_digest_undo(void)
{
    const size_t most = (size_t)CP_DIGEST_MAX_OBJECTS;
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
    if (argc != 2 || !cp_platform_canonical(root, argv[1])
        || !cp_path_join(directory, root, "p")
        || !cp_path_join(preview, root, "p.copperline-preview")) {
        printf("usage: copperline-board-save-tests <directory>\n");
        return 2;
    }
    toolchain.candidate_count = 1U;
    test_preview();
    test_line_endings();
    test_refusals();
    test_difference();
    test_report();
    test_digest_undo();
    cp_board_workspace_release(&board);
    printf("%d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
