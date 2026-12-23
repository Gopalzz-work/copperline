#include "board_object.h"
#include "text.h"

enum {
    CORNERS = 4,
    /* The width that KiCad gives a line without a width. */
    LINE_NM = 100000
};

/* The way of KiCad around a rectangle: top left, top right, bottom right and
 * bottom left. The values select the left or right and the top or bottom side. */
static const bool at_right[CORNERS] = {false, true, true, false};
static const bool at_bottom[CORNERS] = {false, false, true, true};

typedef struct {
    CpBoardPoint min;
    CpBoardPoint max;
    int32_t radius;
    /* From the start of the first point to the end of the last list. */
    CpObjectSpan span;
} Rectangle;

static bool read_number(CpObjectText object, CpObjectName name, size_t index, int32_t *nm,
                        CpObjectSpan *span)
{
    return (bool)(cp_object_child_value(object, name, index, span)
                  && cp_object_length_parse(cp_object_part(object, *span), nm));
}

static int32_t smaller(int32_t left, int32_t right)
{
    return left < right ? left : right;
}

static int32_t larger(int32_t left, int32_t right)
{
    return left > right ? left : right;
}

/* Read a shape with a start and an end. A text box with corners has none. */
static bool read_rectangle(CpObjectText object, Rectangle *rectangle)
{
    CpBoardPoint start;
    CpBoardPoint end;
    CpObjectSpan span;
    if (!read_number(object, CP_NAME_START, 0U, &start.x, &span)
        || !read_number(object, CP_NAME_START, 1U, &start.y, &span)
        || !read_number(object, CP_NAME_END, 0U, &end.x, &span)
        || !read_number(object, CP_NAME_END, 1U, &end.y, &span)
        || !cp_object_child(object, CP_NAME_START, 0U, &rectangle->span)
        || !cp_object_child(object, CP_NAME_END, 0U, &span)
        || span.start < rectangle->span.end) {
        return false;
    }
    rectangle->span.end = span.end;
    rectangle->min.x = smaller(start.x, end.x);
    rectangle->min.y = smaller(start.y, end.y);
    rectangle->max.x = larger(start.x, end.x);
    rectangle->max.y = larger(start.y, end.y);
    rectangle->radius = 0;
    if (read_number(object, CP_NAME_RADIUS, 0U, &rectangle->radius, &span)
        && cp_object_child(object, CP_NAME_RADIUS, 0U, &span)
        && span.start >= rectangle->span.end) {
        rectangle->span.end = span.end;
    }
    /* KiCad makes a radius smaller that is more than half of a side. */
    int64_t width = (int64_t)rectangle->max.x - (int64_t)rectangle->min.x;
    int64_t height = (int64_t)rectangle->max.y - (int64_t)rectangle->min.y;
    int64_t most = (width < height ? width : height) / 2;
    rectangle->radius = (int64_t)rectangle->radius > most ? (int32_t)most : rectangle->radius;
    rectangle->radius = larger(rectangle->radius, 0);
    return true;
}

/* The point in a corner with these distances from the two sides. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void add_corner(const Rectangle *rectangle, size_t corner, int32_t from_side,
                       int32_t from_top, CpText *out)
{
    cp_object_length_add(out, at_right[corner] ? rectangle->max.x - from_side
                                               : rectangle->min.x + from_side);
    cp_text_char(out, ' ');
    cp_object_length_add(out, at_bottom[corner] ? rectangle->max.y - from_top
                                                : rectangle->min.y + from_top);
    cp_text_char(out, ')');
}

/* A round corner is an arc in the direction of the way. */
static void add_round(const Rectangle *rectangle, size_t corner, CpObjectText space,
                      CpText *out)
{
    /* The distance of the middle of the arc is r * (1 - 1 / sqrt(2)). */
    int64_t scaled = (int64_t)rectangle->radius * INT64_C(2928932188);
    int32_t mid = (int32_t)((scaled + INT64_C(5000000000)) / INT64_C(10000000000));
    /* The way goes along the x axis after the first and the third corner. */
    bool along = (bool)(corner % 2U == 0U);
    int32_t side = along ? 0 : rectangle->radius;
    cp_text_add(out, "(arc");
    cp_object_add(out, space.data, 0U, space.len);
    cp_text_add(out, "\t\t(start ");
    add_corner(rectangle, corner, side, rectangle->radius - side, out);
    cp_object_add(out, space.data, 0U, space.len);
    cp_text_add(out, "\t\t(mid ");
    add_corner(rectangle, corner, mid, mid, out);
    cp_object_add(out, space.data, 0U, space.len);
    cp_text_add(out, "\t\t(end ");
    add_corner(rectangle, corner, rectangle->radius - side, side, out);
    cp_object_add(out, space.data, 0U, space.len);
    cp_text_add(out, "\t)");
}

static void add_outline(CpObjectText object, const Rectangle *rectangle, CpText *out)
{
    CpObjectSpan none = {rectangle->span.start, rectangle->span.start};
    CpObjectText space = cp_object_part(object, cp_object_with_space(object.data, none));
    cp_text_add(out, "(pts");
    for (size_t i = 0U; i < (size_t)CORNERS; ++i) {
        if (i == 0U || rectangle->radius > 0) {
            cp_object_add(out, space.data, 0U, space.len);
            cp_text_char(out, '\t');
        } else {
            cp_text_char(out, ' ');
        }
        if (rectangle->radius > 0) {
            add_round(rectangle, i, space, out);
        } else {
            cp_text_add(out, "(xy ");
            add_corner(rectangle, i, 0, 0, out);
        }
    }
    cp_object_add(out, space.data, 0U, space.len);
    cp_text_char(out, ')');
}

/* KiCad gives a line of width 0 or less the width 0.1 mm when it saves. The result gives
 * the end of the copied bytes. */
static size_t add_width(CpObjectText object, size_t copied, CpText *out)
{
    CpObjectSpan stroke;
    CpObjectSpan value;
    int32_t width = 0;
    if (!cp_object_child(object, CP_NAME_STROKE, 0U, &stroke) || stroke.start < copied) {
        return copied;
    }
    CpObjectText list = cp_object_part(object, stroke);
    if (!cp_object_child_value(list, CP_NAME_WIDTH, 0U, &value)
        || !cp_object_length_parse(cp_object_part(list, value), &width) || width > 0) {
        return copied;
    }
    cp_object_add(out, object.data, copied, stroke.start + value.start);
    cp_object_length_add(out, LINE_NM);
    return stroke.start + value.end;
}

/* A rectangle without a width or height is a line. KiCad would delete a polygon
 * without an area. */
static void add_line(CpObjectText object, size_t name_end, const Rectangle *rectangle,
                     CpText *out)
{
    CpObjectSpan end;
    CpObjectSpan fill;
    size_t copied = rectangle->span.end;
    cp_object_add(out, object.data, 0U, name_end - 4U);
    cp_text_add(out, "line");
    if (cp_object_child(object, CP_NAME_END, 0U, &end)) {
        cp_object_add(out, object.data, name_end, end.end);
    }
    copied = add_width(object, copied, out);
    if (cp_object_child(object, CP_NAME_FILL, 0U, &fill) && fill.start > copied) {
        fill = cp_object_with_space(object.data, fill);
        cp_object_add(out, object.data, copied, fill.start);
        copied = fill.end;
    }
    cp_object_add(out, object.data, copied, object.len);
}

/* Write one rectangle or text box with corners. */
static void add_shape(CpObjectText object, bool box, CpText *out)
{
    CpObjectWalk walk;
    Rectangle rectangle;
    cp_object_init(&walk, object);
    if (!read_rectangle(object, &rectangle) || cp_object_next(&walk) != CP_WALK_OPEN) {
        cp_object_add(out, object.data, 0U, object.len);
        return;
    }
    size_t name_end = walk.name.start + walk.name.len;
    if (box) {
        cp_object_add(out, object.data, 0U, name_end);
    } else if (rectangle.min.x == rectangle.max.x || rectangle.min.y == rectangle.max.y) {
        add_line(object, name_end, &rectangle, out);
        return;
    } else {
        /* "gr_rect" becomes "gr_poly". */
        cp_object_add(out, object.data, 0U, name_end - 4U);
        cp_text_add(out, "poly");
    }
    cp_object_add(out, object.data, name_end, rectangle.span.start);
    add_outline(object, &rectangle, out);
    cp_object_add(out, object.data, rectangle.span.end, object.len);
}

bool cp_object_add_corners(CpObjectText object, CpText *out)
{
    CpObjectWalk walk;
    size_t copied = 0U;
    cp_object_init(&walk, object);
    for (size_t step = 0U; step <= object.len; ++step) {
        CpWalkEvent event = cp_object_next(&walk);
        if (event == CP_WALK_END) {
            cp_object_add(out, object.data, copied, object.len);
            return true;
        }
        if (event == CP_WALK_BAD) {
            return false;
        }
        CpObjectName name = event == CP_WALK_OPEN ? walk.names[walk.depth] : CP_NAME_OTHER;
        bool box = (bool)(name == CP_NAME_GR_TEXT_BOX);
        /* The primitives of a pad keep their rectangles. */
        if (walk.depth > 2U || (!box && name != CP_NAME_GR_RECT && name != CP_NAME_FP_RECT)) {
            continue;
        }
        CpObjectSpan span = {walk.token.start, 0U};
        if (!cp_object_skip(&walk)) {
            return false;
        }
        span.end = walk.token.start + 1U;
        cp_object_add(out, object.data, copied, span.start);
        add_shape(cp_object_part(object, span), box, out);
        copied = span.end;
    }
    return false;
}
