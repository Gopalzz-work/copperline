#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef COPPERLINE_TEST_WINDOWS
#include <signal.h>
#include <sys/stat.h>
#endif
#include "../src/platform/platform.h"
#include "../src/status.h"
#include "../src/text.h"

/* A replacement for omc and for the model that it compiles. It gives the
 * output of a recorded run of OpenModelica 1.28.0, so that the tests need no
 * installation. Two variables control it:
 *
 *   COPPERLINE_OMC_RECORDED  the directory with the recorded files
 *   COPPERLINE_OMC_STUB      the behaviour, or nothing for the correct one.
 *                            NAME@2 applies only to the run with the number 2.
 *
 * The recorded files are for the model RailSequence of the fixture. A run gets
 * the record with the same parameters. A run without a record is an error.
 *
 * Each start checks the private environment that the engine promises. Without
 * it, the stub ends with an error, so each case with the stub proves it. */
enum {
    FILE_CAP = 65536,
    MAX_NAMES = 16,
    NAME_CAP = 64,
    HANG_MS = 120000,
    FLOOD_BYTES = 100000,
    BIG_BYTES = 17000000
};

typedef struct {
    char names[MAX_NAMES][NAME_CAP];
    double values[MAX_NAMES];
    size_t count;
} Values;

static char stub_mode[CP_NAME_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char recorded[CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char text_a[FILE_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char text_b[FILE_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static bool mode(const char *name)
{
    return cp_text_is(stub_mode, name);
}

static bool say(const char *text)
{
    return (bool)(fputs(text, stdout) != EOF && fputc('\n', stdout) != EOF);
}

static const char *const good_start =
    "LOG_SUCCESS       | info    | The initialization finished successfully without homotopy method.";
static const char *const good_end =
    "LOG_SUCCESS       | info    | The simulation finished successfully.";

static bool read_file(const char *path, char out[FILE_CAP], size_t *length)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return false;
    }
    *length = fread(out, 1U, (size_t)FILE_CAP - 1U, file);
    out[*length] = '\0';
    const bool good = (bool)(ferror(file) == 0 && feof(file) != 0);
    return (bool)(fclose(file) == 0 && good);
}

static bool write_file(const char *path, const char *text, size_t length)
{
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        return false;
    }
    const bool good = (bool)(fwrite(text, 1U, length, file) == length);
    return (bool)(fclose(file) == 0 && good);
}

static bool copy_self(const char *from, const char *to)
{
    FILE *in = fopen(from, "rb");
    FILE *out = in == NULL ? NULL : fopen(to, "wb");
    bool good = (bool)(out != NULL);
    while (good) {
        const size_t got = fread(text_a, 1U, sizeof text_a, in);
        if (got == 0U) {
            good = (bool)(ferror(in) == 0);
            break;
        }
        good = (bool)(fwrite(text_a, 1U, got, out) == got);
    }
    if (out != NULL && fclose(out) != 0) {
        good = false;
    }
    if (in != NULL && fclose(in) != 0) {
        good = false;
    }
#ifndef COPPERLINE_TEST_WINDOWS
    good = (bool)(good && chmod(to, S_IRWXU) == 0);
#endif
    return good;
}

/* Replace each text by a text of the same size. */
static void replace(char *text, const char *from, const char *to)
{
    const size_t size = strlen(from);
    for (char *at = strstr(text, from); at != NULL && strlen(to) == size;
         at = strstr(at + size, from)) {
        for (size_t i = 0U; i < size; ++i) {
            at[i] = to[i];
        }
    }
}

static int crash(void)
{
#ifndef COPPERLINE_TEST_WINDOWS
    return raise(SIGSEGV) == 0 ? 1 : 2;
#else
    exit(-1073741819);
#endif
}

static int hang(void)
{
    cp_platform_sleep_ms((unsigned)HANG_MS);
    return 0;
}

static int flood(void)
{
    for (unsigned i = 0U; i < (unsigned)FLOOD_BYTES; ++i) {
        if (fputc(i % 80U == 79U ? '\n' : 'x', stdout) == EOF) {
            return 1;
        }
    }
    return 0;
}

/* The compiler */

static bool join(char out[CP_PATH_CAP], const char *directory,
                 const char *name, const char *suffix)
{
    return (bool)(cp_path_join(out, directory, name)
                  && cp_append(out, (size_t)CP_PATH_CAP, suffix));
}

static bool model_name(const char *script, char out[NAME_CAP])
{
    static const char call[] = "buildModel(";
    const char *at = strstr(script, call);
    size_t used = 0U;
    if (at == NULL) {
        return false;
    }
    at += sizeof call - 1U;
    while (used + 1U < (size_t)NAME_CAP && at[used] != ','
           && at[used] != '\0') {
        out[used] = at[used];
        used++;
    }
    out[used] = '\0';
    return (bool)(used > 0U && at[used] == ',');
}

static bool write_list(const char *work, const char *model)
{
    char path[CP_PATH_CAP];
    size_t length = 0U;
    if (!join(path, recorded, "RailSequence", "_init.xml")
        || !read_file(path, text_a, &length)) {
        return false;
    }
    if (mode("missing-variable")) {
        replace(text_a, "name = \"v33\"", "name = \"v3x\"");
    } else if (mode("wrong-unit")) {
        replace(text_a, "unit = \"V\"", "unit = \"A\"");
        replace(text_a, "unit=\"V\"", "unit=\"A\"");
    } else if (mode("fixed-parameter")) {
        replace(text_a, "causality = \"parameter\" isValueChangeable = \"true\"",
                "causality = \"parameter\" isValueChangeable =\"false\"");
    }
    return (bool)(join(path, work, model, "_init.xml")
                  && write_file(path, text_a, length));
}

static int bad_model(const char *work)
{
    return printf("\"%s\"\ntrue\n\"\"\n{\"\", \"\"}\n\"[%s/model.mo:2:19-2:22:writable] Error: Variable y not found in scope RailSequence.\n\"\n",
                  work, work) < 0 ? 1 : 0;
}

/* What OpenModelica says when it assumes the start value of a state. */
static const char *start_warning(void)
{
    return mode("compile-warning")
        ? "Warning: Assuming fixed start value for the following 1 variables:\n         iSlow:VARIABLE(unit = \"A\" fixed = true )  type: Real\n"
        : "";
}

static int build(const char *self, const char *work, const char *model)
{
    char path[CP_PATH_CAP];
#ifdef COPPERLINE_TEST_WINDOWS
    static const char suffix[] = ".exe";
#else
    static const char suffix[] = "";
#endif
    if (!join(path, work, model, suffix) || !copy_self(self, path)
        || !write_list(work, model)) {
        return 1;
    }
    return printf("\"%s\"\ntrue\n\"\"\n{\"%s/%s\", \"%s_init.xml\"}\n\"%s\"\n",
                  work, work, model, model, start_warning()) < 0 ? 1 : 0;
}

static int compile(const char *self, const char *script)
{
    char work[CP_PATH_CAP];
    char model[NAME_CAP];
    char source[CP_PATH_CAP];
    size_t length = 0U;
    if (cp_platform_env_get("COPPERLINE_OMC_WORK", work, sizeof work)
            != CP_ENV_OK
        || !read_file(script, text_b, &length) || !model_name(text_b, model)
        || !cp_path_join(source, work, "model.mo")
        || cp_platform_path_kind(source) != CP_FS_FILE) {
        return 1;
    }
    if (mode("compile-error")) {
        return bad_model(work);
    }
    if (mode("no-compiler")) {
        return say("true\n\"\"\n{\"\", \"\"}\n\"Error: Error building simulator. Build log: /bin/sh: 1: make: not found\n\"")
            ? 0 : 1;
    }
    if (mode("no-output")) {
        return say("true\n\"\"\n{\"\", \"\"}\n\"\"") ? 0 : 1;
    }
    if (mode("compile-hang")) {
        return hang();
    }
    if (mode("compile-crash")) {
        return crash();
    }
    if (mode("compile-flood")) {
        return flood();
    }
    return build(self, work, model);
}

/* The compiled model */

static double *find_value(Values *values, const char *name, size_t length)
{
    for (size_t i = 0U; i < values->count; ++i) {
        if (strlen(values->names[i]) == length
            && strncmp(values->names[i], name, length) == 0) {
            return &values->values[i];
        }
    }
    return NULL;
}

/* Read items name=value. With add, a new name gets a place. The name of an
 * unknown item, or NULL, is the result. A line without its end is ignored, as
 * OpenModelica does. */
static const char *read_values(const char *text, size_t length, bool add,
                               Values *values)
{
    size_t at = 0U;
    while (at < length) {
        const size_t name = at;
        while (at < length && text[at] != '=') {
            at++;
        }
        size_t end = at;
        while (end < length && text[end] != ' ' && text[end] != '\n') {
            end++;
        }
        if (at >= length || end >= length) {
            return NULL;
        }
        double *value = find_value(values, &text[name], at - name);
        if (value == NULL && add && values->count < (size_t)MAX_NAMES
            && at - name < (size_t)NAME_CAP) {
            for (size_t i = 0U; i < at - name; ++i) {
                values->names[values->count][i] = text[name + i];
            }
            values->names[values->count][at - name] = '\0';
            value = &values->values[values->count];
            values->count++;
        }
        if (value == NULL) {
            return &text[name];
        }
        *value = strtod(&text[at + 1U], NULL);
        at = end + 1U;
    }
    return NULL;
}

static bool same_number(double left, double right)
{
    const double difference = left > right ? left - right : right - left;
    return (bool)(difference < 1e-12);
}

static bool same_values(const Values *left, const Values *right)
{
    for (size_t i = 0U; i < left->count; ++i) {
        if (!same_number(left->values[i], right->values[i])) {
            return false;
        }
    }
    return true;
}

/* The first line of the index has each parameter and its default. Each other
 * line has a file and the parameters that are not the default. */
static bool find_record(const char *index, const Values *wanted,
                        const Values *defaults, char out[CP_NAME_CAP])
{
    const char *line = strchr(index, '\n');
    while (line != NULL && line[1] != '\0') {
        Values values = *defaults;
        const char *start = line + 1;
        const char *end = strchr(start, '\n');
        const size_t name = strcspn(start, " \n");
        if (end == NULL || name >= (size_t)CP_NAME_CAP) {
            return false;
        }
        const char *items = start + name + (start[name] == ' ' ? 1U : 0U);
        const size_t size = items > end ? 0U : (size_t)(end - items) + 1U;
        if (size > 1U && read_values(items, size, false, &values) != NULL) {
            return false;
        }
        if (same_values(&values, wanted)) {
            for (size_t i = 0U; i < name; ++i) {
                out[i] = start[i];
            }
            out[name] = '\0';
            return true;
        }
        line = end;
    }
    return false;
}

/* What the program says and does about a value of a parameter. */
static bool take_overrides(const char *path, Values *values)
{
    size_t length = 0U;
    if (path == NULL) {
        return true;
    }
    if (!read_file(path, text_b, &length) || length == 0U) {
        (void)say("LOG_ASSERT        | debug   | simulation_input_xml.c: could not read overrideFile");
        return false;
    }
    const char *unknown = read_values(text_b, length, false, values);
    if (unknown != NULL) {
        return (bool)(printf("LOG_STDOUT        | warning | simulation_input_xml.c: override variable name not found in model: %.*s\n",
                             (int)strcspn(unknown, "="), unknown) >= 0);
    }
    for (size_t i = 0U; i < values->count; ++i) {
        if (same_number(values->values[i], 0.0) && strstr(text_b, values->names[i]) != NULL
            && printf("LOG_STDOUT        | warning | You are overriding %s with a small value or zero.\n|                 | |       | This could lead to numerically dirty solutions or divisions by zero if not tearingStrictness=veryStrict.\n",
                      values->names[i]) < 0) {
            return false;
        }
    }
    return true;
}

/* Find the record for these parameters and read it into text_a. */
static bool load_record(const char *overrides, size_t *length)
{
    static Values defaults; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    char path[CP_PATH_CAP];
    char name[CP_NAME_CAP];
    size_t size = 0U;
    if (!cp_path_join(path, recorded, "index.txt")
        || !read_file(path, text_a, &size)) {
        return false;
    }
    const char *end = strchr(text_a, '\n');
    if (end == NULL
        || read_values(text_a, (size_t)(end - text_a) + 1U, true, &defaults)
            != NULL) {
        return false;
    }
    Values wanted = defaults;
    if (!take_overrides(overrides, &wanted)) {
        return false;
    }
    if (!find_record(text_a, &wanted, &defaults, name)) {
        (void)say("LOG_ASSERT        | debug   | The stub has no record for these parameters.");
        return false;
    }
    return (bool)(cp_path_join(path, recorded, name)
                  && read_file(path, text_a, length));
}

static char *line_start(char *text, unsigned number)
{
    char *at = text;
    for (unsigned i = 0U; i < number && at != NULL; ++i) {
        at = strchr(at, '\n');
        at = at == NULL ? NULL : at + 1;
    }
    return at;
}

/* Change the values in text_a, and return their new size. */
static size_t change_series(size_t length)
{
    char *middle = line_start(text_a, 100U);
    if (middle == NULL) {
        return length;
    }
    if (mode("nan")) {
        char *value = strchr(middle, ',');
        if (value != NULL && strcspn(value + 1, ",\n") >= 3U) {
            value[1] = 'n';
            value[2] = 'a';
            value[3] = 'n';
            for (char *at = value + 4; *at != ',' && *at != '\n'; ++at) {
                *at = ' ';
            }
        }
        return length;
    }
    if (mode("missing-column")) {
        replace(text_a, "\"v33\"", "\"v3x\"");
        return length;
    }
    if (mode("early-stop")) {
        return (size_t)(middle - text_a);
    }
    return mode("truncated") ? (size_t)(middle - text_a) + 5U : length;
}

static bool write_big(const char *path)
{
    FILE *file = fopen(path, "ab");
    if (file == NULL) {
        return false;
    }
    bool good = true;
    for (unsigned i = 0U; good && i < (unsigned)BIG_BYTES / 10U; ++i) {
        good = (bool)(fputs("0.02,5,3.\n", file) != EOF);
    }
    return (bool)(fclose(file) == 0 && good);
}

static int failed_assertion(void)
{
    return say(good_start)
        && say("LOG_ASSERT        | info    | The following assertion has been violated at time 0.010000")
        && say("LOG_ASSERT        | error   | No event found, but assert was triggered. Throwing now!")
        ? 255 : 1;
}

static int failed_solver(void)
{
    return say(good_start)
        && say("LOG_STDOUT        | info    | ##IDA## -1 error occurred at time = 0.00499999868080744")
        && say("LOG_STDOUT        | info    | model terminate | Integrator failed. | Simulation terminated at time 0.005")
        ? 254 : 1;
}

static int special_run(void)
{
    if (mode("run-hang")) {
        return hang();
    }
    if (mode("run-crash")) {
        return crash();
    }
    if (mode("run-flood")) {
        return flood();
    }
    if (mode("assertion")) {
        return failed_assertion();
    }
    if (mode("not-converged")) {
        return failed_solver();
    }
    return -1;
}

static int simulate(const char *series, const char *overrides)
{
    size_t length = 0U;
    const int special = special_run();
    if (special >= 0) {
        return special;
    }
    if (!load_record(overrides, &length)) {
        return 1;
    }
    length = change_series(length);
    if ((!mode("no-series") && !write_file(series, text_a, length))
        || (mode("big-series") && !write_big(series))) {
        return 1;
    }
    if (mode("ignored-parameter")
        && !say("LOG_STDOUT        | warning | It is not possible to override the following quantity: tDelay")) {
        return 1;
    }
    if (mode("terminate")
        && !say("[model.mo:1:76-1:91:writable]\nLOG_STDOUT        | info    | Simulation call terminate() at time 0.010000")) {
        return 1;
    }
    return say(good_start) && (mode("no-end") || say(good_end)) ? 0 : 1;
}

/* Keep a behaviour for one run only in that run. */
static void select_mode(const char *series)
{
    char *mark = strchr(stub_mode, '@');
    char wanted[CP_NAME_CAP];
    CpText text;
    if (mark == NULL) {
        return;
    }
    cp_text_init(&text, wanted, sizeof wanted);
    cp_text_add(&text, "run-");
    cp_text_add(&text, mark + 1);
    cp_text_add(&text, ".csv");
    *mark = '\0';
    if (series == NULL || strstr(series, wanted) == NULL) {
        stub_mode[0] = '\0';
    }
}

static const char *argument(int argc, char **argv, const char *flag)
{
    const size_t size = strlen(flag);
    for (int i = 1; i < argc; ++i) {
        if (strncmp(argv[i], flag, size) == 0) {
            return argv[i] + size;
        }
    }
    return NULL;
}

/* The environment */

/* OPENMODELICALIBRARY is an empty directory in the private directory. */
static bool private_library(const char *work)
{
    char library[CP_PATH_CAP];
    char wanted[CP_PATH_CAP];
    char names[2][CP_NAME_CAP];
    size_t count = 0U;
    return (bool)(cp_platform_env_get("OPENMODELICALIBRARY", library,
                                      sizeof library) == CP_ENV_OK
        && cp_path_join(wanted, work, "no-library")
        && cp_text_is(library, wanted)
        && cp_platform_list_names(library, names, 2U, &count) == CP_SCAN_OK
        && count == 0U);
}

/* Return the first variable that is not as the engine promises, or NULL. */
static const char *wrong_variable(void)
{
    static const char *const places[] = {"HOME", "TMPDIR", "TMP", "TEMP"};
    static const char *const removed[] = {"MAKEFLAGS", "GNUMAKEFLAGS",
        "MAKEFILES", "OMC_CFLAGS_OPTIMIZATION", "OMC_LDFLAGS_LINK_TYPE"};
    char work[CP_PATH_CAP];
    char value[CP_PATH_CAP];
    if (cp_platform_env_get("COPPERLINE_OMC_WORK", work, sizeof work)
            != CP_ENV_OK
        || strstr(work, "copperline-simulation-") == NULL
        || cp_platform_path_kind(work) != CP_FS_DIR) {
        return "COPPERLINE_OMC_WORK";
    }
    for (size_t i = 0U; i < sizeof places / sizeof places[0]; ++i) {
        if (cp_platform_env_get(places[i], value, sizeof value) != CP_ENV_OK
            || !cp_text_is(value, work)) {
            return places[i];
        }
    }
    for (size_t i = 0U; i < sizeof removed / sizeof removed[0]; ++i) {
        if (cp_platform_env_get(removed[i], value, sizeof value)
            != CP_ENV_ABSENT) {
            return removed[i];
        }
    }
    /* The messages must be in English, and a language list is not permitted. */
    if (cp_platform_env_get("LC_ALL", value, sizeof value) != CP_ENV_OK
        || !cp_text_is(value, "C")) {
        return "LC_ALL";
    }
    if (cp_platform_env_get("LANGUAGE", value, sizeof value)
        != CP_ENV_ABSENT) {
        return "LANGUAGE";
    }
    return private_library(work) ? NULL : "OPENMODELICALIBRARY";
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        return 2;
    }
    const char *wrong = wrong_variable();
    if (wrong != NULL) {
        (void)say("The stub found a wrong environment variable:");
        (void)say(wrong);
        return 3;
    }
    const char *series = argument(argc, argv, "-r=");
    if (cp_platform_env_get("COPPERLINE_OMC_STUB", stub_mode, sizeof stub_mode)
        != CP_ENV_OK) {
        stub_mode[0] = '\0';
    }
    select_mode(series);
    if (cp_text_is(argv[1], "--version")) {
        if (mode("version-hang")) {
            return hang();
        }
        return say(mode("no-version") ? "unknown" : "v1.28.0-dev.beta.2+cmake")
            ? 0 : 1;
    }
    if (cp_platform_env_get("COPPERLINE_OMC_RECORDED", recorded,
                            sizeof recorded) != CP_ENV_OK) {
        return 2;
    }
    if (series != NULL) {
        return simulate(series, argument(argc, argv, "-overrideFile="));
    }
    return compile(argv[0], argv[1]);
}
