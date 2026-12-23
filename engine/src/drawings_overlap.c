#include "drawings.h"
#include "text.h"

/* Texts that touch each other, a symbol or a wire, and objects outside the free
 * area of the page. The areas are estimates of the KiCad font. */

enum {
    MARGIN = 10000000,
    /* The title block of the default drawing sheet of KiCad. */
    BLOCK_WIDTH = 120000000,
    BLOCK_HEIGHT = 44000000,
    /* A line can touch the edge of a body or of a label outline. */
    EDGE = 300000,
    SMALLEST_TEXT = 1270000,
    MICRO = 1000000
};

typedef struct {
    CpDrawings *drawings;
    const CpRvMap *map;
    size_t file;
    CpSchemBox page;
    CpSchemBox block;
    bool sized;
} Areas;

static CpSchemBox shrink(const CpSchemBox *box)
{
    const CpSchemBox out = {box->left + EDGE, box->top + EDGE,
                            box->right - EDGE, box->bottom - EDGE};
    return out;
}

static void report(const Areas *a, CpRvRule rule, const CpRvItem *item, // NOLINT(bugprone-easily-swappable-parameters)
                   CpRvName object, CpRvName other, const CpSchemBox *box)
{
    const CpRvFinding finding = {rule, a->file, CP_RV_NONE,
        cp_drawings_keep(a->drawings, cp_rv_word(a->map, item->uuid)), object,
        other, (box->left + box->right) / 2, (box->top + box->bottom) / 2,
        true};
    cp_drawings_find(a->drawings, &finding);
}

/* A field has the name of its symbol: "R4 value 10k". */
static CpRvName text_name(CpDrawings *r, const CpRvText *text)
{
    const CpRvItem *item = &r->map.items[text->item];
    const CpRvName object = cp_drawings_object(r, item);
    if (text->kind == CP_RV_OWN_TEXT) {
        return object;
    }
    if (text->kind == CP_RV_FIELD_REFERENCE) {
        return cp_drawings_keep_two(r, "reference ", cp_drawings_word(r, object));
    }
    char value[CP_NAME_CAP];
    CpText out;
    cp_text_init(&out, value, sizeof value);
    cp_text_add(&out, text->kind == CP_RV_FIELD_VALUE ? " value "
                                                      : " field ");
    const char *word = cp_rv_word(&r->map, text->text);
    for (size_t i = 0U; word[i] != '\0' && word[i] != '\n'; ++i) {
        if (i >= 60U && ((unsigned char)word[i] & 0xC0U) != 0x80U) {
            cp_text_add(&out, "...");
            break;
        }
        cp_text_char(&out, word[i]);
    }
    return cp_drawings_keep_two(r, cp_drawings_word(r, object), value);
}

/* The next text from this index that meets the area. */
static size_t next_text(const Areas *a, const CpSchemBox *box, size_t from)
{
    size_t i = from;
    while (i < a->map->text_count
           && !cp_rv_boxes_meet(box, &a->map->texts[i].box)) {
        i++;
    }
    return i;
}

static void check_pairs(const Areas *a)
{
    for (size_t i = 0U; i < a->map->text_count; ++i) {
        const CpRvText *left = &a->map->texts[i];
        for (size_t k = next_text(a, &left->box, i + 1U);
             k < a->map->text_count; k = next_text(a, &left->box, k + 1U)) {
            const CpRvText *right = &a->map->texts[k];
            report(a, CP_RULE_TEXT_OVERLAP, &a->map->items[right->item],
                   text_name(a->drawings, right), text_name(a->drawings, left),
                   &right->box);
        }
    }
}

/* The own fields of a symbol can be in its body, and the pins of a sheet are in
 * the sheet. */
static bool belongs(const Areas *a, const CpRvText *text, size_t item)
{
    const CpRvItem *own = &a->map->items[text->item];
    return (bool)(text->item == item
                  || (own->kind == CP_RV_SHEET_PIN && own->parent == item));
}

static void check_body(const Areas *a, size_t index)
{
    const CpRvItem *item = &a->map->items[index];
    const CpSchemBox body = shrink(&item->box);
    for (size_t k = next_text(a, &body, 0U); k < a->map->text_count;
         k = next_text(a, &body, k + 1U)) {
        const CpRvText *text = &a->map->texts[k];
        if (!belongs(a, text, index)) {
            report(a, CP_RULE_TEXT_ON_BODY, &a->map->items[text->item],
                   text_name(a->drawings, text),
                   cp_drawings_object(a->drawings, item), &text->box);
        }
    }
}

/* A line that only touches the edge of a text is not a finding. */
static void check_wire(const Areas *a, const CpRvItem *wire)
{
    const CpSchemBox line = cp_rv_box_of(wire->x, wire->y, wire->x2,
                                         wire->y2);
    for (size_t k = next_text(a, &line, 0U); k < a->map->text_count;
         k = next_text(a, &line, k + 1U)) {
        const CpRvText *text = &a->map->texts[k];
        const CpSchemBox inner = shrink(&text->box);
        if (cp_rv_boxes_meet(&line, &inner)) {
            report(a, CP_RULE_WIRE_THROUGH_TEXT, &a->map->items[text->item],
                   text_name(a->drawings, text),
                   cp_drawings_object(a->drawings, wire), &text->box);
        }
    }
}

/* The area around a slanted wire is not the wire. It is a finding itself. */
static void check_lines_and_bodies(const Areas *a)
{
    for (size_t i = 0U; i < a->map->item_count; ++i) {
        const CpRvItem *item = &a->map->items[i];
        if (!cp_rv_box_empty(&item->box)) {
            check_body(a, i);
        }
        if ((item->kind == CP_RV_WIRE || item->kind == CP_RV_BUS)
            && (item->x == item->x2 || item->y == item->y2)) {
            check_wire(a, item);
        }
    }
}

static bool outside(const CpSchemBox *page, const CpSchemBox *box)
{
    return (bool)(box->left < page->left || box->top < page->top
                  || box->right > page->right || box->bottom > page->bottom);
}

static void check_place(const Areas *a, const CpRvItem *item, CpRvName object,
                        const CpSchemBox *box)
{
    if (outside(&a->page, box)) {
        report(a, CP_RULE_OFF_PAGE, item, object, 0U, box);
    } else if (cp_rv_boxes_meet(&a->block, box)) {
        report(a, CP_RULE_TITLE_BLOCK, item, object, 0U, box);
    }
}

static bool has_ends(CpRvKind kind)
{
    return (bool)(kind == CP_RV_WIRE || kind == CP_RV_BUS
                  || kind == CP_RV_BUS_ENTRY);
}

/* Without its size, a sheet has no frame, no title block and no print scale. */
static void check_paper(const Areas *a)
{
    if (a->sized) {
        return;
    }
    const CpRvFinding finding = {CP_RULE_PAPER, a->file, CP_RV_NONE, 0U,
        cp_drawings_keep(a->drawings, cp_rv_word(a->map, a->map->paper)), 0U, 0,
        0, false};
    cp_drawings_find(a->drawings, &finding);
}

static void check_page(const Areas *a)
{
    for (size_t i = 0U; i < a->map->item_count && a->sized; ++i) {
        const CpRvItem *item = &a->map->items[i];
        CpSchemBox box = item->box;
        if (has_ends(item->kind) || item->graphic) {
            box = cp_rv_box_of(item->x, item->y, item->x2, item->y2);
        }
        if (!cp_rv_box_empty(&box)) {
            check_place(a, item, cp_drawings_object(a->drawings, item), &box);
        }
    }
    for (size_t i = 0U; i < a->map->text_count && a->sized; ++i) {
        const CpRvText *text = &a->map->texts[i];
        check_place(a, &a->map->items[text->item],
                    text_name(a->drawings, text), &text->box);
    }
}

/* Print size */

/* The scale of the print in parts of 1000000. A print is never larger than the
 * sheet, and the paper can turn. */
static int64_t print_scale(const Areas *a)
{
    int64_t longest = 0;
    int64_t shortest = 0;
    if (!a->sized || !cp_rv_paper(a->drawings->facts.print_paper, &longest,
                                  &shortest)) {
        return MICRO;
    }
    const bool wide = (bool)(a->map->width >= a->map->height);
    const int64_t width = wide ? longest : shortest;
    const int64_t height = wide ? shortest : longest;
    int64_t scale = width * MICRO / a->map->width;
    const int64_t other = height * MICRO / a->map->height;
    scale = other < scale ? other : scale;
    return scale < MICRO ? scale : MICRO;
}

/* Millimetres with two digits. */
static void add_length(CpText *out, int64_t length)
{
    const int64_t part = (length + 5000) / 10000;
    cp_text_uint(out, (unsigned long long)(part / 100));
    cp_text_char(out, '.');
    cp_text_uint(out, (unsigned long long)(part % 100 / 10));
    cp_text_uint(out, (unsigned long long)(part % 10));
    cp_text_add(out, " mm");
}

/* The smallest text of the sheet decides. One finding is enough. */
static void check_print(const Areas *a)
{
    const CpRvText *smallest = NULL;
    for (size_t i = 0U; i < a->map->text_count; ++i) {
        const CpRvText *text = &a->map->texts[i];
        smallest = smallest == NULL || text->size < smallest->size
            ? text : smallest;
    }
    if (smallest == NULL) {
        return;
    }
    const int64_t printed = smallest->size / 1000 * print_scale(a) / 1000;
    if (printed >= SMALLEST_TEXT) {
        return;
    }
    const char *paper = a->drawings->facts.print_paper;
    char size[CP_NAME_CAP];
    CpText out;
    cp_text_init(&out, size, sizeof size);
    add_length(&out, printed);
    cp_text_add(&out, " on ");
    cp_text_add(&out, paper[0] == '\0' ? "the paper of the sheet" : paper);
    report(a, CP_RULE_SMALL_TEXT, &a->map->items[smallest->item],
           text_name(a->drawings, smallest), cp_drawings_keep(a->drawings, size),
           &smallest->box);
}

static void check_colours(const Areas *a)
{
    for (size_t i = 0U; i < a->map->item_count; ++i) {
        const CpRvItem *item = &a->map->items[i];
        const CpSchemBox box = cp_rv_box_of(item->x, item->y, item->x,
                                            item->y);
        if (item->colour) {
            report(a, CP_RULE_COLOUR, item, cp_drawings_object(a->drawings, item),
                   0U, &box);
        }
        if (item->kind == CP_RV_IMAGE) {
            report(a, CP_RULE_IMAGE, item, cp_drawings_object(a->drawings, item),
                   0U, &box);
        }
    }
}

void cp_drawings_overlaps(CpDrawings *drawings, size_t file)
{
    const CpRvMap *map = &drawings->map;
    const CpSchemBox page = {MARGIN, MARGIN, map->width - MARGIN,
                             map->height - MARGIN};
    const CpSchemBox block = {map->width - BLOCK_WIDTH,
        map->height - BLOCK_HEIGHT, map->width, map->height};
    const Areas a = {drawings, map, file, page, block,
                     (bool)(map->width > 2 * (int64_t)MARGIN
                            && map->height > 2 * (int64_t)MARGIN)};
    check_paper(&a);
    check_pairs(&a);
    check_lines_and_bodies(&a);
    check_page(&a);
    check_print(&a);
    check_colours(&a);
}
