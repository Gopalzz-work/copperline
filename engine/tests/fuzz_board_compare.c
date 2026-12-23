/* Random changes of a board, and a comparison of two indexes. */
#include "board_index_helpers.h"
#include <string.h>

uint32_t next_random(uint32_t *state, uint32_t limit)
{
    *state = *state * 1664525U + 1013904223U;
    return (*state >> 8U) % limit;
}

bool board_replace(CpBoardWorkspace *board, const CpBoardChange *change, const char *text)
{
    size_t tail = board->len - change->start - change->old_len;
    if (board->capacity - board->len + change->old_len < change->new_len) {
        return false;
    }
    char *place = board->data + change->start;
    (void)memmove(place + change->new_len, place + change->old_len, tail);
    (void)memcpy(place, text, change->new_len);
    board->len = board->len - change->old_len + change->new_len;
    return true;
}

/* The records have unused bytes, so compare them field by field: each field
 * goes into a sum. */
static uint64_t sum;

static void mix(const void *data, size_t size)
{
    const unsigned char *bytes = data;
    for (size_t i = 0U; i < size; ++i) {
        sum = (sum ^ bytes[i]) * 1099511628211U;
    }
}

static void mix_source(const CpBoardSource *source)
{
    mix(&source->start, sizeof source->start);
    mix(&source->end, sizeof source->end);
    mix(&source->uuid, sizeof source->uuid);
}

static void mix_flags(bool first, bool second, bool third)
{
    const unsigned char flags[3] = {
        (unsigned char)(first ? 1U : 0U), (unsigned char)(second ? 1U : 0U),
        (unsigned char)(third ? 1U : 0U)
    };
    mix(flags, sizeof flags);
}

static void mix_drills(const CpBoardDrills *drills)
{
    mix(&drills->layers, sizeof drills->layers);
    mix(&drills->size, sizeof drills->size);
    mix_flags(drills->machined, drills->tertiary, false);
}

static void mix_ref(CpBoardRef ref)
{
    mix(&ref.kind, sizeof ref.kind);
    mix(&ref.index, sizeof ref.index);
}

static void mix_facts(const CpBoardIndex *index)
{
    const uint32_t values[] = {
        index->net_count, index->net_item_count, index->layer_count, index->copper_count,
        index->missing_layers, index->unmeasured_copper
    };
    mix(&index->len, sizeof index->len);
    mix(&index->counts, sizeof index->counts);
    mix(values, sizeof values);
    for (uint32_t i = 0U; i < index->layer_count; ++i) {
        const CpBoardLayerRow *row = &index->layers[i];
        mix(&row->name, sizeof row->name);
        mix(&row->user_name, sizeof row->user_name);
        mix(&row->number, sizeof row->number);
        mix(&row->type, sizeof row->type);
    }
}

static void mix_items(const CpBoardIndex *index)
{
    for (uint32_t i = 0U; i < index->counts.items; ++i) {
        const CpBoardItem *item = &index->items[i];
        mix_ref(item->ref);
        mix(&item->start, sizeof item->start);
        mix(&item->end, sizeof item->end);
        mix(&item->before, sizeof item->before);
    }
}

static void mix_footprints(const CpBoardIndex *index)
{
    for (uint32_t i = 0U; i < index->counts.footprints; ++i) {
        const CpBoardFootprint *part = &index->footprints[i];
        const uint32_t values[] = {
            part->first_pad, part->pad_count, part->first_shape, part->shape_count,
            part->first_label, part->label_count, part->first_zone, part->zone_count,
            part->attributes
        };
        mix_source(&part->source);
        mix(&part->library_id, sizeof part->library_id);
        mix(&part->reference, sizeof part->reference);
        mix(&part->value, sizeof part->value);
        mix(&part->path, sizeof part->path);
        mix(&part->position, sizeof part->position);
        mix(&part->angle, sizeof part->angle);
        mix(values, sizeof values);
        mix_flags(part->bottom, part->locked, part->net_tie);
    }
}

static void mix_pads(const CpBoardIndex *index)
{
    for (uint32_t i = 0U; i < index->counts.pads; ++i) {
        const CpBoardPad *pad = &index->pads[i];
        const CpBoardText texts[] = {
            pad->number, pad->function, pad->pin_type, pad->net_name
        };
        const uint32_t values[] = {
            pad->net, pad->footprint, pad->first_copper, pad->copper_count
        };
        mix_source(&pad->source);
        mix(texts, sizeof texts);
        mix(values, sizeof values);
        mix(&pad->layers, sizeof pad->layers);
        mix(&pad->position, sizeof pad->position);
        mix(&pad->angle, sizeof pad->angle);
        mix(&pad->drill, sizeof pad->drill);
        mix(&pad->type, sizeof pad->type);
        mix(&pad->unused, sizeof pad->unused);
        mix(&pad->zone_layers, sizeof pad->zone_layers);
        mix(&pad->box, sizeof pad->box);
        mix_drills(&pad->drills);
        mix_flags(pad->drill_oval, false, false);
    }
}

static void mix_copper(const CpBoardIndex *index)
{
    for (uint32_t i = 0U; i < index->counts.copper; ++i) {
        const CpBoardCopper *copper = &index->copper[i];
        mix(&copper->layers, sizeof copper->layers);
        mix(&copper->outline, sizeof copper->outline);
        mix(&copper->anchor, sizeof copper->anchor);
        mix(&copper->center, sizeof copper->center);
        mix(&copper->size, sizeof copper->size);
        mix(&copper->delta, sizeof copper->delta);
        mix(&copper->round_ratio, sizeof copper->round_ratio);
        mix(&copper->chamfer_ratio, sizeof copper->chamfer_ratio);
        mix(&copper->chamfer, sizeof copper->chamfer);
        mix(&copper->first_primitive, sizeof copper->first_primitive);
        mix(&copper->primitive_count, sizeof copper->primitive_count);
        mix(&copper->box, sizeof copper->box);
    }
}

static void mix_tracks(const CpBoardIndex *index)
{
    for (uint32_t i = 0U; i < index->counts.tracks; ++i) {
        const CpBoardSegment *track = &index->tracks[i];
        const CpBoardPoint points[] = {track->start, track->mid, track->end};
        mix_source(&track->source);
        mix(&track->net_name, sizeof track->net_name);
        mix(&track->net, sizeof track->net);
        mix(&track->width, sizeof track->width);
        mix(points, sizeof points);
        mix(&track->box, sizeof track->box);
        mix(&track->layer, sizeof track->layer);
        mix_flags(track->arc, track->locked, track->mask_open);
    }
}

static void mix_vias(const CpBoardIndex *index)
{
    for (uint32_t i = 0U; i < index->counts.vias; ++i) {
        const CpBoardVia *via = &index->vias[i];
        mix_source(&via->source);
        mix(&via->net_name, sizeof via->net_name);
        mix(&via->net, sizeof via->net);
        mix(&via->size, sizeof via->size);
        mix(&via->drill, sizeof via->drill);
        mix(&via->position, sizeof via->position);
        mix(&via->layers, sizeof via->layers);
        mix(&via->first_copper, sizeof via->first_copper);
        mix(&via->copper_count, sizeof via->copper_count);
        mix(&via->type, sizeof via->type);
        mix(&via->top, sizeof via->top);
        mix(&via->bottom, sizeof via->bottom);
        mix(&via->unused, sizeof via->unused);
        mix(&via->zone_layers, sizeof via->zone_layers);
        mix(&via->box, sizeof via->box);
        mix_drills(&via->drills);
        mix_flags(via->locked, false, false);
    }
}

static void mix_zones(const CpBoardIndex *index)
{
    for (uint32_t i = 0U; i < index->counts.zones; ++i) {
        const CpBoardZone *zone = &index->zones[i];
        const uint32_t values[] = {
            zone->net, zone->footprint, zone->priority, zone->first_polygon,
            zone->outline_count, zone->fill_count, zone->keepout
        };
        mix_source(&zone->source);
        mix(&zone->name, sizeof zone->name);
        mix(&zone->net_name, sizeof zone->net_name);
        mix(values, sizeof values);
        mix(&zone->layers, sizeof zone->layers);
        mix(&zone->clearance, sizeof zone->clearance);
        mix(&zone->min_thickness, sizeof zone->min_thickness);
        mix(&zone->box, sizeof zone->box);
        mix_flags(zone->rule_area, zone->teardrop, zone->locked);
    }
}

static void mix_polygons(const CpBoardIndex *index)
{
    for (uint32_t i = 0U; i < index->counts.polygons; ++i) {
        const CpBoardPolygon *polygon = &index->polygons[i];
        const uint32_t values[] = {
            polygon->zone, polygon->first_point, polygon->point_count,
            polygon->first_arc, polygon->arc_count
        };
        mix(values, sizeof values);
        mix(&polygon->box, sizeof polygon->box);
        mix(&polygon->layer, sizeof polygon->layer);
        mix_flags(polygon->island, false, false);
    }
}

static void mix_shapes(const CpBoardIndex *index)
{
    for (uint32_t i = 0U; i < index->counts.shapes; ++i) {
        const CpBoardShape *shape = &index->shapes[i];
        const uint32_t values[] = {
            shape->net, shape->first_point, shape->point_count, shape->first_arc,
            shape->arc_count
        };
        mix_source(&shape->source);
        mix_ref(shape->parent);
        mix(&shape->net_name, sizeof shape->net_name);
        mix(values, sizeof values);
        mix(&shape->width, sizeof shape->width);
        mix(&shape->corner_radius, sizeof shape->corner_radius);
        mix(&shape->box, sizeof shape->box);
        mix(&shape->kind, sizeof shape->kind);
        mix(&shape->layer, sizeof shape->layer);
        mix(&shape->fill, sizeof shape->fill);
        mix_flags(shape->locked, shape->mask_open, false);
    }
}

static void mix_labels(const CpBoardIndex *index)
{
    for (uint32_t i = 0U; i < index->counts.labels; ++i) {
        const CpBoardLabel *label = &index->labels[i];
        mix_source(&label->source);
        mix(&label->name, sizeof label->name);
        mix(&label->text, sizeof label->text);
        mix(&label->footprint, sizeof label->footprint);
        mix(&label->position, sizeof label->position);
        mix(&label->angle, sizeof label->angle);
        mix(&label->size, sizeof label->size);
        mix(&label->thickness, sizeof label->thickness);
        mix(&label->layer, sizeof label->layer);
        mix_flags(label->hidden, label->mirrored, label->left);
        mix_flags(label->right, label->top, label->bottom);
    }
}

static void mix_others(const CpBoardIndex *index)
{
    for (uint32_t i = 0U; i < index->counts.others; ++i) {
        const CpBoardOther *other = &index->others[i];
        mix_source(&other->source);
        mix(&other->type, sizeof other->type);
        mix(&other->footprint, sizeof other->footprint);
        mix(&other->layer, sizeof other->layer);
    }
}

static void mix_points(const CpBoardIndex *index)
{
    mix(index->points, index->counts.points * sizeof *index->points);
    mix(index->arcs, index->counts.arcs * sizeof *index->arcs);
}

static void mix_nets(const CpBoardIndex *index)
{
    mix(index->nets, index->net_count * sizeof *index->nets);
    for (uint32_t i = 0U; i < index->net_item_count; ++i) {
        mix_ref(index->net_items[i]);
    }
}

typedef struct {
    const char *name;
    void (*mix)(const CpBoardIndex *index);
} Part;

const char *index_difference(const CpBoardIndex *left, const CpBoardIndex *right)
{
    static const Part parts[] = {
        {"facts", mix_facts}, {"items", mix_items}, {"footprints", mix_footprints},
        {"pads", mix_pads}, {"copper", mix_copper}, {"tracks", mix_tracks},
        {"vias", mix_vias}, {"zones", mix_zones}, {"polygons", mix_polygons},
        {"shapes", mix_shapes}, {"labels", mix_labels}, {"others", mix_others},
        {"points", mix_points}, {"nets", mix_nets}
    };
    for (size_t i = 0U; i < sizeof parts / sizeof parts[0]; ++i) {
        sum = 14695981039346656037U;
        parts[i].mix(left);
        uint64_t first = sum;
        sum = 14695981039346656037U;
        parts[i].mix(right);
        if (first != sum) {
            return parts[i].name;
        }
    }
    return NULL;
}
