#include "board_cli.h"
#include "board_copy.h"
#include "board_report.h"
#include "platform/platform.h"
#include "text.h"

typedef struct {
    const char *path;
    const char *copy;
    const char *track;
    const char *width;
    const char *problem;
    bool roundtrip;
} BoardArgs;

static size_t text_length(const char *text, size_t cap)
{
    size_t len = 0U;
    while (len < cap && text[len] != '\0') {
        len++;
    }
    return len;
}

/* Compare the end of the path with the board extension. A new file must have
 * the exact lowercase extension that KiCad writes. */
static bool board_name(const char *path, bool exact)
{
    static const char suffix[] = ".kicad_pcb";
    size_t len = text_length(path, (size_t)CP_PATH_CAP);
    size_t suffix_len = sizeof suffix - 1U;
    if (len <= suffix_len || len >= (size_t)CP_PATH_CAP) {
        return false;
    }
    for (size_t i = 0U; i < suffix_len; ++i) {
        char c = path[len - suffix_len + i];
        bool upper = (bool)(!exact && c >= 'A' && c <= 'Z');
        if ((upper ? (char)(c + ('a' - 'A')) : c) != suffix[i]) {
            return false;
        }
    }
    return true;
}

static bool takes_value(const char *arg)
{
    static const char *const names[] = {
        "--copy", "--edit-track", "--edit-width", "--part", "--net",
        "--edit-sheet", "--edit-ref", "--edit-value"
    };
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        if (cp_text_is(arg, names[i])) {
            return true;
        }
    }
    return false;
}

bool cp_board_cli_accepts(int argc, char **argv)
{
    if (argc < 3 || (!cp_text_is(argv[1], "inspect")
                     && !cp_text_is(argv[1], "roundtrip"))) {
        return false;
    }
    for (int i = 2; i < argc; ++i) {
        if (takes_value(argv[i])) {
            i++;
        } else if (argv[i][0] != '-') {
            return (bool)(board_name(argv[i], false)
                          && cp_platform_path_kind(argv[i]) != CP_FS_DIR);
        }
    }
    return false;
}

static bool value_valid(const char *value)
{
    return (bool)(value[0] != '-' && cp_printable(value)
                  && text_length(value, (size_t)CP_PATH_CAP) < (size_t)CP_PATH_CAP);
}

static const char **option_slot(BoardArgs *args, const char *arg)
{
    if (args->roundtrip && cp_text_is(arg, "--copy")) {
        return &args->copy;
    }
    if (args->roundtrip && cp_text_is(arg, "--edit-track")) {
        return &args->track;
    }
    if (args->roundtrip && cp_text_is(arg, "--edit-width")) {
        return &args->width;
    }
    return arg[0] == '-' ? NULL : &args->path;
}

static void parse_args(int argc, char **argv, BoardArgs *args)
{
    args->roundtrip = cp_text_is(argv[1], "roundtrip");
    for (int i = 2; i < argc && args->problem == NULL; ++i) {
        const char **slot = option_slot(args, argv[i]);
        if (slot == NULL) {
            args->problem = "This option does not apply to a board file.";
            return;
        }
        if (argv[i][0] == '-') {
            i++;
        }
        if (i >= argc || *slot != NULL || !value_valid(argv[i])) {
            args->problem = "A path or option value is missing, repeated or not valid.";
            return;
        }
        *slot = argv[i];
    }
    if (args->roundtrip && args->problem == NULL && args->copy == NULL) {
        args->problem = "A --copy file is required.";
    }
    if ((args->track == NULL) != (args->width == NULL)) {
        args->problem = "Provide --edit-track and --edit-width together.";
    }
}

static int finish(const BoardArgs *args, const CpBoardResult *result, FILE *out)
{
    bool written = args->roundtrip ? cp_board_copy_report(result, out)
        : cp_board_inspect_report(result, out);
    return written ? (int)result->error.status : (int)CP_STATUS_INTERNAL;
}

static int usage_error(const BoardArgs *args, CpBoardResult *result, FILE *out)
{
    cp_error_set(&result->error, CP_STATUS_INPUT, "invalid_input", "usage",
        args->problem, args->roundtrip
        ? "Usage: copperline roundtrip <board.kicad_pcb> --copy <new.kicad_pcb> [--edit-track UUID --edit-width MM]"
        : "Usage: copperline inspect <board.kicad_pcb>");
    return finish(args, result, out);
}

/* Change the width of the track that the first read found. */
static bool edit_track(const BoardArgs *args, CpBoardWorkspace *board,
                       CpBoardResult *result, CpBoardChange *change)
{
    CpBoardInfo before = result->info;
    CpBoardQuery query = {args->track, NULL, 0U};
    int32_t width = 0;
    if (before.read_only) {
        bool no_writer = (bool)(before.format->writer_count == 0U);
        cp_error_set(&result->error, CP_STATUS_SCOPE, "unsupported_scope", "read_only_board",
            no_writer ? "Copperline can only read this board format. It does not edit a board of this KiCad version."
                : "Copperline does not edit this board, because its generator and version are not in the board format profile.",
            no_writer ? "Inspect it or copy it without an edit. Use KiCad to edit it."
                : "Inspect it or copy it without an edit. To edit it, save a copy with a supported KiCad version first.");
        return false;
    }
    if (!cp_board_width_parse(args->width, &width, &result->error)
        || !cp_board_track_read(board->data, &before, &result->before, &result->error)) {
        return false;
    }
    CpBoardEdit edit = {result->before.width_start, result->before.width_end, args->width};
#ifdef COPPERLINE_TEST_FAULTS
    char fault[CP_NAME_CAP];
    if (cp_platform_env_get("COPPERLINE_TEST_BOARD_EDIT_TEXT", fault, sizeof fault)
        == CP_ENV_OK) {
        edit.text = fault;
    }
#endif
    if (!cp_board_edit_apply(board, &edit, &query, &before, &result->info, &result->error)
        || !cp_board_track_read(board->data, &result->info, &result->after, &result->error)) {
        return false;
    }
    change->start = result->before.width_start;
    change->old_len = result->before.width_end - result->before.width_start;
    change->new_len = result->after.width_end - result->after.width_start;
    if (result->after.width != width) {
        cp_error_set(&result->error, CP_STATUS_INTERNAL, "internal_error", "edit_mismatch",
            "The edited track does not have the requested width.", "Report this problem.");
        return false;
    }
    result->edited = true;
    return true;
}

static void run_board(const BoardArgs *args, CpBoardWorkspace *board,
                      CpBoardResult *result)
{
    CpBoardQuery query = {args->track, NULL, 0U};
    result->opened = true;
    result->bytes = board->len;
    result->hash = board->hash;
    if (!cp_board_read(board->data, board->len, &query, &result->info, &result->error)
        || !args->roundtrip) {
        return;
    }
    CpBoardCopyRequest request = {args->path, args->copy, board, board->hash,
                                  {0U, 0U, 0U}};
    if (args->track != NULL && !edit_track(args, board, result, &request.change)) {
        return;
    }
    if (cp_board_copy_write(&request, result->copy_path, &result->error)) {
        result->copied = true;
        result->copy_bytes = board->len;
        result->copy_hash = cp_board_hash_start();
        cp_hash_fnv1a_update(&result->copy_hash, (const unsigned char *)board->data,
                             board->len);
    }
}

int cp_board_cli_run(int argc, char **argv, FILE *out)
{
    static const CpBoardResult empty = {0};
    BoardArgs args = {NULL, NULL, NULL, NULL, NULL, false};
    CpBoardResult result = empty;
    CpBoardWorkspace board;
    cp_board_info_init(&result.info);
    parse_args(argc, argv, &args);
    if (args.problem != NULL) {
        return usage_error(&args, &result, out);
    }
    result.path = args.path;
    result.uuid = args.track;
    if (args.copy != NULL && !board_name(args.copy, true)) {
        cp_error_set(&result.error, CP_STATUS_INPUT, "invalid_input", "invalid_destination",
            "The name of the copy does not end with .kicad_pcb.",
            "Name a new .kicad_pcb file in an existing directory.");
    } else if (cp_board_workspace_open(&board, args.path, &result.error)) {
        run_board(&args, &board, &result);
        cp_board_workspace_release(&board);
    }
    return finish(&args, &result, out);
}
