#include "board_index.h"
#include "board_object.h"
#include "text.h"

/* How the points of a list relate to the board. */
typedef enum {
    /* Coordinates of the board. */
    SPACE_BOARD = 0,
    /* Coordinates of the footprint. Only a mirror changes them. */
    SPACE_LOCAL = 1,
    /* No point of the drawing, for example the position of a 3D model. */
    SPACE_FIXED = 2
} Space;

/* How an angle changes when the object is mirrored. */
typedef enum {
    TURN_TEXT = 0,
    TURN_PART = 1
} Turn;

/* The text around a render cache. old_draw is the angle of the letters, which
 * is not the angle of the text when KiCad keeps the text upright. half is true
 * when the letters turn by 180 degrees around the anchor. */
typedef struct {
    size_t depth;
    CpBoardPoint anchor;
    int64_t old_draw;
    int64_t new_draw;
    bool half;
    /* KiCad turns an upright text of a footprint by 180 degrees when its new
     * angle is 180 degrees or more, and exchanges the sides of its anchor. */
    bool exchange;
    bool centered;
    /* The letters of a text box. KiCad calculates their place from the box. */
    bool box;
    /* The new letters are not the mirrored old ones. KiCad does not mirror the
     * letters on a layer without a side, and does not exchange the margins of a
     * text box, which can be different. */
    bool redrawn;
    /* The angle of a text box that had none. */
    int64_t missing_angle;
} TextState;

typedef struct {
    CpObjectText in;
    CpText *out;
    size_t copied;
    const CpObjectMotion *motion;
    const CpObjectLayers *layers;
    CpObjectWalk walk;
    Space spaces[CP_BOARD_MAX_DEPTH + 1];
    bool footprint;
    /* The object is a part of a footprint. local is the movement in the
     * coordinates of the footprint. */
    bool child;
    CpObjectMotion local;
    CpBoardPoint origin;
    int64_t old_angle;
    TextState text;
    /* The start and end of an arc that change places, or of a rectangle. */
    size_t arc_depth;
    bool rectangle;
    CpBoardPoint arc_start;
    CpBoardPoint arc_end;
    CpError *error;
} Mover;

/* Up to three numbers of one point list. */
typedef struct {
    CpBoardPoint point;
    int64_t angle;
    size_t count;
    CpObjectSpan spans[3];
} PointList;

static bool refuse(CpError *error, const char *message)
{
    return cp_object_refuse(error, "edit_unsupported", message,
        "Nothing was changed. Make this change in KiCad, or use another edit.");
}

static bool damaged(CpError *error)
{
    return cp_object_refuse(error, "object_incomplete",
        "The object does not have the items that KiCad writes for its type.",
        "Save the board with KiCad, then retry.");
}

static bool outside(CpError *error)
{
    return cp_object_refuse(error, "outside_range",
        "The object would be outside the range of KiCad coordinates.",
        "Use a position within 2147 mm of the origin.");
}

/* Copy all bytes up to a position. */
static void copy_to(Mover *mover, size_t position)
{
    cp_object_add(mover->out, mover->in.data, mover->copied, position);
    mover->copied = position;
}

static void skip_to(Mover *mover, size_t position)
{
    mover->copied = position;
}

static bool turned(const CpObjectMotion *motion)
{
    return (bool)(motion->mirror || cp_object_angle_turn(motion->angle) != 0);
}

static int64_t turn_angle(const CpObjectMotion *motion, int64_t angle, Turn turn)
{
    int64_t mirrored = turn == TURN_PART ? CP_OBJECT_TURN / 2 - angle : -angle;
    return cp_object_angle_turn((motion->mirror ? mirrored : angle) + motion->angle);
}

/* The angle from more than -limit to limit, in half turns or full turns. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static int64_t center_angle(int64_t angle, int64_t limit)
{
    int64_t value = cp_object_angle_turn(angle);
    for (int i = 0; i < 4 && value > limit; ++i) {
        value -= 2 * limit;
    }
    return value;
}

static bool read_length(CpObjectText in, CpObjectSpan span, int32_t *nm)
{
    return cp_object_length_parse(cp_object_part(in, span), nm);
}

/* Read the numbers of a point list. The walk is after its opening. */
static bool read_point(CpObjectWalk *walk, CpObjectText in, PointList *list)
{
    list->count = 0U;
    list->angle = 0;
    for (size_t step = 0U; step < 4U; ++step) {
        CpWalkEvent event = cp_object_next(walk);
        if (event == CP_WALK_CLOSE) {
            return (bool)(list->count >= 2U
                && read_length(in, list->spans[0], &list->point.x)
                && read_length(in, list->spans[1], &list->point.y)
                && (list->count < 3U
                    || cp_object_angle_parse(in.data + list->spans[2].start,
                           list->spans[2].end - list->spans[2].start, &list->angle)));
        }
        if (event != CP_WALK_VALUE || list->count >= 3U) {
            return false;
        }
        list->spans[list->count].start = walk->token.start;
        list->spans[list->count].end = walk->token.start + walk->token.len;
        list->count++;
    }
    return false;
}

/* Read a point list that is a child of an object. */
static bool child_point(CpObjectText object, CpObjectName name, PointList *list)
{
    CpObjectSpan span;
    CpObjectWalk walk;
    if (!cp_object_child(object, name, 0U, &span)) {
        return false;
    }
    CpObjectText part = cp_object_part(object, span);
    cp_object_init(&walk, part);
    return (bool)(cp_object_next(&walk) == CP_WALK_OPEN && read_point(&walk, part, list));
}

/* Replace one number. The text stays the same if the value is the same. */
static void put_length(Mover *mover, CpObjectSpan span, int32_t before, int32_t after)
{
    copy_to(mover, span.start);
    if (before != after) {
        cp_object_length_add(mover->out, after);
        skip_to(mover, span.end);
    }
}

/* Replace the angle of a position. KiCad does not write an angle of 0 for a
 * pad or footprint. */
static void put_angle(Mover *mover, const PointList *list, int64_t after, Turn turn)
{
    if (list->angle == after && list->count == 3U) {
        return;
    }
    copy_to(mover, list->spans[1].end);
    if (list->count == 3U) {
        skip_to(mover, list->spans[2].end);
    }
    if (after != 0 || (turn == TURN_TEXT && list->count == 3U)) {
        cp_text_char(mover->out, ' ');
        cp_object_angle_add(mover->out, after);
    }
}

static bool board_point(const Mover *mover, CpBoardPoint point, CpBoardPoint *out)
{
    if (!cp_object_motion_point(mover->motion, point, out)) {
        return false;
    }
    if (mover->text.depth > 0U && mover->text.half) {
        CpBoardPoint anchor;
        return (bool)(cp_object_motion_point(mover->motion, mover->text.anchor, &anchor)
            && cp_object_add_nm(anchor.x, (int64_t)anchor.x - (int64_t)out->x, &out->x)
            && cp_object_add_nm(anchor.y, (int64_t)anchor.y - (int64_t)out->y, &out->y));
    }
    return true;
}

/* KiCad starts a rectangle at its top left corner. */
static bool corner_point(const Mover *mover, bool start, CpBoardPoint *after)
{
    CpBoardPoint first = mover->arc_start;
    CpBoardPoint second = mover->arc_end;
    if (mover->arc_depth > 1U) {
        /* A shape of a pad is relative to the pad. */
        first.y = -first.y;
        second.y = -second.y;
    } else if (!board_point(mover, mover->arc_start, &first)
               || !board_point(mover, mover->arc_end, &second)) {
        return false;
    }
    after->x = (first.x < second.x) == start ? first.x : second.x;
    after->y = (first.y < second.y) == start ? first.y : second.y;
    return true;
}

/* The points of an arc change places when it is mirrored, because KiCad keeps
 * the direction from start to end. */
static CpBoardPoint arc_point(const Mover *mover, CpObjectName name, CpBoardPoint point)
{
    if (mover->arc_depth == 0U || mover->rectangle
        || mover->walk.depth != mover->arc_depth + 1U) {
        return point;
    }
    if (name == CP_NAME_START) {
        return mover->arc_end;
    }
    return name == CP_NAME_END ? mover->arc_start : point;
}

static bool move_point(Mover *mover)
{
    size_t depth = mover->walk.depth;
    CpObjectName name = mover->walk.names[depth];
    CpObjectName parent = mover->walk.names[depth - 1U];
    Space space = mover->spaces[depth];
    PointList list;
    CpBoardPoint after;
    CpObjectWalk ahead = mover->walk;
    if (!read_point(&ahead, mover->in, &list)) {
        return damaged(mover->error);
    }
    CpBoardPoint source = arc_point(mover, name, list.point);
    after = source;
    if (mover->arc_depth > 0U && mover->rectangle && depth == mover->arc_depth + 1U) {
        if (!corner_point(mover, (bool)(name == CP_NAME_START), &after)) {
            return outside(mover->error);
        }
    } else if (space == SPACE_BOARD
               || (depth == 2U && mover->footprint && name == CP_NAME_AT)) {
        if (!board_point(mover, source, &after)) {
            return outside(mover->error);
        }
    } else if (mover->child) {
        if (!cp_object_motion_point(&mover->local, source, &after)) {
            return outside(mover->error);
        }
    } else if (mover->motion->mirror) {
        after.y = -source.y;
    }
    put_length(mover, list.spans[0], list.point.x, after.x);
    put_length(mover, list.spans[1], list.point.y, after.y);
    if (name == CP_NAME_AT && turned(mover->motion)) {
        bool part = (bool)(parent == CP_NAME_PAD || parent == CP_NAME_FOOTPRINT
                           || parent == CP_NAME_MODULE);
        bool angled = (bool)(part || parent == CP_NAME_PROPERTY || parent == CP_NAME_FP_TEXT
                             || parent == CP_NAME_GR_TEXT || parent == CP_NAME_BARCODE);
        int64_t angle = turn_angle(mover->motion, list.angle, part ? TURN_PART : TURN_TEXT);
        if (part && parent != CP_NAME_PAD) {
            angle = center_angle(angle, CP_OBJECT_TURN / 2);
        } else if (!part && mover->text.depth == depth - 1U && mover->text.exchange) {
            angle -= CP_OBJECT_TURN / 2;
        }
        if (angled) {
            put_angle(mover, &list, angle, part ? TURN_PART : TURN_TEXT);
        }
    }
    mover->walk = ahead;
    return true;
}

/* Find the layer name that replaces the value with this number. The copper
 * layers of a via are from the top to the bottom, so a run of copper layers at
 * the start changes its order. */
static bool mirror_name(const Mover *mover, CpObjectText list, size_t index,
                        char out[CP_OBJECT_LAYER_CAP])
{
    CpObjectSpan span;
    size_t run = 0U;
    while (run < (size_t)CP_OBJECT_MAX_COPPER && cp_object_value(list, run, &span)
           && cp_object_layer_copper(mover->layers, cp_object_part(list, span))
               < mover->layers->copper_count) {
        run++;
    }
    size_t source = index < run ? run - 1U - index : index;
    return (bool)(cp_object_value(list, source, &span)
        && cp_object_layer_mirror(mover->layers, cp_object_part(list, span), out));
}

static CpObjectText text_of(const char *value)
{
    CpObjectText text = {value, 0U};
    while (value[text.len] != '\0') {
        text.len++;
    }
    return text;
}

/* All other lists are in the order of the layer numbers. Find the mirrored name
 * with the smallest number from *from. */
static bool next_name(const Mover *mover, CpObjectText list, size_t *from,
                      char out[CP_OBJECT_LAYER_CAP])
{
    CpObjectSpan span;
    size_t least = SIZE_MAX;
    for (size_t i = 0U; i < (size_t)CP_BOARD_MAX_LAYERS && cp_object_value(list, i, &span);
         ++i) {
        char name[CP_OBJECT_LAYER_CAP];
        size_t number = 0U;
        if (!cp_object_layer_mirror(mover->layers, cp_object_part(list, span), name)) {
            return false;
        }
        if (cp_object_layer_number(mover->layers, text_of(name), &number)
            && number >= *from && number < least) {
            least = number;
            (void)cp_copy(out, CP_OBJECT_LAYER_CAP, name);
        }
    }
    *from = least == SIZE_MAX ? *from : least + 1U;
    return (bool)(least != SIZE_MAX);
}

/* Replace the layer names in a layer or layers list. */
static bool mirror_layers(Mover *mover)
{
    size_t depth = mover->walk.depth;
    bool stacked = (bool)(mover->walk.names[depth] == CP_NAME_ZONE_LAYER_CONNECTIONS
                          || (depth > 1U && mover->walk.names[depth - 1U] == CP_NAME_VIA));
    size_t from = 0U;
    size_t number = 0U;
    CpObjectSpan range = {mover->walk.token.start, 0U};
    CpObjectWalk ahead = mover->walk;
    if (!cp_object_skip(&ahead)) {
        return damaged(mover->error);
    }
    range.end = ahead.token.start + 1U;
    CpObjectText list = cp_object_part(mover->in, range);
    for (size_t step = 0U; step <= mover->in.len; ++step) {
        char name[CP_OBJECT_LAYER_CAP];
        CpWalkEvent event = cp_object_next(&mover->walk);
        const CpBoardToken *token = &mover->walk.token;
        CpObjectSpan span = {token->start, token->start + token->len};
        if (event == CP_WALK_CLOSE) {
            return true;
        }
        if (event != CP_WALK_VALUE) {
            break;
        }
        if (token->kind == CP_BOARD_SYMBOL && cp_object_is(mover->in, span, "knockout")) {
            continue;
        }
        bool sorted = (bool)(!stacked && cp_object_layer_number(mover->layers,
            cp_object_part(mover->in, span), &number));
        if (sorted ? !next_name(mover, list, &from, name)
                   : !mirror_name(mover, list, mover->walk.index, name)) {
            return refuse(mover->error,
                "The object is on a user layer that belongs to one side. Copperline does not know its other side.");
        }
        copy_to(mover, span.start);
        cp_object_quoted_add(mover->out, name);
        skip_to(mover, span.end);
    }
    return damaged(mover->error);
}

/* Exchange the values of the front and back lists. */
static bool mirror_sides(Mover *mover)
{
    CpObjectSpan list = {mover->walk.token.start, 0U};
    CpObjectSpan front;
    CpObjectSpan back;
    if (!cp_object_skip(&mover->walk)) {
        return damaged(mover->error);
    }
    list.end = mover->walk.token.start + 1U;
    CpObjectText part = cp_object_part(mover->in, list);
    if (!cp_object_child_value(part, CP_NAME_FRONT, 0U, &front)
        || !cp_object_child_value(part, CP_NAME_BACK, 0U, &back) || front.start > back.start) {
        return refuse(mover->error, "The pad or via does not name both sides of its tenting, covering or plugging.");
    }
    copy_to(mover, list.start + front.start);
    cp_object_add(mover->out, part.data, back.start, back.end);
    skip_to(mover, list.start + front.end);
    copy_to(mover, list.start + back.start);
    cp_object_add(mover->out, part.data, front.start, front.end);
    skip_to(mover, list.start + back.end);
    return true;
}

/* Exchange the top and bottom corners of a chamfer, in the order of KiCad. */
static bool mirror_chamfer(Mover *mover)
{
    static const char *const words[4] = {"top_left", "top_right", "bottom_left",
                                         "bottom_right"};
    bool found[4] = {false, false, false, false};
    CpObjectSpan range = {0U, 0U};
    for (size_t step = 0U; step < 6U; ++step) {
        CpWalkEvent event = cp_object_next(&mover->walk);
        const CpBoardToken *token = &mover->walk.token;
        CpObjectSpan span = {token->start, token->start + token->len};
        if (event != CP_WALK_VALUE) {
            break;
        }
        range.start = step == 0U ? span.start : range.start;
        range.end = span.end;
        for (size_t i = 0U; i < 4U; ++i) {
            found[i] = (bool)(found[i] || cp_object_is(mover->in, span, words[i]));
        }
    }
    /* KiCad has pads with a chamfer of no corner. */
    if (range.end == 0U) {
        return true;
    }
    copy_to(mover, range.start);
    bool first = true;
    for (size_t i = 0U; i < 4U; ++i) {
        if (found[(i + 2U) % 4U]) {
            cp_text_add(mover->out, first ? "" : " ");
            cp_text_add(mover->out, words[i]);
            first = false;
        }
    }
    skip_to(mover, range.end);
    return true;
}

/* The words that say on which side of its anchor a text is. */
typedef struct {
    size_t across;
    size_t along;
    bool mirror;
} Justify;

static const char *const across_words[3] = {"", "left", "right"};
static const char *const along_words[3] = {"", "top", "bottom"};

static Justify read_justify(CpObjectText effects)
{
    Justify result = {0U, 0U, false};
    CpObjectSpan list;
    CpObjectSpan value;
    if (!cp_object_child(effects, CP_NAME_JUSTIFY, 0U, &list)) {
        return result;
    }
    CpObjectText words = cp_object_part(effects, list);
    for (size_t i = 0U; i < 4U && cp_object_value(words, i, &value); ++i) {
        for (size_t side = 1U; side < 3U; ++side) {
            result.across = cp_object_is(words, value, across_words[side])
                ? side : result.across;
            result.along = cp_object_is(words, value, along_words[side])
                ? side : result.along;
        }
        result.mirror = (bool)(result.mirror || cp_object_is(words, value, "mirror"));
    }
    return result;
}

static bool is_centered(CpObjectText effects)
{
    Justify justify = read_justify(effects);
    return (bool)(justify.across == 0U && justify.along == 0U);
}

static size_t other_side(size_t side)
{
    return side == 0U ? 0U : 3U - side;
}

/* Write the list as KiCad does. A centered text has no list. */
static void write_justify(CpText *out, const Justify *justify)
{
    const char *const words[3] = {across_words[justify->across],
                                  along_words[justify->along],
                                  justify->mirror ? "mirror" : ""};
    cp_text_add(out, "(justify");
    for (size_t i = 0U; i < 3U; ++i) {
        cp_text_add(out, words[i][0] == '\0' ? "" : " ");
        cp_text_add(out, words[i]);
    }
    cp_text_char(out, ')');
}

/* Change the side of the anchor, and mirror the text on the other side. */
static bool change_effects(Mover *mover, bool mirror)
{
    CpObjectSpan list = {mover->walk.token.start, 0U};
    CpObjectSpan font;
    CpObjectSpan old;
    if (!cp_object_skip(&mover->walk)) {
        return damaged(mover->error);
    }
    list.end = mover->walk.token.start + 1U;
    CpObjectText part = cp_object_part(mover->in, list);
    if (!cp_object_child(part, CP_NAME_FONT, 0U, &font)) {
        return damaged(mover->error);
    }
    Justify justify = read_justify(part);
    justify.mirror = (bool)(justify.mirror != mirror);
    if (mover->text.exchange) {
        justify.across = other_side(justify.across);
        justify.along = other_side(justify.along);
    }
    CpObjectSpan space = cp_object_with_space(part.data, font);
    if (cp_object_child(part, CP_NAME_JUSTIFY, 0U, &old)) {
        space = cp_object_with_space(part.data, old);
        copy_to(mover, list.start + space.start);
        skip_to(mover, list.start + old.end);
        space.end = old.start;
    } else {
        copy_to(mover, list.start + font.end);
        space.end = font.start;
    }
    if (justify.across != 0U || justify.along != 0U || justify.mirror) {
        cp_object_add(mover->out, part.data, space.start, space.end);
        write_justify(mover->out, &justify);
    }
    return true;
}

static bool is_text(CpObjectName name)
{
    return (bool)(name == CP_NAME_PROPERTY || name == CP_NAME_FP_TEXT
                  || name == CP_NAME_GR_TEXT || name == CP_NAME_FP_TEXT_BOX
                  || name == CP_NAME_GR_TEXT_BOX);
}

/* The angle of the letters. KiCad keeps the text of a footprint readable from
 * the bottom or the right side, unless it is unlocked. */
static int64_t draw_angle(int64_t angle, bool upright)
{
    return upright ? center_angle(angle, CP_OBJECT_TURN / 4) : cp_object_angle_turn(angle);
}

/* The angle of a text box after the movement. In a footprint it is the angle of
 * the letters without the angle of the footprint. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static int64_t box_angle(const Mover *mover, CpObjectName type, int64_t angle)
{
    if (type == CP_NAME_GR_TEXT_BOX) {
        return turn_angle(mover->motion, angle, TURN_TEXT);
    }
    int64_t footprint = mover->child ? cp_object_angle_turn(mover->old_angle)
                                     : turn_angle(mover->motion, mover->old_angle, TURN_PART);
    int64_t after = turn_angle(mover->motion, angle + mover->old_angle, TURN_TEXT)
        - center_angle(footprint, CP_OBJECT_TURN / 2);
    return after >= CP_OBJECT_TURN ? after - CP_OBJECT_TURN : after;
}

/* A text on a layer of one side is written mirrored on the back. */
static bool text_changes_side(const Mover *mover, size_t text_start)
{
    CpObjectSpan rest = {text_start, mover->in.len};
    CpObjectSpan value;
    char other[CP_OBJECT_LAYER_CAP];
    CpObjectText part = cp_object_part(mover->in, rest);
    if (!cp_object_child_value(part, CP_NAME_LAYER, 0U, &value)) {
        return false;
    }
    CpObjectText name = cp_object_part(part, value);
    return (bool)(cp_object_layer_mirror(mover->layers, name, other)
        && (cp_object_layer_copper(mover->layers, name) < mover->layers->copper_count
            || !cp_object_is(part, value, other)));
}

/* The left and right margins, or the top and bottom margins, are different. */
static bool is_uneven(CpObjectText box)
{
    CpObjectSpan span;
    CpObjectSpan values[4];
    if (!cp_object_child(box, CP_NAME_MARGINS, 0U, &span)) {
        return false;
    }
    CpObjectText margins = cp_object_part(box, span);
    for (size_t i = 0U; i < 4U; ++i) {
        if (!cp_object_value(margins, i, &values[i])) {
            return true;
        }
    }
    return (bool)(!cp_object_same(cp_object_part(margins, values[0]), cp_object_part(margins, values[2]))
        || !cp_object_same(cp_object_part(margins, values[1]), cp_object_part(margins, values[3])));
}

/* Find how the letters of a text turn. The walk is after the opening of the
 * text. A text without a position has no render cache. */
static bool enter_text(Mover *mover)
{
    TextState *state = &mover->text;
    CpObjectWalk ahead = mover->walk;
    CpObjectName name = mover->walk.names[mover->walk.depth];
    CpObjectSpan span = {mover->walk.token.start, 0U};
    CpObjectSpan value;
    PointList at = {{0, 0}, 0, 0U, {{0U, 0U}, {0U, 0U}, {0U, 0U}}};
    bool upright = false;
    state->exchange = false;
    if (!turned(mover->motion)) {
        return true;
    }
    if (!cp_object_skip(&ahead)) {
        return damaged(mover->error);
    }
    span.end = ahead.token.start + 1U;
    CpObjectText part = cp_object_part(mover->in, span);
    state->missing_angle = 0;
    state->box = (bool)(name == CP_NAME_FP_TEXT_BOX || name == CP_NAME_GR_TEXT_BOX);
    state->redrawn = (bool)(mover->motion->mirror
        && ((state->box && is_uneven(part)) || !text_changes_side(mover, span.start)));
    if (state->box) {
        bool angled = cp_object_child_value(part, CP_NAME_ANGLE, 0U, &value);
        if (angled && !cp_object_angle_parse(part.data + value.start,
                                             value.end - value.start, &at.angle)) {
            return damaged(mover->error);
        }
        state->missing_angle = angled ? 0 : box_angle(mover, name, 0);
        at.angle += name == CP_NAME_FP_TEXT_BOX ? mover->old_angle : 0;
    } else {
        if (!child_point(part, CP_NAME_AT, &at)) {
            return true;
        }
        upright = (bool)((mover->footprint || mover->child)
            && !(cp_object_child_value(part, CP_NAME_UNLOCKED, 0U, &value)
                 && cp_object_is(part, value, "yes")));
    }
    state->anchor = at.point;
    if (mover->footprint || mover->child) {
        CpObjectMotion place = {false, mover->old_angle, {0, 0}, mover->origin.x,
                                mover->origin.y};
        if (!cp_object_motion_point(&place, at.point, &state->anchor)) {
            return outside(mover->error);
        }
    }
    state->depth = mover->walk.depth;
    state->old_draw = draw_angle(at.angle, upright);
    int64_t angle = turn_angle(mover->motion, at.angle, TURN_TEXT);
    state->new_draw = draw_angle(angle, upright);
    state->exchange = (bool)(upright && !mover->child && angle >= CP_OBJECT_TURN / 2);
    state->centered = cp_object_child(part, CP_NAME_EFFECTS, 0U, &value)
        && is_centered(cp_object_part(part, value));
    state->half = (bool)(cp_object_angle_turn(state->new_draw
        - turn_angle(mover->motion, state->old_draw, TURN_TEXT)) != 0);
    return true;
}

/* Turn the cached outlines of the letters. A cache for another angle is out of
 * date. Only KiCad knows the width of a text that goes to the other side of its
 * anchor, and the place of the letters in a box at an angle between two axes.
 * Such a cache is removed: KiCad then draws the text again. */
static bool enter_cache(Mover *mover)
{
    CpObjectSpan list = {mover->walk.token.start, 0U};
    CpObjectWalk ahead = mover->walk;
    CpObjectSpan span;
    int64_t angle = 0;
    if (!turned(mover->motion)) {
        return true;
    }
    if (!cp_object_skip(&ahead)) {
        return damaged(mover->error);
    }
    list.end = ahead.token.start + 1U;
    CpObjectText part = cp_object_part(mover->in, list);
    bool known = (bool)((!mover->text.exchange || mover->text.centered)
        && (!mover->text.box || mover->motion->angle % (CP_OBJECT_TURN / 4) == 0)
        && !mover->text.redrawn);
    bool valid = (bool)(known && mover->text.depth > 0U && cp_object_value(part, 1U, &span)
        && cp_object_angle_parse(part.data + span.start, span.end - span.start, &angle)
        && cp_object_angle_turn(angle - mover->text.old_draw) == 0);
    if (!valid) {
        copy_to(mover, cp_object_with_space(mover->in.data, list).start);
        skip_to(mover, list.end);
        mover->walk = ahead;
        return true;
    }
    copy_to(mover, list.start + span.start);
    cp_object_angle_add(mover->out, mover->text.new_draw);
    skip_to(mover, list.start + span.end);
    return true;
}

/* The relative angle of a text box. KiCad does not write an angle of 0. */
static bool move_box_angle(Mover *mover)
{
    CpObjectSpan list = {mover->walk.token.start, mover->walk.token.start};
    CpObjectName parent = mover->walk.names[mover->walk.depth - 1U];
    int64_t angle = 0;
    int64_t after = 0;
    if (cp_object_next(&mover->walk) != CP_WALK_VALUE) {
        return damaged(mover->error);
    }
    const CpBoardToken *token = &mover->walk.token;
    if (!cp_object_angle_parse(mover->in.data + token->start, token->len, &angle)) {
        return damaged(mover->error);
    }
    after = box_angle(mover, parent, angle);
    size_t end = token->start + token->len;
    if (after == 0 && angle != 0) {
        copy_to(mover, cp_object_with_space(mover->in.data, list).start);
        if (!cp_object_skip(&mover->walk)) {
            return damaged(mover->error);
        }
        skip_to(mover, mover->walk.token.start + 1U);
    } else if (after != angle) {
        copy_to(mover, token->start);
        cp_object_angle_add(mover->out, after);
        skip_to(mover, end);
    }
    return true;
}

/* Write the angle of a text box that had none before its layer. */
static void add_box_angle(Mover *mover)
{
    CpObjectSpan none = {mover->walk.token.start, mover->walk.token.start};
    CpObjectSpan space = cp_object_with_space(mover->in.data, none);
    copy_to(mover, none.start);
    cp_text_add(mover->out, "(angle ");
    cp_object_angle_add(mover->out, mover->text.missing_angle);
    cp_text_char(mover->out, ')');
    cp_object_add(mover->out, mover->in.data, space.start, space.end);
    mover->text.missing_angle = 0;
}

static Space child_space(const Mover *mover)
{
    size_t depth = mover->walk.depth;
    CpObjectName name = mover->walk.names[depth];
    if (name == CP_NAME_MODEL
        || (name == CP_NAME_PROPERTY && mover->walk.names[depth - 1U] == CP_NAME_ZONE)) {
        return SPACE_FIXED;
    }
    if (depth == 1U && mover->footprint) {
        return SPACE_LOCAL;
    }
    Space parent = mover->spaces[depth - 1U];
    bool absolute = (bool)(name == CP_NAME_RENDER_CACHE || name == CP_NAME_ZONE
        || name == CP_NAME_IMAGE || name == CP_NAME_BARCODE || name == CP_NAME_DIMENSION
        || name == CP_NAME_POINT);
    return parent == SPACE_LOCAL && absolute ? SPACE_BOARD : parent;
}

static bool is_point(CpObjectName name)
{
    return (bool)(name == CP_NAME_AT || name == CP_NAME_XY || name == CP_NAME_START
                  || name == CP_NAME_MID || name == CP_NAME_END || name == CP_NAME_CENTER
                  || name == CP_NAME_OFFSET || name == CP_NAME_RECT_DELTA);
}

static bool enter_arc(Mover *mover, bool rectangle)
{
    CpObjectSpan span = {mover->walk.token.start, 0U};
    CpObjectWalk ahead = mover->walk;
    PointList start;
    PointList end;
    if (!cp_object_skip(&ahead)) {
        return damaged(mover->error);
    }
    span.end = ahead.token.start + 1U;
    CpObjectText part = cp_object_part(mover->in, span);
    if (!child_point(part, CP_NAME_START, &start) || !child_point(part, CP_NAME_END, &end)) {
        return damaged(mover->error);
    }
    mover->arc_depth = mover->walk.depth;
    mover->rectangle = rectangle;
    mover->arc_start = start.point;
    mover->arc_end = end.point;
    return true;
}

/* The items that change only when the object goes to the other side. */
static bool enter_mirrored(Mover *mover, bool *handled)
{
    size_t depth = mover->walk.depth;
    CpObjectName name = mover->walk.names[depth];
    CpObjectName parent = depth > 1U ? mover->walk.names[depth - 1U] : CP_NAME_OTHER;
    *handled = true;
    if ((name == CP_NAME_LAYER || name == CP_NAME_LAYERS
         || name == CP_NAME_ZONE_LAYER_CONNECTIONS) && parent != CP_NAME_STACKUP) {
        return mirror_layers(mover);
    }
    if (name == CP_NAME_TENTING || name == CP_NAME_COVERING || name == CP_NAME_PLUGGING) {
        return mirror_sides(mover);
    }
    if (name == CP_NAME_CHAMFER) {
        return mirror_chamfer(mover);
    }
    *handled = false;
    return name == CP_NAME_GR_ARC || name == CP_NAME_FP_ARC ? enter_arc(mover, false) : true;
}

static bool enter_list(Mover *mover, size_t *text_start)
{
    size_t depth = mover->walk.depth;
    CpObjectName name = mover->walk.names[depth];
    bool handled = false;
    mover->spaces[depth] = child_space(mover);
    bool fixed = (bool)(mover->spaces[depth] == SPACE_FIXED);
    if (name == CP_NAME_MODEL) {
        return cp_object_skip(&mover->walk) ? true : damaged(mover->error);
    }
    if (mover->text.missing_angle != 0 && name == CP_NAME_LAYER
        && depth == mover->text.depth + 1U) {
        add_box_angle(mover);
    }
    if ((name == CP_NAME_GR_RECT && depth == 1U && turned(mover->motion))
        || ((name == CP_NAME_GR_RECT || name == CP_NAME_GR_BBOX) && depth > 2U
            && mover->motion->mirror)) {
        return enter_arc(mover, true);
    }
    if (is_text(name) && !fixed) {
        *text_start = mover->walk.token.start;
        if (!enter_text(mover)) {
            return false;
        }
    }
    if (mover->motion->mirror) {
        bool valid = enter_mirrored(mover, &handled);
        if (!valid || handled) {
            return valid;
        }
    }
    if (name == CP_NAME_EFFECTS && depth > 1U && is_text(mover->walk.names[depth - 1U])) {
        bool mirror = (bool)(mover->motion->mirror && text_changes_side(mover, *text_start));
        bool exchange = (bool)(mover->text.depth == depth - 1U && mover->text.exchange);
        return mirror || exchange ? change_effects(mover, mirror) : true;
    }
    if (is_point(name) && depth > 1U && !fixed) {
        return move_point(mover);
    }
    if (name == CP_NAME_RENDER_CACHE) {
        return enter_cache(mover);
    }
    if (name == CP_NAME_ANGLE && turned(mover->motion) && depth > 1U
        && is_text(mover->walk.names[depth - 1U])) {
        return move_box_angle(mover);
    }
    return true;
}

static bool move_lists(Mover *mover)
{
    size_t text_start = 0U;
    for (size_t step = 0U; step <= mover->in.len; ++step) {
        CpWalkEvent event = cp_object_next(&mover->walk);
        if (event == CP_WALK_END) {
            copy_to(mover, mover->in.len);
            return true;
        }
        if (event == CP_WALK_BAD) {
            break;
        }
        if (event == CP_WALK_OPEN && !enter_list(mover, &text_start)) {
            return false;
        }
        if (event == CP_WALK_CLOSE) {
            mover->text.depth = mover->text.depth == mover->walk.depth
                ? 0U : mover->text.depth;
            mover->arc_depth = mover->arc_depth == mover->walk.depth ? 0U : mover->arc_depth;
        }
    }
    return damaged(mover->error);
}

/* Items of a footprint that KiCad changes in more than their position when the
 * footprint turns. */
static bool check_footprint(CpObjectText object, const CpObjectMotion *motion,
                            CpError *error)
{
    CpObjectWalk walk;
    cp_object_init(&walk, object);
    for (size_t step = 0U; step <= object.len; ++step) {
        CpWalkEvent event = cp_object_next(&walk);
        if (event == CP_WALK_END) {
            return true;
        }
        if (event == CP_WALK_BAD) {
            break;
        }
        CpObjectName name = event == CP_WALK_OPEN ? walk.names[walk.depth] : CP_NAME_OTHER;
        if (name == CP_NAME_IMAGE || name == CP_NAME_DIMENSION || name == CP_NAME_TABLE) {
            return refuse(error,
                "The footprint contains an image, a dimension or a table. Copperline cannot turn it.");
        }
        if (motion->mirror
            && (name == CP_NAME_PADSTACK || name == CP_NAME_BACKDRILL
                || name == CP_NAME_TERTIARY_DRILL || name == CP_NAME_BARCODE
                || name == CP_NAME_FRONT_POST_MACHINING
                || name == CP_NAME_BACK_POST_MACHINING)) {
            return refuse(error,
                "The footprint has a pad stack, a drill or machining from one side, or a barcode. Copperline cannot flip it.");
        }
    }
    return damaged(error);
}

/* The via differs from one side to the other in more than its layers. */
static bool has_own_sides(CpObjectText via)
{
    static const CpObjectName lists[] = {CP_NAME_PADSTACK, CP_NAME_BACKDRILL,
        CP_NAME_TERTIARY_DRILL, CP_NAME_FRONT_POST_MACHINING, CP_NAME_BACK_POST_MACHINING};
    CpObjectSpan span;
    bool found = false;
    for (size_t i = 0U; i < sizeof lists / sizeof lists[0]; ++i) {
        found = (bool)(found || cp_object_child(via, lists[i], 0U, &span));
    }
    return found;
}

static bool check_turn(CpObjectText object, CpObjectName type,
                       const CpObjectMotion *motion, CpError *error)
{
    switch (type) {
    case CP_NAME_FOOTPRINT:
        return check_footprint(object, motion, error);
    case CP_NAME_GR_RECT:
    case CP_NAME_FP_RECT:
    case CP_NAME_GR_TEXT_BOX:
    case CP_NAME_FP_TEXT_BOX:
    case CP_NAME_SEGMENT:
    case CP_NAME_ARC:
    case CP_NAME_GR_LINE:
    case CP_NAME_GR_ARC:
    case CP_NAME_GR_CIRCLE:
    case CP_NAME_GR_CURVE:
    case CP_NAME_GR_POLY:
    case CP_NAME_GR_TEXT:
    case CP_NAME_FP_LINE:
    case CP_NAME_FP_ARC:
    case CP_NAME_FP_CIRCLE:
    case CP_NAME_FP_CURVE:
    case CP_NAME_FP_POLY:
    case CP_NAME_FP_TEXT:
    case CP_NAME_PROPERTY:
    case CP_NAME_ZONE:
        return true;
    case CP_NAME_VIA:
        return !motion->mirror || !has_own_sides(object) ? true
            : refuse(error, "The via has a pad stack, or a drill or machining from one side. Copperline cannot flip it.");
    case CP_NAME_BARCODE:
    case CP_NAME_TARGET:
    case CP_NAME_POINT:
        return !motion->mirror ? true
            : refuse(error, "Copperline cannot flip an object of this type.");
    default:
        return refuse(error, "Copperline cannot turn an object of this type.");
    }
}

static bool is_movable(CpObjectName type)
{
    switch (type) {
    case CP_NAME_FOOTPRINT:
    case CP_NAME_SEGMENT:
    case CP_NAME_ARC:
    case CP_NAME_VIA:
    case CP_NAME_ZONE:
    case CP_NAME_GR_LINE:
    case CP_NAME_GR_RECT:
    case CP_NAME_GR_CIRCLE:
    case CP_NAME_GR_ARC:
    case CP_NAME_GR_CURVE:
    case CP_NAME_GR_POLY:
    case CP_NAME_GR_TEXT:
    case CP_NAME_GR_TEXT_BOX:
    case CP_NAME_TABLE:
    case CP_NAME_DIMENSION:
    case CP_NAME_IMAGE:
    case CP_NAME_BARCODE:
    case CP_NAME_TARGET:
    case CP_NAME_POINT:
        return true;
    default:
        return false;
    }
}

static bool is_part(CpObjectName type)
{
    switch (type) {
    case CP_NAME_PROPERTY:
    case CP_NAME_FP_LINE:
    case CP_NAME_FP_RECT:
    case CP_NAME_FP_CIRCLE:
    case CP_NAME_FP_ARC:
    case CP_NAME_FP_CURVE:
    case CP_NAME_FP_POLY:
    case CP_NAME_FP_TEXT:
    case CP_NAME_FP_TEXT_BOX:
    case CP_NAME_TABLE:
    case CP_NAME_DIMENSION:
    case CP_NAME_IMAGE:
    case CP_NAME_BARCODE:
    case CP_NAME_POINT:
    case CP_NAME_ZONE:
        return true;
    default:
        return false;
    }
}

static bool is_absolute(CpObjectName type)
{
    return (bool)(type == CP_NAME_ZONE || type == CP_NAME_IMAGE || type == CP_NAME_BARCODE
                  || type == CP_NAME_DIMENSION || type == CP_NAME_POINT);
}

bool cp_object_anchor(CpObjectText object, CpBoardPoint *point)
{
    PointList list;
    if (!child_point(object, CP_NAME_AT, &list)) {
        return false;
    }
    *point = list.point;
    return true;
}

bool cp_object_place(CpObjectText footprint, CpObjectPlace *place)
{
    PointList list;
    if (!child_point(footprint, CP_NAME_AT, &list)) {
        return false;
    }
    place->origin = list.point;
    place->angle = cp_object_angle_turn(list.angle);
    return true;
}

bool cp_object_unplace(const CpObjectPlace *place, CpBoardPoint point,
                       CpBoardPoint *local)
{
    static const CpBoardPoint zero = {0, 0};
    CpObjectMotion motion = {false, 0, {0, 0}, 0, 0};
    CpBoardPoint relative = zero;
    motion.angle = -place->angle;
    return (bool)(cp_object_add_nm(point.x, -(int64_t)place->origin.x, &relative.x)
                  && cp_object_add_nm(point.y, -(int64_t)place->origin.y, &relative.y)
                  && cp_object_motion_point(&motion, relative, local));
}

bool cp_object_child_anchor(CpObjectText child, const CpObjectPlace *place,
                            CpBoardPoint *point)
{
    CpObjectMotion motion = {false, 0, {0, 0}, 0, 0};
    CpBoardPoint local;
    if (!cp_object_anchor(child, &local)) {
        return false;
    }
    if (is_absolute(cp_object_type(child))) {
        *point = local;
        return true;
    }
    motion.angle = place->angle;
    motion.dx = place->origin.x;
    motion.dy = place->origin.y;
    return cp_object_motion_point(&motion, local, point);
}

/* The angle is not a multiple of 90 degrees. */
static bool is_oblique(int64_t angle)
{
    return (bool)(angle % (CP_OBJECT_TURN / 4) != 0);
}

/* Write the rectangles of an oblique object with corners at the end of the
 * output, and use this text as the object. */
static bool use_corners(CpObjectText *object, CpText *out, CpError *error)
{
    size_t start = out->len;
    if (!cp_object_add_corners(*object, out)) {
        return damaged(error);
    }
    object->data = out->data + start;
    object->len = out->len - start;
    return true;
}

/* The same for a zone or a footprint with copper on more than one layer. */
static bool use_sorted_fills(CpObjectText *object, const CpObjectLayers *layers,
                             CpText *out, CpError *error)
{
    size_t start = out->len;
    if (!cp_object_sort_fills(*object, layers, out)) {
        return damaged(error);
    }
    object->data = out->data + start;
    object->len = out->len - start;
    return true;
}

/* Text boxes of a footprint need their corners when their sides do not stay on
 * the same axes. */
static bool use_box_corners(CpObjectText *object, const CpObjectMotion *motion, int64_t angle,
                            CpText *out, CpError *error)
{
    size_t start = out->len;
    if (!motion->mirror && !is_oblique(motion->angle)) {
        return true;
    }
    if (!cp_object_split_boxes(*object, angle, out)) {
        return damaged(error);
    }
    object->data = out->data + start;
    object->len = out->len - start;
    return true;
}

/* Write the text boxes of the moved text from start as KiCad does. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool use_box_ends(const CpObjectMotion *motion, size_t start, int64_t angle,
                         CpText *out, CpError *error)
{
    CpObjectText moved = {out->data + start, out->len - start};
    size_t second = out->len;
    if (out->failed || (!motion->mirror && !is_oblique(motion->angle))) {
        return true;
    }
    if (!cp_object_join_boxes(moved, angle, out)) {
        return damaged(error);
    }
    cp_object_move_down(out, start, second);
    return true;
}

static void start_mover(Mover *mover, CpObjectText object, const CpObjectMotion *motion,
                        const CpObjectLayers *layers, CpText *out)
{
    static const TextState no_text = {0U, {0, 0}, 0, 0, false, false, false, false, false, 0};
    static const CpBoardPoint zero = {0, 0};
    mover->in = object;
    mover->out = out;
    mover->copied = 0U;
    mover->motion = motion;
    mover->layers = layers;
    mover->footprint = false;
    mover->child = false;
    mover->local = *motion;
    mover->origin = zero;
    mover->old_angle = 0;
    mover->text = no_text;
    mover->arc_depth = 0U;
    mover->rectangle = false;
    mover->arc_start = zero;
    mover->arc_end = zero;
    mover->spaces[0] = SPACE_BOARD;
    cp_object_init(&mover->walk, object);
}

bool cp_object_move(CpObjectText object, const CpObjectMotion *motion,
                    const CpObjectLayers *layers, CpText *out, CpError *error)
{
    CpObjectName type = cp_object_type(object);
    CpObjectPlace place = {{0, 0}, 0};
    CpObjectText source = object;
    size_t start = out->len;
    Mover mover;
    if (!is_movable(type)) {
        return refuse(error,
            "Copperline cannot move an object of this type. Move its members one by one.");
    }
    if (turned(motion) && !check_turn(object, type, motion, error)) {
        return false;
    }
    if (type == CP_NAME_FOOTPRINT && !cp_object_place(object, &place)) {
        return damaged(error);
    }
    int64_t old_angle = motion->mirror ? -place.angle : place.angle;
    if (is_oblique(motion->angle + old_angle) && turned(motion)
        && !use_corners(&source, out, error)) {
        return false;
    }
    if (!out->failed && type == CP_NAME_FOOTPRINT
        && !use_box_corners(&source, motion, place.angle, out, error)) {
        return false;
    }
    if (!out->failed && motion->mirror && (type == CP_NAME_ZONE || type == CP_NAME_FOOTPRINT)
        && !use_sorted_fills(&source, layers, out, error)) {
        return false;
    }
    size_t moved = out->len;
    if (out->failed) {
        return true;
    }
    start_mover(&mover, source, motion, layers, out);
    mover.error = error;
    if (type == CP_NAME_FOOTPRINT) {
        mover.footprint = true;
        mover.origin = place.origin;
        mover.old_angle = place.angle;
    }
    int64_t angle = type == CP_NAME_FOOTPRINT
        ? turn_angle(motion, place.angle, TURN_PART) : 0;
    if (!move_lists(&mover) || !use_box_ends(motion, moved, angle, out, error)) {
        return false;
    }
    cp_object_move_down(out, start, moved);
    return true;
}

bool cp_object_move_child(CpObjectText child, const CpObjectPlace *place,
                          const CpObjectMotion *motion, const CpObjectLayers *layers,
                          CpText *out, CpError *error)
{
    static const CpBoardPoint zero = {0, 0};
    CpObjectName type = cp_object_type(child);
    CpObjectPlace turn_only = {{0, 0}, place->angle};
    CpBoardPoint delta = {motion->dx, motion->dy};
    CpBoardPoint center = zero;
    CpObjectText source = child;
    size_t start = out->len;
    Mover mover;
    if (!is_part(type) || motion->mirror) {
        return refuse(error, motion->mirror
            ? "Only a complete footprint can go to the other side."
            : "Copperline cannot move this part of a footprint, for example a pad. Move the footprint.");
    }
    if (turned(motion) && !check_turn(child, type, motion, error)) {
        return false;
    }
    if ((is_oblique(motion->angle) && !use_corners(&source, out, error))
        || (!out->failed && !use_box_corners(&source, motion, place->angle, out, error))) {
        return false;
    }
    size_t moved = out->len;
    if (out->failed) {
        return true;
    }
    start_mover(&mover, source, motion, layers, out);
    mover.error = error;
    mover.child = true;
    mover.origin = place->origin;
    mover.old_angle = place->angle;
    mover.spaces[0] = is_absolute(type) ? SPACE_BOARD : SPACE_LOCAL;
    if (!cp_object_unplace(&turn_only, delta, &delta)
        || (turned(motion) && !cp_object_unplace(place, motion->center, &center))) {
        return outside(error);
    }
    mover.local.center = center;
    mover.local.dx = delta.x;
    mover.local.dy = delta.y;
    if (!move_lists(&mover) || !use_box_ends(motion, moved, place->angle, out, error)) {
        return false;
    }
    cp_object_move_down(out, start, moved);
    return true;
}
