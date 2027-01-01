#include "route_board_inner.h"

/* The check of the new copper together with the board, and the answer for each net.
 *
 * The check is the one for the sessions of the external router (ses_check.h). It gets the copper of
 * the board as locked tracks and vias, and the new copper as the work of the router. It uses no
 * data of the search. It finds the connections that KiCad sees with certainty, short circuits,
 * unused copper that comes back, and vias with holes that are too near. The distances of the new
 * copper are measured by the router (cp_route_check). */

/* The memory of one check. */
typedef struct {
    CpRouterSession session;
    CpSesWork work;
    /* The smallest width of a track for each net of the job, or 0 for that of its class. */
    int32_t *widths;
} Space;

static bool make_space(const CpRouteBoard *work, const CpRouteMemory *scratch, uint32_t added,
                       Space *space, CpError *error)
{
    const CpDsnJob *job = &work->job;
    CpRouteArena arena = {scratch->bytes, scratch->size, 0U, false};
    const Space empty = {0};
    CpRouterSession *session = &space->session;
    CpSesWork *memory = &space->work;
    *space = empty;
    session->wire_capacity = job->wire_count + added;
    session->via_capacity = job->via_count + added;
    memory->item_capacity = job->copper_count + job->plane_count + job->wire_count + job->via_count
        + session->wire_capacity + session->via_capacity + job->keepout_count;
    memory->open_capacity = job->net_count;
    session->wires = cp_route_reserve(&arena, session->wire_capacity, sizeof *session->wires);
    session->vias = cp_route_reserve(&arena, session->via_capacity, sizeof *session->vias);
    memory->items = cp_route_reserve(&arena, memory->item_capacity, sizeof *memory->items);
    memory->order = cp_route_reserve(&arena, memory->item_capacity, sizeof *memory->order);
    memory->open = cp_route_reserve(&arena, memory->open_capacity, sizeof *memory->open);
    space->widths = cp_route_reserve(&arena, job->net_count, sizeof *space->widths);
    return !arena.full || cp_route_refuse(error, "limit_exceeded",
        "The board is too large for the scratch memory of the local router.");
}

bool cp_route_board_trial(const CpRouteBoard *work, const CpRouteMemory *scratch, CpError *error)
{
    Space space;
    return make_space(work, scratch, 0U, &space, error)
        && cp_ses_trial(&work->job, &space.session, &space.work, error);
}

/* The copper of the board is locked, and the new copper is not. The line of a new piece is its
 * number in copper, plus 1. */
static void fill_session(const CpRouteBoard *work, CpRouterSession *session)
{
    const CpDsnJob *job = &work->job;
    for (uint32_t i = 0U; i < job->wire_count; ++i) {
        const CpDsnWire *wire = &job->wires[i];
        const CpSesWire copy = {{wire->ends[0], wire->ends[1]}, wire->net, wire->width, 0U,
                                wire->layer, true, false, false};
        session->wires[i] = copy;
    }
    for (uint32_t i = 0U; i < job->via_count; ++i) {
        const CpDsnVia *via = &job->vias[i];
        const CpSesVia copy = {via->position, via->net, via->type, 0U, true, false, false};
        session->vias[i] = copy;
    }
    session->wire_count = job->wire_count;
    session->via_count = job->via_count;
    for (uint32_t i = 0U; i < work->copper_count; ++i) {
        const CpRouteNew *copper = &work->copper[i];
        if (copper->drill > 0) {
            const CpSesVia via = {copper->points[0], copper->net,
                                  job->classes[job->nets[copper->net].net_class].via, i + 1U,
                                  false, false, false};
            session->vias[session->via_count] = via;
            session->via_count++;
        } else {
            const CpSesWire wire = {{copper->points[0], copper->points[1]}, copper->net,
                                    copper->size, i + 1U, (CpBoardLayer)copper->layer, false,
                                    false, false};
            session->wires[session->wire_count] = wire;
            session->wire_count++;
        }
    }
}

/* Run the check one time with this job. */
static bool run_check(CpRouteBoard *work, const CpDsnJob *job, Space *space, CpSesResult *facts,
                      CpError *error)
{
    const CpSesPermit permit = {space->widths};
    for (uint32_t i = 0U; i < job->net_count; ++i) {
        space->widths[i] = i < work->source.index->net_count ? work->nets[i].minimum : 0;
    }
    fill_session(work, &space->session);
    if (!cp_ses_check_permitted(job, &space->session, &space->work, &permit, facts, error)) {
        const uint32_t line = space->session.line;
        work->refused_net = space->session.net;
        work->refused_copper = line > 0U ? line - 1U : CP_BOARD_NONE;
        return false;
    }
    /* Copper that the check did not use is not on the board for it. */
    return (bool)(facts->wires + facts->vias == work->copper_count
                  && facts->outside + facts->zone_tracks == 0U)
        || cp_route_refuse(error, "not_checked", "The check did not use all new copper.");
}

bool cp_route_board_check(CpRouteBoard *work, const CpRouteMemory *scratch, CpError *error)
{
    const uint32_t nets = work->source.index->net_count;
    CpDsnJob bare = work->job;
    CpSesResult without = {0};
    Space space;
    work->checked = false;
    work->refused_net = CP_BOARD_NONE;
    work->refused_copper = CP_BOARD_NONE;
    if (!make_space(work, scratch, work->copper_count, &space, error)
        || !run_check(work, &work->job, &space, &work->facts, error)) {
        return false;
    }
    for (uint32_t i = 0U; i < nets; ++i) {
        work->nets[i].open = space.work.open[i];
    }
    /* A track or a different zone can cut a zone, so a connection of a zone is not certain. Count
     * again without them. */
    bare.plane_count = 0U;
    if (work->facts.by_zones > 0U && !run_check(work, &bare, &space, &without, error)) {
        return false;
    }
    for (uint32_t i = 0U; i < nets; ++i) {
        work->nets[i].alone = space.work.open[i];
    }
    cp_ses_parts(&work->job, &space.work, work->parts);
    work->checked = true;
    return true;
}

/* ---- The answer ----------------------------------------------------------- */

/* The part of the net with this pad of the index, or CP_BOARD_NONE. */
static uint32_t part_of(const CpRouteBoard *work, uint32_t net, uint32_t record) // NOLINT(bugprone-easily-swappable-parameters)
{
    uint32_t part = CP_BOARD_NONE;
    for (uint32_t i = 0U; i < work->job.pad_count && part == CP_BOARD_NONE; ++i) {
        const CpDsnPad *pad = &work->job.pads[i];
        if (pad->net == net && !pad->via && work->source.board->pad_sources[i].index == record) {
            part = work->parts[i];
        }
    }
    return part;
}

/* Are all pads of the request in one part of the net? */
static bool are_joined(const CpRouteBoard *work, const CpRouteBoardNet *net)
{
    const uint32_t first = net->pad_count >= 2U ? part_of(work, net->net, net->pads[0])
                                                : CP_BOARD_NONE;
    bool joined = (bool)(first != CP_BOARD_NONE);
    for (uint32_t i = 1U; joined && i < net->pad_count; ++i) {
        joined = (bool)(part_of(work, net->net, net->pads[i]) == first);
    }
    return joined;
}

/* What the check could not decide for the net, or for the complete board. */
static CpRouteDoubt find_doubt(const CpSesResult *facts, bool contact)
{
    if (contact) {
        return CP_ROUTE_DOUBT_CONTACT;
    }
    if (facts->near_vias > 0U) {
        return CP_ROUTE_DOUBT_HOLES;
    }
    if (facts->near_rings > 0U) {
        return CP_ROUTE_DOUBT_RINGS;
    }
    return facts->custom_rules == CP_DSN_CUSTOM_NONE ? CP_ROUTE_DOUBT_NONE : CP_ROUTE_DOUBT_RULES;
}

CpRouteBoardAnswer cp_route_board_answer(const CpRouteBoard *work, const CpRouteBoardNet *net)
{
    CpRouteBoardAnswer answer = {CP_ROUTE_NOT_CHECKED, CP_ROUTE_DOUBT_NO_CHECK, CP_BOARD_NONE, 0U};
    if (!work->checked) {
        return answer;
    }
    if (net->net >= work->source.index->net_count
        || work->source.board->uses[net->net] != CP_DSN_NET_ROUTED
        || work->nets[net->net].pads < 2U) {
        answer.doubt = CP_ROUTE_DOUBT_NET;
        return answer;
    }
    const CpRouteNetFacts *facts = &work->nets[net->net];
    const bool joined = are_joined(work, net);
    answer.missing = facts->open;
    answer.by_zones = facts->alone - facts->open;
    answer.doubt = find_doubt(&work->facts, facts->contact);
    if (facts->open > 0U && !joined) {
        answer.state = CP_ROUTE_NET_OPEN;
    } else if ((facts->alone > 0U && !joined) || facts->cut) {
        answer.doubt = answer.doubt == CP_ROUTE_DOUBT_NONE ? CP_ROUTE_DOUBT_ZONES : answer.doubt;
    } else if (answer.doubt == CP_ROUTE_DOUBT_NONE) {
        answer.state = facts->alone == 0U ? CP_ROUTE_NET_COMPLETE : CP_ROUTE_NET_JOINED;
    } else {
        /* Only KiCad knows. */
    }
    return answer;
}

/* ---- One net ---------------------------------------------------------------- */

/* A missing way is no proof when some copper of the net was not an end. */
static void weaken(CpRouteResult *result)
{
    if (result->reason == CP_ROUTE_NO_WAY || result->reason == CP_ROUTE_END_CLOSED) {
        result->reason = CP_ROUTE_WORK_LIMIT;
        result->step = 0;
    }
}

CpRouteOutcome cp_route_board_run(CpRouteBoard *work, const CpRouteBoardNet *net,
                                  const CpRouteMemory *scratch, CpRouteResult *result,
                                  CpError *error)
{
    cp_route_clear(result);
    const uint64_t limit = result->work_limit;
    work->step_limit = limit;
    if (!cp_route_board_net(work, net, error)) {
        return result->outcome;
    }
    /* The search gets the work that is left. With one step, it stops with CP_ROUTE_WORK_LIMIT. */
    result->work_limit = work->steps < limit ? limit - work->steps : 1U;
    const CpRouteOutcome outcome = cp_route_connect(&work->scene, &work->rule, scratch, result);
    result->work += work->steps;
    result->work_limit = limit;
    if (outcome == CP_ROUTE_REFUSED) {
        (void)cp_route_refuse(error, "limit_exceeded",
            "The board or the net has a size that the local router does not accept.");
        return result->outcome;
    }
    if (work->ends_left_out) {
        weaken(result);
    }
    if (!cp_route_board_keep(work, result, error)) {
        cp_route_clear(result);
        return result->outcome;
    }
    CpRouteNetFacts *facts = &work->nets[net->net];
    const int32_t least = work->rule.min_width;
    facts->minimum = facts->minimum == 0 || least < facts->minimum ? least : facts->minimum;
    return result->outcome;
}
