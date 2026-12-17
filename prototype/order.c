/* Prototype: exhaustive column order for a small overview. Node 0 is fixed. */
#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

enum { NODES = 6, EDGES = 64 };
typedef struct {
    unsigned from;
    unsigned to;
} Edge;
typedef struct {
    unsigned count;
    unsigned size;
    Edge edges[EDGES];
} Graph;
typedef struct {
    unsigned node[NODES];
    unsigned column[NODES];
} Order;

static bool connected(const Graph *g)
{
    bool seen[NODES] = {true};
    for (unsigned pass = 1; pass < g->size; ++pass) {
        for (unsigned i = 0; i < g->count; ++i) {
            const Edge e = g->edges[i];
            const bool found = (bool)(seen[e.from] || seen[e.to]);
            seen[e.from] = found;
            seen[e.to] = found;
        }
    }
    for (unsigned i = 1; i < g->size; ++i) {
        if (!seen[i]) {
            return false;
        }
    }
    return true;
}

static bool read_graph(Graph *g)
{
    unsigned char data[2U * EDGES + 2U];
    const size_t n = fread(data, 1U, sizeof(data), stdin);
    if (n < 3U || n % 2U == 0U || ferror(stdin) != 0 || feof(stdin) == 0) {
        return false;
    }
    g->size = (unsigned)data[0] - (unsigned)'0';
    if (g->size < 2U || g->size > NODES) {
        return false;
    }
    for (size_t i = 1; i < n; i += 2U) {
        const unsigned a = (unsigned)data[i] - (unsigned)'0';
        const unsigned b = (unsigned)data[i + 1U] - (unsigned)'0';
        if (a >= g->size || b >= g->size || a == b || g->count >= EDGES) {
            return false;
        }
        g->edges[g->count] = (Edge){a, b};
        ++g->count;
    }
    return connected(g);
}

/* Select an unused column in mixed radix, without recursion. */
static Order candidate(unsigned code, const Graph *g)
{
    Order result = {0};
    unsigned remaining[NODES] = {0, 1, 2, 3, 4, 5};
    for (unsigned i = 1; i < g->size; ++i) {
        const unsigned choices = g->size - i;
        const unsigned pick = i + code % choices;
        code /= choices;
        result.node[i] = remaining[pick];
        result.column[remaining[pick]] = i;
        remaining[pick] = remaining[i];
    }
    return result;
}

static Edge span(Edge e, const Order *order)
{
    const unsigned a = order->column[e.from];
    const unsigned b = order->column[e.to];
    return a < b ? (Edge){a, b} : (Edge){b, a};
}

/* Interleaved intervals cross below the row. Nested intervals do not. */
static bool crosses(Edge a, Edge b)
{
    return (bool)((a.from < b.from && b.from < a.to && a.to < b.to)
        || (b.from < a.from && a.from < b.to && b.to < a.to));
}

static bool obstructed(const Graph *g, const Order *order, unsigned index)
{
    const Edge range = span(g->edges[index], order);
    for (unsigned j = 0; j < index; ++j) {
        if (crosses(range, span(g->edges[j], order))) {
            return true;
        }
    }
    return false;
}

static unsigned cost(const Graph *g, const Order *order)
{
    unsigned score = 0U;
    for (unsigned i = 0; i < g->count; ++i) {
        const Edge e = g->edges[i];
        const Edge range = span(e, order);
        const unsigned gap = range.to - range.from;
        score += 4U * gap + (gap > 1U ? 30U : 0U);
        score += order->column[e.from] > order->column[e.to] ? 2U : 0U;
        if (obstructed(g, order, i)) {
            return UINT_MAX;
        }
    }
    return score;
}

int main(void)
{
    Graph graph = {0};
    if (!read_graph(&graph)) {
        return 2;
    }
    unsigned permutations = 1U;
    for (unsigned i = 2; i < graph.size; ++i) {
        permutations *= i;
    }
    Order best = {0};
    unsigned minimum = UINT_MAX;
    for (unsigned i = 0; i < permutations; ++i) {
        const Order trial = candidate(i, &graph);
        const unsigned value = cost(&graph, &trial);
        if (value < minimum) {
            best = trial;
            minimum = value;
        }
    }
    if (minimum == UINT_MAX) {
        return 3;
    }
    for (unsigned i = 0; i < graph.size; ++i) {
        if (putchar('0' + (int)best.node[i]) == EOF) {
            return 1;
        }
    }
    return fflush(stdout) == 0 ? 0 : 1;
}
