#include "dsn_write.h"
#include <math.h>

enum {
    STEPS_PER_UM = 1000 / CP_DSN_GRID_NM
};

static const char wire_type[] = " (type protect)";

/* Write a number of grid steps in micrometres. */
static void add_steps(CpText *out, int64_t steps)
{
    uint64_t size = steps < 0 ? (uint64_t)-steps : (uint64_t)steps;
    cp_text_add(out, steps < 0 ? " -" : " ");
    cp_text_uint(out, size / (uint64_t)STEPS_PER_UM);
    if (size % (uint64_t)STEPS_PER_UM != 0U) {
        cp_text_char(out, '.');
        cp_text_uint(out, size % (uint64_t)STEPS_PER_UM);
    }
}

static void add_length(CpText *out, int32_t nm)
{
    add_steps(out, (int64_t)cp_dsn_grid(nm));
}

/* Specctra has y up. Both points are rounded first, so that a pad and a track
 * at the same place stay at the same place. */
static void add_point(CpText *out, CpBoardPoint point, CpBoardPoint origin)
{
    add_steps(out, (int64_t)cp_dsn_grid(point.x) - (int64_t)cp_dsn_grid(origin.x));
    add_steps(out, (int64_t)cp_dsn_grid(origin.y) - (int64_t)cp_dsn_grid(point.y));
}

static void add_id(CpText *out, const char *prefix, uint32_t index)
{
    cp_text_add(out, prefix);
    cp_text_uint(out, index);
}

static void add_layer(CpText *out, uint32_t layer)
{
    add_id(out, "l", layer);
}

static int32_t moved(int32_t from, double by)
{
    return (int32_t)((double)from + by);
}

/* The corners at one end of an oval, as parts of its radius. (dx, dy) is the
 * radius in the direction of its axis. */
static void add_oval_end(CpText *out, CpBoardPoint end, double dx, double dy, // NOLINT(bugprone-easily-swappable-parameters)
                         CpBoardPoint origin)
{
    static const double along[] = {
        0.198912367, 0.566454497, 0.847759065, 1.0, 1.0, 0.847759065, 0.566454497, 0.198912367
    };
    static const double side[] = {
        -1.0, -0.847759065, -0.566454497, -0.198912367,
        0.198912367, 0.566454497, 0.847759065, 1.0
    };
    for (size_t i = 0U; i < sizeof along / sizeof along[0]; ++i) {
        CpBoardPoint corner = {moved(end.x, along[i] * dx - side[i] * dy),
                               moved(end.y, along[i] * dy + side[i] * dx)};
        add_point(out, corner, origin);
    }
}

/* Freerouting makes an octagon with fixed directions of a line with two points.
 * That is much larger than an oval that is not at 45 degrees. So the oval is a
 * polygon with 16 sides around the real copper, at most 2 % of its radius away. */
static void add_oval(CpText *out, const CpBoardPoint ends[2], int32_t width, // NOLINT(bugprone-easily-swappable-parameters)
                     uint32_t layer, CpBoardPoint origin)
{
    double dx = (double)ends[1].x - (double)ends[0].x;
    double dy = (double)ends[1].y - (double)ends[0].y;
    double scale = (double)width / 2.0 / sqrt(dx * dx + dy * dy);
    cp_text_add(out, "(polygon ");
    add_layer(out, layer);
    add_length(out, 0);
    add_oval_end(out, ends[1], dx * scale, dy * scale, origin);
    add_oval_end(out, ends[0], -dx * scale, -dy * scale, origin);
    CpBoardPoint first = {moved(ends[1].x, (0.198912367 * dx + dy) * scale),
                          moved(ends[1].y, (0.198912367 * dy - dx) * scale)};
    add_point(out, first, origin);
    cp_text_char(out, ')');
}

static void add_shape(CpText *out, const CpDsnJob *job, const CpDsnShape *shape,
                      uint32_t layer, CpBoardPoint origin)
{
    const CpBoardPoint *points = &job->points[shape->first_point];
    if (!shape->filled && shape->point_count == 2U
        && (points[0].x != points[1].x || points[0].y != points[1].y)) {
        add_oval(out, points, shape->width, layer, origin);
        return;
    }
    cp_text_add(out, shape->filled ? "(polygon " : "(circle ");
    add_layer(out, layer);
    add_length(out, shape->width);
    for (uint32_t i = 0U; i < (shape->filled ? shape->point_count : 1U); ++i) {
        add_point(out, points[i], origin);
    }
    if (shape->filled) {
        add_point(out, points[0], origin);
    }
    cp_text_char(out, ')');
}

static void write_layers(const CpDsnJob *job, CpText *out)
{
    for (uint32_t i = 0U; i < job->layer_count; ++i) {
        cp_text_add(out, "    (layer ");
        add_layer(out, i);
        cp_text_add(out, cp_dsn_layer_has(&job->routed_layers, i)
            ? " (type signal))\n" : " (type power))\n");
    }
}

static void write_outline(const CpDsnJob *job, CpText *out)
{
    for (uint32_t i = 0U; i < job->contour_count; ++i) {
        const CpDsnContour *contour = &job->contours[i];
        const CpBoardPoint *points = &job->points[contour->first_point];
        if (contour->hole) {
            add_id(out, "    (keepout h", i);
            cp_text_add(out, " (polygon signal 0");
        } else {
            cp_text_add(out, "    (boundary (path pcb 0");
        }
        for (uint32_t k = 0U; k <= contour->point_count; ++k) {
            add_point(out, points[k % contour->point_count], job->origin);
        }
        cp_text_add(out, contour->hole ? ") (clearance_class edge))\n" : "))\n");
    }
}

/* The name of the clearance class for one distance, or nothing for the distance of
 * the net class. */
static void add_clearance_class(CpText *out, int32_t clearance)
{
    if (clearance > 0) {
        cp_text_add(out, " (clearance_class c");
        cp_text_uint(out, (unsigned long long)cp_dsn_grid(clearance));
        cp_text_char(out, ')');
    }
}

static void add_clearance_rule(CpText *out, int32_t clearance, int32_t *last)
{
    if (clearance > 0 && clearance != *last) {
        cp_text_add(out, " (clearance");
        add_length(out, clearance);
        cp_text_add(out, " (type default_c");
        cp_text_uint(out, (unsigned long long)cp_dsn_grid(clearance));
        cp_text_add(out, "))");
        *last = clearance;
    }
}

/* Each area has a name, because Freerouting removes an area without a name when
 * the centre of a surface pad is in it. */
static void write_keepout(const CpDsnJob *job, uint32_t index, CpText *out)
{
    const CpDsnKeepout *area = &job->keepouts[index];
    const char *name = area->tracks ? "    (wire_keepout a" : "    (via_keepout a";
    name = area->tracks && area->vias ? "    (keepout a" : name;
    if (!area->tracks && !area->vias) {
        return;
    }
    for (uint32_t layer = 0U; layer < job->layer_count; ++layer) {
        if (cp_dsn_layer_has(&area->layers, layer)) {
            add_id(out, name, index);
            cp_text_char(out, ' ');
            add_shape(out, job, &area->shape, layer, job->origin);
            add_clearance_class(out, area->clearance);
            cp_text_add(out, ")\n");
        }
    }
}

static void write_areas(const CpDsnJob *job, CpText *out)
{
    for (uint32_t i = 0U; i < job->plane_count; ++i) {
        const CpDsnPlane *plane = &job->planes[i];
        CpDsnShape shape = {plane->first_point, plane->point_count, 0, true};
        if (plane->use != CP_DSN_PLANE_JOINS) {
            continue;
        }
        cp_text_add(out, "    (plane ");
        add_id(out, "n", plane->net);
        cp_text_char(out, ' ');
        add_shape(out, job, &shape, plane->layer, job->origin);
        cp_text_add(out, ")\n");
    }
    for (uint32_t i = 0U; i < job->keepout_count; ++i) {
        write_keepout(job, i, out);
    }
}

static void write_rule(CpText *out, int32_t width, int32_t clearance)
{
    cp_text_add(out, " (rule (width");
    add_length(out, width);
    cp_text_add(out, ") (clearance");
    add_length(out, clearance);
    cp_text_char(out, ')');
}

/* Each net has a class, so this rule is only for the areas and the holes.
 * Freerouting uses the larger clearance of the area and the net class. The
 * largest clearance of all classes would close the space near each area.
 * A hole has the clearance "edge", because the setting for the edge of the board
 * is only for the outline. */
static void write_default_rule(const CpDsnJob *job, CpText *out)
{
    int32_t width = job->classes[0].width;
    int32_t clearance = job->classes[0].clearance;
    for (uint32_t i = 1U; i < job->class_count; ++i) {
        const CpDsnClass *item = &job->classes[i];
        width = item->width < width ? item->width : width;
        clearance = item->clearance < clearance ? item->clearance : clearance;
    }
    cp_text_add(out, "   ");
    write_rule(out, width, clearance);
    cp_text_add(out, " (clearance");
    add_length(out, job->edge_clearance);
    cp_text_add(out, " (type default_edge))");
    /* A repeated rule changes nothing. */
    int32_t last = 0;
    for (uint32_t i = 0U; i < job->keepout_count; ++i) {
        add_clearance_rule(out, job->keepouts[i].clearance, &last);
    }
    for (uint32_t i = 0U; i < job->pad_count; ++i) {
        add_clearance_rule(out, job->pads[i].clearance, &last);
    }
    cp_text_add(out, ")\n");
}

static void write_structure(const CpDsnJob *job, CpText *out)
{
    cp_text_add(out, "  (structure\n");
    write_layers(job, out);
    write_outline(job, out);
    write_areas(job, out);
    if (job->via_type_count > 0U) {
        cp_text_add(out, "    (via");
        for (uint32_t i = 0U; i < job->via_type_count; ++i) {
            add_id(out, " v", i);
        }
        cp_text_add(out, ")\n");
    }
    if (job->class_count > 0U) {
        write_default_rule(job, out);
    }
    cp_text_add(out, "  )\n");
}

static void write_pin_classes(const CpDsnJob *job, const CpDsnComponent *component,
                              CpText *out)
{
    for (uint32_t i = 0U; i < component->pad_count; ++i) {
        uint32_t pad = component->first_pad + i;
        if (job->pads[pad].clearance > 0) {
            add_id(out, " (pin ", pad);
            add_clearance_class(out, job->pads[pad].clearance);
            cp_text_char(out, ')');
        }
    }
}

static void write_placement(const CpDsnJob *job, CpText *out)
{
    cp_text_add(out, "  (placement\n");
    for (uint32_t i = 0U; i < job->component_count; ++i) {
        add_id(out, "    (component i", i);
        add_id(out, " (place c", i);
        cp_text_add(out, " 0 0 front 0");
        write_pin_classes(job, &job->components[i], out);
        cp_text_add(out, "))\n");
    }
    cp_text_add(out, "  )\n");
}

static void write_padstack(const CpDsnJob *job, uint32_t index, CpText *out)
{
    const CpDsnPad *pad = &job->pads[index];
    add_id(out, "    (padstack p", index);
    for (uint32_t k = 0U; k < pad->copper_count * job->layer_count; ++k) {
        const CpDsnCopper *copper = &job->copper[pad->first_copper
                                                 + k / job->layer_count];
        if (cp_dsn_layer_has(&copper->layers, k % job->layer_count)) {
            cp_text_add(out, " (shape ");
            add_shape(out, job, &copper->shape, k % job->layer_count, pad->position);
            cp_text_char(out, ')');
        }
    }
    cp_text_add(out, " (attach off))\n");
}

static void write_via_type(const CpDsnJob *job, uint32_t index, CpText *out)
{
    add_id(out, "    (padstack v", index);
    for (uint32_t layer = 0U; layer < job->layer_count; ++layer) {
        if (cp_dsn_layer_has(&job->via_types[index].layers, layer)) {
            cp_text_add(out, " (shape (circle ");
            add_layer(out, layer);
            add_length(out, job->via_types[index].size);
            cp_text_add(out, "))");
        }
    }
    cp_text_add(out, " (attach off))\n");
}

/* Each pad has its own shape, because the pads are already rotated. */
static void write_library(const CpDsnJob *job, CpText *out)
{
    cp_text_add(out, "  (library\n");
    for (uint32_t i = 0U; i < job->component_count; ++i) {
        const CpDsnComponent *item = &job->components[i];
        add_id(out, "    (image i", i);
        for (uint32_t k = item->first_pad; k < item->first_pad + item->pad_count; ++k) {
            add_id(out, "\n      (pin p", k);
            add_id(out, " ", k);
            add_point(out, job->pads[k].position, job->origin);
            cp_text_char(out, ')');
        }
        cp_text_add(out, ")\n");
    }
    for (uint32_t i = 0U; i < job->pad_count; ++i) {
        write_padstack(job, i, out);
    }
    for (uint32_t i = 0U; i < job->via_type_count; ++i) {
        write_via_type(job, i, out);
    }
    cp_text_add(out, "  )\n");
}

/* links has the first pad of each net, then the next pad of each pad, then the
 * component of each pad. */
static void link_pads(const CpDsnJob *job, uint32_t *links)
{
    uint32_t *next = links + job->net_count;
    uint32_t *owner = next + job->pad_count;
    for (uint32_t i = 0U; i < job->net_count; ++i) {
        links[i] = CP_BOARD_NONE;
    }
    for (uint32_t i = 0U; i < job->component_count; ++i) {
        const CpDsnComponent *item = &job->components[i];
        for (uint32_t k = item->first_pad; k < item->first_pad + item->pad_count; ++k) {
            owner[k] = i;
        }
    }
    for (uint32_t i = job->pad_count; i > 0U; --i) {
        uint32_t net = job->pads[i - 1U].net;
        next[i - 1U] = CP_BOARD_NONE;
        if (net != CP_BOARD_NONE) {
            next[i - 1U] = links[net];
            links[net] = i - 1U;
        }
    }
}

static void write_pins(const CpDsnJob *job, const uint32_t *links, uint32_t first,
                       CpText *out)
{
    const uint32_t *next = links + job->net_count;
    const uint32_t *owner = next + job->pad_count;
    uint32_t pad = first;
    cp_text_add(out, " (pins");
    for (uint32_t k = 0U; k < job->pad_count && pad != CP_BOARD_NONE; ++k) {
        add_id(out, " c", owner[pad]);
        add_id(out, "-", pad);
        pad = next[pad];
    }
    cp_text_char(out, ')');
}

static void write_nets(const CpDsnJob *job, const uint32_t *links, CpText *out)
{
    for (uint32_t i = 0U; i < job->net_count; ++i) {
        add_id(out, "    (net n", i);
        if (links[i] != CP_BOARD_NONE) {
            write_pins(job, links, links[i], out);
        }
        cp_text_add(out, ")\n");
    }
    /* A pad without a net gets a net of its own. If not, Freerouting gives it the
     * net of a pad that it overlaps, and then connects tracks to it. */
    const uint32_t *owner = links + job->net_count + job->pad_count;
    for (uint32_t i = 0U; i < job->pad_count; ++i) {
        if (job->pads[i].net == CP_BOARD_NONE) {
            add_id(out, "    (net u", i);
            add_id(out, " (pins c", owner[i]);
            add_id(out, "-", i);
            cp_text_add(out, "))\n");
        }
    }
}

static void write_class_nets(const CpDsnJob *job, uint32_t net_class, CpText *out)
{
    for (uint32_t net = 0U; net < job->net_count; ++net) {
        if (job->nets[net].net_class == net_class) {
            add_id(out, " n", net);
        }
    }
}

static bool has_plane(const CpDsnJob *job, uint32_t layer)
{
    for (uint32_t i = 0U; i < job->plane_count; ++i) {
        if (job->planes[i].layer == layer && job->planes[i].use == CP_DSN_PLANE_JOINS) {
            return true;
        }
    }
    return false;
}

/* Freerouting makes a power layer without a zone a signal layer again. So each
 * class has the list of the layers for its tracks. A power layer with a zone is
 * also in the list, and it stays without routing. But the router can draw a track
 * in the zone of its own net there. Without the list, that track has the width 0,
 * and the router cannot write its result. The check of the session leaves these
 * tracks out. */
static void write_routed_layers(const CpDsnJob *job, CpText *out)
{
    cp_text_add(out, " (use_layer");
    for (uint32_t i = 0U; i < job->layer_count; ++i) {
        if (cp_dsn_layer_has(&job->routed_layers, i) || has_plane(job, i)) {
            add_id(out, " l", i);
        }
    }
    cp_text_char(out, ')');
}

/* The class of the pads without a net. It has no routing. */
static void write_free_class(const CpDsnJob *job, CpText *out)
{
    bool found = false;
    for (uint32_t i = 0U; i < job->pad_count; ++i) {
        if (job->pads[i].net != CP_BOARD_NONE || job->class_count == 0U) {
            continue;
        }
        if (!found) {
            add_id(out, "    (class k", job->class_count);
            found = true;
        }
        add_id(out, " u", i);
    }
    if (found) {
        cp_text_add(out, " (circuit");
        write_routed_layers(job, out);
        cp_text_char(out, ')');
        write_rule(out, job->classes[job->default_class].width,
                   job->classes[job->default_class].clearance);
        cp_text_add(out, "))\n");
    }
}

static void write_classes(const CpDsnJob *job, CpText *out)
{
    for (uint32_t i = 0U; i < job->class_count; ++i) {
        const CpDsnClass *item = &job->classes[i];
        add_id(out, "    (class k", i);
        write_class_nets(job, i, out);
        cp_text_add(out, " (circuit");
        write_routed_layers(job, out);
        if (item->via != CP_BOARD_NONE) {
            add_id(out, " (use_via v", item->via);
            cp_text_char(out, ')');
        }
        cp_text_char(out, ')');
        write_rule(out, item->width, item->clearance);
        cp_text_add(out, "))\n");
    }
    write_free_class(job, out);
}

static void write_wiring(const CpDsnJob *job, CpText *out)
{
    cp_text_add(out, "  (wiring\n");
    for (uint32_t i = 0U; i < job->wire_count; ++i) {
        const CpDsnWire *wire = &job->wires[i];
        cp_text_add(out, "    (wire (path ");
        add_layer(out, wire->layer);
        add_length(out, wire->width);
        add_point(out, wire->ends[0], job->origin);
        add_point(out, wire->ends[1], job->origin);
        add_id(out, ") (net n", wire->net);
        cp_text_char(out, ')');
        cp_text_add(out, wire->locked ? wire_type : "");
        cp_text_add(out, ")\n");
    }
    for (uint32_t i = 0U; i < job->via_count; ++i) {
        const CpDsnVia *via = &job->vias[i];
        add_id(out, "    (via v", via->type);
        add_point(out, via->position, job->origin);
        add_id(out, " (net n", via->net);
        cp_text_char(out, ')');
        cp_text_add(out, via->locked ? wire_type : "");
        cp_text_add(out, ")\n");
    }
    cp_text_add(out, "  )\n");
}

bool cp_dsn_write(const CpDsnJob *job, const CpDsnWork *work, CpText *out,
                  CpError *error)
{
    size_t needed = (size_t)job->net_count + 2U * (size_t)job->pad_count;
    if (needed > work->capacity) {
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "limit_exceeded",
            "The board has more nets and pads than the router adapter can hold.",
            "Route this board without the external router.");
        return false;
    }
    link_pads(job, work->links);
    cp_text_add(out, "(pcb copperline\n"
        "  (parser (string_quote \") (space_in_quoted_tokens on)"
        " (host_cad copperline) (host_version 1))\n"
        "  (resolution um 10)\n  (unit um)\n");
    write_structure(job, out);
    write_placement(job, out);
    write_library(job, out);
    cp_text_add(out, "  (network\n");
    write_nets(job, work->links, out);
    write_classes(job, out);
    cp_text_add(out, "  )\n");
    write_wiring(job, out);
    cp_text_add(out, ")\n");
    if (out->failed) {
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "limit_exceeded",
            "The design file for the router is larger than the documented limit.",
            "Route this board without the external router.");
        return false;
    }
    return true;
}
