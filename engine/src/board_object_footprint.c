#include "board_object.h"
#include "text.h"

enum {
    UUID_TEXT = 48,
    ATTRIBUTES = 8,
    MAX_ATTRIBUTES = 16
};

typedef struct {
    CpObjectText old;
    const CpObjectReplacement *request;
    CpObjectPads *pads;
    const CpObjectLayers *layers;
    CpText *out;
    CpError *error;
    size_t serial;
    /* The checked text of the library footprint. */
    CpObjectText library;
    const char *table;
    size_t table_count;
} Builder;

static bool refuse(CpError *error, const char *reason, const char *message)
{
    return cp_object_refuse(error, reason, message,
        "Nothing was changed. Use a footprint that this KiCad version saved and that has a pad for each connected pad number.");
}

static bool incomplete(const Builder *builder)
{
    return refuse(builder->error, "invalid_footprint",
                  "The library footprint is not a complete KiCad footprint.");
}

/* Copy a part of the library text. The lines get one more tab, and carriage
 * returns are removed: the batch writes the line ends of the board. */
static void copy_part(Builder *builder, CpObjectText text, size_t start, size_t end)
{
    bool quoted = false;
    for (size_t i = start; i < end; ++i) {
        char c = text.data[i];
        if (quoted && c == '\\' && i + 1U < end) {
            cp_text_char(builder->out, c);
            i++;
            c = text.data[i];
        } else if (c == '"') {
            quoted = (bool)!quoted;
        } else if (!quoted && c == '\r') {
            continue;
        }
        cp_text_char(builder->out, c);
        if (!quoted && c == '\n') {
            cp_text_char(builder->out, '\t');
        }
    }
}

/* The new UUID of an object of the library. The letters of the old UUID can be
 * large or small. */
static void add_uuid(Builder *builder, CpObjectText label, size_t number)
{
    char uuid[CP_OBJECT_UUID_CAP];
    char small[UUID_TEXT];
    size_t len = 0U;
    for (size_t i = 0U; i < label.len && len < sizeof small; ++i) {
        char c = label.data[i];
        if (c != '"') {
            small[len] = (char)(c >= 'A' && c <= 'F' ? c - 'A' + 'a' : c);
            len++;
        }
    }
    CpObjectText text = {small, len};
    cp_object_uuid_make(uuid, builder->request->seed, text, number);
    cp_object_quoted_add(builder->out, uuid);
}

/* Some KiCad library footprints use a UUID for two objects. On the board each
 * object needs its own UUID. */
static void add_own_uuid(Builder *builder, CpObjectText label)
{
    static const CpObjectText none = {"", 0U};
    CpText *out = builder->out;
    size_t record = out->len;
    cp_text_char(out, ' ');
    add_uuid(builder, label, 0U);
    if (out->failed) {
        return;
    }
    if (cp_object_uuids_count(builder->table, builder->table_count, out->data + record) > 1U) {
        out->len = record;
        builder->serial++;
        cp_text_char(out, ' ');
        add_uuid(builder, none, builder->serial);
    }
    if (!out->failed) {
        /* The library text already has the space. */
        cp_object_move_down(out, record, record + 1U);
    }
}

static void add_uuid_list(Builder *builder)
{
    static const CpObjectText none = {"", 0U};
    builder->serial++;
    cp_text_add(builder->out, "(uuid ");
    add_uuid(builder, none, builder->serial);
    cp_text_char(builder->out, ')');
}

static bool has_uuid(CpObjectName type)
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
    case CP_NAME_PAD:
    case CP_NAME_ZONE:
    case CP_NAME_GROUP:
        return true;
    default:
        return false;
    }
}

/* Read the pads of the old footprint. */
static bool read_pads(CpObjectText old, CpObjectPads *pads)
{
    static const CpObjectSpan none = {0U, 0U};
    CpObjectWalk walk;
    pads->count = 0U;
    cp_object_init(&walk, old);
    for (size_t step = 0U; step <= old.len; ++step) {
        CpWalkEvent event = cp_object_next(&walk);
        if (event == CP_WALK_END) {
            return true;
        }
        if (event == CP_WALK_BAD) {
            break;
        }
        if (event != CP_WALK_OPEN || walk.depth < 2U) {
            continue;
        }
        CpObjectName name = walk.names[2];
        size_t start = walk.token.start;
        if (!cp_object_skip(&walk)) {
            break;
        }
        if (name != CP_NAME_PAD) {
            continue;
        }
        CpObjectSpan span = {start, walk.token.start + 1U};
        CpObjectText pad = cp_object_part(old, span);
        CpObjectPad *item = &pads->items[pads->count];
        if (pads->count + 1U >= (size_t)CP_OBJECT_MAX_PADS
            || !cp_object_value(pad, 0U, &item->number)) {
            break;
        }
        item->net = cp_object_child(pad, CP_NAME_NET, 0U, &item->net) ? item->net : none;
        item->function = cp_object_child(pad, CP_NAME_PINFUNCTION, 0U, &item->function)
            ? item->function : none;
        item->type = cp_object_child(pad, CP_NAME_PINTYPE, 0U, &item->type)
            ? item->type : none;
        CpObjectSpan *const parts[4] = {&item->number, &item->net, &item->function,
                                        &item->type};
        for (size_t i = 0U; i < 4U; ++i) {
            bool empty = (bool)(parts[i]->end == 0U);
            parts[i]->start += empty ? 0U : start;
            parts[i]->end += empty ? 0U : start;
        }
        item->used = false;
        pads->count++;
    }
    return false;
}

/* A net list without a name, such as (net ""), is no net. */
static bool connected(CpObjectText old, const CpObjectPad *pad)
{
    CpObjectSpan value;
    if (pad->net.end == 0U) {
        return false;
    }
    CpObjectText net = cp_object_part(old, pad->net);
    return (bool)(cp_object_value(net, 0U, &value) && !cp_object_is(net, value, ""));
}

static void add_list(Builder *builder, CpObjectSpan span)
{
    if (span.end > 0U) {
        cp_text_add(builder->out, "\n\t\t\t");
        cp_object_add(builder->out, builder->old.data, span.start, span.end);
    }
}

/* Give a new pad the net and pin names of the old pads with its number. As in
 * KiCad, a pad without a number has no net. */
static bool add_nets(Builder *builder, CpObjectText pad)
{
    CpObjectText old = builder->old;
    const CpObjectPad *source = NULL;
    const CpObjectPad *spare = NULL;
    CpObjectSpan number;
    if (!cp_object_value(pad, 0U, &number)) {
        return refuse(builder->error, "invalid_footprint", "A pad of the library footprint has no number.");
    }
    if (cp_object_is(pad, number, "")) {
        return true;
    }
    for (size_t i = 0U; i < builder->pads->count; ++i) {
        CpObjectPad *item = &builder->pads->items[i];
        if (!cp_object_same(cp_object_part(old, item->number), cp_object_part(pad, number))) {
            continue;
        }
        item->used = true;
        if (!connected(old, item)) {
            spare = spare == NULL ? item : spare;
            continue;
        }
        if (source != NULL && !cp_object_same(cp_object_part(old, source->net),
                                              cp_object_part(old, item->net))) {
            return refuse(builder->error, "pad_net_unclear",
                "Pads of the old footprint with the same number have different nets.");
        }
        source = source == NULL ? item : source;
    }
    if (source != NULL) {
        add_list(builder, source->net);
    }
    /* A pad without a net can have the name and type of its pin. */
    source = source == NULL ? spare : source;
    if (source != NULL) {
        add_list(builder, source->function);
        add_list(builder, source->type);
    }
    return true;
}

static bool is_filter(CpObjectText child)
{
    CpObjectSpan name;
    return (bool)(cp_object_value(child, 0U, &name)
                  && cp_object_is(child, name, "ki_fp_filters"));
}

/* The place in the child where KiCad writes its UUID. The end of the child is
 * also correct for KiCad. */
static size_t uuid_place(CpObjectText child, CpObjectName type)
{
    CpObjectSpan span;
    if (!has_uuid(type) || cp_object_child(child, CP_NAME_UUID, 0U, &span)) {
        return SIZE_MAX;
    }
    /* The filter field has no position and no UUID. */
    if (type == CP_NAME_PROPERTY && !cp_object_child(child, CP_NAME_AT, 0U, &span)) {
        return SIZE_MAX;
    }
    if (type == CP_NAME_ZONE && (cp_object_child(child, CP_NAME_NAME, 0U, &span)
                                 || cp_object_child(child, CP_NAME_HATCH, 0U, &span))) {
        return span.start;
    }
    if (cp_object_child(child, CP_NAME_EFFECTS, 0U, &span)) {
        return span.start;
    }
    return child.len - 1U;
}

static bool is_link(CpObjectName name)
{
    return (bool)(name == CP_NAME_NET || name == CP_NAME_PINFUNCTION
                  || name == CP_NAME_PINTYPE);
}

/* KiCad writes the net of a pad after the lists that give its shape. */
static bool is_shape(CpObjectName name)
{
    switch (name) {
    case CP_NAME_AT:
    case CP_NAME_SIZE:
    case CP_NAME_RECT_DELTA:
    case CP_NAME_DRILL:
    case CP_NAME_BACKDRILL:
    case CP_NAME_TERTIARY_DRILL:
    case CP_NAME_FRONT_POST_MACHINING:
    case CP_NAME_BACK_POST_MACHINING:
    case CP_NAME_PROPERTY:
    case CP_NAME_LAYERS:
    case CP_NAME_REMOVE_UNUSED_LAYERS:
    case CP_NAME_KEEP_END_LAYERS:
    case CP_NAME_ZONE_LAYER_CONNECTIONS:
    case CP_NAME_ROUNDRECT_RRATIO:
    case CP_NAME_CHAMFER_RATIO:
    case CP_NAME_CHAMFER:
        return true;
    default:
        return false;
    }
}

/* Copy the pad to the start of this list. Before the first list after the
 * shape, add the nets of the old pads. */
static bool add_links(Builder *builder, CpObjectText pad, size_t start, size_t *copied,
                      bool *linked)
{
    CpObjectSpan next = {start, start};
    size_t end = cp_object_with_space(pad.data, next).start;
    if (*linked) {
        return true;
    }
    copy_part(builder, pad, *copied, end);
    *copied = end;
    *linked = true;
    return add_nets(builder, pad);
}

/* A list of a pad. The net and pin names of the library do not stay. */
static bool copy_pad_list(Builder *builder, CpObjectText pad, CpObjectWalk *walk,
                          size_t *copied, bool *linked)
{
    CpObjectName name = walk->names[2];
    CpObjectSpan span = {walk->token.start, walk->token.start};
    if (is_shape(name)) {
        return true;
    }
    if (!add_links(builder, pad, span.start, copied, linked)) {
        return false;
    }
    if (is_link(name)) {
        copy_part(builder, pad, *copied, cp_object_with_space(pad.data, span).start);
        if (!cp_object_skip(walk)) {
            return incomplete(builder);
        }
        *copied = walk->token.start + 1U;
    }
    return true;
}

/* Write the end of a child, with the UUID if the library does not have it. */
static bool end_child(Builder *builder, CpObjectText child, size_t copied, bool add)
{
    CpObjectSpan close = {child.len - 1U, child.len};
    size_t content = cp_object_with_space(child.data, close).start;
    copy_part(builder, child, copied, content > copied ? content : copied);
    if (add) {
        cp_text_add(builder->out, "\n\t\t\t");
        add_uuid_list(builder);
    }
    cp_text_add(builder->out, "\n\t\t)");
    return true;
}

/* Lists that tell which part of the schematic the footprint is. A library that KiCad
 * exported from another board can have them. */
static bool is_schematic(CpObjectName name)
{
    switch (name) {
    case CP_NAME_PATH:
    case CP_NAME_SHEETNAME:
    case CP_NAME_SHEETFILE:
    case CP_NAME_COMPONENT_CLASSES:
    case CP_NAME_VARIANT:
    case CP_NAME_UNITS:
        return true;
    default:
        return false;
    }
}

/* Lists of the footprint that the board can set itself. */
static bool board_owns(CpObjectName name)
{
    switch (name) {
    case CP_NAME_CLEARANCE:
    case CP_NAME_SOLDER_MASK_MARGIN:
    case CP_NAME_SOLDER_PASTE_MARGIN:
    case CP_NAME_SOLDER_PASTE_MARGIN_RATIO:
    case CP_NAME_ZONE_CONNECT:
        return true;
    default:
        return false;
    }
}

/* Read the next child of the footprint: a list in its first level. */
static bool next_child(CpObjectWalk *walk, CpObjectText footprint, CpObjectSpan *span)
{
    CpWalkEvent event = cp_object_next(walk);
    for (size_t step = 0U; step <= footprint.len && event != CP_WALK_END
             && event != CP_WALK_BAD && (event != CP_WALK_OPEN || walk->depth != 2U); ++step) {
        event = cp_object_next(walk);
    }
    span->start = walk->token.start;
    if (event != CP_WALK_OPEN || walk->depth != 2U || !cp_object_skip(walk)) {
        return false;
    }
    span->end = walk->token.start + 1U;
    return true;
}

/* Find the field of the old footprint with the name of a library field. */
static bool old_property(const Builder *builder, CpObjectText property)
{
    CpObjectWalk walk;
    CpObjectSpan name;
    CpObjectSpan span;
    CpObjectSpan other;
    if (!cp_object_value(property, 0U, &name)) {
        return false;
    }
    cp_object_init(&walk, builder->old);
    for (size_t i = 0U; i <= builder->old.len && next_child(&walk, builder->old, &span); ++i) {
        CpObjectText old = cp_object_part(builder->old, span);
        /* cp_object_library_check and check_fields accept only names in one form. */
        if (cp_object_type(old) == CP_NAME_PROPERTY && cp_object_value(old, 0U, &other)
            && cp_object_same(cp_object_part(old, other), cp_object_part(property, name))) {
            return true;
        }
    }
    return false;
}

/* The board keeps its own item instead of the item of the library. */
static bool keeps_old(const Builder *builder, CpObjectText child)
{
    CpObjectName name = cp_object_type(child);
    CpObjectSpan span;
    if (name == CP_NAME_PROPERTY) {
        return old_property(builder, child);
    }
    return (bool)(is_schematic(name)
                  || (board_owns(name) && cp_object_child(builder->old, name, 0U, &span)));
}

/* Write a sorted table with the new UUIDs of the objects that a group can have. */
static bool write_table(Builder *builder)
{
    CpText *out = builder->out;
    CpObjectWalk walk;
    CpObjectSpan span;
    CpObjectSpan uuid;
    size_t start = out->len;
    cp_object_init(&walk, builder->library);
    for (size_t i = 0U; i <= builder->library.len
             && next_child(&walk, builder->library, &span); ++i) {
        CpObjectText child = cp_object_part(builder->library, span);
        if (cp_object_child_value(child, CP_NAME_UUID, 0U, &uuid)
            && !keeps_old(builder, child)) {
            cp_text_char(out, ' ');
            add_uuid(builder, cp_object_part(child, uuid), 0U);
        }
    }
    if (out->failed) {
        return false;
    }
    builder->table = out->data + start;
    builder->table_count = (out->len - start) / (size_t)CP_OBJECT_UUID_RECORD;
    cp_object_uuids_sort(out->data + start, builder->table_count);
    return true;
}

/* Copy the members of a group that the new footprint has, in the order of their
 * new UUIDs. */
static bool copy_members(Builder *builder, CpObjectText group, CpObjectWalk *walk,
                         size_t *copied)
{
    CpText *out = builder->out;
    copy_part(builder, group, *copied, walk->token.start);
    cp_text_add(out, "(members");
    size_t start = out->len;
    CpWalkEvent event = cp_object_next(walk);
    for (size_t step = 0U; step <= group.len && event == CP_WALK_VALUE; ++step) {
        CpObjectSpan name = {walk->token.start, walk->token.start + walk->token.len};
        size_t record = out->len;
        cp_text_char(out, ' ');
        add_uuid(builder, cp_object_part(group, name), 0U);
        if (!out->failed
            && cp_object_uuids_count(builder->table, builder->table_count,
                                     out->data + record) != 1U) {
            out->len = record;
        }
        event = cp_object_next(walk);
    }
    if (event != CP_WALK_CLOSE) {
        return incomplete(builder);
    }
    if (!out->failed) {
        cp_object_uuids_sort(out->data + start,
                             (out->len - start) / (size_t)CP_OBJECT_UUID_RECORD);
    }
    bool empty = (bool)(out->len == start);
    cp_text_char(out, ')');
    *copied = walk->token.start + 1U;
    return !empty ? true : refuse(builder->error, "invalid_footprint",
        "A group of the library footprint has no member that this board can use.");
}

/* Copy one child of the library footprint and give it new UUIDs. */
static bool copy_child(Builder *builder, CpObjectText child)
{
    CpObjectName type = cp_object_type(child);
    size_t place = uuid_place(child, type);
    size_t copied = 0U;
    bool linked = (bool)(type != CP_NAME_PAD);
    CpObjectWalk walk;
    cp_text_add(builder->out, "\n\t\t");
    if (!has_uuid(type) || is_filter(child)) {
        copy_part(builder, child, 0U, child.len);
        return true;
    }
    cp_object_init(&walk, child);
    for (size_t step = 0U; step <= child.len; ++step) {
        CpWalkEvent event = cp_object_next(&walk);
        size_t start = walk.token.start;
        if (event == CP_WALK_CLOSE && walk.depth == 1U) {
            return add_links(builder, child, start, &copied, &linked)
                && end_child(builder, child, copied, place == child.len - 1U);
        }
        if (event == CP_WALK_END || event == CP_WALK_BAD) {
            break;
        }
        if (event == CP_WALK_OPEN && start == place) {
            copy_part(builder, child, copied, start);
            copied = start;
            add_uuid_list(builder);
            cp_text_add(builder->out, "\n\t\t\t");
        }
        if (event == CP_WALK_OPEN && walk.depth == 2U && type == CP_NAME_PAD
            && !copy_pad_list(builder, child, &walk, &copied, &linked)) {
            return false;
        }
        if (event == CP_WALK_OPEN && walk.depth == 2U && type == CP_NAME_GROUP
            && walk.names[2] == CP_NAME_MEMBERS
            && !copy_members(builder, child, &walk, &copied)) {
            return false;
        }
        if (event == CP_WALK_VALUE && walk.names[walk.depth] == CP_NAME_UUID) {
            CpObjectSpan value = {start, start + walk.token.len};
            copy_part(builder, child, copied, start);
            add_own_uuid(builder, cp_object_part(child, value));
            copied = value.end;
        }
    }
    return incomplete(builder);
}

/* Lists that every footprint gets new from this file. */
static bool is_header(CpObjectName name)
{
    switch (name) {
    case CP_NAME_VERSION:
    case CP_NAME_GENERATOR:
    case CP_NAME_GENERATOR_VERSION:
    case CP_NAME_LAYER:
    case CP_NAME_UUID:
    case CP_NAME_AT:
    case CP_NAME_LOCKED:
    case CP_NAME_PLACED:
    case CP_NAME_ATTR:
        return true;
    default:
        return false;
    }
}

static bool has_word(CpObjectText object, const char *word)
{
    CpObjectSpan list;
    CpObjectSpan value;
    if (!cp_object_child(object, CP_NAME_ATTR, 0U, &list)) {
        return false;
    }
    CpObjectText words = cp_object_part(object, list);
    for (size_t i = 0U; i < (size_t)MAX_ATTRIBUTES && cp_object_value(words, i, &value); ++i) {
        if (cp_object_is(words, value, word)) {
            return true;
        }
    }
    return false;
}

/* The library knows how a part is made. The board knows if it is assembled. */
static void add_attributes(Builder *builder)
{
    static const char *const words[ATTRIBUTES] = {
        "smd", "through_hole", "board_only", "exclude_from_pos_files", "exclude_from_bom",
        "allow_missing_courtyard", "dnp", "allow_soldermask_bridges"
    };
    static const bool from_board[ATTRIBUTES] = {false, false, true, true,
                                                true, false, true, false};
    bool found = false;
    for (size_t i = 0U; i < (size_t)ATTRIBUTES; ++i) {
        if (has_word(from_board[i] ? builder->old : builder->library, words[i])) {
            cp_text_add(builder->out, found ? " " : "\n\t\t(attr ");
            cp_text_add(builder->out, words[i]);
            found = true;
        }
    }
    cp_text_add(builder->out, found ? ")" : "");
}

/* Write the library footprint at the origin on the top side, with new UUIDs
 * and the nets of the old pads. */
static bool build(Builder *builder, CpObjectText uuid)
{
    CpObjectText library = builder->library;
    CpObjectWalk walk;
    CpObjectSpan span;
    cp_text_add(builder->out, "(footprint ");
    cp_object_quoted_add(builder->out, builder->request->name);
    if (cp_object_child(builder->old, CP_NAME_PLACED, 0U, &span)) {
        cp_text_add(builder->out, "\n\t\t(placed yes)");
    }
    cp_text_add(builder->out, "\n\t\t(layer \"F.Cu\")\n\t\t(uuid ");
    cp_object_add(builder->out, uuid.data, 0U, uuid.len);
    cp_text_add(builder->out, ")\n\t\t(at 0 0)");
    add_attributes(builder);
    cp_object_init(&walk, library);
    for (size_t i = 0U; i <= library.len && next_child(&walk, library, &span); ++i) {
        CpObjectText child = cp_object_part(library, span);
        if (!is_header(cp_object_type(child)) && !keeps_old(builder, child)
            && !copy_child(builder, child)) {
            return false;
        }
    }
    cp_text_add(builder->out, "\n\t)");
    return true;
}

/* KiCad writes these lists in this order after the position. The filter field
 * comes after the component classes, so the fields are here two times. */
enum {
    HEADER_LISTS = 15,
    FILTER_FIELD = 4
};

static const CpObjectName header_lists[HEADER_LISTS] = {
    CP_NAME_DESCR, CP_NAME_TAGS, CP_NAME_PROPERTY, CP_NAME_COMPONENT_CLASSES,
    CP_NAME_PROPERTY, CP_NAME_PATH, CP_NAME_SHEETNAME, CP_NAME_SHEETFILE,
    CP_NAME_UNITS, CP_NAME_SOLDER_MASK_MARGIN, CP_NAME_SOLDER_PASTE_MARGIN,
    CP_NAME_SOLDER_PASTE_MARGIN_RATIO, CP_NAME_CLEARANCE, CP_NAME_ZONE_CONNECT,
    CP_NAME_ATTR
};

static bool in_header(CpObjectName name)
{
    for (size_t i = 0U; i < (size_t)HEADER_LISTS; ++i) {
        if (header_lists[i] == name) {
            return true;
        }
    }
    return false;
}

/* Copy all lists of the footprint with this name. filters selects the filter field
 * or the other fields. */
static void add_named(const Builder *builder, CpObjectText footprint, CpObjectName name,
                      bool filters)
{
    CpObjectWalk walk;
    CpObjectSpan span;
    cp_object_init(&walk, footprint);
    for (size_t i = 0U; i <= footprint.len && next_child(&walk, footprint, &span); ++i) {
        CpObjectText child = cp_object_part(footprint, span);
        if (cp_object_type(child) != name
            || (name == CP_NAME_PROPERTY && is_filter(child) != filters)) {
            continue;
        }
        cp_text_add(builder->out, "\n\t\t");
        cp_object_add(builder->out, child.data, 0U, child.len);
    }
}

/* Copy the pads, graphics and models. The variants of the board come after the
 * graphics and before the embedded files. */
static bool add_content(const Builder *builder, CpObjectText moved, size_t from)
{
    CpObjectWalk walk;
    CpWalkEvent event = CP_WALK_BAD;
    bool variants = false;
    cp_object_init(&walk, moved);
    for (size_t step = 0U; step <= moved.len; ++step) {
        event = cp_object_next(&walk);
        if (event == CP_WALK_END || event == CP_WALK_BAD) {
            break;
        }
        if (event != CP_WALK_OPEN || walk.depth != 2U) {
            continue;
        }
        CpObjectName name = walk.names[2];
        size_t start = walk.token.start;
        if (!cp_object_skip(&walk)) {
            return false;
        }
        if (start < from || in_header(name)) {
            continue;
        }
        if (!variants && (name == CP_NAME_EMBEDDED_FONTS || name == CP_NAME_EMBEDDED_FILES
                          || name == CP_NAME_MODEL)) {
            add_named(builder, builder->old, CP_NAME_VARIANT, false);
            variants = true;
        }
        cp_text_add(builder->out, "\n\t\t");
        cp_object_add(builder->out, moved.data, start, walk.token.start + 1U);
    }
    if (event != CP_WALK_END) {
        return false;
    }
    if (!variants) {
        add_named(builder, builder->old, CP_NAME_VARIANT, false);
    }
    cp_text_add(builder->out, "\n\t)");
    return true;
}

/* Put the moved footprint and the items of the board in the order of KiCad. */
static bool join(const Builder *builder, CpObjectText moved)
{
    CpObjectSpan at;
    if (!cp_object_child(moved, CP_NAME_AT, 0U, &at)) {
        return false;
    }
    cp_object_add(builder->out, moved.data, 0U, at.end);
    for (size_t i = 0U; i < (size_t)HEADER_LISTS; ++i) {
        CpObjectName name = header_lists[i];
        if (name == CP_NAME_PROPERTY || is_schematic(name) || board_owns(name)) {
            add_named(builder, builder->old, header_lists[i], (bool)(i == (size_t)FILTER_FIELD));
        }
        add_named(builder, moved, header_lists[i], (bool)(i == (size_t)FILTER_FIELD));
    }
    return add_content(builder, moved, at.end);
}

/* A field name on the board in another form than KiCad writes could be equal to a
 * name of the library with other bytes. */
static bool check_fields(CpObjectText footprint, CpError *error)
{
    CpObjectWalk walk;
    CpObjectSpan span;
    CpObjectSpan name;
    cp_object_init(&walk, footprint);
    for (size_t i = 0U; i <= footprint.len && next_child(&walk, footprint, &span); ++i) {
        CpObjectText field = cp_object_part(footprint, span);
        if (cp_object_type(field) == CP_NAME_PROPERTY
            && (!cp_object_value(field, 0U, &name)
                || (!cp_object_is_quoted(cp_object_part(field, name)) && !is_filter(field)))) {
            return refuse(error, "object_incomplete",
                "KiCad did not write the name of a field of the footprint. Save the board with KiCad.");
        }
    }
    return true;
}

static bool check_library(const CpObjectReplacement *request, CpError *error)
{
    CpText text;
    char number[CP_NAME_CAP];
    CpObjectSpan span;
    CpObjectText library = request->library;
    cp_text_init(&text, number, sizeof number);
    cp_text_uint(&text, request->format);
    if (cp_object_type(library) != CP_NAME_FOOTPRINT
        || !cp_object_child_value(library, CP_NAME_VERSION, 0U, &span)
        || !cp_object_is(library, span, number)) {
        return refuse(error, "footprint_format",
            "The library footprint does not have the file format of the board.");
    }
    if (!cp_object_child_value(library, CP_NAME_LAYER, 0U, &span)
        || !cp_object_is(library, span, "F.Cu")) {
        return refuse(error, "invalid_footprint",
                      "The library footprint is not on the top side.");
    }
    return true;
}

static bool check_pads(const Builder *builder)
{
    for (size_t i = 0U; i < builder->pads->count; ++i) {
        const CpObjectPad *pad = &builder->pads->items[i];
        if (!pad->used && connected(builder->old, pad)) {
            return refuse(builder->error, "pad_missing",
                "A connected pad of the old footprint has no pad with the same number in the new footprint.");
        }
    }
    return true;
}

bool cp_object_replace_footprint(CpObjectText footprint,
                                 const CpObjectReplacement *replacement,
                                 const CpObjectLayers *layers, CpObjectPads *pads,
                                 CpText *out, CpError *error)
{
    Builder builder = {footprint, replacement, pads, layers, out, error, 0U,
                       {NULL, 0U}, NULL, 0U};
    CpObjectMotion motion = {false, 0, {0, 0}, 0, 0};
    CpObjectPlace place;
    CpObjectSpan layer;
    CpObjectSpan uuid;
    size_t start = out->len;
    if (!check_library(replacement, error) || !check_fields(footprint, error)
        || !cp_object_library_check(replacement->library, layers, error)
        || !cp_object_library_read(replacement->library, layers, out, error)) {
        return false;
    }
    builder.library.data = out->data + start;
    builder.library.len = out->len - start;
    if (cp_object_type(footprint) != CP_NAME_FOOTPRINT || !cp_object_place(footprint, &place)
        || !cp_object_child_value(footprint, CP_NAME_LAYER, 0U, &layer)
        || !cp_object_child_value(footprint, CP_NAME_UUID, 0U, &uuid)
        || !read_pads(footprint, pads)) {
        return refuse(error, "object_incomplete",
            "The object is not a complete footprint with a position, a layer and a UUID.");
    }
    if (out->failed || !write_table(&builder)) {
        return out->failed;
    }
    size_t built_start = out->len;
    if (!build(&builder, cp_object_part(footprint, uuid)) || !check_pads(&builder)) {
        return false;
    }
    CpObjectText built = {out->data + built_start, out->len - built_start};
    motion.mirror = cp_object_is(footprint, layer, "B.Cu");
    motion.angle = place.angle - (motion.mirror ? CP_OBJECT_TURN / 2 : 0);
    motion.dx = place.origin.x;
    motion.dy = place.origin.y;
    size_t moved_start = out->len;
    if (out->failed || !cp_object_move(built, &motion, layers, out, error)) {
        return out->failed;
    }
    CpObjectText moved = {out->data + moved_start, out->len - moved_start};
    size_t joined = out->len;
    if (!out->failed && !join(&builder, moved)) {
        return refuse(error, "object_incomplete", "The old footprint is not complete.");
    }
    cp_object_move_down(out, start, joined);
    return true;
}
