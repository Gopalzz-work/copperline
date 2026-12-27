#include "measure_current.h"

/* The path of a current: its nets and its ends.
 *
 * The obligation names a net, or the pins between which the current flows. The pins can be
 * subjects, or what the subject serves. With two or more pins on a net, the path is between
 * them. With a net and fewer pins, it is from each pad of the net to each other pad. */

enum {
    PATH = (1 << CP_OBL_ROLE_SUBJECT) | (1 << CP_OBL_ROLE_SERVES)
};

/* ---- Nets ----------------------------------------------------------------------------- */

static void add_net(CpMeasure *m, uint32_t net, CpMeasureCurrentNets *list)
{
    for (uint32_t i = 0U; i < list->count; ++i) {
        if (list->nets[i] == net) {
            return;
        }
    }
    if (net == CP_BOARD_NONE) {
        return;
    }
    if (list->count >= (uint32_t)CP_MEASURE_CURRENT_NETS) {
        cp_measure_give_up(m, "The parts of the obligation have too many nets.");
        return;
    }
    list->nets[list->count] = net;
    list->count++;
}

/* The obligation names the net itself. */
static bool is_named(const CpMeasure *m, uint32_t net)
{
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)PATH, &i); ++i) {
        if (m->objects[i].object->kind == CP_OBL_OBJECT_NET && m->objects[i].net == net) {
            return true;
        }
    }
    return false;
}

/* Step through the pins and the pads of parts on a net that the obligation names. A pin with
 * several pads comes one time. */
typedef struct {
    uint32_t object;
    uint32_t pad;
} Named;

/* An earlier object has this pad already. */
static bool is_known(const CpMeasure *m, const Named *at)
{
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)PATH, &i) && i < at->object; ++i) {
        uint32_t other = at->pad;
        if (cp_measure_pad_next(m, &m->objects[i], &other) && other == at->pad) {
            return true;
        }
    }
    return false;
}

/* The next pad of one object. */
static bool next_pad(const CpMeasure *m, uint32_t net, Named *at)
{
    const CpMeasureObject *object = &m->objects[at->object];
    const bool pin = (bool)(object->object->kind == CP_OBL_OBJECT_PIN);
    if (!pin && object->object->kind != CP_OBL_OBJECT_PART) {
        return false;
    }
    for (; cp_measure_pad_next(m, object, &at->pad); at->pad++) {
        if ((!pin || at->pad == object->ref.index) && m->index->pads[at->pad].net == net
            && !is_known(m, at)) {
            return true;
        }
    }
    return false;
}

static bool next_named(const CpMeasure *m, uint32_t net, Named *at)
{
    for (; cp_measure_object_next(m, (unsigned)PATH, &at->object); at->object++, at->pad = 0U) {
        if (next_pad(m, net, at)) {
            return true;
        }
    }
    return false;
}

static uint32_t count_named(const CpMeasure *m, uint32_t net)
{
    uint32_t count = 0U;
    for (Named at = {0U, 0U}; next_named(m, net, &at); at.pad++) {
        count++;
    }
    return count;
}

/* A net without a path. The nets of a part that the subject only serves need none: it is an end of
 * the path of another net. */
static bool has_path(CpMeasure *m, uint32_t net)
{
    if (is_named(m, net) || count_named(m, net) > 1U) {
        return true;
    }
    Named at = {0U, 0U};
    if (next_named(m, net, &at)
        && (m->objects[at.object].object->kind == CP_OBL_OBJECT_PIN
            || m->objects[at.object].object->role == CP_OBL_ROLE_SUBJECT)) {
        cp_measure_skipped(m, 1U);
        cp_measure_say_object(m, (CpBoardRef){CP_BOARD_KIND_PAD, at.pad});
        cp_measure_say(m, " is the only pin on ");
        cp_measure_say_net(m, net);
        cp_measure_say(m, " that the obligation names, so it gives no path.");
    }
    return false;
}

static void add_object(CpMeasure *m, const CpMeasureObject *object, CpMeasureCurrentNets *list)
{
    switch (object->object->kind) {
    case CP_OBL_OBJECT_NET:
    case CP_OBL_OBJECT_PIN:
        add_net(m, object->net, list);
        break;
    case CP_OBL_OBJECT_PART:
        for (uint32_t pad = 0U; cp_measure_pad_next(m, object, &pad); ++pad) {
            add_net(m, m->index->pads[pad].net, list);
        }
        break;
    case CP_OBL_OBJECT_SYMBOL:
    case CP_OBL_OBJECT_SYMBOL_PIN:
    case CP_OBL_OBJECT_ZONE:
    case CP_OBL_OBJECT_TRACK:
    case CP_OBL_OBJECT_VIA:
    case CP_OBL_OBJECT_KIND_COUNT:
    default:
        cp_measure_incomplete(m, "A path of a current needs a net, or two pins on one net.");
        break;
    }
}

void cp_measure_current_nets(CpMeasure *m, CpMeasureCurrentNets *list)
{
    CpMeasureCurrentNets all = {.count = 0U};
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)PATH, &i); ++i) {
        add_object(m, &m->objects[i], &all);
    }
    list->count = 0U;
    for (uint32_t i = 0U; i < all.count; ++i) {
        if (has_path(m, all.nets[i])) {
            list->nets[list->count] = all.nets[i];
            list->count++;
        }
    }
    if (list->count == 0U && !m->answer->value.incomplete) {
        cp_measure_incomplete(m, "The obligation names no net, and no two pins on one net.");
    }
    if (list->count > 0U) {
        cp_measure_series(m);
    }
}

/* ---- Copper --------------------------------------------------------------------------- */

CpGeomNet *cp_measure_current_copper(CpMeasure *m, uint32_t net)
{
    cp_measure_trial_end(m);
    CpGeomNet *geom = cp_measure_net(m, net);
    if (geom == NULL || m->coppers[m->copper_of[net] - 1U].broken != 0U) {
        /* Without all copper, a way can look too narrow. */
        cp_measure_skipped(m, 1U);
        return NULL;
    }
    if (m->answer == &m->trial && m->fix.count > 0U) {
        return cp_measure_trial(m, net);
    }
    return geom;
}

/* A pad can be an opening for solder paste only. */
static bool has_copper(const CpMeasure *m, uint32_t pad)
{
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        if (cp_board_copper_state(m->index, ref, (CpBoardLayer)i) != CP_BOARD_COPPER_NONE) {
            return true;
        }
    }
    return false;
}

static bool add_named_ends(CpMeasure *m, uint32_t net)
{
    for (Named at = {0U, 0U}; next_named(m, net, &at); at.pad++) {
        const bool pin = (bool)(m->objects[at.object].object->kind == CP_OBL_OBJECT_PIN);
        if (!cp_measure_end(m, at.pad, pin)) {
            return false;
        }
    }
    return true;
}

static bool add_ends(CpMeasure *m, uint32_t net)
{
    const CpBoardNet *record = &m->index->nets[net];
    if (count_named(m, net) > 1U) {
        return add_named_ends(m, net);
    }
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        const uint32_t pad = m->index->net_items[record->first_item + i].index;
        if (cp_measure_is_pin(m, pad) && has_copper(m, pad) && !cp_measure_end(m, pad, false)) {
            return false;
        }
    }
    return true;
}

/* ---- Pads without a way ------------------------------------------------------------------ */

static uint32_t door_set(CpMeasurePassages *graph, uint32_t door)
{
    return cp_measure_set_of(graph->area, graph->doors[door].node);
}

/* The first door of an end if all its doors are on one piece of copper, or CP_BOARD_NONE. */
static uint32_t piece_of(CpMeasurePassages *graph, const CpMeasureEnd *end)
{
    if (end->door_count == 0U) {
        return CP_BOARD_NONE;
    }
    const uint32_t piece = door_set(graph, end->first_door);
    for (uint32_t i = 1U; i < end->door_count; ++i) {
        if (door_set(graph, end->first_door + i) != piece) {
            return CP_BOARD_NONE;
        }
    }
    return piece;
}

/* The piece of copper with the most ends. */
static uint32_t main_piece(CpMeasure *m)
{
    CpMeasurePassages *graph = &m->passages;
    uint32_t best = CP_BOARD_NONE;
    cp_measure_sets_start(graph->area, graph->node_count);
    for (uint32_t i = 0U; i < graph->passage_count; ++i) {
        const CpGeomStep *step = &m->steps[i];
        if ((uint32_t)step->root < graph->first_end) {
            graph->area[cp_measure_set_of(graph->area, (uint32_t)step->root)] =
                cp_measure_set_of(graph->area, (uint32_t)step->left);
        }
    }
    cp_measure_clear(graph->mark, graph->node_count);
    for (uint32_t i = 0U; i < graph->end_count; ++i) {
        const uint32_t piece = piece_of(graph, &graph->ends[i]);
        if (piece != CP_BOARD_NONE) {
            graph->mark[piece]++;
            best = best == CP_BOARD_NONE || graph->mark[piece] > graph->mark[best] ? piece : best;
        }
    }
    return best;
}

/* Say which pads have no copper to the others. */
static void find_open_ends(CpMeasure *m, uint32_t net)
{
    CpMeasurePassages *graph = &m->passages;
    const uint32_t piece = main_piece(m);
    uint32_t open = 0U;
    uint32_t first = 0U;
    for (uint32_t i = graph->end_count; i > 0U; --i) {
        if (piece_of(graph, &graph->ends[i - 1U]) != piece) {
            open++;
            first = i - 1U;
        }
    }
    if (open == 0U) {
        return;
    }
    cp_measure_skipped(m, open);
    cp_measure_incomplete(m, "");
    cp_measure_say_net(m, net);
    cp_measure_say(m, " is not completely routed: ");
    cp_measure_say_object(m, graph->ends[first].pad);
    if (open > 1U) {
        cp_measure_say(m, " and ");
        cp_measure_say_count(m, open - 1U, "other pad");
        cp_measure_say(m, " have no copper to the other pads.");
    } else {
        cp_measure_say(m, " has no copper to the other pads.");
    }
}

static bool find_ways(CpMeasure *m, uint32_t net, CpGeomNet *geom, bool thick)
{
    if (!cp_measure_passages(m, geom, thick) || !add_ends(m, net)
        || !cp_measure_passages_ready(m)) {
        return false;
    }
    if (m->passages.end_count < 2U) {
        cp_measure_say_net(m, net);
        cp_measure_say(m, " has fewer than two pads, so it has no path.");
        return false;
    }
    find_open_ends(m, net);
    cp_measure_examined(m, m->passages.join_count);
    cp_measure_compared_net(m, net);
    return (bool)(m->passages.join_count > 0U);
}

bool cp_measure_current_ways(CpMeasure *m, uint32_t net, CpGeomNet *geom)
{
    return find_ways(m, net, geom, false);
}

bool cp_measure_current_sections(CpMeasure *m, uint32_t net, CpGeomNet *geom)
{
    return find_ways(m, net, geom, true);
}
