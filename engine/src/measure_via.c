#include "measure_work.h"
#include <math.h>

/* A new via with its track beside a pad, for a fix. */

enum {
    VIA_WIDTH = 600000,
    VIA_HOLE = 300000,
    VIA_SPACE = 250000, /* The solder of the pad must not flow into the via. */
    TRACK_MOST = 500000
};

static CpBoardRef pad_ref(uint32_t pad)
{
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    return ref;
}

/* A new via beside a pad. center is the middle of the pad, at its new place if a fix moves the
 * part, and to has the direction with a length of 1. */
typedef struct {
    const CpMeasureVia *want;
    CpBoardPoint center;
    CpBoardPoint via;
    double x;
    double y;
    int64_t half; /* From the middle of the pad to its edge in this direction. */
    int32_t width; /* Of the track. */
    CpBoardLayer layer;
    uint32_t net;
} NewVia;

/* Look at one side of the pad, 0 to 3. Only a pad with a middle on each side has such a
 * place. */
static bool look_at_side(const CpMeasure *m, uint32_t side, NewVia *via)
{
    enum { QUARTER = 90 };
    const CpBoardPad *pad = &m->index->pads[via->want->pad];
    const CpBoardCopper *copper = NULL;
    for (uint32_t i = m->index->copper_count; i > 0U; --i) {
        const CpBoardLayer layer = (CpBoardLayer)(i - 1U);
        const CpBoardCopper *found = cp_board_copper_at(m->index, pad_ref(via->want->pad), layer);
        via->layer = found != NULL ? layer : via->layer;
        copper = found != NULL ? found : copper;
    }
    if (copper == NULL || copper->outline == CP_BOARD_OUTLINE_CUSTOM
        || copper->outline == CP_BOARD_OUTLINE_TRAPEZOID) {
        return false;
    }
    const bool across = (bool)(side % 2U == 1U);
    const CpBoardPoint ahead = {(int32_t)VIA_WIDTH, 0};
    const double angle = pad->angle + (double)side * (double)QUARTER;
    const CpBoardPoint turned = cp_board_rotate(ahead, angle);
    const int32_t other = across ? copper->size.x : copper->size.y;
    via->x = (double)turned.x / (double)VIA_WIDTH;
    via->y = (double)turned.y / (double)VIA_WIDTH;
    via->half = (across ? copper->size.y : copper->size.x) / 2;
    via->width = other < (int32_t)TRACK_MOST ? other : (int32_t)TRACK_MOST;
    via->width = via->want->width > 0 ? via->want->width : via->width;
    via->center = cp_measure_moved(copper->center, via->want->by);
    via->net = pad->net;
    return true;
}

/* Another pad of the net can use the new via as its own one if it is not farther from it. */
static bool is_alone(const CpMeasure *m, const NewVia *via, int64_t space)
{
    const CpBoardNet *net = &m->index->nets[via->net];
    const CpBoardBox middle = {via->via, via->via};
    bool alone = true;
    for (uint32_t i = 0U; alone && i < net->pad_count; ++i) {
        const uint32_t pad = m->index->net_items[net->first_item + i].index;
        alone = (bool)(pad == via->want->pad || !cp_measure_is_pin(m, pad)
                       || !cp_measure_boxes_near(m->index->pads[pad].box, middle,
                                                 space + (int64_t)VIA_WIDTH / 2));
    }
    return alone;
}

/* The track does not go over another via or hole of the net: the pad would then use this one. A
 * pad with a hole of its own has it below its track. */
static bool is_first(const CpMeasure *m, const NewVia *via, const CpMeasureNew *track)
{
    CpMeasureNew strict = *track;
    strict.keepout = 0U; /* Only a track can touch a via of its net. */
    return (bool)(m->index->pads[via->want->pad].drill.x > 0 || cp_measure_room_copper(m, &strict));
}

/* The via and its track are on free places, and the via is on the main area of a ground plane
 * on another layer. */
static bool is_good(CpMeasure *m, const NewVia *via)
{
    const CpBoardPoint points[2] = {via->center, via->via};
    const CpGeomShape hole = {&points[1], 1U, (int32_t)VIA_WIDTH / 2, false};
    const CpGeomShape line = {points, 2U, via->width / 2, false};
    const CpMeasureNew through = {&hole, cp_measure_layer_set(cp_measure_all_layers(m)), via->net,
                                  (unsigned)CP_BOARD_KEEPOUT_VIAS};
    const CpMeasureNew track = {&line, cp_measure_layer_set(1U << via->layer), via->net,
                                (unsigned)CP_BOARD_KEEPOUT_TRACKS};
    if (!cp_measure_room_copper(m, &through) || !cp_measure_room_copper(m, &track)
        || !is_first(m, via, &track)) {
        return false;
    }
    bool plane = !via->want->plane;
    for (uint32_t i = 0U; !plane && i < m->index->copper_count; ++i) {
        plane = (bool)(plane || ((CpBoardLayer)i != via->layer
                                 && cp_measure_on_main_area(m, via->net, via->via,
                                                            (CpBoardLayer)i)));
    }
    return plane;
}

/* Add the two edits. */
static bool add_edits(CpMeasure *m, const NewVia *via)
{
    if (m->fix.count + 2U > (uint32_t)CP_MEASURE_EDITS) {
        return false;
    }
    CpMeasureEdit *edits = &m->fix.edits[m->fix.count];
    cp_measure_zero(edits, 2U * sizeof *edits);
    const CpBoardText name = m->index->nets[via->net].name;
    if (!cp_board_text_copy(m->index, name, edits[0].net, sizeof edits[0].net)
        || !cp_board_text_copy(m->index, name, edits[1].net, sizeof edits[1].net)) {
        return false;
    }
    edits[0].kind = CP_MEASURE_EDIT_VIA;
    edits[0].at = via->via;
    edits[0].width = (int32_t)VIA_WIDTH;
    edits[0].drill = (int32_t)VIA_HOLE;
    edits[1].kind = CP_MEASURE_EDIT_TRACK;
    edits[1].at = via->center;
    edits[1].end = via->via;
    edits[1].width = via->width;
    for (size_t i = 0U; i + 1U < sizeof edits[1].layer; ++i) {
        edits[1].layer[i] = m->layer_names[via->layer][i];
    }
    m->fix.count += 2U;
    return true;
}

static bool read_room(CpMeasure *m, const NewVia *via, int64_t most)
{
    enum { MORE = 2000000 };
    const int64_t reach = via->half + most + (int64_t)VIA_WIDTH + (int64_t)MORE;
    const int32_t more = (int32_t)(reach < INT32_MAX ? reach : INT32_MAX);
    const CpBoardPoint up = {more, more};
    const CpBoardPoint down = {-more, -more};
    const CpBoardBox box = {cp_measure_moved(via->center, down), cp_measure_moved(via->center, up)};
    return cp_measure_room_read(m, box, via->want->moved
                                    ? m->index->pads[via->want->pad].footprint : CP_BOARD_NONE);
}

/* The via at this distance from the pad. First come the sides that point away from the
 * middle of the part. */
static bool try_space(CpMeasure *m, NewVia *via, int64_t space)
{
    enum { SIDES = 4 };
    const CpBoardPoint out = cp_measure_apart(
        m->index->footprints[m->index->pads[via->want->pad].footprint].position,
        m->index->pads[via->want->pad].position);
    for (uint32_t i = 0U; i < 2U * (uint32_t)SIDES; ++i) {
        const bool first = (bool)(i < (uint32_t)SIDES);
        const bool away = (bool)(look_at_side(m, i % (uint32_t)SIDES, via)
                                 && via->x * (double)out.x + via->y * (double)out.y > 0.0);
        const double length = (double)(via->half + space) + 0.5 * (double)VIA_WIDTH;
        const CpBoardPoint by = {(int32_t)lround(via->x * length),
                                 (int32_t)lround(via->y * length)};
        via->via = cp_measure_moved(via->center, by);
        if (away == first && is_alone(m, via, space) && is_good(m, via)) {
            return add_edits(m, via);
        }
    }
    return false;
}

int64_t cp_measure_fix_way(CpMeasure *m, uint32_t pad)
{
    /* The errors of a way without that of the places on the rim of the pad: see measure_way.c. */
    enum { MORE = 8300 };
    const CpMeasureVia want = {.pad = pad};
    NewVia via = {.want = &want, .layer = (CpBoardLayer)CP_BOARD_NO_LAYER};
    CpGeomRim rim = {m->ports[0], (uint32_t)CP_GEOM_MAX_PORTS, 0U, 0};
    if (!look_at_side(m, 0U, &via)
        || cp_geom_board_rim(m->index, pad_ref(pad), via.layer, &m->others, &rim) != CP_GEOM_OK) {
        return 0;
    }
    /* The measured length can be larger than the correct one by its error. */
    return 2 * (rim.error + (int64_t)MORE);
}

bool cp_measure_fix_via(CpMeasure *m, const CpMeasureVia *want, int64_t *space)
{
    enum { STEPS = 8 };
    NewVia via = {.want = want, .layer = (CpBoardLayer)CP_BOARD_NO_LAYER};
    const int64_t most = want->most < (int64_t)STEPS * (int64_t)VIA_SPACE
        ? want->most : (int64_t)STEPS * (int64_t)VIA_SPACE;
    CpMeasureGround ground;
    /* Read the planes before the room, because both use CpMeasure.others. */
    if (!look_at_side(m, 0U, &via)
        || (want->plane && !cp_measure_ground_vias(m, via.net, &ground))
        || !read_room(m, &via, most)) {
        return false;
    }
    for (*space = (int64_t)VIA_SPACE; *space <= most; *space += (int64_t)VIA_SPACE) {
        if (try_space(m, &via, *space)) {
            return true;
        }
    }
    return false;
}
