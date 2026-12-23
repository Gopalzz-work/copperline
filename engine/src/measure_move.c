#include "measure_work.h"
#include <math.h>

/* A free place for a part, near something or away from something. */

enum {
    STEP = 250000, /* The smallest step of the grid. */
    STEPS = 24     /* The largest number of steps to each side. */
};

/* ---- A part at a new place ------------------------------------------------------- */

/* The step of the search. at is the position of the part that the shapes of
 * CpMeasure.moved and the area have now. */
typedef struct {
    uint32_t part;
    uint32_t own; /* The first shapes are those of the pad that must come near. */
    CpBoardPoint at;
    CpBoardBox box; /* Of these shapes. */
    CpBoardBox target;
    bool has_area;
    CpMeasureArea area;
    int64_t best;
    CpBoardPoint found;
} Move;

static bool read_pad(CpMeasure *m, uint32_t pad)
{
    CpMeasureMoved *moved = &m->moved;
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    const uint32_t first = moved->list.shape_count;
    if (!cp_measure_all_shapes(m, ref, &moved->list)) {
        return false;
    }
    for (uint32_t i = first; i < moved->list.shape_count; ++i) {
        moved->pads[i] = pad;
        moved->layers[i] = m->index->pads[pad].layers;
    }
    return true;
}

bool cp_measure_list_box(const CpGeomShape *shapes, uint32_t count, CpBoardBox *box)
{
    for (uint32_t i = 0U; i < count; ++i) {
        CpBoardBox next = {{0, 0}, {0, 0}};
        if (cp_geom_box(&shapes[i], &next) != CP_GEOM_OK) {
            return false;
        }
        box->min.x = i == 0U || next.min.x < box->min.x ? next.min.x : box->min.x;
        box->min.y = i == 0U || next.min.y < box->min.y ? next.min.y : box->min.y;
        box->max.x = i == 0U || next.max.x > box->max.x ? next.max.x : box->max.x;
        box->max.y = i == 0U || next.max.y > box->max.y ? next.max.y : box->max.y;
    }
    return (bool)(count > 0U);
}

/* Read the pads of the part, with the pad that must come near first. */
static bool read_part(CpMeasure *m, uint32_t mover, Move *move)
{
    const CpBoardFootprint *part = &m->index->footprints[move->part];
    const CpGeomShapes list = {
        .shapes = m->moved.shapes, .shape_capacity = (uint32_t)CP_MEASURE_MOVED,
        .points = m->moved.points, .point_capacity = (uint32_t)CP_MEASURE_MOVED_POINTS};
    m->moved.list = list;
    if (!read_pad(m, mover)) {
        return false;
    }
    move->own = m->moved.list.shape_count;
    for (uint32_t i = 0U; i < part->pad_count; ++i) {
        if (part->first_pad + i != mover && !read_pad(m, part->first_pad + i)) {
            return false;
        }
    }
    cp_geom_shapes_clear(&m->others);
    move->has_area = cp_measure_body(m, move->part, &move->area);
    move->at = part->position;
    return cp_measure_list_box(m->moved.shapes, move->own, &move->box);
}

static CpBoardBox moved_box(CpBoardBox box, CpBoardPoint by)
{
    const CpBoardBox result = {cp_measure_moved(box.min, by), cp_measure_moved(box.max, by)};
    return result;
}

static void move_to(CpMeasure *m, Move *move, CpBoardPoint at)
{
    const CpBoardPoint by = cp_measure_apart(move->at, at);
    for (uint32_t i = 0U; i < m->moved.list.point_count; ++i) {
        m->moved.points[i] = cp_measure_moved(m->moved.points[i], by);
    }
    for (uint32_t i = 0U; i < 4U; ++i) {
        move->area.corners[i] = cp_measure_moved(move->area.corners[i], by);
    }
    move->box = moved_box(move->box, by);
    move->at = at;
}

static bool is_free(const CpMeasure *m, const Move *move)
{
    for (uint32_t i = 0U; i < m->moved.list.shape_count; ++i) {
        const CpMeasureNew copper = {
            &m->moved.shapes[i], m->moved.layers[i], m->index->pads[m->moved.pads[i]].net,
            (unsigned)CP_BOARD_KEEPOUT_PADS};
        if (!cp_measure_room_copper(m, &copper)) {
            return false;
        }
    }
    return (bool)(!move->has_area || cp_measure_room_part(m, &move->area));
}

/* ---- The grid of places --------------------------------------------------------- */

static int32_t middle(int32_t low, int32_t high)
{
    return (int32_t)(((int64_t)low + high) / 2);
}

static int32_t on_grid(int64_t value, int64_t step)
{
    const int64_t half = value < 0 ? -step / 2 : step / 2;
    return (int32_t)((value + half) / step * step);
}

/* The largest distance from the middle of the pad to a side of the box. */
static int64_t farthest(CpBoardBox box, CpBoardPoint from)
{
    const int64_t sides[4] = {
        (int64_t)from.x - box.min.x, (int64_t)box.max.x - from.x, (int64_t)from.y - box.min.y,
        (int64_t)box.max.y - from.y};
    int64_t most = 0;
    for (uint32_t i = 0U; i < 4U; ++i) {
        most = sides[i] > most ? sides[i] : most;
    }
    return most;
}

static CpBoardPoint middle_of(CpBoardBox box)
{
    const CpBoardPoint result = {middle(box.min.x, box.max.x), middle(box.min.y, box.max.y)};
    return result;
}

/* The grid around the target: 2 * count + 1 steps in both directions. */
typedef struct {
    CpBoardPoint start;
    int32_t step;
    int32_t count;
} Grid;

static Grid make_grid(const Move *move, int64_t most)
{
    const CpBoardPoint to = middle_of(move->target);
    const CpBoardPoint from = middle_of(move->box);
    const int64_t reach = most + farthest(move->target, to) + farthest(move->box, from);
    const CpBoardPoint start = cp_measure_moved(move->at, cp_measure_apart(from, to));
    int64_t step = (int64_t)STEP;
    while (reach / step >= (int64_t)STEPS) {
        step *= 2;
    }
    const Grid grid = {{on_grid(start.x, step), on_grid(start.y, step)}, (int32_t)step,
                       (int32_t)(reach / step + 1)};
    return grid;
}

/* Read what the part can touch at one of these places. */
static bool read_room(CpMeasure *m, const Move *move, Grid grid)
{
    enum { MORE = 1000000 };
    const CpBoardRef ref = {CP_BOARD_KIND_FOOTPRINT, move->part};
    CpBoardFacts facts;
    if (!cp_board_facts(m->index, ref, &facts)) {
        return false;
    }
    const int64_t reach = (int64_t)grid.count * grid.step
        + farthest(facts.box, middle_of(move->box)) + (int64_t)MORE;
    const int32_t more = (int32_t)(reach < INT32_MAX ? reach : INT32_MAX);
    const CpBoardPoint up = {more, more};
    const CpBoardPoint down = {-more, -more};
    const CpBoardPoint at = middle_of(move->target);
    const CpBoardBox box = {cp_measure_moved(at, down), cp_measure_moved(at, up)};
    return cp_measure_room_read(m, box, move->part);
}

/* Give the place that was found as an edit. */
static bool add_edit(CpMeasure *m, const Move *move)
{
    if (m->fix.count >= (uint32_t)CP_MEASURE_EDITS) {
        return false;
    }
    CpMeasureEdit *edit = &m->fix.edits[m->fix.count];
    cp_measure_zero(edit, sizeof *edit);
    edit->kind = CP_MEASURE_EDIT_MOVE;
    edit->at = move->found;
    (void)cp_board_text_copy(m->index, m->index->footprints[move->part].source.uuid, edit->uuid,
                             sizeof edit->uuid);
    m->fix.count++;
    return true;
}

static bool can_move(const CpMeasure *m, uint32_t part)
{
    return (bool)(part != CP_BOARD_NONE && !m->index->footprints[part].locked
                  && m->index->footprints[part].pad_count > 0U);
}

/* ---- Near one pad --------------------------------------------------------------- */

/* Compare one place with the best one. */
static void try_place(CpMeasure *m, Move *move, CpBoardPoint at)
{
    CpGeomGap gap = {0, {0, 0}, {0, 0}};
    CpGeomShapes own = m->moved.list;
    bool found = false;
    const CpBoardBox box = moved_box(move->box, cp_measure_apart(move->at, at));
    if (cp_measure_box_gap(box, move->target) >= (double)move->best) {
        return;
    }
    move_to(m, move, at);
    own.shape_count = move->own;
    if (cp_measure_list_gap(m, &own, &m->shapes, &gap, &found) && found
        && gap.distance < move->best && is_free(m, move)) {
        move->best = gap.distance;
        move->found = at;
    }
}

bool cp_measure_fix_move(CpMeasure *m, uint32_t mover, CpBoardRef target, int64_t most,
                         int64_t *moved)
{
    CpBoardFacts facts;
    Move move = {.part = m->index->pads[mover].footprint, .best = most + 1};
    if (!can_move(m, move.part) || !cp_board_facts(m->index, target, &facts)
        || !read_part(m, mover, &move)) {
        return false;
    }
    move.target = facts.box;
    cp_geom_shapes_clear(&m->shapes);
    const Grid grid = make_grid(&move, most);
    if (!cp_measure_all_shapes(m, target, &m->shapes) || !read_room(m, &move, grid)) {
        return false;
    }
    for (int32_t y = -grid.count; y <= grid.count; ++y) {
        for (int32_t x = -grid.count; x <= grid.count; ++x) {
            const CpBoardPoint by = {x * grid.step, y * grid.step};
            try_place(m, &move, cp_measure_moved(grid.start, by));
        }
    }
    if (move.best > most || !add_edit(m, &move)) {
        return false;
    }
    *moved = move.best;
    return true;
}

/* ---- Near the targets of all pads ----------------------------------------------- */

/* The distance from one pad to its nearest target. */
static bool target_gap(CpMeasure *m, const CpMeasurePull *pull, uint32_t i, int64_t *distance)
{
    CpGeomShapes targets = m->shapes;
    CpGeomGap gap = {0, {0, 0}, {0, 0}};
    bool found = false;
    bool good = true;
    targets.shapes = &m->shapes.shapes[pull->first[i]];
    targets.shape_count = pull->first[i + 1U] - pull->first[i];
    for (uint32_t k = 0U; good && k < m->moved.list.shape_count; ++k) {
        CpGeomShapes own = m->moved.list;
        own.shapes = &m->moved.shapes[k];
        own.shape_count = 1U;
        good = (bool)(m->moved.pads[k] != pull->pads[i]
                      || cp_measure_list_gap(m, &own, &targets, &gap, &found));
    }
    *distance = gap.distance;
    return (bool)(good && found);
}

/* The largest distance from a pad to its nearest target. */
static bool pull_gap(CpMeasure *m, const CpMeasurePull *pull, int64_t *distance)
{
    int64_t largest = 0;
    for (uint32_t i = 0U; i < pull->count; ++i) {
        int64_t next = 0;
        if (!target_gap(m, pull, i, &next)) {
            return false;
        }
        largest = next > largest ? next : largest;
    }
    *distance = largest;
    return true;
}

static void try_pull(CpMeasure *m, Move *move, const CpMeasurePull *pull, CpBoardPoint at)
{
    int64_t distance = 0;
    const CpBoardBox box = moved_box(move->box, cp_measure_apart(move->at, at));
    if (cp_measure_box_gap(box, move->target) >= (double)move->best) {
        return;
    }
    move_to(m, move, at);
    if (pull_gap(m, pull, &distance) && distance < move->best && is_free(m, move)) {
        move->best = distance;
        move->found = at;
    }
}

bool cp_measure_fix_pull(CpMeasure *m, const CpMeasurePull *pull, int64_t *moved)
{
    if (pull->count == 0U || !can_move(m, m->index->pads[pull->pads[0]].footprint)) {
        return false;
    }
    Move move = {.part = m->index->pads[pull->pads[0]].footprint, .best = pull->most + 1};
    if (!read_part(m, pull->pads[0], &move)
        || !cp_measure_list_box(m->moved.shapes, m->moved.list.shape_count, &move.box)
        || !cp_measure_list_box(m->shapes.shapes, pull->first[pull->count], &move.target)) {
        return false;
    }
    const Grid grid = make_grid(&move, pull->most);
    if (!read_room(m, &move, grid)) {
        return false;
    }
    for (int32_t y = -grid.count; y <= grid.count; ++y) {
        for (int32_t x = -grid.count; x <= grid.count; ++x) {
            const CpBoardPoint by = {x * grid.step, y * grid.step};
            try_pull(m, &move, pull, cp_measure_moved(grid.start, by));
        }
    }
    if (move.best > pull->most || !add_edit(m, &move)) {
        return false;
    }
    *moved = move.best;
    return true;
}

/* ---- Away from the edge or from other shapes ------------------------------------ */

/* The smallest distance from the pads to what they must stay away from. */
static bool push_gap(CpMeasure *m, bool edge, int64_t *distance)
{
    CpGeomGap gap = {0, {0, 0}, {0, 0}};
    bool found = false;
    if (!edge) {
        const bool good = cp_measure_list_gap(m, &m->moved.list, &m->shapes, &gap, &found);
        *distance = gap.distance;
        return (bool)(good && found);
    }
    for (uint32_t i = 0U; i < m->moved.list.shape_count; ++i) {
        CpGeomGap next = {0, {0, 0}, {0, 0}};
        uint32_t line = 0U;
        if (!cp_measure_outline_distance(&m->outline, &m->moved.shapes[i], &next, &line)) {
            return false;
        }
        *distance = !found || next.distance < *distance ? next.distance : *distance;
        found = true;
    }
    return found;
}

/* Look at a place that is by away from the old one. The best place has the shortest way. */
static void try_push(CpMeasure *m, Move *move, const CpMeasurePush *push, CpBoardPoint by,
                     int64_t *moved)
{
    const CpBoardPoint at = cp_measure_moved(m->index->footprints[move->part].position, by);
    const int64_t way = (int64_t)by.x * by.x + (int64_t)by.y * by.y;
    int64_t distance = 0;
    if (way >= move->best) {
        return;
    }
    move_to(m, move, at);
    if (push_gap(m, push->edge, &distance) && distance >= push->least && is_free(m, move)) {
        *moved = distance;
        move->found = at;
        move->best = way;
    }
}

static Grid push_grid(const Move *move, int64_t least)
{
    const int64_t reach = least + farthest(move->box, middle_of(move->box));
    int64_t step = (int64_t)STEP;
    while (reach / step >= (int64_t)STEPS) {
        step *= 2;
    }
    const Grid grid = {move->at, (int32_t)step, (int32_t)(reach / step + 1)};
    return grid;
}

bool cp_measure_fix_push(CpMeasure *m, const CpMeasurePush *push, int64_t *moved)
{
    if (!can_move(m, push->part)) {
        return false;
    }
    Move move = {.part = push->part, .best = INT64_MAX};
    if (!read_part(m, m->index->footprints[push->part].first_pad, &move)
        || !cp_measure_list_box(m->moved.shapes, m->moved.list.shape_count, &move.box)) {
        return false;
    }
    move.target = move.box;
    const Grid grid = push_grid(&move, push->least);
    if (!read_room(m, &move, grid)) {
        return false;
    }
    for (int32_t y = -grid.count; y <= grid.count; ++y) {
        for (int32_t x = -grid.count; x <= grid.count; ++x) {
            const CpBoardPoint by = {x * grid.step, y * grid.step};
            try_push(m, &move, push, by, moved);
        }
    }
    return (bool)(move.best < INT64_MAX && add_edit(m, &move));
}

/* ---- One of many places --------------------------------------------------------- */

bool cp_measure_fix_put(CpMeasure *m, const CpMeasurePut *put, uint32_t *used)
{
    if (put->count == 0U || !can_move(m, put->part)) {
        return false;
    }
    Move move = {.part = put->part, .best = INT64_MAX};
    if (!read_part(m, m->index->footprints[put->part].first_pad, &move)
        || !cp_measure_list_box(m->moved.shapes, m->moved.list.shape_count, &move.box)) {
        return false;
    }
    const CpBoardPoint own = move.at;
    const CpBoardPoint first = put->places[0];
    move.target = moved_box(move.box, cp_measure_apart(own, first));
    for (uint32_t i = 1U; i < put->count; ++i) {
        const CpBoardBox next = moved_box(move.box, cp_measure_apart(own, put->places[i]));
        const CpBoardPoint low = {next.min.x < move.target.min.x ? next.min.x : move.target.min.x,
                                  next.min.y < move.target.min.y ? next.min.y : move.target.min.y};
        const CpBoardPoint high = {next.max.x > move.target.max.x ? next.max.x : move.target.max.x,
                                   next.max.y > move.target.max.y ? next.max.y : move.target.max.y};
        const CpBoardBox both = {low, high};
        move.target = both;
    }
    const Grid grid = {move.at, 1, (int32_t)farthest(move.target, middle_of(move.target))};
    if (!read_room(m, &move, grid)) {
        return false;
    }
    for (uint32_t i = 0U; i < put->count; ++i) {
        move_to(m, &move, put->places[i]);
        if (is_free(m, &move)) {
            move.found = put->places[i];
            *used = i;
            return add_edit(m, &move);
        }
    }
    return false;
}
