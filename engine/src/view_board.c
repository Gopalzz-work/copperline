#include "view_board.h"
#include "text.h"
#include "view_draw.h"
#include "view_names.h"
#include "view_ring.h"

enum {
    OPACITY_ZONE = 110,
    OPACITY_NEAR = 235,
    OPACITY_FAR = 165,
    INNER_COLOURS = 6,
    INNER_SHADES = 5
};

/* The current step of the drawing. subject is true while the subject of the
 * picture is drawn. Other objects are dim when dim is true. */
typedef struct {
    CpCanvas *canvas;
    const CpViewScene *scene;
    const CpBoardIndex *index;
    const CpViewNear *table;
    CpViewSource source;
    bool subject;
    bool dim;
} Painter;

static const CpCanvasColour colour_board = {12U, 20U, 30U, 255U};
static const CpCanvasColour colour_hole = {2U, 5U, 9U, 255U};
static const CpCanvasColour colour_via = {205U, 208U, 214U, 255U};
static const CpCanvasColour colour_plated = {227U, 183U, 46U, 255U};
static const CpCanvasColour colour_edge = {236U, 236U, 200U, 255U};
static const CpCanvasColour colour_silk = {200U, 214U, 214U, 110U};
static const CpCanvasColour colour_rule = {226U, 70U, 214U, 200U};
static const CpCanvasColour colour_subject = {255U, 220U, 60U, 255U};

/* Mix a colour with white (light) and black, in percent. */
static uint8_t shaded(uint8_t value, unsigned int dark, unsigned int light)
{
    unsigned int part = ((unsigned int)value * (100U - dark - light)) + (255U * light);
    return (uint8_t)(part / 100U);
}

CpCanvasColour cp_view_layer_colour(const CpBoardIndex *index, CpBoardLayer layer)
{
    static const CpCanvasColour top = {206U, 58U, 58U, 255U};
    static const CpCanvasColour bottom = {70U, 126U, 214U, 255U};
    static const CpCanvasColour inner[INNER_COLOURS] = {
        {112U, 190U, 112U, 255U}, {212U, 128U, 40U, 255U}, {64U, 190U, 190U, 255U},
        {214U, 96U, 144U, 255U}, {160U, 142U, 214U, 255U}, {176U, 176U, 84U, 255U}
    };
    /* After six inner layers, the same colours in another shade. */
    static const uint8_t dark[INNER_SHADES] = {0U, 45U, 0U, 30U, 65U};
    static const uint8_t light[INNER_SHADES] = {0U, 0U, 55U, 30U, 0U};
    if (layer == 0U) {
        return top;
    }
    if ((uint32_t)layer + 1U == index->copper_count) {
        return bottom;
    }
    size_t row = (size_t)layer - 1U;
    size_t shade = (row / (size_t)INNER_COLOURS) % (size_t)INNER_SHADES;
    CpCanvasColour colour = inner[row % (size_t)INNER_COLOURS];
    colour.red = shaded(colour.red, dark[shade], light[shade]);
    colour.green = shaded(colour.green, dark[shade], light[shade]);
    colour.blue = shaded(colour.blue, dark[shade], light[shade]);
    return colour;
}

/* Paint the mask. Objects that are not the subject are dim. */
static void paint(const Painter *painter, CpCanvasColour colour, unsigned int opacity)
{
    unsigned int value = painter->dim && !painter->subject ? (opacity * 2U) / 5U : opacity;
    colour.opacity = (uint8_t)value;
    cp_canvas_paint(painter->canvas, colour);
}

static bool belongs(const Painter *painter, CpBoardKind kind, uint32_t at, CpBoardBox box)
{
    const CpBoardRef ref = {kind, at};
    return (bool)(cp_view_touches(painter->source.frame, box)
                  && cp_view_is_subject(painter->scene, painter->index, ref)
                      == painter->subject);
}

static void draw_fills(const Painter *painter, const CpBoardZone *zone, CpBoardLayer layer)
{
    const CpBoardPolygon *fills
        = painter->index->polygons + zone->first_polygon + zone->outline_count;
    for (uint32_t i = 0U; i < zone->fill_count; ++i) {
        if (fills[i].layer == layer) {
            cp_view_draw_area(painter->canvas, &painter->source, &fills[i]);
        }
    }
}

static void draw_zones(const Painter *painter, CpBoardLayer layer)
{
    const CpBoardIndex *index = painter->index;
    for (uint32_t i = 0U; i < index->counts.zones; ++i) {
        const CpBoardZone *zone = &index->zones[i];
        if (cp_board_layer_has(zone->layers, layer)
            && belongs(painter, CP_BOARD_KIND_ZONE, i, zone->box)) {
            draw_fills(painter, zone, layer);
        }
    }
    paint(painter, cp_view_layer_colour(index, layer), (unsigned int)OPACITY_ZONE);
}

/* A rule area, or a zone without filled copper on a shown layer, has an
 * outline. */
static bool needs_outline(const Painter *painter, const CpBoardZone *zone)
{
    CpBoardLayerSet unfilled = cp_view_unfilled(painter->scene, painter->index, zone);
    return (bool)(zone->rule_area || cp_board_layer_overlap(unfilled, painter->scene->copper));
}

static void draw_zone_outlines(const Painter *painter, bool rule_areas)
{
    const CpBoardIndex *index = painter->index;
    for (uint32_t i = 0U; i < index->counts.zones; ++i) {
        const CpBoardZone *zone = &index->zones[i];
        if (zone->rule_area != rule_areas || !needs_outline(painter, zone)
            || !cp_board_layer_overlap(zone->layers, painter->scene->copper)
            || !belongs(painter, CP_BOARD_KIND_ZONE, i, zone->box)) {
            continue;
        }
        for (uint32_t k = 0U; k < zone->outline_count; ++k) {
            cp_view_draw_outline(painter->canvas, &painter->source,
                                 &index->polygons[zone->first_polygon + k]);
        }
    }
    paint(painter, rule_areas ? colour_rule : colour_via, 200U);
}

static bool same_layer(CpBoardLayer left, CpBoardLayer right)
{
    return (bool)(left == right && left != CP_BOARD_NO_LAYER);
}

static void draw_shapes(const Painter *painter, CpBoardLayer layer)
{
    const CpBoardIndex *index = painter->index;
    for (uint32_t i = 0U; i < index->counts.shapes; ++i) {
        const CpBoardShape *shape = &index->shapes[i];
        if (same_layer(shape->layer, layer)
            && belongs(painter, CP_BOARD_KIND_SHAPE, i, shape->box)) {
            cp_view_draw_shape(painter->canvas, &painter->source, shape);
        }
    }
}

static void draw_tracks(const Painter *painter, CpBoardLayer layer)
{
    const CpBoardIndex *index = painter->index;
    for (uint32_t i = 0U; i < index->counts.tracks; ++i) {
        const CpBoardSegment *track = &index->tracks[i];
        if (same_layer(track->layer, layer)
            && belongs(painter, CP_BOARD_KIND_TRACK, i, track->box)) {
            cp_view_draw_track(painter->canvas, &painter->source, track);
        }
    }
}

/* The copper that a pad or via has on a layer, or NULL. */
static const CpBoardCopper *real_copper(const Painter *painter, CpBoardRef ref,
                                        CpBoardLayer layer)
{
    uint64_t steps = 0U;
    const CpBoardCopper *copper = cp_canvas_too_much_work(painter->canvas) ? NULL
        : cp_view_ring(painter->index, painter->table, ref, layer, &steps);
    cp_canvas_add_work(painter->canvas, steps);
    return copper;
}

/* The nearest shown layer where a pad or via has copper. */
static const CpBoardCopper *nearest_copper(const Painter *painter, CpBoardRef ref)
{
    uint32_t count = painter->index->copper_count;
    const CpBoardCopper *copper = NULL;
    for (uint32_t i = 0U; i < count && copper == NULL; ++i) {
        CpBoardLayer layer = (CpBoardLayer)(painter->scene->bottom_first ? count - 1U - i : i);
        if (cp_board_layer_has(painter->scene->copper, layer)) {
            copper = real_copper(painter, ref, layer);
        }
    }
    return copper;
}

/* The size of the back drill that is visible from the side of the picture, or 0.
 * It removes the copper of the nearest shown layer of a pad or via. */
static int32_t back_drill(const Painter *painter, CpBoardLayerSet layers,
                          const CpBoardDrills *drills)
{
    uint32_t count = painter->index->copper_count;
    for (uint32_t i = 0U; i < count; ++i) {
        CpBoardLayer layer = (CpBoardLayer)(painter->scene->bottom_first ? count - 1U - i : i);
        if (cp_board_layer_has(painter->scene->copper, layer) && cp_board_layer_has(layers, layer)) {
            return cp_board_layer_has(drills->layers, layer) ? drills->size : 0;
        }
    }
    return 0;
}

/* The hole of a pad or via, and the back drill around it. */
static void draw_pad_hole(const Painter *painter, const CpBoardPad *pad, int32_t grow)
{
    const CpViewHole back = {pad->position, back_drill(painter, pad->layers, &pad->drills)};
    cp_view_draw_pad_hole(painter->canvas, &painter->source, pad, grow);
    cp_view_draw_round_hole(painter->canvas, &painter->source, &back, grow);
}

static void draw_via_hole(const Painter *painter, const CpBoardVia *via, int32_t grow)
{
    const CpViewHole hole = {via->position, via->drill};
    const CpViewHole back = {via->position, back_drill(painter, via->layers, &via->drills)};
    cp_view_draw_round_hole(painter->canvas, &painter->source, &hole, grow);
    cp_view_draw_round_hole(painter->canvas, &painter->source, &back, grow);
}

static void draw_flat_pads(const Painter *painter, CpBoardLayer layer)
{
    const CpBoardIndex *index = painter->index;
    for (uint32_t i = 0U; i < index->counts.pads; ++i) {
        const CpBoardPad *pad = &index->pads[i];
        const CpBoardRef ref = {CP_BOARD_KIND_PAD, i};
        if (pad->drill.x > 0 || !belongs(painter, CP_BOARD_KIND_PAD, i, pad->box)) {
            continue;
        }
        const CpBoardCopper *copper = real_copper(painter, ref, layer);
        if (copper != NULL) {
            cp_view_draw_copper(painter->canvas, &painter->source, copper, pad->angle);
        }
    }
}

static void draw_copper_layer(const Painter *painter, CpBoardLayer layer, bool front)
{
    CpCanvasColour colour = cp_view_layer_colour(painter->index, layer);
    unsigned int opacity = front || painter->subject ? (unsigned int)OPACITY_NEAR
        : (unsigned int)OPACITY_FAR;
    draw_zones(painter, layer);
    draw_tracks(painter, layer);
    draw_shapes(painter, layer);
    draw_flat_pads(painter, layer);
    paint(painter, colour, opacity);
}

/* Draw the copper of each pad with a hole. The hole of a pad without copper
 * gets a ring, so that it is visible. */
static void draw_drilled_pads(const Painter *painter)
{
    const CpBoardIndex *index = painter->index;
    for (uint32_t i = 0U; i < index->counts.pads; ++i) {
        const CpBoardPad *pad = &index->pads[i];
        const CpBoardRef ref = {CP_BOARD_KIND_PAD, i};
        if (pad->drill.x <= 0 || !belongs(painter, CP_BOARD_KIND_PAD, i, pad->box)) {
            continue;
        }
        const CpBoardCopper *copper = nearest_copper(painter, ref);
        if (copper != NULL) {
            cp_view_draw_copper(painter->canvas, &painter->source, copper, pad->angle);
        } else {
            draw_pad_hole(painter, pad, CP_CANVAS_UNIT);
        }
    }
}

static bool via_belongs(const Painter *painter, uint32_t at)
{
    const CpBoardVia *via = &painter->index->vias[at];
    return (bool)(cp_board_layer_overlap(via->layers, painter->scene->copper)
                  && belongs(painter, CP_BOARD_KIND_VIA, at, via->box));
}

/* The hole of a via without copper gets a ring, as for a pad. */
static void draw_vias(const Painter *painter)
{
    const CpBoardIndex *index = painter->index;
    for (uint32_t i = 0U; i < index->counts.vias; ++i) {
        const CpBoardRef ref = {CP_BOARD_KIND_VIA, i};
        if (!via_belongs(painter, i)) {
            continue;
        }
        const CpBoardCopper *copper = nearest_copper(painter, ref);
        if (copper != NULL && copper->size.x > 0) {
            cp_view_draw_copper(painter->canvas, &painter->source, copper, 0.0);
        } else {
            draw_via_hole(painter, &index->vias[i], CP_CANVAS_UNIT);
        }
    }
}

static void draw_holes(const Painter *painter)
{
    const CpBoardIndex *index = painter->index;
    for (uint32_t i = 0U; i < index->counts.vias; ++i) {
        if (via_belongs(painter, i)) {
            draw_via_hole(painter, &index->vias[i], 0);
        }
    }
    for (uint32_t i = 0U; i < index->counts.pads; ++i) {
        const CpBoardPad *pad = &index->pads[i];
        if (pad->drill.x > 0 && belongs(painter, CP_BOARD_KIND_PAD, i, pad->box)) {
            draw_pad_hole(painter, pad, 0);
        }
    }
}

static void draw_copper(const Painter *painter)
{
    uint32_t count = painter->index->copper_count;
    for (uint32_t i = count; i > 0U; --i) {
        uint32_t row = painter->scene->bottom_first ? count - i : i - 1U;
        if (cp_board_layer_has(painter->scene->copper, (CpBoardLayer)row)) {
            draw_copper_layer(painter, (CpBoardLayer)row, (bool)(i == 1U));
        }
    }
    draw_vias(painter);
    paint(painter, colour_via, 255U);
    draw_drilled_pads(painter);
    paint(painter, colour_plated, 255U);
    draw_holes(painter);
    paint(painter, colour_hole, 255U);
    draw_zone_outlines(painter, false);
    draw_zone_outlines(painter, true);
}

static void draw_line_layer(Painter *painter, CpBoardLayer layer, CpCanvasColour colour)
{
    painter->subject = false;
    draw_shapes(painter, layer);
    painter->subject = true;
    draw_shapes(painter, layer);
    paint(painter, colour, colour.opacity);
}

/* A frame around a box of the board, for the subject of the picture. An object
 * without a position has no frame. */
static void draw_frame(CpCanvas *canvas, CpCanvasRect box)
{
    if (box.left >= box.right || box.top >= box.bottom) {
        return;
    }
    const int32_t space = 3 * CP_CANVAS_UNIT;
    int32_t left = (box.left * CP_CANVAS_UNIT) - space;
    int32_t top = (box.top * CP_CANVAS_UNIT) - space;
    int32_t right = (box.right * CP_CANVAS_UNIT) + space;
    int32_t bottom = (box.bottom * CP_CANVAS_UNIT) + space;
    const CpCanvasPoint corners[4] = {{left, top}, {right, top}, {right, bottom}, {left, bottom}};
    for (size_t i = 0U; i < 4U; ++i) {
        (void)cp_canvas_line(canvas, corners[i], corners[(i + 1U) % 4U], CP_CANVAS_UNIT);
    }
    cp_canvas_paint(canvas, colour_subject);
}

/* Selected shapes on layers that a picture normally does not have, for example
 * a courtyard. */
static void draw_selected_shapes(const Painter *painter)
{
    const CpViewScene *scene = painter->scene;
    for (size_t i = 0U; i < scene->object_count; ++i) {
        if (scene->objects[i].kind == CP_BOARD_KIND_SHAPE
            && !cp_view_shows(scene, painter->index, scene->objects[i])) {
            cp_view_draw_shape(painter->canvas, &painter->source,
                               &painter->index->shapes[scene->objects[i].index]);
        }
    }
    cp_canvas_paint(painter->canvas, colour_subject);
}

static void draw_subject_frames(const Painter *painter)
{
    const CpViewScene *scene = painter->scene;
    CpBoardFacts facts;
    if (scene->part != CP_BOARD_NONE) {
        const CpBoardRef part = {CP_BOARD_KIND_FOOTPRINT, scene->part};
        if (cp_board_facts(painter->index, part, &facts)) {
            draw_frame(painter->canvas, cp_view_pixels(&scene->frame, facts.box));
        }
    }
    for (size_t i = 0U; i < scene->object_count; ++i) {
        if (cp_board_facts(painter->index, scene->objects[i], &facts)) {
            draw_frame(painter->canvas, cp_view_pixels(&scene->frame, facts.box));
        }
    }
}

bool cp_view_work_fits(uint64_t work, CpError *error)
{
    if (work > CP_CANVAS_MAX_WORK) {
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "limit_exceeded",
            "The area needs too much work for one picture and its text.",
            "Use a smaller area, fewer layers or a smaller size.");
        return false;
    }
    return true;
}

bool cp_view_render(CpView *view, const CpBoardIndex *index,
                    const CpViewRequest *request, CpError *error)
{
    view->file_size = 0U;
    if (!cp_view_scene_find(&view->scene, index, request, error)) {
        return false;
    }
    const CpViewScene *scene = &view->scene;
    const CpViewFrame *frame = &scene->frame;
    if (!cp_canvas_start(&view->canvas, frame->width, frame->height, colour_board)) {
        cp_error_set(error, CP_STATUS_INTERNAL, "internal_error", "picture_failed",
            "The picture has an invalid size.", "Report this problem.");
        return false;
    }
    uint64_t steps = 0U;
    cp_view_near_make(&view->table, index, &steps);
    cp_canvas_add_work(&view->canvas, steps);
    Painter painter = {&view->canvas, scene, index, &view->table, {index, frame}, false,
                       (bool)(scene->crop == CP_VIEW_NET || scene->crop == CP_VIEW_OBJECTS)};
    draw_copper(&painter);
    painter.subject = true;
    if (scene->crop != CP_VIEW_BOARD && scene->crop != CP_VIEW_AREA) {
        draw_copper(&painter);
    }
    if (scene->silk != CP_BOARD_NO_LAYER) {
        draw_line_layer(&painter, scene->silk, colour_silk);
    }
    if (scene->edge != CP_BOARD_NO_LAYER) {
        draw_line_layer(&painter, scene->edge, colour_edge);
    }
    draw_selected_shapes(&painter);
    draw_subject_frames(&painter);
    cp_view_names_draw(view, index);
    return cp_view_work_fits(view->canvas.work, error);
}

bool cp_view_encode(CpView *view, CpError *error)
{
    const CpViewFrame *frame = &view->scene.frame;
    CpPngPixels pixels = {view->canvas.rows, sizeof view->canvas.rows,
                          (uint32_t)frame->width, (uint32_t)frame->height};
    if (!cp_png_write(&pixels, &view->compressor, view->file, sizeof view->file,
                      &view->file_size)) {
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "limit_exceeded",
            "The picture is larger than the documented limit of 3 MiB.",
            "Use a smaller size, a smaller area or fewer layers.");
        return false;
    }
    return true;
}
