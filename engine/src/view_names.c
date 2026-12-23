#include "view_names.h"
#include "text.h"
#include "view_text.h"

enum {
    /* The smallest distance between two marks of a ruler, in pixels. */
    RULER_PIXELS = 72,
    RULER_LETTERS = 9,
    /* A net gets a name on the picture when a track or pad has this length. */
    NET_PIXELS = 24,
    /* Parts with more pins get their names first. */
    MANY_PINS = 8,
    SOME_PINS = 3,
    SWATCH = 12,
    NUMBER_CAP = 24
};

static const CpCanvasColour colour_panel = {24U, 32U, 44U, 255U};
static const CpCanvasColour colour_text = {225U, 230U, 236U, 255U};
static const CpCanvasColour colour_grid = {255U, 255U, 255U, 14U};

typedef struct {
    CpView *view;
    const CpBoardIndex *index;
} Names;

/* A part of a track on the picture, or a pad. length is in pixels. */
typedef struct {
    CpCanvasRect target;
    int32_t length;
} Anchor;

static size_t text_length(const char *text, size_t cap)
{
    size_t len = 0U;
    while (len < cap && text[len] != '\0') {
        len++;
    }
    return len;
}

static bool is_empty(CpCanvasRect rect)
{
    return (bool)(rect.left >= rect.right || rect.top >= rect.bottom);
}

static void add_label(Names *names, CpViewLabelRequest *request, CpBoardText text)
{
    char name[CP_VIEW_NAME_CAP];
    (void)cp_board_text_copy(names->index, text, name, sizeof name);
    request->text = name;
    request->len = cp_canvas_text_trim(name, sizeof name - 1U);
    if (!is_empty(request->target) && request->len > 0U) {
        (void)cp_view_labels_add(&names->view->labels, request);
    }
    request->text = NULL;
}

static bool part_is_subject(const Names *names, uint32_t part)
{
    const CpBoardRef ref = {CP_BOARD_KIND_FOOTPRINT, part};
    return cp_view_is_subject(&names->view->scene, names->index, ref);
}

static CpCanvasRect part_pixels(const Names *names, uint32_t part)
{
    const CpBoardRef ref = {CP_BOARD_KIND_FOOTPRINT, part};
    const CpCanvasRect nothing = {0, 0, 0, 0};
    CpBoardFacts facts;
    return cp_board_facts(names->index, ref, &facts)
        ? cp_view_pixels(&names->view->scene.frame, facts.box) : nothing;
}

/* Name the parts with a number of pins from low to high. */
static void add_parts(Names *names, bool subject, uint32_t low, uint32_t high)
{
    for (uint32_t i = 0U; i < names->index->counts.footprints; ++i) {
        const CpBoardFootprint *part = &names->index->footprints[i];
        if (part->pad_count < low || part->pad_count > high
            || part_is_subject(names, i) != subject) {
            continue;
        }
        CpViewLabelRequest request = {CP_VIEW_LABEL_PART,
                                      subject ? CP_VIEW_PLACE_FAR : CP_VIEW_PLACE_NEAR,
                                      part_pixels(names, i), NULL, 0U};
        add_label(names, &request, part->reference);
    }
}

/* Name the pins of the subject around their pads, and other pins only when the
 * number fits in the pad. */
static void add_pins(Names *names, bool subject)
{
    const CpViewScene *scene = &names->view->scene;
    for (uint32_t i = 0U; i < names->index->counts.pads; ++i) {
        const CpBoardPad *pad = &names->index->pads[i];
        const CpBoardRef ref = {CP_BOARD_KIND_PAD, i};
        if (!cp_view_touches(&scene->frame, pad->box)
            || !cp_board_layer_overlap(pad->layers, scene->copper)
            || cp_view_is_subject(scene, names->index, ref) != subject) {
            continue;
        }
        CpViewLabelRequest request = {CP_VIEW_LABEL_PIN,
                                      subject ? CP_VIEW_PLACE_FAR : CP_VIEW_PLACE_INSIDE,
                                      cp_view_pixels(&scene->frame, pad->box), NULL, 0U};
        add_label(names, &request, pad->number);
    }
}

static int32_t absolute(int32_t value)
{
    return value < 0 ? -value : value;
}

/* The middle of a track, if it is on the map. */
static Anchor track_anchor(const CpViewFrame *frame, const CpBoardSegment *track)
{
    Anchor anchor = {{0, 0, 0, 0}, 0};
    CpBoardPoint middle = track->mid;
    if (!track->arc) {
        middle.x = (int32_t)(((int64_t)track->start.x + track->end.x) / 2);
        middle.y = (int32_t)(((int64_t)track->start.y + track->end.y) / 2);
    }
    CpBoardBox point = {middle, middle};
    CpCanvasPoint from = cp_view_point(frame, track->start);
    CpCanvasPoint to = cp_view_point(frame, track->end);
    anchor.target = cp_view_pixels(frame, point);
    anchor.length = (absolute(to.x - from.x) / CP_CANVAS_UNIT)
        + (absolute(to.y - from.y) / CP_CANVAS_UNIT);
    return anchor;
}

static Anchor pad_anchor(const CpViewFrame *frame, const CpBoardPad *pad)
{
    Anchor anchor = {cp_view_pixels(frame, pad->box), 0};
    anchor.length = anchor.target.right - anchor.target.left;
    return anchor;
}

/* The place for a name at one item of a net. It is empty for an item that is
 * not on the picture and for other kinds of items. */
static Anchor item_anchor(const Names *names, CpBoardRef ref)
{
    const CpViewScene *scene = &names->view->scene;
    Anchor nothing = {{0, 0, 0, 0}, 0};
    Anchor anchor = nothing;
    CpBoardFacts facts;
    if (!cp_board_facts(names->index, ref, &facts)
        || !cp_view_touches(&scene->frame, facts.box)
        || !cp_board_layer_overlap(scene->copper, facts.layers)) {
        return nothing;
    }
    if (ref.kind == CP_BOARD_KIND_TRACK) {
        anchor = track_anchor(&scene->frame, &names->index->tracks[ref.index]);
    } else if (ref.kind == CP_BOARD_KIND_PAD) {
        anchor = pad_anchor(&scene->frame, &names->index->pads[ref.index]);
    }
    return is_empty(anchor.target) ? nothing : anchor;
}

/* The best place on the picture for the name of a net: its longest track, or
 * else its largest pad. */
static Anchor net_anchor(const Names *names, const CpBoardNet *net)
{
    Anchor track = {{0, 0, 0, 0}, 0};
    Anchor pad = track;
    for (uint32_t i = 0U; i < net->item_count; ++i) {
        CpBoardRef ref = names->index->net_items[net->first_item + i];
        Anchor next = item_anchor(names, ref);
        Anchor *best = ref.kind == CP_BOARD_KIND_TRACK ? &track : &pad;
        if (next.length > best->length) {
            *best = next;
        }
    }
    return track.length >= NET_PIXELS || track.length >= pad.length ? track : pad;
}

/* Name each net one time. A net with one pad and no track has no connection to
 * show, so its name is only in the text. */
static void add_nets(Names *names, bool subject)
{
    const CpViewScene *scene = &names->view->scene;
    for (uint32_t i = 0U; i < names->index->net_count; ++i) {
        const CpBoardNet *net = &names->index->nets[i];
        if ((scene->net == i) != subject || net->item_count < 2U) {
            continue;
        }
        Anchor anchor = net_anchor(names, net);
        if (!is_empty(anchor.target) && (subject || anchor.length >= NET_PIXELS)) {
            CpViewLabelRequest request = {CP_VIEW_LABEL_NET,
                                          subject ? CP_VIEW_PLACE_FAR : CP_VIEW_PLACE_NEAR,
                                          anchor.target, NULL, 0U};
            add_label(names, &request, net->name);
        }
    }
}

static void avoid_copper(Names *names)
{
    const CpViewScene *scene = &names->view->scene;
    for (uint32_t i = 0U; i < names->index->counts.pads; ++i) {
        const CpBoardPad *pad = &names->index->pads[i];
        if (cp_board_layer_overlap(pad->layers, scene->copper)) {
            cp_view_labels_avoid(&names->view->labels, cp_view_pixels(&scene->frame, pad->box));
        }
    }
    for (uint32_t i = 0U; i < names->index->counts.vias; ++i) {
        const CpBoardVia *via = &names->index->vias[i];
        if (cp_board_layer_overlap(via->layers, scene->copper)) {
            cp_view_labels_avoid(&names->view->labels, cp_view_pixels(&scene->frame, via->box));
        }
    }
}

/* The name of a finding, near the objects of the picture. */
static void add_note(Names *names)
{
    const CpViewScene *scene = &names->view->scene;
    CpBoardFacts facts;
    if (scene->note == NULL || scene->object_count == 0U
        || !cp_board_facts(names->index, scene->objects[0], &facts)) {
        return;
    }
    CpViewLabelRequest request = {CP_VIEW_LABEL_MARK, CP_VIEW_PLACE_FAR,
                                  cp_view_pixels(&scene->frame, facts.box), scene->note,
                                  text_length(scene->note, (size_t)CP_NAME_CAP)};
    if (!is_empty(request.target)) {
        (void)cp_view_labels_add(&names->view->labels, &request);
    }
}

int64_t cp_view_ruler_step(const CpViewFrame *frame)
{
    static const int64_t factors[3] = {1, 2, 5};
    int64_t wanted = (frame->span * CP_CANVAS_UNIT * RULER_PIXELS) / frame->units;
    int64_t power = 10000;
    for (size_t i = 0U; i < 24U; ++i) {
        int64_t step = power * factors[i % 3U];
        if (step >= wanted) {
            return step;
        }
        power *= i % 3U == 2U ? 10 : 1;
    }
    return power;
}

static CpCanvasPoint pixel_point(int32_t x, int32_t y)
{
    CpCanvasPoint point = {x * CP_CANVAS_UNIT, y * CP_CANVAS_UNIT};
    return point;
}

/* Write a position in millimetres with at most two decimals. */
static size_t write_mm(char out[NUMBER_CAP], int64_t nm)
{
    CpText text;
    int64_t value = nm < 0 ? -nm : nm;
    int64_t hundredths = (value + 5000) / 10000;
    cp_text_init(&text, out, (size_t)NUMBER_CAP);
    cp_text_add(&text, nm < 0 ? "-" : "");
    cp_text_uint(&text, (unsigned long long)(hundredths / 100));
    if (hundredths % 100 != 0) {
        cp_text_char(&text, '.');
        cp_text_char(&text, (char)('0' + (int)((hundredths / 10) % 10)));
        if (hundredths % 10 != 0) {
            cp_text_char(&text, (char)('0' + (int)(hundredths % 10)));
        }
    }
    return text.failed ? 0U : text.len;
}

static int64_t first_mark(int64_t from, int64_t step)
{
    int64_t mark = (from / step) * step;
    return mark < from ? mark + step : mark;
}

/* Draw one mark of a ruler: a thin line over the map and its position. */
static void draw_mark(CpView *view, int64_t nm, bool across)
{
    const CpViewFrame *frame = &view->scene.frame;
    char digits[NUMBER_CAP];
    CpCanvasText text = {digits, write_mm(digits, nm), {0, 0},
                         RULER_LETTERS * CP_CANVAS_UNIT};
    int32_t width = cp_canvas_text_width(&text);
    int32_t offset = cp_view_length(frame, nm - (across ? frame->area.left : frame->area.top));
    CpCanvasPoint from = pixel_point(frame->map.left, frame->map.top);
    CpCanvasPoint to = pixel_point(frame->map.right, frame->map.bottom);
    if (across) {
        from.x += offset;
        to.x = from.x;
        text.at.x = from.x - (width / 2);
        text.at.y = (frame->map.bottom + 6) * CP_CANVAS_UNIT;
    } else {
        from.y += offset;
        to.y = from.y;
        text.at.x = ((frame->map.left - 6) * CP_CANVAS_UNIT) - width;
        text.at.y = from.y - (text.height / 2);
    }
    (void)cp_canvas_line(&view->canvas, from, to, CP_CANVAS_UNIT / 2);
    cp_canvas_paint(&view->canvas, colour_grid);
    if (text.at.y >= 0 && text.at.x >= 0 && text.at.x + width <= frame->width * CP_CANVAS_UNIT) {
        (void)cp_canvas_text(&view->canvas, &text, 0);
        cp_canvas_paint(&view->canvas, colour_text);
    }
}

static void draw_rulers(CpView *view)
{
    const CpViewFrame *frame = &view->scene.frame;
    int64_t step = cp_view_ruler_step(frame);
    (void)cp_canvas_box(&view->canvas, pixel_point(0, 0),
                        pixel_point(frame->map.left, frame->height));
    (void)cp_canvas_box(&view->canvas, pixel_point(0, frame->map.bottom),
                        pixel_point(frame->width, frame->height));
    cp_canvas_paint(&view->canvas, colour_panel);
    for (int64_t x = first_mark(frame->area.left, step); x <= frame->area.right; x += step) {
        draw_mark(view, x, true);
    }
    for (int64_t y = first_mark(frame->area.top, step); y <= frame->area.bottom; y += step) {
        draw_mark(view, y, false);
    }
    CpCanvasText unit = {"mm", 2U, pixel_point(6, frame->map.bottom + 6),
                         RULER_LETTERS * CP_CANVAS_UNIT};
    (void)cp_canvas_text(&view->canvas, &unit, 0);
    cp_canvas_paint(&view->canvas, colour_text);
}

/* The colour and name of each copper layer on the picture, as far as they
 * fit. The text has all of them. */
static void draw_legend(Names *names)
{
    CpView *view = names->view;
    const CpViewFrame *frame = &view->scene.frame;
    int32_t x = frame->map.left;
    int32_t y = frame->map.bottom + CP_VIEW_RULER_HEIGHT + 4;
    for (uint32_t i = 0U; i < names->index->copper_count; ++i) {
        char name[CP_NAME_CAP];
        CpBoardLayer layer = (CpBoardLayer)i;
        if (!cp_board_layer_has(view->scene.copper, layer)) {
            continue;
        }
        (void)cp_board_text_copy(names->index, names->index->layers[i].name, name, sizeof name);
        CpCanvasText text = {name, cp_canvas_text_trim(name, sizeof name - 1U),
                             pixel_point(x + SWATCH + 5, y + 1), 10 * CP_CANVAS_UNIT};
        int32_t width = SWATCH + 5 + (cp_canvas_text_width(&text) / CP_CANVAS_UNIT);
        if (x + width > frame->width) {
            return;
        }
        (void)cp_canvas_box(&view->canvas, pixel_point(x, y),
                            pixel_point(x + SWATCH, y + SWATCH));
        cp_canvas_paint(&view->canvas, cp_view_layer_colour(names->index, layer));
        (void)cp_canvas_text(&view->canvas, &text, 0);
        cp_canvas_paint(&view->canvas, colour_text);
        x += width + 18;
    }
}

void cp_view_names_draw(CpView *view, const CpBoardIndex *index)
{
    Names names = {view, index};
    cp_view_labels_start(&view->labels, view->scene.frame.map);
    draw_rulers(view);
    draw_legend(&names);
    avoid_copper(&names);
    add_note(&names);
    add_parts(&names, true, 0U, UINT32_MAX);
    add_nets(&names, true);
    add_pins(&names, true);
    add_parts(&names, false, (uint32_t)MANY_PINS, UINT32_MAX);
    add_parts(&names, false, (uint32_t)SOME_PINS, (uint32_t)MANY_PINS - 1U);
    add_parts(&names, false, 0U, (uint32_t)SOME_PINS - 1U);
    add_nets(&names, false);
    add_pins(&names, false);
    cp_view_labels_draw(&view->labels, &view->canvas);
}
