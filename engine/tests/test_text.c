#include <stdio.h>
#include <string.h>
#include "../src/cp_limits.h"
#include "../src/platform/platform.h"
#include "../src/sexpr.h"
#include "../src/status.h"
#include "../src/text.h"
#ifdef COPPERLINE_POSIX_TEST
#include <dirent.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <unistd.h>
#endif

enum { GUARD_BYTES = 16 };

typedef struct {
    unsigned char before[GUARD_BYTES];
    char out[CP_PATH_CAP];
    unsigned char after[GUARD_BYTES];
} GuardedPath;

typedef struct {
    char ref_ok[CP_NAME_CAP];
    char ref_over[CP_NAME_CAP + 1U];
    char value_ok[CP_NAME_CAP];
    char value_over[CP_NAME_CAP + 1U];
    char lib_ok[CP_LIB_ID_CAP];
    char lib_over[CP_LIB_ID_CAP + 1U];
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
    failures += parse_symbol_fields("Device:R", "R\x80", "1k", "FP", NULL,
        CP_SEXPR_FIELD, "invalid field character");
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

#ifdef COPPERLINE_POSIX_TEST
static int close_test_fd(int fd, const char *label)
{
    if (close(fd) != 0) {
        return fail_text(label, "close failed");
    }
    return 0;
}

static int count_entries(const char *directory, size_t *count, const char *label)
{
    DIR *dir = opendir(directory);
    if (dir == NULL) {
        return fail_text(label, "opendir failed");
    }
    size_t found = 0U;
    for (unsigned step = 0U; step < 8U; ++step) {
        struct dirent *entry = readdir(dir); // NOLINT(concurrency-mt-unsafe)
        if (entry == NULL) {
            break;
        }
        if (!cp_text_is(entry->d_name, ".") && !cp_text_is(entry->d_name, "..")) {
            found++;
        }
    }
    if (closedir(dir) != 0) {
        return fail_text(label, "closedir failed");
    }
    *count = found;
    return 0;
}

static int prepare_fd_limit_trap(struct rlimit *original, const char *label)
{
    int guard = open("/dev/null", O_RDONLY);
    if (guard < 0) {
        return fail_text(label, "open /dev/null failed");
    }
    if (guard != 3) {
        if (dup2(guard, 3) < 0) {
            return fail_text(label, "dup2 fd3 failed");
        }
        if (close(guard) != 0) {
            return fail_text(label, "close guard failed");
        }
    }
    if (fcntl(STDIN_FILENO, F_GETFD) >= 0 && close(STDIN_FILENO) != 0) {
        return fail_text(label, "close stdin failed");
    }
    if (getrlimit(RLIMIT_NOFILE, original) != 0) {
        return fail_text(label, "getrlimit failed");
    }
    struct rlimit limited = *original;
    limited.rlim_cur = (rlim_t)4;
    if (setrlimit(RLIMIT_NOFILE, &limited) != 0) {
        return fail_text(label, "setrlimit failed");
    }
    return 0;
}

static int run_posix_capture_cleanup_test(void)
{
    const char *label = "capture cleanup";
    char temp_dir[] = "/tmp/copperline-capture-XXXXXX";
    if (mkdtemp(temp_dir) == NULL) {
        return fail_text(label, "mkdtemp failed");
    }
    if (setenv("TMPDIR", temp_dir, 1) != 0) { // NOLINT(concurrency-mt-unsafe)
        return fail_text(label, "setenv failed");
    }
    struct rlimit original = {0, 0};
    if (prepare_fd_limit_trap(&original, label) != 0) {
        return 1;
    }
    const char *argv[] = {"/bin/echo", "capture", NULL};
    char out[16] = {0};
    size_t out_len = 0U;
    int exit_code = -1;
    CpSpawnResult result = cp_platform_spawn_capture(argv, 1000U,
        "/nonexistent/project-root", "/nonexistent/library-root",
        out, sizeof out, &out_len, &exit_code);
    int restore = 0;
    if (setrlimit(RLIMIT_NOFILE, &original) != 0) {
        restore = fail_text(label, "restore rlimit failed");
    }
    int close_result = close_test_fd(3, label);
    if (close_result != 0) {
        restore = close_result;
    }
    if (restore != 0) {
        return restore;
    }
    if (result != CP_SPAWN_FAILED || exit_code != 0 || out_len != 0U
        || out[0] != '\0') {
        return fail_text(label, "spawn capture did not fail as expected");
    }
    size_t entries = 1U;
    if (count_entries(temp_dir, &entries, label) != 0) {
        return 1;
    }
    if (entries != 0U) {
        return fail_text(label, "capture file remained in TMPDIR");
    }
    if (rmdir(temp_dir) != 0) {
        return fail_text(label, "rmdir failed");
    }
    return 0;
}
#endif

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
#ifdef COPPERLINE_POSIX_TEST
    failures += run_posix_capture_cleanup_test();
#endif

    if (failures != 0) {
        return 1;
    }
    if (puts("PASS unit_path_join") == EOF) {
        return 1;
    }
    return 0;
}
