/* Bounded parser fuzz harness for the owned C11 engine.
 * Usage: copperline-fuzz-parser <mode> [work-directory]
 * The input is read from standard input and bounded to 1 MiB. Modes:
 *   json-project json-profile sheet sheet-header adapter
 *   library-sym-table library-fp-table library-symbol library-footprint board
 * Library modes write the input under the supplied work directory and call the
 * public library validator, including its streaming lexer and read budgets.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/board.h"
#include "../src/board_edit.h"
#include "../src/cp_limits.h"
#include "../src/json_parse.h"
#include "../src/kicad_adapter.h"
#include "../src/sexpr.h"

enum { CP_FUZZ_INPUT_CAP = 1048576 };

/* The harness keeps one bounded input buffer for the lifetime of the process. */
static char fuzz_input[CP_FUZZ_INPUT_CAP + 1U]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static bool mode_is(const char *mode, const char *expected)
{
    return strcmp(mode, expected) == 0;
}

static void clear_bytes(void *dst, size_t len)
{
    unsigned char *bytes = dst;
    for (size_t i = 0U; i < len; ++i) {
        bytes[i] = 0U;
    }
}

static bool write_work_file(const char *work, const char *relative, // NOLINT(bugprone-easily-swappable-parameters)
                            const char *data, size_t len)
{
    char path[CP_PATH_CAP];
    int written = snprintf(path, sizeof path, "%s/%s", work, relative);
    if (written < 0 || (size_t)written >= sizeof path) {
        return false;
    }
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        return false;
    }
    bool ok = (bool)((len == 0U) || (fwrite(data, 1U, len, file) == len));
    if (fclose(file) != 0) {
        ok = false;
    }
    return ok;
}

static void fuzz_json(size_t len, CpJsonSchema schema, unsigned *sink)
{
    JsonFacts facts;
    cp_json_facts_init(&facts);
    bool parsed = cp_json_parse(fuzz_input, len, schema, &facts);
    *sink ^= (unsigned)parsed;
    *sink ^= (unsigned)facts.invalid;
    *sink ^= (unsigned)facts.duplicate;
    *sink ^= (unsigned)facts.limit_exceeded;
    *sink ^= (unsigned)facts.project_version;
}

static void fuzz_sheet(size_t len, unsigned *sink)
{
    ParsedChildSheet children[CP_MAX_SHEETS];
    ParsedPart parts[CP_MAX_PARTS];
    ParsedLabel labels[CP_MAX_LABELS];
    clear_bytes(children, sizeof children);
    clear_bytes(parts, sizeof parts);
    clear_bytes(labels, sizeof labels);
    SheetParseResult result;
    clear_bytes(&result, sizeof result);
    result.children = children;
    result.child_cap = CP_MAX_SHEETS;
    result.parts = parts;
    result.part_cap = CP_MAX_PARTS;
    result.labels = labels;
    result.label_cap = CP_MAX_LABELS;
    CpSexprStatus status = cp_sheet_parse(fuzz_input, len, "Device:R", &result);
    *sink ^= (unsigned)status;
    *sink ^= (unsigned)result.version;
    *sink ^= (unsigned)result.child_count;
    *sink ^= (unsigned)result.part_count;
    *sink ^= (unsigned)result.label_count;
}

static void fuzz_sheet_header(size_t len, unsigned *sink)
{
    unsigned version = 0U;
    char uuid[CP_UUID_CAP];
    clear_bytes(uuid, sizeof uuid);
    CpSexprStatus status = cp_sheet_header(fuzz_input, len, &version, uuid);
    *sink ^= (unsigned)status;
    *sink ^= version;
    *sink ^= (unsigned char)uuid[0];
}

static void fuzz_adapter(size_t len, unsigned *sink)
{
    char version[CP_VERSION_CAP];
    char commit[CP_COMMIT_CAP];
    clear_bytes(version, sizeof version);
    clear_bytes(commit, sizeof commit);
    bool version_ok = cp_adapter_parse_version(fuzz_input, len, version);
    bool commit_ok = cp_adapter_parse_commit(fuzz_input, len, commit);
    *sink ^= (unsigned)version_ok;
    *sink ^= (unsigned)commit_ok;
    CpBuildId build;
    build.version = (version[0] != '\0') ? version : fuzz_input;
    build.commit = (commit[0] != '\0') ? commit : fuzz_input;
    char status[24];
    bool supported = false;
    cp_adapter_classify(&build, status, &supported);
    *sink ^= (unsigned)supported;
    *sink ^= (unsigned char)status[0];
    bool tested = cp_adapter_is_tested_build(fuzz_input, fuzz_input);
    *sink ^= (unsigned)tested;
    size_t count = cp_adapter_tested_build_count();
    *sink ^= (unsigned)count;
}

static int fuzz_library(const char *mode, const char *work, size_t len, // NOLINT(bugprone-easily-swappable-parameters)
                        unsigned *sink)
{
    if (work == NULL) {
        return 2;
    }
    bool symbols = (bool)(mode_is(mode, "library-sym-table")
                          || mode_is(mode, "library-symbol"));
    bool table = (bool)(mode_is(mode, "library-sym-table")
                        || mode_is(mode, "library-fp-table"));
    const char *relative = NULL;
    if (table) {
        relative = symbols ? "template/sym-lib-table" : "template/fp-lib-table";
    } else {
        relative = symbols
            ? "symbols/Device.kicad_sym"
            : "footprints/Resistor_SMD.pretty/R_0603_1608Metric.kicad_mod";
    }
    if (!write_work_file(work, relative, fuzz_input, len)) {
        return 2;
    }
    CpLibReport report;
    clear_bytes(&report, sizeof report);
    cp_adapter_check_library(work, symbols, &report);
    *sink ^= (unsigned)report.status;
    *sink ^= report.table_format;
    *sink ^= report.sample_format;
    *sink ^= (unsigned)report.sample_found;
    *sink ^= (unsigned)report.fingerprint_valid;
    return 0;
}

/* Read a board and edit the track with the UUID "a". The edit must give a board
 * that the reader accepts again. A crash tells the fuzzer that it does not. */
static int fuzz_board(size_t len, unsigned *sink)
{
    static CpBoardInfo info; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    static CpBoardInfo after; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    CpBoardQuery query = {"a", NULL, 0U};
    CpBoardTrack track;
    CpError error;
    bool ok = cp_board_read(fuzz_input, len, &query, &info, &error);
    *sink ^= (unsigned)ok;
    *sink ^= (unsigned)info.unknown.total;
    if (!ok || !cp_board_track_read(fuzz_input, &info, &track, &error)) {
        return 0;
    }
    CpBoardWorkspace work = {fuzz_input, sizeof fuzz_input, len, 0U, NULL, 0U};
    CpBoardEdit edit = {track.width_start, track.width_end, "0.125"};
    if (!cp_board_edit_apply(&work, &edit, &query, &info, &after, &error)) {
        if (work.capacity - len >= sizeof "0.125") {
            abort();
        }
        return 0;
    }
    ok = (bool)(cp_board_read(work.data, work.len, &query, &after, &error)
                && cp_board_track_read(work.data, &after, &track, &error)
                && track.width == 125000);
    if (!ok) {
        abort();
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 2 || argv[1] == NULL) {
        return 2;
    }
    const char *mode = argv[1];
    size_t len = fread(fuzz_input, 1U, CP_FUZZ_INPUT_CAP, stdin);
    if (ferror(stdin) != 0) {
        return 2;
    }
    fuzz_input[len] = '\0';
    unsigned sink = 0U;
    int status = 0;
    if (mode_is(mode, "json-project")) {
        fuzz_json(len, CP_JSON_PROJECT, &sink);
    } else if (mode_is(mode, "json-profile")) {
        fuzz_json(len, CP_JSON_PROFILE, &sink);
    } else if (mode_is(mode, "sheet")) {
        fuzz_sheet(len, &sink);
    } else if (mode_is(mode, "sheet-header")) {
        fuzz_sheet_header(len, &sink);
    } else if (mode_is(mode, "adapter")) {
        fuzz_adapter(len, &sink);
    } else if (mode_is(mode, "library-sym-table")
               || mode_is(mode, "library-fp-table")
               || mode_is(mode, "library-symbol")
               || mode_is(mode, "library-footprint")) {
        status = fuzz_library(mode, argc >= 3 ? argv[2] : NULL, len, &sink);
    } else if (mode_is(mode, "board")) {
        status = fuzz_board(len, &sink);
    } else {
        return 2;
    }
    if (status != 0) {
        return status;
    }
    if (sink == 0xFFFFFFFFU) {
        return 1;
    }
    return 0;
}
