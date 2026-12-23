#include "board_object.h"
#include "text.h"

enum {
    POINTS_IN_LINE = 4
};

bool cp_object_refuse(CpError *error, const char *reason, const char *message,
                      const char *recovery)
{
    cp_error_set(error, CP_STATUS_SCOPE, "unsupported_scope", reason, message, recovery);
    return false;
}

static bool no_property(CpError *error, const char *message)
{
    return cp_object_refuse(error, "edit_unsupported", message,
        "Nothing was changed. Name an object that has this property.");
}

/* Insert a child list before another part of the object, with the same white
 * space as that part. */
static void insert_before(CpObjectText object, CpObjectSpan place, const char *list,
                          CpText *out)
{
    CpObjectSpan wide = cp_object_with_space(object.data, place);
    cp_object_add(out, object.data, 0U, place.start);
    cp_text_add(out, list);
    cp_object_add(out, object.data, wide.start, object.len);
}

static void remove_span(CpObjectText object, CpObjectSpan span, CpText *out)
{
    cp_object_splice(object, cp_object_with_space(object.data, span), "", out);
}

static void copy_object(CpObjectText object, CpText *out)
{
    cp_object_add(out, object.data, 0U, object.len);
}

/* Find the first direct child list of any name. */
static bool first_child(CpObjectText object, CpObjectSpan *span)
{
    CpObjectWalk walk;
    cp_object_init(&walk, object);
    for (size_t step = 0U; step <= object.len; ++step) {
        CpWalkEvent event = cp_object_next(&walk);
        if (event == CP_WALK_END || event == CP_WALK_BAD) {
            return false;
        }
        if (event == CP_WALK_OPEN && walk.depth == 2U) {
            span->start = walk.token.start;
            span->end = walk.token.start + 1U;
            return true;
        }
    }
    return false;
}

/* Find a word such as "locked" among the values. Old boards have it. */
static bool find_word(CpObjectText object, const char *word, CpObjectSpan *span)
{
    for (size_t i = 0U; i < 8U; ++i) {
        if (!cp_object_value(object, i, span)) {
            return false;
        }
        if (object.data[span->start] != '"' && cp_object_is(object, *span, word)) {
            return true;
        }
    }
    return false;
}

static bool has_lock(CpObjectText object)
{
    CpObjectSpan span;
    if (cp_object_child(object, CP_NAME_LOCKED, 0U, &span)) {
        CpObjectSpan value;
        CpObjectText list = cp_object_part(object, span);
        return (bool)!(cp_object_value(list, 0U, &value)
            && (cp_object_is(list, value, "no") || cp_object_is(list, value, "false")));
    }
    return find_word(object, "locked", &span);
}

/* KiCad gives a dimension the lock of its text. */
bool cp_object_is_locked(CpObjectText object)
{
    CpObjectSpan label;
    return has_lock(object)
        || (cp_object_type(object) == CP_NAME_DIMENSION
            && cp_object_child(object, CP_NAME_GR_TEXT, 0U, &label)
            && has_lock(cp_object_part(object, label)));
}

/* KiCad writes the lock of a via after its layers and the rules for unused
 * layers, of a tuning pattern after its layer, and of a group after its UUID. */
static bool after_layers(CpObjectText object, CpObjectSpan *place)
{
    CpObjectWalk walk;
    bool group = (bool)(cp_object_type(object) == CP_NAME_GROUP);
    bool layers = false;
    cp_object_init(&walk, object);
    for (size_t step = 0U; step <= object.len; ++step) {
        CpWalkEvent event = cp_object_next(&walk);
        if (event == CP_WALK_END || event == CP_WALK_BAD) {
            return false;
        }
        if (event != CP_WALK_OPEN || walk.depth != 2U) {
            continue;
        }
        CpObjectSpan name = {walk.name.start, walk.name.start + walk.name.len};
        if (layers && !cp_object_is(object, name, "remove_unused_layers")
            && !cp_object_is(object, name, "keep_end_layers")
            && !cp_object_is(object, name, "start_end_only")) {
            place->start = walk.token.start;
            place->end = walk.token.start + 1U;
            return true;
        }
        layers = (bool)(layers || walk.names[2] == CP_NAME_LAYERS
                        || walk.names[2] == CP_NAME_LAYER
                        || (group && walk.names[2] == CP_NAME_UUID));
        if (!cp_object_skip(&walk)) {
            return false;
        }
    }
    return false;
}

/* Find the place where KiCad writes (locked yes) in an object. */
static bool locked_place(CpObjectText object, CpObjectSpan *place)
{
    CpObjectName type = cp_object_type(object);
    switch (type) {
    case CP_NAME_FOOTPRINT:
    case CP_NAME_GR_TEXT:
    case CP_NAME_FP_TEXT:
    case CP_NAME_GR_TEXT_BOX:
    case CP_NAME_FP_TEXT_BOX:
    case CP_NAME_BARCODE:
    case CP_NAME_PROPERTY:
        return first_child(object, place);
    case CP_NAME_IMAGE:
        return cp_object_child(object, CP_NAME_DATA, 0U, place);
    case CP_NAME_SEGMENT:
    case CP_NAME_ARC:
    case CP_NAME_GR_LINE:
    case CP_NAME_GR_RECT:
    case CP_NAME_GR_CIRCLE:
    case CP_NAME_GR_ARC:
    case CP_NAME_GR_CURVE:
    case CP_NAME_GR_POLY:
    case CP_NAME_FP_LINE:
    case CP_NAME_FP_RECT:
    case CP_NAME_FP_CIRCLE:
    case CP_NAME_FP_ARC:
    case CP_NAME_FP_CURVE:
    case CP_NAME_FP_POLY:
    case CP_NAME_ZONE:
    case CP_NAME_TABLE:
    case CP_NAME_DIMENSION:
        return cp_object_child(object, CP_NAME_LAYER, 0U, place)
            || cp_object_child(object, CP_NAME_LAYERS, 0U, place);
    case CP_NAME_VIA:
    case CP_NAME_GENERATED:
    case CP_NAME_GROUP:
        return after_layers(object, place);
    default:
        return false;
    }
}

static bool set_lock(CpObjectText object, bool locked, CpText *out, CpError *error)
{
    CpObjectSpan span;
    if (has_lock(object) == locked) {
        copy_object(object, out);
        return true;
    }
    bool listed = cp_object_child(object, CP_NAME_LOCKED, 0U, &span);
    if (!locked) {
        if (listed || find_word(object, "locked", &span)) {
            remove_span(object, span, out);
        }
        return true;
    }
    if (listed) {
        cp_object_splice(object, span, "(locked yes)", out);
        return true;
    }
    if (!locked_place(object, &span)) {
        return no_property(error, "KiCad has no lock for an object of this type.");
    }
    insert_before(object, span, "(locked yes)", out);
    return true;
}

bool cp_object_set_locked(CpObjectText object, bool locked, CpText *out,
                          CpError *error)
{
    CpObjectSpan label;
    size_t start = out->len;
    if (cp_object_type(object) != CP_NAME_DIMENSION
        || !cp_object_child(object, CP_NAME_GR_TEXT, 0U, &label)) {
        return set_lock(object, locked, out, error);
    }
    /* The dimension and its text change together. */
    cp_object_add(out, object.data, 0U, label.start);
    if (!set_lock(cp_object_part(object, label), locked, out, error)) {
        return false;
    }
    cp_object_add(out, object.data, label.end, object.len);
    CpObjectText changed = {out->data + start, out->len - start};
    size_t second = out->len;
    if (out->failed || !set_lock(changed, locked, out, error)) {
        return out->failed;
    }
    cp_object_move_down(out, start, second);
    return true;
}

static bool is_text(CpObjectName type)
{
    return (bool)(type == CP_NAME_GR_TEXT || type == CP_NAME_FP_TEXT
                  || type == CP_NAME_GR_TEXT_BOX || type == CP_NAME_FP_TEXT_BOX
                  || type == CP_NAME_PROPERTY);
}

static bool is_graphic(CpObjectName type)
{
    switch (type) {
    case CP_NAME_GR_LINE:
    case CP_NAME_GR_RECT:
    case CP_NAME_GR_CIRCLE:
    case CP_NAME_GR_ARC:
    case CP_NAME_GR_CURVE:
    case CP_NAME_GR_POLY:
    case CP_NAME_FP_LINE:
    case CP_NAME_FP_RECT:
    case CP_NAME_FP_CIRCLE:
    case CP_NAME_FP_ARC:
    case CP_NAME_FP_CURVE:
    case CP_NAME_FP_POLY:
        return true;
    default:
        return false;
    }
}

/* The new text has no render cache: KiCad draws the letters again. */
bool cp_object_set_text(CpObjectText object, const char *value, CpText *out,
                        CpError *error)
{
    CpObjectName type = cp_object_type(object);
    CpObjectSpan span;
    CpObjectSpan cache;
    size_t index = type == CP_NAME_PROPERTY || type == CP_NAME_FP_TEXT ? 1U : 0U;
    if (!is_text(type) || !cp_object_value(object, index, &span)) {
        return no_property(error, "The object is not a text.");
    }
    cp_object_add(out, object.data, 0U, span.start);
    cp_object_quoted_add(out, value);
    if (!cp_object_child(object, CP_NAME_RENDER_CACHE, 0U, &cache)) {
        cp_object_add(out, object.data, span.end, object.len);
        return true;
    }
    cache = cp_object_with_space(object.data, cache);
    cp_object_add(out, object.data, span.end, cache.start);
    cp_object_add(out, object.data, cache.end, object.len);
    return true;
}

bool cp_object_set_hidden(CpObjectText object, bool hidden, CpText *out,
                          CpError *error)
{
    CpObjectSpan span;
    CpObjectSpan value;
    if (cp_object_type(object) != CP_NAME_PROPERTY) {
        return no_property(error, "Only a field of a footprint can be hidden or shown.");
    }
    bool listed = cp_object_child(object, CP_NAME_HIDE, 0U, &span);
    bool now = listed ? (bool)!(cp_object_child_value(object, CP_NAME_HIDE, 0U, &value)
                                && cp_object_is(object, value, "no"))
        : find_word(object, "hide", &span);
    if (now == hidden) {
        copy_object(object, out);
    } else if (!hidden) {
        remove_span(object, span, out);
    } else if (listed) {
        cp_object_splice(object, span, "(hide yes)", out);
    } else if (cp_object_child(object, CP_NAME_UUID, 0U, &span)
               || cp_object_child(object, CP_NAME_EFFECTS, 0U, &span)) {
        insert_before(object, span, "(hide yes)", out);
    } else {
        return no_property(error, "The field has no position on the board, so it has nothing to hide.");
    }
    return true;
}

/* Copy the bytes of a zone to a place nearer to the start of the same text. */
static size_t keep_bytes(char *to, CpObjectText zone, CpObjectSpan span)
{
    size_t kept = 0U;
    for (size_t i = span.start; i < span.end; ++i) {
        to[kept] = zone.data[i];
        kept++;
    }
    return kept;
}

/* Remove the copper of the zone at the end of the output: from start to the
 * end. A changed zone must be filled again. The bytes only move to the front,
 * behind the position of the walk. */
static void drop_copper(CpText *out, size_t start)
{
    CpObjectText zone = {out->data + start, out->len - start};
    CpObjectWalk walk;
    size_t copied = 0U;
    size_t used = 0U;
    if (out->failed) {
        return;
    }
    cp_object_init(&walk, zone);
    for (size_t step = 0U; step <= zone.len; ++step) {
        CpWalkEvent event = cp_object_next(&walk);
        CpObjectSpan span = {walk.token.start, walk.token.start + walk.token.len};
        bool last = (bool)(event == CP_WALK_END || event == CP_WALK_BAD);
        bool copper = (bool)(event == CP_WALK_OPEN && walk.depth == 2U
                             && walk.names[2] == CP_NAME_FILLED_POLYGON);
        bool filled = (bool)(event == CP_WALK_VALUE && walk.depth == 2U
                             && walk.names[2] == CP_NAME_FILL
                             && cp_object_is(zone, span, "yes"));
        if (copper && cp_object_skip(&walk)) {
            span.end = walk.token.start + 1U;
        }
        if (last || copper || filled) {
            span.start = last ? zone.len : span.start;
            span = last ? span : cp_object_with_space(zone.data, span);
            CpObjectSpan kept = {copied, span.start};
            used += keep_bytes(out->data + start + used, zone, kept);
            copied = span.end;
        }
        if (last) {
            break;
        }
    }
    out->len = start + used;
    out->data[out->len] = '\0';
}

static bool is_mirrored(CpObjectText text)
{
    CpObjectSpan effects;
    CpObjectSpan justify;
    CpObjectSpan value;
    bool mirrored = false;
    if (!cp_object_child(text, CP_NAME_EFFECTS, 0U, &effects)
        || !cp_object_child(cp_object_part(text, effects), CP_NAME_JUSTIFY, 0U, &justify)) {
        return false;
    }
    justify.start += effects.start;
    justify.end += effects.start;
    CpObjectText words = cp_object_part(text, justify);
    for (size_t i = 0U; i < 3U && cp_object_value(words, i, &value); ++i) {
        mirrored = (bool)(mirrored || cp_object_is(words, value, "mirror"));
    }
    return mirrored;
}

/* A text keeps its side of the board: letters on the bottom side are mirrored.
 * A text of a layer without a side can go only to the side of its letters. */
static bool changes_side(CpObjectText object, CpObjectSpan old, const char *layer)
{
    size_t quote = object.data[old.start] == '"' ? 1U : 0U;
    bool sided = (bool)(old.end - old.start >= quote + 2U
                        && object.data[old.start + quote + 1U] == '.');
    char from = object.data[old.start + quote];
    if ((layer[0] != 'F' && layer[0] != 'B') || layer[1] != '.') {
        return false;
    }
    if (sided && (from == 'F' || from == 'B')) {
        return (bool)(from != layer[0]);
    }
    return (bool)(is_mirrored(object) != (layer[0] == 'B'));
}

/* Replace a part of an object. A zone loses its copper. */
static void replace_part(CpObjectText object, CpObjectSpan span, const char *text,
                         CpText *out)
{
    size_t start = out->len;
    cp_object_splice(object, span, text, out);
    if (cp_object_type(object) == CP_NAME_ZONE) {
        drop_copper(out, start);
    }
}

/* A track or a graphic on copper can have an opening in the solder mask. It
 * goes with the copper to the other side, but an inner layer has no mask. */
static bool keeps_mask(CpObjectText object, const char *layer)
{
    CpObjectSpan list;
    CpObjectSpan mask;
    return (bool)((cp_text_is(layer, "F.Cu") || cp_text_is(layer, "B.Cu"))
        && cp_object_type(object) != CP_NAME_ZONE
        && cp_object_child(object, CP_NAME_LAYERS, 0U, &list)
        && cp_object_value(cp_object_part(object, list), 1U, &mask)
        && (cp_object_is(cp_object_part(object, list), mask, "F.Mask")
            || cp_object_is(cp_object_part(object, list), mask, "B.Mask")));
}

static bool is_copper(const char *layer)
{
    size_t len = 0U;
    while (layer[len] != '\0') {
        len++;
    }
    return (bool)(len > 3U && cp_text_is(&layer[len - 3U], ".Cu"));
}

/* Copy the object from *copied to the end without this child list. */
static void skip_child(CpObjectText object, CpObjectName name, size_t *copied, CpText *out)
{
    CpObjectSpan span;
    if (cp_object_child(object, name, 0U, &span) && span.start > *copied) {
        span = cp_object_with_space(object.data, span);
        cp_object_add(out, object.data, *copied, span.start);
        *copied = span.end;
    }
}

/* Replace the layer list. The margin of a mask opening goes with the opening. A
 * graphic that leaves the copper has no net. */
static void set_layer_list(CpObjectText object, CpObjectSpan span, const char *layer,
                           CpText *out)
{
    size_t start = out->len;
    size_t copied = span.end;
    bool mask = keeps_mask(object, layer);
    cp_object_add(out, object.data, 0U, span.start);
    cp_text_add(out, mask ? "(layers " : "(layer ");
    cp_object_quoted_add(out, layer);
    if (mask) {
        cp_text_add(out, layer[0] == 'F' ? " \"F.Mask\"" : " \"B.Mask\"");
    }
    cp_text_char(out, ')');
    if (!mask) {
        skip_child(object, CP_NAME_SOLDER_MASK_MARGIN, &copied, out);
    }
    if (!is_copper(layer)) {
        skip_child(object, CP_NAME_NET, &copied, out);
    }
    cp_object_add(out, object.data, copied, object.len);
    if (cp_object_type(object) == CP_NAME_ZONE) {
        drop_copper(out, start);
    }
}

bool cp_object_set_layer(CpObjectText object, const char *layer, CpText *out,
                         CpError *error)
{
    CpObjectSpan span;
    CpObjectName type = cp_object_type(object);
    bool whole = (bool)(type == CP_NAME_SEGMENT || type == CP_NAME_ARC
        || type == CP_NAME_ZONE || is_graphic(type));
    if (whole && (cp_object_child(object, CP_NAME_LAYER, 0U, &span)
                  || cp_object_child(object, CP_NAME_LAYERS, 0U, &span))) {
        set_layer_list(object, span, layer, out);
        return true;
    }
    if (!is_text(type) || !cp_object_child_value(object, CP_NAME_LAYER, 0U, &span)) {
        return no_property(error, "Copperline cannot move an object of this type to another layer.");
    }
    if (changes_side(object, span, layer)) {
        return no_property(error, "A text goes to the other side with a flip, not with a new layer.");
    }
    /* Keep the word "knockout". */
    cp_object_add(out, object.data, 0U, span.start);
    cp_object_quoted_add(out, layer);
    cp_object_add(out, object.data, span.end, object.len);
    return true;
}

/* One of the layers is a copper layer. A name in the file is in quotes. */
static bool has_copper(CpObjectText object)
{
    CpObjectSpan span;
    CpObjectSpan value;
    bool copper = false;
    if (!cp_object_child(object, CP_NAME_LAYERS, 0U, &span)
        && !cp_object_child(object, CP_NAME_LAYER, 0U, &span)) {
        return false;
    }
    CpObjectText list = cp_object_part(object, span);
    for (size_t i = 0U; i < (size_t)CP_BOARD_MAX_LAYERS && cp_object_value(list, i, &value);
         ++i) {
        size_t end = value.end - (list.data[value.end - 1U] == '"' ? 1U : 0U);
        CpObjectSpan kind = {end - 3U, end};
        copper = (bool)(copper || (end > value.start + 3U && cp_object_is(list, kind, ".Cu")));
    }
    return copper;
}

bool cp_object_set_net(CpObjectText object, const char *net, CpText *out,
                       CpError *error)
{
    char text[CP_SUMMARY_CAP];
    CpText list;
    CpObjectSpan span;
    CpObjectName type = cp_object_type(object);
    if (type != CP_NAME_SEGMENT && type != CP_NAME_ARC && type != CP_NAME_VIA
        && type != CP_NAME_ZONE) {
        return no_property(error, "Only a track, a via or a zone can change its net.");
    }
    if (cp_object_child(object, CP_NAME_KEEPOUT, 0U, &span)) {
        return no_property(error, "A rule area has no net.");
    }
    if (type == CP_NAME_ZONE && net[0] != '\0' && !has_copper(object)) {
        return cp_object_refuse(error, "layer_not_copper",
            "A zone without a copper layer has no net.",
            "Nothing was changed. Move the zone to a copper layer first.");
    }
    cp_text_init(&list, text, sizeof text);
    cp_text_add(&list, "(net ");
    cp_object_quoted_add(&list, net);
    cp_text_char(&list, ')');
    if (list.failed) {
        return no_property(error, "The net name is too long.");
    }
    bool listed = cp_object_child(object, CP_NAME_NET, 0U, &span);
    if (net[0] == '\0' && type == CP_NAME_ZONE) {
        /* KiCad writes no list for a zone without a net. */
        span.start = listed ? cp_object_with_space(object.data, span).start : object.len;
        span.end = listed ? span.end : object.len;
        replace_part(object, span, "", out);
        return true;
    }
    if (listed) {
        replace_part(object, span, text, out);
        return true;
    }
    bool zone = (bool)(type == CP_NAME_ZONE);
    if (zone ? !first_child(object, &span) : !cp_object_child(object, CP_NAME_UUID, 0U, &span)) {
        return no_property(error, "The object has no place for a net.");
    }
    CpObjectSpan none = {span.start, span.start};
    CpObjectSpan space = cp_object_with_space(object.data, none);
    cp_object_add(&list, object.data, space.start, span.start);
    replace_part(object, none, text, out);
    return true;
}

/* The width of the line moves the letters in a text box. KiCad draws them again. */
static void set_stroke(CpObjectText object, CpObjectSpan width, const char *text, CpText *out)
{
    CpObjectSpan cache = {object.len, object.len};
    if (cp_object_child(object, CP_NAME_RENDER_CACHE, 0U, &cache)) {
        cache = cp_object_with_space(object.data, cache);
    }
    bool before = (bool)(cache.start < width.start);
    cp_object_add(out, object.data, 0U, before ? cache.start : width.start);
    cp_object_add(out, object.data, before ? cache.end : width.start, width.start);
    cp_text_add(out, text);
    cp_object_add(out, object.data, width.end, before ? object.len : cache.start);
    cp_object_add(out, object.data, before ? object.len : cache.end, object.len);
}

bool cp_object_set_width(CpObjectText object, int32_t nm, CpText *out,
                         CpError *error)
{
    char text[CP_NAME_CAP];
    CpText number;
    CpObjectSpan stroke;
    CpObjectSpan span;
    cp_text_init(&number, text, sizeof text);
    cp_object_length_add(&number, nm);
    CpObjectName type = cp_object_type(object);
    bool track = (bool)(type == CP_NAME_SEGMENT || type == CP_NAME_ARC);
    bool filled = (bool)(cp_object_child_value(object, CP_NAME_FILL, 0U, &span)
                         && !cp_object_is(object, span, "no")
                         && !cp_object_is(object, span, "none"));
    if (nm < 0 || (nm == 0 && !filled) || !cp_object_length_valid(nm)) {
        return cp_object_refuse(error, "invalid_width",
            "A width is more than 0. Only the line of a filled area can have the width 0.",
            "Nothing was changed. Send the edit with a valid width.");
    }
    if (track) {
        if (cp_object_child_value(object, CP_NAME_WIDTH, 0U, &span)) {
            cp_object_splice(object, span, text, out);
            return true;
        }
    } else if (cp_object_child(object, CP_NAME_STROKE, 0U, &stroke)
               && cp_object_child_value(cp_object_part(object, stroke), CP_NAME_WIDTH, 0U,
                                        &span)) {
        span.start += stroke.start;
        span.end += stroke.start;
        set_stroke(object, span, text, out);
        return true;
    }
    return no_property(error, "The object has no line with this width.");
}

bool cp_object_set_via(CpObjectText object, int32_t size, int32_t drill,
                       CpText *out, CpError *error)
{
    char text[CP_NAME_CAP];
    CpText number;
    CpObjectSpan size_span;
    CpObjectSpan drill_span;
    if (drill <= 0 || size <= drill || !cp_object_length_valid(size)) {
        return cp_object_refuse(error, "invalid_via",
            "The diameter of a via is larger than its hole, and the hole is more than 0.",
            "Nothing was changed. Send the edit with a valid diameter and hole.");
    }
    if (cp_object_type(object) != CP_NAME_VIA
        || !cp_object_child_value(object, CP_NAME_SIZE, 0U, &size_span)
        || !cp_object_child_value(object, CP_NAME_DRILL, 0U, &drill_span)
        || drill_span.start < size_span.end) {
        return no_property(error,
            "The object is not a via with a diameter and a hole.");
    }
    if (cp_object_child(object, CP_NAME_PADSTACK, 0U, &(CpObjectSpan){0U, 0U})) {
        return no_property(error, "The via has a different diameter on some layers.");
    }
    cp_text_init(&number, text, sizeof text);
    cp_object_length_add(&number, size);
    cp_object_add(out, object.data, 0U, size_span.start);
    cp_text_add(out, text);
    cp_object_add(out, object.data, size_span.end, drill_span.start);
    cp_text_init(&number, text, sizeof text);
    cp_object_length_add(&number, drill);
    cp_text_add(out, text);
    cp_object_add(out, object.data, drill_span.end, object.len);
    return true;
}

static void add_pair(CpText *out, CpBoardPoint point)
{
    cp_object_length_add(out, point.x);
    cp_text_char(out, ' ');
    cp_object_length_add(out, point.y);
}

/* Replace the numbers of a point list such as (start 1 2). */
static bool set_pair(CpObjectText object, CpObjectName name, CpBoardPoint point,
                     size_t *copied, CpText *out)
{
    CpObjectSpan first;
    CpObjectSpan last;
    if (!cp_object_child_value(object, name, 0U, &first)
        || !cp_object_child_value(object, name, 1U, &last) || first.start < *copied) {
        return false;
    }
    cp_object_add(out, object.data, *copied, first.start);
    add_pair(out, point);
    *copied = last.end;
    return true;
}

/* Put the points in the order of KiCad: a rectangle of the board starts at its
 * top left corner, and a graphic arc has one direction and its real middle. */
static bool order_points(CpObjectName type, CpBoardPoint points[3], size_t count)
{
    CpBoardPoint first = points[0];
    CpBoardPoint last = points[count - 1U];
    if (first.x == last.x && first.y == last.y) {
        return false;
    }
    int direction = count == 3U ? cp_object_direction(first, points[1], last) : 1;
    if (type == CP_NAME_GR_RECT) {
        points[0].x = first.x < last.x ? first.x : last.x;
        points[0].y = first.y < last.y ? first.y : last.y;
        points[1].x = first.x < last.x ? last.x : first.x;
        points[1].y = first.y < last.y ? last.y : first.y;
    } else if (count == 3U && type != CP_NAME_ARC) {
        CpBoardPoint given[3] = {first, points[1], last};
        if (!cp_object_arc_middle(given, &points[1])) {
            return false;
        }
        points[0] = direction < 0 ? last : first;
        points[2] = direction < 0 ? first : last;
    }
    return (bool)(direction != 0);
}

static bool set_ends(CpObjectText object, CpObjectName first, const CpBoardPoint *given,
                     size_t count, CpText *out)
{
    CpBoardPoint points[3] = {given[0], given[1], given[count - 1U]};
    if (!order_points(cp_object_type(object), points, count)) {
        return false;
    }
    size_t copied = 0U;
    size_t start = out->len;
    bool valid = set_pair(object, first, points[0], &copied, out);
    if (valid && count == 3U) {
        valid = set_pair(object, CP_NAME_MID, points[1], &copied, out);
    }
    valid = (bool)(valid && set_pair(object, CP_NAME_END, points[count - 1U], &copied, out));
    if (!valid) {
        out->len = start;
        return false;
    }
    cp_object_add(out, object.data, copied, object.len);
    return true;
}

/* Write the points as KiCad does: four in one line. space is the white space
 * before the first point. */
static void add_points(CpText *out, const CpBoardPoint *points, size_t count,
                       CpObjectText space)
{
    for (size_t i = 0U; i < count; ++i) {
        if (i > 0U && i % (size_t)POINTS_IN_LINE == 0U) {
            cp_object_add(out, space.data, 0U, space.len);
        } else if (i > 0U) {
            cp_text_char(out, ' ');
        }
        cp_text_add(out, "(xy ");
        add_pair(out, points[i]);
        cp_text_char(out, ')');
    }
}

/* Find the points between the first and the last one of the outline. */
static bool outline_span(CpObjectText object, CpObjectSpan *span)
{
    CpObjectSpan polygon = {0U, object.len};
    CpObjectSpan points;
    if (cp_object_type(object) == CP_NAME_ZONE
        && (!cp_object_child(object, CP_NAME_POLYGON, 0U, &polygon)
            || cp_object_child(object, CP_NAME_POLYGON, 1U, &points))) {
        return false;
    }
    CpObjectText outline = cp_object_part(object, polygon);
    if (!cp_object_child(outline, CP_NAME_PTS, 0U, &points)
        || !first_child(cp_object_part(outline, points), span)) {
        return false;
    }
    span->start += polygon.start + points.start;
    span->end = polygon.start + points.end - 1U;
    while (span->end > span->start && object.data[span->end - 1U] != ')') {
        span->end--;
    }
    return true;
}

static bool set_outline(CpObjectText object, const CpBoardPoint *points, size_t count,
                        CpText *out)
{
    CpObjectSpan span;
    if (!cp_object_outline_valid(points, count,
                                 (bool)(cp_object_type(object) == CP_NAME_ZONE))
        || !outline_span(object, &span)) {
        return false;
    }
    CpObjectSpan none = {span.start, span.start};
    CpObjectSpan wide = cp_object_with_space(object.data, none);
    size_t start = out->len;
    cp_object_add(out, object.data, 0U, span.start);
    add_points(out, points, count, cp_object_part(object, wide));
    cp_object_add(out, object.data, span.end, object.len);
    if (cp_object_type(object) == CP_NAME_ZONE) {
        drop_copper(out, start);
    }
    return true;
}

/* KiCad makes a corner radius smaller that is more than half of a side. */
static bool set_rectangle(CpObjectText object, const CpBoardPoint *points, CpText *out)
{
    CpObjectSpan span;
    char number[CP_NAME_CAP];
    CpText text;
    int32_t radius = 0;
    size_t start = out->len;
    if (!set_ends(object, CP_NAME_START, points, 2U, out)) {
        return false;
    }
    int64_t width = (int64_t)points[0].x - (int64_t)points[1].x;
    int64_t height = (int64_t)points[0].y - (int64_t)points[1].y;
    width = width < 0 ? -width : width;
    height = height < 0 ? -height : height;
    int64_t most = (width < height ? width : height) / 2;
    CpObjectText changed = {out->data + start, out->len - start};
    if (out->failed || !cp_object_child_value(changed, CP_NAME_RADIUS, 0U, &span)
        || !cp_object_length_parse(cp_object_part(changed, span), &radius)
        || (int64_t)radius <= most) {
        return true;
    }
    size_t second = out->len;
    cp_text_init(&text, number, sizeof number);
    if (most > 0) {
        cp_object_length_add(&text, (int32_t)most);
    } else if (cp_object_child(changed, CP_NAME_RADIUS, 0U, &span)) {
        span = cp_object_with_space(changed.data, span);
    }
    cp_object_splice(changed, span, number, out);
    cp_object_move_down(out, start, second);
    return true;
}

bool cp_object_set_points(CpObjectText object, const CpBoardPoint *points,
                          size_t count, CpText *out, CpError *error)
{
    bool valid = false;
    if (!cp_object_points_valid(points, count)) {
        return cp_object_refuse(error, "outside_range",
            "A point is outside the range of KiCad coordinates.",
            "Use a position within 2147 mm of the origin.");
    }
    switch (cp_object_type(object)) {
    case CP_NAME_GR_RECT:
    case CP_NAME_FP_RECT:
        valid = (bool)(count == 2U && set_rectangle(object, points, out));
        break;
    case CP_NAME_SEGMENT:
    case CP_NAME_GR_LINE:
    case CP_NAME_FP_LINE:
        valid = (bool)(count == 2U && set_ends(object, CP_NAME_START, points, count, out));
        break;
    case CP_NAME_GR_CIRCLE:
    case CP_NAME_FP_CIRCLE:
        valid = (bool)(count == 2U && set_ends(object, CP_NAME_CENTER, points, count, out));
        break;
    case CP_NAME_ARC:
    case CP_NAME_GR_ARC:
    case CP_NAME_FP_ARC:
        valid = (bool)(count == 3U && set_ends(object, CP_NAME_START, points, count, out));
        break;
    case CP_NAME_GR_POLY:
    case CP_NAME_FP_POLY:
    case CP_NAME_ZONE:
        valid = (bool)(count >= 3U && set_outline(object, points, count, out));
        break;
    default:
        break;
    }
    return valid ? true : cp_object_refuse(error, "invalid_points",
        "The object cannot have these points.",
        "Give 2 different points for a line, rectangle or circle, 3 that are not on one line for an arc, and 3 or more without equal neighbours for a polygon or a zone with one outline.");
}

/* The members are texts in quotes. */
static bool find_member(CpObjectText members, const char *uuid, CpObjectSpan *span,
                        size_t *count)
{
    CpObjectWalk walk;
    bool found = false;
    *count = 0U;
    cp_object_init(&walk, members);
    for (size_t step = 0U; step <= members.len; ++step) {
        CpWalkEvent event = cp_object_next(&walk);
        if (event == CP_WALK_END || event == CP_WALK_BAD) {
            break;
        }
        if (event != CP_WALK_VALUE) {
            continue;
        }
        CpObjectSpan value = {walk.token.start, walk.token.start + walk.token.len};
        (*count)++;
        if (cp_object_uuid_is(cp_object_part(members, value), uuid)) {
            *span = value;
            found = true;
        }
    }
    return found;
}

bool cp_object_has_member(CpObjectText group, const char *uuid)
{
    CpObjectSpan list;
    CpObjectSpan span;
    size_t count = 0U;
    return (bool)(cp_object_child(group, CP_NAME_MEMBERS, 0U, &list)
                  && find_member(cp_object_part(group, list), uuid, &span, &count));
}

bool cp_object_remove_member(CpObjectText object, const char *uuid, bool *empty,
                             CpText *out, CpError *error)
{
    CpObjectSpan list;
    CpObjectSpan span;
    size_t count = 0U;
    if (!cp_object_child(object, CP_NAME_MEMBERS, 0U, &list)
        || !find_member(cp_object_part(object, list), uuid, &span, &count)) {
        return no_property(error, "The group does not contain the object.");
    }
    span.start += list.start;
    span.end += list.start;
    *empty = (bool)(count == 1U);
    remove_span(object, span, out);
    return true;
}
