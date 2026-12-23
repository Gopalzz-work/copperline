#include "schem_arrange.h"

typedef struct {
    const CpArrangePage *page;
    const CpArrangeSection *sections;
    size_t placed;
    /* In rows, top is the upper edge of the row and bottom its lower edge. */
    bool rows;
    int64_t top;
    int64_t bottom;
} Packer;

static int64_t larger(int64_t a, int64_t b)
{
    return a > b ? a : b;
}

/* The smallest multiple of the step that is not below the value. */
static int64_t up(int64_t value)
{
    int64_t steps = value / CP_ARRANGE_STEP;
    return (steps * CP_ARRANGE_STEP < value ? steps + 1 : steps)
        * CP_ARRANGE_STEP;
}

/* Rows of one section */

/* The end of the row that starts at first. A row has blocks that fit next to
 * each other. */
static size_t row_end(const CpArrangePage *page,
                      const CpArrangeSection *section,
                      const CpArrangeBlock *blocks, size_t first)
{
    int64_t width = 0;
    size_t i = first;
    while (i < section->first + section->count) {
        int64_t own = up(blocks[i].box.right - blocks[i].box.left + page->gap);
        if (i > first && width + own > page->region.right - page->region.left) {
            break;
        }
        width += own;
        i++;
    }
    return i;
}

/* Place one row with its upper edge at top, and return its lower edge. The
 * reference lines of its blocks are at one height. */
static int64_t place_row(const CpArrangePage *page, CpArrangeBlock *blocks,
                         size_t first, size_t end, int64_t top) // NOLINT(bugprone-easily-swappable-parameters)
{
    int64_t above = 0;
    for (size_t i = first; i < end; ++i) {
        above = larger(above, blocks[i].reference_y - blocks[i].box.top);
    }
    int64_t left = 0;
    int64_t bottom = top;
    for (size_t i = first; i < end; ++i) {
        CpArrangeBlock *b = &blocks[i];
        b->dx = up(left - b->box.left);
        b->dy = up(top + above - b->reference_y);
        left = b->box.right + b->dx + page->gap;
        bottom = larger(bottom, b->box.bottom + b->dy);
    }
    return bottom;
}

/* Place the blocks relative to the corner of the section. */
static void shape(const CpArrangePage *page, CpArrangeSection *section,
                  CpArrangeBlock *blocks)
{
    int64_t top = section->title_height;
    int64_t right = section->title_width;
    size_t end = section->first + section->count;
    size_t at = section->first;
    while (at < end) {
        size_t next = row_end(page, section, blocks, at);
        int64_t bottom = place_row(page, blocks, at, next, top);
        for (size_t i = at; i < next; ++i) {
            right = larger(right, blocks[i].box.right + blocks[i].dx);
        }
        top = bottom + (next < end ? page->gap : 0);
        at = next;
    }
    const CpSchemBox box = {0, 0, up(right), up(top)};
    section->box = box;
}

/* Place of the section on the page */

static bool overlap(const CpSchemBox *a, const CpSchemBox *b, int64_t gap)
{
    return (bool)(a->left < b->right + gap && b->left < a->right + gap
                  && a->top < b->bottom + gap && b->top < a->bottom + gap);
}

/* The placed sections come after the obstacles. */
static const CpSchemBox *area(const Packer *p, size_t index)
{
    return index < p->page->obstacle_count
        ? &p->page->obstacles[index]
        : &p->sections[index - p->page->obstacle_count].box;
}

/* The index of the first area that is in the way, or the count. */
static size_t blocker(const Packer *p, const CpSchemBox *box)
{
    size_t count = p->page->obstacle_count + p->placed;
    size_t i = 0U;
    while (i < count && !overlap(box, area(p, i), p->page->gap)) {
        i++;
    }
    return i;
}

/* Go to the right past each area that is in the way. Each step goes past one
 * area, so the number of steps is limited. */
static bool fit_row(const Packer *p, CpSchemBox *box)
{
    const int64_t width = box->right - box->left;
    size_t count = p->page->obstacle_count + p->placed;
    for (size_t step = 0U; step <= count; ++step) {
        size_t at = blocker(p, box);
        if (at >= count) {
            return (bool)(box->right <= p->page->region.right);
        }
        box->left = up(area(p, at)->right + p->page->gap);
        box->right = box->left + width;
    }
    return false;
}

/* The next lower start: the first lower edge of an area below this start. */
static int64_t next_top(const Packer *p, int64_t top)
{
    size_t count = p->page->obstacle_count + p->placed;
    int64_t best = p->page->region.bottom;
    for (size_t i = 0U; i < count; ++i) {
        int64_t edge = up(area(p, i)->bottom + p->page->gap);
        best = edge > top && edge < best ? edge : best;
    }
    return best;
}

/* The next start of a section that does not fit at this one. */
static int64_t next_start(const Packer *p, int64_t top)
{
    const int64_t next = next_top(p, top);
    const int64_t row = up(p->bottom + p->page->gap);
    return p->rows && next < row ? row : next;
}

static bool place_section(Packer *p, CpArrangeSection *section)
{
    const int64_t width = section->box.right;
    const int64_t height = section->box.bottom;
    int64_t top = p->top;
    size_t count = p->page->obstacle_count + p->placed;
    for (size_t step = 0U; step <= count
                           && top + height <= p->page->region.bottom; ++step) {
        const int64_t left = up(p->page->region.left);
        CpSchemBox box = {left, top, left + width, top + height};
        if (fit_row(p, &box)) {
            section->box = box;
            p->top = p->rows ? top : p->top;
            p->bottom = larger(p->bottom, box.bottom);
            return true;
        }
        top = next_start(p, top);
    }
    return false;
}

static bool place_all(const CpArrangePage *page, CpArrangeSection *sections,
                      size_t section_count, CpArrangeBlock *blocks, bool rows)
{
    if (page == NULL || sections == NULL || blocks == NULL
        || section_count > (size_t)CP_ARRANGE_MAX_SECTIONS
        || (page->obstacle_count > 0U && page->obstacles == NULL)) {
        return false;
    }
    const int64_t top = up(page->region.top);
    Packer p = {page, sections, 0U, rows, top, top};
    for (size_t i = 0U; i < section_count; ++i) {
        shape(page, &sections[i], blocks);
        if (!place_section(&p, &sections[i])) {
            return false;
        }
        p.placed++;
        for (size_t k = 0U; k < sections[i].count; ++k) {
            CpArrangeBlock *b = &blocks[sections[i].first + k];
            b->dx += sections[i].box.left;
            b->dy += sections[i].box.top;
        }
    }
    return true;
}

bool cp_arrange(const CpArrangePage *page, CpArrangeSection *sections,
                size_t section_count, CpArrangeBlock *blocks)
{
    return place_all(page, sections, section_count, blocks, false);
}

bool cp_arrange_rows(const CpArrangePage *page, CpArrangeSection *sections,
                     size_t section_count, CpArrangeBlock *blocks)
{
    return place_all(page, sections, section_count, blocks, true);
}
