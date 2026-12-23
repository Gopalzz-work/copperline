#include "board_object.h"
#include "text.h"

/* Sorted by name. The place in the table is the value of CpObjectName. */
static const char *const names[CP_NAME_COUNT] = {
    "", "angle", "arc", "arrow_direction", "at", "attr", "back", "back_post_machining",
    "backdrill", "barcode", "border", "cells", "center", "chamfer", "chamfer_ratio",
    "clearance", "column_count", "column_widths", "component_classes", "covering", "data",
    "descr", "dimension", "drill", "effects", "embedded_files", "embedded_fonts", "end",
    "extension_height", "fill", "filled_areas_thickness", "filled_polygon", "font", "footprint",
    "format", "fp_arc", "fp_circle", "fp_curve", "fp_line", "fp_poly", "fp_rect", "fp_text",
    "fp_text_box", "front", "front_post_machining", "general", "generated", "generator",
    "generator_version", "gr_arc", "gr_bbox", "gr_circle", "gr_curve", "gr_line", "gr_poly",
    "gr_rect", "gr_text", "gr_text_box", "group", "hatch", "height", "hide", "image",
    "island_area_min", "island_removal_mode", "justify", "keep_end_layers", "keepout", "layer",
    "layers", "leader_length", "locked", "members", "mid", "mode", "model", "module", "name",
    "net", "net_name", "offset", "orientation", "pad", "pad_to_mask_clearance",
    "pad_to_paste_clearance", "padstack", "paper", "path", "pinfunction", "pintype", "placed",
    "placement", "plugging", "point", "polygon", "primitives", "property", "pts", "radius",
    "rect_delta", "remove_unused_layers", "render_cache", "roundrect_rratio", "row_heights",
    "segment", "setup", "sheetfile", "sheetname", "size", "solder_mask_margin",
    "solder_mask_min_width", "solder_paste_margin", "solder_paste_margin_ratio",
    "solder_paste_ratio", "stackup", "start", "stroke", "style", "table", "table_cell", "tags",
    "target", "tenting", "tertiary_drill", "text_frame", "title_block", "tstamp", "type",
    "units", "unlocked", "uuid", "variant", "variants", "version", "via", "width", "xy", "zone",
    "zone_connect", "zone_layer_connections"
};

/* Compare a part of a text with a terminated name. */
static int compare_name(const char *text, size_t len, const char *name)
{
    size_t i = 0U;
    while (i < len && name[i] != '\0' && text[i] == name[i]) {
        i++;
    }
    int left = i < len ? (int)(unsigned char)text[i] : 0;
    return left - (int)(unsigned char)name[i];
}

CpObjectName cp_object_name(const char *text, size_t len)
{
    size_t low = 1U;
    size_t high = (size_t)CP_NAME_COUNT;
    while (low < high) {
        size_t middle = low + (high - low) / 2U;
        int order = compare_name(text, len, names[middle]);
        if (order == 0) {
            return (CpObjectName)middle;
        }
        if (order > 0) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    return CP_NAME_OTHER;
}

const char *cp_object_name_text(CpObjectName name)
{
    size_t at = (size_t)name;
    return names[at < (size_t)CP_NAME_COUNT ? at : 0U];
}

void cp_object_init(CpObjectWalk *walk, CpObjectText text)
{
    cp_board_lex_init(&walk->lexer, text.data, text.len);
    walk->token.kind = CP_BOARD_END;
    walk->token.start = 0U;
    walk->token.len = 0U;
    walk->token.line = 0U;
    walk->token.column = 0U;
    walk->name = walk->token;
    walk->depth = 0U;
    walk->index = 0U;
    walk->closing = false;
    walk->names[0] = CP_NAME_OTHER;
    walk->values[0] = 0U;
}

/* A list without a name starts with its content. That token is read again. */
static CpWalkEvent open_list(CpObjectWalk *walk)
{
    CpBoardLexer before = walk->lexer;
    if (walk->depth >= (size_t)CP_BOARD_MAX_DEPTH) {
        return CP_WALK_BAD;
    }
    cp_board_lex_next(&walk->lexer, &walk->name);
    if (walk->name.kind == CP_BOARD_BAD || walk->name.kind == CP_BOARD_END) {
        return CP_WALK_BAD;
    }
    if (walk->name.kind == CP_BOARD_OPEN || walk->name.kind == CP_BOARD_CLOSE) {
        walk->lexer = before;
        walk->name.len = 0U;
    }
    walk->depth++;
    walk->values[walk->depth] = 0U;
    walk->names[walk->depth] = walk->name.kind == CP_BOARD_SYMBOL
        ? cp_object_name(walk->lexer.text + walk->name.start, walk->name.len)
        : CP_NAME_OTHER;
    return CP_WALK_OPEN;
}

CpWalkEvent cp_object_next(CpObjectWalk *walk)
{
    if (walk->closing) {
        walk->closing = false;
        walk->depth--;
    }
    cp_board_lex_next(&walk->lexer, &walk->token);
    if (walk->token.kind == CP_BOARD_OPEN) {
        return open_list(walk);
    }
    if (walk->token.kind == CP_BOARD_CLOSE) {
        walk->closing = (bool)(walk->depth > 0U);
        return walk->closing ? CP_WALK_CLOSE : CP_WALK_BAD;
    }
    if (walk->token.kind == CP_BOARD_END) {
        return walk->depth == 0U ? CP_WALK_END : CP_WALK_BAD;
    }
    if (walk->token.kind == CP_BOARD_BAD || walk->depth == 0U) {
        return CP_WALK_BAD;
    }
    walk->index = walk->values[walk->depth];
    walk->values[walk->depth]++;
    return CP_WALK_VALUE;
}

bool cp_object_skip(CpObjectWalk *walk)
{
    size_t depth = walk->depth;
    /* Every token uses at least one byte, so the text length bounds the loop. */
    for (size_t step = 0U; step <= walk->lexer.len; ++step) {
        CpWalkEvent event = cp_object_next(walk);
        if (event == CP_WALK_CLOSE && walk->depth == depth) {
            return true;
        }
        if (event == CP_WALK_END || event == CP_WALK_BAD) {
            return false;
        }
    }
    return false;
}

CpObjectName cp_object_type(CpObjectText object)
{
    CpObjectWalk walk;
    cp_object_init(&walk, object);
    return cp_object_next(&walk) == CP_WALK_OPEN ? walk.names[1] : CP_NAME_OTHER;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool cp_object_child(CpObjectText object, CpObjectName name, size_t nth,
                     CpObjectSpan *span)
{
    CpObjectWalk walk;
    size_t seen = 0U;
    cp_object_init(&walk, object);
    for (size_t step = 0U; step <= object.len; ++step) {
        CpWalkEvent event = cp_object_next(&walk);
        if (event == CP_WALK_END || event == CP_WALK_BAD) {
            return false;
        }
        if (event != CP_WALK_OPEN || walk.depth != 2U) {
            continue;
        }
        size_t start = walk.token.start;
        bool wanted = (bool)(walk.names[2] == name);
        if (!cp_object_skip(&walk)) {
            return false;
        }
        if (wanted && seen == nth) {
            span->start = start;
            span->end = walk.token.start + 1U;
            return true;
        }
        seen += wanted ? 1U : 0U;
    }
    return false;
}

bool cp_object_value(CpObjectText object, size_t index, CpObjectSpan *span)
{
    CpObjectWalk walk;
    cp_object_init(&walk, object);
    for (size_t step = 0U; step <= object.len; ++step) {
        CpWalkEvent event = cp_object_next(&walk);
        if (event == CP_WALK_END || event == CP_WALK_BAD) {
            return false;
        }
        if (event == CP_WALK_VALUE && walk.depth == 1U && walk.index == index) {
            span->start = walk.token.start;
            span->end = walk.token.start + walk.token.len;
            return true;
        }
        if (event == CP_WALK_OPEN && walk.depth == 2U && !cp_object_skip(&walk)) {
            return false;
        }
    }
    return false;
}

bool cp_object_child_value(CpObjectText object, CpObjectName name, size_t index,
                           CpObjectSpan *span)
{
    CpObjectSpan list;
    CpObjectSpan value;
    if (!cp_object_child(object, name, 0U, &list)
        || !cp_object_value(cp_object_part(object, list), index, &value)) {
        return false;
    }
    span->start = list.start + value.start;
    span->end = list.start + value.end;
    return true;
}

CpObjectText cp_object_part(CpObjectText object, CpObjectSpan span)
{
    CpObjectText part = {object.data + span.start, span.end - span.start};
    return part;
}

bool cp_object_same(CpObjectText left, CpObjectText right)
{
    if (left.len != right.len) {
        return false;
    }
    for (size_t i = 0U; i < left.len; ++i) {
        if (left.data[i] != right.data[i]) {
            return false;
        }
    }
    return true;
}

static char ascii_lower(char c)
{
    return (char)(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
}

bool cp_object_uuid_is(CpObjectText token, const char *uuid)
{
    size_t quote = token.len >= 2U && token.data[0] == '"' ? 1U : 0U;
    size_t len = token.len - 2U * quote;
    for (size_t i = 0U; i < len; ++i) {
        if (uuid[i] == '\0' || ascii_lower(uuid[i]) != ascii_lower(token.data[quote + i])) {
            return false;
        }
    }
    return (bool)(len > 0U && uuid[len] == '\0');
}

/* The text of the span is equal to the value, with or without quotes. */
bool cp_object_is(CpObjectText object, CpObjectSpan span, const char *value)
{
    size_t start = span.start;
    size_t end = span.end;
    if (end - start >= 2U && object.data[start] == '"') {
        start++;
        end--;
    }
    return (bool)(compare_name(object.data + start, end - start, value) == 0);
}

void cp_object_add(CpText *out, const char *data, size_t start, size_t end)
{
    for (size_t i = start; i < end && !out->failed; ++i) {
        cp_text_char(out, data[i]);
    }
}

void cp_object_splice(CpObjectText object, CpObjectSpan span,
                      const char *replacement, CpText *out)
{
    cp_object_add(out, object.data, 0U, span.start);
    cp_text_add(out, replacement);
    cp_object_add(out, object.data, span.end, object.len);
}

void cp_object_move_down(CpText *out, size_t target, size_t start)
{
    size_t len = out->len - start;
    if (out->failed) {
        return;
    }
    for (size_t i = 0U; i < len; ++i) {
        out->data[target + i] = out->data[start + i];
    }
    out->len = target + len;
    out->data[out->len] = '\0';
}

CpObjectSpan cp_object_with_space(const char *data, CpObjectSpan span)
{
    CpObjectSpan wide = span;
    while (wide.start > 0U
           && (data[wide.start - 1U] == ' ' || data[wide.start - 1U] == '\t'
               || data[wide.start - 1U] == '\r' || data[wide.start - 1U] == '\n')) {
        wide.start--;
    }
    return wide;
}
