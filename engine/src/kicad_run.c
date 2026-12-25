#include "kicad_run.h"
#include <string.h>
#include "text.h"

enum { STAGE_TRIES = 32 };

static bool set_error(CpError *error, CpStatus status, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *message, const char *recovery)
{
    const char *category = status == CP_STATUS_TIMEOUT ? "timeout"
        : "external_tool_failure";
    if (error->status == CP_STATUS_OK) {
        cp_error_set(error, status, status == CP_STATUS_INTERNAL ? "internal"
                                                                 : category,
                     reason, message, recovery);
    }
    return false;
}

static bool io_error(CpError *error, const char *message)
{
    return set_error(error, CP_STATUS_INTERNAL, "write_failed", message,
        "Check the space and the permissions of the directory for temporary files, and run the command again.");
}

static bool tool_error(CpError *error, CpStatus status, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *message)
{
    return set_error(error, status, reason, message,
        "Open the project in the selected KiCad and check that it has no error. For a large project, set COPPERLINE_KICAD_TIMEOUT_MS to a larger value.");
}

/* Directory */

static bool stage_name(CpKicadRun *run, unsigned number)
{
    uint64_t now = 0U;
    CpText text;
    cp_text_init(&text, run->name, sizeof run->name);
    cp_text_add(&text, "copperline-check-");
    if (cp_platform_clock_ms(&now)) {
        cp_text_uint(&text, (unsigned long long)now);
    }
    cp_text_char(&text, '-');
    cp_text_uint(&text, number);
    return (bool)(!text.failed
                  && cp_path_join(run->path, run->base, run->name));
}

/* The name is not secret. Only this process can use the directory, because the
 * system creates it for the owner only and refuses an existing one. */
static bool make_stage(CpKicadRun *run)
{
    for (unsigned i = 0U; i < (unsigned)STAGE_TRIES; ++i) {
        if (!stage_name(run, i)) {
            return false;
        }
        const CpDirResult made = cp_platform_stage_create(&run->parent,
            run->name, run->path, &run->root, &run->owned);
        if (made != CP_DIR_EXISTS) {
            return (bool)(made == CP_DIR_OK);
        }
    }
    return false;
}

/* The first CP_KICAD_TEMP_COUNT names have the directory for temporary files. */
static const char *const variables[CP_KICAD_ENV_COUNT] = {
    "TMPDIR", "TMP", "TEMP", "LC_ALL", "LANGUAGE", "KICAD_CONFIG_HOME",
    "KICAD10_SYMBOL_DIR", "KICAD10_FOOTPRINT_DIR", "KICAD10_TEMPLATE_DIR"
};

/* Set the next variables of the list, and note their old values. */
static bool set_variables(CpKicadRun *run, const char *const *values,
                          size_t count)
{
    const size_t first = run->saved_count;
    for (size_t i = 0U; i < count; ++i) {
        CpKicadSaved *saved = &run->saved[first + i];
        const CpEnvResult old = cp_platform_env_get(variables[first + i],
            saved->value, sizeof saved->value);
        if (old == CP_ENV_OVER_LIMIT) {
            return false;
        }
        saved->present = (bool)(old == CP_ENV_OK);
        run->saved_count++;
        if (!cp_platform_env_set(variables[first + i], values[i])) {
            return false;
        }
    }
    return true;
}

static bool restore_environment(CpKicadRun *run)
{
    bool good = true;
    for (size_t i = 0U; i < run->saved_count; ++i) {
        good = (bool)(cp_platform_env_set(variables[i],
                          run->saved[i].present ? run->saved[i].value : NULL)
                      && good);
    }
    run->saved_count = 0U;
    return good;
}

static bool use_temporary(CpKicadRun *run)
{
    char path[CP_PATH_CAP];
    const char *const values[CP_KICAD_TEMP_COUNT] = {path, path, path};
    return (bool)(cp_path_join(path, run->path, "temporary")
        && cp_platform_dir_make_at(&run->root, "temporary") == CP_DIR_OK
        && set_variables(run, values, (size_t)CP_KICAD_TEMP_COUNT));
}

/* The process ends after this, so an error has no reader. */
static void close_at_end(void *context)
{
    CpError error;
    cp_error_clear(&error);
    (void)cp_kicad_close((CpKicadRun *)context, &error);
}

bool cp_kicad_open(CpKicadRun *run, CpError *error)
{
    if (run == NULL || error == NULL) {
        return false;
    }
    run->open = false;
    run->saved_count = 0U;
    run->tool.path[0] = '\0';
    run->symbols.loaded = false;
    run->footprints.loaded = false;
    run->symbols.table.count = 0U;
    run->footprints.table.count = 0U;
    cp_platform_dir_init(&run->parent);
    cp_platform_dir_init(&run->root);
    if (!cp_platform_temp_directory(run->base)
        || !cp_platform_dir_open(&run->parent, run->base)) {
        return io_error(error,
            "The directory for temporary files is not available.");
    }
    if (!make_stage(run)) {
        (void)cp_platform_dir_close(&run->root);
        (void)cp_platform_dir_close(&run->parent);
        return io_error(error, "A private temporary directory cannot be made.");
    }
    run->open = true;
    cp_platform_set_cleanup(close_at_end, run);
    if (!use_temporary(run)) {
        (void)cp_kicad_close(run, error);
        return io_error(error, "A private temporary directory cannot be made.");
    }
    return true;
}

bool cp_kicad_close(CpKicadRun *run, CpError *error)
{
    if (run == NULL || error == NULL || !run->open) {
        return true;
    }
    cp_platform_set_cleanup(NULL, NULL);
    bool closed = restore_environment(run);
    const bool removed = cp_platform_remove_owned_at(&run->parent, run->name,
        run->path, &run->root, &run->owned);
    closed = (bool)(cp_platform_dir_close(&run->root) && closed);
    closed = (bool)(cp_platform_dir_close(&run->parent) && closed);
    run->open = false;
    if (!removed && error->status == CP_STATUS_OK) {
        cp_error_cleanup(error, "internal",
            "The private temporary directory cannot be removed.", run->path, "");
    } else if (!removed) {
        cp_error_add_directory(error, run->path);
    } else if (!closed) {
        (void)set_error(error, CP_STATUS_INTERNAL, "cleanup_failed",
            "The private temporary directory is removed, but a directory handle or the environment is not as before.",
            "Run the command again. If this error occurs again, report it.");
    }
    return (bool)(removed && closed);
}

bool cp_kicad_path(const CpKicadRun *run, const char *name,
                   char out[CP_PATH_CAP], CpError *error)
{
    return (bool)(cp_path_join(out, run->path, name)
                  || io_error(error, "A temporary path is too long."));
}

/* Libraries */

static bool load_table(CpKicadRun *run, bool symbols, CpKicadTable *out)
{
    char table[CP_PATH_CAP];
    char sample[CP_PATH_CAP];
    size_t length = 0U;
    const char *share = run->tool.library_root;
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_ROWS; ++i) {
        out->used[i] = false;
    }
    out->loaded = (bool)((symbols
                          ? cp_adapter_symbol_paths(share, table, sample)
                          : cp_adapter_footprint_paths(share, table, sample))
        && cp_project_read_bounded(NULL, table, run->text,
                                   (size_t)CP_MAX_TABLE_BYTES, &length)
            == CP_READ_OK
        && cp_klib_table_parse(run->text, length, symbols, &out->table)
            == CP_KLIB_OK);
    return out->loaded;
}

/* The name before the colon of a library identifier. */
static void use_library(CpKicadTable *table, const char *id)
{
    char name[CP_NAME_CAP];
    size_t length = 0U;
    while (id[length] != '\0' && id[length] != ':'
           && length + 1U < sizeof name) {
        name[length] = id[length];
        length++;
    }
    name[length] = '\0';
    if (id[length] == ':') {
        const size_t row = cp_klib_table_find(&table->table, name);
        if (row < table->table.count) {
            table->used[row] = true;
        }
    }
}

static bool same_tool(const CpKicadRun *run, const CpCandidate *tool)
{
    return (bool)(cp_text_is(run->tool.path, tool->path)
                  && cp_text_is(run->tool.exact_build, tool->exact_build)
                  && cp_text_is(run->tool.library_root, tool->library_root)
                  && cp_text_is(run->tool.symbols.fingerprint,
                                tool->symbols.fingerprint)
                  && cp_text_is(run->tool.footprints.fingerprint,
                                tool->footprints.fingerprint));
}

static bool select_tool(CpKicadRun *run, const CpContext *context,
                        CpError *error)
{
    const CpToolchain *tc = &context->toolchain;
    if (tc->selected_index < 0) {
        return set_error(error, CP_STATUS_ENV, "missing_cli",
            "No tested KiCad is selected.",
            "Install a tested KiCad 10 build with the official libraries.");
    }
    const CpCandidate *tool = &tc->candidates[tc->selected_index];
    if (run->tool.path[0] != '\0') {
        return same_tool(run, tool) ? true
            : set_error(error, CP_STATUS_ENV, "toolchain_changed",
                "The two projects select different KiCad installations.",
                "Set KICAD_CLI to the new KiCad, and run the command again.");
    }
    run->tool = *tool;
    run->timeout_ms = tc->timeout_ms;
    return (bool)((load_table(run, true, &run->symbols)
                   && load_table(run, false, &run->footprints))
                  || set_error(error, CP_STATUS_ENV, "unreadable_libraries",
                      "The library tables of the selected KiCad cannot be read.",
                      "Install the official KiCad libraries again."));
}

bool cp_kicad_use(CpKicadRun *run, const CpContext *context, CpError *error)
{
    if (!select_tool(run, context, error)) {
        return false;
    }
    for (size_t i = 0U; i < context->part_count; ++i) {
        use_library(&run->symbols, context->parts[i].library_id);
        use_library(&run->footprints, context->parts[i].footprint);
    }
    return true;
}

void cp_kicad_use_symbol(CpKicadRun *run, const char *id)
{
    use_library(&run->symbols, id);
}

void cp_kicad_use_footprint(CpKicadRun *run, const char *id)
{
    use_library(&run->footprints, id);
}

/* Configuration */

static bool store_file(const CpDirRef *folder, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *text, size_t length)
{
    CpPlatformFile file = {-1, NULL, false, {0}};
    if (cp_platform_file_create_at(&file, folder, name) != CP_FILE_OK) {
        return false;
    }
    const CpFileResult wrote = cp_platform_file_write(&file, text, length);
    return (bool)(cp_platform_file_close(&file) && wrote == CP_FILE_OK);
}

/* A row names a plain file below the library directory. The parser refuses a
 * name with a quotation mark, so no text here needs an escape. */
static bool write_table(CpKicadRun *run, const CpDirRef *folder,
                        const CpKicadTable *table, bool symbols)
{
    CpText text;
    cp_text_init(&text, run->config, sizeof run->config);
    cp_text_add(&text, symbols ? "(sym_lib_table\n\t(version 7)\n"
                               : "(fp_lib_table\n\t(version 7)\n");
    for (size_t i = 0U; i < table->table.count; ++i) {
        const CpKlibRow *row = &table->table.rows[i];
        if (!table->used[i] || !row->supported) {
            continue;
        }
        cp_text_add(&text, "\t(lib (name \"");
        cp_text_add(&text, row->name);
        cp_text_add(&text, symbols
            ? "\") (type \"KiCad\") (uri \"${KICAD10_SYMBOL_DIR}/"
            : "\") (type \"KiCad\") (uri \"${KICAD10_FOOTPRINT_DIR}/");
        cp_text_add(&text, row->file);
        cp_text_add(&text, "\") (options \"\") (descr \"\"))\n");
    }
    cp_text_add(&text, ")\n");
    return (bool)(!text.failed
                  && store_file(folder, symbols ? "sym-lib-table"
                                                : "fp-lib-table",
                                run->config, text.len));
}

static bool write_configuration(CpKicadRun *run)
{
    static const char settings[] =
        "{\"system\":{\"language\":\"English\"}}\n";
    CpDirRef outer;
    CpDirRef inner;
    cp_platform_dir_init(&outer);
    cp_platform_dir_init(&inner);
    bool good = (bool)(
        cp_platform_dir_make_at(&run->root, "config") == CP_DIR_OK
        && cp_platform_dir_open_at(&run->root, "config", &outer)
        && cp_platform_dir_make_at(&outer, "10.0") == CP_DIR_OK
        && cp_platform_dir_open_at(&outer, "10.0", &inner)
        && store_file(&inner, "kicad_common.json", settings,
                      sizeof settings - 1U)
        && write_table(run, &inner, &run->symbols, true)
        && write_table(run, &inner, &run->footprints, false));
    good = (bool)(cp_platform_dir_close(&inner) && good);
    return (bool)(cp_platform_dir_close(&outer) && good);
}

static bool set_environment(CpKicadRun *run)
{
    char config[CP_PATH_CAP];
    char symbols[CP_PATH_CAP];
    char footprints[CP_PATH_CAP];
    char templates[CP_PATH_CAP];
    const char *const values[] = {"C", "", config, symbols, footprints,
                                  templates};
    if (!cp_path_join(config, run->path, "config")
        || !cp_path_join(symbols, run->tool.library_root, "symbols")
        || !cp_path_join(footprints, run->tool.library_root, "footprints")
        || !cp_path_join(templates, run->tool.library_root, "template")) {
        return false;
    }
    return set_variables(run, values, sizeof values / sizeof values[0]);
}

bool cp_kicad_configure(CpKicadRun *run, CpError *error)
{
    return (bool)((write_configuration(run) && set_environment(run))
                  || io_error(error,
                      "The private KiCad configuration cannot be written."));
}

/* Commands */

/* The adapter gives 128 and the number of the signal, and Windows gives a
 * negative code for a crash. KiCad uses small codes only. */
static bool exit_error(int code, const char *action, CpError *error)
{
    char message[CP_ERROR_CAP];
    CpText text;
    const bool signal = (bool)(code > 128 || code < 0);
    cp_text_init(&text, message, sizeof message);
    cp_text_add(&text, action);
    if (code < 0) {
        cp_text_add(&text, " stopped with a crash.");
    } else {
        cp_text_add(&text, signal ? " stopped with the signal "
                                  : " failed with the exit status ");
        cp_text_uint(&text, (unsigned long long)(signal ? code - 128 : code));
        cp_text_char(&text, '.');
    }
    return tool_error(error, CP_STATUS_TOOL,
                      signal ? "kicad_signal" : "kicad_exit", message);
}

static bool run_timed(CpKicadRun *run, const char *const *argv, // NOLINT(bugprone-easily-swappable-parameters)
                      unsigned timeout_ms, const char *action, CpError *error)
{
    size_t length = 0U;
    int code = 0;
    /* The texts that KiCad prints are not used. Its result is a file. */
    switch (cp_platform_spawn_capture(argv, timeout_ms, NULL,
        run->tool.library_root, run->text, sizeof run->text, &length, &code)) {
    case CP_SPAWN_OK:
        return true;
    case CP_SPAWN_EXIT:
        return exit_error(code, action, error);
    case CP_SPAWN_TIMEOUT:
        return tool_error(error, CP_STATUS_TIMEOUT, "kicad_timeout",
            "KiCad did not end before the time limit.");
    case CP_SPAWN_TOO_LARGE:
        return tool_error(error, CP_STATUS_TOOL, "kicad_output_limit",
            "KiCad printed more text than the documented budget.");
    case CP_SPAWN_FAILED:
    default:
        return tool_error(error, CP_STATUS_TOOL, "kicad_start_failed",
            "KiCad cannot be started or controlled.");
    }
}

static bool run_command(CpKicadRun *run, const char *const *argv, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *action, CpError *error)
{
    return run_timed(run, argv, run->timeout_ms, action, error);
}

static bool fresh_output(CpKicadRun *run, const char *name, CpError *error)
{
    return (bool)(cp_kicad_path(run, name, run->output, error)
                  && (cp_platform_entry_kind(run->output) == CP_ENTRY_NONE
                      || io_error(error, "An output file exists before the KiCad command.")));
}

static bool read_output(CpKicadRun *run, char *text, size_t cap,
                        size_t *length, CpError *error)
{
    if (cp_platform_entry_kind(run->output) != CP_ENTRY_FILE) {
        return tool_error(error, CP_STATUS_TOOL, "kicad_no_output",
            "KiCad ended without an error, but it wrote no file.");
    }
    const CpReadStatus status = cp_project_read_bounded(run->path, run->output,
        text, cap - 1U, length);
    if (status == CP_READ_LIMIT) {
        return tool_error(error, CP_STATUS_TOOL, "kicad_output_limit",
            "KiCad wrote a file above the documented budget.");
    }
    return status == CP_READ_OK && *length > 0U ? true
        : tool_error(error, CP_STATUS_TOOL, "kicad_no_output",
            "KiCad wrote an empty file, or the file cannot be read.");
}

bool cp_kicad_netlist(CpKicadRun *run, const char *schematic, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                      char *text, size_t cap, size_t *length, CpError *error)
{
    if (!fresh_output(run, name, error)) {
        return false;
    }
    const char *const argv[] = {run->tool.launch_path, "sch", "export",
        "netlist", "--format=kicadxml", "-o", run->output, schematic, NULL};
    return (bool)(run_command(run, argv, "The netlist export of KiCad", error)
                  && read_output(run, text, cap, length, error));
}

bool cp_kicad_rules(CpKicadRun *run, const char *schematic, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                    char *text, size_t cap, size_t *length, CpError *error)
{
    if (!fresh_output(run, name, error)) {
        return false;
    }
    const char *const argv[] = {run->tool.launch_path, "sch", "erc",
        "--severity-all", "--format=json", "-o", run->output, schematic, NULL};
    return (bool)(run_command(run, argv,
                              "The electrical rules check of KiCad", error)
                  && read_output(run, text, cap, length, error));
}

bool cp_kicad_board_rules(CpKicadRun *run, const char *board, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                          bool refill, char *text, size_t cap, size_t *length,
                          CpError *error)
{
    if (!fresh_output(run, name, error)) {
        return false;
    }
    /* Without the last two options for a run that does not fill the zones. */
    const char *const argv[] = {run->tool.launch_path, "pcb", "drc",
        "--severity-all", "--format=json", "--schematic-parity",
        "--all-track-errors", "-o", run->output, board,
        refill ? "--refill-zones" : NULL, "--save-board", NULL};
    /* With the locale "C", KiCad gives no message and does not use a condition
     * with a character that is not ASCII. */
    if (!cp_platform_env_set("LC_ALL", cp_platform_utf8_locale())) {
        return io_error(error, "The environment for KiCad cannot be set.");
    }
    const bool good = (bool)(run_timed(run, argv,
                      run->timeout_ms * (unsigned)CP_KICAD_BOARD_TIMES,
                      "The design rules check of KiCad", error)
                  && read_output(run, text, cap, length, error));
    return (bool)(cp_platform_env_set("LC_ALL", "C") && good);
}

static bool make_drawings(CpKicadRun *run, const char *name, CpError *error)
{
    return (bool)(fresh_output(run, name, error)
                  && (cp_platform_dir_make_at(&run->root, name) == CP_DIR_OK
                      || io_error(error,
                             "A directory for drawings cannot be made.")));
}

bool cp_kicad_draw(CpKicadRun *run, const char *schematic, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                   CpError *error)
{
    if (!make_drawings(run, name, error)) {
        return false;
    }
    const char *const argv[] = {run->tool.launch_path, "sch", "export", "svg",
        "-o", run->output, schematic, NULL};
    return run_command(run, argv, "The drawing export of KiCad", error);
}

/* One start can have eight arguments, so the short options are together. */
bool cp_kicad_draw_review(CpKicadRun *run, const char *schematic, // NOLINT(bugprone-easily-swappable-parameters)
                          const char *name, CpError *error)
{
    char output[CP_PATH_CAP];
    if (!make_drawings(run, name, error)) {
        return false;
    }
    if (!cp_copy(output, sizeof output, "--output=")
        || !cp_append(output, sizeof output, run->output)) {
        return io_error(error, "A temporary path is too long.");
    }
    const char *const argv[] = {run->tool.launch_path, "sch", "export", "svg",
        "-bn", "--draw-hop-over", output, schematic, NULL};
    return run_command(run, argv, "The drawing export of KiCad", error);
}

bool cp_kicad_resave(CpKicadRun *run, const char *file, CpError *error)
{
    const char *const argv[] = {run->tool.launch_path, "sch", "upgrade",
                                "--force", file, NULL};
    return run_command(run, argv, "The new save of a sheet by KiCad", error);
}

/* Drawings */

size_t cp_kicad_drawing_settle(char *text, size_t length)
{
    const char *title = strstr(text, "<title>");
    const char *end = title == NULL ? NULL : strstr(title, "</title>");
    const char *found = title == NULL ? NULL : strstr(title, " date ");
    if (end == NULL || found == NULL || found > end) {
        return length;
    }
    char *from = &text[found - text];
    const size_t left = length - (size_t)(end - text);
    for (size_t i = 0U; i <= left; ++i) {
        from[i] = end[i];
    }
    return length - (size_t)(end - found);
}

/* Remove the bytes from start to end. Return the new length. */
static size_t cut(char *text, size_t length, size_t start, size_t end) // NOLINT(bugprone-easily-swappable-parameters)
{
    for (size_t i = end; i <= length; ++i) {
        text[start + (i - end)] = text[i];
    }
    return length - (end - start);
}

/* Return the place after the version of KiCad and this tag, or NULL. */
static const char *after_version(const char *at, const char *tag)
{
    while ((*at >= '0' && *at <= '9') || *at == '.') {
        at++;
    }
    return strncmp(at, tag, strlen(tag)) == 0 ? at + strlen(tag) : NULL;
}

size_t cp_kicad_drawing_unversion(char *text, size_t length)
{
    static const char hidden[] = ">KiCad E.D.A. ";
    static const char drawn[] =
        "<g class=\"stroked-text\"><desc>KiCad E.D.A. ";
    const char *start = strstr(text, drawn);
    const char *end = start == NULL
        ? NULL : after_version(start + (sizeof drawn - 1U), "</desc>");
    end = end == NULL ? NULL : strstr(end, "</g>");
    if (end != NULL) {
        length = cut(text, length, (size_t)(start - text),
                     (size_t)(end - text) + 4U);
    }
    /* The same text again, for a search in the drawing. */
    start = strstr(text, hidden);
    end = start == NULL
        ? NULL : after_version(start + (sizeof hidden - 1U), "</text>");
    if (end == NULL) {
        return length;
    }
    size_t open = (size_t)(start - text);
    while (open > 0U && text[open] != '<') {
        open--;
    }
    return strncmp(&text[open], "<text ", 6U) == 0
        ? cut(text, length, open, (size_t)(end - text)) : length;
}

bool cp_kicad_drawing_complete(const char *text, size_t length)
{
    static const char tail[] = "</svg>";
    size_t end = length;
    while (end > 0U && (text[end - 1U] == '\n' || text[end - 1U] == '\r'
                        || text[end - 1U] == ' ')) {
        end--;
    }
    return (bool)(strstr(text, "<svg") != NULL && end >= sizeof tail - 1U
                  && strncmp(&text[end - (sizeof tail - 1U)], tail,
                             sizeof tail - 1U) == 0);
}
