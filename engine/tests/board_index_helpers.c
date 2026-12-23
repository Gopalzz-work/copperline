#include "board_index_helpers.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    char *out;
    size_t cap;
    size_t len;
    bool full;
    unsigned int uuid;
} Text;

/* Let the compiler compare each format with its arguments. */
#if defined(__GNUC__)
__attribute__((format(printf, 2, 3)))
#endif
static void add(Text *text, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    int written = text->full ? -1
        : vsnprintf(text->out + text->len, text->cap - text->len, format, args);
    va_end(args);
    if (written < 0 || (size_t)written >= text->cap - text->len) {
        text->full = true;
        return;
    }
    text->len += (size_t)written;
}

static void add_uuid(Text *text)
{
    text->uuid++;
    add(text, "(uuid \"5a000000-0000-4000-8000-%012x\")", text->uuid);
}

static void panel_part(Text *text, unsigned int part)
{
    static const char *const angles[] = {"", " 90", " 180", " 270", " 45", " 30"};
    unsigned int x = 5U + part % 25U * 8U;
    unsigned int y = 5U + part / 25U * 8U;
    bool bottom = (bool)(part % 7U == 0U);
    const char *side = bottom ? "B" : "F";
    add(text, "\t(footprint \"Panel:P4\"\n\t\t(layer \"%s.Cu\")\n\t\t", side);
    add_uuid(text);
    add(text, "\n\t\t(at %u.125 %u.25%s)\n", x, y, angles[part % 6U]);
    add(text, "\t\t(property \"Reference\" \"U%u\"\n\t\t\t(at 0 -2 0)\n"
        "\t\t\t(layer \"%s.SilkS\")\n\t\t\t", part + 1U, side);
    add_uuid(text);
    add(text, "\n\t\t\t(effects (font (size 1 1) (thickness 0.15)))\n\t\t)\n"
        "\t\t(property \"Value\" \"V%u\"\n\t\t\t(at 0 2 0)\n\t\t\t(layer \"%s.Fab\")\n\t\t\t",
        part % 40U, side);
    add_uuid(text);
    add(text, "\n\t\t)\n\t\t(attr smd)\n");
    for (unsigned int i = 0U; i < 8U; ++i) {
        add(text, "\t\t(fp_line\n\t\t\t(start -%u.5 %u)\n\t\t\t(end %u.5 %u)\n"
            "\t\t\t(stroke (width 0.12) (type solid))\n\t\t\t(layer \"%s.SilkS\")\n\t\t\t",
            i % 3U, i, i % 4U, i, side);
        add_uuid(text);
        add(text, "\n\t\t)\n");
    }
    for (unsigned int i = 0U; i < 4U; ++i) {
        unsigned int net = (part * 4U + i * 7U) % (unsigned int)PANEL_NETS;
        add(text, "\t\t(pad \"%u\" smd roundrect\n\t\t\t(at %s%u.27 %s0.95%s)\n"
            "\t\t\t(size 0.6 1.1)\n\t\t\t(layers \"%s.Cu\" \"%s.Mask\" \"%s.Paste\")\n"
            "\t\t\t(roundrect_rratio 0.25)\n\t\t\t(net \"/sheet/NET_%u\")\n"
            "\t\t\t(pinfunction \"P%u\")\n\t\t\t(pintype \"passive\")\n\t\t\t",
            i + 1U, i % 2U == 0U ? "-" : "", i / 2U, i < 2U ? "-" : "",
            angles[part % 6U], side, side, side, net, i);
        add_uuid(text);
        add(text, "\n\t\t)\n");
    }
    add(text, "\t)\n");
}

static void panel_net(Text *text, unsigned int net)
{
    static const char *const layers[] = {"F.Cu", "In1.Cu", "In2.Cu", "B.Cu"};
    unsigned int x = 3U + net % 25U * 8U;
    unsigned int y = 3U + net / 25U * 8U;
    for (unsigned int i = 0U; i < 8U; ++i) {
        add(text, "\t(segment\n\t\t(start %u.%u %u)\n\t\t(end %u.%u %u.5)\n\t\t(width 0.2)\n"
            "\t\t(layer \"%s\")\n\t\t(net \"/sheet/NET_%u\")\n\t\t", x, i, y, x, i + 1U, y,
            layers[i % 4U], net);
        add_uuid(text);
        add(text, "\n\t)\n");
    }
    add(text, "\t(via\n\t\t(at %u.5 %u.5)\n\t\t(size 0.6)\n\t\t(drill 0.3)\n"
        "\t\t(layers \"F.Cu\" \"B.Cu\")\n\t\t(net \"/sheet/NET_%u\")\n\t\t", x, y, net);
    add_uuid(text);
    add(text, "\n\t)\n");
}

static void panel_zone(Text *text, const char *layer, unsigned int net)
{
    add(text, "\t(zone\n\t\t(net \"/sheet/NET_%u\")\n\t\t(layer \"%s\")\n\t\t", net, layer);
    add_uuid(text);
    add(text, "\n\t\t(hatch edge 0.5)\n\t\t(connect_pads (clearance 0.2))\n"
        "\t\t(min_thickness 0.2)\n\t\t(fill yes)\n"
        "\t\t(polygon (pts (xy 0 0) (xy 205 0) (xy 205 165) (xy 0 165)))\n"
        "\t\t(filled_polygon\n\t\t\t(layer \"%s\")\n\t\t\t(pts\n", layer);
    for (unsigned int i = 0U; i < 5000U; ++i) {
        add(text, "\t\t\t\t(xy %u.%03u %u.5)\n", i / 25U, i % 25U * 40U, i % 160U);
    }
    add(text, "\t\t\t)\n\t\t)\n\t)\n");
}

size_t panel_write(char *out, size_t cap)
{
    Text text = {out, cap, 0U, false, 0U};
    add(&text, "(kicad_pcb\n\t(version 20260206)\n\t(generator \"pcbnew\")\n"
        "\t(generator_version \"10.0\")\n\t(general (thickness 1.6))\n\t(paper \"A3\")\n"
        "\t(layers\n\t\t(0 \"F.Cu\" signal)\n\t\t(4 \"In1.Cu\" signal)\n"
        "\t\t(6 \"In2.Cu\" signal)\n\t\t(2 \"B.Cu\" signal)\n\t\t(13 \"F.Paste\" user)\n"
        "\t\t(15 \"B.Paste\" user)\n\t\t(5 \"F.SilkS\" user \"F.Silkscreen\")\n"
        "\t\t(7 \"B.SilkS\" user \"B.Silkscreen\")\n\t\t(1 \"F.Mask\" user)\n"
        "\t\t(3 \"B.Mask\" user)\n\t\t(25 \"Edge.Cuts\" user)\n\t\t(35 \"F.Fab\" user)\n"
        "\t\t(33 \"B.Fab\" user)\n\t)\n");
    for (unsigned int i = 0U; i < (unsigned int)PANEL_PARTS; ++i) {
        panel_part(&text, i);
    }
    add(&text, "\t(gr_rect\n\t\t(start 0 0)\n\t\t(end 205 165)\n"
        "\t\t(stroke (width 0.05) (type solid))\n\t\t(fill no)\n\t\t(layer \"Edge.Cuts\")\n\t\t");
    add_uuid(&text);
    add(&text, "\n\t)\n");
    for (unsigned int i = 0U; i < (unsigned int)PANEL_NETS; ++i) {
        panel_net(&text, i);
    }
    panel_zone(&text, "In1.Cu", 0U);
    panel_zone(&text, "In2.Cu", 1U);
    add(&text, ")\n");
    return text.full ? 0U : text.len;
}

bool file_write(const char *path, const char *text, size_t len)
{
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        return false;
    }
    bool written = (bool)(fwrite(text, 1U, len, file) == len);
    return (bool)(fclose(file) == 0 && written);
}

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
