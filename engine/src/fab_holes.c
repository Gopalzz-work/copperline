#include "fab.h"
#include "text.h"

int64_t cp_fab_difference(int32_t left, int32_t right)
{
    int64_t difference = (int64_t)left - right;
    return difference < 0 ? -difference : difference;
}

CpGerberPoint cp_fab_hole_middle(const CpDrillHole *hole)
{
    CpGerberPoint middle;
    middle.x = (int32_t)(((int64_t)hole->a.x + hole->b.x) / 2);
    middle.y = (int32_t)(((int64_t)hole->a.y + hole->b.y) / 2);
    return middle;
}

CpGerberProbe cp_fab_hole_probe(const CpDrillHole *hole)
{
    CpGerberProbe probe = {hole->a, hole->b, hole->diameter / 2};
    return probe;
}

/* The report uses the axes of the board: y increases downwards. The end of the
 * check adds the origin of the file. */
void cp_fab_place(CpFabFinding *finding, CpGerberPoint at)
{
    finding->has_position = true;
    finding->in_file = true;
    finding->x = at.x;
    finding->y = -at.y;
}

void cp_fab_point_name(const CpFabWork *work, const CpFabPoint *point,
                       char out[CP_FAB_OBJECT_CAP])
{
    CpText text;
    cp_text_init(&text, out, (size_t)CP_FAB_OBJECT_CAP);
    if (point->via) {
        cp_text_add(&text, "via");
    } else if (point->part == 0U) {
        cp_text_add(&text, "pad");
    } else {
        cp_text_add(&text, &work->store.names[point->part]);
        cp_text_add(&text, point->pin == 0U ? "" : " pin ");
        cp_text_add(&text, &work->store.names[point->pin]);
    }
}

void cp_fab_read_netlist(CpFabWork *work)
{
    CpGerberError error = {CP_GERBER_OK, 0U, ""};
    size_t file = cp_fab_file_find(&work->files, CP_FAB_ROLE_NETLIST, 0U);
    size_t len = 0U;
    work->netlist_ready = false;
    if (file == (size_t)CP_FAB_MAX_FILES) {
        return;
    }
    if (!cp_fab_file_load(&work->files, file, work->text, &len)) {
        error.message = "The file is too large, or it changed during the check.";
    } else {
        work->netlist_ready = cp_fab_netlist_read(work->text, len, &work->store,
                                                  &work->netlist, &error);
    }
    if (!work->netlist_ready) {
        cp_fab_file_bad(&work->results, &work->files.files[file], &error);
    }
}

/* One step of the sort: put a hole at its position between the holes that are
 * gap apart. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void sink_hole(const CpDrillHole *holes, uint32_t *order, size_t at, size_t gap)
{
    uint32_t moved = order[at];
    int32_t x = cp_fab_hole_middle(&holes[moved]).x;
    while (at >= gap && cp_fab_hole_middle(&holes[order[at - gap]]).x > x) {
        order[at] = order[at - gap];
        at -= gap;
    }
    order[at] = moved;
}

/* The gaps 1, 4, 13, 40 and so on have a good worst case. The gaps of a half, a
 * quarter and so on need the square of the count for some orders. */
size_t cp_fab_first_gap(size_t count)
{
    size_t gap = count > 1U ? 1U : 0U;
    while (gap > 0U && gap < count / 3U) {
        gap = 3U * gap + 1U;
    }
    return gap;
}

void cp_fab_sort_holes(const CpDrillList *drills, uint32_t *order)
{
    for (size_t i = 0U; i < drills->count; ++i) {
        order[i] = (uint32_t)i;
    }
    for (size_t gap = cp_fab_first_gap(drills->count); gap > 0U; gap /= 3U) {
        for (size_t i = gap; i < drills->count; ++i) {
            sink_hole(drills->holes, order, i, gap);
        }
    }
}

void cp_fab_read_drills(CpFabWork *work)
{
    size_t file = cp_fab_file_find(&work->files, CP_FAB_ROLE_DRILL, 0U);
    work->drills.count = 0U;
    work->drills_ready = (bool)(file != (size_t)CP_FAB_MAX_FILES);
    while (file != (size_t)CP_FAB_MAX_FILES) {
        CpGerberError error = {CP_GERBER_OK, 0U,
                               "The file is too large, or it changed during the check."};
        size_t len = 0U;
        bool ok = (bool)(cp_fab_file_load(&work->files, file, work->text, &len)
            && cp_drill_read(work->text, len, (uint32_t)file, &work->drills, &error));
        if (!ok) {
            work->drills_ready = false;
            cp_fab_file_bad(&work->results, &work->files.files[file], &error);
        }
        file = cp_fab_file_find(&work->files, CP_FAB_ROLE_DRILL, file + 1U);
    }
    cp_fab_sort_holes(&work->drills, work->hole_order);
}

size_t cp_fab_first_hole(const CpDrillList *drills, const uint32_t *order, int32_t x)
{
    size_t low = 0U;
    size_t high = drills->count;
    while (low < high) {
        size_t middle = low + ((high - low) / 2U);
        const CpDrillHole *hole = &drills->holes[order[middle]];
        if (cp_fab_hole_middle(hole).x < x) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    return low;
}

bool cp_fab_same_hole(const CpFabPoint *point, const CpDrillHole *hole)
{
    CpGerberPoint at = cp_fab_hole_middle(hole);
    bool large = (bool)(point->drill >= (int32_t)CP_FAB_NETLIST_HOLE_NM
                        && hole->diameter >= (int32_t)CP_FAB_NETLIST_HOLE_NM);
    return (bool)(hole->plated == point->plated
        && cp_fab_difference(at.x, point->at.x) <= (int64_t)CP_FAB_POSITION_NM
        && cp_fab_difference(at.y, point->at.y) <= (int64_t)CP_FAB_POSITION_NM
        && (large || cp_fab_difference(hole->diameter, point->drill) <= (int64_t)CP_FAB_POSITION_NM));
}

/* A blind or buried via is between its two layers, and each other hole goes
 * through all of them. */
static bool same_layers(const CpFabWork *work, const CpFabPoint *point, const CpDrillHole *hole)
{
    size_t from = point->from == 0U ? 1U : (size_t)point->from;
    size_t to = point->from == 0U ? work->layer_count : (size_t)point->to;
    return (bool)((size_t)hole->from == from && (size_t)hole->to == to);
}

static bool find_hole(CpFabWork *work, const CpFabPoint *point)
{
    size_t i = cp_fab_first_hole(&work->drills, work->hole_order,
                                 point->at.x - (int32_t)CP_FAB_POSITION_NM);
    while (i < work->drills.count) {
        uint32_t index = work->hole_order[i];
        const CpDrillHole *hole = &work->drills.holes[index];
        if (cp_fab_hole_middle(hole).x > point->at.x + (int32_t)CP_FAB_POSITION_NM
            || !cp_gerber_step(&work->grid, 1U)) {
            return false;
        }
        if (!work->hole_found[index] && cp_fab_same_hole(point, hole) && same_layers(work, point, hole)) {
            work->hole_found[index] = true;
            return true;
        }
        i++;
    }
    return false;
}

static void hole_finding(CpFabWork *work, CpFabCode code, CpGerberPoint at,
                         const char *object, bool plated)
{
    CpFabFinding finding;
    cp_fab_finding_init(&finding, CP_FAB_DRILL, code);
    cp_fab_text(finding.object, object);
    cp_fab_text(finding.other, plated ? "plated hole" : "hole without plating");
    cp_fab_place(&finding, at);
    cp_fab_fail(&work->results, &finding);
}

void cp_fab_check_holes(CpFabWork *work)
{
    CpFabCheckResult *check = &work->results.checks[CP_FAB_DRILL];
    /* A hole can be in a drill file that cannot be read. */
    bool refused = (bool)(!work->drills_ready
        && cp_fab_file_find(&work->files, CP_FAB_ROLE_DRILL, 0U) != (size_t)CP_FAB_MAX_FILES);
    if (!work->netlist_ready) {
        cp_fab_block(&work->results, CP_FAB_DRILL, CP_FAB_BLOCKED_BY_FILE, "netlist");
        return;
    }
    check->run = true;
    for (size_t i = 0U; i < work->drills.count; ++i) {
        work->hole_found[i] = false;
    }
    for (size_t i = 0U; i < work->netlist.count; ++i) {
        const CpFabPoint *point = &work->netlist.points[i];
        if (point->drill == 0) {
            continue;
        }
        check->examined++;
        if (!find_hole(work, point) && !work->grid.incomplete && !refused) {
            char name[CP_FAB_OBJECT_CAP];
            cp_fab_point_name(work, point, name);
            hole_finding(work, CP_FAB_HOLE_MISSING, point->at, name, point->plated);
        }
    }
    for (size_t i = 0U; i < work->drills.count; ++i) {
        const CpDrillHole *hole = &work->drills.holes[i];
        check->examined++;
        if (work->hole_found[i] || work->grid.incomplete) {
            continue;
        }
        /* KiCad leaves out the pad of an unplated hole that has only an opening
         * of the mask. The comparison with the board finds an extra hole. */
        if (hole->plated) {
            hole_finding(work, CP_FAB_HOLE_EXTRA, cp_fab_hole_middle(hole),
                         work->files.files[hole->file].name, hole->plated);
        } else if (!work->has_board) {
            cp_fab_block(&work->results, CP_FAB_DRILL, CP_FAB_MISSING_INPUT, "--board");
        }
    }
    cp_fab_check_search(work);
    if (!work->drills_ready) {
        cp_fab_block(&work->results, CP_FAB_DRILL, CP_FAB_BLOCKED_BY_FILE, "drill");
    }
}

static size_t count_points(const CpFabWork *work, bool plated)
{
    size_t count = 0U;
    for (size_t i = 0U; i < work->netlist.count; ++i) {
        const CpFabPoint *point = &work->netlist.points[i];
        count += point->drill > 0 && point->plated == plated ? 1U : 0U;
    }
    return count;
}

static size_t count_drills(const CpFabWork *work, bool plated)
{
    size_t count = 0U;
    for (size_t i = 0U; i < work->drills.count; ++i) {
        count += work->drills.holes[i].plated == plated ? 1U : 0U;
    }
    return count;
}

bool cp_fab_no_plated_holes(const CpFabWork *work)
{
    return (bool)(count_drills(work, true) == 0U && count_points(work, true) > 0U);
}

/* The netlist does not have each hole without plating, so more of them are not a
 * failure. */
void cp_fab_count_holes(CpFabWork *work)
{
    for (size_t i = 0U; i < 2U && work->drills_ready; ++i) {
        bool plated = (bool)(i == 0U);
        size_t points = count_points(work, plated);
        size_t holes = count_drills(work, plated);
        if (points == holes || (points < holes && !plated)) {
            continue;
        }
        CpFabFinding finding;
        CpText text;
        cp_fab_finding_init(&finding, CP_FAB_DRILL,
                            points > holes ? CP_FAB_HOLE_MISSING : CP_FAB_HOLE_EXTRA);
        cp_text_init(&text, finding.object, sizeof finding.object);
        cp_text_uint(&text, (unsigned long long)holes);
        cp_text_add(&text, " holes in the drill files, ");
        cp_text_uint(&text, (unsigned long long)points);
        cp_text_add(&text, " in the netlist");
        cp_fab_text(finding.other, plated ? "plated hole" : "hole without plating");
        cp_fab_fail(&work->results, &finding);
    }
}
