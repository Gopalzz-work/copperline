/* Bounded parser fuzz harness for the owned C11 engine.
 * Usage: copperline-fuzz-parser <mode> [work-directory]
 * The input is read from standard input and bounded to 1 MiB. Modes:
 *   json-project json-profile json-scan circuit-json requirements-json
 *   sheet sheet-header adapter
 *   library-sym-table library-fp-table library-symbol library-footprint
 * json-scan drives the shared schema-neutral JSON scanner. circuit-json
 * drives the Circuit JSON importer within the documented 1 MiB limit.
 * requirements-json calls the bounded requirements JSON loader.
 * Library modes write the input under the supplied work directory and call the
 * public library validator, including its streaming lexer and read budgets.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "../src/circuit.h"
#include "../src/cp_limits.h"
#include "../src/json_parse.h"
#include "../src/json_scan.h"
#include "../src/kicad_adapter.h"
#include "../src/requirements.h"
#include "../src/sexpr.h"

enum { CP_FUZZ_INPUT_CAP = 1048576 };

/* The harness keeps one bounded input buffer and one bounded parsed document
 * for the lifetime of the process. */
static char fuzz_input[CP_FUZZ_INPUT_CAP + 1U]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpCircuitWorkspace fuzz_circuit_workspace; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpCircuitGraph fuzz_circuit_graph; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpRequirementsDocument fuzz_document; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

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

static void fuzz_json_scan(size_t len, unsigned *sink)
{
    CpJsonScanner scanner;
    CpJsonScanLimits limits;
    CpJsonToken token;
    char decoded[64];
    clear_bytes(&scanner, sizeof scanner);
    clear_bytes(&limits, sizeof limits);
    clear_bytes(&token, sizeof token);
    clear_bytes(decoded, sizeof decoded);
    cp_json_scan_limits_default(&limits);
    CpJsonScanStatus status = cp_json_scan_init(&scanner, fuzz_input, len,
                                                &limits);
    *sink ^= (unsigned)status;
    for (size_t step = 0U;
         status == CP_JSON_SCAN_OK
         && step <= (size_t)CP_JSON_SCAN_TOKEN_CAP;
         ++step) {
        status = cp_json_scan_next(&scanner, &token, decoded,
                                   sizeof decoded);
        *sink ^= (unsigned)status;
        *sink ^= (unsigned)token.kind;
        *sink ^= (unsigned)(token.offset & 0xFFU);
        *sink ^= (unsigned)(token.length & 0xFFU);
        *sink ^= (unsigned)(token.lexeme_len & 0xFFU);
        *sink ^= (unsigned)(token.decoded_len & 0xFFU);
        *sink ^= (unsigned)token.truncated;
        *sink ^= (unsigned)token.has_nul;
        *sink ^= (unsigned)(unsigned char)decoded[0];
    }
    *sink ^= (unsigned)(scanner.tokens & 0xFFU);
    *sink ^= (unsigned)scanner.depth;
    *sink ^= (unsigned)(scanner.pos & 0xFFU);
}

static void fuzz_circuit_json(size_t len, unsigned *sink)
{
    CpError error;
    clear_bytes(&error, sizeof error);
    cp_circuit_workspace_init(&fuzz_circuit_workspace);
    cp_circuit_graph_init(&fuzz_circuit_graph);
    bool ok = cp_circuit_import_json(fuzz_input, len, &fuzz_circuit_workspace,
                                     &fuzz_circuit_graph, &error);
    *sink ^= (unsigned)ok;
    *sink ^= (unsigned)error.status;
    *sink ^= (unsigned)(unsigned char)error.category[0];
    *sink ^= (unsigned)(unsigned char)error.reason[0];
    *sink ^= (unsigned)(fuzz_circuit_graph.component_count & 0xFFU);
    *sink ^= (unsigned)(fuzz_circuit_graph.pin_count & 0xFFU);
    *sink ^= (unsigned)(fuzz_circuit_graph.net_count & 0xFFU);
    *sink ^= (unsigned)(fuzz_circuit_graph.net_pin_count & 0xFFU);
}

static void fuzz_requirements(size_t len, unsigned *sink)
{
    CpRequirementsLoadStatus status = cp_requirements_load(
        fuzz_input, len, &fuzz_document);
    *sink ^= (unsigned)status;
    const char *name = cp_requirements_load_status_name(status);
    *sink ^= (unsigned char)((name != NULL) ? name[0] : '\0');
    *sink ^= fuzz_document.has_brief ? 1U : 0U;
    *sink ^= (unsigned char)fuzz_document.brief[0];
    *sink ^= (unsigned)fuzz_document.requirements.requirement_count;
    *sink ^= (unsigned)fuzz_document.resolution_count;
    for (size_t i = 0U; i < fuzz_document.requirements.requirement_count; ++i) {
        const CpRequirement *req = &fuzz_document.requirements.requirements[i];
        *sink ^= (unsigned char)req->id[0];
        *sink ^= (unsigned)req->source_count;
        *sink ^= (unsigned)req->case_count;
        *sink ^= (unsigned)req->verification_count;
        *sink ^= req->mandatory ? 1U : 0U;
    }
    for (size_t i = 0U; i < fuzz_document.resolution_count; ++i) {
        const CpResolutionTrace *trace = &fuzz_document.resolutions[i];
        *sink ^= (unsigned char)trace->requirement_id[0];
        *sink ^= (unsigned char)trace->condition_name[0];
        *sink ^= (unsigned)trace->resolved_mode;
    }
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
    } else if (mode_is(mode, "json-scan")) {
        fuzz_json_scan(len, &sink);
    } else if (mode_is(mode, "circuit-json")) {
        fuzz_circuit_json(len, &sink);
    } else if (mode_is(mode, "requirements-json")) {
        fuzz_requirements(len, &sink);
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
