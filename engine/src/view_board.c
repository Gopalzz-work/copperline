#include "view_board.h"
#include "text.h"
#include "view_draw.h"
#include "view_names.h"

enum {
    OPACITY_ZONE = 110,
    OPACITY_NEAR = 235,
    OPACITY_FAR = 165,
    OPACITY_LINE = 150,
    INNER_COLOURS = 6
};

/* The current step of the drawing. subject is true while the subject of the
 * picture is drawn. Other objects are dim when dim is true. */
typedef struct {
    CpCanvas *canvas;
    const CpViewScene *scene;
    const CpBoardIndex *index;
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

CpCanvasColour cp_view_layer_colour(const CpBoardIndex *index, CpBoardLayer layer)
{
    static const CpCanvasColour top = {206U, 58U, 58U, 255U};
    static const CpCanvasColour bottom = {70U, 126U, 214U, 255U};
    static const CpCanvasColour inner[INNER_COLOURS] = {
        {112U, 190U, 112U, 255U}, {212U, 128U, 40U, 255U}, {64U, 190U, 190U, 255U},
        {214U, 96U, 144U, 255U}, {160U, 142U, 214U, 255U}, {176U, 176U, 84U, 255U}
    };
    if (layer == 0U) {
        return top;
    }
    if ((uint32_t)layer + 1U == index->copper_count) {
        return bottom;
    }
    return inner[(size_t)(layer - 1U) % (size_t)INNER_COLOURS];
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

/* Rule areas, and zones that KiCad did not fill, have only an outline. */
static void draw_zone_outlines(const Painter *painter, bool rule_areas)
{
    const CpBoardIndex *index = painter->index;
    for (uint32_t i = 0U; i < index->counts.zones; ++i) {
        const CpBoardZone *zone = &index->zones[i];
        if (zone->rule_area != rule_areas || (!rule_areas && zone->fill_count > 0U)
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

/* True when a track, via or other pad of the net touches a box on a layer. */
static bool net_touches(const CpBoardIndex *index, uint32_t net, CpBoardRef self,
                        const CpBoardCopper *copper, CpBoardLayer layer)
{
    if (net == CP_BOARD_NONE) {
        return false;
    }
    const CpBoardNet *record = &index->nets[net];
    for (uint32_t i = 0U; i < record->item_count; ++i) {
        CpBoardRef ref = index->net_items[record->first_item + i];
        CpBoardFacts facts;
        bool other = (bool)(ref.kind != self.kind || ref.index != self.index);
        if (other && ref.kind != CP_BOARD_KIND_ZONE && cp_board_facts(index, ref, &facts)
            && cp_board_layer_has(facts.layers, layer)
            && facts.box.min.x <= copper->box.max.x && facts.box.max.x >= copper->box.min.x
            && facts.box.min.y <= copper->box.max.y && facts.box.max.y >= copper->box.min.y) {
            return true;
        }
    }
    return false;
}

/* The copper that a pad or via has on a layer, or NULL. */
static const CpBoardCopper *real_copper(const CpBoardIndex *index, CpBoardRef ref,
                                        uint32_t net, CpBoardLayer layer)
{
    CpBoardCopperState state = cp_board_copper_state(index, ref, layer);
    const CpBoardCopper *copper = cp_board_copper_at(index, ref, layer);
    if (state == CP_BOARD_COPPER_NONE || copper == NULL
        || (state == CP_BOARD_COPPER_IF_CONNECTED
            && !net_touches(index, net, ref, copper, layer))) {
        return NULL;
    }
    return copper;
}

/* The nearest shown layer where a pad or via has copper. */
static const CpBoardCopper *nearest_copper(const Painter *painter, CpBoardRef ref,
                                           uint32_t net)
{
    uint32_t count = painter->index->copper_count;
    const CpBoardCopper *copper = NULL;
    for (uint32_t i = 0U; i < count && copper == NULL; ++i) {
        CpBoardLayer layer = (CpBoardLayer)(painter->scene->bottom_first ? count - 1U - i : i);
        if (cp_board_layer_has(painter->scene->copper, layer)) {
            copper = real_copper(painter->index, ref, net, layer);
        }
    }
    return copper;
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
        const CpBoardCopper *copper = real_copper(index, ref, pad->net, layer);
        if (copper != NULL) {
            cp_view_draw_copper(painter->canvas, &painter->source, copper, pad->angle);
        }
    }
}

static void draw_copper_layer(const Painter *painter, CpBoardLayer layer, bool near)
{
    CpCanvasColour colour = cp_view_layer_colour(painter->index, layer);
    unsigned int opacity = near || painter->subject ? (unsigned int)OPACITY_NEAR
        : (unsigned int)OPACITY_FAR;
    draw_zones(painter, layer);
    draw_tracks(painter, layer);
    draw_shapes(painter, layer);
    draw_flat_pads(painter, layer);
    paint(painter, colour, opacity);
}

/* Draw the copper of each pad with a hole, or of each via, and then its hole.
 * The hole of a pad without copper gets a ring, so that it is visible. */
static void draw_drilled_pads(const Painter *painter, bool holes)
{
    const CpBoardIndex *index = painter->index;
    for (uint32_t i = 0U; i < index->counts.pads; ++i) {
        const CpBoardPad *pad = &index->pads[i];
        const CpBoardRef ref = {CP_BOARD_KIND_PAD, i};
        if (pad->drill.x <= 0 || !belongs(painter, CP_BOARD_KIND_PAD, i, pad->box)) {
            continue;
        }
        const CpBoardCopper *copper = nearest_copper(painter, ref, pad->net);
        if (holes) {
            cp_view_draw_pad_hole(painter->canvas, &painter->source, pad, 0);
        } else if (copper != NULL) {
            cp_view_draw_copper(painter->canvas, &painter->source, copper, pad->angle);
        } else {
            cp_view_draw_pad_hole(painter->canvas, &painter->source, pad, CP_CANVAS_UNIT);
        }
    }
}

static void draw_vias(const Painter *painter, bool holes)
{
    const CpBoardIndex *index = painter->index;
    for (uint32_t i = 0U; i < index->counts.vias; ++i) {
        const CpBoardVia *via = &index->vias[i];
        const CpBoardRef ref = {CP_BOARD_KIND_VIA, i};
        if (!cp_board_layer_overlap(via->layers, painter->scene->copper)
            || !belongs(painter, CP_BOARD_KIND_VIA, i, via->box)) {
            continue;
        }
        const CpBoardCopper *copper = nearest_copper(painter, ref, via->net);
        if (holes) {
            cp_view_draw_via_hole(painter->canvas, &painter->source, via);
        } else if (copper != NULL) {
            cp_view_draw_copper(painter->canvas, &painter->source, copper, 0.0);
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
    draw_vias(painter, false);
    paint(painter, colour_via, 255U);
    draw_drilled_pads(painter, false);
    paint(painter, colour_plated, 255U);
    draw_vias(painter, true);
    draw_drilled_pads(painter, true);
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

/* A frame around a box of the board, for the subject of the picture. */
static void draw_frame(CpCanvas *canvas, CpCanvasRect box)
{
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
    Painter painter = {&view->canvas, scene, index, {index, frame}, false,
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
    draw_subject_frames(&painter);
    cp_view_names_draw(view, index);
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
