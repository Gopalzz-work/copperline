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

void cp_measure_reach_start(CpMeasure *m, int64_t near)
{
    const CpMeasureReach none = {.set = false, .near = near};
    m->reach = none;
    for (uint32_t i = 0U; near >= 0 && i < m->object_count; ++i) {
        const CpMeasureObject *object = &m->objects[i];
        if (!object->found || object->object->role == CP_OBL_ROLE_REFERENCE) {
            continue; /* The ground net is the copper that this file limits. */
        }
        if (object->object->kind == CP_OBL_OBJECT_NET) {
            add_net(m, object->net);
        } else {
            add_object(m, object->ref);
        }
    }
    if (m->reach.set) {
        m->reach.box = cp_measure_larger_box(m->reach.box, near);
    }
}

/* The complete net belongs to the obligation, and it is not its ground net. */
static bool is_own(const CpMeasure *m, uint32_t net)
{
    bool own = false;
    bool ground = false;
    for (uint32_t i = 0U; i < m->object_count; ++i) {
        const CpMeasureObject *object = &m->objects[i];
        const bool same = (bool)(object->found && net != CP_BOARD_NONE && object->net == net);
        const bool reference = (bool)(object->object->role == CP_OBL_ROLE_REFERENCE);
        /* A pin is only an end of a way. */
        own = (bool)(own || (same && !reference && object->object->kind == CP_OBL_OBJECT_NET));
        ground = (bool)(ground || (same && reference));
    }
    return (bool)(own && !ground);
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
