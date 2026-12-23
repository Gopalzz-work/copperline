#include "relayout_blocks.h"
#include "text.h"

/* The role of each block, the group below each heading and the order of the
 * blocks on the page. */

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
    static const char *const connectors[] = {"J", "P", "CN", "CON", NULL};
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

static CpBlockRole element_role(const CpBlocks *b, size_t instance, // NOLINT(bugprone-easily-swappable-parameters)
                                size_t element)
{
    const CpMoveKind kind = b->map->elements[element].kind;
    if (kind == CP_MOVE_SYMBOL) {
        return symbol_role(b, instance, element);
    }
    return kind == CP_MOVE_SHEET ? CP_ROLE_DEVICE : CP_ROLE_INTERFACE;
}

/* The role that names a block with more than one symbol. A label names only a
 * block without a symbol. */
static unsigned weight(CpBlockRole role)
{
    static const unsigned weights[CP_ROLE_COUNT] = {1U, 8U, 6U, 9U, 4U, 5U,
                                                    7U, 2U, 3U};
    return weights[role];
}

/* The role and the first reference. A block without a symbol is the interface of the sheet. */
static void describe(CpBlocks *b, size_t instance, CpBlock *block)
{
    CpBlockRole role = CP_ROLE_INTERFACE;
    unsigned best = 0U;
    (void)cp_copy(block->name, sizeof block->name,
                  cp_block_name(b, b->member[block->first]));
    for (size_t i = 0U; i < block->count; ++i) {
        const size_t element = b->member[block->first + i];
        const CpMoveElement *e = &b->map->elements[element];
        if (e->kind != CP_MOVE_SYMBOL && e->kind != CP_MOVE_SHEET
            && e->kind != CP_MOVE_LABEL) {
            continue;
        }
        const CpBlockRole own = element_role(b, instance, element);
        const char *name = cp_block_name(b, element);
        const unsigned unit = e->kind == CP_MOVE_SYMBOL
            ? symbol_of(b, element)->unit : 0U;
        const int order = cp_natural_compare(name, block->name);
        if (weight(own) > best
            || (weight(own) == best
                && (order < 0 || (order == 0 && unit < block->unit)))) {
            best = weight(own);
            role = own;
            block->unit = unit;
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
 * difference. Names and values are not in the hash. The place in a grid step is
 * in the hash, because a block moves in full steps only. */
static void sign(const CpBlocks *b, CpBlock *block)
{
    int64_t left = INT64_MAX;
    int64_t top = INT64_MAX;
    for (size_t i = 0U; i < block->count; ++i) {
        const CpSchemBox core =
            cp_block_core_box(b, b->member[block->first + i]);
        left = core.left < left ? core.left : left;
        top = core.top < top ? core.top : top;
    }
    uint64_t sum = 14695981039346656037ULL;
    hash_number(&sum, cp_block_rest(left, CP_BLOCK_GRID));
    hash_number(&sum, cp_block_rest(top, CP_BLOCK_GRID));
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
    block->signature = sum;
    const CpMovePoint corner = {left, top};
    block->corner = corner;
}

/* Equal blocks get equal distances, so the space next to a block can have the
 * length of a text of another one. */
static void find_reach(const CpBlocks *b, CpBlock *block)
{
    block->reach = block->box;
    for (size_t i = 0U; i < b->block_count; ++i) {
        const CpBlock *other = &b->blocks[i];
        if (other->signature != block->signature) {
            continue;
        }
        const int64_t dx = block->corner.x - other->corner.x;
        const int64_t dy = block->corner.y - other->corner.y;
        const CpSchemBox moved = {other->box.left + dx, other->box.top + dy,
                                  other->box.right + dx, other->box.bottom + dy};
        block->reach = cp_block_joined(&block->reach, &moved);
    }
}

void cp_blocks_measure(CpBlocks *b)
{
    for (size_t i = 0U; i < b->block_count; ++i) {
        sign(b, &b->blocks[i]);
    }
    for (size_t i = 0U; i < b->block_count; ++i) {
        find_reach(b, &b->blocks[i]);
    }
}

/* Groups */

/* The area of each heading. A heading of a locked block stays with it. */
static size_t find_titles(CpBlocks *b)
{
    size_t count = 0U;
    for (size_t i = 0U; i < b->block_count; ++i) {
        b->blocks[i].titled = false;
        b->blocks[i].group = CP_SCHEM_NONE;
    }
    for (size_t i = 0U; i < b->area_count; ++i) {
        const size_t element = b->areas[i].element;
        if (!b->heading[element] || b->blocks[b->block[element]].locked) {
            continue;
        }
        CpBlock *block = &b->blocks[b->block[element]];
        const CpSchemBox area = cp_block_area_box(b, &b->areas[i]);
        block->title = block->titled ? cp_block_joined(&block->title, &area)
                                     : area;
        count += block->titled ? 0U : 1U;
        block->titled = true;
        block->group = b->block[element];
    }
    return count;
}

static bool within(const CpSchemBox *a, const CpSchemBox *b, int64_t space)
{
    return (bool)(a->left < b->right + space && b->left < a->right + space
                  && a->top < b->bottom + space && b->top < a->bottom + space);
}

/* The heading, from the left edge of the space for the block directly below
 * it. */
static CpSchemBox heading_area(const CpBlock *head)
{
    CpSchemBox area = head->title;
    area.left = head->reach.left < area.left ? head->reach.left : area.left;
    return area;
}

/* The heading is above and to the left of the block, and no other heading is
 * between them. heads are the blocks with a heading. */
static bool sees(const CpBlocks *b, const size_t *heads, size_t head_count,
                 size_t head, size_t block) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSchemBox area = heading_area(&b->blocks[head]);
    const CpSchemBox *box = &b->blocks[block].box;
    if (area.bottom > box->top
        || area.left >= box->left + (int64_t)CP_BLOCK_GAP) {
        return false;
    }
    const CpSchemBox both = cp_block_joined(&area, box);
    size_t i = 0U;
    while (i < head_count
           && (heads[i] == head
               || !within(&both, &b->blocks[heads[i]].title, 0))) {
        i++;
    }
    return (bool)(i == head_count);
}

/* The heading of a block is in the lowest row of headings above it. In this
 * row, it is the last one from the left that is not to the right of the block.
 * Headings with a small difference of height are in one row. */
static int heading_of(const CpBlocks *b, const size_t *heads,
                      size_t head_count, size_t block) // NOLINT(bugprone-easily-swappable-parameters)
{
    int lowest = CP_SCHEM_NONE;
    for (size_t i = 0U; i < head_count; ++i) {
        if ((lowest == CP_SCHEM_NONE || b->blocks[heads[i]].title.top
                 > b->blocks[lowest].title.top)
            && sees(b, heads, head_count, heads[i], block)) {
            lowest = (int)heads[i];
        }
    }
    int best = lowest;
    for (size_t i = 0U; i < head_count && best != CP_SCHEM_NONE; ++i) {
        const CpBlock *head = &b->blocks[heads[i]];
        if (head->title.top + (int64_t)CP_BLOCK_HEADING
                > b->blocks[lowest].title.top
            && heading_area(head).left > heading_area(&b->blocks[best]).left
            && sees(b, heads, head_count, heads[i], block)) {
            best = (int)heads[i];
        }
    }
    return best;
}

/* Put each block that is near this one in a group, and add it to the queue.
 * Return the new end of the queue. */
static size_t add_near(CpBlocks *b, const size_t *heads, size_t head_count, // NOLINT(bugprone-easily-swappable-parameters)
                       size_t from, size_t end)
{
    for (size_t i = 0U; i < b->block_count; ++i) {
        CpBlock *block = &b->blocks[i];
        if (block->locked || block->group != CP_SCHEM_NONE
            || !within(&b->blocks[from].reach, &block->reach, CP_BLOCK_NEAR)) {
            continue;
        }
        block->group = heading_of(b, heads, head_count, i);
        if (block->group != CP_SCHEM_NONE) {
            b->order[end] = i;
            end++;
        }
    }
    return end;
}

/* Start at the blocks directly below a heading. Each block that is near a block
 * of a group is also in a group. The queue is in the list of the order, which
 * is not in use yet. It has each block at most one time. */
static void grow_groups(CpBlocks *b, const size_t *heads, size_t head_count)
{
    size_t end = head_count;
    for (size_t i = 0U; i < head_count; ++i) {
        b->order[i] = heads[i];
    }
    for (size_t at = 0U; at < end; ++at) {
        end = add_near(b, heads, head_count, b->order[at], end);
    }
}

static bool find_groups(CpBlocks *b)
{
    size_t heads[CP_BLOCK_MAX_HEADINGS] = {0U};
    size_t count = 0U;
    if (find_titles(b) > (size_t)CP_BLOCK_MAX_HEADINGS) {
        return cp_move_refuse(b->error, "limit_exceeded", b->file->name,
            "The sheet has more headings than the budget of the layout change.");
    }
    for (size_t i = 0U; i < b->block_count; ++i) {
        if (b->blocks[i].titled) {
            heads[count] = i;
            count++;
        }
    }
    grow_groups(b, heads, count);
    return true;
}

/* Order */

static bool own_order(const CpBlocks *b, size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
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

/* The blocks without a heading come first, so they do not get below the heading
 * of a group. A group is at the place of the block directly below its heading,
 * and that block stays first. So a note above one part does not go to another
 * part. */
static bool comes_before(const CpBlocks *b, size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpBlock *one = &b->blocks[left];
    const CpBlock *two = &b->blocks[right];
    if (one->group == two->group) {
        return one->titled != two->titled ? one->titled
                                          : own_order(b, left, right);
    }
    if (one->group == CP_SCHEM_NONE || two->group == CP_SCHEM_NONE) {
        return (bool)(one->group == CP_SCHEM_NONE);
    }
    return own_order(b, (size_t)one->group, (size_t)two->group);
}

static void move_to(CpBlocks *b, size_t from, size_t to) // NOLINT(bugprone-easily-swappable-parameters)
{
    const size_t item = b->order[from];
    for (size_t i = from; i > to; --i) {
        b->order[i] = b->order[i - 1U];
    }
    b->order[to] = item;
}

/* Put the blocks that are equal to the one at this position next to it. Return
 * the position after the last of them. */
static size_t pull_equal(CpBlocks *b, size_t at)
{
    const CpBlock *first = &b->blocks[b->order[at]];
    size_t end = at + 1U;
    for (size_t i = end; i < b->order_count; ++i) {
        if (cp_block_equal(first, &b->blocks[b->order[i]])) {
            move_to(b, i, end);
            end++;
        }
    }
    return end;
}

static void order_blocks(CpBlocks *b)
{
    b->order_count = 0U;
    for (size_t i = 0U; i < b->block_count; ++i) {
        if (b->blocks[i].locked) {
            continue;
        }
        size_t at = b->order_count;
        b->order[at] = i;
        b->order_count++;
        while (at > 0U && comes_before(b, i, b->order[at - 1U])) {
            at--;
        }
        move_to(b, b->order_count - 1U, at);
    }
    size_t next = 0U;
    while (next < b->order_count) {
        next = pull_equal(b, next);
    }
}

bool cp_block_equal(const CpBlock *one, const CpBlock *two)
{
    return (bool)(one->role == two->role && one->group == two->group
                  && one->signature == two->signature);
}

bool cp_blocks_group(CpBlocks *b)
{
    if (b == NULL) {
        return false;
    }
    const size_t instance = instance_of(b);
    if (instance >= b->project->instance_count) {
        return false;
    }
    find_supplies(b, instance);
    for (size_t i = 0U; i < b->block_count; ++i) {
        describe(b, instance, &b->blocks[i]);
    }
    cp_blocks_measure(b);
    if (!find_groups(b)) {
        return false;
    }
    order_blocks(b);
    return true;
}
