#include "report.h"
#include "roundtrip.h"
#include "text.h"

typedef CpSink Rw;

typedef struct {
    const char *key;
    const char *value;
} StrPair;

static void rw_char(Rw *w, char value)
{
    cp_sink_char(w, value);
}

static void rw_raw(Rw *w, const char *text)
{
    cp_sink_text(w, text);
}

static void rw_json_str(Rw *w, const char *text)
{
    char out[CP_JSON_CHAR_CAP];
    if (w == NULL || text == NULL || w->failed) {
        return;
    }
    rw_char(w, '"');
    size_t i = 0U;
    size_t used = 1U;
    while (used > 0U && !w->failed) {
        used = cp_json_char(&text[i], CP_PATH_CAP - i, out);
        rw_raw(w, out);
        i += used;
    }
    rw_char(w, '"');
}

static void rw_uint(Rw *w, unsigned long long value)
{
    char digits[21] = {0};
    size_t start = sizeof digits - 1U;
    if (w == NULL || w->failed) {
        return;
    }
    if (value == 0ULL) {
        rw_char(w, '0');
        return;
    }
    while (value > 0ULL && start > 0U) {
        start--;
        digits[start] = (char)('0' + (int)(value % 10ULL));
        value /= 10ULL;
    }
    rw_raw(w, &digits[start]);
}

static void rw_bool(Rw *w, bool value)
{
    rw_raw(w, value ? "true" : "false");
}

static void rw_key(Rw *w, const char *key)
{
    rw_char(w, '"');
    rw_raw(w, key);
    rw_raw(w, "\":");
}

static void rw_comma(Rw *w, bool *first)
{
    if (w == NULL || first == NULL) {
        return;
    }
    if (!*first) {
        rw_char(w, ',');
    }
    *first = false;
}

static void rw_pair_str(Rw *w, bool *first, const StrPair *pair)
{
    rw_comma(w, first);
    rw_key(w, pair->key);
    rw_json_str(w, pair->value);
}

static void rw_pair_uint(Rw *w, bool *first, const char *key,
                         unsigned long long value)
{
    rw_comma(w, first);
    rw_key(w, key);
    rw_uint(w, value);
}

static void rw_pair_bool(Rw *w, bool *first, const char *key, bool value)
{
    rw_comma(w, first);
    rw_key(w, key);
    rw_bool(w, value);
}

static const char *lib_status_name(CpLibStatus status)
{
    switch (status) {
    case CP_LIB_OK:
        return "ok";
    case CP_LIB_MISSING:
        return "missing";
    case CP_LIB_UNREADABLE:
        return "unreadable";
    case CP_LIB_EMPTY:
        return "empty";
    case CP_LIB_FORMAT:
        return "format_mismatch";
    case CP_LIB_SAMPLE:
        return "sample_missing";
    case CP_LIB_LIMIT:
        return "limit_exceeded";
    default:
        return "unknown";
    }
}

static const char *label_kind_name(CpLabelKind kind)
{
    if (kind == CP_LABEL_GLOBAL) {
        return "global_label";
    }
    if (kind == CP_LABEL_HIERARCHICAL) {
        return "hierarchical_label";
    }
    if (kind == CP_LABEL_POWER) {
        return "power";
    }
    return "local_label";
}

static bool report_library_ok(const CpLibReport *report)
{
    return (bool)(report->status == CP_LIB_OK && report->fingerprint_valid);
}

static void write_library(Rw *w, const char *share, bool symbols,
                          const CpLibReport *report)
{
    char table[CP_PATH_CAP] = {0};
    char sample[CP_PATH_CAP] = {0};
    char root[CP_PATH_CAP] = {0};
    bool paths_ok = false;
    if (symbols) {
        paths_ok = cp_adapter_symbol_paths(share, table, sample);
    } else {
        paths_ok = cp_adapter_footprint_paths(share, table, sample);
    }
    bool root_ok = cp_path_join(root, share, symbols ? "symbols" : "footprints");
    if (!paths_ok) {
        table[0] = '\0';
        sample[0] = '\0';
    }
    if (!root_ok) {
        root[0] = '\0';
    }
    const char *sample_id = symbols ? cp_adapter_symbol_id() : cp_adapter_footprint_id();
    bool first = true;
    rw_char(w, '{');
    rw_pair_str(w, &first, &(StrPair){"status", lib_status_name(report->status)});
    rw_pair_str(w, &first, &(StrPair){"root", root});
    rw_pair_str(w, &first, &(StrPair){"table", table});
    rw_pair_str(w, &first, &(StrPair){"sample_id", sample_id});
    rw_pair_str(w, &first, &(StrPair){"sample_path", sample});
    rw_pair_uint(w, &first, "sample_bytes", report->sample_bytes);
    rw_pair_uint(w, &first, "table_format", (unsigned long long)report->table_format);
    rw_pair_uint(w, &first, "sample_format", (unsigned long long)report->sample_format);
    rw_pair_bool(w, &first, "table_format_ok", report->table_format_ok);
    rw_pair_bool(w, &first, "sample_format_ok", report->sample_format_ok);
    rw_pair_bool(w, &first, "sample_found", report->sample_found);
    rw_comma(w, &first);
    rw_key(w, "fingerprint");
    if (report->fingerprint_valid) {
        rw_json_str(w, report->fingerprint);
    } else {
        rw_raw(w, "null");
    }
    rw_char(w, '}');
}

static void write_libraries(Rw *w, const CpCandidate *candidate)
{
    rw_char(w, '{');
    rw_key(w, "symbols");
    write_library(w, candidate->library_root, true, &candidate->symbols);
    rw_char(w, ',');
    rw_key(w, "footprints");
    write_library(w, candidate->library_root, false, &candidate->footprints);
    rw_char(w, '}');
}

static void write_candidate(Rw *w, const CpCandidate *candidate)
{
    bool compatible = (bool)(candidate->supported && candidate->libraries_checked
        && report_library_ok(&candidate->symbols)
        && report_library_ok(&candidate->footprints));
    bool first = true;
    rw_char(w, '{');
    rw_pair_str(w, &first, &(StrPair){"cli", candidate->path});
    rw_pair_str(w, &first, &(StrPair){"library_root", candidate->library_root});
    rw_pair_str(w, &first, &(StrPair){"source", candidate->source});
    rw_pair_bool(w, &first, "explicit", candidate->explicit_setting);
    rw_pair_bool(w, &first, "exists", candidate->exists);
    rw_pair_bool(w, &first, "probe_failed", candidate->probe_failed);
    rw_pair_bool(w, &first, "timed_out", candidate->timed_out);
    rw_pair_str(w, &first, &(StrPair){"version", candidate->version});
    rw_pair_str(w, &first, &(StrPair){"commit", candidate->commit});
    rw_pair_str(w, &first, &(StrPair){"exact_build", candidate->exact_build});
    rw_pair_str(w, &first, &(StrPair){"compatibility", candidate->compatibility});
    rw_pair_bool(w, &first, "supported", candidate->supported);
    rw_pair_bool(w, &first, "compatible", compatible);
    rw_pair_bool(w, &first, "libraries_checked", candidate->libraries_checked);
    rw_pair_bool(w, &first, "recorded_match", candidate->recorded_match);
    rw_pair_bool(w, &first, "selected", candidate->selected);
    if (candidate->libraries_checked) {
        rw_comma(w, &first);
        rw_key(w, "libraries");
        write_libraries(w, candidate);
    }
    rw_char(w, '}');
}

static void write_recorded(Rw *w, const RecordedProfile *recorded)
{
    if (!recorded->present) {
        rw_raw(w, "null");
        return;
    }
    char exact[CP_EXACT_BUILD_CAP] = {0};
    CpText text;
    cp_text_init(&text, exact, sizeof exact);
    cp_text_add(&text, recorded->build_version);
    cp_text_char(&text, '+');
    cp_text_add(&text, recorded->build_commit);
    bool first = true;
    rw_char(w, '{');
    rw_pair_str(w, &first, &(StrPair){"schema", recorded->schema});
    rw_pair_str(w, &first, &(StrPair){"adapter", recorded->adapter});
    rw_pair_str(w, &first, &(StrPair){"profile_id", recorded->profile_id});
    rw_comma(w, &first);
    rw_key(w, "build");
    rw_char(w, '{');
    bool build_first = true;
    rw_pair_str(w, &build_first, &(StrPair){"version", recorded->build_version});
    rw_pair_str(w, &build_first, &(StrPair){"commit", recorded->build_commit});
    rw_pair_str(w, &build_first, &(StrPair){"exact_build", exact});
    rw_char(w, '}');
    rw_comma(w, &first);
    rw_key(w, "libraries");
    rw_char(w, '{');
    rw_key(w, "symbols");
    rw_char(w, '{');
    rw_key(w, "fingerprint");
    rw_json_str(w, recorded->symbols_fingerprint);
    rw_char(w, '}');
    rw_char(w, ',');
    rw_key(w, "footprints");
    rw_char(w, '{');
    rw_key(w, "fingerprint");
    rw_json_str(w, recorded->footprints_fingerprint);
    rw_char(w, '}');
    rw_char(w, '}');
    rw_char(w, '}');
}

static void write_toolchain(Rw *w, const CpToolchain *toolchain)
{
    bool first = true;
    rw_char(w, '{');
    rw_pair_str(w, &first, &(StrPair){"adapter", "kicad"});
    rw_pair_uint(w, &first, "adapter_version", 1ULL);
    rw_pair_str(w, &first, &(StrPair){"profile_id", cp_adapter_profile_id()});
    rw_pair_str(w, &first, &(StrPair){"report_schema", cp_adapter_report_schema()});
    rw_pair_uint(w, &first, "timeout_ms", (unsigned long long)toolchain->timeout_ms);
    rw_comma(w, &first);
    rw_key(w, "recorded");
    write_recorded(w, &toolchain->recorded);
    rw_comma(w, &first);
    rw_key(w, "available");
    rw_char(w, '[');
    for (size_t i = 0U; i < toolchain->candidate_count; ++i) {
        if (i > 0U) {
            rw_char(w, ',');
        }
        write_candidate(w, &toolchain->candidates[i]);
    }
    rw_char(w, ']');
    rw_comma(w, &first);
    rw_key(w, "selected");
    if (toolchain->selected_index >= 0
        && (size_t)toolchain->selected_index < toolchain->candidate_count) {
        write_candidate(w, &toolchain->candidates[(size_t)toolchain->selected_index]);
    } else {
        rw_raw(w, "null");
    }
    rw_comma(w, &first);
    rw_key(w, "selection_reason");
    rw_json_str(w, toolchain->selection_reason);
    rw_comma(w, &first);
    rw_key(w, "supported_operations");
    rw_char(w, '[');
    for (size_t i = 0U; i < cp_adapter_operation_count(); ++i) {
        if (i > 0U) {
            rw_char(w, ',');
        }
        rw_json_str(w, cp_adapter_operation(i));
    }
    rw_char(w, ']');
    rw_comma(w, &first);
    rw_key(w, "formats");
    rw_char(w, '{');
    bool formats_first = true;
    rw_pair_uint(w, &formats_first, "schematic",
                 (unsigned long long)cp_adapter_schematic_format());
    rw_pair_uint(w, &formats_first, "symbol",
                 (unsigned long long)cp_adapter_symbol_format());
    rw_pair_uint(w, &formats_first, "footprint",
                 (unsigned long long)cp_adapter_footprint_format());
    rw_pair_uint(w, &formats_first, "library_table",
                 (unsigned long long)cp_adapter_table_format());
    rw_char(w, '}');
    rw_char(w, '}');
}

static void write_sheet(Rw *w, const CpContext *context, size_t index)
{
    const CpSheetRecord *sheet = &context->sheets[index];
    bool first = true;
    rw_char(w, '{');
    rw_pair_uint(w, &first, "index", (unsigned long long)index);
    rw_pair_str(w, &first, &(StrPair){"name", sheet->name});
    rw_pair_str(w, &first, &(StrPair){"file", sheet->file});
    rw_pair_str(w, &first, &(StrPair){"uuid", sheet->uuid});
    rw_pair_str(w, &first, &(StrPair){"file_uuid", sheet->file_uuid});
    rw_pair_str(w, &first, &(StrPair){"page", sheet->page});
    rw_pair_str(w, &first, &(StrPair){"path", sheet->path});
    rw_comma(w, &first);
    rw_key(w, "parent_index");
    if (sheet->parent_index < 0) {
        rw_raw(w, "-1");
    } else {
        rw_uint(w, (unsigned long long)sheet->parent_index);
    }
    rw_pair_uint(w, &first, "format_version",
                 (unsigned long long)sheet->format_version);
    rw_char(w, '}');
}

static void write_project(Rw *w, const CpContext *context)
{
    bool first = true;
    rw_char(w, '{');
    rw_pair_str(w, &first, &(StrPair){"name", context->project_name});
    rw_pair_str(w, &first, &(StrPair){"directory", context->root_dir});
    rw_pair_str(w, &first, &(StrPair){"project_file", context->project_filename});
    rw_pair_uint(w, &first, "project_version",
                 (unsigned long long)context->project_version);
    rw_pair_uint(w, &first, "schematic_format",
                 (unsigned long long)context->schematic_format);
    rw_pair_str(w, &first, &(StrPair){"root_sheet", context->root_file});
    rw_pair_uint(w, &first, "sheet_count", (unsigned long long)context->sheet_count);
    rw_pair_uint(w, &first, "parts_count", (unsigned long long)context->part_count);
    rw_pair_uint(w, &first, "nets_count", (unsigned long long)context->net_count);
    rw_char(w, '}');
}

static void write_part_selection(Rw *w, const CpContext *context)
{
    bool first = true;
    rw_char(w, '{');
    rw_pair_str(w, &first, &(StrPair){"kind", "part"});
    rw_pair_str(w, &first, &(StrPair){"query", context->selection_query});
    rw_pair_bool(w, &first, "found", context->selection_found);
    if (context->selection_found && context->selected_part_index >= 0
        && (size_t)context->selected_part_index < context->part_count) {
        size_t index = (size_t)context->selected_part_index;
        const ParsedPart *part = &context->parts[index];
        int sheet_index = context->part_sheet[index];
        rw_pair_str(w, &first, &(StrPair){"reference", part->reference});
        rw_pair_str(w, &first, &(StrPair){"value", part->value});
        rw_pair_str(w, &first, &(StrPair){"library_id", part->library_id});
        rw_pair_str(w, &first, &(StrPair){"footprint", part->footprint});
        rw_pair_uint(w, &first, "unit", (unsigned long long)part->unit);
        rw_pair_str(w, &first, &(StrPair){"uuid", part->uuid});
        rw_comma(w, &first);
        rw_key(w, "sheet_index");
        rw_uint(w, (unsigned long long)sheet_index);
        bool valid_sheet = (bool)(sheet_index >= 0
            && (size_t)sheet_index < context->sheet_count);
        rw_pair_str(w, &first, &(StrPair){"sheet",
                    valid_sheet ? context->sheets[(size_t)sheet_index].name : ""});
        rw_pair_str(w, &first, &(StrPair){"sheet_file",
                    valid_sheet ? context->sheets[(size_t)sheet_index].file : ""});
    }
    rw_char(w, '}');
}

static size_t net_occurrence_count(const CpContext *context)
{
    size_t count = 0U;
    for (size_t i = 0U; i < context->label_count; ++i) {
        if (cp_text_is(context->labels[i].name, context->selection_query)) {
            count++;
        }
    }
    return count;
}

static void write_net_selection(Rw *w, const CpContext *context)
{
    size_t occurrences = net_occurrence_count(context);
    bool first = true;
    rw_char(w, '{');
    rw_pair_str(w, &first, &(StrPair){"kind", "net"});
    rw_pair_str(w, &first, &(StrPair){"query", context->selection_query});
    rw_pair_bool(w, &first, "found", context->selection_found);
    rw_pair_uint(w, &first, "occurrence_count", (unsigned long long)occurrences);
    rw_comma(w, &first);
    rw_key(w, "occurrences");
    rw_char(w, '[');
    bool first_occ = true;
    for (size_t i = 0U; i < context->label_count; ++i) {
        const ParsedLabel *label = &context->labels[i];
        if (!cp_text_is(label->name, context->selection_query)) {
            continue;
        }
        rw_comma(w, &first_occ);
        int sheet_index = context->label_sheet[i];
        bool valid_sheet = (bool)(sheet_index >= 0
            && (size_t)sheet_index < context->sheet_count);
        bool occ_first = true;
        rw_char(w, '{');
        rw_comma(w, &occ_first);
        rw_key(w, "sheet_index");
        rw_uint(w, (unsigned long long)sheet_index);
        rw_pair_str(w, &occ_first, &(StrPair){"sheet",
                    valid_sheet ? context->sheets[(size_t)sheet_index].name : ""});
        rw_pair_str(w, &occ_first, &(StrPair){"file",
                    valid_sheet ? context->sheets[(size_t)sheet_index].file : ""});
        rw_pair_str(w, &occ_first, &(StrPair){"kind", label_kind_name(label->kind)});
        rw_char(w, '}');
    }
    rw_char(w, ']');
    rw_char(w, '}');
}

static void write_selection(Rw *w, const CpContext *context)
{
    if (context->selection_kind == CP_SELECT_PART) {
        write_part_selection(w, context);
    } else if (context->selection_kind == CP_SELECT_NET) {
        write_net_selection(w, context);
    } else {
        rw_raw(w, "null");
    }
}

void cp_report_summary(const CpContext *context, char *out, size_t cap)
{
    CpText text;
    cp_text_init(&text, out, cap);
    cp_text_add(&text, "Project ");
    cp_text_add(&text, context->project_name);
    cp_text_add(&text, " version ");
    cp_text_uint(&text, (unsigned long long)context->project_version);
    cp_text_add(&text, ": ");
    cp_text_uint(&text, (unsigned long long)context->sheet_count);
    cp_text_add(&text, " sheets, ");
    cp_text_uint(&text, (unsigned long long)context->part_count);
    cp_text_add(&text, " parts, ");
    cp_text_uint(&text, (unsigned long long)context->net_count);
    cp_text_add(&text, " nets.");
    if (context->selection_kind == CP_SELECT_PART) {
        cp_text_add(&text, context->selection_found ? " Selected part "
                                                    : " Part not found: ");
        cp_text_add(&text, context->selection_query);
        cp_text_char(&text, '.');
    } else if (context->selection_kind == CP_SELECT_NET) {
        cp_text_add(&text, context->selection_found ? " Selected net "
                                                    : " Net not found: ");
        cp_text_add(&text, context->selection_query);
        cp_text_char(&text, '.');
    }
    if (context->toolchain.selected_index >= 0
        && (size_t)context->toolchain.selected_index < context->toolchain.candidate_count) {
        const CpCandidate *candidate =
            &context->toolchain.candidates[(size_t)context->toolchain.selected_index];
        cp_text_add(&text, " KiCad ");
        cp_text_add(&text, candidate->version);
        cp_text_add(&text, " ");
        cp_text_add(&text, candidate->compatibility);
        cp_text_add(&text, ".");
    }
    if (text.failed) {
        out[0] = '\0';
    }
}

static void write_error(Rw *w, const CpError *error)
{
    bool first = true;
    rw_char(w, '{');
    rw_pair_str(w, &first, &(StrPair){"category", error->category});
    rw_pair_uint(w, &first, "code", (unsigned long long)error->status);
    rw_pair_str(w, &first, &(StrPair){"reason", error->reason});
    rw_pair_str(w, &first, &(StrPair){"message", error->message});
    rw_pair_str(w, &first, &(StrPair){"recovery", error->recovery});
    rw_char(w, '}');
}

static void write_success_document(Rw *w, const CpContext *context)
{
    rw_raw(w, ",\"project\":");
    write_project(w, context);
    rw_raw(w, ",\"sheets\":[");
    for (size_t i = 0U; i < context->sheet_count; ++i) {
        if (i > 0U) {
            rw_char(w, ',');
        }
        write_sheet(w, context, i);
    }
    rw_raw(w, "],\"selection\":");
    write_selection(w, context);
    rw_raw(w, ",\"toolchain\":");
    write_toolchain(w, &context->toolchain);
    char summary[CP_SUMMARY_CAP] = {0};
    cp_report_summary(context, summary, sizeof summary);
    rw_raw(w, ",\"summary\":");
    rw_json_str(w, summary);
}

static void write_error_document(Rw *w, const CpContext *context)
{
    rw_raw(w, ",\"error\":");
    write_error(w, &context->error);
    rw_raw(w, ",\"toolchain\":");
    write_toolchain(w, &context->toolchain);
}

bool cp_report_write(const CpContext *context, FILE *out)
{
    CpSink sink;
    cp_sink_file(&sink, out);
    return cp_report_write_sink(context, &sink);
}

bool cp_report_write_sink(const CpContext *context, CpSink *w)
{
    if (context == NULL || w == NULL) {
        return false;
    }
    bool ok = (bool)(context->error.status == CP_STATUS_OK);
    rw_raw(w, "{\"schema\":");
    rw_json_str(w, cp_adapter_report_schema());
    if (ok) {
        rw_raw(w, ",\"ok\":true,\"operation\":\"inspect\"");
        write_success_document(w, context);
    } else {
        rw_raw(w, ",\"ok\":false,\"operation\":\"inspect\"");
        write_error_document(w, context);
    }
    rw_raw(w, "}\n");
    return (bool)!w->failed;
}

static void rt_write_formats(Rw *w, const CpRoundtripResult *result)
{
    bool first = true;
    rw_char(w, '{');
    rw_pair_uint(w, &first, "schematic",
                 (unsigned long long)result->format_schematic);
    rw_pair_uint(w, &first, "symbol",
                 (unsigned long long)result->format_symbol);
    rw_pair_uint(w, &first, "footprint",
                 (unsigned long long)result->format_footprint);
    rw_pair_uint(w, &first, "library_table",
                 (unsigned long long)result->format_table);
    rw_char(w, '}');
}

static void rt_write_project(Rw *w, const CpRoundtripResult *result)
{
    bool first = true;
    rw_char(w, '{');
    rw_pair_str(w, &first, &(StrPair){"name", result->project_name});
    rw_pair_str(w, &first, &(StrPair){"source_directory", result->source_directory});
    rw_pair_str(w, &first, &(StrPair){"copy_directory", result->copy_directory});
    rw_pair_uint(w, &first, "project_version",
                 (unsigned long long)result->project_version);
    rw_pair_uint(w, &first, "schematic_format",
                 (unsigned long long)result->root_format);
    rw_pair_uint(w, &first, "sheet_count",
                 (unsigned long long)result->sheet_count);
    rw_pair_uint(w, &first, "parts_count",
                 (unsigned long long)result->parts_count);
    rw_pair_uint(w, &first, "nets_count",
                 (unsigned long long)result->nets_count);
    rw_char(w, '}');
}

static void rt_write_recorded(Rw *w, const CpRoundtripToolchain *tc)
{
    if (!tc->recorded_present) {
        rw_raw(w, "null");
        return;
    }
    char exact[CP_EXACT_BUILD_CAP] = {0};
    CpText text;
    cp_text_init(&text, exact, sizeof exact);
    cp_text_add(&text, tc->recorded_build_version);
    cp_text_char(&text, '+');
    cp_text_add(&text, tc->recorded_build_commit);
    bool first = true;
    rw_char(w, '{');
    rw_pair_str(w, &first, &(StrPair){"schema", tc->recorded_schema});
    rw_pair_str(w, &first, &(StrPair){"adapter", tc->recorded_adapter});
    rw_pair_str(w, &first, &(StrPair){"profile_id", tc->recorded_profile_id});
    rw_comma(w, &first);
    rw_key(w, "build");
    rw_char(w, '{');
    bool build_first = true;
    rw_pair_str(w, &build_first, &(StrPair){"version", tc->recorded_build_version});
    rw_pair_str(w, &build_first, &(StrPair){"commit", tc->recorded_build_commit});
    rw_pair_str(w, &build_first, &(StrPair){"exact_build", exact});
    rw_char(w, '}');
    rw_comma(w, &first);
    rw_key(w, "libraries");
    rw_char(w, '{');
    rw_key(w, "symbols");
    rw_char(w, '{');
    rw_key(w, "fingerprint");
    rw_json_str(w, tc->recorded_symbols_fp);
    rw_char(w, '}');
    rw_char(w, ',');
    rw_key(w, "footprints");
    rw_char(w, '{');
    rw_key(w, "fingerprint");
    rw_json_str(w, tc->recorded_footprints_fp);
    rw_char(w, '}');
    rw_char(w, '}');
    rw_char(w, '}');
}

static void rt_write_selected(Rw *w, const CpRoundtripToolchain *tc)
{
    if (!tc->selected_present) {
        rw_raw(w, "null");
        return;
    }
    bool first = true;
    rw_char(w, '{');
    rw_pair_str(w, &first, &(StrPair){"cli", tc->selected_cli});
    rw_pair_str(w, &first, &(StrPair){"library_root", tc->selected_library_root});
    rw_pair_str(w, &first, &(StrPair){"source", tc->selected_source});
    rw_pair_str(w, &first, &(StrPair){"version", tc->selected_version});
    rw_pair_str(w, &first, &(StrPair){"commit", tc->selected_commit});
    rw_pair_str(w, &first, &(StrPair){"exact_build", tc->selected_exact_build});
    rw_pair_str(w, &first, &(StrPair){"compatibility", tc->selected_compatibility});
    rw_pair_bool(w, &first, "symbols_ok", tc->symbols_ok);
    rw_pair_bool(w, &first, "footprints_ok", tc->footprints_ok);
    rw_pair_str(w, &first, &(StrPair){"symbols_fingerprint", tc->symbols_fp});
    rw_pair_str(w, &first, &(StrPair){"footprints_fingerprint", tc->footprints_fp});
    rw_char(w, '}');
}

static void rt_write_toolchain(Rw *w, const CpRoundtripToolchain *tc)
{
    bool first = true;
    rw_char(w, '{');
    rw_pair_str(w, &first, &(StrPair){"adapter", "kicad"});
    rw_pair_uint(w, &first, "adapter_version", 1ULL);
    rw_pair_str(w, &first, &(StrPair){"profile_id", cp_adapter_profile_id()});
    rw_comma(w, &first);
    rw_key(w, "recorded");
    rt_write_recorded(w, tc);
    rw_comma(w, &first);
    rw_key(w, "selected");
    rt_write_selected(w, tc);
    rw_comma(w, &first);
    rw_key(w, "selection_reason");
    rw_json_str(w, tc->selection_reason);
    rw_char(w, '}');
}

static void rt_write_edit_instances(Rw *w, const CpContext *context,
                                    const CpRoundtripResult *result)
{
    rw_char(w, '[');
    for (size_t i = 0U; i < result->edit_instance_count; ++i) {
        size_t index = result->edit_instance_sheets[i];
        if (i > 0U) {
            rw_char(w, ',');
        }
        bool first = true;
        rw_char(w, '{');
        rw_pair_uint(w, &first, "sheet_index", (unsigned long long)index);
        rw_pair_str(w, &first, &(StrPair){"sheet", context->sheets[index].name});
        rw_pair_str(w, &first, &(StrPair){"path", context->sheets[index].path});
        rw_pair_str(w, &first, &(StrPair){"reference",
                                          result->edit_instance_references[i]});
        rw_char(w, '}');
    }
    rw_char(w, ']');
}

static void rt_write_edit(Rw *w, const CpContext *context,
                          const CpRoundtripResult *result)
{
    if (!result->edit_present) {
        rw_raw(w, "null");
        return;
    }
    bool first = true;
    rw_char(w, '{');
    rw_pair_str(w, &first, &(StrPair){"sheet", result->edit_sheet});
    rw_pair_str(w, &first, &(StrPair){"reference", result->edit_reference});
    rw_pair_str(w, &first, &(StrPair){"property", "Value"});
    rw_pair_str(w, &first, &(StrPair){"old_value", result->edit_old_value});
    rw_pair_str(w, &first, &(StrPair){"new_value", result->edit_new_value});
    rw_pair_uint(w, &first, "instance_count",
                 (unsigned long long)result->edit_instance_count);
    rw_comma(w, &first);
    rw_key(w, "instances");
    rt_write_edit_instances(w, context, result);
    rw_char(w, '}');
}

static void rt_write_compat(Rw *w, const CpRoundtripResult *result)
{
    const CpRoundtripToolchain *tc = &result->toolchain;
    char recorded[CP_EXACT_BUILD_CAP] = {0};
    CpText text;
    cp_text_init(&text, recorded, sizeof recorded);
    cp_text_add(&text, tc->recorded_build_version);
    cp_text_char(&text, '+');
    cp_text_add(&text, tc->recorded_build_commit);
    bool first = true;
    rw_char(w, '{');
    rw_pair_str(w, &first, &(StrPair){"target_profile", cp_adapter_profile_id()});
    rw_pair_str(w, &first, &(StrPair){"selected_build", tc->selected_exact_build});
    rw_comma(w, &first);
    rw_key(w, "recorded_build");
    if (tc->recorded_present) {
        rw_json_str(w, recorded);
    } else {
        rw_raw(w, "null");
    }
    rw_pair_bool(w, &first, "format_change", (bool)(!result->formats_unchanged));
    rw_pair_bool(w, &first, "formats_unchanged", result->formats_unchanged);
    rw_pair_bool(w, &first, "libraries_unchanged", result->libraries_unchanged);
    rw_pair_bool(w, &first, "patch", result->patch);
    rw_char(w, '}');
}

static void rt_write_string_array(Rw *w, const char *items,
                                  unsigned long long count)
{
    rw_char(w, '[');
    for (unsigned long long i = 0ULL; i < count; ++i) {
        if (i > 0ULL) {
            rw_char(w, ',');
        }
        const char *item = items + (size_t)i * CP_SHEET_FILE_CAP;
        rw_json_str(w, item);
    }
    rw_char(w, ']');
}

static void rt_write_versions(Rw *w, const unsigned *versions, size_t count)
{
    rw_char(w, '[');
    for (size_t i = 0U; i < count; ++i) {
        if (i > 0U) {
            rw_char(w, ',');
        }
        rw_uint(w, (unsigned long long)versions[i]);
    }
    rw_char(w, ']');
}

static void rt_write_conversion(Rw *w, const CpRoundtripResult *result)
{
    bool first = true;
    rw_char(w, '{');
    rw_pair_bool(w, &first, "required", result->conversion_required);
    rw_pair_bool(w, &first, "performed", result->conversion_performed);
    rw_comma(w, &first);
    rw_key(w, "source_schematic_formats");
    rt_write_versions(w, result->source_formats, result->source_format_count);
    rw_pair_uint(w, &first, "target_schematic_format",
                 (unsigned long long)result->format_schematic);
    rw_comma(w, &first);
    rw_key(w, "converted_sheets");
    rt_write_string_array(w, &result->converted_sheets[0][0],
                          (unsigned long long)result->converted_sheet_count);
    rw_comma(w, &first);
    rw_key(w, "source_symbol_formats");
    rt_write_versions(w, result->source_symbol_formats,
                      result->source_symbol_format_count);
    rw_pair_uint(w, &first, "target_symbol_format",
                 (unsigned long long)cp_adapter_symbol_format());
    rw_comma(w, &first);
    rw_key(w, "converted_libraries");
    rt_write_string_array(w, &result->converted_libraries[0][0],
                          (unsigned long long)result->converted_library_count);
    rw_pair_bool(w, &first, "semantic_identity_preserved",
                 result->semantic_identity_preserved);
    rw_char(w, '}');
}

static void rt_write_success(Rw *w, const CpContext *context,
                             const CpRoundtripResult *result)
{
    rw_raw(w, ",\"mode\":");
    rw_json_str(w, cp_roundtrip_mode_name(result->mode));
    rw_raw(w, ",\"project\":");
    rt_write_project(w, result);
    rw_raw(w, ",\"copy\":{\"file_count\":");
    rw_uint(w, (unsigned long long)result->file_count);
    rw_raw(w, "},\"changed_files\":");
    rt_write_string_array(w, &result->changed_files[0][0],
                          (unsigned long long)result->changed_count);
    rw_raw(w, ",\"formats\":");
    rt_write_formats(w, result);
    rw_raw(w, ",\"toolchain\":");
    rt_write_toolchain(w, &result->toolchain);
    rw_raw(w, ",\"edit\":");
    rt_write_edit(w, context, result);
    rw_raw(w, ",\"compatibility\":");
    rt_write_compat(w, result);
    rw_raw(w, ",\"conversion\":");
    rt_write_conversion(w, result);
    rw_raw(w, ",\"summary\":");
    rw_json_str(w, result->summary);
}

bool cp_roundtrip_report_write(const CpContext *context,
                               const CpRoundtripResult *result, FILE *out)
{
    if (context == NULL || result == NULL || out == NULL) {
        return false;
    }
    Rw w;
    cp_sink_file(&w, out);
    bool ok = (bool)(context->error.status == CP_STATUS_OK);
    rw_raw(&w, "{\"schema\":\"copperline.roundtrip.v1\"");
    if (ok) {
        rw_raw(&w, ",\"ok\":true,\"operation\":\"roundtrip\"");
        rt_write_success(&w, context, result);
    } else {
        rw_raw(&w, ",\"ok\":false,\"operation\":\"roundtrip\",\"error\":");
        write_error(&w, &context->error);
    }
    rw_raw(&w, "}\n");
    return (bool)(!w.failed);
}
