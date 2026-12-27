#include <string.h>
#include "measure_work.h"

/* A new zone without a fill on the filled copper of another zone.
 *
 * KiCad fills a zone around each zone of another net that comes first, and around the area of each zone of the same net
 * that has a higher priority. So if a zone has no fill, and the copper of another zone is at its
 * place, somebody made the zone after the last fill. Then all fills are old: the next fill takes this copper away, and it
 * can also change the areas that KiCad deletes on the same layer. The caller does not always know that the fills are
 * old, so this file finds it in this case. Another old fill cannot be found, because it looks as a correct one. */

enum {
    INSIDE = 10000, /* The fill of a zone of the same net comes to the outline, so only copper in the area counts. */
    PLACES = 8,     /* On each line of the outline. */
    UUID_SIZE = 36
};

typedef struct {
    CpBoardPoint from;
    CpBoardPoint to;
} Line;

typedef struct {
    const CpBoardIndex *index;
    const CpBoardPolygon *outline; /* Of the zone without a fill. */
    const CpBoardPolygon *fill;
} Overlap;

static CpBoardPoint corner(const CpBoardIndex *index, const CpBoardPolygon *polygon, uint32_t number)
{
    return index->points[polygon->first_point + (number < polygon->point_count ? number : 0U)];
}

/* More than 0 if the point is on the left side of the line. */
static double side_of(Line line, CpBoardPoint at)
{
    return ((double)line.to.x - line.from.x) * ((double)at.y - line.from.y)
         - ((double)line.to.y - line.from.y) * ((double)at.x - line.from.x);
}

static CpBoardBox box_of(Line line)
{
    const bool right = (bool)(line.from.x < line.to.x);
    const bool up = (bool)(line.from.y < line.to.y);
    const CpBoardBox box = {{right ? line.from.x : line.to.x, up ? line.from.y : line.to.y},
                            {right ? line.to.x : line.from.x, up ? line.to.y : line.from.y}};
    return box;
}

/* The lines have a common point. */
static bool meets(Line one, Line two)
{
    return (bool)(cp_measure_boxes_touch(box_of(one), box_of(two))
                  && side_of(one, two.from) * side_of(one, two.to) <= 0.0
                  && side_of(two, one.from) * side_of(two, one.to) <= 0.0);
}

static bool meets_outline(const Overlap *overlap, Line line)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < overlap->outline->point_count; ++i) {
        const Line edge = {corner(overlap->index, overlap->outline, i), corner(overlap->index, overlap->outline, i + 1U)};
        found = meets(line, edge);
    }
    return found;
}

/* A line that is two times in the polygon goes to a hole, and has no effect. */
static bool is_inside(const CpBoardIndex *index, const CpBoardPolygon *polygon, CpBoardPoint at)
{
    bool inside = false;
    for (uint32_t i = 0U; i < polygon->point_count; ++i) {
        const Line edge = {corner(index, polygon, i), corner(index, polygon, i + 1U)};
        if ((edge.from.y > at.y) != (edge.to.y > at.y)) {
            const bool left = (bool)(side_of(edge, at) > 0.0);
            inside = (bool)(inside != (left == (edge.to.y > edge.from.y)));
        }
    }
    return inside;
}

static bool overlaps(const Overlap *overlap)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < overlap->fill->point_count; ++i) {
        const Line edge = {corner(overlap->index, overlap->fill, i), corner(overlap->index, overlap->fill, i + 1U)};
        found = (bool)(cp_measure_boxes_touch(box_of(edge), overlap->outline->box) && meets_outline(overlap, edge));
    }
    return (bool)(found || is_inside(overlap->index, overlap->fill, corner(overlap->index, overlap->outline, 0U))
                  || is_inside(overlap->index, overlap->outline, corner(overlap->index, overlap->fill, 0U)));
}

/* The place is in the area of the outline, and not only at its line. */
static bool is_deep(const Overlap *overlap, CpBoardPoint at)
{
    bool deep = is_inside(overlap->index, overlap->outline, at);
    for (uint32_t i = 0U; deep && i < overlap->outline->point_count; ++i) {
        const Line edge = {corner(overlap->index, overlap->outline, i), corner(overlap->index, overlap->outline, i + 1U)};
        const double length = hypot((double)edge.to.x - edge.from.x, (double)edge.to.y - edge.from.y);
        deep = (bool)(fabs(side_of(edge, at)) >= (double)INSIDE * length);
    }
    return deep;
}

/* A place beside this line of the outline, in its area, has copper of the fill. */
static bool is_filled_beside(const Overlap *overlap, Line edge)
{
    const double x = (double)edge.to.x - edge.from.x;
    const double y = (double)edge.to.y - edge.from.y;
    const double length = hypot(x, y);
    bool found = false;
    for (int32_t i = -(int32_t)PLACES; !found && length > 0.0 && i <= (int32_t)PLACES; ++i) {
        const double part = fabs((double)i) / (double)(PLACES + 1);
        const double step = (i < 0 ? 2.0 : -2.0) * (double)INSIDE / length; /* On each side of the line. */
        const CpBoardPoint at = {(int32_t)lround((double)edge.from.x + x * part - y * step),
                                 (int32_t)lround((double)edge.from.y + y * part + x * step)};
        found = (bool)(is_deep(overlap, at) && is_inside(overlap->index, overlap->fill, at));
    }
    return found;
}

static bool overlaps_deep(const Overlap *overlap)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < overlap->fill->point_count; ++i) {
        found = is_deep(overlap, corner(overlap->index, overlap->fill, i));
    }
    for (uint32_t i = 0U; !found && i < overlap->outline->point_count; ++i) {
        const Line edge = {corner(overlap->index, overlap->outline, i), corner(overlap->index, overlap->outline, i + 1U)};
        found = is_filled_beside(overlap, edge);
    }
    return found;
}

/* KiCad fills the zone before the other one. With the same priority, it is the zone with the larger UUID. In a file
 * without real UUIDs, this is not known, and each of the two can be the first one. */
static bool is_first(const CpBoardIndex *index, const CpBoardZone *zone, const CpBoardZone *other)
{
    const CpBoardText one = zone->source.uuid;
    const CpBoardText two = other->source.uuid;
    if (zone->priority != other->priority || zone->net == other->net) {
        return (bool)(zone->priority > other->priority);
    }
    return (bool)(one.len != (size_t)UUID_SIZE || two.len != (size_t)UUID_SIZE
                  || memcmp(index->text + one.start, index->text + two.start, (size_t)UUID_SIZE) > 0);
}

/* The next fill of the zone takes copper of this fill of another zone away. */
static bool is_above(const CpBoardIndex *index, const CpBoardZone *zone, const CpBoardPolygon *fill)
{
    const CpBoardZone *other = &index->zones[fill->zone];
    if (zone->outline_count == 0U || other->teardrop || !cp_board_layer_has(zone->layers, fill->layer)
        || !is_first(index, zone, other)) {
        return false;
    }
    const Overlap overlap = {index, &index->polygons[zone->first_polygon], fill};
    return (bool)(cp_measure_boxes_touch(fill->box, overlap.outline->box)
                  && (zone->net == other->net ? overlaps_deep(&overlap) : overlaps(&overlap)));
}

void cp_measure_find_new_zones(CpMeasure *m)
{
    const CpBoardIndex *index = m->index;
    bool found = (bool)((m->stranges.full & (unsigned)CP_MEASURE_STRANGE_OPEN) != 0U);
    for (uint32_t i = 0U; !found && i < m->stranges.count; ++i) {
        const CpMeasureStrange *zone = &m->stranges.list[i];
        for (uint32_t k = 0U; !found && cp_measure_is_unfilled(zone) && k < index->counts.polygons; ++k) {
            const CpBoardPolygon *fill = &index->polygons[k];
            found = (bool)(fill->layer < (CpBoardLayer)index->copper_count
                           && is_above(index, &index->zones[zone->ref.index], fill));
        }
    }
    m->stranges.newer = found;
    m->revision.fills_old = (bool)(m->revision.fills_old || found);
}
