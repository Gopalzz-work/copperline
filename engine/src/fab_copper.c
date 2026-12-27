#include "fab.h"
#include "text.h"
#include <math.h>

enum {
    ARC_STEP_NM = 1000,
    /* The ends of the line for a very short arc are rounded two times. */
    END_NM = 2,
    /* The parts of one pad. */
    MAX_PARTS = 64
};

/* The comparison of one layer. */
typedef struct {
    CpFabWork *work;
    const CpFabLayer *layer;
    CpBoardLayer row;
    /* The board has copper drawings on this layer that have no comparison. */
    bool drawings;
} Compare;

typedef struct {
    int32_t values[5];
} Key;

static CpGerberPoint to_gerber(const Compare *c, CpBoardPoint point)
{
    return cp_fab_to_gerber(c->work->origin, point);
}

static size_t hash_key(const Key *key)
{
    uint64_t hash = 14695981039346656037ULL;
    for (size_t i = 0U; i < 5U; ++i) {
        hash = (hash ^ (uint32_t)key->values[i]) * 1099511628211ULL;
        hash ^= hash >> 29U;
    }
    return (size_t)(hash % (uint64_t)CP_FAB_SLOTS);
}

/* A line has the same key in both directions. */
static Key line_key(CpGerberPoint a, CpGerberPoint b, int32_t width)
{
    bool order = (bool)(a.x < b.x || (a.x == b.x && a.y <= b.y));
    CpGerberPoint first = order ? a : b;
    CpGerberPoint last = order ? b : a;
    Key key = {{first.x, first.y, last.x, last.y, width}};
    return key;
}

/* KiCad calculates the end of an arc again from its center, so the end is not
 * exact. */
static Key arc_key(CpGerberPoint start, int32_t width)
{
    Key key = {{start.x, start.y, 0, width, -3}};
    return key;
}

/* A region has its first point and the number of its points as the key. */
static Key object_key(const CpFabWork *work, const CpGerberObject *object)
{
    if (object->kind == CP_GERBER_REGION && object->shapes > 0U) {
        const CpGerberShape *shape = &work->store.shapes[object->shape];
        CpGerberPoint first = work->store.points[shape->first];
        Key key = {{first.x, first.y, (int32_t)shape->count, 0, -2}};
        return key;
    }
    if (object->kind == CP_GERBER_FLASH) {
        Key key = {{object->a.x, object->a.y, 0, 0, -1}};
        return key;
    }
    if (object->kind == CP_GERBER_ARC) {
        return arc_key(object->a, object->width);
    }
    return line_key(object->a, object->b, object->width);
}

static bool same_key(const Key *left, const Key *right)
{
    bool same = true;
    for (size_t i = 0U; i < 5U; ++i) {
        same = (bool)(same && left->values[i] == right->values[i]);
    }
    return same;
}

static bool insert_object(CpFabWork *work, uint32_t object)
{
    Key key = object_key(work, &work->store.objects[object]);
    size_t slot = hash_key(&key);
    while (work->slots[slot] != CP_GERBER_NO_OBJECT) {
        slot = (slot + 1U) % (size_t)CP_FAB_SLOTS;
        if (!cp_gerber_step(&work->grid, 1U)) {
            return false;
        }
    }
    work->slots[slot] = object;
    return true;
}

static bool fill_table(const Compare *c)
{
    CpFabWork *work = c->work;
    bool ok = true;
    for (size_t i = 0U; i < (size_t)CP_FAB_SLOTS; ++i) {
        work->slots[i] = CP_GERBER_NO_OBJECT;
    }
    for (size_t i = c->layer->first; i < c->layer->end && ok; ++i) {
        work->matched[i] = false;
        ok = insert_object(work, (uint32_t)i);
    }
    return ok;
}

/* The next object with this key. The table is at most half full. */
static uint32_t next_object(const Compare *c, const Key *key, size_t *slot)
{
    while (c->work->slots[*slot] != CP_GERBER_NO_OBJECT && cp_gerber_step(&c->work->grid, 1U)) {
        uint32_t object = c->work->slots[*slot];
        Key other = object_key(c->work, &c->work->store.objects[object]);
        *slot = (*slot + 1U) % (size_t)CP_FAB_SLOTS;
        if (same_key(key, &other)) {
            return object;
        }
    }
    return CP_GERBER_NO_OBJECT;
}

static void differs(const Compare *c, CpFabCode code, CpBoardPoint at, const char *object)
{
    CpFabFinding finding;
    if (c->work->grid.incomplete) {
        return;
    }
    cp_fab_finding_init(&finding, CP_FAB_COPPER, code);
    cp_fab_text(finding.object, object[0] == '\0' ? "no net" : object);
    cp_fab_text(finding.other, c->work->files.files[c->layer->file].name);
    finding.has_position = true;
    finding.x = at.x;
    finding.y = at.y;
    cp_fab_fail(&c->work->results, &finding);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool close_to(int64_t left, int64_t right, int64_t step)
{
    int64_t difference = left - right;
    return (bool)(difference <= step && difference >= -step);
}

/* Two copper objects can have the right form and be in another net. */
static void check_net(const Compare *c, uint32_t object, CpBoardText net, CpBoardPoint at)
{
    uint64_t letters = net.len < (uint32_t)CP_GERBER_NAME_CAP ? net.len : (uint32_t)CP_GERBER_NAME_CAP;
    if (!cp_gerber_step(&c->work->grid, letters)) {
        return;
    }
    if (!c->work->has_nets && net.len > 0U) {
        cp_fab_block(&c->work->results, CP_FAB_COPPER, CP_FAB_MISSING_INPUT,
                     "names of the nets in the copper files");
        return;
    }
    if (!cp_fab_same_net(c->work, object, net)) {
        char name[CP_FAB_OBJECT_CAP];
        cp_fab_board_name(c->work, net, name);
        differs(c, CP_FAB_NET_DIFFERS, at, name);
    }
}

static bool same_track(const Compare *c, const CpBoardSegment *track, uint32_t object)
{
    const CpGerberObject *drawn = &c->work->store.objects[object];
    if (!track->arc || drawn->kind == CP_GERBER_LINE) {
        return (bool)(drawn->kind == CP_GERBER_LINE);
    }
    CpGerberPoint mid = to_gerber(c, track->mid);
    CpGerberPoint end = to_gerber(c, track->end);
    CpGerberProbe probe = {mid, mid, 0};
    double gap = cp_gerber_probe_gap(&c->work->grid, &probe, object);
    return (bool)(drawn->kind == CP_GERBER_ARC && close_to(end.x, drawn->b.x, ARC_STEP_NM)
                  && close_to(end.y, drawn->b.y, ARC_STEP_NM)
                  && gap <= (double)ARC_STEP_NM - (double)track->width / 2.0);
}

static bool find_track(const Compare *c, const CpBoardSegment *track, const Key *key)
{
    size_t slot = hash_key(key);
    uint32_t object = next_object(c, key, &slot);
    bool found = false;
    while (object != CP_GERBER_NO_OBJECT) {
        if (same_track(c, track, object)) {
            c->work->matched[object] = true;
            found = true;
            check_net(c, object, track->net_name, track->start);
        }
        object = next_object(c, key, &slot);
    }
    return found;
}

/* KiCad draws a very short arc as a line from its start to an end that it calculated. */
static bool find_short_arc(const Compare *c, const CpBoardSegment *track)
{
    CpGerberPoint start = to_gerber(c, track->start);
    CpGerberPoint end = to_gerber(c, track->end);
    bool found = false;
    for (int32_t x = -END_NM; x <= END_NM && !found; ++x) {
        for (int32_t y = -END_NM; y <= END_NM && !found; ++y) {
            const CpGerberPoint at = {end.x + x, end.y + y};
            Key key = line_key(start, at, track->width);
            found = find_track(c, track, &key);
        }
    }
    return found;
}

static bool track_in_file(const Compare *c, const CpBoardSegment *track)
{
    CpGerberPoint start = to_gerber(c, track->start);
    Key line = line_key(start, to_gerber(c, track->end), track->width);
    Key arc = arc_key(start, track->width);
    if (!track->arc) {
        return find_track(c, track, &line);
    }
    return (bool)(find_track(c, track, &arc) || (cp_fab_short_arc(track) && find_short_arc(c, track)));
}

static void compare_tracks(const Compare *c)
{
    CpFabWork *work = c->work;
    const CpBoardIndex *board = &work->board;
    for (uint32_t i = 0U; i < board->counts.tracks; ++i) {
        const CpBoardSegment *track = &board->tracks[i];
        if (track->layer != c->row) {
            continue;
        }
        cp_fab_count(work, CP_FAB_COPPER, 1U);
        if (!track_in_file(c, track)) {
            char net[CP_FAB_OBJECT_CAP];
            cp_fab_board_name(work, track->net_name, net);
            differs(c, CP_FAB_TRACK_MISSING, track->start, net);
        }
    }
}

static bool same_points(const Compare *c, const CpBoardPolygon *polygon, uint32_t object)
{
    const CpGerberStore *store = &c->work->store;
    const CpGerberShape *shape = &store->shapes[store->objects[object].shape];
    if (store->objects[object].kind != CP_GERBER_REGION || shape->count != polygon->point_count) {
        return false;
    }
    if (!cp_gerber_step(&c->work->grid, shape->count)) {
        return false;
    }
    for (uint32_t i = 0U; i < shape->count; ++i) {
        CpGerberPoint point = to_gerber(c, c->work->board.points[polygon->first_point + i]);
        CpGerberPoint other = store->points[shape->first + i];
        if (point.x != other.x || point.y != other.y) {
            return false;
        }
    }
    return true;
}

static void compare_fill(const Compare *c, const CpBoardZone *zone, const CpBoardPolygon *polygon)
{
    CpFabWork *work = c->work;
    if (polygon->layer != c->row || polygon->point_count == 0U) {
        return;
    }
    CpBoardPoint first = work->board.points[polygon->first_point];
    CpGerberPoint at = to_gerber(c, first);
    Key key = {{at.x, at.y, (int32_t)polygon->point_count, 0, -2}};
    size_t slot = hash_key(&key);
    uint32_t object = next_object(c, &key, &slot);
    bool found = false;
    while (object != CP_GERBER_NO_OBJECT) {
        if (same_points(c, polygon, object)) {
            work->matched[object] = true;
            found = true;
            check_net(c, object, zone->net_name, first);
        }
        object = next_object(c, &key, &slot);
    }
    cp_fab_count(work, CP_FAB_COPPER, 1U);
    if (!found) {
        char net[CP_FAB_OBJECT_CAP];
        char name[CP_FAB_OBJECT_CAP];
        CpText text;
        cp_fab_board_name(work, zone->net_name, net);
        cp_text_init(&text, name, sizeof name);
        cp_text_add(&text, zone->teardrop ? "teardrop of " : "zone of ");
        cp_text_add(&text, net[0] == '\0' ? "no net" : net);
        differs(c, CP_FAB_FILL_DIFFERS, first, name);
    }
}

static void compare_zones(const Compare *c)
{
    const CpBoardIndex *board = &c->work->board;
    for (uint32_t i = 0U; i < board->counts.zones; ++i) {
        const CpBoardZone *zone = &board->zones[i];
        for (uint32_t j = 0U; j < zone->fill_count; ++j) {
            compare_fill(c, zone,
                &board->polygons[zone->first_polygon + zone->outline_count + j]);
        }
    }
}

/* A pad or via of the board, and its name and position for the report. */
typedef struct {
    CpBoardRef ref;
    CpBoardPoint position;
    double angle;
    const char *name;
    CpBoardText net;
} Pad;

/* KiCad draws no copper for a round or oval pad without plating when its hole
 * is as large as the pad. */
static bool drilled_away(const CpFabWork *work, CpBoardRef ref, const CpBoardCopper *copper)
{
    if (ref.kind != CP_BOARD_KIND_PAD) {
        return false;
    }
    const CpBoardPad *pad = &work->board.pads[ref.index];
    bool round = (bool)(copper->outline == CP_BOARD_OUTLINE_CIRCLE
                        || copper->outline == CP_BOARD_OUTLINE_OVAL);
    return (bool)(round && pad->type == CP_BOARD_PAD_NP_THRU_HOLE
        && copper->center.x == pad->position.x && copper->center.y == pad->position.y
        && pad->drill.x >= copper->size.x && pad->drill.y >= copper->size.y);
}

/* KiCad can also draw a pad as an area. Its first point is not the middle of the
 * pad, so look at all objects there. */
static CpFabFit find_image(const Compare *c, const Pad *pad, const CpFabExpected *expected,
                           uint32_t *found)
{
    CpFabWork *work = c->work;
    CpGerberPoint at = to_gerber(c, expected->copper->center);
    CpGerberProbe probe = {at, at, 0};
    CpFabFit best = CP_FAB_FIT_OTHER;
    cp_gerber_find(&work->grid, &probe, 0, &work->hits);
    for (size_t i = 0U; i < work->hits.count && best == CP_FAB_FIT_OTHER; ++i) {
        uint32_t object = work->hits.objects[i];
        const CpFabImage image = {&object, 1U};
        if (work->store.objects[object].kind != CP_GERBER_REGION || work->matched[object]) {
            continue;
        }
        best = cp_fab_fit(work, expected, &image);
        if (best != CP_FAB_FIT_OTHER) {
            work->matched[object] = true;
            *found = object;
            check_net(c, object, pad->net, pad->position);
        }
    }
    return best;
}

/* The result of the parts together is better than no result of one part alone. */
static CpFabFit better(CpFabFit alone, CpFabFit together)
{
    return alone == CP_FAB_FIT_OTHER || together == CP_FAB_FIT_SAME ? together : alone;
}

/* The object can be a part of the pad. */
static bool own_net(const CpFabWork *work, uint32_t object, CpBoardText net)
{
    return (bool)(!work->has_nets || cp_fab_same_net(work, object, net));
}

/* Shapes of a pad that do not touch are more than one flash at the same middle. When one of
 * them alone has no result, a flash of another net is not a part of this pad. */
static CpFabFit find_parts(const Compare *c, const Pad *pad, const CpFabExpected *expected,
                           CpFabFit alone)
{
    CpFabWork *work = c->work;
    uint32_t parts[MAX_PARTS];
    CpFabImage image = {parts, 0U};
    CpGerberPoint at = to_gerber(c, expected->copper->center);
    Key key = {{at.x, at.y, 0, 0, -1}};
    size_t slot = hash_key(&key);
    uint32_t object = next_object(c, &key, &slot);
    while (object != CP_GERBER_NO_OBJECT && image.count < (size_t)MAX_PARTS) {
        if (alone == CP_FAB_FIT_OTHER || own_net(work, object, pad->net)) {
            parts[image.count] = object;
            image.count++;
        }
        object = next_object(c, &key, &slot);
    }
    CpFabFit fit = image.count > 1U ? cp_fab_fit(work, expected, &image) : CP_FAB_FIT_OTHER;
    for (size_t i = 0U; i < image.count && fit != CP_FAB_FIT_OTHER; ++i) {
        work->matched[parts[i]] = true;
        check_net(c, parts[i], pad->net, pad->position);
    }
    return fit;
}

/* These shapes can also be areas in the box of the pad. The first of them can have no result
 * alone. */
static CpFabFit find_areas(const Compare *c, const Pad *pad, const CpFabExpected *expected,
                           uint32_t first)
{
    CpFabWork *work = c->work;
    const CpBoardBox *box = &expected->copper->box;
    uint32_t parts[MAX_PARTS];
    CpFabImage image = {parts, 0U};
    CpGerberProbe probe = {to_gerber(c, box->min), to_gerber(c, box->max), 0};
    /* The line between two corners with this radius covers the box. */
    probe.radius = (int32_t)(((int64_t)box->max.x - box->min.x + box->max.y - box->min.y) / 2);
    if (expected->copper->outline != CP_BOARD_OUTLINE_CUSTOM) {
        return CP_FAB_FIT_OTHER;
    }
    cp_gerber_find(&work->grid, &probe, 0, &work->hits);
    for (size_t i = 0U; i < work->hits.count && image.count < (size_t)MAX_PARTS; ++i) {
        uint32_t object = work->hits.objects[i];
        if ((!work->matched[object] || object == first) && own_net(work, object, pad->net)
            && cp_fab_in_box(work, &work->store.objects[object], expected)) {
            parts[image.count] = object;
            image.count++;
        }
    }
    CpFabFit fit = image.count > 1U ? cp_fab_fit(work, expected, &image) : CP_FAB_FIT_OTHER;
    for (size_t i = 0U; i < image.count && fit != CP_FAB_FIT_OTHER; ++i) {
        work->matched[parts[i]] = true;
        check_net(c, parts[i], pad->net, pad->position);
    }
    return fit;
}

static void compare_pad(const Compare *c, const Pad *pad)
{
    CpFabWork *work = c->work;
    CpBoardCopperState state = cp_board_copper_state(&work->board, pad->ref, c->row);
    const CpBoardCopper *copper = cp_board_copper_at(&work->board, pad->ref, c->row);
    if (state == CP_BOARD_COPPER_NONE || copper == NULL || drilled_away(work, pad->ref, copper)) {
        return;
    }
    const CpFabExpected expected = {copper, pad->angle, {0, 0, true}};
    CpGerberPoint at = to_gerber(c, copper->center);
    Key key = {{at.x, at.y, 0, 0, -1}};
    size_t slot = hash_key(&key);
    uint32_t object = next_object(c, &key, &slot);
    CpFabFit best = CP_FAB_FIT_OTHER;
    while (object != CP_GERBER_NO_OBJECT) {
        const CpFabImage image = {&object, 1U};
        CpFabFit fit = cp_fab_fit(work, &expected, &image);
        if (fit != CP_FAB_FIT_OTHER) {
            work->matched[object] = true;
            best = best == CP_FAB_FIT_SAME ? best : fit;
            check_net(c, object, pad->net, pad->position);
        }
        object = next_object(c, &key, &slot);
    }
    /* One part of the pad alone can be so near to the full shape that it gives no result.
     * So look at all parts together before the others are extra copper. */
    best = best == CP_FAB_FIT_SAME ? best : better(best, find_parts(c, pad, &expected, best));
    if (best == CP_FAB_FIT_OTHER) {
        best = find_image(c, pad, &expected, &object);
        best = best == CP_FAB_FIT_SAME ? best : better(best, find_areas(c, pad, &expected, object));
    }
    cp_fab_count(work, CP_FAB_COPPER, 1U);
    if (best == CP_FAB_FIT_UNKNOWN && !work->grid.incomplete) {
        cp_fab_block(&work->results, CP_FAB_COPPER, CP_FAB_COPPER_SHAPE, pad->name);
    }
    if (best == CP_FAB_FIT_OTHER && state == CP_BOARD_COPPER_PRESENT) {
        differs(c, pad->ref.kind == CP_BOARD_KIND_VIA ? CP_FAB_VIA_DIFFERS : CP_FAB_PAD_DIFFERS,
                pad->position, pad->name);
    }
}

static void compare_pads(const Compare *c)
{
    CpFabWork *work = c->work;
    const CpBoardIndex *board = &work->board;
    char name[CP_FAB_OBJECT_CAP];
    for (uint32_t i = 0U; i < board->counts.vias; ++i) {
        CpBoardRef ref = {CP_BOARD_KIND_VIA, i};
        Pad pad = {ref, board->vias[i].position, 0.0, name, board->vias[i].net_name};
        cp_fab_board_name(work, board->vias[i].net_name, name);
        compare_pad(c, &pad);
    }
    for (uint32_t i = 0U; i < board->counts.pads; ++i) {
        const CpBoardPad *record = &board->pads[i];
        CpBoardRef ref = {CP_BOARD_KIND_PAD, i};
        Pad pad = {ref, record->position, record->angle, name, record->net_name};
        cp_fab_pad_name(work, i, name);
        compare_pad(c, &pad);
    }
}

static bool has_drawings(const CpFabWork *work, CpBoardLayer row)
{
    const CpBoardIndex *board = &work->board;
    if (board->unmeasured_copper > 0U) {
        return true;
    }
    for (uint32_t i = 0U; i < board->counts.shapes; ++i) {
        if (board->shapes[i].layer == row) {
            return true;
        }
    }
    return false;
}

/* Copper that no object of the board explains. */
static void compare_rest(const Compare *c)
{
    CpFabWork *work = c->work;
    if (c->drawings) {
        cp_fab_block(&work->results, CP_FAB_COPPER, CP_FAB_COPPER_GRAPHICS,
                     work->files.files[c->layer->file].name);
    }
    for (size_t i = c->layer->first; i < c->layer->end; ++i) {
        const CpGerberObject *object = &work->store.objects[i];
        cp_fab_count(work, CP_FAB_COPPER, 1U);
        if (work->matched[i]) {
            continue;
        }
        if (c->drawings) {
            return;
        }
        CpBoardPoint at = {object->a.x + work->origin.x, work->origin.y - object->a.y};
        differs(c, CP_FAB_COPPER_EXTRA, at, cp_fab_net_name(work, (uint32_t)i));
    }
}

/* The lowest x and y of the pads and vias on this layer of the board, and the
 * same corner in the Gerber file, give the origin of the file. */
static CpBoardPoint corner_origin(const Compare *c)
{
    const CpBoardIndex *board = &c->work->board;
    CpBoardPoint low = {INT32_MAX, INT32_MAX};
    CpGerberPoint corner = {INT32_MAX, INT32_MIN};
    uint32_t vias = board->counts.vias;
    for (uint32_t i = 0U; i < vias + board->counts.pads; ++i) {
        CpBoardRef ref = {i < vias ? CP_BOARD_KIND_VIA : CP_BOARD_KIND_PAD, i < vias ? i : i - vias};
        const CpBoardCopper *copper = cp_board_copper_at(board, ref, c->row);
        if (copper != NULL
            && cp_board_copper_state(board, ref, c->row) == CP_BOARD_COPPER_PRESENT) {
            low.x = copper->center.x < low.x ? copper->center.x : low.x;
            low.y = copper->center.y < low.y ? copper->center.y : low.y;
        }
    }
    for (size_t i = c->layer->first; i < c->layer->end; ++i) {
        const CpGerberObject *object = &c->work->store.objects[i];
        if (object->kind == CP_GERBER_FLASH) {
            corner.x = object->a.x < corner.x ? object->a.x : corner.x;
            corner.y = object->a.y > corner.y ? object->a.y : corner.y;
        }
    }
    int64_t x = (int64_t)low.x - corner.x;
    int64_t y = (int64_t)low.y + corner.y;
    int64_t most = CP_GERBER_MAX_NM;
    CpBoardPoint origin = {0, 0};
    if (low.x != INT32_MAX && corner.x != INT32_MAX && x >= -most && x <= most && y >= -most
        && y <= most) {
        origin.x = (int32_t)x;
        origin.y = (int32_t)y;
    }
    return origin;
}

/* One possible origin of the files. */
typedef struct {
    CpBoardPoint origin;
    /* The objects of the board on this layer, and those at their place in the file. */
    size_t objects;
    size_t matched;
} Score;

static void add_score(const Compare *c, Score *score, const Key *key, bool drawn)
{
    size_t slot = hash_key(key);
    score->objects += drawn ? 1U : 0U;
    score->matched += next_object(c, key, &slot) != CP_GERBER_NO_OBJECT ? 1U : 0U;
}

static void score_pads(const Compare *c, Score *score)
{
    const CpBoardIndex *board = &c->work->board;
    uint32_t vias = board->counts.vias;
    for (uint32_t i = 0U; i < vias + board->counts.pads; ++i) {
        CpBoardRef ref = {i < vias ? CP_BOARD_KIND_VIA : CP_BOARD_KIND_PAD, i < vias ? i : i - vias};
        const CpBoardCopper *copper = cp_board_copper_at(board, ref, c->row);
        if (copper != NULL) {
            CpGerberPoint at = cp_fab_to_gerber(score->origin, copper->center);
            Key key = {{at.x, at.y, 0, 0, -1}};
            bool drawn = (bool)(cp_board_copper_state(board, ref, c->row) == CP_BOARD_COPPER_PRESENT
                                && !drilled_away(c->work, ref, copper));
            add_score(c, score, &key, drawn);
        }
    }
}

static void score_lines(const Compare *c, Score *score)
{
    const CpBoardIndex *board = &c->work->board;
    for (uint32_t i = 0U; i < board->counts.tracks; ++i) {
        const CpBoardSegment *track = &board->tracks[i];
        CpGerberPoint start = cp_fab_to_gerber(score->origin, track->start);
        Key key = track->arc ? arc_key(start, track->width)
            : line_key(start, cp_fab_to_gerber(score->origin, track->end), track->width);
        if (track->layer == c->row) {
            add_score(c, score, &key, true);
        }
    }
    for (uint32_t i = 0U; i < board->counts.polygons; ++i) {
        const CpBoardPolygon *polygon = &board->polygons[i];
        if (polygon->layer == c->row && polygon->point_count > 0U) {
            CpGerberPoint at = cp_fab_to_gerber(score->origin, board->points[polygon->first_point]);
            Key key = {{at.x, at.y, (int32_t)polygon->point_count, 0, -2}};
            add_score(c, score, &key, true);
        }
    }
}

/* Use the origin if it agrees with more objects of the layer than the best one. */
static void try_origin(const Compare *c, CpBoardPoint origin, Score *best)
{
    Score score = {origin, 0U, 0U};
    score_pads(c, &score);
    score_lines(c, &score);
    if (score.matched > best->matched) {
        best->matched = score.matched;
        best->origin = origin;
    }
    best->objects += score.objects;
}

/* KiCad 10 writes the origin that is saved in the board in its files, also when
 * the export uses the other one. So use the origin that agrees with the most
 * objects of a layer: none, the drill origin of the board, or the one from a
 * corner, which can find a drill origin that the board does not have now. The
 * comparison of all objects then finds each difference. */
static void find_origin(CpFabWork *work)
{
    Compare c = {work, NULL, 0U, false};
    const CpBoardPoint zero = {0, 0};
    CpBoardPoint saved = {0, 0};
    bool other = (bool)(cp_fab_drill_origin(work, &saved) && (saved.x != 0 || saved.y != 0));
    Score best = {zero, 0U, 0U};
    bool filled = true;
    for (size_t i = 0U; i < work->layer_count && best.matched == 0U && filled; ++i) {
        c.layer = &work->layers[i];
        c.row = (CpBoardLayer)i;
        filled = fill_table(&c);
        try_origin(&c, zero, &best);
        try_origin(&c, corner_origin(&c), &best);
        try_origin(&c, saved, &best);
    }
    work->origin = best.origin;
    /* When the board has no object to compare, both origins are possible. When it
     * has some and no origin agrees, the copper is another one. */
    bool compared = (bool)(best.objects > 0U || best.matched > 0U);
    work->origin_known = (bool)(!work->grid.incomplete && (compared || !other));
}

/* A file with fewer decimals has rounded coordinates. */
static bool exact_files(CpFabWork *work)
{
    bool exact = true;
    for (size_t i = 0U; i < work->layer_count; ++i) {
        if (work->layers[i].decimals < 6U) {
            cp_fab_block(&work->results, CP_FAB_COPPER, CP_FAB_ROUNDED_COORDINATES,
                         work->files.files[work->layers[i].file].name);
            exact = false;
        }
    }
    return exact;
}

static void compare_layers(CpFabWork *work)
{
    Compare c = {work, NULL, 0U, false};
    for (size_t i = 0U; i < work->layer_count; ++i) {
        c.layer = &work->layers[i];
        c.row = (CpBoardLayer)i;
        c.drawings = has_drawings(work, c.row);
        if (!cp_gerber_grid_build(&work->grid, &work->store, c.layer->first, c.layer->end,
                                  (int32_t)CP_GERBER_TOUCH_NM) || !fill_table(&c)) {
            work->grid.incomplete = true;
            return;
        }
        compare_tracks(&c);
        compare_zones(&c);
        compare_pads(&c);
        compare_rest(&c);
    }
}

/* Each check with positions of the board needs the origin of the files. */
static void block(CpFabWork *work, CpFabCode reason, const char *object)
{
    cp_fab_block(&work->results, CP_FAB_COPPER, reason, object);
    cp_fab_block(&work->results, CP_FAB_OUTLINE, reason, object);
}

void cp_fab_check_copper(CpFabWork *work)
{
    work->origin.x = 0;
    work->origin.y = 0;
    work->origin_known = false;
    if (!work->has_board) {
        block(work, CP_FAB_MISSING_INPUT, "--board");
        return;
    }
    if (!work->copper_ready || work->layer_count == 0U) {
        block(work, CP_FAB_BLOCKED_BY_FILE, "copper");
        cp_fab_block(&work->results, CP_FAB_DRILL, CP_FAB_BLOCKED_BY_FILE, "copper");
        return;
    }
    if (work->board.copper_count != work->layer_count) {
        cp_fab_file_fail(&work->results, CP_FAB_COPPER, CP_FAB_LAYER_ORDER, "board",
                         "It has another number of copper layers.");
        block(work, CP_FAB_BLOCKED_BY_FILE, "copper");
        cp_fab_block(&work->results, CP_FAB_DRILL, CP_FAB_BLOCKED_BY_FILE, "copper");
        return;
    }
    if (!exact_files(work)) {
        block(work, CP_FAB_ROUNDED_COORDINATES, "copper");
        cp_fab_block(&work->results, CP_FAB_DRILL, CP_FAB_ROUNDED_COORDINATES, "copper");
        return;
    }
    cp_fab_count(work, CP_FAB_COPPER, 0U);
    find_origin(work);
    /* Without an origin, the board has no pad, track or zone. All such copper of
     * the files is then extra at each origin. */
    compare_layers(work);
    if (work->grid.incomplete) {
        cp_fab_check_search(work);
        block(work, CP_FAB_LIMIT_REACHED, "copper");
        return;
    }
    if (!work->origin_known) {
        cp_fab_block(&work->results, CP_FAB_COPPER, CP_FAB_NOTHING_EXAMINED, "copper");
        cp_fab_block(&work->results, CP_FAB_OUTLINE, CP_FAB_NOTHING_EXAMINED, "copper");
        cp_fab_block(&work->results, CP_FAB_DRILL, CP_FAB_NOTHING_EXAMINED, "copper");
        return;
    }
    cp_fab_check_board_holes(work);
    cp_fab_check_board_outline(work);
}
