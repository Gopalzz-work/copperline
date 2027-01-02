#include "measure_work.h"

/* The nearest via of a pad in the copper with the edits of a fix.
 *
 * A new track or a wider one can touch copper of its net that it did not touch before, and a pad
 * then has a shorter way to another via. So a fix looks at each pad again. The rules for the
 * nearest via are the ones of cp_measure_near_via. */

enum {
    /* A way can be shorter than the straight distance by its errors. */
    WAY_ERROR = 20000
};

/* One link of the net after the edits. The new vias come after the ones of the board. */
typedef struct {
    CpBoardRef ref;
    int64_t distance; /* From the pad in a straight line, without the error. */
    uint32_t place;
} Link;

typedef struct {
    CpBoardRef pad;
    CpBoardBox box;
    uint32_t net;
    CpBoardLayer layer;
    uint32_t board_links;
    uint32_t first_link;
} Search;

static Link link_at(const CpMeasure *m, const Search *search, uint32_t place, CpBoardRef via)
{
    const bool board = (bool)(place < search->board_links);
    const CpBoardPoint at = board ? search->box.min : m->fix.edits[via.index].at;
    const CpBoardBox middle = {at, at};
    const CpBoardBox box = board ? m->link_boxes[search->first_link + place]
                                 : cp_measure_larger_box(middle, m->fix.edits[via.index].width / 2);
    const double gap = cp_measure_box_gap(search->box, box) - (double)WAY_ERROR;
    const Link link = {board ? cp_measure_link_ref(m, search->net, place) : via,
                       gap > 0.0 ? (int64_t)gap : 0, place};
    return link;
}

/* The next link on the layer, in the order of the straight distances. */
static bool next_link(const CpMeasure *m, const Search *search, Link *link)
{
    const CpGeomNet *geom = &m->trial_geom;
    CpBoardRef via = {CP_BOARD_KIND_NONE, 0U};
    Link best = {via, INT64_MAX, 0U};
    for (uint32_t i = 0U; i < geom->link_count; ++i) {
        if (i >= search->board_links && !cp_measure_trial_new_via(m, search->net, &via)) {
            break;
        }
        const Link next = link_at(m, search, i, via);
        const bool later = (bool)(next.distance > link->distance
                                  || (next.distance == link->distance && i > link->place));
        if (later && next.distance < best.distance
            && (geom->links[i].layers & (1U << search->layer)) != 0U) {
            best = next;
        }
        via.index += i >= search->board_links ? 1U : 0U;
    }
    *link = best;
    return (bool)(best.distance < INT64_MAX);
}

static bool look_on_layer(CpMeasure *m, const Search *search, CpMeasureOwnVia *near)
{
    Link link = {{CP_BOARD_KIND_NONE, 0U}, -1, 0U};
    for (uint32_t i = 0U; i < m->trial_geom.link_count && next_link(m, search, &link); ++i) {
        CpMeasureWay way;
        if (near->found && link.distance > near->distance + (int64_t)CP_MEASURE_EQUAL_WAYS) {
            break;
        }
        if (!cp_measure_trial_way(m, search->pad, link.ref, search->layer, &way)) {
            return false;
        }
        if (way.found) {
            const CpMeasureOwnVia next = {true, link.ref, search->layer, way.length, way.error, m->trial_geom.links[link.place].at};
            cp_measure_keep_nearer(near, &next);
        }
    }
    return true;
}

bool cp_measure_trial_near_via(CpMeasure *m, uint32_t pad, CpMeasureOwnVia *near)
{
    const CpBoardPad *record = &m->index->pads[pad];
    const CpMeasureCopper *copper = &m->coppers[m->copper_of[record->net] - 1U];
    const CpMeasureOwnVia none = {
        false, {CP_BOARD_KIND_NONE, 0U}, (CpBoardLayer)CP_BOARD_NO_LAYER, 0, 0, {0, 0}};
    Search search = {{CP_BOARD_KIND_PAD, pad}, record->box, record->net, 0U, copper->link_count,
                     copper->first_link};
    CpGeomLink own;
    *near = none;
    if (cp_geom_board_link(m->index, search.pad, &own)) {
        near->found = true;
        return true;
    }
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        search.layer = (CpBoardLayer)i;
        if (cp_board_copper_at(m->index, search.pad, search.layer) != NULL
            && !look_on_layer(m, &search, near)) {
            return false;
        }
    }
    return true;
}
