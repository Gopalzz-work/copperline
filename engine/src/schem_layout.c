#include "schem_layout_sides.h"
#include "text.h"

/* The boundary of the layout: the style of each sheet, the papers with their
 * regions, and the elements that all styles make. */

enum {
    CHARACTER = 1300000,
    PAGE_MARGIN = 12700000,
    HEADING_HEIGHT = 17780000,
    INDEX_WIDTH = 60960000,
    REGION_GAP = 5080000,
    NOTES_HEIGHT = 35560000,
    BLOCK_WIDTH = 121920000,
    BLOCK_HEIGHT = 45720000
};

typedef struct {
    const char *name;
    int64_t width;
    int64_t height;
} Paper;

static const Paper papers[CP_LAYOUT_PAPERS] = {{"A4", 297000000, 210000000},
    {"A3", 420000000, 297000000}, {"A2", 594000000, 420000000},
    {"A1", 841000000, 594000000}, {"A0", 1189000000, 841000000}};

const char cp_layout_overview_legend[] =
    "Signals go from left to right. Power is above the blocks, and feedback is below them.";

int64_t cp_layout_text_width(const char *text)
{
    return ((int64_t)cp_schem_columns(text) + 1) * CHARACTER;
}

int64_t cp_layout_reference_width(const CpSchematic *design, size_t sheet, // NOLINT(bugprone-easily-swappable-parameters)
                                  size_t component)
{
    const CpSchemComponent *own = &design->components[component];
    int64_t width = cp_layout_text_width(own->reference);
    for (size_t i = 0U; i < design->instance_count; ++i) {
        int same = design->instances[i].sheet != sheet ? CP_SCHEM_NONE
            : cp_schem_counterpart(design, design->instances[i].path,
                  design->graph.components[component].display_reference);
        int64_t other = same < 0 ? 0
            : cp_layout_text_width(design->components[same].reference);
        width = other > width ? other : width;
    }
    return design->parts[own->part].unit_count > 1U ? width + CHARACTER : width;
}

int64_t cp_layout_field_width(const CpSchematic *design, size_t sheet, // NOLINT(bugprone-easily-swappable-parameters)
                              size_t component)
{
    int64_t reference = cp_layout_reference_width(design, sheet, component);
    int64_t value = cp_layout_text_width(design->components[component].value);
    return reference > value ? reference : value;
}

/* A length to the grid, not more than the value. */
static int64_t down(int64_t value)
{
    return value / CP_LAYOUT_PITCH * CP_LAYOUT_PITCH;
}

static void set_frame(CpLayout *layout)
{
    CpLayoutFrame *f = &layout->frame;
    const int64_t margin = PAGE_MARGIN;
    const int64_t right = down(layout->paper_width - margin);
    const int64_t bottom = down(layout->paper_height - margin);
    const CpSchemBox page = {margin, margin, right, bottom};
    const CpSchemBox block = {layout->paper_width - BLOCK_WIDTH,
        layout->paper_height - BLOCK_HEIGHT, layout->paper_width,
        layout->paper_height};
    const int64_t body_top = margin + HEADING_HEIGHT;
    const int64_t body_right = right - INDEX_WIDTH - REGION_GAP;
    const int64_t body_bottom = bottom - NOTES_HEIGHT - REGION_GAP;
    const CpSchemBox heading = {margin, margin, right, body_top};
    const CpSchemBox body = {margin, body_top, body_right, body_bottom};
    const CpSchemBox index = {right - INDEX_WIDTH, body_top, right,
        down(layout->paper_height - BLOCK_HEIGHT)};
    const CpSchemBox notes = {margin, bottom - NOTES_HEIGHT,
        down(layout->paper_width - BLOCK_WIDTH), bottom};
    f->page = page;
    f->title_block = block;
    f->heading = heading;
    f->body = body;
    f->index = index;
    f->notes = notes;
}

void cp_layout_set_paper(CpLayout *layout, size_t paper)
{
    if (layout == NULL || paper >= (size_t)CP_LAYOUT_PAPERS) {
        return;
    }
    layout->paper = papers[paper].name;
    layout->paper_width = papers[paper].width;
    layout->paper_height = papers[paper].height;
    set_frame(layout);
    cp_sides_fit(layout);
}

void cp_layout_start(CpLayout *layout, size_t paper)
{
    if (layout == NULL || paper >= (size_t)CP_LAYOUT_PAPERS) {
        return;
    }
    layout->item_count = 0U;
    layout->wire_count = 0U;
    layout->junction_count = 0U;
    layout->no_connect_count = 0U;
    layout->label_count = 0U;
    layout->sheet_pin_count = 0U;
    layout->text_count = 0U;
    layout->pin_index = CP_INDEX_NOT_APPLICABLE;
    cp_layout_set_paper(layout, paper);
}

/* Parts of the drawing */

CpLayoutMark cp_layout_mark(const CpLayout *layout)
{
    const CpLayoutMark mark = {layout->item_count, layout->wire_count,
        layout->junction_count, layout->no_connect_count, layout->label_count,
        layout->sheet_pin_count};
    return mark;
}

static void shift_points(CpLayoutPoint *points, size_t from, size_t to, // NOLINT(bugprone-easily-swappable-parameters)
                         int64_t dx, int64_t dy)
{
    for (size_t i = from; i < to; ++i) {
        points[i].x += dx;
        points[i].y += dy;
    }
}

void cp_layout_shift(CpLayout *layout, const CpLayoutMark *from,
                     const CpLayoutMark *to, int64_t dx, int64_t dy) // NOLINT(bugprone-easily-swappable-parameters)
{
    for (size_t i = from->item; i < to->item; ++i) {
        layout->items[i].x += dx;
        layout->items[i].y += dy;
        layout->items[i].text_x += dx;
        layout->items[i].text_y += dy;
    }
    for (size_t i = from->wire; i < to->wire; ++i) {
        layout->wires[i].x1 += dx;
        layout->wires[i].x2 += dx;
        layout->wires[i].y1 += dy;
        layout->wires[i].y2 += dy;
    }
    shift_points(layout->junctions, from->junction, to->junction, dx, dy);
    shift_points(layout->no_connects, from->no_connect, to->no_connect, dx, dy);
    for (size_t i = from->label; i < to->label; ++i) {
        layout->labels[i].x += dx;
        layout->labels[i].y += dy;
    }
    for (size_t i = from->sheet_pin; i < to->sheet_pin; ++i) {
        layout->sheet_pins[i].x += dx;
        layout->sheet_pins[i].y += dy;
    }
}

/* Elements */

bool cp_layout_add_item(CpLayout *layout, const CpLayoutItem *item,
                        size_t *index)
{
    if (layout->item_count >= (size_t)CP_LAYOUT_MAX_ITEMS) {
        return false;
    }
    *index = layout->item_count;
    layout->items[layout->item_count] = *item;
    layout->item_count++;
    return true;
}

bool cp_layout_add_wire(CpLayout *layout, const CpLayoutWire *wire)
{
    if (layout->wire_count >= (size_t)CP_LAYOUT_MAX_WIRES) {
        return false;
    }
    layout->wires[layout->wire_count] = *wire;
    layout->wire_count++;
    return true;
}

bool cp_layout_add_junction(CpLayout *layout, const CpLayoutPoint *point)
{
    if (layout->junction_count >= (size_t)CP_LAYOUT_MAX_WIRES) {
        return false;
    }
    layout->junctions[layout->junction_count] = *point;
    layout->junction_count++;
    return true;
}

bool cp_layout_add_no_connect(CpLayout *layout, const CpLayoutPoint *point)
{
    if (layout->no_connect_count >= (size_t)CP_LAYOUT_MAX_LABELS) {
        return false;
    }
    layout->no_connects[layout->no_connect_count] = *point;
    layout->no_connect_count++;
    return true;
}

bool cp_layout_add_label(CpLayout *layout, const CpLayoutLabel *label)
{
    if (layout->label_count >= (size_t)CP_LAYOUT_MAX_LABELS) {
        return false;
    }
    layout->labels[layout->label_count] = *label;
    layout->label_count++;
    return true;
}

bool cp_layout_add_sheet_pin(CpLayout *layout, const CpLayoutSheetPin *pin)
{
    if (layout->sheet_pin_count >= (size_t)CP_LAYOUT_MAX_SHEET_PINS) {
        return false;
    }
    layout->sheet_pins[layout->sheet_pin_count] = *pin;
    layout->sheet_pin_count++;
    return true;
}

bool cp_layout_add_text(CpLayout *layout, const CpLayoutText *text)
{
    if (layout->text_count >= (size_t)CP_LAYOUT_MAX_TEXTS) {
        return false;
    }
    layout->texts[layout->text_count] = *text;
    layout->text_count++;
    return true;
}

/* Nets */

int cp_layout_sheet_pin(const CpSchematic *design, size_t instance, // NOLINT(bugprone-easily-swappable-parameters)
                        size_t index, size_t *port)
{
    const CpSchemInstance *child = &design->instances[instance];
    const CpSchemSheet *sheet = &design->sheets[child->sheet];
    const CpSchemSheet *parent =
        &design->sheets[design->instances[child->parent].sheet];
    size_t found = 0U;
    for (size_t i = 0U; i < sheet->net_count; ++i) {
        const CpSchemLocalNet *net = &design->nets[sheet->net_start + i];
        if (!net->port) {
            continue;
        }
        if (found == index) {
            int own = child->net_of[net->net];
            *port = sheet->net_start + i;
            return own < 0 ? CP_SCHEM_NONE
                : cp_schem_local_net(design, parent, (size_t)own);
        }
        found++;
    }
    return CP_SCHEM_NONE;
}

int cp_layout_owner_net(const CpSchematic *design, size_t sheet, // NOLINT(bugprone-easily-swappable-parameters)
                        const CpLayout *layout, const CpLayoutOwner *owner)
{
    const CpLayoutItem *item = &layout->items[owner->item];
    if (item->kind == CP_ITEM_FLAG || item->kind == CP_ITEM_PORT) {
        return (int)item->index;
    }
    if (item->kind == CP_ITEM_SHEET) {
        size_t port = 0U;
        return cp_layout_sheet_pin(design, item->index, owner->pin, &port);
    }
    const CpSchemPart *part = &design->parts[design->components[item->index].part];
    if (owner->pin >= part->symbol_pin_count) {
        return CP_SCHEM_NONE;
    }
    const CpSchemSymbolPin *pin =
        &design->symbol_pins[part->symbol_pin_start + owner->pin];
    int graph = cp_schem_graph_pin(design, item->index,
                                   design->record_pins[pin->record].number);
    int net = graph < 0 ? CP_SCHEM_NONE : design->graph.pins[graph].net_index;
    return net < 0 ? CP_SCHEM_NONE
        : cp_schem_local_net(design, &design->sheets[sheet], (size_t)net);
}

/* Style */

bool cp_layout_sheet(const CpSchematic *design, size_t sheet, CpLayout *layout,
                     CpSchemError *error)
{
    if (design == NULL || layout == NULL || error == NULL
        || sheet >= design->sheet_count) {
        return false;
    }
    cp_zero_bytes(&layout->sides, sizeof layout->sides);
    switch (design->sheets[sheet].style) {
    case CP_STYLE_SIMPLE:
        return cp_layout_simple(design, sheet, layout, error);
    case CP_STYLE_DETAIL:
        return cp_layout_with_sides(design, sheet, layout, error);
    case CP_STYLE_OVERVIEW:
        return cp_layout_overview(design, sheet, layout, error);
    default:
        return cp_schem_refuse(error, "unsupported_style",
            design->sheets[sheet].file,
            "This version of Copperline does not have the style that the plan selects.");
    }
}
