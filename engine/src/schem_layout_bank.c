#include "schem_layout_bank.h"
#include "text.h"

enum {
    /* A row starts with the zone of its horizontal wires: two lines, so that
     * the wires to the left and to the right meet at two T junctions. */
    LINE_STEP = CP_LAYOUT_PITCH,
    PIN_SPACE = CP_LAYOUT_PITCH,
    FIELD_SPACE = CP_LAYOUT_GRID,
    FIELD_STEP = 1905000,
    FIELD_HALF = 952500,
    COLUMN_SPACE = 2 * CP_LAYOUT_PITCH,
    MAX_BANK_COLUMNS = 6,
    MAX_ROWS = 2 * CP_CIRCUIT_MAX_COMPONENTS + 2,
    FIRST_PART = 8
};

typedef struct {
    const CpBankSet *set;
    const CpBankColumn *columns;
    size_t count;
    const CpSchematic *design;
    CpLayout *layout;
    size_t first_item;
    int lowest;
    size_t rows;
    int64_t top[MAX_ROWS];
    int64_t x[MAX_BANK_COLUMNS];
    /* The node of the first column with the entry, or CP_SCHEM_NONE. */
    int entry;
    bool through;
    CpSchemBox area;
} Bank;

/* Too large for the stack. One process runs one command. */
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static Bank bank_state;

/* Parts */

static const CpSchemPart *part_of(const CpSchematic *d, size_t component)
{
    return &d->parts[d->components[component].part];
}

static const CpSchemSymbolPin *pin_of(const CpSchematic *d,
                                      const CpBankPart *part, size_t end)
{
    return &d->symbol_pins[part_of(d, part->component)->symbol_pin_start
                           + part->pins[end]];
}

static bool take_pin(const CpSchematic *d, size_t sheet, CpBankPart *part, // NOLINT(bugprone-easily-swappable-parameters)
                     size_t end)
{
    int graph = cp_schem_graph_pin(d, part->component,
        d->record_pins[pin_of(d, part, end)->record].number);
    int net = graph < 0 ? CP_SCHEM_NONE : d->graph.pins[graph].net_index;
    part->nets[end] = net < 0 ? CP_SCHEM_NONE
        : cp_schem_local_net(d, &d->sheets[sheet], (size_t)net);
    part->marked[end] = (bool)(graph >= 0 && d->no_connect[graph]);
    return (bool)(graph >= 0 && (net < 0 || part->nets[end] >= 0));
}

bool cp_bank_part(const CpSchematic *design, size_t sheet, size_t component, // NOLINT(bugprone-easily-swappable-parameters)
                  CpBankPart *part)
{
    const CpSchemPart *p = part_of(design, component);
    cp_zero_bytes(part, sizeof *part);
    part->component = component;
    if (p->unit_count != 1U || p->symbol_pin_count != 2U) {
        return false;
    }
    bool down = (bool)(design->symbol_pins[p->symbol_pin_start].angle != 90U);
    part->pins[0] = down ? 0U : 1U;
    part->pins[1] = down ? 1U : 0U;
    const CpSchemSymbolPin *top = pin_of(design, part, 0U);
    const CpSchemSymbolPin *bottom = pin_of(design, part, 1U);
    part->vertical = (bool)(top->angle == 270U && bottom->angle == 90U
                            && top->x == bottom->x && top->y > bottom->y);
    return (bool)(take_pin(design, sheet, part, 0U)
                  && take_pin(design, sheet, part, 1U)
                  && (part->nets[0] >= 0 || part->nets[1] >= 0)
                  && part->nets[0] != part->nets[1]);
}

/* Sets */

static bool is_signal(const CpSchematic *d, const bool *rails, int net)
{
    return (bool)(net >= 0 && !rails[d->nets[net].net]);
}

static bool share_signal(const CpSchematic *d, const bool *rails,
                         const CpBankPart *a, const CpBankPart *b)
{
    for (size_t i = 0U; i < 2U; ++i) {
        if (is_signal(d, rails, a->nets[i])
            && (a->nets[i] == b->nets[0] || a->nets[i] == b->nets[1])) {
            return true;
        }
    }
    return false;
}

static void rename_set(CpBankSet *set, size_t from, size_t to) // NOLINT(bugprone-easily-swappable-parameters)
{
    for (size_t i = 0U; i < set->part_count; ++i) {
        if (set->parts[i].set == from) {
            set->parts[i].set = to;
        }
    }
}

/* Join the set of this part with the sets of the parts before it. */
static void join_part(CpBankSet *set, const CpSchematic *d, const bool *rails,
                      size_t index)
{
    for (size_t k = 0U; k < index; ++k) {
        size_t a = set->parts[index].set;
        size_t b = set->parts[k].set;
        if (a != b
            && share_signal(d, rails, &set->parts[index], &set->parts[k])) {
            rename_set(set, a > b ? a : b, a > b ? b : a);
        }
    }
}

void cp_bank_join(CpBankSet *set, const CpSchematic *design, const bool *rails)
{
    for (size_t i = 0U; i < set->part_count; ++i) {
        set->parts[i].set = i;
        set->parts[i].used = false;
        set->entries[i] = CP_SCHEM_NONE;
    }
    for (size_t i = 1U; i < set->part_count; ++i) {
        join_part(set, design, rails, i);
    }
}

/* Columns */

typedef struct {
    const CpSchematic *design;
    const bool *rails;
} Nets;

static bool follows(const CpSchematic *d, const bool *rails,
                    const CpBankPart *above, const CpBankPart *below)
{
    return (bool)(!below->used && above->set == below->set
                  && is_signal(d, rails, above->nets[1])
                  && above->nets[1] == below->nets[0]);
}

/* The first part of this set that no other free part is above, or the first
 * free part of a ring. */
static size_t next_start(const CpBankSet *set, const CpSchematic *d,
                         const bool *rails, size_t owner)
{
    size_t ring = set->part_count;
    for (size_t i = 0U; i < set->part_count; ++i) {
        const CpBankPart *part = &set->parts[i];
        if (part->used || part->set != owner) {
            continue;
        }
        size_t k = 0U;
        while (k < set->part_count
               && (set->parts[k].used
                   || !follows(d, rails, &set->parts[k], part))) {
            k++;
        }
        if (k == set->part_count) {
            return i;
        }
        ring = ring == set->part_count ? i : ring;
    }
    return ring;
}

static void make_column(CpBankSet *set, const CpSchematic *d,
                        const bool *rails, size_t start, size_t *used) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpBankColumn *column = &set->columns[set->column_count];
    const CpBankColumn empty = {*used, 0U, 0, set->parts[start].set, 0, 0};
    *column = empty;
    size_t at = start;
    for (size_t step = 0U; step < set->part_count; ++step) {
        set->parts[at].used = true;
        set->order[*used] = at;
        *used += 1U;
        column->count++;
        size_t next = 0U;
        while (next < set->part_count
               && !follows(d, rails, &set->parts[at], &set->parts[next])) {
            next++;
        }
        if (next == set->part_count) {
            break;
        }
        at = next;
    }
    set->column_count++;
}

static const CpBankPart *part_at(const CpBankSet *set,
                                 const CpBankColumn *column, size_t index)
{
    return &set->parts[set->order[column->first + index]];
}

/* The net of a node of a column. Node 0 is its upper end. */
static int node_net(const CpBankSet *set, const CpBankColumn *column,
                    size_t node)
{
    return node == 0U ? part_at(set, column, 0U)->nets[0]
                      : part_at(set, column, node - 1U)->nets[1];
}

/* The net of the column at a row of the bank, or NONE outside the column. */
static int row_net(const CpBankSet *set, const CpBankColumn *column, int row)
{
    int node = row - column->row;
    return node < 0 || node > (int)column->count
        ? CP_SCHEM_NONE : node_net(set, column, (size_t)node);
}

/* A signal counts more than all supplies. */
static size_t count_links(const CpBankSet *set, const Nets *nets,
                          const CpBankColumn *left, const CpBankColumn *right)
{
    size_t links = 0U;
    for (int i = 0; i <= (int)left->count; ++i) {
        const int net = node_net(set, left, (size_t)i);
        if (net >= 0 && row_net(set, right, left->row + i) == net) {
            links += is_signal(nets->design, nets->rails, net)
                ? (size_t)MAX_ROWS : 1U;
        }
    }
    return links;
}

/* Move the right column to the row with the most equal nets. */
static size_t align(const CpBankSet *set, const Nets *nets,
                    const CpBankColumn *left, CpBankColumn *right)
{
    size_t best = 0U;
    int row = left->row;
    for (int i = -(int)right->count; i <= (int)left->count; ++i) {
        right->row = left->row + i;
        size_t links = count_links(set, nets, left, right);
        if (links > best) {
            best = links;
            row = right->row;
        }
    }
    right->row = row;
    return best;
}

static void move_column(CpBankSet *set, size_t from, size_t to) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpBankColumn moved = set->columns[from];
    for (size_t i = from; i > to; --i) {
        set->columns[i] = set->columns[i - 1U];
    }
    set->columns[to] = moved;
}

/* The first node of the column with this net. An end is better than a node
 * between two parts. The result is CP_SCHEM_NONE without such a node. */
static int find_node(const CpBankSet *set, const CpBankColumn *column, int net)
{
    int found = CP_SCHEM_NONE;
    for (size_t i = 0U; i <= column->count && net >= 0; ++i) {
        const bool end = (bool)(i == 0U || i == column->count);
        if (node_net(set, column, i) == net
            && (found < 0 || (end && found > 0))) {
            found = (int)i;
        }
    }
    return found;
}

/* The set starts with a column that has its entry, if possible at an end. */
static void find_first(CpBankSet *set, size_t first, int entry)
{
    size_t best = first;
    int most = 0;
    for (size_t i = first; i < set->column_count; ++i) {
        const CpBankColumn *column = &set->columns[i];
        const int node = find_node(set, column, entry);
        const bool end = (bool)(node == 0 || node == (int)column->count);
        const int value = node < 0 ? 0 : end ? 2 : 1;
        best = value > most ? i : best;
        most = value > most ? value : most;
    }
    if (best > first) {
        move_column(set, best, first);
    }
}

/* The next column of a set is the one with the most links to the last one. */
static void order_set(CpBankSet *set, const Nets *nets, size_t first)
{
    for (size_t at = first + 1U; at < set->column_count; ++at) {
        size_t best = at;
        size_t most = 0U;
        for (size_t i = at; i < set->column_count; ++i) {
            CpBankColumn trial = set->columns[i];
            size_t links = align(set, nets, &set->columns[at - 1U],
                                 &trial);
            best = links > most ? i : best;
            most = links > most ? links : most;
        }
        move_column(set, best, at);
        (void)align(set, nets, &set->columns[at - 1U], &set->columns[at]);
    }
}

static void make_columns(CpBankSet *set, const CpSchematic *d,
                         const bool *rails, size_t owner, size_t *used)
{
    const Nets nets = {d, rails};
    const size_t first = set->column_count;
    for (size_t step = 0U; step < set->part_count; ++step) {
        size_t start = next_start(set, d, rails, owner);
        if (start == set->part_count) {
            break;
        }
        make_column(set, d, rails, start, used);
    }
    if (first < set->column_count) {
        find_first(set, first, set->entries[owner]);
    }
    order_set(set, &nets, first);
}

void cp_bank_columns(CpBankSet *set, const CpSchematic *design,
                     const bool *rails)
{
    size_t used = 0U;
    set->column_count = 0U;
    for (size_t owner = 0U; owner < set->part_count; ++owner) {
        make_columns(set, design, rails, owner, &used);
    }
}

/* Banks */

/* What two channels have in common: the parts, and the supply nets at each
 * node. A signal is different in each channel. */
static uint64_t shape_of(const CpBankSet *set, const CpBankColumn *column,
                         const CpSchematic *d, const bool *rails, bool names)
{
    uint64_t hash = 1469598103934665603ULL;
    for (size_t i = 0U; i <= column->count; ++i) {
        int net = node_net(set, column, i);
        const uint64_t kind = net < 0 ? 1U : is_signal(d, rails, net) ? 2U : 3U;
        const uint64_t name = names && kind == 3U ? (uint64_t)net + 1U : 0U;
        const uint64_t part = i == column->count ? 0U
            : (uint64_t)d->components[part_at(set, column, i)->component].part
                + 1U;
        const uint64_t values[] = {kind, name, part,
                                   (uint64_t)(column->row + 1024)};
        cp_hash_fnv1a_update(&hash, (const unsigned char *)values,
                             sizeof values);
    }
    return hash;
}

static size_t set_end(const CpBankSet *set, size_t column)
{
    size_t end = column + 1U;
    while (end < set->column_count
           && set->columns[end].set == set->columns[column].set) {
        end++;
    }
    return end;
}

/* True when this column is all of its set. */
static bool alone(const CpBankSet *set, size_t column)
{
    return (bool)(set_end(set, column) == column + 1U
                  && (column == 0U || set->columns[column - 1U].set
                                          != set->columns[column].set));
}

static bool shares_supply(const CpBankSet *set, const CpBankColumn *column,
                          const CpSchematic *d, const bool *rails)
{
    for (size_t i = 0U; i <= column->count; ++i) {
        int net = node_net(set, column, i);
        if (net >= 0 && !is_signal(d, rails, net)) {
            return true;
        }
    }
    return false;
}

/* The signature of a bank is that of all its columns. */
static void sign(const CpBankSet *set, const CpSchematic *d, const bool *rails,
                 CpBankRange *range)
{
    range->shape = shape_of(set, &set->columns[range->first], d, rails, false);
    range->signature = 0U;
    for (size_t i = 0U; i < range->count; ++i) {
        range->signature = range->signature * 1099511628211ULL
            + shape_of(set, &set->columns[range->first + i], d, rails, false);
    }
}

size_t cp_bank_set_size(const CpBankSet *set, size_t column)
{
    return set_end(set, column) - column;
}

CpBankRange cp_bank_whole(const CpBankSet *set, const CpSchematic *design,
                          const bool *rails, size_t column)
{
    CpBankRange range = {column, cp_bank_set_size(set, column), 0U, 0U, false,
                         set->entries[set->columns[column].set], false};
    if (range.count > (size_t)MAX_BANK_COLUMNS) {
        range.count = 0U;
    }
    sign(set, design, rails, &range);
    return range;
}

static bool column_has(const CpBankSet *set, const CpBankColumn *column,
                       int net)
{
    size_t i = 0U;
    while (i <= column->count && node_net(set, column, i) != net) {
        i++;
    }
    return (bool)(i <= column->count);
}

bool cp_bank_has(const CpBankSet *set, const CpBankRange *range, int net)
{
    size_t c = 0U;
    while (c < range->count
           && !column_has(set, &set->columns[range->first + c], net)) {
        c++;
    }
    return (bool)(net >= 0 && c < range->count);
}

bool cp_bank_starts(const CpBankSet *set, const CpBankRange *range, int net)
{
    return (bool)(range->count > 0U && net >= 0
                  && column_has(set, &set->columns[range->first], net));
}

CpBankRange cp_bank_next(const CpBankSet *set, const CpSchematic *design,
                         const bool *rails, size_t column)
{
    CpBankRange range = {column, cp_bank_set_size(set, column), 0U, 0U, false,
                         CP_SCHEM_NONE, false};
    const CpBankColumn *first = &set->columns[column];
    if (alone(set, column) && shares_supply(set, first, design, rails)) {
        const uint64_t shape = shape_of(set, first, design, rails, true);
        size_t next = column + 1U;
        while (next < set->column_count
               && next - column < (size_t)MAX_BANK_COLUMNS
               && alone(set, next)
               && shape_of(set, &set->columns[next], design, rails, true)
                   == shape) {
            next++;
        }
        range.count = next - column;
        range.equal = true;
    }
    range.count = range.count > (size_t)MAX_BANK_COLUMNS
        ? (size_t)MAX_BANK_COLUMNS : range.count;
    sign(set, design, rails, &range);
    return range;
}

/* Drawing */

static int64_t larger(int64_t a, int64_t b)
{
    return a > b ? a : b;
}

static int64_t up(int64_t value)
{
    int64_t steps = value / CP_LAYOUT_PITCH;
    return (steps * CP_LAYOUT_PITCH < value ? steps + 1 : steps)
        * CP_LAYOUT_PITCH;
}

static void cover(Bank *b, const CpSchemBox *box)
{
    b->area.left = box->left < b->area.left ? box->left : b->area.left;
    b->area.top = box->top < b->area.top ? box->top : b->area.top;
    b->area.right = larger(b->area.right, box->right);
    b->area.bottom = larger(b->area.bottom, box->bottom);
}

static size_t row_of(const Bank *b, const CpBankColumn *column, size_t node)
{
    return (size_t)(column->row - b->lowest) + node;
}

static int64_t span_of(const Bank *b, const CpBankPart *part)
{
    return pin_of(b->design, part, 0U)->y - pin_of(b->design, part, 1U)->y;
}

/* The height of a row is that of its longest part. */
static void set_rows(Bank *b)
{
    b->lowest = b->columns[0].row;
    b->rows = 0U;
    for (size_t c = 0U; c < b->count; ++c) {
        b->lowest = b->columns[c].row < b->lowest ? b->columns[c].row
                                                  : b->lowest;
    }
    for (size_t c = 0U; c < b->count; ++c) {
        size_t end = row_of(b, &b->columns[c], b->columns[c].count) + 1U;
        b->rows = end > b->rows ? end : b->rows;
    }
    for (size_t r = 0U; r < b->rows; ++r) {
        b->top[r] = 0;
    }
    for (size_t c = 0U; c < b->count; ++c) {
        for (size_t i = 0U; i < b->columns[c].count; ++i) {
            size_t r = row_of(b, &b->columns[c], i) + 1U;
            b->top[r] = larger(b->top[r],
                               span_of(b, part_at(b->set, &b->columns[c], i)));
        }
    }
    for (size_t r = 1U; r < b->rows; ++r) {
        b->top[r] = b->top[r - 1U] + LINE_STEP + 2 * (int64_t)PIN_SPACE
            + up(b->top[r]);
    }
}

static bool linked(const Bank *b, size_t column, size_t node) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpBankColumn *left = &b->columns[column];
    int net = node_net(b->set, left, node);
    return (bool)(net >= 0 && column + 1U < b->count
                  && row_net(b->set, &b->columns[column + 1U],
                             left->row + (int)node) == net);
}

static bool linked_left(const Bank *b, size_t column, size_t node) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpBankColumn *own = &b->columns[column];
    int net = node_net(b->set, own, node);
    return (bool)(net >= 0 && column > 0U
                  && row_net(b->set, &b->columns[column - 1U],
                             own->row + (int)node) == net);
}

/* The label of this node is at the left side. */
static bool at_left(const Bank *b, size_t column, size_t node) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(column == 0U && (int)node == b->entry);
}

/* The wires from column to column join this node to the label at the left. */
static bool on_entry(const Bank *b, size_t column, size_t node) // NOLINT(bugprone-easily-swappable-parameters)
{
    const int row = b->columns[column].row + (int)node;
    bool joined = (bool)(b->entry >= 0
                         && row == b->columns[0].row + b->entry);
    for (size_t c = 0U; c < column && joined; ++c) {
        joined = linked(b, c, (size_t)(row - b->columns[c].row));
    }
    return joined;
}

/* The label of this node is at the right side. A net with a label at the left
 * does not need another one, but a net that goes through the bank does. */
static bool at_right(const Bank *b, size_t column, size_t node) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(!linked(b, column, node)
                  && (b->through || !on_entry(b, column, node)));
}

/* The width to the right of the axis of a column. */
static int64_t right_side(const Bank *b, size_t column) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpBankColumn *own = &b->columns[column];
    const CpSchematic *d = b->design;
    int64_t width = 0;
    for (size_t i = 0U; i < own->count; ++i) {
        const CpBankPart *part = part_at(b->set, own, i);
        const CpSchemBox *body = &part_of(d, part->component)->box;
        int64_t axis = pin_of(d, part, 0U)->x;
        int64_t text = cp_layout_field_width(d, b->set->sheet, part->component);
        width = larger(width, body->right - axis + FIELD_SPACE + text);
    }
    for (size_t i = 0U; i <= own->count; ++i) {
        int net = node_net(b->set, own, i);
        if (net >= 0 && at_right(b, column, i)) {
            width = larger(width, LINE_STEP
                + cp_layout_text_width(d->nets[net].name));
        }
    }
    return width;
}

static int64_t left_side(const Bank *b, size_t column)
{
    const CpBankColumn *own = &b->columns[column];
    int64_t width = 0;
    for (size_t i = 0U; i < own->count; ++i) {
        const CpBankPart *part = part_at(b->set, own, i);
        width = larger(width, pin_of(b->design, part, 0U)->x
            - part_of(b->design, part->component)->box.left);
    }
    return width;
}

static void set_columns(Bank *b)
{
    b->x[0] = 0;
    for (size_t c = 1U; c < b->count; ++c) {
        b->x[c] = b->x[c - 1U] + up(b->columns[c - 1U].right
                                    + b->columns[c].left + CP_LAYOUT_GRID);
    }
}

static void start_bank(Bank *b, const CpBankSet *set, const CpBankRange *range,
                       const CpSchematic *design)
{
    cp_zero_bytes(b, sizeof *b);
    b->set = set;
    b->columns = &set->columns[range->first];
    b->count = range->count;
    b->entry = range->count == 0U ? CP_SCHEM_NONE
        : find_node(set, &set->columns[range->first], range->entry);
    b->through = range->through;
    b->design = design;
}

/* Give both columns the space of the wider one. */
static void match_columns(CpBankColumn *a, CpBankColumn *b)
{
    a->left = larger(a->left, b->left);
    a->right = larger(a->right, b->right);
    b->left = a->left;
    b->right = a->right;
}

/* The columns of two equal banks correspond, and in a row of single columns
 * each one corresponds to the first one. */
static void match_ranges(CpBankSet *set, const CpBankRange *a,
                         const CpBankRange *b)
{
    bool equal = (bool)(a->equal && b->equal && a->shape == b->shape);
    if (!equal && (a->signature != b->signature || a->count != b->count)) {
        return;
    }
    size_t count = equal ? a->count + b->count : a->count;
    for (size_t i = 0U; i < count; ++i) {
        size_t own = !equal ? a->first + i : a->first;
        size_t other = !equal || i < b->count ? b->first + i
                                              : a->first + i - b->count;
        match_columns(&set->columns[own], &set->columns[other]);
    }
}

void cp_bank_measure(CpBankSet *set, const CpBankRange *ranges, size_t count,
                     const CpSchematic *design)
{
    if (set == NULL || ranges == NULL || design == NULL) {
        return;
    }
    Bank *b = &bank_state;
    for (size_t r = 0U; r < count; ++r) {
        start_bank(b, set, &ranges[r], design);
        for (size_t c = 0U; c < ranges[r].count; ++c) {
            CpBankColumn *column = &set->columns[ranges[r].first + c];
            column->left = left_side(b, c);
            column->right = right_side(b, c);
        }
    }
    /* The first pass takes the largest space to the first range, and the
     * second pass gives it to all ranges. */
    for (size_t pass = 0U; pass < 2U; ++pass) {
        for (size_t r = 0U; r < count * count; ++r) {
            match_ranges(set, &ranges[r / count], &ranges[r % count]);
        }
    }
}

static bool put_part(Bank *b, size_t column, size_t index) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpBankColumn *own = &b->columns[column];
    const CpBankPart *part = part_at(b->set, own, index);
    const CpSchemSymbolPin *pin = pin_of(b->design, part, 0U);
    CpLayoutItem item;
    size_t at = 0U;
    cp_zero_bytes(&item, sizeof item);
    item.kind = CP_ITEM_UNIT;
    item.index = part->component;
    item.unit = 1U;
    item.x = b->x[column] - pin->x;
    item.y = b->top[row_of(b, own, index)] + LINE_STEP + PIN_SPACE + pin->y;
    const CpSchemBox body = cp_layout_body_box(b->design, &item);
    const CpSchemBox full = cp_layout_item_box(b->design, &item);
    const bool drawn = (bool)(body.left <= body.right);
    item.text_x = (drawn ? body.right : b->x[column]) + FIELD_SPACE;
    item.text_y = (full.top + full.bottom) / 2 - FIELD_HALF;
    cover(b, &full);
    const CpSchemBox fields = {item.text_x, item.text_y - FIELD_HALF,
        item.text_x + cp_layout_field_width(b->design, b->set->sheet,
                                            part->component),
        item.text_y + FIELD_STEP + FIELD_HALF};
    cover(b, &fields);
    return cp_layout_add_item(b->layout, &item, &at);
}

/* One node: the wires from the part above, to the part below and to both
 * sides. ends has the places on the axis from the top to the bottom. */
typedef struct {
    CpLayoutOwner owner;
    int64_t x;
    int64_t ends[4];
    size_t count;
    bool above;
    bool below;
    /* Wires to both sides start at the end of the column. */
    bool dot;
} Node;

static bool put_line(Bank *b, const Node *n, unsigned part,
                     const CpSchemBox *line)
{
    CpLayoutWire wire = {n->owner, line->left, line->top, line->right,
                         line->bottom};
    wire.owner.part = (unsigned)FIRST_PART + part;
    cover(b, line);
    return cp_layout_add_wire(b->layout, &wire);
}

/* The wires on the axis, with a junction where three wires meet. */
static bool put_axis(Bank *b, const Node *n)
{
    for (size_t i = 0U; i + 1U < n->count; ++i) {
        const CpSchemBox line = {n->x, n->ends[i], n->x, n->ends[i + 1U]};
        if (!put_line(b, n, (unsigned)i, &line)) {
            return false;
        }
    }
    const size_t first = n->dot && !n->above ? 0U : 1U;
    const size_t last = n->dot && !n->below ? n->count : n->count - 1U;
    for (size_t i = first; i < last; ++i) {
        CpLayoutPoint dot = {n->owner, n->x, n->ends[i]};
        dot.owner.part = (unsigned)i;
        if (!cp_layout_add_junction(b->layout, &dot)) {
            return false;
        }
    }
    return true;
}

/* The place of the pin on its column: end 0 is the upper pin. */
static int64_t pin_place(const Bank *b, const CpBankColumn *column, // NOLINT(bugprone-easily-swappable-parameters)
                         size_t index, size_t end)
{
    int64_t top = b->top[row_of(b, column, index)] + LINE_STEP + PIN_SPACE;
    return end == 0U ? top : top + span_of(b, part_at(b->set, column, index));
}

/* The height of the wire between a column and the next one. Its line changes
 * from column to column, so a node has at most three wires at one point. */
static int64_t side_line(const Bank *b, size_t row, size_t column) // NOLINT(bugprone-easily-swappable-parameters)
{
    return b->top[row] + (column % 2U == 0U ? 0 : (int64_t)LINE_STEP);
}

static void start_node(const Bank *b, size_t column, size_t node, Node *n) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpBankColumn *own = &b->columns[column];
    cp_zero_bytes(n, sizeof *n);
    n->x = b->x[column];
    n->above = (bool)(node > 0U);
    n->below = (bool)(node < own->count);
    size_t index = n->below ? node : node - 1U;
    size_t end = n->below ? 0U : 1U;
    size_t before = 0U;
    for (size_t c = 0U; c < column; ++c) {
        before += b->columns[c].count;
    }
    n->owner.item = b->first_item + before + index;
    n->owner.pin = part_at(b->set, own, index)->pins[end];
}

/* A short wire to one side with the label of the node. */
static bool put_end(Bank *b, const Node *n, int net, int64_t y, unsigned part) // NOLINT(bugprone-easily-swappable-parameters)
{
    const bool left = (bool)(part == (unsigned)CP_BANK_LABEL_LEFT);
    const int64_t end = n->x + (left ? -(int64_t)LINE_STEP : (int64_t)LINE_STEP);
    const CpSchemBox line = {n->x, y, end, y};
    CpLayoutLabel label = {n->owner, (size_t)net, end, y, left ? 180U : 0U,
                           false};
    label.owner.part = part;
    const CpSchemBox box = cp_layout_label_box(b->design, &label);
    cover(b, &box);
    return (bool)(put_line(b, n, left ? 4U : 3U, &line)
                  && cp_layout_add_label(b->layout, &label));
}

/* The label at the left of a node between two parts is one line lower, so that no
 * four wires meet. */
static bool put_sides(Bank *b, const Node *n, size_t column, size_t node) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpBankColumn *own = &b->columns[column];
    const size_t row = row_of(b, own, node);
    const int net = node_net(b->set, own, node);
    const int64_t y = side_line(b, row, column);
    if (at_left(b, column, node)
        && !put_end(b, n, net, n->above && n->below
                        ? side_line(b, row, column + 1U) : y,
                    (unsigned)CP_BANK_LABEL_LEFT)) {
        return false;
    }
    if (linked(b, column, node)) {
        const CpSchemBox line = {n->x, y, b->x[column + 1U], y};
        return put_line(b, n, 3U, &line);
    }
    return at_right(b, column, node)
        ? put_end(b, n, net, y, on_entry(b, column, node)
                      ? (unsigned)CP_BANK_LABEL_THROUGH : 0U)
        : true;
}

static bool put_open(const Bank *b, const Node *n, size_t column, size_t node) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpBankColumn *own = &b->columns[column];
    size_t end = node == 0U ? 0U : 1U;
    size_t index = node == 0U ? 0U : node - 1U;
    const CpLayoutPoint mark = {n->owner, n->x,
                                pin_place(b, own, index, end)};
    return part_at(b->set, own, index)->marked[end]
        ? cp_layout_add_no_connect(b->layout, &mark) : true;
}

static bool put_node(Bank *b, size_t column, size_t node) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpBankColumn *own = &b->columns[column];
    Node n;
    start_node(b, column, node, &n);
    if (node_net(b->set, own, node) < 0) {
        return put_open(b, &n, column, node);
    }
    const int64_t right = side_line(b, row_of(b, own, node), column);
    const int64_t left = side_line(b, row_of(b, own, node), column + 1U);
    const bool enters = at_left(b, column, node);
    const bool leaves = (bool)(linked(b, column, node)
                               || at_right(b, column, node));
    const bool between = (bool)(n.above && n.below);
    const bool comes = (bool)(linked_left(b, column, node)
                              || (enters && between));
    const bool goes = (bool)(leaves || (enters && !between));
    if (n.above) {
        n.ends[n.count++] = pin_place(b, own, node - 1U, 1U);
    }
    if (comes) {
        n.ends[n.count++] = goes && right < left ? right : left;
    }
    if (goes) {
        n.ends[n.count++] = comes && right < left ? left : right;
    }
    n.dot = (bool)(enters && leaves && !between);
    if (n.below) {
        n.ends[n.count++] = pin_place(b, own, node, 0U);
    }
    return (bool)(put_axis(b, &n) && put_sides(b, &n, column, node));
}

static bool put_column(Bank *b, size_t column)
{
    const size_t count = b->columns[column].count;
    bool good = true;
    for (size_t i = 0U; i <= count && good; ++i) {
        good = put_node(b, column, i);
    }
    return good;
}

/* The wires refer to the items, so all parts of the bank come first. */
static bool put_parts(Bank *b, size_t column)
{
    bool good = true;
    for (size_t i = 0U; i < b->columns[column].count && good; ++i) {
        good = put_part(b, column, i);
    }
    return good;
}

bool cp_bank_draw(const CpBankSet *set, const CpBankRange *range,
                  const CpSchematic *design, CpLayout *layout,
                  CpSchemBox *area)
{
    Bank *b = &bank_state;
    if (set == NULL || range == NULL || design == NULL || layout == NULL
        || area == NULL || range->count == 0U
        || range->count > sizeof b->x / sizeof b->x[0]) {
        return false;
    }
    start_bank(b, set, range, design);
    b->layout = layout;
    b->first_item = layout->item_count;
    set_rows(b);
    set_columns(b);
    bool good = true;
    for (size_t c = 0U; c < b->count && good; ++c) {
        good = put_parts(b, c);
    }
    for (size_t c = 0U; c < b->count && good; ++c) {
        good = put_column(b, c);
    }
    *area = b->area;
    return good;
}
