#include "route_own_testing.h"

/* Moves of own tracks. */

static char after[TEXT_CAP];

/* Copy the board without its own objects, so that two boards can be compared. */
static size_t foreign_text(char *out)
{
    size_t used = 0U;
    size_t at = 0U;
    while (at < workspace.len) {
        size_t next = at;
        for (uint32_t i = 0U; i < board_index.counts.tracks; ++i) {
            next = own.tracks[i] != CP_BOARD_NONE && board_index.tracks[i].source.start == at
                ? board_index.tracks[i].source.end : next;
        }
        for (uint32_t i = 0U; i < board_index.counts.vias; ++i) {
            next = own.vias[i] != CP_BOARD_NONE && board_index.vias[i].source.start == at
                ? board_index.vias[i].source.end : next;
        }
        if (next != at) {
            at = next;
            continue;
        }
        if (strchr(" \n\t", workspace.data[at]) == NULL) {
            out[used] = workspace.data[at];
            used++;
        }
        at++;
    }
    out[used] = '\0';
    return used;
}

static void test_move(void)
{
    if (!start_board(CROSS)) {
        return;
    }
    check(route_own("A") && own.count == 1U && own_of("A") == 1U, "move: the first net is own");
    check(record.state == CP_ROUTE_RECORD_GOOD && record.route_count == 1U, "move: the record");
    (void)foreign_text(kept_text);
    tasks[0] = front_task("B");
    check(run_tasks(1U), "move: run");
    check(tasks[0].answer.state == CP_ROUTE_NET_COMPLETE && tasks[0].moved == 1U && tasks[0].added,
          "move: the second net has a way");
    check(plan.moved_count == 1U && plan.moved[cp_board_net_find(&board_index, "A")],
          "move: the first net moved");
    check(apply_plan(), "move: apply");
    (void)foreign_text(after);
    check(strcmp(kept_text, after) == 0, "move: no other object changed");
    check(is_complete("A") && is_complete("B") && own_of("A") >= 3U && own_of("B") >= 1U,
          "move: both nets are complete");
    check(own.lost.missing == 0U && own.lost.changed == 0U && record.route_count == 2U,
          "move: the record is that of the new board");
}

/* A track of a person stays, also when the record is not there. */
static void test_no_record(void)
{
    if (!start_board(CROSS) || !route_own("A")) {
        check(false, "no record: the first net");
        return;
    }
    record_len = 0U;
    check(read_own() && own.count == 0U && record.state == CP_ROUTE_RECORD_NONE,
          "no record: nothing is own");
    tasks[0] = front_task("B");
    check(run_tasks(1U) && tasks[0].answer.state == CP_ROUTE_NET_OPEN && tasks[0].moved == 0U
          && !tasks[0].added, "no record: the second net stays open");
    check(tasks[0].blockers_known && tasks[0].blocker_count == 1U
          && tasks[0].blockers[0].kind == CP_ROUTE_ON_BOARD
          && tasks[0].blockers[0].ref.kind == CP_BOARD_KIND_TRACK, "no record: the object in the way");
    keep_text();
    check(is_unchanged(), "no record: no edit");
}

/* The moved net has no other way, so all stays. */
static void test_no_way_back(void)
{
    if (!start_board(CLOSED) || !route_own("A")) {
        check(false, "no way back: the first net");
        return;
    }
    keep_text();
    tasks[0] = front_task("B");
    check(run_tasks(1U) && tasks[0].answer.state == CP_ROUTE_NET_OPEN && tasks[0].moved == 0U
          && plan.moved_count == 0U && tasks[0].limit == CP_ROUTE_LIMIT_NONE, "no way back: the second net stays open");
    /* B has its place then, so A cannot remove it again. The board is read for the start, one change and the way back. */
    check(plan.opens == 3U, "no way back: a net moves one time");
    check(is_unchanged(), "no way back: no edit");
    check(is_complete("A"), "no way back: the first net is complete");
}

/* The tasks of one call can move each other too. */
static void test_new_copper(void)
{
    if (!start_board(CROSS)) {
        return;
    }
    tasks[0] = front_task("A");
    tasks[1] = front_task("B");
    check(run_tasks(2U) && tasks[0].answer.state == CP_ROUTE_NET_COMPLETE
          && tasks[1].answer.state == CP_ROUTE_NET_COMPLETE && tasks[1].moved == 1U
          && tasks[0].added && tasks[1].added, "new copper: the first task moves");
    check(apply_plan() && own_of("A") >= 3U && record.route_count == 2U && is_complete("A")
          && is_complete("B"), "new copper: both are own");
}

/* The names of the objects in the way: the net of new copper, and the track in the index of the caller, also when a
 * track before it is gone. */
static void test_blockers(void)
{
    if (!start_board(CLOSED PADS("RD", "D", "13 2", "18 2"))) {
        return;
    }
    tasks[0] = front_task("D");
    tasks[1] = front_task("A");
    tasks[2] = front_task("B");
    check(run_tasks(3U) && tasks[2].answer.state == CP_ROUTE_NET_OPEN && tasks[2].blockers_known
          && tasks[2].blocker_count == 1U && tasks[2].blockers[0].kind == CP_ROUTE_ON_NEW
          && tasks[2].blockers[0].ref.index == cp_board_net_find(&board_index, "A"), "blockers: new copper");
    if (!start_board(CROSS PADS("RD", "D", "17 2", "17 5") WALL("15.5 0.6", "15.5 3.5", "03")) || !route_own("A")) {
        check(false, "blockers: the first net");
        return;
    }
    check(add_text(WALL("15.5 3.5", "19.4 3.5", "09")) && own_of("A") == 1U, "blockers: one more track");
    tasks[0] = front_task("B");
    tasks[1] = front_task("D");
    check(run_tasks(2U) && tasks[0].moved == 1U && tasks[1].answer.state == CP_ROUTE_NET_OPEN
          && tasks[1].blockers_known && tasks[1].blocker_count == 1U
          && tasks[1].blockers[0].kind == CP_ROUTE_ON_BOARD && tasks[1].blockers[0].ref.kind == CP_BOARD_KIND_TRACK
          && tasks[1].blockers[0].ref.index == board_index.counts.tracks - 1U, "blockers: the number of the track");
}

/* A change for the first task is good, a change for the second one is not good, and the last task needs none. Only
 * the second one goes back. A and its walls divide the board, and C has walls too, so C can never have a way. */
static void test_two_changes(void)
{
    if (!start_board(CROSS PADS("RC", "C", "3 3", "3 13") PADS("RD", "D", "13 14.5", "18 14.5")
                     WALL("3 0.6", "3 1.9", "03") WALL("3 14.1", "3 15.4", "04")) || !route_own("A")) {
        check(false, "two changes: the first net");
        return;
    }
    tasks[0] = front_task("B");
    tasks[1] = front_task("C");
    tasks[2] = front_task("D");
    check(run_tasks(3U) && tasks[0].answer.state == CP_ROUTE_NET_COMPLETE && tasks[0].moved == 1U && tasks[0].added
          && tasks[1].answer.state == CP_ROUTE_NET_OPEN && tasks[1].moved == 0U && !tasks[1].added
          && tasks[1].limit == CP_ROUTE_LIMIT_NONE
          && tasks[2].answer.state == CP_ROUTE_NET_COMPLETE && tasks[2].moved == 0U && tasks[2].added
          && plan.moved_count == 1U && plan.opens > 3U, "two changes: the first one stays");
    check(apply_plan() && is_complete("A") && is_complete("B") && is_complete("D") && !is_complete("C")
          && record.route_count == 3U,
          "two changes: the new board");
}

/* Route a net with the names of its two pads in the request. */
static bool route_pads(const char *net)
{
    const CpBoardNet *of = &board_index.nets[cp_board_net_find(&board_index, net)];
    const uint32_t pads[2] = {board_index.net_items[of->first_item].index,
                              board_index.net_items[of->first_item + 1U].index};
    tasks[0] = front_task(net);
    tasks[0].net.pads = pads;
    tasks[0].net.pad_count = 2U;
    return run_tasks(1U) && tasks[0].answer.state == CP_ROUTE_NET_COMPLETE && apply_plan();
}

/* When a person touched the track, or put something on the net that needs it, it stays. */
static void test_person(void)
{
    static const struct {
        const char *from;
        const char *to;
        const char *label;
        uint32_t own;
    } cases[] = {
        {"(width 0.25)\n\t\t(layer", "(width 0.3)\n\t\t(layer", "person: another width", 0U},
        {"\n\t(segment\n", "\n\t(segment (locked yes)\n", "person: a lock", 0U},
        {"(kicad_pcb", "(kicad_pcb " PADS("RA", "C", "2 14", "5 14"), "person: a second footprint RA", 1U},
        {"\"RA\"", "\"RX\"", "person: another name of the footprint", 1U},
        {"\n\t(segment\n", "\n(segment (start 8 8) (end 8 9.5) (width 0.25) (layer \"F.Cu\") (net \"A\")"
            " (uuid \"" UUID("77") "\"))\n\t(segment\n", "person: a branch to nothing", 1U},
        {"\n\t(segment\n", "\n(via (at 8 8) (size 0.8) (drill 0.4) (layers \"F.Cu\" \"B.Cu\") (net \"A\")"
            " (uuid \"" UUID("78") "\"))\n\t(segment\n", "person: a via on the track", 1U}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const bool second = strstr(cases[i].label, "second") != NULL;
        if (!start_board(CROSS) || !route_pads("A") || !person(cases[i].from, cases[i].to)) {
            check(false, cases[i].label);
            continue;
        }
        keep_text();
        tasks[0] = front_task("B");
        const bool done = run_tasks(1U);
        check(done && own.count == cases[i].own, cases[i].label);
        if (second) {
            /* Only the pads of the net count for the name of a pad. */
            check(tasks[0].answer.state == CP_ROUTE_NET_COMPLETE, cases[i].label);
            continue;
        }
        check(tasks[0].answer.state == CP_ROUTE_NET_OPEN && tasks[0].moved == 0U && is_unchanged(),
              cases[i].label);
    }
}

/* A person removed the net of one track. KiCad gives it the net of the other tracks again, so the net is
 * still connected there. The check does not see that. So this net does not move: it could lose the
 * connection, and no answer would show it. */
static void test_uncertain(void)
{
    static const char body[] = CROSS PADS("RC", "C", "5 12", "15 12.5") WALL("0.6 12", "3.9 12", "05")
        WALL("16.1 12.5", "19.4 12.5", "06");
    if (!start_board(body) || !route_own("C") || own_of("C") < 2U) {
        check(false, "uncertain: the first net");
        return;
    }
    check(person("(net \"C\")\n\t\t(uuid", "(net \"\")\n\t\t(uuid") && own_of("C") > 0U
          && state_of("C").state == CP_ROUTE_NET_OPEN, "uncertain: the check does not see the connection");
    keep_text();
    tasks[0] = front_task("B");
    check(run_tasks(1U) && tasks[0].answer.state == CP_ROUTE_NET_OPEN && tasks[0].moved == 0U
          && is_unchanged(), "uncertain: the net stays");
}

/* A net that is not complete does not move: the two named pads of A are connected, and the other ones are not. */
static void test_not_complete(void)
{
    uint32_t pads[2] = {0U, 1U};
    if (!start_board(CROSS PADS("RE", "A", "2 2", "2 14"))) {
        return;
    }
    tasks[0] = front_task("A");
    tasks[0].net.pads = pads;
    tasks[0].net.pad_count = 2U;
    check(run_tasks(1U) && tasks[0].answer.state == CP_ROUTE_NET_JOINED && apply_plan() && own_of("A") == 1U,
          "not complete: the first net");
    keep_text();
    tasks[0] = front_task("B");
    check(run_tasks(1U) && tasks[0].answer.state == CP_ROUTE_NET_OPEN && tasks[0].moved == 0U && is_unchanged(),
          "not complete: the net stays");
}

/* The request of the moved net stays: its layers, its widths and its pads. */
static void test_request(void)
{
    if (!start_board(CROSS)) {
        return;
    }
    uint32_t pads[2] = {0U, 1U};
    tasks[0] = front_task("A");
    tasks[0].net.width = MM(0.6);
    tasks[0].net.min_width = MM(0.4);
    tasks[0].net.pads = pads;
    tasks[0].net.pad_count = 2U;
    tasks[0].net.via_in_pad = true;
    check(run_tasks(1U) && tasks[0].answer.state == CP_ROUTE_NET_COMPLETE && apply_plan(),
          "request: the first net");
    const CpRouteRecordRoute *route = &record.routes[0];
    check(route->width == MM(0.6) && route->min_width == MM(0.4) && route->no_vias
          && route->via_in_pad && route->pad_count == 2U && route->layer_count == 1U
          && strcmp(record.names[route->first_pad], "RA.1") == 0
          && strcmp(record.names[route->first_pad + 1U], "RA.2") == 0
          && strcmp(record.names[route->first_layer], "F.Cu") == 0, "request: in the record");
    /* On all layers, B would not need the change. */
    tasks[0] = front_task("B");
    check(run_tasks(1U) && tasks[0].moved == 1U && plan.requests[0].net.min_width == MM(0.4)
          && plan.requests[0].net.via_in_pad && plan.requests[0].net.no_vias && apply_plan(), "request: the move");
    const uint32_t net = cp_board_net_find(&board_index, "A");
    bool good = own_of("A") > 1U;
    for (uint32_t i = 0U; i < board_index.counts.tracks; ++i) {
        const CpBoardSegment *track = &board_index.tracks[i];
        good = good && (track->net != net || (track->layer == 0U && track->width == MM(0.6)));
    }
    check(good && board_index.counts.vias == 0U, "request: the new way obeys it");
    check(record.route_count == 2U && record.routes[0].width == MM(0.6)
          && record.routes[0].pad_count == 2U, "request: it stays in the record");
}

/* Change the text of the record. */
static bool edit_record(const char *from, const char *to)
{
    static char text[RECORD_CAP];
    record_text[record_len] = '\0';
    const char *found = strstr(record_text, from);
    if (found == NULL) {
        check(false, from);
        return false;
    }
    const int size = snprintf(text, sizeof text, "%.*s%s%s", (int)(found - record_text), record_text, to,
                              found + strlen(from));
    record_len = size > 0 && size < (int)RECORD_CAP ? (size_t)size : 0U;
    (void)memcpy(record_text, text, record_len + 1U);
    return read_own() && record.state == CP_ROUTE_RECORD_GOOD;
}

/* A net stays when one of its requests cannot run again. A request without own copper does not count. */
static void test_names(void)
{
    static const struct {
        const char *board_from;
        const char *board_to;
        const char *record_from;
        const char *record_to;
        const char *label;
        bool moves;
    } cases[] = {
        {NULL, NULL, "\"F.Cu\"]", "\"In9.Cu\"]", "names: a layer that does not exist", false},
        {NULL, NULL, "\"F.Cu\"]", "\"B.Cu\",\"F.Cu\"]", "names: two layers", true},
        {NULL, NULL, "\"RA.2\"", "\"RA.3\"", "names: a pad that does not exist", false},
        {NULL, NULL, "\"RA.2\"", "\"RA2\"", "names: no point", false},
        {NULL, NULL, "\"RA.2\"", "\"XA.2\"", "names: another first letter", false},
        {NULL, NULL, "\"RA.2\"", "\"R.2\"", "names: a part of the reference", false},
        {NULL, NULL, "\"routes\":[", "\"routes\":[{\"net\":\"A\",\"request\":{\"pads\":[\"X.1\",\"X.2\"],\"layers\":[],"
            "\"width\":0,\"min_width\":0,\"no_vias\":false,\"via_in_pad\":false},\"tracks\":[{\"uuid\":\"" UUID("90")
            "\",\"layer\":\"F.Cu\",\"from\":[1,1],\"to\":[2,2],\"width\":250000}],\"vias\":[]},",
            "names: a request without own copper", true},
        {"\n\t(segment\n", PADS("RA", "A", "5 8", "15 8") "\n\t(segment\n", NULL, NULL, "names: a doubled name", false},
        {"\n\t(segment\n", PADS("RE", "A", "5 8", "15 8") "\n\t(segment\n", NULL, NULL, "names: more pads at one place", true},
        {"\n\t(segment\n", " (zone (net \"A\") (layer \"F.Cu\") (uuid \"" UUID("f2") "\") (hatch edge 0.5)"
            " (attr (teardrop (type padvia))) (connect_pads yes (clearance 0)) (min_thickness 0.1)"
            " (fill yes (thermal_gap 0.5) (thermal_bridge_width 0.5)) (polygon (pts (xy 5 7.8) (xy 5.8 7.8)"
            " (xy 5.8 8.2) (xy 5 8.2))) (filled_polygon (layer \"F.Cu\") (pts (xy 5 7.8) (xy 5.8 7.8) (xy 5.8 8.2)"
            " (xy 5 8.2))))\n\t(segment\n", NULL, NULL, "names: a teardrop", false}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        if (!start_board(CROSS) || !route_pads("A")
            || (cases[i].board_from != NULL && !person(cases[i].board_from, cases[i].board_to))
            || (cases[i].record_from != NULL && !edit_record(cases[i].record_from, cases[i].record_to))) {
            check(false, cases[i].label);
            continue;
        }
        keep_text();
        tasks[0] = front_task("B");
        check(is_complete("A") && own_of("A") == 1U && run_tasks(1U)
              && (tasks[0].answer.state == CP_ROUTE_NET_COMPLETE) == cases[i].moves
              && tasks[0].moved == (cases[i].moves ? 1U : 0U), cases[i].label);
        check(cases[i].moves || is_unchanged(), cases[i].label);
    }
}

/* All requests of a net run again: those of the record, and those of an earlier task. */
static void test_requests(void)
{
    static const char body[] = CROSS PADS("RC", "A", "5 14", "15 14");
    const uint32_t first[2] = {0U, 1U};
    const uint32_t second[2] = {0U, 4U};
    for (uint32_t kind = 0U; kind < 2U; ++kind) {
        if (!start_board(body)) {
            return;
        }
        tasks[0] = front_task("A");
        tasks[0].net.pads = first;
        tasks[0].net.pad_count = 2U;
        check(run_tasks(1U) && tasks[0].answer.state == CP_ROUTE_NET_JOINED && apply_plan(),
              "requests: the first pads");
        tasks[0] = front_task("A");
        tasks[0].net.pads = second;
        tasks[0].net.pad_count = 2U;
        tasks[1] = front_task("A");
        check(run_tasks(1U) && tasks[0].answer.state == CP_ROUTE_NET_JOINED && apply_plan()
              && record.route_count == 2U, "requests: the next pads");
        tasks[0] = front_task("A");
        tasks[1] = front_task("B");
        const bool done = kind == 0U ? run_tasks(2U) && apply_plan() : route_own("A") && route_own("B");
        check(done && is_complete("A") && is_complete("B") && record.route_count == 4U
              && own.lost.missing == 0U, "requests: the net is complete after the move");
    }
}

/* An own via goes with its net. B needs the only place where A can change its layer, so A changes it at
 * another place. */
static void test_vias(void)
{
    static const char body[] = PADS("RB", "B", "10 4", "10 12")
        PART("5 8", SMD("1", "0 0", "1 1", "A") "(pad \"2\" smd rect (at 10 0) (size 1 1) (layers \"B.Cu\") (net \"A\"))")
        PADS("RC", "C", "14 2", "18 2")
        TRACK("10.9 0.6", "10.9 15.4", "0.25", "F.Cu", "W", UUID("01")) TRACK("9 0.6", "9 15.4", "0.25", "B.Cu", "W", UUID("02"))
        WALL("0.6 8", "3.9 8", "03");
    for (uint32_t kind = 0U; kind < 2U; ++kind) {
        if (!start_board(body)) {
            return;
        }
        tasks[0] = any_task("A");
        tasks[0].net.layers = 9U;
        check(run_tasks(1U) && tasks[0].answer.state == CP_ROUTE_NET_COMPLETE && apply_plan()
              && board_index.counts.vias == 1U && own.vias[0] != CP_BOARD_NONE, "vias: the first net");
        if (kind == 1U) {
            check(person("(drill 0.4)", "(drill 0.45)"), "vias: a person changes the via");
        }
        const CpBoardPoint old = board_index.vias[0].position;
        (void)foreign_text(kept_text);
        tasks[0] = front_task("B");
        check(run_tasks(1U) && apply_plan(), "vias: the second net");
        (void)foreign_text(after);
        const CpBoardPoint new = board_index.vias[0].position;
        /* The via of the person stays, and A gets one more via. */
        check(strcmp(kept_text, after) == 0 && board_index.counts.vias == 1U + kind && is_complete("A")
              && is_complete("B") && tasks[0].moved == 1U && (old.x != new.x || old.y != new.y) == (kind == 0U)
              && (own.vias[0] != CP_BOARD_NONE) == (kind == 0U), "vias: only an own via moves");
        const uint32_t count = own_of("A");
        const uint32_t with = own.vias[0] != CP_BOARD_NONE || own.vias[board_index.counts.vias - 1U] != CP_BOARD_NONE ? 1U : 0U;
        check(with == 1U && route_own("C") && own_of("A") == count && own.count == record.object_count,
              "vias: the record keeps a net that stays");
    }
}

/* A crosses a wall on the back with two vias and a short track. B must cross all of them, because it does not fit
 * between the vias. */
static void test_via_in_way(void)
{
    static const char body[] = PADS("RB", "B", "10 4", "10 12")
        PART("0 0", "(pad \"1\" smd rect (at 5 8) (size 1 1) (layers \"B.Cu\") (net \"A\"))"
             "(pad \"2\" smd rect (at 15 8) (size 1 1) (layers \"B.Cu\") (net \"A\"))")
        TRACK("10 0.6", "10 15.4", "0.15", "B.Cu", "W", UUID("01"))
        TRACK("8.6 0.6", "8.6 15.4", "0.15", "F.Cu", "W", UUID("02")) TRACK("11.4 0.6", "11.4 15.4", "0.15", "F.Cu", "W", UUID("03"));
    if (!start_board(body)) {
        return;
    }
    tasks[0] = any_task("A");
    tasks[0].net.layers = 9U;
    check(run_tasks(1U) && tasks[0].answer.state == CP_ROUTE_NET_COMPLETE && apply_plan()
          && board_index.counts.vias == 2U, "via in the way: the first net");
    tasks[0] = front_task("B");
    check(run_tasks(1U) && tasks[0].answer.state == CP_ROUTE_NET_COMPLETE && tasks[0].moved == 1U && apply_plan()
          && is_complete("A") && is_complete("B") && board_index.counts.vias == 2U && own.vias[0] != CP_BOARD_NONE
          && own.vias[1] != CP_BOARD_NONE, "via in the way: it moves");
    check(own.count == record.object_count && own.lost.missing == 0U, "via in the way: the record has no old via");
}

/* A state is worse when one net, one connection or one doubt is worse. */
static void test_worse(void)
{
    if (!start_board(CROSS) || !route_own("A")) {
        check(false, "worse: the first net");
        return;
    }
    tasks[0] = front_task("B");
    check(run_tasks(1U) && cp_route_plan_is_as_good(&plan, &plan.found), "worse: the same state");
    const uint32_t net = cp_board_net_find(&board_index, "A");
    uint32_t *const values[] = {&plan.found.near_vias, &plan.found.near_rings, &plan.found.open[net],
                                &plan.found.alone[net]};
    for (size_t i = 0U; i < sizeof values / sizeof values[0]; ++i) {
        (*values[i])++;
        check(!cp_route_plan_is_as_good(&plan, &plan.best), "worse: a number");
        (*values[i])--;
    }
    check(cp_route_plan_is_as_good(&plan, &plan.best), "worse: as before");
    /* The pads 0 and 1 are those of A. */
    const uint32_t part = plan.found.parts[1];
    check(part == plan.found.parts[0], "worse: one part");
    plan.found.parts[1] = 1U;
    check(!cp_route_plan_is_as_good(&plan, &plan.best), "worse: two pads are not connected any more");
    plan.found.parts[1] = CP_BOARD_NONE;
    check(!cp_route_plan_is_as_good(&plan, &plan.best), "worse: a pad without a part");
    plan.found.parts[1] = part;
    plan.best.parts[1] = CP_BOARD_NONE;
    check(cp_route_plan_is_as_good(&plan, &plan.best), "worse: a pad that had no part before");
    /* A pad of the job without a part, and one that is no pad of the board. */
    CpBoardRef *const sources = (CpBoardRef *)plan.board.pad_sources;
    const uint32_t old_part = plan.work.parts[0];
    const CpBoardRef old_source = sources[1];
    plan.work.parts[0] = CP_BOARD_NONE;
    sources[1].kind = CP_BOARD_KIND_SHAPE;
    cp_route_plan_facts(&plan);
    check(plan.found.parts[old_source.index] == CP_BOARD_NONE && plan.found.parts[sources[0].index] == CP_BOARD_NONE
          && plan.found.parts[sources[2].index] != CP_BOARD_NONE, "worse: pads without a part");
    plan.work.parts[0] = old_part;
    sources[1] = old_source;
    plan.work.facts.near_vias = 3U;
    plan.work.facts.near_rings = 4U;
    cp_route_plan_facts(&plan);
    cp_route_plan_copy_facts(&plan, &plan.found, &plan.best);
    check(plan.best.near_vias == 3U && plan.best.near_rings == 4U, "worse: the doubts of the check");
}

/* One change removes at most 24 nets. All of them are between the two pads of B. */
static void test_many_nets(void)
{
    static char body[TEXT_CAP];
    for (uint32_t nets = (uint32_t)CP_ROUTE_MOVE_NETS; nets <= (uint32_t)CP_ROUTE_MOVE_NETS + 1U; ++nets) {
        size_t used = (size_t)snprintf(body, sizeof body, "%s", PADS("RB", "B", "10 1", "10 15")
            TRACK("8.4 0.6", "8.4 15.4", "0.25", "F.Cu", "W", UUID("01")) TRACK("11.6 0.6", "11.6 15.4", "0.25", "F.Cu", "W", UUID("02")));
        used += (size_t)snprintf(&body[used], sizeof body - used, "(footprint \"T:P\" (layer \"F.Cu\") (at 0 0)"
            " (property \"Reference\" \"RA\" (at 0 0) (layer \"F.SilkS\"))");
        for (uint32_t i = 0U; i < nets; ++i) {
            for (uint32_t side = 0U; side < 2U; ++side) {
                used += (size_t)snprintf(&body[used], sizeof body - used, "(pad \"%u\" smd rect (at %u %.1f) (size 0.2 0.2)"
                    " (layers \"F.Cu\") (net \"N%u\"))", 2U * i + side + 1U, side == 0U ? 9U : 11U, 2.0 + 0.5 * i, i);
            }
        }
        (void)snprintf(&body[used], sizeof body - used, ")");
        if (!start_board(body)) {
            check(false, "many nets: the board");
            return;
        }
        for (uint32_t i = 0U; i < nets; ++i) {
            char name[8];
            (void)snprintf(name, sizeof name, "N%u", i);
            check(route_own(name), "many nets: the first nets");
        }
        keep_text();
        tasks[0] = front_task("B");
        check(run_tasks(1U) && tasks[0].answer.state == CP_ROUTE_NET_OPEN && tasks[0].blockers_known
              && tasks[0].blocker_count == nets && tasks[0].moved == 0U && is_unchanged(), "many nets: B stays open");
        /* Above the limit, the board is only read at the start and to go back. */
        const bool permitted = nets == (uint32_t)CP_ROUTE_MOVE_NETS;
        check((plan.opens > 2U) == permitted
              && tasks[0].limit == (permitted ? CP_ROUTE_LIMIT_NONE : CP_ROUTE_LIMIT_NETS), "many nets: the limit");
    }
}

/* All edits and the complete record, or a refusal. */
static void test_space(void)
{
    static CpBoardOp few_ops[64];
    static CpObjectSpec few_specs[64];
    static char names[8192];
    if (!start_board(CROSS) || !route_own("A")) {
        check(false, "space: the first net");
        return;
    }
    const size_t record_before = record_len;
    tasks[0] = front_task("B");
    uint32_t wanted = 0U;
    check(run_tasks(1U) && make_batch(&wanted) && wanted > 2U, "space: the plan");
    for (uint32_t count = 0U; count <= wanted; ++count) {
        CpRouteBoardEdits edits = {few_ops, few_specs, count, names, sizeof names, 0U};
        const bool good = cp_route_plan_edits(&plan, &edits, &error);
        check(good == (count == wanted) && edits.count == (good ? wanted : 0U)
              && (good || strcmp(error.reason, "limit_exceeded") == 0), "space: the edits");
    }
    for (size_t size = 0U; size < 400U; size += 10U) {
        CpRouteBoardEdits edits = {few_ops, few_specs, 64U, names, size, 0U};
        (void)memset(names, 0x5A, sizeof names);
        const bool good = cp_route_plan_edits(&plan, &edits, &error);
        for (size_t i = size; i < sizeof names; ++i) {
            check(names[i] == 0x5A, "space: a text after the end");
        }
        check(good ? edits.count == wanted : edits.count == 0U && strcmp(error.reason, "limit_exceeded") == 0,
              "space: the names");
    }
    const size_t space = record_space;
    bool done = false;
    uint32_t refused = 0U;
    for (record_space = 64U; !done && record_space < space; record_space += record_space / 4U) {
        done = make_record();
        refused += done ? 0U : 1U;
        check(done || strcmp(error.reason, "limit_exceeded") == 0, "space: the record");
    }
    check(done && refused > 3U && record_len > record_before, "space: the record with sufficient memory");
    /* The arrays fit now. Each smaller space for the texts stops at another text. */
    size_t least = record_space / 2U;
    while (record_space - least > 1U) {
        const size_t middle = least + (record_space - least) / 2U;
        const size_t most = record_space;
        record_space = middle;
        if (make_record()) {
            continue;
        }
        least = middle;
        record_space = most;
    }
    for (uint32_t i = 0U; i < 120U; ++i) {
        record_space--;
        check(!make_record() && strcmp(error.reason, "limit_exceeded") == 0, "space: a text of the record");    }
    record_space = space;
    /* The batch must have a change of the correct type for each new object. */
    check(plan_batch.count == wanted, "space: the batch");
    CpBatchPatch *last = &plan_batch.patches[plan_batch.count - 1U];
    const CpBatchPatch kept = *last;
    last->type = kept.type == CP_NAME_VIA ? CP_NAME_SEGMENT : CP_NAME_VIA;
    check(!make_record() && strcmp(error.reason, "invalid_route_batch") == 0, "space: a change of another type");
    *last = kept;
    last->action = CP_BATCH_DELETED;
    check(!make_record() && strcmp(error.reason, "invalid_route_batch") == 0, "space: a deletion");
    *last = kept;
    check(make_record() && read_own() && record.route_count == 2U, "space: the correct batch");
}

/* C has a narrow track in the same call. The board is read again for the move of A, and the check then still
 * accepts this width. */
static void test_narrow_task(void)
{
    if (!start_board(CROSS PADS("RC", "C", "13 2", "18 2")) || !route_own("A")) {
        check(false, "narrow: the first net");
        return;
    }
    tasks[0] = front_task("C");
    tasks[0].net.width = MM(0.2);
    tasks[0].net.min_width = MM(0.2);
    tasks[1] = front_task("B");
    check(run_tasks(2U) && tasks[0].answer.state == CP_ROUTE_NET_COMPLETE
          && tasks[1].answer.state == CP_ROUTE_NET_COMPLETE && tasks[1].moved == 1U && plan.opens > 1U,
          "narrow: the width stays permitted");
    check(apply_plan() && is_complete("A") && is_complete("B") && record.route_count == 3U, "narrow: the new board");
}

/* A record that cannot be used stays, and a record needs the batch of its plan. */
static void test_no_new_record(void)
{
    if (!start_board(CROSS) || !route_own("A")) {
        check(false, "no new record: the first net");
        return;
    }
    tasks[0] = front_task("B");
    check(run_tasks(1U) && !make_record() && strcmp(error.reason, "invalid_route_batch") == 0,
          "no new record: the batch of another plan");
    /* A file that cannot be read now can be good later. So nothing is routed without a record. */
    record.state = CP_ROUTE_RECORD_UNREADABLE;
    tasks[0] = front_task("B");
    check(!run_tasks(1U) && strcmp(error.reason, "record_unreadable") == 0 && !plan.done, "no new record: not readable");
    record.state = CP_ROUTE_RECORD_GOOD;
    tasks[0] = front_task("B");
    check(run_tasks(1U), "no new record: readable again");
    record.state = CP_ROUTE_RECORD_INVALID;
    check(!make_record() && strcmp(error.reason, "record_unusable") == 0, "no new record: not usable");
    plan.done = false;
    check(!make_record() && strcmp(error.reason, "not_checked") == 0, "no new record: no plan");
}

/* ---- Random boards ------------------------------------------------------------------------- */

enum {
    RANDOM_BOARDS = 7,
    RANDOM_NETS = 7
};

static uint64_t seed_now;

static uint32_t draw(uint32_t limit)
{
    seed_now = seed_now * 6364136223846793005U + 1442695040888963407U;
    return (uint32_t)(seed_now >> 33U) % limit;
}

/* Each net has two or three pads in the cells of a grid. */
static void make_random(char *out, size_t size, uint32_t seed)
{
    static const char *const nets[RANDOM_NETS] = {"A", "B", "C", "D", "E", "G", "H"};
    bool used[8][6] = {{false}};
    size_t length = 0U;
    seed_now = seed;
    out[0] = '\0';
    for (uint32_t i = 0U; i < (uint32_t)RANDOM_NETS; ++i) {
        const uint32_t pads = 2U + draw(2U);
        length += (size_t)snprintf(&out[length], size - length, "(footprint \"T:P\" (layer \"F.Cu\") (at 0 0)"
            " (property \"Reference\" \"R%s\" (at 0 0) (layer \"F.SilkS\"))", nets[i]);
        for (uint32_t k = 0U; k < pads; ++k) {
            uint32_t x = draw(8U);
            uint32_t y = draw(6U);
            while (used[x][y]) {
                x = (x + 1U) % 8U;
                y = x == 0U ? (y + 1U) % 6U : y;
            }
            used[x][y] = true;
            length += (size_t)snprintf(&out[length], size - length, "(pad \"%u\" smd rect (at %.1f %.1f) (size 1 1)"
                " (layers \"F.Cu\") (net \"%s\"))", k + 1U, 1.6 + 2.4 * x, 1.6 + 2.5 * y, nets[i]);
        }
        length += (size_t)snprintf(&out[length], size - length, ")");
    }
}

/* A person locks one own track. It is not own after that. */
static bool disturb(void)
{
    const uint32_t start = draw(board_index.counts.tracks);
    for (uint32_t i = 0U; i < board_index.counts.tracks; ++i) {
        const uint32_t number = (start + i) % board_index.counts.tracks;
        if (own.tracks[number] == CP_BOARD_NONE) {
            continue;
        }
        const size_t place = board_index.tracks[number].source.start + strlen("(segment");
        static const char lock[] = " (locked yes)";
        (void)memmove(&workspace.data[place + sizeof lock - 1U], &workspace.data[place], workspace.len - place);
        (void)memcpy(&workspace.data[place], lock, sizeof lock - 1U);
        const uint32_t count = own.count;
        return index_text(workspace.len + sizeof lock - 1U) && read_own() && own.count + 1U == count
            && own.lost.locked == 1U;
    }
    return true;
}

/* The number of the parts that are missing in all nets, and a list of the complete nets. */
static bool read_nets(CpRouteBoardAnswer answers[RANDOM_NETS])
{
    static const char *const nets[RANDOM_NETS] = {"A", "B", "C", "D", "E", "G", "H"};
    const CpRouteBoardOptions options = plan_options.board;
    const bool good = open_index(&options) && cp_route_board_check(&work, &scratch, &error);
    for (size_t i = 0U; good && i < (size_t)RANDOM_NETS; ++i) {
        const CpRouteBoardNet net = net_named(nets[i]);
        answers[i] = cp_route_board_answer(&work, &net);
    }
    return good;
}

/* After each call: no net is worse, no object of a person is different, and the record is that of the
 * new board. */
void test_random_moves(uint32_t first_seed)
{
    static const char *const nets[RANDOM_NETS] = {"A", "B", "C", "D", "E", "G", "H"};
    static char body[TEXT_CAP];
    CpRouteBoardAnswer first[RANDOM_NETS];
    CpRouteBoardAnswer second[RANDOM_NETS];
    uint32_t moved = 0U;
    uint32_t stayed = 0U;
    uint32_t disturbed = 0U;
    outline_corner = "20 16";
    for (uint32_t seed = first_seed; seed < first_seed + (uint32_t)RANDOM_BOARDS; ++seed) {
        make_random(body, sizeof body, seed);
        bool good = start_board(body) && read_nets(first);
        uint32_t calls = 0U;
        for (uint32_t i = 0U; good && i < (uint32_t)RANDOM_NETS; i += calls) {
            calls = 1U + draw((uint32_t)RANDOM_NETS - i < 3U ? (uint32_t)RANDOM_NETS - i : 3U);
            (void)foreign_text(kept_text);
            for (uint32_t k = 0U; k < calls; ++k) {
                tasks[k] = front_task(nets[i + k]);
            }
            good = run_tasks(calls);
            const uint32_t count = plan.moved_count;
            good = good && apply_plan() && read_nets(second);
            (void)foreign_text(after);
            check(good && strcmp(kept_text, after) == 0, "random: an object of a person is different");
            for (uint32_t k = 0U; good && k < calls; ++k) {
                const CpRouteBoardAnswer *promised = &tasks[k].answer;
                check(second[i + k].state == promised->state && second[i + k].missing == promised->missing,
                      "random: the answer is not that of the new board");
                stayed += promised->state == CP_ROUTE_NET_OPEN ? 1U : 0U;
            }
            for (size_t k = 0U; good && k < (size_t)RANDOM_NETS; ++k) {
                check(first[k].state != CP_ROUTE_NET_COMPLETE || second[k].state == CP_ROUTE_NET_COMPLETE,
                      "random: a complete net is open");
                check(second[k].missing <= first[k].missing, "random: a net is worse");
            }
            check(plan.work.copper_count == 0U || (own.count == record.object_count && own.lost.locked == 0U),
                  "random: the record is not that of the board");
            moved += count;
            (void)memcpy(first, second, sizeof first);
            if (good && draw(3U) == 0U && own.count > 0U) {
                good = disturb();
                disturbed++;
            }
        }
        check(good, "random: a board");
    }
    outline_corner = NULL;
    /* One half of the boards. Both halves together had 10, 5 and 10 as their smallest numbers. */
    check(moved >= 8U && stayed >= 3U && disturbed >= 8U, "random: too few cases");
    (void)printf("random moves %u open %u disturbed %u\n", moved, stayed, disturbed);
}

/* A net in the way of a moved net moves too, and each net only one time. */
static void test_chain(void)
{
    static const char body[] =
        CROSS PADS("RC", "C", "10 1.2", "19 1.2") PADS("RD", "D", "10 14.8", "19 14.8");
    if (!start_board(body) || !route_own("A") || !route_own("C") || !route_own("D")) {
        check(false, "chain: the first nets");
        return;
    }
    (void)foreign_text(kept_text);
    tasks[0] = front_task("B");
    check(run_tasks(1U) && tasks[0].answer.state == CP_ROUTE_NET_COMPLETE && tasks[0].moved >= 1U
          && plan.moved_count == tasks[0].moved && apply_plan(), "chain: the net has a way");
    (void)foreign_text(after);
    check(strcmp(kept_text, after) == 0 && is_complete("A") && is_complete("B") && is_complete("C")
          && is_complete("D"), "chain: all nets are complete");
}

/* The same input gives the same result, and other values in the memory change nothing. */
static void test_same(void)
{
    static const int values[] = {0, 255, 90};
    static char results[2][RECORD_CAP];
    for (size_t i = 0U; i < sizeof values / sizeof values[0]; ++i) {
        fill_memory(values[i]);
        if (!start_board(CROSS) || !route_own("A")) {
            check(false, "same: the first net");
            return;
        }
        fill_memory(values[i]);
        tasks[0] = front_task("B");
        check(run_tasks(1U) && apply_plan(), "same: the move");
        record_text[record_len] = '\0';
        workspace.data[workspace.len] = '\0';
        if (i == 0U) {
            (void)memcpy(results[0], record_text, record_len + 1U);
            keep_text();
        }
        check(strcmp(results[0], record_text) == 0 && workspace.len == kept_len
              && memcmp(kept_text, workspace.data, kept_len) == 0, "same: the board and the record");
    }
}

static void test_limits(void)
{
    const CpRoutePlanMemory memory = plan_memory;
    const CpRoutePlanOptions options = plan_options;
    if (!start_board(CROSS) || !route_own("A")) {
        check(false, "limits: the first net");
        return;
    }
    keep_text();
    /* A small limit of the work gives an earlier state, and never a worse one. */
    uint32_t moved = 0U;
    uint32_t open = 0U;
    for (uint64_t limit = 1U; limit < 400000000U; limit *= 10U) {
        plan_options.work_limit = limit;
        tasks[0] = front_task("B");
        const bool good = run_tasks(1U);
        check(good, "limits: a small limit of the work is no error");
        moved += good && tasks[0].answer.state == CP_ROUTE_NET_COMPLETE ? 1U : 0U;
        if (good && tasks[0].answer.state != CP_ROUTE_NET_COMPLETE) {
            open++;
            check(tasks[0].moved == 0U && plan.moved_count == 0U && is_unchanged(),
                  "limits: nothing moves without the complete change");
        }
        check(!good || (tasks[0].limit == CP_ROUTE_LIMIT_NONE) == (tasks[0].answer.state == CP_ROUTE_NET_COMPLETE),
              "limits: the reason");
        check(!good || plan.steps < limit + 200000000U, "limits: the work ends");
    }
    check(moved > 0U && open > 0U, "limits: both results");
    plan_options = options;
    /* The limit is for all searches of a net together. */
    tasks[0] = front_task("B");
    check(run_tasks(1U) && plan.steps > 0U && tasks[0].moved == 1U, "limits: all work");
    const uint64_t steps = plan.steps;
    plan_options.work_limit = steps + 1U;
    tasks[0] = front_task("B");
    check(run_tasks(1U) && tasks[0].moved == 1U, "limits: sufficient work");
    plan_options.work_limit = steps - steps / 8U;
    tasks[0] = front_task("B");
    check(run_tasks(1U) && tasks[0].moved == 0U && tasks[0].limit == CP_ROUTE_LIMIT_SEARCH && is_unchanged(),
          "limits: not sufficient work for all searches");
    plan_options = options;
    /* No space for the new copper of the change. */
    for (uint32_t space = 0U; space < 6U; space += 2U) {
        plan_options.board.new_capacity = space;
        tasks[0] = front_task("B");
        check(run_tasks(1U) && (tasks[0].answer.state == CP_ROUTE_NET_COMPLETE
                                || (tasks[0].limit == CP_ROUTE_LIMIT_SEARCH && is_unchanged())),
              "limits: little space for copper");
    }
    plan_options.board.new_capacity = (uint32_t)CP_ROUTE_MAX_ITEMS + 1U;
    tasks[0] = front_task("B");
    check(!run_tasks(1U) && strcmp(error.reason, "invalid_route_options") == 0 && !plan.done,
          "limits: too much copper");
    plan_options = options;
    CpRouteMemory *const parts[] = {&plan_memory.view, &plan_memory.board, &plan_memory.plan};
    for (size_t i = 0U; i < sizeof parts / sizeof parts[0]; ++i) {
        parts[i]->size = 64U;
        tasks[0] = front_task("B");
        check(!run_tasks(1U) && strcmp(error.reason, "limit_exceeded") == 0 && !plan.done,
              "limits: small memory");
        CpRouteBoardEdits edits = {0};
        check(!cp_route_plan_edits(&plan, &edits, &error) && strcmp(error.reason, "not_checked") == 0,
              "limits: no edits without a plan");
        plan_memory = memory;
    }
}

/* Two crosses with a wall between them. */
static const char TWO_CROSSES[] = CROSS PADS("RC", "C", "25 8", "35 8") PADS("RD", "D", "30 3", "30 13")
    WALL("20.6 8", "23.9 8", "03") WALL("36.1 8", "39.4 8", "04") WALL("20 0.6", "20 15.4", "05");

/* Each change counts its own nets, and the call has one limit for all changes. */
static void test_opens(void)
{
    static const struct {
        uint32_t limit;
        /* The number of the two tasks that get a way. */
        uint32_t good;
    } cases[] = {{1U, 0U}, {2U, 1U}, {3U, 2U}, {0U, 2U}, {1000000U, 2U}};
    outline_corner = "40 16";
    if (!start_board(TWO_CROSSES) || !route_own("A") || !route_own("C")) {
        check(false, "opens: the first nets");
        return;
    }
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        plan_options.open_limit = cases[i].limit;
        tasks[0] = front_task("B");
        tasks[1] = front_task("D");
        check(run_tasks(2U) && plan.moved_count == cases[i].good, "opens: the number of changes");
        check(plan.most_opens == (cases[i].limit == 0U || cases[i].limit > 512U ? 512U : cases[i].limit), "opens: the largest limit");
        for (uint32_t k = 0U; k < 2U; ++k) {
            const bool good = k < cases[i].good;
            check((tasks[k].answer.state == CP_ROUTE_NET_COMPLETE) == good && tasks[k].moved == (good ? 1U : 0U)
                  && tasks[k].limit == (good ? CP_ROUTE_LIMIT_NONE : CP_ROUTE_LIMIT_OPENS), "opens: the reason");
        }
    }
    plan_options.open_limit = 0U;
    check(apply_plan() && is_complete("A") && is_complete("B") && is_complete("C") && is_complete("D"),
          "opens: the new board");
    /* The work is for each net, and not for the call. */
    const CpRoutePlanOptions options = plan_options;
    check(start_board(TWO_CROSSES) && route_own("A") && route_own("C"), "opens: the first nets again");
    tasks[0] = front_task("B");
    check(run_tasks(1U) && tasks[0].moved == 1U, "opens: the work of a net");
    plan_options.work_limit = plan.steps + plan.steps / 2U;
    tasks[0] = front_task("B");
    tasks[1] = front_task("D");
    check(run_tasks(2U) && tasks[0].moved == 1U && tasks[1].moved == 1U, "opens: the work of each net");
    plan_options = options;
    /* A wall of a person closes the way of D. The reason of B is not that of D. */
    plan_options.open_limit = 1U;
    tasks[0] = front_task("B");
    tasks[1] = front_task("D");
    check(add_text(WALL("20.6 10", "39.4 10", "09")) && run_tasks(2U) && tasks[0].limit == CP_ROUTE_LIMIT_OPENS
          && tasks[1].answer.state == CP_ROUTE_NET_OPEN && tasks[1].limit == CP_ROUTE_LIMIT_NONE, "opens: another reason");
    plan_options = options;
    outline_corner = "20 16";
}

/* A person puts the old board back, and the new record stays. A new track of the person with the values of the
 * own track is not own, also when it is the edit with the same number. */
static void test_old_board(void)
{
    static CpBoardInfo info;
    static CpBoardBatch batch;
    static char memory[TEXT_CAP];
    CpBatchRequest request = {0};
    if (!start_board(CROSS)) {
        return;
    }
    keep_text();
    if (!route_own("A") || own.count != 1U || record.routes[0].object_count != 1U) {
        check(false, "old board: the first net");
        return;
    }
    const CpRouteRecordObject old = record.objects[0];
    const CpObjectSpec spec = {.type = CP_NAME_SEGMENT, .points = old.points, .point_count = 2U, .layer = old.layer,
                               .net = "A", .width = old.size};
    const CpBoardOp op = {.kind = CP_EDIT_CREATE, .create = &spec};
    (void)memcpy(workspace.data, kept_text, kept_len);
    check(index_text(kept_len) && cp_board_read(workspace.data, workspace.len, NULL, &info, &error), "old board: read");
    request.board = &workspace;
    request.base = workspace.hash;
    request.info = &info;
    request.edits = &op;
    request.edit_count = 1U;
    cp_board_batch_init(&batch, memory, sizeof memory);
    check(cp_board_batch_plan(&batch, &request, &error) && cp_board_batch_apply(&batch, &workspace, &info, &error)
          && index_text(workspace.len) && read_own(), "old board: the track of the person");
    check(own.count == 0U && own.lost.missing == 1U, "old board: it is not own");
}

/* A task that is refused changes nothing for the others. */
static void test_refused_tasks(void)
{
    if (!start_board(CROSS) || !route_own("A")) {
        check(false, "refused: the first net");
        return;
    }
    tasks[0] = front_task("none");
    tasks[1] = front_task("B");
    tasks[2] = front_task("B");
    tasks[3] = front_task("B");
    tasks[3].net.net = cp_board_net_find(&board_index, "W");
    check(run_tasks(4U), "refused: the call");
    check(tasks[0].outcome == CP_ROUTE_REFUSED && strcmp(tasks[0].error.reason, "invalid_route_net") == 0
          && tasks[0].answer.state == CP_ROUTE_NOT_CHECKED, "refused: a net that does not exist");
    check(tasks[1].answer.state == CP_ROUTE_NET_COMPLETE && tasks[1].moved == 1U,
          "refused: the good task");
    check(tasks[2].outcome == CP_ROUTE_REFUSED && strcmp(tasks[2].error.reason, "invalid_route_net") == 0
          && tasks[2].answer.state == CP_ROUTE_NOT_CHECKED && !tasks[2].added, "refused: the same net two times");
    check(tasks[3].outcome == CP_ROUTE_REFUSED && tasks[3].answer.doubt == CP_ROUTE_DOUBT_NET,
          "refused: a net without a pad");
}

/* Which copper moves. */
void test_moves(void)
{
    outline_corner = "20 16";
    test_move();
    test_no_record();
    test_no_way_back();
    test_new_copper();
    test_uncertain();
    test_not_complete();
    test_blockers();
    outline_corner = NULL;
}

/* Changes by a person, and the request of a net. */
void test_move_requests(void)
{
    outline_corner = "20 16";
    test_person();
    test_request();
    test_names();
    outline_corner = NULL;
}

/* More than one net or change, and vias. */
void test_move_chains(void)
{
    outline_corner = "20 16";
    test_two_changes();
    test_requests();
    test_narrow_task();
    test_vias();
    test_via_in_way();
    test_chain();
    test_same();
    test_old_board();
    outline_corner = NULL;
}

/* The limits, and the new record. */
void test_move_limits(void)
{
    outline_corner = "20 16";
    test_worse();
    test_space();
    test_no_new_record();
    test_limits();
    test_refused_tasks();
    outline_corner = NULL;
}

/* The largest numbers of nets and changes. */
void test_move_counts(void)
{
    outline_corner = "20 16";
    test_many_nets();
    test_opens();
    outline_corner = NULL;
}
