#include "measure_mechanics.h"
#include <math.h>
#include "geom_math.h"

/* Places, heights and test points: CP_OBL_FAMILY_MECHANICS. This file has the position of a
 * locked part. */

enum {
    SUBJECT = 1 << CP_OBL_ROLE_SUBJECT
};

/* ---- The position of a locked part --------------------------------------------------- */

/* The object and its given position. */
typedef struct {
    CpBoardRef ref;
    CpBoardPoint at;
    CpBoardPoint wanted;
} Lock;

static bool fits(int64_t value)
{
    return (bool)(value >= -(int64_t)CP_GEOM_MAX_NM && value <= (int64_t)CP_GEOM_MAX_NM);
}

static bool read_wanted(const CpMeasure *m, CpBoardPoint *wanted)
{
    const CpOblInput *x = cp_obl_input(m->set, m->item, CP_OBL_INPUT_POSITION_X);
    const CpOblInput *y = cp_obl_input(m->set, m->item, CP_OBL_INPUT_POSITION_Y);
    if (x == NULL || y == NULL || !fits(x->value) || !fits(y->value)) {
        return false;
    }
    wanted->x = (int32_t)x->value;
    wanted->y = (int32_t)y->value;
    return true;
}

/* The position of a part, of the pad of a pin, or of a via. */
static bool read_position(const CpMeasure *m, CpBoardRef ref, CpBoardPoint *at)
{
    if (ref.kind == CP_BOARD_KIND_FOOTPRINT) {
        *at = m->index->footprints[ref.index].position;
    } else if (ref.kind == CP_BOARD_KIND_PAD) {
        *at = m->index->pads[ref.index].position;
    } else if (ref.kind == CP_BOARD_KIND_VIA) {
        *at = m->index->vias[ref.index].position;
    } else {
        return false;
    }
    return true;
}

static bool read_lock(CpMeasure *m, Lock *lock)
{
    uint32_t count = 0U;
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        lock->ref = m->objects[i].ref;
        if (m->objects[i].part != CP_BOARD_NONE) {
            cp_measure_reads_part(m, m->objects[i].part);
        } else {
            cp_measure_reads(m, (unsigned)CP_MEASURE_READ_ALL);
        }
        cp_measure_compared(m, &m->objects[i]);
        count++;
    }
    return (bool)(count == 1U && read_position(m, lock->ref, &lock->at)
                  && read_wanted(m, &lock->wanted));
}

static bool is_locked(const CpMeasure *m, CpBoardRef ref)
{
    if (ref.kind == CP_BOARD_KIND_VIA) {
        return m->index->vias[ref.index].locked;
    }
    const uint32_t part = ref.kind == CP_BOARD_KIND_PAD ? m->index->pads[ref.index].footprint
                                                        : ref.index;
    return m->index->footprints[part].locked;
}

static int64_t offset_of(const Lock *lock, int64_t *error)
{
    const double x = (double)lock->at.x - (double)lock->wanted.x;
    const double y = (double)lock->at.y - (double)lock->wanted.y;
    const int64_t distance = cp_geom_round(sqrt(x * x + y * y));
    /* The root is exact only if its square is the same sum of two squares. The comparison needs
     * places in the range of the geometry: the sum is then below 2^63. */
    const CpGeomSide way = {lock->wanted, lock->at};
    const bool exact = (bool)(fits(lock->at.x) && fits(lock->at.y)
                              && distance * distance == cp_geom_square(way));
    *error = exact ? 0 : 1;
    return distance;
}

void cp_mech_lock(CpMeasure *m)
{
    Lock lock = {.ref = {CP_BOARD_KIND_NONE, 0U}};
    int64_t error = 0;
    if (!read_lock(m, &lock)) {
        cp_measure_incomplete(m, "The check needs one part, pin or via and its position.");
        return;
    }
    const int64_t distance = offset_of(&lock, &error);
    const CpMeasureRange range = {distance, distance, error};
    const CpMeasurePlace place = {lock.at, (CpBoardLayer)CP_BOARD_NO_LAYER, lock.ref,
                                  {CP_BOARD_KIND_NONE, 0U}};
    cp_measure_examined(m, 1U);
    cp_measure_value(m, range);
    cp_measure_place(m, &place);
    cp_measure_say_object(m, lock.ref);
    cp_measure_say(m, " is ");
    cp_measure_say_mm(m, distance);
    cp_measure_say(m, " from its given position.");
    if (!is_locked(m, lock.ref)) {
        cp_measure_say(m, "It is not locked in KiCad.");
    }
}

/* Put the part back. A part that a person locked in KiCad stays where it is. */
bool cp_mech_fix_lock(CpMeasure *m, int64_t *value)
{
    Lock lock = {.ref = {CP_BOARD_KIND_NONE, 0U}};
    uint32_t used = 0U;
    if (!read_lock(m, &lock) || lock.ref.kind == CP_BOARD_KIND_VIA) {
        return false;
    }
    const uint32_t part = lock.ref.kind == CP_BOARD_KIND_PAD
        ? m->index->pads[lock.ref.index].footprint : lock.ref.index;
    const CpBoardPoint to = cp_measure_moved(m->index->footprints[part].position,
                                             cp_measure_apart(lock.at, lock.wanted));
    const CpMeasurePut put = {&to, 1U, part};
    *value = 0;
    return cp_measure_fix_put(m, &put, &used);
}

/* ---- The family ---------------------------------------------------------------------- */

void cp_measure_mechanics(CpMeasure *m, CpOblRuleId rule)
{
    switch (rule) {
    case CP_OBL_MECHANICS_LOCK_OFFSET:
        cp_mech_lock(m);
        break;
    case CP_OBL_MECHANICS_HEIGHT:
        cp_mech_height(m);
        break;
    case CP_OBL_MECHANICS_COURTYARD_OVERLAPS:
        cp_mech_overlaps(m);
        break;
    case CP_OBL_MECHANICS_POLARITY:
        cp_mech_polarity(m);
        break;
    case CP_OBL_MECHANICS_TEST_ACCESS:
        cp_mech_access(m);
        break;
    default:
        m->answer->value.ran = false;
        break;
    }
}

void cp_measure_fix_mechanics(CpMeasure *m, CpOblRuleId rule, const CpOblLimit *limit)
{
    int64_t value = 0;
    bool found = false;
    (void)limit;
    if (rule == CP_OBL_MECHANICS_LOCK_OFFSET) {
        found = cp_mech_fix_lock(m, &value);
    } else if (rule == CP_OBL_MECHANICS_HEIGHT) {
        found = cp_mech_fix_height(m, &value);
    } else if (rule == CP_OBL_MECHANICS_COURTYARD_OVERLAPS) {
        found = cp_mech_fix_overlaps(m, &value);
    }
    if (found) {
        m->fix.predicted = value;
    } else {
        m->fix.count = 0U;
    }
}
