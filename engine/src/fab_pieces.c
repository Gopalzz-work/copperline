#include "fab_pieces.h"
#include <math.h>

/* Two parts of the line that have less than this in common only touch. All values are in
 * nm. The coordinates of the files are rounded. */
static const double touch = 3.0;

#define NO_NODE UINT32_MAX

static uint32_t root_of(CpFabPieces *pieces, uint32_t node)
{
    while (pieces->nodes[node].parent != node) {
        uint32_t parent = pieces->nodes[node].parent;
        pieces->nodes[node].parent = pieces->nodes[parent].parent;
        node = parent;
    }
    return node;
}

static uint32_t add_node(CpFabPieces *pieces, CpFabForm form)
{
    if (pieces->count >= (uint32_t)CP_FAB_PIECE_NODES) {
        pieces->full = true;
        return 0U;
    }
    CpFabNode *node = &pieces->nodes[pieces->count];
    node->low[0] = INFINITY;
    node->low[1] = INFINITY;
    node->high[0] = -INFINITY;
    node->high[1] = -INFINITY;
    node->parent = pieces->count;
    node->partner = NO_NODE;
    node->form = form;
    pieces->count++;
    return pieces->count - 1U;
}

static void grow(CpFabNode *node, double x, double y) // NOLINT(bugprone-easily-swappable-parameters)
{
    node->low[0] = x < node->low[0] ? x : node->low[0];
    node->low[1] = y < node->low[1] ? y : node->low[1];
    node->high[0] = x > node->high[0] ? x : node->high[0];
    node->high[1] = y > node->high[1] ? y : node->high[1];
}

/* Two nodes are one piece. */
static void join(CpFabPieces *pieces, uint32_t left, uint32_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    uint32_t a = root_of(pieces, left);
    uint32_t b = root_of(pieces, right);
    if (a == b) {
        return;
    }
    uint32_t first = a < b ? a : b;
    uint32_t last = a < b ? b : a;
    grow(&pieces->nodes[first], pieces->nodes[last].low[0], pieces->nodes[last].low[1]);
    grow(&pieces->nodes[first], pieces->nodes[last].high[0], pieces->nodes[last].high[1]);
    pieces->nodes[last].parent = first;
}

/* Before the first step, each place is outside of the shape. */
static void start_rows(CpFabPieces *pieces, CpFabForm form)
{
    CpFabRun *all = &pieces->rows[form][1].runs[0];
    all->left[0] = -INFINITY;
    all->left[1] = -INFINITY;
    all->right[0] = INFINITY;
    all->right[1] = INFINITY;
    all->node = add_node(pieces, form);
    all->inside = false;
    pieces->rows[form][0].count = 0U;
    pieces->rows[form][1].count = 1U;
}

void cp_fab_pieces_start(CpFabPieces *pieces)
{
    pieces->count = 0U;
    pieces->pair_count = 0U;
    pieces->now = 0;
    pieces->at = -INFINITY;
    pieces->full = false;
    start_rows(pieces, CP_FAB_FORM_IMAGE);
    start_rows(pieces, CP_FAB_FORM_BOARD);
}

void cp_fab_pieces_run(CpFabPieces *pieces, CpFabForm form, const CpFabRun *run, bool thin)
{
    CpFabLineRow *row = &pieces->rows[form][pieces->now];
    if (row->count > 0U && (thin || row->runs[row->count - 1U].inside == run->inside)) {
        row->runs[row->count - 1U].right[0] = run->right[0];
        row->runs[row->count - 1U].right[1] = run->right[1];
        return;
    }
    if (row->count >= (size_t)CP_FAB_PIECE_RUNS) {
        pieces->full = true;
        return;
    }
    row->runs[row->count] = *run;
    row->runs[row->count].node = NO_NODE;
    row->count++;
}

/* What two parts of a line have in common. */
static double common(const CpFabRun *left, int left_end, const CpFabRun *right, int right_end) // NOLINT(bugprone-easily-swappable-parameters)
{
    return fmin(left->right[left_end], right->right[right_end])
        - fmax(left->left[left_end], right->left[right_end]);
}

/* This part of a line is a part of the same piece as the part before it. */
static void take_node(CpFabPieces *pieces, CpFabRun *run, const CpFabRun *before)
{
    if (run->node == NO_NODE) {
        run->node = root_of(pieces, before->node);
    } else {
        join(pieces, run->node, before->node);
    }
}

/* Join the parts of this step with those of the last one. */
static void join_rows(CpFabPieces *pieces, CpFabForm form)
{
    CpFabLineRow *next = &pieces->rows[form][pieces->now];
    const CpFabLineRow *last = &pieces->rows[form][1 - pieces->now];
    size_t i = 0U;
    size_t k = 0U;
    while (i < last->count && k < next->count) {
        const CpFabRun *before = &last->runs[i];
        CpFabRun *run = &next->runs[k];
        if (before->inside == run->inside && common(before, 1, run, 0) > touch) {
            take_node(pieces, run, before);
        }
        bool first = (bool)(before->right[1] < run->right[0]);
        i += first ? 1U : 0U;
        k += first ? 0U : 1U;
    }
}

/* Give each new part a node, and keep the place of all parts. */
static void place_row(CpFabPieces *pieces, CpFabForm form, double low, double high) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpFabLineRow *row = &pieces->rows[form][pieces->now];
    for (size_t i = 0U; i < row->count; ++i) {
        CpFabRun *run = &row->runs[i];
        run->node = run->node == NO_NODE ? add_node(pieces, form) : root_of(pieces, run->node);
        CpFabNode *node = &pieces->nodes[run->node];
        grow(node, run->left[0], low);
        grow(node, run->right[0], low);
        grow(node, run->left[1], high);
        grow(node, run->right[1], high);
    }
}

static void add_pair(CpFabPieces *pieces, uint32_t image, uint32_t board) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (pieces->nodes[image].partner == board) {
        return;
    }
    pieces->nodes[image].partner = board;
    if (pieces->pair_count >= (size_t)CP_FAB_PIECE_PAIRS) {
        pieces->full = true;
        return;
    }
    pieces->pairs[pieces->pair_count][0] = image;
    pieces->pairs[pieces->pair_count][1] = board;
    pieces->pair_count++;
}

/* Find the parts of the two shapes that have a place in common at one end of the step. */
static void pair_rows(CpFabPieces *pieces, int end)
{
    const CpFabLineRow *image = &pieces->rows[CP_FAB_FORM_IMAGE][pieces->now];
    const CpFabLineRow *board = &pieces->rows[CP_FAB_FORM_BOARD][pieces->now];
    size_t i = 0U;
    size_t k = 0U;
    while (i < image->count && k < board->count) {
        const CpFabRun *one = &image->runs[i];
        const CpFabRun *other = &board->runs[k];
        if (one->inside == other->inside && common(one, end, other, end) > touch) {
            add_pair(pieces, one->node, other->node);
        }
        bool first = (bool)(one->right[end] < other->right[end]);
        i += first ? 1U : 0U;
        k += first ? 0U : 1U;
    }
}

static void add_step(CpFabPieces *pieces, double low, double high) // NOLINT(bugprone-easily-swappable-parameters)
{
    for (int form = 0; form < (int)CP_FAB_FORMS; ++form) {
        join_rows(pieces, (CpFabForm)form);
        place_row(pieces, (CpFabForm)form, low, high);
    }
    pair_rows(pieces, 0);
    pair_rows(pieces, 1);
    pieces->now = 1 - pieces->now;
    pieces->rows[CP_FAB_FORM_IMAGE][pieces->now].count = 0U;
    pieces->rows[CP_FAB_FORM_BOARD][pieces->now].count = 0U;
}

/* There is nothing at this place of the line. */
static void add_empty(CpFabPieces *pieces, double at)
{
    const CpFabRun all = {{-INFINITY, -INFINITY}, {INFINITY, INFINITY}, NO_NODE, false};
    cp_fab_pieces_run(pieces, CP_FAB_FORM_IMAGE, &all, false);
    cp_fab_pieces_run(pieces, CP_FAB_FORM_BOARD, &all, false);
    add_step(pieces, at, at);
}

void cp_fab_pieces_begin(CpFabPieces *pieces, double low)
{
    if (low > pieces->at) {
        add_empty(pieces, low);
    }
}

void cp_fab_pieces_step(CpFabPieces *pieces, double low, double high) // NOLINT(bugprone-easily-swappable-parameters)
{
    add_step(pieces, low, high);
    pieces->at = high;
}

static bool is_large(const CpFabNode *node, double size)
{
    return (bool)(node->high[0] - node->low[0] > size || node->high[1] - node->low[1] > size);
}

/* Return false when a large piece has a second large partner. */
static bool keep_partner(CpFabPieces *pieces, uint32_t node, uint32_t other, double size) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpFabNode *one = &pieces->nodes[node];
    if (one->partner == NO_NODE || !is_large(&pieces->nodes[one->partner], size)) {
        one->partner = other;
        return true;
    }
    return (bool)(one->partner == other || !is_large(one, size)
                  || !is_large(&pieces->nodes[other], size));
}

bool cp_fab_pieces_same(CpFabPieces *pieces, double size)
{
    bool same = true;
    add_empty(pieces, pieces->at);
    for (uint32_t i = 0U; i < pieces->count; ++i) {
        pieces->nodes[i].partner = NO_NODE;
    }
    for (size_t i = 0U; i < pieces->pair_count && same; ++i) {
        uint32_t image = root_of(pieces, pieces->pairs[i][0]);
        uint32_t board = root_of(pieces, pieces->pairs[i][1]);
        bool one = keep_partner(pieces, image, board, size);
        same = (bool)(keep_partner(pieces, board, image, size) && one);
    }
    for (uint32_t i = 0U; i < pieces->count && same; ++i) {
        const CpFabNode *node = &pieces->nodes[i];
        same = (bool)(node->parent != i || node->partner != NO_NODE || !is_large(node, size));
    }
    return same;
}
