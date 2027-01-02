#include "route_move_inner.h"

/* Compare the connections of the complete board before and after a change. */

/* The name of a part is its first pad in the index, so that two checks can be compared. A pad that is
 * not in the job has no part. */
static void name_parts(CpRoutePlan *plan)
{
    const CpRouteBoard *work = &plan->work;
    uint32_t *parts = plan->found.parts;
    for (uint32_t i = 0U; i < plan->source.index->counts.pads; ++i) {
        parts[i] = CP_BOARD_NONE;
    }
    for (uint32_t i = 0U; i < plan->leader_count; ++i) {
        plan->leaders[i] = CP_BOARD_NONE;
    }
    for (uint32_t i = 0U; i < work->job.pad_count; ++i) {
        const CpBoardRef source = work->source.board->pad_sources[i];
        const uint32_t part = work->parts[i];
        if (source.kind != CP_BOARD_KIND_PAD || part >= plan->leader_count) {
            continue;
        }
        plan->leaders[part] = plan->leaders[part] == CP_BOARD_NONE ? source.index
                                                                   : plan->leaders[part];
        parts[source.index] = plan->leaders[part];
    }
}

void cp_route_plan_facts(CpRoutePlan *plan)
{
    const CpRouteBoard *work = &plan->work;
    CpRouteFacts *found = &plan->found;
    for (uint32_t i = 0U; i < plan->source.index->net_count; ++i) {
        found->open[i] = work->nets[i].open;
        found->alone[i] = work->nets[i].alone;
    }
    name_parts(plan);
    found->near_vias = work->facts.near_vias;
    found->near_rings = work->facts.near_rings;
}

void cp_route_plan_copy_facts(const CpRoutePlan *plan, const CpRouteFacts *from, CpRouteFacts *to)
{
    for (uint32_t i = 0U; i < plan->source.index->net_count; ++i) {
        to->open[i] = from->open[i];
        to->alone[i] = from->alone[i];
    }
    for (uint32_t i = 0U; i < plan->source.index->counts.pads; ++i) {
        to->parts[i] = from->parts[i];
    }
    to->near_vias = from->near_vias;
    to->near_rings = from->near_rings;
}

/* Are two pads that were in one part still in one part? */
static bool keeps_parts(const CpRoutePlan *plan, const CpRouteFacts *before)
{
    const uint32_t *parts = plan->found.parts;
    bool good = true;
    for (uint32_t i = 0U; good && i < plan->source.index->counts.pads; ++i) {
        const uint32_t first = before->parts[i];
        good = (bool)(first == CP_BOARD_NONE
                      || (parts[i] != CP_BOARD_NONE && parts[i] == parts[first]));
    }
    return good;
}

bool cp_route_plan_is_as_good(const CpRoutePlan *plan, const CpRouteFacts *before)
{
    const CpRouteFacts *found = &plan->found;
    bool good = (bool)(found->near_vias <= before->near_vias
                       && found->near_rings <= before->near_rings);
    for (uint32_t i = 0U; good && i < plan->source.index->net_count; ++i) {
        good = (bool)(found->open[i] <= before->open[i] && found->alone[i] <= before->alone[i]);
    }
    return good && keeps_parts(plan, before);
}
