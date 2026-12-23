#include "schem_overview_draw.h"
#include "text.h"

/* The drawing of one overview sheet. The blocks are in a row from left to
 * right. A signal to the next block is one straight wire. Each other signal
 * goes through a lane: supplies above the blocks, and the paths that pass a
 * block or go back below them. Each lane has its own height and each vertical
 * wire has its own place, so two nets can cross but never touch. A net that
 * cannot have a lane gets a label with the names of its other ends. */

#define PITCH ((int64_t)CP_LAYOUT_PITCH)

const char cp_draw_more[] = "more ends, see Paths";

enum {
    BLOCKS = CP_OVERVIEW_MAX_BLOCKS,
    MIN_COLUMNS = 14,
    ROLE_CAP = CP_LAYOUT_TEXT_CAP,
    LANE_KINDS = 3,
    NAME_HEIGHT = 2857500, /* The name above a block and the file below it. */
    TITLE_ROWS = 4,
    MAX_LENGTH = 1000000000
};

typedef enum {
    LANE_POWER = 0,
    LANE_FORWARD = 1,
    LANE_FEEDBACK = 2
} LaneKind;

/* One row of blocks. The index of a gutter is that of the block at its right,
 * and the last gutter is at the right of the last block. */
typedef struct {
    size_t number;
    size_t first;
    size_t count;
    size_t up_left[BLOCKS];
    size_t up_right[BLOCKS];
    size_t low_left[BLOCKS];
    size_t low_right[BLOCKS];
    size_t up[BLOCKS + 1];
    size_t middle[BLOCKS + 1];
    int64_t gutter[BLOCKS + 1];
    size_t lanes[LANE_KINDS][CP_DRAW_MAX_LANES];
    size_t lane_count[LANE_KINDS];
    int64_t lane_y[LANE_KINDS];
    int64_t block_y;
    int64_t block_height;
    int64_t role_height;
} Row;

/* The pins of one net in the row. */
typedef struct {
    size_t count;
    int first;
    int left;
    int right;
} Span;

typedef struct {
    CpDrawing drawing;
    Row row;
    CpOverviewRoute routes[CP_SCHEM_MAX_LOCAL_NETS];
    bool order_complete[CP_SCHEM_MAX_SHEETS];
} State;

/* Too large for the stack. One process runs one command. */
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static State state;

static bool full(const CpDrawing *g)
{
    return cp_schem_limit(g->error, g->sheet->file);
}

static size_t larger(size_t a, size_t b)
{
    return a > b ? a : b;
}

static int64_t wider(int64_t a, int64_t b)
{
    return a > b ? a : b;
}

static size_t column_of(const CpDrawing *g, int pin)
{
    return g->model.blocks[g->model.pins[pin].block].column;
}

static bool in_row(const CpDrawing *g, const Row *row, int pin)
{
    size_t column = column_of(g, pin);
    return (bool)(column >= row->first && column < row->first + row->count);
}

/* The gutter of a pin, counted in the row. */
static size_t gutter_of(const CpDrawing *g, const Row *row, int pin)
{
    return column_of(g, pin) - row->first + (g->pins[pin].right ? 1U : 0U);
}

/* The next pin of the net in the row after this one, or the first pin of the
 * net for start. NONE at the end. */
static int next_in_row(const CpDrawing *g, const Row *row, int pin)
{
    int at = pin;
    for (size_t i = 0U; i < (size_t)CP_OVERVIEW_MAX_PINS && at >= 0; ++i) {
        if (in_row(g, row, at)) {
            return at;
        }
        at = g->model.pins[at].next;
    }
    return CP_SCHEM_NONE;
}

static int first_in_row(const CpDrawing *g, const Row *row, size_t net)
{
    return next_in_row(g, row, g->model.nets[net].first);
}

static int after(const CpDrawing *g, const Row *row, int pin)
{
    return next_in_row(g, row, g->model.pins[pin].next);
}

static Span span_of(const CpDrawing *g, const Row *row, size_t net)
{
    Span s = {0U, CP_SCHEM_NONE, CP_SCHEM_NONE, CP_SCHEM_NONE};
    s.first = first_in_row(g, row, net);
    for (int at = s.first; at >= 0; at = after(g, row, at)) {
        size_t column = column_of(g, at);
        s.count++;
        s.left = s.left < 0 || column < column_of(g, s.left) ? at : s.left;
        s.right = s.right < 0 || column > column_of(g, s.right) ? at : s.right;
    }
    return s;
}

/* Routes */

static void set_route(CpDrawing *g, size_t net, CpOverviewRoute route)
{
    g->routes[net] = route > g->routes[net] ? route : g->routes[net];
}

/* The side of a pin with a lane or a label: a source is at the right. */
static bool right_side(const CpDrawing *g, int pin, int leftmost) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpOverviewPin *p = &g->model.pins[pin];
    CpOverviewBlockKind kind = g->model.blocks[p->block].kind;
    if (kind != CP_BLOCK_SHEET) {
        return (bool)(kind == CP_BLOCK_PORTS_IN);
    }
    const CpOverviewNet *net = &g->model.nets[p->net - g->sheet->net_start];
    return (bool)(p->source || (!net->known && net->part_pins == 0U
                                && pin == leftmost));
}

/* A pin with a label gets its own height in the gutter. */
static void put_stubs(CpDrawing *g, const Row *row, const Span *span)
{
    for (int at = span->first; at >= 0; at = after(g, row, at)) {
        CpDrawPin *pin = &g->pins[at];
        pin->place = CP_PLACE_MIDDLE;
        pin->right = right_side(g, at, span->count > 1U ? span->left
                                                        : CP_SCHEM_NONE);
        pin->stub = true;
    }
}

/* A net with more ends goes to a lane or a label, which has space for a note
 * about them. */
static bool is_straight(const CpDrawing *g, const CpOverviewNet *net,
                        const Span *span)
{
    return (bool)(span->count == 2U && !net->power && net->part_pins == 0U
        && net->pin_count == 2U
        && column_of(g, span->right) == column_of(g, span->left) + 1U
        && !(net->known && g->model.pins[span->right].source));
}

/* True if a destination is not after each source. The blocks of all rows count,
 * so that a path has one kind in each row. */
static bool goes_back(const CpDrawing *g, const CpOverviewNet *net)
{
    size_t first_end = g->model.block_count;
    size_t last_source = 0U;
    bool found = false;
    int at = net->first;
    for (size_t i = 0U; i < net->pin_count; ++i) {
        size_t column = column_of(g, at);
        if (g->model.pins[at].source) {
            last_source = larger(last_source, column);
            found = true;
        } else {
            first_end = column < first_end ? column : first_end;
        }
        at = g->model.pins[at].next;
    }
    return (bool)(net->known && found && first_end <= last_source);
}

static LaneKind lane_kind(const CpDrawing *g, const CpOverviewNet *net)
{
    if (net->power) {
        return LANE_POWER;
    }
    return goes_back(g, net) ? LANE_FEEDBACK : LANE_FORWARD;
}

static void put_lane(CpDrawing *g, Row *row, size_t net, const Span *span)
{
    static const CpOverviewRoute routes[] = {CP_ROUTE_POWER,
        CP_ROUTE_FORWARD, CP_ROUTE_FEEDBACK};
    LaneKind kind = lane_kind(g, &g->model.nets[net]);
    if (g->labels_only
        || row->lane_count[kind] >= (size_t)CP_DRAW_MAX_LANES) {
        set_route(g, net, g->labels_only ? CP_ROUTE_PAPER : CP_ROUTE_LANES);
        put_stubs(g, row, span);
        return;
    }
    set_route(g, net, routes[kind]);
    row->lanes[kind][row->lane_count[kind]] = net;
    row->lane_count[kind]++;
    for (int at = span->first; at >= 0; at = after(g, row, at)) {
        g->pins[at].place = kind == LANE_POWER ? CP_PLACE_UP : CP_PLACE_LOW;
        g->pins[at].right = right_side(g, at, span->left);
    }
}

static void route_net(CpDrawing *g, Row *row, size_t net)
{
    const CpOverviewNet *item = &g->model.nets[net];
    const Span span = span_of(g, row, net);
    if (item->part_pins > 0U && item->pin_count + item->part_pins > 1U) {
        set_route(g, net, CP_ROUTE_PART);
    }
    if (span.count == 0U) {
        return;
    }
    if (item->pin_count > span.count) {
        set_route(g, net, CP_ROUTE_ROWS);
    }
    if (span.count == 1U) {
        put_stubs(g, row, &span);
    } else if (is_straight(g, item, &span)) {
        set_route(g, net, CP_ROUTE_STRAIGHT);
        g->pins[span.left].place = CP_PLACE_MIDDLE;
        g->pins[span.left].right = true;
        g->pins[span.right].place = CP_PLACE_MIDDLE;
    } else {
        put_lane(g, row, net, &span);
    }
}

/* The number of gutters that the net passes. */
static size_t reach_of(const CpDrawing *g, const Row *row, size_t net)
{
    const Span span = span_of(g, row, net);
    return column_of(g, span.right) - column_of(g, span.left);
}

/* The shortest lane is next to the blocks. */
static void sort_lanes(const CpDrawing *g, Row *row, LaneKind kind)
{
    size_t *lanes = row->lanes[kind];
    for (size_t i = 1U; i < row->lane_count[kind]; ++i) {
        size_t net = lanes[i];
        size_t reach = reach_of(g, row, net);
        size_t at = i;
        while (at > 0U && reach_of(g, row, lanes[at - 1U]) > reach) {
            lanes[at] = lanes[at - 1U];
            at--;
        }
        lanes[at] = net;
    }
}

/* Slots */

static void slot_middle(CpDrawing *g, Row *row, size_t net, bool stubs) // NOLINT(bugprone-easily-swappable-parameters)
{
    int first = first_in_row(g, row, net);
    size_t shared = 0U;
    for (int at = first; at >= 0; at = after(g, row, at)) {
        CpDrawPin *pin = &g->pins[at];
        if (pin->place != CP_PLACE_MIDDLE || pin->stub != stubs) {
            continue;
        }
        size_t *used = &row->middle[gutter_of(g, row, at)];
        pin->slot = stubs || at == first ? *used : shared;
        if (stubs || at == first) {
            shared = *used;
            *used += 1U;
        }
    }
}

static void slot_lane(CpDrawing *g, Row *row, LaneKind kind, size_t lane) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t net = row->lanes[kind][lane];
    for (int at = first_in_row(g, row, net); at >= 0; at = after(g, row, at)) {
        CpDrawPin *pin = &g->pins[at];
        size_t block = g->model.pins[at].block;
        size_t *used = kind == LANE_POWER
            ? (pin->right ? &row->up_right[block] : &row->up_left[block])
            : (pin->right ? &row->low_right[block] : &row->low_left[block]);
        pin->slot = *used;
        *used += 1U;
    }
}

/* The deepest lane below gets the highest pin and the vertical wire that is
 * far from the block. Then the wires of one side do not cross. */
static void set_slots(CpDrawing *g, Row *row)
{
    for (size_t i = 0U; i < g->net_count; ++i) {
        slot_middle(g, row, g->by_name[i], false);
    }
    for (size_t i = 0U; i < g->net_count; ++i) {
        slot_middle(g, row, g->by_name[i], true);
    }
    for (size_t i = 0U; i < row->lane_count[LANE_POWER]; ++i) {
        slot_lane(g, row, LANE_POWER, i);
    }
    for (size_t i = row->lane_count[LANE_FEEDBACK]; i > 0U; --i) {
        slot_lane(g, row, LANE_FEEDBACK, i - 1U);
    }
    for (size_t i = row->lane_count[LANE_FORWARD]; i > 0U; --i) {
        slot_lane(g, row, LANE_FORWARD, i - 1U);
    }
}

/* The block at the left or the right of a gutter, or the count without one. */
static size_t block_at(const CpDrawing *g, const Row *row, size_t gutter, // NOLINT(bugprone-easily-swappable-parameters)
                       bool right)
{
    if (right ? gutter >= row->count : gutter == 0U) {
        return g->model.block_count;
    }
    return g->model.order[row->first + gutter - (right ? 0U : 1U)];
}

static size_t count_at(const CpDrawing *g, const size_t *counts, size_t block) // NOLINT(bugprone-easily-swappable-parameters)
{
    return block < g->model.block_count ? counts[block] : 0U;
}

/* Sizes */

static const char *name_of(const CpDrawing *g, int pin)
{
    return g->design->nets[g->model.pins[pin].name].name;
}

static const char *net_name(const CpDrawing *g, size_t net)
{
    return g->design->nets[g->sheet->net_start + net].name;
}

/* The text at a label. */
static bool stub_note(const CpDrawing *g, int pin, char out[CP_DRAW_NOTE_CAP])
{
    size_t net = g->model.pins[pin].net - g->sheet->net_start;
    char ends[CP_DRAW_NOTE_CAP];
    CpText text;
    cp_text_init(&text, out, CP_DRAW_NOTE_CAP);
    cp_draw_other_ends(g, net, pin, NULL, ends);
    if (ends[0] == '\0') {
        return true;
    }
    cp_text_add(&text, "to ");
    cp_text_add(&text, ends);
    return (bool)(!text.failed || full(g));
}

static bool stub_width(const CpDrawing *g, int pin, int64_t *width)
{
    char note[CP_DRAW_NOTE_CAP];
    if (!stub_note(g, pin, note)) {
        return false;
    }
    size_t net = g->model.pins[pin].net - g->sheet->net_start;
    *width = wider(*width, cp_draw_text_width(net_name(g, net))
        + cp_draw_text_width(note) + 4 * PITCH);
    return true;
}

static bool gutter_width(const CpDrawing *g, Row *row, size_t gutter)
{
    size_t left = block_at(g, row, gutter, false);
    size_t right = block_at(g, row, gutter, true);
    row->up[gutter] = larger(count_at(g, row->up_right, left),
                             count_at(g, row->up_left, right));
    size_t bends = larger(count_at(g, row->up_right, left),
                          count_at(g, row->low_right, left))
        + larger(count_at(g, row->up_left, right),
                 count_at(g, row->low_left, right));
    int64_t width = ((int64_t)bends + 1) * PITCH;
    if (left < g->model.block_count && right < g->model.block_count) {
        width = wider(width, 6 * PITCH);
    }
    for (size_t i = 0U; i < g->model.pin_count; ++i) {
        const CpDrawPin *pin = &g->pins[i];
        if (!in_row(g, row, (int)i) || pin->place != CP_PLACE_MIDDLE
            || gutter_of(g, row, (int)i) != gutter) {
            continue;
        }
        if (pin->stub && !stub_width(g, (int)i, &width)) {
            return false;
        }
        size_t net = g->model.pins[i].net - g->sheet->net_start;
        width = wider(width, cp_draw_text_width(net_name(g, net))
                                 + 2 * PITCH);
    }
    row->gutter[gutter] = cp_draw_on_grid(width);
    return true;
}

/* The block above or below which a lane has its name. There are no vertical
 * wires at a block. */
static size_t name_block(const CpDrawing *g, const Row *row, const Span *span)
{
    size_t column = column_of(g, span->left);
    if (g->pins[span->left].right && column + 1U < row->first + row->count) {
        column++;
    }
    return g->model.order[column];
}

/* The functional title and the page. A sheet that a file uses more than one
 * time has no single page. */
static bool block_title(const CpDrawing *g, size_t block,
                        char out[CP_DRAW_NOTE_CAP])
{
    size_t instance = g->model.blocks[block].instance;
    CpText text;
    cp_text_init(&text, out, CP_DRAW_NOTE_CAP);
    cp_text_add(&text, g->design->sheets[
        g->design->instances[instance].sheet].title);
    if (g->sheet->instance_count == 1U) {
        cp_text_add(&text, ", page ");
        cp_text_uint(&text, (unsigned long long)instance + 1ULL);
    }
    return (bool)(!text.failed || full(g));
}

/* The space between the names of the two sides. */
static int64_t names_width(const CpDrawing *g, size_t block)
{
    const CpOverviewBlock *b = &g->model.blocks[block];
    int64_t left = 0;
    int64_t right = 0;
    for (size_t i = 0U; i < b->pin_count; ++i) {
        size_t at = b->pin_start + i;
        int64_t width = cp_draw_text_width(name_of(g, (int)at));
        left = g->pins[at].right ? left : wider(left, width);
        right = g->pins[at].right ? wider(right, width) : right;
    }
    return left + right + 2 * PITCH;
}

static bool block_width(CpDrawing *g, size_t block)
{
    const CpOverviewBlock *b = &g->model.blocks[block];
    int64_t width = names_width(g, block);
    if (b->kind == CP_BLOCK_SHEET) {
        const CpSchemInstance *child = &g->design->instances[b->instance];
        const CpSchemSheet *sheet = &g->design->sheets[child->sheet];
        char title[CP_DRAW_NOTE_CAP];
        if (!block_title(g, block, title)) {
            return false;
        }
        width = wider(width, (int64_t)MIN_COLUMNS * PITCH);
        width = wider(width, cp_draw_text_width(title) + PITCH);
        width = wider(width, cp_draw_text_width(sheet->file) + 2 * PITCH);
        width = wider(width, cp_draw_text_width(
            cp_schem_instance_name(g->design, child)) + 2 * PITCH);
    }
    g->blocks[block].width = cp_draw_on_grid(wider(g->blocks[block].width,
                                                   width));
    return true;
}

/* True if the net also has ends that no wire of this sheet reaches. */
static bool is_jump(const CpDrawing *g, size_t net)
{
    return (bool)(g->routes[net] >= CP_ROUTE_PART);
}

/* A jump keeps the space for a note at the name of its lane. */
static void lane_names(CpDrawing *g, const Row *row)
{
    for (size_t kind = 0U; kind < (size_t)LANE_KINDS; ++kind) {
        for (size_t i = 0U; i < row->lane_count[kind]; ++i) {
            size_t net = row->lanes[kind][i];
            const Span span = span_of(g, row, net);
            CpDrawBlock *block = &g->blocks[name_block(g, row, &span)];
            int64_t width = cp_draw_text_width(net_name(g, net)) + 2 * PITCH;
            width += is_jump(g, net) ? cp_draw_text_width(cp_draw_more) : 0;
            block->width = wider(block->width, width);
        }
    }
}

/* used counts the columns of the last line, and space is its last space or 0. */
typedef struct {
    CpText text;
    size_t lines;
    size_t used;
    size_t space;
} Wrap;

/* Start a new line at the last space, or here in a word that is longer than one
 * line. */
static void break_line(Wrap *w)
{
    if (w->space > 0U) {
        w->text.data[w->space] = '\n';
        w->used = cp_schem_columns(&w->text.data[w->space + 1U]);
    } else {
        cp_text_char(&w->text, '\n');
        w->used = 0U;
    }
    w->space = 0U;
    w->lines++;
}

/* A space at the end of a full line has no effect. */
static void add_space(Wrap *w, size_t columns)
{
    if (w->used <= columns) {
        w->space = w->text.len;
        cp_text_char(&w->text, ' ');
        w->used++;
    }
}

/* Divide the text into lines of this length. Return the number of lines. */
static size_t wrap(const char *text, size_t columns, char out[ROLE_CAP]) // NOLINT(bugprone-easily-swappable-parameters)
{
    Wrap w = {{0}, 1U, 0U, 0U};
    cp_text_init(&w.text, out, (size_t)ROLE_CAP);
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        bool starts = (bool)(((unsigned char)text[i] & 0xC0U) != 0x80U);
        if (text[i] == ' ') {
            add_space(&w, columns);
            continue;
        }
        if (starts && w.used >= columns) {
            break_line(&w);
        }
        cp_text_char(&w.text, text[i]);
        w.used += starts ? 1U : 0U;
    }
    return w.lines;
}

static size_t role_text(const CpDrawing *g, size_t block, char out[ROLE_CAP])
{
    const char *role =
        g->design->overview.blocks[g->model.blocks[block].instance].role;
    size_t columns = (size_t)((g->blocks[block].width - PITCH)
                              / CP_DRAW_CHARACTER);
    return wrap(role[0] == '\0' ? "Role: not stated in the plan" : role,
                columns, out);
}

static size_t pin_rows(const CpDrawing *g, const Row *row, size_t place)
{
    size_t block = g->model.order[row->first + place];
    return larger(row->up[place] + row->middle[place] + row->low_left[block],
                  row->up[place + 1U] + row->middle[place + 1U]
                      + row->low_right[block]);
}

/* All blocks of a row have one height. */
static void row_height(CpDrawing *g, Row *row)
{
    char role[ROLE_CAP];
    size_t lines = 0U;
    size_t pins = 1U;
    for (size_t i = 0U; i < row->count; ++i) {
        size_t block = g->model.order[row->first + i];
        pins = larger(pins, pin_rows(g, row, i));
        if (g->model.blocks[block].kind == CP_BLOCK_SHEET) {
            lines = larger(lines, role_text(g, block, role));
        }
    }
    row->block_height = ((int64_t)pins + 1) * PITCH;
    row->role_height = cp_draw_on_grid((int64_t)lines * CP_DRAW_LINE
                                       + NAME_HEIGHT);
}

static bool measure(CpDrawing *g, Row *row, int64_t *width)
{
    *width = 0;
    lane_names(g, row);
    for (size_t i = 0U; i < row->count; ++i) {
        if (!block_width(g, g->model.order[row->first + i])) {
            return false;
        }
        *width += g->blocks[g->model.order[row->first + i]].width;
    }
    for (size_t i = 0U; i <= row->count; ++i) {
        if (!gutter_width(g, row, i)) {
            return false;
        }
        *width += row->gutter[i];
    }
    row_height(g, row);
    return true;
}

/* Places */

static int64_t lanes_height(const Row *row, LaneKind kind)
{
    return row->lane_count[kind] == 0U ? 0
        : ((int64_t)row->lane_count[kind] + 2) * PITCH;
}

/* lane_y is the height of the lane next to the blocks. */
static void place_lanes(CpDrawing *g, Row *row)
{
    int64_t y = g->cursor + lanes_height(row, LANE_POWER);
    row->lane_y[LANE_POWER] = y - PITCH;
    row->block_y = y + 2 * PITCH;
    y = row->block_y + row->block_height + row->role_height + PITCH;
    row->lane_y[LANE_FORWARD] = y + 2 * PITCH;
    y += lanes_height(row, LANE_FORWARD);
    row->lane_y[LANE_FEEDBACK] = y + 2 * PITCH;
    y += lanes_height(row, LANE_FEEDBACK);
    g->cursor = y + PITCH;
}

static int64_t lane_height(const Row *row, LaneKind kind, size_t lane) // NOLINT(bugprone-easily-swappable-parameters)
{
    int64_t step = (int64_t)lane * PITCH;
    return row->lane_y[kind] + (kind == LANE_POWER ? -step : step);
}

static void place_pin(CpDrawing *g, const Row *row, int at)
{
    CpDrawPin *pin = &g->pins[at];
    size_t block = g->model.pins[at].block;
    size_t gutter = gutter_of(g, row, at);
    size_t line = pin->slot;
    size_t bend = pin->slot + 1U;
    if (pin->place != CP_PLACE_UP) {
        line += row->up[gutter];
    }
    if (pin->place == CP_PLACE_LOW) {
        line += row->middle[gutter];
        bend = (pin->right ? row->low_right : row->low_left)[block]
            - pin->slot;
    }
    const CpDrawBlock *box = &g->blocks[block];
    pin->x = box->x + (pin->right ? box->width : 0);
    pin->y = box->y + ((int64_t)line + 1) * PITCH;
    pin->bend = pin->x + (pin->right ? 1 : -1) * (int64_t)bend * PITCH;
}

/* Tell each pin the height of its lane. */
static void place_ends(CpDrawing *g, const Row *row, LaneKind kind)
{
    for (size_t i = 0U; i < row->lane_count[kind]; ++i) {
        int64_t y = lane_height(row, kind, i);
        for (int at = first_in_row(g, row, row->lanes[kind][i]); at >= 0;
             at = after(g, row, at)) {
            g->pins[at].end = y;
        }
    }
}

static void place_row(CpDrawing *g, Row *row)
{
    place_lanes(g, row);
    int64_t x = g->left + row->gutter[0];
    for (size_t i = 0U; i < row->count; ++i) {
        CpDrawBlock *box = &g->blocks[g->model.order[row->first + i]];
        box->x = x;
        box->y = row->block_y;
        box->height = row->block_height;
        x += box->width + row->gutter[i + 1U];
    }
    for (size_t i = 0U; i < g->model.pin_count; ++i) {
        if (in_row(g, row, (int)i)) {
            place_pin(g, row, (int)i);
        }
    }
    for (size_t kind = 0U; kind < (size_t)LANE_KINDS; ++kind) {
        place_ends(g, row, (LaneKind)kind);
    }
}

/* Texts */

int64_t cp_draw_text_width(const char *text)
{
    return text[0] == '\0' ? 0 : cp_layout_text_width(text);
}

int64_t cp_draw_on_grid(int64_t length)
{
    int64_t steps = length / PITCH;
    return (steps * PITCH < length ? steps + 1 : steps) * PITCH;
}

const char *cp_draw_block_name(const CpDrawing *g, size_t block)
{
    const CpOverviewBlock *b = &g->model.blocks[block];
    return b->kind == CP_BLOCK_SHEET
        ? cp_schem_instance_name(g->design, &g->design->instances[b->instance])
        : "parent sheet";
}

/* The names with their lengths, so that two lists never have one key. A hash
 * replaces a key that is too long. */
static bool text_key(const CpDrawText *place, char out[CP_NAME_CAP])
{
    CpText key;
    uint64_t hash = UINT64_C(14695981039346656037);
    cp_text_init(&key, out, CP_NAME_CAP);
    for (size_t i = 0U; i < 3U; ++i) {
        cp_text_uint(&key, (unsigned long long)cp_schem_columns(place->names[i]));
        cp_text_char(&key, ' ');
        cp_text_add(&key, place->names[i]);
        cp_hash_fnv1a_text(&hash, place->names[i]);
        cp_hash_fnv1a_text(&hash, "\n");
    }
    return (bool)(!key.failed || cp_hash_format(out, hash));
}

bool cp_draw_text(CpDrawing *g, const CpDrawText *place, const char *text)
{
    CpLayoutText out;
    cp_zero_bytes(&out, sizeof out);
    out.role = place->role;
    out.x = place->x;
    out.y = place->y;
    out.size = place->size;
    out.bold = place->bold;
    if (!text_key(place, out.key) || !cp_copy(out.text, sizeof out.text, text)
        || !cp_layout_add_text(g->out, &out)) {
        return full(g);
    }
    const CpSchemBox box = cp_layout_text_box(&out);
    g->too_wide = (bool)(g->too_wide || box.right > g->right);
    return true;
}

/* Elements. The identity of an element has the block, the pin and the part of
 * the pin, and never a place. */

enum {
    PART_PIN = 0,
    PART_PORT = 1,
    PART_BEND = 1,
    PART_LANE = 2
};

static CpLayoutOwner owner_of(const CpDrawing *g, int pin, unsigned part) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpOverviewPin *p = &g->model.pins[pin];
    const CpOverviewBlock *block = &g->model.blocks[p->block];
    bool sheet = (bool)(block->kind == CP_BLOCK_SHEET);
    const CpLayoutOwner owner = {sheet ? g->blocks[p->block].item
        : g->blocks[p->block].item + ((size_t)pin - block->pin_start),
        p->index, part};
    return owner;
}

static bool add_wire(const CpDrawing *g, const CpLayoutOwner *owner,
                     const CpSchemBox *line)
{
    if (line->left == line->right && line->top == line->bottom) {
        return true;
    }
    const CpLayoutWire wire = {*owner, line->left, line->top, line->right,
                               line->bottom};
    return (bool)(cp_layout_add_wire(g->out, &wire) || full(g));
}

static bool add_label(const CpDrawing *g, const CpLayoutLabel *label)
{
    return (bool)(cp_layout_add_label(g->out, label) || full(g));
}

static bool add_note(CpDrawing *g, const CpDrawNote *note)
{
    if (g->note_count >= (size_t)CP_DRAW_MAX_NOTES) {
        return full(g);
    }
    g->notes[g->note_count] = *note;
    g->note_count++;
    return true;
}

static size_t net_of(const CpDrawing *g, int pin)
{
    return g->model.pins[pin].net - g->sheet->net_start;
}

static bool draw_stub(CpDrawing *g, int at)
{
    const CpDrawPin *pin = &g->pins[at];
    int64_t step = pin->right ? PITCH : -PITCH;
    const CpLayoutOwner owner = owner_of(g, at, PART_PIN);
    const CpSchemBox line = {pin->x, pin->y, pin->x + step, pin->y};
    const CpLayoutLabel label = {owner, g->model.pins[at].net, line.right,
        pin->y, pin->right ? 0U : 180U, false};
    int64_t width = cp_draw_text_width(net_name(g, net_of(g, at)));
    const CpDrawNote note = {net_of(g, at), at, false,
        line.right + (pin->right ? width : -width), pin->y, 0,
        (bool)!pin->right};
    return (bool)(add_wire(g, &owner, &line) && add_label(g, &label)
                  && add_note(g, &note));
}

static bool draw_straight(const CpDrawing *g, const Span *span)
{
    const CpDrawPin *left = &g->pins[span->left];
    const CpDrawPin *right = &g->pins[span->right];
    const CpLayoutOwner owner = owner_of(g, span->first, PART_PIN);
    const CpSchemBox line = {left->x, left->y, right->x, right->y};
    const CpLayoutLabel label = {owner, g->model.pins[span->first].net,
        left->x + PITCH, left->y, 0U, false};
    return (bool)(add_wire(g, &owner, &line) && add_label(g, &label));
}

/* The next place on the lane after x: a vertical wire or the end of the
 * name. */
static int64_t next_stop(const CpDrawing *g, const Row *row, const Span *span,
                         int64_t x)
{
    int64_t next = INT64_MAX;
    for (int at = span->first; at >= 0; at = after(g, row, at)) {
        int64_t bend = g->pins[at].bend;
        next = bend > x && bend < next ? bend : next;
    }
    return next;
}

/* From the left to the right. The first pins of the net give the identities,
 * so that another order of the blocks does not change them. */
static bool draw_lane_wires(const CpDrawing *g, const Row *row,
                            const Span *span, int64_t y, // NOLINT(bugprone-easily-swappable-parameters)
                            int64_t name)
{
    int64_t left = next_stop(g, row, span, INT64_MIN);
    bool named = (bool)(name >= left);
    left = named ? left : name;
    int owner = span->first;
    for (size_t i = 0U; i <= span->count && owner >= 0; ++i) {
        int64_t right = next_stop(g, row, span, left);
        if (right == INT64_MAX && name > left) {
            right = name;
        }
        if (right == INT64_MAX) {
            return true;
        }
        const CpLayoutOwner own = owner_of(g, owner, PART_LANE);
        const CpSchemBox line = {left, y, right, y};
        if (!add_wire(g, &own, &line)) {
            return false;
        }
        left = right;
        owner = after(g, row, owner);
    }
    return true;
}

static bool draw_drop(const CpDrawing *g, int at, int64_t y, bool inside)
{
    const CpDrawPin *pin = &g->pins[at];
    const CpLayoutOwner first = owner_of(g, at, PART_PIN);
    const CpLayoutOwner second = owner_of(g, at, PART_BEND);
    const CpSchemBox out = {pin->x, pin->y, pin->bend, pin->y};
    const CpSchemBox drop = {pin->bend, pin->y, pin->bend, y};
    const CpLayoutPoint point = {owner_of(g, at, PART_LANE), pin->bend, y};
    return (bool)(add_wire(g, &first, &out) && add_wire(g, &second, &drop)
                  && (!inside || cp_layout_add_junction(g->out, &point)
                      || full(g)));
}

/* True if the vertical wire of the pin crosses the text at this lane. The text
 * is above the wire of the lane. */
static bool crosses_text(const CpDrawPin *pin, const CpDrawPin *own)
{
    if (pin->stub || pin->place != own->place) {
        return false;
    }
    return own->place == CP_PLACE_UP ? (bool)(pin->end < own->end)
                                     : (bool)(pin->end >= own->end);
}

/* The free width at a lane to the right of x. */
static int64_t free_width(const CpDrawing *g, const Row *row,
                          const CpDrawPin *own, int64_t x)
{
    int64_t end = g->right;
    for (size_t i = 0U; i < g->model.pin_count; ++i) {
        const CpDrawPin *pin = &g->pins[i];
        if (in_row(g, row, (int)i) && crosses_text(pin, own)
            && pin->bend > x && pin->bend < end) {
            end = pin->bend;
        }
    }
    return end - x;
}

static bool draw_lane(CpDrawing *g, const Row *row, LaneKind kind, size_t lane) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t net = row->lanes[kind][lane];
    const Span span = span_of(g, row, net);
    int64_t y = lane_height(row, kind, lane);
    int64_t x = g->blocks[name_block(g, row, &span)].x + PITCH;
    if (!draw_lane_wires(g, row, &span, y, x)) {
        return false;
    }
    int64_t left = x;
    int64_t right = x;
    for (int at = span.first; at >= 0; at = after(g, row, at)) {
        left = g->pins[at].bend < left ? g->pins[at].bend : left;
        right = wider(right, g->pins[at].bend);
    }
    for (int at = span.first; at >= 0; at = after(g, row, at)) {
        bool inside = (bool)(g->pins[at].bend > left
                             && g->pins[at].bend < right);
        if (!draw_drop(g, at, y, inside)) {
            return false;
        }
    }
    const CpLayoutLabel label = {owner_of(g, span.first, PART_LANE),
        g->sheet->net_start + net, x, y, 0U, false};
    int64_t after_name = x + cp_draw_text_width(net_name(g, net));
    const CpDrawNote note = {net, span.first, true, after_name, y,
        free_width(g, row, &g->pins[span.first], after_name), false};
    return (bool)(add_label(g, &label) && add_note(g, &note));
}

static bool draw_net(CpDrawing *g, const Row *row, size_t net)
{
    const Span span = span_of(g, row, net);
    if (span.count == 0U || g->pins[span.first].place != CP_PLACE_MIDDLE) {
        return true;
    }
    if (!g->pins[span.first].stub) {
        return draw_straight(g, &span);
    }
    for (int at = span.first; at >= 0; at = after(g, row, at)) {
        if (!draw_stub(g, at)) {
            return false;
        }
    }
    return true;
}

/* Blocks */

static bool draw_sheet_pins(const CpDrawing *g, size_t block)
{
    const CpOverviewBlock *b = &g->model.blocks[block];
    for (size_t i = 0U; i < b->pin_count; ++i) {
        const CpDrawPin *pin = &g->pins[b->pin_start + i];
        const CpLayoutSheetPin place = {g->blocks[block].item, i, pin->x,
            pin->y, pin->right ? 0U : 180U};
        if (!cp_layout_add_sheet_pin(g->out, &place)) {
            return full(g);
        }
    }
    return true;
}

static bool draw_sheet(CpDrawing *g, size_t block)
{
    const CpOverviewBlock *b = &g->model.blocks[block];
    CpDrawBlock *box = &g->blocks[block];
    const char *name = cp_schem_instance_name(g->design,
        &g->design->instances[b->instance]);
    char title[CP_DRAW_NOTE_CAP];
    char role[ROLE_CAP];
    CpLayoutItem item;
    cp_zero_bytes(&item, sizeof item);
    item.kind = CP_ITEM_SHEET;
    item.index = b->instance;
    item.x = box->x;
    item.y = box->y;
    item.width = box->width;
    item.height = box->height;
    if (!cp_layout_add_item(g->out, &item, &box->item)) {
        return full(g);
    }
    (void)role_text(g, block, role);
    const CpDrawText above = {CP_TEXT_HEADING, {name, "", ""}, box->x,
        box->y - NAME_HEIGHT - CP_DRAW_LINE, CP_LAYOUT_TEXT_SIZE, true};
    const CpDrawText below = {CP_TEXT_BLOCK, {name, "", ""}, box->x,
        box->y + box->height + NAME_HEIGHT, CP_LAYOUT_TEXT_SIZE, false};
    return (bool)(draw_sheet_pins(g, block) && block_title(g, block, title)
        && cp_draw_text(g, &above, title) && cp_draw_text(g, &below, role));
}

static bool draw_ports(CpDrawing *g, size_t block)
{
    const CpOverviewBlock *b = &g->model.blocks[block];
    g->blocks[block].item = g->out->item_count;
    for (size_t i = 0U; i < b->pin_count; ++i) {
        size_t at = b->pin_start + i;
        size_t index = 0U;
        const CpDrawPin *pin = &g->pins[at];
        CpLayoutItem item;
        cp_zero_bytes(&item, sizeof item);
        item.kind = CP_ITEM_PORT;
        item.index = g->model.pins[at].net;
        item.x = pin->x;
        item.y = pin->y;
        const CpLayoutLabel label = {owner_of(g, (int)at, PART_PORT),
            item.index, pin->x, pin->y, pin->right ? 180U : 0U, true};
        if (!cp_layout_add_item(g->out, &item, &index)
            || !cp_layout_add_label(g->out, &label)) {
            return full(g);
        }
    }
    return true;
}

static bool heading(CpDrawing *g, const Row *row, LaneKind kind)
{
    static const char *const names[] = {"Power", "Paths past a block",
                                        "Feedback"};
    char number[24];
    CpText text;
    if (row->lane_count[kind] == 0U) {
        return true;
    }
    cp_text_init(&text, number, sizeof number);
    cp_text_uint(&text, (unsigned long long)row->number);
    size_t block = g->model.order[row->first];
    if (g->model.blocks[block].kind != CP_BLOCK_SHEET && row->count > 1U) {
        block = g->model.order[row->first + 1U];
    }
    size_t last = kind == LANE_POWER ? row->lane_count[kind] - 1U : 0U;
    const CpDrawText place = {CP_TEXT_HEADING, {"lanes", names[kind], number},
        g->blocks[block].x, lane_height(row, kind, last) - 2 * PITCH,
        CP_LAYOUT_TEXT_SIZE, true};
    return cp_draw_text(g, &place, names[kind]);
}

static bool draw_lanes(CpDrawing *g, const Row *row, LaneKind kind)
{
    for (size_t i = 0U; i < row->lane_count[kind]; ++i) {
        if (!draw_lane(g, row, kind, i)) {
            return false;
        }
    }
    return heading(g, row, kind);
}

static bool draw_row(CpDrawing *g, const Row *row)
{
    for (size_t i = 0U; i < row->count; ++i) {
        size_t block = g->model.order[row->first + i];
        if (!(g->model.blocks[block].kind == CP_BLOCK_SHEET
                  ? draw_sheet(g, block) : draw_ports(g, block))) {
            return false;
        }
    }
    for (size_t i = 0U; i < g->net_count; ++i) {
        if (!draw_net(g, row, g->by_name[i])) {
            return false;
        }
    }
    for (size_t kind = 0U; kind < (size_t)LANE_KINDS; ++kind) {
        if (!draw_lanes(g, row, (LaneKind)kind)) {
            return false;
        }
    }
    return true;
}

/* The row has its first block and its count. fits is false if the row is too
 * large. */
static bool make_row(CpDrawing *g, Row *row, bool *fits)
{
    int64_t width = 0;
    for (size_t i = 0U; i < g->net_count; ++i) {
        route_net(g, row, g->by_name[i]);
    }
    for (size_t kind = 0U; kind < (size_t)LANE_KINDS; ++kind) {
        sort_lanes(g, row, (LaneKind)kind);
    }
    set_slots(g, row);
    if (!measure(g, row, &width)) {
        return false;
    }
    *fits = (bool)(width <= g->right - g->left);
    if (!*fits) {
        return true;
    }
    place_row(g, row);
    *fits = (bool)(g->cursor <= g->bottom);
    return (bool)(!*fits || draw_row(g, row));
}

/* The complete sheet */

/* The end of a path, at its label. The index of the paths has each end, so a
 * text without space for it is not necessary. */
static bool draw_note(CpDrawing *g, const CpDrawNote *note)
{
    char text[CP_DRAW_NOTE_CAP];
    if (note->lane) {
        cp_draw_lane_ends(g, note->net, text);
    } else if (!stub_note(g, note->pin, text)) {
        return false;
    }
    if (note->lane && is_jump(g, note->net)
        && cp_draw_text_width(text) > note->room) {
        (void)cp_copy(text, sizeof text, cp_draw_more);
    }
    size_t block = g->model.pins[note->pin].block;
    int64_t width = cp_draw_text_width(text);
    if (text[0] == '\0' || (note->lane && width > note->room)) {
        return true;
    }
    const CpDrawText place = {CP_TEXT_NOTE,
        {net_name(g, note->net), name_of(g, note->pin),
         g->model.blocks[block].kind == CP_BLOCK_SHEET
             ? cp_draw_block_name(g, block) : ""},
        note->x - (note->left ? width : 0), note->y - CP_DRAW_RISE,
        CP_LAYOUT_TEXT_SIZE, false};
    return cp_draw_text(g, &place, text);
}

/* The title is large if the paper has the width for it. */
static bool draw_title(CpDrawing *g)
{
    const char *name = g->sheet->title;
    bool large = (bool)(2 * cp_draw_text_width(name) <= g->right - g->left);
    const CpDrawText title = {CP_TEXT_TITLE, {"", "", ""}, g->left, g->cursor,
        (large ? 2 : 1) * (int64_t)CP_LAYOUT_TEXT_SIZE, true};
    const CpDrawText path = {CP_TEXT_PATH, {"", "", ""}, g->left,
        g->cursor + 2 * PITCH, CP_LAYOUT_TEXT_SIZE, false};
    const CpDrawText legend = {CP_TEXT_HEADING, {"lanes", "legend", ""}, g->left,
        g->cursor + 2 * PITCH + CP_DRAW_LINE, CP_LAYOUT_TEXT_SIZE, false};
    g->cursor += (int64_t)TITLE_ROWS * PITCH;
    return (bool)(cp_draw_text(g, &title, name)
        && cp_draw_text(g, &path, g->sheet->instance_count == 1U
               ? g->design->instances[g->sheet->first].path : g->sheet->file)
        && cp_draw_text(g, &legend, "Signals go from left to right. Power is above the blocks, and feedback is below them."));
}

/* Remove the result of the last paper. */
static void restart(CpDrawing *g, size_t paper)
{
    cp_layout_start(g->out, paper);
    cp_zero_bytes(g->pins, sizeof g->pins);
    cp_zero_bytes(g->blocks, sizeof g->blocks);
    cp_zero_bytes(g->routes, sizeof g->routes);
    g->note_count = 0U;
    g->too_wide = false;
    g->left = g->out->frame.page.left;
    /* The sheet reader accepts lengths up to one metre, and A0 is wider. */
    g->right = g->out->frame.page.right < MAX_LENGTH
        ? g->out->frame.page.right : MAX_LENGTH;
    g->bottom = g->out->frame.title_block.top;
    g->cursor = g->out->frame.page.top;
}

static bool draw_rows(CpDrawing *g, size_t rows, bool *fits)
{
    size_t each = (g->model.block_count + rows - 1U) / rows;
    size_t number = 0U;
    *fits = true;
    for (size_t i = 0U; i < g->model.block_count && *fits; i += each) {
        Row *row = &state.row;
        cp_zero_bytes(row, sizeof *row);
        row->number = number;
        row->first = i;
        row->count = g->model.block_count - i < each
            ? g->model.block_count - i : each;
        if (!make_row(g, row, fits)) {
            return false;
        }
        number++;
    }
    return true;
}

static bool attempt(CpDrawing *g, size_t paper, size_t rows, bool *fits) // NOLINT(bugprone-easily-swappable-parameters)
{
    restart(g, paper);
    if (!draw_title(g) || !draw_rows(g, rows, fits)
        || (*fits && !cp_draw_parts(g, fits))) {
        return false;
    }
    if (!*fits) {
        return true;
    }
    for (size_t i = 0U; i < g->note_count; ++i) {
        if (!draw_note(g, &g->notes[i])) {
            return false;
        }
    }
    if (!cp_draw_indexes(g, fits)) {
        return false;
    }
    *fits = (bool)(*fits && !g->too_wide);
    return true;
}

/* The smallest permitted paper for this number of rows. */
static bool try_papers(CpDrawing *g, size_t rows, bool *fits)
{
    for (size_t paper = 0U; paper < (size_t)CP_LAYOUT_PAPERS && !*fits;
         ++paper) {
        cp_layout_start(g->out, paper);
        bool permitted = (bool)(g->sheet->paper[0] == '\0'
                                || cp_text_is(g->sheet->paper, g->out->paper));
        if (permitted && !attempt(g, paper, rows, fits)) {
            return false;
        }
    }
    return true;
}

/* One row on each paper, then more rows. */
static bool try_rows(CpDrawing *g, bool *fits)
{
    for (size_t rows = 1U; rows <= g->model.block_count && !*fits;
         rows += 1U + rows / 4U) {
        if (!try_papers(g, rows, fits)) {
            return false;
        }
    }
    return true;
}

static void sort_names(CpDrawing *g)
{
    g->net_count = g->sheet->net_count;
    for (size_t i = 0U; i < g->net_count; ++i) {
        size_t at = i;
        while (at > 0U && cp_natural_compare(
                   net_name(g, g->by_name[at - 1U]), net_name(g, i)) > 0) {
            g->by_name[at] = g->by_name[at - 1U];
            at--;
        }
        g->by_name[at] = i;
    }
}

static void keep_routes(const CpDrawing *g, size_t sheet)
{
    for (size_t i = 0U; i < g->net_count; ++i) {
        state.routes[g->sheet->net_start + i] = g->routes[i];
    }
    state.order_complete[sheet] = g->model.order_complete;
}

CpOverviewRoute cp_overview_route(size_t net)
{
    return net < (size_t)CP_SCHEM_MAX_LOCAL_NETS ? state.routes[net]
                                                 : CP_ROUTE_NONE;
}

bool cp_overview_order_complete(size_t sheet)
{
    return (bool)(sheet < (size_t)CP_SCHEM_MAX_SHEETS
                  && state.order_complete[sheet]);
}

/* A drawing without lanes is the last choice, because it needs less space. */
bool cp_layout_overview(const CpSchematic *design, size_t sheet,
                        CpLayout *layout, CpSchemError *error)
{
    if (design == NULL || layout == NULL || error == NULL
        || sheet >= design->sheet_count) {
        return false;
    }
    CpDrawing *g = &state.drawing;
    g->design = design;
    g->sheet = &design->sheets[sheet];
    g->out = layout;
    g->error = error;
    if (!cp_overview_wanted(design, sheet)) {
        return cp_schem_refuse(error, "no_child_sheets", g->sheet->file,
            "The plan selects the overview style for a sheet without child sheets.");
    }
    if (!cp_overview_build(design, sheet, &g->model, error)) {
        return false;
    }
    sort_names(g);
    bool fits = false;
    for (size_t i = 0U; i < 2U && !fits; ++i) {
        g->labels_only = (bool)(i > 0U);
        if (!try_rows(g, &fits)) {
            return false;
        }
    }
    if (!fits) {
        return cp_schem_refuse(error, "sheet_too_large", g->sheet->file,
            "The blocks, the parts and the indexes of the overview do not fit on the largest permitted paper. Permit a larger paper or divide the sheet into groups.");
    }
    keep_routes(g, sheet);
    return cp_layout_check(design, sheet, layout, error);
}
