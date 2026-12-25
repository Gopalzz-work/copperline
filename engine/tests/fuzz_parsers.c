/* Bounded parser fuzz harness for the owned C11 engine.
 * Usage: copperline-fuzz-parser <mode> [work-directory]
 * The input is read from standard input and bounded to 1 MiB. Modes:
 *   json-project json-profile json-scan circuit-json requirements-json
 *   sheet sheet-header adapter
 *   library-sym-table library-fp-table library-symbol library-footprint
 *   part-record part-binding klib-table klib-symbol klib-footprint
 *   mcp-message stock reference-design reference-binding part-import
 *   schematic-plan schematic-manifest schematic-sheet relayout-sheet rail-model
 *   netlist-xml rules-json expectation sheet-marks constraint-model
 *   circuit-bench spice-model spice-raw stress-model
 *   system-scenario system-model system-variables system-series
 *   variation-study variation-samples
 *   sheet-merge review-json decision-json
 *   drawings-sheet drawings-facts handoff-json
 * json-scan drives the shared schema-neutral JSON scanner. circuit-json
 * drives the Circuit JSON importer within the documented 1 MiB limit.
 * requirements-json calls the bounded requirements JSON loader.
 * part-record and part-binding call the part evidence loaders. The klib modes
 * call the readers of the installed symbol and footprint libraries.
 * mcp-message calls the reader of one MCP message and the argument decoder of
 * the named tool.
 * The reference modes call the loaders and the check of the reference circuits.
 * part-import converts one saved supplier response. A line --- starts the text
 * of the data sheet. Each draft must be a part record that the loader accepts.
 * schematic-plan and schematic-manifest call the loaders of the generation.
 * schematic-sheet reads a project in which each file is the input, and finds
 * its nets.
 * rail-model loads a rail model, joins it to the fixed board of
 * fuzz_rail_board.h, evaluates all rules and writes the report. It accepts each
 * review, because a changed number would make each review stale.
 * netlist-xml and rules-json read an export and a rules report of KiCad for a
 * fixed small project. rules-json also reads the settings of the rules check
 * from the same text. expectation and sheet-marks read those files and compare
 * them with themselves.
 * constraint-model loads the input as a constraint model or as a process
 * profile, with fixed files for the rest. It accepts each review, evaluates all
 * rules, and writes the report and both KiCad files.
 * stress-model does the same for a stress model, with the fixed rail model of
 * fuzz_stress.h.
 * circuit-bench, spice-model and spice-raw are in fuzz_simulate.c.
 * sheet-merge merges three sheets. The byte 0x1E is between two of them, and a
 * missing one is equal to the one before it.
 * review-json calls the reader of a review file. An accepted file must have only
 * inputs and earlier items that exist.
 * decision-json calls the reader of one record of the decisions. An accepted
 * record is written again, and the reader and the writer must agree about it.
 * drawings-sheet reads a sheet for a review and does all checks of its drawing.
 * drawings-facts reads a facts file and compares it with a small netlist.
 * handoff-json calls the reader of the list of a package. An accepted list has
 * only relative paths, and no path two times.
 * Library modes write the input under the supplied work directory and call the
 * public library validator, including its streaming lexer and read budgets.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/circuit.h"
#include "../src/cp_limits.h"
#include "../src/decision.h"
#include "../src/handoff_internal.h"
#include "../src/erc_report.h"
#include "../src/expectation.h"
#include "../src/json_parse.h"
#include "../src/json_scan.h"
#include "../src/kicad_adapter.h"
#include "../src/kicad_library.h"
#include "../src/library_convert.h"
#include "../src/mcp_message.h"
#include "../src/mcp_tools.h"
#include "../src/net_members.h"
#include "../src/netlist_read.h"
#include "../src/part_binding.h"
#include "../src/part_import.h"
#include "../src/part_import_report.h"
#include "../src/part_match.h"
#include "../src/part_record.h"
#include "../src/pcb.h"
#include "../src/rail.h"
#include "../src/relayout.h"
#include "../src/requirements.h"
#include "../src/drawings.h"
#include "../src/review_internal.h"
#include "../src/schem_plan.h"
#include "../src/schem_run.h"
#include "../src/sexpr.h"
#include "../src/sheet_marks.h"
#include "../src/sheet_merge.h"
#include "../src/sheet_pins.h"
#include "../src/sheet_read.h"
#include "../src/text.h"
#include "../src/sink.h"
#include "copperline_parts_fuzz.h"
#include "fuzz_pcb_board.h"
#include "fuzz_rail_board.h"
#include "fuzz_reference.h"
#include "fuzz_stock.h"
#include "fuzz_stress.h"
#include "../src/text.h"
#include "fuzz_system.h"
#include "fuzz_simulate.h"
#include "fuzz_vary.h"

enum { CP_FUZZ_INPUT_CAP = 1048576, CP_FUZZ_PINS_CAP = 8388608 };

/* The harness keeps one bounded input buffer and one bounded parsed document
 * for the lifetime of the process. */
static CpDrawings fuzz_drawings; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpPinWork fuzz_pins; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char fuzz_pin_text[CP_FUZZ_PINS_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char fuzz_input[CP_FUZZ_INPUT_CAP + 1U]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpCircuitWorkspace fuzz_circuit_workspace; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpCircuitGraph fuzz_circuit_graph; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpRequirementsDocument fuzz_document; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static CpJsonTree fuzz_tree; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpPartRecord fuzz_record; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpPartIssues fuzz_issues; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpPartBinding fuzz_binding; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpKlibTable fuzz_table; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpKlibReader fuzz_reader; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpKlibSymbol fuzz_symbol; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpConvertWork fuzz_convert; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpKlibFootprint fuzz_footprint; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSymbolMatch fuzz_match; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpFootprintMatch fuzz_land; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static CpImportWork fuzz_import_work; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpPartImport fuzz_import; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static CpMcpMessage fuzz_message; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpMcpArguments fuzz_arguments; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static CpRailRun fuzz_rail; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpPcbRun fuzz_pcb; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char fuzz_report[4096]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSchemPlan fuzz_plan; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSchemOld fuzz_old; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpReadProject fuzz_project; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpRelayout fuzz_relayout; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpContext fuzz_context; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char fuzz_changed[2U * CP_FUZZ_INPUT_CAP + 1U]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static CpSnapshot fuzz_snapshot; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpNetlistWork fuzz_netlist; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpErcWork fuzz_erc; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpExpectation fuzz_origin; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpExpectWork fuzz_expect; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpCompareWork fuzz_compare; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpComparison fuzz_result; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpMarks fuzz_marks; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpMergeList fuzz_merge_list; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpReview fuzz_review; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpReviewFile fuzz_review_file; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpDecision fuzz_decision; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpHandoffList fuzz_handoff; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char fuzz_again[CP_DECISION_BYTES + 1]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char fuzz_merged[2U * CP_FUZZ_INPUT_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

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
    /* Too large for the stack. The counts of the result limit each read. */
    static ParsedChildSheet children[CP_MAX_SHEETS];
    static ParsedPart parts[CP_MAX_PARTS];
    static ParsedLabel labels[CP_MAX_LABELS];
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

/* Return the mode of engine/parts with this name, or NULL. */
static const CpPartsFuzzMode *parts_mode(const char *mode)
{
    const size_t count = sizeof cp_parts_fuzz_modes / sizeof cp_parts_fuzz_modes[0];
    for (size_t i = 0U; i < count && cp_parts_fuzz_modes[i].name != NULL; i++) {
        if (mode_is(mode, cp_parts_fuzz_modes[i].name)) {
            return &cp_parts_fuzz_modes[i];
        }
    }
    return NULL;
}

static void fuzz_part_record(size_t len, unsigned *sink)
{
    CpPartLoadError error;
    CpPartLoadStatus status = cp_part_record_load(fuzz_input, len, &fuzz_tree,
                                                  &fuzz_record, &fuzz_issues,
                                                  &error);
    *sink ^= (unsigned)status;
    *sink ^= (unsigned)(unsigned char)error.reason[0];
    *sink ^= (unsigned)(fuzz_issues.count & 0xFFU);
    /* An accepted record also drives both comparisons. */
    clear_bytes(&fuzz_symbol, sizeof fuzz_symbol);
    clear_bytes(&fuzz_footprint, sizeof fuzz_footprint);
    for (size_t i = 0U; i < fuzz_record.pad_count; ++i) {
        const CpPartPad *pad = &fuzz_record.pads[i];
        CpKlibPin *pin = &fuzz_symbol.pins[i];
        CpKlibPad *land = &fuzz_footprint.pads[i];
        for (size_t k = 0U; k < sizeof pad->number; ++k) {
            pin->number[k] = pad->number[k];
            land->number[k] = pad->number[k];
        }
        pin->type = fuzz_record.pins[pad->pin].type;
        pin->unit = fuzz_record.pins[pad->pin].unit;
        land->x = (int64_t)(i % 7U) * 1000000;
        land->y = (int64_t)(i % 5U) * 1000000;
        fuzz_symbol.pin_count++;
        fuzz_footprint.pad_count++;
    }
    cp_part_match_symbol(&fuzz_record, &fuzz_symbol, true, &fuzz_match);
    cp_part_match_footprint(&fuzz_record, &fuzz_footprint, &fuzz_land);
    *sink ^= (unsigned)fuzz_match.status;
    *sink ^= (unsigned)(fuzz_land.findings.count & 0xFFU);
}

static void fuzz_part_binding(size_t len, unsigned *sink)
{
    CpPartLoadError error;
    char digest[32];
    bool loaded = cp_part_binding_load(fuzz_input, len, &fuzz_tree,
                                       &fuzz_binding, &error);
    *sink ^= (unsigned)loaded;
    *sink ^= (unsigned)(unsigned char)error.reason[0];
    *sink ^= (unsigned)cp_part_binding_digest(&fuzz_binding, digest);
}

/* Return the offset of the text after a line of three hyphens, or len. */
static size_t second_part(size_t len, size_t *first_len)
{
    for (size_t i = 0U; i + 5U <= len; ++i) {
        if (memcmp(&fuzz_input[i], "\n---\n", 5U) == 0) {
            *first_len = i;
            return i + 5U;
        }
    }
    *first_len = len;
    return len;
}

static bool fuzz_import_convert(size_t len)
{
    size_t first = 0U;
    size_t second = second_part(len, &first);
    CpImportWork *work = &fuzz_import_work;
    CpPartLoadError error;
    clear_bytes(&fuzz_import, sizeof fuzz_import);
    CpImportStatement *statement = &fuzz_import.statement;
    if (cp_import_filter(fuzz_input, first, "CPR330QN", work->kept,
                         sizeof work->kept, &work->kept_length) != NULL
        || cp_json_tree_parse(&work->tree, work->kept, work->kept_length)
               != CP_JSON_TREE_OK
        || !cp_import_index(&fuzz_input[second], len - second, &work->index)) {
        return false;
    }
    /* A request has the same fields as the first level of a response. */
    fuzz_import.has_age = cp_import_statement_read(&work->tree, statement,
                                                   &error);
    (void)memcpy(statement->manufacturer, "Copperline Test Parts", 22U);
    (void)memcpy(statement->part_number, "CPR330QN", 9U);
    const CpImportSource source = {&work->tree, &fuzz_input[second],
        len - second, &work->index, &work->other_pins};
    return (bool)(cp_import_convert(&source, statement, &fuzz_import.part,
                                    &fuzz_import.findings) == NULL);
}

static void fuzz_part_import(size_t len, unsigned *sink)
{
    CpImportWork *work = &fuzz_import_work;
    CpPartLoadError error;
    CpSink out;
    *sink ^= (unsigned)cp_import_has_credential(fuzz_input, len);
    if (!fuzz_import_convert(len)) {
        return;
    }
    cp_sink_buffer(&out, work->draft, sizeof work->draft);
    if (!cp_part_import_draft_write(&fuzz_import, &out)) {
        abort();
    }
    if (cp_sink_overflowed(&out)) {
        return;
    }
    fuzz_import.draft_length = out.len;
    if (cp_part_record_load(work->draft, out.len, &fuzz_tree, &fuzz_record,
                            &fuzz_issues, &error) != CP_PART_LOAD_OK) {
        abort();
    }
    cp_import_compare(&fuzz_import.statement, &fuzz_import.part, &fuzz_record,
                      &fuzz_import.comparison, &fuzz_import.findings);
    fuzz_import.outcome = CP_IMPORT_DRAFT;
    cp_sink_buffer(&out, work->response, sizeof work->response);
    if (!cp_part_import_report_write(&fuzz_import, work->draft, &out)) {
        abort();
    }
    *sink ^= (unsigned)(fuzz_import.findings.count & 0xFFU);
}

static void fuzz_klib_table(size_t len, unsigned *sink)
{
    *sink ^= (unsigned)cp_klib_table_parse(fuzz_input, len, true, &fuzz_table);
    *sink ^= (unsigned)(fuzz_table.count & 0xFFU);
    *sink ^= (unsigned)cp_klib_table_parse(fuzz_input, len, false,
                                           &fuzz_table);
    *sink ^= (unsigned)(cp_klib_table_find(&fuzz_table, "Device") & 0xFFU);
}

static void fuzz_klib_symbol(size_t len, unsigned *sink)
{
    CpKlibStatus status = cp_klib_reader_init(&fuzz_reader, fuzz_input, len);
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_SYMBOLS
                        && status == CP_KLIB_OK; ++i) {
        status = cp_klib_reader_next(&fuzz_reader, &fuzz_symbol);
        *sink ^= (unsigned)(fuzz_symbol.pin_count & 0xFFU);
    }
    *sink ^= (unsigned)status;
    if (fuzz_symbol.start < len) {
        *sink ^= (unsigned)cp_klib_symbol_at(fuzz_input, len,
                                             fuzz_symbol.start, &fuzz_symbol);
    }
    /* The comparison of a library before and after a conversion. */
    *sink ^= (unsigned)cp_library_same(fuzz_input, len, fuzz_input, len,
                                       &fuzz_convert);
}

static void fuzz_klib_footprint(size_t len, unsigned *sink)
{
    *sink ^= (unsigned)cp_klib_footprint_parse(fuzz_input, len,
                                               &fuzz_footprint);
    *sink ^= (unsigned)(fuzz_footprint.pad_count & 0xFFU);
}

/* Read one message. For a request, decode the arguments for each tool. */
static void fuzz_mcp_message(size_t len, unsigned *sink)
{
    cp_mcp_message_read(&fuzz_tree, fuzz_input, len, &fuzz_message);
    *sink ^= (unsigned)fuzz_message.kind;
    if (fuzz_message.kind != CP_MCP_REQUEST
        || fuzz_message.params == CP_JSON_TREE_NONE) {
        return;
    }
    int object = cp_json_tree_member(&fuzz_tree, fuzz_message.params,
                                     "arguments");
    for (size_t i = 0U; i < (size_t)CP_MCP_TOOL_COUNT; ++i) {
        CpError error;
        clear_bytes(&error, sizeof error);
        *sink ^= (unsigned)cp_mcp_arguments_read(
            &fuzz_tree, object, cp_mcp_tool_at(i), &fuzz_arguments, &error);
    }
}

static void fuzz_stock(size_t len, unsigned *sink)
{
    cp_fuzz_stock(fuzz_input, len, sink);
}

static void fuzz_schematic_plan(size_t len, unsigned *sink)
{
    CpPlanError error;
    *sink ^= (unsigned)cp_schem_plan_load(fuzz_input, len, &fuzz_tree,
                                          &fuzz_plan, &error);
    *sink ^= (unsigned)(unsigned char)error.reason[0];
    *sink ^= (unsigned)(cp_schem_plan_component(&fuzz_plan, "c") & 0xFFU);
}

static void fuzz_schematic_manifest(size_t len, unsigned *sink)
{
    *sink ^= (unsigned)cp_schem_old_load(fuzz_input, len, &fuzz_tree,
                                         &fuzz_old);
    *sink ^= (unsigned)(fuzz_old.count & 0xFFU);
}

/* context is the length of the input. */
static bool read_input(void *context, const char *name, char *text, size_t cap,
                       size_t *length)
{
    const size_t *len = context;
    if (name[0] == '\0' || *len >= cap) {
        return false;
    }
    (void)memcpy(text, fuzz_input, *len);
    text[*len] = '\0';
    *length = *len;
    return true;
}

static void fuzz_schematic_sheet(size_t len, unsigned *sink)
{
    size_t length = len;
    const CpReadSource source = {read_input, &length};
    CpSchemError error;
    clear_bytes(&error, sizeof error);
    if (cp_read_project(&fuzz_project, "fuzz", &source, &error)
        && cp_read_connect(&fuzz_project, &error)) {
        *sink ^= (unsigned)(fuzz_project.set_count & 0xFFU);
    }
    *sink ^= (unsigned)(unsigned char)error.error.reason[0];
}

static void fuzz_scenario_mode(size_t len, unsigned *sink)
{
    fuzz_system_scenario(fuzz_input, len, sink);
}

static void fuzz_model_mode(size_t len, unsigned *sink)
{
    fuzz_system_model(fuzz_input, len, sink);
}

static void fuzz_variables_mode(size_t len, unsigned *sink)
{
    fuzz_system_variables(fuzz_input, len, sink);
}

static void fuzz_series_mode(size_t len, unsigned *sink)
{
    fuzz_system_series(fuzz_input, len, sink);
}

static bool keep_changed(void *context, const char *data, size_t length)
{
    size_t *used = context;
    if (length >= sizeof fuzz_changed - *used) {
        return false;
    }
    (void)memcpy(&fuzz_changed[*used], data, length);
    *used += length;
    fuzz_changed[*used] = '\0';
    return true;
}

/* The changed root sheet. A child sheet has the input. */
typedef struct {
    size_t input;
    size_t changed;
} Lengths;

static bool read_changed(void *context, const char *name, char *text,
                         size_t cap, size_t *length)
{
    Lengths *lengths = context;
    if (strcmp(name, "fuzz.kicad_sch") != 0) {
        return read_input(&lengths->input, name, text, cap, length);
    }
    if (lengths->changed >= cap) {
        return false;
    }
    (void)memcpy(text, fuzz_changed, lengths->changed + 1U);
    *length = lengths->changed;
    return true;
}

/* Each sheet that passes all rules must have the same connections after the
 * change. A difference stops the process, so the fuzzer keeps the input. */
static void fuzz_relayout_sheet(size_t len, unsigned *sink)
{
    CpRelayout *r = &fuzz_relayout;
    Lengths lengths = {len, 0U};
    const CpReadSource before = {read_input, &lengths.input};
    const CpReadSource after = {read_changed, &lengths};
    clear_bytes(&r->error, sizeof r->error);
    r->context = &fuzz_context;
    (void)strcpy(fuzz_context.project_name, "fuzz");
    (void)strcpy(r->sheet, "fuzz.kicad_sch");
    if (!cp_relayout_read(r, &before, &r->before)
        || !cp_move_map_read(&r->map, fuzz_input, len, r->sheet, &r->error)) {
        *sink ^= (unsigned)(unsigned char)r->error.error.reason[0];
        return;
    }
    r->blocks.project = &r->project;
    r->blocks.file = &r->project.files[0];
    r->blocks.map = &r->map;
    r->blocks.error = &r->error;
    if (!cp_blocks_find(&r->blocks) || !cp_blocks_space(&r->blocks)
        || !cp_blocks_place(&r->blocks) || !cp_blocks_check(&r->blocks)) {
        *sink ^= (unsigned)(unsigned char)r->error.error.reason[0];
        return;
    }
    if (!cp_relayout_splice(&r->map, fuzz_input, len, keep_changed,
                            &lengths.changed)
        || !cp_relayout_read(r, &after, &r->after)
        || !cp_relayout_compare(r)) {
        abort();
    }
    *sink ^= (unsigned)(r->blocks.block_count & 0xFFU);
}

/* The fixed sources are valid, so a failure here is an error of the harness. */
static bool rail_sources(CpRailRun *run)
{
    CpPlanError error;
    CpRailFacts *facts = &run->facts;
    cp_circuit_workspace_init(&run->work.circuit);
    cp_circuit_graph_init(&facts->graph);
    return (bool)(cp_schem_plan_load(rail_plan, sizeof rail_plan - 1U,
                                     &fuzz_tree, &facts->plan, &error)
        && cp_circuit_import_json(rail_circuit, sizeof rail_circuit - 1U,
                                  &run->work.circuit, &facts->graph,
                                  &run->error.error)
        && cp_requirements_load(rail_requirements,
                                sizeof rail_requirements - 1U,
                                &facts->requirements) == CP_REQ_LOAD_OK);
}

static void fuzz_rail_model(size_t len, unsigned *sink)
{
    CpPlanError error;
    CpRailFacts *facts = &fuzz_rail.facts;
    CpSink report;
    if (!cp_rail_model_load(fuzz_input, len, &fuzz_tree, &facts->model,
                            &error)) {
        *sink ^= (unsigned)(unsigned char)error.reason[0];
        return;
    }
    if (!rail_sources(&fuzz_rail)) {
        abort();
    }
    if (!cp_rail_bind(facts, &fuzz_rail.error)) {
        *sink ^= (unsigned)(unsigned char)fuzz_rail.error.path[0];
        return;
    }
    cp_rail_bind_finish(facts);
    for (size_t i = 0U; i < facts->model.count; ++i) {
        facts->model.items[i].review = CP_RAIL_REVIEW_CURRENT;
    }
    cp_rail_evaluate(facts, NULL, &fuzz_rail.check);
    *sink ^= (unsigned)(fuzz_rail.check.counts.pass & 0xFFU);
    cp_sink_buffer(&report, fuzz_report, sizeof fuzz_report);
    *sink ^= (unsigned)cp_rail_report_write_sink(&fuzz_rail, &report);
}

/* The rail check of the fixed files. A failure here is an error of the harness,
 * and a constraint without a rail result is a valid state. */
static bool pcb_rail_check(void)
{
    CpPlanError error;
    CpRailRun *rail = &fuzz_pcb.rail;
    if (!cp_rail_model_load(pcb_rails, sizeof pcb_rails - 1U, &fuzz_tree,
                            &rail->facts.model, &error)
        || !rail_sources(rail) || !cp_rail_bind(&rail->facts, &rail->error)) {
        return false;
    }
    cp_rail_bind_finish(&rail->facts);
    for (size_t i = 0U; i < rail->facts.model.count; ++i) {
        rail->facts.model.items[i].review = CP_RAIL_REVIEW_CURRENT;
    }
    cp_rail_evaluate(&rail->facts, NULL, &rail->check);
    return true;
}

/* The input is the model, or the profile for the fixed model. */
static bool pcb_input(size_t len, CpPlanError *error)
{
    CpPcbModel *model = &fuzz_pcb.model;
    if (cp_pcb_model_load(fuzz_input, len, &fuzz_tree, model, error)) {
        return cp_pcb_profile_load(pcb_profile, sizeof pcb_profile - 1U,
                                   &fuzz_tree, model, error);
    }
    if (!cp_pcb_model_load(pcb_model, sizeof pcb_model - 1U, &fuzz_tree, model,
                           error)) {
        abort();
    }
    return cp_pcb_profile_load(fuzz_input, len, &fuzz_tree, model, error);
}

static void fuzz_constraint_model(size_t len, unsigned *sink)
{
    CpPlanError error;
    CpText out;
    CpSink report;
    if (!pcb_input(len, &error)) {
        *sink ^= (unsigned)(unsigned char)error.reason[0];
        return;
    }
    if (!pcb_rail_check()) {
        abort();
    }
    if (!cp_pcb_bind(&fuzz_pcb)) {
        *sink ^= (unsigned)(unsigned char)fuzz_pcb.path[0];
        return;
    }
    for (size_t i = 0U; i < fuzz_pcb.model.item_count; ++i) {
        fuzz_pcb.model.items[i].review = CP_RAIL_REVIEW_CURRENT;
    }
    cp_pcb_evaluate(&fuzz_pcb);
    *sink ^= (unsigned)(fuzz_pcb.check.counts.pass & 0xFFU);
    cp_sink_buffer(&report, fuzz_report, sizeof fuzz_report);
    *sink ^= (unsigned)cp_pcb_report_write_sink(&fuzz_pcb, &report);
    if (fuzz_pcb.check.ok) {
        cp_text_init(&out, fuzz_pcb.text, sizeof fuzz_pcb.text);
        *sink ^= (unsigned)cp_pcb_write_rules(&fuzz_pcb, &out);
        cp_text_init(&out, fuzz_pcb.text, sizeof fuzz_pcb.text);
        *sink ^= (unsigned)cp_pcb_write_project(&fuzz_pcb, &out);
    }
}

static void fuzz_stress_model(size_t len, unsigned *sink)
{
    fuzz_stress_text(fuzz_input, len, &fuzz_tree, sink);
}

typedef struct {
    const char *name;
    void (*run)(size_t len, unsigned *sink);
} PartMode;

/* Return false when the mode is not one of these modes. */
/* The project of the saved cases: one sheet used two times, and four symbols. */
static bool fuzz_hierarchy(void)
{
    static const char *const sheets[][3] = {
        {"/10000000-0000-4000-8000-000000000000", "", "dual.kicad_sch"},
        {"/10000000-0000-4000-8000-000000000000/20000000-0000-4000-8000-00000000000a",
         "A", "channel.kicad_sch"},
        {"/10000000-0000-4000-8000-000000000000/20000000-0000-4000-8000-00000000000b",
         "B", "channel.kicad_sch"}};
    static const struct {
        const char *reference;
        const char *library;
        const char *uuid;
        int sheet;
        unsigned unit;
    } parts[] = {
        {"U1", "Amplifier:LM358", "30000000-0000-4000-8000-000000000001", 0, 1U},
        {"U1", "Amplifier:LM358", "30000000-0000-4000-8000-000000000002", 1, 2U},
        {"R101", "Device:R", "30000000-0000-4000-8000-000000000003", 1, 1U},
        {"R201", "Device:R", "30000000-0000-4000-8000-000000000003", 2, 1U}};
    CpError error = {0};
    cp_context_init(&fuzz_context);
    for (size_t i = 0U; i < 3U; ++i) {
        CpSheetRecord *sheet = &fuzz_context.sheets[i];
        (void)cp_copy(sheet->path, sizeof sheet->path, sheets[i][0]);
        (void)cp_copy(sheet->name, sizeof sheet->name, sheets[i][1]);
        (void)cp_copy(sheet->file, sizeof sheet->file, sheets[i][2]);
    }
    fuzz_context.sheet_count = 3U;
    for (size_t i = 0U; i < 4U; ++i) {
        ParsedPart *part = &fuzz_context.parts[i];
        (void)cp_copy(part->reference, sizeof part->reference,
                      parts[i].reference);
        (void)cp_copy(part->library_id, sizeof part->library_id,
                      parts[i].library);
        (void)cp_copy(part->uuid, sizeof part->uuid, parts[i].uuid);
        part->unit = parts[i].unit;
        fuzz_context.part_sheet[i] = parts[i].sheet;
    }
    fuzz_context.part_count = 4U;
    return cp_netlist_hierarchy(&fuzz_context, &fuzz_snapshot, &fuzz_netlist,
                                &error);
}

static void fuzz_netlist_xml(size_t len, unsigned *sink)
{
    CpError error = {0};
    if (!fuzz_hierarchy()) {
        *sink = 0xFFFFFFFFU;
        return;
    }
    const bool good = cp_netlist_read(fuzz_input, len, "10.0.8", &fuzz_snapshot,
                                      &fuzz_netlist, &error);
    *sink ^= (unsigned)good ^ (unsigned)fuzz_snapshot.pin_count;
}

static void fuzz_rules_json(size_t len, unsigned *sink)
{
    CpError error = {0};
    if (!fuzz_hierarchy()) {
        *sink = 0xFFFFFFFFU;
        return;
    }
    const bool good = cp_erc_read(fuzz_input, len, "10.0.8", &fuzz_snapshot,
                                  &fuzz_erc, &error);
    *sink ^= (unsigned)good ^ (unsigned)fuzz_snapshot.item_count;
    CpError other = {0};
    const bool known = cp_erc_settings(fuzz_input, len, &fuzz_snapshot,
                                       &fuzz_erc, &other);
    cp_project_read(&fuzz_drawings.check.states.objects.project, fuzz_input,
                    len, &fuzz_erc.pull);
    *sink ^= (unsigned)known ^ (unsigned)fuzz_snapshot.setting_count;
}

/* An accepted file is equal to itself. */
static void fuzz_expectation(size_t len, unsigned *sink)
{
    CpError error = {0};
    const bool good = cp_expect_read(fuzz_input, len, &fuzz_snapshot,
                                     &fuzz_origin, &fuzz_expect, &error);
    if (good || fuzz_snapshot.component_count > 0U) {
        cp_compare_reset(&fuzz_result, CP_COMPARE_UPGRADE);
        cp_compare_findings(&fuzz_snapshot, &fuzz_snapshot, &fuzz_compare,
                            &fuzz_result);
        cp_compare_drawings(&fuzz_snapshot, &fuzz_snapshot, &fuzz_compare,
                            &fuzz_result);
    }
    if (good) {
        cp_compare_design(&fuzz_snapshot, &fuzz_snapshot, &fuzz_compare,
                          &fuzz_result);
        if (fuzz_result.count > 0U) {
            *sink = 0xFFFFFFFFU;
            return;
        }
    }
    *sink ^= (unsigned)good;
}

/* A sheet with all its pins must be readable. */
static bool complete_pins(size_t len)
{
    const CpPinSheet sheet = {fuzz_input, len, "a.kicad_sch", &fuzz_marks,
                              &fuzz_marks};
    size_t written = 0U;
    cp_pins_reset(&fuzz_pins);
    return (bool)(cp_pins_complete(&fuzz_pins, &sheet, fuzz_pin_text,
                                   sizeof fuzz_pin_text, &written) != CP_KLIB_OK
                  || written == 0U
                  || cp_marks_read(&fuzz_marks, fuzz_pin_text, written)
                      == CP_KLIB_OK);
}

static void fuzz_sheet_marks(size_t len, unsigned *sink)
{
    const CpKlibStatus status = cp_marks_read(&fuzz_marks, fuzz_input, len);
    if (status == CP_KLIB_OK) {
        cp_compare_reset(&fuzz_result, CP_COMPARE_UPGRADE);
        cp_marks_check(&fuzz_marks, "a", &fuzz_result);
        fuzz_result.count = 0U;
        cp_marks_compare(&fuzz_marks, &fuzz_marks, "a", &fuzz_result);
        if (fuzz_result.count > 0U || !complete_pins(len)) {
            *sink = 0xFFFFFFFFU;
            return;
        }
    }
    *sink ^= (unsigned)status;
}

/* Divide the input into three sheets. */
static void divide_input(size_t len, CpMergeText part[3])
{
    size_t start = 0U;
    for (size_t i = 0U; i < 3U; ++i) {
        size_t end = start;
        while (end < len && fuzz_input[end] != '\x1e') {
            end++;
        }
        if (i > 0U && start > len) {
            part[i] = part[i - 1U];
        } else {
            part[i] = (CpMergeText){&fuzz_input[start], end - start};
        }
        start = end + 1U;
    }
}

/* The merge must not fail its own check. A proposal without a change must keep
 * each byte of the current file. */
static void fuzz_sheet_merge(size_t len, unsigned *sink)
{
    CpMergeText part[3];
    CpError error;
    size_t length = 0U;
    divide_input(len, part);
    for (size_t proposal = 0U; proposal < 3U; proposal += 2U) {
        fuzz_merge_list.count = 0U;
        fuzz_merge_list.omitted = 0U;
        cp_error_clear(&error);
        const bool good = cp_sheet_merge("a", &part[0], &part[1],
            &part[proposal], NULL, cp_merge_work(), &fuzz_merge_list,
            fuzz_merged, sizeof fuzz_merged, &length, &error);
        const bool kept = (bool)(good && length == part[1].length
            && memcmp(fuzz_merged, part[1].text, length) == 0);
        if ((!good && cp_text_is(error.reason, "merge_failed"))
            || (good && proposal == 0U && !kept)) {
            *sink = 0xFFFFFFFFU;
            return;
        }
        *sink ^= (unsigned)good;
    }
}

/* True when the accepted file points only to things that exist. */
static bool review_is_closed(void)
{
    bool good = (bool)(fuzz_review.input_count <= (size_t)CP_REVIEW_MAX_INPUTS
        && fuzz_review.item_count < (size_t)CP_REVIEW_MAX_ITEMS);
    for (size_t i = 0U; good && i < fuzz_review.item_count; ++i) {
        const CpReviewItem *item = &fuzz_review.items[i];
        for (size_t k = 0U; k < item->after_count; ++k) {
            good = (bool)(good && item->after[k] < i);
        }
        for (size_t k = 0U; k < item->input_count; ++k) {
            good = (bool)(good && item->inputs[k] < fuzz_review.input_count);
        }
        good = (bool)(good && item->input_count > 0U);
    }
    for (size_t i = 0U; good && i < fuzz_review_file.result_count; ++i) {
        const CpReviewRow *result = &fuzz_review_file.results[i];
        for (size_t k = 0U; k < result->use_count; ++k) {
            good = (bool)(good
                && result->uses[k].input < fuzz_review.input_count);
        }
        good = (bool)(good && result->use_count > 0U
                      && result->has_measured == !result->claimed);
    }
    return good;
}

static void fuzz_review_json(size_t len, unsigned *sink)
{
    CpError error;
    char project[CP_NAME_CAP];
    cp_error_clear(&error);
    const bool good = cp_review_parse(fuzz_input, len, &fuzz_review,
                                      &fuzz_review_file, &error);
    const bool named = cp_review_parse_project(fuzz_input, len, project);
    /* An accepted file has a name, and a refused file has a reason. */
    if ((good && (!review_is_closed() || !named
                  || !cp_text_is(project, fuzz_review_file.project)))
        || (!good && error.reason[0] == '\0')) {
        *sink = 0xFFFFFFFFU;
        return;
    }
    *sink ^= (unsigned)good;
}

/* True for a text that has an end and is not empty. */
static bool decision_text_ok(const char *text, size_t cap)
{
    return (bool)(text[0] != '\0' && memchr(text, '\0', cap) != NULL);
}

/* True when the accepted record follows the rules of docs/review.md. */
static bool decision_is_complete(const CpDecision *d)
{
    const bool waiver = (bool)(d->action == CP_DECISION_WAIVE);
    bool good = (bool)(d->sequence >= 1U && d->target_count >= 1U
        && d->target_count <= (size_t)CP_DECISION_TARGETS
        && (!waiver || d->target_count == 1U)
        && cp_sha256_text_ok(d->manifest) && cp_decision_date_ok(d->date)
        && decision_text_ok(d->reviewer, sizeof d->reviewer)
        && (d->action == CP_DECISION_APPROVE
            || decision_text_ok(d->reason, sizeof d->reason))
        && (!waiver || decision_text_ok(d->risk, sizeof d->risk))
        && waiver == (d->expires[0] != '\0'));
    for (size_t i = 0U; good && i < d->target_count; ++i) {
        good = (bool)(cp_sha256_text_ok(d->targets[i].digest)
            && decision_text_ok(d->targets[i].id, sizeof d->targets[i].id));
    }
    return good;
}

static void fuzz_decision_json(size_t len, unsigned *sink)
{
    CpError error;
    size_t first = 0U;
    size_t second = 0U;
    cp_error_clear(&error);
    if (!cp_decision_parse(fuzz_input, len, &fuzz_decision, &error)) {
        /* A refused record has a reason, and nothing of it stays. */
        *sink = error.reason[0] == '\0' || fuzz_decision.target_count != 0U
            ? 0xFFFFFFFFU : 0U;
        return;
    }
    bool good = decision_is_complete(&fuzz_decision);
    /* A file with other escapes can be shorter than the bytes of the writer. */
    if (good && cp_decision_write(&fuzz_decision, fuzz_merged,
                    (size_t)CP_DECISION_BYTES + 1U, &first, &error)) {
        good = (bool)(cp_decision_parse(fuzz_merged, first, &fuzz_decision,
                                        &error)
            && cp_decision_write(&fuzz_decision, fuzz_again, sizeof fuzz_again,
                                 &second, &error)
            && first == second && memcmp(fuzz_merged, fuzz_again, first) == 0);
    }
    *sink = good ? 1U : 0xFFFFFFFFU;
}

/* A review of one sheet. Its netlist has U1 with four pins and R1. */
static bool start_drawings(void)
{
    static const struct {
        size_t part;
        size_t net;
        const char *number;
    } pins[] = {{0U, 0U, "1"}, {0U, 1U, "2"}, {0U, 2U, "3"}, {0U, 2U, "4"},
                {1U, 0U, "1"}, {1U, 1U, "2"}};
    static const char *const nets[] = {"/VCC", "/A/OUT", "Net-(U1-Pad3)"};
    static const char *const parts[] = {"U1", "R1"};
    CpDrawings *r = &fuzz_drawings;
    CpSnapshot *s = &r->check.sides[0].snapshot;
    r->context = &fuzz_context;
    r->file_count = 1U;
    r->link_count = 0U;
    r->instance_count = 1U;
    r->finding_count = 0U;
    r->listed_warnings = 0U;
    r->word_used = 1U;
    r->instances[0].file = 0U;
    cp_error_clear(&r->error);
    cp_snap_reset(s);
    for (size_t i = 0U; i < sizeof parts / sizeof parts[0]; ++i) {
        CpSnapComponent *part = cp_snap_add_component(s);
        if (part == NULL) {
            return false;
        }
        part->reference = cp_snap_store(s, parts[i]);
        part->fitted = i == 0U;
    }
    for (size_t i = 0U; i < sizeof nets / sizeof nets[0]; ++i) {
        CpSnapNet *net = cp_snap_add_net(s);
        if (net == NULL) {
            return false;
        }
        net->name = cp_snap_store(s, nets[i]);
    }
    for (size_t i = 0U; i < sizeof pins / sizeof pins[0]; ++i) {
        CpSnapPin *pin = cp_snap_add_pin(s);
        if (pin == NULL) {
            return false;
        }
        pin->component = pins[i].part;
        pin->net = pins[i].net;
        pin->number = cp_snap_store(s, pins[i].number);
        s->nets[pin->net].pins++;
    }
    cp_drawings_nets(r);
    return true;
}

/* The names of the nets, along the wires and along the buses. */
static unsigned follow_names(const CpRvMap *map)
{
    static const CpRvLines lines[] = {CP_RV_WIRES, CP_RV_BUSES,
                                      CP_RV_ALL_LINES};
    unsigned found = 0U;
    for (size_t i = 0U; i < 3U; ++i) {
        const size_t count = cp_rv_follow(map, lines[i]);
        for (size_t k = 0U; k < count; ++k) {
            const CpRvDriver driver = cp_rv_driver(k);
            found ^= (unsigned)(unsigned char)driver.name[0]
                ^ (unsigned)(unsigned char)driver.uuid[0]
                ^ (unsigned)driver.group;
        }
    }
    return found;
}

/* Findings of KiCad at the first objects of the sheet, one rule after another. */
static bool add_net_findings(CpSnapshot *s, const CpRvMap *map)
{
    const size_t rules = cp_rule_inputs_count();
    CpSnapSheet *sheet = cp_snap_add_sheet(s);
    if (sheet == NULL) {
        return false;
    }
    sheet->path = cp_snap_store(s, "/r");
    sheet->file = cp_snap_store(s, "f");
    for (size_t i = 0U; i < 4U * rules && i < map->item_count; ++i) {
        CpSnapFinding *finding = cp_snap_add_finding(s);
        CpSnapItem *item = cp_snap_add_item(s);
        if (finding == NULL || item == NULL) {
            return false;
        }
        finding->rule = cp_snap_store(s, cp_rule_inputs_at(i % rules)->rule);
        finding->sheet = sheet->path;
        finding->text = cp_snap_store(s, i % 2U == 0U ? "Pin with " : "Net");
        item->uuid = cp_snap_store(s, cp_rv_word(map, map->items[i].uuid));
        item->text = cp_snap_store(s, "Symbol U1 Pin 1 [A]");
        item->x = map->items[i].x;
        item->y = map->items[i].y;
    }
    return true;
}

/* The reader of the names accepts more sheets than that of the drawings. */
static unsigned follow_members(CpDrawings *r, size_t len)
{
    CpSnapshot *s = &r->check.sides[0].snapshot;
    CpNetMembers *members = &r->check.members;
    CpFindingStates *states = &r->check.states;
    if (cp_rv_names_read(&r->map, fuzz_input, len) != CP_KLIB_OK
        || !add_net_findings(s, &r->map)) {
        return 0U;
    }
    const CpNetSheet sheet = {s, &r->map, NULL, &r->check.places, 0U};
    cp_members_start(members, s);
    cp_findings_start(states, s);
    cp_project_read(&states->objects.project, fuzz_input, len,
                    &r->check.erc_work.pull);
    cp_project_table(&states->objects.project, CP_TABLE_SYMBOLS, fuzz_input, len,
                     &r->check.sides[0].files);
    cp_findings_text(states, "f", fuzz_input, len, false);
    cp_net_read_places(&sheet);
    cp_members_sheet(members, &sheet, "f", false);
    cp_findings_read(states, &sheet, "f", false);
    cp_members_join(members, s);
    cp_findings_join(states, s);
    cp_members_sheet(members, &sheet, "f", true);
    cp_findings_text(states, "f", fuzz_input, len, true);
    cp_findings_read(states, &sheet, "f", true);
    cp_findings_finish(states, s);
    cp_members_finish(members, s);
    cp_findings_explain(s, r->check.text, sizeof r->check.text);
    size_t used = 0U;
    for (size_t i = 0U; i < s->finding_count; ++i) {
        const CpSnapRange items = s->findings[i].items;
        if (items.start != used || items.count == 0U
            || items.count > (size_t)CP_MEMBERS_LISTED + 1U) {
            abort();
        }
        used += items.count;
    }
    return used == s->item_count ? (unsigned)used : 0U;
}

static void fuzz_drawings_sheet(size_t len, unsigned *sink)
{
    CpDrawings *r = &fuzz_drawings;
    if (!start_drawings()) {
        *sink = 0xFFFFFFFFU;
        return;
    }
    const CpKlibStatus status = cp_rv_map_read(&r->map, fuzz_input, len);
    if (status == CP_KLIB_OK) {
        r->files[0].width = r->map.width;
        r->files[0].height = r->map.height;
        *sink ^= follow_names(&r->map);
        cp_drawings_contacts(r, 0U);
        cp_drawings_overlaps(r, 0U);
        if (cp_drawings_spots(r, 0U) && cp_drawings_groups(r)) {
            cp_drawings_open_pins(r);
            cp_drawings_indexes(r, 0U);
        }
        for (size_t i = 0U; i < r->finding_count; ++i) {
            char zone[CP_RV_ZONE_CAP];
            cp_drawings_zone(&r->files[0], r->findings[i].x, r->findings[i].y,
                             zone);
            *sink ^= (unsigned)(unsigned char)zone[0];
        }
    }
    *sink ^= (unsigned)status ^ (unsigned)r->finding_count
        ^ follow_members(r, len);
}

static void fuzz_drawings_facts(size_t len, unsigned *sink)
{
    if (!start_drawings()) {
        *sink = 0xFFFFFFFFU;
        return;
    }
    if (cp_drawings_facts_read(&fuzz_drawings, "fuzz", fuzz_input, len)) {
        cp_drawings_facts_join(&fuzz_drawings);
        cp_drawings_facts_count(&fuzz_drawings);
    }
    *sink ^= (unsigned)(unsigned char)fuzz_drawings.error.reason[0]
        ^ (unsigned)fuzz_drawings.finding_count;
}

static void fuzz_handoff_json(size_t len, unsigned *sink)
{
    CpError error;
    cp_error_clear(&error);
    if (!cp_handoff_parse(fuzz_input, len, &fuzz_handoff, &error)) {
        /* A refused list has a reason, and nothing of it stays. */
        *sink = error.reason[0] == '\0' || fuzz_handoff.files.count != 0U
            || fuzz_handoff.approved || fuzz_handoff.complete
            ? 0xFFFFFFFFU : 0U;
        return;
    }
    bool good = (bool)(cp_sha256_text_ok(fuzz_handoff.manifest)
                       && fuzz_handoff.files.count
                           <= (size_t)CP_HANDOFF_MAX_FILES);
    for (size_t i = 0U; good && i < fuzz_handoff.files.count; ++i) {
        const CpHandoffFile *file = &fuzz_handoff.files.files[i];
        good = (bool)(cp_is_relative_name(file->path)
                      && cp_handoff_find(&fuzz_handoff.files, file->path) == i);
    }
    *sink = good ? 1U : 0xFFFFFFFFU;
}

static bool fuzz_part_mode(const char *mode, size_t len, unsigned *sink)
{
    static const PartMode modes[] = {
        {"part-record", fuzz_part_record},
        {"part-binding", fuzz_part_binding},
        {"klib-table", fuzz_klib_table},
        {"klib-symbol", fuzz_klib_symbol},
        {"klib-footprint", fuzz_klib_footprint},
        {"mcp-message", fuzz_mcp_message},
        {"stock", fuzz_stock},
        {"part-import", fuzz_part_import},
        {"schematic-plan", fuzz_schematic_plan},
        {"schematic-manifest", fuzz_schematic_manifest},
        {"schematic-sheet", fuzz_schematic_sheet},
        {"relayout-sheet", fuzz_relayout_sheet},
        {"rail-model", fuzz_rail_model},
        {"netlist-xml", fuzz_netlist_xml},
        {"rules-json", fuzz_rules_json},
        {"expectation", fuzz_expectation},
        {"sheet-marks", fuzz_sheet_marks},
        {"constraint-model", fuzz_constraint_model},
        {"stress-model", fuzz_stress_model},
        {"system-scenario", fuzz_scenario_mode},
        {"system-model", fuzz_model_mode},
        {"system-variables", fuzz_variables_mode},
        {"system-series", fuzz_series_mode},
        {"sheet-merge", fuzz_sheet_merge},
        {"review-json", fuzz_review_json},
        {"decision-json", fuzz_decision_json},
        {"drawings-sheet", fuzz_drawings_sheet},
        {"drawings-facts", fuzz_drawings_facts},
        {"handoff-json", fuzz_handoff_json}};
    for (size_t i = 0U; i < sizeof modes / sizeof modes[0]; ++i) {
        if (mode_is(mode, modes[i].name)) {
            modes[i].run(len, sink);
            return true;
        }
    }
    return false;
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
    const CpPartsFuzzMode *parts = parts_mode(mode);
    if (parts != NULL) {
        const CpFuzzInput input = {fuzz_input, len, sizeof fuzz_input,
            argc >= 3 ? argv[2] : NULL};
        status = parts->run(&input, &sink);
    } else if (mode_is(mode, "json-project")) {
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
    } else if (mode_is(mode, "reference-design")) {
        fuzz_reference_design(fuzz_input, len, &sink);
    } else if (mode_is(mode, "reference-binding")) {
        fuzz_reference_binding(fuzz_input, len, &sink);
    } else if (!fuzz_part_mode(mode, len, &sink)
               && !fuzz_simulate(mode, fuzz_input, len, &sink)
               && !fuzz_vary(mode, fuzz_input, len, &sink)) {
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
