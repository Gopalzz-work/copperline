#include <stdio.h>
#include "kicad_adapter.h"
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

typedef struct {
    const char *marker;
    size_t marker_len;
    size_t max_bytes;
    uint64_t hash;
    unsigned long long bytes;
    char head[512];
    size_t head_len;
    char tail[128];
    size_t tail_len;
    bool found;
} ScanState;

typedef struct {
    uint64_t hash;
    unsigned long long bytes;
    bool marker_found;
    char head[512];
    size_t head_len;
} ScanOut;

static const CpTestedBuild tested_builds[] = {
    {"10.0.8", "e432beac2668303194ba2040274f9e5efe773fc0"},
    {"10.0.8", "0000000000000000000000000000000000000000"}
};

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
    return tested_builds[0].version;
}

size_t cp_adapter_tested_build_count(void)
{
    return sizeof tested_builds / sizeof tested_builds[0];
}

const CpTestedBuild *cp_adapter_tested_build(size_t index)
{
    if (index >= cp_adapter_tested_build_count()) {
        return NULL;
    }
    return &tested_builds[index];
}

bool cp_adapter_is_tested_build(const char *version, const char *commit)
{
    if (version == NULL || commit == NULL) {
        return false;
    }
    for (size_t i = 0U; i < cp_adapter_tested_build_count(); ++i) {
        const CpTestedBuild *build = &tested_builds[i];
        if (cp_text_is(version, build->version)
            && cp_hex_equals_ci(commit, build->commit)) {
            return true;
        }
    }
    return false;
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
    if (!cp_text_is(build->version, cp_adapter_tested_version())) {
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
    if (!cp_path_dirname(contents, bin_dir)
        || !cp_path_join(support, contents, "SharedSupport")) {
        return false;
    }
    if (cp_platform_path_kind(support) == CP_FS_DIR) {
        return cp_copy(out, CP_PATH_CAP, support);
    }
    if (cp_path_join(out, contents, "Resources/kicad")
        && cp_platform_path_kind(out) == CP_FS_DIR) {
        return true;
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

static size_t text_length(const char *text, size_t cap)
{
    size_t len = 0U;
    if (text == NULL) {
        return 0U;
    }
    while (len < cap && text[len] != '\0') {
        len++;
    }
    return len;
}

static bool region_matches(const Span *span, size_t at, const char *needle)
{
    size_t i = 0U;
    while (needle[i] != '\0') {
        if (at + i >= span->len || span->data[at + i] != needle[i]) {
            return false;
        }
        i++;
    }
    return true;
}

static bool find_substring(const Span *span, const char *needle)
{
    for (size_t i = 0U; i < span->len; ++i) {
        if (region_matches(span, i, needle)) {
            return true;
        }
    }
    return false;
}

static void scan_head(ScanState *state, const char *chunk, size_t got)
{
    if (state->head_len >= sizeof state->head) {
        return;
    }
    size_t take = sizeof state->head - state->head_len;
    if (take > got) {
        take = got;
    }
    for (size_t i = 0U; i < take; ++i) {
        state->head[state->head_len + i] = chunk[i];
    }
    state->head_len += take;
}

static void scan_marker(ScanState *state, const char *chunk, size_t got)
{
    char window[4096 + 128];
    size_t used = 0U;
    for (size_t i = 0U; i < state->tail_len; ++i) {
        window[used] = state->tail[i];
        used++;
    }
    for (size_t i = 0U; i < got; ++i) {
        window[used] = chunk[i];
        used++;
    }
    Span span = {window, used};
    if (find_substring(&span, state->marker)) {
        state->found = true;
    }
    size_t keep = state->marker_len > 0U ? state->marker_len - 1U : 0U;
    if (keep >= sizeof state->tail) {
        keep = sizeof state->tail - 1U;
    }
    if (keep > used) {
        keep = used;
    }
    for (size_t i = 0U; i < keep; ++i) {
        state->tail[i] = window[used - keep + i];
    }
    state->tail_len = keep;
}

static bool scan_chunk(ScanState *state, const char *chunk, size_t got)
{
    state->bytes += (unsigned long long)got;
    if (state->bytes > (unsigned long long)state->max_bytes) {
        return false;
    }
    scan_head(state, chunk, got);
    cp_hash_fnv1a_update(&state->hash, (const unsigned char *)chunk, got);
    if (state->marker_len > 0U) {
        scan_marker(state, chunk, got);
    }
    return true;
}

static CpLibStatus scan_stream(const char *path, size_t max_bytes,
                               const char *marker, ScanOut *out)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return cp_platform_path_kind(path) == CP_FS_NONE
            ? CP_LIB_MISSING : CP_LIB_UNREADABLE;
    }
    ScanState state = {marker, 0U, max_bytes, out->hash, 0ULL, {0}, 0U,
                       {0}, 0U, false};
    state.marker_len = marker != NULL ? text_length(marker, 64U) : 0U;
    if (state.marker_len >= sizeof state.tail) {
        state.marker_len = 0U;
    }
    char chunk[4096];
    CpLibStatus status = CP_LIB_OK;
    for (;;) {
        size_t got = fread(chunk, 1U, sizeof chunk, file);
        if (got == 0U) {
            break;
        }
        if (!scan_chunk(&state, chunk, got)) {
            status = CP_LIB_LIMIT;
            break;
        }
        if (got < sizeof chunk) {
            break;
        }
    }
    if (status == CP_LIB_OK && ferror(file) != 0) {
        status = CP_LIB_UNREADABLE;
    }
    bool closed = fclose(file) == 0;
    if (status != CP_LIB_OK) {
        return status;
    }
    if (!closed) {
        return CP_LIB_UNREADABLE;
    }
    if (state.bytes == 0U) {
        return CP_LIB_EMPTY;
    }
    out->hash = state.hash;
    out->bytes = state.bytes;
    out->marker_found = state.found;
    out->head_len = state.head_len;
    for (size_t i = 0U; i < state.head_len; ++i) {
        out->head[i] = state.head[i];
    }
    return CP_LIB_OK;
}

static bool starts_with_at(const Span *span, size_t at, const char *word)
{
    size_t i = 0U;
    while (word[i] != '\0') {
        if (at + i >= span->len || span->data[at + i] != word[i]) {
            return false;
        }
        i++;
    }
    return true;
}

static bool parse_version_group(const Span *span, size_t at, unsigned *out)
{
    size_t i = at + 1U;
    while (i < span->len && (span->data[i] == ' ' || span->data[i] == '\t')) {
        i++;
    }
    if (!starts_with_at(span, i, "version")) {
        return false;
    }
    i += 7U;
    if (i >= span->len || (span->data[i] != ' ' && span->data[i] != '\t')) {
        return false;
    }
    while (i < span->len && (span->data[i] == ' ' || span->data[i] == '\t')) {
        i++;
    }
    unsigned value = 0U;
    unsigned digits = 0U;
    while (i < span->len && span->data[i] >= '0' && span->data[i] <= '9') {
        if (digits >= 9U) {
            return false;
        }
        value = value * 10U + (unsigned)(span->data[i] - '0');
        digits++;
        i++;
    }
    if (digits == 0U) {
        return false;
    }
    *out = value;
    return true;
}

static bool parse_sexpr_version(const char *data, size_t len, unsigned *out)
{
    Span span = {data, len};
    for (size_t i = 0U; i < len; ++i) {
        if (data[i] == '(' && parse_version_group(&span, i, out)) {
            return true;
        }
    }
    return false;
}

static bool head_has_root(const ScanOut *out, bool symbols)
{
    Span head = {out->head, out->head_len};
    const char *root = symbols ? "sym_lib_table" : "fp_lib_table";
    for (size_t i = 0U; i < head.len; ++i) {
        if (head.data[i] != ' ' && head.data[i] != '\t' && head.data[i] != '\r'
            && head.data[i] != '\n') {
            return (bool)(head.data[i] == '(' && region_matches(&head, i + 1U, root));
        }
    }
    return false;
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
    CpLibStatus status = scan_stream(table, CP_MAX_TABLE_BYTES, NULL, table_out);
    report->status = status;
    if (status != CP_LIB_OK) {
        return status;
    }
    if (!head_has_root(table_out, symbols)
        || !parse_sexpr_version(table_out->head, table_out->head_len,
                                &report->table_format)) {
        report->status = CP_LIB_FORMAT;
        return report->status;
    }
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
    sample_out->hash = initial_hash;
    const char *marker = symbols ? "(symbol \"R\"" : "(footprint \"R_0603_1608Metric\"";
    CpLibStatus status = scan_stream(sample, CP_MAX_SAMPLE_BYTES, marker, sample_out);
    report->status = status;
    if (status != CP_LIB_OK) {
        return status;
    }
    report->sample_bytes = sample_out->bytes;
    report->sample_found = sample_out->marker_found;
    if (!parse_sexpr_version(sample_out->head, sample_out->head_len,
                             &report->sample_format)) {
        report->status = CP_LIB_FORMAT;
        return report->status;
    }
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
    ScanOut table_out = {14695981039346656037ULL, 0ULL, false, {0}, 0U};
    CpLibStatus table_status = check_table(share, symbols, report, &table_out);
    if (table_status != CP_LIB_OK) {
        return;
    }
    ScanOut sample_out = {table_out.hash, 0ULL, false, {0}, 0U};
    if (check_sample(share, symbols, report, table_out.hash, &sample_out) != CP_LIB_OK) {
        return;
    }
}
