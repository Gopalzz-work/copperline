#include "view_facts.h"
#include "text.h"
#include "view_text.h"

enum {
    /* Start a new line for the next pin after this length. */
    WRAP_BYTES = 160,
    MM_DECIMALS = 6
};

/* The page and the current line. subject selects the objects of a pass. */
typedef struct {
    CpViewFacts *facts;
    const CpView *view;
    const CpViewScene *scene;
    const CpBoardIndex *index;
    CpText line;
    char buffer[CP_VIEW_LINE_CAP];
    bool subject;
} Writer;

/* The objects of one net in the area. */
typedef struct {
    uint32_t pins;
    uint32_t tracks;
    uint32_t vias;
    uint32_t zones;
} Counts;

static void say(Writer *w, const char *text)
{
    cp_text_add(&w->line, text);
}

static void say_count(Writer *w, uint64_t count, const char *one)
{
    cp_text_uint(&w->line, (unsigned long long)count);
    say(w, " ");
    say(w, one);
    say(w, count == 1U ? "" : "s");
}

/* Write a length in millimetres with all its decimals and no zeros at the
 * end. */
static void say_mm(Writer *w, int64_t nm)
{
    uint64_t value = nm < 0 ? (uint64_t)(-nm) : (uint64_t)nm;
    uint64_t rest = value % 1000000U;
    say(w, nm < 0 ? "-" : "");
    cp_text_uint(&w->line, (unsigned long long)(value / 1000000U));
    if (rest > 0U) {
        cp_text_char(&w->line, '.');
    }
    uint64_t unit = 100000U;
    for (unsigned int i = 0U; i < (unsigned int)MM_DECIMALS && rest > 0U; ++i) {
        cp_text_char(&w->line, (char)('0' + (int)(rest / unit)));
        rest %= unit;
        unit /= 10U;
    }
}

static void say_point(Writer *w, CpBoardPoint point)
{
    say(w, "(");
    say_mm(w, point.x);
    say(w, ", ");
    say_mm(w, point.y);
    say(w, ")");
}

static void say_box(Writer *w, CpBoardBox box)
{
    say_point(w, box.min);
    say(w, " to ");
    say_point(w, box.max);
}

/* Write a text of the board. A control character becomes a space, so that a
 * name cannot start a new line. */
static void say_text(Writer *w, CpBoardText text)
{
    char name[CP_VIEW_NAME_CAP];
    bool complete = cp_board_text_copy(w->index, text, name, sizeof name);
    if (!complete) {
        (void)cp_canvas_text_trim(name, sizeof name - 1U);
    }
    for (size_t i = 0U; i < sizeof name && name[i] != '\0'; ++i) {
        if ((unsigned char)name[i] < 32U || (unsigned char)name[i] == 127U) {
            name[i] = ' ';
        }
    }
    say(w, name);
    say(w, complete ? "" : "...");
}

static void say_net(Writer *w, uint32_t net)
{
    if (net == CP_BOARD_NONE) {
        say(w, "no net");
    } else {
        say_text(w, w->index->nets[net].name);
    }
}

/* Write the shown copper layers of a set. */
static void say_layers(Writer *w, CpBoardLayerSet layers)
{
    bool first = true;
    for (uint32_t i = 0U; i < w->index->copper_count; ++i) {
        if (cp_board_layer_has(layers, (CpBoardLayer)i)) {
            say(w, first ? "" : ", ");
            say_text(w, w->index->layers[i].name);
            first = false;
        }
    }
    say(w, first ? "no copper layer" : "");
}

/* Add a complete line to the page, or remember that the next page starts with
 * it. */
static void add_line(CpViewFacts *facts, const char *line, size_t len)
{
    if (facts->len + len > (size_t)CP_VIEW_PAGE_BYTES) {
        facts->next = facts->total;
        return;
    }
    for (size_t i = 0U; i < len; ++i) {
        facts->text[facts->len + i] = line[i];
    }
    facts->len += len;
    facts->text[facts->len] = '\0';
}

/* Finish the line. A line with too many letters loses its last ones. */
static void end_line(Writer *w)
{
    static const char cut[] = "...\n";
    say(w, "\n");
    if (w->line.failed) {
        w->line.failed = false;
        w->line.len = cp_canvas_text_trim(w->buffer, sizeof w->buffer - sizeof cut);
        say(w, cut);
    }
    w->facts->total++;
    if (w->facts->total >= w->facts->first && w->facts->next == 0U) {
        add_line(w->facts, w->buffer, w->line.len);
    }
    cp_text_init(&w->line, w->buffer, sizeof w->buffer);
}

/* True for an object in the area that belongs to the current pass. */
static bool shown(const Writer *w, CpBoardKind kind, uint32_t at)
{
    const CpBoardRef ref = {kind, at};
    CpBoardFacts facts;
    return (bool)(cp_board_facts(w->index, ref, &facts)
                  && cp_view_touches(&w->scene->frame, facts.box)
                  && (kind == CP_BOARD_KIND_FOOTPRINT
                      || cp_board_layer_overlap(facts.layers, w->scene->copper))
                  && cp_view_is_subject(w->scene, w->index, ref) == w->subject);
}

static uint32_t count_kind(Writer *w, CpBoardKind kind)
{
    const CpBoardCounts *all = &w->index->counts;
    const uint32_t totals[6] = {0U, all->footprints, all->pads, all->tracks, all->vias,
                                all->zones};
    uint32_t total = (size_t)kind < 6U ? totals[(size_t)kind] : 0U;
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < total; ++i) {
        w->subject = false;
        bool other = shown(w, kind, i);
        w->subject = true;
        count += other || shown(w, kind, i) ? 1U : 0U;
    }
    return count;
}

static void write_place(Writer *w)
{
    const CpViewFrame *frame = &w->scene->frame;
    int64_t pixel = cp_view_pixel_pm(frame);
    say(w, "Picture: ");
    cp_text_uint(&w->line, (unsigned long long)frame->width);
    say(w, " x ");
    cp_text_uint(&w->line, (unsigned long long)frame->height);
    say(w, " pixels. Board area: x ");
    say_mm(w, frame->area.left);
    say(w, " to ");
    say_mm(w, frame->area.right);
    say(w, " mm, y ");
    say_mm(w, frame->area.top);
    say(w, " to ");
    say_mm(w, frame->area.bottom);
    say(w, " mm. y goes down.");
    end_line(w);
    say(w, "Position of a pixel: x = ");
    say_mm(w, frame->area.left);
    say(w, " + (px - ");
    cp_text_uint(&w->line, (unsigned long long)frame->map.left);
    say(w, ") * ");
    say_mm(w, (pixel + 500) / 1000);
    say(w, " mm, y = ");
    say_mm(w, frame->area.top);
    say(w, " + py * ");
    say_mm(w, (pixel + 500) / 1000);
    say(w, " mm.");
    end_line(w);
}

static void write_layers(Writer *w)
{
    say(w, w->scene->bottom_first
        ? "Bottom side over the other layers, seen through the board from the top. Nothing is mirrored."
        : "Seen from the top.");
    say(w, " Copper layers: ");
    say_layers(w, w->scene->copper);
    say(w, ".");
    end_line(w);
}

static void write_subject(Writer *w)
{
    const CpViewScene *scene = w->scene;
    if (scene->part != CP_BOARD_NONE) {
        say(w, "Subject: part ");
        say_text(w, w->index->footprints[scene->part].reference);
    } else if (scene->net != CP_BOARD_NONE) {
        say(w, "Subject: net ");
        say_text(w, w->index->nets[scene->net].name);
        say(w, ". Other objects are dim");
    } else if (scene->object_count > 0U) {
        say(w, "Subject: ");
        say(w, scene->note != NULL ? scene->note : "selected objects");
        say(w, ". Other objects are dim");
    } else {
        return;
    }
    say(w, ".");
    end_line(w);
}

static void write_label_counts(Writer *w)
{
    static const char *const names[CP_VIEW_LABEL_KINDS] = {"part", "pin", "net", "finding"};
    const CpViewLabels *labels = &w->view->labels;
    size_t missing = 0U;
    say(w, "Names on the picture: ");
    for (size_t i = 0U; i < 3U; ++i) {
        say(w, i > 0U ? ", " : "");
        say_count(w, labels->drawn[i], names[i]);
    }
    say(w, ".");
    for (size_t i = 0U; i < (size_t)CP_VIEW_LABEL_KINDS; ++i) {
        if (labels->missing[i] > 0U) {
            say(w, missing == 0U ? " No space for: " : ", ");
            say_count(w, labels->missing[i], names[i]);
            missing += labels->missing[i];
        }
    }
    say(w, missing > 0U ? ". Select a smaller area to see them." : "");
    end_line(w);
}

static void write_totals(Writer *w)
{
    say(w, "In the area: ");
    say_count(w, count_kind(w, CP_BOARD_KIND_FOOTPRINT), "part");
    say(w, ", ");
    say_count(w, count_kind(w, CP_BOARD_KIND_PAD), "pin");
    say(w, ", ");
    say_count(w, count_kind(w, CP_BOARD_KIND_TRACK), "track");
    say(w, ", ");
    say_count(w, count_kind(w, CP_BOARD_KIND_VIA), "via");
    say(w, ", ");
    say_count(w, count_kind(w, CP_BOARD_KIND_ZONE), "zone");
    say(w, ".");
    end_line(w);
    if (w->index->unmeasured_copper > 0U) {
        say(w, "Not on the picture: ");
        say_count(w, w->index->unmeasured_copper, "text or other object");
        say(w, " on a copper layer of the board.");
        end_line(w);
    }
}

static void say_angle(Writer *w, double angle)
{
    int64_t thousandths = (int64_t)((angle * 1000.0) + 0.5);
    say(w, ", angle ");
    say_mm(w, thousandths * 1000);
}

static void say_pad(Writer *w, const CpBoardPad *pad)
{
    say(w, " ");
    if (pad->number.len > 0U) {
        say_text(w, pad->number);
    } else {
        say(w, "(no number)");
    }
    say(w, " ");
    say_net(w, pad->net);
    say(w, " ");
    say_point(w, pad->position);
}

/* A part, its place and the pins in the area with their nets. */
static void write_part(Writer *w, const CpBoardFootprint *part)
{
    bool first = true;
    say(w, "Part ");
    say_text(w, part->reference);
    say(w, " ");
    say_text(w, part->value);
    say(w, part->bottom ? ": bottom, at " : ": top, at ");
    say_point(w, part->position);
    say_angle(w, part->angle);
    say(w, part->locked ? ", locked" : "");
    say(w, ", ");
    say_count(w, part->pad_count, "pin");
    say(w, ".");
    for (uint32_t i = 0U; i < part->pad_count; ++i) {
        const CpBoardPad *pad = &w->index->pads[part->first_pad + i];
        if (!cp_view_touches(&w->scene->frame, pad->box)) {
            continue;
        }
        if (w->line.len > (size_t)WRAP_BYTES) {
            end_line(w);
            say(w, "Pins of ");
            say_text(w, part->reference);
            say(w, ":");
        } else {
            say(w, first ? " Pins:" : ";");
        }
        first = false;
        say_pad(w, pad);
    }
    end_line(w);
}

static void write_parts(Writer *w)
{
    for (uint32_t i = 0U; i < w->index->counts.footprints; ++i) {
        if (shown(w, CP_BOARD_KIND_FOOTPRINT, i)) {
            write_part(w, &w->index->footprints[i]);
        }
    }
}

/* The objects of a net in the area. outside gets its other pins. */
static Counts count_net(const Writer *w, const CpBoardNet *net, uint32_t *outside)
{
    Counts counts = {0U, 0U, 0U, 0U};
    for (uint32_t i = 0U; i < net->item_count; ++i) {
        CpBoardRef ref = w->index->net_items[net->first_item + i];
        CpBoardFacts facts;
        bool inside = (bool)(cp_board_facts(w->index, ref, &facts)
                             && cp_view_touches(&w->scene->frame, facts.box)
                             && cp_board_layer_overlap(facts.layers, w->scene->copper));
        if (ref.kind == CP_BOARD_KIND_PAD) {
            counts.pins += inside ? 1U : 0U;
            *outside += inside ? 0U : 1U;
        } else if (inside) {
            counts.tracks += ref.kind == CP_BOARD_KIND_TRACK ? 1U : 0U;
            counts.vias += ref.kind == CP_BOARD_KIND_VIA ? 1U : 0U;
            counts.zones += ref.kind == CP_BOARD_KIND_ZONE ? 1U : 0U;
        }
    }
    return counts;
}

/* All pins of the net that is the subject, also outside the area. */
static void write_net_pins(Writer *w, const CpBoardNet *net)
{
    say(w, "All pins of this net:");
    for (uint32_t i = 0U; i < net->pad_count && i < net->item_count; ++i) {
        CpBoardRef ref = w->index->net_items[net->first_item + i];
        const CpBoardPad *pad = &w->index->pads[ref.index];
        if (ref.kind != CP_BOARD_KIND_PAD) {
            continue;
        }
        if (w->line.len > (size_t)WRAP_BYTES) {
            end_line(w);
            say(w, "More pins of this net:");
        }
        say(w, " ");
        if (pad->footprint != CP_BOARD_NONE) {
            say_text(w, w->index->footprints[pad->footprint].reference);
        }
        say(w, ".");
        say_text(w, pad->number);
    }
    end_line(w);
}

static void write_nets(Writer *w)
{
    for (uint32_t i = 0U; i < w->index->net_count; ++i) {
        const CpBoardNet *net = &w->index->nets[i];
        uint32_t outside = 0U;
        if ((w->scene->net == i) != w->subject) {
            continue;
        }
        Counts counts = count_net(w, net, &outside);
        if (counts.pins + counts.tracks + counts.vias + counts.zones == 0U) {
            continue;
        }
        say(w, "Net ");
        say_text(w, net->name);
        say(w, ": ");
        say_count(w, counts.pins, "pin");
        say(w, ", ");
        say_count(w, counts.tracks, "track");
        say(w, ", ");
        say_count(w, counts.vias, "via");
        say(w, ", ");
        say_count(w, counts.zones, "zone");
        say(w, " in the area; ");
        say_count(w, outside, "pin");
        say(w, " outside.");
        end_line(w);
        if (w->subject) {
            write_net_pins(w, net);
        }
    }
}

static void write_tracks(Writer *w)
{
    for (uint32_t i = 0U; i < w->index->counts.tracks; ++i) {
        const CpBoardSegment *track = &w->index->tracks[i];
        if (!shown(w, CP_BOARD_KIND_TRACK, i)) {
            continue;
        }
        say(w, "Track ");
        say_net(w, track->net);
        say(w, " ");
        say_text(w, w->index->layers[track->layer].name);
        say(w, " width ");
        say_mm(w, track->width);
        say(w, ": ");
        say_point(w, track->start);
        say(w, track->arc ? " by " : "");
        if (track->arc) {
            say_point(w, track->mid);
        }
        say(w, " to ");
        say_point(w, track->end);
        end_line(w);
    }
}

static void write_vias(Writer *w)
{
    for (uint32_t i = 0U; i < w->index->counts.vias; ++i) {
        const CpBoardVia *via = &w->index->vias[i];
        if (!shown(w, CP_BOARD_KIND_VIA, i)) {
            continue;
        }
        say(w, "Via ");
        say_net(w, via->net);
        say(w, " at ");
        say_point(w, via->position);
        say(w, " size ");
        say_mm(w, via->size);
        say(w, " hole ");
        say_mm(w, via->drill);
        if ((uint32_t)via->top < w->index->copper_count
            && (uint32_t)via->bottom < w->index->copper_count) {
            say(w, " ");
            say_text(w, w->index->layers[via->top].name);
            say(w, " to ");
            say_text(w, w->index->layers[via->bottom].name);
        }
        end_line(w);
    }
}

static void say_keepout(Writer *w, uint32_t keepout)
{
    static const char *const names[5] = {
        " tracks", " vias", " pads", " copper", " footprints"
    };
    say(w, "; not allowed:");
    for (uint32_t i = 0U; i < 5U; ++i) {
        say(w, (keepout & (1U << i)) != 0U ? names[i] : "");
    }
    say(w, keepout == 0U ? " nothing" : "");
}

static void write_zones(Writer *w)
{
    for (uint32_t i = 0U; i < w->index->counts.zones; ++i) {
        const CpBoardZone *zone = &w->index->zones[i];
        if (!shown(w, CP_BOARD_KIND_ZONE, i)) {
            continue;
        }
        say(w, zone->rule_area ? "Rule area " : "Zone ");
        if (zone->rule_area) {
            say_text(w, zone->name);
        } else {
            say_net(w, zone->net);
        }
        say(w, " on ");
        say_layers(w, zone->layers);
        say(w, ", box ");
        say_box(w, zone->box);
        if (zone->rule_area) {
            say_keepout(w, zone->keepout);
        } else {
            say(w, zone->fill_count > 0U ? ", filled" : ", not filled: only its outline is drawn");
        }
        end_line(w);
    }
}

/* Texts on the shown copper and silkscreen layers. The picture does not have
 * them. */
static void write_texts(Writer *w)
{
    for (uint32_t i = 0U; i < w->index->counts.labels; ++i) {
        const CpBoardLabel *label = &w->index->labels[i];
        const CpBoardBox box = {label->position, label->position};
        bool layer = (bool)(label->layer != CP_BOARD_NO_LAYER
                            && (label->layer == w->scene->silk
                                || cp_board_layer_has(w->scene->copper, label->layer)));
        if (label->hidden || !layer || !cp_view_touches(&w->scene->frame, box)
            || cp_board_text_is(w->index, label->name, "Reference")) {
            continue;
        }
        say(w, "Text \"");
        say_text(w, label->text);
        say(w, "\" on ");
        say_text(w, w->index->layers[label->layer].name);
        say(w, " at ");
        say_point(w, label->position);
        say(w, " (not on the picture)");
        end_line(w);
    }
}

static void write_edge(Writer *w)
{
    uint32_t count = 0U;
    CpBoardBox box = {{INT32_MAX, INT32_MAX}, {INT32_MIN, INT32_MIN}};
    for (uint32_t i = 0U; i < w->index->counts.shapes; ++i) {
        const CpBoardShape *shape = &w->index->shapes[i];
        if (shape->layer != w->scene->edge || shape->layer == CP_BOARD_NO_LAYER) {
            continue;
        }
        count++;
        box.min.x = shape->box.min.x < box.min.x ? shape->box.min.x : box.min.x;
        box.min.y = shape->box.min.y < box.min.y ? shape->box.min.y : box.min.y;
        box.max.x = shape->box.max.x > box.max.x ? shape->box.max.x : box.max.x;
        box.max.y = shape->box.max.y > box.max.y ? shape->box.max.y : box.max.y;
    }
    if (count == 0U) {
        say(w, "The board has no outline on Edge.Cuts.");
    } else {
        say(w, "Board outline: ");
        say_count(w, count, "shape");
        say(w, ", box ");
        say_box(w, box);
    }
    end_line(w);
}

void cp_view_facts_write(CpViewFacts *facts, const CpView *view,
                         const CpBoardIndex *index, size_t first)
{
    Writer w = {facts, view, &view->scene, index, {NULL, 0U, 0U, false}, {0}, true};
    facts->first = first > 0U ? first : 1U;
    facts->next = 0U;
    facts->total = 0U;
    facts->len = 0U;
    facts->text[0] = '\0';
    cp_text_init(&w.line, w.buffer, sizeof w.buffer);
    write_place(&w);
    write_layers(&w);
    write_subject(&w);
    write_label_counts(&w);
    write_totals(&w);
    write_edge(&w);
    for (unsigned int pass = 0U; pass < 2U; ++pass) {
        w.subject = (bool)(pass == 0U);
        write_parts(&w);
        write_nets(&w);
        write_tracks(&w);
        write_vias(&w);
        write_zones(&w);
    }
    write_texts(&w);
}
