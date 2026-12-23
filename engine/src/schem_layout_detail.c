#include "schem_arrange.h"
#include "schem_layout_bank.h"
#include "text.h"

/* The detail style. The sheet has functional sections with a heading in the
 * central region: the groups of the plan, and automatic sections for the other
 * components. Parts with two vertical pins are in banks, and each other unit
 * is one block with labels. The regions for the pin index and for the notes
 * stay free. No text becomes smaller: the paper becomes larger. */

enum {
    TITLE_SIZE = 2 * CP_LAYOUT_TEXT_SIZE,
    HEADING_SIZE = 1778000,
    HEADING_SPACE = 2 * CP_LAYOUT_PITCH,
    PATH_PLACE = 2 * CP_LAYOUT_PITCH,
    BLOCK_GAP = 2 * CP_LAYOUT_PITCH,
    PORT_STEP = 2 * CP_LAYOUT_PITCH,
    PORT_ROWS = 16
};

typedef enum {
    ROLE_CONNECTOR = 0,
    ROLE_CHANNEL,
    ROLE_DEVICE,
    ROLE_BYPASS,
    ROLE_BIAS,
    ROLE_OTHER,
    ROLE_TEST_POINT,
    ROLE_COUNT
} Role;

static const struct {
    const char *key;
    const char *heading;
} role_names[ROLE_COUNT] = {
    {"auto/connector", "Connectors"},
    {"auto/channel", "Signal conditioning"},
    {"auto/device", ""},
    {"auto/bypass", "Supply bypass"},
    {"auto/bias", "Bias"},
    {"auto/other", "Other components"},
    {"auto/test_point", "Test points"}};

typedef struct {
    const CpSchematic *design;
    size_t sheet;
    CpLayout *out;
    CpSchemError *error;
    bool rails[CP_CIRCUIT_MAX_NETS];
    /* The components of the sheet in the natural order of their names. */
    size_t order[CP_CIRCUIT_MAX_COMPONENTS];
    size_t order_count;
    /* These have the index of a component. owner is the device of a bypass
     * part, and member is true for the section that is in work. */
    Role roles[CP_CIRCUIT_MAX_COMPONENTS];
    int owner[CP_CIRCUIT_MAX_COMPONENTS];
    bool passive[CP_CIRCUIT_MAX_COMPONENTS];
    bool member[CP_CIRCUIT_MAX_COMPONENTS];
    CpBankSet bank;
    CpBankRange ranges[CP_CIRCUIT_MAX_COMPONENTS];
    CpArrangeBlock blocks[CP_LAYOUT_MAX_ITEMS];
    CpLayoutMark starts[CP_LAYOUT_MAX_ITEMS + 1];
    size_t block_count;
    CpArrangeSection sections[CP_ARRANGE_MAX_SECTIONS];
    size_t section_count;
    size_t first_heading;
} Detail;

/* Too large for the stack. One process runs one command. */
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static Detail detail_state;

static bool limit(const Detail *t)
{
    return cp_schem_limit(t->error, t->design->sheets[t->sheet].file);
}

/* Functions of the components */

static void find_rails_of(Detail *t, size_t component)
{
    const CpSchematic *d = t->design;
    const CpSchemPart *part = &d->parts[d->components[component].part];
    for (size_t k = 0U; k < part->record_pin_count; ++k) {
        const CpSchemRecordPin *pin =
            &d->record_pins[part->record_pin_start + k];
        int graph = cp_schem_graph_pin(d, component, pin->number);
        int net = graph < 0 ? CP_SCHEM_NONE : d->graph.pins[graph].net_index;
        if (net >= 0 && (pin->type == CP_PIN_POWER_IN
                         || pin->type == CP_PIN_POWER_OUT)) {
            t->rails[net] = true;
        }
    }
}

/* A supply net has a supply pin on any sheet, or a power flag. */
static void find_rails(Detail *t)
{
    const CpSchematic *d = t->design;
    for (size_t i = 0U; i < d->graph.component_count; ++i) {
        find_rails_of(t, i);
    }
    for (size_t i = 0U; i < d->net_count; ++i) {
        if (d->nets[i].power_flag) {
            t->rails[d->nets[i].net] = true;
        }
    }
}

static void find_order(Detail *t)
{
    const CpSchematic *d = t->design;
    for (size_t i = 0U; i < d->graph.component_count; ++i) {
        if (d->components[i].instance != d->sheets[t->sheet].first) {
            continue;
        }
        size_t at = t->order_count;
        while (at > 0U && cp_natural_compare(d->components[i].reference,
                   d->components[t->order[at - 1U]].reference) < 0) {
            t->order[at] = t->order[at - 1U];
            at--;
        }
        t->order[at] = i;
        t->order_count++;
    }
}

/* True when the letters of the reference are the prefix. */
static bool has_prefix(const char *reference, const char *prefix) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t i = 0U;
    while (prefix[i] != '\0' && reference[i] == prefix[i]) {
        i++;
    }
    return (bool)(prefix[i] == '\0' && reference[i] >= '0'
                  && reference[i] <= '9');
}

static Role role_of_name(const char *reference)
{
    static const char *const connectors[] = {"J", "P", "CN", "CON"};
    if (has_prefix(reference, "TP")) {
        return ROLE_TEST_POINT;
    }
    for (size_t i = 0U; i < sizeof connectors / sizeof connectors[0]; ++i) {
        if (has_prefix(reference, connectors[i])) {
            return ROLE_CONNECTOR;
        }
    }
    return ROLE_COUNT;
}

static bool on_net(const CpSchematic *d, size_t component, size_t net) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSchemPart *part = &d->parts[d->components[component].part];
    for (size_t i = 0U; i < part->record_pin_count; ++i) {
        int graph = cp_schem_graph_pin(d, component,
            d->record_pins[part->record_pin_start + i].number);
        if (graph >= 0 && d->graph.pins[graph].net_index == (int)net) {
            return true;
        }
    }
    return false;
}

/* The only device with a pin on both nets of a bypass part, or NONE. */
static int bypass_owner(const Detail *t, const CpBankPart *part)
{
    const CpSchematic *d = t->design;
    int found = CP_SCHEM_NONE;
    for (size_t i = 0U; i < t->order_count; ++i) {
        size_t at = t->order[i];
        if (t->roles[at] != ROLE_DEVICE || d->components[at].group >= 0
            || !on_net(d, at, d->nets[part->nets[0]].net)
            || !on_net(d, at, d->nets[part->nets[1]].net)) {
            continue;
        }
        if (found >= 0) {
            return CP_SCHEM_NONE;
        }
        found = (int)at;
    }
    return found;
}

static bool is_rail(const Detail *t, int net)
{
    return (bool)(net >= 0 && t->rails[t->design->nets[net].net]);
}

/* A part between two supplies is a bypass, and one part between a supply and a
 * signal is a bias. Parts that share a signal are a channel. */
static Role role_in_set(const Detail *t, const CpBankPart *part)
{
    size_t size = 0U;
    for (size_t i = 0U; i < t->bank.part_count; ++i) {
        size += t->bank.parts[i].set == part->set ? 1U : 0U;
    }
    if (is_rail(t, part->nets[0]) && is_rail(t, part->nets[1])) {
        return ROLE_BYPASS;
    }
    if (part->nets[0] < 0 || part->nets[1] < 0) {
        return ROLE_OTHER;
    }
    return size == 1U && (is_rail(t, part->nets[0]) || is_rail(t, part->nets[1]))
        ? ROLE_BIAS : ROLE_CHANNEL;
}

static void find_roles(Detail *t)
{
    const CpSchematic *d = t->design;
    t->bank.part_count = 0U;
    for (size_t i = 0U; i < t->order_count; ++i) {
        size_t at = t->order[i];
        CpBankPart *part = &t->bank.parts[t->bank.part_count];
        Role role = role_of_name(d->components[at].reference);
        bool two = cp_bank_part(d, t->sheet, at, part);
        t->owner[at] = CP_SCHEM_NONE;
        t->passive[at] = (bool)(role == ROLE_COUNT && two && part->vertical);
        t->roles[at] = role != ROLE_COUNT ? role
            : d->parts[d->components[at].part].symbol_pin_count > 2U
                ? ROLE_DEVICE : ROLE_OTHER;
        if (role == ROLE_COUNT && two && d->components[at].group < 0) {
            t->bank.part_count++;
        }
    }
    cp_bank_join(&t->bank, d, t->rails);
    for (size_t i = 0U; i < t->bank.part_count; ++i) {
        const CpBankPart *part = &t->bank.parts[i];
        t->roles[part->component] = role_in_set(t, part);
        if (t->roles[part->component] == ROLE_BYPASS) {
            t->owner[part->component] = bypass_owner(t, part);
        }
    }
}

/* Blocks */

static bool end_block(Detail *t, const CpSchemBox *box, uint64_t signature)
{
    if (t->block_count >= (size_t)CP_LAYOUT_MAX_ITEMS) {
        return limit(t);
    }
    const CpArrangeBlock block = {*box, signature, box->top, 0, 0};
    t->blocks[t->block_count] = block;
    t->block_count++;
    t->starts[t->block_count] = cp_layout_mark(t->out);
    return true;
}

static bool put_item(const Detail *t, CpItemKind kind, size_t index, // NOLINT(bugprone-easily-swappable-parameters)
                     unsigned unit, CpSchemBox *box)
{
    CpLayoutItem item;
    cp_zero_bytes(&item, sizeof item);
    item.kind = kind;
    item.index = index;
    item.unit = unit;
    return cp_layout_cell(t->design, t->sheet, t->out, &item, box, t->error)
        ? true
        : (bool)(t->error->error.status != CP_STATUS_OK ? false : limit(t));
}

static bool put_units(Detail *t, size_t component)
{
    const size_t part = t->design->components[component].part;
    CpSchemBox box;
    for (unsigned u = 1U; u <= t->design->parts[part].unit_count; ++u) {
        uint64_t signature = 1U
            + (uint64_t)part * (uint64_t)(CP_CIRCUIT_MAX_UNITS + 1) + u;
        if (!put_item(t, CP_ITEM_UNIT, component, u, &box)
            || !end_block(t, &box, signature)) {
            return false;
        }
    }
    return true;
}

static bool put_banks(Detail *t)
{
    CpBankSet *set = &t->bank;
    set->part_count = 0U;
    set->sheet = t->sheet;
    for (size_t i = 0U; i < t->order_count; ++i) {
        size_t at = t->order[i];
        if (t->member[at] && t->passive[at]
            && cp_bank_part(t->design, t->sheet, at,
                            &set->parts[set->part_count])) {
            set->part_count++;
        }
    }
    cp_bank_join(set, t->design, t->rails);
    cp_bank_columns(set, t->design, t->rails);
    size_t count = 0U;
    for (size_t column = 0U; column < set->column_count;
         column += t->ranges[count - 1U].count) {
        t->ranges[count] = cp_bank_next(set, t->design, t->rails, column);
        count++;
    }
    cp_bank_measure(set, t->ranges, count, t->design);
    for (size_t i = 0U; i < count; ++i) {
        CpSchemBox box;
        if (!cp_bank_draw(set, &t->ranges[i], t->design, t->out, &box)) {
            return limit(t);
        }
        if (!end_block(t, &box, t->ranges[i].signature)) {
            return false;
        }
    }
    return true;
}

static bool put_units_of_role(Detail *t, Role role)
{
    for (size_t i = 0U; i < t->order_count; ++i) {
        size_t at = t->order[i];
        if (t->member[at] && !t->passive[at] && t->roles[at] == role
            && !put_units(t, at)) {
            return false;
        }
    }
    return true;
}

/* The members of the section: connectors, devices, banks, the other parts and
 * test points. */
static bool put_members(Detail *t)
{
    return (bool)(put_units_of_role(t, ROLE_CONNECTOR)
                  && put_units_of_role(t, ROLE_DEVICE) && put_banks(t)
                  && put_units_of_role(t, ROLE_CHANNEL)
                  && put_units_of_role(t, ROLE_BYPASS)
                  && put_units_of_role(t, ROLE_BIAS)
                  && put_units_of_role(t, ROLE_OTHER)
                  && put_units_of_role(t, ROLE_TEST_POINT));
}

/* Sections */

static void cover(CpSchemBox *area, const CpSchemBox *box, int64_t y)
{
    area->left = box->left < area->left ? box->left : area->left;
    area->top = box->top + y < area->top ? box->top + y : area->top;
    area->right = box->right > area->right ? box->right : area->right;
    area->bottom = box->bottom + y > area->bottom ? box->bottom + y
                                                  : area->bottom;
}

/* Equal blocks get equal areas, so that they come in columns. */
static void equalize(Detail *t, size_t first)
{
    const size_t count = t->block_count - first;
    for (size_t i = 0U; i < count * count; ++i) {
        CpArrangeBlock *block = &t->blocks[first + i / count];
        const CpArrangeBlock *other = &t->blocks[first + i % count];
        if (other->signature == block->signature) {
            cover(&block->box, &other->box, 0);
        }
        block->reference_y = block->box.top;
    }
}

static bool add_text(const Detail *t, CpLayoutTextRole role,
                     const char *const parts[3], int64_t size) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpLayoutText text;
    CpText key;
    cp_zero_bytes(&text, sizeof text);
    cp_text_init(&key, text.key, sizeof text.key);
    cp_text_add(&key, parts[0]);
    if (parts[1][0] != '\0') {
        cp_text_char(&key, '/');
        cp_text_add(&key, parts[1]);
    }
    text.role = role;
    text.size = size;
    text.bold = (bool)(role != CP_TEXT_PATH);
    return (bool)((!key.failed && cp_copy(text.text, sizeof text.text, parts[2])
                   && cp_layout_add_text(t->out, &text)) || limit(t));
}

/* Close the section that starts at this block. key, id and heading are the
 * parts. A section without a block does not exist. */
static bool end_section(Detail *t, size_t first, const char *const parts[3])
{
    if (t->block_count == first) {
        return true;
    }
    if (t->section_count >= (size_t)CP_ARRANGE_MAX_SECTIONS) {
        return limit(t);
    }
    equalize(t, first);
    if (!add_text(t, CP_TEXT_HEADING, parts, HEADING_SIZE)) {
        return false;
    }
    const CpSchemBox box =
        cp_layout_text_box(&t->out->texts[t->out->text_count - 1U]);
    CpArrangeSection *s = &t->sections[t->section_count];
    s->first = first;
    s->count = t->block_count - first;
    s->title_width = box.right - box.left;
    s->title_height = HEADING_SPACE;
    t->section_count++;
    return true;
}

/* One port at the next row of its block. A full block ends first. */
static bool put_port(Detail *t, size_t net, size_t *row, CpSchemBox *area)
{
    CpSchemBox box;
    if (*row == (size_t)PORT_ROWS) {
        const CpSchemBox empty = {0, 0, 0, 0};
        if (!end_block(t, area, 1U)) {
            return false;
        }
        *area = empty;
        *row = 0U;
    }
    const CpLayoutMark from = cp_layout_mark(t->out);
    const int64_t y = (int64_t)*row * PORT_STEP;
    if (!put_item(t, CP_ITEM_PORT, net, 0U, &box)) {
        return false;
    }
    const CpLayoutMark to = cp_layout_mark(t->out);
    cp_layout_shift(t->out, &from, &to, 0, y);
    cover(area, &box, y);
    *row += 1U;
    return true;
}

static bool put_ports(Detail *t)
{
    const CpSchemSheet *sheet = &t->design->sheets[t->sheet];
    const size_t first = t->block_count;
    CpSchemBox area = {0, 0, 0, 0};
    size_t rows = 0U;
    for (size_t i = 0U; i < sheet->net_count; ++i) {
        const size_t net = sheet->net_start + i;
        if (t->design->nets[net].port && !put_port(t, net, &rows, &area)) {
            return false;
        }
    }
    const char *const parts[3] = {"auto/interface", "", "Interface"};
    return (bool)((rows == 0U || end_block(t, &area, 1U))
                  && end_section(t, first, parts));
}

static bool put_children(Detail *t)
{
    const CpSchematic *d = t->design;
    const size_t first = t->block_count;
    for (size_t i = 0U; i < d->instance_count; ++i) {
        CpSchemBox box;
        if (d->instances[i].parent == (int)d->sheets[t->sheet].first
            && (!put_item(t, CP_ITEM_SHEET, i, 0U, &box)
                || !end_block(t, &box, 2U + d->instances[i].sheet))) {
            return false;
        }
    }
    const char *const parts[3] = {"auto/sheets", "", "Child sheets"};
    return end_section(t, first, parts);
}

static bool put_flags(Detail *t)
{
    const CpSchemSheet *sheet = &t->design->sheets[t->sheet];
    const size_t first = t->block_count;
    for (size_t i = 0U; i < sheet->net_count; ++i) {
        CpSchemBox box;
        if (t->design->nets[sheet->net_start + i].power_flag
            && (!put_item(t, CP_ITEM_FLAG, sheet->net_start + i, 1U, &box)
                || !end_block(t, &box, 1U))) {
            return false;
        }
    }
    const char *const parts[3] = {"auto/flags", "", "Power flags"};
    return end_section(t, first, parts);
}

static bool put_groups(Detail *t)
{
    const CpSchematic *d = t->design;
    const CpSchemSheet *sheet = &d->sheets[t->sheet];
    for (size_t g = 0U; g < sheet->group_count; ++g) {
        const CpSchemGroup *group = &d->groups[sheet->group_start + g];
        const size_t first = t->block_count;
        for (size_t i = 0U; i < t->order_count; ++i) {
            t->member[t->order[i]] = (bool)(d->components[t->order[i]].group
                == (int)(sheet->group_start + g));
        }
        const char *const parts[3] = {"group",
            d->graph.components[group->first].source_component_id,
            group->heading};
        if (!put_members(t) || !end_section(t, first, parts)) {
            return false;
        }
    }
    return true;
}

/* A device with the bypass parts that belong to it only. */
static bool put_device(Detail *t, size_t device)
{
    const CpSchematic *d = t->design;
    const size_t first = t->block_count;
    for (size_t i = 0U; i < t->order_count; ++i) {
        size_t at = t->order[i];
        t->member[at] = (bool)(at == device
            || (d->components[at].group < 0 && t->owner[at] == (int)device));
    }
    const char *const parts[3] = {role_names[ROLE_DEVICE].key,
        d->graph.components[device].source_component_id,
        d->components[device].value};
    return (bool)(put_members(t) && end_section(t, first, parts));
}

static bool put_role(Detail *t, Role role)
{
    const CpSchematic *d = t->design;
    const size_t first = t->block_count;
    for (size_t i = 0U; i < t->order_count; ++i) {
        size_t at = t->order[i];
        bool own = (bool)(d->components[at].group < 0 && t->roles[at] == role);
        if (own && role == ROLE_DEVICE && !put_device(t, at)) {
            return false;
        }
        t->member[at] = (bool)(own && t->owner[at] < 0);
    }
    const char *const parts[3] = {role_names[role].key, "",
                                  role_names[role].heading};
    return (bool)(role == ROLE_DEVICE
                  || (put_members(t) && end_section(t, first, parts)));
}

static bool put_sections(Detail *t)
{
    if (!put_ports(t) || !put_children(t) || !put_groups(t)) {
        return false;
    }
    for (int r = 0; r < (int)ROLE_COUNT; ++r) {
        if (!put_role(t, (Role)r)) {
            return false;
        }
    }
    return put_flags(t);
}

/* Page */

static bool put_title(const Detail *t)
{
    const CpSchemSheet *sheet = &t->design->sheets[t->sheet];
    const char *const title[3] = {"title", "", sheet->title};
    const char *const path[3] = {"path", "", "${SHEETPATH}"};
    return (bool)(add_text(t, CP_TEXT_TITLE, title, TITLE_SIZE)
                  && add_text(t, CP_TEXT_PATH, path, CP_LAYOUT_TEXT_SIZE));
}

/* KiCad replaces the path text with the names of the sheets, so the longest
 * path of this file must be in the region too. */
static bool title_fits(const Detail *t)
{
    const CpSchematic *d = t->design;
    const CpSchemBox *area = &t->out->frame.heading;
    const CpSchemBox title = cp_layout_text_box(&t->out->texts[0]);
    int64_t width = title.right - title.left;
    for (size_t i = 0U; i < d->instance_count; ++i) {
        int64_t own = cp_layout_text_width(d->instances[i].path)
            + cp_layout_text_width("//");
        width = d->instances[i].sheet == t->sheet && own > width ? own : width;
    }
    return (bool)(width <= area->right - area->left);
}

static void move_all(const Detail *t)
{
    CpLayout *out = t->out;
    out->texts[0].x = out->frame.heading.left;
    out->texts[0].y = out->frame.heading.top;
    out->texts[1].x = out->frame.heading.left;
    out->texts[1].y = out->frame.heading.top + PATH_PLACE;
    for (size_t i = 0U; i < t->section_count; ++i) {
        out->texts[t->first_heading + i].x = t->sections[i].box.left;
        out->texts[t->first_heading + i].y = t->sections[i].box.top;
    }
    for (size_t i = 0U; i < t->block_count; ++i) {
        cp_layout_shift(out, &t->starts[i], &t->starts[i + 1U],
                        t->blocks[i].dx, t->blocks[i].dy);
    }
}

static bool select_paper(Detail *t)
{
    const CpSchemSheet *sheet = &t->design->sheets[t->sheet];
    for (size_t i = 0U; i < (size_t)CP_LAYOUT_PAPERS; ++i) {
        cp_layout_set_paper(t->out, i);
        if (sheet->paper[0] != '\0'
            && !cp_text_is(sheet->paper, t->out->paper)) {
            continue;
        }
        const CpArrangePage page = {t->out->frame.body, BLOCK_GAP, NULL, 0U};
        if (title_fits(t)
            && cp_arrange(&page, t->sections, t->section_count, t->blocks)) {
            move_all(t);
            return true;
        }
    }
    return cp_schem_refuse(t->error, "layout_page_full", sheet->file,
        "The detail layout does not fit on the permitted paper at the normal text size. Select a larger paper, or divide the group into smaller groups.");
}

bool cp_layout_detail(const CpSchematic *design, size_t sheet,
                      CpLayout *layout, CpSchemError *error)
{
    if (design == NULL || layout == NULL || error == NULL
        || sheet >= design->sheet_count) {
        return false;
    }
    Detail *t = &detail_state;
    cp_zero_bytes(t, sizeof *t);
    t->design = design;
    t->sheet = sheet;
    t->out = layout;
    t->error = error;
    cp_layout_start(layout, 0U);
    find_rails(t);
    find_order(t);
    find_roles(t);
    if (!put_title(t)) {
        return false;
    }
    t->first_heading = layout->text_count;
    return (bool)(put_sections(t) && select_paper(t)
                  && cp_layout_check(design, sheet, layout, error));
}
