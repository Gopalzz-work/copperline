#include "measure_current.h"
#include <math.h>

/* Traces and vias with a large current: CP_OBL_FAMILY_CURRENT.
 *
 * This file has the rules that need only the copper: the narrowest place and the number of
 * vias. See measure_density.c for the current density and the temperature. */

/* ---- The narrowest copper ------------------------------------------------------------------ */

/* The passages are in order, so the last one is the narrowest. */
const CpMeasureTie *cp_measure_narrowest_tie(const CpMeasurePassages *graph)
{
    const CpMeasureTie *best = &graph->joins[0];
    for (uint32_t i = 1U; i < graph->join_count; ++i) {
        best = graph->joins[i].passage > best->passage ? &graph->joins[i] : best;
    }
    return best;
}

/* The other ways between the same ends. */
static void look_beside(CpMeasure *m, const CpMeasureTie *join, CpMeasureWidth *width)
{
    CpMeasureNarrowest narrow = {.width = 0};
    CpMeasureChange change;
    width->has_vias = (bool)(cp_measure_layer_change(m, join, &change) && change.found);
    cp_measure_find_ways(m, join);
    width->has_branch = (bool)(
        cp_measure_narrow_branch(m, join, (double)(width->narrow.width - width->narrow.error)
                                 - (double)(2 * CP_GEOM_ROUND_ERROR_NM), &width->branch)
        && cp_measure_look_at_neck(m, width->net, &width->branch, &narrow));
    if (width->has_branch) {
        width->branch.width = (double)narrow.width;
    }
}

static void compare_net(CpMeasure *m, uint32_t net, CpGeomNet *geom, CpMeasureWidth *best)
{
    CpMeasureWidth width = {.found = true, .net = net};
    if (!cp_measure_current_ways(m, net, geom)) {
        return;
    }
    const CpMeasureTie *join = cp_measure_narrowest_tie(&m->passages);
    width.pads[0] = m->passages.ends[join->one].pad;
    width.pads[1] = m->passages.ends[join->two].pad;
    cp_measure_passage_neck(m, join->passage, &width.neck);
    if (!cp_measure_look_at_neck(m, net, &width.neck, &width.narrow)) {
        cp_measure_skipped(m, 1U);
        return;
    }
    const bool better = (bool)(best->found && width.narrow.width >= best->narrow.width);
    cp_measure_spread_add(&best->all, width.narrow.width, width.narrow.error);
    if (better) {
        return;
    }
    look_beside(m, join, &width);
    width.all = best->all;
    *best = width;
}

void cp_measure_find_width(CpMeasure *m, CpMeasureWidth *best)
{
    CpMeasureCurrentNets list;
    const CpMeasureWidth none = {.found = false};
    *best = none;
    cp_measure_current_nets(m, &list);
    for (uint32_t i = 0U; i < list.count; ++i) {
        CpGeomNet *geom = cp_measure_current_copper(m, list.nets[i]);
        if (geom != NULL) {
            compare_net(m, list.nets[i], geom, best);
        }
    }
}

static void say_width(CpMeasure *m, const CpMeasureWidth *width)
{
    cp_measure_say(m, "The narrowest copper of ");
    cp_measure_say_net(m, width->net);
    cp_measure_say(m, " between ");
    cp_measure_say_object(m, width->pads[0]);
    cp_measure_say(m, " and ");
    cp_measure_say_object(m, width->pads[1]);
    cp_measure_say(m, " is ");
    cp_measure_say_mm(m, width->narrow.width);
    cp_measure_say(m, " wide on ");
    cp_measure_say_layer(m, width->neck.layer);
    if (width->neck.end != CP_BOARD_NONE) {
        cp_measure_say(m, ", at the edge of a pad");
    } else if (width->narrow.object.kind != CP_BOARD_KIND_NONE) {
        cp_measure_say(m, ", in ");
        cp_measure_say_object(m, width->narrow.object);
    }
    cp_measure_say(m, ".");
    if (width->has_branch) {
        cp_measure_say(m, "A branch beside this path has only ");
        cp_measure_say_mm(m, (int64_t)llround(width->branch.width));
        cp_measure_say(m, " of copper on ");
        cp_measure_say_layer(m, width->branch.layer);
        cp_measure_say(m, ".");
    }
    if (width->has_vias) {
        cp_measure_say(m, "The path goes through vias. This width does not include their "
                          "plating.");
    }
}

static void place_neck(CpMeasure *m, const CpMeasureNeck *neck, CpBoardRef one, CpBoardRef two)
{
    const CpMeasurePlace place = {cp_measure_middle(neck->from, neck->to), neck->layer, one, two};
    cp_measure_place(m, &place);
}

static void copper_width(CpMeasure *m)
{
    const CpBoardRef none = {CP_BOARD_KIND_NONE, 0U};
    CpMeasureWidth width;
    cp_measure_find_width(m, &width);
    if (!width.found) {
        return;
    }
    cp_measure_value(m, cp_measure_spread_smallest(&width.all));
    say_width(m, &width);
    place_neck(m, &width.neck, width.narrow.object, width.pads[1]);
    if (width.has_branch) {
        place_neck(m, &width.branch, none, none);
    }
}

/* ---- The number of vias ---------------------------------------------------------------- */

static void compare_changes(CpMeasure *m, uint32_t net, CpMeasureVias *best)
{
    const CpMeasurePassages *graph = &m->passages;
    /* No layer change has fewer than one via. */
    for (uint32_t i = 0U; i < graph->join_count && !(best->change.found
                                                     && best->change.count <= 1U); ++i) {
        const CpMeasureTie *join = &graph->joins[i];
        CpMeasureChange change;
        if (cp_measure_layer_change(m, join, &change) && change.found
            && (!best->change.found || change.count < best->change.count)) {
            const CpMeasureVias next = {
                change, net, {graph->ends[join->one].pad, graph->ends[join->two].pad}};
            *best = next;
        }
    }
}

void cp_measure_find_vias(CpMeasure *m, CpMeasureVias *best)
{
    CpMeasureCurrentNets list;
    const CpMeasureVias none = {.change = {.found = false}};
    *best = none;
    cp_measure_current_nets(m, &list);
    for (uint32_t i = 0U; i < list.count; ++i) {
        CpGeomNet *geom = cp_measure_current_copper(m, list.nets[i]);
        if (geom != NULL && cp_measure_current_ways(m, list.nets[i], geom)) {
            compare_changes(m, list.nets[i], best);
        }
    }
}

CpBoardRef cp_measure_link_object(const CpMeasure *m, const CpBoardNet *net, uint32_t link)
{
    const CpBoardRef none = {CP_BOARD_KIND_NONE, 0U};
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < net->item_count; ++i) {
        const CpBoardRef ref = m->index->net_items[net->first_item + i];
        CpGeomLink next;
        if (!cp_geom_board_link(m->index, ref, &next)) {
            continue;
        }
        if (count == link) {
            return ref;
        }
        count++;
    }
    return none;
}

static void place_vias(CpMeasure *m, const CpMeasureVias *vias)
{
    const CpBoardRef none = {CP_BOARD_KIND_NONE, 0U};
    const uint32_t shown = vias->change.count < (uint32_t)CP_MEASURE_PLACES
        ? vias->change.count : (uint32_t)CP_MEASURE_PLACES;
    for (uint32_t i = 0U; i < shown; ++i) {
        const CpBoardRef ref = cp_measure_link_object(m, &m->index->nets[vias->net],
                                                      vias->change.vias[i]);
        CpGeomLink link;
        if (cp_geom_board_link(m->index, ref, &link)) {
            const CpMeasurePlace place = {link.at, vias->change.from, ref, none};
            cp_measure_place(m, &place);
        }
    }
    if (shown < vias->change.count) {
        m->answer->value.places_cut = true;
    }
}

static void via_count(CpMeasure *m)
{
    CpMeasureVias vias;
    cp_measure_find_vias(m, &vias);
    if (!vias.change.found) {
        if (m->answer->value.examined > 0U && m->answer->value.skipped == 0U
            && !m->answer->value.incomplete) {
            cp_measure_none_found(m, "The path of the current has no layer change.");
        }
        return;
    }
    cp_measure_count(m, vias.change.count);
    cp_measure_say(m, "The current of ");
    cp_measure_say_net(m, vias.net);
    cp_measure_say(m, " between ");
    cp_measure_say_object(m, vias.pads[0]);
    cp_measure_say(m, " and ");
    cp_measure_say_object(m, vias.pads[1]);
    cp_measure_say(m, " goes from ");
    cp_measure_say_layer(m, vias.change.from);
    cp_measure_say(m, " to ");
    cp_measure_say_layer(m, vias.change.to);
    cp_measure_say(m, " through ");
    cp_measure_say_count(m, vias.change.count, "via");
    cp_measure_say(m, ".");
    place_vias(m, &vias);
}

/* ---- The rules --------------------------------------------------------------------------- */

void cp_measure_current(CpMeasure *m, CpOblRuleId rule)
{
    switch (rule) {
    case CP_OBL_CURRENT_COPPER_WIDTH:
        copper_width(m);
        break;
    case CP_OBL_CURRENT_VIA_COUNT:
        via_count(m);
        break;
    case CP_OBL_CURRENT_VOLTAGE_DROP:
        cp_measure_voltage_drop(m);
        break;
    case CP_OBL_CURRENT_DENSITY:
        cp_measure_density(m);
        break;
    case CP_OBL_CURRENT_TEMPERATURE:
        cp_measure_copper_temperature(m);
        break;
    default:
        m->answer->value.ran = false;
        break;
    }
}
