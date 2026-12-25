#include "bom.h"
#include "index_sort.h"
#include "output_stage.h"
#include "table_write.h"
#include "text.h"

static bool refuse(CpBom *b, const char *reason, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_error_set(&b->error, CP_STATUS_INPUT, "invalid_input", reason, message,
        "Correct the project in KiCad, save it, and run the command again.");
    return false;
}

/* The words of a component */

static const char *text_of(const CpBom *b, CpSnapText text)
{
    return cp_snap_text(&b->check.sides[0].snapshot, text);
}

static const char *field_of(const CpBom *b, const CpSnapComponent *part,
                            const char *name)
{
    const CpSnapshot *s = &b->check.sides[0].snapshot;
    for (size_t i = 0U; i < part->fields.count; ++i) {
        const CpSnapField *field = &s->fields[part->fields.start + i];
        if (cp_text_is(cp_snap_text(s, field->name), name)) {
            return cp_snap_text(s, field->value);
        }
    }
    return "";
}

static bool same_part(const CpBom *b, const CpSnapComponent *left, // NOLINT(bugprone-easily-swappable-parameters)
                      const CpSnapComponent *right)
{
    static const char *const names[] = {"Manufacturer", "MPN"};
    bool same = (bool)(left->fitted == right->fitted
        && cp_text_is(text_of(b, left->value), text_of(b, right->value))
        && cp_text_is(text_of(b, left->footprint),
                      text_of(b, right->footprint)));
    for (size_t i = 0U; i < 2U; ++i) {
        same = (bool)(same && cp_text_is(field_of(b, left, names[i]),
                                         field_of(b, right, names[i])));
    }
    return same;
}

/* "TP" and a digit. */
static bool is_test_point(const char *reference)
{
    return (bool)(reference[0] == 'T' && reference[1] == 'P'
                  && reference[2] >= '0' && reference[2] <= '9');
}

/* Bill of materials */

/* Write the references of one line and take them. Return their number. */
static size_t write_references(CpBom *b, size_t first, CpSink *sink)
{
    const CpSnapshot *s = &b->check.sides[0].snapshot;
    const CpSnapComponent *part = &s->components[b->order[first]];
    size_t count = 0U;
    CpText list;
    cp_text_init(&list, b->check.text, sizeof b->check.text);
    for (size_t i = first; i < s->component_count; ++i) {
        const CpSnapComponent *other = &s->components[b->order[i]];
        if (b->taken[i] || !other->in_bom || !same_part(b, part, other)) {
            continue;
        }
        cp_text_add(&list, count == 0U ? "" : " ");
        cp_text_add(&list, text_of(b, other->reference));
        b->taken[i] = true;
        count++;
    }
    sink->failed = (bool)(sink->failed || list.failed);
    cp_csv_cell(sink, b->check.text, false);
    return count;
}

static void write_line(CpBom *b, size_t first, CpSink *sink)
{
    const CpSnapshot *s = &b->check.sides[0].snapshot;
    const CpSnapComponent *part = &s->components[b->order[first]];
    const char *maker = field_of(b, part, "Manufacturer");
    const char *number = field_of(b, part, "MPN");
    char digits[32];
    CpText quantity;
    const size_t count = write_references(b, first, sink);
    cp_text_init(&quantity, digits, sizeof digits);
    cp_text_uint(&quantity, (unsigned long long)count);
    cp_csv_cell(sink, digits, false);
    cp_csv_cell(sink, text_of(b, part->value), false);
    cp_csv_cell(sink, text_of(b, part->footprint), false);
    cp_csv_cell(sink, maker, false);
    cp_csv_cell(sink, number, false);
    cp_csv_cell(sink, part->fitted ? "yes" : "no", true);
    b->parts += count;
    b->lines++;
    b->unidentified += part->fitted
        && (maker[0] == '\0' || number[0] == '\0') ? 1U : 0U;
}

static void write_bom(CpBom *b, CpSink *sink)
{
    const CpSnapshot *s = &b->check.sides[0].snapshot;
    cp_sink_text(sink, "References,Quantity,Value,Footprint,Manufacturer,MPN,Fitted\r\n");
    for (size_t i = 0U; i < s->component_count; ++i) {
        if (!b->taken[i] && s->components[b->order[i]].in_bom) {
            write_line(b, i, sink);
        }
    }
}

/* Test points */

/* The name of the sheet of the component: the path of the unit without the last
 * UUID. */
static const char *sheet_of(const CpBom *b, const CpSnapComponent *part)
{
    const CpSnapshot *s = &b->check.sides[0].snapshot;
    const char *path = part->units.count == 0U ? ""
        : cp_snap_text(s, s->units[part->units.start].path);
    size_t end = 0U;
    for (size_t i = 0U; path[i] != '\0'; ++i) {
        end = path[i] == '/' ? i : end;
    }
    for (size_t i = 0U; i < s->sheet_count; ++i) {
        const char *sheet = cp_snap_text(s, s->sheets[i].path);
        size_t k = 0U;
        while (k < end && sheet[k] == path[k]) {
            k++;
        }
        if (k == end && sheet[k] == '\0') {
            return cp_snap_text(s, s->sheets[i].name);
        }
    }
    return "";
}

static const char *net_of(const CpBom *b, size_t component)
{
    const CpSnapshot *s = &b->check.sides[0].snapshot;
    for (size_t i = 0U; i < s->pin_count; ++i) {
        if (s->pins[i].component == component
            && s->pins[i].net < s->net_count) {
            return cp_snap_text(s, s->nets[s->pins[i].net].name);
        }
    }
    return "";
}

static void write_points(CpBom *b, CpSink *sink)
{
    const CpSnapshot *s = &b->check.sides[0].snapshot;
    cp_sink_text(sink, "Reference,Net,Label,Sheet,Fitted\r\n");
    for (size_t i = 0U; i < s->component_count; ++i) {
        const CpSnapComponent *part = &s->components[b->order[i]];
        if (!is_test_point(text_of(b, part->reference))) {
            continue;
        }
        cp_csv_cell(sink, text_of(b, part->reference), false);
        cp_csv_cell(sink, net_of(b, b->order[i]), false);
        cp_csv_cell(sink, text_of(b, part->value), false);
        cp_csv_cell(sink, sheet_of(b, part), false);
        cp_csv_cell(sink, part->fitted ? "yes" : "no", true);
        b->points++;
    }
}

/* Files */

static bool write_table(CpBom *b, const CpOutputStage *stage, const char *name,
                        void (*write)(CpBom *, CpSink *),
                        char hash[CP_SHA256_CAP])
{
    CpSink sink;
    CpSha256 state;
    cp_sink_buffer(&sink, b->text, sizeof b->text);
    write(b, &sink);
    if (sink.failed || cp_sink_overflowed(&sink)) {
        return refuse(b, "limit_exceeded",
                      "The table is larger than the documented limit.");
    }
    cp_sha256_init(&state);
    cp_sha256_update(&state, b->text, sink.len);
    cp_sha256_final(&state, hash);
    return cp_output_put(stage, name, b->text, sink.len, &b->error);
}

/* The directory of a project path, which can also name a file of the project. */
static bool find_root(CpBom *b, const char *project, char out[CP_PATH_CAP])
{
    char path[CP_PATH_CAP];
    return (bool)((cp_platform_canonical(path, project)
                   && (cp_platform_path_kind(path) == CP_FS_DIR
                       ? cp_copy(out, CP_PATH_CAP, path)
                       : cp_path_dirname(out, path)))
                  || refuse(b, "missing_project", "The project does not exist."));
}

static bool write_files(CpBom *b, const char *root, const char *output) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSnapshot *s = &b->check.sides[0].snapshot;
    CpOutputStage stage;
    if (s->component_count == 0U) {
        return refuse(b, "nothing_to_list", "The project has no part.");
    }
    cp_index_order(b->order, s->component_count, cp_snap_order_reference, s);
    if (!cp_output_open(&stage, output, root, &b->error)) {
        return false;
    }
    const bool good = (bool)(write_table(b, &stage, CP_BOM_FILE, write_bom,
                                         b->bom_hash)
        && write_table(b, &stage, CP_BOM_POINTS_FILE, write_points,
                       b->points_hash)
        && cp_output_publish(&stage, &b->error));
    return (bool)(cp_output_close(&stage, &b->error) && good);
}

CpStatus cp_bom_run(const char *project, const char *output, // NOLINT(bugprone-easily-swappable-parameters)
                    CpContext *context, CpBom *bom)
{
    if (project == NULL || output == NULL || context == NULL || bom == NULL) {
        return CP_STATUS_INTERNAL;
    }
    char root[CP_PATH_CAP];
    const CpCheckRequest request = {CP_CHECK_BASELINE, project, NULL, NULL,
                                    NULL, false};
    cp_zero_bytes(bom->taken, sizeof bom->taken);
    bom->parts = 0U;
    bom->lines = 0U;
    bom->points = 0U;
    bom->unidentified = 0U;
    bom->bom_hash[0] = '\0';
    bom->points_hash[0] = '\0';
    cp_error_clear(&bom->error);
    if (!find_root(bom, project, root)) {
        return bom->error.status;
    }
    if (cp_check_netlist(&request, context, &bom->check) != CP_STATUS_OK) {
        bom->error = bom->check.error;
    } else if (!write_files(bom, root, output)) {
        bom->bom_hash[0] = '\0';
        bom->points_hash[0] = '\0';
    } else {
        return CP_STATUS_OK;
    }
    if (bom->error.status == CP_STATUS_OK) {
        cp_error_set(&bom->error, CP_STATUS_INTERNAL, "internal", "internal",
            "The parts of the project cannot be listed.",
            "Report this defect with the command that you used.");
    }
    return bom->error.status;
}
