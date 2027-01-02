#include "board_batch_cli.h"
#include "board_args.h"
#include "board_report.h"
#include "check.h"
#include "command_storage.h"
#include "platform/platform.h"
#include "text.h"

static const char usage[] =
    "Usage: copperline eval <board.kicad_pcb> --base HASH (--edits <edits.json> | --edit JSON ...) [--preview <new-directory>] | "
    "copperline eval <board.kicad_pcb> --compare <preview>";

enum { MOST_EDITS = CP_TOOL_MAX_LIST, MOST_ARGUMENTS = 16, HASH_CAP = 32,
       EDIT_BYTES = 65536 };

typedef struct {
    const char *board;
    const char *base;
    const char *file;
    const char *preview;
    const char *compare;
    const char *edits[MOST_EDITS];
    size_t edit_count;
} Args;

typedef struct {
    CpBoardResult result;
    Args args;
    CpBoardBatchStorage *work;
    char project_file[CP_PATH_CAP];
    char hash[HASH_CAP];
} Command;

bool cp_board_batch_cli_accepts(int argc, char **argv)
{
    return (bool)(argc >= 3 && cp_text_is(argv[1], "eval") && cp_board_args_is_board(argv[2]));
}

/* Refusals */

/* What each refusal of an edit measured, and what it permits. The rules of the
 * board reader follow after these. */

#define FILE_OF CP_REFUSAL_FILE
#define EDITED CP_REFUSAL_QUERY
#define MEMBER CP_REFUSAL_ARGUMENT
#define PREVIEW CP_REFUSAL_OUTPUT
#define ANOTHER "another value"
#define PROJECT_LIMIT "256 files, 16777216 bytes for each and 67108864 for all, and 134217728 for the boards"
#define TREE_LIMIT "8 levels, 17 directories and 128 entries in each directory"

static const CpRefusalRule rules[] = {
    /* The text of the edits. */
    {"edits_file", NULL, "edits", MEMBER, "a file that cannot be read", "a file of at most 8388608 bytes"},
    {"edits_json", NULL, "edits", MEMBER, "a text of another form", "JSON objects of the documented form"},
    {"edit_member", "is missing", "edit_members", MEMBER, "no such member", "all members that the edit needs"},
    {"edit_member", NULL, "edit_members", MEMBER, "a member that the edit cannot have", "the members of the edit, each one time"},
    {"edit_value", NULL, "edit_members", MEMBER, "a value of another type", "the value that the message names"},
    {"library_not_found", NULL, "footprint_library", EDITED, "no such library", "a library of the project or of KiCad"},
    {"library_table", NULL, "footprint_library", FILE_OF, "a table that cannot be read", "a table that KiCad saved"},
    {"library_unsupported", NULL, "footprint_library", EDITED, "a library that cannot be used", "an enabled KiCad library in the project or the installation"},
    {"footprint_not_found", NULL, "footprint_library", EDITED, "no such footprint", "a footprint of the library"},
    /* The object. */
    {"object_locked", NULL, "object_lock", EDITED, "a lock on the object, its group or a part of it", "no lock"},
    {"object_in_pattern", NULL, "object_lock", EDITED, "a member of a tuning pattern", "an object outside a pattern"},
    {"object_missing", NULL, "edit_members", MEMBER, "no such member", "a UUID"},
    {"object_incomplete", NULL, "object_fields", EDITED, "an object without all its items", "the items that KiCad writes"},
    {"edit_unsupported", NULL, "edit_permitted", EDITED, "an edit that the object does not have", "an edit of the documented table"},
    {"center_missing", NULL, "edit_members", EDITED, "an object without a position", "the member center_nm"},
    {"board_read_only", NULL, "board_format", FILE_OF, "a board that Copperline can only read", "a board of a KiCad version that Copperline can write"},
    /* The values. */
    {"outside_range", NULL, "coordinates", EDITED, "a point or length outside the range", "2147483647 nm from the origin"},
    {"net_not_found", NULL, "net_exists", EDITED, "no such net", "a net of the board"},
    {"layer_not_found", NULL, "layer_exists", EDITED, "no such layer", "a layer of the board"},
    {"layer_not_copper", NULL, "layer_kind", EDITED, "a layer that is not copper", "a copper layer of the board"},
    {"invalid_width", NULL, "width", EDITED, ANOTHER, "more than 0 nm, or 0 for a filled area"},
    {"invalid_via", NULL, "via", EDITED, ANOTHER, "a diameter above the hole, a hole above 0, and two copper layers"},
    {"invalid_angle", NULL, "angle", EDITED, "more than 360 degrees", "-360 to 360 degrees"},
    {"invalid_points", NULL, "points", EDITED, "points that make no such shape", "the points of the documented table"},
    {"invalid_text", NULL, "text", EDITED, ANOTHER, "valid text, letters from 1000 to 250000000 nm, and a smaller line"},
    {"invalid_uuid", NULL, "object_unique", EDITED, ANOTHER, "a UUID that no object of the board has"},
    {"invalid_zone", NULL, "zone", EDITED, ANOTHER, "a minimum width above 0, and no negative value"},
    {"invalid_type", NULL, "edit_members", EDITED, "another type", "a type of the documented table"},
    {"invalid_edit", NULL, "edit_members", EDITED, "another edit", "an edit of the documented table"},
    {"invalid_limit", NULL, "board_limit", MEMBER, ANOTHER, "0 to 10000000, 25000000 or 100000000 nm, as for the rule in KiCad"},
    {"invalid_batch", NULL, "edits", MEMBER, "0 edits, or more than 16384", "1 to 16384 edits"},
    {"no_change", NULL, "edits", MEMBER, "a result equal to the board", "1 change or more"},
    /* The footprint. */
    {"invalid_footprint", NULL, "library_footprint", EDITED, "a footprint in another form than KiCad writes", "a footprint that a supported KiCad saved"},
    {"footprint_format", NULL, "library_footprint", EDITED, "another file format", "the file format of the board"},
    {"pad_missing", NULL, "footprint_pads", EDITED, "1 or more connected pads without a new pad", "a new pad for each connected pad"},
    {"pad_net_unclear", NULL, "footprint_pads", EDITED, "pads with one number and different nets", "one net for each pad number"},
    /* The files of the project. */
    {"board_changed", NULL, "board_revision", FILE_OF, "another board than that of the request", "the board with the hash in --base"},
    {"project_changed", NULL, "project_revision", FILE_OF, "other bytes than at the start", "the same bytes during the command"},
    {"source_changed", NULL, "project_revision", FILE_OF, "other bytes than at the start", "the same bytes during the command"},
    {"board_not_found", NULL, "project_board", FILE_OF, "no such board", "a board with the name of its project"},
    {"board_too_large", NULL, "board_size", FILE_OF, "more than 134217728 bytes", "134217728 bytes"},
    {"missing_project", NULL, "project_file", FILE_OF, "no .kicad_pro file with the name of the board", "exactly 1"},
    {"invalid_project_path", NULL, "project_file", FILE_OF, "a path that cannot be used", "1023 bytes"},
    {"unreadable_project", NULL, "project_files", FILE_OF, "a file or directory that cannot be read", "readable files"},
    {"path_escape", NULL, "project_files", FILE_OF, "a link", "files in the directory of the project"},
    {"unsupported_sheet_name", NULL, "project_files", FILE_OF, "a sheet with the name of a local file", "another name"},
    {"invalid_project", NULL, "project_file", FILE_OF, "a text that is not JSON", "a project that KiCad saved"},
    {"project_missing", NULL, "project_file", FILE_OF, "no project file", "exactly 1"},
    {"rules_missing", NULL, "project_file", FILE_OF, "not one list of board rules", "a project that KiCad saved"},
    {"temporary_in_project", NULL, "temporary_files", FILE_OF, "a temporary directory in the project", "a directory outside the project"},
    {"transaction_pending", NULL, "transaction", FILE_OF, "a change that is not complete", "no open change"},
    {"transaction_busy", NULL, "transaction", FILE_OF, "another command that changes the project", "no other command"},
    {"unreadable_transaction", NULL, "transaction", FILE_OF, "a directory that cannot be read", "a readable directory"},
    {"damaged_transaction", NULL, "transaction", FILE_OF, "a damaged checkpoint", "readable checkpoints"},
    {"undo_incomplete", NULL, "transaction", FILE_OF, "an undo that left some files", "a complete undo"},
    /* The preview. */
    {"invalid_preview", NULL, "preview", PREVIEW, "a directory that cannot be used", "a directory outside the project, the KiCad libraries and other previews"},
    {"preview_exists", NULL, "preview", PREVIEW, "a directory that is there", "a new directory"},
    {"preview_in_use", NULL, "preview", PREVIEW, "a preview that was changed or is open", "no such directory"},
    {"preview_incomplete", NULL, "preview", PREVIEW, "no complete preview", "a preview of this command"},
    {"preview_changed", NULL, "preview", PREVIEW, "other files than those of the preview", "the files that Copperline wrote"},
    {"other_preview", NULL, "preview", PREVIEW, "a preview of another command or project", "a preview of edits of this board"},
    {"cleanup_failed", NULL, "write", PREVIEW, "a directory that stays", "no such directory"},
    {"write_failed", NULL, "write", PREVIEW, "not all bytes written", "all bytes"},
    /* KiCad and the engine. */
    {"no_toolchain", NULL, "kicad", FILE_OF, "no supported KiCad", "a supported KiCad"},
    {"missing_cli", NULL, "kicad", FILE_OF, "no supported KiCad", "a supported KiCad"},
    {"recorded_missing", NULL, "kicad", FILE_OF, "no KiCad of the project record", "the KiCad of the project record"},
    {"library_mismatch", NULL, "kicad", FILE_OF, "other KiCad libraries", "the libraries of the KiCad version"},
    {"unsupported_version", NULL, "kicad", FILE_OF, "another KiCad version", "a supported KiCad"},
    {"ambiguous_toolchain", NULL, "kicad", FILE_OF, "2 or more KiCad installations", "exactly 1, or a setting that selects one"},
    {"invalid_setting", NULL, "kicad", FILE_OF, "a machine setting that is not valid", "valid settings"},
    {"invalid_profile", NULL, "kicad", FILE_OF, "a project record that is not valid", "a valid record"},
    {"unreadable_directory", NULL, "kicad", FILE_OF, "a KiCad directory that cannot be read", "a readable directory"},
    {"probe_failed", NULL, "kicad", FILE_OF, "a KiCad that did not give its version", "a KiCad that starts"},
    {"timeout", NULL, "time", FILE_OF, "a KiCad that did not answer in time", "the time of COPPERLINE_KICAD_TIMEOUT_MS"},
    {"stopped", NULL, "time", FILE_OF, "a command that was stopped", "a complete command"},
    {"limit_exceeded", "256 MiB", "board_size", FILE_OF, "more than 268435456 bytes", "268435456 bytes"},
    {"limit_exceeded", "Use smaller batches", "edit_memory", MEMBER, "more memory than the edits can have", "33554432 bytes for all changed objects"},
    {"limit_exceeded", "16384 edits", "edits", MEMBER, "more than 16384 edits", "16384 edits"},
    {"limit_exceeded", "262144 points", "edits", MEMBER, "more than 262144 points", "262144 points"},
    {"limit_exceeded", "texts of the edits", "edits", MEMBER, "more than 8388608 bytes", "8388608 bytes"},
    {"limit_exceeded", "larger than 16 MiB", "library_footprint", MEMBER, "more than 16777216 bytes", "16777216 bytes"},
    {"limit_exceeded", "nested too deeply", "groups", EDITED, "32 groups around the object or more", "31 groups"},
    {"limit_exceeded", "too many groups", "groups", FILE_OF, "more groups and names than a batch can have", "65536 names"},
    {"limit_exceeded", "One --edit", "edits", MEMBER, "a longer text", "65536 bytes, or a file with 8388608 bytes"},
    {"limit_exceeded", "too many objects", "edits", MEMBER, "more than 16384 changed objects", "16384 objects"},
    {"limit_exceeded", "net name", "net_exists", EDITED, "a net name that is too long", "a net of the board"},
    {"limit_exceeded", "too many files or bytes", "project_files", FILE_OF, "more files or bytes than permitted", PROJECT_LIMIT},
    {"limit_exceeded", "too many levels", "project_files", FILE_OF, "more directories or levels than permitted", TREE_LIMIT},
    {"limit_exceeded", "too many entries", "project_files", FILE_OF, "more entries in a directory than permitted", TREE_LIMIT},
    {"limit_exceeded", "path of the project", "project_files", FILE_OF, "a path that is too long", "a shorter path"},
    {"limit_exceeded", ".kicad_pro file", "project_file", FILE_OF, "a project file that is too large", "65536 bytes and 32 levels"},
    {"limit_exceeded", "name length budget", "project_file", FILE_OF, "a name that is too long", "a shorter name of the project"},
    {"limit_exceeded", "Recorded toolchain profile", "kicad", FILE_OF, "a project record that is too large", "a record that Copperline wrote"},
    {"limit_exceeded", "search for KiCad", "kicad", FILE_OF, "more settings or installations than permitted", "1024 entries and 32766 bytes in PATH, and 8 installations"},
    {"limit_exceeded", "8192-byte", "kicad", FILE_OF, "a setting of more than 8192 bytes", "8192 bytes"},
    {"limit_exceeded", "nesting budget", "kicad", FILE_OF, "a project record with more than 32 levels", "32 levels"},
    {"limit_exceeded", "budget", "project_files", FILE_OF, "more sheets, parts or names than permitted", "the documented limits of a project"},
    {"edit_invalid", NULL, "edit_result", FILE_OF, "a result that is not a correct board", "a correct board"},
    {"result_mismatch", NULL, "edit_result", FILE_OF, "a result that is not that of the preview", "equal bytes"},
    {"undo_failed", NULL, "edit_result", FILE_OF, "bytes that did not return", "the old bytes"},
    {"usage", "--edits or --edit", "arguments", MEMBER, NULL, "edits with a base, or one preview to compare"},
    {"usage", "--base", "board_revision", MEMBER, NULL, "the hash of the board from copperline inspect"},
    {"usage", "16 times", "arguments", MEMBER, "17 or more", "16, or a file with 16384 edits"}
};

const CpRefusalTable cp_board_batch_refusals = {
    rules, sizeof rules / sizeof rules[0], &cp_board_refusals
};

/* Arguments */

static bool fail_value(CpBoardResult *result, const char *message, const char *argument, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *value)
{
    cp_error_set(&result->error, CP_STATUS_INPUT, "invalid_input", "usage", message, usage);
    result->refusal.argument = argument;
    result->refusal.measured = value;
    return false;
}

/* Take each --edit with its value out. The others have one value each. */
static bool read_args(int argc, char **argv, Command *c)
{
    Args *args = &c->args;
    const CpBoardOption options[] = {
        {"--base", &args->base}, {"--edits", &args->file}, {"--preview", &args->preview},
        {"--compare", &args->compare}
    };
    const CpBoardOptions all = {options, sizeof options / sizeof options[0], &args->board};
    char *others[MOST_ARGUMENTS] = {NULL};
    size_t count = 0U;
    for (int i = 2; i < argc; ++i) {
        bool edit = (bool)(cp_text_is(argv[i], "--edit") && i + 1 < argc);
        if ((edit && args->edit_count >= (size_t)MOST_EDITS)
            || (!edit && count >= (size_t)MOST_ARGUMENTS)) {
            return fail_value(&c->result, edit ? "The option --edit can be there 16 times. Use --edits for a file."
                                               : "The command has too many arguments.", argv[i], NULL);
        }
        if (edit) {
            i++;
            args->edits[args->edit_count] = argv[i];
            args->edit_count++;
        } else {
            others[count] = argv[i];
            count++;
        }
    }
    bool good = cp_board_args_read((int)count, others, 0, &all, usage, &c->result.refusal,
                                   &c->result.error);
    c->result.path = args->board;
    c->result.refusal.output = args->compare != NULL ? args->compare : args->preview;
    return good;
}

static bool check_args(Command *c)
{
    const Args *args = &c->args;
    bool edits = (bool)(args->file != NULL || args->edit_count > 0U);
    if (edits == (args->compare != NULL) || (args->file != NULL && args->edit_count > 0U)
        || (args->compare != NULL && (args->base != NULL || args->preview != NULL))) {
        return fail_value(&c->result, "Give edits with --edits or --edit, or a preview with --compare.",
                          "--edits", "none, or more than one of them");
    }
    if (edits && args->base == NULL) {
        return fail_value(&c->result, "The edits need --base, the hash of the board that they are for.",
                          "--base", "no value");
    }
    return true;
}

/* fnv1a64: and 16 lowercase digits, as the reports have it. */
static bool read_base(Command *c, uint64_t *base)
{
    static const char start[] = "fnv1a64:";
    const char *text = c->args.base;
    size_t at = 0U;
    uint64_t value = 0U;
    char again[HASH_CAP];
    while (at + 1U < sizeof start && text[at] == start[at]) {
        at++;
    }
    for (size_t i = at; at + 1U == sizeof start && i < at + 16U && text[i] != '\0'; ++i) {
        unsigned digit = text[i] >= '0' && text[i] <= '9'
            ? (unsigned)(text[i] - '0') : (unsigned)(unsigned char)text[i] - (unsigned)'a' + 10U;
        value = (value << 4U) | (uint64_t)(digit & 0xFU);
    }
    *base = value;
    return (bool)((cp_hash_format(again, value) && cp_text_is(again, text))
        || fail_value(&c->result, "The value of --base must be a hash such as fnv1a64:0123456789abcdef.",
                      "--base", text));
}

/* Edits */

static bool stopped(CpBoardResult *result)
{
    if (!cp_platform_interrupted()) {
        return false;
    }
    cp_error_set(&result->error, CP_STATUS_TIMEOUT, "timeout", "stopped",
        "The command was stopped before it was complete.", "Run the command again.");
    return true;
}

static void name_member(Command *c)
{
    const CpEditInput *input = &c->work->input;
    c->result.refusal.argument = input->member[0] != '\0' ? input->member : "--edits";
    if (input->value[0] != '\0') {
        c->result.refusal.measured = input->value;
    }
}

static bool read_file(Command *c)
{
    CpBoardBatchStorage *w = c->work;
    size_t len = 0U;
    if (cp_project_read_bounded(NULL, c->args.file, w->memory, (size_t)CP_EDIT_INPUT_BYTES, &len)
        != CP_READ_OK) {
        cp_error_set(&c->result.error, CP_STATUS_INPUT, "invalid_input", "edits_file",
            "The file with the edits cannot be read, or it is too large.",
            "Give the path of a JSON file of at most 8 MiB with --edits.");
        c->result.refusal.argument = c->args.file;
        return false;
    }
    return cp_edit_input_add(&w->input, w->memory, len, &c->result.error);
}

static bool fail_length(Command *c)
{
    cp_error_set(&c->result.error, CP_STATUS_INPUT, "invalid_input", "limit_exceeded",
        "One --edit is longer than 65536 bytes.", "Write the edits in a file, and use --edits.");
    c->result.refusal.argument = "--edit";
    return false;
}

static bool read_edits(Command *c)
{
    CpEditInput *input = &c->work->input;
    bool good = true;
    cp_edit_input_init(input);
    if (c->args.file != NULL) {
        good = read_file(c);
    }
    for (size_t i = 0U; i < c->args.edit_count && good; ++i) {
        size_t len = 0U;
        while (len <= (size_t)EDIT_BYTES && c->args.edits[i][len] != '\0') {
            len++;
        }
        good = (bool)(len <= (size_t)EDIT_BYTES || fail_length(c))
            && cp_edit_input_add(input, c->args.edits[i], len, &c->result.error);
    }
    if (!good && c->result.refusal.argument == NULL) {
        name_member(c);
    }
    return good;
}

/* The project file has the name of the board, so the board is the one of the
 * project. */
static bool open_project(Command *c)
{
    CpBoardBatchStorage *w = c->work;
    if (!cp_board_args_beside(c->args.board, ".kicad_pro", c->project_file)) {
        cp_error_set(&c->result.error, CP_STATUS_INPUT, "invalid_input", "invalid_project_path",
            "The path of the project is too long.", "Use a shorter path.");
        return false;
    }
    cp_context_init(&w->context);
    return cp_project_locate(&w->context, c->project_file, &c->result.error);
}

static bool open_board(Command *c, CpBoardWorkspace *board, size_t spare)
{
    CpBoardResult *result = &c->result;
    if (!cp_board_workspace_open_indexed(board, result->path, spare, &result->error)) {
        return false;
    }
    result->opened = true;
    result->bytes = board->len;
    result->hash = board->hash;
    if (cp_board_read(board->data, board->len, NULL, &result->info, &result->error)) {
        return true;
    }
    cp_board_workspace_release(board);
    return false;
}

static bool find_footprints(Command *c)
{
    CpBoardBatchStorage *w = c->work;
    const char *project = w->context.root_dir;
    cp_zero_bytes(&w->toolchain, sizeof w->toolchain);
    if (!cp_project_load_profile(&w->context, &c->result.error)) {
        return false;
    }
    /* The preview has the KiCad of the record of the project, as each other one. */
    w->toolchain.recorded = w->context.toolchain.recorded;
    if (!cp_toolchain_resolve(&w->toolchain, project, &c->result.error)) {
        return false;
    }
    const char *share = w->toolchain.selected_index < 0 ? ""
        : w->toolchain.candidates[w->toolchain.selected_index].library_root;
    if (!cp_edit_input_footprints(&w->input, project, share, &c->result.error)) {
        size_t at = w->input.failed;
        c->result.refusal.query = at < w->input.count ? w->input.edits[at].text : NULL;
        return false;
    }
    return true;
}

/* The project file is necessary only for its limits. It can be missing in the
 * batch, but not in the project. */
static bool plan(Command *c, const CpBoardWorkspace *board, uint64_t base)
{
    CpBoardBatchStorage *w = c->work;
    CpBatchRequest request = {board, base, &c->result.info, w->input.edits, w->input.count,
                              {w->project, 0U}};
    if (cp_project_read_bounded(w->context.root_dir, w->context.project_path, w->project,
                                (size_t)CP_BATCH_CLI_PROJECT, &request.project.len) != CP_READ_OK) {
        cp_error_set(&c->result.error, CP_STATUS_INPUT, "invalid_input", "unreadable_project",
            "The project file cannot be read, or it is too large.",
            "Correct the project directory, and run the command again.");
        return false;
    }
    cp_board_batch_init(&w->batch, w->memory, sizeof w->memory);
    if (cp_board_batch_plan(&w->batch, &request, &c->result.error)) {
        return true;
    }
    size_t at = w->batch.failed_edit;
    w->input.failed = at;
    c->result.refusal.query = at < w->input.count ? w->input.edits[at].uuid : NULL;
    c->result.refusal.argument = "--edits";
    if (cp_text_is(c->result.error.reason, "board_changed") && cp_hash_format(c->hash, board->hash)) {
        c->result.refusal.measured = c->hash;
    }
    return false;
}

static bool save(Command *c, CpBoardWorkspace *board)
{
    static CpBoardInfo after; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    CpBoardBatchStorage *w = c->work;
    const CpBoardSaveRequest place = {c->project_file, c->args.preview, &w->toolchain, board,
                                      &w->batch, NULL};
    return (bool)(!stopped(&c->result)
                  && cp_board_batch_apply(&w->batch, board, &after, &c->result.error)
                  && cp_board_save_preview(&place, &w->context, &w->save, &c->result.error));
}

static void preview(Command *c)
{
    CpBoardWorkspace board;
    uint64_t base = 0U;
    if (!read_base(c, &base) || !read_edits(c)
        || !open_board(c, &board, (size_t)CP_BOARD_MAX_EDIT)) {
        return;
    }
    if (open_project(c) && find_footprints(c) && !stopped(&c->result) && plan(c, &board, base)) {
        (void)save(c, &board);
    }
    cp_board_workspace_release(&board);
}

static void compare(Command *c)
{
    CpBoardBatchStorage *w = c->work;
    CpBoardWorkspace board;
    if (!open_board(c, &board, (size_t)CP_BOARD_EDIT_SLACK)) {
        return;
    }
    cp_board_workspace_release(&board);
    (void)(open_project(c)
           && cp_board_save_difference(c->project_file, c->args.compare, &w->context, &w->check,
                                       &w->difference, &c->result.error));
}

/* Report */

static void put_counts(CpBoardJson *json, const size_t counts[3])
{
    static const char *const names[] = {"created", "changed", "deleted"};
    cp_board_json_field(json, "counts");
    for (size_t i = 0U; i < 3U; ++i) {
        if (i == 0U) {
            cp_board_json_first(json, names[i]);
        } else {
            cp_board_json_field(json, names[i]);
        }
        cp_board_json_uint(json, counts[i]);
    }
    cp_board_json_raw(json, "}");
}

typedef struct {
    CpBatchAction action;
    CpObjectName type;
    const char *uuid;
    /* The number of the first edit from 0, or SIZE_MAX. */
    size_t edit;
} Change;

static void put_change(CpBoardJson *json, const Change *change)
{
    static const char *const actions[] = {"changed", "created", "deleted"};
    cp_board_json_first(json, "action");
    cp_board_json_string(json, actions[change->action]);
    cp_board_json_field(json, "type");
    cp_board_json_string(json, cp_object_name_text(change->type));
    cp_board_json_field(json, "uuid");
    cp_board_json_string(json, change->uuid);
    if (change->edit != SIZE_MAX) {
        cp_board_json_field(json, "edit");
        cp_board_json_uint(json, change->edit);
    }
    cp_board_json_raw(json, "}");
}

static Change change_at(const Command *c, size_t at)
{
    const CpBoardBatchStorage *w = c->work;
    Change change = {CP_BATCH_CHANGED, CP_NAME_OTHER, "", SIZE_MAX};
    if (c->args.compare != NULL) {
        change.action = w->difference.items[at].action;
        change.type = w->difference.items[at].type;
        change.uuid = w->difference.items[at].uuid;
    } else {
        change.action = w->batch.patches[at].action;
        change.type = w->batch.patches[at].type;
        change.uuid = w->batch.patches[at].uuid;
        change.edit = w->batch.patches[at].edit;
    }
    return change;
}

/* The first changes. The file report.json of the preview has all changes of a
 * batch. */
static void put_changes(CpBoardJson *json, const Command *c, size_t count, size_t total) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpBoardJsonPage page;
    cp_board_json_page_open(json, &page, "changes", 0U, 0U, total);
    for (size_t i = 0U; i < count && !page.full; ++i) {
        const Change change = change_at(c, i);
        CpBoardJson size;
        cp_board_json_init(&size, NULL);
        put_change(&size, &change);
        if (cp_board_json_page_take(json, &page, size.bytes)) {
            put_change(json, &change);
        }
    }
    cp_board_json_raw(json, "]}");
}

static void put_preview(CpBoardJson *json, const Command *c)
{
    const CpBoardBatch *batch = &c->work->batch;
    const CpBoardSave *place = &c->work->save;
    size_t counts[3] = {0U, 0U, 0U};
    for (size_t i = 0U; i < batch->count; ++i) {
        counts[0] += batch->patches[i].action == CP_BATCH_CREATED ? 1U : 0U;
        counts[1] += batch->patches[i].action == CP_BATCH_CHANGED ? 1U : 0U;
        counts[2] += batch->patches[i].action == CP_BATCH_DELETED ? 1U : 0U;
    }
    cp_board_json_field(json, "state");
    cp_board_json_string(json, place->binding.state);
    cp_board_json_field(json, "result_hash");
    cp_board_json_hash(json, batch->result);
    cp_board_json_field(json, "project");
    cp_board_json_string(json, c->project_file);
    cp_board_json_field(json, "preview");
    cp_board_json_string(json, place->preview);
    cp_board_json_field(json, "digest");
    cp_board_json_string(json, place->digest);
    cp_board_json_field(json, "refill_needed");
    cp_board_json_bool(json, batch->refill_needed);
    cp_board_json_field(json, "project_file_changed");
    cp_board_json_bool(json, (bool)(batch->project_len > 0U));
    put_counts(json, counts);
    put_changes(json, c, batch->count, batch->count);
}

static void put_difference(CpBoardJson *json, const Command *c)
{
    const CpBoardDifference *found = &c->work->difference;
    const size_t counts[3] = {found->created, found->changed, found->deleted};
    cp_board_json_field(json, "applied");
    cp_board_json_bool(json, c->work->check.applied);
    cp_board_json_field(json, "complete");
    cp_board_json_bool(json, found->complete);
    cp_board_json_field(json, "only_layout");
    cp_board_json_bool(json, found->only_layout);
    put_counts(json, counts);
    put_changes(json, c, found->listed, counts[0] + counts[1] + counts[2]);
}

static bool report(const Command *c, CpSink *out)
{
    static const CpBoardHeading heading = {"copperline.board-eval.v1", "eval"};
    const CpBoardBatchStorage *w = c->work;
    CpBoardJson json;
    cp_board_json_init(&json, out);
    if (cp_board_report_heading(&json, &heading, &c->result)) {
        if (c->args.compare != NULL) {
            put_difference(&json, c);
        } else {
            put_preview(&json, c);
        }
    } else if (w->input.failed != SIZE_MAX) {
        cp_board_json_field(&json, "failed_edit");
        cp_board_json_uint(&json, w->input.failed);
        if (w->batch.conflict[0] != '\0') {
            cp_board_json_field(&json, "conflict");
            cp_board_json_string(&json, w->batch.conflict);
        }
    }
    return cp_board_json_finish(&json);
}

static int write_command(int argc, char **argv, CpSink *out)
{
    static const Command empty = {0};
    /* Too large for the stack. */
    static Command command; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    command = empty;
    command.work = &cp_command_storage.mcp.operation.board_batch;
    command.work->input.failed = SIZE_MAX;
    command.work->batch.conflict[0] = '\0';
    command.result.table = &cp_board_batch_refusals;
    cp_board_info_init(&command.result.info);
    if (read_args(argc, argv, &command) && check_args(&command)) {
        if (command.args.compare != NULL) {
            compare(&command);
        } else {
            preview(&command);
        }
    }
    return report(&command, out) ? (int)command.result.error.status : (int)CP_STATUS_INTERNAL;
}

int cp_board_batch_cli_run(int argc, char **argv, FILE *out)
{
    CpSink sink;
    cp_sink_file(&sink, out);
    return write_command(argc, argv, &sink);
}

/* Tools */

static const CpToolParameter edit_parameters[] = {
    {"board", NULL, CP_TOOL_PATH, true, NULL, 0U, 0U,
     "Relative path of the .kicad_pcb file. Its project file has the same name."},
    {"base", "--base", CP_TOOL_TEXT, true, NULL, 0U, 0U,
     "The hash of the board from inspect_board. Another board is refused."},
    {"edits", "--edit", CP_TOOL_LIST, false, NULL, 0U, 0U,
     "The edits in their order. Each one is a JSON object as text, for example {\"edit\":\"move\",\"uuid\":\"...\",\"by_nm\":[1000000,0]}. At most 16 edits and 8191 bytes for all arguments."},
    {"edits_file", "--edits", CP_TOOL_PATH, false, NULL, 0U, 0U,
     "Relative path of a JSON file with a list of edits, for more than 16 edits."},
    {"preview", "--preview", CP_TOOL_PATH, true, NULL, 0U, 0U,
     "Relative path of the new directory for the preview, outside the project directory."}
};

static const CpToolMember edit_members[] = {
    {"board", "object", "The file before the edits, its hash and its format."},
    CP_BOARD_ITEM_MEMBERS,
    {"state", "string", "ready_for_confirmation, or needs_review if zones must be filled again."},
    {"result_hash", "string", "The hash of the board in the preview."},
    {"project", "string", "The project file."},
    {"preview", "string", "The directory with the changed project, and report.json with all changes."},
    {"digest", "string", "Names exactly this preview. The engineer uses it to apply the preview."},
    {"refill_needed", "boolean", "true if the copper of zones is old after the edits."},
    {"project_file_changed", "boolean", "true if a limit of the project changes."},
    {"counts", "object", "Number of created, changed and deleted objects."},
    {"changes", "object", "The total and the first objects: action, type, uuid and the number of the edit from 0."},
    {"failed_edit", "integer", "After an error: the number of the edit from 0."},
    {"conflict", "string", "After an error: the object that prevents the edit, for example a locked group."}
};

const CpTool cp_tool_edit_board = {
    "edit_board", "Preview board edits",
    "Make a preview of a batch of exact edits: move, rotate, flip, lock, delete, create and others. All edits are possible, or none is made. The board does not change. The engineer applies the preview with its digest.",
    CP_TOOL_COMMAND, "eval", write_command, NULL,
    edit_parameters, sizeof edit_parameters / sizeof edit_parameters[0],
    edit_members, sizeof edit_members / sizeof edit_members[0], true, false
};

static const CpToolParameter compare_parameters[] = {
    {"board", NULL, CP_TOOL_PATH, true, NULL, 0U, 0U,
     "Relative path of the .kicad_pcb file."},
    {"preview", "--compare", CP_TOOL_PATH, true, NULL, 0U, 0U,
     "Relative path of the directory of the preview from edit_board."}
};

static const CpToolMember compare_members[] = {
    {"board", "object", "The file, its hash and its format."},
    CP_BOARD_ITEM_MEMBERS,
    {"applied", "boolean", "true if the preview was applied. The changes are then those after it."},
    {"complete", "boolean", "false if the board is so large that there can be more changes."},
    {"only_layout", "boolean", "true if only the order of objects or of the parts of a footprint, the space, comments or the line endings changed."},
    {"counts", "object", "Number of created, changed and deleted objects."},
    {"changes", "object", "The total and the first objects: action, type and uuid."}
};

const CpTool cp_tool_compare_board = {
    "compare_board", "Find changes since a preview",
    "Name the objects that somebody else created, changed or deleted since a preview of edit_board. Use it when a preview is refused with stale_preview.",
    CP_TOOL_COMMAND, "eval", write_command, NULL,
    compare_parameters, sizeof compare_parameters / sizeof compare_parameters[0],
    compare_members, sizeof compare_members / sizeof compare_members[0], false, false
};
