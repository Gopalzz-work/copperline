#include "board_index.h"
#include "board_object.h"
#include "text.h"

enum {
    ZONE_HATCH_NM = 500000,
    TEXT_MIN_NM = 1000,
    TEXT_MAX_NM = 250000000,
    POINTS_IN_LINE = 4
};

static bool invalid(CpError *error, const char *reason, const char *message)
{
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", reason, message,
        "Nothing was changed. Correct this value and send the complete batch again.");
    return false;
}

static CpObjectText text_of(const char *value)
{
    CpObjectText text = {value, 0U};
    while (value != NULL && value[text.len] != '\0') {
        text.len++;
    }
    return text;
}

static void line(CpText *out, size_t depth, const char *value)
{
    cp_text_char(out, '\n');
    for (size_t i = 0U; i < depth; ++i) {
        cp_text_char(out, '\t');
    }
    cp_text_add(out, value);
}

static void add_pair(CpText *out, const char *name, CpBoardPoint point)
{
    line(out, 2U, "(");
    cp_text_add(out, name);
    cp_text_char(out, ' ');
    cp_object_length_add(out, point.x);
    cp_text_char(out, ' ');
    cp_object_length_add(out, point.y);
    cp_text_char(out, ')');
}

static void add_length(CpText *out, size_t depth, const char *name, int32_t value)
{
    line(out, depth, "(");
    cp_text_add(out, name);
    cp_text_char(out, ' ');
    cp_object_length_add(out, value);
    cp_text_char(out, ')');
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void add_quoted(CpText *out, const char *name, const char *value)
{
    line(out, 2U, "(");
    cp_text_add(out, name);
    cp_text_char(out, ' ');
    cp_object_quoted_add(out, value);
    cp_text_char(out, ')');
}

static void add_points(CpText *out, size_t depth, const CpObjectSpec *spec)
{
    line(out, depth, "(pts");
    for (size_t i = 0U; i < spec->point_count; ++i) {
        if (i % (size_t)POINTS_IN_LINE == 0U) {
            line(out, depth + 1U, "(xy ");
        } else {
            cp_text_add(out, " (xy ");
        }
        cp_object_length_add(out, spec->points[i].x);
        cp_text_char(out, ' ');
        cp_object_length_add(out, spec->points[i].y);
        cp_text_char(out, ')');
    }
    line(out, depth, ")");
}

static bool same_point(CpBoardPoint left, CpBoardPoint right)
{
    return (bool)(left.x == right.x && left.y == right.y);
}

/* The number of points of a new object, or 0 for a type that Copperline cannot
 * make. An outline has this number or more. */
static size_t points_needed(CpObjectName type)
{
    switch (type) {
    case CP_NAME_VIA:
    case CP_NAME_GR_TEXT:
        return 1U;
    case CP_NAME_SEGMENT:
    case CP_NAME_GR_LINE:
    case CP_NAME_GR_RECT:
    case CP_NAME_GR_CIRCLE:
        return 2U;
    case CP_NAME_ARC:
    case CP_NAME_GR_ARC:
    case CP_NAME_GR_POLY:
    case CP_NAME_ZONE:
        return 3U;
    default:
        return 0U;
    }
}

static bool check_points(const CpObjectSpec *spec, CpError *error)
{
    size_t needed = points_needed(spec->type);
    bool outline = (bool)(spec->type == CP_NAME_ZONE || spec->type == CP_NAME_GR_POLY);
    if (needed == 0U) {
        return invalid(error, "invalid_type", "Copperline cannot make an object of this type.");
    }
    if (spec->points == NULL || spec->point_count < needed
        || spec->point_count > (outline ? (size_t)CP_OBJECT_MAX_OUTLINE : needed)) {
        return invalid(error, "invalid_points",
            "The number of points is not correct for the type of the new object.");
    }
    if (!cp_object_points_valid(spec->points, spec->point_count)
        || !cp_object_length_valid(spec->width) || !cp_object_length_valid(spec->size)
        || !cp_object_length_valid(spec->drill) || !cp_object_length_valid(spec->clearance)
        || !cp_object_length_valid(spec->min_thickness)
        || !cp_object_length_valid(spec->thermal_gap)
        || !cp_object_length_valid(spec->thermal_bridge)) {
        return invalid(error, "outside_range",
            "A point or length is outside the range of KiCad coordinates.");
    }
    if (needed == 2U && same_point(spec->points[0], spec->points[1])) {
        return invalid(error, "invalid_points", "The two points of the new object are equal.");
    }
    if (outline && !cp_object_outline_valid(spec->points, spec->point_count,
                                            (bool)(spec->type == CP_NAME_ZONE))) {
        return invalid(error, "invalid_points",
            "Two points of the outline that follow each other are equal. Do not repeat the first point of a zone.");
    }
    if (needed == 3U && !outline
        && cp_object_direction(spec->points[0], spec->points[1], spec->points[2]) == 0) {
        return invalid(error, "invalid_points", "The three points of the arc are on one line, or almost.");
    }
    return true;
}

static bool check_copper(const CpObjectSpec *spec, const CpObjectLayers *layers,
                         CpError *error)
{
    bool last = (bool)(spec->last_layer == NULL
        || (cp_object_layer_named(layers, spec->last_layer)
            && cp_object_layer_copper(layers, text_of(spec->last_layer)) < layers->copper_count));
    if (cp_object_layer_copper(layers, text_of(spec->layer)) >= layers->copper_count || !last) {
        return invalid(error, "layer_not_copper",
            "The new object needs a copper layer that the board has, for example F.Cu.");
    }
    return true;
}

static void add_identity(CpText *out, const CpObjectSpec *spec)
{
    /* KiCad writes an empty name for a track or via without a net. */
    add_quoted(out, "net", spec->net == NULL ? "" : spec->net);
    add_quoted(out, "uuid", spec->uuid);
    line(out, 1U, ")");
}

static bool create_track(const CpObjectSpec *spec, const CpObjectLayers *layers,
                         CpText *out, CpError *error)
{
    bool arc = (bool)(spec->type == CP_NAME_ARC);
    if (!check_copper(spec, layers, error)) {
        return false;
    }
    if (spec->width <= 0) {
        return invalid(error, "invalid_width", "A track needs a width of more than 0.");
    }
    cp_text_add(out, arc ? "(arc" : "(segment");
    add_pair(out, "start", spec->points[0]);
    if (arc) {
        add_pair(out, "mid", spec->points[1]);
    }
    add_pair(out, "end", spec->points[spec->point_count - 1U]);
    add_length(out, 2U, "width", spec->width);
    add_quoted(out, "layer", spec->layer);
    add_identity(out, spec);
    return true;
}

/* Find the first and last copper layer from the top of the board. */
static void layer_range(const CpObjectSpec *spec, const CpObjectLayers *layers,
                        // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
                        size_t *top, size_t *bottom)
{
    size_t first = cp_object_layer_copper(layers, text_of(spec->layer));
    size_t last = spec->last_layer != NULL
        ? cp_object_layer_copper(layers, text_of(spec->last_layer)) : first;
    *top = first < last ? first : last;
    *bottom = first < last ? last : first;
}

static const char *via_kind(const CpObjectSpec *spec, const CpObjectLayers *layers,
                            size_t top, size_t bottom)
{
    if (spec->micro) {
        return "(via micro";
    }
    if (top == 0U && bottom + 1U == layers->copper_count) {
        return "(via";
    }
    return top == 0U || bottom + 1U == layers->copper_count ? "(via blind" : "(via buried";
}

static bool create_via(const CpObjectSpec *spec, const CpObjectLayers *layers,
                       CpText *out, CpError *error)
{
    size_t top = 0U;
    size_t bottom = layers->copper_count - 1U;
    if (spec->last_layer != NULL) {
        if (!check_copper(spec, layers, error)) {
            return false;
        }
        layer_range(spec, layers, &top, &bottom);
    } else if (spec->layer != NULL) {
        size_t only = cp_object_layer_copper(layers, text_of(spec->layer));
        bool outer = (bool)(cp_object_layer_named(layers, spec->layer)
                            && (only == 0U || only == bottom));
        top = outer ? top : bottom;
    }
    if (top == bottom || spec->drill <= 0 || spec->size <= spec->drill) {
        return invalid(error, "invalid_via",
            "A via needs two copper layers, and a diameter larger than its hole.");
    }
    cp_text_add(out, via_kind(spec, layers, top, bottom));
    add_pair(out, "at", spec->points[0]);
    add_length(out, 2U, "size", spec->size);
    add_length(out, 2U, "drill", spec->drill);
    line(out, 2U, "(layers ");
    cp_object_quoted_add(out, layers->copper[top]);
    cp_text_char(out, ' ');
    cp_object_quoted_add(out, layers->copper[bottom]);
    cp_text_char(out, ')');
    add_identity(out, spec);
    return true;
}

static void add_keepout(CpText *out, uint32_t bits)
{
    static const char *const items[5] = {"(tracks ", "(vias ", "(pads ", "(copperpour ",
                                         "(footprints "};
    static const uint32_t masks[5] = {CP_BOARD_KEEPOUT_TRACKS, CP_BOARD_KEEPOUT_VIAS,
        CP_BOARD_KEEPOUT_PADS, CP_BOARD_KEEPOUT_COPPER, CP_BOARD_KEEPOUT_FOOTPRINTS};
    line(out, 2U, "(keepout");
    for (size_t i = 0U; i < 5U; ++i) {
        line(out, 3U, items[i]);
        cp_text_add(out, (bits & masks[i]) != 0U ? "not_allowed)" : "allowed)");
    }
    line(out, 2U, ")");
    line(out, 2U, "(placement");
    line(out, 3U, "(enabled no)");
    line(out, 3U, "(sheetname \"\")");
    line(out, 2U, ")");
}

static void add_zone_layers(const CpObjectSpec *spec, const CpObjectLayers *layers,
                            CpText *out)
{
    size_t top = 0U;
    size_t bottom = 0U;
    layer_range(spec, layers, &top, &bottom);
    line(out, 2U, top == bottom ? "(layer" : "(layers");
    /* KiCad writes the layers of a zone in the order of their numbers. */
    size_t from = 0U;
    for (size_t count = top; count <= bottom; ++count) {
        size_t next = top;
        size_t least = SIZE_MAX;
        for (size_t i = top; i <= bottom; ++i) {
            size_t number = layers->copper_number[i];
            next = number >= from && number < least ? i : next;
            least = number >= from && number < least ? number : least;
        }
        cp_text_char(out, ' ');
        cp_object_quoted_add(out, layers->copper[next]);
        from = layers->copper_number[next] + 1U;
    }
    cp_text_char(out, ')');
}

/* The zone has no copper. KiCad fills it. */
static bool create_zone(const CpObjectSpec *spec, const CpObjectLayers *layers,
                        CpText *out, CpError *error)
{
    if (!check_copper(spec, layers, error)) {
        return false;
    }
    if (spec->priority > (uint32_t)INT32_MAX || spec->min_thickness <= 0 || spec->clearance < 0 || spec->thermal_gap < 0
        || spec->thermal_bridge < 0) {
        return invalid(error, "invalid_zone",
            "A zone needs a minimum width of more than 0, no negative clearance or thermal size, and a priority that KiCad can store.");
    }
    cp_text_add(out, "(zone");
    if (spec->net != NULL && spec->net[0] != '\0' && spec->keepout == 0U) {
        add_quoted(out, "net", spec->net);
    }
    add_zone_layers(spec, layers, out);
    add_quoted(out, "uuid", spec->uuid);
    if (spec->name != NULL && spec->name[0] != '\0') {
        add_quoted(out, "name", spec->name);
    }
    add_length(out, 2U, "hatch edge", ZONE_HATCH_NM);
    if (spec->priority > 0U) {
        line(out, 2U, "(priority ");
        cp_text_uint(out, spec->priority);
        cp_text_char(out, ')');
    }
    line(out, 2U, "(connect_pads");
    add_length(out, 3U, "clearance", spec->keepout == 0U ? spec->clearance : 0);
    line(out, 2U, ")");
    add_length(out, 2U, "min_thickness", spec->min_thickness);
    if (spec->keepout != 0U) {
        add_keepout(out, spec->keepout);
    }
    line(out, 2U, "(fill");
    add_length(out, 3U, "thermal_gap", spec->thermal_gap);
    add_length(out, 3U, "thermal_bridge_width", spec->thermal_bridge);
    line(out, 3U, "(island_removal_mode 0)");
    line(out, 2U, ")");
    line(out, 2U, "(polygon");
    add_points(out, 3U, spec);
    line(out, 2U, ")");
    line(out, 1U, ")");
    return true;
}

static void add_shape(const CpObjectSpec *spec, CpText *out)
{
    CpBoardPoint first = spec->points[0];
    CpBoardPoint last = spec->points[spec->point_count - 1U];
    switch (spec->type) {
    case CP_NAME_GR_POLY:
        cp_text_add(out, "(gr_poly");
        add_points(out, 2U, spec);
        break;
    case CP_NAME_GR_CIRCLE:
        cp_text_add(out, "(gr_circle");
        add_pair(out, "center", first);
        add_pair(out, "end", last);
        break;
    case CP_NAME_GR_ARC: {
        /* KiCad writes the points of a graphic arc in one direction. */
        CpBoardPoint middle = spec->points[1];
        bool swap = (bool)(cp_object_direction(first, middle, last) < 0);
        (void)cp_object_arc_middle(spec->points, &middle);
        cp_text_add(out, "(gr_arc");
        add_pair(out, "start", swap ? last : first);
        add_pair(out, "mid", middle);
        add_pair(out, "end", swap ? first : last);
        break;
    }
    case CP_NAME_GR_RECT: {
        CpBoardPoint min = {first.x < last.x ? first.x : last.x,
                            first.y < last.y ? first.y : last.y};
        CpBoardPoint max = {first.x < last.x ? last.x : first.x,
                            first.y < last.y ? last.y : first.y};
        cp_text_add(out, "(gr_rect");
        add_pair(out, "start", min);
        add_pair(out, "end", max);
        break;
    }
    default:
        cp_text_add(out, "(gr_line");
        add_pair(out, "start", first);
        add_pair(out, "end", last);
        break;
    }
}

static bool create_shape(const CpObjectSpec *spec, const CpObjectLayers *layers,
                         CpText *out, CpError *error)
{
    if (spec->net != NULL && spec->net[0] != '\0' && !check_copper(spec, layers, error)) {
        return false;
    }
    bool open = (bool)(spec->type == CP_NAME_GR_LINE || spec->type == CP_NAME_GR_ARC);
    if (spec->width < 0 || (spec->width == 0 && (open || !spec->filled))) {
        return invalid(error, "invalid_width",
            "A graphic needs a line width of more than 0, or a filled area.");
    }
    CpBoardPoint middle;
    if (spec->type == CP_NAME_GR_ARC && !cp_object_arc_middle(spec->points, &middle)) {
        return invalid(error, "invalid_points", "The middle of the arc is outside the board.");
    }
    add_shape(spec, out);
    line(out, 2U, "(stroke");
    add_length(out, 3U, "width", spec->width);
    line(out, 3U, "(type solid)");
    line(out, 2U, ")");
    if (!open) {
        line(out, 2U, spec->filled ? "(fill yes)" : "(fill no)");
    }
    add_quoted(out, "layer", spec->layer);
    if (spec->net != NULL && spec->net[0] != '\0') {
        add_quoted(out, "net", spec->net);
    }
    add_quoted(out, "uuid", spec->uuid);
    line(out, 1U, ")");
    return true;
}

static bool create_text(const CpObjectSpec *spec, CpText *out, CpError *error)
{
    if (!cp_object_angle_valid(spec->angle)) {
        return invalid(error, "invalid_angle", "The angle is more than one turn.");
    }
    if (spec->text == NULL || spec->text[0] == '\0' || spec->size <= 0 || spec->width <= 0
        || spec->width >= spec->size || spec->size < (int32_t)TEXT_MIN_NM
        || spec->size > (int32_t)TEXT_MAX_NM) {
        return invalid(error, "invalid_text",
            "A text needs content, a letter size from 0.001 to 250 mm, and a line width smaller than the letter size.");
    }
    cp_text_add(out, "(gr_text ");
    cp_object_quoted_add(out, spec->text);
    line(out, 2U, "(at ");
    cp_object_length_add(out, spec->points[0].x);
    cp_text_char(out, ' ');
    cp_object_length_add(out, spec->points[0].y);
    cp_text_char(out, ' ');
    cp_object_angle_add(out, cp_object_angle_turn(spec->angle));
    cp_text_char(out, ')');
    add_quoted(out, "layer", spec->layer);
    add_quoted(out, "uuid", spec->uuid);
    line(out, 2U, "(effects");
    line(out, 3U, "(font");
    line(out, 4U, "(size ");
    cp_object_length_add(out, spec->size);
    cp_text_char(out, ' ');
    cp_object_length_add(out, spec->size);
    cp_text_char(out, ')');
    add_length(out, 4U, "thickness", spec->width);
    line(out, 3U, ")");
    /* A text on the bottom side is readable from the bottom. */
    if (spec->layer[0] == 'B' && spec->layer[1] == '.') {
        line(out, 3U, "(justify mirror)");
    }
    line(out, 2U, ")");
    line(out, 1U, ")");
    return true;
}

bool cp_object_create(const CpObjectSpec *spec, const CpObjectLayers *layers,
                      CpText *out, CpError *error)
{
    if (!check_points(spec, error)) {
        return false;
    }
    if (spec->type != CP_NAME_VIA
        && (spec->layer == NULL || !cp_object_layer_named(layers, spec->layer))) {
        return invalid(error, "layer_not_found", "The board does not have this layer.");
    }
    switch (spec->type) {
    case CP_NAME_SEGMENT:
    case CP_NAME_ARC:
        return create_track(spec, layers, out, error);
    case CP_NAME_VIA:
        return create_via(spec, layers, out, error);
    case CP_NAME_ZONE:
        return create_zone(spec, layers, out, error);
    case CP_NAME_GR_LINE:
    case CP_NAME_GR_RECT:
    case CP_NAME_GR_CIRCLE:
    case CP_NAME_GR_ARC:
    case CP_NAME_GR_POLY:
        return create_shape(spec, layers, out, error);
    case CP_NAME_GR_TEXT:
        return create_text(spec, out, error);
    default:
        return invalid(error, "invalid_type", "Copperline cannot make an object of this type.");
    }
}
