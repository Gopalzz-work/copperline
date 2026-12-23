#include "board_index_build.h"
#include "board_inspect_out.h"

static const char *const outline_names[] = {
    "circle", "rect", "oval", "trapezoid", "roundrect", "custom"
};

static void open_object(CpBoardReply *reply, const char *kind)
{
    cp_board_json_first(&reply->json, "kind");
    cp_board_json_string(&reply->json, kind);
}

static void close_object(CpBoardReply *reply)
{
    if (reply->brief) {
        cp_board_out_bool(reply, "shortened", true);
    }
    cp_board_json_raw(&reply->json, "}");
}

/* Write a list with a word for each bit. */
static void out_flags(CpBoardReply *reply, const char *name, uint32_t bits,
                      const char *const words[6])
{
    bool comma = false;
    cp_board_json_field(&reply->json, name);
    cp_board_json_raw(&reply->json, "[");
    for (uint32_t i = 0U; i < 6U; ++i) {
        if ((bits >> i & 1U) != 0U) {
            cp_board_json_raw(&reply->json, comma ? "," : "");
            cp_board_json_string(&reply->json, words[i]);
            comma = true;
        }
    }
    cp_board_json_raw(&reply->json, "]");
}

/* The layers with copper, and the layers that have it only with a connection. */
static void out_copper_layers(CpBoardReply *reply, CpBoardRef ref)
{
    static const CpBoardLayerSet empty = {{0U, 0U}};
    CpBoardLayerSet present = empty;
    CpBoardLayerSet connected = empty;
    for (uint32_t i = 0U; i < reply->index->copper_count; ++i) {
        CpBoardLayer layer = (CpBoardLayer)i;
        CpBoardCopperState state = cp_board_copper_state(reply->index, ref, layer);
        if (state == CP_BOARD_COPPER_PRESENT) {
            cp_board_layer_add(&present, layer);
        } else if (state == CP_BOARD_COPPER_IF_CONNECTED) {
            cp_board_layer_add(&connected, layer);
        }
    }
    cp_board_out_layers(reply, "copper_on", present);
    if (cp_board_layer_overlap(connected, connected)) {
        cp_board_out_layers(reply, "copper_if_connected", connected);
    }
}

/* Write the outlines of a pad. Most pads have one for all layers. */
static void out_outlines(CpBoardReply *reply, const CpBoardPad *pad)
{
    if (reply->brief) {
        cp_board_out_uint(reply, "outlines_count", pad->copper_count);
        return;
    }
    cp_board_json_field(&reply->json, "outlines");
    cp_board_json_raw(&reply->json, "[");
    for (uint32_t i = 0U; i < pad->copper_count; ++i) {
        const CpBoardCopper *copper = &reply->index->copper[pad->first_copper + i];
        cp_board_json_raw(&reply->json, i > 0U ? "," : "");
        cp_board_json_first(&reply->json, "shape");
        cp_board_json_string(&reply->json, outline_names[copper->outline]);
        cp_board_out_int(reply, "size_x_nm", copper->size.x);
        cp_board_out_int(reply, "size_y_nm", copper->size.y);
        if (copper->center.x != pad->position.x || copper->center.y != pad->position.y) {
            cp_board_out_point(reply, "center", copper->center);
        }
        cp_board_out_layers(reply, "layers", copper->layers);
        close_object(reply);
    }
    cp_board_json_raw(&reply->json, "]");
}

/* Write the drills that remove copper, if there are any. */
static void out_drills(CpBoardReply *reply, const CpBoardDrills *drills)
{
    if (drills->size > 0) {
        cp_board_out_int(reply, "back_drill_nm", drills->size);
        cp_board_out_layers(reply, "back_drill_layers", drills->layers);
    }
    if (drills->machined) {
        cp_board_out_bool(reply, "countersunk", true);
    }
}

static void out_pad(CpBoardReply *reply, CpBoardRef ref)
{
    static const char *const types[] = {
        "through_hole", "smd", "connect", "unplated_hole"
    };
    const CpBoardPad *pad = &reply->index->pads[ref.index];
    open_object(reply, "pad");
    cp_board_out_pad_name(reply, pad);
    cp_board_out_part(reply, pad->footprint);
    cp_board_out_text(reply, "uuid", pad->source.uuid);
    cp_board_out_net(reply, pad->net);
    if (pad->function.len > 0U) {
        cp_board_out_text(reply, "pin_name", pad->function);
    }
    if (pad->pin_type.len > 0U) {
        cp_board_out_text(reply, "pin_type", pad->pin_type);
    }
    cp_board_json_field(&reply->json, "type");
    cp_board_json_string(&reply->json, types[pad->type]);
    cp_board_out_position(reply, pad->position);
    cp_board_out_angle(reply, pad->angle);
    if (pad->drill.x > 0) {
        cp_board_out_int(reply, "drill_x_nm", pad->drill.x);
        cp_board_out_int(reply, "drill_y_nm", pad->drill.y);
    }
    out_drills(reply, &pad->drills);
    out_outlines(reply, pad);
    out_copper_layers(reply, ref);
    cp_board_out_box(reply, pad->box);
    close_object(reply);
}

static void out_track(CpBoardReply *reply, const CpBoardSegment *track)
{
    open_object(reply, track->arc ? "arc" : "track");
    cp_board_out_text(reply, "uuid", track->source.uuid);
    cp_board_out_net(reply, track->net);
    cp_board_out_layer(reply, "layer", track->layer);
    cp_board_out_int(reply, "width_nm", track->width);
    cp_board_out_point(reply, "start", track->start);
    if (track->arc) {
        cp_board_out_point(reply, "mid", track->mid);
    }
    cp_board_out_point(reply, "end", track->end);
    cp_board_out_bool(reply, "locked", track->locked);
    cp_board_out_bool(reply, "mask_open", track->mask_open);
    close_object(reply);
}

static void out_via(CpBoardReply *reply, CpBoardRef ref)
{
    static const char *const types[] = {"through", "blind", "buried", "micro"};
    const CpBoardVia *via = &reply->index->vias[ref.index];
    open_object(reply, "via");
    cp_board_out_text(reply, "uuid", via->source.uuid);
    cp_board_out_net(reply, via->net);
    cp_board_json_field(&reply->json, "type");
    cp_board_json_string(&reply->json, types[via->type]);
    cp_board_out_position(reply, via->position);
    cp_board_out_int(reply, "diameter_nm", via->size);
    cp_board_out_int(reply, "drill_nm", via->drill);
    out_drills(reply, &via->drills);
    cp_board_out_layer(reply, "top", via->top);
    cp_board_out_layer(reply, "bottom", via->bottom);
    out_copper_layers(reply, ref);
    cp_board_out_bool(reply, "locked", via->locked);
    close_object(reply);
}

static void out_zone(CpBoardReply *reply, const CpBoardZone *zone)
{
    static const char *const words[6] = {
        "tracks", "vias", "pads", "copper", "footprints", ""
    };
    open_object(reply, zone->rule_area ? "rule_area" : "zone");
    cp_board_out_text(reply, "uuid", zone->source.uuid);
    cp_board_out_text(reply, "name", zone->name);
    cp_board_out_net(reply, zone->net);
    cp_board_out_part(reply, zone->footprint);
    cp_board_out_layers(reply, "layers", zone->layers);
    if (zone->rule_area) {
        out_flags(reply, "not_allowed", zone->keepout, words);
    } else {
        cp_board_out_uint(reply, "priority", zone->priority);
        cp_board_out_int(reply, "clearance_nm", zone->clearance);
        cp_board_out_int(reply, "min_thickness_nm", zone->min_thickness);
        cp_board_out_uint(reply, "filled_polygons", zone->fill_count);
        cp_board_out_bool(reply, "teardrop", zone->teardrop);
    }
    cp_board_out_bool(reply, "locked", zone->locked);
    cp_board_out_box(reply, zone->box);
    close_object(reply);
}

static const char *shape_name(const CpBoardShape *shape)
{
    static const char *const names[] = {
        "line", "arc", "circle", "rect", "curve", "polygon"
    };
    return names[shape->kind];
}

static void out_shape(CpBoardReply *reply, const CpBoardShape *shape)
{
    static const char *const fills[] = {"none", "solid", "hatch"};
    open_object(reply, "shape");
    cp_board_json_field(&reply->json, "shape");
    cp_board_json_string(&reply->json, shape_name(shape));
    cp_board_out_text(reply, "uuid", shape->source.uuid);
    if (shape->parent.kind == CP_BOARD_KIND_FOOTPRINT) {
        cp_board_out_part(reply, shape->parent.index);
    }
    cp_board_out_net(reply, shape->net);
    cp_board_out_layer(reply, "layer", shape->layer);
    cp_board_out_int(reply, "width_nm", shape->width);
    cp_board_json_field(&reply->json, "fill");
    cp_board_json_string(&reply->json, fills[shape->fill]);
    cp_board_out_uint(reply, "points", shape->point_count);
    cp_board_out_bool(reply, "locked", shape->locked);
    cp_board_out_box(reply, shape->box);
    close_object(reply);
}

static void out_label(CpBoardReply *reply, const CpBoardLabel *label)
{
    open_object(reply, "text");
    cp_board_out_text(reply, "uuid", label->source.uuid);
    cp_board_out_part(reply, label->footprint);
    cp_board_out_text(reply, "field", label->name);
    cp_board_out_text(reply, "text", label->text);
    cp_board_out_layer(reply, "layer", label->layer);
    cp_board_out_position(reply, label->position);
    cp_board_out_angle(reply, label->angle);
    cp_board_out_int(reply, "letter_width_nm", label->size.x);
    cp_board_out_int(reply, "letter_height_nm", label->size.y);
    cp_board_out_bool(reply, "hidden", label->hidden);
    close_object(reply);
}

static void out_other(CpBoardReply *reply, const CpBoardOther *other)
{
    open_object(reply, "other");
    cp_board_out_text(reply, "type", other->type);
    cp_board_out_text(reply, "uuid", other->source.uuid);
    cp_board_out_part(reply, other->footprint);
    cp_board_out_layer(reply, "layer", other->layer);
    close_object(reply);
}

void cp_board_out_footprint(CpBoardReply *reply, uint32_t record)
{
    static const char *const words[6] = {
        "smd", "through_hole", "board_only", "not_in_position_file", "not_in_bom", "dnp"
    };
    const CpBoardFootprint *footprint = &reply->index->footprints[record];
    CpBoardRef ref = {CP_BOARD_KIND_FOOTPRINT, record};
    CpBoardFacts facts;
    cp_board_out_text(reply, "part", footprint->reference);
    cp_board_out_text(reply, "value", footprint->value);
    cp_board_out_text(reply, "library_id", footprint->library_id);
    cp_board_out_text(reply, "uuid", footprint->source.uuid);
    cp_board_json_field(&reply->json, "side");
    cp_board_json_string(&reply->json, footprint->bottom ? "bottom" : "top");
    cp_board_out_position(reply, footprint->position);
    cp_board_out_angle(reply, footprint->angle);
    cp_board_out_bool(reply, "locked", footprint->locked);
    cp_board_out_bool(reply, "net_tie", footprint->net_tie);
    out_flags(reply, "attributes", footprint->attributes, words);
    if (cp_board_facts(reply->index, ref, &facts)) {
        cp_board_out_box(reply, facts.box);
    }
}

void cp_board_out_object(CpBoardReply *reply, CpBoardRef ref)
{
    const CpBoardIndex *index = reply->index;
    switch (ref.kind) {
    case CP_BOARD_KIND_FOOTPRINT:
        open_object(reply, "part");
        cp_board_out_footprint(reply, ref.index);
        cp_board_out_uint(reply, "pads", index->footprints[ref.index].pad_count);
        close_object(reply);
        break;
    case CP_BOARD_KIND_PAD:
        out_pad(reply, ref);
        break;
    case CP_BOARD_KIND_TRACK:
        out_track(reply, &index->tracks[ref.index]);
        break;
    case CP_BOARD_KIND_VIA:
        out_via(reply, ref);
        break;
    case CP_BOARD_KIND_ZONE:
        out_zone(reply, &index->zones[ref.index]);
        break;
    case CP_BOARD_KIND_SHAPE:
        out_shape(reply, &index->shapes[ref.index]);
        break;
    case CP_BOARD_KIND_LABEL:
        out_label(reply, &index->labels[ref.index]);
        break;
    case CP_BOARD_KIND_OTHER:
        out_other(reply, &index->others[ref.index]);
        break;
    case CP_BOARD_KIND_NONE:
    default:
        cp_board_json_raw(&reply->json, "null");
        break;
    }
}

void cp_board_out_item(CpBoardReply *reply, CpBoardRef ref)
{
    const CpBoardIndex *index = reply->index;
    if (ref.kind == CP_BOARD_KIND_PAD) {
        const CpBoardPad *pad = &index->pads[ref.index];
        open_object(reply, "pad");
        cp_board_out_pad_name(reply, pad);
        cp_board_out_position(reply, pad->position);
    } else if (ref.kind == CP_BOARD_KIND_TRACK) {
        const CpBoardSegment *track = &index->tracks[ref.index];
        open_object(reply, track->arc ? "arc" : "track");
        cp_board_out_text(reply, "uuid", track->source.uuid);
        cp_board_out_layer(reply, "layer", track->layer);
        cp_board_out_int(reply, "width_nm", track->width);
        cp_board_out_point(reply, "start", track->start);
        cp_board_out_point(reply, "end", track->end);
    } else if (ref.kind == CP_BOARD_KIND_VIA) {
        const CpBoardVia *via = &index->vias[ref.index];
        open_object(reply, "via");
        cp_board_out_text(reply, "uuid", via->source.uuid);
        cp_board_out_position(reply, via->position);
    } else if (ref.kind == CP_BOARD_KIND_ZONE) {
        const CpBoardZone *zone = &index->zones[ref.index];
        open_object(reply, "zone");
        cp_board_out_text(reply, "uuid", zone->source.uuid);
        cp_board_out_layers(reply, "layers", zone->layers);
        cp_board_out_uint(reply, "filled_polygons", zone->fill_count);
    } else {
        const CpBoardShape *shape = &index->shapes[ref.index];
        open_object(reply, "shape");
        cp_board_json_field(&reply->json, "shape");
        cp_board_json_string(&reply->json, shape_name(shape));
        cp_board_out_text(reply, "uuid", shape->source.uuid);
        cp_board_out_layer(reply, "layer", shape->layer);
    }
    close_object(reply);
}
