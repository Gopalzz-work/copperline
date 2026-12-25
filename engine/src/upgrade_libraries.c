#include "upgrade_libraries.h"
#include "board_workspace.h"
#include "platform/platform.h"
#include "sexpr_walk.h"
#include "text.h"

/* Which footprints of a board one KiCad build has. The row of the project is
 * before that of the installed table, as in KiCad. */

typedef struct {
    char name[CP_NAME_CAP];
    char uri[CP_PATH_CAP];
    bool disabled;
} Row;

/* Too large for the stack. The engine has one thread. */
typedef struct {
    Row rows[CP_KLIB_MAX_ROWS];
    size_t count;
    /* The same table with the rows for the installed libraries. */
    CpKlibTable installed;
} ProjectTable;

static ProjectTable project_table; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

/* The table of the project */

static CpKlibStatus read_field(CpSexprReader *r, const char *keyword, Row *row)
{
    if (cp_text_is(keyword, "name")) {
        return cp_walk_text(r, row->name, sizeof row->name);
    }
    if (cp_text_is(keyword, "uri")) {
        return cp_walk_text(r, row->uri, sizeof row->uri);
    }
    row->disabled = (bool)(row->disabled || cp_text_is(keyword, "disabled"));
    return CP_KLIB_OK;
}

static CpKlibStatus read_row(CpSexprReader *r, ProjectTable *table)
{
    enum { FIELDS = 32 };
    char keyword[CP_WALK_WORD_CAP];
    const unsigned depth = r->depth + 1U;
    if (table->count == (size_t)CP_KLIB_MAX_ROWS) {
        return CP_KLIB_LIMIT;
    }
    Row *row = &table->rows[table->count];
    cp_zero_bytes(row, sizeof *row);
    CpKlibStatus status = CP_KLIB_OK;
    for (int i = 0; i < (int)FIELDS && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(r, keyword);
        status = status == CP_KLIB_OK ? read_field(r, keyword, row) : status;
        status = status == CP_KLIB_OK ? cp_walk_skip(r, depth) : status;
    }
    table->count++;
    return status == CP_KLIB_OK ? CP_KLIB_LIMIT : status;
}

/* A project without a table uses only the installed libraries. */
static bool read_table(CpProofRun *run, ProjectTable *table)
{
    char path[CP_PATH_CAP];
    char keyword[CP_WALK_WORD_CAP];
    const char *root = run->sides[0].files.root;
    size_t len = 0U;
    CpSexprReader r;
    table->count = 0U;
    table->installed.count = 0U;
    if (!cp_path_join(path, root, "fp-lib-table")) {
        return false;
    }
    const CpReadStatus read = cp_project_read_bounded(root, path, run->table_text,
        sizeof run->table_text - 1U, &len);
    if (read != CP_READ_OK) {
        return (bool)(read == CP_READ_MISSING);
    }
    if (cp_klib_table_parse(run->table_text, len, false, &table->installed)
            != CP_KLIB_OK
        || cp_walk_open(&r, run->table_text, len, "fp_lib_table") != CP_KLIB_OK) {
        return false;
    }
    CpKlibStatus status = CP_KLIB_OK;
    while (status == CP_KLIB_OK) {
        status = cp_walk_child(&r, keyword);
        if (status != CP_KLIB_OK) {
            break;
        }
        if (cp_text_is(keyword, "lib")) {
            status = read_row(&r, table);
            status = status == CP_KLIB_END ? CP_KLIB_OK : status;
        } else {
            status = cp_walk_skip(&r, 2U);
        }
    }
    return (bool)(status == CP_KLIB_END);
}

/* The directory of a library */

static bool installed_path(const CpProofRun *run, const CpKlibTable *table,
                           const char *name, char out[CP_PATH_CAP])
{
    char base[CP_PATH_CAP];
    const size_t row = cp_klib_table_find(table, name);
    return (bool)(row < table->count && table->rows[row].supported
                  && cp_path_join(base, run->kicad.tool.library_root, "footprints")
                  && cp_path_join(out, base, table->rows[row].file));
}

/* A row with another variable has the same meaning for both builds, so it is
 * missing in both. */
static bool row_path(const CpProofRun *run, const Row *row, char out[CP_PATH_CAP])
{
    static const char *const forms[] = {"${KIPRJMOD}", "$(KIPRJMOD)"};
    if (row->disabled) {
        return false;
    }
    for (size_t i = 0U; i < sizeof forms / sizeof forms[0]; ++i) {
        size_t at = 0U;
        while (forms[i][at] != '\0' && row->uri[at] == forms[i][at]) {
            at++;
        }
        if (forms[i][at] == '\0') {
            return (bool)(cp_copy(out, CP_PATH_CAP, run->sides[0].files.root)
                          && cp_append(out, CP_PATH_CAP, &row->uri[at]));
        }
    }
    return (bool)(cp_platform_is_absolute(row->uri)
                  && cp_copy(out, CP_PATH_CAP, row->uri));
}

static bool library_path(const CpProofRun *run, const ProjectTable *table,
                         const char *name, char out[CP_PATH_CAP])
{
    size_t i = 0U;
    while (i < table->count && !cp_text_is(table->rows[i].name, name)) {
        i++;
    }
    if (i == table->count) {
        return installed_path(run, &run->kicad.footprints.table, name, out);
    }
    return (bool)(row_path(run, &table->rows[i], out)
                  || (!table->rows[i].disabled
                      && installed_path(run, &table->installed, name, out)));
}

/* The library is there, and the file of the footprint can be read. */
static bool has_footprint(const CpProofRun *run, const ProjectTable *table,
                          const char *footprint)
{
    char name[CP_FOOTPRINT_CAP];
    char library[CP_PATH_CAP];
    char path[CP_PATH_CAP];
    CpPlatformFile file = {-1, NULL, false, {0}};
    size_t at = 0U;
    while (footprint[at] != '\0' && footprint[at] != ':') {
        name[at] = footprint[at];
        at++;
    }
    name[at] = '\0';
    if (footprint[at] != ':' || !library_path(run, table, name, library)
        || !cp_copy(name, sizeof name, &footprint[at + 1U])
        || !cp_path_join(path, library, name)
        || !cp_append(path, sizeof path, ".kicad_mod")
        || cp_platform_file_open(&file, NULL, path) != CP_FILE_OK) {
        return false;
    }
    return cp_platform_file_close(&file);
}

/* The footprints of the board */

bool cp_upgrade_libraries_miss(const CpUpgradeLibraries *libraries,
                               const char *footprint)
{
    bool found = false;
    for (size_t i = 0U; !found && i < libraries->count; ++i) {
        found = cp_text_is(libraries->missing[i], footprint);
    }
    return found;
}

typedef enum {
    /* Another list, or a quoted text that has the word of a footprint. */
    NAME_NONE = 0,
    NAME_READ = 1,
    /* Too long, with an escaped character or without quotes. A part of a name
     * would look like the same missing footprint in both builds. */
    NAME_REFUSED = 2
} NameStatus;

/* Copy the first text of a list. */
static NameStatus read_name(const CpBoardWorkspace *board, size_t start,
                            char out[CP_FOOTPRINT_CAP])
{
    size_t at = start;
    size_t len = 0U;
    while (at < board->len && (board->data[at] == ' ' || board->data[at] == '\t'
                               || board->data[at] == '\r' || board->data[at] == '\n')) {
        at++;
    }
    if (at == start || at == board->len || board->data[at] == '\\') {
        return NAME_NONE;
    }
    if (board->data[at] != '"') {
        return NAME_REFUSED;
    }
    at++;
    while (at < board->len && board->data[at] != '"' && board->data[at] != '\\'
           && len + 1U < (size_t)CP_FOOTPRINT_CAP) {
        out[len] = board->data[at];
        len++;
        at++;
    }
    out[len] = '\0';
    return at < board->len && board->data[at] == '"' ? NAME_READ : NAME_REFUSED;
}

static void note_footprint(const CpProofRun *run, const char *footprint,
                           CpUpgradeLibraries *out)
{
    if (has_footprint(run, &project_table, footprint)
        || cp_upgrade_libraries_miss(out, footprint)) {
        return;
    }
    if (out->count == (size_t)CP_UPGRADE_LIBRARIES_SHOWN) {
        out->known = false;
        return;
    }
    out->known = (bool)(cp_copy(out->missing[out->count], CP_FOOTPRINT_CAP,
                                footprint) && out->known);
    out->count++;
}

static void scan_board(const CpProofRun *run, const CpBoardWorkspace *board,
                       CpUpgradeLibraries *out)
{
    static const char word[] = "(footprint";
    char last[CP_FOOTPRINT_CAP] = "";
    char name[CP_FOOTPRINT_CAP];
    size_t match = 0U;
    for (size_t i = 0U; i < board->len; ++i) {
        if (board->data[i] != word[match]) {
            match = board->data[i] == word[0] ? 1U : 0U;
            continue;
        }
        match++;
        if (match < sizeof word - 1U) {
            continue;
        }
        match = 0U;
        /* Many boards have the same part several times in sequence. */
        const NameStatus status = read_name(board, i + 1U, name);
        out->known = (bool)(out->known && status != NAME_REFUSED);
        if (status == NAME_READ && !cp_text_is(name, last)) {
            note_footprint(run, name, out);
            (void)cp_copy(last, sizeof last, name);
        }
    }
}

void cp_upgrade_libraries_read(const char *board, CpProofRun *run,
                               CpUpgradeLibraries *out)
{
    /* A failure gives only an unknown result. */
    static CpError ignored; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    CpBoardWorkspace workspace;
    cp_error_clear(&ignored);
    cp_zero_bytes(out, sizeof *out);
    if (!read_table(run, &project_table)
        || !cp_board_workspace_open(&workspace, board, &ignored)) {
        return;
    }
    out->known = true;
    scan_board(run, &workspace, out);
    cp_board_workspace_release(&workspace);
}
