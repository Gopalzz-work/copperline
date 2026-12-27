#include "view_facts.h"
#include "text.h"
#include "view_object.h"
#include "view_say.h"

/* The objects of one net on the picture. */
typedef struct {
    uint32_t pins;
    uint32_t other_pins;
    uint32_t tracks;
    uint32_t vias;
    uint32_t zones;
    uint32_t shapes;
} Counts;

static bool on_copper(const CpBoardIndex *index, CpBoardLayer layer)
{
    return (bool)((uint32_t)layer < index->copper_count);
}

static bool has_subject(const CpViewScene *scene)
{
    return (bool)(scene->crop == CP_VIEW_PART || scene->crop == CP_VIEW_NET
                  || scene->crop == CP_VIEW_OBJECTS);
}

/* True when the object was written because the user selected it. */
static bool is_selected(const CpViewScene *scene, CpBoardRef ref)
{
    for (size_t i = 0U; i < scene->object_count; ++i) {
        if (scene->objects[i].kind == ref.kind && scene->objects[i].index == ref.index) {
            return true;
        }
    }
    return false;
}

/* True for an object on the picture that belongs to the current pass. Selected
 * objects have their own lines. */
static bool in_pass(const CpViewWriter *w, CpBoardKind kind, uint32_t at)
{
    const CpBoardRef ref = {kind, at};
    bool subject = (bool)(w->scene->crop == CP_VIEW_OBJECTS
        ? is_selected(w->scene, ref) : cp_view_is_subject(w->scene, w->index, ref));
    return (bool)(subject == w->subject && cp_view_shows(w->scene, w->index, ref));
}

static uint32_t count_kind(const CpViewWriter *w, CpBoardKind kind)
{
    const CpBoardCounts *all = &w->index->counts;
    const uint32_t totals[6] = {0U, all->footprints, all->pads, all->tracks, all->vias,
                                all->zones};
    uint32_t total = (size_t)kind < 6U ? totals[(size_t)kind] : 0U;
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < total; ++i) {
        const CpBoardRef ref = {kind, i};
        count += cp_view_shows(w->scene, w->index, ref) ? 1U : 0U;
    }
    return count;
}

/* The shapes on the picture, on copper layers or on the silkscreen. */
static uint32_t count_shapes(const CpViewWriter *w, bool copper)
{
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < w->index->counts.shapes; ++i) {
        const CpBoardRef ref = {CP_BOARD_KIND_SHAPE, i};
        CpBoardLayer layer = w->index->shapes[i].layer;
        bool wanted = copper ? on_copper(w->index, layer)
            : (bool)(layer == w->scene->silk);
        count += wanted && cp_view_shows(w->scene, w->index, ref) ? 1U : 0U;
    }
    return count;
}

static void write_place(CpViewWriter *w)
{
    const CpViewFrame *frame = &w->scene->frame;
    int64_t pixel = cp_view_pixel_pm(frame);
    cp_say(w, "Picture: ");
    cp_text_uint(&w->line, (unsigned long long)frame->width);
    cp_say(w, " x ");
    cp_text_uint(&w->line, (unsigned long long)frame->height);
    cp_say(w, " pixels. Board area: x ");
    cp_say_mm(w, frame->area.left);
    cp_say(w, " to ");
    cp_say_mm(w, frame->area.right);
    cp_say(w, " mm, y ");
    cp_say_mm(w, frame->area.top);
    cp_say(w, " to ");
    cp_say_mm(w, frame->area.bottom);
    cp_say(w, " mm. y goes down.");
    cp_say_end(w);
    cp_say(w, "Position of a pixel: x = ");
    cp_say_mm(w, frame->area.left);
    cp_say(w, " + (px - ");
    cp_text_uint(&w->line, (unsigned long long)frame->map.left);
    cp_say(w, ") * ");
    cp_say_mm(w, (pixel + 500) / 1000);
    cp_say(w, " mm, y = ");
    cp_say_mm(w, frame->area.top);
    cp_say(w, " + py * ");
    cp_say_mm(w, (pixel + 500) / 1000);
    cp_say(w, " mm.");
    cp_say_end(w);
}

static void write_layers(CpViewWriter *w)
{
    cp_say(w, w->scene->bottom_first
        ? "Bottom side over the other layers, seen through the board from the top. Nothing is mirrored."
        : "Seen from the top.");
    cp_say(w, " Copper layers: ");
    cp_say_layers(w, w->scene->copper);
    cp_say(w, ".");
    cp_say_end(w);
}

static void write_subject(CpViewWriter *w)
{
    const CpViewScene *scene = w->scene;
    if (scene->part != CP_BOARD_NONE) {
        cp_say(w, "Subject: part ");
        cp_say_text(w, w->index->footprints[scene->part].reference);
    } else if (scene->net != CP_BOARD_NONE) {
        cp_say(w, "Subject: net ");
        cp_say_text(w, w->index->nets[scene->net].name);
        cp_say(w, ". Other objects are dim");
    } else if (scene->object_count > 0U) {
        cp_say(w, "Subject: ");
        cp_say_clean(w, scene->note != NULL ? scene->note : "selected objects");
        cp_say(w, ". Other objects are dim");
    } else {
        return;
    }
    cp_say(w, ".");
    cp_say_end(w);
}

/* The nets on the picture that have only one object. They have no name there. */
static uint32_t count_single_nets(const CpViewWriter *w)
{
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < w->index->net_count; ++i) {
        const CpBoardNet *net = &w->index->nets[i];
        count += net->item_count == 1U && i != w->scene->net
            && cp_view_shows(w->scene, w->index, w->index->net_items[net->first_item]) ? 1U : 0U;
    }
    return count;
}

static void write_label_counts(CpViewWriter *w)
{
    static const char *const names[CP_VIEW_LABEL_KINDS] = {"part", "pin", "net", "note"};
    const CpViewLabels *labels = &w->view->labels;
    size_t missing = 0U;
    uint32_t single = count_single_nets(w);
    cp_say(w, "Names on the picture: ");
    for (size_t i = 0U; i < 3U; ++i) {
        cp_say(w, i > 0U ? ", " : "");
        cp_say_count(w, labels->drawn[i], names[i]);
    }
    cp_say(w, ".");
    for (size_t i = 0U; i < (size_t)CP_VIEW_LABEL_KINDS; ++i) {
        if (labels->missing[i] > 0U) {
            cp_say(w, missing == 0U ? " Without a name: " : ", ");
            cp_say_count(w, labels->missing[i], names[i]);
            missing += labels->missing[i];
        }
    }
    cp_say(w, missing > 0U ? ". A smaller area has space for more names." : "");
    if (single > 0U) {
        cp_say(w, " Only in the text: ");
        cp_say_count(w, single, "net");
        cp_say(w, " with one object.");
    }
    cp_say_end(w);
}

static void write_totals(CpViewWriter *w)
{
    uint32_t silk = count_shapes(w, false);
    cp_say(w, "In the area: ");
    cp_say_count(w, count_kind(w, CP_BOARD_KIND_FOOTPRINT), "part");
    cp_say(w, ", ");
    cp_say_count(w, count_kind(w, CP_BOARD_KIND_PAD), "pin");
    cp_say(w, ", ");
    cp_say_count(w, count_kind(w, CP_BOARD_KIND_TRACK), "track");
    cp_say(w, ", ");
    cp_say_count(w, count_kind(w, CP_BOARD_KIND_VIA), "via");
    cp_say(w, ", ");
    cp_say_count(w, count_kind(w, CP_BOARD_KIND_ZONE), "zone");
    cp_say(w, ", ");
    cp_say_count(w, count_shapes(w, true), "copper shape");
    cp_say(w, ".");
    if (silk > 0U) {
        cp_say(w, " Only on the picture: ");
        cp_say_count(w, silk, "silkscreen shape");
        cp_say(w, ".");
    }
    cp_say_end(w);
}

/* What the board has but the picture cannot show. */
static void write_missing(CpViewWriter *w)
{
    uint32_t unmeasured = cp_board_unmeasured(w->index, w->scene->copper);
    if (unmeasured > 0U) {
        cp_say(w, "Not or not completely on the picture: ");
        cp_say_count(w, unmeasured, "object");
        cp_say(w, " of the board on these copper layers (text, hatch, counterbore or other).");
        cp_say_end(w);
    }
    if (w->index->missing_layers > 0U) {
        cp_say(w, "Not on the picture: objects with ");
        cp_say_count(w, w->index->missing_layers, "reference");
        cp_say(w, " to layers that the board does not define.");
        cp_say_end(w);
    }
}

/* A part that has only texts has no box. Its position decides where it is. */
static bool is_part_in_area(const CpViewWriter *w, uint32_t at)
{
    const CpBoardRef ref = {CP_BOARD_KIND_FOOTPRINT, at};
    CpBoardPoint position = w->index->footprints[at].position;
    const CpBoardBox place = {position, position};
    CpBoardFacts facts;
    bool has_box = (bool)(cp_board_facts(w->index, ref, &facts)
                          && facts.box.min.x <= facts.box.max.x);
    return cp_view_touches(&w->scene->frame, has_box ? facts.box : place);
}

/* The parts that are not on the picture: those in the area have nothing to
 * draw. Those outside have a line only for the complete board, because there
 * the user did not select the area. */
static void write_hidden_parts(CpViewWriter *w, bool in_area)
{
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < w->index->counts.footprints; ++i) {
        const CpBoardFootprint *part = &w->index->footprints[i];
        const CpBoardRef ref = {CP_BOARD_KIND_FOOTPRINT, i};
        if (cp_view_shows(w->scene, w->index, ref) || is_part_in_area(w, i) != in_area) {
            continue;
        }
        if (count == 0U) {
            cp_say(w, in_area ? "Parts with nothing to draw:" : "Parts outside this area:");
        }
        (void)cp_say_wrap(w, in_area ? "More parts with nothing to draw:"
            : "More parts outside this area:");
        cp_say(w, " ");
        cp_say_text(w, part->reference);
        cp_say(w, " ");
        cp_say_point(w, part->position);
        count++;
    }
    if (count > 0U) {
        cp_say_end(w);
    }
}

/* The copper objects of one kind that are outside the area. */
static uint32_t count_outside(const CpViewWriter *w, CpBoardKind kind)
{
    const CpBoardCounts *all = &w->index->counts;
    uint32_t total = kind == CP_BOARD_KIND_TRACK ? all->tracks : kind == CP_BOARD_KIND_VIA
        ? all->vias : kind == CP_BOARD_KIND_ZONE ? all->zones : all->shapes;
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < total; ++i) {
        const CpBoardRef ref = {kind, i};
        CpBoardFacts facts;
        count += cp_board_facts(w->index, ref, &facts)
            && cp_board_layer_overlap(facts.layers, w->scene->copper)
            && !cp_view_touches(&w->scene->frame, facts.box) ? 1U : 0U;
    }
    return count;
}

/* A picture of the complete board shows the area of its outline. Name what is
 * not in this area, for example parts without a place. */
static void write_outside(CpViewWriter *w)
{
    static const char *const names[4] = {"track", "via", "zone", "copper shape"};
    const uint32_t counts[4] = {
        count_outside(w, CP_BOARD_KIND_TRACK), count_outside(w, CP_BOARD_KIND_VIA),
        count_outside(w, CP_BOARD_KIND_ZONE), count_outside(w, CP_BOARD_KIND_SHAPE)
    };
    bool any = false;
    write_hidden_parts(w, false);
    for (size_t i = 0U; i < 4U; ++i) {
        if (counts[i] > 0U) {
            cp_say(w, any ? ", " : "Also outside this area: ");
            cp_say_count(w, counts[i], names[i]);
            any = true;
        }
    }
    if (any) {
        cp_say(w, ".");
        cp_say_end(w);
    }
}

/* The box around the middle of the line of a shape, because this is the edge of
 * the board. The index added half of the width, rounded up. Return false for a
 * shape without points, which has no box. */
static bool edge_box(const CpBoardShape *shape, CpBoardBox *box)
{
    int64_t half = shape->width > 0 ? ((int64_t)shape->width + 1) / 2 : 0;
    if (shape->box.min.x > shape->box.max.x || shape->box.min.y > shape->box.max.y) {
        return false;
    }
    box->min.x = (int32_t)((int64_t)shape->box.min.x + half);
    box->min.y = (int32_t)((int64_t)shape->box.min.y + half);
    box->max.x = (int32_t)((int64_t)shape->box.max.x - half);
    box->max.y = (int32_t)((int64_t)shape->box.max.y - half);
    return true;
}

static void add_box(CpBoardBox *sum, CpBoardBox box)
{
    sum->min.x = box.min.x < sum->min.x ? box.min.x : sum->min.x;
    sum->min.y = box.min.y < sum->min.y ? box.min.y : sum->min.y;
    sum->max.x = box.max.x > sum->max.x ? box.max.x : sum->max.x;
    sum->max.y = box.max.y > sum->max.y ? box.max.y : sum->max.y;
}

/* The outline of the board. A crop has only the pieces near its area and the box
 * of the complete outline. A shape without points is only in the text of the
 * complete board. */
static void write_edge(CpViewWriter *w)
{
    CpBoardBox box = {{INT32_MAX, INT32_MAX}, {INT32_MIN, INT32_MIN}};
    uint32_t count = 0U;
    uint32_t all = 0U;
    for (uint32_t i = 0U; i < w->index->counts.shapes; ++i) {
        const CpBoardShape *shape = &w->index->shapes[i];
        CpBoardBox place;
        if (shape->layer != w->scene->edge || shape->layer == CP_BOARD_NO_LAYER) {
            continue;
        }
        if (edge_box(shape, &place)) {
            add_box(&box, place);
            all++;
        }
        if (w->scene->crop != CP_VIEW_BOARD && !cp_view_touches(&w->scene->frame, shape->box)) {
            continue;
        }
        cp_say(w, count == 0U ? "Board outline: " : "");
        if (!cp_say_wrap(w, "More of the board outline: ")) {
            cp_say(w, count > 0U ? "; " : "");
        }
        cp_view_say_form(w, shape);
        count++;
    }
    if (all == 0U && count == 0U) {
        cp_say(w, "The board has no outline on Edge.Cuts.");
    } else if (count < all) {
        cp_say(w, count == 0U ? "Board outline: not in this area. Box around the outline: "
            : "; other pieces are not in this area. Box around the outline: ");
        cp_say_box(w, box);
    }
    cp_say_end(w);
}

/* A part can reach into the area without a pin there, or be on a side that the
 * picture does not show. One list is sufficient for these parts. */
static bool is_without_pin(const CpViewWriter *w, uint32_t at)
{
    return (bool)(!w->subject && cp_view_count_pins(w, at, true) == 0U
                  && cp_view_count_pins(w, at, false) > 0U);
}

static void write_parts_without_pins(CpViewWriter *w)
{
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < w->index->counts.footprints; ++i) {
        const CpBoardFootprint *part = &w->index->footprints[i];
        if (!in_pass(w, CP_BOARD_KIND_FOOTPRINT, i) || !is_without_pin(w, i)) {
            continue;
        }
        cp_say(w, count == 0U ? "Parts without a pin in this area and on these layers: " : "");
        if (!cp_say_wrap(w, "More parts without a pin: ")) {
            cp_say(w, count > 0U ? "; " : "");
        }
        cp_say_text(w, part->reference);
        cp_say(w, part->bottom ? " bottom" : " top");
        count++;
    }
    if (count > 0U) {
        cp_say_end(w);
    }
}

static void write_parts(CpViewWriter *w)
{
    bool pads = (bool)(w->scene->crop == CP_VIEW_AREA || w->subject);
    for (uint32_t i = 0U; i < w->index->counts.footprints; ++i) {
        if (in_pass(w, CP_BOARD_KIND_FOOTPRINT, i) && !is_without_pin(w, i)) {
            cp_view_say_part(w, i, pads);
        }
    }
    write_parts_without_pins(w);
}

static Counts count_net(const CpViewWriter *w, const CpBoardNet *net)
{
    static const Counts none = {0};
    Counts counts = none;
    for (uint32_t i = 0U; i < net->item_count; ++i) {
        CpBoardRef ref = w->index->net_items[net->first_item + i];
        uint32_t one = cp_view_shows(w->scene, w->index, ref) ? 1U : 0U;
        if (ref.kind == CP_BOARD_KIND_PAD) {
            counts.pins += one;
            counts.other_pins += 1U - one;
        }
        counts.tracks += ref.kind == CP_BOARD_KIND_TRACK ? one : 0U;
        counts.vias += ref.kind == CP_BOARD_KIND_VIA ? one : 0U;
        counts.zones += ref.kind == CP_BOARD_KIND_ZONE ? one : 0U;
        counts.shapes += ref.kind == CP_BOARD_KIND_SHAPE ? one : 0U;
    }
    return counts;
}

/* All pins of the net that is the subject, also those that are not on the
 * picture. */
static void write_net_pins(CpViewWriter *w, const CpBoardNet *net)
{
    cp_say(w, "All pins of this net:");
    for (uint32_t i = 0U; i < net->pad_count && i < net->item_count; ++i) {
        CpBoardRef ref = w->index->net_items[net->first_item + i];
        const CpBoardPad *pad = &w->index->pads[ref.index];
        if (ref.kind != CP_BOARD_KIND_PAD) {
            continue;
        }
        (void)cp_say_wrap(w, "More pins of this net:");
        cp_say(w, " ");
        if (pad->footprint != CP_BOARD_NONE) {
            cp_say_text(w, w->index->footprints[pad->footprint].reference);
        }
        cp_say(w, ".");
        cp_say_text(w, pad->number);
    }
    cp_say(w, net->pad_count == 0U ? " none" : "");
    cp_say_end(w);
}

static void write_net(CpViewWriter *w, const CpBoardNet *net, const Counts *counts)
{
    cp_say(w, "Net ");
    cp_say_text(w, net->name);
    cp_say(w, ": ");
    cp_say_count(w, counts->pins, "pin");
    cp_say(w, ", ");
    cp_say_count(w, counts->tracks, "track");
    cp_say(w, ", ");
    cp_say_count(w, counts->vias, "via");
    cp_say(w, ", ");
    cp_say_count(w, counts->zones, "zone");
    if (counts->shapes > 0U) {
        cp_say(w, ", ");
        cp_say_count(w, counts->shapes, "copper shape");
    }
    cp_say(w, " on the picture; ");
    cp_say_count(w, counts->other_pins, "other pin");
    cp_say(w, ".");
    cp_say_end(w);
}

/* The net that is the subject always has a line, also when the picture has
 * none of its objects. */
static void write_nets(CpViewWriter *w)
{
    for (uint32_t i = 0U; i < w->index->net_count; ++i) {
        const CpBoardNet *net = &w->index->nets[i];
        if ((w->scene->net == i) != w->subject) {
            continue;
        }
        Counts counts = count_net(w, net);
        if (w->subject || counts.pins + counts.tracks + counts.vias + counts.zones
                              + counts.shapes > 0U) {
            write_net(w, net, &counts);
        }
        if (w->subject) {
            write_net_pins(w, net);
        }
    }
}

static void write_routes(CpViewWriter *w)
{
    for (uint32_t i = 0U; i < w->index->counts.tracks; ++i) {
        if (in_pass(w, CP_BOARD_KIND_TRACK, i)) {
            cp_view_say_track(w, i);
        }
    }
    for (uint32_t i = 0U; i < w->index->counts.vias; ++i) {
        if (in_pass(w, CP_BOARD_KIND_VIA, i)) {
            cp_view_say_via(w, i);
        }
    }
}

static void write_areas(CpViewWriter *w)
{
    for (uint32_t i = 0U; i < w->index->counts.zones; ++i) {
        if (in_pass(w, CP_BOARD_KIND_ZONE, i)) {
            cp_view_say_zone(w, i);
            cp_view_say_cover(w, i);
        }
    }
    for (uint32_t i = 0U; i < w->index->counts.shapes; ++i) {
        if (on_copper(w->index, w->index->shapes[i].layer)
            && in_pass(w, CP_BOARD_KIND_SHAPE, i)) {
            cp_view_say_shape(w, i);
        }
    }
}

/* Texts on the shown copper and silkscreen layers. A reference is not here,
 * because it is the name of its part. */
static void write_texts(CpViewWriter *w)
{
    for (uint32_t i = 0U; i < w->index->counts.labels; ++i) {
        const CpBoardLabel *label = &w->index->labels[i];
        const CpBoardRef ref = {CP_BOARD_KIND_LABEL, i};
        const CpBoardBox box = {label->position, label->position};
        bool layer = (bool)(label->layer != CP_BOARD_NO_LAYER
                            && (label->layer == w->scene->silk
                                || cp_board_layer_has(w->scene->copper, label->layer)));
        if (!label->hidden && layer && cp_view_touches(&w->scene->frame, box)
            && !cp_board_text_is(w->index, label->name, "Reference")
            && !is_selected(w->scene, ref)) {
            cp_view_say_label(w, i);
        }
    }
}

static void write_pass(CpViewWriter *w)
{
    write_parts(w);
    write_nets(w);
    write_routes(w);
    write_areas(w);
}

bool cp_view_facts_write(CpViewFacts *facts, const CpView *view,
                         const CpBoardIndex *index, size_t first, CpError *error)
{
    CpViewWriter w = {facts, view, &view->scene, index, {NULL, 0U, 0U, false}, {0}, true,
                      view->canvas.work};
    facts->first = first > 0U ? first : 1U;
    facts->next = 0U;
    facts->total = 0U;
    facts->len = 0U;
    facts->weight = 0U;
    facts->work = 0U;
    if (facts->room == 0U) {
        facts->room = (size_t)CP_VIEW_PAGE_BYTES;
    }
    facts->text[0] = '\0';
    cp_text_init(&w.line, w.buffer, sizeof w.buffer);
    write_place(&w);
    write_layers(&w);
    write_subject(&w);
    write_label_counts(&w);
    write_totals(&w);
    write_missing(&w);
    write_edge(&w);
    if (view->scene.crop == CP_VIEW_BOARD) {
        write_outside(&w);
    }
    write_hidden_parts(&w, true);
    for (size_t i = 0U; i < view->scene.object_count; ++i) {
        cp_view_say_object(&w, view->scene.objects[i]);
    }
    if (view->scene.crop != CP_VIEW_OBJECTS) {
        write_pass(&w);
    }
    if (has_subject(&view->scene)) {
        cp_say(&w, "Other objects on the picture:");
        cp_say_end(&w);
    }
    w.subject = false;
    write_pass(&w);
    write_texts(&w);
    facts->work = w.work;
    return cp_view_work_fits(w.work, error);
}
