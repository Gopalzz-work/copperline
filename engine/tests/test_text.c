#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "../src/cp_limits.h"
#include "../src/json_parse.h"
#include "../src/platform/platform.h"
#include "../src/sexpr.h"
#include "../src/status.h"
#include "../src/text.h"

enum { GUARD_BYTES = 16 };

typedef struct {
    unsigned char before[GUARD_BYTES];
    char out[CP_PATH_CAP];
    unsigned char after[GUARD_BYTES];
} GuardedPath;

typedef struct {
    char ref_ok[CP_TEXT_CAP];
    char ref_over[CP_TEXT_CAP + 1U];
    char value_ok[CP_TEXT_CAP];
    char value_over[CP_TEXT_CAP + 1U];
    char lib_ok[CP_SHEET_ID_CAP];
    char lib_over[CP_SHEET_ID_CAP + 1U];
    char footprint_ok[CP_FOOTPRINT_CAP];
    char footprint_over[CP_FOOTPRINT_CAP + 1U];
    char path_ok[CP_INSTANCE_CAP];
    char path_over[CP_INSTANCE_CAP + 1U];
    char sheet_ok[CP_SHEET_FILE_CAP];
    char sheet_over[CP_SHEET_FILE_CAP + 1U];
} FieldBuffers;

static void fill_bytes(void *dst, size_t len, unsigned char value) // NOLINT(bugprone-easily-swappable-parameters)
{
    unsigned char *bytes = dst;
    for (size_t i = 0U; i < len; ++i) {
        bytes[i] = value;
    }
}

static void copy_prefix(char *dst, const char *prefix, size_t len)
{
    for (size_t i = 0U; i < len; ++i) {
        dst[i] = prefix[i];
    }
}

static int fail_text(const char *label, const char *what)
{
    if (fputs("FAIL ", stderr) == EOF || fputs(label, stderr) == EOF
        || fputs(": ", stderr) == EOF || fputs(what, stderr) == EOF
        || fputc('\n', stderr) == EOF) {
        return 1;
    }
    return 1;
}

static int fail_status(const char *label, CpSexprStatus expected,
                       CpSexprStatus got)
{
    char detail[128] = {0};
    CpText text;
    cp_text_init(&text, detail, sizeof detail);
    cp_text_add(&text, "expected status ");
    cp_text_uint(&text, (unsigned long long)expected);
    cp_text_add(&text, ", got ");
    cp_text_uint(&text, (unsigned long long)got);
    if (text.failed) {
        return fail_text(label, "status mismatch");
    }
    return fail_text(label, detail);
}

static int guard_intact(const GuardedPath *guarded)
{
    for (size_t i = 0U; i < GUARD_BYTES; ++i) {
        if (guarded->before[i] != 0xA5U || guarded->after[i] != 0x5AU) {
            return 0;
        }
    }
    return 1;
}

static void guard_prepare(GuardedPath *guarded)
{
    fill_bytes(guarded->before, sizeof guarded->before, 0xA5U);
    fill_bytes(guarded->out, sizeof guarded->out, 0xCCU);
    fill_bytes(guarded->after, sizeof guarded->after, 0x5AU);
}

static void fill_base(char *base, size_t length, char value, int trailing_slash) // NOLINT(bugprone-easily-swappable-parameters)
{
    for (size_t i = 0U; i < length; ++i) {
        base[i] = value;
    }
    if (trailing_slash != 0 && length > 0U) {
        base[length - 1U] = '/';
    }
    base[length] = '\0';
}

static int expect_false(const char *base, const char *name, const char *label) // NOLINT(bugprone-easily-swappable-parameters)
{
    GuardedPath guarded;
    guard_prepare(&guarded);
    if (cp_path_join(guarded.out, base, name)) {
        return fail_text(label, "expected false");
    }
    if (!guard_intact(&guarded)) {
        return fail_text(label, "guard bytes changed");
    }
    return 0;
}

static int expect_true(const char *base, const char *name, const char *expected, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *label)
{
    GuardedPath guarded;
    guard_prepare(&guarded);
    if (!cp_path_join(guarded.out, base, name)) {
        return fail_text(label, "expected true");
    }
    if (!guard_intact(&guarded)) {
        return fail_text(label, "guard bytes changed");
    }
    if (strcmp(guarded.out, expected) != 0) {
        return fail_text(label, "unexpected result");
    }
    return 0;
}

static int build_symbol_text(char *out, size_t cap, const char *lib_id,
                             const char *reference, const char *value,
                             const char *footprint, const char *inst_path)
{
    CpText text;
    cp_text_init(&text, out, cap);
    cp_text_add(&text, "(kicad_sch (version 20260306) (uuid \"11111111-1111-4111-8111-111111111111\")\n");
    cp_text_add(&text, "(symbol (lib_id \"");
    cp_text_add(&text, lib_id);
    cp_text_add(&text, "\") (property \"Reference\" \"");
    cp_text_add(&text, reference);
    cp_text_add(&text, "\") (property \"Value\" \"");
    cp_text_add(&text, value);
    cp_text_add(&text, "\") (property \"Footprint\" \"");
    cp_text_add(&text, footprint);
    cp_text_add(&text, "\") (uuid \"aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaaa\")");
    if (inst_path != NULL) {
        cp_text_add(&text, " (instances (project \"p\" (path \"");
        cp_text_add(&text, inst_path);
        cp_text_add(&text, "\" (reference \"R1\") (unit 1))))");
    }
    cp_text_add(&text, ")\n)\n");
    return text.failed ? 1 : 0;
}

static int build_sheet_text(char *out, size_t cap, const char *sheet_file)
{
    CpText text;
    cp_text_init(&text, out, cap);
    cp_text_add(&text, "(kicad_sch (version 20260306) (uuid \"11111111-1111-4111-8111-111111111111\")\n");
    cp_text_add(&text, "(sheet (uuid \"22222222-2222-4222-8222-222222222222\")");
    cp_text_add(&text, " (property \"Sheetname\" \"Power\") (property \"Sheetfile\" \"");
    cp_text_add(&text, sheet_file);
    cp_text_add(&text, "\"))\n)\n");
    return text.failed ? 1 : 0;
}

static int parse_symbol_fields(const char *lib_id, const char *reference,
                               const char *value, const char *footprint,
                               const char *inst_path, CpSexprStatus expected,
                               const char *label)
{
    char text[4096];
    ParsedChildSheet children[2];
    ParsedPart parts[2];
    ParsedLabel labels[2];
    SheetParseResult result;
    fill_bytes(&result, sizeof result, 0U);
    result.children = children;
    result.child_cap = 2U;
    result.parts = parts;
    result.part_cap = 2U;
    result.labels = labels;
    result.label_cap = 2U;
    if (build_symbol_text(text, sizeof text, lib_id, reference, value,
                          footprint, inst_path) != 0) {
        return fail_text(label, "fixture text too long");
    }
    size_t len = strlen(text);
    CpSexprStatus status = cp_sheet_parse(text, len,
        "/11111111-1111-4111-8111-111111111111", &result);
    if (status != expected) {
        return fail_status(label, expected, status);
    }
    if (expected == CP_SEXPR_OK) {
        if (result.part_count != 1U) {
            return fail_text(label, "expected one part");
        }
        if (strcmp(result.parts[0].reference, reference) != 0
            || strcmp(result.parts[0].value, value) != 0
            || strcmp(result.parts[0].library_id, lib_id) != 0
            || strcmp(result.parts[0].footprint, footprint) != 0) {
            return fail_text(label, "parsed fields differ");
        }
    }
    return 0;
}

static int parse_sheet_file(const char *sheet_file, CpSexprStatus expected,
                            const char *label)
{
    char text[2048];
    ParsedChildSheet children[2];
    ParsedPart parts[2];
    ParsedLabel labels[2];
    SheetParseResult result;
    fill_bytes(&result, sizeof result, 0U);
    result.children = children;
    result.child_cap = 2U;
    result.parts = parts;
    result.part_cap = 2U;
    result.labels = labels;
    result.label_cap = 2U;
    if (build_sheet_text(text, sizeof text, sheet_file) != 0) {
        return fail_text(label, "fixture text too long");
    }
    size_t len = strlen(text);
    CpSexprStatus status = cp_sheet_parse(text, len,
        "/11111111-1111-4111-8111-111111111111", &result);
    if (status != expected) {
        return fail_status(label, expected, status);
    }
    if (expected == CP_SEXPR_OK) {
        if (result.child_count != 1U
            || strcmp(result.children[0].file, sheet_file) != 0) {
            return fail_text(label, "parsed sheet file differs");
        }
    }
    return 0;
}

static void init_field_buffers(FieldBuffers *buffers)
{
    fill_bytes(buffers->ref_ok, sizeof buffers->ref_ok - 1U, (unsigned char)'R');
    buffers->ref_ok[sizeof buffers->ref_ok - 1U] = '\0';
    fill_bytes(buffers->ref_over, sizeof buffers->ref_over - 1U, (unsigned char)'R');
    buffers->ref_over[sizeof buffers->ref_over - 1U] = '\0';
    fill_bytes(buffers->value_ok, sizeof buffers->value_ok - 1U, (unsigned char)'V');
    buffers->value_ok[sizeof buffers->value_ok - 1U] = '\0';
    fill_bytes(buffers->value_over, sizeof buffers->value_over - 1U, (unsigned char)'V');
    buffers->value_over[sizeof buffers->value_over - 1U] = '\0';
    copy_prefix(buffers->lib_ok, "Device:", 7U);
    fill_bytes(buffers->lib_ok + 7U, sizeof buffers->lib_ok - 8U, (unsigned char)'L');
    buffers->lib_ok[sizeof buffers->lib_ok - 1U] = '\0';
    copy_prefix(buffers->lib_over, "Device:", 7U);
    fill_bytes(buffers->lib_over + 7U, sizeof buffers->lib_over - 8U, (unsigned char)'L');
    buffers->lib_over[sizeof buffers->lib_over - 1U] = '\0';
    fill_bytes(buffers->footprint_ok, sizeof buffers->footprint_ok - 1U,
               (unsigned char)'F');
    buffers->footprint_ok[sizeof buffers->footprint_ok - 1U] = '\0';
    fill_bytes(buffers->footprint_over, sizeof buffers->footprint_over - 1U,
               (unsigned char)'F');
    buffers->footprint_over[sizeof buffers->footprint_over - 1U] = '\0';
    buffers->path_ok[0] = '/';
    fill_bytes(buffers->path_ok + 1U, sizeof buffers->path_ok - 2U,
               (unsigned char)'P');
    buffers->path_ok[sizeof buffers->path_ok - 1U] = '\0';
    buffers->path_over[0] = '/';
    fill_bytes(buffers->path_over + 1U, sizeof buffers->path_over - 2U,
               (unsigned char)'P');
    buffers->path_over[sizeof buffers->path_over - 1U] = '\0';
    fill_bytes(buffers->sheet_ok, sizeof buffers->sheet_ok - 1U, (unsigned char)'S');
    buffers->sheet_ok[sizeof buffers->sheet_ok - 1U] = '\0';
    fill_bytes(buffers->sheet_over, sizeof buffers->sheet_over - 1U,
               (unsigned char)'S');
    buffers->sheet_over[sizeof buffers->sheet_over - 1U] = '\0';
}

static int run_accept_tests(const FieldBuffers *b)
{
    int failures = 0;
    failures += parse_symbol_fields("Device:R", b->ref_ok, "1k", "FP", NULL,
        CP_SEXPR_OK, "reference at max");
    failures += parse_symbol_fields("Device:R", "R1", b->value_ok, "FP", NULL,
        CP_SEXPR_OK, "value at max");
    failures += parse_symbol_fields(b->lib_ok, "R1", "1k", "FP", NULL,
        CP_SEXPR_OK, "lib_id at max");
    failures += parse_symbol_fields("Device:R", "R1", "1k", b->footprint_ok, NULL,
        CP_SEXPR_OK, "footprint at max");
    failures += parse_symbol_fields("Device:R", "R1", "1k", "FP", b->path_ok,
        CP_SEXPR_OK, "instance path at max");
    failures += parse_sheet_file(b->sheet_ok, CP_SEXPR_OK, "sheet file at max");
    return failures;
}

static int run_over_tests(const FieldBuffers *b)
{
    int failures = 0;
    failures += parse_symbol_fields("Device:R", b->ref_over, "1k", "FP", NULL,
        CP_SEXPR_LIMIT, "reference over max");
    failures += parse_symbol_fields("Device:R", "R1", b->value_over, "FP", NULL,
        CP_SEXPR_LIMIT, "value over max");
    failures += parse_symbol_fields(b->lib_over, "R1", "1k", "FP", NULL,
        CP_SEXPR_LIMIT, "lib_id over max");
    failures += parse_symbol_fields("Device:R", "R1", "1k", b->footprint_over, NULL,
        CP_SEXPR_LIMIT, "footprint over max");
    failures += parse_symbol_fields("Device:R", "R1", "1k", "FP", b->path_over,
        CP_SEXPR_LIMIT, "instance path over max");
    failures += parse_sheet_file(b->sheet_over, CP_SEXPR_LIMIT, "sheet file over max");
    failures += parse_symbol_fields("Device:R", "R\x7f", "1k", "FP", NULL,
        CP_SEXPR_FIELD, "invalid field character");
    failures += parse_symbol_fields("Device:R", "R\x80", "1k", "FP", NULL,
        CP_SEXPR_MALFORMED, "invalid utf8 field");
    return failures;
}

static int run_sexpr_field_tests(void)
{
    FieldBuffers buffers;
    init_field_buffers(&buffers);
    return run_accept_tests(&buffers) + run_over_tests(&buffers);
}

static int expect_basename(const char *path, CpPathNameResult expected,
                           const char *expected_name, const char *label) // NOLINT(bugprone-easily-swappable-parameters)
{
    char out[CP_NAME_CAP];
    fill_bytes(out, sizeof out, 0xCCU);
    if (cp_path_basename(out, path) != expected) {
        return fail_text(label, "basename result differs");
    }
    if (expected == CP_PATH_NAME_OK
        && (expected_name == NULL || strcmp(out, expected_name) != 0)) {
        return fail_text(label, "basename text differs");
    }
    return 0;
}

static int check_split_path(const char *path, bool expected,
                            const char *expected_parent,
                            const char *expected_base, const char *label) // NOLINT(bugprone-easily-swappable-parameters)
{
    char parent[CP_PATH_CAP];
    char base[CP_NAME_CAP];
    fill_bytes(parent, sizeof parent, 0xCCU);
    fill_bytes(base, sizeof base, 0xCCU);
    bool ok = cp_path_split_parent(parent, base, path);
    if (ok != expected) {
        return fail_text(label, "split result differs");
    }
    if (ok && (strcmp(parent, expected_parent) != 0
               || strcmp(base, expected_base) != 0)) {
        return fail_text(label, "split parent or base differs");
    }
    return 0;
}

static int run_path_split_tests(void)
{
    int failures = 0;
    failures += check_split_path("/out", true, "/", "out",
                                 "POSIX root destination");
    failures += check_split_path("/tmp/out", true, "/tmp", "out",
                                 "POSIX nested destination");
    if (cp_platform_is_path_separator('\\')) {
        failures += check_split_path("C:\\backup", true, "C:\\", "backup",
                                     "drive root backslash destination");
        failures += check_split_path("C:/backup", true, "C:/", "backup",
                                     "drive root slash destination");
        failures += check_split_path("c:\\backup", true, "c:\\", "backup",
                                     "lower drive root destination");
        failures += check_split_path("C:\\work\\backup", true, "C:\\work", "backup",
                                     "drive nested destination");
        failures += check_split_path("\\\\?\\C:\\backup", true,
                                     "\\\\?\\C:\\", "backup",
                                     "extended drive root destination");
        failures += check_split_path("\\\\server\\share\\backup", true,
                                     "\\\\server\\share", "backup",
                                     "UNC share destination");
        failures += check_split_path("\\\\server\\share\\dir\\backup", true,
                                     "\\\\server\\share\\dir", "backup",
                                     "UNC nested destination");
        failures += check_split_path("//server/share/backup", true,
                                     "//server/share", "backup",
                                     "slash UNC destination");
        failures += check_split_path("\\backup", true, "\\", "backup",
                                     "current drive root destination");
    } else {
        failures += check_split_path("/tmp/a\\b", false, NULL, NULL,
                                     "POSIX backslash final component");
        failures += check_split_path("C:\\backup", false, NULL, NULL,
                                     "POSIX backslash is not a separator");
        failures += check_split_path("\\backup", false, NULL, NULL,
                                     "POSIX leading backslash is a file name");
    }
    failures += check_split_path("/tmp/a\\b\\", false, NULL, NULL,
                                 "trailing separator destination");
    failures += check_split_path("backup", false, NULL, NULL,
                                 "relative destination without parent");
    failures += check_split_path("/tmp/..", false, NULL, NULL,
                                 "traversal base");
    return failures;
}

enum { AREA_BYTES = 1048579 };

typedef struct {
    unsigned char before[GUARD_BYTES];
    unsigned char bytes[AREA_BYTES];
    unsigned char after[GUARD_BYTES];
} GuardedArea;

static unsigned char pattern(size_t index)
{
    return (unsigned char)(index % 251U + 1U);
}

static int expect_same_byte(unsigned char expected, unsigned char got, // NOLINT(bugprone-easily-swappable-parameters)
                            const char *label, const char *what)
{
    return expected == got ? 0 : fail_text(label, what);
}

/* The first size bytes have the new value, and all other bytes the old one. */
static int expect_area(const GuardedArea *area, size_t size, bool copied,
                       const char *label)
{
    for (size_t i = 0U; i < (size_t)GUARD_BYTES; ++i) {
        if (area->before[i] != 0xA5U || area->after[i] != 0xA5U) {
            return fail_text(label, "a byte before or after the area changed");
        }
    }
    for (size_t i = 0U; i < (size_t)AREA_BYTES; ++i) {
        const unsigned char changed = copied ? pattern(i) : 0U;
        if (expect_same_byte(i < size ? changed : 0xA5U, area->bytes[i], label,
                             "wrong byte in the area") != 0) {
            return 1;
        }
    }
    return 0;
}

static int run_byte_area_tests(void)
{
    static GuardedArea area;
    static unsigned char from[AREA_BYTES];
    const size_t sizes[] = {0U, 1U, 4095U, 4096U, (size_t)AREA_BYTES};
    int failures = 0;
    for (size_t i = 0U; i < (size_t)AREA_BYTES; ++i) {
        from[i] = pattern(i);
    }
    for (size_t i = 0U; i < sizeof sizes / sizeof sizes[0]; ++i) {
        fill_bytes(&area, sizeof area, 0xA5U);
        cp_zero_bytes(area.bytes, sizes[i]);
        failures += expect_area(&area, sizes[i], false, "cp_zero_bytes");
        fill_bytes(&area, sizeof area, 0xA5U);
        cp_copy_bytes(area.bytes, from, sizes[i]);
        failures += expect_area(&area, sizes[i], true, "cp_copy_bytes");
    }
    /* Without an object, nothing changes, also with a size. */
    fill_bytes(&area, sizeof area, 0xA5U);
    cp_zero_bytes(NULL, 0U);
    cp_zero_bytes(NULL, sizeof area.bytes);
    cp_copy_bytes(NULL, from, 0U);
    cp_copy_bytes(NULL, from, sizeof from);
    cp_copy_bytes(area.bytes, NULL, 0U);
    cp_copy_bytes(area.bytes, NULL, sizeof area.bytes);
    cp_copy_bytes(NULL, NULL, sizeof area.bytes);
    failures += expect_area(&area, 0U, true, "no object");
    for (size_t i = 0U; i < (size_t)AREA_BYTES; ++i) {
        if (from[i] != pattern(i)) {
            return failures + fail_text("cp_copy_bytes", "the source changed");
        }
    }
    return failures;
}

static int run_basename_tests(void)
{
    char path[CP_PATH_CAP];
    char expected[CP_NAME_CAP];
    int failures = 0;
    for (size_t i = 0U; i < 127U; ++i) {
        path[1U + i] = 'b';
        expected[i] = 'b';
    }
    path[0] = '/';
    path[128] = '\0';
    expected[127] = '\0';
    failures += expect_basename(path, CP_PATH_NAME_OK, expected,
                                "basename 127 bytes accepted");
    path[1U + 127U] = 'c';
    path[129] = '\0';
    failures += expect_basename(path, CP_PATH_NAME_LIMIT, NULL,
                                "basename 128 bytes over limit");
    failures += expect_basename("/", CP_PATH_NAME_INVALID, NULL,
                                "root path has no basename");
    failures += expect_basename("", CP_PATH_NAME_INVALID, NULL,
                                "empty path basename");
    failures += expect_basename("name", CP_PATH_NAME_OK, "name",
                                "relative basename accepted");
    return failures;
}

static int check_cond(int value, const char *label, const char *what)
{
    if (value == 0) {
        return fail_text(label, what);
    }
    return 0;
}

static int json_parse_run(const char *text, CpJsonSchema schema, JsonFacts *facts,
                          bool expected, const char *label)
{
    bool ok = cp_json_parse(text, strlen(text), schema, facts);
    return check_cond(ok == expected, label, "parse result differs");
}

static int run_json_utf8_tests(void)
{
    const char *label = "json utf8 ignored strings";
    JsonFacts facts;
    int failures = 0;
    failures += json_parse_run(
        "{\"meta\":{\"version\":2},\"note\":\"\xC3\xA9\"}",
        CP_JSON_PROJECT, &facts, true, label);
    failures += check_cond(facts.has_project_version && facts.project_version == 2U
        && !facts.invalid, label, "valid utf8 ignored field rejected");
    failures += json_parse_run(
        "{\"meta\":{\"version\":2},\"note\":\"\xFF\"}",
        CP_JSON_PROJECT, &facts, false, label);
    failures += json_parse_run(
        "{\"schema\":\"copperline.toolchain.v1\",\"adapter\":\"kicad\","
        "\"profile_id\":\"kicad-10\",\"build\":{\"version\":\"10.0.8\","
        "\"commit\":\"e432beac2668303194ba2040274f9e5efe773fc0\"},"
        "\"libraries\":{\"symbols\":{\"fingerprint\":"
        "\"fnv1a64:017782bc0b8fe57c\"},\"footprints\":{\"fingerprint\":"
        "\"fnv1a64:ac4e8c6b11d70a54\"}},\"note\":\"\xC3\xA9\"}",
        CP_JSON_PROFILE, &facts, true, "profile utf8 ignored string");
    failures += check_cond(facts.has_schema && !facts.invalid,
        "profile utf8 ignored string", "valid profile utf8 rejected");
    failures += json_parse_run(
        "{\"schema\":\"copperline.toolchain.v1\",\"note\":\"\xFF\"}",
        CP_JSON_PROFILE, &facts, false, "profile invalid utf8 ignored string");
    failures += check_cond(cp_utf8_valid("a\xC3\xA9", 3U)
        && !cp_utf8_valid("a\xFF", 2U) && !cp_utf8_valid("\xED\xA0\x80", 3U)
        && !cp_utf8_valid("\xC0\xAF", 2U)
        && cp_utf8_valid("\xE0\xA0\x80", 3U)
        && !cp_utf8_valid("\xE0\x9F\xBF", 3U)
        && cp_utf8_valid("\xF0\x90\x80\x80", 4U)
        && !cp_utf8_valid("\xF0\x8F\xBF\xBF", 4U)
        && cp_utf8_valid("\xF4\x8F\xBF\xBF", 4U)
        && !cp_utf8_valid("\xF4\x90\x80\x80", 4U),
        "utf8 validator", "utf8 validator boundary differs");
    return failures;
}

static int build_profile_with_extra(char *out, size_t cap, const char *extra)
{
    CpText text;
    cp_text_init(&text, out, cap);
    cp_text_add(&text,
        "{\"schema\":\"copperline.toolchain.v1\",\"adapter\":\"kicad\","
        "\"profile_id\":\"kicad-10\",\"build\":{\"version\":\"10.0.8\","
        "\"commit\":\"e432beac2668303194ba2040274f9e5efe773fc0\"},"
        "\"libraries\":{\"symbols\":{\"fingerprint\":"
        "\"fnv1a64:017782bc0b8fe57c\"},\"footprints\":{\"fingerprint\":"
        "\"fnv1a64:ac4e8c6b11d70a54\"}}");
    cp_text_add(&text, extra);
    cp_text_char(&text, '}');
    return text.failed ? fail_text("profile fixture", "text overflow") : 0;
}

static int run_json_key_tests(void)
{
    const char *label = "json key boundaries";
    JsonFacts facts;
    int failures = json_parse_run("{\"meta\":{\"version\":1}}",
        CP_JSON_PROJECT, &facts, true, label);
    failures += check_cond(facts.has_project_version && !facts.invalid, label,
                           "nested version rejected");
    failures += json_parse_run("{\"meta.version\":1}", CP_JSON_PROJECT,
                               &facts, true, label);
    failures += check_cond(!facts.has_project_version, label,
                           "dotted key matched meta.version");
    failures += json_parse_run("{\"meta\":{\"version\":3},\"schema\":123,"
        "\"adapter\":true,\"build\":{\"version\":false},\"libraries\":[]}",
        CP_JSON_PROJECT, &facts, true, "project schema isolation");
    failures += check_cond(facts.has_project_version && !facts.invalid
        && !facts.duplicate, "project schema isolation",
        "profile fields changed project validation");
    char profile[1024] = {0};
    failures += build_profile_with_extra(profile, sizeof profile,
        ",\"meta\":{\"version\":\"note\"},\"extra\":1");
    failures += json_parse_run(profile, CP_JSON_PROFILE, &facts, true,
                               "profile schema isolation");
    failures += check_cond(facts.has_build_version && !facts.invalid
        && !facts.duplicate, "profile schema isolation",
        "unknown profile fields changed validation");
    failures += build_profile_with_extra(profile, sizeof profile,
        ",\"extra\":1,\"extra\":2");
    failures += json_parse_run(profile, CP_JSON_PROFILE, &facts, true,
                               "profile unknown duplicate");
    failures += check_cond(!facts.duplicate, "profile unknown duplicate",
                           "unknown duplicate key rejected");
    failures += json_parse_run("{\"meta.version\":\"x\","
        "\"libraries.symbols.fingerprint\":\"y\"}", CP_JSON_PROFILE,
        &facts, true, "profile dotted substitute");
    failures += check_cond(!facts.has_symbols_fp && !facts.has_build_version,
        "profile dotted substitute", "dotted key matched nested field");
    return failures;
}

static int run_json_duplicate_tests(void)
{
    const char *label = "json duplicate queried keys";
    static const char *const duplicates[] = {
        "{\"meta\":{\"version\":1,\"version\":null}}",
        "{\"meta\":{\"version\":1,\"version\":2}}",
        "{\"meta\":{\"version\":1,\"version\":\"2\"}}",
        "{\"meta\":{\"version\":1,\"version\":true}}",
        "{\"meta\":{\"version\":1,\"version\":{}}}",
        "{\"meta\":{\"version\":1,\"version\":[]}}",
        "{\"meta\":{\"version\":1},\"meta\":{}}"
    };
    JsonFacts facts;
    int failures = 0;
    for (size_t i = 0U; i < sizeof duplicates / sizeof duplicates[0]; ++i) {
        failures += json_parse_run(duplicates[i], CP_JSON_PROJECT, &facts,
                                   true, label);
        failures += check_cond((int)facts.duplicate, label,
                               "duplicate value type missed");
    }
    failures += json_parse_run("{\"meta\":{\"version\":1,\"note\":1,"
        "\"note\":2}}", CP_JSON_PROJECT, &facts, true, label);
    failures += check_cond(!facts.duplicate, label,
                           "unknown duplicate key rejected");
    char profile[1024] = {0};
    failures += build_profile_with_extra(profile, sizeof profile,
                                         ",\"build\":{}");
    failures += json_parse_run(profile, CP_JSON_PROFILE, &facts, true, label);
    failures += check_cond((int)facts.duplicate, label,
                           "duplicate container key missed");
    failures += json_parse_run("{\"meta\":{\"version\":{}}}",
        CP_JSON_PROJECT, &facts, true, "json leaf container");
    failures += check_cond(facts.invalid && !facts.has_project_version,
        "json leaf container", "container leaf was accepted");
    failures += json_parse_run("{\"meta\":{\"version\":null}}",
        CP_JSON_PROJECT, &facts, true, "json leaf null");
    failures += check_cond((int)facts.invalid, "json leaf null",
                           "null leaf was accepted");
    return failures;
}

static int parse_raw_sheet(const char *text, CpSexprStatus expected,
                           const char *label)
{
    ParsedChildSheet children[2];
    ParsedPart parts[2];
    ParsedLabel labels[4];
    SheetParseResult result;
    fill_bytes(&result, sizeof result, 0U);
    result.children = children;
    result.child_cap = 2U;
    result.parts = parts;
    result.part_cap = 2U;
    result.labels = labels;
    result.label_cap = 4U;
    CpSexprStatus status = cp_sheet_parse(text, strlen(text),
        "/11111111-1111-4111-8111-111111111111", &result);
    if (status != expected) {
        return fail_status(label, expected, status);
    }
    return 0;
}

static int run_sexpr_semantics_tests(void)
{
    int failures = 0;
    failures += parse_raw_sheet(
        "(kicad_sch (version 20260306) "
        "(uuid \"11111111-1111-4111-8111-111111111111\") "
        "(note \"\xC3\xA9\"))", CP_SEXPR_OK, "sexpr valid utf8 ignored");
    failures += parse_raw_sheet(
        "(kicad_sch (version 20260306) "
        "(uuid \"11111111-1111-4111-8111-111111111111\") "
        "(note \"\xFF\"))", CP_SEXPR_MALFORMED, "sexpr invalid utf8 ignored");
    failures += parse_raw_sheet(
        "(kicad_sch (version 20260306) "
        "(uuid \"11111111-1111-4111-8111-111111111111\") "
        "(uuid \"22222222-2222-4222-8222-222222222222\"))",
        CP_SEXPR_MALFORMED, "sexpr duplicate root uuid");
    return failures;
}

static int parse_connections(const char *items, SheetParseResult *result,
                             const char *label)
{
    ParsedChildSheet children[1];
    ParsedPart parts[1];
    ParsedLabel labels[1];
    char text[2048];
    CpText t;
    cp_text_init(&t, text, sizeof text);
    cp_text_add(&t, "(kicad_sch (version 20260306) "
        "(uuid \"11111111-1111-4111-8111-111111111111\")");
    cp_text_add(&t, items);
    cp_text_add(&t, ")");
    /* The parser must not add to values from an earlier call. */
    fill_bytes(result, sizeof *result, 0xA5U);
    result->version = 0U;
    result->uuid[0] = '\0';
    result->children = children;
    result->child_count = 0U;
    result->child_cap = 1U;
    result->parts = parts;
    result->part_count = 0U;
    result->part_cap = 1U;
    result->labels = labels;
    result->label_count = 0U;
    result->label_cap = 1U;
    CpSexprStatus status = t.failed ? CP_SEXPR_LIMIT
        : cp_sheet_parse(text, t.len, "/1", result);
    return status == CP_SEXPR_OK ? 0 : fail_status(label, CP_SEXPR_OK, status);
}

/* Equal connections give one hash for each order and each number form. A
 * changed position, identity, kind or count gives another one. */
static int run_connection_tests(void)
{
    static const char *const same[] = {
        "(wire (pts (xy 1.27 -2.54) (xy 10 0)) (stroke (width 0)) (uuid \"a\"))"
        "(junction (at 10 0) (diameter 0) (uuid \"b\"))",
        "(junction (at 10.0 0.00) (diameter 1) (uuid \"b\"))"
        "(wire (pts (xy 1.2700 -2.540) (xy 010 -0)) (uuid \"a\"))",
        "(wire (pts (xy 1.27004 -2.54001) (xy 9.99996 0)) (uuid a))"
        "(junction (at 10 0) (uuid b))"
    };
    static const char *const other[] = {
        "",
        "(wire (pts (xy 1.27 -2.54) (xy 10 0)) (uuid \"a\"))",
        "(wire (pts (xy 1.27 2.54) (xy 10 0)) (uuid \"a\"))"
        "(junction (at 10 0) (uuid \"b\"))",
        "(wire (pts (xy 1.2701 -2.54) (xy 10 0)) (uuid \"a\"))"
        "(junction (at 10 0) (uuid \"b\"))",
        "(wire (pts (xy 1.27 -2.54) (xy 10 0)) (uuid \"c\"))"
        "(junction (at 10 0) (uuid \"b\"))",
        "(bus (pts (xy 1.27 -2.54) (xy 10 0)) (uuid \"a\"))"
        "(junction (at 10 0) (uuid \"b\"))",
        "(wire (pts (xy 1.27 -2.54) (xy 10 0)) (uuid \"a\"))"
        "(no_connect (at 10 0) (uuid \"b\"))",
        "(wire (pts (xy 1.27 -2.54) (xy 10 0)) (uuid \"a\"))"
        "(bus_entry (at 10 0) (size 2.54 2.54) (uuid \"b\"))",
        "(wire (pts (xy 1.27 -2.54) (xy 1x 0)) (uuid \"a\"))"
        "(junction (at 10 0) (uuid \"b\"))",
        "(wire (pts (xy 1.27 -2.54) (xy 10000000000000000000 0)) (uuid \"a\"))"
        "(junction (at 10 0) (uuid \"b\"))",
        "(wire (pts (xy 1.27 -2.54) (xy 10 0)) (uuid \"a\"))"
        "(junction (at 10 0) (uuid \"b\"))(junction (at 10 0) (uuid \"b\"))"
    };
    SheetParseResult first;
    int failures = parse_connections(same[0], &first, "connections");
    uint64_t hash = first.connection_hash;
    failures += check_cond(first.connection_count == 2U, "connections",
                           "item count differs");
    for (size_t i = 1U; i < sizeof same / sizeof same[0]; ++i) {
        SheetParseResult result;
        failures += parse_connections(same[i], &result, same[i]);
        failures += check_cond(result.connection_hash == hash
            && result.connection_count == 2U, same[i], "equal items differ");
    }
    for (size_t i = 0U; i < sizeof other / sizeof other[0]; ++i) {
        SheetParseResult result;
        failures += parse_connections(other[i], &result, other[i]);
        failures += check_cond(result.connection_hash != hash, other[i],
                               "a changed item is not seen");
    }
    failures += parse_raw_sheet(
        "(kicad_sch (version 20260306) "
        "(uuid \"11111111-1111-4111-8111-111111111111\") (wire (pts (xy 1 1)",
        CP_SEXPR_MALFORMED, "connection without an end");
    return failures;
}

static int check_power_result(const char *text, const char *label) // NOLINT(bugprone-easily-swappable-parameters)
{
    ParsedChildSheet children[2];
    ParsedPart parts[4];
    ParsedLabel labels[4];
    SheetParseResult result;
    fill_bytes(&result, sizeof result, 0U);
    result.children = children;
    result.child_cap = 2U;
    result.parts = parts;
    result.part_cap = 4U;
    result.labels = labels;
    result.label_cap = 4U;
    CpSexprStatus status = cp_sheet_parse(text, strlen(text),
        "/11111111-1111-4111-8111-111111111111", &result);
    if (status != CP_SEXPR_OK) {
        return fail_status(label, CP_SEXPR_OK, status);
    }
    int failures = 0;
    failures += check_cond(result.part_count == 1U
        && strcmp(result.parts[0].reference, "U1") == 0, label,
        "IC with power pins was misclassified");
    failures += check_cond(result.label_count == 2U
        && strcmp(result.labels[0].name, "GND") == 0
        && strcmp(result.labels[1].name, "+3V3") == 0
        && result.labels[0].kind == CP_LABEL_POWER
        && result.labels[1].kind == CP_LABEL_POWER, label,
        "power net labels differ");
    return failures;
}

static int run_power_semantics_test(void)
{
    const char *label = "power symbol semantics";
    const char *defs =
        "(lib_symbols "
        "(symbol \"power:GND\" (power) (symbol \"GND_1_1\" "
        "(pin power_in line (at 0 0 270) (length 0) (name \"GND\") "
        "(number \"1\")))) "
        "(symbol \"power:PWR_FLAG\" (power) (symbol \"PWR_FLAG_1_1\" "
        "(pin power_out line (at 0 0 90) (length 0) (name \"pwr\") "
        "(number \"1\")))) "
        "(symbol \"Custom:+3V3\" (power) (symbol \"+3V3_1_1\" "
        "(pin power_in line (at 0 0 90) (length 0) (name \"+3V3\") "
        "(number \"1\")))) "
        "(symbol \"Device:IC\" (pin power_in line) (pin passive line)))";
    const char *gnd =
        "(symbol (lib_id \"power:GND\") (property \"Reference\" \"#PWR01\") "
        "(property \"Value\" \"GND\") (uuid \"a1\"))";
    const char *rest =
        "(symbol (lib_id \"power:PWR_FLAG\") (property \"Reference\" \"#FLG01\") "
        "(property \"Value\" \"PWR_FLAG\") (uuid \"a2\"))"
        "(symbol (lib_id \"Custom:+3V3\") (property \"Reference\" \"#PWR02\") "
        "(property \"Value\" \"+3V3\") (uuid \"a3\"))"
        "(symbol (lib_id \"Device:IC\") (property \"Reference\" \"U1\") "
        "(property \"Value\" \"IC\") (uuid \"a4\"))";
    char text[4096];
    char before[4096];
    CpText t;
    cp_text_init(&t, text, sizeof text);
    cp_text_add(&t, "(kicad_sch (version 20260306) "
        "(uuid \"11111111-1111-4111-8111-111111111111\")");
    cp_text_add(&t, defs);
    cp_text_add(&t, gnd);
    cp_text_add(&t, rest);
    cp_text_add(&t, ")");
    if (t.failed) {
        return fail_text(label, "fixture overflow");
    }
    CpText b;
    cp_text_init(&b, before, sizeof before);
    cp_text_add(&b, "(kicad_sch (version 20260306) "
        "(uuid \"11111111-1111-4111-8111-111111111111\")");
    cp_text_add(&b, gnd);
    cp_text_add(&b, defs);
    cp_text_add(&b, rest);
    cp_text_add(&b, ")");
    if (b.failed) {
        return fail_text(label, "fixture overflow");
    }
    int failures = check_power_result(text, label);
    failures += check_power_result(before,
        "power placement before definitions");
    return failures;
}

static int run_name_scan_tests(void)
{
    const char *label = "directory scan status";
    char names[4][CP_NAME_CAP];
    CpNameScan scan;
    cp_name_scan_init(&scan);
    int failures = check_cond(cp_name_scan_add(&scan, "a.kicad_pro", names, 4U)
        && cp_name_scan_status(&scan) == CP_SCAN_OK && scan.count == 1U,
        label, "normal end did not complete");
    cp_name_scan_init(&scan);
    bool added = cp_name_scan_add(&scan, "a.kicad_pro", names, 4U);
    cp_name_scan_fail(&scan);
    failures += check_cond(added && cp_name_scan_status(&scan) == CP_SCAN_ERROR,
                           label, "read failure not reported");
    cp_name_scan_init(&scan);
    bool first = cp_name_scan_add(&scan, "a.kicad_pro", names, 1U);
    bool second = cp_name_scan_add(&scan, "b.kicad_pro", names, 1U);
    failures += check_cond(first && !second
        && cp_name_scan_status(&scan) == CP_SCAN_TRUNCATED,
        label, "truncation not distinct from failure");
    return failures;
}

typedef struct {
    const char *text;
    const char *value;
    CpSexprStatus status;
    const char *label;
} TextRow;

/* The text is a part value in the file. value is the decoded text. */
static const TextRow text_rows[] = {
    {"4k7 \\\"1%\\\" \xCE\xA9", "4k7 \"1%\" \xCE\xA9", CP_SEXPR_OK, "value quote and omega"},
    {"\xC2\xB5 \xC2\xB1 \xC2\xB0", "\xC2\xB5 \xC2\xB1 \xC2\xB0", CP_SEXPR_OK, "value signs"},
    {"a\\\\b\tc", "a\\b\tc", CP_SEXPR_OK, "value backslash and raw tab"},
    {"a\\nb\\rc\\td", "a\nb\rc\td", CP_SEXPR_OK, "value line breaks"},
    {"\xE2\x80\xAEx", "\xE2\x80\xAEx", CP_SEXPR_OK, "value bidirectional"},
    {"\xF0\x9F\x98\x80", "\xF0\x9F\x98\x80", CP_SEXPR_OK, "value four bytes"},
    {"\xFF", "", CP_SEXPR_MALFORMED, "value invalid byte"},
    {"\xC0\xA9", "", CP_SEXPR_MALFORMED, "value overlong form"},
    {"\xED\xA0\x80", "", CP_SEXPR_MALFORMED, "value surrogate"},
    {"\xE2\x82", "", CP_SEXPR_MALFORMED, "value incomplete character"},
    {"a\x01", "", CP_SEXPR_MALFORMED, "value control byte"},
    {"a\nb", "", CP_SEXPR_MALFORMED, "value raw line feed"},
    {"a\x7F", "", CP_SEXPR_FIELD, "value delete character"},
    {"a\xC2\x85", "", CP_SEXPR_FIELD, "value C1 control"},
    {"a\\q", "", CP_SEXPR_MALFORMED, "value unknown escape"}
};

static CpSexprStatus parse_one_part(const char *value, const char *label,
                                    ParsedPart *part, ParsedLabel *net)
{
    char text[2048];
    CpText t;
    ParsedChildSheet children[1];
    SheetParseResult result;
    fill_bytes(&result, sizeof result, 0U);
    result.children = children;
    result.child_cap = 1U;
    result.parts = part;
    result.part_cap = 1U;
    result.labels = net;
    result.label_cap = 1U;
    cp_text_init(&t, text, sizeof text);
    cp_text_add(&t, "(kicad_sch (version 20260306) (uuid \"u\") "
        "(symbol (lib_id \"D:R\") (property \"Reference\" \"R1\") "
        "(property \"\xC3\x9C\xC3\x9F \\\"1\\\"\" \"a\tb\") (property \"Value\" \"");
    cp_text_add(&t, value);
    cp_text_add(&t, "\")) (label \"");
    cp_text_add(&t, label);
    cp_text_add(&t, "\"))");
    return t.failed ? CP_SEXPR_LIMIT : cp_sheet_parse(text, t.len, "/u", &result);
}

static int run_sheet_text_tests(void)
{
    ParsedPart part;
    ParsedLabel net;
    int failures = 0;
    for (size_t i = 0U; i < sizeof text_rows / sizeof text_rows[0]; ++i) {
        const TextRow *row = &text_rows[i];
        CpSexprStatus status = parse_one_part(row->text, "N", &part, &net);
        failures += check_cond(status == row->status, row->label, "status differs");
        failures += check_cond(status != CP_SEXPR_OK
            || strcmp(part.value, row->value) == 0, row->label, "text differs");
    }
    /* A name has one line. A label is compared by its bytes: the two forms of
     * the same letter are different names. */
    failures += check_cond(parse_one_part("1", "a\\nb", &part, &net) == CP_SEXPR_FIELD
        && parse_one_part("1", "a\tb", &part, &net) == CP_SEXPR_FIELD,
        "label line break", "accepted");
    failures += check_cond(parse_one_part("1", "\xC3\xA9 \\\"A\\\"", &part, &net)
        == CP_SEXPR_OK && strcmp(net.name, "\xC3\xA9 \"A\"") == 0
        && !cp_text_is(net.name, "e\xCC\x81 \"A\""), "label text", "differs");
    /* 127 characters of four bytes are 508 bytes. */
    char wide[CP_TEXT_CAP + 1];
    CpText t;
    cp_text_init(&t, wide, sizeof wide);
    for (size_t i = 0U; i < 127U; ++i) {
        cp_text_add(&t, "\xF0\x9F\x98\x80");
    }
    failures += check_cond(parse_one_part(wide, wide, &part, &net) == CP_SEXPR_OK
        && strcmp(part.value, wide) == 0 && strcmp(net.name, wide) == 0,
        "127 wide characters", "refused or cut");
    cp_text_add(&t, "\xF0\x9F\x98\x80");
    failures += check_cond(parse_one_part(wide, "N", &part, &net) == CP_SEXPR_LIMIT,
        "128 wide characters", "accepted");
    return failures;
}

/* A replaced value reads back as the same text, whatever stands after it. */
static int run_value_edit_tests(void)
{
    static const char *const values[] = {"4k7 \"1%\" \xCE\xA9", "a\\", "\\\"", "\"",
        "a\nb\rc\td", "\xE2\x80\xAE\xC2\xB1", "x"};
    static const char *const refused[] = {"", "a\x01", "a\x7F", "\xC2\x9F", "\xFF"};
    static const char start[] = "(kicad_sch (version 1) (uuid \"u\") "
        "(symbol (lib_id \"D:R\") (property \"Reference\" \"\xCE\xA9\") "
        "(property \"Value\" \"old \\\"\xC2\xB5\\\"\") (note \"\xC3\xA9\")))";
    int failures = 0;
    for (size_t i = 0U; i < sizeof values / sizeof values[0]; ++i) {
        char buffer[512];
        CpEditSpan span;
        CpSexprStatus status = CP_SEXPR_OK;
        size_t len = strlen(start);
        bool ok = cp_copy(buffer, sizeof buffer, start)
            && cp_sheet_find_value(buffer, len, "/u", "\xCE\xA9", &span, &status)
                == CP_EDIT_FOUND
            && cp_text_is(span.old_value, "old \"\xC2\xB5\"")
            && cp_sheet_replace_value(buffer, sizeof buffer, len, &span, values[i],
                                      &len) == CP_EDIT_FOUND
            && cp_sheet_find_value(buffer, len, "/u", "\xCE\xA9", &span, &status)
                == CP_EDIT_FOUND
            && cp_text_is(span.old_value, values[i]);
        failures += check_cond(ok, "value edit", values[i]);
    }
    for (size_t i = 0U; i < sizeof refused / sizeof refused[0]; ++i) {
        char buffer[512];
        CpEditSpan span = {1U, 1U, {0}};
        size_t len = 2U;
        buffer[0] = '\0';
        failures += check_cond(cp_sheet_replace_value(buffer, sizeof buffer, 2U, &span,
            refused[i], &len) == CP_EDIT_ERROR, "value edit", "control accepted");
    }
    return failures;
}

typedef struct {
    const char *text;
    const char *json;
} JsonRow;

static int run_json_char_tests(void)
{
    static const JsonRow rows[] = {
        {"a", "a"}, {"\"", "\\\""}, {"\\", "\\\\"}, {"\n", "\\u000a"},
        {"\x7F", "\\u007f"}, {"\xC2\x85", "\\u0085"}, {"\xC2\xA0", "\\u00a0"},
        {"\xCE\xA9", "\xCE\xA9"}, {"\xC2\xB5", "\xC2\xB5"},
        {"\xE2\x80\x8B", "\\u200b"}, {"\xE2\x80\x8F", "\\u200f"},
        {"\xE2\x80\xAA", "\\u202a"}, {"\xE2\x80\xAE", "\\u202e"},
        {"\xE2\x81\xA6", "\\u2066"}, {"\xE2\x81\xA9", "\\u2069"},
        {"\xE2\x80\xA8", "\\u2028"}, {"\xEF\xBB\xBF", "\\ufeff"},
        {"\xD8\x9C", "\\u061c"}, {"\xEF\xBF\xBE", "\\ufffe"},
        {"\xE2\x80\x90", "\xE2\x80\x90"}, {"\xE2\x82\xAC", "\xE2\x82\xAC"},
        {"\xF3\xA0\x81\x81", "\\udb40\\udc41"},
        {"\xF0\x9F\x98\x80", "\xF0\x9F\x98\x80"},
        {"\xFF", "\\ufffd"}, {"\xE2\x82", "\\ufffd"}, {"\xC0\xA9", "\\ufffd"}
    };
    int failures = 0;
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        char out[CP_JSON_CHAR_CAP];
        size_t used = cp_json_char(rows[i].text, 4U, out);
        failures += check_cond(used > 0U && strcmp(out, rows[i].json) == 0,
                               "json character", rows[i].json);
    }
    failures += check_cond(cp_text_is_path("a\xC3\xA9/b") && !cp_text_is_path("a\"")
        && !cp_text_is_path("a\tb") && !cp_text_is_path("a\xFF")
        && cp_text_is_name("a\"") && !cp_text_is_name("")
        && cp_is_relative_name("a\xC3\xA9/b") && !cp_is_relative_name("a/../b")
        && !cp_is_relative_name("a\\b"), "path text", "rule differs");
    /* A text that fills its buffer has no end. */
    failures += check_cond(cp_text_clean("abc", 4U, CP_TEXT_NAME)
        && !cp_text_clean("abc", 3U, CP_TEXT_NAME), "text end", "rule differs");
    /* A text that fills its buffer has no end. */
    char full[8];
    CpText out;
    cp_text_init(&out, full, sizeof full);
    cp_text_add(&out, "1234567");
    failures += check_cond(!out.failed && out.len == 7U && full[7] == '\0',
        "text end", "a text that fits was refused");
    cp_text_char(&out, '8');
    failures += check_cond(out.failed && full[7] == '\0',
        "text end", "a full buffer took one more byte");
    static const char *const wrong[] = {"\xF5\x80\x80\x80",
        "\xF4\x90\x80\x80", "\xE0\x80\x80", "\xE0\x9F\xBF"};
    for (size_t i = 0U; i < sizeof wrong / sizeof wrong[0]; ++i) {
        uint32_t code = 0U;
        char shown[CP_JSON_CHAR_CAP];
        failures += check_cond(!cp_utf8_valid(wrong[i], strlen(wrong[i]))
            && cp_utf8_next(wrong[i], strlen(wrong[i]), &code) == 0U
            && !cp_text_clean(wrong[i], 8U, CP_TEXT_NAME)
            && cp_json_char(wrong[i], strlen(wrong[i]), shown) == 1U
            && strcmp(shown, "\\ufffd") == 0,
            "wrong character", "a reader accepts it");
    }
    return failures;
}

/* A new error also names each directory of the earlier one, and each only one
 * time. A clear error has no directory. */
static int run_later_error_test(void)
{
    static const struct {
        CpStatus status;
        const char *earlier;
        const char *later;
    } rows[] = {
        {CP_STATUS_TOOL, "Do this.", "Do that."},
        {CP_STATUS_TOOL, "Remove the directory 'x' after lunch.", "Do that."},
        {CP_STATUS_TOOL, "Remove the directory 'x", "Do that."},
        {CP_STATUS_INTERNAL, "Remove the directory '/t/x-1' after you check who owns it.",
         "Do that. Also remove the directory '/t/x-1' after you check who owns it."},
        {CP_STATUS_OK, "Remove the directory '/t/x-1' after you check who owns it.",
         "Do that."},
        {CP_STATUS_TOOL,
         "Do this. Also remove the directory '/t/it's' after you check who owns it."
         " Also remove the directory 'C:\\t\\y' after you check who owns it.",
         "Do that. Also remove the directory '/t/it's' after you check who owns it."
         " Also remove the directory 'C:\\t\\y' after you check who owns it."},
        {CP_STATUS_TOOL, "Do this. A private directory also stays. Its path is too long for this text.",
         "Do that. A private directory also stays. Its path is too long for this text."},
        {CP_STATUS_INTERNAL,
         "Remove the private directory after you check who owns it. Its path is too long for this text.",
         "Do that. A private directory also stays. Its path is too long for this text."}};
    CpError error;
    int failures = 0;
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        cp_error_set(&error, rows[i].status, "tool", "first", "It failed.", rows[i].earlier);
        cp_error_replace(&error, CP_STATUS_INPUT, "input", "second", "It is wrong.", "Do that.");
        failures += strcmp(error.recovery, rows[i].later) == 0
            && strcmp(error.reason, "second") == 0
            && error.status == CP_STATUS_INPUT ? 0 : 1;
    }
    cp_error_clear(&error);
    cp_error_cleanup(&error, "internal", "It stays.", "/t/x", "");
    cp_error_cleanup(&error, "internal", "It stays.", "/t/x-1", " Then run.");
    cp_error_add_directory(&error, "/t/x-1");
    cp_error_add_directory(&error, "/t/x");
    failures += strcmp(error.recovery,
        "Remove the directory '/t/x-1' after you check who owns it. Then run."
        " Also remove the directory '/t/x' after you check who owns it.") == 0 ? 0 : 1;
    /* A recovery without space for the note stays as it is. */
    char full[CP_RECOVERY_CAP];
    (void)memset(full, 'a', sizeof full - 1U);
    full[sizeof full - 1U] = '\0';
    cp_error_set(&error, CP_STATUS_TOOL, "tool", "first", "It failed.", full);
    cp_error_add_directory(&error, "/t/x");
    failures += strcmp(error.recovery, full) == 0 ? 0 : 1;
    cp_error_replace(NULL, CP_STATUS_TOOL, "tool", "first", "It failed.", "Do this.");
    if (failures != 0) {
        (void)fputs("FAIL later error\n", stderr);
    }
    return failures;
}

/* The error names the directory that stays. A path that does not fit gives a
 * complete text without it. */
static int run_cleanup_error_test(void)
{
    char path[CP_PATH_CAP];
    CpError error;
    cp_error_clear(&error);
    cp_error_cleanup(&error, "internal", "It stays.", "/t/x-1", " Then run.");
    int failures = strcmp(error.recovery,
        "Remove the directory '/t/x-1' after you check who owns it. Then run.") == 0
        && strcmp(error.reason, "cleanup_failed") == 0
        && strcmp(error.category, "internal") == 0
        && error.status == CP_STATUS_INTERNAL ? 0 : 1;
    fill_base(path, 1023U, 'a', 0);
    cp_error_clear(&error);
    cp_error_cleanup(&error, "internal", "It stays.", path, "");
    failures += strcmp(error.recovery,
        "Remove the private directory after you check who owns it. Its path is too long for this text.")
        == 0 ? 0 : 1;
    cp_error_set(&error, CP_STATUS_TOOL, "tool", "first", "It failed.", "Do this.");
    cp_error_add_directory(&error, "/t/x-1");
    failures += strcmp(error.recovery,
        "Do this. Also remove the directory '/t/x-1' after you check who owns it.") == 0
        && strcmp(error.reason, "first") == 0
        && error.status == CP_STATUS_TOOL ? 0 : 1;
    cp_error_set(&error, CP_STATUS_TOOL, "tool", "first", "It failed.", "Do this.");
    cp_error_add_directory(&error, path);
    failures += strcmp(error.recovery,
        "Do this. A private directory also stays. Its path is too long for this text.")
        == 0 ? 0 : 1;
    cp_error_add_directory(&error, path);
    failures += strcmp(error.recovery,
        "Do this. A private directory also stays. Its path is too long for this text.")
        == 0 ? 0 : 1;
    if (failures != 0) {
        (void)fputs("FAIL cleanup error\n", stderr);
    }
    return failures;
}

int main(void)
{
    char base[CP_PATH_CAP + 1];
    int failures = 0;

    fill_base(base, 1023U, 'a', 0);
    failures += expect_false(base, "kicad-cli", "base1023 no slash kicad-cli");
    failures += expect_false(base, "x", "base1023 no slash x");
    failures += expect_false(base, "template/sym-lib-table",
                             "base1023 no slash table");

    fill_base(base, 1023U, 'a', 1);
    failures += expect_false(base, "x", "base1023 trailing slash");

    fill_base(base, 1022U, 'a', 0);
    failures += expect_false(base, "x", "base1022 no slash");
    failures += expect_false(base, "kicad-cli", "base1022 no slash kicad-cli");

    fill_base(base, 1022U, 'a', 1);
    {
        char expected[CP_PATH_CAP];
        copy_prefix(expected, base, 1022U);
        expected[1022] = 'x';
        expected[1023] = '\0';
        failures += expect_true(base, "x", expected, "base1022 trailing slash x");
    }
    failures += expect_false(base, "xy", "base1022 trailing slash two chars");

    fill_base(base, 1021U, 'a', 0);
    {
        char expected[CP_PATH_CAP];
        copy_prefix(expected, base, 1021U);
        expected[1021] = '/';
        expected[1022] = 'x';
        expected[1023] = '\0';
        failures += expect_true(base, "x", expected, "base1021 no slash x");
    }

    fill_base(base, 1024U, 'a', 0);
    failures += expect_false(base, "x", "base1024 no terminator");

    failures += run_sexpr_field_tests();
    failures += run_basename_tests();
    failures += run_byte_area_tests();
    failures += run_path_split_tests();
    failures += run_json_utf8_tests();
    failures += run_json_key_tests();
    failures += run_json_duplicate_tests();
    failures += run_sexpr_semantics_tests();
    failures += run_connection_tests();
    failures += run_power_semantics_test();
    failures += run_name_scan_tests();
    failures += run_sheet_text_tests();
    failures += run_value_edit_tests();
    failures += run_json_char_tests();
    failures += run_cleanup_error_test();
    failures += run_later_error_test();

    if (failures != 0) {
        return 1;
    }
    if (puts("PASS unit_path_join") == EOF) {
        return 1;
    }
    return 0;
}
