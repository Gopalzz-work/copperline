#include "board_proof_run.h"
#include <string.h>
#include "board.h"
#include "board_workspace.h"
#include "check.h"
#include "library_guard.h"
#include "text.h"

enum {
    RUN_SAVED = 0,
    RUN_LIMITS = 1,
    RUN_STRICTEST = 2,
    /* The bytes between two looks for a stop request. */
    LOOK_BYTES = 1048576
};

static const char *const run_names[CP_PROOF_RUNS] = {"saved", "limits",
                                                     "strictest"};

static bool input_error(CpProofRun *r, const char *reason, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_error_set(&r->error, CP_STATUS_INPUT, "invalid_input", reason, message,
        "Pass the path of a .kicad_pcb file in a KiCad project directory with its .kicad_pro file.");
    return false;
}

static bool internal_error(CpProofRun *r)
{
    cp_error_set(&r->error, CP_STATUS_INTERNAL, "internal", "path_too_long",
        "A path of a private copy is too long, or its directory cannot be made.",
        "Set TMPDIR to a directory with a shorter path, and run the command again.");
    return false;
}

/* The name of a file of the project, for example "board.kicad_pro". */
static bool type_name(const CpProofSide *side, const char *type,
                      char out[CP_NAME_CAP])
{
    return (bool)(cp_copy(out, (size_t)CP_NAME_CAP, side->stem)
                  && cp_append(out, (size_t)CP_NAME_CAP, type));
}

/* The files */

/* Remove the type from the name of the board. */
static bool find_stem(CpProofSide *side)
{
    static const char type[] = ".kicad_pcb";
    size_t len = 0U;
    while (side->board[len] != '\0') {
        len++;
    }
    if (len < sizeof type
        || !cp_text_is(&side->board[len - (sizeof type - 1U)], type)) {
        return false;
    }
    (void)cp_copy(side->stem, sizeof side->stem, side->board);
    side->stem[len - (sizeof type - 1U)] = '\0';
    return true;
}

/* KiCad takes the project from the directory and the name of the given path. For
 * a link, these can be another project than that of the file itself. */
static bool is_link(const CpProofSide *side, const char *input)
{
    char parent[CP_PATH_CAP];
    char given[CP_PATH_CAP];
    char name[CP_NAME_CAP];
    if (!cp_path_split_parent(parent, name, input)) {
        /* A name without a directory. */
        return (bool)(!cp_platform_canonical(given, ".")
                      || !cp_text_is(given, side->files.root)
                      || !cp_text_is(input, side->board));
    }
    return (bool)(!cp_platform_canonical(given, parent)
                  || !cp_text_is(given, side->files.root)
                  || !cp_text_is(name, side->board));
}

static bool locate(CpProofRun *r, CpProofSide *side, const char *input, // NOLINT(bugprone-easily-swappable-parameters)
                   const char *allowed_root)
{
    char path[CP_PATH_CAP];
    side->files.count = 0U;
    side->out.saved = NULL;
    side->out.limits = NULL;
    side->out.strictest = NULL;
    if (!cp_platform_path_ok(input) || !cp_platform_canonical(path, input)
        || cp_platform_path_kind(path) != CP_FS_FILE) {
        return input_error(r, "missing_board",
                           "The board file does not exist or is not a file.");
    }
    if (allowed_root != NULL && !cp_platform_is_within(allowed_root, path)) {
        return input_error(r, "path_escape",
                           "The board is outside the permitted directory.");
    }
    if (!cp_path_split_parent(side->files.root, side->board, path)
        || !find_stem(side)) {
        return input_error(r, "invalid_board_path",
            "The name of the board does not end with .kicad_pcb, or it is too long.");
    }
    if (is_link(side, input)) {
        return input_error(r, "linked_board",
            "The path is a link to a board, or it has another spelling than the name of the file.");
    }
    return cp_check_temporary(side->files.root, &r->error);
}

/* Make the directories of one side in the private directory. */
static bool make_directories(CpProofRun *r, CpProofSide *side, const char *name)
{
    char base[CP_PATH_CAP];
    if (!cp_path_join(base, r->kicad.path, name)
        || cp_platform_mkdir(base) != CP_DIR_OK
        || !cp_path_join(side->source, base, "source")
        || cp_platform_mkdir(side->source) != CP_DIR_OK) {
        return internal_error(r);
    }
    for (size_t i = 0U; i < (size_t)CP_PROOF_RUNS; ++i) {
        if (!cp_path_join(side->runs[i], base, run_names[i])
            || cp_platform_mkdir(side->runs[i]) != CP_DIR_OK) {
            return internal_error(r);
        }
    }
    return true;
}

/* KiCad takes the name of the schematic from that of the project. */
static bool own_name(const char *path)
{
    char target[CP_PATH_CAP];
    return (bool)(cp_platform_path_kind(path) == CP_FS_NONE
                  || (cp_platform_canonical(target, path)
                      && cp_text_is(target, path)));
}

/* The scan had read the sheet when it found this error: a file that is not permitted,
 * or more sheets, nets or bytes than the limit. */
static bool after_sheet(const CpError *error)
{
    static const char *const parts[] = {
        "is not a relative path", "256 sheet budget", "unique net budget",
        "net name exceeds", "sheet path exceeds", "sheet instance path exceeds"};
    for (size_t i = 0U; i < sizeof parts / sizeof parts[0]; ++i) {
        if (strstr(error->message, parts[i]) != NULL) {
            return true;
        }
    }
    return false;
}

/* Each error of the scan is about one sheet, but the scan does not say which one. It
 * notes the format of each sheet that it read, so this is the first one without a
 * format, or the one before it. The scan notes the format of the root sheet before it
 * reads the rest, so if each sheet has a format, it is the root sheet. */
static void refuse_sheet(CpProofRun *r)
{
    const CpContext *context = &r->context;
    size_t done = 0U;
    while (done < context->sheet_count && done < (size_t)CP_MAX_SHEETS
           && context->sheets[done].format_version != 0U) {
        done++;
    }
    const bool before = (bool)(after_sheet(&r->error) || done == context->sheet_count);
    const size_t sheet = before && done > 0U ? done - 1U : done;
    if (sheet < (size_t)CP_MAX_SHEETS) {
        (void)cp_copy(r->refused, sizeof r->refused, context->sheets[sheet].file);
    }
}

static bool scan_sheets(CpProofRun *r)
{
    if (cp_project_scan_sheets(&r->context, CP_SHEET_FORMATS_UPGRADE, &r->error)) {
        return true;
    }
    refuse_sheet(r);
    return false;
}

/* Select KiCad and find the sheets. A board without a schematic is not an error
 * here: KiCad then does no comparison, and the verdict says so. */
static bool open_project(CpProofRun *r, const CpProofSide *side, bool *schematic)
{
    char name[CP_NAME_CAP];
    char path[CP_PATH_CAP];
    CpContext *context = &r->context;
    if (!type_name(side, ".kicad_sch", name)
        || !cp_path_join(path, side->files.root, name)) {
        return internal_error(r);
    }
    *schematic = (bool)(cp_platform_path_kind(path) != CP_FS_NONE);
    if (!type_name(side, ".kicad_pro", name)
        || !cp_path_join(path, side->files.root, name)) {
        return internal_error(r);
    }
    if (!own_name(path)) {
        return input_error(r, "linked_project",
            "The project file of the board is a link, or its name has another spelling than that of the board.");
    }
    cp_context_init(context);
    return (bool)(cp_project_locate(context, path, &r->error)
                  && cp_project_load_profile(context, &r->error)
                  && cp_toolchain_resolve(&context->toolchain, context->root_dir,
                                          &r->error)
                  && cp_project_load_meta(context, &r->error)
                  && (!*schematic || scan_sheets(r)));
}

/* The private copies must not be in the libraries of an installed KiCad. */
static bool check_libraries(CpProofRun *r)
{
    const CpToolchain *toolchain = &r->context.toolchain;
    if (!cp_toolchain_is_complete(toolchain, &r->error)) {
        return false;
    }
    if (cp_guard_in_libraries(toolchain, r->kicad.path)) {
        cp_error_set(&r->error, CP_STATUS_INPUT, "invalid_input",
            "invalid_destination",
            "The directory for temporary files must be outside the installed KiCad libraries. A library directory that cannot be examined gives the same result.",
            "Set TMPDIR, TMP and TEMP to a directory outside the KiCad libraries.");
        return false;
    }
    return true;
}

/* One sheet file can be the file of more than one sheet. */
static bool copy_sheets(CpProofRun *r, CpProofSide *side)
{
    const CpProofTargets runs = {{side->runs[0], side->runs[1], side->runs[2]},
                                 (size_t)CP_PROOF_RUNS};
    for (size_t i = 0U; i < r->context.sheet_count; ++i) {
        const char *file = r->context.sheets[i].file;
        if (!cp_proof_file_exists(&side->files, file)
            && !cp_proof_file_copy(&side->files, file, false, &runs, &r->error)) {
            return false;
        }
    }
    return true;
}

/* The list of the sheets is from the time before the copy. Read the sheets of the
 * copy again: if one is missing there, the user added it in this time. KiCad gives
 * no message for a missing sheet. */
static bool check_sheets(CpProofRun *r, const CpProofSide *side)
{
    char name[CP_NAME_CAP];
    char path[CP_PATH_CAP];
    if (!type_name(side, ".kicad_sch", name)
        || !cp_path_join(path, side->runs[0], name)) {
        return internal_error(r);
    }
    cp_context_init(&r->context);
    if (!cp_project_locate(&r->context, path, &r->error)
        || !cp_project_load_meta(&r->context, &r->error) || !scan_sheets(r)) {
        cp_error_set(&r->error, CP_STATUS_INPUT, "invalid_input",
            "project_changed",
            "The sheets of the schematic changed during the proof.",
            "Save the project, wait until no program changes it, and run the command again.");
        return false;
    }
    return true;
}

/* KiCad also examines the texts of the drawing sheet. */
static bool copy_drawing_sheet(CpProofRun *r, CpProofSide *side)
{
    const CpProofTargets runs = {{side->runs[0], side->runs[1], side->runs[2]},
                                 (size_t)CP_PROOF_RUNS};
    char name[CP_SHEET_FILE_CAP];
    return (bool)(cp_proof_project_drawing_sheet(r->project_text, r->project_len,
                                                 &r->pull, name, &r->error)
                  && (name[0] == '\0'
                      || cp_proof_file_copy(&side->files, name, false, &runs,
                                            &r->error)));
}

/* Read a private copy of a text file. A missing file has no text. */
static bool read_source(CpProofRun *r, const char *directory, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                        char *text, size_t cap, size_t *len)
{
    char path[CP_PATH_CAP];
    *len = 0U;
    if (!cp_path_join(path, directory, name)) {
        return internal_error(r);
    }
    const CpReadStatus status = cp_project_read_bounded(directory, path, text,
                                                        cap - 1U, len);
    if (status == CP_READ_OK || status == CP_READ_MISSING) {
        return true;
    }
    (void)cp_copy(r->refused, sizeof r->refused, name);
    return input_error(r, "limit_exceeded",
        "The project settings, the custom rules or the library table are larger than the documented limit.");
}

static bool write_table(CpProofRun *r, CpProofSide *side)
{
    static const char name[] = "fp-lib-table";
    const CpProofTargets source = {{side->source}, 1U};
    size_t len = 0U;
    if (!cp_proof_file_copy(&side->files, name, true, &source, &r->error)
        || !read_source(r, side->source, name, r->table_text,
                        sizeof r->table_text, &len)) {
        return false;
    }
    for (size_t i = 0U; i < (size_t)CP_PROOF_RUNS
         && cp_proof_file_exists(&side->files, name); ++i) {
        if (!cp_proof_output_open(&r->output, side->runs[i], name, &r->error)) {
            return false;
        }
        const bool good = cp_proof_table_write(r->table_text, len,
                                               side->files.root, &r->output.sink,
                                               &r->error);
        if (!good) {
            cp_proof_file_refuse(&side->files, name);
        }
        if (!cp_proof_output_close(&r->output, &r->error) || !good) {
            return false;
        }
    }
    return true;
}

static bool copy_project(CpProofRun *r, CpProofSide *side)
{
    char name[CP_NAME_CAP];
    const CpProofTargets source = {{side->source}, 1U};
    const CpProofTargets all = {{side->source, side->runs[0], side->runs[1],
                                 side->runs[2]}, (size_t)CP_PROOF_MAX_COPIES};
    if (!type_name(side, ".kicad_pro", name)) {
        return internal_error(r);
    }
    if (!cp_proof_file_copy(&side->files, name, false, &all, &r->error)) {
        return false;
    }
    if (!type_name(side, ".kicad_dru", name)) {
        return internal_error(r);
    }
    return (bool)(cp_proof_file_copy(&side->files, name, true, &source, &r->error)
                  && write_table(r, side));
}

/* Read the project settings and the rules of the user. */
static bool read_rules(CpProofRun *r, const CpProofSide *side)
{
    static const CpProofProject empty = {0};
    char name[CP_NAME_CAP];
    r->input.project = empty;
    if (!(type_name(side, ".kicad_pro", name)
        && read_source(r, side->source, name, r->project_text,
                       sizeof r->project_text, &r->project_len)
        && cp_proof_project_read(r->project_text, r->project_len, &r->pull,
                                 &r->input.project, &r->error)
        && type_name(side, ".kicad_dru", name)
        && read_source(r, side->source, name, r->rules_text,
                       sizeof r->rules_text, &r->rules_len))) {
        return false;
    }
    if (!cp_rules_read(r->rules_text, r->rules_len, &r->rules, &r->error)) {
        (void)cp_copy(r->refused, sizeof r->refused, name);
        return false;
    }
    return true;
}

static bool check_rule_names(CpProofRun *r, const CpProofSide *side)
{
    if (cp_proof_names_free(r->rules_text, r->rules_len, &r->error)) {
        return true;
    }
    (void)type_name(side, ".kicad_dru", r->refused);
    return false;
}

/* The comparison with the schematic needs all sheets. */
static bool check_top_sheets(CpProofRun *r, const CpProofSide *side)
{
    char name[CP_NAME_CAP];
    return type_name(side, ".kicad_sch", name)
        ? cp_proof_project_root_only(r->project_text, r->project_len, &r->pull,
                                     name, &r->error)
        : internal_error(r);
}

/* The first check */

static bool is_blank(char c)
{
    return (bool)(c == ' ' || c == '\t' || c == '\n' || c == '\r');
}

/* Read the library identifier after the word "footprint". */
static void use_library(CpKicadRun *kicad, const CpBoardWorkspace *board,
                        size_t start)
{
    char id[CP_FOOTPRINT_CAP];
    size_t len = 0U;
    size_t at = start;
    while (at < board->len && (is_blank(board->data[at]) || board->data[at] == '"')) {
        at++;
    }
    while (len + 1U < sizeof id && at < board->len && board->data[at] != '"'
           && board->data[at] != ')') {
        id[len] = board->data[at];
        len++;
        at++;
    }
    id[len] = '\0';
    cp_kicad_use_footprint(kicad, id);
}

/* Note the libraries of the footprints on the board, so that KiCad can compare
 * them. This word can also be in a text. An unnecessary library has no effect. */
static void use_libraries(CpKicadRun *kicad, const CpBoardWorkspace *board)
{
    static const char word[] = "footprint";
    size_t match = 0U;
    for (size_t i = 0U; i < board->len; ++i) {
        if (i % (size_t)LOOK_BYTES == 0U && cp_platform_interrupted()) {
            return;
        }
        if (board->data[i] != word[match]) {
            match = board->data[i] == word[0] ? 1U : 0U;
            continue;
        }
        match++;
        if (match == sizeof word - 1U) {
            use_library(kicad, board, i + 1U);
            match = 0U;
        }
    }
}

static bool write_rules(CpProofRun *r, const CpProofSide *side, CpRulesFile file)
{
    char name[CP_NAME_CAP];
    if (!type_name(side, ".kicad_dru", name)) {
        return internal_error(r);
    }
    if (!cp_proof_output_open(&r->output, side->runs[file], name, &r->error)) {
        return false;
    }
    cp_rules_write(r->rules_text, r->rules_len, &r->rules, file,
                   &r->input.project.classes, &r->rules_work, &r->output.sink);
    return cp_proof_output_close(&r->output, &r->error);
}

/* Write a changed copy of the board. */
static bool write_board(CpProofRun *r, const CpProofSide *side,
                        const CpBoardWorkspace *board, size_t run)
{
    if (!cp_proof_output_open(&r->output, side->runs[run], side->board,
                              &r->error)) {
        return false;
    }
    const bool good = run == (size_t)RUN_SAVED
        ? cp_proof_copy_canary(board->data, board->len, &r->output.sink, &r->error)
        : cp_proof_copy_limits(board->data, board->len, &r->output.sink, &r->error);
    return (bool)(cp_proof_output_close(&r->output, &r->error) && good);
}

/* Read a board and note what a refusal of its format measured. */
static bool scan_board(CpProofRun *r, const CpBoardWorkspace *board)
{
    CpText text;
    if (cp_board_read(board->data, board->len, NULL, &r->info, &r->error)) {
        return true;
    }
    cp_text_init(&text, r->measured, sizeof r->measured);
    if (r->info.unknown.total > 0U) {
        cp_text_uint(&text, r->info.unknown.total);
        cp_text_add(&text, " unknown items");
    } else if (r->info.has_number) {
        cp_text_add(&text, "format ");
        cp_text_uint(&text, r->info.number);
    } else {
        cp_text_add(&text, "no format number");
    }
    return false;
}

/* The report starts with the facts of the board. For an error of the earlier state,
 * it has the place and the items of that one. */
static bool read_board(CpProofRun *r, const CpProofSide *side,
                       const CpBoardWorkspace *board)
{
    CpBoardInfo *info = &r->heading.info;
    const bool good = scan_board(r, board);
    if (side == &r->sides[0]) {
        r->heading.opened = true;
        r->heading.bytes = board->len;
        r->heading.hash = board->hash;
        *info = r->info;
    } else if (!good) {
        info->line = r->info.line;
        info->column = r->info.column;
        info->unknown = r->info.unknown;
        info->skipped = r->info.skipped;
    }
    return good;
}

static bool use_board(CpProofRun *r, CpProofSide *side,
                      const CpBoardWorkspace *board)
{
    if (!cp_proof_file_note(&side->files, side->board, board->data, board->len,
                            &r->error)
        || !read_board(r, side, board)
        || !cp_proof_names_free(board->data, board->len, &r->error)
        || !write_board(r, side, board, (size_t)RUN_SAVED)) {
        return false;
    }
    use_libraries(&r->kicad, board);
    return true;
}

static bool copy_board(CpProofRun *r, CpProofSide *side)
{
    char path[CP_PATH_CAP];
    CpBoardWorkspace board;
    if (!cp_path_join(path, side->files.root, side->board)) {
        return internal_error(r);
    }
    if (!cp_board_workspace_open(&board, path, &r->error)) {
        return false;
    }
    const bool good = use_board(r, side, &board);
    cp_board_workspace_release(&board);
    return good;
}

/* Make all files of the first check. */
static bool prepare(CpProofRun *r, size_t index, const char *name)
{
    CpProofSide *side = &r->sides[index];
    bool schematic = false;
    r->side = index;
    return (bool)(make_directories(r, side, name)
        && open_project(r, side, &schematic)
        && check_libraries(r)
        && cp_kicad_use(&r->kicad, &r->context, &r->error)
        && (!schematic || copy_sheets(r, side))
        && copy_project(r, side)
        && (!schematic || check_sheets(r, side))
        && read_rules(r, side)
        && copy_drawing_sheet(r, side)
        && check_top_sheets(r, side)
        && check_rule_names(r, side)
        && write_rules(r, side, CP_RULES_AS_SAVED)
        && copy_board(r, side));
}

/* The checks */

static bool check(CpProofRun *r, CpProofSide *side, size_t run)
{
    const CpDrcExpected expected = {side->board, r->kicad.tool.version};
    char board[CP_PATH_CAP];
    char name[CP_NAME_CAP];
    size_t len = 0U;
    if (!cp_path_join(board, side->runs[run], side->board)
        || !cp_copy(name, sizeof name, run_names[run])
        || !cp_append(name, sizeof name,
                      side == &r->sides[0] ? "-board.json" : "-earlier.json")) {
        return internal_error(r);
    }
    return (bool)(cp_kicad_board_rules(&r->kicad, board, name,
                      (bool)(run == (size_t)RUN_SAVED), side->texts[run],
                      sizeof side->texts[run], &len, &r->error)
                  && cp_drc_read(side->texts[run], len, &expected,
                                 &side->reports[run], &r->drc, &r->error));
}

/* An error of the board that KiCad saved is not an error of the board of the user.
 * An error of the computer, such as too little memory, stays as it is. */
static bool saved_error(CpProofRun *r)
{
    CpError *error = &r->error;
    char message[CP_ERROR_CAP];
    if (error->status == CP_STATUS_INTERNAL || error->status == CP_STATUS_ENV) {
        return false;
    }
    if (!cp_copy(message, sizeof message, "Copperline cannot use the board that KiCad saved. ")
        || !cp_append(message, sizeof message, error->message)) {
        (void)cp_copy(message, sizeof message,
                      "Copperline cannot use the board that KiCad saved.");
    }
    cp_error_set(error, CP_STATUS_TOOL, "external_tool_failure", "saved_board", message,
        "Open the board in the selected KiCad, fill all zones, save it, and run the command again.");
    return false;
}

/* Read the board that KiCad saved after it filled the zones, and write the
 * boards of the stricter checks. */
static bool read_saved(CpProofRun *r, CpProofSide *side,
                       const CpBoardWorkspace *board)
{
    if (!scan_board(r, board)) {
        return saved_error(r);
    }
    if (!cp_proof_scan(board->data, board->len, &r->copy, &r->error)) {
        return false;
    }
    /* The environment is still that of KiCad. */
    cp_proof_variables_board(&r->variables, board->data, board->len);
    if (!cp_proof_variables_project(&r->variables, r->project_text,
                                    r->project_len, &r->pull, &r->error)) {
        return false;
    }
    cp_rules_facts(&r->rules, &r->facts);
    side->out.needs = cp_proof_needs(&r->rules, &r->facts, &r->copy,
                                     &r->input.project);
    r->input.objects = cp_proof_objects(&r->info, &r->copy);
    /* The canary footprint is in the board that KiCad saved. */
    r->input.objects.footprints -= r->input.objects.footprints > 0U ? 1U : 0U;
    return (bool)((!side->out.needs.limits
                   || write_board(r, side, board, (size_t)RUN_LIMITS))
                  && (!side->out.needs.strictest
                      || write_board(r, side, board, (size_t)RUN_STRICTEST)));
}

static bool open_saved(CpProofRun *r, CpProofSide *side)
{
    char path[CP_PATH_CAP];
    CpBoardWorkspace board;
    if (!cp_path_join(path, side->runs[RUN_SAVED], side->board)) {
        return internal_error(r);
    }
    if (!cp_board_workspace_open(&board, path, &r->error)) {
        return saved_error(r);
    }
    const bool good = read_saved(r, side, &board);
    cp_board_workspace_release(&board);
    return good;
}

static bool check_stricter(CpProofRun *r, CpProofSide *side, size_t run,
                           CpRulesFile file)
{
    return (bool)(write_rules(r, side, file) && check(r, side, run));
}

static bool check_side(CpProofRun *r, size_t index)
{
    CpProofSide *side = &r->sides[index];
    r->side = index;
    if (!read_rules(r, side) || !check(r, side, (size_t)RUN_SAVED)) {
        return false;
    }
    side->out.saved = &side->reports[RUN_SAVED];
    if (!open_saved(r, side)) {
        return false;
    }
    if (side->out.needs.limits) {
        if (!check_stricter(r, side, (size_t)RUN_LIMITS, CP_RULES_BOARD_LIMITS)) {
            return false;
        }
        side->out.limits = &side->reports[RUN_LIMITS];
    }
    if (side->out.needs.strictest) {
        if (!check_stricter(r, side, (size_t)RUN_STRICTEST, CP_RULES_STRICTEST)) {
            return false;
        }
        side->out.strictest = &side->reports[RUN_STRICTEST];
    }
    return cp_proof_files_same(&side->files, &r->error);
}

static bool prove(CpProofRun *r)
{
    const bool earlier = r->side_count > 1U;
    /* The board is last, because the judge needs its rules and its objects. */
    return (bool)(prepare(r, 0U, "board")
                  && (!earlier || prepare(r, 1U, "earlier"))
                  && cp_kicad_configure(&r->kicad, &r->error)
                  && (!earlier || check_side(r, 1U))
                  && check_side(r, 0U));
}

static void judge(CpProofRun *r)
{
    CpProofInput *input = &r->input;
    CpProofSide *side = &r->sides[0];
    /* The stem has room for this type, because the file name of the board has
     * the same length. */
    (void)type_name(side, ".kicad_dru", r->rules_name);
    input->board_name = side->board;
    input->rules_name = cp_proof_file_exists(&side->files, r->rules_name)
        ? r->rules_name : "";
    input->version = r->kicad.tool.version;
    input->reports = side->out;
    input->rules = &r->rules;
    input->facts = &r->facts;
    input->copy = &r->copy;
    input->variables = &r->variables;
    input->files = &side->files;
    if (r->side_count > 1U) {
        input->baseline = r->sides[1].out;
    }
    cp_proof_judge(input, &r->result);
}

static bool run(CpProofRun *r, const CpProofRequest *request)
{
    if (!locate(r, &r->sides[0], request->board, request->allowed_root)) {
        return false;
    }
    if (r->side_count > 1U) {
        r->side = 1U;
        if (!locate(r, &r->sides[1], request->baseline, request->allowed_root)) {
            return false;
        }
        r->side = 0U;
    }
    if (!cp_kicad_open(&r->kicad, &r->error)) {
        return false;
    }
    const bool proved = prove(r);
    /* If the private directory stays, the error names it. */
    const bool closed = cp_kicad_close(&r->kicad, &r->error);
    return (bool)(proved && closed);
}

/* The project file causes these errors. */
static bool about_project(const CpError *error)
{
    static const char *const reasons[] = {
        "missing_project", "linked_project", "invalid_project_path",
        "unreadable_project", "malformed_project", "invalid_project",
        "unsupported_drawing_sheet", "unsupported_top_level_sheet"};
    for (size_t i = 0U; i < sizeof reasons / sizeof reasons[0]; ++i) {
        if (cp_text_is(error->reason, reasons[i])) {
            return true;
        }
    }
    return (bool)(cp_text_is(error->reason, "limit_exceeded")
                  && strstr(error->message, ".kicad_pro") != NULL);
}

/* The file with the recorded KiCad version causes these errors. */
static bool about_toolchain(const CpError *error)
{
    return (bool)(cp_text_is(error->reason, "invalid_profile")
                  || strstr(error->message, "oolchain profile") != NULL
                  || strstr(error->message, "copperline-toolchain.json") != NULL);
}

/* The path of the refused file in the project of its board. Two boards can have a
 * project file with the same name. Without such a file, it is the board. */
static void name_file(CpProofRun *r, const char *board)
{
    const CpProofSide *side = &r->sides[r->side];
    char name[CP_SHEET_FILE_CAP];
    size_t end = 0U;
    const bool known = cp_copy(name, sizeof name,
        r->refused[0] != '\0' ? r->refused : side->files.refused);
    if (known && name[0] == '\0' && about_toolchain(&r->error)) {
        (void)cp_copy(name, sizeof name, "copperline-toolchain.json");
    } else if (!known || (name[0] == '\0' && about_project(&r->error)
                          && !type_name(side, ".kicad_pro", name))) {
        name[0] = '\0';
    }
    if (!cp_copy(r->refused, sizeof r->refused, board) || name[0] == '\0') {
        return;
    }
    for (size_t i = 0U; i < sizeof r->refused && r->refused[i] != '\0'; ++i) {
        end = r->refused[i] == '/' || r->refused[i] == '\\' ? i + 1U : end;
    }
    r->refused[end] = '\0';
    (void)cp_append(r->refused, sizeof r->refused, name);
}

/* The heading has the format of the board, and this error can be about another
 * file. */
static void name_format(CpProofRun *r)
{
    if (cp_text_is(r->error.category, "unsupported_format")) {
        r->heading.refusal.measured = r->measured;
    }
}

/* A stopped step has the error of its file or of KiCad, or none. No file caused
 * the stop, so the error is about the board of the request, without a place. */
static void set_stopped(CpProofRun *r)
{
    CpBoardInfo *info = &r->heading.info;
    cp_error_replace(&r->error, CP_STATUS_TIMEOUT, "timeout", "stopped",
        "The proof was stopped before it was complete.", "Run the command again.");
    r->side = 0U;
    r->refused[0] = '\0';
    r->sides[0].files.refused[0] = '\0';
    info->line = 0U;
    info->column = 0U;
    info->unknown.total = 0U;
    info->skipped.total = 0U;
}

static void name_error(CpProofRun *r, const CpProofRequest *request)
{
    if (cp_platform_interrupted() && r->error.status != CP_STATUS_INTERNAL) {
        set_stopped(r);
    } else if (r->error.status == CP_STATUS_OK) {
        /* A step without an error must not look like a proof. */
        (void)internal_error(r);
    }
    name_file(r, r->side == 0U ? request->board : request->baseline);
    name_format(r);
    r->heading.error = r->error;
    r->heading.refusal.file = r->refused;
}

CpStatus cp_proof_run(const CpProofRequest *request, CpProofRun *r)
{
    static const CpProofInput empty = {0};
    static const CpBoardResult no_heading = {0};
    cp_error_clear(&r->error);
    r->input = empty;
    r->heading = no_heading;
    cp_board_info_init(&r->heading.info);
    r->heading.path = request->board;
    r->refused[0] = '\0';
    (void)cp_copy(r->measured, sizeof r->measured, "another file format");
    r->side = 0U;
    r->side_count = request->baseline == NULL ? 1U : 2U;
    for (size_t i = 0U; i < (size_t)CP_PROOF_SIDES; ++i) {
        r->sides[i].stem[0] = '\0';
        r->sides[i].files.refused[0] = '\0';
    }
    if (!run(r, request) || cp_platform_interrupted()) {
        name_error(r, request);
        return r->error.status;
    }
    judge(r);
    r->heading.rejected = (bool)(r->result.verdict != CP_PROOF_PASS);
    return r->result.verdict == CP_PROOF_PASS ? CP_STATUS_OK : CP_STATUS_GATE;
}
