#include <stdio.h>
#include "kicad_adapter.h"
#include "copperline_build_profile.h"
#include "platform/platform.h"
#include "text.h"

typedef struct {
    const char *data;
    size_t len;
} Span;

typedef struct {
    size_t start;
    size_t end;
} Range;

static void copy_status(char out[24], const char *value)
{
    if (!cp_copy(out, 24U, value)) {
        out[0] = '\0';
    }
}

const char *cp_adapter_profile_id(void)
{
    return "kicad-10";
}

const char *cp_adapter_report_schema(void)
{
    return "copperline.inspect.v1";
}

unsigned cp_adapter_schematic_format(void)
{
    return 20260306U;
}

unsigned cp_adapter_symbol_format(void)
{
    return 20251024U;
}

unsigned cp_adapter_footprint_format(void)
{
    return 20260206U;
}

unsigned cp_adapter_table_format(void)
{
    return 7U;
}

size_t cp_adapter_operation_count(void)
{
    return 4U;
}

const char *cp_adapter_operation(size_t index)
{
    if (index == 0U) {
        return "inspect_project";
    }
    if (index == 1U) {
        return "inspect_sheets";
    }
    if (index == 2U) {
        return "inspect_part";
    }
    if (index == 3U) {
        return "inspect_net";
    }
    return NULL;
}

const char *cp_adapter_symbol_id(void)
{
    return "Device:R";
}

const char *cp_adapter_symbol_name(void)
{
    return "R";
}

const char *cp_adapter_footprint_id(void)
{
    return "Resistor_SMD:R_0603_1608Metric";
}

const char *cp_adapter_footprint_name(void)
{
    return "R_0603_1608Metric";
}

const char *cp_adapter_tested_version(void)
{
    return COPPERLINE_TESTED_VERSION;
}

size_t cp_adapter_tested_build_count(void)
{
    return sizeof cp_profile_builds / sizeof cp_profile_builds[0];
}

const CpTestedBuild *cp_adapter_tested_build(size_t index)
{
    if (index >= cp_adapter_tested_build_count()) {
        return NULL;
    }
    return &cp_profile_builds[index];
}

bool cp_adapter_is_tested_build(const char *version, const char *commit)
{
    if (version == NULL || commit == NULL) {
        return false;
    }
    for (size_t i = 0U; i < cp_adapter_tested_build_count(); ++i) {
        const CpTestedBuild *build = &cp_profile_builds[i];
        if (cp_text_is(version, build->version)
            && cp_hex_equals_ci(commit, build->commit)) {
            return true;
        }
    }
    return false;
}

static bool is_tested_version(const char *version)
{
    for (size_t i = 0U; i < cp_adapter_tested_build_count(); ++i) {
        if (cp_text_is(version, cp_profile_builds[i].version)) {
            return true;
        }
    }
    return false;
}

/* Read one number of a version. Each digit counts, so no value is too large. */
static size_t number_digits(const char *text, const char **start)
{
    size_t length = 0U;
    while (*text == '0' && text[1] >= '0' && text[1] <= '9') {
        text++;
    }
    while (text[length] >= '0' && text[length] <= '9') {
        length++;
    }
    *start = text;
    return length;
}

static int compare_numbers(const char **left, // NOLINT(bugprone-easily-swappable-parameters)
                           const char **right)
{
    const char *a = NULL;
    const char *b = NULL;
    const size_t a_length = number_digits(*left, &a);
    const size_t b_length = number_digits(*right, &b);
    int order = a_length < b_length ? -1 : (int)(a_length > b_length);
    for (size_t i = 0U; i < a_length && order == 0; ++i) {
        order = a[i] < b[i] ? -1 : (int)(a[i] > b[i]);
    }
    *left = a + a_length;
    *right = b + b_length;
    return order;
}

int cp_adapter_version_compare(const char *left, const char *right)
{
    if (left == NULL || right == NULL) {
        return 0;
    }
    int order = 0;
    for (size_t i = 0U; i < 3U && order == 0; ++i) {
        order = compare_numbers(&left, &right);
        left += *left == '.' ? 1 : 0;
        right += *right == '.' ? 1 : 0;
    }
    return order;
}

static void trim_bounds(const Span *span, Range *range)
{
    size_t first = 0U;
    size_t last = span->len;
    while (first < last) {
        char c = span->data[first];
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') {
            break;
        }
        first++;
    }
    while (last > first) {
        char c = span->data[last - 1U];
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') {
            break;
        }
        last--;
    }
    range->start = first;
    range->end = last;
}

bool cp_adapter_parse_version(const char *text, size_t len, char out[CP_VERSION_CAP])
{
    Span span = {text, len};
    Range range = {0U, 0U};
    if (text == NULL || len == 0U || out == NULL) {
        return false;
    }
    trim_bounds(&span, &range);
    size_t width = range.end - range.start;
    if (range.end <= range.start || width >= CP_VERSION_CAP) {
        return false;
    }
    unsigned dots = 0U;
    bool digit = false;
    for (size_t i = range.start; i < range.end; ++i) {
        char c = text[i];
        if (c >= '0' && c <= '9') {
            digit = true;
            continue;
        }
        if (c != '.' || !digit || dots >= 2U) {
            return false;
        }
        dots++;
        digit = false;
    }
    if (dots != 2U || !digit) {
        return false;
    }
    for (size_t i = 0U; i < width; ++i) {
        out[i] = text[range.start + i];
    }
    out[width] = '\0';
    return true;
}

static char lower_hex(char c)
{
    return (char)(c >= 'A' && c <= 'F' ? c + ('a' - 'A') : c);
}

bool cp_adapter_parse_commit(const char *text, size_t len, char out[CP_COMMIT_CAP])
{
    Span span = {text, len};
    Range range = {0U, 0U};
    if (text == NULL || len == 0U || out == NULL) {
        return false;
    }
    trim_bounds(&span, &range);
    size_t width = range.end - range.start;
    if (width < 7U || width > 40U) {
        return false;
    }
    for (size_t i = 0U; i < width; ++i) {
        char c = lower_hex(text[range.start + i]);
        bool digit = (bool)(c >= '0' && c <= '9');
        bool hex = (bool)(c >= 'a' && c <= 'f');
        if (!digit && !hex) {
            return false;
        }
        out[i] = c;
    }
    out[width] = '\0';
    return true;
}

void cp_adapter_classify(const CpBuildId *build, char out[24], bool *supported)
{
    *supported = false;
    if (build == NULL || build->version == NULL) {
        copy_status(out, "unsupported");
        return;
    }
    if (!is_tested_version(build->version)) {
        copy_status(out, "unsupported");
        return;
    }
    if (cp_adapter_is_tested_build(build->version, build->commit)) {
        *supported = true;
        copy_status(out, "supported");
        return;
    }
    copy_status(out, "unverified_build");
}

static bool share_files_present(const char *share)
{
    char table[CP_PATH_CAP];
    char sample[CP_PATH_CAP];
    if (cp_platform_path_kind(share) != CP_FS_DIR) {
        return false;
    }
    if (!cp_adapter_symbol_paths(share, table, sample)
        || cp_platform_path_kind(table) != CP_FS_FILE
        || cp_platform_path_kind(sample) != CP_FS_FILE) {
        return false;
    }
    if (!cp_adapter_footprint_paths(share, table, sample)
        || cp_platform_path_kind(table) != CP_FS_FILE
        || cp_platform_path_kind(sample) != CP_FS_FILE) {
        return false;
    }
    return true;
}

bool cp_adapter_derive_share(const char *cli, char out[CP_PATH_CAP])
{
    char bin_dir[CP_PATH_CAP];
    char dir_name[CP_NAME_CAP];
    char root[CP_PATH_CAP];
    if (!cp_path_dirname(bin_dir, cli)
        || cp_path_basename(dir_name, bin_dir) != CP_PATH_NAME_OK) {
        return false;
    }
    if (cp_text_is(dir_name, "bin")) {
        return (bool)(cp_path_dirname(root, bin_dir)
                      && cp_path_join(out, root, "share/kicad"));
    }
    if (!cp_text_is(dir_name, "MacOS")) {
        return false;
    }
    char contents[CP_PATH_CAP];
    char support[CP_PATH_CAP];
    char resources[CP_PATH_CAP];
    if (!cp_path_dirname(contents, bin_dir)
        || !cp_path_join(support, contents, "SharedSupport")
        || !cp_path_join(resources, contents, "Resources/kicad")) {
        return false;
    }
    bool have_support = (bool)(cp_platform_path_kind(support) == CP_FS_DIR);
    bool have_resources = (bool)(cp_platform_path_kind(resources) == CP_FS_DIR);
    if (have_support && share_files_present(support)) {
        return cp_copy(out, CP_PATH_CAP, support);
    }
    if (have_resources && share_files_present(resources)) {
        return cp_copy(out, CP_PATH_CAP, resources);
    }
    return cp_copy(out, CP_PATH_CAP, support);
}

bool cp_adapter_symbol_paths(const char *share, char table[CP_PATH_CAP],
                             char sample[CP_PATH_CAP])
{
    return (bool)(cp_path_join(table, share, "template/sym-lib-table")
                  && cp_path_join(sample, share, "symbols/Device.kicad_sym"));
}

bool cp_adapter_footprint_paths(const char *share, char table[CP_PATH_CAP],
                                char sample[CP_PATH_CAP])
{
    return (bool)(cp_path_join(table, share, "template/fp-lib-table")
                  && cp_path_join(sample, share,
                      "footprints/Resistor_SMD.pretty/R_0603_1608Metric.kicad_mod"));
}

static bool library_paths(const char *share, bool symbols, char table[CP_PATH_CAP],
                          char sample[CP_PATH_CAP])
{
    if (symbols) {
        return cp_adapter_symbol_paths(share, table, sample);
    }
    return cp_adapter_footprint_paths(share, table, sample);
}

typedef enum {
    TK_LPAREN = 0,
    TK_RPAREN = 1,
    TK_ATOM = 2,
    TK_STRING = 3
} TokenKind;

typedef struct {
    const char *root;
    const char *root_name;
    const char *child_symbol;
} LexSpec;

typedef struct {
    const LexSpec *spec;
    unsigned depth;
    bool bad;
    bool finished;
    bool root_head_pending;
    bool root_name_pending;
    bool root_seen;
    bool child_head_pending;
    bool version_digits;
    bool version_close;
    bool version_found;
    unsigned version_value;
    bool symbol_name_pending;
    bool sample_found;
    bool in_string;
    bool string_escape;
    bool in_atom;
    char token[CP_NAME_CAP];
    size_t token_len;
    bool token_truncated;
    bool token_has_escape;
} LexState;

typedef struct {
    uint64_t hash;
    unsigned long long bytes;
    bool structure_ok;
    bool version_found;
    unsigned version;
    bool sample_found;
} ScanOut;

static void lex_clear_token(LexState *lex)
{
    lex->token_len = 0U;
    lex->token[0] = '\0';
    lex->token_truncated = false;
    lex->token_has_escape = false;
}

static void lex_append(LexState *lex, char c)
{
    if (lex->token_len + 1U < sizeof lex->token) {
        lex->token[lex->token_len] = c;
        lex->token_len++;
        lex->token[lex->token_len] = '\0';
    } else {
        lex->token_truncated = true;
    }
}

static bool lex_token_is(const LexState *lex, const char *expected)
{
    if (lex->token_truncated || lex->token_has_escape || expected == NULL) {
        return false;
    }
    return cp_text_is(lex->token, expected);
}

static bool parse_token_uint(const LexState *lex, unsigned *value)
{
    if (lex->token_len == 0U || lex->token_len > 9U || lex->token_truncated) {
        return false;
    }
    unsigned result = 0U;
    for (size_t i = 0U; i < lex->token_len; ++i) {
        char c = lex->token[i];
        if (c < '0' || c > '9') {
            return false;
        }
        result = result * 10U + (unsigned)(c - '0');
    }
    *value = result;
    return true;
}

static void lex_consume_root(LexState *lex, bool is_string)
{
    if (lex->root_head_pending) {
        lex->root_head_pending = false;
        if (is_string || !lex_token_is(lex, lex->spec->root)) {
            lex->bad = true;
            return;
        }
        lex->root_seen = true;
        if (lex->spec->root_name != NULL) {
            lex->root_name_pending = true;
        }
        return;
    }
    if (lex->root_name_pending) {
        lex->root_name_pending = false;
        if (!is_string) {
            lex->bad = true;
            return;
        }
        lex->sample_found = lex_token_is(lex, lex->spec->root_name);
    }
}

static void lex_consume_version(LexState *lex, bool is_string)
{
    if (lex->version_digits) {
        lex->version_digits = false;
        if (is_string || !parse_token_uint(lex, &lex->version_value)) {
            lex->bad = true;
            return;
        }
        lex->version_close = true;
        return;
    }
    if (lex->version_close) {
        lex->bad = true;
    }
}

static void lex_consume_symbol_name(LexState *lex, bool is_string)
{
    lex->symbol_name_pending = false;
    if (!is_string) {
        lex->bad = true;
        return;
    }
    if (lex_token_is(lex, lex->spec->child_symbol)) {
        lex->sample_found = true;
    }
}

static void lex_consume_child_head(LexState *lex, bool is_string)
{
    lex->child_head_pending = false;
    if (is_string || lex->depth != 2U) {
        return;
    }
    if (lex_token_is(lex, "version")) {
        if (lex->version_found) {
            lex->bad = true;
            return;
        }
        lex->version_digits = true;
        return;
    }
    if (lex->spec->child_symbol != NULL && lex_token_is(lex, "symbol")) {
        lex->symbol_name_pending = true;
    }
}

static void lex_consume_token(LexState *lex, bool is_string)
{
    if (lex->depth == 0U) {
        lex->bad = true;
        return;
    }
    if (lex->root_head_pending || lex->root_name_pending) {
        lex_consume_root(lex, is_string);
    } else if (lex->version_digits || lex->version_close) {
        lex_consume_version(lex, is_string);
    } else if (lex->symbol_name_pending) {
        lex_consume_symbol_name(lex, is_string);
    } else if (lex->child_head_pending) {
        lex_consume_child_head(lex, is_string);
    }
}

static bool lex_flush_atom(LexState *lex)
{
    if (!lex->in_atom) {
        return true;
    }
    lex->in_atom = false;
    lex->token[lex->token_len] = '\0';
    lex_consume_token(lex, false);
    lex_clear_token(lex);
    return (bool)(!lex->bad);
}

static bool lex_close_string(LexState *lex)
{
    lex->in_string = false;
    lex->string_escape = false;
    lex->token[lex->token_len] = '\0';
    lex_consume_token(lex, true);
    lex_clear_token(lex);
    return (bool)(!lex->bad);
}

static bool lex_string_char(LexState *lex, unsigned char c)
{
    if (lex->string_escape) {
        lex->string_escape = false;
        lex->token_has_escape = true;
        if (c != '"' && c != '\\' && c != 'n' && c != 'r' && c != 't') {
            lex->bad = true;
            return false;
        }
        return true;
    }
    if (c == (unsigned char)'"') {
        return lex_close_string(lex);
    }
    if (c == (unsigned char)'\\') {
        lex->string_escape = true;
        return true;
    }
    if (c < 32U) {
        lex->bad = true;
        return false;
    }
    lex_append(lex, (char)c);
    return true;
}

static bool lex_open_paren(LexState *lex)
{
    if (lex->finished || lex->version_digits || lex->version_close
        || lex->symbol_name_pending || lex->root_head_pending
        || lex->root_name_pending) {
        lex->bad = true;
        return false;
    }
    lex->depth++;
    if (lex->depth > CP_MAX_SEXPR_DEPTH) {
        lex->bad = true;
        return false;
    }
    if (lex->depth == 1U) {
        if (lex->root_seen) {
            lex->bad = true;
            return false;
        }
        lex->root_seen = true;
        lex->root_head_pending = true;
    } else if (lex->depth == 2U) {
        lex->child_head_pending = true;
    }
    return true;
}

static bool lex_close_paren(LexState *lex)
{
    if (lex->depth == 0U || lex->root_head_pending || lex->root_name_pending
        || lex->version_digits || lex->symbol_name_pending) {
        lex->bad = true;
        return false;
    }
    if (lex->version_close) {
        lex->version_close = false;
        lex->version_found = true;
    }
    lex->child_head_pending = false;
    lex->depth--;
    if (lex->depth == 0U) {
        lex->finished = true;
    }
    return true;
}

static bool lex_emit_paren(LexState *lex, bool opening)
{
    if (!lex_flush_atom(lex)) {
        return false;
    }
    if (opening) {
        return lex_open_paren(lex);
    }
    return lex_close_paren(lex);
}

static bool lex_feed_byte(LexState *lex, unsigned char c)
{
    if (lex->finished) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            return true;
        }
        lex->bad = true;
        return false;
    }
    if (lex->in_string) {
        return lex_string_char(lex, c);
    }
    if (c == (unsigned char)'(') {
        return lex_emit_paren(lex, true);
    }
    if (c == (unsigned char)')') {
        return lex_emit_paren(lex, false);
    }
    if (c == (unsigned char)'"') {
        if (!lex_flush_atom(lex)) {
            return false;
        }
        lex->in_string = true;
        lex_clear_token(lex);
        return true;
    }
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
        return lex_flush_atom(lex);
    }
    if (c < 32U) {
        lex->bad = true;
        return false;
    }
    lex->in_atom = true;
    lex_append(lex, (char)c);
    return true;
}

static void lex_init(LexState *lex, const LexSpec *spec)
{
    lex->spec = spec;
    lex->depth = 0U;
    lex->bad = false;
    lex->finished = false;
    lex->root_head_pending = false;
    lex->root_name_pending = false;
    lex->root_seen = false;
    lex->child_head_pending = false;
    lex->version_digits = false;
    lex->version_close = false;
    lex->version_found = false;
    lex->version_value = 0U;
    lex->symbol_name_pending = false;
    lex->sample_found = false;
    lex->in_string = false;
    lex->string_escape = false;
    lex->in_atom = false;
    lex_clear_token(lex);
}

static bool lex_feed(LexState *lex, const char *chunk, size_t got)
{
    for (size_t i = 0U; i < got; ++i) {
        if (!lex_feed_byte(lex, (unsigned char)chunk[i])) {
            return false;
        }
    }
    return true;
}

static bool lex_finish(LexState *lex)
{
    if (lex->in_string || lex->string_escape) {
        return false;
    }
    if (!lex_flush_atom(lex)) {
        return false;
    }
    if (lex->bad || !lex->finished || lex->depth != 0U || !lex->root_seen
        || lex->root_head_pending || lex->root_name_pending
        || lex->version_digits || lex->version_close || lex->symbol_name_pending) {
        return false;
    }
    return true;
}

static CpLibStatus scan_stream(const char *root, const char *path, // NOLINT(bugprone-easily-swappable-parameters)
                               size_t max_bytes, const LexSpec *spec,
                               uint64_t initial_hash, ScanOut *out)
{
    CpPlatformFile file;
    CpFileResult opened = cp_platform_file_open(&file, root, path);
    if (opened == CP_FILE_MISSING) {
        return CP_LIB_MISSING;
    }
    if (opened != CP_FILE_OK) {
        return CP_LIB_UNREADABLE;
    }
    LexState lex;
    lex_init(&lex, spec);
    uint64_t hash = initial_hash;
    unsigned long long bytes = 0ULL;
    char chunk[4096];
    CpLibStatus status = CP_LIB_OK;
    for (size_t step = 0U; step <= max_bytes; ++step) {
        size_t got = 0U;
        if (cp_platform_file_read(&file, chunk, sizeof chunk, &got) != CP_FILE_OK) {
            status = CP_LIB_UNREADABLE;
            break;
        }
        if (got == 0U) {
            break;
        }
        bytes += (unsigned long long)got;
        if (bytes > (unsigned long long)max_bytes) {
            status = CP_LIB_LIMIT;
            break;
        }
        cp_hash_fnv1a_update(&hash, (const unsigned char *)chunk, got);
        if (!lex_feed(&lex, chunk, got)) {
            status = CP_LIB_FORMAT;
            break;
        }
    }
    bool closed = cp_platform_file_close(&file);
    if (status != CP_LIB_OK) {
        return status;
    }
    if (!closed) {
        return CP_LIB_UNREADABLE;
    }
    if (bytes == 0ULL) {
        return CP_LIB_EMPTY;
    }
    if (!lex_finish(&lex)) {
        return CP_LIB_FORMAT;
    }
    out->hash = hash;
    out->bytes = bytes;
    out->structure_ok = true;
    out->version_found = lex.version_found;
    out->version = lex.version_value;
    out->sample_found = lex.sample_found;
    return CP_LIB_OK;
}

CpLibStatus cp_adapter_project_format(const char *root, const char *path,
                                      CpProjectLibKind kind, unsigned *version)
{
    if (root == NULL || path == NULL || version == NULL) {
        return CP_LIB_UNREADABLE;
    }
    LexSpec spec = {"kicad_symbol_lib", NULL, NULL};
    if (kind == CP_PROJECT_LIB_FOOTPRINTS) {
        spec.root = "footprint";
    } else if (kind == CP_PROJECT_LIB_TABLE_SYMBOLS) {
        spec.root = "sym_lib_table";
    } else if (kind == CP_PROJECT_LIB_TABLE_FOOTPRINTS) {
        spec.root = "fp_lib_table";
    }
    ScanOut out = {0U, 0ULL, false, false, 0U, false};
    CpLibStatus status = scan_stream(root, path, CP_MAX_TREE_FILE_BYTES, &spec,
                                     14695981039346656037ULL, &out);
    if (status != CP_LIB_OK) {
        return status;
    }
    if (!out.structure_ok || !out.version_found) {
        return CP_LIB_FORMAT;
    }
    *version = out.version;
    return CP_LIB_OK;
}

static CpLibStatus check_table(const char *share, bool symbols, CpLibReport *report,
                               ScanOut *table_out)
{
    char table[CP_PATH_CAP];
    char sample[CP_PATH_CAP];
    if (!library_paths(share, symbols, table, sample)) {
        report->status = CP_LIB_UNREADABLE;
        return report->status;
    }
    LexSpec spec = {symbols ? "sym_lib_table" : "fp_lib_table", NULL, NULL};
    CpLibStatus status = scan_stream(NULL, table, CP_MAX_TABLE_BYTES, &spec,
                                     14695981039346656037ULL, table_out);
    report->status = status;
    if (status != CP_LIB_OK) {
        return status;
    }
    if (!table_out->structure_ok || !table_out->version_found) {
        report->status = CP_LIB_FORMAT;
        return report->status;
    }
    report->table_format = table_out->version;
    if (report->table_format != cp_adapter_table_format()) {
        report->status = CP_LIB_FORMAT;
        return report->status;
    }
    report->table_format_ok = true;
    return CP_LIB_OK;
}

static CpLibStatus check_sample(const char *share, bool symbols, CpLibReport *report,
                                uint64_t initial_hash, ScanOut *sample_out)
{
    char table[CP_PATH_CAP];
    char sample[CP_PATH_CAP];
    if (!library_paths(share, symbols, table, sample)) {
        report->status = CP_LIB_UNREADABLE;
        return report->status;
    }
    LexSpec spec = symbols
        ? (LexSpec){"kicad_symbol_lib", NULL, cp_adapter_symbol_name()}
        : (LexSpec){"footprint", cp_adapter_footprint_name(), NULL};
    CpLibStatus status = scan_stream(NULL, sample, CP_MAX_SAMPLE_BYTES, &spec,
                                     initial_hash, sample_out);
    report->status = status;
    if (status != CP_LIB_OK) {
        return status;
    }
    report->sample_bytes = sample_out->bytes;
    report->sample_found = sample_out->sample_found;
    if (!sample_out->structure_ok || !sample_out->version_found) {
        report->status = CP_LIB_FORMAT;
        return report->status;
    }
    report->sample_format = sample_out->version;
    unsigned expected = symbols ? cp_adapter_symbol_format()
                                : cp_adapter_footprint_format();
    if (report->sample_format != expected) {
        report->status = CP_LIB_FORMAT;
        return report->status;
    }
    report->sample_format_ok = true;
    if (!report->sample_found) {
        report->status = CP_LIB_SAMPLE;
        return report->status;
    }
    if (!cp_hash_format(report->fingerprint, sample_out->hash)) {
        report->status = CP_LIB_UNREADABLE;
        return report->status;
    }
    report->fingerprint_valid = true;
    report->status = CP_LIB_OK;
    return CP_LIB_OK;
}

void cp_adapter_check_library(const char *share, bool symbols, CpLibReport *report)
{
    CpLibReport empty = {CP_LIB_MISSING, 0U, 0U, 0ULL, false, false, false, false, {0}};
    if (report == NULL || share == NULL) {
        return;
    }
    *report = empty;
    CpFileKind kind = cp_platform_path_kind(share);
    if (kind == CP_FS_NONE) {
        report->status = CP_LIB_MISSING;
        return;
    }
    if (kind != CP_FS_DIR) {
        report->status = CP_LIB_UNREADABLE;
        return;
    }
    ScanOut table_out = {14695981039346656037ULL, 0ULL, false, false, 0U, false};
    CpLibStatus table_status = check_table(share, symbols, report, &table_out);
    if (table_status != CP_LIB_OK) {
        return;
    }
    ScanOut sample_out = {table_out.hash, 0ULL, false, false, 0U, false};
    if (check_sample(share, symbols, report, table_out.hash, &sample_out) != CP_LIB_OK) {
        return;
    }
}

bool cp_adapter_upgrade_argv(const char *cli, const char *path, // NOLINT(bugprone-easily-swappable-parameters)
                             bool library, const char *argv[5])
{
    if (cli == NULL || path == NULL || argv == NULL) {
        return false;
    }
    argv[0] = cli;
    argv[1] = library ? "sym" : "sch";
    argv[2] = "upgrade";
    argv[3] = path;
    argv[4] = NULL;
    return true;
}
