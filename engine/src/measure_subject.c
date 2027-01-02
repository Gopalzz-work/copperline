#include "measure_work.h"

/* The copper of the subjects. */

enum {
    SUBJECT = 1 << CP_OBL_ROLE_SUBJECT
};

/* ---- The copper of the subjects ----------------------------------------------------- */

static bool has_pads(const CpMeasureObject *object)
{
    return (bool)(object->object->kind == CP_OBL_OBJECT_PART
                  || object->object->kind == CP_OBL_OBJECT_PIN);
}

static bool is_net(const CpMeasureObject *object)
{
    return (bool)(object->object->kind == CP_OBL_OBJECT_NET);
}

/* An earlier subject has the same part or the same net. */
static bool is_repeated(const CpMeasure *m, uint32_t at)
{
    const CpMeasureObject *object = &m->objects[at];
    bool found = false;
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SUBJECT, &i) && i < at; ++i) {
        const CpMeasureObject *other = &m->objects[i];
        found = (bool)(found
            || (has_pads(object) && has_pads(other) && other->part == object->part)
            || (is_net(object) && is_net(other) && other->net == object->net));
    }
    return found;
}

/* The copper with this number of one subject. Return false after the last one. */
static bool copper_of(const CpMeasure *m, const CpMeasureObject *object, uint32_t item,
                      CpBoardRef *ref)
{
    if (has_pads(object)) {
        const CpBoardFootprint *part = &m->index->footprints[object->part];
        ref->kind = CP_BOARD_KIND_PAD;
        ref->index = part->first_pad + item;
        return (bool)(item < part->pad_count);
    }
    if (is_net(object)) {
        const CpBoardNet *net = &m->index->nets[object->net];
        if (item >= net->item_count - net->pad_count) {
            return false;
        }
        *ref = m->index->net_items[net->first_item + net->pad_count + item];
        return true;
    }
    *ref = object->ref;
    return (bool)(item == 0U);
}

bool cp_measure_copper_next(const CpMeasure *m, CpMeasureStep *step, CpBoardRef *ref)
{
    while (cp_measure_object_next(m, (unsigned)SUBJECT, &step->object)) {
        if (!is_repeated(m, step->object)
            && copper_of(m, &m->objects[step->object], step->item, ref)) {
            step->item++;
            return true;
        }
        step->object++;
        step->item = 0U;
    }
    return false;
}

bool cp_measure_has_copper_of(const CpMeasure *m, uint32_t subject)
{
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    const bool found = copper_of(m, &m->objects[subject], 0U, &ref);
    return (bool)(found && !(ref.kind == CP_BOARD_KIND_ZONE
                             && m->index->zones[ref.index].rule_area));
}

bool cp_measure_is_subject_part(const CpMeasure *m, uint32_t part)
{
    bool found = false;
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        found = (bool)(found || (has_pads(&m->objects[i]) && m->objects[i].part == part));
    }
    return found;
}

bool cp_measure_is_subject_copper(const CpMeasure *m, CpBoardRef ref)
{
    CpBoardFacts facts;
    bool found = false;
    if (!cp_board_facts(m->index, ref, &facts)) {
        return false;
    }
    if (ref.kind == CP_BOARD_KIND_PAD) {
        return cp_measure_is_subject_part(m, facts.footprint);
    }
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        const CpMeasureObject *object = &m->objects[i];
        found = (bool)(found || (is_net(object) && object->net == facts.net)
                       || (object->ref.kind == ref.kind && object->ref.index == ref.index));
    }
    return found;
}
