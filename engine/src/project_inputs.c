#include <string.h>
#include "project_inputs.h"
#include "sexpr_walk.h"
#include "text.h"

static uint64_t hash_text(const char *text)
{
    uint64_t hash = CP_HASH_START;
    cp_hash_fnv1a_text(&hash, text);
    return hash;
}

void cp_input_number(uint64_t *hash, uint64_t number)
{
    unsigned char bytes[sizeof number];
    for (size_t i = 0U; i < sizeof number; ++i) {
        bytes[i] = (unsigned char)((number >> (8U * i)) & 0xFFU);
    }
    cp_hash_fnv1a_update(hash, bytes, sizeof bytes);
}

/* Text variables */

static bool opens(const char *text)
{
    return (bool)((text[0] == '$' || text[0] == '@') && text[1] == '{');
}

static bool starts_with(const char *text, size_t length, const char *start)
{
    size_t i = 0U;
    while (i < length && start[i] != '\0' && text[i] == start[i]) {
        i++;
    }
    return (bool)(start[i] == '\0');
}

/* The value is that of another part, of a net or of an area, or a form that this
 * reader does not know. */
static bool needs_kicad(const char *name, size_t length)
{
    static const char marks[] = ":(){}@$\\\"";
    static const char *const words[] = {"OP", "NET_", "SHORT_NET_NAME",
        "CONNECTION_TYPE", "INTERSHEET_REFS", "EXCLUDE_FROM_", "DNP",
        "VARIANT"};
    for (size_t i = 0U; i < sizeof words / sizeof words[0]; ++i) {
        if (starts_with(name, length, words[i])) {
            return true;
        }
    }
    for (size_t i = 0U; i < length; ++i) {
        if (memchr(marks, name[i], sizeof marks - 1U) != NULL) {
            return true;
        }
    }
    return false;
}

/* KiCad shows the text of these and does not resolve it. */
static bool is_statement(const char *name, size_t length)
{
    return (bool)(starts_with(name, length, "ERC_ERROR")
                  || starts_with(name, length, "ERC_WARNING"));
}

static const CpProjectVariable *find_variable(const CpProjectInputs *w,
                                              uint64_t name)
{
    for (size_t i = 0U; i < w->variable_count; ++i) {
        if (w->variables[i].name == name) {
            return &w->variables[i];
        }
    }
    return NULL;
}

/* Add the name with its value in the project file. The project file can have the
 * name in a form that only its reader changes, and then it is unknown here. */
static void add_variable(const CpProjectInputs *w, CpTextInputs *out,
                         const char *name, size_t length)
{
    uint64_t hash = CP_HASH_START;
    if (is_statement(name, length)) {
        return;
    }
    cp_hash_fnv1a_update(&hash, (const unsigned char *)name, length);
    const CpProjectVariable *own = find_variable(w, hash);
    out->variable = true;
    out->unknown = (bool)(out->unknown || needs_kicad(name, length)
                          || (own != NULL && own->variable));
    cp_input_number(&hash, own == NULL ? 0U : own->value);
    cp_hash_add(&out->sum, hash);
}

static void add_variables(const CpProjectInputs *w, CpTextInputs *out, // NOLINT(bugprone-easily-swappable-parameters)
                          const char *text, size_t length)
{
    size_t i = 0U;
    while (i + 1U < length) {
        size_t end = i + 2U;
        if (!opens(&text[i])) {
            i++;
            continue;
        }
        while (end < length && text[end] != '}') {
            end++;
        }
        if (text[i] == '@') {
            out->variable = true;
            out->unknown = true;
        }
        if (text[i] == '$' && end < length) {
            add_variable(w, out, &text[i + 2U], end - i - 2U);
        }
        i += 2U;
    }
}

void cp_text_inputs_add(const CpProjectInputs *project, CpTextInputs *out, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *text, size_t length)
{
    uint64_t hash = CP_HASH_START;
    cp_hash_fnv1a_update(&hash, (const unsigned char *)text, length);
    cp_hash_add(&out->sum, hash);
    add_variables(project, out, text, length);
}

void cp_text_inputs_join(CpTextInputs *out, const CpTextInputs *other)
{
    uint64_t hash = CP_HASH_START;
    cp_input_number(&hash, other->sum);
    cp_hash_add(&out->sum, hash);
    out->variable = (bool)(out->variable || other->variable);
    out->unknown = (bool)(out->unknown || other->unknown);
}

/* Project */

/* The hash of an empty value is not 0, which says that there is no variable. */
static bool read_variable(CpProjectInputs *w, CpJsonPull *p)
{
    CpProjectVariable *own = &w->variables[w->variable_count];
    if (w->variable_count >= (size_t)CP_PROJECT_MAX_VARIABLES) {
        return false;
    }
    own->name = hash_text(p->text);
    if (!cp_json_pull_value(p) || !cp_json_pull_string(p)) {
        return false;
    }
    own->value = hash_text(p->text);
    own->variable = false;
    for (size_t i = 0U; p->text[i] != '\0'; ++i) {
        own->variable = (bool)(own->variable || opens(&p->text[i]));
    }
    w->variable_count++;
    return true;
}

static bool read_variables(CpProjectInputs *w, CpJsonPull *p)
{
    if (p->token.kind == CP_JSON_TOKEN_NULL) {
        return true;
    }
    if (!cp_json_pull_object(p)) {
        return false;
    }
    while (cp_json_pull_member(p)) {
        if (!read_variable(w, p)) {
            return false;
        }
    }
    return (bool)!p->failed;
}

static bool read_class(CpProjectInputs *w, CpJsonPull *p)
{
    if (!cp_json_pull_object(p)) {
        return false;
    }
    while (cp_json_pull_member(p)) {
        const bool name = cp_text_is(p->text, "name");
        if (!cp_json_pull_value(p)
            || !(name ? cp_json_pull_string(p) : cp_json_pull_skip(p))) {
            return false;
        }
        if (name) {
            cp_hash_add(&w->classes, hash_text(p->text));
        }
    }
    return (bool)!p->failed;
}

static bool read_classes(CpProjectInputs *w, CpJsonPull *p)
{
    if (p->token.kind == CP_JSON_TOKEN_NULL) {
        return true;
    }
    if (!cp_json_pull_array(p)) {
        return false;
    }
    while (cp_json_pull_item(p)) {
        if (!read_class(w, p)) {
            return false;
        }
    }
    return (bool)!p->failed;
}

static bool read_net_settings(CpProjectInputs *w, CpJsonPull *p)
{
    if (!cp_json_pull_object(p)) {
        return false;
    }
    while (cp_json_pull_member(p)) {
        const bool classes = cp_text_is(p->text, "classes");
        if (!cp_json_pull_value(p)
            || !(classes ? read_classes(w, p) : cp_json_pull_skip(p))) {
            return false;
        }
    }
    return (bool)!p->failed;
}

static bool read_project_member(CpProjectInputs *w, CpJsonPull *p)
{
    const bool variables = cp_text_is(p->text, "text_variables");
    const bool nets = cp_text_is(p->text, "net_settings");
    if (!cp_json_pull_value(p)) {
        return false;
    }
    if (variables) {
        return read_variables(w, p);
    }
    return nets ? read_net_settings(w, p) : cp_json_pull_skip(p);
}

void cp_project_read(CpProjectInputs *work, const char *text, size_t length,
                     CpJsonPull *pull)
{
    work->variable_count = 0U;
    work->classes = 0U;
    work->library_count = 0U;
    work->tool = 0U;
    for (size_t i = 0U; i < (size_t)CP_TABLE_COUNT; ++i) {
        work->tables[i] = 0U;
        work->open[i] = false;
    }
    bool good = (bool)(cp_json_pull_init(pull, text, length)
                       && cp_json_pull_object(pull));
    while (good && cp_json_pull_member(pull)) {
        good = read_project_member(work, pull);
    }
    work->lost = (bool)(!good || pull->failed);
}

/* Libraries */

void cp_project_tool(CpProjectInputs *work, uint64_t tool)
{
    work->tool = tool;
}

/* KiCad gives its own directories to names such as KICAD10_SYMBOL_DIR. */
static bool is_installed(const char *uri, size_t length)
{
    static const char prefix[] = "${KICAD";
    size_t at = sizeof prefix - 1U;
    if (!starts_with(uri, length, prefix)) {
        return false;
    }
    while (uri[at] >= '0' && uri[at] <= '9') {
        at++;
    }
    return (bool)(starts_with(&uri[at], length - at, "_SYMBOL_DIR}/")
                  || starts_with(&uri[at], length - at, "_FOOTPRINT_DIR}/"));
}

/* Each part of the path is a plain name, so the path is that of a file in the
 * list. For another form, only KiCad knows the file. */
static bool is_plain(const char *path)
{
    size_t start = 0U;
    size_t i = 0U;
    do {
        const bool end = (bool)(path[i] == '\0' || path[i] == '/');
        const size_t length = i - start;
        if ((end && (length == 0U || (length == 1U && path[start] == '.')
                     || (length == 2U && path[start] == '.'
                         && path[start + 1U] == '.')))
            || path[i] == '\\' || opens(&path[i])) {
            return false;
        }
        start = end ? i + 1U : start;
        i++;
    } while (path[i - 1U] != '\0');
    return true;
}

static unsigned lower_of(char letter)
{
    const unsigned byte = (unsigned char)letter;
    return byte >= (unsigned)'A' && byte <= (unsigned)'Z' ? byte + 32U : byte;
}

/* The file is the library, or it is in the directory of the library. Some systems
 * ignore the difference of small and large letters. */
static bool is_part(const char *file, const char *path) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t i = 0U;
    while (path[i] != '\0' && lower_of(file[i]) == lower_of(path[i])) {
        i++;
    }
    return (bool)(path[i] == '\0' && (file[i] == '\0' || file[i] == '/'));
}

/* Add the files of the library in the project. */
static bool add_files(const char *path, const CpCopyList *files, uint64_t *sum)
{
    bool found = false;
    bool ascii = true;
    for (size_t i = 0U; i < files->count; ++i) {
        if (is_part(files->names[i], path)) {
            uint64_t hash = hash_text(files->names[i]);
            cp_input_number(&hash, files->hashes[i]);
            cp_hash_add(sum, hash);
            found = true;
        }
    }
    for (size_t i = 0U; path[i] != '\0'; ++i) {
        ascii = (bool)(ascii && (unsigned char)path[i] < 0x80U);
    }
    /* A name with other letters can have two forms. */
    return (bool)(found || ascii);
}

static bool read_uri(const char *uri, const CpCopyList *files, uint64_t *sum)
{
    static const char project[] = "${KIPRJMOD}/";
    size_t length = 0U;
    size_t slash = 0U;
    while (uri[length] != '\0') {
        slash = uri[length] == '/' && slash == 0U ? length : slash;
        length++;
    }
    if (is_installed(uri, length)) {
        return is_plain(&uri[slash + 1U]);
    }
    return (bool)(starts_with(uri, length, project)
                  && is_plain(&uri[sizeof project - 1U])
                  && add_files(&uri[sizeof project - 1U], files, sum));
}

/* One library. The other types of KiCad can read more files, or a server. A row of
 * the type Table has the rows of another file. */
static CpKlibStatus read_row(CpProjectInputs *w, CpSexprReader *r,
                             CpProjectLibrary *row, const CpCopyList *files)
{
    char word[CP_WALK_WORD_CAP];
    const unsigned depth = r->depth;
    bool native = false;
    bool inside = false;
    CpKlibStatus status = cp_walk_child(r, word);
    while (status == CP_KLIB_OK) {
        const bool name = cp_text_is(word, "name");
        const bool type = cp_text_is(word, "type");
        const bool uri = cp_text_is(word, "uri");
        status = name || type || uri
            ? cp_walk_text(r, w->text, sizeof w->text) : CP_KLIB_OK;
        if (status != CP_KLIB_OK) {
            return status;
        }
        row->name = name ? hash_text(w->text) : row->name;
        native = type ? cp_text_is(w->text, "KiCad") : native;
        w->open[row->table] = (bool)(w->open[row->table]
            || (type && cp_text_is(w->text, "Table")));
        inside = uri ? read_uri(w->text, files, &row->files) : inside;
        status = cp_walk_skip(r, depth + 1U);
        status = status == CP_KLIB_OK ? cp_walk_child(r, word) : status;
    }
    row->outside = (bool)(!native || !inside);
    return status == CP_KLIB_END ? CP_KLIB_OK : status;
}

void cp_project_table(CpProjectInputs *work, CpTableKind table, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *text, size_t length, const CpCopyList *files)
{
    static const char *const words[CP_TABLE_COUNT] = {"sym_lib_table",
                                                      "fp_lib_table"};
    char word[CP_WALK_WORD_CAP];
    CpSexprReader r;
    CpKlibStatus status = cp_walk_open(&r, text, length, words[table]);
    work->tables[table] = CP_HASH_START;
    cp_hash_fnv1a_update(&work->tables[table], (const unsigned char *)text,
                         length);
    const unsigned depth = status == CP_KLIB_OK ? r.depth : 0U;
    status = status == CP_KLIB_OK ? cp_walk_child(&r, word) : status;
    while (status == CP_KLIB_OK) {
        CpProjectLibrary row = {0U, 0U, table, false};
        if (!cp_text_is(word, "lib")) {
            status = cp_walk_skip(&r, depth + 1U);
        } else if (work->library_count >= (size_t)CP_PROJECT_MAX_LIBRARIES) {
            status = CP_KLIB_LIMIT;
        } else {
            status = read_row(work, &r, &row, files);
            work->libraries[work->library_count] = row;
            work->library_count++;
        }
        status = status == CP_KLIB_OK ? cp_walk_child(&r, word) : status;
    }
    work->open[table] = (bool)(work->open[table] || status != CP_KLIB_END);
}

CpLibraryName cp_project_library_name(const char *identifier)
{
    CpLibraryName library = {CP_HASH_START, false};
    size_t length = 0U;
    while (identifier[length] != '\0' && identifier[length] != ':') {
        /* KiCad writes some letters of a name as "{colon}". */
        library.any = (bool)(library.any || identifier[length] == '{');
        length++;
    }
    if (identifier[length] == ':') {
        cp_hash_fnv1a_update(&library.name, (const unsigned char *)identifier,
                             length);
    }
    return library;
}

bool cp_project_library(const CpProjectInputs *work, CpTableKind table,
                        CpLibraryName library, uint64_t *hash)
{
    bool sure = (bool)!work->open[table];
    uint64_t files = 0U;
    for (size_t i = 0U; i < work->library_count; ++i) {
        const CpProjectLibrary *own = &work->libraries[i];
        if (own->table == table && (library.any || own->name == library.name)) {
            cp_hash_add(&files, own->files);
            sure = (bool)(sure && !own->outside);
        }
    }
    cp_input_number(hash, work->tool);
    cp_input_number(hash, work->tables[table]);
    cp_input_number(hash, files);
    return sure;
}
