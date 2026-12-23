#include "board_args.h"
#include "text.h"

static const char extension[] = ".kicad_pcb";

static size_t text_length(const char *text, size_t cap)
{
    size_t len = 0U;
    while (len < cap && text[len] != '\0') {
        len++;
    }
    return len;
}

static bool fail(CpError *error, const char *message, const char *usage) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "usage", message, usage);
    return false;
}

static bool value_valid(const char *value)
{
    size_t len = text_length(value, (size_t)CP_PATH_CAP);
    return (bool)(len > 0U && len < (size_t)CP_PATH_CAP && cp_utf8_valid(value, len));
}

static const char **find_slot(const CpBoardOptions *options, const char *arg)
{
    if (arg[0] != '-') {
        return options->board;
    }
    for (size_t i = 0U; i < options->count; ++i) {
        if (cp_text_is(arg, options->options[i].name)) {
            return options->options[i].value;
        }
    }
    return NULL;
}

bool cp_board_args_read(int argc, char **argv, int first, const CpBoardOptions *options,
                        const char *usage, CpRefusalFacts *facts, CpError *error)
{
    for (int i = first; i < argc; ++i) {
        const char **slot = find_slot(options, argv[i]);
        facts->argument = argv[i][0] == '-' ? argv[i] : "<board.kicad_pcb>";
        if (slot == NULL) {
            facts->measured = "an option that this command does not have";
            return fail(error, "The command does not have this option.", usage);
        }
        if (argv[i][0] == '-') {
            i++;
        }
        facts->measured = i < argc ? argv[i] : "no value";
        if (i >= argc || *slot != NULL || !value_valid(argv[i])) {
            return fail(error, "A path or an option value is missing, repeated or not valid.",
                        usage);
        }
        *slot = argv[i];
    }
    facts->argument = "<board.kicad_pcb>";
    if (*options->board == NULL || !cp_board_args_is_board(*options->board)) {
        facts->measured = *options->board == NULL ? "no value" : *options->board;
        return fail(error, "The command needs the path of a .kicad_pcb file.", usage);
    }
    facts->argument = NULL;
    facts->measured = NULL;
    return true;
}

bool cp_board_args_number(const char *text, uint32_t low, uint32_t *value)
{
    uint32_t number = 0U;
    size_t len = text == NULL ? 0U : text_length(text, 10U);
    for (size_t i = 0U; i < len; ++i) {
        if (text[i] < '0' || text[i] > '9') {
            return false;
        }
        number = (number * 10U) + (uint32_t)(unsigned char)(text[i] - '0');
        if (i >= 9U) {
            return false;
        }
    }
    *value = number;
    return (bool)(text == NULL || (len > 0U && number >= low));
}

bool cp_board_args_is_board(const char *path)
{
    size_t len = text_length(path, (size_t)CP_PATH_CAP);
    size_t end = sizeof extension - 1U;
    if (len <= end || len >= (size_t)CP_PATH_CAP) {
        return false;
    }
    for (size_t i = 0U; i < end; ++i) {
        char c = path[len - end + i];
        if ((c >= 'A' && c <= 'Z' ? (char)(c + ('a' - 'A')) : c) != extension[i]) {
            return false;
        }
    }
    return true;
}

bool cp_board_args_beside(const char *board, const char *suffix, // NOLINT(bugprone-easily-swappable-parameters)
                          char out[CP_PATH_CAP])
{
    CpText text;
    size_t len = text_length(board, (size_t)CP_PATH_CAP);
    cp_text_init(&text, out, CP_PATH_CAP);
    if (!cp_board_args_is_board(board)) {
        return false;
    }
    for (size_t i = 0U; i + (sizeof extension - 1U) < len; ++i) {
        cp_text_char(&text, board[i]);
    }
    cp_text_add(&text, suffix);
    return (bool)!text.failed;
}
