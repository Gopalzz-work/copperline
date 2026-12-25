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
    LEGEND_GAP = 18,
    MORE_WIDTH = LEGEND_GAP + 26,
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

/* Name the parts with a number of pins from low to high. A part without a pin on
 * the layers of the picture has no name, but its line in the text. */
static void add_parts(Names *names, bool subject, uint32_t low, uint32_t high)
{
    for (uint32_t i = 0U; i < names->index->counts.footprints; ++i) {
        const CpBoardFootprint *part = &names->index->footprints[i];
        if (part->pad_count < low || part->pad_count > high
            || part_is_subject(names, i) != subject
            || (!subject && !cp_view_has_pin_layer(&names->view->scene, names->index, i))) {
            continue;
        }
        CpViewLabelRequest request = {CP_VIEW_LABEL_PART,
                                      subject ? CP_VIEW_PLACE_FAR : CP_VIEW_PLACE_NEAR,
                                      part_pixels(names, i), NULL, 0U, i + 1U};
        add_label(names, &request, part->reference);
    }
}

/* Name the pins of the subject in or around their pads, and other pins only
 * when the number fits in the pad. */
static void add_pins(Names *names, bool subject)
{
    const CpViewScene *scene = &names->view->scene;
    for (uint32_t i = 0U; i < names->index->counts.pads; ++i) {
        const CpBoardPad *pad = &names->index->pads[i];
        const CpBoardRef ref = {CP_BOARD_KIND_PAD, i};
        if (!cp_view_shows(scene, names->index, ref)
            || cp_view_is_subject(scene, names->index, ref) != subject) {
            continue;
        }
        CpViewLabelRequest request = {CP_VIEW_LABEL_PIN,
                                      subject ? CP_VIEW_PLACE_FAR : CP_VIEW_PLACE_INSIDE,
                                      cp_view_pixels(&scene->frame, pad->box), NULL, 0U, 0U};
        add_label(names, &request, pad->number);
    }
}

static int32_t absolute(int32_t value)
{
    return value < 0 ? -value : value;
}

static bool on_map(const CpViewFrame *frame, CpCanvasPoint point)
{
    return (bool)(point.x >= frame->map.left * CP_CANVAS_UNIT
                  && point.x < frame->map.right * CP_CANVAS_UNIT
                  && point.y >= frame->map.top * CP_CANVAS_UNIT
                  && point.y < frame->map.bottom * CP_CANVAS_UNIT);
}

/* The pixel at a point, or an empty box when it is not on the map. */
static CpCanvasRect pixel_at(const CpViewFrame *frame, CpCanvasPoint point)
{
    CpCanvasRect result = {0, 0, 0, 0};
    if (on_map(frame, point)) {
        result.left = point.x / CP_CANVAS_UNIT;
        result.top = point.y / CP_CANVAS_UNIT;
        result.right = result.left + 1;
        result.bottom = result.top + 1;
    }
    return result;
}

/* Move the first point along the line to a limit in one direction, if it is
 * below the limit. Return false when the complete line is below it. down
 * selects the direction. */
static bool cut_low(CpCanvasPoint *from, CpCanvasPoint to, int32_t limit, bool down)
{
    int64_t start = down ? from->y : from->x;
    int64_t end = down ? to.y : to.x;
    if (start >= limit) {
        return true;
    }
    if (end < limit) {
        return false;
    }
    int64_t dx = (int64_t)to.x - from->x;
    int64_t dy = (int64_t)to.y - from->y;
    int64_t part = (int64_t)limit - start;
    int64_t whole = end - start;
    from->x = down ? (int32_t)(from->x + ((dx * part) / whole)) : limit;
    from->y = down ? limit : (int32_t)(from->y + ((dy * part) / whole));
    return true;
}

static CpCanvasPoint opposite(CpCanvasPoint point)
{
    CpCanvasPoint result = {-point.x, -point.y};
    return result;
}

/* Keep the part of a straight line that is on the map. */
static bool cut_line(const CpViewFrame *frame, CpCanvasPoint ends[2])
{
    const CpCanvasPoint low = {frame->map.left * CP_CANVAS_UNIT, frame->map.top * CP_CANVAS_UNIT};
    const CpCanvasPoint high = {(frame->map.right * CP_CANVAS_UNIT) - 1,
                                (frame->map.bottom * CP_CANVAS_UNIT) - 1};
    bool kept = true;
    for (size_t i = 0U; i < 4U && kept; ++i) {
        kept = (bool)(cut_low(&ends[i % 2U], ends[1U - (i % 2U)],
                              i < 2U ? low.x : low.y, (bool)(i >= 2U)));
    }
    ends[0] = opposite(ends[0]);
    ends[1] = opposite(ends[1]);
    for (size_t i = 0U; i < 4U && kept; ++i) {
        kept = (bool)(cut_low(&ends[i % 2U], ends[1U - (i % 2U)],
                              i < 2U ? -high.x : -high.y, (bool)(i >= 2U)));
    }
    ends[0] = opposite(ends[0]);
    ends[1] = opposite(ends[1]);
    return kept;
}

static int32_t distance(CpCanvasPoint a, CpCanvasPoint b)
{
    return (absolute(b.x - a.x) / CP_CANVAS_UNIT) + (absolute(b.y - a.y) / CP_CANVAS_UNIT);
}

/* The middle of the part of a track that is on the map. For an arc, one of its
 * three points. */
static Anchor track_anchor(const CpViewFrame *frame, const CpBoardSegment *track)
{
    Anchor anchor = {{0, 0, 0, 0}, 0};
    CpCanvasPoint ends[2] = {cp_view_point(frame, track->start), cp_view_point(frame, track->end)};
    if (track->arc) {
        CpCanvasPoint middle = cp_view_point(frame, track->mid);
        middle = on_map(frame, middle) ? middle : ends[on_map(frame, ends[0]) ? 0U : 1U];
        anchor.target = pixel_at(frame, middle);
        anchor.length = is_empty(anchor.target) ? 0 : distance(ends[0], ends[1]);
    } else if (cut_line(frame, ends)) {
        const CpCanvasPoint middle = {ends[0].x + ((ends[1].x - ends[0].x) / 2),
                                      ends[0].y + ((ends[1].y - ends[0].y) / 2)};
        anchor.target = pixel_at(frame, middle);
        anchor.length = distance(ends[0], ends[1]);
    }
    return anchor;
}

/* The first corner of the filled copper of a zone that is on the map. */
static Anchor zone_anchor(const Names *names, const CpBoardZone *zone)
{
    const CpBoardIndex *index = names->index;
    const CpViewScene *scene = &names->view->scene;
    Anchor anchor = {{0, 0, 0, 0}, 0};
    for (uint32_t i = 0U; i < zone->fill_count; ++i) {
        const CpBoardPolygon *fill
            = &index->polygons[zone->first_polygon + zone->outline_count + i];
        if (!cp_board_layer_has(scene->copper, fill->layer)) {
            continue;
        }
        for (uint32_t k = 0U; k < fill->point_count && is_empty(anchor.target); ++k) {
            anchor.target = pixel_at(&scene->frame, cp_view_point(&scene->frame,
                index->points[fill->first_point + k]));
        }
    }
    return anchor;
}

static Anchor box_anchor(const CpViewFrame *frame, CpBoardBox box)
{
    Anchor anchor = {cp_view_pixels(frame, box), 0};
    anchor.length = anchor.target.right - anchor.target.left;
    return anchor;
}

/* The place for a name at one item of a net. It is empty for an item that is
 * not on the picture. */
static Anchor item_anchor(const Names *names, CpBoardRef ref)
{
    const CpViewScene *scene = &names->view->scene;
    const CpBoardIndex *index = names->index;
    Anchor nothing = {{0, 0, 0, 0}, 0};
    if (!cp_view_shows(scene, index, ref)) {
        return nothing;
    }
    if (ref.kind == CP_BOARD_KIND_TRACK) {
        return track_anchor(&scene->frame, &index->tracks[ref.index]);
    }
    if (ref.kind == CP_BOARD_KIND_PAD) {
        return box_anchor(&scene->frame, index->pads[ref.index].box);
    }
    if (ref.kind == CP_BOARD_KIND_VIA) {
        return box_anchor(&scene->frame, index->vias[ref.index].box);
    }
    return ref.kind == CP_BOARD_KIND_ZONE
        ? zone_anchor(names, &index->zones[ref.index]) : nothing;
}

/* The best place on the picture for the name of a net: its longest track, or
 * else its largest pad or via, or else a corner of a zone. shown is true when
 * the net has an object on the picture. */
static Anchor net_anchor(const Names *names, const CpBoardNet *net, bool *shown)
{
    Anchor track = {{0, 0, 0, 0}, 0};
    Anchor other = track;
    *shown = false;
    for (uint32_t i = 0U; i < net->item_count; ++i) {
        CpBoardRef ref = names->index->net_items[net->first_item + i];
        Anchor next = item_anchor(names, ref);
        Anchor *best = ref.kind == CP_BOARD_KIND_TRACK ? &track : &other;
        *shown = (bool)(*shown || cp_view_shows(&names->view->scene, names->index, ref));
        if (next.length > best->length
            || (is_empty(best->target) && !is_empty(next.target))) {
            *best = next;
        }
    }
    return track.length >= NET_PIXELS || track.length >= other.length ? track : other;
}

/* Name each net one time. A net with one object has no connection to show, so
 * its name is only in the text, which gives the number of these nets. */
static void add_nets(Names *names, bool subject)
{
    const CpViewScene *scene = &names->view->scene;
    for (uint32_t i = 0U; i < names->index->net_count; ++i) {
        const CpBoardNet *net = &names->index->nets[i];
        bool shown = false;
        if ((scene->net == i) != subject || (net->item_count < 2U && !subject)) {
            continue;
        }
        Anchor anchor = net_anchor(names, net, &shown);
        if (!is_empty(anchor.target)
            && (subject || anchor.length >= NET_PIXELS || net->track_count + net->pad_count == 0U)) {
            CpViewLabelRequest request = {CP_VIEW_LABEL_NET,
                                          subject ? CP_VIEW_PLACE_FAR : CP_VIEW_PLACE_NEAR,
                                          anchor.target, NULL, 0U, 0U};
            add_label(names, &request, net->name);
        } else if (shown) {
            cp_view_labels_miss(&names->view->labels, CP_VIEW_LABEL_NET);
        }
    }
}

/* Mark the places of parts, pads and vias before the first name. */
static void avoid_objects(Names *names)
{
    const CpViewScene *scene = &names->view->scene;
    for (uint32_t i = 0U; i < names->index->counts.footprints; ++i) {
        cp_view_labels_body(&names->view->labels, part_pixels(names, i), i + 1U);
    }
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

/* The name of a finding, near the first of its objects that is on the map. */
static void add_note(Names *names)
{
    const CpViewScene *scene = &names->view->scene;
    CpViewLabelRequest request = {CP_VIEW_LABEL_MARK, CP_VIEW_PLACE_FAR, {0, 0, 0, 0},
                                  scene->note, 0U, 0U};
    if (scene->note == NULL) {
        return;
    }
    request.len = text_length(scene->note, (size_t)CP_NAME_CAP);
    for (size_t i = 0U; i < scene->object_count && is_empty(request.target); ++i) {
        CpBoardFacts facts;
        if (cp_board_facts(names->index, scene->objects[i], &facts)) {
            request.target = cp_view_pixels(&scene->frame, facts.box);
        }
    }
    (void)cp_view_labels_add(&names->view->labels, &request);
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

/* The number of copper layers on the picture from a layer on. */
static uint32_t layers_from(const Names *names, uint32_t first)
{
    uint32_t count = 0U;
    for (uint32_t i = first; i < names->index->copper_count; ++i) {
        count += cp_board_layer_has(names->view->scene.copper, (CpBoardLayer)i) ? 1U : 0U;
    }
    return count;
}

/* "+3" at the end of the legend, for layers without space. */
static void draw_more_layers(CpView *view, uint32_t count, CpCanvasPoint at)
{
    char digits[NUMBER_CAP];
    CpText number;
    cp_text_init(&number, digits, sizeof digits);
    cp_text_char(&number, '+');
    cp_text_uint(&number, (unsigned long long)count);
    CpCanvasText text = {digits, number.len, at, 10 * CP_CANVAS_UNIT};
    (void)cp_canvas_text(&view->canvas, &text, 0);
    cp_canvas_paint(&view->canvas, colour_text);
}

/* The colour and name of each copper layer on the picture, as far as they
 * fit, and then the number of the others. The text has all of them. */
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
        uint32_t rest = layers_from(names, i + 1U);
        if (x + width + (rest > 0U ? MORE_WIDTH : 0) > frame->width) {
            draw_more_layers(view, rest + 1U, pixel_point(x, y + 1));
            return;
        }
        (void)cp_canvas_box(&view->canvas, pixel_point(x, y),
                            pixel_point(x + SWATCH, y + SWATCH));
        cp_canvas_paint(&view->canvas, cp_view_layer_colour(names->index, layer));
        (void)cp_canvas_text(&view->canvas, &text, 0);
        cp_canvas_paint(&view->canvas, colour_text);
        x += width + LEGEND_GAP;
    }
}

void cp_view_names_draw(CpView *view, const CpBoardIndex *index)
{
    Names names = {view, index};
    cp_view_labels_start(&view->labels, view->scene.frame.map);
    draw_rulers(view);
    draw_legend(&names);
    avoid_objects(&names);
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
