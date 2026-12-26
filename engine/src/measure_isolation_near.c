#include "geom_math.h"
#include "measure_isolation.h"

/* The nearest copper of two lists.
 *
 * The filled copper of a zone can have more than 100,000 corners. So the lines of a large outline
 * are in groups that follow each other along the outline, and each group has a box. A block is
 * CP_MEASURE_BLOCK groups, and it has a box too. The boxes show which groups can be nearer than the
 * best distance, and only these are compared. The shapes of a list have blocks in the same way.
 *
 * The boxes of an outline in CpMeasure.blocks are first those of its blocks and then those of its
 * groups. The line that closes an area is a group itself. */

enum {
    GROUP = CP_MEASURE_BLOCK
};

/* ---- The groups of an outline -------------------------------------------------------- */

static uint32_t group_count(const CpGeomShape *shape)
{
    const uint32_t lines = shape->count - 1U;
    return (lines + (uint32_t)GROUP - 1U) / (uint32_t)GROUP + (shape->filled ? 1U : 0U);
}

static uint32_t block_count(uint32_t groups)
{
    return (groups + (uint32_t)GROUP - 1U) / (uint32_t)GROUP;
}

/* A group as a line. ends is the memory for the line that closes an area. */
static CpGeomShape group_of(const CpGeomShape *shape, uint32_t group, CpBoardPoint ends[2])
{
    const uint32_t first = group * (uint32_t)GROUP;
    if (first + 1U >= shape->count) {
        ends[0] = shape->points[shape->count - 1U];
        ends[1] = shape->points[0];
        const CpGeomShape last = {ends, 2U, shape->radius, false};
        return last;
    }
    const uint32_t rest = shape->count - first;
    const uint32_t most = (uint32_t)GROUP + 1U;
    const CpGeomShape line = {&shape->points[first], rest < most ? rest : most, shape->radius,
                              false};
    return line;
}

/* Put the box into that of a block. */
static void add_box(CpBoardBox *block, CpBoardBox box, bool first)
{
    const CpBoardBox both = {{box.min.x < block->min.x ? box.min.x : block->min.x,
                              box.min.y < block->min.y ? box.min.y : block->min.y},
                             {box.max.x > block->max.x ? box.max.x : block->max.x,
                              box.max.y > block->max.y ? box.max.y : block->max.y}};
    *block = first ? box : both;
}

/* Write the boxes of a large outline from this place. Return false if it is small, or if they do
 * not fit: it is then compared as one. */
static bool add_groups(CpMeasure *m, const CpGeomShape *shape, uint32_t place)
{
    const uint32_t groups = group_count(shape);
    const uint32_t blocks = block_count(groups);
    CpBoardBox *boxes = &m->blocks.boxes[place];
    if (shape->count <= (uint32_t)GROUP
        || groups + blocks > (uint32_t)CP_MEASURE_BLOCK_BOXES - place) {
        return false;
    }
    for (uint32_t i = 0U; i < groups; ++i) {
        CpBoardPoint ends[2] = {{0, 0}, {0, 0}};
        const CpGeomShape line = group_of(shape, i, ends);
        if (cp_geom_box(&line, &boxes[blocks + i]) != CP_GEOM_OK) {
            return false;
        }
        add_box(&boxes[i / (uint32_t)GROUP], boxes[blocks + i], (bool)(i % (uint32_t)GROUP == 0U));
    }
    return true;
}

void cp_iso_group(CpMeasure *m, unsigned list)
{
    const CpMeasureCounted *kept = &m->counted[list];
    for (uint32_t i = 0U; i < kept->list.shape_count; ++i) {
        const uint32_t place = m->blocks.count;
        const bool large = add_groups(m, &kept->shapes[i], place);
        const uint32_t groups = large ? group_count(&kept->shapes[i]) : 0U;
        m->blocks.first[list][i] = large ? place : CP_BOARD_NONE;
        m->blocks.count += groups + block_count(groups);
        add_box(&m->blocks.lists[list][i / (uint32_t)GROUP], kept->boxes[i],
                (bool)(i % (uint32_t)GROUP == 0U));
    }
}

CpIsoOutline cp_iso_outline(CpMeasure *m, const CpGeomShape *shape, CpBoardBox box)
{
    const uint32_t place = m->blocks.count;
    const CpIsoOutline outline = {shape, box, add_groups(m, shape, place) ? place : CP_BOARD_NONE};
    return outline;
}

/* ---- The search in the groups -------------------------------------------------------- */

/* What the box must be near to. */
typedef struct {
    CpBoardBox box;
    int64_t distance;
} Reach;

/* The content of the box can be nearer than the distance. */
static bool is_near(const Reach *reach, CpBoardBox box)
{
    return (bool)(cp_measure_boxes_near(reach->box, box, reach->distance)
                  && cp_measure_box_gap(reach->box, box) < (double)reach->distance);
}

/* Boxes with those of their blocks. */
typedef struct {
    const CpBoardBox *blocks;
    const CpBoardBox *boxes;
    uint32_t first;
    uint32_t end;
} Boxes;

static Boxes boxes_of(const CpMeasure *m, const CpIsoOutline *outline)
{
    const uint32_t groups = group_count(outline->shape);
    const CpBoardBox *blocks = &m->blocks.boxes[outline->first];
    const Boxes boxes = {blocks, blocks + block_count(groups), 0U, groups};
    return boxes;
}

/* The first near box from this number, or the end. */
static uint32_t next_near(const Boxes *boxes, const Reach *reach, uint32_t number)
{
    uint32_t i = number;
    while (i < boxes->end) {
        const uint32_t block = i / (uint32_t)GROUP;
        if ((i == number || i % (uint32_t)GROUP == 0U) && !is_near(reach, boxes->blocks[block])) {
            i = (block + 1U) * (uint32_t)GROUP;
        } else if (is_near(reach, boxes->boxes[i])) {
            return i;
        } else {
            i++;
        }
    }
    return boxes->end;
}

/* The nearest one of these boxes. */
static uint32_t nearest_of(const CpBoardBox *boxes, uint32_t first, uint32_t end, CpBoardBox box)
{
    double least = (double)INFINITY;
    uint32_t best = first;
    for (uint32_t i = first; i < end; ++i) {
        const double gap = cp_measure_box_gap(boxes[i], box);
        best = gap < least ? i : best;
        least = fmin(gap, least);
    }
    return best;
}

/* The nearest box in the nearest block. A search that starts there has a small distance soon. */
static uint32_t nearest_box(const Boxes *boxes, CpBoardBox box)
{
    const uint32_t block = nearest_of(boxes->blocks, boxes->first / (uint32_t)GROUP,
                                      (boxes->end - 1U) / (uint32_t)GROUP + 1U, box);
    const uint32_t first = block * (uint32_t)GROUP;
    const uint32_t end = first + (uint32_t)GROUP;
    return nearest_of(boxes->boxes, first > boxes->first ? first : boxes->first,
                      end < boxes->end ? end : boxes->end, box);
}

/* ---- Two outlines -------------------------------------------------------------------- */

/* The line from the point to the right crosses these lines an odd number of times. The rule for a
 * point beside the end of a line is that of cp_geom_distance. */
static bool is_odd(const CpGeomShape *line, CpBoardPoint point)
{
    bool odd = false;
    for (uint32_t i = 0U; i < cp_geom_side_count(line); ++i) {
        const CpGeomSide side = cp_geom_shape_side(line, i);
        const bool up = (bool)(side.from.y <= point.y && side.to.y > point.y);
        const bool down = (bool)(side.from.y > point.y && side.to.y <= point.y);
        const int64_t left = up || down ? cp_geom_side_of(side, point) : 0;
        odd = (bool)(odd != ((up && left > 0) || (down && left < 0)));
    }
    return odd;
}

/* The point is in the area of the outline. */
static bool has_point(const CpMeasure *m, const CpIsoOutline *outline, CpBoardPoint point)
{
    /* The line to the right goes to the end of the box. */
    const Reach reach = {{point, {outline->box.max.x, point.y}}, 1};
    bool inside = false;
    if (!outline->shape->filled || !cp_measure_box_has(outline->box, point)) {
        return false;
    }
    if (outline->first == CP_BOARD_NONE) {
        return is_odd(outline->shape, point);
    }
    const Boxes boxes = boxes_of(m, outline);
    for (uint32_t i = next_near(&boxes, &reach, 0U); i < boxes.end;
         i = next_near(&boxes, &reach, i + 1U)) {
        CpBoardPoint ends[2] = {{0, 0}, {0, 0}};
        const CpGeomShape line = group_of(outline->shape, i, ends);
        inside = (bool)(inside != is_odd(&line, point));
    }
    return inside;
}

/* Keep the distance if it is smaller. */
static bool compare(const CpGeomShape *one, const CpGeomShape *two, CpGeomGap *best)
{
    CpGeomGap gap = {0, {0, 0}, {0, 0}};
    if (cp_geom_distance(one, two, &gap) != CP_GEOM_OK) {
        return false;
    }
    *best = gap.distance < best->distance ? gap : *best;
    return true;
}

/* Compare a shape with the lines of a large outline. */
static bool compare_groups(const CpMeasure *m, const CpIsoOutline *one, const CpIsoOutline *two,
                           CpGeomGap *best)
{
    const Boxes boxes = boxes_of(m, two);
    CpBoardPoint ends[2] = {{0, 0}, {0, 0}};
    Reach reach = {one->box, best->distance};
    CpGeomShape line = group_of(two->shape, nearest_box(&boxes, one->box), ends);
    bool good = compare(one->shape, &line, best);
    reach.distance = best->distance;
    for (uint32_t i = next_near(&boxes, &reach, 0U); good && i < boxes.end;
         i = next_near(&boxes, &reach, i + 1U)) {
        line = group_of(two->shape, i, ends);
        good = compare(one->shape, &line, best);
        reach.distance = best->distance;
    }
    return good;
}

/* Compare one group of a large outline with another outline. */
static bool compare_group(const CpMeasure *m, const CpIsoOutline *one, uint32_t group,
                          const CpIsoOutline *two, CpGeomGap *best)
{
    CpBoardPoint ends[2] = {{0, 0}, {0, 0}};
    const CpGeomShape line = group_of(one->shape, group, ends);
    const CpIsoOutline part = {&line, boxes_of(m, one).boxes[group], CP_BOARD_NONE};
    return two->first == CP_BOARD_NONE ? compare(&line, two->shape, best)
                                       : compare_groups(m, &part, two, best);
}

bool cp_iso_compare(const CpMeasure *m, const CpIsoOutline *one, const CpIsoOutline *two,
                    CpGeomGap *best)
{
    Reach reach = {two->box, best->distance};
    if (!is_near(&reach, one->box)) {
        return true;
    }
    if (one->first == CP_BOARD_NONE && two->first == CP_BOARD_NONE) {
        return compare(one->shape, two->shape, best);
    }
    const CpBoardPoint starts[2] = {one->shape->points[0], two->shape->points[0]};
    const bool inside = has_point(m, two, starts[0]);
    if (inside || has_point(m, one, starts[1])) {
        const CpBoardPoint at = starts[inside ? 0 : 1];
        const CpGeomGap none = {0, at, at};
        *best = none;
        return true;
    }
    if (one->first == CP_BOARD_NONE) {
        return compare_groups(m, one, two, best);
    }
    const Boxes boxes = boxes_of(m, one);
    bool good = compare_group(m, one, nearest_box(&boxes, two->box), two, best);
    reach.distance = best->distance;
    for (uint32_t i = next_near(&boxes, &reach, 0U); good && i < boxes.end;
         i = next_near(&boxes, &reach, i + 1U)) {
        good = compare_group(m, one, i, two, best);
        reach.distance = best->distance;
    }
    return good;
}

/* ---- Lists of shapes ----------------------------------------------------------------- */

static bool compare_shape(const CpMeasure *m, const CpIsoOutline *one, CpIsoRange range, uint32_t i,
                          CpIsoGap *nearest)
{
    const CpMeasureCounted *kept = &m->counted[range.list];
    const CpIsoOutline two = {&kept->shapes[i], kept->boxes[i], m->blocks.first[range.list][i]};
    const int64_t before = nearest->gap.distance;
    const bool good = cp_iso_compare(m, one, &two, &nearest->gap);
    if (nearest->gap.distance < before) {
        nearest->found = true;
        nearest->two = i;
    }
    return good;
}

bool cp_iso_nearest_in(const CpMeasure *m, const CpIsoOutline *one, CpIsoRange range,
                       CpIsoGap *nearest)
{
    const Boxes boxes = {m->blocks.lists[range.list], m->counted[range.list].boxes, range.first,
                         range.end};
    Reach reach = {one->box, nearest->gap.distance};
    bool good = true;
    if (range.first < range.end && reach.distance == INT64_MAX) {
        good = compare_shape(m, one, range, nearest_box(&boxes, one->box), nearest);
        reach.distance = nearest->gap.distance;
    }
    for (uint32_t i = next_near(&boxes, &reach, range.first); good && i < range.end;
         i = next_near(&boxes, &reach, i + 1U)) {
        good = compare_shape(m, one, range, i, nearest);
        reach.distance = nearest->gap.distance;
    }
    return good;
}

bool cp_iso_add_near(const CpMeasure *m, unsigned list, CpBoardBox box, CpGeomShapes *to)
{
    const CpMeasureCounted *kept = &m->counted[list];
    const Reach reach = {box, 1};
    bool good = true;
    for (uint32_t i = 0U; good && i < kept->list.shape_count; ++i) {
        const CpIsoOutline outline = {&kept->shapes[i], kept->boxes[i], m->blocks.first[list][i]};
        if (!is_near(&reach, outline.box)) {
            continue;
        }
        if (outline.first == CP_BOARD_NONE) {
            good = cp_measure_add_shape(to, outline.shape);
            continue;
        }
        const Boxes boxes = boxes_of(m, &outline);
        for (uint32_t k = next_near(&boxes, &reach, 0U); good && k < boxes.end;
             k = next_near(&boxes, &reach, k + 1U)) {
            CpBoardPoint ends[2] = {{0, 0}, {0, 0}};
            const CpGeomShape line = group_of(outline.shape, k, ends);
            good = cp_measure_add_shape(to, &line);
        }
    }
    return good;
}

bool cp_iso_nearest(CpMeasure *m, CpIsoGap *nearest)
{
    const CpMeasureCounted *kept = &m->counted[0];
    const CpIsoRange all = {1U, 0U, m->counted[1].list.shape_count};
    bool good = true;
    m->blocks.count = 0U;
    cp_iso_group(m, 0U);
    cp_iso_group(m, 1U);
    for (uint32_t i = 0U; good && i < kept->list.shape_count; ++i) {
        const CpIsoOutline one = {&kept->shapes[i], kept->boxes[i], m->blocks.first[0][i]};
        const int64_t before = nearest->gap.distance;
        good = cp_iso_nearest_in(m, &one, all, nearest);
        nearest->one = nearest->gap.distance < before ? i : nearest->one;
    }
    if (!good) {
        cp_measure_geom_failed(m, CP_GEOM_BAD_INPUT);
    }
    return good;
}
