#include "schem_layout_sides.h"
#include "schem_layout_index.h"
#include "schem_layout_notes.h"
#include "text.h"

/* parts are the components with a table in the natural order of their
 * references. rails is true for each supply net of the graph. unused is the
 * error of a sheet that has no space for the index. */
typedef struct {
    size_t parts[CP_CIRCUIT_MAX_COMPONENTS];
    size_t part_count;
    bool rails[CP_CIRCUIT_MAX_NETS];
    CpSchemError unused;
} Sides;

/* Too large for the stack. One process runs one command. */
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static Sides sides_state;

/* The supply nets. This is the rule of the style detail: the net has a supply
 * pin on any sheet, or a power flag. */

static void find_rails_of(Sides *s, const CpSchematic *d, size_t component)
{
    const CpSchemPart *part = &d->parts[d->components[component].part];
    for (size_t i = 0U; i < part->record_pin_count; ++i) {
        const CpSchemRecordPin *pin =
            &d->record_pins[part->record_pin_start + i];
        int graph = cp_schem_graph_pin(d, component, pin->number);
        int net = graph < 0 ? CP_SCHEM_NONE : d->graph.pins[graph].net_index;
        if (net >= 0 && (pin->type == CP_PIN_POWER_IN
                         || pin->type == CP_PIN_POWER_OUT)) {
            s->rails[net] = true;
        }
    }
}

/* The flag of a reused sheet is a flag in each of its instances. */
static void find_flags(Sides *s, const CpSchematic *d,
                       const CpSchemInstance *instance)
{
    const CpSchemSheet *sheet = &d->sheets[instance->sheet];
    for (size_t i = 0U; i < sheet->net_count; ++i) {
        const CpSchemLocalNet *net = &d->nets[sheet->net_start + i];
        const int own = instance->net_of[net->net];
        if (net->power_flag && own >= 0) {
            s->rails[own] = true;
        }
    }
}

static void find_rails(Sides *s, const CpSchematic *d)
{
    for (size_t i = 0U; i < d->graph.component_count; ++i) {
        find_rails_of(s, d, i);
    }
    for (size_t i = 0U; i < d->instance_count; ++i) {
        find_flags(s, d, &d->instances[i]);
    }
}

/* The parts with a table */

static bool has_prefix(const char *reference, const char *prefix) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t i = 0U;
    while (prefix[i] != '\0' && reference[i] == prefix[i]) {
        i++;
    }
    return (bool)(prefix[i] == '\0' && reference[i] >= '0'
                  && reference[i] <= '9');
}

/* A connector, and each other part with more than two pins. A test point has
 * no table. The prefixes are those of the style detail. */
static bool has_table(const CpSchematic *d, size_t component)
{
    static const char *const connectors[] = {"J", "P", "CN", "CON"};
    const CpSchemComponent *own = &d->components[component];
    if (has_prefix(own->reference, "TP")) {
        return false;
    }
    bool table = (bool)(d->parts[own->part].record_pin_count > 2U);
    for (size_t i = 0U; i < sizeof connectors / sizeof connectors[0]; ++i) {
        table = (bool)(table || has_prefix(own->reference, connectors[i]));
    }
    return table;
}

static void find_parts(Sides *s, const CpSchematic *d, size_t sheet)
{
    for (size_t i = 0U; i < d->graph.component_count; ++i) {
        if (d->components[i].instance != d->sheets[sheet].first
            || !has_table(d, i)) {
            continue;
        }
        size_t at = s->part_count;
        while (at > 0U && cp_natural_compare(d->components[i].reference,
                   d->components[s->parts[at - 1U]].reference) < 0) {
            s->parts[at] = s->parts[at - 1U];
            at--;
        }
        s->parts[at] = i;
        s->part_count++;
    }
}

/* Page */

void cp_sides_fit(CpLayout *layout)
{
    if (layout == NULL || layout->sides.design == NULL) {
        return;
    }
    CpLayoutSides *sides = &layout->sides;
    sides->fits = (bool)(cp_notes_fit(sides->design, sides->sheet, layout)
                         && (!sides->index || cp_index_fit(layout)));
    if (!sides->fits) {
        layout->frame.body.right = layout->frame.body.left;
        layout->frame.body.bottom = layout->frame.body.top;
    }
}

/* Without space for the notes, the region for the circuit is empty, so the
 * circuit does not fit too. Look at the notes on the largest permitted paper. */
static bool notes_fit(const CpSchematic *design, size_t sheet,
                      CpLayout *layout)
{
    const char *paper = design->sheets[sheet].paper;
    bool found = false;
    for (size_t i = 0U; i < (size_t)CP_LAYOUT_PAPERS && !found; ++i) {
        cp_layout_set_paper(layout, i);
        found = (bool)(paper[0] != '\0' && cp_text_is(paper, layout->paper));
    }
    return layout->sides.fits;
}

/* One attempt, with or without space for the index. */
static bool place(const CpSchematic *design, size_t sheet, CpLayout *layout,
                  bool index, CpSchemError *error)
{
    const CpLayoutSides sides = {design, sheet, index, false};
    layout->sides = sides;
    CpSchemError own;
    cp_zero_bytes(&own, sizeof own);
    bool good = cp_layout_detail(design, sheet, layout, &own);
    if (!good && !index
        && cp_text_is(own.error.reason, "layout_page_full")
        && !notes_fit(design, sheet, layout)) {
        (void)cp_schem_refuse(error, "layout_page_full",
            design->sheets[sheet].file,
            "The notes of the detail layout do not fit on the permitted paper. Select a larger paper or remove notes.");
    } else if (!good) {
        *error = own;
    }
    good = (bool)(good && (!index || (cp_index_draw(layout)
        && cp_layout_check(design, sheet, layout, error))));
    layout->sides.design = NULL;
    return good;
}

bool cp_layout_with_sides(const CpSchematic *design, size_t sheet,
                          CpLayout *layout, CpSchemError *error)
{
    if (design == NULL || layout == NULL || error == NULL
        || sheet >= design->sheet_count) {
        return false;
    }
    Sides *s = &sides_state;
    cp_zero_bytes(s, sizeof *s);
    find_rails(s, design);
    find_parts(s, design, sheet);
    cp_layout_start(layout, 0U);
    const CpIndexRequest request = {design, sheet, s->parts, s->part_count,
        s->rails, layout->frame.index.right - layout->frame.index.left};
    const bool on_sheet = (bool)(s->part_count > 0U
        && cp_index_prepare(&request)
        && place(design, sheet, layout, true, &s->unused));
    if (!on_sheet && !place(design, sheet, layout, false, error)) {
        return false;
    }
    if (on_sheet) {
        layout->pin_index = CP_INDEX_ON_SHEET;
    } else if (s->part_count > 0U) {
        layout->pin_index = CP_INDEX_OMITTED;
    }
    if ((layout->pin_index == CP_INDEX_OMITTED && !cp_index_omit(layout))
        || !cp_notes_draw(design, sheet, layout)) {
        return cp_schem_limit(error, design->sheets[sheet].file);
    }
    return cp_layout_check(design, sheet, layout, error);
}
