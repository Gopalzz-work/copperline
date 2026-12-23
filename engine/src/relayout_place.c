#include "relayout_blocks.h"
#include "schem_arrange.h"
#include "schem_layout_parts.h"
#include "text.h"

/* The places of the blocks on the page and the final check. */

enum { MAX_OBSTACLES = CP_BLOCK_MAX_AREAS + CP_MOVE_MAX_ELEMENTS + 1 };

typedef struct {
    CpLayout layout;
    CpArrangeBlock blocks[CP_MOVE_MAX_ELEMENTS];
    /* The grid step that a block gets before it moves in full steps. */
    CpMovePoint steps[CP_MOVE_MAX_ELEMENTS];
    CpArrangeSection sections[CP_ARRANGE_MAX_SECTIONS];
    CpSchemBox obstacles[MAX_OBSTACLES];
    size_t obstacle_count;
} Placer;

/* Too large for the stack. One process runs one command. */
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static Placer placer;

/* Page */

static const CpBlock *block_at(const CpBlocks *b, size_t index)
{
    return &b->blocks[b->order[index]];
}

static int64_t larger(int64_t a, int64_t b)
{
    return a > b ? a : b;
}

/* The smallest multiple of the step that is not below the value. */
static int64_t up(int64_t value)
{
    const int64_t step = CP_ARRANGE_STEP;
    const int64_t steps = value / step;
    return (steps * step < value ? steps + 1 : steps) * step;
}

/* The steps that a heading moves up from its place above the block, so that it
 * covers no text of the equal blocks. */
static int64_t heading_lift(const CpBlock *block)
{
    return larger(up(block->title.bottom - block->reach.top), 0);
}

/* A heading that starts to the left of its block needs space there.
 *
 * Load the equal blocks from first, and return the position after them. Each
 * one has the space for the longest texts of all, so repeated channels are in
 * one line and at equal distances. A block that is one grid step beside the
 * full steps of the first one gets this step. */
static size_t load_equal(const CpBlocks *b, Placer *p, size_t first)
{
    const CpBlock *one = block_at(b, first);
    /* With this the block goes to the next full step above the other blocks of
     * the row and not below, so its heading covers none of them. */
    const int64_t higher = one->titled ? (int64_t)CP_ARRANGE_STEP - 1 : 0;
    size_t end = first;
    while (end < b->order_count && cp_block_equal(one, block_at(b, end))) {
        const CpBlock *block = block_at(b, end);
        const CpMovePoint step = {
            cp_block_rest(one->corner.x - block->corner.x, CP_ARRANGE_STEP),
            cp_block_rest(one->corner.y - block->corner.y, CP_ARRANGE_STEP)};
        const CpSchemBox *reach = &block->reach;
        const int64_t left = block->titled && block->title.left < reach->left
            ? block->title.left : reach->left;
        const CpArrangeBlock item = {{left + step.x, reach->top + step.y,
            reach->right + step.x, reach->bottom + step.y}, block->signature,
            reach->top + step.y + higher, 0, 0};
        p->blocks[end] = item;
        p->steps[end] = step;
        end++;
    }
    return end;
}

/* A free text and a locked block do not move. The heading of a locked block
 * also stays. No block gets directly below such a text, because the text is not
 * its heading. */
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
            CpSchemBox *box = &p->obstacles[p->obstacle_count];
            *box = b->areas[i].box;
            box->bottom += (int64_t)CP_BLOCK_HEADING - (int64_t)CP_BLOCK_GAP;
            p->obstacle_count++;
        }
    }
}

/* The blocks below one heading are always one section. The others are in one
 * section for each role, or each block has its own. */
static bool same_section(const CpBlocks *b, size_t index, bool grouped)
{
    if (index == 0U) {
        return false;
    }
    const CpBlock *one = block_at(b, index - 1U);
    const CpBlock *two = block_at(b, index);
    return (bool)(one->group == two->group
        && (two->group != CP_SCHEM_NONE
            || (grouped && one->role == two->role)));
}

/* The heading keeps its place above the block, so the section has the space
 * between them. */
static CpArrangeSection new_section(const CpBlocks *b, const Placer *p,
                                    size_t first)
{
    const CpBlock *block = block_at(b, first);
    CpArrangeSection section = {first, 1U, 0, 0, {0, 0, 0, 0}};
    if (block->titled) {
        section.title_width = block->title.right + p->steps[first].x
            - p->blocks[first].box.left + (int64_t)CP_ARRANGE_STEP;
        section.title_height = block->reach.top - block->title.top
            + heading_lift(block);
    }
    return section;
}

static size_t make_sections(const CpBlocks *b, Placer *p, bool grouped)
{
    size_t count = 0U;
    for (size_t i = 0U; i < b->order_count; ++i) {
        if (same_section(b, i, grouped)) {
            p->sections[count - 1U].count++;
            continue;
        }
        if (count >= (size_t)CP_ARRANGE_MAX_SECTIONS) {
            return 0U;
        }
        p->sections[count] = new_section(b, p, i);
        count++;
    }
    return count;
}

/* Place the sections. With apart, the sections with a heading are in rows below
 * all sections without one. */
static bool arrange_sections(const CpBlocks *b, Placer *p, size_t count,
                             CpArrangePage page, bool apart)
{
    size_t plain = 0U;
    while (plain < count
           && !block_at(b, p->sections[plain].first)->titled) {
        plain++;
    }
    if (!apart) {
        return cp_arrange(&page, p->sections, count, p->blocks);
    }
    if (!cp_arrange(&page, p->sections, plain, p->blocks)) {
        return false;
    }
    for (size_t i = 0U; i < plain; ++i) {
        page.region.top = larger(page.region.top,
                                 p->sections[i].box.bottom + page.gap);
    }
    return cp_arrange_rows(&page, &p->sections[plain], count - plain,
                           p->blocks);
}

/* First the region for the circuit, then the page below its heading, and then
 * the page. In each region, the blocks without a heading are apart and the
 * roles stay together if there is space. */
static bool arrange(const CpBlocks *b, Placer *p)
{
    const CpLayoutFrame *f = &p->layout.frame;
    const CpSchemBox below = {f->page.left, f->body.top, f->page.right,
                              f->page.bottom};
    const CpSchemBox *const regions[] = {&f->body, &below, &f->page};
    for (size_t i = 0U; i < 12U; ++i) {
        const CpArrangePage page = {*regions[i / 4U], CP_BLOCK_GAP,
                                    p->obstacles, p->obstacle_count};
        const size_t count = make_sections(b, p, (bool)(i % 2U == 0U));
        if (count > 0U
            && arrange_sections(b, p, count, page, (bool)(i % 4U < 2U))) {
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

static void shift_element(CpMoveElement *e, const CpMovePoint *by)
{
    for (size_t i = 0U; i < 2U; ++i) {
        e->shift[i].x += by->x;
        e->shift[i].y += by->y;
    }
}

static void apply(CpBlocks *b, const Placer *p, size_t index)
{
    const CpBlock *block = block_at(b, index);
    const CpMovePoint by = {p->blocks[index].dx + p->steps[index].x,
                            p->blocks[index].dy + p->steps[index].y};
    for (size_t k = 0U; k < block->count; ++k) {
        shift_element(&b->map->elements[b->member[block->first + k]], &by);
    }
}

/* Move the heading with the first block of its section. */
static void apply_heading(CpBlocks *b, const Placer *p, size_t first)
{
    const CpBlock *block = block_at(b, first);
    const CpMovePoint by = {p->blocks[first].dx + p->steps[first].x,
                            p->blocks[first].dy + p->steps[first].y
                                - heading_lift(block)};
    for (size_t k = 0U; k < b->map->element_count; ++k) {
        if (b->heading[k] && b->block[k] == block->group) {
            shift_element(&b->map->elements[k], &by);
        }
    }
}

bool cp_blocks_place(CpBlocks *b)
{
    Placer *p = &placer;
    if (b == NULL || !start_page(b, p) || !cp_blocks_group(b)) {
        return false;
    }
    if (b->order_count == 0U) {
        return cp_move_refuse(b->error, "nothing_to_move", b->file->name,
            "The sheet has no block that can move. All blocks are locked, or there is none.");
    }
    size_t next = 0U;
    while (next < b->order_count) {
        next = load_equal(b, p, next);
    }
    load_obstacles(b, p);
    if (!arrange(b, p)) {
        return false;
    }
    for (size_t i = 0U; i < b->order_count; ++i) {
        apply(b, p, i);
    }
    for (size_t i = 0U; i < b->order_count; ++i) {
        if (block_at(b, i)->titled) {
            apply_heading(b, p, i);
        }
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
static size_t arms_at(const CpBlocks *b, const CpMovePoint *at)
{
    size_t count = 0U;
    for (size_t i = 0U; i < b->map->element_count; ++i) {
        const CpSchemBox wire = cp_block_core_box(b, i);
        if (b->map->elements[i].kind != CP_MOVE_WIRE || at->x < wire.left
            || at->x > wire.right || at->y < wire.top || at->y > wire.bottom) {
            continue;
        }
        const bool end = (bool)((at->x == wire.left && at->y == wire.top)
            || (at->x == wire.right && at->y == wire.bottom));
        count += end ? 1U : 2U;
    }
    return count;
}

/* The reader refuses wires that meet without a junction. */
static bool check_junctions(const CpBlocks *b)
{
    for (size_t i = 0U; i < b->map->element_count; ++i) {
        const CpMoveElement *e = &b->map->elements[i];
        const CpMovePoint at = {e->at[0].x + e->shift[0].x,
                                e->at[0].y + e->shift[0].y};
        if (e->kind == CP_MOVE_JUNCTION && arms_at(b, &at) > 3U) {
            return cp_move_refuse(b->error, "layout_crossing",
                cp_block_name(b, i),
                "Four wires meet at one junction. Use two separate T junctions.");
        }
    }
    return true;
}

/* Two wires that cross inside, less than one grid step from the point. */
static bool crosses_near(const CpSchemBox *a, const CpSchemBox *b, // NOLINT(bugprone-easily-swappable-parameters)
                         const CpMovePoint *at)
{
    const CpSchemBox *flat = flat_wire(a) ? a : b;
    const CpSchemBox *steep = flat_wire(a) ? b : a;
    const int64_t step = CP_BLOCK_GRID;
    const int64_t dx = steep->left - at->x;
    const int64_t dy = flat->top - at->y;
    return (bool)(flat_wire(a) != flat_wire(b)
        && flat->left < steep->left && steep->left < flat->right
        && steep->top < flat->top && flat->top < steep->bottom
        && dx < step && -dx < step && dy < step && -dy < step);
}

/* No crossing is near this pin, label, mark or wire end. A label on
 * a crossing connects the two wires, but it looks as if it names one of them. */
static bool clear_point(const CpBlocks *b, const CpMovePoint *at)
{
    CpSchemBox near[CP_BLOCK_MAX_NEAR];
    size_t count = 0U;
    const int64_t step = CP_BLOCK_GRID;
    for (size_t i = 0U; i < b->map->element_count; ++i) {
        const CpSchemBox wire = cp_block_core_box(b, i);
        if (b->map->elements[i].kind != CP_MOVE_WIRE
            || at->x <= wire.left - step || at->x >= wire.right + step
            || at->y <= wire.top - step || at->y >= wire.bottom + step) {
            continue;
        }
        size_t k = 0U;
        while (k < count && !crosses_near(&near[k], &wire, at)) {
            k++;
        }
        if (k < count || count == (size_t)CP_BLOCK_MAX_NEAR) {
            return false;
        }
        near[count] = wire;
        count++;
    }
    return true;
}

static bool check_points(const CpBlocks *b)
{
    for (size_t i = 0U; i < b->point_count; ++i) {
        const size_t element = b->points[i].element;
        const CpMovePoint at = cp_block_point(b, i);
        if (!clear_point(b, &at)) {
            return cp_move_refuse(b->error, "layout_crossing",
                cp_block_name(b, element),
                "Two wires cross within one grid step of a pin, a label or a mark. The connection is not clear.");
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
    return (bool)(check_crossings(b) && check_junctions(b) && check_points(b));
}
