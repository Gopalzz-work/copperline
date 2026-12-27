#include "measure_kicad.h"
#include <math.h>
#include <string.h>

/* The known differences of the width that depend on the shape of the copper: see mk_only_touch
 * and mk_why_neck. */

/* ---- Copper that only just touches ----------------------------------------------------- */

enum {
    MOST_ITEMS = 64,
    MOST_SHAPES = 64,
    MOST_POINTS = 32768,
    /* The lines of KiCad for a curve are outside of it by up to 5000 nm, for each object. */
    TOUCH = 10000,
    ROUNDED = 200 /* KiCad writes 0.1 um. */
};

/* The layer in brackets at the end of a text of KiCad. */
static CpBoardLayer layer_in(const MkBoard *board, const char *text)
{
    const char *open = strrchr(text, '(');
    const size_t length = open == NULL ? 0U : strcspn(open + 1, ")");
    char name[32];
    if (length == 0U || length >= sizeof name) {
        return CP_BOARD_NO_LAYER;
    }
    (void)snprintf(name, sizeof name, "%.*s", (int)length, open + 1);
    return cp_board_layer_find(&board->index, name);
}

/* Make the two shapes smaller by depth together, or larger if it is negative. A shape without
 * round corners keeps its size, and the other one gets its part. */
static void shrink(CpGeomShape *one, CpGeomShape *two, int32_t depth)
{
    int32_t first = depth / 2 < one->radius ? depth / 2 : one->radius;
    const int32_t second = depth - first < two->radius ? depth - first : two->radius;
    first = depth - second < one->radius ? depth - second : one->radius;
    one->radius -= first;
    two->radius -= second;
}

/* The two objects touch on this layer, also after they are smaller by depth. */
static bool touches(const MkBoard *board, const CpBoardRef refs[2], CpBoardLayer layer,
                    int32_t depth)
{
    static CpGeomShape shapes[2][MOST_SHAPES];
    static CpBoardPoint points[2][MOST_POINTS];
    uint32_t counts[2] = {0U, 0U};
    for (int i = 0; i < 2; ++i) {
        CpGeomShapes list = {.shapes = shapes[i], .shape_capacity = MOST_SHAPES,
                             .points = points[i], .point_capacity = MOST_POINTS};
        counts[i] = cp_geom_board_shapes(&board->index, refs[i], layer, &list) == CP_GEOM_OK
            ? list.shape_count : 0U;
    }
    bool found = false;
    for (uint32_t i = 0U; !found && i < counts[0]; ++i) {
        for (uint32_t k = 0U; !found && k < counts[1]; ++k) {
            CpGeomShape one = shapes[0][i];
            CpGeomShape two = shapes[1][k];
            CpGeomGap gap = {0};
            shrink(&one, &two, depth);
            found = (bool)(cp_geom_distance(&one, &two, &gap) == CP_GEOM_OK
                           && gap.distance == 0);
        }
    }
    return found;
}

/* Give two objects the same number if copper that is wider than depth connects them. */
static void number_items(const MkBoard *board, const CpBoardNet *record, int32_t depth,
                         uint32_t numbers[MOST_ITEMS])
{
    const CpBoardRef *items = &board->index.net_items[record->first_item];
    for (uint32_t i = 0U; i < record->item_count; ++i) {
        numbers[i] = i;
    }
    for (uint32_t i = 0U; i < record->item_count; ++i) {
        for (uint32_t k = i + 1U; k < record->item_count; ++k) {
            const CpBoardRef refs[2] = {items[i], items[k]};
            bool joined = false;
            for (uint32_t layer = 0U; !joined && layer < board->index.copper_count; ++layer) {
                joined = touches(board, refs, (CpBoardLayer)layer, depth);
            }
            const uint32_t old = numbers[k];
            for (uint32_t n = 0U; joined && n < record->item_count; ++n) {
                numbers[n] = numbers[n] == old ? numbers[i] : numbers[n];
            }
        }
    }
}

bool mk_only_touch(const MkBoard *board, uint32_t net, const char *text, double width)
{
    const CpBoardNet *record = &board->index.nets[net];
    const CpBoardRef *items = &board->index.net_items[record->first_item];
    const CpBoardLayer layer = layer_in(board, text);
    const int32_t depth = (int32_t)width + (int32_t)ROUNDED;
    uint32_t numbers[MOST_ITEMS];
    bool found = false;
    if (layer == CP_BOARD_NO_LAYER || width < 0.0 || record->item_count > (uint32_t)MOST_ITEMS) {
        return false;
    }
    number_items(board, record, depth, numbers);
    for (uint32_t i = 0U; !found && i < record->item_count; ++i) {
        for (uint32_t k = i + 1U; !found && k < record->item_count; ++k) {
            const CpBoardRef refs[2] = {items[i], items[k]};
            found = (bool)(numbers[i] == numbers[k]
                           && touches(board, refs, layer, -(int32_t)TOUCH)
                           && !touches(board, refs, layer, depth));
        }
    }
    return found;
}

/* ---- Copper of another net ------------------------------------------------------------- */

bool mk_is_elsewhere(const MkBoard *board, const MkFinding *finding, uint32_t net)
{
    const CpBoardLayer layer = layer_in(board, finding->text);
    const int own = finding->nets[0] == net ? 0 : 1;
    const uint32_t other = finding->nets[1 - own];
    CpBoardFacts facts;
    if (layer == CP_BOARD_NO_LAYER || other == CP_BOARD_NONE || other == net
        || !cp_board_facts(&board->index, finding->objects[own], &facts)) {
        return false;
    }
    bool bare = (bool)(!cp_board_layer_has(facts.layers, layer)
                       || cp_board_copper_state(&board->index, finding->objects[own], layer)
                              != CP_BOARD_COPPER_PRESENT);
    const CpBoardNet *record = &board->index.nets[net];
    /* Without a track or a zone on the layer, a via that has copper only where it connects has none there. */
    for (uint32_t i = record->pad_count; bare && i < record->item_count; ++i) {
        const CpBoardRef ref = board->index.net_items[record->first_item + i];
        bare = (bool)(ref.kind == CP_BOARD_KIND_VIA
                      || (cp_board_facts(&board->index, ref, &facts) && !cp_board_layer_has(facts.layers, layer)));
    }
    return bare;
}

/* ---- A pad that is smaller than the limit ---------------------------------------------- */

enum {
    HALVINGS = 40,
    TURNS = 720, /* The steps around a pad. */
    FAR = 10000000, /* Farther from the middle of a pad than its edge, in nanometres. */
    LESS = 12000, /* KiCad takes this from the limit. */
    OUTSIDE = 5000, /* The lines of KiCad for a curve are outside of it by up to this. */
    ROUNDING = 10
};

static bool is_in(const CpGeomShape *shape, CpBoardPoint point)
{
    int64_t depth = 0;
    return (bool)(cp_geom_depth(shape, point, &depth) == CP_GEOM_OK && depth >= 0);
}

/* The edge of the pad in this direction from its middle. */
static CpBoardPoint edge_at(const CpGeomShape *pad, CpBoardPoint middle, double angle)
{
    CpBoardPoint point = middle;
    double low = 0.0;
    double high = (double)FAR;
    for (int i = 0; i < (int)HALVINGS; ++i) {
        const double part = (low + high) / 2.0;
        const CpBoardPoint next = {middle.x + (int32_t)lround(part * cos(angle)),
                                   middle.y + (int32_t)lround(part * sin(angle))};
        if (is_in(pad, next)) {
            low = part;
            point = next;
        } else {
            high = part;
        }
    }
    return point;
}

/* The two corners where the edge of the pad goes into the other copper. */
static bool corners_of(const CpGeomShape *pad, CpBoardPoint middle, const CpGeomShape *other,
                       CpBoardPoint corners[2])
{
    const double step = 2.0 * acos(-1.0) / (double)TURNS;
    uint32_t count = 0U;
    for (int i = 0; i < (int)TURNS && count <= 2U; ++i) {
        const bool in = is_in(other, edge_at(pad, middle, step * i));
        if (in == is_in(other, edge_at(pad, middle, step * (i + 1)))) {
            continue;
        }
        double low = step * i;
        double high = step * (i + 1);
        for (int k = 0; k < (int)HALVINGS; ++k) {
            const double angle = (low + high) / 2.0;
            if (is_in(other, edge_at(pad, middle, angle)) == in) {
                low = angle;
            } else {
                high = angle;
            }
        }
        if (count < 2U) {
            corners[count] = edge_at(pad, middle, low);
        }
        count++;
    }
    return (bool)(count == 2U);
}

/* All copper of the pad is nearer to the point than the limit, in x or in y. */
static bool is_near_in(const CpGeomShape *pad, CpBoardPoint point, double limit)
{
    const double round = pad->radius > 0 ? (double)pad->radius + (double)OUTSIDE : 0.0;
    double x = 0.0;
    double y = 0.0;
    for (uint32_t i = 0U; i < pad->count; ++i) {
        x = fmax(x, fabs((double)pad->points[i].x - point.x) + round);
        y = fmax(y, fabs((double)pad->points[i].y - point.y) + round);
    }
    return (bool)(x < limit || y < limit);
}

static bool read_shape(const MkBoard *board, CpBoardRef ref, CpBoardLayer layer,
                       CpGeomShape *shape, CpBoardPoint points[MOST_POINTS])
{
    CpGeomShapes list = {.shapes = shape, .shape_capacity = 1U,
                         .points = points, .point_capacity = MOST_POINTS};
    return (bool)(cp_geom_board_shapes(&board->index, ref, layer, &list) == CP_GEOM_OK
                  && list.shape_count == 1U);
}

/* The distance between the two corners, or -1. */
static double neck_of(const CpGeomShape shapes[2], CpBoardPoint middle, CpBoardPoint corners[2])
{
    return corners_of(&shapes[0], middle, &shapes[1], corners)
        ? hypot((double)corners[1].x - corners[0].x, (double)corners[1].y - corners[0].y) : -1.0;
}

/* The narrowest copper is between the pad and the other object. */
static MkWhy why_between(const MkBoard *board, const MkCheck *check, const CpBoardRef refs[2],
                         CpBoardLayer layer)
{
    static CpGeomShape shapes[2];
    static CpBoardPoint points[2][MOST_POINTS];
    const double limit = (double)(check->limits[MK_LOW].min - (int64_t)LESS);
    CpBoardPoint corners[2] = {{0, 0}, {0, 0}};
    if (!read_shape(board, refs[0], layer, &shapes[0], points[0])
        || !read_shape(board, refs[1], layer, &shapes[1], points[1])) {
        return MK_WHY_DEFECT;
    }
    const CpBoardPoint middle = board->index.pads[refs[0].index].position;
    const double width = neck_of(shapes, middle, corners);
    if (fabs(width - (double)check->low) > (double)check->error + (double)ROUNDING) {
        return MK_WHY_DEFECT;
    }
    if (is_near_in(&shapes[0], corners[0], limit) || is_near_in(&shapes[0], corners[1], limit)) {
        return MK_WHY_SMALL;
    }
    for (int i = 0; i < 2; ++i) {
        shapes[i].radius += shapes[i].radius > 0 ? (int32_t)OUTSIDE : 0;
    }
    return neck_of(shapes, middle, corners) >= limit ? MK_WHY_ROUND : MK_WHY_DEFECT;
}

MkWhy mk_why_neck(const MkBoard *board, const MkCheck *check)
{
    const CpBoardNet *record = &board->index.nets[check->nets[0]];
    const CpBoardRef *items = &board->index.net_items[record->first_item];
    MkWhy why = MK_WHY_DEFECT;
    for (uint32_t i = 0U; why == MK_WHY_DEFECT && i < record->pad_count; ++i) {
        for (uint32_t k = 0U; why == MK_WHY_DEFECT && k < record->item_count; ++k) {
            const CpBoardRef refs[2] = {items[i], items[k]};
            for (uint32_t layer = 0U;
                 why == MK_WHY_DEFECT && k != i && layer < board->index.copper_count; ++layer) {
                why = why_between(board, check, refs, (CpBoardLayer)layer);
            }
        }
    }
    return why;
}
