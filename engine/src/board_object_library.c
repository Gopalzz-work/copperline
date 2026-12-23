#include "board_object.h"
#include "text.h"

/* The older lists of the KiCad libraries, and the lists that KiCad writes in
 * another form on a board. The text has passed cp_object_library_check. */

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

/* The object that starts at the walk. */
static bool ahead_part(const Reader *reader, CpObjectSpan *span)
{
    CpObjectWalk ahead = reader->walk;
    span->start = reader->walk.token.start;
    if (!cp_object_skip(&ahead)) {
        return false;
    }
    span->end = ahead.token.start + 1U;
    return true;
}

static CpObjectText unquoted(CpObjectText text)
{
    size_t quote = text.len >= 2U && text.data[0] == '"' ? 1U : 0U;
    CpObjectText value = {text.data + quote, text.len - 2U * quote};
    return value;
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
    if (!cp_object_skip(&reader->walk)) {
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
    if (!ahead_part(reader, &span) || !cp_object_skip(&reader->walk)) {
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
        event = cp_object_next(&inside);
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

/* KiCad fills a polygon, a number box and a shape without a line. */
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
    if (!ahead_part(reader, &span)) {
        return incomplete(reader->error);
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

static bool is_copper(size_t number)
{
    return number == 0U || number == 2U || (number % 2U == 0U && number <= (size_t)CP_OBJECT_LAST_INNER);
}

/* Mark the layers of the list. The index is the number of the layer. */
static void read_layers(CpObjectText list, bool found[CP_OBJECT_LAYER_NUMBERS])
{
    char name[CP_OBJECT_LAYER_CAP];
    for (size_t i = 0U; i < (size_t)CP_OBJECT_LAYER_NUMBERS; ++i) {
        found[i] = (bool)(cp_object_layer_standard(i, name) && in_list(list, name));
    }
}

static bool names_copper(CpObjectText list)
{
    bool found[CP_OBJECT_LAYER_NUMBERS];
    bool copper = false;
    read_layers(list, found);
    for (size_t i = 0U; i <= (size_t)CP_OBJECT_LAST_INNER; ++i) {
        copper = (bool)(copper || (found[i] && is_copper(i)));
    }
    return copper;
}

/* The list has each copper layer of the board. */
static bool on_all_copper(const CpObjectLayers *layers,
                          const bool found[CP_OBJECT_LAYER_NUMBERS])
{
    bool all = true;
    for (size_t i = 0U; i < layers->copper_count; ++i) {
        all = (bool)(all && found[layers->copper_number[i] % (size_t)CP_OBJECT_LAYER_NUMBERS]);
    }
    return all;
}

/* The two outer layers are the only copper layers of the board in the list. */
static bool on_outer_copper(const CpObjectLayers *layers,
                            const bool found[CP_OBJECT_LAYER_NUMBERS])
{
    bool outer = (bool)(found[0] && found[2]);
    for (size_t i = 0U; i < layers->copper_count; ++i) {
        size_t number = layers->copper_number[i] % (size_t)CP_OBJECT_LAYER_NUMBERS;
        outer = (bool)(outer && (number == 0U || number == 2U || !found[number]));
    }
    return outer;
}

static void add_layer(Reader *reader, const char *name)
{
    cp_text_char(reader->out, ' ');
    cp_object_quoted_add(reader->out, name);
}

/* KiCad writes "*.Cu" for all copper layers and for each plated hole, then the pairs
 * of layers of the two sides, and then the other layers in the order of their
 * numbers. Without "*.Cu", it keeps layers that the board does not have. */
static bool write_pad_layers(Reader *reader)
{
    static const struct {
        const char *name;
        size_t front;
        size_t back;
    } pairs[] = {
        {"*.Adhes", 9U, 11U}, {"*.Paste", 13U, 15U}, {"*.SilkS", 5U, 7U},
        {"*.Mask", 1U, 3U}, {"*.CrtYd", 31U, 29U}, {"*.Fab", 35U, 33U}
    };
    bool found[CP_OBJECT_LAYER_NUMBERS];
    char name[CP_OBJECT_LAYER_CAP];
    CpObjectSpan span;
    CpObjectSpan kind;
    if (!ahead_part(reader, &span) || !cp_object_skip(&reader->walk)
        || !cp_object_value(reader->in, 1U, &kind)) {
        return incomplete(reader->error);
    }
    read_layers(cp_object_part(reader->in, span), found);
    copy_to(reader, span.start);
    cp_text_add(reader->out, "(layers");
    bool all = (bool)(cp_object_is(reader->in, kind, "thru_hole")
                      || on_all_copper(reader->layers, found)
                      || on_outer_copper(reader->layers, found));
    if (all) {
        add_layer(reader, "*.Cu");
    }
    for (size_t i = 0U; i < sizeof pairs / sizeof pairs[0]; ++i) {
        if (found[pairs[i].front] && found[pairs[i].back]) {
            add_layer(reader, pairs[i].name);
            found[pairs[i].front] = false;
            found[pairs[i].back] = false;
        }
    }
    for (size_t i = 0U; i < (size_t)CP_OBJECT_LAYER_NUMBERS; ++i) {
        if (found[i] && !(all && is_copper(i)) && cp_object_layer_standard(i, name)) {
            add_layer(reader, name);
        }
    }
    cp_text_char(reader->out, ')');
    reader->copied = span.end;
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
    bool copper = names_copper(cp_object_part(pad, layers));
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

/* KiCad does not write the shapes of a pad or zone on a layer that the board does
 * not have. */
static bool has_layer(const Reader *reader)
{
    CpObjectSpan span;
    CpObjectSpan layer;
    if (!ahead_part(reader, &span)) {
        return true;
    }
    CpObjectText list = cp_object_part(reader->in, span);
    bool named = (bool)(cp_object_type(list) == CP_NAME_LAYER
        ? cp_object_value(list, 0U, &layer)
        : cp_object_child_value(list, CP_NAME_LAYER, 0U, &layer));
    return !named || cp_object_is(list, layer, "Inner")
        || cp_object_layer_known(reader->layers, cp_object_part(list, layer));
}

/* A layer of the pad stack that the board has moves its hole. */
static bool has_offset(const Reader *reader)
{
    CpObjectSpan span;
    CpObjectSpan layer;
    CpObjectSpan value;
    if (!cp_object_child(reader->in, CP_NAME_PADSTACK, 0U, &span)) {
        return false;
    }
    CpObjectText stack = cp_object_part(reader->in, span);
    for (size_t i = 0U; i < (size_t)CP_BOARD_MAX_LAYERS
             && cp_object_child(stack, CP_NAME_LAYER, i, &span); ++i) {
        CpObjectText list = cp_object_part(stack, span);
        if (cp_object_child(list, CP_NAME_OFFSET, 0U, &value) && cp_object_value(list, 0U, &layer)
            && (cp_object_is(list, layer, "Inner")
                || cp_object_layer_known(reader->layers, cp_object_part(list, layer)))) {
            return true;
        }
    }
    return false;
}

/* The word "oval" alone is no size. */
static bool has_size(CpObjectText drill)
{
    CpObjectSpan value;
    return (bool)(cp_object_value(drill, 1U, &value)
                  || (cp_object_value(drill, 0U, &value) && !cp_object_is(drill, value, "oval")));
}

/* KiCad writes an offset of 0 only if a layer of the pad stack has another
 * offset, and a drill list only if it has a size or an offset. */
static bool read_drill(Reader *reader)
{
    CpObjectSpan span;
    CpObjectSpan list;
    CpObjectSpan x;
    CpObjectSpan y;
    CpBoardPoint offset;
    if (!ahead_part(reader, &span)) {
        return incomplete(reader->error);
    }
    CpObjectText drill = cp_object_part(reader->in, span);
    if (!cp_object_child(drill, CP_NAME_OFFSET, 0U, &list)) {
        return has_size(drill) || drop_list(reader);
    }
    if (!cp_object_child_value(drill, CP_NAME_OFFSET, 0U, &x)
        || !cp_object_child_value(drill, CP_NAME_OFFSET, 1U, &y)
        || !cp_object_length_parse(cp_object_part(drill, x), &offset.x)
        || !cp_object_length_parse(cp_object_part(drill, y), &offset.y)) {
        return refuse(reader->error, "An offset of the library footprint is not a number.");
    }
    if (offset.x != 0 || offset.y != 0 || has_offset(reader)) {
        return true;
    }
    if (!has_size(drill)) {
        return drop_list(reader);
    }
    copy_to(reader, span.start + cp_object_with_space(drill.data, list).start);
    reader->copied = span.start + list.end;
    return cp_object_skip(&reader->walk) || incomplete(reader->error);
}

static bool read_zone_list(Reader *reader, CpObjectName name)
{
    CpObjectSpan span;
    CpObjectSpan value;
    switch (name) {
    case CP_NAME_NET_NAME:
    case CP_NAME_FILLED_AREAS_THICKNESS:
        return drop_list(reader);
    case CP_NAME_NAME:
        return !ahead_part(reader, &span)
            || !cp_object_value(cp_object_part(reader->in, span), 0U, &value)
            || !cp_object_is(cp_object_part(reader->in, span), value, "") || drop_list(reader);
    case CP_NAME_LAYER:
    case CP_NAME_LAYERS:
        return write_zone_layers(reader);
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
    if (parent == CP_NAME_PRIMITIVES
        && (name == CP_NAME_GR_CIRCLE || name == CP_NAME_GR_RECT || name == CP_NAME_GR_POLY
            || name == CP_NAME_GR_BBOX)) {
        return add_fill(reader, name);
    }
    if (parent == CP_NAME_PADSTACK || (parent == CP_NAME_ZONE && (name == CP_NAME_PROPERTY
                                                || name == CP_NAME_FILLED_POLYGON))) {
        return has_layer(reader) || drop_list(reader);
    }
    if (depth == 1U) {
        return name != CP_NAME_PAD || write_number(reader);
    }
    /* KiCad writes no lock and no net in a library. The stored letters can be for
     * another text, for example "REF**". */
    if (name == CP_NAME_LOCKED || name == CP_NAME_RENDER_CACHE
        || (depth == 2U && name == CP_NAME_NET)) {
        return drop_list(reader);
    }
    if (depth == 2U && parent == CP_NAME_ZONE) {
        return read_zone_list(reader, name);
    }
    switch (name) {
    case CP_NAME_LAYERS:
        return parent != CP_NAME_PAD || depth != 2U || write_pad_layers(reader);
    case CP_NAME_ANGLE:
        return parent != CP_NAME_FP_TEXT_BOX || drop_zero(reader);
    case CP_NAME_DRILL:
        return depth != 2U || read_drill(reader);
    case CP_NAME_KEEP_END_LAYERS:
        return parent != CP_NAME_PAD || depth != 2U || add_connections(reader);
    case CP_NAME_AT:
        return depth != 2U || (parent != CP_NAME_FP_TEXT && parent != CP_NAME_PROPERTY
                               && parent != CP_NAME_PAD) || write_angle(reader);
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
        CpWalkEvent event = cp_object_next(&reader->walk);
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

/* The names of the fields in the order of the file. */
typedef struct {
    CpObjectSpan names[CP_OBJECT_MAX_FIELDS];
    size_t count;
} Fields;

static bool add_field(CpObjectText library, CpObjectSpan field, Fields *fields)
{
    CpObjectSpan name;
    if (fields->count == (size_t)CP_OBJECT_MAX_FIELDS
        || !cp_object_value(cp_object_part(library, field), 0U, &name)) {
        return false;
    }
    name.start += field.start;
    name.end += field.start;
    fields->names[fields->count] = name;
    fields->count++;
    return true;
}

/* KiCad keeps only the last field with the same name. */
static bool is_replaced(CpObjectText library, const Fields *fields, size_t field)
{
    bool replaced = false;
    for (size_t i = field + 1U; i < fields->count && !replaced; ++i) {
        replaced = cp_object_same(cp_object_part(library, fields->names[field]),
                                  cp_object_part(library, fields->names[i]));
    }
    return replaced;
}

/* Read the next list of the footprint that is not about the file. */
static bool next_list(CpObjectWalk *walk, CpObjectText library, CpObjectSpan *span)
{
    CpWalkEvent event = cp_object_next(walk);
    for (size_t step = 0U; step <= library.len && event != CP_WALK_END && event != CP_WALK_BAD
             && (event != CP_WALK_OPEN || walk->depth != 2U || is_file_list(walk->names[2]));
         ++step) {
        event = cp_object_next(walk);
    }
    span->start = walk->token.start;
    if (event != CP_WALK_OPEN || !cp_object_skip(walk)) {
        return false;
    }
    span->end = walk->token.start + 1U;
    return true;
}

static bool read_fields(CpObjectText library, Fields *fields)
{
    CpObjectWalk walk;
    CpObjectSpan span;
    bool valid = true;
    fields->count = 0U;
    cp_object_init(&walk, library);
    for (size_t i = 0U; valid && i <= library.len && next_list(&walk, library, &span); ++i) {
        valid = (bool)(cp_object_type(cp_object_part(library, span)) != CP_NAME_PROPERTY
                       || add_field(library, span, fields));
    }
    return valid;
}

bool cp_object_library_read(CpObjectText library, const CpObjectLayers *layers, CpText *out,
                            CpError *error)
{
    Fields fields;
    CpObjectWalk walk;
    CpObjectSpan span;
    size_t copied = 0U;
    size_t field = 0U;
    if (!read_fields(library, &fields)) {
        return refuse(error, "The library footprint has too many fields.");
    }
    cp_object_init(&walk, library);
    for (size_t i = 0U; i <= library.len && next_list(&walk, library, &span); ++i) {
        Reader reader = {cp_object_part(library, span), 0U, walk, layers, out, error, NULL,
                         0U, {0U, 0U}};
        cp_object_init(&reader.walk, reader.in);
        bool empty = is_empty(&reader, reader.in);
        if (cp_object_type(reader.in) == CP_NAME_PROPERTY) {
            empty = is_replaced(library, &fields, field);
            field++;
        }
        cp_object_add(out, library.data, copied,
                      empty ? cp_object_with_space(library.data, span).start : span.start);
        copied = span.end;
        if (!empty && !read_child(&reader)) {
            return false;
        }
    }
    cp_object_add(out, library.data, copied, library.len);
    return true;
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
