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
    work->libraries = 0U;
    work->outside = false;
    bool good = (bool)(cp_json_pull_init(pull, text, length)
                       && cp_json_pull_object(pull));
    while (good && cp_json_pull_member(pull)) {
        good = read_project_member(work, pull);
    }
    work->lost = (bool)(!good || pull->failed);
}

static bool ends_with(const char *text, const char *end) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t length = 0U;
    size_t tail = 0U;
    while (text[length] != '\0') {
        length++;
    }
    while (end[tail] != '\0') {
        tail++;
    }
    return (bool)(length >= tail && cp_text_is(&text[length - tail], end));
}

/* Each file that is not a sheet, a board or a setting can be a library. */
void cp_project_library(CpProjectInputs *work, const char *name, uint64_t hash)
{
    static const char *const others[] = {".kicad_sch", ".kicad_pro",
        ".kicad_prl", ".kicad_pcb", ".kicad_dru", ".kicad_wks"};
    uint64_t own = CP_HASH_START;
    for (size_t i = 0U; i < sizeof others / sizeof others[0]; ++i) {
        if (ends_with(name, others[i])) {
            return;
        }
    }
    cp_hash_fnv1a_text(&own, name);
    cp_input_number(&own, hash);
    cp_hash_add(&work->libraries, own);
}

/* KiCad gives its own directories to names such as KICAD10_SYMBOL_DIR. */
static bool is_inside(const char *uri)
{
    static const char project[] = "${KIPRJMOD}/";
    static const char kicad[] = "${KICAD";
    size_t length = 0U;
    size_t at = sizeof kicad - 1U;
    while (uri[length] != '\0') {
        if (uri[length] == '.' && uri[length + 1U] == '.') {
            return false;
        }
        length++;
    }
    if (!starts_with(uri, length, kicad)) {
        return starts_with(uri, length, project);
    }
    while (uri[at] >= '0' && uri[at] <= '9') {
        at++;
    }
    return (bool)(starts_with(&uri[at], length - at, "_SYMBOL_DIR}/")
                  || starts_with(&uri[at], length - at, "_FOOTPRINT_DIR}/"));
}

/* A row of the type Table has the rows of another file. */
void cp_project_table(CpProjectInputs *work, const char *text, size_t length)
{
    CpSexprReader r;
    CpSexprToken token = {CP_SEXPR_TOKEN_EOF, 0U, 0U};
    bool opened = false;
    CpKlibStatus status = cp_sexpr_reader_init(&r, text, length,
        (size_t)CP_KLIB_MAX_TOKENS) ? cp_walk_next(&r, &token)
                                    : CP_KLIB_MALFORMED;
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_TOKENS
                        && status == CP_KLIB_OK && r.depth > 0U; ++i) {
        const bool uri = (bool)(opened && cp_sexpr_token_is(&r, &token, "uri"));
        const bool type = (bool)(opened
                                 && cp_sexpr_token_is(&r, &token, "type"));
        opened = (bool)(token.kind == CP_SEXPR_TOKEN_OPEN);
        if (!uri && !type) {
            status = cp_walk_next(&r, &token);
            continue;
        }
        status = cp_walk_text(&r, work->text, sizeof work->text);
        work->outside = (bool)(work->outside || status != CP_KLIB_OK
            || (uri ? !is_inside(work->text)
                    : cp_text_is(work->text, "Table")));
        token.kind = CP_SEXPR_TOKEN_CLOSE;
    }
    work->outside = (bool)(work->outside || status != CP_KLIB_OK);
}
