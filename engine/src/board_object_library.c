#include "board_object.h"
#include "text.h"

/* A library footprint is a text that no reader has checked. This file refuses
 * a text that KiCad could not open on the board, and writes the older lists of
 * the KiCad libraries as KiCad saves them. */

enum {
    NEEDS = 4
};

typedef struct {
    CpObjectText in;
    size_t copied;
    CpObjectWalk walk;
    const CpObjectLayers *layers;
    CpText *out;
    CpError *error;
    /* A text for the end of an open list. */
    const char *ending;
    size_t end;
    CpObjectSpan indent;
} Reader;

static bool refuse(CpError *error, const char *message)
{
    return cp_object_refuse(error, "invalid_footprint", message,
        "Nothing was changed. Use a footprint that this KiCad version saved.");
}

static bool incomplete(CpError *error)
{
    return refuse(error, "The library footprint is not a complete KiCad footprint.");
}

/* The lists that KiCad needs to open an object of this type. */
typedef struct {
    CpObjectName type;
    CpObjectName needs[NEEDS];
} Needs;

static const Needs all_needs[] = {
    {CP_NAME_ARC, {CP_NAME_START, CP_NAME_MID, CP_NAME_END, CP_NAME_OTHER}},
    {CP_NAME_FP_ARC, {CP_NAME_START, CP_NAME_MID, CP_NAME_END, CP_NAME_LAYER}},
    {CP_NAME_FP_CIRCLE, {CP_NAME_CENTER, CP_NAME_END, CP_NAME_LAYER, CP_NAME_OTHER}},
    {CP_NAME_FP_CURVE, {CP_NAME_PTS, CP_NAME_LAYER, CP_NAME_OTHER, CP_NAME_OTHER}},
    {CP_NAME_FP_LINE, {CP_NAME_START, CP_NAME_END, CP_NAME_LAYER, CP_NAME_OTHER}},
    {CP_NAME_FP_POLY, {CP_NAME_PTS, CP_NAME_LAYER, CP_NAME_OTHER, CP_NAME_OTHER}},
    {CP_NAME_FP_RECT, {CP_NAME_START, CP_NAME_END, CP_NAME_LAYER, CP_NAME_OTHER}},
    {CP_NAME_FP_TEXT, {CP_NAME_AT, CP_NAME_LAYER, CP_NAME_OTHER, CP_NAME_OTHER}},
    {CP_NAME_FP_TEXT_BOX, {CP_NAME_LAYER, CP_NAME_OTHER, CP_NAME_OTHER, CP_NAME_OTHER}},
    {CP_NAME_GR_ARC, {CP_NAME_START, CP_NAME_MID, CP_NAME_END, CP_NAME_OTHER}},
    {CP_NAME_GR_BBOX, {CP_NAME_START, CP_NAME_END, CP_NAME_OTHER, CP_NAME_OTHER}},
    {CP_NAME_GR_CIRCLE, {CP_NAME_CENTER, CP_NAME_END, CP_NAME_OTHER, CP_NAME_OTHER}},
    {CP_NAME_GR_CURVE, {CP_NAME_PTS, CP_NAME_OTHER, CP_NAME_OTHER, CP_NAME_OTHER}},
    {CP_NAME_GR_LINE, {CP_NAME_START, CP_NAME_END, CP_NAME_OTHER, CP_NAME_OTHER}},
    {CP_NAME_GR_POLY, {CP_NAME_PTS, CP_NAME_OTHER, CP_NAME_OTHER, CP_NAME_OTHER}},
    {CP_NAME_GR_RECT, {CP_NAME_START, CP_NAME_END, CP_NAME_OTHER, CP_NAME_OTHER}},
    {CP_NAME_GROUP, {CP_NAME_MEMBERS, CP_NAME_OTHER, CP_NAME_OTHER, CP_NAME_OTHER}},
    {CP_NAME_PAD, {CP_NAME_AT, CP_NAME_SIZE, CP_NAME_LAYER, CP_NAME_OTHER}},
    {CP_NAME_POINT, {CP_NAME_AT, CP_NAME_SIZE, CP_NAME_LAYER, CP_NAME_OTHER}},
    {CP_NAME_ZONE, {CP_NAME_LAYER, CP_NAME_POLYGON, CP_NAME_OTHER, CP_NAME_OTHER}}
};

static bool is_one_of(CpObjectText object, size_t index, const char *const words[],
                      size_t count)
{
    CpObjectSpan value;
    bool found = false;
    if (!cp_object_value(object, index, &value)) {
        return false;
    }
    for (size_t i = 0U; i < count; ++i) {
        found = (bool)(found || cp_object_is(object, value, words[i]));
    }
    return found;
}

static bool check_words(CpObjectText object, CpObjectName type)
{
    static const char *const kinds[] = {"thru_hole", "smd", "connect", "np_thru_hole"};
    static const char *const shapes[] = {"circle", "rect", "roundrect", "oval", "trapezoid",
                                         "custom"};
    static const char *const texts[] = {"user", "reference", "value"};
    CpObjectSpan value;
    if (type == CP_NAME_PAD) {
        return is_one_of(object, 1U, kinds, sizeof kinds / sizeof kinds[0])
            && is_one_of(object, 2U, shapes, sizeof shapes / sizeof shapes[0]);
    }
    if (type == CP_NAME_FP_TEXT) {
        return is_one_of(object, 0U, texts, sizeof texts / sizeof texts[0])
            && cp_object_value(object, 1U, &value);
    }
    return type != CP_NAME_FP_TEXT_BOX || cp_object_child(object, CP_NAME_START, 0U, &value)
        || cp_object_child(object, CP_NAME_PTS, 0U, &value);
}

/* The object that starts at the walk. */
static bool ahead_part(const Reader *reader, CpObjectSpan *span)
{
    CpObjectWalk ahead = reader->walk;
    span->start = reader->walk.token.start;
    if (!cp_walk_skip(&ahead)) {
        return false;
    }
    span->end = ahead.token.start + 1U;
    return true;
}

static bool check_object(const Reader *reader, CpObjectName type)
{
    CpObjectSpan span;
    size_t i = 0U;
    while (i < sizeof all_needs / sizeof all_needs[0] && all_needs[i].type != type) {
        i++;
    }
    if (i == sizeof all_needs / sizeof all_needs[0]) {
        return true;
    }
    if (!ahead_part(reader, &span)) {
        return incomplete(reader->error);
    }
    CpObjectText object = cp_object_part(reader->in, span);
    bool valid = check_words(object, type);
    for (size_t need = 0U; need < (size_t)NEEDS && valid; ++need) {
        CpObjectName name = all_needs[i].needs[need];
        valid = (bool)(name == CP_NAME_OTHER || cp_object_child(object, name, 0U, &span)
            || (name == CP_NAME_LAYER && cp_object_child(object, CP_NAME_LAYERS, 0U, &span)));
    }
    return valid ? true : incomplete(reader->error);
}

/* A point has two numbers. */
static bool check_point(const Reader *reader)
{
    CpObjectSpan span;
    CpObjectSpan value;
    int32_t nm = 0;
    if (!ahead_part(reader, &span)) {
        return incomplete(reader->error);
    }
    CpObjectText list = cp_object_part(reader->in, span);
    for (size_t i = 0U; i < 2U; ++i) {
        if (!cp_object_value(list, i, &value)
            || !cp_object_length_parse(cp_object_part(list, value), &nm)) {
            return refuse(reader->error, "A point of the library footprint has no two numbers.");
        }
    }
    return true;
}

static CpObjectText unquoted(CpObjectText text)
{
    size_t quote = text.len >= 2U && text.data[0] == '"' ? 1U : 0U;
    CpObjectText value = {text.data + quote, text.len - 2U * quote};
    return value;
}

static bool same_text(CpObjectText text, const char *value, size_t len)
{
    CpObjectText other = {value, len};
    return cp_object_same(text, other);
}

/* A layer name that KiCad always knows, for example "User.12" or "*.Mask". */
static bool is_kicad_layer(CpObjectText token)
{
    static const char *const kinds[] = {"Cu", "Adhes", "Paste", "SilkS", "Mask", "CrtYd", "Fab"};
    static const char *const others[] = {"Dwgs.User", "Cmts.User", "Eco1.User", "Eco2.User",
                                         "Edge.Cuts", "Margin"};
    CpObjectText name = unquoted(token);
    size_t dot = 0U;
    while (dot < name.len && name.data[dot] != '.') {
        dot++;
    }
    CpObjectText side = {name.data, dot};
    CpObjectSpan all = {0U, name.len};
    bool sided = (bool)(same_text(side, "F", 1U) || same_text(side, "B", 1U)
                        || same_text(side, "*", 1U) || same_text(side, "F&B", 3U));
    for (size_t i = 0U; i < sizeof others / sizeof others[0]; ++i) {
        if (cp_object_is(name, all, others[i])) {
            return true;
        }
    }
    if (dot + 1U >= name.len) {
        return false;
    }
    CpObjectSpan rest = {dot + 1U, name.len};
    for (size_t i = 0U; sided && i < sizeof kinds / sizeof kinds[0]; ++i) {
        if (cp_object_is(name, rest, kinds[i])) {
            return true;
        }
    }
    bool digits = true;
    size_t number = 0U;
    bool user = same_text(side, "User", 4U);
    size_t first = user ? dot + 1U : 2U;
    size_t last = user ? name.len : dot;
    for (size_t i = first; i < last; ++i) {
        digits = (bool)(digits && name.data[i] >= '0' && name.data[i] <= '9' && last - first < 3U);
        number = digits ? number * 10U + (size_t)(name.data[i] - '0') : number;
    }
    bool inner = (bool)(dot > 2U && name.data[0] == 'I' && name.data[1] == 'n'
                        && cp_object_is(name, rest, "Cu"));
    return (bool)(digits && (user || inner) && number > 0U && number <= (user ? 45U : 30U));
}

/* All names of a layer list. The words of a list that are no names stay. */
static bool check_layers(const Reader *reader)
{
    CpObjectSpan span;
    CpObjectSpan value;
    if (!ahead_part(reader, &span)) {
        return incomplete(reader->error);
    }
    CpObjectText list = cp_object_part(reader->in, span);
    size_t i = 0U;
    for (; i <= (size_t)CP_BOARD_MAX_LAYERS && cp_object_value(list, i, &value); ++i) {
        CpObjectText name = cp_object_part(list, value);
        if (!cp_object_layer_known(reader->layers, name) && !is_kicad_layer(name)
            && !(i > 0U && same_text(name, "knockout", 8U))) {
            return refuse(reader->error, "The library footprint uses a layer that KiCad does not know.");
        }
    }
    return i > 0U && i <= (size_t)CP_BOARD_MAX_LAYERS ? true : incomplete(reader->error);
}

static void copy_to(Reader *reader, size_t position)
{
    cp_object_add(reader->out, reader->in.data, reader->copied, position);
    reader->copied = position;
}

/* Do not copy the list at the walk. */
static bool drop_list(Reader *reader)
{
    CpObjectSpan none = {reader->walk.token.start, reader->walk.token.start};
    copy_to(reader, cp_object_with_space(reader->in.data, none).start);
    if (!cp_walk_skip(&reader->walk)) {
        return incomplete(reader->error);
    }
    reader->copied = reader->walk.token.start + 1U;
    return true;
}

/* "*.Cu" is each copper layer, and "F&B.Cu" the two outer ones. */
static bool names_layer(CpObjectText token, const char *layer)
{
    CpObjectText name = unquoted(token);
    CpObjectSpan all = {0U, name.len};
    size_t skip = name.len > 2U && name.data[0] == '*' ? 1U : 0U;
    bool outer = (bool)(name.len > 4U && name.data[0] == 'F' && name.data[1] == '&'
                        && (layer[0] == 'F' || layer[0] == 'B') && layer[1] == '.');
    skip = outer ? 3U : skip;
    if (skip == 0U) {
        return cp_object_is(name, all, layer);
    }
    size_t dot = 0U;
    while (layer[dot] != '\0' && layer[dot] != '.') {
        dot++;
    }
    CpObjectSpan rest = {skip, name.len};
    return cp_object_is(name, rest, &layer[dot]);
}

static bool in_list(CpObjectText list, const char *layer)
{
    CpObjectSpan value;
    for (size_t i = 0U; i < (size_t)CP_BOARD_MAX_LAYERS && cp_object_value(list, i, &value);
         ++i) {
        if (names_layer(cp_object_part(list, value), layer)) {
            return true;
        }
    }
    return false;
}

/* Find the layer of the list with the smallest number from *from. */
static const char *next_layer(const Reader *reader, CpObjectText list, size_t *from)
{
    const CpObjectLayers *layers = reader->layers;
    const char *found = NULL;
    size_t least = SIZE_MAX;
    for (size_t i = 0U; i < layers->copper_count + layers->other_count; ++i) {
        bool copper = (bool)(i < layers->copper_count);
        size_t other = copper ? 0U : i - layers->copper_count;
        size_t number = copper ? layers->copper_number[i] : layers->other_number[other];
        const char *name = copper ? layers->copper[i] : layers->other[other];
        if (number >= *from && number < least && in_list(list, name)) {
            least = number;
            found = name;
        }
    }
    *from = found == NULL ? *from : least + 1U;
    return found;
}

/* KiCad writes the layers of a zone that the board has. */
static bool write_zone_layers(Reader *reader)
{
    CpObjectSpan span;
    if (!ahead_part(reader, &span) || !cp_walk_skip(&reader->walk)) {
        return incomplete(reader->error);
    }
    CpObjectText list = cp_object_part(reader->in, span);
    size_t from = 0U;
    const char *name = next_layer(reader, list, &from);
    size_t second = from;
    copy_to(reader, span.start);
    cp_text_add(reader->out, name == NULL || next_layer(reader, list, &second) == NULL
        ? "(layer" : "(layers");
    for (size_t i = 0U; i < (size_t)CP_BOARD_MAX_LAYERS && name != NULL; ++i) {
        cp_text_char(reader->out, ' ');
        cp_object_quoted_add(reader->out, name);
        name = next_layer(reader, list, &from);
    }
    cp_text_char(reader->out, ')');
    reader->copied = span.end;
    return true;
}

/* A rule area only for layers that the board does not have has no effect, and
 * KiCad does not write an empty description. */
static bool is_empty(const Reader *reader, CpObjectText child)
{
    CpObjectName type = cp_object_type(child);
    CpObjectSpan span;
    size_t from = 0U;
    if (type == CP_NAME_DESCR || type == CP_NAME_TAGS) {
        return cp_object_value(child, 0U, &span) && cp_object_is(child, span, "");
    }
    return type == CP_NAME_ZONE
        && (cp_object_child(child, CP_NAME_LAYERS, 0U, &span)
            || cp_object_child(child, CP_NAME_LAYER, 0U, &span))
        && next_layer(reader, cp_object_part(child, span), &from) == NULL;
}

/* Add a list at the end of the list at the walk, on a line of its own. The text
 * is written when the walk comes there. */
static bool add_at_end(Reader *reader, const char *value)
{
    CpObjectSpan span;
    CpObjectWalk inside = reader->walk;
    CpWalkEvent event = CP_WALK_VALUE;
    if (!ahead_part(reader, &span)) {
        return incomplete(reader->error);
    }
    for (size_t step = 0U; step <= span.end - span.start && event == CP_WALK_VALUE; ++step) {
        event = cp_walk_next(&inside);
    }
    CpObjectSpan none = {inside.token.start, inside.token.start};
    reader->end = span.end - 1U;
    reader->ending = value;
    /* The white space before the first list in it. */
    reader->indent = cp_object_with_space(reader->in.data, none);
    return true;
}

static void write_ending(Reader *reader)
{
    CpObjectSpan none = {reader->end, reader->end};
    CpObjectText space = cp_object_part(reader->in, reader->indent);
    copy_to(reader, cp_object_with_space(reader->in.data, none).start);
    cp_text_add(reader->out, space.len == 0U ? " " : "");
    cp_object_add(reader->out, space.data, 0U, space.len);
    cp_text_add(reader->out, reader->ending);
    reader->ending = NULL;
}

/* KiCad fills a polygon and a shape without a line. */
static bool add_fill(Reader *reader, CpObjectName type)
{
    CpObjectSpan span;
    CpObjectSpan value;
    int32_t width = 0;
    if (!ahead_part(reader, &span)) {
        return incomplete(reader->error);
    }
    CpObjectText shape = cp_object_part(reader->in, span);
    if (cp_object_child(shape, CP_NAME_FILL, 0U, &value)) {
        return true;
    }
    bool line = (bool)(type != CP_NAME_GR_POLY
        && cp_object_child_value(shape, CP_NAME_WIDTH, 0U, &value)
        && cp_object_length_parse(cp_object_part(shape, value), &width) && width > 0);
    return add_at_end(reader, line ? "(fill no)" : "(fill yes)");
}

/* KiCad writes the angle of a text or pad from 0 to less than one turn. */
static bool write_angle(Reader *reader)
{
    CpObjectSpan span;
    CpObjectSpan value;
    int64_t angle = 0;
    if (!check_point(reader) || !ahead_part(reader, &span)) {
        return false;
    }
    CpObjectText list = cp_object_part(reader->in, span);
    if (!cp_object_value(list, 2U, &value)) {
        return true;
    }
    if (!cp_object_angle_parse(list.data + value.start, value.end - value.start, &angle)) {
        return refuse(reader->error, "An angle of the library footprint is not a number.");
    }
    if (cp_object_angle_turn(angle) != angle) {
        copy_to(reader, span.start + value.start);
        cp_object_angle_add(reader->out, cp_object_angle_turn(angle));
        reader->copied = span.start + value.end;
    }
    return true;
}

/* A pad without copper has no number, because it connects nothing. */
static bool write_number(Reader *reader)
{
    CpObjectSpan span;
    CpObjectSpan number;
    CpObjectSpan kind;
    CpObjectSpan layers;
    if (!ahead_part(reader, &span)) {
        return incomplete(reader->error);
    }
    CpObjectText pad = cp_object_part(reader->in, span);
    if (!cp_object_value(pad, 0U, &number) || !cp_object_value(pad, 1U, &kind)
        || (!cp_object_child(pad, CP_NAME_LAYERS, 0U, &layers)
            && !cp_object_child(pad, CP_NAME_LAYER, 0U, &layers))) {
        return incomplete(reader->error);
    }
    CpObjectText list = cp_object_part(pad, layers);
    bool copper = false;
    for (size_t i = 0U; i < reader->layers->copper_count && !copper; ++i) {
        copper = in_list(list, reader->layers->copper[i]);
    }
    if (!copper || cp_object_is(pad, kind, "np_thru_hole")) {
        copy_to(reader, span.start + number.start);
        cp_text_add(reader->out, "\"\"");
        reader->copied = span.start + number.end;
    }
    return true;
}

/* KiCad does not write an angle of zero for a text box. */
static bool drop_zero(Reader *reader)
{
    CpObjectSpan span;
    CpObjectSpan value;
    int64_t angle = 0;
    if (!ahead_part(reader, &span)) {
        return incomplete(reader->error);
    }
    CpObjectText list = cp_object_part(reader->in, span);
    if (!cp_object_value(list, 0U, &value)
        || !cp_object_angle_parse(list.data + value.start, value.end - value.start, &angle)) {
        return refuse(reader->error, "An angle of the library footprint is not a number.");
    }
    return angle != 0 || drop_list(reader);
}

/* On a board, KiCad writes the zone connections of a pad that is not on all
 * copper layers. The list is empty until the zones are filled. */
static bool add_connections(Reader *reader)
{
    CpObjectSpan span;
    CpObjectSpan value;
    if (!cp_object_child_value(reader->in, CP_NAME_REMOVE_UNUSED_LAYERS, 0U, &value)
        || !cp_object_is(reader->in, value, "yes")
        || cp_object_child(reader->in, CP_NAME_ZONE_LAYER_CONNECTIONS, 0U, &value)) {
        return true;
    }
    if (!ahead_part(reader, &span)) {
        return incomplete(reader->error);
    }
    copy_to(reader, span.end);
    value.start = span.start;
    value.end = span.start;
    value = cp_object_with_space(reader->in.data, value);
    cp_object_add(reader->out, reader->in.data, value.start, value.end);
    cp_text_add(reader->out, "(zone_layer_connections)");
    return true;
}

static bool read_zone_list(Reader *reader, CpObjectName name)
{
    CpObjectSpan span;
    CpObjectSpan value;
    switch (name) {
    case CP_NAME_NET:
    case CP_NAME_NET_NAME:
    case CP_NAME_FILLED_AREAS_THICKNESS:
        return drop_list(reader);
    case CP_NAME_NAME:
        return !ahead_part(reader, &span)
            || !cp_object_value(cp_object_part(reader->in, span), 0U, &value)
            || !cp_object_is(cp_object_part(reader->in, span), value, "") || drop_list(reader);
    case CP_NAME_LAYER:
    case CP_NAME_LAYERS:
        return check_layers(reader) && write_zone_layers(reader);
    case CP_NAME_FILL:
        if (!ahead_part(reader, &span)) {
            return incomplete(reader->error);
        }
        return cp_object_child(cp_object_part(reader->in, span), CP_NAME_ISLAND_REMOVAL_MODE,
                               0U, &value)
            ? true : add_at_end(reader, "(island_removal_mode 0)");
    default:
        return true;
    }
}

static bool read_list(Reader *reader)
{
    size_t depth = reader->walk.depth;
    CpObjectName name = reader->walk.names[depth];
    CpObjectName parent = reader->walk.names[depth - 1U];
    if (!check_object(reader, name)) {
        return false;
    }
    if (parent == CP_NAME_PRIMITIVES
        && (name == CP_NAME_GR_CIRCLE || name == CP_NAME_GR_RECT || name == CP_NAME_GR_POLY)) {
        return add_fill(reader, name);
    }
    if (depth == 1U) {
        return name != CP_NAME_PAD || write_number(reader);
    }
    if (depth == 2U && parent == CP_NAME_ZONE) {
        return read_zone_list(reader, name);
    }
    switch (name) {
    case CP_NAME_ANGLE:
        return parent != CP_NAME_FP_TEXT_BOX || drop_zero(reader);
    case CP_NAME_KEEP_END_LAYERS:
        return parent != CP_NAME_PAD || depth != 2U || add_connections(reader);
    case CP_NAME_LAYER:
    case CP_NAME_LAYERS:
        return check_layers(reader);
    case CP_NAME_AT:
        return depth == 2U && (parent == CP_NAME_FP_TEXT || parent == CP_NAME_PROPERTY
                               || parent == CP_NAME_PAD)
            ? write_angle(reader) : check_point(reader);
    case CP_NAME_START:
    case CP_NAME_MID:
    case CP_NAME_END:
    case CP_NAME_CENTER:
    case CP_NAME_XY:
        return check_point(reader);
    default:
        return true;
    }
}

static bool read_child(Reader *reader)
{
    CpObjectName type = cp_object_type(reader->in);
    if (type == CP_NAME_MODEL || type == CP_NAME_EMBEDDED_FILES) {
        copy_to(reader, reader->in.len);
        return true;
    }
    if (type == CP_NAME_SOLDER_PASTE_RATIO) {
        CpObjectSpan value;
        bool valid = cp_object_value(reader->in, 0U, &value);
        cp_text_add(reader->out, "(solder_paste_margin_ratio ");
        cp_object_add(reader->out, reader->in.data, value.start, valid ? value.end : value.start);
        cp_text_char(reader->out, ')');
        return valid ? true : incomplete(reader->error);
    }
    for (size_t step = 0U; step <= reader->in.len; ++step) {
        CpWalkEvent event = cp_walk_next(&reader->walk);
        if (event == CP_WALK_END) {
            copy_to(reader, reader->in.len);
            return true;
        }
        if (event == CP_WALK_BAD) {
            break;
        }
        if (event == CP_WALK_OPEN && !read_list(reader)) {
            return false;
        }
        if (event == CP_WALK_CLOSE && reader->ending != NULL
            && reader->walk.token.start == reader->end) {
            write_ending(reader);
        }
    }
    return incomplete(reader->error);
}

static bool is_file_list(CpObjectName name)
{
    return (bool)(name == CP_NAME_VERSION || name == CP_NAME_GENERATOR
                  || name == CP_NAME_GENERATOR_VERSION || name == CP_NAME_LAYER);
}

/* The text has one footprint and nothing after it. */
static bool is_complete(CpObjectText library)
{
    CpObjectWalk walk;
    cp_walk_init(&walk, library);
    return (bool)(cp_walk_next(&walk) == CP_WALK_OPEN && cp_walk_skip(&walk)
                  && cp_walk_next(&walk) == CP_WALK_END);
}

bool cp_object_library_read(CpObjectText library, const CpObjectLayers *layers, CpText *out,
                            CpError *error)
{
    CpObjectWalk walk;
    size_t copied = 0U;
    size_t fields = 0U;
    if (!is_complete(library)) {
        return refuse(error, "The library text is not exactly one footprint.");
    }
    cp_walk_init(&walk, library);
    for (size_t step = 0U; step <= library.len; ++step) {
        CpWalkEvent event = cp_walk_next(&walk);
        CpObjectSpan span = {walk.token.start, 0U};
        if (event == CP_WALK_END) {
            cp_object_add(out, library.data, copied, library.len);
            return true;
        }
        if (event == CP_WALK_BAD) {
            break;
        }
        if (event != CP_WALK_OPEN || walk.depth != 2U || is_file_list(walk.names[2])) {
            continue;
        }
        if (!cp_walk_skip(&walk)) {
            break;
        }
        span.end = walk.token.start + 1U;
        Reader reader = {cp_object_part(library, span), 0U, walk, layers, out, error, NULL,
                         0U, {0U, 0U}};
        cp_walk_init(&reader.walk, reader.in);
        bool empty = is_empty(&reader, reader.in);
        cp_object_add(out, library.data, copied,
                      empty ? cp_object_with_space(library.data, span).start : span.start);
        copied = span.end;
        fields += walk.names[2] == CP_NAME_PROPERTY ? 1U : 0U;
        if (fields > (size_t)CP_OBJECT_MAX_FIELDS) {
            return refuse(error, "The library footprint has too many fields.");
        }
        if (!empty && !read_child(&reader)) {
            return false;
        }
    }
    return incomplete(error);
}

/* The records are equal in length, so the order of their bytes is the order of
 * the UUIDs. */
static bool is_before(const char *left, const char *right)
{
    for (size_t i = 0U; i < (size_t)CP_OBJECT_UUID_RECORD; ++i) {
        if (left[i] != right[i]) {
            return (bool)(left[i] < right[i]);
        }
    }
    return false;
}

static void exchange(char *left, char *right)
{
    for (size_t i = 0U; i < (size_t)CP_OBJECT_UUID_RECORD; ++i) {
        char byte = left[i];
        left[i] = right[i];
        right[i] = byte;
    }
}

/* Move a record down to its place in the heap of count records. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void sift(char *records, size_t root, size_t count)
{
    const size_t size = (size_t)CP_OBJECT_UUID_RECORD;
    size_t parent = root;
    for (size_t child = parent * 2U + 1U; child < count; child = parent * 2U + 1U) {
        if (child + 1U < count
            && is_before(&records[child * size], &records[(child + 1U) * size])) {
            child++;
        }
        if (!is_before(&records[parent * size], &records[child * size])) {
            return;
        }
        exchange(&records[parent * size], &records[child * size]);
        parent = child;
    }
}

void cp_object_uuids_sort(char *records, size_t count)
{
    for (size_t i = count / 2U; i > 0U; --i) {
        sift(records, i - 1U, count);
    }
    for (size_t end = count; end > 1U; --end) {
        exchange(records, &records[(end - 1U) * (size_t)CP_OBJECT_UUID_RECORD]);
        sift(records, 0U, end - 1U);
    }
}

size_t cp_object_uuids_count(const char *records, size_t count, const char *record)
{
    size_t low = 0U;
    size_t high = count;
    while (low < high) {
        size_t middle = low + (high - low) / 2U;
        if (is_before(&records[middle * (size_t)CP_OBJECT_UUID_RECORD], record)) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    size_t found = 0U;
    while (found < 2U && low + found < count
           && !is_before(record, &records[(low + found) * (size_t)CP_OBJECT_UUID_RECORD])) {
        found++;
    }
    return found;
}
