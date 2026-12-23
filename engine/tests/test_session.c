/* The warm session gives the same answers as a full computation. The first pass
 * changes the files of a project step by step and keeps the session. The second
 * pass makes the same changes and forgets the session before each request.
 * Usage: copperline-session-tests <work-directory> [executable-suffix]
 * The work directory has the projects panel and next, the KiCad stubs kicad,
 * other, broken and script, and three recorded toolchains. */
#ifdef COPPERLINE_TEST_WINDOWS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#endif
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/native.h"
#include "../src/platform/platform.h"
#include "../src/text.h"

enum {
    FILES = 7,
    TEXT_CAP = 262144,
    REPORT_CAP = 2097152,
    STEPS = 40,
    KINDS = 3,
    ANSWERS = 2,
    LINE_CAP = 160
};

typedef struct {
    int failures;
    int checks;
} TestState;

typedef struct {
    char data[TEXT_CAP];
    size_t length;
} File;

typedef struct {
    char digest[CP_SHA256_CAP];
    char model[CP_SHA256_CAP];
    CpStatus status;
    char reason[CP_NAME_CAP];
    CpSessionWork work;
} Answer;

static const char *const names[FILES] = {
    "panel.kicad_sch", "inputs.kicad_sch", "outputs.kicad_sch",
    "power.kicad_sch", "logic.kicad_sch", "sensors.kicad_sch",
    "channel.kicad_sch"};

static char work_dir[512];
static char suffix[16];
static char project_dir[600];
static File originals[FILES];
static File current[FILES];
static char report[REPORT_CAP];
static Answer passes[2][STEPS][ANSWERS];
static uint32_t random_state;

static void check_cond(TestState *state, bool condition, const char *label)
{
    state->checks++;
    if (!condition) {
        const CpSchemError *error = &cp_native()->error;
        state->failures++;
        (void)fprintf(stderr, "FAIL %s (%s %s)\n", label, error->error.reason,
                      error->subject);
    }
}

static unsigned next_random(unsigned limit)
{
    random_state = random_state * 1664525U + 1013904223U;
    return (random_state >> 8U) % limit;
}

/* Files. A write gives the file its old time again, so only the bytes show the
 * change. */

#ifdef COPPERLINE_TEST_WINDOWS
typedef FILETIME Stamp;

static bool get_stamp(const char *path, Stamp *stamp)
{
    HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }
    const BOOL got = GetFileTime(file, NULL, NULL, stamp);
    return CloseHandle(file) != 0 && got != 0;
}

static bool set_stamp(const char *path, const Stamp *stamp)
{
    HANDLE file = CreateFileA(path, FILE_WRITE_ATTRIBUTES, 0, NULL,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }
    const BOOL set = SetFileTime(file, NULL, NULL, stamp);
    return CloseHandle(file) != 0 && set != 0;
}
#else
typedef struct timespec Stamp;

static bool get_stamp(const char *path, Stamp *stamp)
{
    struct stat info;
    if (stat(path, &info) != 0) {
        return false;
    }
#ifdef __APPLE__
    *stamp = info.st_mtimespec;
#else
    *stamp = info.st_mtim;
#endif
    return true;
}

static bool set_stamp(const char *path, const Stamp *stamp)
{
    const struct timespec times[2] = {*stamp, *stamp};
    return utimensat(AT_FDCWD, path, times, 0) == 0;
}
#endif

static bool load(const char *path, File *file)
{
    FILE *in = fopen(path, "rb");
    if (in == NULL) {
        return false;
    }
    file->length = fread(file->data, 1U, sizeof file->data, in);
    const bool good = file->length < sizeof file->data && ferror(in) == 0;
    return fclose(in) == 0 && good;
}

static bool store(const char *path, const char *data, size_t length)
{
    Stamp stamp;
    const bool old = get_stamp(path, &stamp);
    FILE *out = fopen(path, "wb");
    if (out == NULL) {
        return false;
    }
    const bool good = fwrite(data, 1U, length, out) == length;
    return fclose(out) == 0 && good && (!old || set_stamp(path, &stamp));
}

static void path_of(char path[1024], const char *directory, const char *name)
{
    (void)snprintf(path, 1024U, "%s/%s", directory, name);
}

static bool write_sheet(size_t index)
{
    char path[1024];
    path_of(path, project_dir, names[index]);
    return store(path, current[index].data, current[index].length);
}

static bool restore_all(void)
{
    bool good = true;
    for (size_t i = 0U; i < (size_t)FILES; ++i) {
        current[i] = originals[i];
        good = write_sheet(i) && good;
    }
    return good;
}

/* Requests */

static void add_value(CpSha256 *hash, long long value)
{
    char line[LINE_CAP];
    (void)snprintf(line, sizeof line, "%lld", value);
    cp_sha256_line(hash, line);
}

/* All records of the project that a report can use. */
static void digest_model(const CpReadProject *p, char out[CP_SHA256_CAP])
{
    CpSha256 hash;
    cp_sha256_init(&hash);
    for (size_t i = 0U; i < p->set_count; ++i) {
        add_value(&hash, (long long)cp_read_node_net(p, i));
    }
    for (size_t i = 0U; i < p->instance_count; ++i) {
        cp_sha256_line(&hash, p->instances[i].path);
        add_value(&hash, (long long)p->instances[i].file);
        add_value(&hash, (long long)p->instances[i].node_start);
    }
    for (size_t i = 0U; i < p->file_count; ++i) {
        cp_sha256_line(&hash, p->files[i].name);
        cp_sha256_line(&hash, p->files[i].uuid);
        add_value(&hash, (long long)p->files[i].symbols.start);
        add_value(&hash, (long long)p->files[i].points.start);
        add_value(&hash, (long long)p->files[i].wires.start);
        add_value(&hash, (long long)p->files[i].children.start);
    }
    for (size_t i = 0U; i < p->symbol_count; ++i) {
        const CpReadSymbol *s = &p->symbols[i];
        cp_sha256_line(&hash, s->id);
        cp_sha256_line(&hash, s->value);
        cp_sha256_line(&hash, s->footprint);
        cp_sha256_line(&hash, p->definitions[s->definition].hash);
        add_value(&hash, (long long)s->x);
        add_value(&hash, (long long)s->y);
        add_value(&hash, (long long)s->uses.start);
        add_value(&hash, (long long)s->uses.count);
    }
    for (size_t i = 0U; i < p->use_count; ++i) {
        cp_sha256_line(&hash, p->uses[i].path);
        cp_sha256_line(&hash, p->uses[i].reference);
    }
    for (size_t i = 0U; i < p->pin_count; ++i) {
        cp_sha256_line(&hash, p->pins[i].number);
        add_value(&hash, (long long)p->pins[i].x);
        add_value(&hash, (long long)p->pins[i].y);
    }
    for (size_t i = 0U; i < p->point_count; ++i) {
        cp_sha256_line(&hash, p->points[i].name);
        add_value(&hash, (long long)p->points[i].kind);
        add_value(&hash, (long long)p->points[i].child);
        add_value(&hash, (long long)p->points[i].x);
        add_value(&hash, (long long)p->points[i].y);
    }
    for (size_t i = 0U; i < p->wire_count; ++i) {
        add_value(&hash, (long long)p->wires[i].x1);
        add_value(&hash, (long long)p->wires[i].y1);
        add_value(&hash, (long long)p->wires[i].x2);
        add_value(&hash, (long long)p->wires[i].y2);
    }
    for (size_t i = 0U; i < p->child_count; ++i) {
        cp_sha256_line(&hash, p->children[i].name);
        cp_sha256_line(&hash, p->children[i].file);
    }
    for (size_t i = 0U; i < p->uuid_count; ++i) {
        cp_sha256_line(&hash, p->uuids[i]);
    }
    cp_sha256_final(&hash, out);
}

/* Run one request and keep the digests of its report and of its project. */
static void ask(TestState *state, const CpNativeRequest *request,
                Answer *answer)
{
    CpNative *n = cp_native();
    CpSink sink;
    CpSha256 hash;
    (void)memset(answer, 0, sizeof *answer);
    answer->status = cp_native_run(n, request);
    answer->work = n->session->work;
    (void)snprintf(answer->reason, sizeof answer->reason, "%s",
                   n->error.error.reason);
    cp_sink_buffer(&sink, report, sizeof report);
    check_cond(state, cp_native_report_write(n, &sink)
               && !cp_sink_overflowed(&sink), "report");
    cp_sha256_init(&hash);
    cp_sha256_update(&hash, report, sink.len);
    cp_sha256_final(&hash, answer->digest);
    report[sink.len < sizeof report ? sink.len : sizeof report - 1U] = '\0';
    if (cp_session_model(n->session)->ready) {
        digest_model(&cp_session_model(n->session)->project, answer->model);
    }
}

static CpNativeRequest lookup_of(const char *name, bool full)
{
    CpNativeRequest r = {CP_NATIVE_LOOKUP, {project_dir, NULL, NULL, full},
                         name, NULL, NULL, NULL};
    return r;
}

static CpNativeRequest value_of(const char *sheet, const char *reference, // NOLINT(bugprone-easily-swappable-parameters)
                                const char *value)
{
    CpNativeRequest r = {CP_NATIVE_VALUE, {project_dir, NULL, NULL, false},
                         NULL, sheet, reference, value};
    return r;
}

static CpNativeRequest block_of(const char *sheet, const char *reference) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpNativeRequest r = {CP_NATIVE_BLOCK, {project_dir, NULL, NULL, false},
                         NULL, sheet, reference, NULL};
    return r;
}

static void expect(TestState *state, const CpNativeRequest *request,
                   const char *reason, const char *label)
{
    Answer answer;
    ask(state, request, &answer);
    check_cond(state, strcmp(answer.reason, reason) == 0
               && (reason[0] == '\0') == (answer.status == CP_STATUS_OK),
               label);
}

/* Edits of the files */

/* The place after the marker that random number selects, or NULL. */
static char *find_any(File *file, const char *marker)
{
    size_t count = 0U;
    char *at = strstr(file->data, marker);
    while (at != NULL) {
        count++;
        at = strstr(at + 1, marker);
    }
    if (count == 0U) {
        return NULL;
    }
    size_t pick = next_random((unsigned)count);
    at = strstr(file->data, marker);
    while (pick > 0U && at != NULL) {
        pick--;
        at = strstr(at + 1, marker);
    }
    return at == NULL ? NULL : at + strlen(marker);
}

static void replace_at(File *file, char *at, size_t length, const char *text)
{
    const size_t added = strlen(text);
    const size_t start = (size_t)(at - file->data);
    if (file->length + added >= sizeof file->data) {
        return;
    }
    (void)memmove(at + added, at + length, file->length - start - length + 1U);
    (void)memcpy(at, text, added);
    file->length = file->length + added - length;
}

/* Give one quoted text after the marker the quoted text of another place. */
static void copy_name(File *file, const char *marker)
{
    char text[CP_NAME_CAP];
    const char *from = find_any(file, marker);
    char *to = find_any(file, marker);
    const size_t length = from == NULL ? 0U : strcspn(from, "\"");
    if (to != NULL && length < sizeof text) {
        (void)memcpy(text, from, length);
        text[length] = '\0';
        replace_at(file, to, strcspn(to, "\""), text);
    }
}

/* Remove one element of the sheet. */
static void remove_one(File *file, const char *marker)
{
    char *at = find_any(file, marker);
    char *end = at == NULL ? NULL : strstr(at, "\n\t)\n");
    if (end != NULL) {
        char *start = at - strlen(marker) + 1;
        replace_at(file, start, (size_t)(end + 4 - start), "");
    }
}

static void change_value(File *file)
{
    char *at = find_any(file, "\n\t\t(property \"Value\" \"");
    char text[16];
    (void)snprintf(text, sizeof text, "%uk", next_random(900U) + 100U);
    if (at != NULL) {
        replace_at(file, at, strcspn(at, "\""), text);
    }
}

/* Another name with the same number of bytes. */
static void change_digit(File *file)
{
    char *at = find_any(file, "\n\t(label \"");
    if (at != NULL) {
        at += strcspn(at, "\"") - 1U;
        *at = (char)('0' + (int)next_random(10U));
    }
}

static void damage(File *file)
{
    if (next_random(2U) == 0U) {
        file->length = next_random((unsigned)file->length);
        file->data[file->length] = '\0';
    } else {
        file->data[next_random((unsigned)file->length)] = ')';
    }
}

/* One step: change one file, or give it its first bytes again. */
static bool change(unsigned step)
{
    size_t index = next_random((unsigned)FILES);
    const unsigned kind = step == 0U ? 11U : next_random(12U);
    /* The damage of an earlier step goes away before the next change. */
    for (size_t i = 0U; i < (size_t)FILES; ++i) {
        if (current[i].length + 4096U < originals[i].length
            || next_random(6U) == 0U) {
            current[i] = originals[i];
            if (!write_sheet(i)) {
                return false;
            }
        }
    }
    File *file = &current[index];
    switch (kind) {
    case 0U:
    case 1U:
        change_value(file);
        break;
    case 2U:
    case 3U:
        copy_name(file, "\n\t(label \"");
        break;
    case 4U:
        copy_name(file, "\n\t(global_label \"");
        break;
    case 5U:
        change_digit(file);
        break;
    case 6U:
        remove_one(file, "\n\t(wire");
        break;
    case 7U:
        index = 0U;
        file = &current[0];
        remove_one(file, "\n\t(sheet\n");
        break;
    case 8U:
        index = 0U;
        file = &current[0];
        copy_name(file, "\n\t(label \"");
        break;
    case 9U:
        damage(file);
        break;
    case 10U:
        remove_one(file, "\n\t(symbol\n");
        break;
    default:
        break;
    }
    return write_sheet(index);
}

static void pass(TestState *state, size_t which)
{
    static const char *const nets[] = {"GND", "+3V3", "N1", "/CH_A/N5", "P1",
                                       "S1_P1", "X1", "ABSENT"};
    random_state = 20261223U;
    check_cond(state, restore_all(), "restore");
    for (unsigned step = 0U; step < (unsigned)STEPS; ++step) {
        check_cond(state, change(step), "change");
        /* The parts of the first sheet have the numbers from 100, and so on. */
        const unsigned index = 1U + next_random((unsigned)FILES - 1U);
        const char *sheet = names[index];
        char reference[CP_NAME_CAP];
        (void)snprintf(reference, sizeof reference, "%c%u",
                       next_random(8U) == 0U ? 'U' : 'R',
                       100U * index + 1U + 2U * next_random(12U));
        CpNativeRequest requests[ANSWERS] = {
            lookup_of(nets[next_random(8U)], false),
            step % 2U == 0U ? value_of(sheet, reference, "47k")
                            : block_of(sheet, reference)};
        for (size_t i = 0U; i < (size_t)ANSWERS; ++i) {
            /* The version calls of KiCad take most of a full run, so only
             * some steps have them. The others forget both projects. */
            requests[i].session.full = which == 1U && step % 5U < 2U;
            cp_session()->models[0].ready =
                which == 0U && cp_session()->models[0].ready;
            cp_session()->models[1].ready =
                which == 0U && cp_session()->models[1].ready;
            ask(state, &requests[i], &passes[which][step][i]);
        }
    }
}

static void test_random(TestState *state)
{
    size_t good[KINDS] = {0U, 0U, 0U};
    size_t bad = 0U;
    size_t reused = 0U;
    pass(state, 0U);
    pass(state, 1U);
    for (size_t step = 0U; step < (size_t)STEPS; ++step) {
        for (size_t i = 0U; i < (size_t)ANSWERS; ++i) {
            const Answer *warm = &passes[0][step][i];
            const Answer *full = &passes[1][step][i];
            char label[2U * (size_t)LINE_CAP];
            (void)snprintf(label, sizeof label, "step %zu answer %zu: %s, %s",
                           step, i, warm->reason, full->reason);
            check_cond(state, warm->status == full->status
                       && strcmp(warm->digest, full->digest) == 0, label);
            /* A failed read leaves no project in a full run. */
            check_cond(state, full->model[0] == '\0'
                       || strcmp(warm->model, full->model) == 0, label);
            check_cond(state, step % 5U >= 2U
                       || (full->work.files_reused == 0U
                           && full->work.installations_reused == 0U), label);
            check_cond(state, step == 0U
                       || (warm->work.installations_checked == 0U
                           && warm->work.installations_reused > 0U
                           && warm->work.processes == 0U), label);
            good[i == 0U ? 0U : 1U + step % 2U] +=
                warm->status == CP_STATUS_OK ? 1U : 0U;
            bad += warm->status == CP_STATUS_OK ? 0U : 1U;
            reused += warm->work.files_reused;
        }
    }
    (void)printf("random: %zu lookups, %zu values, %zu blocks, %zu errors, %zu files reused\n",
                 good[0], good[1], good[2], bad, reused);
    check_cond(state, good[0] > 25U && good[1] > 3U && good[2] > 3U
               && bad > 3U && reused > 250U, "random: each kind of result");
}

/* The work of single requests */

static void test_work(TestState *state)
{
    Answer first;
    Answer second;
    CpNativeRequest request = lookup_of("GND", true);
    check_cond(state, restore_all(), "work: restore");
    ask(state, &request, &first);
    check_cond(state, first.status == CP_STATUS_OK
               && first.work.files_parsed == (size_t)FILES
               && first.work.files_reused == 0U
               && first.work.installations_checked > 0U
               && first.work.processes > 0U, "work: full");

    request.session.full = false;
    ask(state, &request, &second);
    check_cond(state, second.work.files_parsed == 0U
               && second.work.files_reused == (size_t)FILES
               && second.work.installations_checked == 0U
               && second.work.installations_reused > 0U
               && second.work.processes == 0U
               && strcmp(first.digest, second.digest) == 0, "work: warm");
    change_value(&current[3]);
    check_cond(state, write_sheet(3U), "work: change");
    ask(state, &request, &second);
    check_cond(state, second.work.files_parsed == 1U
               && second.work.files_reused == (size_t)FILES - 1U
               && strcmp(first.digest, second.digest) != 0,
               "work: one changed file");
    request = value_of("inputs.kicad_sch", "R101", "47k");
    ask(state, &request, &second);
    check_cond(state, second.status == CP_STATUS_OK
               && second.work.files_parsed == 1U
               && second.work.processes == 0U, "work: preview");
    check_cond(state, restore_all(), "work: restore again");
}

/* Late results */

static size_t late_file;
static size_t late_calls;

static void change_late(void)
{
    late_calls++;
    change_digit(&current[late_file]);
    current[late_file].data[current[late_file].length - 1U] = ' ';
    (void)write_sheet(late_file);
}

static void add_profile(void)
{
    char path[1024];
    path_of(path, project_dir, "copperline-toolchain.json");
    (void)store(path, "{}", 2U);
}

static void test_late(TestState *state)
{
    CpNativeRequest requests[KINDS] = {lookup_of("GND", false),
        value_of("inputs.kicad_sch", "R101", "47k"),
        block_of("inputs.kicad_sch", "R101")};
    for (size_t i = 0U; i < (size_t)KINDS; ++i) {
        late_file = i == 1U ? 0U : 3U + i;
        late_calls = 0U;
        cp_test_session_hook(change_late);
        expect(state, &requests[i], "stale_result", "late: refused");
        check_cond(state, strstr(report, "\"nets\"") == NULL
                   && strstr(report, "\"sheet\"") == NULL && late_calls == 1U,
                   "late: no result");
        cp_test_session_hook(NULL);
        expect(state, &requests[i], "", "late: next request");
        check_cond(state, restore_all(), "late: restore");
    }
    char path[1024];
    path_of(path, project_dir, "copperline-toolchain.json");
    cp_test_session_hook(add_profile);
    expect(state, &requests[0], "stale_result", "late: new profile");
    cp_test_session_hook(NULL);
    check_cond(state, remove(path) == 0, "late: remove the profile");
    expect(state, &requests[0], "", "late: without the profile");
}

static void test_revision(TestState *state)
{
    char revision[CP_SHA256_CAP];
    CpNativeRequest request = lookup_of("GND", false);
    expect(state, &request, "", "revision: first");
    (void)memcpy(revision, cp_session_model(cp_session())->revision,
                 sizeof revision);
    request.session.revision = revision;
    expect(state, &request, "", "revision: same files");
    change_digit(&current[2]);
    change_value(&current[2]);
    check_cond(state, write_sheet(2U), "revision: change");
    expect(state, &request, "stale_revision", "revision: other files");
    check_cond(state, restore_all(), "revision: restore");
    expect(state, &request, "", "revision: first files again");
}

static void test_refusals(TestState *state)
{
    CpNativeRequest r = value_of("absent.kicad_sch", "R101", "47k");
    expect(state, &r, "unknown_sheet", "refusal: sheet");
    r = value_of("inputs.kicad_sch", "R999", "47k");
    expect(state, &r, "unknown_reference", "refusal: value of no part");
    r = block_of("inputs.kicad_sch", "R999");
    expect(state, &r, "unknown_reference", "refusal: block of no part");
    r = value_of("inputs.kicad_sch", "R101", "");
    expect(state, &r, "invalid_value", "refusal: empty value");
    r = value_of("inputs.kicad_sch", "R101", "4\n7");
    expect(state, &r, "invalid_value", "refusal: control character");
    r = block_of("inputs.kicad_sch", "U126");
    expect(state, &r, "divided_part", "refusal: part with two places");
    r = block_of("inputs.kicad_sch", "R101");
    expect(state, &r, "", "refusal: next preview");
    r = lookup_of("GND", false);
    r.session.project = work_dir;
    Answer answer;
    ask(state, &r, &answer);
    check_cond(state, answer.status == CP_STATUS_INPUT, "refusal: no project");
    r = lookup_of("GND", false);
    expect(state, &r, "", "refusal: next request");
}

static bool stop_now(void *context)
{
    (void)context;
    return true;
}

/* A stopped request leaves nothing for the next request. */
static void test_stop(TestState *state)
{
    CpNativeRequest request = lookup_of("GND", true);
    Answer before;
    Answer after;
    ask(state, &request, &before);
    cp_platform_set_interrupt(stop_now, NULL);
    ask(state, &request, &after);
    cp_platform_set_interrupt(NULL, NULL);
    check_cond(state, after.status != CP_STATUS_OK, "stop: no result");
    request.session.full = false;
    ask(state, &request, &after);
    check_cond(state, after.status == CP_STATUS_OK
               && after.work.installations_checked > 0U
               && strcmp(before.digest, after.digest) == 0, "stop: next");
}

static void test_two_projects(TestState *state)
{
    char other[600];
    CpNativeRequest request = lookup_of("GND", false);
    Answer first;
    Answer second;
    Answer again;
    (void)snprintf(other, sizeof other, "%s/next", work_dir);
    ask(state, &request, &first);
    request.session.project = other;
    ask(state, &request, &second);
    /* The copy has equal files, but another place. */
    check_cond(state, second.status == CP_STATUS_OK
               && second.work.files_parsed == (size_t)FILES, "projects: other");
    request.session.project = project_dir;
    ask(state, &request, &again);
    check_cond(state, strcmp(first.digest, again.digest) == 0
               && again.work.files_parsed == (size_t)FILES, "projects: first");
}

/* The KiCad installation. The computer can have another one, which stays the
 * same. */

static void select_kicad(TestState *state, const char *name)
{
    char cli[1024];
    char share[1024];
    (void)snprintf(cli, sizeof cli, "%s/%s/bin/kicad-cli%s", work_dir, name,
                   suffix);
    (void)snprintf(share, sizeof share, "%s/%s/share/kicad", work_dir, name);
    check_cond(state, cp_platform_env_set("KICAD_CLI", cli)
               && cp_platform_env_set("KICAD_SHARE", share), "select KiCad");
}

static const char *selected_build(void)
{
    const CpToolchain *tc = &cp_session()->context.toolchain;
    return tc->candidates[tc->selected_index].exact_build;
}

/* The place of the last byte of the text, or of the last byte of the file. */
static size_t place_of(const char *bytes, size_t length, const char *text) // NOLINT(bugprone-easily-swappable-parameters)
{
    const size_t size = strlen(text);
    for (size_t i = length; size > 0U && i > size; --i) {
        if (memcmp(&bytes[i - size], text, size) == 0) {
            return i - 1U;
        }
    }
    return length - 1U;
}

/* Change one byte of a file of the installation and keep its size and time.
 * text is a part of the file that has no function, or an empty text for a file
 * that can be damaged by the change. */
static void test_changed_file(TestState *state, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                              const char *text)
{
    static char bytes[33554432];
    char path[1024];
    char label[LINE_CAP];
    CpNativeRequest request = lookup_of("GND", false);
    Answer first;
    Answer answer;
    path_of(path, work_dir, name);
    (void)snprintf(label, sizeof label, "changed %s", strrchr(name, '/'));
    ask(state, &request, &first);
    ask(state, &request, &answer);
    check_cond(state, answer.work.installations_checked == 0U, label);
    FILE *in = fopen(path, "rb");
    const size_t length =
        in == NULL ? 0U : fread(bytes, 1U, sizeof bytes, in);
    check_cond(state, in != NULL && fclose(in) == 0 && length > 0U, label);
    if (length == 0U) {
        return;
    }
    const size_t at = place_of(bytes, length, text);
    const char old = bytes[at];
    bytes[at] = (char)(old ^ 1);
    check_cond(state, store(path, bytes, length), label);
    ask(state, &request, &answer);
    check_cond(state, answer.work.installations_checked > 0U
               && answer.work.processes > 0U, label);
    check_cond(state, text[0] == '\0'
               || (answer.status == CP_STATUS_OK
                   && strcmp(answer.digest, first.digest) != 0), label);
    bytes[at] = old;
    check_cond(state, store(path, bytes, length), label);
    ask(state, &request, &answer);
    check_cond(state, answer.status == CP_STATUS_OK
               && strcmp(answer.digest, first.digest) == 0, label);
}

static void test_installation(TestState *state)
{
    char program[LINE_CAP];
    CpNativeRequest request = lookup_of("GND", false);
    Answer first;
    Answer second;
    ask(state, &request, &first);
    (void)snprintf(program, sizeof program, "kicad/bin/kicad-cli%s", suffix);
    test_changed_file(state, program, "");
    test_changed_file(state, "kicad/share/kicad/template/sym-lib-table",
                      "Synthetic");
    test_changed_file(state, "kicad/share/kicad/template/fp-lib-table",
                      "Synthetic");
    test_changed_file(state, "kicad/share/kicad/symbols/Device.kicad_sym",
                      "kicad_symbol_editor");
    test_changed_file(state,
        "kicad/share/kicad/footprints/Resistor_SMD.pretty/R_0603_1608Metric.kicad_mod",
        "Synthetic fixture");
    /* Another installation is another identity, also with the same project. */
    char build[CP_NAME_CAP];
    (void)snprintf(build, sizeof build, "%s", selected_build());
    select_kicad(state, "other");
    ask(state, &request, &second);
    check_cond(state, second.work.installations_checked > 0U
               && strcmp(first.digest, second.digest) != 0
               && strcmp(build, selected_build()) != 0, "other KiCad");
    select_kicad(state, "kicad");
    ask(state, &request, &second);
    check_cond(state, second.status == CP_STATUS_OK
               && strcmp(first.digest, second.digest) == 0, "first KiCad");
}

/* The settings of the project, with sheets that stay the same. */

/* The answer of the kept session is that of a full computation. */
static void ask_both(TestState *state, const CpNativeRequest *request,
                     Answer *warm, const char *label)
{
    Answer full;
    CpNativeRequest again = *request;
    ask(state, request, warm);
    check_cond(state, warm->work.files_parsed == 0U, label);
    again.session.full = true;
    ask(state, &again, &full);
    check_cond(state, warm->status == full.status
               && strcmp(warm->reason, full.reason) == 0
               && strcmp(warm->digest, full.digest) == 0
               && full.work.files_reused == 0U
               && full.work.installations_reused == 0U, label);
}

/* Copy a file of the work directory to the recorded toolchain, or remove it. */
static void record_build(TestState *state, const char *name)
{
    static File text;
    char path[1024];
    path_of(path, project_dir, "copperline-toolchain.json");
    if (name == NULL) {
        check_cond(state, remove(path) == 0, "record: remove");
        return;
    }
    char from[1024];
    path_of(from, work_dir, name);
    check_cond(state, load(from, &text)
               && store(path, text.data, text.length), "record: write");
}

static void test_project_file(TestState *state)
{
    static File text;
    char path[1024];
    char revision[CP_SHA256_CAP];
    CpNativeRequest request = lookup_of("GND", false);
    Answer first;
    Answer second;
    path_of(path, project_dir, "panel.kicad_pro");
    ask(state, &request, &first);
    (void)memcpy(revision, cp_session_model(cp_session())->revision,
                 sizeof revision);
    check_cond(state, load(path, &text) && text.length > 1U
               && text.data[text.length - 1U] == '\n', "project file: read");
    /* One byte differs. The size and the time stamp stay the same. */
    text.data[text.length - 1U] = ' ';
    check_cond(state, store(path, text.data, text.length), "project file");
    ask_both(state, &request, &second, "project file: changed");
    check_cond(state, second.status == CP_STATUS_OK
               && second.work.files_reused == (size_t)FILES
               && strcmp(first.digest, second.digest) != 0,
               "project file: another revision");
    request.session.revision = revision;
    expect(state, &request, "stale_revision", "project file: old revision");
    text.data[text.length - 1U] = '\n';
    check_cond(state, store(path, text.data, text.length), "project file");
    ask_both(state, &request, &second, "project file: first bytes");
    check_cond(state, strcmp(first.digest, second.digest) == 0,
               "project file: first revision");
}

/* The trusted setting selects the installation. The recorded build is a part of
 * the revision. */
static void test_profile(TestState *state)
{
    static const char *const files[2] = {"recorded-kicad.json",
                                         "recorded-other.json"};
    CpNativeRequest request = lookup_of("GND", false);
    Answer first;
    Answer answers[2];
    Answer last;
    ask(state, &request, &first);
    for (size_t i = 0U; i < 2U; ++i) {
        record_build(state, files[i]);
        ask_both(state, &request, &answers[i], files[i]);
        check_cond(state, answers[i].status == CP_STATUS_OK
                   && strcmp(answers[i].digest, first.digest) != 0, files[i]);
    }
    check_cond(state, strcmp(answers[0].digest, answers[1].digest) != 0,
               "profile: another build");
    record_build(state, NULL);
    ask_both(state, &request, &last, "profile: removed");
    check_cond(state, strcmp(last.digest, first.digest) == 0,
               "profile: first answer");
}

static void set_path(TestState *state, const char *const *directories,
                     size_t count)
{
#ifdef COPPERLINE_TEST_WINDOWS
    const char divider = ';';
#else
    const char divider = ':';
#endif
    char path[2048];
    size_t used = 0U;
    path[0] = '\0';
    for (size_t i = 0U; i < count && used < sizeof path; ++i) {
        const int added = snprintf(&path[used], sizeof path - used, "%s/%s%c",
                                   work_dir, directories[i], divider);
        used += added > 0 ? (size_t)added : 0U;
    }
    check_cond(state, used < sizeof path, "path: length");
    path[used > 0U ? used - 1U : 0U] = '\0';
    check_cond(state, cp_platform_env_set("PATH", path), "path");
}

/* Without the trusted setting, the recorded build selects the installation. */
static void test_recorded(TestState *state)
{
    static const char *const directories[2] = {"kicad/bin", "other/bin"};
    CpNativeRequest request = lookup_of("GND", false);
    char build[CP_NAME_CAP];
    Answer first;
    Answer second;
    check_cond(state, cp_platform_env_set("KICAD_CLI", NULL)
               && cp_platform_env_set("KICAD_SHARE", NULL), "recorded: setting");
    set_path(state, directories, 2U);
    record_build(state, "recorded-kicad.json");
    ask_both(state, &request, &first, "recorded: first build");
    (void)snprintf(build, sizeof build, "%s", selected_build());
    record_build(state, "recorded-other.json");
    ask_both(state, &request, &second, "recorded: other build");
    check_cond(state, first.status == CP_STATUS_OK
               && second.status == CP_STATUS_OK && second.work.processes == 0U
               && strcmp(build, selected_build()) != 0, "recorded: selection");
    record_build(state, "recorded-absent.json");
    ask_both(state, &request, &second, "recorded: absent build");
    check_cond(state, second.status != CP_STATUS_OK, "recorded: refused");
    record_build(state, "recorded-kicad.json");
    /* The refused full run left no project. */
    expect(state, &request, "", "recorded: next request");
    ask_both(state, &request, &second, "recorded: first build again");
    check_cond(state, strcmp(first.digest, second.digest) == 0,
               "recorded: first answer");
}

/* The installation in "broken" has no sample library, so it has no entry. Its
 * files are 3 MB, so the bytes of 12 checks do not fit in the list. The one in
 * "script" is not a program. */
static void test_broken_installation(TestState *state)
{
    static const char *const directories[3] = {"kicad/bin", "broken/bin",
                                               "script/bin"};
    CpNativeRequest request = lookup_of("GND", false);
    Answer first;
    Answer answer;
    set_path(state, directories, 2U);
    ask(state, &request, &first);
    for (int i = 0; i < 14; ++i) {
        ask(state, &request, &answer);
        check_cond(state, answer.status == CP_STATUS_OK
                   && answer.work.installations_checked == 1U
                   && answer.work.installations_reused > 0U
                   && strcmp(first.digest, answer.digest) == 0,
                   "broken installation: only its own calls");
    }
    /* The trusted setting names the first one, so the others never start. */
    set_path(state, directories, 3U);
    record_build(state, NULL);
    select_kicad(state, "kicad");
    ask_both(state, &request, &first, "broken installation: setting");
    ask(state, &request, &answer);
    check_cond(state, answer.status == CP_STATUS_OK
               && answer.work.installations_checked == 0U
               && answer.work.installations_reused == 1U
               && answer.work.processes == 0U
               && strcmp(first.digest, answer.digest) == 0,
               "broken installation: no process");
}

/* The size of the pinned projects. */

typedef struct {
    size_t sheets;
    size_t parts;
    size_t pins;
    size_t nets;
} Sizes;

/* Count the references, and the pins and nets that connect two pins or more. */
static void count_project(CpReadProject *p, Sizes *sizes)
{
    enum { PARTS = 8192, NETS = 65536 };
    static const char *references[PARTS];
    static unsigned uses[NETS];
    (void)memset(sizes, 0, sizeof *sizes);
    (void)memset(uses, 0, sizeof uses);
    sizes->sheets = p->instance_count;
    for (size_t i = 0U; i < p->instance_count; ++i) {
        const CpReadRange symbols = p->files[p->instances[i].file].symbols;
        for (size_t k = 0U; k < symbols.count; ++k) {
            const size_t at = symbols.start + k;
            const CpReadDefinition *d =
                &p->definitions[p->symbols[at].definition];
            const CpReadUse *use = cp_native_use(p, i, at);
            size_t same = 0U;
            if (d->power || use == NULL || sizes->parts >= (size_t)PARTS) {
                continue;
            }
            while (same < sizes->parts
                   && strcmp(references[same], use->reference) != 0) {
                same++;
            }
            references[same] = use->reference;
            sizes->parts += same == sizes->parts ? 1U : 0U;
            for (size_t m = 0U; m < d->pins.count; ++m) {
                if (cp_read_pin_used(&p->pins[d->pins.start + m],
                                     p->symbols[at].unit)) {
                    uses[cp_read_pin_net(p, i, at, m) % (unsigned)NETS]++;
                }
            }
        }
    }
    for (size_t i = 0U; i < (size_t)NETS; ++i) {
        sizes->pins += uses[i] > 1U ? uses[i] : 0U;
        sizes->nets += uses[i] > 1U ? 1U : 0U;
    }
}

static void test_sizes(TestState *state)
{
    static const char *const projects[3] = {"panel", "stress", "tenfold"};
    static const Sizes expected[3] = {{8U, 500U, 2000U, 500U},
        {28U, 1924U, 7510U, 1894U}, {71U, 5000U, 20000U, 5000U}};
    for (size_t i = 0U; i < 3U; ++i) {
        char path[600];
        Sizes sizes;
        CpNativeRequest request = lookup_of("GND", false);
        (void)snprintf(path, sizeof path, "%s/pin/%s", work_dir, projects[i]);
        request.session.project = path;
        expect(state, &request, "", projects[i]);
        CpSession *s = cp_session();
        count_project(&s->models[s->current].project, &sizes);
        (void)printf("%s: %zu sheets, %zu parts, %zu pins, %zu nets\n",
                     projects[i], sizes.sheets, sizes.parts, sizes.pins,
                     sizes.nets);
        check_cond(state, sizes.sheets == expected[i].sheets
                   && sizes.parts == expected[i].parts
                   && sizes.pins == expected[i].pins
                   && sizes.nets == expected[i].nets, "project size");
    }
}

static bool prepare(int argc, char **argv)
{
    if (argc < 2 || argc > 3
        || snprintf(work_dir, sizeof work_dir, "%s", argv[1])
            >= (int)sizeof work_dir
        || snprintf(suffix, sizeof suffix, "%s", argc == 3 ? argv[2] : "")
            >= (int)sizeof suffix) {
        return false;
    }
    (void)snprintf(project_dir, sizeof project_dir, "%s/panel", work_dir);
    for (size_t i = 0U; i < (size_t)FILES; ++i) {
        char path[1024];
        path_of(path, project_dir, names[i]);
        if (!load(path, &originals[i])) {
            return false;
        }
    }
    return true;
}

int main(int argc, char **argv)
{
    TestState state = {0, 0};
    if (!prepare(argc, argv)) {
        (void)fputs("Usage: copperline-session-tests <work-directory> [executable-suffix]\n",
                    stderr);
        return 2;
    }
    select_kicad(&state, "kicad");
    test_random(&state);
    test_work(&state);
    test_late(&state);
    test_revision(&state);
    test_refusals(&state);
    test_stop(&state);
    test_two_projects(&state);
    test_installation(&state);
    test_project_file(&state);
    test_profile(&state);
    test_recorded(&state);
    test_broken_installation(&state);
    test_sizes(&state);
    if (state.failures != 0) {
        (void)fprintf(stderr, "%d of %d checks failed\n", state.failures,
                      state.checks);
        return 1;
    }
    (void)printf("PASS session: %d checks\n", state.checks);
    return 0;
}
