#include "calc_copper_net.h"

#include <math.h>

/* Conjugate gradients with a multigrid preconditioner. Each level joins about
 * four nodes with strong links into one node of the next level. */

enum {
    MAX_CYCLE_MOVES = 1 << 20,
    FALLBACK_SWEEPS = 8,
    VISITS = 2 /* A W-cycle visits each coarse level two times. */
};

/* The share of the strongest link that a link needs to join two nodes. */
static const double strong_share = 0.25;
/* Joined nodes move together, which makes a coarse level too stiff. */
static const double coarse_scale = 0.6;
/* Of the potentials. The error of the power is much smaller. */
static const double tolerance = 1e-8;
static const uint32_t none = UINT32_MAX;

void cp_net_clear(CpNet *net)
{
    if (net == NULL) {
        return;
    }
    net->link_count = 0U;
    net->used_links = 0U;
    net->level_count = 0U;
    net->steps = 0U;
    net->direct = false;
    net->full = false;
    for (size_t i = 0U; i < (size_t)CP_NET_MAX_NODES; ++i) {
        net->ground[i] = 0.0;
    }
}

void cp_net_link(CpNet *net, uint32_t a, uint32_t b, double conductance) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (net == NULL || a == b || !(conductance > 0.0)) {
        return;
    }
    if (a == CP_NET_GROUND || b == CP_NET_GROUND) {
        const uint32_t node = a == CP_NET_GROUND ? b : a;
        if (node >= (uint32_t)CP_NET_MAX_NODES) {
            net->full = true;
            return;
        }
        net->ground[node] += conductance;
        return;
    }
    if (a >= (uint32_t)CP_NET_MAX_NODES || b >= (uint32_t)CP_NET_MAX_NODES
        || net->link_count >= (uint32_t)CP_NET_MAX_LINKS) {
        net->full = true;
        return;
    }
    net->links[net->link_count].a = a;
    net->links[net->link_count].b = b;
    net->links[net->link_count].conductance = (float)conductance;
    net->link_count++;
}

/* Put each link into the rows of its two nodes. */
static void fill_rows(CpNet *net, const CpNetLevel *level)
{
    uint32_t *row = &net->row[level->first_node];
    uint32_t *size = &net->row_size[level->first_node];
    for (uint32_t i = 0U; i < level->node_count; ++i) {
        size[i] = 0U;
    }
    for (uint32_t i = 0U; i < net->link_count; ++i) {
        size[net->links[i].a]++;
        size[net->links[i].b]++;
    }
    uint32_t next = level->first_entry;
    for (uint32_t i = 0U; i < level->node_count; ++i) {
        row[i] = next;
        next += size[i];
        size[i] = 0U;
    }
    for (uint32_t i = 0U; i < net->link_count; ++i) {
        const CpNetLink link = net->links[i];
        CpNetEntry *a = &net->entries[row[link.a] + size[link.a]];
        CpNetEntry *b = &net->entries[row[link.b] + size[link.b]];
        a->to = link.b;
        a->conductance = link.conductance;
        b->to = link.a;
        b->conductance = link.conductance;
        size[link.a]++;
        size[link.b]++;
    }
}

/* Write the sum of the parallel links to each neighbour. Return the conductance of
 * all links of the row. */
static double write_sums(CpNet *net, uint32_t start, uint32_t end) // NOLINT(bugprone-easily-swappable-parameters)
{
    double all = 0.0;
    for (uint32_t k = start; k < end; ++k) {
        net->entries[k].conductance = (float)net->step[net->entries[k].to];
        all += (double)net->entries[k].conductance;
    }
    return all;
}

/* Add the parallel links of the row of one node, and move the row to start. Two
 * pads can have thousands of equal links, so the sums are double. The diagonal
 * comes from the rounded sums: with any other sum, the difference would be a
 * conductance to the ground. */
static void merge_row(CpNet *net, uint32_t at, uint32_t start) // NOLINT(bugprone-easily-swappable-parameters)
{
    const uint32_t end = net->row[at] + net->row_size[at];
    uint32_t next = start;
    for (uint32_t k = net->row[at]; k < end; ++k) {
        const CpNetEntry entry = net->entries[k];
        const uint32_t seen = net->mark[entry.to];
        if (seen != none && seen >= start && seen < next) {
            net->step[entry.to] += (double)entry.conductance;
        } else {
            net->mark[entry.to] = next;
            net->step[entry.to] = (double)entry.conductance;
            net->entries[next] = entry;
            next++;
        }
    }
    net->row[at] = start;
    net->row_size[at] = next - start;
    net->diagonal[at] = net->ground[at] + write_sums(net, start, next);
}

/* Merge all rows and close the gaps between them. */
static void merge_rows(CpNet *net, CpNetLevel *level)
{
    uint32_t next = level->first_entry;
    for (uint32_t i = 0U; i < level->node_count; ++i) {
        net->mark[i] = none;
    }
    for (uint32_t i = 0U; i < level->node_count; ++i) {
        merge_row(net, level->first_node + i, next);
        next += net->row_size[level->first_node + i];
    }
    level->entry_count = next - level->first_entry;
}

static bool build_rows(CpNet *net, CpNetLevel *level)
{
    const uint64_t end = (uint64_t)level->first_entry + 2U * (uint64_t)net->link_count;
    if (end > (uint64_t)CP_NET_ALL_ENTRIES) {
        return false;
    }
    fill_rows(net, level);
    merge_rows(net, level);
    return true;
}

/* Mark the neighbours of a node, and put the new ones into the queue. Return the
 * new length of the queue. */
static uint32_t mark_near(CpNet *net, uint32_t node, uint32_t used) // NOLINT(bugprone-easily-swappable-parameters)
{
    const uint32_t end = net->row[node] + net->row_size[node];
    for (uint32_t k = net->row[node]; k < end; ++k) {
        const uint32_t to = net->entries[k].to;
        if (net->mark[to] == 0U) {
            net->mark[to] = 1U;
            net->group[used] = to;
            used++;
        }
    }
    return used;
}

/* Remove the nodes without a path to the ground: their equations have no
 * solution. */
static void drop_floating(CpNet *net, uint32_t node_count)
{
    uint32_t *queue = net->group;
    uint32_t used = 0U;
    for (uint32_t i = 0U; i < node_count; ++i) {
        net->mark[i] = net->ground[i] > 0.0 ? 1U : 0U;
        if (net->mark[i] != 0U) {
            queue[used] = i;
            used++;
        }
    }
    for (uint32_t head = 0U; head < used; ++head) {
        used = mark_near(net, queue[head], used);
    }
    for (uint32_t i = 0U; i < node_count; ++i) {
        if (net->mark[i] == 0U) {
            net->row_size[i] = 0U;
            net->diagonal[i] = 0.0;
        }
    }
}

/* The neighbour without a group that has the strongest link to a node, or none
 * if another link is much stronger. */
static uint32_t find_partner(const CpNet *net, const CpNetLevel *level, uint32_t node,
                             const uint32_t *group)
{
    const uint32_t start = net->row[level->first_node + node];
    const uint32_t end = start + net->row_size[level->first_node + node];
    uint32_t best = none;
    double strongest = 0.0;
    double best_free = 0.0;
    for (uint32_t k = start; k < end; ++k) {
        const double value = (double)net->entries[k].conductance;
        strongest = fmax(strongest, value);
        if (group[net->entries[k].to] == none && value > best_free) {
            best_free = value;
            best = net->entries[k].to;
        }
    }
    return best_free >= strong_share * strongest ? best : none;
}

/* Join each node with its partner. Return the number of groups. All nodes without
 * a path to the ground are one group, which has no equation. */
static uint32_t pair_nodes(const CpNet *net, const CpNetLevel *level, uint32_t *group)
{
    uint32_t count = 0U;
    uint32_t floating = none;
    for (uint32_t i = 0U; i < level->node_count; ++i) {
        group[i] = none;
    }
    for (uint32_t i = 0U; i < level->node_count; ++i) {
        if (group[i] != none) {
            continue;
        }
        if (!(net->diagonal[level->first_node + i] > 0.0) && floating != none) {
            group[i] = floating;
            continue;
        }
        if (!(net->diagonal[level->first_node + i] > 0.0)) {
            floating = count;
        }
        /* A node is not its own neighbour, and a floating one has none. */
        const uint32_t partner = find_partner(net, level, i, group);
        group[i] = count;
        if (partner != none) {
            group[partner] = count;
        }
        count++;
    }
    return count;
}

/* Add the links of one node to nodes with a higher number in other groups to the
 * list of links. */
static void join_row(CpNet *net, const CpNetLevel *level, uint32_t node, const uint32_t *group)
{
    const uint32_t start = net->row[level->first_node + node];
    const uint32_t end = start + net->row_size[level->first_node + node];
    for (uint32_t k = start; k < end; ++k) {
        const CpNetEntry entry = net->entries[k];
        if (entry.to > node && group[entry.to] != group[node]) {
            CpNetLink *link = &net->links[net->link_count];
            link->a = group[node];
            link->b = group[entry.to];
            link->conductance = entry.conductance;
            net->link_count++;
        }
    }
}

/* Write the links between the groups of a level to the list of links. */
static void join_links(CpNet *net, const CpNetLevel *level, const uint32_t *group)
{
    net->link_count = 0U;
    for (uint32_t i = 0U; i < level->node_count; ++i) {
        join_row(net, level, i, group);
    }
}

static void join_ground(CpNet *net, const CpNetLevel *level, const uint32_t *group,
                        uint32_t group_count)
{
    for (uint32_t i = 0U; i < group_count; ++i) {
        net->step[i] = 0.0;
    }
    for (uint32_t i = 0U; i < level->node_count; ++i) {
        if (net->diagonal[level->first_node + i] > 0.0) {
            net->step[group[i]] += net->ground[level->first_node + i];
        }
    }
}

/* Make the next level from two rounds of pairs. False if there is no room or no
 * progress. */
static bool add_level(CpNet *net)
{
    const CpNetLevel fine = net->levels[net->level_count - 1U];
    CpNetLevel *next = &net->levels[net->level_count];
    uint32_t *group = &net->group[fine.first_node];
    next->first_node = fine.first_node + fine.node_count;
    next->first_entry = fine.first_entry + fine.entry_count;
    next->node_count = pair_nodes(net, &fine, group);
    if (next->first_node + next->node_count > (uint32_t)CP_NET_ALL_NODES) {
        return false;
    }
    join_ground(net, &fine, group, next->node_count);
    join_links(net, &fine, group);
    for (uint32_t i = 0U; i < next->node_count; ++i) {
        net->ground[next->first_node + i] = net->step[i];
    }
    if (!build_rows(net, next)) {
        return false;
    }
    uint32_t *second = &net->group[next->first_node];
    const uint32_t count = pair_nodes(net, next, second);
    join_ground(net, next, second, count);
    join_links(net, next, second);
    for (uint32_t i = 0U; i < fine.node_count; ++i) {
        group[i] = second[group[i]];
    }
    for (uint32_t i = 0U; i < count; ++i) {
        net->ground[next->first_node + i] = net->step[i];
    }
    next->node_count = count;
    return (bool)(build_rows(net, next) && 5U * (uint64_t)count < 4U * (uint64_t)fine.node_count);
}

/* Write the equations of the last level as a full matrix. */
static void fill_factor(CpNet *net, const CpNetLevel *level)
{
    const uint32_t n = level->node_count;
    double *f = net->factor;
    for (uint32_t i = 0U; i < n * n; ++i) {
        f[i] = 0.0;
    }
    for (uint32_t i = 0U; i < n; ++i) {
        const uint32_t start = net->row[level->first_node + i];
        const double diagonal = net->diagonal[level->first_node + i];
        f[i * n + i] = diagonal > 0.0 ? diagonal : 1.0;
        for (uint32_t k = start; k < start + net->row_size[level->first_node + i]; ++k) {
            f[i * n + net->entries[k].to] = -(double)net->entries[k].conductance;
        }
    }
}

/* The product of the rows a and b of the factor before column end. */
static double row_product(const double *f, uint32_t n, uint32_t a, uint32_t b, uint32_t end) // NOLINT(bugprone-easily-swappable-parameters)
{
    double sum = 0.0;
    for (uint32_t k = 0U; k < end; ++k) {
        sum += f[a * n + k] * f[b * n + k];
    }
    return sum;
}

/* Cholesky factor of the last level. */
static bool factor_last(CpNet *net)
{
    const CpNetLevel *level = &net->levels[net->level_count - 1U];
    const uint32_t n = level->node_count;
    double *f = net->factor;
    if (n > (uint32_t)CP_NET_DIRECT) {
        return false;
    }
    fill_factor(net, level);
    for (uint32_t j = 0U; j < n; ++j) {
        const double square = f[j * n + j] - row_product(f, n, j, j, j);
        if (!(square > 0.0)) {
            return false;
        }
        f[j * n + j] = sqrt(square);
        for (uint32_t i = j + 1U; i < n; ++i) {
            f[i * n + j] = (f[i * n + j] - row_product(f, n, i, j, j)) / f[j * n + j];
        }
    }
    return true;
}

bool cp_net_prepare(CpNet *net, uint32_t node_count)
{
    if (net == NULL || net->full || node_count == 0U
        || node_count > (uint32_t)CP_NET_MAX_NODES) {
        return false;
    }
    net->used_links = net->link_count; /* The coarse levels use the same list. */
    net->levels[0].first_node = 0U;
    net->levels[0].node_count = node_count;
    net->levels[0].first_entry = 0U;
    net->level_count = 1U;
    if (!build_rows(net, &net->levels[0])) {
        return false;
    }
    drop_floating(net, node_count);
    for (uint32_t i = 1U; i < (uint32_t)CP_NET_MAX_LEVELS; ++i) {
        if (net->levels[i - 1U].node_count <= (uint32_t)CP_NET_DIRECT || !add_level(net)) {
            break;
        }
        net->level_count++;
    }
    net->direct = factor_last(net);
    return true;
}

bool cp_net_connected(const CpNet *net, uint32_t node)
{
    return (bool)(net != NULL && net->level_count > 0U
                  && node < net->levels[0].node_count && net->diagonal[node] > 0.0);
}

/* Solve the equation of one node for its potential. */
static void relax(CpNet *net, const CpNetLevel *level, uint32_t node)
{
    const uint32_t at = level->first_node + node;
    const double *x = &net->x[level->first_node];
    const uint32_t end = net->row[at] + net->row_size[at];
    double sum = net->b[at];
    if (!(net->diagonal[at] > 0.0)) {
        net->x[at] = 0.0;
        return;
    }
    for (uint32_t k = net->row[at]; k < end; ++k) {
        sum += (double)net->entries[k].conductance * x[net->entries[k].to];
    }
    net->x[at] = sum / net->diagonal[at];
}

static void sweep(CpNet *net, const CpNetLevel *level, bool forward)
{
    for (uint32_t i = 0U; i < level->node_count; ++i) {
        relax(net, level, forward ? i : level->node_count - 1U - i);
    }
}

/* Give the remaining current of a level to the next level. */
static void go_down(CpNet *net, const CpNetLevel *level, const CpNetLevel *next)
{
    const double *x = &net->x[level->first_node];
    for (uint32_t i = 0U; i < next->node_count; ++i) {
        net->b[next->first_node + i] = 0.0;
        net->x[next->first_node + i] = 0.0;
    }
    for (uint32_t i = 0U; i < level->node_count; ++i) {
        const uint32_t at = level->first_node + i;
        const uint32_t end = net->row[at] + net->row_size[at];
        double sum = net->b[at] - net->diagonal[at] * x[i];
        if (!(net->diagonal[at] > 0.0)) {
            continue;
        }
        for (uint32_t k = net->row[at]; k < end; ++k) {
            sum += (double)net->entries[k].conductance * x[net->entries[k].to];
        }
        net->b[next->first_node + net->group[at]] += sum;
    }
}

static void go_up(CpNet *net, const CpNetLevel *level, const CpNetLevel *next)
{
    for (uint32_t i = 0U; i < level->node_count; ++i) {
        const uint32_t at = level->first_node + i;
        if (net->diagonal[at] > 0.0) {
            net->x[at] += net->x[next->first_node + net->group[at]] / coarse_scale;
        }
    }
}

static void solve_last(CpNet *net)
{
    const CpNetLevel *level = &net->levels[net->level_count - 1U];
    const uint32_t n = level->node_count;
    const double *f = net->factor;
    double *x = &net->x[level->first_node];
    if (!net->direct) {
        for (int i = 0; i < FALLBACK_SWEEPS; ++i) {
            sweep(net, level, true);
            sweep(net, level, false);
        }
        return;
    }
    for (uint32_t i = 0U; i < n; ++i) {
        x[i] = net->b[level->first_node + i];
        for (uint32_t k = 0U; k < i; ++k) {
            x[i] -= f[i * n + k] * x[k];
        }
        x[i] /= f[i * n + i];
    }
    for (uint32_t i = n; i > 0U; --i) {
        for (uint32_t k = i; k < n; ++k) {
            x[i - 1U] -= f[k * n + i - 1U] * x[k];
        }
        x[i - 1U] /= f[(i - 1U) * n + i - 1U];
    }
}

/* Take the solution of the last level up until a level needs another visit.
 * Return that level, or 0 at the end of the cycle. */
static uint32_t climb(CpNet *net, uint32_t *visits)
{
    for (uint32_t at = net->level_count - 1U; at > 0U; --at) {
        const uint32_t above = at - 1U;
        go_up(net, &net->levels[above], &net->levels[at]);
        sweep(net, &net->levels[above], false);
        visits[above]++;
        if (above > 0U && visits[above] < (uint32_t)VISITS) {
            return above;
        }
        visits[above] = 0U;
    }
    return 0U;
}

/* One cycle through all levels: an approximate solution for the current b of
 * level 0. It is the same symmetric operator each time. */
static void cycle(CpNet *net)
{
    uint32_t visits[CP_NET_MAX_LEVELS] = {0U};
    const uint32_t last = net->level_count - 1U;
    uint32_t at = 0U;
    for (uint32_t i = 0U; i < net->levels[0].node_count; ++i) {
        net->x[i] = 0.0;
    }
    for (int move = 0; move < MAX_CYCLE_MOVES; ++move) {
        if (at < last) {
            sweep(net, &net->levels[at], true);
            go_down(net, &net->levels[at], &net->levels[at + 1U]);
            at++;
            continue;
        }
        solve_last(net);
        at = climb(net, visits);
        if (at == 0U) {
            return;
        }
    }
}

/* flow = the current that the potentials in step send into the network. Return
 * the power. */
static double apply(CpNet *net, uint32_t node_count)
{
    double power = 0.0;
    for (uint32_t i = 0U; i < node_count; ++i) {
        const uint32_t end = net->row[i] + net->row_size[i];
        double sum = net->diagonal[i] * net->step[i];
        for (uint32_t k = net->row[i]; k < end; ++k) {
            sum -= (double)net->entries[k].conductance * net->step[net->entries[k].to];
        }
        net->flow[i] = sum;
        power += sum * net->step[i];
    }
    return power;
}

/* Precondition the residual. Return the product of the residual and the
 * result, which is in x. */
static double precondition(CpNet *net, uint32_t node_count)
{
    double product = 0.0;
    for (uint32_t i = 0U; i < node_count; ++i) {
        net->b[i] = net->residual[i];
    }
    cycle(net);
    for (uint32_t i = 0U; i < node_count; ++i) {
        product += net->residual[i] * net->x[i];
    }
    return product;
}

bool cp_net_solve(CpNet *net, const double *current, double *potential)
{
    if (net == NULL || current == NULL || potential == NULL || net->level_count == 0U) {
        return false;
    }
    const uint32_t n = net->levels[0].node_count;
    for (uint32_t i = 0U; i < n; ++i) {
        potential[i] = 0.0;
        net->step[i] = 0.0;
        net->residual[i] = net->diagonal[i] > 0.0 ? current[i] : 0.0;
    }
    double first = 0.0;
    double previous = 1.0;
    for (uint32_t k = 0U; k < (uint32_t)CP_NET_MAX_STEPS; ++k) {
        const double product = precondition(net, n);
        net->steps = k;
        if (k == 0U) {
            first = product;
        }
        if (!isfinite(product) || product < 0.0) {
            return false;
        }
        if (product <= tolerance * tolerance * first) {
            return true;
        }
        const double keep = k == 0U ? 0.0 : product / previous;
        for (uint32_t i = 0U; i < n; ++i) {
            net->step[i] = net->x[i] + keep * net->step[i];
        }
        const double power = apply(net, n);
        if (!(power > 0.0)) {
            return false;
        }
        for (uint32_t i = 0U; i < n; ++i) {
            potential[i] += product / power * net->step[i];
            net->residual[i] -= product / power * net->flow[i];
        }
        previous = product;
    }
    return false;
}
