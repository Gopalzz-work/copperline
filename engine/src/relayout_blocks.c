#include "relayout_blocks.h"
#include "text.h"

/* The areas of the elements and the blocks. The areas have the same measures
 * as the layout check of a new drawing. */

enum {
    CHARACTER = 1300000,
    LINE_HEIGHT = 2070000,
    TEXT_ABOVE = 2032000,
    HALF_TEXT = 952500,
    HALF_GLOBAL = 1270000,
    TEXT_SIZE = 1270000,
    PIN_TEXT = 1524000,
    PIN_HALF = 254000,
    HALF_MARK = 635000
};

static const CpSchemBox no_box = {1, 1, 0, 0};

int64_t cp_block_rest(int64_t value, int64_t step) // NOLINT(bugprone-easily-swappable-parameters)
{
    const int64_t part = value % step;
    return part < 0 ? part + step : part;
}

CpSchemBox cp_block_joined(const CpSchemBox *a, const CpSchemBox *b)
{
    if (a->left > a->right || b->left > b->right) {
        return a->left > a->right ? *b : *a;
    }
    const CpSchemBox box = {a->left < b->left ? a->left : b->left,
        a->top < b->top ? a->top : b->top,
        a->right > b->right ? a->right : b->right,
        a->bottom > b->bottom ? a->bottom : b->bottom};
    return box;
}

static CpSchemBox moved(const CpSchemBox *box, const CpMovePoint *by)
{
    const CpSchemBox out = {box->left + by->x, box->top + by->y,
                            box->right + by->x, box->bottom + by->y};
    return out;
}

static CpSchemBox around(const CpMovePoint *at, int64_t half)
{
    const CpSchemBox box = {at->x - half, at->y - half, at->x + half,
                            at->y + half};
    return box;
}

static CpSchemBox wire_box(const CpMoveElement *e)
{
    const CpMovePoint a = {e->at[0].x + e->shift[0].x,
                           e->at[0].y + e->shift[0].y};
    const CpMovePoint b = {e->at[1].x + e->shift[1].x,
                           e->at[1].y + e->shift[1].y};
    const CpSchemBox left = around(&a, 0);
    const CpSchemBox right = around(&b, 0);
    return cp_block_joined(&left, &right);
}

CpSchemBox cp_block_area_box(const CpBlocks *b, const CpBlockArea *area)
{
    const CpMoveElement *e = &b->map->elements[area->element];
    return area->kind == CP_AREA_WIRE ? wire_box(e)
                                      : moved(&area->box, &e->shift[0]);
}

/* Only the second end of a wire has its own shift. */
CpMovePoint cp_block_point(const CpBlocks *b, size_t index)
{
    const CpBlockPoint *p = &b->points[index];
    const CpMoveElement *e = &b->map->elements[p->element];
    const bool first = (bool)(e->kind != CP_MOVE_WIRE
        || (p->at.x == e->at[0].x && p->at.y == e->at[0].y));
    const CpMovePoint *shift = &e->shift[first ? 0U : 1U];
    const CpMovePoint at = {p->at.x + shift->x, p->at.y + shift->y};
    return at;
}

CpSchemBox cp_block_core_box(const CpBlocks *b, size_t element)
{
    const CpMoveElement *e = &b->map->elements[element];
    return e->kind == CP_MOVE_WIRE ? wire_box(e)
                                   : moved(&b->core[element], &e->shift[0]);
}

const char *cp_block_name(const CpBlocks *b, size_t element)
{
    const CpMoveElement *e = &b->map->elements[element];
    const CpReadProject *p = b->project;
    if (e->kind == CP_MOVE_SYMBOL) {
        const CpReadSymbol *s = &p->symbols[b->file->symbols.start + e->order];
        return s->uses.count > 0U ? p->uses[s->uses.start].reference : s->id;
    }
    if (e->kind == CP_MOVE_SHEET) {
        return p->children[b->file->children.start + e->order].name;
    }
    if (e->kind == CP_MOVE_LABEL) {
        return p->points[b->file->points.start + e->order].name;
    }
    return e->uuid[0] == '\0' ? b->file->name : e->uuid;
}

/* The fields of a symbol or a child sheet move only together with it, so their
 * place on it is the choice of the author. A common edge is not an overlap. */
bool cp_block_overlap(const CpBlocks *b, const CpBlockArea *left,
                      const CpBlockArea *right)
{
    if (left->element == right->element || left->kind == CP_AREA_MARK
        || right->kind == CP_AREA_MARK
        || (left->kind == CP_AREA_WIRE && right->kind == CP_AREA_WIRE)) {
        return false;
    }
    const CpSchemBox one = cp_block_area_box(b, left);
    const CpSchemBox two = cp_block_area_box(b, right);
    return (bool)(one.left < two.right && two.left < one.right
                  && one.top < two.bottom && two.top < one.bottom);
}

bool cp_block_covered(const CpBlocks *b, size_t element, size_t other) // NOLINT(bugprone-easily-swappable-parameters)
{
    static const char message[] =
        "A symbol, a field, a label, a wire or a text covers another element, and more space in a wire cannot separate them.";
    char subject[CP_NAME_CAP * 3];
    CpText text;
    cp_text_init(&text, subject, sizeof subject);
    cp_text_add(&text, cp_block_name(b, element));
    cp_text_add(&text, ", ");
    cp_text_add(&text, cp_block_name(b, other));
    return cp_move_refuse(b->error, "layout_overlap", subject, message);
}

static bool full(const CpBlocks *b)
{
    return cp_move_refuse(b->error, "limit_exceeded", b->file->name,
        "The sheet exceeds a documented budget of the layout change.");
}

static bool add_area(CpBlocks *b, const CpSchemBox *box, size_t element,
                     CpBlockAreaKind kind)
{
    if (b->area_count >= (size_t)CP_BLOCK_MAX_AREAS) {
        return full(b);
    }
    const CpBlockArea area = {*box, element, kind};
    b->areas[b->area_count] = area;
    b->area_count++;
    return true;
}

/* Areas of a text */

/* The box of a text that goes up. KiCad shows a text with 180 degrees as one
 * with 0 degrees, and one with 270 degrees as one with 90 degrees. */
static CpSchemBox turned(const CpSchemBox *box, unsigned angle)
{
    const CpSchemBox up = {box->top, -box->right, box->bottom, -box->left};
    return angle % 180U == 0U ? *box : up;
}

/* KiCad 10 takes the direction of a label from its justification, and only the
 * axis from its angle: 180 degrees with left goes to the right. */
static CpSchemBox label_box(const CpMoveText *t, size_t columns)
{
    const bool net = (bool)(t->kind == CP_MOVE_NET_LABEL);
    const int64_t scale = t->size / 1270;
    const int64_t extra = net ? 1 : t->kind == CP_MOVE_PORT ? 3 : 4;
    const int64_t half = t->kind == CP_MOVE_PORT ? HALF_TEXT : HALF_GLOBAL;
    const int64_t above = net || t->vertical > 0 ? (int64_t)TEXT_ABOVE : half;
    const int64_t length =
        ((int64_t)columns + extra) * CHARACTER / 1000 * scale;
    const int64_t left = t->horizontal < 0 ? 0
        : t->horizontal == 0 ? -length / 2 : -length;
    const CpSchemBox box = {left, -above / 1000 * scale, left + length,
                            net ? 0 : half / 1000 * scale};
    return turned(&box, t->angle);
}

/* A field or a free text. The place is a corner, an edge or the middle. */
static CpSchemBox field_box(const CpMoveText *t, size_t columns)
{
    const int64_t scale = t->size / 1270;
    const int64_t width = (int64_t)columns * CHARACTER / 1000 * scale;
    const int64_t height = t->lines == 1U && t->kind != CP_MOVE_NOTE
        ? 2 * (int64_t)HALF_TEXT / 1000 * scale
        : (int64_t)t->lines * LINE_HEIGHT / 1000 * scale;
    const int64_t left = t->horizontal < 0 ? 0
        : t->horizontal == 0 ? -width / 2 : -width;
    const int64_t top = t->vertical < 0 ? 0
        : t->vertical == 0 ? -height / 2 : -height;
    const CpSchemBox box = {left, top, left + width, top + height};
    return turned(&box, t->angle);
}

/* The reference of a symbol can have another length in another instance of the
 * sheet. A symbol with more than one unit also shows the letter of the unit. */
static size_t reference_columns(const CpBlocks *b, const CpMoveText *t)
{
    const CpReadProject *p = b->project;
    const CpReadSymbol *s = &p->symbols[b->file->symbols.start
        + b->map->elements[t->element].order];
    const CpReadRange pins = p->definitions[s->definition].pins;
    size_t most = t->columns;
    for (size_t i = 0U; i < s->uses.count; ++i) {
        size_t length = 0U;
        while (p->uses[s->uses.start + i].reference[length] != '\0') {
            length++;
        }
        most = length > most ? length : most;
    }
    for (size_t i = 0U; i < pins.count; ++i) {
        if (p->pins[pins.start + i].unit > 1U) {
            return most + 1U;
        }
    }
    return most;
}

static CpSchemBox text_box(const CpBlocks *b, const CpMoveText *t)
{
    const bool reference = (bool)(t->kind == CP_MOVE_REFERENCE
        && b->map->elements[t->element].kind == CP_MOVE_SYMBOL);
    const size_t columns = reference ? reference_columns(b, t) : t->columns;
    const bool label = (bool)(t->kind == CP_MOVE_NET_LABEL
        || t->kind == CP_MOVE_PORT || t->kind == CP_MOVE_GLOBAL);
    const CpSchemBox box = label ? label_box(t, columns)
                                 : field_box(t, columns);
    return moved(&box, &t->at);
}

/* Bodies and pins */

static const CpReadSymbol *symbol_of(const CpBlocks *b, size_t element)
{
    return &b->project->symbols[b->file->symbols.start
        + b->map->elements[element].order];
}

static CpSchemBox body_box(const CpBlocks *b, size_t element)
{
    const CpMoveElement *e = &b->map->elements[element];
    if (e->kind == CP_MOVE_SHEET) {
        const CpSchemBox frame = {e->at[0].x, e->at[0].y,
            e->at[0].x + e->size.x, e->at[0].y + e->size.y};
        return frame;
    }
    const CpReadSymbol *s = symbol_of(b, element);
    const CpMoveBodies *bodies =
        &b->map->bodies[s->definition - b->file->definitions.start];
    const CpSchemBox box = cp_block_joined(&bodies->units[0],
        s->unit <= (unsigned)CP_CIRCUIT_MAX_UNITS ? &bodies->units[s->unit]
                                                  : &no_box);
    return box.left > box.right ? box : moved(&box, &e->at[0]);
}

/* The line of a pin from its end to the body, with the space of its number. */
static CpSchemBox stem(const CpSchemBox *body, const CpMovePoint *at)
{
    if (at->x < body->left || at->x > body->right) {
        const bool left = (bool)(at->x < body->left);
        const CpSchemBox flat = {left ? at->x : body->right, at->y - PIN_TEXT,
                                 left ? body->left : at->x, at->y + PIN_HALF};
        return flat;
    }
    const bool above = (bool)(at->y < body->top);
    if (!above && at->y <= body->bottom) {
        return no_box;
    }
    const CpSchemBox steep = {at->x - PIN_TEXT, above ? at->y : body->bottom,
                              at->x + PIN_HALF, above ? body->top : at->y};
    return steep;
}

static bool add_point(CpBlocks *b, const CpMovePoint *at, size_t element)
{
    if (b->point_count >= (size_t)CP_BLOCK_MAX_POINTS) {
        return full(b);
    }
    const CpBlockPoint point = {*at, element};
    b->points[b->point_count] = point;
    b->point_count++;
    return true;
}

typedef bool (*UsePin)(CpBlocks *b, size_t element, const CpReadPin *pin,
                       const CpMovePoint *at);

/* Call use for each connected pin of a symbol. */
static bool each_pin(CpBlocks *b, size_t element, UsePin use)
{
    const CpReadSymbol *s = symbol_of(b, element);
    const CpReadRange pins = b->project->definitions[s->definition].pins;
    for (size_t i = 0U; i < pins.count; ++i) {
        const CpReadPin *pin = &b->project->pins[pins.start + i];
        const CpMovePoint at = {s->x + pin->x, s->y - pin->y};
        if (cp_read_pin_used(pin, s->unit) && !use(b, element, pin, &at)) {
            return false;
        }
    }
    return true;
}

static bool pin_contact(CpBlocks *b, size_t element, const CpReadPin *pin,
                        const CpMovePoint *at)
{
    const CpSchemBox end = around(at, 0);
    (void)pin;
    b->core[element] = cp_block_joined(&b->core[element], &end);
    return add_point(b, at, element);
}

static bool pin_area(CpBlocks *b, size_t element, const CpReadPin *pin,
                     const CpMovePoint *at)
{
    const CpSchemBox body = body_box(b, element);
    const CpSchemBox line = body.left > body.right || pin->hidden
        ? no_box : stem(&body, at);
    return (bool)(line.left > line.right
                  || add_area(b, &line, element, CP_AREA_PIN));
}

/* Set the rigid part of an element and its connection points. */
static bool measure(CpBlocks *b, size_t element)
{
    const CpMoveElement *e = &b->map->elements[element];
    const CpSchemBox spot = around(&e->at[0], 0);
    b->core[element] = spot;
    if (e->kind == CP_MOVE_TEXT) {
        return true;
    }
    if (e->kind == CP_MOVE_WIRE) {
        return (bool)(add_point(b, &e->at[0], element)
                      && add_point(b, &e->at[1], element));
    }
    if (e->kind == CP_MOVE_SYMBOL || e->kind == CP_MOVE_SHEET) {
        const CpSchemBox body = body_box(b, element);
        b->core[element] = cp_block_joined(&spot, &body);
    }
    if (e->kind == CP_MOVE_SYMBOL) {
        return each_pin(b, element, pin_contact);
    }
    if (e->kind != CP_MOVE_SHEET) {
        return add_point(b, &e->at[0], element);
    }
    for (size_t i = 0U; i < e->point_count; ++i) {
        const CpReadPoint *p =
            &b->project->points[b->file->points.start + e->point + i];
        const CpMovePoint at = {p->x, p->y};
        if (!add_point(b, &at, element)) {
            return false;
        }
    }
    return true;
}

static bool add_areas(CpBlocks *b, size_t element)
{
    const CpMoveElement *e = &b->map->elements[element];
    if (e->kind == CP_MOVE_WIRE) {
        const CpSchemBox line = wire_box(e);
        return add_area(b, &line, element, CP_AREA_WIRE);
    }
    if (e->kind == CP_MOVE_JUNCTION || e->kind == CP_MOVE_NO_CONNECT) {
        const CpSchemBox mark = around(&e->at[0], HALF_MARK);
        return add_area(b, &mark, element, CP_AREA_MARK);
    }
    if (e->kind != CP_MOVE_SYMBOL && e->kind != CP_MOVE_SHEET) {
        return true;
    }
    const CpSchemBox body = body_box(b, element);
    return (bool)((body.left > body.right
                   || add_area(b, &body, element, CP_AREA_BODY))
                  && (e->kind == CP_MOVE_SHEET
                      || each_pin(b, element, pin_area)));
}

/* Contacts */

static size_t root_of(CpBlocks *b, size_t element)
{
    size_t at = element;
    while (b->parent[at] != at) {
        b->parent[at] = b->parent[b->parent[at]];
        at = b->parent[at];
    }
    return at;
}

/* The first element of a block in the file is its root. */
static void join(CpBlocks *b, size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const size_t one = root_of(b, left);
    const size_t two = root_of(b, right);
    b->parent[one > two ? one : two] = one < two ? one : two;
}

static bool on_wire(const CpMoveElement *wire, const CpMovePoint *at)
{
    const CpSchemBox box = wire_box(wire);
    return (bool)(at->x >= box.left && at->x <= box.right && at->y >= box.top
                  && at->y <= box.bottom);
}

/* Join the element of a point with each earlier point at the same place. */
static void join_point(CpBlocks *b, size_t index)
{
    const CpBlockPoint *p = &b->points[index];
    for (size_t k = 0U; k < index; ++k) {
        if (b->points[k].at.x == p->at.x && b->points[k].at.y == p->at.y) {
            join(b, p->element, b->points[k].element);
        }
    }
}

static void join_wire(CpBlocks *b, size_t element)
{
    for (size_t k = 0U; k < b->point_count; ++k) {
        if (on_wire(&b->map->elements[element], &b->points[k].at)) {
            join(b, element, b->points[k].element);
        }
    }
}

/* Two elements touch when a connection point of one is a connection point of
 * the other or is on its wire. Two wires that only cross do not touch. */
static void join_contacts(CpBlocks *b)
{
    for (size_t i = 0U; i < b->point_count; ++i) {
        join_point(b, i);
    }
    for (size_t i = 0U; i < b->map->element_count; ++i) {
        if (b->map->elements[i].kind == CP_MOVE_WIRE) {
            join_wire(b, i);
        }
    }
}

/* Blocks */

static bool same_place(const CpMoveElement *e, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(e->at[0].x == x && e->at[0].y == y);
}

/* The map and the reader have the same element at this index. */
static bool same_element(const CpBlocks *b, const CpMoveElement *e)
{
    const CpReadProject *p = b->project;
    if (e->kind == CP_MOVE_TEXT || e->kind == CP_MOVE_SHEET) {
        return true;
    }
    if (e->kind == CP_MOVE_SYMBOL) {
        const CpReadSymbol *s = &p->symbols[b->file->symbols.start + e->order];
        return same_place(e, s->x, s->y);
    }
    if (e->kind == CP_MOVE_WIRE) {
        const CpReadWire *w = &p->wires[b->file->wires.start + e->order];
        return (bool)(same_place(e, w->x1, w->y1) && e->at[1].x == w->x2
                      && e->at[1].y == w->y2);
    }
    const CpReadPoint *point = &p->points[b->file->points.start + e->order];
    return same_place(e, point->x, point->y);
}

static bool same_sheet(const CpBlocks *b)
{
    const CpMoveMap *map = b->map;
    const CpReadSheet *file = b->file;
    bool same = (bool)(map->symbol_count == file->symbols.count
        && map->sheet_count == file->children.count
        && map->wire_count == file->wires.count
        && map->point_count == file->points.count
        && map->definition_count == file->definitions.count);
    for (size_t i = 0U; i < map->element_count && same; ++i) {
        same = same_element(b, &map->elements[i]);
    }
    return (bool)(same || cp_move_refuse(b->error, "source_changed", file->name,
        "The sheet changed while it was read."));
}

/* Number the blocks in the order of their first element. */
static void number_blocks(CpBlocks *b)
{
    b->block_count = 0U;
    for (size_t i = 0U; i < b->map->element_count; ++i) {
        b->block[i] = CP_SCHEM_NONE;
        b->heading[i] = false;
        if (b->map->elements[i].kind == CP_MOVE_TEXT) {
            continue;
        }
        const size_t root = root_of(b, i);
        if (root == i) {
            cp_zero_bytes(&b->blocks[b->block_count], sizeof b->blocks[0]);
            b->block[i] = (int)b->block_count;
            b->block_count++;
        }
        b->block[i] = b->block[root];
        b->blocks[b->block[i]].count++;
    }
    size_t next = 0U;
    for (size_t i = 0U; i < b->block_count; ++i) {
        b->blocks[i].first = next;
        next += b->blocks[i].count;
        b->blocks[i].count = 0U;
    }
    for (size_t i = 0U; i < b->map->element_count; ++i) {
        if (b->block[i] != CP_SCHEM_NONE) {
            CpBlock *block = &b->blocks[b->block[i]];
            b->member[block->first + block->count] = i;
            block->count++;
        }
    }
}

/* The texts of the map are in the order of the elements. */
static bool add_texts(CpBlocks *b, size_t element)
{
    size_t low = 0U;
    size_t high = b->map->text_count;
    while (low < high) {
        const size_t middle = low + (high - low) / 2U;
        if (b->map->texts[middle].element < element) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    for (size_t i = low; i < b->map->text_count
                         && b->map->texts[i].element == element; ++i) {
        const CpSchemBox box = text_box(b, &b->map->texts[i]);
        if (!add_area(b, &box, element, CP_AREA_TEXT)) {
            return false;
        }
    }
    return true;
}

static void set_box(const CpBlocks *b, CpBlock *block)
{
    block->box = no_box;
    for (size_t i = 0U; i < block->area_count; ++i) {
        const CpSchemBox area =
            cp_block_area_box(b, &b->areas[block->area_first + i]);
        block->box = cp_block_joined(&block->box, &area);
    }
    for (size_t i = 0U; i < block->count; ++i) {
        const CpSchemBox core =
            cp_block_core_box(b, b->member[block->first + i]);
        block->box = cp_block_joined(&block->box, &core);
    }
}

static bool collect_block(CpBlocks *b, CpBlock *block)
{
    block->area_first = b->area_count;
    for (size_t k = 0U; k < block->count; ++k) {
        const size_t element = b->member[block->first + k];
        if (!add_areas(b, element) || !add_texts(b, element)) {
            return false;
        }
    }
    block->area_count = b->area_count - block->area_first;
    set_box(b, block);
    return true;
}

/* The areas of a block are one range. The areas of the free texts come last. */
static bool collect_areas(CpBlocks *b)
{
    b->area_count = 0U;
    for (size_t i = 0U; i < b->block_count; ++i) {
        if (!collect_block(b, &b->blocks[i])) {
            return false;
        }
    }
    for (size_t i = 0U; i < b->map->element_count; ++i) {
        if (b->map->elements[i].kind == CP_MOVE_TEXT && !add_texts(b, i)) {
            return false;
        }
    }
    return true;
}

static int64_t distance(int64_t a, int64_t b)
{
    return a > b ? a - b : b - a;
}

/* The distance from the left lower corner of a text to the upper edge of a block
 * below it, or a negative value when the text is not directly above. The space
 * above the block for the longest text of the equal blocks belongs to the
 * block. A text that starts above the block has no distance to the side. */
static int64_t heading_distance(const CpSchemBox *text, const CpBlock *block)
{
    const CpSchemBox *box = &block->box;
    const bool above = (bool)(text->left < box->right
        && box->left < text->right && box->top >= text->bottom
        && block->reach.top - text->bottom < (int64_t)CP_BLOCK_HEADING);
    const int64_t side = box->left - text->left;
    return above ? distance(block->reach.top, text->bottom)
                       + (side > 0 ? side : 0)
                 : -1;
}

static void find_heading(CpBlocks *b, const CpBlockArea *area)
{
    int64_t best = INT64_MAX;
    for (size_t k = 0U; k < b->block_count; ++k) {
        const int64_t space = heading_distance(&area->box, &b->blocks[k]);
        if (space >= 0 && space < best) {
            best = space;
            b->block[area->element] = (int)k;
            b->heading[area->element] = true;
        }
    }
}

/* A text directly above a block is its heading and moves with it. */
static void find_headings(CpBlocks *b)
{
    for (size_t i = 0U; i < b->area_count; ++i) {
        if (b->map->elements[b->areas[i].element].kind == CP_MOVE_TEXT) {
            find_heading(b, &b->areas[i]);
        }
    }
}

bool cp_blocks_find(CpBlocks *b)
{
    if (b == NULL || b->project == NULL || b->file == NULL || b->map == NULL
        || b->error == NULL || !same_sheet(b)) {
        return false;
    }
    b->point_count = 0U;
    b->steps = 0U;
    for (size_t i = 0U; i < b->map->element_count; ++i) {
        b->parent[i] = i;
        if (!measure(b, i)) {
            return false;
        }
    }
    join_contacts(b);
    number_blocks(b);
    if (!collect_areas(b)) {
        return false;
    }
    cp_blocks_measure(b);
    find_headings(b);
    return true;
}

bool cp_blocks_lock(CpBlocks *b, const char *uuid)
{
    if (b == NULL || uuid == NULL) {
        return false;
    }
    size_t i = 0U;
    while (i < b->map->element_count
           && !cp_text_is(b->map->elements[i].uuid, uuid)) {
        i++;
    }
    if (i == b->map->element_count) {
        return cp_move_refuse(b->error, "unknown_lock", uuid,
            "No element of the sheet has this identifier.");
    }
    for (size_t k = i + 1U; k < b->map->element_count; ++k) {
        if (cp_text_is(b->map->elements[k].uuid, uuid)) {
            return cp_move_refuse(b->error, "repeated_lock", uuid,
                "Two elements of the sheet have this identifier.");
        }
    }
    if (b->block[i] != CP_SCHEM_NONE) {
        b->blocks[b->block[i]].locked = true;
    }
    return true;
}

/* Space in a block */

typedef struct {
    int64_t low;
    int64_t high;
} Span;

static Span along(const CpSchemBox *box, bool flat)
{
    const Span span = {flat ? box->left : box->top,
                       flat ? box->right : box->bottom};
    return span;
}

/* The next line of an element of the block after this position. */
static int64_t next_line(const CpBlocks *b, const CpBlock *block, bool flat,
                         const Span *range)
{
    int64_t next = range->high;
    for (size_t i = 0U; i < block->count; ++i) {
        const CpSchemBox box =
            cp_block_core_box(b, b->member[block->first + i]);
        const Span line = along(&box, flat);
        if (line.low > range->low && line.low < next) {
            next = line.low;
        }
        if (line.high > range->low && line.high < next) {
            next = line.high;
        }
    }
    return next;
}

/* No symbol and no child sheet is in this interval. */
static bool is_free(const CpBlocks *b, const CpBlock *block, bool flat,
                    const Span *gap)
{
    for (size_t i = 0U; i < block->count; ++i) {
        const size_t element = b->member[block->first + i];
        const CpSchemBox box = cp_block_core_box(b, element);
        const Span line = along(&box, flat);
        if (b->map->elements[element].kind != CP_MOVE_WIRE
            && line.low < gap->high && line.high > gap->low) {
            return false;
        }
    }
    return true;
}

/* The shortest free interval in the range. */
static bool shortest_gap(const CpBlocks *b, const CpBlock *block, bool flat,
                         const Span *range, Span *out)
{
    bool found = false;
    Span rest = *range;
    for (size_t i = 0U; i <= 2U * block->count && rest.low < rest.high; ++i) {
        const Span gap = {rest.low, next_line(b, block, flat, &rest)};
        if ((!found || gap.high - gap.low < out->high - out->low)
            && is_free(b, block, flat, &gap)) {
            *out = gap;
            found = true;
        }
        rest.low = gap.high;
    }
    return found;
}

/* Move each part of the block from this line on by one grid step. The order of
 * all lines stays, so each contact and each open crossing stays. */
static void widen(CpBlocks *b, CpBlock *block, bool flat, int64_t line)
{
    for (size_t i = 0U; i < block->count; ++i) {
        const size_t element = b->member[block->first + i];
        CpMoveElement *e = &b->map->elements[element];
        const size_t ends = e->kind == CP_MOVE_WIRE ? 2U : 1U;
        const CpSchemBox core = cp_block_core_box(b, element);
        for (size_t k = 0U; k < ends; ++k) {
            int64_t *shift = flat ? &e->shift[k].x : &e->shift[k].y;
            const int64_t place = ends == 1U ? along(&core, flat).low
                : *shift + (flat ? e->at[k].x : e->at[k].y);
            *shift += place >= line ? (int64_t)CP_BLOCK_GRID : 0;
        }
    }
    block->stretched = true;
    b->steps++;
}

/* The way to separate two areas along one axis. range is between their rigid
 * parts, and need is the overlap. */
typedef struct {
    Span range;
    int64_t need;
    bool possible;
} Way;

static Way find_way(const CpBlocks *b, const CpBlock *block,
                    const CpBlockArea *const pair[2], bool flat)
{
    const CpSchemBox cores[2] = {cp_block_core_box(b, pair[0]->element),
                                 cp_block_core_box(b, pair[1]->element)};
    const CpSchemBox boxes[2] = {cp_block_area_box(b, pair[0]),
                                 cp_block_area_box(b, pair[1])};
    const Span one = along(&cores[0], flat);
    const Span two = along(&cores[1], flat);
    const size_t first = one.high <= two.low ? 0U : 1U;
    const Span range = {first == 0U ? one.high : two.high,
                        first == 0U ? two.low : one.low};
    Way way = {range, along(&boxes[first], flat).high
                          - along(&boxes[1U - first], flat).low, false};
    Span gap = {0, 0};
    way.possible = (bool)(range.low < range.high
                          && shortest_gap(b, block, flat, &range, &gap));
    return way;
}

/* Add one step on the axis that needs less space. */
static bool separate(CpBlocks *b, CpBlock *block,
                     const CpBlockArea *const pair[2])
{
    const Way across = find_way(b, block, pair, true);
    const Way down = find_way(b, block, pair, false);
    if ((!across.possible && !down.possible)
        || b->steps >= (size_t)CP_BLOCK_MAX_STEPS) {
        return cp_block_covered(b, pair[0]->element, pair[1]->element);
    }
    const bool flat = (bool)(across.possible
        && (!down.possible || across.need <= down.need));
    Span gap = {0, 0};
    (void)shortest_gap(b, block, flat, flat ? &across.range : &down.range,
                       &gap);
    widen(b, block, flat, gap.high);
    return true;
}

/* Separate this area from each earlier one. */
static bool clear_area(CpBlocks *b, CpBlock *block, size_t index)
{
    const CpBlockArea *area = &b->areas[block->area_first + index];
    size_t k = 0U;
    while (k < index) {
        const CpBlockArea *other = &b->areas[block->area_first + k];
        const CpBlockArea *const pair[2] = {area, other};
        if (!cp_block_overlap(b, area, other)) {
            k++;
        } else if (!separate(b, block, pair)) {
            return false;
        }
    }
    return true;
}

static bool clear_areas(CpBlocks *b, CpBlock *block)
{
    for (size_t i = 0U; i < block->area_count; ++i) {
        if (!clear_area(b, block, i)) {
            return false;
        }
    }
    return true;
}

/* A step can move a text over another element, so look again after a pass with
 * steps. The final check finds what is left. */
static bool space_block(CpBlocks *b, CpBlock *block)
{
    enum { PASSES = 8 };
    size_t before = b->steps + 1U;
    for (size_t pass = 0U; pass < (size_t)PASSES && b->steps != before; ++pass) {
        before = b->steps;
        if (!clear_areas(b, block)) {
            return false;
        }
    }
    set_box(b, block);
    return true;
}

/* The left upper corner of the block moves when its first text moves. Each text
 * of the heading stays above the block at the same distance. */
static void follow_corner(CpBlocks *b, size_t block, const CpSchemBox *before)
{
    const CpSchemBox *box = &b->blocks[block].box;
    for (size_t i = 0U; i < b->area_count; ++i) {
        const size_t element = b->areas[i].element;
        if (!b->heading[element] || (size_t)b->block[element] != block) {
            continue;
        }
        const CpSchemBox text = cp_block_area_box(b, &b->areas[i]);
        CpMovePoint *shift = &b->map->elements[element].shift[0];
        shift->x += text.right <= box->left ? box->left - text.left : 0;
        shift->y += box->top - before->top;
    }
}

bool cp_blocks_space(CpBlocks *b)
{
    if (b == NULL) {
        return false;
    }
    for (size_t i = 0U; i < b->block_count; ++i) {
        const CpSchemBox before = b->blocks[i].box;
        if (b->blocks[i].locked) {
            continue;
        }
        if (!space_block(b, &b->blocks[i])) {
            return false;
        }
        if (before.left != b->blocks[i].box.left
            || before.top != b->blocks[i].box.top) {
            follow_corner(b, i, &before);
        }
    }
    return true;
}
