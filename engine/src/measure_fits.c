#include "measure_work.h"

/* The check of a complete fix.
 *
 * Each rule searches its edits itself, and it looks for free places. This check comes after the
 * search of every rule, so no rule can forget it: the new copper of each edit is compared with
 * the board after all edits, and with the new copper of the other edits. */

/* All copper of the pad is at the place of this other pad of the board. */
static bool is_place(const CpMeasure *m, const CpBoardPad *pad, CpBoardPoint by,
                     const CpBoardPad *other)
{
    const CpBoardPoint low = cp_measure_moved(pad->box.min, by);
    const CpBoardPoint high = cp_measure_moved(pad->box.max, by);
    bool same = (bool)(pad->net == other->net && pad->type == other->type
                       && pad->drill.x == other->drill.x && pad->drill.y == other->drill.y
                       && low.x == other->box.min.x && low.y == other->box.min.y
                       && high.x == other->box.max.x && high.y == other->box.max.y);
    for (uint32_t i = 0U; same && i < m->index->copper_count; ++i) {
        same = cp_board_layer_has(pad->layers, (CpBoardLayer)i)
            == cp_board_layer_has(other->layers, (CpBoardLayer)i);
    }
    return same;
}

/* The part has copper that is no pad. */
static bool has_drawing(const CpMeasure *m, const CpBoardFootprint *part)
{
    const CpBoardLayer layers = (CpBoardLayer)m->index->copper_count;
    bool found = (bool)(part->zone_count > 0U);
    for (uint32_t i = 0U; !found && i < part->shape_count; ++i) {
        found = (bool)(m->index->shapes[part->first_shape + i].layer < layers);
    }
    for (uint32_t i = 0U; !found && i < part->label_count; ++i) {
        const CpBoardLabel *label = &m->index->labels[part->first_label + i];
        found = (bool)(label->layer < layers && !label->hidden);
    }
    return found;
}

/* The part goes to the place of another part that also moves, and its pads are at the same places
 * as those of the other part. So this is no new copper. */
static bool is_exchange(const CpMeasure *m, uint32_t edit, const CpBoardFootprint *part)
{
    const CpBoardPoint by = cp_measure_apart(part->position, m->fix.edits[edit].at);
    bool found = false;
    if (has_drawing(m, part)) {
        return false;
    }
    for (uint32_t i = 0U; !found && i < m->fix.count; ++i) {
        CpBoardRef ref;
        if (i == edit || !cp_measure_edit_object(m, &m->fix.edits[i], &ref)
            || ref.kind != CP_BOARD_KIND_FOOTPRINT) {
            continue;
        }
        const CpBoardFootprint *other = &m->index->footprints[ref.index];
        found = (bool)(other->pad_count == part->pad_count && other->bottom == part->bottom);
        for (uint32_t k = 0U; found && k < part->pad_count; ++k) {
            found = is_place(m, &m->index->pads[part->first_pad + k], by,
                             &m->index->pads[other->first_pad + k]);
        }
    }
    return found;
}

/* The edit is possible, and is_new is true if it brings copper to a place without copper of the
 * net. */
static bool look_at_edit(const CpMeasure *m, uint32_t edit, CpBoardRef *ref, bool *is_new)
{
    const CpMeasureEdit *change = &m->fix.edits[edit];
    if (!cp_measure_edit_object(m, change, ref)) {
        return false;
    }
    *is_new = (bool)(change->kind != CP_MEASURE_EDIT_DELETE);
    if (ref->kind == CP_BOARD_KIND_TRACK) {
        const CpBoardSegment *track = &m->index->tracks[ref->index];
        *is_new = (bool)(*is_new && change->width > track->width);
        return (bool)!track->locked;
    }
    if (ref->kind == CP_BOARD_KIND_VIA) {
        return (bool)!m->index->vias[ref->index].locked;
    }
    if (ref->kind == CP_BOARD_KIND_FOOTPRINT) {
        const CpBoardFootprint *part = &m->index->footprints[ref->index];
        *is_new = (bool)!is_exchange(m, edit, part);
        return (bool)!part->locked;
    }
    return (bool)(ref->kind == CP_BOARD_KIND_NONE);
}

static unsigned keepout_of(const CpMeasureEdit *edit, CpBoardRef ref)
{
    if (edit->kind == CP_MEASURE_EDIT_VIA || ref.kind == CP_BOARD_KIND_VIA) {
        return (unsigned)CP_BOARD_KEEPOUT_VIAS;
    }
    return ref.kind == CP_BOARD_KIND_FOOTPRINT ? (unsigned)CP_BOARD_KEEPOUT_PADS
                                               : (unsigned)CP_BOARD_KEEPOUT_TRACKS;
}

/* The piece is one of an edit, and comes after the objects in the room. */
static bool is_free(const CpMeasure *m, const CpMeasureObstacle *piece, unsigned keepout)
{
    const CpGeomShape *shape = &m->others.shapes[piece->shape];
    if (piece->part && piece->hole) {
        return cp_measure_room_hole(m, shape);
    }
    if (piece->part) {
        const CpMeasureArea area = {.shape = *shape,
                                    .bottom = (bool)!cp_board_layer_has(piece->layers, 0U)};
        return cp_measure_room_part(m, &area);
    }
    const CpMeasureNew copper = {shape, piece->layers, piece->net, keepout};
    return cp_measure_room_copper(m, &copper);
}

/* Compare the new copper of an edit with the board and with the edits of the room. The box of the
 * room has no value yet. */
static bool fits(CpMeasure *m, uint32_t edit, CpMeasureRoom room)
{
    enum { MORE = 1000000 };
    CpBoardRef ref;
    if (!cp_measure_edit_object(m, &m->fix.edits[edit], &ref)) {
        return false;
    }
    const unsigned keepout = keepout_of(&m->fix.edits[edit], ref);
    cp_geom_shapes_clear(&m->others);
    m->room_count = 0U;
    if (!cp_measure_room_edit(m, edit) || m->room_count == 0U) {
        return false;
    }
    CpBoardBox box = m->room[0].box;
    for (uint32_t i = 1U; i < m->room_count; ++i) {
        const CpBoardBox next = m->room[i].box;
        box.min.x = next.min.x < box.min.x ? next.min.x : box.min.x;
        box.min.y = next.min.y < box.min.y ? next.min.y : box.min.y;
        box.max.x = next.max.x > box.max.x ? next.max.x : box.max.x;
        box.max.y = next.max.y > box.max.y ? next.max.y : box.max.y;
    }
    room.box = cp_measure_larger_box(box, (int64_t)MORE);
    if (!cp_measure_room_edits(m, &room)) {
        return false;
    }
    const uint32_t first = m->room_count;
    bool good = cp_measure_room_edit(m, edit);
    const uint32_t last = m->room_count;
    m->room_count = first;
    for (uint32_t i = first; good && i < last; ++i) {
        good = is_free(m, &m->room[i], keepout);
    }
    return good;
}

/* Copper that was at its place before can be nearer than new copper: the project permits it. So
 * two edits are only compared if one of them brings new copper. */
bool cp_measure_fix_fits(CpMeasure *m)
{
    uint32_t old = 0U;
    bool good = true;
    for (uint32_t i = 0U; good && i < m->fix.count; ++i) {
        CpBoardRef ref;
        bool is_new = false;
        good = look_at_edit(m, i, &ref, &is_new);
        old |= is_new ? 0U : 1U << i;
    }
    for (uint32_t i = 0U; good && i < m->fix.count; ++i) {
        const CpMeasureRoom room = {{{0, 0}, {0, 0}}, CP_BOARD_NONE, old | ((1U << i) - 1U)};
        good = (bool)((old & (1U << i)) != 0U || fits(m, i, room));
    }
    return good;
}
