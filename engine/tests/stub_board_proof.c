/* A program in place of kicad-cli for the command "check board". It answers
 * with a report that KiCad wrote before. The files next to the program select
 * the answer: answers/<report> or answers/report.json, and mode.txt with one of
 * the modes below. args.txt gets the arguments of each check. needed.txt names
 * a file that the private copy must have. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../src/cp_limits.h"
#include "../src/text.h"

typedef struct {
    char text[CP_PATH_CAP];
} Line;

/* Read the first line of a file. A missing file has no text. */
static Line read_line(const char *directory, const char *name)
{
    Line path;
    Line line = {{0}};
    FILE *file = cp_path_join(path.text, directory, name)
        ? fopen(path.text, "rb") : NULL;
    if (file == NULL) {
        return line;
    }
    if (fgets(line.text, (int)sizeof line.text, file) == NULL) {
        line.text[0] = '\0';
    }
    line.text[strcspn(line.text, "\r\n")] = '\0';
    (void)fclose(file);
    return line;
}

static bool copy(FILE *in, FILE *out)
{
    char block[4096];
    size_t got = fread(block, 1U, sizeof block, in);
    while (got > 0U && fwrite(block, 1U, got, out) == got) {
        got = fread(block, 1U, sizeof block, in);
    }
    return ferror(in) == 0 && ferror(out) == 0;
}

static int answer(const char *directory, const char *output) // NOLINT(bugprone-easily-swappable-parameters)
{
    char folder[CP_PATH_CAP];
    char name[CP_NAME_CAP];
    char path[CP_PATH_CAP];
    if (!cp_path_join(folder, directory, "answers")
        || cp_path_basename(name, output) != CP_PATH_NAME_OK
        || !cp_path_join(path, folder, name)) {
        return 2;
    }
    FILE *in = fopen(path, "rb");
    if (in == NULL && cp_path_join(path, folder, "report.json")) {
        in = fopen(path, "rb");
    }
    FILE *out = in == NULL ? NULL : fopen(output, "wb");
    if (out == NULL) {
        return 2;
    }
    const bool good = copy(in, out);
    (void)fclose(in);
    return fclose(out) == 0 && good ? 0 : 2;
}

static int append(const char *path, const char *text) // NOLINT(bugprone-easily-swappable-parameters)
{
    FILE *file = fopen(path, "ab");
    if (file == NULL) {
        return 2;
    }
    const bool good = fputs(text, file) != EOF;
    return fclose(file) == 0 && good ? 0 : 2;
}

static int note_arguments(const char *directory, int argc, char **argv)
{
    char path[CP_PATH_CAP];
    int status = cp_path_join(path, directory, "args.txt") ? 0 : 2;
    for (int i = 1; i < argc && status == 0; ++i) {
        /* In two statements: the operands of "+" have no order. */
        status = append(path, argv[i]);
        status = status != 0 ? status : append(path, i + 1 < argc ? " " : "\n");
    }
    return status;
}

/* Keep the table of the footprint libraries that this check used, and look for a
 * file that the check must have, for example a sheet in a directory. */
static int look(const char *directory, const char *board) // NOLINT(bugprone-easily-swappable-parameters)
{
    char project[CP_PATH_CAP];
    char path[CP_PATH_CAP];
    if (!cp_path_dirname(project, board)) {
        return 2;
    }
    const Line needed = read_line(directory, "needed.txt");
    if (needed.text[0] != '\0') {
        FILE *file = cp_path_join(path, project, needed.text)
            ? fopen(path, "rb") : NULL;
        if (file == NULL || fclose(file) != 0) {
            return 2;
        }
    }
    const Line table = read_line(project, "fp-lib-table");
    return table.text[0] == '\0' ? 0
        : cp_path_join(path, directory, "table.txt")
            ? append(path, table.text) : 2;
}

/* Give the private directory of Copperline another name. The board is in
 * <private>/<state>/<run>. */
static int move_away(const char *board)
{
    char run[CP_PATH_CAP];
    char state[CP_PATH_CAP];
    char stage[CP_PATH_CAP];
    char moved[CP_PATH_CAP];
    return cp_path_dirname(run, board) && cp_path_dirname(state, run)
        && cp_path_dirname(stage, state) && cp_copy(moved, sizeof moved, stage)
        && cp_append(moved, sizeof moved, "-moved") && rename(stage, moved) == 0 ? 4 : 2;
}

/* Run until another program stops this one, or for 60 seconds. */
static int wait_long(void)
{
    const time_t start = time(NULL);
    while (difftime(time(NULL), start) < 60.0) {
    }
    return 4;
}

static int check(const char *directory, int argc, char **argv)
{
    const char *output = NULL;
    const char *board = NULL;
    for (int i = 3; i < argc; ++i) {
        if (cp_text_is(argv[i], "-o") && i + 2 < argc) {
            output = argv[i + 1];
            board = argv[i + 2];
        }
    }
    const Line mode = read_line(directory, "mode.txt");
    if (output == NULL || note_arguments(directory, argc, argv) != 0
        || look(directory, board) != 0) {
        return 2;
    }
    if (cp_text_is(mode.text, "fail")) {
        return 4;
    }
    if (cp_text_is(mode.text, "move")) {
        return move_away(board);
    }
    if (cp_text_is(mode.text, "wait")) {
        return wait_long();
    }
    if (cp_text_is(mode.text, "silent")) {
        return 0;
    }
    /* Damage the board that KiCad would save. */
    if (cp_text_is(mode.text, "damage") && append(board, ")") != 0) {
        return 2;
    }
    /* Another program changes the project while KiCad runs. */
    if (cp_text_is(mode.text, "change")) {
        const Line file = read_line(directory, "change.txt");
        if (append(file.text, "\n") != 0) {
            return 2;
        }
    }
    return answer(directory, output);
}

int main(int argc, char **argv)
{
    char directory[CP_PATH_CAP];
    if (argc < 3 || !cp_path_dirname(directory, argv[0])) {
        return 2;
    }
    if (cp_text_is(argv[1], "pcb") && cp_text_is(argv[2], "drc")) {
        return check(directory, argc, argv);
    }
    if (!cp_text_is(argv[1], "version")) {
        return 2;
    }
    /* KiCad that starts too slowly. */
    if (cp_text_is(read_line(directory, "mode.txt").text, "slow-start")) {
        return wait_long();
    }
    const Line text = read_line(directory,
        cp_text_is(argv[argc - 1], "commit") ? "stub-commit.txt"
                                             : "stub-version.txt");
    return puts(text.text) == EOF ? 1 : 0;
}
