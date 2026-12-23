#include "schem_harness.h"
#include <stdio.h>
#include <string.h>
#include "../src/text.h"

Harness harness;
bool harness_grid;
bool harness_vertical;

static char record_text[262144];
static char edit_buffer[HARNESS_STORE_CAP];

bool harness_load(const char *path, char *out, size_t cap)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return false;
    }
    size_t length = fread(out, 1U, cap - 1U, file);
    out[length] = '\0';
    bool good = (bool)(ferror(file) == 0);
    return (bool)(fclose(file) == 0 && good && length > 0U);
}

bool harness_edit(char *text, size_t cap, const char *from, const char *to)
{
    size_t used = 0U;
    size_t found = 0U;
    const char *at = text;
    const char *next = strstr(at, from);
    while (next != NULL) {
        size_t head = (size_t)(next - at);
        if (used + head + strlen(to) >= sizeof edit_buffer) {
            return false;
        }
        (void)memcpy(&edit_buffer[used], at, head);
        used += head;
        (void)memcpy(&edit_buffer[used], to, strlen(to));
        used += strlen(to);
        at = next + strlen(from);
        next = strstr(at, from);
        found++;
    }
    size_t tail = strlen(at);
    if (found == 0U || used + tail >= cap) {
        return false;
    }
    (void)memcpy(&edit_buffer[used], at, tail + 1U);
    (void)memcpy(text, edit_buffer, used + tail + 1U);
    return true;
}

bool harness_fixture(const char *plan, const char *circuit)
{
    char path[160];
    (void)snprintf(path, sizeof path, "fixtures/schematic/%s", plan);
    if (!harness_load(path, harness.plan_text, HARNESS_TEXT_CAP)) {
        return false;
    }
    (void)snprintf(path, sizeof path, "fixtures/circuit-json/%s", circuit);
    return harness_load(path, harness.circuit_text, HARNESS_TEXT_CAP);
}

/* Give the switch the numbers of a grid, for example A10. */
static bool grid_numbers(void)
{
    static const char *const numbers[10] = {"B1", "A10", "A2", "A1", "C3",
                                            "C1", "C2", "D1", "D2", "D10"};
    bool good = harness_edit(record_text, sizeof record_text,
                             "\"counterclockwise\"", "\"other\"");
    for (int i = 10; i > 0; --i) {
        char from[8];
        char to[8];
        (void)snprintf(from, sizeof from, "\"%d\"", i);
        (void)snprintf(to, sizeof to, "\"%s\"", numbers[i - 1]);
        good = (bool)(good && harness_edit(record_text, sizeof record_text,
                                           from, to));
    }
    return good;
}

static bool load_record(const char *name)
{
    static const char *const folders[] = {"fixtures/schematic",
        "fixtures/part-evidence/records", "fixtures/part-evidence/stock"};
    const char *file = strcmp(name, "amplifier.json") == 0
        ? "dual-amplifier.json" : name;
    CpPartLoadError error;
    for (size_t i = 0U; i < 3U; ++i) {
        char path[160];
        (void)snprintf(path, sizeof path, "%s/%s", folders[i], file);
        if (harness_load(path, record_text, sizeof record_text)) {
            if (harness_grid && strcmp(name, "switch.json") == 0
                && !grid_numbers()) {
                return false;
            }
            return (bool)(cp_part_record_load(record_text, strlen(record_text),
                &harness.work.tree, &harness.check.record,
                &harness.check.issues, &error) == CP_PART_LOAD_OK
                && harness.check.issues.count == 0U);
        }
    }
    return false;
}

/* A part with stacked pins, with vertical pins or with a graphic beside its pins
 * has a stock symbol, because a generated symbol has none of them. */
static bool take_stock(size_t index, const char *name, const char *path) // NOLINT(bugprone-easily-swappable-parameters)
{
    Harness *h = &harness;
    CpSchemPart *part = &h->design.parts[index];
    h->check.outcome = CP_OUTCOME_VERIFIED_MATCH;
    h->check.has_binding = true;
    static CpPartCandidate stock;
    (void)snprintf(stock.library_id, sizeof stock.library_id, "Test:%s", name);
    h->check.selected = &stock;
    return (bool)(cp_symbol_take_part(&h->design, index, &h->check, &h->error)
        && harness_load(path, h->work.text, sizeof h->work.text)
        && cp_copy(part->symbol_name, sizeof part->symbol_name, name)
        && cp_symbol_embed(&h->design, index, name, strlen(h->work.text),
                           &h->work, &h->error)
        && cp_symbol_verify(&h->design, index, &h->check, &h->work,
                            &h->error));
}

static bool is_passive(const char *record)
{
    return (bool)(strcmp(record, "resistor.json") == 0
                  || strcmp(record, "capacitor.json") == 0);
}

static bool take_part(size_t index)
{
    Harness *h = &harness;
    CpSchemPart *part = &h->design.parts[index];
    size_t length = 0U;
    (void)memset(part, 0, sizeof *part);
    (void)memset(&h->check, 0, sizeof h->check);
    if (!load_record(h->plan.parts[index].record)) {
        return cp_schem_refuse(&h->error, "test_record", h->plan.parts[index].id,
                               "test");
    }
    (void)snprintf(part->id, sizeof part->id, "%s", h->plan.parts[index].id);
    h->design.part_count = index + 1U;
    if (strcmp(h->plan.parts[index].record, "stack.json") == 0) {
        return take_stock(index, "STACK", "fixtures/schematic/stack.kicad_sym");
    }
    if (strcmp(h->plan.parts[index].record, "lamp.json") == 0) {
        return take_stock(index, "LAMP", "fixtures/schematic/lamp.kicad_sym");
    }
    if (harness_vertical && is_passive(h->plan.parts[index].record)) {
        return take_stock(index, "PASSIVE",
                          "fixtures/schematic/passive.kicad_sym");
    }
    h->check.outcome = CP_OUTCOME_CONFIRMED_MISS;
    h->check.generation_permitted = true;
    h->check.search.status = CP_SEARCH_COMPLETE;
    h->check.has_binding = true;
    (void)snprintf(h->check.binding.miss_basis,
                   sizeof h->check.binding.miss_basis, "proved_differences");
    return (bool)(cp_symbol_take_part(&h->design, index, &h->check, &h->error)
        && cp_symbol_generate(&h->design, index, &h->error)
        && cp_symbol_write_library(&h->design, &h->work, &length)
        && cp_symbol_embed(&h->design, index, part->symbol_name, length,
                           &h->work, &h->error)
        && cp_symbol_verify(&h->design, index, &h->check, &h->work,
                            &h->error));
}

static void clear_design(CpSchematic *d)
{
    (void)memset(d->components, 0, sizeof d->components);
    (void)memset(d->no_connect, 0, sizeof d->no_connect);
    d->part_count = 0U;
    d->record_pin_count = 0U;
    d->pad_count = 0U;
    d->symbol_pin_count = 0U;
    d->instance_count = 0U;
    d->sheet_count = 0U;
    d->net_count = 0U;
    d->definition_used = 0U;
}

bool harness_model(void)
{
    Harness *h = &harness;
    (void)memset(&h->error, 0, sizeof h->error);
    clear_design(&h->design);
    if (!cp_schem_plan_load(h->plan_text, strlen(h->plan_text), &h->work.tree,
                            &h->plan, &h->plan_error)) {
        return cp_schem_refuse(&h->error, h->plan_error.reason,
                               h->plan_error.path, "test");
    }
    cp_circuit_workspace_init(&h->circuit);
    cp_circuit_graph_init(&h->design.graph);
    if (!cp_circuit_import_json(h->circuit_text, strlen(h->circuit_text),
                                &h->circuit, &h->design.graph,
                                &h->error.error)) {
        return false;
    }
    for (size_t i = 0U; i < h->plan.part_count; ++i) {
        if (!take_part(i)) {
            return false;
        }
    }
    return (bool)((h->plan.power_flag_count == 0U
                   || cp_symbol_embed_flag(&h->design,
                          "fixtures/schematic/share/kicad", &h->work,
                          &h->error))
                  && cp_schem_model_build(&h->design, &h->plan, &h->error));
}

bool harness_write(void)
{
    Harness *h = &harness;
    h->store_used = 0U;
    h->file_count = 0U;
    for (size_t i = 0U; i < h->design.sheet_count; ++i) {
        CpText out;
        cp_text_init(&out, &h->store[h->store_used],
                     sizeof h->store - h->store_used);
        if (h->file_count >= (size_t)HARNESS_MAX_FILES
            || !cp_layout_sheet(&h->design, i, &h->layout, &h->error)
            || !cp_write_sheet(&h->design, i, &h->layout, &out, &h->error)) {
            return false;
        }
        HarnessFile *file = &h->files[h->file_count++];
        (void)snprintf(file->name, sizeof file->name, "%s",
                       h->design.sheets[i].file);
        file->start = h->store_used;
        file->length = out.len;
        h->store_used += out.len + 1U;
    }
    return true;
}

HarnessFile *harness_file(const char *name)
{
    for (size_t i = 0U; i < harness.file_count; ++i) {
        if (strcmp(harness.files[i].name, name) == 0) {
            return &harness.files[i];
        }
    }
    return NULL;
}

/* The changed file moves to the end of the store. */
bool harness_change(const char *name, const char *from, const char *to)
{
    HarnessFile *file = harness_file(name);
    if (file == NULL
        || harness.store_used + file->length + 65536U >= sizeof harness.store) {
        return false;
    }
    char *copy = &harness.store[harness.store_used];
    (void)memcpy(copy, &harness.store[file->start], file->length + 1U);
    if (!harness_edit(copy, file->length + 65536U, from, to)) {
        return false;
    }
    file->start = harness.store_used;
    file->length = strlen(copy);
    harness.store_used += file->length + 1U;
    return true;
}

static bool read_store(void *context, const char *name, char *text, size_t cap,
                       size_t *length)
{
    (void)context;
    const HarnessFile *file = harness_file(name);
    if (file == NULL || file->length >= cap) {
        return false;
    }
    (void)memcpy(text, &harness.store[file->start], file->length + 1U);
    *length = file->length;
    return true;
}

bool harness_read(void)
{
    const CpReadSource source = {read_store, NULL};
    return (bool)(cp_read_project(&harness.project, harness.design.project,
                                  &source, &harness.error)
                  && cp_read_connect(&harness.project, &harness.error));
}

bool harness_verify(void)
{
    return cp_schem_verify(&harness.design, &harness.project, &harness.proof,
                           &harness.error);
}

const char *harness_run(void)
{
    if (harness_model() && harness_write() && harness_read()
        && harness_verify()) {
        return "";
    }
    return harness.error.error.reason[0] == '\0' ? "no_reason"
                                                 : harness.error.error.reason;
}
