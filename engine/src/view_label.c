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
    NEAR_RING = 1,
    BUSY_LIMIT = 3
};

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

typedef struct {
    CpCanvasRect box;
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

static bool is_free(const CpViewLabels *labels, CpCanvasRect box)
{
    if (!contains(labels->area, box)) {
        return false;
    }
    for (size_t i = 0U; i < labels->count; ++i) {
        CpCanvasRect other = labels->items[i].box;
        if (box.left < other.right + GAP && other.left < box.right + GAP
            && box.top < other.bottom + GAP && other.top < box.bottom + GAP) {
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
    if (candidate->cost < best->cost && is_free(labels, candidate->box)) {
        *best = *candidate;
    }
}

static Choice find_place(const CpViewLabels *labels, const CpViewLabelRequest *request,
                         Size size)
{
    static const int32_t gaps[RINGS] = {2, 12, 28, 52};
    CpCanvasRect target = request->target;
    Choice best = {{0, 0, 0, 0}, COST_NONE, false, false};
    Choice next = best;
    next.box.left = middle(target.left, target.right) - (size.width / 2);
    next.box.top = middle(target.top, target.bottom) - (size.height / 2);
    next.box.right = next.box.left + size.width;
    next.box.bottom = next.box.top + size.height;
    next.inside = true;
    if (contains(target, next.box)) {
        /* A pin number that fits in its pad belongs there. */
        next.cost = request->place == CP_VIEW_PLACE_INSIDE
            || request->kind == CP_VIEW_LABEL_PIN ? 0 : busy_cost(labels, next.box);
        consider(labels, &next, &best);
    }
    next.inside = false;
    size_t rings = request->place == CP_VIEW_PLACE_FAR ? (size_t)RINGS : (size_t)RINGS_NEAR;
    rings = request->place == CP_VIEW_PLACE_INSIDE ? 0U : rings;
    for (size_t i = 0U; i < rings * (size_t)DIRECTIONS; ++i) {
        size_t ring = i / (size_t)DIRECTIONS;
        Beside place = {i % (size_t)DIRECTIONS, gaps[ring]};
        next.box = box_beside(target, size, place);
        next.leader = (bool)(ring >= (size_t)NEAR_RING);
        next.cost = busy_cost(labels, next.box) + ((int32_t)ring * COST_RING)
            + (place.direction >= 4U ? COST_CORNER : 0);
        consider(labels, &next, &best);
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

static bool set_text(CpViewLabel *label, const CpViewLabelRequest *request)
{
    size_t from = tail_start(request, (size_t)CP_VIEW_LABEL_LETTERS);
    label->len = 0U;
    if (from > 0U) {
        from = tail_start(request, (size_t)CP_VIEW_LABEL_LETTERS - 3U);
        for (; label->len < 3U; ++label->len) {
            label->text[label->len] = '.';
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

/* A line from the middle of the object to the nearest point of the label. */
static void draw_leader(CpCanvas *canvas, const CpViewLabel *label)
{
    int32_t x = middle(label->target.left, label->target.right);
    int32_t y = middle(label->target.top, label->target.bottom);
    const Range across = {label->box.left, label->box.right};
    const Range down = {label->box.top, label->box.bottom};
    CpCanvasPoint from = pixel_point(x, y);
    CpCanvasPoint to = pixel_point(nearest_in(across, x), nearest_in(down, y));
    (void)cp_canvas_line(canvas, from, to, CP_CANVAS_UNIT / 2);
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
