#include "route_own_testing.h"

/* An index without some tracks is the index of a board where they are deleted. */

enum {
    BOARDS = 40,
    LINES = 24,
    VIEW_CAP = 65536
};

static union {
    uint64_t align;
    unsigned char bytes[VIEW_CAP];
} space;
static uint64_t state;

static uint32_t draw(uint32_t limit)
{
    state = state * 6364136223846793005U + 1442695040888963407U;
    return (uint32_t)(state >> 33U) % limit;
}

/* A board with random tracks and vias. With a mask, it has only those with a bit. */
static size_t make_body(char *out, size_t size, uint32_t seed, uint32_t mask)
{
    static const char *const nets[] = {"A", "B", "C", ""};
    static const char *const layers[] = {"F.Cu", "In1.Cu", "B.Cu"};
    size_t used = (size_t)snprintf(out, size, "%s",
        PART("5 5", SMD("1", "0 0", "1 1", "A") SMD("2", "8 0", "1 1", "B") HOLE("3", "0 8", "C"))
        PART("20 5", SMD("1", "0 0", "1 1", "B") SMD("2", "8 8", "1 1", "A") HOLE("3", "0 8", "C"))
        "(gr_line (start 12 20) (end 14 22) (stroke (width 0.2) (type solid)) (layer \"F.Cu\")"
        " (uuid \"" UUID("e1") "\"))" FILLED("C", "B.Cu", ""));
    state = seed;
    for (uint32_t i = 0U; i < (uint32_t)LINES; ++i) {
        const uint32_t x = 1U + draw(38U);
        const uint32_t y = 1U + draw(28U);
        const uint32_t dx = draw(6U);
        const uint32_t dy = draw(6U);
        const char *net = nets[draw(4U)];
        const char *layer = layers[draw(3U)];
        const uint32_t kind = draw(4U);
        char one[320];
        if (kind == 0U) {
            (void)snprintf(one, sizeof one, "(via (at %u %u) (size 0.8) (drill 0.4) (layers \"F.Cu\" \"B.Cu\")"
                " (net \"%s\") (uuid \"00000000-0000-4000-8000-0000000001%02u\"))", x, y, net, i);
        } else if (kind == 1U) {
            (void)snprintf(one, sizeof one, "(arc (start %u %u) (mid %u.5 %u.5) (end %u %u) (width 0.25) (layer \"%s\")"
                " (net \"%s\") (uuid \"00000000-0000-4000-8000-0000000001%02u\"))", x, y, x, y, x + 1U, y, layer, net, i);
        } else {
            (void)snprintf(one, sizeof one, "(segment (start %u %u) (end %u %u) (width 0.25) (layer \"%s\")"
                " (net \"%s\") (uuid \"00000000-0000-4000-8000-0000000001%02u\"))", x, y, x + dx + 1U, y + dy, layer, net, i);
        }
        if ((mask & 1U << i) != 0U) {
            used += (size_t)snprintf(&out[used], size - used, "%s", one);
        }
    }
    return used;
}

/* The scene of the router as numbers, without those of the records. */
typedef struct {
    bool opened;
    char reason[40];
    uint32_t items;
    uint64_t hash;
    CpRouteBoardAnswer answers[3];
} Scene;

static void add_number(uint64_t *hash, int64_t value)
{
    cp_hash_fnv1a_update(hash, (const unsigned char *)&value, sizeof value);
}

static Scene read_scene(const CpBoardIndex *index)
{
    static const char *const names[] = {"A", "B", "C"};
    const CpDsnBoardRequest request = {NULL, {{0U, 0U}}, true};
    const CpRouteBoardSource source = {index, &rules, &board};
    const CpRouteBoardOptions options = usual_options();
    Scene scene = {0};
    scene.hash = CP_HASH_START;
    cp_error_clear(&error);
    scene.opened = cp_dsn_board_job(index, &rules, &request, &plan_memory.job, &board, &error)
        && cp_route_board_open(&work, &source, &options, &work_space, &scratch, &error)
        && cp_route_board_check(&work, &scratch, &error);
    (void)cp_copy(scene.reason, sizeof scene.reason, error.reason);
    if (!scene.opened) {
        return scene;
    }
    scene.items = work.item_count;
    for (uint32_t i = 0U; i < work.item_count; ++i) {
        const CpRouteItem *item = &work.items[i];
        add_number(&scene.hash, (int64_t)item->kind);
        add_number(&scene.hash, item->layers);
        add_number(&scene.hash, item->clearance);
        add_number(&scene.hash, item->shape.radius);
        add_number(&scene.hash, item->opening);
        for (uint32_t k = 0U; k < item->shape.count; ++k) {
            add_number(&scene.hash, item->shape.points[k].x);
            add_number(&scene.hash, item->shape.points[k].y);
        }
    }
    for (size_t i = 0U; i < 3U; ++i) {
        const CpRouteBoardNet net = {.net = cp_board_net_find(index, names[i])};
        scene.answers[i] = cp_route_board_answer(&work, &net);
    }
    return scene;
}

/* The lists of all nets: their counts, and the kind and number of each record. */
static uint64_t net_lists(const CpBoardIndex *index)
{
    uint64_t hash = CP_HASH_START;
    add_number(&hash, index->net_count);
    add_number(&hash, index->net_item_count);
    add_number(&hash, index->counts.connected);
    for (uint32_t i = 0U; i < index->net_count; ++i) {
        const CpBoardNet *net = &index->nets[i];
        add_number(&hash, net->item_count);
        add_number(&hash, net->track_count);
        add_number(&hash, net->via_count);
        for (uint32_t k = 0U; k < net->item_count; ++k) {
            add_number(&hash, (int64_t)index->net_items[net->first_item + k].kind);
            add_number(&hash, index->net_items[net->first_item + k].index);
        }
    }
    return hash;
}

static bool is_same(const Scene *first, const Scene *second)
{
    bool same = first->opened == second->opened && strcmp(first->reason, second->reason) == 0
        && first->items == second->items && first->hash == second->hash;
    for (size_t i = 0U; i < 3U; ++i) {
        const CpRouteBoardAnswer *one = &first->answers[i];
        const CpRouteBoardAnswer *other = &second->answers[i];
        same = same && one->state == other->state && one->doubt == other->doubt
            && one->missing == other->missing && one->by_zones == other->by_zones;
    }
    return same;
}

void test_views(void)
{
    static char body[TEXT_CAP];
    static CpRouteView view;
    static bool no_tracks[LINES];
    static bool no_vias[LINES];
    uint32_t opened = 0U;
    uint32_t refused = 0U;
    for (uint32_t seed = 1U; seed <= (uint32_t)BOARDS; ++seed) {
        const CpRouteMemory memory = {space.bytes, sizeof space.bytes};
        state = 1000U + seed;
        const uint32_t mask = seed == 1U ? UINT32_MAX : draw(1U << (uint32_t)LINES);
        (void)make_body(body, sizeof body, seed, mask);
        if (!open_text(body)) {
            check(false, "view: the board without the objects");
            continue;
        }
        const Scene wanted = read_scene(&board_index);
        const uint64_t lists = net_lists(&board_index);
        (void)make_body(body, sizeof body, seed, UINT32_MAX);
        if (!open_text(body)) {
            check(false, "view: the complete board");
            continue;
        }
        /* The last two digits of the UUID are the number. */
        for (uint32_t i = 0U; i < board_index.counts.tracks; ++i) {
            const char *uuid = &board_index.text[board_index.tracks[i].source.uuid.start + 34U];
            no_tracks[i] = (mask & 1U << ((uint32_t)(uuid[0] - '0') * 10U + (uint32_t)(uuid[1] - '0'))) == 0U;
        }
        for (uint32_t i = 0U; i < board_index.counts.vias; ++i) {
            const char *uuid = &board_index.text[board_index.vias[i].source.uuid.start + 34U];
            no_vias[i] = (mask & 1U << ((uint32_t)(uuid[0] - '0') * 10U + (uint32_t)(uuid[1] - '0'))) == 0U;
        }
        const uint64_t before = net_lists(&board_index);
        check(cp_route_view_make(&board_index, no_tracks, no_vias, &memory, &view, &error), "view: make");
        check(net_lists(&view.index) == lists && net_lists(&board_index) == before && view.index.items == NULL
              && view.index.counts.items == 0U, "view: the lists of the nets");
        const Scene found = read_scene(&view.index);
        check(is_same(&wanted, &found), "view: the same scene as without the objects");
        opened += found.opened ? 1U : 0U;
        refused += found.opened ? 0U : 1U;
        for (uint32_t i = 0U; i < view.index.counts.tracks; ++i) {
            const CpBoardRef ref = {CP_BOARD_KIND_TRACK, i};
            const uint32_t source = cp_route_view_source(&view, ref).index;
            check(!no_tracks[source] && board_index.tracks[source].source.start == view.index.tracks[i].source.start,
                  "view: the number in the first index");
        }
        for (uint32_t i = 0U; i < view.index.counts.vias; ++i) {
            const CpBoardRef ref = {CP_BOARD_KIND_VIA, i};
            const uint32_t source = cp_route_view_source(&view, ref).index;
            check(!no_vias[source] && board_index.vias[source].source.start == view.index.vias[i].source.start,
                  "view: the number of a via in the first index");
        }
        const CpBoardRef pad = {CP_BOARD_KIND_PAD, 1U};
        const CpBoardRef no_track = {CP_BOARD_KIND_TRACK, view.index.counts.tracks};
        const CpBoardRef no_via = {CP_BOARD_KIND_VIA, view.index.counts.vias};
        check(cp_route_view_source(&view, pad).index == 1U
              && cp_route_view_source(&view, no_track).index == no_track.index
              && cp_route_view_source(&view, no_via).index == no_via.index, "view: another record");
        const CpRouteMemory small = {space.bytes, 64U};
        check(!cp_route_view_make(&board_index, no_tracks, no_vias, &small, &view, &error)
              && strcmp(error.reason, "limit_exceeded") == 0, "view: small memory");
    }
    check(opened >= 5U && refused >= 5U, "view: boards with and without a short circuit");
}
