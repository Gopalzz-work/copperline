#include "view_label.h"
#include "text.h"
#include "view_text.h"

enum {
    GAP = 2,
    DIRECTIONS = 8,
    RINGS = 4,
    RINGS_NEAR = 2,
    COST_NONE = 1000000,
    COST_RING = 3,
    COST_CORNER = 1,
    COST_LEADER = 2,
    NEAR_RING = 1,
    BUSY_LIMIT = 3,
    /* A part is compared at this number of points in each direction. */
    ANCHOR_POINTS = 16,
    /* A square of a body has the size of the part and then its number. */
    BODY_BITS = 20,
    /* A part that is nearer to a name than this looks like its part. */
    BODY_MARGIN = 2 * CP_VIEW_BODY_SIZE,
    BODY_MAX = (1 << BODY_BITS) - 1
};

/* Many large parts in one place: the later ones are not marked, so they do not
 * get a name that needs a line. */
#define BODY_WORK 100000000U
#define NO_BODY UINT32_MAX

typedef struct {
    int32_t width;
    int32_t height;
} Size;

typedef struct {
    int32_t low;
    int32_t high;
} Range;

/* A place beside an object: one of eight directions, and a distance. */
typedef struct {
    size_t direction;
    int32_t gap;
} Beside;

/* A pixel, for a point of an object. */
typedef struct {
    int32_t x;
    int32_t y;
} Pixel;

/* found is false when all of the object is under other parts. */
typedef struct {
    Pixel at;
    bool found;
} Anchor;

typedef struct {
    CpCanvasRect box;
    Pixel anchor;
    int32_t cost;
    bool inside;
    bool leader;
} Choice;

/* The height of a capital letter for each kind of label. Smaller letters are
 * hard to read, so a label never uses them. */
static int32_t letter_height(CpViewLabelKind kind)
{
    return kind == CP_VIEW_LABEL_PART || kind == CP_VIEW_LABEL_MARK ? 13 : 10;
}

/* The space between the letters and the edge of the label. */
static int32_t padding(CpViewLabelKind kind)
{
    return kind == CP_VIEW_LABEL_PIN ? 2 : 4;
}

/* The nearest value between two limits. */
static int32_t nearest_in(Range range, int32_t value)
{
    if (value < range.low) {
        return range.low;
    }
    return value > range.high ? range.high : value;
}

/* The nearest position inside the largest picture. */
static int32_t on_picture(int32_t value)
{
    const Range range = {0, CP_CANVAS_MAX_SIDE};
    return nearest_in(range, value);
}

static int32_t middle(int32_t low, int32_t high)
{
    return low + ((high - low) / 2);
}

static bool is_empty(CpCanvasRect rect)
{
    return (bool)(rect.left >= rect.right || rect.top >= rect.bottom);
}

static bool contains(CpCanvasRect outer, CpCanvasRect inner)
{
    return (bool)(inner.left >= outer.left && inner.right <= outer.right
                  && inner.top >= outer.top && inner.bottom <= outer.bottom);
}

void cp_view_labels_start(CpViewLabels *labels, CpCanvasRect area)
{
    labels->area.left = on_picture(area.left);
    labels->area.top = on_picture(area.top);
    labels->area.right = on_picture(area.right);
    labels->area.bottom = on_picture(area.bottom);
    labels->covered = 0;
    labels->count = 0U;
    for (size_t i = 0U; i < (size_t)CP_VIEW_LABEL_KINDS; ++i) {
        labels->drawn[i] = 0U;
        labels->missing[i] = 0U;
    }
    for (size_t i = 0U; i < sizeof labels->busy; ++i) {
        labels->busy[i] = 0U;
    }
    for (size_t i = 0U; i < sizeof labels->bodies / sizeof labels->bodies[0]; ++i) {
        labels->bodies[i] = NO_BODY;
    }
    labels->body_work = 0U;
}

/* The squares of the busy table that a box touches. */
static CpCanvasRect squares(CpCanvasRect box)
{
    CpCanvasRect result = {
        on_picture(box.left) / CP_VIEW_BUSY_SIZE,
        on_picture(box.top) / CP_VIEW_BUSY_SIZE,
        (on_picture(box.right) + CP_VIEW_BUSY_SIZE - 1) / CP_VIEW_BUSY_SIZE,
        (on_picture(box.bottom) + CP_VIEW_BUSY_SIZE - 1) / CP_VIEW_BUSY_SIZE
    };
    return result;
}

static size_t square_index(int32_t x, int32_t y)
{
    return ((size_t)y * (size_t)CP_VIEW_BUSY_SIDE) + (size_t)x;
}

void cp_view_labels_avoid(CpViewLabels *labels, CpCanvasRect object)
{
    CpCanvasRect cells = squares(object);
    for (int32_t y = cells.top; y < cells.bottom; ++y) {
        for (int32_t x = cells.left; x < cells.right; ++x) {
            uint8_t *cell = &labels->busy[square_index(x, y)];
            *cell = (uint8_t)(*cell < BUSY_LIMIT ? *cell + 1U : BUSY_LIMIT);
        }
    }
}

/* The number of squares with objects that a box covers. A square with more
 * objects counts more than one time. */
static int32_t busy_cost(const CpViewLabels *labels, CpCanvasRect box)
{
    CpCanvasRect cells = squares(box);
    int32_t sum = 0;
    for (int32_t y = cells.top; y < cells.bottom; ++y) {
        for (int32_t x = cells.left; x < cells.right; ++x) {
            sum += (int32_t)labels->busy[square_index(x, y)];
        }
    }
    return sum;
}

/* The squares of the body table with their middle in a box. A small box has at
 * least one square. */
static CpCanvasRect body_squares(CpCanvasRect box)
{
    const int32_t half = CP_VIEW_BODY_SIZE / 2;
    const Range range = {0, CP_VIEW_BODY_SIDE - 1};
    CpCanvasRect result = {
        nearest_in(range, (on_picture(box.left) + half) / CP_VIEW_BODY_SIZE),
        nearest_in(range, (on_picture(box.top) + half) / CP_VIEW_BODY_SIZE),
        (on_picture(box.right) + half) / CP_VIEW_BODY_SIZE,
        (on_picture(box.bottom) + half) / CP_VIEW_BODY_SIZE
    };
    result.right = result.right > result.left ? result.right : result.left + 1;
    result.bottom = result.bottom > result.top ? result.bottom : result.top + 1;
    return result;
}

static size_t body_index(int32_t column, int32_t row)
{
    return ((size_t)row * (size_t)CP_VIEW_BODY_SIDE) + (size_t)column;
}

static uint32_t body_number(uint32_t body)
{
    return body < (uint32_t)BODY_MAX ? body : (uint32_t)BODY_MAX;
}

/* The smaller number wins, so a small part is on top of a large one. */
void cp_view_labels_body(CpViewLabels *labels, CpCanvasRect box, uint32_t body)
{
    if (is_empty(box) || labels->body_work > (uint64_t)BODY_WORK) {
        return;
    }
    CpCanvasRect cells = body_squares(box);
    int32_t size = (on_picture(box.right) - on_picture(box.left))
        + (on_picture(box.bottom) - on_picture(box.top));
    uint32_t value = ((uint32_t)size << (uint32_t)BODY_BITS) | body_number(body);
    for (int32_t y = cells.top; y < cells.bottom; ++y) {
        for (int32_t x = cells.left; x < cells.right; ++x) {
            uint32_t *cell = &labels->bodies[body_index(x, y)];
            *cell = value < *cell ? value : *cell;
        }
    }
    labels->body_work += (uint64_t)(cells.right - cells.left)
        * (uint64_t)(cells.bottom - cells.top);
}

/* True for the value of a square with another part. */
static bool is_other_body(uint32_t square, const CpViewLabelRequest *request)
{
    return (bool)(square != NO_BODY && (square & (uint32_t)BODY_MAX) != body_number(request->body));
}

/* The number of squares with other parts in a box and its margin. */
static int32_t other_bodies(const CpViewLabels *labels, const CpViewLabelRequest *request,
                            CpCanvasRect box, int32_t margin)
{
    const CpCanvasRect large = {box.left - margin, box.top - margin, box.right + margin,
                                box.bottom + margin};
    CpCanvasRect cells = body_squares(large);
    int32_t sum = 0;
    for (int32_t y = cells.top; y < cells.bottom; ++y) {
        for (int32_t x = cells.left; x < cells.right; ++x) {
            sum += is_other_body(labels->bodies[body_index(x, y)], request) ? 1 : 0;
        }
    }
    return sum;
}

static bool is_other_at(const CpViewLabels *labels, const CpViewLabelRequest *request,
                        Pixel at)
{
    const CpCanvasRect pixel = {at.x, at.y, at.x + 1, at.y + 1};
    CpCanvasRect cells = body_squares(pixel);
    return is_other_body(labels->bodies[body_index(cells.left, cells.top)], request);
}

/* The point of an object where its line starts: its middle, or else the
 * nearest point that is not under another part. */
static Anchor find_anchor(const CpViewLabels *labels, const CpViewLabelRequest *request)
{
    CpCanvasRect target = request->target;
    Anchor anchor = {{middle(target.left, target.right), middle(target.top, target.bottom)}, true};
    const Pixel center = anchor.at;
    int32_t best = INT32_MAX;
    if (request->body == 0U || !is_other_at(labels, request, center)) {
        return anchor;
    }
    anchor.found = false;
    for (int32_t i = 0; i < ANCHOR_POINTS * ANCHOR_POINTS; ++i) {
        int32_t across = (2 * (i % ANCHOR_POINTS)) + 1;
        int32_t down = (2 * (i / ANCHOR_POINTS)) + 1;
        const Pixel at = {
            target.left + (((target.right - target.left) * across) / (2 * ANCHOR_POINTS)),
            target.top + (((target.bottom - target.top) * down) / (2 * ANCHOR_POINTS))
        };
        int32_t x = at.x - center.x;
        int32_t y = at.y - center.y;
        int32_t distance = (x * x) + (y * y);
        if (distance < best && !is_other_at(labels, request, at)) {
            best = distance;
            anchor.at = at;
            anchor.found = true;
        }
    }
    return anchor;
}

/* The end of the line at a label. */
static Pixel leader_end(CpCanvasRect box, Pixel anchor)
{
    const Range across = {box.left, box.right};
    const Range down = {box.top, box.bottom};
    const Pixel end = {nearest_in(across, anchor.x), nearest_in(down, anchor.y)};
    return end;
}

static int64_t side_of(Pixel from, Pixel to, int32_t x, int32_t y)
{
    return ((int64_t)(to.x - from.x) * (y - from.y)) - ((int64_t)(to.y - from.y) * (x - from.x));
}

/* True when a line goes over a box: they have a common area, and the corners of
 * the box are not all on one side of the line. */
static bool line_crosses(Pixel from, Pixel to, CpCanvasRect box)
{
    const int64_t sides[4] = {
        side_of(from, to, box.left, box.top), side_of(from, to, box.right, box.top),
        side_of(from, to, box.right, box.bottom), side_of(from, to, box.left, box.bottom)
    };
    bool left = false;
    bool right = false;
    if ((from.x < box.left && to.x < box.left) || (from.x > box.right && to.x > box.right)
        || (from.y < box.top && to.y < box.top) || (from.y > box.bottom && to.y > box.bottom)) {
        return false;
    }
    for (size_t i = 0U; i < 4U; ++i) {
        left = (bool)(left || sides[i] >= 0);
        right = (bool)(right || sides[i] <= 0);
    }
    return (bool)(left && right);
}

static bool boxes_near(CpCanvasRect a, CpCanvasRect b)
{
    return (bool)(a.left < b.right + GAP && b.left < a.right + GAP
                  && a.top < b.bottom + GAP && b.top < a.bottom + GAP);
}

/* A label must not cover another label, and no line goes under a label of
 * another object. */
static bool is_free(const CpViewLabels *labels, const Choice *choice)
{
    if (!contains(labels->area, choice->box)) {
        return false;
    }
    Pixel end = leader_end(choice->box, choice->anchor);
    for (size_t i = 0U; i < labels->count; ++i) {
        const CpViewLabel *other = &labels->items[i];
        const Pixel other_anchor = {other->anchor_x, other->anchor_y};
        if (boxes_near(choice->box, other->box)
            || (choice->leader && line_crosses(choice->anchor, end, other->box))
            || (other->leader && line_crosses(other_anchor, leader_end(other->box, other_anchor),
                                              choice->box))) {
            return false;
        }
    }
    return true;
}

/* A box at one of the eight sides and corners of the target. */
static CpCanvasRect box_beside(CpCanvasRect target, Size size, Beside place)
{
    static const int8_t across[DIRECTIONS] = {0, 0, 1, -1, 1, -1, 1, -1};
    static const int8_t down[DIRECTIONS] = {-1, 1, 0, 0, -1, -1, 1, 1};
    CpCanvasRect box = {middle(target.left, target.right) - (size.width / 2),
                        middle(target.top, target.bottom) - (size.height / 2), 0, 0};
    if (across[place.direction] > 0) {
        box.left = target.right + place.gap;
    } else if (across[place.direction] < 0) {
        box.left = target.left - place.gap - size.width;
    }
    if (down[place.direction] > 0) {
        box.top = target.bottom + place.gap;
    } else if (down[place.direction] < 0) {
        box.top = target.top - place.gap - size.height;
    }
    box.right = box.left + size.width;
    box.bottom = box.top + size.height;
    return box;
}

static void consider(const CpViewLabels *labels, const Choice *candidate, Choice *best)
{
    if (candidate->cost < best->cost && is_free(labels, candidate)) {
        *best = *candidate;
    }
}

/* The place in the middle of the object, if the label fits there. */
static void consider_inside(const CpViewLabels *labels, const CpViewLabelRequest *request,
                            Size size, Choice *best)
{
    CpCanvasRect target = request->target;
    Choice next = {{0, 0, 0, 0}, {0, 0}, 0, true, false};
    next.box.left = middle(target.left, target.right) - (size.width / 2);
    next.box.top = middle(target.top, target.bottom) - (size.height / 2);
    next.box.right = next.box.left + size.width;
    next.box.bottom = next.box.top + size.height;
    if (!contains(target, next.box)
        || (request->body != 0U && other_bodies(labels, request, next.box, CP_VIEW_BODY_SIZE / 2) > 0)) {
        return;
    }
    /* A pin number that fits in its pad belongs there. */
    next.cost = request->place == CP_VIEW_PLACE_INSIDE
        || request->kind == CP_VIEW_LABEL_PIN ? 0 : busy_cost(labels, next.box);
    consider(labels, &next, best);
}

static Choice find_place(const CpViewLabels *labels, const CpViewLabelRequest *request,
                         Size size)
{
    static const int32_t gaps[RINGS] = {2, 12, 28, 52};
    Choice best = {{0, 0, 0, 0}, {0, 0}, COST_NONE, false, false};
    Anchor anchor = find_anchor(labels, request);
    consider_inside(labels, request, size, &best);
    size_t rings = request->place == CP_VIEW_PLACE_FAR ? (size_t)RINGS : (size_t)RINGS_NEAR;
    rings = request->place == CP_VIEW_PLACE_INSIDE ? 0U : rings;
    for (size_t i = 0U; i < rings * (size_t)DIRECTIONS; ++i) {
        size_t ring = i / (size_t)DIRECTIONS;
        Beside place = {i % (size_t)DIRECTIONS, gaps[ring]};
        Choice next = {box_beside(request->target, size, place), anchor.at, 0, false, true};
        int32_t others = request->body == 0U ? 0
            : other_bodies(labels, request, next.box, BODY_MARGIN);
        next.leader = (bool)(request->body == 0U || others > 0 || ring >= (size_t)NEAR_RING);
        next.cost = busy_cost(labels, next.box) + others + ((int32_t)ring * COST_RING)
            + (place.direction >= 4U ? COST_CORNER : 0) + (next.leader ? COST_LEADER : 0);
        if (anchor.found || !next.leader) {
            consider(labels, &next, &best);
        }
    }
    return best;
}

/* The start of the last letters of a name that is too long. A UTF-8 letter
 * stays complete. */
static size_t tail_start(const CpViewLabelRequest *request, size_t keep)
{
    const char *text = request->text;
    size_t letters = 0U;
    size_t at = request->len;
    while (at > 0U && letters < keep) {
        at--;
        if (((unsigned int)(unsigned char)text[at] & 0xC0U) != 0x80U) {
            letters++;
        }
    }
    return at;
}

/* True when a line over letters, which is ~{ to }, is open at a position. */
static bool bar_is_open(const char *text, size_t at)
{
    bool open = false;
    for (size_t i = 0U; i < at; ++i) {
        if (text[i] == '~' && text[i + 1U] == '{') {
            open = true;
        } else if (text[i] == '}') {
            open = false;
        }
    }
    return open;
}

static bool set_text(CpViewLabel *label, const CpViewLabelRequest *request)
{
    size_t from = tail_start(request, (size_t)CP_VIEW_LABEL_LETTERS);
    label->len = 0U;
    if (from > 0U) {
        from = tail_start(request, (size_t)CP_VIEW_LABEL_LETTERS - 3U);
        for (; label->len < 3U; ++label->len) {
            label->text[label->len] = '.';
        }
        if (bar_is_open(request->text, from)) {
            from += request->text[from] == '{' ? 1U : 0U;
            label->text[label->len] = '~';
            label->text[label->len + 1U] = '{';
            label->len += 2U;
        }
    }
    for (size_t i = from; i < request->len; ++i) {
        if (label->len + 1U >= sizeof label->text) {
            return false;
        }
        label->text[label->len] = request->text[i];
        label->len++;
    }
    label->text[label->len] = '\0';
    return (bool)(label->len > 0U);
}

static CpCanvasText letters_of(const CpViewLabel *label)
{
    int32_t space = padding(label->kind);
    CpCanvasText text = {label->text, label->len,
                         {(label->box.left + space) * CP_CANVAS_UNIT,
                          (label->box.top + space) * CP_CANVAS_UNIT},
                         letter_height(label->kind) * CP_CANVAS_UNIT};
    return text;
}

static bool is_full(const CpViewLabels *labels)
{
    int64_t whole = (int64_t)(labels->area.right - labels->area.left)
        * (labels->area.bottom - labels->area.top);
    return (bool)(labels->covered * 100 >= whole * CP_VIEW_LABEL_COVER);
}

void cp_view_labels_miss(CpViewLabels *labels, CpViewLabelKind kind)
{
    if ((size_t)kind < (size_t)CP_VIEW_LABEL_KINDS) {
        labels->missing[(size_t)kind]++;
    }
}

bool cp_view_labels_add(CpViewLabels *labels, const CpViewLabelRequest *request)
{
    size_t kind = (size_t)request->kind;
    if (kind >= (size_t)CP_VIEW_LABEL_KINDS || request->len == 0U) {
        return false;
    }
    labels->missing[kind]++;
    if (labels->count >= (size_t)CP_VIEW_MAX_LABELS || is_empty(request->target)
        || (request->place != CP_VIEW_PLACE_FAR && is_full(labels))
        || !cp_canvas_text_known(request->text, request->len)) {
        return false;
    }
    CpViewLabel *label = &labels->items[labels->count];
    label->kind = request->kind;
    label->target = request->target;
    label->box = request->target;
    if (!set_text(label, request)) {
        return false;
    }
    CpCanvasText text = letters_of(label);
    int32_t space = 2 * padding(request->kind);
    Size size = {((cp_canvas_text_width(&text) + CP_CANVAS_UNIT - 1) / CP_CANVAS_UNIT) + space,
                 letter_height(request->kind) + space};
    Choice choice = find_place(labels, request, size);
    if (choice.cost >= COST_NONE) {
        return false;
    }
    label->box = choice.box;
    label->inside = choice.inside;
    label->leader = choice.leader;
    label->anchor_x = choice.anchor.x;
    label->anchor_y = choice.anchor.y;
    labels->covered += (int64_t)size.width * size.height;
    labels->count++;
    labels->drawn[kind]++;
    labels->missing[kind]--;
    return true;
}

static CpCanvasPoint pixel_point(int32_t x, int32_t y)
{
    CpCanvasPoint point = {x * CP_CANVAS_UNIT, y * CP_CANVAS_UNIT};
    return point;
}

/* The background, the edge and the letters of each kind. */
static CpCanvasColour label_colour(CpViewLabelKind kind)
{
    static const CpCanvasColour colours[CP_VIEW_LABEL_KINDS] = {
        {255U, 255U, 255U, 255U}, {255U, 255U, 255U, 255U},
        {140U, 235U, 160U, 255U}, {255U, 220U, 60U, 255U}
    };
    return colours[(size_t)kind];
}

/* A line from the object to the nearest point of the label. */
static void draw_leader(CpCanvas *canvas, const CpViewLabel *label)
{
    const Pixel anchor = {label->anchor_x, label->anchor_y};
    Pixel end = leader_end(label->box, anchor);
    CpCanvasPoint from = pixel_point(anchor.x, anchor.y);
    (void)cp_canvas_line(canvas, from, pixel_point(end.x, end.y), CP_CANVAS_UNIT / 2);
    (void)cp_canvas_circle(canvas, from, 2 * CP_CANVAS_UNIT);
}

void cp_view_labels_draw(const CpViewLabels *labels, CpCanvas *canvas)
{
    static const CpCanvasColour dark = {8U, 14U, 22U, 225U};
    for (size_t i = 0U; i < labels->count; ++i) {
        const CpViewLabel *label = &labels->items[i];
        if (label->leader) {
            draw_leader(canvas, label);
            cp_canvas_paint(canvas, label_colour(label->kind));
        }
    }
    for (size_t i = 0U; i < labels->count; ++i) {
        const CpViewLabel *label = &labels->items[i];
        CpCanvasText text = letters_of(label);
        (void)cp_canvas_box(canvas, pixel_point(label->box.left, label->box.top),
                            pixel_point(label->box.right, label->box.bottom));
        cp_canvas_paint(canvas, dark);
        (void)cp_canvas_text(canvas, &text, 0);
        cp_canvas_paint(canvas, label_colour(label->kind));
    }
}
