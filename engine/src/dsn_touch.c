#include "dsn_build.h"
#include "ses_geom.h"

/* Drawings without a net that touch copper of a net.
 *
 * KiCad gives such a drawing the net of this copper, also through other drawings. Other nets then
 * need the clearance of that net to it. The job has only the clearance of an area, so a drawing
 * gets the larger clearance here. Its net stays CP_BOARD_NONE, because the contact is an error of
 * the board, and no router must use it as a connection. */

enum {
    /* A chain of drawings needs one pass for each contact, when they are in the wrong order. After
     * these passes, or this work, each drawing gets the largest clearance of the board. */
    PASSES = 8,
    TOUCH_STEPS = 268435456
};

typedef struct {
    const CpDsnBuild *build;
    CpDsnKeepout *areas;
    uint32_t count;
    /* The clearance of copper without a net. */
    int32_t usual;
    /* The largest clearance of a net. */
    int32_t most;
    uint64_t steps;
    bool changed;
} Touch;

static CpSesShape shape_of(const CpDsnBuild *build, const CpDsnShape *shape)
{
    const CpSesShape result = {&cp_dsn_points(build)[shape->first_point], shape->point_count,
                               (double)shape->width / 2.0, shape->filled, shape->filled};
    return result;
}

static bool is_bare_drawing(const Touch *touch, uint32_t index)
{
    const CpDsnKeepout *area = &touch->areas[index];
    return (bool)(area->clearance > 0 && area->net == CP_BOARD_NONE
                  && touch->build->sources[CP_DSN_LIST_KEEPOUTS][index].kind == CP_BOARD_KIND_SHAPE);
}

static bool touches(Touch *touch, const CpSesShape *left, const CpSesShape *right)
{
    const double gap = (double)CP_DSN_TOLERANCE_NM;
    const uint64_t box = (uint64_t)left->count + right->count;
    const uint64_t all = (uint64_t)left->count * right->count;
    if (touch->steps < box + all) {
        touch->steps = 0U;
        return false;
    }
    touch->steps -= box;
    if (cp_ses_apart(left, right, gap)) {
        return false;
    }
    touch->steps -= all;
    return cp_ses_closer(left, right, gap);
}

/* Is this a drawing without a net that touches the copper? */
static bool gets_net(Touch *touch, uint32_t index, const CpSesShape *copper, CpBoardLayerSet layers)
{
    const CpDsnKeepout *area = &touch->areas[index];
    const CpSesShape drawing = shape_of(touch->build, &area->shape);
    return (bool)(is_bare_drawing(touch, index) && cp_board_layer_overlap(area->layers, layers)
                  && touches(touch, copper, &drawing));
}

/* Give the clearance of this copper to each drawing that it touches. */
static void raise(Touch *touch, const CpSesShape *copper, CpBoardLayerSet layers, int32_t clearance)
{
    if (clearance <= touch->usual) {
        return;
    }
    for (uint32_t i = 0U; i < touch->count && touch->steps > 0U; ++i) {
        if (touch->areas[i].clearance < clearance && gets_net(touch, i, copper, layers)) {
            touch->areas[i].clearance = clearance;
            touch->changed = true;
        }
    }
}

static void look_at_pads(Touch *touch)
{
    const CpDsnBuild *build = touch->build;
    const CpDsnPad *pads = build->lists[CP_DSN_LIST_PADS].bytes;
    const CpDsnCopper *copper = build->lists[CP_DSN_LIST_COPPER].bytes;
    for (uint32_t i = 0U; i < build->lists[CP_DSN_LIST_PADS].count; ++i) {
        const int32_t clearance = cp_dsn_net_clearance(build, pads[i].net);
        for (uint32_t k = 0U; k < pads[i].copper_count; ++k) {
            const CpDsnCopper *part = &copper[pads[i].first_copper + k];
            const CpSesShape shape = shape_of(build, &part->shape);
            raise(touch, &shape, part->layers, clearance);
        }
    }
}

static void look_at_tracks(Touch *touch)
{
    const CpDsnBuild *build = touch->build;
    const CpDsnWire *wires = build->lists[CP_DSN_LIST_WIRES].bytes;
    const CpDsnVia *vias = build->lists[CP_DSN_LIST_VIAS].bytes;
    for (uint32_t i = 0U; i < build->lists[CP_DSN_LIST_WIRES].count; ++i) {
        const CpSesShape shape = {wires[i].ends, 2U, (double)wires[i].width / 2.0, false, false};
        raise(touch, &shape, cp_dsn_layer_only(wires[i].layer),
              cp_dsn_net_clearance(build, wires[i].net));
    }
    for (uint32_t i = 0U; i < build->lists[CP_DSN_LIST_VIAS].count; ++i) {
        const CpDsnViaType *type = &build->via_types[vias[i].type];
        const CpSesShape shape = {&vias[i].position, 1U, (double)type->size / 2.0, false, false};
        raise(touch, &shape, type->layers, cp_dsn_net_clearance(build, vias[i].net));
    }
}

/* A drawing with a net, a pad that is an area, or a drawing that has a larger clearance now. */
static void look_at_areas(Touch *touch)
{
    for (uint32_t i = 0U; i < touch->count; ++i) {
        const CpDsnKeepout *area = &touch->areas[i];
        if (area->net != CP_BOARD_NONE || is_bare_drawing(touch, i)) {
            const CpSesShape shape = shape_of(touch->build, &area->shape);
            raise(touch, &shape, area->layers, area->clearance);
        }
    }
}

static int32_t largest_clearance(const CpDsnBuild *build)
{
    int32_t most = 0;
    for (uint32_t i = 0U; i <= build->index->net_count; ++i) {
        const int32_t one = cp_dsn_net_clearance(build, i);
        most = one > most ? one : most;
    }
    return most;
}

void cp_dsn_touching_drawings(CpDsnBuild *build)
{
    const CpDsnList *list = &build->lists[CP_DSN_LIST_KEEPOUTS];
    Touch touch = {build, list->bytes, list->count, cp_dsn_net_clearance(build, CP_BOARD_NONE),
                   largest_clearance(build), (uint64_t)TOUCH_STEPS, false};
    if (list->bytes == NULL || list->count > list->capacity) {
        return;
    }
    look_at_pads(&touch);
    look_at_tracks(&touch);
    touch.changed = true;
    for (uint32_t i = 0U; i < (uint32_t)PASSES && touch.changed; ++i) {
        touch.changed = false;
        look_at_areas(&touch);
    }
    for (uint32_t i = 0U; (touch.changed || touch.steps == 0U) && i < touch.count; ++i) {
        if (is_bare_drawing(&touch, i)) {
            touch.areas[i].clearance = touch.most;
        }
    }
}
