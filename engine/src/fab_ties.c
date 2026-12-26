#include "fab.h"

/* A net tie is a part that connects two or more nets with its own copper. Only
 * that copper can connect them, so it is not a part of the piece of one net. */

static uint32_t tie_of(const CpFabWork *work, uint32_t object)
{
    return work->tied[object] ? work->store.objects[object].part : 0U;
}

/* The nets of all ties are in one list, and two near objects can need it, so it
 * counts its steps. */
static bool has_net(CpFabWork *work, uint32_t part, uint32_t net) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (!cp_gerber_step(&work->grid, work->tie_count)) {
        return false;
    }
    bool found = false;
    for (size_t i = 0U; i < work->tie_count && !found; ++i) {
        found = (bool)(work->ties[i].part == part && work->ties[i].net == net);
    }
    return found;
}

static void add_net(CpFabWork *work, uint32_t part, uint32_t net) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (has_net(work, part, net)) {
        return;
    }
    if (work->tie_count >= (size_t)CP_FAB_MAX_TIES) {
        cp_fab_block(&work->results, CP_FAB_CONNECTIONS, CP_FAB_LIMIT_REACHED, "net ties");
        return;
    }
    work->ties[work->tie_count].part = part;
    work->ties[work->tie_count].net = net;
    work->tie_count++;
}

static bool is_tie(CpFabWork *work, uint32_t part)
{
    bool found = false;
    if (!cp_gerber_step(&work->grid, work->tie_part_count)) {
        return false;
    }
    for (size_t i = 0U; i < work->tie_part_count && part != 0U && !found; ++i) {
        found = (bool)(work->tie_parts[i] == part);
    }
    return found;
}

/* The names of the net ties of the board. */
static void find_parts(CpFabWork *work)
{
    const CpBoardIndex *board = &work->board;
    char name[CP_FAB_OBJECT_CAP];
    work->tie_part_count = 0U;
    for (uint32_t i = 0U; work->has_board && i < board->counts.footprints; ++i) {
        if (!board->footprints[i].net_tie) {
            continue;
        }
        if (work->tie_part_count >= (size_t)CP_FAB_MAX_TIES) {
            cp_fab_block(&work->results, CP_FAB_CONNECTIONS, CP_FAB_LIMIT_REACHED, "net ties");
            return;
        }
        work->tie_parts[work->tie_part_count] = cp_fab_reference(work, &board->footprints[i], name);
        work->tie_part_count++;
    }
}

void cp_fab_find_ties(CpFabWork *work)
{
    find_parts(work);
    work->tie_count = 0U;
    for (size_t i = 0U; i < work->store.object_count; ++i) {
        const CpGerberObject *object = &work->store.objects[i];
        work->tied[i] = is_tie(work, object->part);
        if (work->tied[i] && object->pin != 0U) {
            add_net(work, object->part, object->net);
        }
    }
}

bool cp_fab_tie_drawing(const CpFabWork *work, uint32_t object)
{
    return (bool)(work->tied[object] && work->store.objects[object].pin == 0U);
}

/* Say if the drawing of a net tie can touch this object. */
static bool can_touch(CpFabWork *work, uint32_t drawing, uint32_t object) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpGerberObject *other = &work->store.objects[object];
    bool plain = (bool)(other->net == 0U && other->pin == 0U);
    return (bool)(plain || tie_of(work, drawing) == other->part
                  || has_net(work, tie_of(work, drawing), other->net));
}

CpFabTouch cp_fab_touch(CpFabWork *work, uint32_t left, uint32_t right)
{
    const CpGerberObject *a = &work->store.objects[left];
    const CpGerberObject *b = &work->store.objects[right];
    if (cp_fab_tie_drawing(work, left)) {
        return can_touch(work, left, right) ? CP_FAB_TOUCH_TIE : CP_FAB_TOUCH_FOREIGN;
    }
    if (cp_fab_tie_drawing(work, right)) {
        return can_touch(work, right, left) ? CP_FAB_TOUCH_TIE : CP_FAB_TOUCH_FOREIGN;
    }
    /* A pad of the tie and copper of another net of the same tie. */
    bool pads = (bool)(a->net != b->net && a->net != 0U && b->net != 0U
        && ((work->tied[left] && has_net(work, a->part, b->net))
            || (work->tied[right] && has_net(work, b->part, a->net))));
    return pads ? CP_FAB_TOUCH_TIE : CP_FAB_TOUCH_JOIN;
}

/* The drawing of a net tie touches copper of a net that the tie does not have.
 * Report each of these nets one time. */
void cp_fab_tie_short(CpFabWork *work, uint32_t left, uint32_t right)
{
    bool first = cp_fab_tie_drawing(work, left);
    uint32_t part = tie_of(work, first ? left : right);
    uint32_t other = first ? right : left;
    CpFabFinding finding;
    cp_fab_finding_init(&finding, CP_FAB_CONNECTIONS, CP_FAB_SHORT);
    cp_fab_text(finding.object, &work->store.names[part]);
    cp_fab_text(finding.other, cp_fab_net_name(work, other));
    cp_fab_place(&finding, work->store.objects[other].a);
    cp_fab_fail(&work->results, &finding);
    add_net(work, part, work->store.objects[other].net);
}
