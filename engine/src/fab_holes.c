#include "fab.h"
#include "text.h"

enum {
    ALIGN_SAMPLE = 64,
    ALIGN_TRIES = 8,
    /* A tenth of all steps. */
    ALIGN_STEPS = 100000000,
    ORDER_STEPS = 16
};

static int64_t difference_of(int32_t left, int32_t right)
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
static void sink_hole(CpFabWork *work, size_t at, size_t gap)
{
    const CpDrillHole *holes = work->drills.holes;
    uint32_t *order = work->hole_order;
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

static void sort_holes(CpFabWork *work)
{
    const CpDrillList *drills = &work->drills;
    uint32_t *order = work->hole_order;
    for (size_t i = 0U; i < drills->count; ++i) {
        order[i] = (uint32_t)i;
    }
    for (size_t gap = cp_fab_first_gap(drills->count); gap > 0U; gap /= 3U) {
        for (size_t i = gap; i < drills->count; ++i) {
            sink_hole(work, i, gap);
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
    sort_holes(work);
}

/* The first hole in the order whose middle is not to the left of x. */
static size_t first_hole(const CpFabWork *work, int32_t x)
{
    size_t low = 0U;
    size_t high = work->drills.count;
    while (low < high) {
        size_t middle = low + ((high - low) / 2U);
        const CpDrillHole *hole = &work->drills.holes[work->hole_order[middle]];
        if (cp_fab_hole_middle(hole).x < x) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    return low;
}

static bool same_hole(const CpFabPoint *point, const CpDrillHole *hole)
{
    CpGerberPoint at = cp_fab_hole_middle(hole);
    return (bool)(hole->plated == point->plated
        && difference_of(at.x, point->at.x) <= (int64_t)CP_FAB_POSITION_NM
        && difference_of(at.y, point->at.y) <= (int64_t)CP_FAB_POSITION_NM
        && difference_of(hole->diameter, point->drill) <= (int64_t)CP_FAB_POSITION_NM);
}

/* The hole of the drill files for a point that moves by origin, or
 * CP_DRILL_MAX_HOLES. The search in the order takes the first steps. */
static size_t hole_at(CpFabWork *work, const CpFabPoint *point, CpGerberPoint origin)
{
    CpFabPoint moved = *point;
    int64_t x = (int64_t)point->at.x + origin.x;
    int64_t y = (int64_t)point->at.y + origin.y;
    if (x > CP_GERBER_MAX_NM || x < -CP_GERBER_MAX_NM || y > CP_GERBER_MAX_NM
        || y < -CP_GERBER_MAX_NM) {
        return CP_DRILL_MAX_HOLES;
    }
    moved.at.x = (int32_t)x;
    moved.at.y = (int32_t)y;
    if (!cp_gerber_step(&work->grid, ORDER_STEPS)) {
        return CP_DRILL_MAX_HOLES;
    }
    size_t i = first_hole(work, moved.at.x - (int32_t)CP_FAB_POSITION_NM);
    while (i < work->drills.count) {
        const CpDrillHole *hole = &work->drills.holes[work->hole_order[i]];
        if (cp_fab_hole_middle(hole).x > moved.at.x + (int32_t)CP_FAB_POSITION_NM
            || !cp_gerber_step(&work->grid, 1U)) {
            break;
        }
        if (same_hole(&moved, hole)) {
            return work->hole_order[i];
        }
        i++;
    }
    return CP_DRILL_MAX_HOLES;
}

/* Some points of the netlist with a hole, from all parts of the list. */
typedef struct {
    uint32_t points[ALIGN_SAMPLE];
    size_t count;
    /* The number of all points with a hole. */
    size_t drilled;
} Sample;

/* The best origin of the netlist, and its number of points without a hole. */
typedef struct {
    CpGerberPoint origin;
    size_t missed;
    bool found;
} Best;

static Sample take_sample(const CpFabWork *work)
{
    Sample sample = {{0U}, 0U, 0U};
    size_t seen = 0U;
    for (size_t i = 0U; i < work->netlist.count && work->netlist_ready; ++i) {
        sample.drilled += work->netlist.points[i].drill > 0 ? 1U : 0U;
    }
    size_t step = (sample.drilled / (size_t)ALIGN_SAMPLE) + 1U;
    for (size_t i = 0U; i < work->netlist.count && seen < sample.drilled; ++i) {
        if (work->netlist.points[i].drill == 0) {
            continue;
        }
        if (seen % step == 0U && sample.count < (size_t)ALIGN_SAMPLE) {
            sample.points[sample.count] = (uint32_t)i;
            sample.count++;
        }
        seen++;
    }
    return sample;
}

static size_t without_hole(CpFabWork *work, size_t index, CpGerberPoint origin)
{
    const CpFabPoint *point = &work->netlist.points[index];
    return point->drill > 0 && hole_at(work, point, origin) == (size_t)CP_DRILL_MAX_HOLES ? 1U : 0U;
}

/* Keep this origin if it leaves fewer points without a hole than the best one,
 * and less than half of them. In a regular grid of holes, an origin that is
 * wrong by one row agrees with most points, so compare all points. The points of
 * the sample come first, because most origins do not agree with them. */
static void try_origin(CpFabWork *work, const Sample *sample, CpGerberPoint origin, Best *best)
{
    size_t end = best->found ? best->missed : (sample->drilled + 1U) / 2U;
    size_t missed = 0U;
    for (size_t i = 0U; i < sample->count && missed < end; ++i) {
        missed += without_hole(work, sample->points[i], origin);
    }
    if (missed >= end) {
        return;
    }
    missed = 0U;
    for (size_t i = 0U; i < work->netlist.count && missed < end; ++i) {
        missed += without_hole(work, i, origin);
    }
    if (missed < end && !work->grid.incomplete) {
        best->origin = origin;
        best->missed = missed;
        best->found = true;
    }
}

static void add_corner(CpGerberBox *box, CpGerberPoint at)
{
    box->left = at.x < box->left ? at.x : box->left;
    box->right = at.x > box->right ? at.x : box->right;
    box->bottom = at.y < box->bottom ? at.y : box->bottom;
    box->top = at.y > box->top ? at.y : box->top;
}

/* Look for a better origin. After one agrees with most points, use only a part of
 * the steps for this. */
static bool can_try(const CpFabWork *work, const Best *best)
{
    return (bool)(!work->grid.incomplete
        && (!best->found || (best->missed > 0U && work->grid.steps < (uint64_t)ALIGN_STEPS)));
}

/* Try the origins that put the outer plated points on the outer plated holes. If
 * no outer hole is missing, one of them is correct, also in a large grid. */
static void try_corners(CpFabWork *work, const Sample *sample, Best *best)
{
    CpGerberBox points = {INT32_MAX, INT32_MAX, INT32_MIN, INT32_MIN};
    CpGerberBox holes = points;
    for (size_t i = 0U; i < work->netlist.count; ++i) {
        const CpFabPoint *point = &work->netlist.points[i];
        if (point->drill > 0 && point->plated) {
            add_corner(&points, point->at);
        }
    }
    for (size_t i = 0U; i < work->drills.count; ++i) {
        if (work->drills.holes[i].plated) {
            add_corner(&holes, cp_fab_hole_middle(&work->drills.holes[i]));
        }
    }
    if (points.left > points.right || holes.left > holes.right) {
        return;
    }
    const int64_t x[2] = {(int64_t)holes.left - points.left, (int64_t)holes.right - points.right};
    const int64_t y[2] = {(int64_t)holes.bottom - points.bottom, (int64_t)holes.top - points.top};
    for (size_t i = 0U; i < 4U && can_try(work, best); ++i) {
        int64_t to_x = x[i % 2U];
        int64_t to_y = y[i / 2U];
        if (to_x <= CP_GERBER_MAX_NM && to_x >= -CP_GERBER_MAX_NM && to_y <= CP_GERBER_MAX_NM
            && to_y >= -CP_GERBER_MAX_NM) {
            CpGerberPoint origin = {(int32_t)to_x, (int32_t)to_y};
            try_origin(work, sample, origin, best);
        }
    }
}

/* Try the origin that puts one point of the netlist on each hole in turn. */
static void try_holes(CpFabWork *work, const CpFabPoint *point, const Sample *sample, Best *best)
{
    CpGerberPoint last = {0, 0};
    for (size_t i = 0U; i < work->drills.count && can_try(work, best); ++i) {
        const CpDrillHole *hole = &work->drills.holes[i];
        CpGerberPoint middle = cp_fab_hole_middle(hole);
        int64_t x = (int64_t)middle.x - point->at.x;
        int64_t y = (int64_t)middle.y - point->at.y;
        if (hole->plated != point->plated
            || difference_of(hole->diameter, point->drill) > (int64_t)CP_FAB_POSITION_NM
            || x > CP_GERBER_MAX_NM || x < -CP_GERBER_MAX_NM || y > CP_GERBER_MAX_NM
            || y < -CP_GERBER_MAX_NM) {
            continue;
        }
        CpGerberPoint origin = {(int32_t)x, (int32_t)y};
        if (origin.x != last.x || origin.y != last.y) {
            try_origin(work, sample, origin, best);
        }
        last = origin;
    }
}

/* KiCad uses the drill origin of the board or no origin for the drill files, so
 * a board leaves two possible origins. Without it, compare the holes. */
static Best best_origin(CpFabWork *work, const Sample *sample)
{
    Best best = {{0, 0}, 0U, false};
    const CpGerberPoint zero = {0, 0};
    CpBoardPoint board = {0, 0};
    try_origin(work, sample, zero, &best);
    if (cp_fab_drill_origin(work, &board)) {
        CpGerberPoint origin = {board.x, -board.y};
        try_origin(work, sample, origin, &best);
    }
    if (best.found && work->has_board) {
        return best;
    }
    try_corners(work, sample, &best);
    /* One point can be a hole that is missing in the drill files. */
    for (size_t i = 0U; i < sample->count && i < (size_t)ALIGN_TRIES && can_try(work, &best); ++i) {
        try_holes(work, &work->netlist.points[sample->points[i]], sample, &best);
    }
    return best;
}

/* Each position of the netlist is rounded, so use the mean of all pairs. */
static CpGerberPoint mean_origin(CpFabWork *work, CpGerberPoint origin)
{
    int64_t x = 0;
    int64_t y = 0;
    int64_t count = 0;
    for (size_t i = 0U; i < work->netlist.count; ++i) {
        const CpFabPoint *point = &work->netlist.points[i];
        size_t hole = point->drill > 0 ? hole_at(work, point, origin) : (size_t)CP_DRILL_MAX_HOLES;
        if (hole < (size_t)CP_DRILL_MAX_HOLES) {
            CpGerberPoint middle = cp_fab_hole_middle(&work->drills.holes[hole]);
            x += (int64_t)middle.x - point->at.x;
            y += (int64_t)middle.y - point->at.y;
            count++;
        }
    }
    CpGerberPoint mean = origin;
    if (count > 0) {
        mean.x = (int32_t)(x / count);
        mean.y = (int32_t)(y / count);
    }
    return mean;
}

static void move_netlist(CpFabWork *work, CpGerberPoint origin)
{
    for (size_t i = 0U; i < work->netlist.count; ++i) {
        CpGerberPoint *at = &work->netlist.points[i].at;
        int64_t x = (int64_t)at->x + origin.x;
        int64_t y = (int64_t)at->y + origin.y;
        at->x = (int32_t)(x > CP_GERBER_MAX_NM ? CP_GERBER_MAX_NM : x);
        at->y = (int32_t)(y > CP_GERBER_MAX_NM ? CP_GERBER_MAX_NM : y);
        at->x = at->x < -(int32_t)CP_GERBER_MAX_NM ? -(int32_t)CP_GERBER_MAX_NM : at->x;
        at->y = at->y < -(int32_t)CP_GERBER_MAX_NM ? -(int32_t)CP_GERBER_MAX_NM : at->y;
    }
}

void cp_fab_align_netlist(CpFabWork *work)
{
    CpGerberPoint origin = {0, 0};
    work->netlist_origin = origin;
    const Sample sample = take_sample(work);
    const Best best = best_origin(work, &sample);
    if (!best.found) {
        return;
    }
    origin = mean_origin(work, best.origin);
    if (difference_of(origin.x, 0) > (int64_t)CP_FAB_POSITION_NM
        || difference_of(origin.y, 0) > (int64_t)CP_FAB_POSITION_NM) {
        work->netlist_origin = origin;
        move_netlist(work, origin);
    }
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
    size_t i = first_hole(work, point->at.x - (int32_t)CP_FAB_POSITION_NM);
    while (i < work->drills.count) {
        uint32_t index = work->hole_order[i];
        const CpDrillHole *hole = &work->drills.holes[index];
        if (cp_fab_hole_middle(hole).x > point->at.x + (int32_t)CP_FAB_POSITION_NM
            || !cp_gerber_step(&work->grid, 1U)) {
            return false;
        }
        if (!work->hole_found[index] && same_hole(point, hole) && same_layers(work, point, hole)) {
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
        if (!find_hole(work, point) && !work->grid.incomplete) {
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
