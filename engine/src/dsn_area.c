#include "dsn_build.h"
#include "ses_geom.h"

#include <string.h>

/* The rule areas, zones, graphic copper and copper texts of a board for the
 * router. */

enum {
    TEXT_CAP = 4096
};

/* Parts of the letter size in the KiCad font. No ASCII letter is wider than 1.34,
 * and no other one is wider than 2.77. Half of a line is at least 0.85 for ASCII
 * letters and 1.26 for all letters. */
static const double LETTER_WIDTH = 1.5;
static const double LINE_HEIGHT = 2.0;
static const double HIGH_LINE = 2.6;
/* The top of an italic letter moves by an eighth of its height, and a text with an
 * inverted background has a margin of a ninth. */
static const double SIDE_MARGIN = 0.25;

/* ---- Zones ------------------------------------------------------------- */

/* Make the path of the outline of a zone. */
static bool zone_path(CpDsnBuild *build, const CpBoardZone *zone)
{
    const CpBoardIndex *index = build->index;
    const CpBoardPolygon *outline = &index->polygons[zone->first_polygon];
    if (zone->outline_count == 0U || outline->point_count < 3U) {
        return false;
    }
    cp_dsn_path_closed(build, &index->points[outline->first_point], outline->point_count,
                       outline->arc_count > 0U ? &index->arcs[outline->first_arc] : NULL,
                       outline->arc_count);
    return (bool)(cp_dsn_path_corners(build) >= 3U);
}

/* Does KiCad leave a space around the pads of the net in this zone? */
static bool never_connects(const CpDsnBuild *build, const CpBoardZone *zone)
{
    CpDsnField mode = {"connect_pads", {0U, 0U}};
    cp_dsn_fields(build, &zone->source, &mode, 1U);
    return cp_board_text_is(build->index, mode.value, "no");
}

/* An area without tracks, vias or pads. A hole in it is closed too. */
static void add_rule_area(CpDsnBuild *build, const CpBoardZone *zone,
                          CpBoardLayerSet layers)
{
    bool tracks = (bool)((zone->keepout & (uint32_t)CP_BOARD_KEEPOUT_TRACKS) != 0U);
    bool vias = (bool)((zone->keepout & (uint32_t)CP_BOARD_KEEPOUT_VIAS) != 0U);
    bool pads = (bool)((zone->keepout & (uint32_t)CP_BOARD_KEEPOUT_PADS) != 0U);
    if ((tracks || vias || pads) && zone_path(build, zone)) {
        CpDsnShape shape = {build->path.first, cp_dsn_path_corners(build), 0, true};
        CpDsnKeepout area = {layers, shape, tracks, vias, 0, 0, pads, CP_BOARD_NONE,
                             {{0U, 0U}}};
        cp_dsn_put(build, CP_DSN_LIST_KEEPOUTS, &area);
    }
}

/* A teardrop has the net of its pad, and the board has it again when KiCad fills it. */
static CpDsnPlaneUse use_of(const CpDsnBuild *build, const CpBoardZone *zone)
{
    if (zone->net == CP_BOARD_NONE) {
        return CP_DSN_PLANE_APART;
    }
    return zone->teardrop || zone->outline_count != 1U || never_connects(build, zone)
        ? CP_DSN_PLANE_PARTLY : CP_DSN_PLANE_JOINS;
}

static void add_zone(CpDsnBuild *build, const CpBoardZone *zone)
{
    CpBoardLayerSet layers = cp_dsn_copper_layers(build, zone->layers);
    if (layers.bits[0] == 0U) {
        return;
    }
    if (zone->rule_area) {
        add_rule_area(build, zone, layers);
        return;
    }
    const CpDsnPlaneUse use = use_of(build, zone);
    const bool good = zone_path(build, zone);
    if (!zone->teardrop && zone->net != CP_BOARD_NONE
        && (!good || use != CP_DSN_PLANE_JOINS)) {
        build->left_out_zones++;
    }
    if (!good) {
        return;
    }
    for (uint32_t i = 0U; i < build->index->copper_count; ++i) {
        CpDsnPlane plane = {zone->net, (CpBoardLayer)i, build->path.first,
                            cp_dsn_path_corners(build),
                            zone->clearance > 0 ? zone->clearance : 0, use};
        if (cp_dsn_layer_has(&layers, i)) {
            cp_dsn_put(build, CP_DSN_LIST_PLANES, &plane);
        }
    }
}

/* ---- Drawings ---------------------------------------------------------- */

static CpSesShape shape_of(const CpDsnBuild *build, const CpDsnShape *shape)
{
    CpSesShape result = {&cp_dsn_points(build)[shape->first_point], shape->point_count,
                         (double)shape->width / 2.0, shape->filled, shape->filled};
    return result;
}

/* Is the area near this box? */
static bool is_near(const CpSesShape *area, const CpBoardBox *box)
{
    bool left = true;
    bool right = true;
    bool above = true;
    bool below = true;
    for (uint32_t i = 0U; i < area->count; ++i) {
        double x = (double)area->points[i].x;
        double y = (double)area->points[i].y;
        left = (bool)(left && x + area->radius < (double)box->min.x);
        right = (bool)(right && x - area->radius > (double)box->max.x);
        above = (bool)(above && y + area->radius < (double)box->min.y);
        below = (bool)(below && y - area->radius > (double)box->max.y);
    }
    return (bool)(!left && !right && !above && !below);
}

static bool overlaps_pad(CpDsnBuild *build, const CpDsnPad *pad, const CpDsnKeepout *area)
{
    const CpDsnCopper *copper = build->lists[CP_DSN_LIST_COPPER].bytes;
    const CpSesShape shape = shape_of(build, &area->shape);
    for (uint32_t i = 0U; i < pad->copper_count; ++i) {
        const CpDsnCopper *part = &copper[pad->first_copper + i];
        const CpSesShape other = shape_of(build, &part->shape);
        if (cp_board_layer_overlap(area->layers, part->layers)
            && cp_dsn_spend(build, (uint64_t)shape.count * other.count)
            && cp_ses_closer(&other, &shape, -(double)CP_DSN_TOLERANCE_NM)) {
            return true;
        }
    }
    return false;
}

static void close_pads_at(CpDsnBuild *build, const CpDsnKeepout *area)
{
    const CpDsnPad *pads = build->lists[CP_DSN_LIST_PADS].bytes;
    const CpBoardBox *boxes = build->lists[CP_DSN_LIST_BOXES].bytes;
    const CpSesShape shape = shape_of(build, &area->shape);
    const uint32_t count = build->lists[CP_DSN_LIST_PADS].count;
    bool enough = cp_dsn_spend(build, (uint64_t)count * shape.count);
    for (uint32_t i = 0U; enough && i < count; ++i) {
        uint32_t net = pads[i].net;
        if (net != CP_BOARD_NONE && build->uses[net] == CP_DSN_NET_ROUTED
            && is_near(&shape, &boxes[i]) && overlaps_pad(build, &pads[i], area)) {
            build->uses[net] = CP_DSN_NET_DRAWN;
        }
    }
}

/* Copper without a net on a pad is an error in KiCad. The router can go over it from
 * the middle of the pad, and then the check refuses the complete session. So keep the
 * net of the pad from the router. first is the first new area. */
static void close_pads(CpDsnBuild *build, uint32_t first)
{
    const CpDsnList *areas = &build->lists[CP_DSN_LIST_KEEPOUTS];
    const CpDsnKeepout *area = areas->bytes;
    for (uint32_t i = first; cp_dsn_points(build) != NULL && i < areas->count; ++i) {
        close_pads_at(build, &area[i]);
    }
}

static void add_drawing(CpDsnBuild *build, const CpBoardShape *shape)
{
    CpBoardShape solid = *shape;
    CpDsnField margin = {"solder_mask_margin", {0U, 0U}};
    if (shape->parent.kind == CP_BOARD_KIND_PAD
        || shape->layer >= build->index->copper_count) {
        return;
    }
    if (shape->fill == CP_BOARD_FILL_HATCH) {
        solid.fill = CP_BOARD_FILL_SOLID;
    }
    build->target = CP_DSN_TARGET_KEEPOUT;
    build->area_clearance = cp_dsn_net_clearance(build, shape->net);
    build->layers = cp_dsn_layer_only(shape->layer);
    build->area_net = shape->net;
    build->area_span = build->layers;
    cp_dsn_fields(build, &shape->source, &margin, 1U);
    cp_dsn_mask_margin(build, &margin);
    const uint32_t first = build->lists[CP_DSN_LIST_KEEPOUTS].count;
    cp_dsn_graphic(build, &solid);
    if (shape->net == CP_BOARD_NONE) {
        close_pads(build, first);
    }
}

/* The size of a text. A letter that is not ASCII has the width of two letters. */
typedef struct {
    uint32_t letters;
    uint32_t lines;
    bool high;
} TextSize;

static TextSize measure_text(const char *text)
{
    uint32_t count = 0U;
    TextSize size = {0U, 1U, false};
    for (const char *at = text; *at != '\0'; ++at) {
        if (*at == '\n') {
            count = 0U;
            size.lines++;
        } else if (((unsigned char)*at & 0xC0U) != 0x80U) {
            bool ascii = (bool)((unsigned char)*at < 0x80U);
            size.high = (bool)(size.high || !ascii);
            count += ascii ? 1U : 2U;
        }
        size.letters = count > size.letters ? count : size.letters;
    }
    return size;
}

/* Copy the text. Refuse a text with a size that is not known. */
static bool read_text(const CpDsnBuild *build, const CpBoardLabel *label, char text[TEXT_CAP])
{
    if (!cp_board_text_copy(build->index, label->text, text, (size_t)TEXT_CAP)
        || strstr(text, "${") != NULL || strstr(text, "@{") != NULL) {
        return cp_dsn_refuse(build, "unsupported_board_copper",
            "A text on a copper layer is too long, or it has a variable or expression.");
    }
    /* A tab is wider than a letter. */
    if (strchr(text, '\t') != NULL || cp_dsn_has_list(build, &label->source, "line_spacing")) {
        return cp_dsn_refuse(build, "unsupported_board_copper",
            "A text on a copper layer has a tab or its own line spacing.");
    }
    if (cp_dsn_has_list(build, &label->source, "face")) {
        return cp_dsn_refuse(build, "unsupported_board_copper",
            "A text on a copper layer has a font that is not the KiCad font.");
    }
    return true;
}

/* The index has no outline of the letters. Close a box that contains the text for
 * each direction of the lines. */
static bool add_text(CpDsnBuild *build, const CpBoardLabel *label)
{
    static const int32_t right[4] = {-1, 1, 1, -1};
    static const int32_t down[4] = {-1, -1, 1, 1};
    char text[TEXT_CAP];
    if (label->layer >= build->index->copper_count || label->hidden) {
        return true;
    }
    if (!read_text(build, label, text)) {
        return false;
    }
    const TextSize size = measure_text(text);
    if (size.letters == 0U) {
        return true;
    }
    double wide = (double)size.letters * LETTER_WIDTH * (double)label->size.x;
    double line = size.high ? HIGH_LINE : LINE_HEIGHT;
    double high = (double)size.lines * line * (double)label->size.y;
    double side = (double)label->thickness + SIDE_MARGIN * (double)label->size.y;
    /* The position is in the middle of the text, or at one of its sides. */
    wide = (label->left || label->right ? wide : wide / 2.0) + side;
    high = (label->top || label->bottom ? high : high / 2.0) + (double)label->thickness;
    for (uint32_t i = 0U; i < 4U; ++i) {
        CpBoardPoint corner = {cp_dsn_whole((double)right[i] * wide),
                               cp_dsn_whole((double)down[i] * high)};
        CpBoardPoint turned = cp_board_rotate(corner, label->angle);
        CpBoardPoint point = {cp_dsn_whole((double)label->position.x + (double)turned.x),
                              cp_dsn_whole((double)label->position.y + (double)turned.y)};
        if (i == 0U) {
            cp_dsn_path_start(build, point);
        } else {
            cp_dsn_path_line(build, point);
        }
    }
    build->target = CP_DSN_TARGET_KEEPOUT;
    build->area_clearance = cp_dsn_net_clearance(build, CP_BOARD_NONE);
    build->layers = cp_dsn_layer_only(label->layer);
    build->area_net = CP_BOARD_NONE;
    build->area_span = build->layers;
    cp_dsn_path_area(build);
    return true;
}

bool cp_dsn_areas(CpDsnBuild *build)
{
    const CpBoardIndex *index = build->index;
    for (uint32_t i = 0U; i < index->counts.others; ++i) {
        /* The tracks of a tuning pattern have their own records. A point is not
         * copper. */
        CpBoardText type = index->others[i].type;
        if (index->others[i].footprint == CP_BOARD_NONE && cp_board_text_is(index, type, "setup")) {
            CpDsnField margin = {"pad_to_mask_clearance", {0U, 0U}};
            cp_dsn_fields(build, &index->others[i].source, &margin, 1U);
            cp_dsn_mask_margin(build, &margin);
        }
        if (index->others[i].layer < index->copper_count
            && !cp_board_text_is(index, type, "generated")
            && !cp_board_text_is(index, type, "point")) {
            return cp_dsn_refuse(build, "unsupported_board_copper",
                "A copper layer has a text box, table, dimension, barcode or image.");
        }
    }
    for (uint32_t i = 0U; i < index->counts.zones; ++i) {
        build->source.kind = CP_BOARD_KIND_ZONE;
        build->source.index = i;
        add_zone(build, &index->zones[i]);
    }
    for (uint32_t i = 0U; i < index->counts.shapes; ++i) {
        build->source.kind = CP_BOARD_KIND_SHAPE;
        build->source.index = i;
        add_drawing(build, &index->shapes[i]);
    }
    for (uint32_t i = 0U; i < index->counts.labels; ++i) {
        build->source.kind = CP_BOARD_KIND_LABEL;
        build->source.index = i;
        if (!add_text(build, &index->labels[i])) {
            return false;
        }
    }
    return true;
}
