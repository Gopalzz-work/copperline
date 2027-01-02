#include "measure_kicad.h"
#include <string.h>

/* The checks of a board: which objects each rule has, their native values, and the limits. */

enum {
    /* KiCad takes a distance that is this much smaller than the limit as correct: DRCEpsilon in
     * its advanced configuration, 0.5 um. */
    CLEARANCE_SLACK = 500,
    /* For the width of a connection, it adds the largest error of a curve (5 um) and an extra
     * clearance of 0.5 um, and takes two times the sum. See
     * drc_test_provider_connection_width.cpp. */
    WIDTH_SLACK = 12000,
    BARRIERS = 64,
    NAME_CAP = 128
};

/* ---- The objects ----------------------------------------------------------------------- */

static bool net_name(const MkBoard *board, uint32_t net, char out[NAME_CAP])
{
    return cp_board_text_copy(&board->index, board->index.nets[net].name, out, (size_t)NAME_CAP);
}

static MkCheck *add_check(MkBoard *board, CpOblRuleId rule)
{
    static MkCheck spare;
    MkCheck *check = board->count < (uint32_t)MK_CHECKS ? &board->checks[board->count] : &spare;
    const MkCheck empty = {.rule = rule, .part = CP_BOARD_NONE};
    *check = empty;
    board->count += board->count < (uint32_t)MK_CHECKS ? 1U : 0U;
    return check;
}

static void add_nets(MkBoard *board, CpOblRuleId rule, const uint32_t *nets, uint32_t count)
{
    MkCheck *check = add_check(board, rule);
    for (uint32_t i = 0U; i < count && i < (uint32_t)MK_NETS_EACH; ++i) {
        check->nets[i] = nets[i];
        check->net_count++;
    }
}

/* KiCad takes two nets as a pair if their names differ only in P and N, or in + and -, before
 * a last part of digits and "_". */
static uint32_t partner(const MkBoard *board, uint32_t net)
{
    char name[NAME_CAP];
    if (!net_name(board, net, name)) {
        return CP_BOARD_NONE;
    }
    size_t at = strlen(name);
    while (at > 1U && (name[at - 1U] == '_' || (name[at - 1U] >= '0' && name[at - 1U] <= '9'))) {
        at--;
    }
    if (at == 0U || (name[at - 1U] != 'P' && name[at - 1U] != '+')) {
        return CP_BOARD_NONE;
    }
    name[at - 1U] = name[at - 1U] == 'P' ? 'N' : '-';
    return cp_board_net_find(&board->index, name);
}

static void add_pair(MkBoard *board, const uint32_t nets[2])
{
    if (board->index.nets[nets[0]].track_count > 0U
        && board->index.nets[nets[1]].track_count > 0U) {
        add_nets(board, CP_OBL_MATCHING_PAIR_SKEW, nets, 2U);
        add_nets(board, CP_OBL_PAIR_GAP, nets, 2U);
        add_nets(board, CP_OBL_PAIR_UNCOUPLED_LENGTH, nets, 2U);
    }
}

static void add_net(MkBoard *board, uint32_t net)
{
    const CpBoardNet *record = &board->index.nets[net];
    if (record->track_count > 0U || record->via_count > 0U) {
        add_nets(board, CP_OBL_GENERAL_VIA_COUNT, &net, 1U);
    }
    if (record->track_count > 0U) {
        add_nets(board, CP_OBL_GENERAL_TRACE_LENGTH, &net, 1U);
        add_nets(board, CP_OBL_IMPEDANCE_TRACE_WIDTH, &net, 1U);
    }
    if (record->track_count + record->zone_count > 0U && net != board->ground) {
        add_nets(board, CP_OBL_CRITICAL_SPACING, &net, 1U);
    }
    if (record->pad_count > 1U) {
        add_nets(board, CP_OBL_CURRENT_COPPER_WIDTH, &net, 1U);
    }
}

/* Each three nets with traces are a group. */
static void add_groups(MkBoard *board)
{
    uint32_t nets[MK_NETS_EACH];
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < board->index.net_count; ++i) {
        if (i != board->ground && board->index.nets[i].name.len > 0U
            && board->index.nets[i].track_count > 0U) {
            nets[count] = i;
            count++;
        }
        if (count == (uint32_t)MK_NETS_EACH) {
            add_nets(board, CP_OBL_MATCHING_GROUP_SPREAD, nets, count);
            add_nets(board, CP_OBL_MATCHING_VIA_DIFFERENCE, nets, count);
            count = 0U;
        }
    }
}

/* The nets of the sides of isolation 7 are A7_* and B7_*, with the references A7_G and B7_G. */
static void add_barriers(MkBoard *board)
{
    for (unsigned i = 0U; i < (unsigned)BARRIERS; ++i) {
        char name[NAME_CAP];
        uint32_t nets[2];
        (void)snprintf(name, sizeof name, "A%u_G", i);
        nets[0] = cp_board_net_find(&board->index, name);
        (void)snprintf(name, sizeof name, "B%u_G", i);
        nets[1] = cp_board_net_find(&board->index, name);
        if (nets[0] != CP_BOARD_NONE && nets[1] != CP_BOARD_NONE) {
            add_nets(board, CP_OBL_ISOLATION_CLEARANCE, nets, 2U);
            board->checks[board->count - 1U].barrier = i;
            add_nets(board, CP_OBL_ISOLATION_CREEPAGE, nets, 2U);
            board->checks[board->count - 1U].barrier = i;
        }
    }
}

static void add_parts(MkBoard *board)
{
    if (board->index.counts.footprints > 1U) {
        (void)add_check(board, CP_OBL_MECHANICS_COURTYARD_OVERLAPS);
    }
    for (uint32_t i = 0U; board->index.counts.footprints > 1U
         && i < board->index.counts.footprints; ++i) {
        add_check(board, CP_OBL_MECHANICS_COURTYARD_OVERLAPS)->part = i;
    }
}

static void add_all_nets(MkBoard *board)
{
    for (uint32_t i = 0U; i < board->index.net_count; ++i) {
        if (board->index.nets[i].name.len > 0U) {
            add_net(board, i);
            const uint32_t nets[2] = {i, partner(board, i)};
            if (nets[1] != CP_BOARD_NONE) {
                add_pair(board, nets);
            }
        }
    }
    add_groups(board);
}

/* On a board with isolations, the random traces of one side touch each other. The other rules do
 * not have a meaning there, because KiCad gives such traces one net. */
static void add_checks(MkBoard *board)
{
    board->count = 0U;
    add_barriers(board);
    if (board->count == 0U) {
        add_all_nets(board);
    }
    add_parts(board);
}

/* ---- The obligations ------------------------------------------------------------------- */

typedef struct {
    CpOblObject list[CP_OBL_OBJECTS_EACH];
    char names[CP_OBL_OBJECTS_EACH][NAME_CAP];
    size_t count;
} Objects;

static void add_net_object(const MkBoard *board, Objects *objects, uint32_t net, CpOblRole role)
{
    const size_t at = objects->count;
    const CpOblObject object = {
        .kind = CP_OBL_OBJECT_NET, .role = role, .identity = 1U, .name = objects->names[at]};
    if (at < (size_t)CP_OBL_OBJECTS_EACH && net_name(board, net, objects->names[at])) {
        objects->list[at] = object;
        objects->count++;
    }
}

static void add_part_object(const MkBoard *board, Objects *objects, uint32_t part)
{
    const size_t at = objects->count;
    CpOblObject object = {
        .kind = CP_OBL_OBJECT_PART, .role = CP_OBL_ROLE_SUBJECT, .identity = 1U, .name = "part"};
    if (at < (size_t)CP_OBL_OBJECTS_EACH
        && cp_board_text_copy(&board->index, board->index.footprints[part].source.uuid,
                              object.uuid, sizeof object.uuid)) {
        objects->list[at] = object;
        objects->count++;
    }
}

/* The net is on side A or B of this isolation. */
static bool on_side(const MkBoard *board, uint32_t net, char side, unsigned barrier)
{
    char name[NAME_CAP];
    char start[NAME_CAP];
    const int len = snprintf(start, sizeof start, "%c%u_", side, barrier);
    return (bool)(net != CP_BOARD_NONE && net_name(board, net, name)
                  && strncmp(name, start, (size_t)len) == 0);
}

/* The subjects are the parts with nets of both sides. */
static void add_crossing_parts(const MkBoard *board, Objects *objects, unsigned barrier)
{
    for (uint32_t i = 0U; i < board->index.counts.footprints; ++i) {
        const CpBoardFootprint *part = &board->index.footprints[i];
        bool one = false;
        bool two = false;
        for (uint32_t k = part->first_pad; k < part->first_pad + part->pad_count; ++k) {
            one = (bool)(one || on_side(board, board->index.pads[k].net, 'A', barrier));
            two = (bool)(two || on_side(board, board->index.pads[k].net, 'B', barrier));
        }
        if (one && two) {
            add_part_object(board, objects, i);
        }
    }
}

static void find_objects(const MkBoard *board, const MkCheck *check, Objects *objects)
{
    const bool sides = (bool)(check->rule == CP_OBL_ISOLATION_CLEARANCE
                              || check->rule == CP_OBL_ISOLATION_CREEPAGE);
    objects->count = 0U;
    for (uint32_t i = 0U; i < check->net_count; ++i) {
        add_net_object(board, objects, check->nets[i],
                       sides ? CP_OBL_ROLE_REFERENCE : CP_OBL_ROLE_SUBJECT);
    }
    if (sides) {
        add_crossing_parts(board, objects, check->barrier);
    }
    if (check->part != CP_BOARD_NONE) {
        add_part_object(board, objects, check->part);
    }
    if (check->rule == CP_OBL_CRITICAL_SPACING && board->ground != CP_BOARD_NONE) {
        add_net_object(board, objects, board->ground, CP_OBL_ROLE_REFERENCE);
    }
}

/* Add the obligation of this check, with this limit or without one. */
static const CpObligation *obligation(MkBoard *board, const MkCheck *check, const CpOblLimit *limit)
{
    static Objects objects;
    CpOblStated stated = {.source = CP_OBL_SOURCE_DATASHEET};
    CpOblDraft draft = {.rule = check->rule, .origin = CP_OBL_ORIGIN_AGENT,
                        .statement = "A paired run", .match = "A paired run"};
    CpError error;
    uint32_t number = 0U;
    find_objects(board, check, &objects);
    if (limit != NULL) {
        stated.limit = *limit;
        (void)snprintf(stated.evidence, sizeof stated.evidence, "The native value");
    }
    draft.objects = objects.list;
    draft.object_count = objects.count;
    draft.limits = &stated;
    draft.limit_count = limit != NULL ? 1U : 0U;
    if (!cp_obl_add(&board->set, &draft, &number, &error)) {
        printf("The obligation %s is refused: %s %s\n", cp_obl_rule(check->rule)->name,
               error.reason, error.message);
        return NULL;
    }
    const size_t place = cp_obl_find(&board->set, number);
    return place < board->set.count ? &board->set.items[place] : NULL;
}

/* ---- The limits ------------------------------------------------------------------------ */

static int64_t slack_of(const MkBoard *board, const MkCheck *check)
{
    switch (check->rule) {
    case CP_OBL_PAIR_GAP:
    case CP_OBL_CRITICAL_SPACING:
    case CP_OBL_ISOLATION_CLEARANCE:
        return CLEARANCE_SLACK;
    case CP_OBL_CURRENT_COPPER_WIDTH:
        return WIDTH_SLACK;
    case CP_OBL_PAIR_UNCOUPLED_LENGTH:
        /* KiCad cuts the length of each track and each parallel part to whole nanometres. */
        return 2 * ((int64_t)board->index.nets[check->nets[0]].track_count
                    + (int64_t)board->index.nets[check->nets[1]].track_count);
    default:
        return 0;
    }
}

static void set_limits(const MkBoard *board, MkCheck *check)
{
    const CpOblRule *rule = cp_obl_rule(check->rule);
    const bool count = (bool)(rule->quantity == CP_OBL_COUNT);
    const int64_t near = count ? 0 : check->error + 1;
    const int64_t far = count ? CP_OBL_SCALE : near + slack_of(board, check);
    const bool lower = (bool)(rule->bound != CP_OBL_BOUND_MAX);
    const bool upper = (bool)(rule->bound != CP_OBL_BOUND_MIN);
    CpOblLimit pass = {.has_min = (bool)(lower && check->low - near > 0), .has_max = upper};
    pass.min = pass.has_min ? check->low - near : 0;
    pass.max = pass.has_max ? check->high + near : 0;
    const CpOblLimit low = {.has_min = true, .min = check->low + far};
    const CpOblLimit high = {.has_max = true, .max = check->high - far};
    check->used[MK_PASS] = (bool)(pass.has_min || pass.has_max);
    check->used[MK_LOW] = lower;
    check->used[MK_HIGH] = (bool)(upper && high.max >= 0);
    check->limits[MK_PASS] = pass;
    check->limits[MK_LOW] = low;
    check->limits[MK_HIGH] = high;
    check->limits[MK_READ].has_max = true;
    check->used[MK_READ] = true;
    for (int i = 0; i < (int)MK_SIDES; ++i) {
        check->used[i] = (bool)(check->used[i]
                                && mk_round(check->rule, (MkSide)i) != (unsigned)MK_NO_ROUND);
    }
}

/* A group fails in KiCad if a net has more vias than the smallest number plus the limit. */
static void find_least(MkBoard *board, MkCheck *check)
{
    check->least = INT64_MAX;
    for (uint32_t i = 0U; i < check->net_count; ++i) {
        const MkCheck single = {.rule = CP_OBL_GENERAL_VIA_COUNT, .nets = {check->nets[i]},
                                .net_count = 1U, .part = CP_BOARD_NONE};
        const CpObligation *item = obligation(board, &single, NULL);
        const CpMeasureAnswer *answer = item == NULL ? NULL
            : cp_measure_obligation(&board->measure, &board->set, item);
        if (answer != NULL && answer->value.has_value && answer->value.low < check->least) {
            check->least = answer->value.low;
        }
    }
}

static void keep_value(const MkBoard *board, MkCheck *check, const CpMeasureAnswer *answer)
{
    const CpOblMeasurement *value = &answer->value;
    check->has_value = value->has_value;
    check->low = value->low;
    check->high = value->high;
    check->error = value->error;
    (void)snprintf(check->note, sizeof check->note, "%s", answer->note);
    const char *const objects[2] = {
        value->place_count > 0U ? value->places[0].uuid : NULL,
        value->place_count > 0U ? value->places[0].other : NULL};
    for (int i = 0; i < 2; ++i) {
        if (objects[i] != NULL) {
            (void)cp_board_uuid_find(&board->index, objects[i], &check->places[i]);
        }
    }
}

static bool measure_all(MkBoard *board)
{
    cp_obl_init(&board->set);
    for (uint32_t i = 0U; i < board->count; ++i) {
        MkCheck *check = &board->checks[i];
        const CpObligation *item = obligation(board, check, NULL);
        if (item == NULL) {
            return false;
        }
        keep_value(board, check, cp_measure_obligation(&board->measure, &board->set, item));
        if (check->rule == CP_OBL_MATCHING_VIA_DIFFERENCE) {
            find_least(board, check);
        }
        set_limits(board, check);
    }
    return true;
}

/* The verdicts of Copperline for one limit of each check. */
static bool judge_side(MkBoard *board, MkSide side)
{
    static CpOblResult result;
    cp_obl_init(&board->set);
    for (uint32_t i = 0U; i < board->count; ++i) {
        MkCheck *check = &board->checks[i];
        const CpOblLimit any = {.has_max = true, .max = CP_OBL_SCALE};
        const CpOblLimit some = {.has_min = true, .min = CP_OBL_SCALE};
        const CpOblLimit none = cp_obl_rule(check->rule)->bound == CP_OBL_BOUND_MIN ? some : any;
        /* Without a value, the result gives the reason. */
        const CpObligation *item = obligation(
            board, check, check->has_value && check->used[side] ? &check->limits[side] : &none);
        if (item == NULL) {
            return false;
        }
        cp_measure_judge(&board->measure, &board->set, item, NULL, &result);
        check->states[side] = result.state;
        check->reasons[side] = result.reason;
    }
    return true;
}

bool mk_open(MkBoard *board, const char *path)
{
    /* These are the settings of the project that measure_kicad_tool.c writes. */
    const CpMeasureRevision revision = {
        .hash = cp_obl_board_hash(1U, 1U), .filled = cp_obl_board_hash(1U, 1U), .groove = MK_GROOVE,
        .heights = CP_MEASURE_HEIGHTS_COUNT};
    CpError error;
    cp_measure_init(&board->measure);
    if (!cp_board_workspace_open_indexed(&board->workspace, path, 0U, &error)
        || !cp_board_read(board->workspace.data, board->workspace.len, NULL, &board->info, &error)
        || !cp_board_index_build(&board->index, &board->workspace, &error)
        || !cp_measure_board(&board->measure, &board->index, &revision, &error)) {
        printf("The board %s is refused: %s %s\n", path, error.reason, error.message);
        return false;
    }
    board->ground = cp_board_net_find(&board->index, "GND");
    add_checks(board);
    bool good = measure_all(board);
    for (int i = 0; good && i < (int)MK_READ; ++i) {
        good = judge_side(board, (MkSide)i);
    }
    return good;
}
