#include "board_index_build.h"

uint32_t *cp_board_table_count(CpBoardCounts *counts, CpBoardTable table)
{
    switch (table) {
    case CP_BOARD_TABLE_ITEMS:
        return &counts->items;
    case CP_BOARD_TABLE_FOOTPRINTS:
        return &counts->footprints;
    case CP_BOARD_TABLE_PADS:
        return &counts->pads;
    case CP_BOARD_TABLE_COPPER:
        return &counts->copper;
    case CP_BOARD_TABLE_TRACKS:
        return &counts->tracks;
    case CP_BOARD_TABLE_VIAS:
        return &counts->vias;
    case CP_BOARD_TABLE_ZONES:
        return &counts->zones;
    case CP_BOARD_TABLE_POLYGONS:
        return &counts->polygons;
    case CP_BOARD_TABLE_SHAPES:
        return &counts->shapes;
    case CP_BOARD_TABLE_LABELS:
        return &counts->labels;
    case CP_BOARD_TABLE_OTHERS:
        return &counts->others;
    case CP_BOARD_TABLE_POINTS:
        return &counts->points;
    case CP_BOARD_TABLE_ARCS:
        return &counts->arcs;
    case CP_BOARD_TABLE_CONNECTED:
        return &counts->connected;
    case CP_BOARD_TABLE_MISSING_LAYERS:
    case CP_BOARD_TABLE_COUNT:
    default:
        return &counts->missing_layers;
    }
}

bool cp_board_stored(const CpBoardBuilder *builder)
{
    return (bool)(!builder->counting && !builder->full);
}

/* Count one record. Return true if the caller can write it at *count - 1. */
static bool take(CpBoardBuilder *builder, uint32_t *count, uint32_t capacity)
{
    if (!builder->counting && *count >= capacity) {
        builder->full = true;
        return false;
    }
    (*count)++;
    return cp_board_stored(builder);
}

/* Count a record with a net. The nets need space for each of them. */
static void connect(CpBoardBuilder *builder, CpBoardText net_name)
{
    if (net_name.len > 0U) {
        builder->counts.connected++;
    }
}

void cp_board_put_item(CpBoardBuilder *builder, const CpBoardItem *item)
{
    if (take(builder, &builder->counts.items, builder->index->capacity.items)) {
        builder->index->items[builder->counts.items - 1U] = *item;
    }
}

void cp_board_put_footprint(CpBoardBuilder *builder, const CpBoardFootprint *footprint)
{
    if (take(builder, &builder->counts.footprints,
             builder->index->capacity.footprints)) {
        builder->index->footprints[builder->counts.footprints - 1U] = *footprint;
    }
}

void cp_board_put_point(CpBoardBuilder *builder, CpBoardPoint point)
{
    if (take(builder, &builder->counts.points, builder->index->capacity.points)) {
        builder->index->points[builder->counts.points - 1U] = point;
    }
}

void cp_board_put_arc(CpBoardBuilder *builder, uint32_t start)
{
    if (take(builder, &builder->counts.arcs, builder->index->capacity.arcs)) {
        builder->index->arcs[builder->counts.arcs - 1U] = start;
    }
}

void cp_board_put_copper(CpBoardBuilder *builder, const CpBoardCopper *copper)
{
    if (take(builder, &builder->counts.copper, builder->index->capacity.copper)) {
        builder->index->copper[builder->counts.copper - 1U] = *copper;
    }
}

void cp_board_put_pad(CpBoardBuilder *builder, const CpBoardPad *pad)
{
    connect(builder, pad->net_name);
    if (take(builder, &builder->counts.pads, builder->index->capacity.pads)) {
        builder->index->pads[builder->counts.pads - 1U] = *pad;
    }
}

void cp_board_put_track(CpBoardBuilder *builder, const CpBoardSegment *track)
{
    connect(builder, track->net_name);
    if (take(builder, &builder->counts.tracks, builder->index->capacity.tracks)) {
        builder->index->tracks[builder->counts.tracks - 1U] = *track;
    }
}

void cp_board_put_via(CpBoardBuilder *builder, const CpBoardVia *via)
{
    connect(builder, via->net_name);
    if (take(builder, &builder->counts.vias, builder->index->capacity.vias)) {
        builder->index->vias[builder->counts.vias - 1U] = *via;
    }
}

void cp_board_put_zone(CpBoardBuilder *builder, const CpBoardZone *zone)
{
    connect(builder, zone->net_name);
    if (take(builder, &builder->counts.zones, builder->index->capacity.zones)) {
        builder->index->zones[builder->counts.zones - 1U] = *zone;
    }
}

void cp_board_put_polygon(CpBoardBuilder *builder, const CpBoardPolygon *polygon)
{
    if (take(builder, &builder->counts.polygons, builder->index->capacity.polygons)) {
        builder->index->polygons[builder->counts.polygons - 1U] = *polygon;
    }
}

void cp_board_put_shape(CpBoardBuilder *builder, const CpBoardShape *shape)
{
    connect(builder, shape->net_name);
    if (take(builder, &builder->counts.shapes, builder->index->capacity.shapes)) {
        builder->index->shapes[builder->counts.shapes - 1U] = *shape;
    }
}

void cp_board_put_label(CpBoardBuilder *builder, const CpBoardLabel *label)
{
    if (take(builder, &builder->counts.labels, builder->index->capacity.labels)) {
        builder->index->labels[builder->counts.labels - 1U] = *label;
    }
}

void cp_board_put_other(CpBoardBuilder *builder, const CpBoardOther *other)
{
    if (take(builder, &builder->counts.others, builder->index->capacity.others)) {
        builder->index->others[builder->counts.others - 1U] = *other;
    }
}
