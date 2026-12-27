#include "measure_work.h"

/* The area in which the copper of a ground net or of a plane can change the value.
 *
 * Many rules look at the plane beneath a trace or a part, but they read the copper of the complete net. A
 * counterbore or a zone without a fill on the other side of the board has no effect on them. So such an
 * object counts only near the objects of the obligation. The copper of the subject itself always counts. */

static void add_box(CpMeasureReach *reach, CpBoardBox box)
{
    if (!reach->set) {
        reach->box = box;
        reach->set = true;
        return;
    }
    reach->box.min.x = box.min.x < reach->box.min.x ? box.min.x : reach->box.min.x;
    reach->box.min.y = box.min.y < reach->box.min.y ? box.min.y : reach->box.min.y;
    reach->box.max.x = box.max.x > reach->box.max.x ? box.max.x : reach->box.max.x;
    reach->box.max.y = box.max.y > reach->box.max.y ? box.max.y : reach->box.max.y;
}

static void add_object(CpMeasure *m, CpBoardRef ref)
{
    CpBoardFacts facts;
    if (cp_board_facts(m->index, ref, &facts)) {
        add_box(&m->reach, facts.box);
    }
}

static void add_net(CpMeasure *m, uint32_t net)
{
    const CpBoardNet *record = &m->index->nets[net];
    for (uint32_t i = 0U; i < record->item_count; ++i) {
        add_object(m, m->index->net_items[record->first_item + i]);
    }
}

/* A pin of a trace is the complete trace: the same copper gives the same area for each kind of a subject. A pin of
 * a part is the complete part: a rule can measure at another pad of it, and a part and its only pin that counts
 * then give the same result. */
static void add_named(CpMeasure *m, const CpMeasureObject *object)
{
    const CpOblRole role = object->object->role;
    const bool measured = (bool)(role == CP_OBL_ROLE_SUBJECT || role == CP_OBL_ROLE_AWAY_FROM);
    if (object->object->kind == CP_OBL_OBJECT_NET
        || (m->reach.nets && measured && object->net != CP_BOARD_NONE)) {
        add_net(m, object->net);
        return;
    }
    add_object(m, object->ref);
    if (object->part != CP_BOARD_NONE) {
        add_object(m, (CpBoardRef){CP_BOARD_KIND_FOOTPRINT, object->part});
    }
}

void cp_measure_reach_start(CpMeasure *m, const CpMeasureReach *start)
{
    m->reach = *start;
    m->reach.set = false;
    for (uint32_t i = 0U; start->near >= 0 && i < m->object_count; ++i) {
        const CpMeasureObject *object = &m->objects[i];
        /* The ground net is the copper that this file limits. */
        if (object->found && object->object->role != CP_OBL_ROLE_REFERENCE) {
            add_named(m, object);
        }
    }
    if (m->reach.set) {
        m->reach.named = m->reach.box;
        m->reach.box = cp_measure_larger_box(m->reach.box, start->near);
    }
}

/* The rule measures all copper of this net, and it is not the ground net of the obligation. */
static bool is_own(const CpMeasure *m, uint32_t net)
{
    bool own = false;
    bool ground = false;
    for (uint32_t i = 0U; i < m->object_count; ++i) {
        const CpMeasureObject *object = &m->objects[i];
        const bool same = (bool)(object->found && net != CP_BOARD_NONE && object->net == net);
        const bool reference = (bool)(object->object->role == CP_OBL_ROLE_REFERENCE);
        /* For the other rules, a pin is only an end of a way. */
        own = (bool)(own || (same && !reference
                             && (m->reach.nets || object->object->kind == CP_OBL_OBJECT_NET)));
        ground = (bool)(ground || (same && reference));
    }
    return (bool)(own && !ground);
}

bool cp_measure_reach_owns(const CpMeasure *m, uint32_t net)
{
    return is_own(m, net);
}

void cp_measure_reach_to(CpMeasure *m, int64_t distance)
{
    m->reach.set = (bool)(m->reach.set && distance <= m->reach.near);
}

bool cp_measure_in_reach(const CpMeasure *m, const CpMeasureStrange *strange)
{
    return (bool)(!m->reach.set || is_own(m, strange->net)
                  || cp_measure_boxes_touch(strange->box, m->reach.box));
}

bool cp_measure_net_in_reach(const CpMeasure *m, uint32_t net, CpBoardLayerSet layers)
{
    bool found = (bool)(!m->reach.set || m->stranges.full != 0U);
    for (uint32_t i = 0U; !found && i < m->stranges.count; ++i) {
        const CpMeasureStrange *strange = &m->stranges.list[i];
        found = (bool)(strange->net == net && cp_board_layer_overlap(strange->layers, layers)
                       && cp_measure_in_reach(m, strange));
    }
    return found;
}
