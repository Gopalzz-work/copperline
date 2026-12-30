#include "router_trial_kicad.h"
#include <stdio.h>
#include <string.h>
#include "../src/board.h"
#include "../src/board_workspace.h"
#include "../src/platform/platform.h"
#include "../src/text.h"

enum {
    MAX_NETS = 20000,
    PROJECT_CAP = 4 * 1024 * 1024,
    MEMORY_CAP = 64 * 1024 * 1024
};

static CpBoardWorkspace workspace;
static CpBoardIndex board_index;
static CpDsnRules rules;
static bool reserved[MAX_NETS];
static char project[PROJECT_CAP];
static char names[PROJECT_CAP];
static union {
    void *align;
    unsigned char bytes[MEMORY_CAP];
} memory;

static bool fail(CpError *error, const char *message)
{
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "invalid_trial_board", message,
                 "Prepare the board with adapters/router-trial.");
    return false;
}

/* A missing file has the length 0. */
static bool load(const char *path, char *out, size_t cap, size_t *len)
{
    FILE *file = fopen(path, "rb");
    *len = 0U;
    if (file == NULL) {
        return true;
    }
    *len = fread(out, 1U, cap, file);
    bool good = ferror(file) == 0;
    return (bool)(fclose(file) == 0 && good && *len < cap);
}

static bool same(CpBoardText name, const char *value, size_t len)
{
    return (bool)(name.len == len && memcmp(workspace.data + name.start, value, len) == 0);
}

static bool read_reserved(const char *path, CpError *error)
{
    char file[CP_PATH_CAP];
    size_t len = 0U;
    if (!cp_copy(file, sizeof file, path) || !cp_append(file, sizeof file, ".reserved")
        || !load(file, names, sizeof names, &len)
        || board_index.net_count > (uint32_t)MAX_NETS) {
        return fail(error, "The list of the reserved nets cannot be read.");
    }
    for (size_t at = 0U; at < len;) {
        const char *end = memchr(names + at, '\n', len - at);
        size_t size = end == NULL ? len - at : (size_t)(end - (names + at));
        bool found = false;
        for (uint32_t net = 0U; net < board_index.net_count; ++net) {
            if (same(board_index.nets[net].name, names + at, size)) {
                reserved[net] = true;
                found = true;
            }
        }
        if (!found) {
            return fail(error, "A reserved net is not on the board.");
        }
        at += size + 1U;
    }
    return true;
}

/* Say if the project has custom rules. Only a file that does not exist means "none". file is
 * the path of the project. */
static bool read_custom(char *file, size_t path_len, CpError *error)
{
    size_t len = 0U;
    (void)memcpy(file + path_len - 3U, "dru", 3U);
    const CpFileKind kind = cp_platform_path_kind(file);
    if (kind != CP_FS_NONE && (kind != CP_FS_FILE || !load(file, names, sizeof names, &len))) {
        return fail(error, "The custom rules cannot be read.");
    }
    cp_dsn_rules_custom(&rules, kind == CP_FS_NONE ? NULL : names, len);
    return true;
}

bool trial_kicad_open(const char *path, CpDsnBoard *board, CpError *error)
{
    char file[CP_PATH_CAP];
    CpBoardInfo info;
    size_t len = strlen(path);
    size_t size = 0U;
    static const char ending[] = ".kicad_pcb";
    if (len < sizeof ending || strcmp(path + len - (sizeof ending - 1U), ending) != 0
        || !cp_copy(file, sizeof file, path)) {
        return fail(error, "The board has a wrong name.");
    }
    (void)memcpy(file + len - 3U, "pro", 3U);
    cp_board_info_init(&info);
    if (!load(file, project, sizeof project, &size)
        || !cp_board_workspace_open_indexed(&workspace, path, 0U, error)
        || !cp_board_read(workspace.data, workspace.len, NULL, &info, error)
        || !cp_board_index_build(&board_index, &workspace, error)
        || !cp_dsn_rules_read(&rules, project, size, error)
        || !read_custom(file, len, error) || !read_reserved(path, error)) {
        return false;
    }
    const CpDsnBoardRequest request = {reserved, {{0U, 0U}}, false};
    const CpDsnMemory space = {memory.bytes, sizeof memory.bytes};
    return cp_dsn_board_job(&board_index, &rules, &request, &space, board, error);
}

/* The text is in the board file with the escapes of KiCad. For the characters of
 * a net or layer name they are the escapes of JSON too. */
static void put_name(FILE *file, CpBoardText name)
{
    (void)fputc('"', file);
    (void)fwrite(workspace.data + name.start, 1U, name.len, file);
    (void)fputc('"', file);
}

bool trial_kicad_names(const char *directory, const CpDsnBoard *board)
{
    char path[CP_PATH_CAP];
    FILE *file = cp_path_join(path, directory, "names.json") ? fopen(path, "wb") : NULL;
    if (file == NULL) {
        return false;
    }
    const CpDsnJob *job = &board->job;
    (void)fprintf(file, "{\"origin\":[%d,%d],\"left_out_zones\":%u,\n\"layers\":[",
                  (int)job->origin.x, (int)job->origin.y, (unsigned)board->left_out_zones);
    for (uint32_t i = 0U; i < job->layer_count; ++i) {
        (void)fputs(i == 0U ? "" : ",", file);
        put_name(file, board_index.layers[i].name);
    }
    (void)fputs("],\n\"vias\":[", file);
    for (uint32_t i = 0U; i < job->via_type_count; ++i) {
        (void)fprintf(file, "%s{\"size\":%d,\"drill\":%d}", i == 0U ? "" : ",",
                      (int)job->via_types[i].size, (int)board->drills[i]);
    }
    (void)fputs("],\n\"uses\":[", file);
    for (uint32_t i = 0U; i < job->net_count; ++i) {
        (void)fprintf(file, "%s%d", i == 0U ? "" : ",", (int)board->uses[i]);
    }
    (void)fputs("],\n\"nets\":[", file);
    for (uint32_t i = 0U; i < job->net_count; ++i) {
        (void)fputs(i == 0U ? "" : ",\n", file);
        if (i < board_index.net_count) {
            put_name(file, board_index.nets[i].name);
        } else {
            (void)fputs("\"\"", file);
        }
    }
    bool wrote = (bool)(fputs("]}\n", file) >= 0 && ferror(file) == 0);
    return (bool)(fclose(file) == 0 && wrote);
}
