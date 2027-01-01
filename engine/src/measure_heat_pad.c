#include "measure_heat.h"
#include <math.h>
#include "geom_net.h"

/* The thermal pad of a part and the vias in it. */

enum {
    LARGE_PART = 4 /* Other pads of the pin with less than 1/4 of the area of the thermal pad are its vias. */
};

/* ---- One pad ----------------------------------------------------------------------------- */

/* The area of an outline with one shape. The radius makes a convex outline larger. */
static double shape_area(const CpGeomShape *shape)
{
    static const double pi = 3.141592653589793;
    double around = 0.0;
    double twice = 0.0;
    for (uint32_t i = 0U; i < shape->count; ++i) {
        const CpBoardPoint one = cp_measure_apart(shape->points[0], shape->points[i]);
        const CpBoardPoint two = cp_measure_apart(shape->points[0],
                                                  shape->points[(i + 1U) % shape->count]);
        around += hypot((double)two.x - (double)one.x, (double)two.y - (double)one.y);
        twice += (double)one.x * (double)two.y - (double)one.y * (double)two.x;
    }
    const double radius = (double)shape->radius;
    return (shape->filled ? 0.5 * fabs(twice) : 0.0) + around * radius + pi * radius * radius;
}

CpGeomStatus cp_measure_pad_mesh(CpMeasure *m, CpGeomMesh *mesh)
{
    const uint32_t vertices = m->memory.vertices_used;
    const uint32_t triangles = m->memory.triangles_used;
    CpGeomStatus status = cp_geom_mesh_begin(mesh, &m->memory);
    if (status == CP_GEOM_OK) {
        for (uint32_t i = 0U; status == CP_GEOM_OK && i < m->others.shape_count; ++i) {
            status = cp_geom_mesh_add(mesh, &m->others.shapes[i]);
        }
        const CpGeomStatus last = cp_geom_mesh_finish(mesh);
        status = status == CP_GEOM_OK ? last : status;
    }
    m->memory.vertices_used = vertices;
    m->memory.triangles_used = triangles;
    return status;
}

/* The outline of a pad with several shapes. */
static bool read_outline(CpMeasure *m, CpMeasurePad *pad)
{
    CpGeomMesh mesh;
    const CpGeomStatus status = cp_measure_pad_mesh(m, &mesh);
    if (status == CP_GEOM_OK) {
        /* The smaller side of an "L" is not that of its box. */
        const int32_t triangle = cp_geom_tri_best(&mesh, pad->center);
        const CpGeomCircle circle =
            cp_geom_circle_at(&mesh, triangle, pad->center, (double)pad->width);
        pad->width = mesh.triangles[triangle].part > 0 ? (int64_t)llround(circle.width)
                                                       : pad->width;
        pad->area = (double)mesh.area;
    }
    return (bool)(status == CP_GEOM_OK);
}

/* The range of the shapes along the two sides of the pad. */
typedef struct {
    int64_t low[2];
    int64_t high[2];
} Extent;

static void add_extent(const CpMeasure *m, uint32_t pad, const CpGeomShape *shape, Extent *extent)
{
    for (uint32_t i = 0U; i < shape->count; ++i) {
        const CpBoardPoint at = cp_board_rotate(
            cp_measure_apart(m->index->pads[pad].position, shape->points[i]),
            -m->index->pads[pad].angle);
        const int64_t place[2] = {at.x, at.y};
        for (uint32_t k = 0U; k < 2U; ++k) {
            const int64_t low = place[k] - shape->radius;
            const int64_t high = place[k] + shape->radius;
            extent->low[k] = low < extent->low[k] ? low : extent->low[k];
            extent->high[k] = high > extent->high[k] ? high : extent->high[k];
        }
    }
}

/* The smaller side of the box around the shapes, turned with the pad. */
static int64_t smaller_side(const CpMeasure *m, uint32_t pad)
{
    Extent extent = {{INT64_MAX, INT64_MAX}, {INT64_MIN, INT64_MIN}};
    for (uint32_t i = 0U; i < m->others.shape_count; ++i) {
        add_extent(m, pad, &m->others.shapes[i], &extent);
    }
    const int64_t wide = extent.high[0] - extent.low[0];
    const int64_t tall = extent.high[1] - extent.low[1];
    return wide < tall ? wide : tall;
}

bool cp_measure_read_pad(CpMeasure *m, uint32_t index, CpBoardLayer layer, CpMeasurePad *pad)
{
    const CpMeasurePad empty = {.ref = {CP_BOARD_KIND_PAD, index}, .layer = layer,
                                .net = m->index->pads[index].net};
    const CpBoardCopper *copper = cp_board_copper_at(m->index, empty.ref, layer);
    *pad = empty;
    cp_geom_shapes_clear(&m->others);
    if (copper == NULL || !cp_measure_shapes(m, empty.ref, layer, &m->others)
        || m->others.shape_count == 0U) {
        return false;
    }
    pad->center = copper->center;
    if (m->others.shape_count > 1U || copper->outline == CP_BOARD_OUTLINE_CUSTOM) {
        pad->width = smaller_side(m, index);
        return read_outline(m, pad);
    }
    pad->width = copper->size.x < copper->size.y ? copper->size.x : copper->size.y;
    pad->area = shape_area(&m->others.shapes[0]);
    return true;
}

CpBoardLayer cp_measure_pad_side(const CpMeasure *m, uint32_t pad)
{
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    const uint32_t part = m->index->pads[pad].footprint;
    const bool bottom = (bool)(part != CP_BOARD_NONE && m->index->footprints[part].bottom);
    const uint32_t last = m->index->copper_count - 1U;
    if (cp_board_copper_at(m->index, ref, (CpBoardLayer)(bottom ? last : 0U)) != NULL) {
        return (CpBoardLayer)(bottom ? last : 0U);
    }
    for (uint32_t i = 0U; i < last; ++i) {
        if (cp_board_copper_at(m->index, ref, (CpBoardLayer)i) != NULL) {
            return (CpBoardLayer)i;
        }
    }
    return (CpBoardLayer)last;
}

/* ---- The pads of a pin ------------------------------------------------------------------- */

bool cp_measure_same_pin(const CpMeasure *m, uint32_t one, uint32_t two)
{
    const CpBoardPad *first = &m->index->pads[one];
    const CpBoardPad *second = &m->index->pads[two];
    return (bool)(one == two
                  || (first->footprint != CP_BOARD_NONE && first->footprint == second->footprint
                      && first->net == second->net
                      && cp_board_text_equal(m->index, first->number, second->number)));
}

bool cp_measure_pin_next(const CpMeasure *m, uint32_t pin, uint32_t *pad)
{
    const uint32_t part = m->index->pads[pin].footprint;
    const uint32_t first = part == CP_BOARD_NONE ? pin : m->index->footprints[part].first_pad;
    const uint32_t end = part == CP_BOARD_NONE ? pin + 1U
                                               : first + m->index->footprints[part].pad_count;
    for (*pad = *pad < first ? first : *pad; *pad < end; ++*pad) {
        if (cp_measure_same_pin(m, *pad, pin)) {
            return true;
        }
    }
    return false;
}

/* A plated hole of the part in a pad of the pin, for example a thermal via with another number. A mesh can be open here, so this
 * does not read the area of the pad. */
static bool is_own_hole(CpMeasure *m, uint32_t pin, const CpBoardPad *hole)
{
    const CpBoardLayer side = cp_measure_pad_side(m, pin);
    bool found = false;
    if (hole->type != CP_BOARD_PAD_THRU_HOLE || hole->net != m->index->pads[pin].net) {
        return false;
    }
    for (uint32_t i = 0U; !found && cp_measure_pin_next(m, pin, &i); ++i) {
        const CpBoardRef ref = {CP_BOARD_KIND_PAD, i};
        cp_geom_shapes_clear(&m->others);
        found = (bool)(cp_measure_box_has(cp_measure_larger_box(m->index->pads[i].box, 1), hole->position)
                       && cp_measure_shapes(m, ref, side, &m->others)
                       && m->others.shape_count > 0U && cp_measure_from_pad(&m->others, hole->position) == 0);
    }
    return found;
}

bool cp_measure_own_next(CpMeasure *m, uint32_t pin, uint32_t *pad)
{
    const uint32_t part = m->index->pads[pin].footprint;
    const uint32_t first = part == CP_BOARD_NONE ? pin : m->index->footprints[part].first_pad;
    const uint32_t end = part == CP_BOARD_NONE ? pin + 1U : first + m->index->footprints[part].pad_count;
    for (*pad = *pad < first ? first : *pad; *pad < end; ++*pad) {
        if (cp_measure_same_pin(m, *pad, pin) || is_own_hole(m, pin, &m->index->pads[*pad])) {
            return true;
        }
    }
    return false;
}

static bool is_equal(double one, double two)
{
    return (bool)(fabs(one - two) <= 1e-6 * two);
}

/* The pad is on the side of the board where its part is. */
static bool is_beside_part(const CpMeasure *m, uint32_t pad)
{
    const uint32_t part = m->index->pads[pad].footprint;
    const bool bottom = (bool)(part != CP_BOARD_NONE && m->index->footprints[part].bottom);
    return (bool)(cp_measure_pad_side(m, pad) == (CpBoardLayer)(bottom ? m->index->copper_count - 1U : 0U));
}

/* The largest pad on the side of the part, or of all pads. */
static void find_largest(CpMeasure *m, const CpMeasureObject *object, bool beside, CpMeasureLargest *best)
{
    const CpMeasureLargest none = {.found = false};
    *best = none;
    for (uint32_t i = 0U; cp_measure_pad_next(m, object, &i); ++i) {
        CpMeasurePad pad;
        if ((beside && !is_beside_part(m, i)) || !cp_measure_read_pad(m, i, cp_measure_pad_side(m, i), &pad)) {
            continue;
        }
        if (!best->found || (pad.area > best->pad.area && !is_equal(pad.area, best->pad.area))) {
            const CpMeasureLargest next = {pad, true, true};
            *best = next;
        } else if (is_equal(pad.area, best->pad.area)) {
            best->single = (bool)(best->single && cp_measure_same_pin(m, i, best->pad.ref.index));
        } else {
            /* A smaller pad. */
        }
    }
}

/* The heat comes from the side of the part. A footprint with thermal vias can have a pad on the other side too, and in the
 * library of KiCad this one can be larger. */
void cp_measure_largest_pad(CpMeasure *m, const CpMeasureObject *object, CpMeasureLargest *best)
{
    cp_measure_reads_part(m, object->part);
    find_largest(m, object, true, best);
    if (!best->found) {
        find_largest(m, object, false, best);
    }
}

bool cp_measure_is_largest(CpMeasure *m, uint32_t pad, const CpMeasureLargest *best)
{
    CpMeasurePad own;
    return (bool)(cp_measure_pad_side(m, pad) == cp_measure_pad_side(m, best->pad.ref.index)
                  && cp_measure_read_pad(m, pad, cp_measure_pad_side(m, pad), &own)
                  && is_equal(own.area, best->pad.area));
}

bool cp_measure_is_opposite(CpMeasure *m, uint32_t pad, const CpMeasureLargest *best)
{
    CpMeasurePad own;
    return (bool)(cp_measure_pad_side(m, pad) != cp_measure_pad_side(m, best->pad.ref.index)
                  && cp_measure_read_pad(m, pad, cp_measure_pad_side(m, pad), &own)
                  && own.area * (double)LARGE_PART >= best->pad.area);
}

/* ---- The vias in a pad ------------------------------------------------------------------- */

bool cp_measure_in_pad(CpMeasure *m, const CpMeasurePad *pad, CpBoardPoint at)
{
    for (uint32_t i = 0U; cp_measure_pin_next(m, pad->ref.index, &i); ++i) {
        CpMeasurePad next;
        if (!cp_measure_box_has(cp_measure_larger_box(m->index->pads[i].box, 1), at)
            || !cp_measure_read_pad(m, i, pad->layer, &next)
            || next.area * (double)LARGE_PART < pad->area) {
            continue;
        }
        if (cp_measure_from_pad(&m->others, at) == 0) {
            return true;
        }
    }
    return false;
}

bool cp_measure_pad_vias(CpMeasure *m, const CpMeasurePad *pad, CpMeasureHeatVias *vias)
{
    vias->count = 0U;
    if (pad->net >= m->index->net_count) {
        return true;
    }
    const CpBoardNet *net = &m->index->nets[pad->net];
    cp_measure_reads_net(m, pad->net);
    for (uint32_t i = 0U; i < net->item_count; ++i) {
        const CpBoardRef ref = m->index->net_items[net->first_item + i];
        CpGeomLink link;
        if (!cp_geom_board_link(m->index, ref, &link)
            || (link.layers & (1U << pad->layer)) == 0U || !cp_measure_in_pad(m, pad, link.at)) {
            continue;
        }
        if (vias->count >= (uint32_t)CP_MEASURE_HEAT_VIAS) {
            cp_measure_give_up(m, "The thermal pad has too many vias for this check.");
            return false;
        }
        const CpMeasureHeatVia via = {ref, link.at, link.layers};
        vias->list[vias->count] = via;
        vias->count++;
    }
    return true;
}
