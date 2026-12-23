#include "board_object.h"
#include "text.h"

/* The lists of a zone that have one layer each: its copper, and the place of
 * its hatching. */
static bool is_sorted_list(const CpObjectWalk *walk)
{
    size_t depth = walk->depth;
    return (bool)(depth >= 2U && walk->names[depth - 1U] == CP_NAME_ZONE
        && (walk->names[depth] == CP_NAME_FILLED_POLYGON
            || walk->names[depth] == CP_NAME_PROPERTY));
}

/* The number of the layer that the list has after the flip. A list without a
 * known layer stays at the end. */
static size_t order_of(CpObjectText list, const CpObjectLayers *layers)
{
    char name[CP_OBJECT_LAYER_CAP];
    CpObjectSpan span;
    size_t number = 0U;
    CpObjectText mirrored = {name, 0U};
    if (!cp_object_child_value(list, CP_NAME_LAYER, 0U, &span)
        || !cp_object_layer_mirror(layers, cp_object_part(list, span), name)) {
        return SIZE_MAX - 1U;
    }
    while (name[mirrored.len] != '\0') {
        mirrored.len++;
    }
    return cp_object_layer_number(layers, mirrored, &number) ? number : SIZE_MAX - 1U;
}

/* Write the lists of a run with this order, and find the next order. Each list
 * gets the white space before the first one. */
static bool add_order(CpObjectText run, const CpObjectLayers *layers, CpObjectText space,
                      size_t *order, CpText *out)
{
    CpObjectWalk walk;
    size_t next = SIZE_MAX;
    cp_object_init(&walk, run);
    for (size_t step = 0U; step <= run.len; ++step) {
        CpWalkEvent event = cp_object_next(&walk);
        CpObjectSpan span = {walk.token.start, 0U};
        if (event == CP_WALK_END) {
            break;
        }
        if (event != CP_WALK_OPEN || !cp_object_skip(&walk)) {
            return false;
        }
        span.end = walk.token.start + 1U;
        CpObjectText list = cp_object_part(run, span);
        size_t number = order_of(list, layers);
        if (number == *order) {
            cp_object_add(out, space.data, 0U, space.len);
            cp_object_add(out, list.data, 0U, list.len);
        }
        next = number > *order && number < next ? number : next;
    }
    *order = next;
    return true;
}

/* Go to the end of the last list of the run that starts at the walk. */
static bool skip_run(CpObjectWalk *walk, CpObjectSpan *run)
{
    CpObjectName name = walk->names[walk->depth];
    CpObjectWalk ahead = *walk;
    size_t depth = walk->depth;
    CpWalkEvent event = CP_WALK_OPEN;
    run->start = walk->token.start;
    while (event == CP_WALK_OPEN && ahead.depth == depth && ahead.names[depth] == name) {
        if (!cp_object_skip(&ahead)) {
            return false;
        }
        *walk = ahead;
        run->end = ahead.token.start + 1U;
        event = cp_object_next(&ahead);
    }
    return true;
}

/* Write the run at the walk in the new order. *copied is the end of the text that
 * out has. */
static bool sort_run(CpObjectWalk *walk, CpObjectText object, const CpObjectLayers *layers,
                     size_t *copied, CpText *out)
{
    CpObjectSpan run = {0U, 0U};
    if (!skip_run(walk, &run)) {
        return false;
    }
    CpObjectSpan none = {run.start, run.start};
    CpObjectSpan space = cp_object_with_space(object.data, none);
    size_t order = 0U;
    cp_object_add(out, object.data, *copied, space.start);
    while (order != SIZE_MAX) {
        if (!add_order(cp_object_part(object, run), layers, cp_object_part(object, space),
                       &order, out)) {
            return false;
        }
    }
    *copied = run.end;
    return true;
}

bool cp_object_sort_fills(CpObjectText object, const CpObjectLayers *layers, CpText *out)
{
    CpObjectWalk walk;
    size_t copied = 0U;
    cp_object_init(&walk, object);
    for (size_t step = 0U; step <= object.len; ++step) {
        CpWalkEvent event = cp_object_next(&walk);
        if (event == CP_WALK_END) {
            cp_object_add(out, object.data, copied, object.len);
            return true;
        }
        if (event == CP_WALK_BAD) {
            break;
        }
        if (event == CP_WALK_OPEN && is_sorted_list(&walk)
            && !sort_run(&walk, object, layers, &copied, out)) {
            return false;
        }
    }
    return false;
}
