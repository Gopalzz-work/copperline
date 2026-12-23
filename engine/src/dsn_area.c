#include "dsn_build.h"

#include <string.h>

/* The rule areas, zones, graphic copper and copper texts of a board for the
 * router. */

enum {
    TEXT_CAP = 4096
};

/* No letter of the KiCad font is wider than this part of the letter size, and no
 * line is higher. */
static const double LETTER_WIDTH = 1.5;
static const double LINE_HEIGHT = 2.0;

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

/* An area without tracks or vias. A hole in it is closed too. */
static void add_rule_area(CpDsnBuild *build, const CpBoardZone *zone,
                          CpBoardLayerSet layers)
{
    bool tracks = (bool)((zone->keepout & (uint32_t)CP_BOARD_KEEPOUT_TRACKS) != 0U);
    bool vias = (bool)((zone->keepout & (uint32_t)CP_BOARD_KEEPOUT_VIAS) != 0U);
    if ((tracks || vias) && zone_path(build, zone)) {
        CpDsnShape shape = {build->path.first, cp_dsn_path_corners(build), 0, true};
        CpDsnKeepout area = {layers, shape, tracks, vias, 0};
        cp_dsn_put(build, CP_DSN_LIST_KEEPOUTS, &area);
    }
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
    if (zone->teardrop || zone->net == CP_BOARD_NONE) {
        return;
    }
    if (zone->outline_count != 1U || never_connects(build, zone)
        || !zone_path(build, zone)) {
        build->left_out_zones++;
        return;
    }
    for (uint32_t i = 0U; i < build->index->copper_count; ++i) {
        CpDsnPlane plane = {zone->net, (CpBoardLayer)i, build->path.first,
                            cp_dsn_path_corners(build)};
        if (cp_dsn_layer_has(&layers, i)) {
            cp_dsn_put(build, CP_DSN_LIST_PLANES, &plane);
        }
    }
}

/* ---- Drawings ---------------------------------------------------------- */

static void add_drawing(CpDsnBuild *build, const CpBoardShape *shape)
{
    CpBoardShape solid = *shape;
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
    cp_dsn_graphic(build, &solid);
}

/* The number of letters in the longest line, and the number of lines. */
static void measure_text(const char *text, uint32_t *letters, uint32_t *lines) // NOLINT(bugprone-easily-swappable-parameters)
{
    uint32_t count = 0U;
    *letters = 0U;
    *lines = 1U;
    for (const char *at = text; *at != '\0'; ++at) {
        if (*at == '\n') {
            count = 0U;
            ++*lines;
        } else if (((unsigned char)*at & 0xC0U) != 0x80U) {
            count++;
        }
        *letters = count > *letters ? count : *letters;
    }
}

/* The index has no outline of the letters. Close a box that contains the text for
 * each direction of the lines. */
static bool add_text(CpDsnBuild *build, const CpBoardLabel *label)
{
    static const int32_t right[4] = {-1, 1, 1, -1};
    static const int32_t down[4] = {-1, -1, 1, 1};
    char text[TEXT_CAP];
    uint32_t letters = 0U;
    uint32_t lines = 0U;
    if (label->layer >= build->index->copper_count || label->hidden) {
        return true;
    }
    if (!cp_board_text_copy(build->index, label->text, text, sizeof text)
        || strstr(text, "${") != NULL) {
        return cp_dsn_refuse(build, "unsupported_board_copper",
            "A text on a copper layer is too long, or it has a variable.");
    }
    /* A tab is wider than a letter. */
    if (strchr(text, '\t') != NULL || cp_dsn_has_list(build, &label->source, "line_spacing")) {
        return cp_dsn_refuse(build, "unsupported_board_copper",
            "A text on a copper layer has a tab or its own line spacing.");
    }
    measure_text(text, &letters, &lines);
    if (letters == 0U) {
        return true;
    }
    double wide = (double)letters * LETTER_WIDTH * (double)label->size.x;
    double high = (double)lines * LINE_HEIGHT * (double)label->size.y;
    /* The position is in the middle of the text, or at one of its sides. */
    wide = (label->left || label->right ? wide : wide / 2.0) + (double)label->thickness;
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
        if (index->others[i].layer < index->copper_count
            && !cp_board_text_is(index, type, "generated")
            && !cp_board_text_is(index, type, "point")) {
            return cp_dsn_refuse(build, "unsupported_board_copper",
                "A copper layer has a text box, table, dimension, barcode or image.");
        }
    }
    for (uint32_t i = 0U; i < index->counts.zones; ++i) {
        add_zone(build, &index->zones[i]);
    }
    for (uint32_t i = 0U; i < index->counts.shapes; ++i) {
        add_drawing(build, &index->shapes[i]);
    }
    for (uint32_t i = 0U; i < index->counts.labels; ++i) {
        if (!add_text(build, &index->labels[i])) {
            return false;
        }
    }
    return true;
}
