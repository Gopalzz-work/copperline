#include "measure_protection.h"
#include <math.h>
#include "geom_math.h"

/* The distance from the ground pad of a protection part to the nearest ground via. */

enum {
    SUBJECT = 1 << CP_OBL_ROLE_SUBJECT,
    TRIES = 64 /* Ways to vias for one pad and layer. */
};

static CpBoardRef pad_ref(uint32_t pad)
{
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    return ref;
}

/* The nearest ground via of one pin. */
typedef struct {
    bool found;
    int64_t length;
    int64_t error;
    uint32_t pad;
    CpBoardRef via; /* No kind if the pad itself is on the plane. */
    CpBoardLayer layer;
} Ground;

/* ---- A pad on the plane -------------------------------------------------------------- */

/* The hole of the pad reaches a plane, or the pad is on the main area of the only one. */
static bool is_on_plane(CpMeasure *m, const CpMeasureGround *ground, uint32_t pad)
{
    CpGeomPort ports[CP_GEOM_MAX_LAYERS];
    uint32_t count = 0U;
    const uint32_t net = m->index->pads[pad].net;
    for (uint32_t i = 0U; i < ground->net->link_count; ++i) {
        const CpBoardRef ref = ground->refs[i];
        if (ref.kind == CP_BOARD_KIND_PAD && ref.index == pad && ground->reach[i] != 0U) {
            return true;
        }
    }
    if ((ground->planes & (ground->planes - 1U)) != 0U
        || cp_geom_board_ports(m->index, pad_ref(pad), &m->others, ports,
                               (uint32_t)CP_GEOM_MAX_LAYERS, &count) != CP_GEOM_OK) {
        return false;
    }
    for (uint32_t i = 0U; i < count; ++i) {
        if ((ground->planes & (1U << ports[i].layer)) != 0U
            && cp_measure_on_main_area(m, net, ports[i].at, (CpBoardLayer)ports[i].layer)) {
            return true;
        }
    }
    return false;
}

/* ---- The nearest via ----------------------------------------------------------------- */

/* The shortest way from one pad on one layer. */
static void find_via(CpMeasure *m, const CpMeasureGround *ground, uint32_t pad,
                     CpMeasureNear *near, Ground *best)
{
    for (uint32_t i = 0U; i < (uint32_t)TRIES; ++i) {
        CpMeasureWay way;
        if (!cp_measure_near_next(m, ground->net, near)
            || (best->found && near->distance >= best->length)) {
            return;
        }
        const CpBoardRef via = cp_measure_link_ref(m, near->net, near->link);
        if (cp_measure_layer_way(m, pad_ref(pad), via, near->layer, &way)
            && way.found && (!best->found || way.length < best->length)) {
            const Ground next = {true, way.length, way.error, pad, via, near->layer};
            *best = next;
        }
    }
    /* A via that was not looked at is possibly nearer, but not nearer than in a straight
     * line. */
    if (best->found && best->length - near->distance > best->error) {
        best->error = best->length - near->distance;
    }
}

/* The same on each layer of the pad. The answer depends on the copper of the layer as far as the
 * via that was found. A zone on another layer is possibly the plane of a nearer via. */
static void find_from_pad(CpMeasure *m, const CpMeasureGround *ground, uint32_t pad, Ground *best)
{
    enum { AREA_MORE = 50000 }; /* More than all errors of a way together. */
    const CpBoardPad *record = &m->index->pads[pad];
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        const bool alone = m->alone;
        const bool unchecked = m->unchecked;
        CpMeasureNear near = {.layer = (CpBoardLayer)i, .plane = true};
        if (cp_board_copper_at(m->index, pad_ref(pad), (CpBoardLayer)i) == NULL) {
            continue;
        }
        m->alone = true;
        m->unchecked = true;
        if (cp_measure_near_start(m, pad, &near)) {
            find_via(m, ground, pad, &near, best);
        }
        m->alone = alone;
        m->unchecked = unchecked;
        const CpBoardBox area = cp_measure_larger_box(record->box,
                                                      best->length + (int64_t)AREA_MORE);
        cp_measure_reads_copper(m, record->net, cp_measure_layer_set(1U << i),
                                best->found ? &area : NULL);
        cp_measure_reads_copper(m, record->net,
                                cp_measure_layer_set(cp_measure_all_layers(m) & ~(1U << i)), NULL);
    }
}

/* ---- One pin ------------------------------------------------------------------------- */

static bool same_number(const CpMeasure *m, CpProtectHop pads)
{
    const CpBoardText one = m->index->pads[pads.from].number;
    const CpBoardText two = m->index->pads[pads.to].number;
    return (bool)(pads.from == pads.to
                  || (one.len > 0U && cp_board_text_equal(m->index, one, two)));
}

/* The nearest via of all pads of the object that have the number of this pad. */
static Ground pin_ground(CpMeasure *m, const CpMeasureObject *object, uint32_t first)
{
    Ground best = {.found = false, .pad = first, .via = {CP_BOARD_KIND_NONE, 0U}};
    CpMeasureGround ground;
    const uint32_t net = m->index->pads[first].net;
    uint32_t pad = first;
    if (!cp_measure_ground_planes(m, net, &ground)) {
        return best;
    }
    for (; cp_measure_pad_next(m, object, &pad); ++pad) {
        const CpProtectHop both = {first, pad};
        if (m->index->pads[pad].net != net || !same_number(m, both)) {
            continue;
        }
        if (is_on_plane(m, &ground, pad)) {
            const Ground own = {true, 0, 0, pad, {CP_BOARD_KIND_NONE, 0U},
                                (CpBoardLayer)CP_BOARD_NO_LAYER};
            return own;
        }
        find_from_pad(m, &ground, pad, &best);
    }
    return best;
}

/* An earlier pad of the object belongs to the same pin. */
static bool is_repeated(const CpMeasure *m, const CpMeasureObject *object, uint32_t pad)
{
    bool repeated = false;
    for (uint32_t i = 0U; cp_measure_pad_next(m, object, &i) && i < pad; ++i) {
        const CpProtectHop both = {i, pad};
        repeated = (bool)(repeated || (m->index->pads[i].net == m->index->pads[pad].net
                                       && same_number(m, both)));
    }
    return repeated;
}

/* ---- All pins ------------------------------------------------------------------------ */

typedef struct {
    Ground worst;
    int64_t next; /* The largest distance of the others. */
    int64_t most; /* The upper limit of all distances. */
    bool absent;  /* The worst pin has no via. */
} Grounds;

static void add_pin(Grounds *all, const Ground *pin)
{
    const bool first = (bool)(all->worst.pad == CP_BOARD_NONE);
    const bool worse = (bool)(!all->absent && (!pin->found || first
                                               || pin->length > all->worst.length));
    if (pin->found && pin->length + pin->error > all->most) {
        all->most = pin->length + pin->error;
    }
    if (worse) {
        all->next = first ? 0 : all->worst.length;
        all->worst = *pin;
        all->absent = (bool)!pin->found;
    } else if (pin->found && pin->length > all->next) {
        all->next = pin->length;
    }
}

static void find_object(CpMeasure *m, const CpMeasureObject *object, Grounds *all)
{
    const uint32_t net = cp_measure_ground(m);
    bool found = false;
    for (uint32_t pad = 0U; cp_measure_pad_next(m, object, &pad); ++pad) {
        if (net == CP_BOARD_NONE || m->index->pads[pad].net != net
            || is_repeated(m, object, pad)) {
            continue;
        }
        const Ground pin = pin_ground(m, object, pad);
        add_pin(all, &pin);
        cp_measure_examined(m, 1U);
        cp_measure_compared(m, object);
        found = true;
    }
    if (!found) {
        cp_measure_skipped(m, 1U);
        cp_measure_say_object(m, object->ref);
        cp_measure_say(m, " has no pad on the ground net.");
    }
}

static void find_grounds(CpMeasure *m, Grounds *all)
{
    const Grounds none = {.worst = {.found = false, .pad = CP_BOARD_NONE}};
    *all = none;
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        find_object(m, &m->objects[i], all);
    }
}

static void place_ground(CpMeasure *m, const Ground *worst)
{
    CpMeasurePlace place = {m->index->pads[worst->pad].position, worst->layer,
                            pad_ref(worst->pad), worst->via};
    for (uint32_t i = m->index->copper_count; !worst->found && i > 0U; --i) {
        const CpBoardLayer layer = (CpBoardLayer)(i - 1U);
        place.layer = cp_board_layer_has(m->index->pads[worst->pad].layers, layer) ? layer
                                                                                  : place.layer;
    }
    cp_measure_place(m, &place);
}

void cp_protect_ground_via(CpMeasure *m)
{
    Grounds all;
    if (!cp_measure_planes_known(m)) {
        return;
    }
    find_grounds(m, &all);
    const Ground *worst = &all.worst;
    /* With copper that is not known, a nearer via is possibly there. */
    if (worst->pad == CP_BOARD_NONE || m->answer->value.incomplete) {
        return;
    }
    if (all.absent) {
        place_ground(m, worst);
        cp_measure_say_object(m, pad_ref(worst->pad));
        cp_measure_absent(m, " has no way on its layer to a via or a plated hole that"
                             " reaches a ground plane.");
        return;
    }
    const CpMeasureRange range = {worst->length, worst->length, all.most - worst->length};
    cp_measure_value(m, range);
    place_ground(m, worst);
    cp_measure_say_object(m, pad_ref(worst->pad));
    if (worst->via.kind == CP_BOARD_KIND_NONE) {
        cp_measure_say(m, " is on the ground plane itself.");
        return;
    }
    cp_measure_say(m, " is ");
    cp_measure_say_mm(m, worst->length);
    cp_measure_say(m, " along the copper from ");
    cp_measure_say_object(m, worst->via);
    cp_measure_say(m, ", the nearest ground via.");
}

/* ---- The fix ------------------------------------------------------------------------- */

void cp_protect_fix_ground_via(CpMeasure *m, const CpOblLimit *limit)
{
    Grounds all;
    int64_t space = 0;
    find_grounds(m, &all);
    if (all.worst.pad == CP_BOARD_NONE || !limit->has_max || all.next > limit->max) {
        return;
    }
    const int64_t most = limit->max - cp_measure_fix_way(m, all.worst.pad);
    const CpMeasureVia want = {most, {0, 0}, all.worst.pad, false, true, 0};
    if (cp_measure_fix_via(m, &want, &space)) {
        m->fix.predicted = space > all.next ? space : all.next;
    }
}
