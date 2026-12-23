#include "board_object.h"
#include "text.h"

/* Text boxes of a footprint. KiCad writes a box whose letters are parallel to an
 * axis of the board with a start and an end, and each other box with corners. The
 * start is the corner where the first line of the text starts. A text box of the
 * board keeps the form that it has. */

enum {
    CORNERS = 4,
    MAX_CORNERS = 16
};

typedef enum {
    BOX_TO_CORNERS = 0,
    BOX_TO_ENDS = 1
} BoxForm;

/* The corners in the directions of the board, relative to the footprint. */
typedef struct {
    CpBoardPoint min;
    CpBoardPoint max;
    /* The lists with the points. */
    CpObjectSpan span;
    bool ends;
    CpBoardPoint start;
    CpBoardPoint end;
} Box;

static bool turn_point(CpBoardPoint point, int64_t angle, CpBoardPoint *out)
{
    CpObjectMotion motion = {false, 0, {0, 0}, 0, 0};
    motion.angle = angle;
    return cp_object_motion_point(&motion, point, out);
}

static bool read_pair(CpObjectText object, CpObjectName name, CpBoardPoint *point)
{
    CpObjectSpan x;
    CpObjectSpan y;
    return (bool)(cp_object_child_value(object, name, 0U, &x)
                  && cp_object_child_value(object, name, 1U, &y)
                  && cp_object_length_parse(cp_object_part(object, x), &point->x)
                  && cp_object_length_parse(cp_object_part(object, y), &point->y));
}

static void include(Box *box, CpBoardPoint point, bool first)
{
    box->min.x = first || point.x < box->min.x ? point.x : box->min.x;
    box->min.y = first || point.y < box->min.y ? point.y : box->min.y;
    box->max.x = first || point.x > box->max.x ? point.x : box->max.x;
    box->max.y = first || point.y > box->max.y ? point.y : box->max.y;
}

static bool read_corners(CpObjectText object, int64_t angle, Box *box)
{
    CpObjectSpan span;
    if (!cp_object_child(object, CP_NAME_PTS, 0U, &box->span)) {
        return false;
    }
    CpObjectText pts = cp_object_part(object, box->span);
    size_t count = 0U;
    while (count < (size_t)MAX_CORNERS && cp_object_child(pts, CP_NAME_XY, count, &span)) {
        CpBoardPoint point;
        CpObjectText corner = cp_object_part(pts, span);
        CpObjectSpan x;
        CpObjectSpan y;
        if (!cp_object_value(corner, 0U, &x) || !cp_object_value(corner, 1U, &y)
            || !cp_object_length_parse(cp_object_part(corner, x), &point.x)
            || !cp_object_length_parse(cp_object_part(corner, y), &point.y)
            || !turn_point(point, angle, &point)) {
            return false;
        }
        include(box, point, (bool)(count == 0U));
        count++;
    }
    return (bool)(count > 2U && count < (size_t)MAX_CORNERS);
}

static bool read_box(CpObjectText object, int64_t angle, Box *box)
{
    CpObjectSpan end = {0U, 0U};
    CpBoardPoint first;
    CpBoardPoint last;
    box->ends = (bool)(cp_object_child(object, CP_NAME_START, 0U, &box->span)
                       && cp_object_child(object, CP_NAME_END, 0U, &end)
                       && end.start >= box->span.end);
    if (!box->ends) {
        return read_corners(object, angle, box);
    }
    box->span.end = end.end;
    if (!read_pair(object, CP_NAME_START, &box->start)
        || !read_pair(object, CP_NAME_END, &box->end)
        || !turn_point(box->start, angle, &first) || !turn_point(box->end, angle, &last)) {
        return false;
    }
    include(box, first, true);
    include(box, last, false);
    return true;
}

static void add_point(CpText *out, const char *name, CpBoardPoint point)
{
    cp_text_add(out, name);
    cp_object_length_add(out, point.x);
    cp_text_char(out, ' ');
    cp_object_length_add(out, point.y);
    cp_text_char(out, ')');
}

static bool add_corners(CpObjectText object, const Box *box, int64_t angle, CpText *out)
{
    const CpBoardPoint corners[CORNERS] = {box->min, {box->max.x, box->min.y}, box->max,
                                           {box->min.x, box->max.y}};
    CpObjectSpan none = {box->span.start, box->span.start};
    CpObjectText space = cp_object_part(object, cp_object_with_space(object.data, none));
    cp_text_add(out, "(pts");
    cp_object_add(out, space.data, 0U, space.len);
    cp_text_char(out, '\t');
    for (size_t i = 0U; i < (size_t)CORNERS; ++i) {
        CpBoardPoint local;
        if (!turn_point(corners[i], -angle, &local)) {
            return false;
        }
        add_point(out, i == 0U ? "(xy " : " (xy ", local);
    }
    cp_object_add(out, space.data, 0U, space.len);
    cp_text_char(out, ')');
    return true;
}

/* Two positions that only the rounding of a turn makes different. */
static bool is_near(CpBoardPoint left, CpBoardPoint right)
{
    int64_t x = (int64_t)left.x - (int64_t)right.x;
    int64_t y = (int64_t)left.y - (int64_t)right.y;
    return (bool)(x >= -2 && x <= 2 && y >= -2 && y <= 2);
}

/* quarter is the direction of the letters in quarter turns. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool add_ends(CpObjectText object, const Box *box, int64_t angle, int64_t quarter,
                     CpText *out)
{
    bool right = (bool)(quarter == 2 || quarter == 3);
    bool bottom = (bool)(quarter == 1 || quarter == 2);
    CpBoardPoint start = {right ? box->max.x : box->min.x, bottom ? box->max.y : box->min.y};
    CpBoardPoint end = {right ? box->min.x : box->max.x, bottom ? box->min.y : box->max.y};
    CpObjectSpan none = {box->span.start, box->span.start};
    if (!turn_point(start, -angle, &start) || !turn_point(end, -angle, &end)) {
        return false;
    }
    if (box->ends && is_near(start, box->start) && is_near(end, box->end)) {
        cp_object_add(out, object.data, box->span.start, box->span.end);
        return true;
    }
    CpObjectSpan space = cp_object_with_space(object.data, none);
    add_point(out, "(start ", start);
    cp_object_add(out, object.data, space.start, space.end);
    add_point(out, "(end ", end);
    return true;
}

/* angle is the angle of the footprint. */
static bool write_box(CpObjectText object, int64_t angle, BoxForm form, CpText *out)
{
    Box box = {{0, 0}, {0, 0}, {0U, 0U}, false, {0, 0}, {0, 0}};
    CpObjectSpan value;
    int64_t letters = 0;
    const int64_t quarter = CP_OBJECT_TURN / 4;
    if (cp_object_child_value(object, CP_NAME_ANGLE, 0U, &value)
        && !cp_object_angle_parse(object.data + value.start, value.end - value.start,
                                  &letters)) {
        return false;
    }
    letters = cp_object_angle_turn(letters + angle);
    if (!read_box(object, angle, &box)) {
        return false;
    }
    bool same = form == BOX_TO_CORNERS ? (bool)!box.ends : (bool)(letters % quarter != 0);
    if (same) {
        cp_object_add(out, object.data, 0U, object.len);
        return true;
    }
    cp_object_add(out, object.data, 0U, box.span.start);
    bool valid = form == BOX_TO_CORNERS ? add_corners(object, &box, angle, out)
                                        : add_ends(object, &box, angle, letters / quarter, out);
    cp_object_add(out, object.data, box.span.end, object.len);
    return valid;
}

static bool write_boxes(CpObjectText object, int64_t angle, BoxForm form, CpText *out)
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
            break;
        }
        CpObjectName name = event == CP_WALK_OPEN ? walk.names[walk.depth] : CP_NAME_OTHER;
        if (walk.depth > 2U || name != CP_NAME_FP_TEXT_BOX) {
            continue;
        }
        CpObjectSpan span = {walk.token.start, 0U};
        if (!cp_object_skip(&walk)) {
            break;
        }
        span.end = walk.token.start + 1U;
        cp_object_add(out, object.data, copied, span.start);
        if (!write_box(cp_object_part(object, span), angle, form, out)) {
            break;
        }
        copied = span.end;
    }
    return false;
}

bool cp_object_split_boxes(CpObjectText object, int64_t angle, CpText *out)
{
    return write_boxes(object, angle, BOX_TO_CORNERS, out);
}

bool cp_object_join_boxes(CpObjectText object, int64_t angle, CpText *out)
{
    return write_boxes(object, angle, BOX_TO_ENDS, out);
}
