#include "relayout_blocks.h"
#include "schem_arrange.h"
#include "schem_layout_parts.h"
#include "text.h"

/* The groups of the blocks, their places on the page and the final check. */

enum { MAX_OBSTACLES = CP_BLOCK_MAX_AREAS + CP_MOVE_MAX_ELEMENTS + 1 };

typedef struct {
    CpLayout layout;
    CpArrangeBlock blocks[CP_MOVE_MAX_ELEMENTS];
    /* The block of each entry of blocks. */
    size_t source[CP_MOVE_MAX_ELEMENTS];
    size_t count;
    CpArrangeSection sections[CP_ARRANGE_MAX_SECTIONS];
    CpSchemBox obstacles[MAX_OBSTACLES];
    size_t obstacle_count;
} Placer;

/* Too large for the stack. One process runs one command. */
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static Placer placer;

/* Roles */

/* The letters before the number of a reference. */
static bool is_prefix(const char *reference, const char *prefix) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t k = 0U;
    while (prefix[k] != '\0' && reference[k] == prefix[k]) {
        k++;
    }
    return (bool)(prefix[k] == '\0'
        && (reference[k] == '\0' || reference[k] == '?'
            || (reference[k] >= '0' && reference[k] <= '9')));
}

static bool has_prefix(const char *reference, const char *const *prefixes)
{
    size_t i = 0U;
    while (prefixes[i] != NULL && !is_prefix(reference, prefixes[i])) {
        i++;
    }
    return (bool)(prefixes[i] != NULL);
}

static const CpReadSymbol *symbol_of(const CpBlocks *b, size_t element)
{
    return &b->project->symbols[b->file->symbols.start
        + b->map->elements[element].order];
}

static size_t pins_of(const CpBlocks *b, const CpReadSymbol *s)
{
    const CpReadRange pins = b->project->definitions[s->definition].pins;
    size_t count = 0U;
    for (size_t i = 0U; i < pins.count; ++i) {
        count += cp_read_pin_used(&b->project->pins[pins.start + i], s->unit)
            ? 1U : 0U;
    }
    return count;
}

/* The first instance that uses the file. */
static size_t instance_of(const CpBlocks *b)
{
    const size_t file = (size_t)(b->file - b->project->files);
    size_t i = 0U;
    while (i < b->project->instance_count
           && b->project->instances[i].file != file) {
        i++;
    }
    return i;
}

static void mark_supplies(CpBlocks *b, size_t instance, size_t symbol) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpReadProject *p = b->project;
    const CpReadSymbol *s = &p->symbols[symbol];
    const CpReadRange pins = p->definitions[s->definition].pins;
    for (size_t k = 0U; k < pins.count; ++k) {
        const CpReadPin *pin = &p->pins[pins.start + k];
        if (cp_read_pin_used(pin, s->unit) && pin->type == CP_PIN_POWER_IN) {
            b->supply[cp_read_pin_net(p, instance, symbol, k)] = true;
        }
    }
}

/* A net with a power input of any symbol of the sheet is a supply. */
static void find_supplies(CpBlocks *b, size_t instance)
{
    cp_zero_bytes(b->supply, sizeof b->supply);
    for (size_t i = 0U; i < b->file->symbols.count; ++i) {
        mark_supplies(b, instance, b->file->symbols.start + i);
    }
}

static bool on_supply(const CpBlocks *b, size_t instance, size_t element) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpReadSymbol *s = symbol_of(b, element);
    const size_t symbol =
        b->file->symbols.start + b->map->elements[element].order;
    const CpReadRange pins = b->project->definitions[s->definition].pins;
    for (size_t i = 0U; i < pins.count; ++i) {
        if (cp_read_pin_used(&b->project->pins[pins.start + i], s->unit)
            && b->supply[cp_read_pin_net(b->project, instance, symbol, i)]) {
            return true;
        }
    }
    return false;
}

static CpBlockRole symbol_role(const CpBlocks *b, size_t instance, // NOLINT(bugprone-easily-swappable-parameters)
                               size_t element)
{
    static const char *const points[] = {"TP", NULL};
    static const char *const connectors[] = {"J", "P", "X", "CN", "CON", NULL};
    static const char *const devices[] = {"U", "IC", "Q", "K", "T", NULL};
    const CpReadSymbol *s = symbol_of(b, element);
    const char *reference = cp_block_name(b, element);
    if (reference[0] == '#') {
        return CP_ROLE_FLAG;
    }
    if (has_prefix(reference, points)) {
        return CP_ROLE_TEST_POINT;
    }
    if (has_prefix(reference, connectors)) {
        return CP_ROLE_CONNECTOR;
    }
    if (has_prefix(reference, devices)) {
        return CP_ROLE_DEVICE;
    }
    if (pins_of(b, s) != 2U) {
        return CP_ROLE_OTHER;
    }
    if (!on_supply(b, instance, element)) {
        return CP_ROLE_CHANNEL;
    }
    return reference[0] == 'C' ? CP_ROLE_BYPASS : CP_ROLE_BIAS;
}

/* The role that names a block with more than one symbol. */
static unsigned weight(CpBlockRole role)
{
    static const unsigned weights[CP_ROLE_COUNT] = {7U, 5U, 8U, 3U, 4U, 6U, 1U,
                                                    2U};
    return weights[role];
}

/* The role, the first reference and a height that is the same in equal
 * blocks. A block without a symbol is the interface of the sheet. */
static void describe(CpBlocks *b, size_t instance, CpBlock *block)
{
    CpBlockRole role = CP_ROLE_CONNECTOR;
    unsigned best = 0U;
    block->reference_y = b->map->elements[b->member[block->first]].at[0].y;
    (void)cp_copy(block->name, sizeof block->name,
                  cp_block_name(b, b->member[block->first]));
    for (size_t i = 0U; i < block->count; ++i) {
        const size_t element = b->member[block->first + i];
        const CpMoveElement *e = &b->map->elements[element];
        if (e->kind != CP_MOVE_SYMBOL && e->kind != CP_MOVE_SHEET) {
            continue;
        }
        const CpBlockRole own = e->kind == CP_MOVE_SHEET ? CP_ROLE_DEVICE
            : symbol_role(b, instance, element);
        const char *name = cp_block_name(b, element);
        const unsigned unit = e->kind == CP_MOVE_SHEET ? 0U
            : symbol_of(b, element)->unit;
        const int order = cp_natural_compare(name, block->name);
        if (weight(own) > best
            || (weight(own) == best
                && (order < 0 || (order == 0 && unit < block->unit)))) {
            best = weight(own);
            role = own;
            block->unit = unit;
            block->reference_y = e->at[0].y + e->shift[0].y;
            (void)cp_copy(block->name, sizeof block->name, name);
        }
    }
    block->role = role;
}

/* Equal blocks */

static void hash_number(uint64_t *hash, int64_t value)
{
    unsigned char bytes[8];
    uint64_t rest = (uint64_t)value;
    for (size_t i = 0U; i < sizeof bytes; ++i) {
        bytes[i] = (unsigned char)(rest & 0xFFU);
        rest >>= 8U;
    }
    cp_hash_fnv1a_update(hash, bytes, sizeof bytes);
}

/* The sum of one hash for each element, so the order in the file makes no
 * difference. Names and values are not in the hash. */
static uint64_t signature(const CpBlocks *b, const CpBlock *block)
{
    int64_t left = INT64_MAX;
    int64_t top = INT64_MAX;
    uint64_t sum = 0U;
    for (size_t i = 0U; i < block->count; ++i) {
        const CpSchemBox core =
            cp_block_core_box(b, b->member[block->first + i]);
        left = core.left < left ? core.left : left;
        top = core.top < top ? core.top : top;
    }
    for (size_t i = 0U; i < block->count; ++i) {
        const size_t element = b->member[block->first + i];
        const CpMoveElement *e = &b->map->elements[element];
        const CpSchemBox core = cp_block_core_box(b, element);
        uint64_t hash = 14695981039346656037ULL;
        hash_number(&hash, (int64_t)e->kind);
        hash_number(&hash, core.left - left);
        hash_number(&hash, core.top - top);
        hash_number(&hash, core.right - left);
        hash_number(&hash, core.bottom - top);
        if (e->kind == CP_MOVE_SYMBOL) {
            cp_hash_fnv1a_text(&hash, symbol_of(b, element)->id);
        }
        sum += hash;
    }
    return sum;
}

/* Order */

static bool comes_before(const CpBlocks *b, size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpBlock *one = &b->blocks[left];
    const CpBlock *two = &b->blocks[right];
    if (one->role != two->role) {
        return (bool)(one->role < two->role);
    }
    const int order = cp_natural_compare(one->name, two->name);
    if (order == 0 && one->unit != two->unit) {
        return (bool)(one->unit < two->unit);
    }
    return (bool)(order < 0 || (order == 0 && left < right));
}

static void move_to(Placer *p, size_t from, size_t to) // NOLINT(bugprone-easily-swappable-parameters)
{
    const size_t item = p->source[from];
    for (size_t i = from; i > to; --i) {
        p->source[i] = p->source[i - 1U];
    }
    p->source[to] = item;
}

/* Put the blocks that are equal to the one at this position next to it. Return
 * the position after the last of them. */
static size_t pull_equal(const CpBlocks *b, Placer *p, size_t at)
{
    const CpBlock *first = &b->blocks[p->source[at]];
    size_t end = at + 1U;
    for (size_t i = end; i < p->count; ++i) {
        const CpBlock *item = &b->blocks[p->source[i]];
        if (item->role == first->role && item->signature == first->signature) {
            move_to(p, i, end);
            end++;
        }
    }
    return end;
}

static void collect_equal(const CpBlocks *b, Placer *p)
{
    size_t at = 0U;
    while (at < p->count) {
        at = pull_equal(b, p, at);
    }
}

static void order_blocks(CpBlocks *b, Placer *p)
{
    p->count = 0U;
    for (size_t i = 0U; i < b->block_count; ++i) {
        if (b->blocks[i].locked) {
            continue;
        }
        size_t at = p->count;
        p->source[p->count] = i;
        p->count++;
        while (at > 0U && comes_before(b, i, p->source[at - 1U])) {
            at--;
        }
        move_to(p, p->count - 1U, at);
    }
    collect_equal(b, p);
}

/* Page */

static CpSchemBox joined(const CpSchemBox *a, const CpSchemBox *b)
{
    const CpSchemBox box = {a->left < b->left ? a->left : b->left,
        a->top < b->top ? a->top : b->top,
        a->right > b->right ? a->right : b->right,
        a->bottom > b->bottom ? a->bottom : b->bottom};
    return box;
}

static bool is_heading_of(const CpBlocks *b, size_t element, size_t block) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(b->heading[element] && (size_t)b->block[element] == block);
}

/* The block with the headings that move with it. */
static void load_block(const CpBlocks *b, Placer *p, size_t index)
{
    const CpBlock *block = &b->blocks[p->source[index]];
    const CpArrangeBlock item = {block->box, block->signature,
                                 block->reference_y, 0, 0};
    p->blocks[index] = item;
    for (size_t k = 0U; k < b->area_count; ++k) {
        if (is_heading_of(b, b->areas[k].element, p->source[index])) {
            p->blocks[index].box = joined(&p->blocks[index].box,
                                          &b->areas[k].box);
        }
    }
}

/* A free text and a locked block do not move. The heading of a locked block
 * also stays. */
static void load_obstacles(const CpBlocks *b, Placer *p)
{
    p->obstacles[0] = p->layout.frame.title_block;
    p->obstacle_count = 1U;
    for (size_t i = 0U; i < b->block_count; ++i) {
        if (b->blocks[i].locked) {
            p->obstacles[p->obstacle_count] = b->blocks[i].box;
            p->obstacle_count++;
        }
    }
    for (size_t i = 0U; i < b->area_count; ++i) {
        const size_t element = b->areas[i].element;
        const bool text =
            (bool)(b->map->elements[element].kind == CP_MOVE_TEXT);
        if (text && (!b->heading[element]
                     || b->blocks[b->block[element]].locked)) {
            p->obstacles[p->obstacle_count] = b->areas[i].box;
            p->obstacle_count++;
        }
    }
}

/* One section for each role, or one for each block. */
static size_t make_sections(const CpBlocks *b, Placer *p, bool grouped)
{
    size_t count = 0U;
    for (size_t i = 0U; i < p->count; ++i) {
        const bool same = (bool)(grouped && i > 0U
            && b->blocks[p->source[i]].role
                == b->blocks[p->source[i - 1U]].role);
        if (same) {
            p->sections[count - 1U].count++;
            continue;
        }
        if (count >= (size_t)CP_ARRANGE_MAX_SECTIONS) {
            return 0U;
        }
        const CpArrangeSection section = {i, 1U, 0, 0, {0, 0, 0, 0}};
        p->sections[count] = section;
        count++;
    }
    return count;
}

/* First the region for the circuit, then the page below its heading, and then
 * the page. In each region the roles stay together if there is space. */
static bool arrange(const CpBlocks *b, Placer *p)
{
    const CpLayoutFrame *f = &p->layout.frame;
    const CpSchemBox below = {f->page.left, f->body.top, f->page.right,
                              f->page.bottom};
    const CpSchemBox *const regions[] = {&f->body, &below, &f->page};
    for (size_t i = 0U; i < 6U; ++i) {
        const CpArrangePage page = {*regions[i / 2U], CP_BLOCK_GAP,
                                    p->obstacles, p->obstacle_count};
        const size_t count = make_sections(b, p, (bool)(i % 2U == 0U));
        if (count > 0U && cp_arrange(&page, p->sections, count, p->blocks)) {
            return true;
        }
    }
    return cp_move_refuse(b->error, "layout_page_full", b->file->name,
        "The blocks do not fit on the page. Use a larger paper, or divide the sheet. Copperline does not change the paper or the size of a text.");
}

static bool start_page(const CpBlocks *b, Placer *p)
{
    for (size_t i = 0U; i < (size_t)CP_LAYOUT_PAPERS; ++i) {
        cp_layout_start(&p->layout, i);
        if (cp_text_is(p->layout.paper, b->map->paper)) {
            return true;
        }
    }
    return cp_move_refuse(b->error, "unsupported_paper", b->map->paper,
        "The page must be A4, A3, A2, A1 or A0 in landscape.");
}

static void shift_element(CpMoveElement *e, const CpArrangeBlock *by)
{
    for (size_t i = 0U; i < 2U; ++i) {
        e->shift[i].x += by->dx;
        e->shift[i].y += by->dy;
    }
}

static void apply(CpBlocks *b, const Placer *p, size_t index)
{
    const CpBlock *block = &b->blocks[p->source[index]];
    for (size_t k = 0U; k < block->count; ++k) {
        shift_element(&b->map->elements[b->member[block->first + k]],
                      &p->blocks[index]);
    }
    for (size_t k = 0U; k < b->map->element_count; ++k) {
        if (is_heading_of(b, k, p->source[index])) {
            shift_element(&b->map->elements[k], &p->blocks[index]);
        }
    }
}

bool cp_blocks_place(CpBlocks *b)
{
    Placer *p = &placer;
    if (b == NULL || !start_page(b, p)) {
        return false;
    }
    const size_t instance = instance_of(b);
    if (instance >= b->project->instance_count) {
        return false;
    }
    find_supplies(b, instance);
    for (size_t i = 0U; i < b->block_count; ++i) {
        describe(b, instance, &b->blocks[i]);
        b->blocks[i].signature = signature(b, &b->blocks[i]);
    }
    order_blocks(b, p);
    if (p->count == 0U) {
        return cp_move_refuse(b->error, "nothing_to_move", b->file->name,
            "The sheet has no block that can move. All blocks are locked, or there is none.");
    }
    for (size_t i = 0U; i < p->count; ++i) {
        load_block(b, p, i);
    }
    load_obstacles(b, p);
    if (!arrange(b, p)) {
        return false;
    }
    for (size_t i = 0U; i < p->count; ++i) {
        apply(b, p, i);
    }
    return true;
}

/* Check */

static bool flat_wire(const CpSchemBox *wire)
{
    return (bool)(wire->top == wire->bottom);
}

/* The wires cross inside, and one of them ends within one grid step. */
static bool unclear_crossing(const CpSchemBox *a, const CpSchemBox *b)
{
    const CpSchemBox *flat = flat_wire(a) ? a : b;
    const CpSchemBox *steep = flat_wire(a) ? b : a;
    const int64_t arms[] = {steep->left - flat->left, flat->right - steep->left,
        flat->top - steep->top, steep->bottom - flat->top};
    bool close = false;
    if (flat_wire(a) == flat_wire(b)) {
        return false;
    }
    for (size_t i = 0U; i < 4U; ++i) {
        if (arms[i] <= 0) {
            return false;
        }
        close = (bool)(close || arms[i] < (int64_t)CP_BLOCK_GRID);
    }
    return close;
}

/* The first earlier wire with a crossing that is not clear, or the index. */
static size_t crossed(const CpBlocks *b, size_t index)
{
    const CpSchemBox one = cp_block_core_box(b, index);
    for (size_t k = 0U; k < index; ++k) {
        const CpSchemBox two = cp_block_core_box(b, k);
        if (b->map->elements[k].kind == CP_MOVE_WIRE
            && unclear_crossing(&one, &two)) {
            return k;
        }
    }
    return index;
}

static bool check_crossings(const CpBlocks *b)
{
    for (size_t i = 0U; i < b->map->element_count; ++i) {
        if (b->map->elements[i].kind == CP_MOVE_WIRE && crossed(b, i) < i) {
            return cp_move_refuse(b->error, "layout_crossing",
                cp_block_name(b, i),
                "Two wires cross within one grid step of a wire end. The connection is not clear.");
        }
    }
    return true;
}

/* The number of wires that leave the point. */
static size_t arms_at(const CpBlocks *b, const CpSchemBox *at)
{
    size_t count = 0U;
    for (size_t i = 0U; i < b->map->element_count; ++i) {
        const CpSchemBox wire = cp_block_core_box(b, i);
        if (b->map->elements[i].kind != CP_MOVE_WIRE || at->left < wire.left
            || at->left > wire.right || at->top < wire.top
            || at->top > wire.bottom) {
            continue;
        }
        const bool end = (bool)((at->left == wire.left && at->top == wire.top)
            || (at->left == wire.right && at->top == wire.bottom));
        count += end ? 1U : 2U;
    }
    return count;
}

static bool check_junctions(const CpBlocks *b)
{
    for (size_t i = 0U; i < b->map->element_count; ++i) {
        const CpSchemBox at = cp_block_core_box(b, i);
        if (b->map->elements[i].kind == CP_MOVE_JUNCTION
            && arms_at(b, &at) > 3U) {
            return cp_move_refuse(b->error, "layout_crossing",
                cp_block_name(b, i),
                "Four wires meet at one junction. Use two separate T junctions.");
        }
    }
    return true;
}

/* The first earlier area that this one covers, or the index. */
static size_t covered(const CpBlocks *b, size_t index)
{
    size_t k = 0U;
    while (k < index
           && !cp_block_overlap(b, &b->areas[index], &b->areas[k])) {
        k++;
    }
    return k;
}

bool cp_blocks_check(const CpBlocks *b)
{
    if (b == NULL) {
        return false;
    }
    for (size_t i = 0U; i < b->area_count; ++i) {
        const size_t k = covered(b, i);
        if (k < i) {
            return cp_block_covered(b, b->areas[i].element,
                                    b->areas[k].element);
        }
    }
    return (bool)(check_crossings(b) && check_junctions(b));
}
