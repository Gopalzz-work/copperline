#include "measure_mechanics.h"
#include "geom_math.h"
#include "text.h"

/* Marks for the polarity of a part.
 *
 * A part that fits in more than one direction needs a mark: a drawing of the part on the silk
 * screen that shows its direction, a text such as "+" or "K", or one square pad between round
 * ones. The drawing shows the direction if it is different after each rotation that puts the
 * pads on pads again. */

enum {
    SUBJECT = 1 << CP_OBL_ROLE_SUBJECT,
    TOLERANCE = 150000,  /* A mark is visible if it is at least this far from other lines. */
    STEP = 100000,       /* The distance between the positions on a line of the silk screen. */
    STEPS_MAX = 4096,
    NEAR = 2000000,      /* A drawing of the board in this distance is possibly the mark. */
    NAMES_MAX = 4        /* Parts in the note. The places have more. */
};

typedef struct {
    double x;
    double y;
} Vector;

/* One subject. The lines of its silk screen are in CpMeasure.shapes. */
typedef struct {
    uint32_t part;
    CpBoardLayer silk;
    CpBoardLayer copper;
    Vector middle;
    CpBoardBox box;
} Mark;

/* ---- The pads ------------------------------------------------------------------------ */

static Vector pad_middle(const CpBoardPad *pad)
{
    const Vector middle = {0.5 * ((double)pad->box.min.x + (double)pad->box.max.x),
                           0.5 * ((double)pad->box.min.y + (double)pad->box.max.y)};
    return middle;
}

/* The point after this number of quarter turns around the middle of the part. */
static Vector turned(const Mark *mark, Vector at, uint32_t quarters)
{
    Vector way = {at.x - mark->middle.x, at.y - mark->middle.y};
    for (uint32_t i = 0U; i < quarters; ++i) {
        const Vector next = {-way.y, way.x};
        way = next;
    }
    const Vector result = {mark->middle.x + way.x, mark->middle.y + way.y};
    return result;
}

static double box_area(CpBoardBox box)
{
    return ((double)box.max.x - (double)box.min.x) * ((double)box.max.y - (double)box.min.y);
}

/* Find the pad below the turned pad. It must not be much smaller or larger. */
static const CpBoardPad *pad_below(const CpMeasure *m, const Mark *mark, const CpBoardPad *pad,
                                   uint32_t quarters)
{
    const CpBoardFootprint *part = &m->index->footprints[mark->part];
    const Vector at = turned(mark, pad_middle(pad), quarters);
    const double area = box_area(pad->box);
    for (uint32_t i = 0U; i < part->pad_count; ++i) {
        const CpBoardPad *other = &m->index->pads[part->first_pad + i];
        const double size = box_area(other->box);
        if (at.x >= (double)other->box.min.x && at.x <= (double)other->box.max.x
            && at.y >= (double)other->box.min.y && at.y <= (double)other->box.max.y
            && size <= 2.0 * area && area <= 2.0 * size) {
            return other;
        }
    }
    return NULL;
}

static bool is_round(const CpMeasure *m, const CpBoardPad *pad)
{
    const CpBoardCopper *copper = &m->index->copper[pad->first_copper];
    return (bool)(pad->copper_count > 0U && (copper->outline == CP_BOARD_OUTLINE_CIRCLE
                                             || copper->outline == CP_BOARD_OUTLINE_OVAL));
}

/* A square pad is at the place of a round one after the rotation. */
static bool pads_show(const CpMeasure *m, const Mark *mark, uint32_t quarters)
{
    const CpBoardFootprint *part = &m->index->footprints[mark->part];
    bool differs = false;
    for (uint32_t i = 0U; !differs && i < part->pad_count; ++i) {
        const CpBoardPad *pad = &m->index->pads[part->first_pad + i];
        const CpBoardPad *below = pad_below(m, mark, pad, quarters);
        differs = (bool)(below != NULL && is_round(m, pad) != is_round(m, below));
    }
    return differs;
}

/* The part also fits on its pads after this rotation. */
static bool fits(const CpMeasure *m, const Mark *mark, uint32_t quarters)
{
    const CpBoardFootprint *part = &m->index->footprints[mark->part];
    bool good = true;
    for (uint32_t i = 0U; good && i < part->pad_count; ++i) {
        good = (bool)(pad_below(m, mark, &m->index->pads[part->first_pad + i], quarters)
                      != NULL);
    }
    return good;
}

/* ---- The silk screen ----------------------------------------------------------------- */

/* The point has a line of the part in the tolerance. */
static bool is_drawn(const CpMeasure *m, Vector at)
{
    const CpBoardPoint point = {(int32_t)cp_geom_round(at.x), (int32_t)cp_geom_round(at.y)};
    const CpGeomShape dot = {&point, 1U, 0, false};
    const CpBoardBox around = cp_measure_larger_box((CpBoardBox){point, point}, TOLERANCE);
    bool found = false;
    for (uint32_t i = 0U; !found && i < m->shapes.shape_count; ++i) {
        const CpGeomShape *line = &m->shapes.shapes[i];
        CpBoardBox box = {{0, 0}, {0, 0}};
        CpGeomGap gap = {0, {0, 0}, {0, 0}};
        found = (bool)(cp_geom_box(line, &box) == CP_GEOM_OK && box.min.x <= around.max.x
                       && around.min.x <= box.max.x && box.min.y <= around.max.y
                       && around.min.y <= box.max.y
                       && cp_geom_distance(&dot, line, &gap) == CP_GEOM_OK
                       && gap.distance <= (int64_t)TOLERANCE);
    }
    return found;
}

/* A position of this side is at a place without a line after the rotation. */
static bool side_differs(const CpMeasure *m, const Mark *mark, CpGeomSide side, uint32_t quarters)
{
    const double length = cp_geom_span(side);
    const double wanted = length / (double)STEP + 1.0;
    const uint32_t steps = wanted < (double)STEPS_MAX ? (uint32_t)wanted : (uint32_t)STEPS_MAX;
    bool drawn = true;
    for (uint32_t i = 0U; drawn && i <= steps; ++i) {
        const CpBoardPoint point = cp_geom_at(side, (double)i / (double)steps);
        const Vector at = {(double)point.x, (double)point.y};
        drawn = is_drawn(m, turned(mark, at, quarters));
    }
    return (bool)!drawn;
}

/* The drawing of the part shows the rotation. */
static bool shows(const CpMeasure *m, const Mark *mark, uint32_t quarters)
{
    bool differs = false;
    for (uint32_t i = 0U; !differs && i < m->shapes.shape_count; ++i) {
        const CpGeomShape *line = &m->shapes.shapes[i];
        for (uint32_t k = 0U; !differs && k + 1U < line->count; ++k) {
            const CpGeomSide side = {line->points[k], line->points[k + 1U]};
            differs = side_differs(m, mark, side, quarters);
        }
    }
    return differs;
}

/* All lines of the part on its silk screen. */
static bool read_lines(CpMeasure *m, const Mark *mark)
{
    const CpBoardFootprint *part = &m->index->footprints[mark->part];
    CpGeomStatus status = CP_GEOM_OK;
    cp_geom_shapes_clear(&m->shapes);
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < part->shape_count; ++i) {
        const CpBoardShape *shape = &m->index->shapes[part->first_shape + i];
        if (shape->parent.kind == CP_BOARD_KIND_FOOTPRINT && shape->layer == mark->silk
            && mark->silk != (CpBoardLayer)CP_BOARD_NO_LAYER) {
            status = cp_geom_board_line(m->index, part->first_shape + i, &m->shapes);
        }
    }
    return (bool)(status == CP_GEOM_OK);
}

/* ---- Texts and drawings of the board ------------------------------------------------- */

static bool is_near(const Mark *mark, CpBoardBox box)
{
    const CpBoardBox near = cp_measure_larger_box(mark->box, (int64_t)NEAR);
    return (bool)(box.min.x <= near.max.x && near.min.x <= box.max.x && box.min.y <= near.max.y
                  && near.min.y <= box.max.y);
}

static bool is_mark_text(const CpMeasure *m, const CpBoardLabel *label)
{
    static const char *const words[] = {"+", "-", "K", "A", "1"};
    bool found = false;
    for (size_t i = 0U; i < sizeof words / sizeof words[0]; ++i) {
        found = (bool)(found || cp_board_text_is(m->index, label->text, words[i]));
    }
    return found;
}

static bool is_visible(const Mark *mark, CpBoardLayer layer)
{
    return (bool)(layer != (CpBoardLayer)CP_BOARD_NO_LAYER
                  && (layer == mark->silk || layer == mark->copper));
}

/* A text of the part, but not one of its fields. */
static bool has_text(const CpMeasure *m, const Mark *mark)
{
    const CpBoardFootprint *part = &m->index->footprints[mark->part];
    bool found = false;
    for (uint32_t i = 0U; !found && i < part->label_count; ++i) {
        const CpBoardLabel *label = &m->index->labels[part->first_label + i];
        found = (bool)(label->name.len == 0U && !label->hidden && is_visible(mark, label->layer)
                       && is_mark_text(m, label));
    }
    return found;
}

/* A text, a drawing or a picture of the board is possibly the mark: it belongs to no part. */
static bool has_drawing(const CpMeasure *m, const Mark *mark)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < m->index->counts.shapes; ++i) {
        const CpBoardShape *shape = &m->index->shapes[i];
        found = (bool)(shape->parent.kind == CP_BOARD_KIND_NONE && is_visible(mark, shape->layer)
                       && shape->net == CP_BOARD_NONE && is_near(mark, shape->box));
    }
    for (uint32_t i = 0U; !found && i < m->index->counts.labels; ++i) {
        const CpBoardLabel *label = &m->index->labels[i];
        const CpBoardBox box = {label->position, label->position};
        found = (bool)(label->footprint == CP_BOARD_NONE && is_visible(mark, label->layer)
                       && is_mark_text(m, label) && is_near(mark, box));
    }
    for (uint32_t i = 0U; !found && i < m->index->counts.others; ++i) {
        const CpBoardOther *other = &m->index->others[i];
        found = (bool)(is_visible(mark, other->layer)
                       && (other->footprint == CP_BOARD_NONE || other->footprint == mark->part));
    }
    return found;
}

/* ---- The rule ------------------------------------------------------------------------ */

static Mark start_mark(const CpMeasure *m, uint32_t part)
{
    const CpBoardFootprint *record = &m->index->footprints[part];
    const CpBoardRef ref = {CP_BOARD_KIND_FOOTPRINT, part};
    Mark mark = {.part = part, .middle = {(double)record->position.x, (double)record->position.y},
                 .box = {record->position, record->position}};
    CpBoardFacts facts;
    Vector sum = {0.0, 0.0};
    mark.silk = cp_board_layer_find(m->index, record->bottom ? "B.SilkS" : "F.SilkS");
    mark.copper = record->bottom ? (CpBoardLayer)(m->index->copper_count - 1U) : 0U;
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        const Vector at = pad_middle(&m->index->pads[record->first_pad + i]);
        sum.x += at.x / (double)record->pad_count;
        sum.y += at.y / (double)record->pad_count;
    }
    mark.middle = record->pad_count > 0U ? sum : mark.middle;
    if (cp_board_facts(m->index, ref, &facts) && facts.box.min.x <= facts.box.max.x) {
        mark.box = facts.box;
    }
    return mark;
}

/* Each rotation that fits is visible. */
static bool is_marked(const CpMeasure *m, const Mark *mark)
{
    bool marked = true;
    for (uint32_t quarters = 1U; marked && quarters < 4U; ++quarters) {
        marked = (bool)(!fits(m, mark, quarters) || shows(m, mark, quarters)
                        || pads_show(m, mark, quarters));
    }
    return (bool)(marked || has_text(m, mark));
}

static void say_part(CpMeasure *m, const Mark *mark, bool sure)
{
    const CpBoardRef ref = {CP_BOARD_KIND_FOOTPRINT, mark->part};
    cp_measure_say_object(m, ref);
    cp_measure_say(m, sure ? " has no mark for its polarity."
                           : " has only a drawing of the board near it. Look if it shows the"
                             " polarity.");
}

void cp_mech_polarity(CpMeasure *m)
{
    size_t missing = 0U;
    int said = 0;
    cp_measure_reads(m, (unsigned)CP_MEASURE_READ_ALL);
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        const uint32_t part = m->objects[i].part;
        if (part == CP_BOARD_NONE || !cp_measure_first_of_part(m, (unsigned)SUBJECT, i)) {
            /* A net or a zone has no polarity. */
            cp_measure_skipped(m, part == CP_BOARD_NONE ? 1U : 0U);
            continue;
        }
        const Mark mark = start_mark(m, part);
        const bool read = read_lines(m, &mark);
        const bool marked = (bool)(read && is_marked(m, &mark));
        const bool drawing = (bool)(!marked && (!read || has_drawing(m, &mark)));
        cp_measure_compared_part(m, (unsigned)SUBJECT, (CpBoardRef){CP_BOARD_KIND_FOOTPRINT, part});
        cp_measure_examined(m, drawing ? 0U : 1U);
        cp_measure_skipped(m, drawing ? 1U : 0U);
        if (!marked && said < (int)NAMES_MAX) {
            say_part(m, &mark, (bool)!drawing);
            said++;
        }
        if (!marked && !drawing) {
            const CpMeasurePlace place = {m->index->footprints[part].position, mark.copper,
                                          {CP_BOARD_KIND_FOOTPRINT, part},
                                          {CP_BOARD_KIND_NONE, 0U}};
            cp_measure_place(m, &place);
            missing++;
        }
    }
    cp_measure_count(m, missing);
}
