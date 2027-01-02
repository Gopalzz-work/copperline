#include "board_index_build.h"

/* KiCad gives a zone without the field these values. */
enum {
    DEFAULT_CLEARANCE = 500000,
    DEFAULT_THICKNESS = 250000,
    DEFAULT_GAP = 508, /* In micrometres, as thermal_gap. */
    UM = 1000,
    GAP_MAX = 65 * 1000 * 1000
};

/* The outline records of a zone come before its filled polygons. KiCad writes
 * them in this order. If a file has another order, move the last record. */
static void sort_outline(CpBoardBuilder *builder, const CpBoardZone *zone)
{
    CpBoardPolygon *polygons = builder->index->polygons;
    uint32_t first = zone->first_polygon + zone->outline_count;
    if (zone->fill_count == 0U || !cp_board_stored(builder)) {
        return;
    }
    CpBoardPolygon last = polygons[first + zone->fill_count];
    for (uint32_t i = zone->fill_count; i > 0U; --i) {
        polygons[first + i] = polygons[first + i - 1U];
    }
    polygons[first] = last;
}

static CpBoardLayer first_layer(const CpBoardIndex *index, CpBoardLayerSet layers)
{
    for (uint32_t i = 0U; i < index->layer_count; ++i) {
        if (cp_board_layer_has(layers, (CpBoardLayer)i)) {
            return (CpBoardLayer)i;
        }
    }
    return (CpBoardLayer)CP_BOARD_NO_LAYER;
}

static void read_polygon(CpBoardBuilder *builder, CpBoardZone *zone, bool fill)
{
    static const CpBoardPolygon empty = {0};
    CpBoardPolygon polygon = empty;
    CpBoardRun run = {0U, 0U};
    polygon.zone = builder->counts.zones;
    polygon.first_point = builder->counts.points;
    polygon.first_arc = builder->counts.arcs;
    polygon.box = cp_board_box_empty();
    polygon.layer = (CpBoardLayer)CP_BOARD_NO_LAYER;
    while (cp_board_next_list(builder)) {
        if (cp_board_token_is(builder, "pts")) {
            cp_board_read_points(builder, &run);
        } else if (cp_board_token_is(builder, "layer")) {
            cp_board_field_layer(builder, &polygon.layer);
        } else if (cp_board_token_is(builder, "island")) {
            cp_board_field_flag(builder, &polygon.island);
        } else {
            cp_board_field_skip(builder);
        }
    }
    polygon.point_count = run.points;
    polygon.arc_count = run.arcs;
    if (fill && polygon.layer == (CpBoardLayer)CP_BOARD_NO_LAYER) {
        polygon.layer = first_layer(builder->index, zone->layers);
    }
    if (cp_board_stored(builder)) {
        cp_board_box_line(&polygon.box, builder->index, polygon.first_point, run,
                          polygon.first_arc);
        cp_board_box_merge(&zone->box, polygon.box);
    }
    cp_board_put_polygon(builder, &polygon);
    if (fill) {
        zone->fill_count++;
    } else {
        sort_outline(builder, zone);
        zone->outline_count++;
    }
}

static void read_keepout(CpBoardBuilder *builder, CpBoardZone *zone)
{
    static const char *const names[] = {
        "tracks", "vias", "pads", "copperpour", "footprints"
    };
    zone->rule_area = true;
    while (cp_board_next_list(builder)) {
        size_t name = cp_board_field_pick(builder, names, sizeof names / sizeof names[0]);
        if (name >= sizeof names / sizeof names[0]) {
            cp_board_field_skip(builder);
        } else if (cp_board_next_value(builder)) {
            const unsigned bit = cp_board_token_is(builder, "not_allowed") ? 1U << name : 0U;
            zone->keepout = (uint8_t)(zone->keepout | bit);
            cp_board_field_skip(builder);
        }
    }
}

/* Read (connect_pads yes (clearance 0.5)). Without a word, the pads have a relief. */
static void read_connection(CpBoardBuilder *builder, CpBoardZone *zone)
{
    CpBoardField field = cp_board_field_next(builder);
    while (field != CP_BOARD_FIELD_END) {
        if (field != CP_BOARD_FIELD_LIST) {
            zone->connect = cp_board_token_is(builder, "yes") ? (CpBoardConnect)CP_BOARD_CONNECT_SOLID : zone->connect;
            zone->connect = cp_board_token_is(builder, "no") ? (CpBoardConnect)CP_BOARD_CONNECT_NONE : zone->connect;
            zone->connect = cp_board_token_is(builder, "thru_hole_only") ? (CpBoardConnect)CP_BOARD_CONNECT_HOLES : zone->connect;
        } else if (cp_board_token_is(builder, "clearance")) {
            cp_board_field_length(builder, &zone->clearance);
        } else {
            cp_board_field_skip(builder);
        }
        field = cp_board_field_next(builder);
    }
}

/* Read (fill yes (thermal_gap 0.5)). */
static void read_fill(CpBoardBuilder *builder, CpBoardZone *zone)
{
    while (cp_board_next_list(builder)) {
        if (cp_board_token_is(builder, "thermal_gap")) {
            int32_t gap = 0;
            cp_board_field_length(builder, &gap);
            zone->thermal_gap = gap > 0 && gap < GAP_MAX ? (uint16_t)((gap + UM - 1) / UM) : 0U;
        } else {
            cp_board_field_skip(builder);
        }
    }
}

/* Read (attr (teardrop (type padvia))). */
static void read_attributes(CpBoardBuilder *builder, CpBoardZone *zone)
{
    while (cp_board_next_list(builder)) {
        zone->teardrop = (bool)(zone->teardrop
                                || cp_board_token_is(builder, "teardrop"));
        cp_board_field_skip(builder);
    }
}

static void read_zone_layer(CpBoardBuilder *builder, CpBoardZone *zone)
{
    CpBoardLayer layer = (CpBoardLayer)CP_BOARD_NO_LAYER;
    cp_board_field_layer(builder, &layer);
    cp_board_layer_add(&zone->layers, layer);
}

/* Read a field with one value. Return false for another field. */
static bool read_zone_value(CpBoardBuilder *builder, CpBoardZone *zone)
{
    static const char *const names[] = {
        "net", "layer", "layers", "uuid", "tstamp", "name", "priority",
        "min_thickness", "locked"
    };
    switch (cp_board_field_pick(builder, names, sizeof names / sizeof names[0])) {
    case 0U:
        cp_board_field_net(builder, &zone->net_name);
        return true;
    case 1U:
        read_zone_layer(builder, zone);
        return true;
    case 2U:
        cp_board_field_layers(builder, &zone->layers);
        return true;
    case 3U:
    case 4U:
        cp_board_field_text(builder, &zone->source.uuid);
        return true;
    case 5U:
        cp_board_field_text(builder, &zone->name);
        return true;
    case 6U:
        cp_board_field_count(builder, &zone->priority);
        return true;
    case 7U:
        cp_board_field_length(builder, &zone->min_thickness);
        return true;
    case 8U:
        cp_board_field_flag(builder, &zone->locked);
        return true;
    default:
        return false;
    }
}

static void read_zone_field(CpBoardBuilder *builder, CpBoardZone *zone)
{
    static const char *const names[] = {
        "filled_polygon", "polygon", "keepout", "connect_pads", "attr", "placement", "fill"
    };
    if (read_zone_value(builder, zone)) {
        return;
    }
    switch (cp_board_field_pick(builder, names, sizeof names / sizeof names[0])) {
    case 0U:
        read_polygon(builder, zone, true);
        break;
    case 1U:
        read_polygon(builder, zone, false);
        break;
    case 2U:
        read_keepout(builder, zone);
        break;
    case 3U:
        read_connection(builder, zone);
        break;
    case 4U:
        read_attributes(builder, zone);
        break;
    case 5U:
        zone->rule_area = true;
        cp_board_field_skip(builder);
        break;
    case 6U:
        read_fill(builder, zone);
        break;
    default:
        cp_board_field_skip(builder);
        break;
    }
}

static bool on_copper(const CpBoardIndex *index, CpBoardLayerSet layers)
{
    return cp_board_layer_overlap(layers, cp_board_layer_range(0U, index->copper_count));
}

/* KiCad gives a net only to a zone with copper. A rule area has no clearance. */
void cp_board_read_zone(CpBoardBuilder *builder, uint32_t footprint)
{
    static const CpBoardZone empty = {0};
    CpBoardZone zone = empty;
    zone.source.start = builder->open;
    zone.net = CP_BOARD_NONE;
    zone.clearance = DEFAULT_CLEARANCE;
    zone.min_thickness = DEFAULT_THICKNESS;
    zone.thermal_gap = (uint16_t)DEFAULT_GAP;
    zone.connect = CP_BOARD_CONNECT_RELIEF;
    zone.footprint = footprint;
    zone.first_polygon = builder->counts.polygons;
    zone.box = cp_board_box_empty();
    CpBoardField field = cp_board_field_next(builder);
    while (field != CP_BOARD_FIELD_END) {
        if (field == CP_BOARD_FIELD_LIST) {
            read_zone_field(builder, &zone);
        } else if (cp_board_token_is(builder, "locked")) {
            zone.locked = true;
        }
        field = cp_board_field_next(builder);
    }
    zone.source.end = (uint32_t)builder->lexer.pos;
    if (zone.rule_area || !on_copper(builder->index, zone.layers)) {
        zone.net_name = empty.net_name;
    }
    if (zone.rule_area) {
        zone.clearance = 0;
    }
    cp_board_put_zone(builder, &zone);
}
