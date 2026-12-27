#include "recognise_circuit.h"

/* One order for the parts, the nets and the pads of a net. It comes from the
 * references and the net names, so the order of a file has no effect: the first
 * part that a rule finds is always the same one. */

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool comes_before(const CpRcCircuit *c, bool nets, uint32_t left, uint32_t right)
{
    return nets ? cp_rc_net_before(c, left, right) : cp_rc_part_before(c, left, right);
}

/* Two sorted runs beside each other: from start to middle, and to end. */
typedef struct {
    size_t start;
    size_t middle;
    size_t end;
} Runs;

/* Join two runs. Equal records keep their order. */
static void merge_runs(const CpRcCircuit *c, bool nets, const uint32_t *from, uint32_t *to,
                       const Runs *runs)
{
    size_t left = runs->start;
    size_t right = runs->middle;
    for (size_t at = runs->start; at < runs->end; ++at) {
        bool take_right = (bool)(left >= runs->middle
                                 || (right < runs->end
                                     && comes_before(c, nets, from[right], from[left])));
        if (take_right) {
            to[at] = from[right];
            right++;
        } else {
            to[at] = from[left];
            left++;
        }
    }
}

static void sort_records(const CpRcCircuit *c, bool nets, uint32_t *items, size_t count)
{
    uint32_t *from = items;
    uint32_t *to = c->r->work;
    for (size_t i = 0U; i < count; ++i) {
        items[i] = (uint32_t)i;
    }
    for (size_t width = 1U; width < count; width *= 2U) {
        for (size_t start = 0U; start < count; start += width * 2U) {
            Runs runs = {start, start + width, start + (width * 2U)};
            runs.middle = runs.middle < count ? runs.middle : count;
            runs.end = runs.end < count ? runs.end : count;
            merge_runs(c, nets, from, to, &runs);
        }
        uint32_t *swap = from;
        from = to;
        to = swap;
    }
    for (size_t i = 0U; i < count && from != items; ++i) {
        items[i] = from[i];
    }
}

/* Count a pad for its net and store it at its place, if store is true. */
static void order_pad(CpRcCircuit *c, uint32_t pad, bool store)
{
    CpRecognition *r = c->r;
    uint32_t net = cp_rc_pad_of(c, pad)->net;
    if (net >= c->board->net_count) {
        return;
    }
    if (store) {
        r->net_pads[r->more[net]] = pad;
    }
    r->more[net]++;
}

/* Go through the pads in the order of their parts: first count them for each
 * net, then store them. */
static void order_pads(CpRcCircuit *c, bool store)
{
    for (uint32_t n = 0U; n < c->board->counts.footprints; ++n) {
        const CpBoardFootprint *fp = cp_rc_part_of(c, c->r->part_order[n]);
        for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
            order_pad(c, pad, store);
        }
    }
}

void cp_rc_circuit_order(CpRcCircuit *c)
{
    CpRecognition *r = c->r;
    uint32_t total = 0U;
    sort_records(c, false, r->part_order, c->board->counts.footprints);
    sort_records(c, true, r->net_order, c->board->net_count);
    for (uint32_t net = 0U; net < c->board->net_count; ++net) {
        r->more[net] = 0U;
    }
    order_pads(c, false);
    for (uint32_t net = 0U; net < c->board->net_count; ++net) {
        r->net_first[net] = total;
        r->net_count[net] = r->more[net];
        r->more[net] = total;
        total += r->net_count[net];
        r->work[net] = 0U; /* The finders expect an empty table. */
    }
    order_pads(c, true);
}

uint32_t cp_rc_part_at(const CpRcCircuit *c, uint32_t at)
{
    return c->r->part_order[at];
}

uint32_t cp_rc_net_at(const CpRcCircuit *c, uint32_t at)
{
    return c->r->net_order[at];
}

uint32_t cp_rc_net_pads(const CpRcCircuit *c, uint32_t net)
{
    return net < c->board->net_count ? c->r->net_count[net] : 0U;
}

uint32_t cp_rc_net_pad(const CpRcCircuit *c, uint32_t net, uint32_t at)
{
    return c->r->net_pads[c->r->net_first[net] + at];
}
