#include "view_object.h"
#include "view_cover.h"
#include "view_ring.h"
#include "view_touch.h"

enum {
    /* A line with more corners says only their number. */
    MAX_CORNERS = 200,
    /* The rows and columns of the table that says where a zone has copper. */
    COVER_CELLS = 4
};

/* The points of a closed line with the starts of its arcs. */
typedef struct {
    const CpBoardPoint *points;
    const uint32_t *arcs;
    uint32_t point_count;
    uint32_t arc_count;
    CpBoardBox box;
} Corners;

static bool same_number(double left, double right)
{
    return (bool)!(left < right || left > right);
}

/* True when two outlines have the same form. A special shape is always its own
 * form, because the text gives its box. */
static bool same_outline(const CpBoardCopper *left, const CpBoardCopper *right)
{
    return (bool)(left->outline == right->outline && left->outline != CP_BOARD_OUTLINE_CUSTOM
                  && left->size.x == right->size.x && left->size.y == right->size.y
                  && left->delta.x == right->delta.x && left->delta.y == right->delta.y
                  && left->chamfer == right->chamfer
                  && same_number(left->round_ratio, right->round_ratio)
                  && same_number(left->chamfer_ratio, right->chamfer_ratio));
}

static bool same_layers(CpBoardLayerSet left, CpBoardLayerSet right)
{
    return (bool)(left.bits[0] == right.bits[0] && left.bits[1] == right.bits[1]);
}

static bool same_holes(const CpBoardPad *left, const CpBoardPad *right)
{
    return (bool)(left->drill.x == right->drill.x && left->drill.y == right->drill.y
                  && left->drill_oval == right->drill_oval && left->type == right->type
                  && same_layers(left->drills.layers, right->drills.layers)
                  && left->drills.size == right->drills.size
                  && left->drills.machined == right->drills.machined);
}

/* True when two pads have the same copper and holes. */
static bool same_pad(const CpViewWriter *w, const CpBoardPad *left, const CpBoardPad *right)
{
    if (left->copper_count != right->copper_count || !same_holes(left, right)
        || !same_layers(left->layers, right->layers)) {
        return false;
    }
    if (left->copper_count == 0U) {
        return true;
    }
    const CpBoardCopper *a = &w->index->copper[left->first_copper];
    const CpBoardCopper *b = &w->index->copper[right->first_copper];
    return (bool)(same_outline(a, b) && same_number(left->angle, right->angle));
}

static bool has_copper_layer(const CpBoardIndex *index, CpBoardLayerSet layers)
{
    for (uint32_t i = 0U; i < index->copper_count; ++i) {
        if (cp_board_layer_has(layers, (CpBoardLayer)i)) {
            return true;
        }
    }
    return false;
}

/* The drills that remove copper from a pad or via. */
static void say_drills(CpViewWriter *w, const CpBoardDrills *drills)
{
    if (drills->size > 0 && has_copper_layer(w->index, drills->layers)) {
        cp_say(w, ", back drill ");
        cp_say_mm(w, drills->size);
        cp_say(w, " on ");
        cp_say_layers(w, drills->layers);
    }
    cp_say(w, drills->machined ? ", counterbore or countersink (not on the picture)" : "");
}

static void say_hole(CpViewWriter *w, const CpBoardPad *pad)
{
    if (pad->drill.x <= 0) {
        return;
    }
    cp_say(w, ", hole ");
    cp_say_mm(w, pad->drill.x);
    if (pad->drill_oval && pad->drill.y > 0) {
        cp_say(w, " x ");
        cp_say_mm(w, pad->drill.y);
    }
    cp_say(w, pad->type == CP_BOARD_PAD_NP_THRU_HOLE ? " not plated" : "");
    say_drills(w, &pad->drills);
}

/* What makes an outline different from its size, before the rotation. */
static void say_outline_details(CpViewWriter *w, const CpBoardCopper *copper)
{
    static const char *const names[4] = {" top-left", " top-right", " bottom-left",
                                         " bottom-right"};
    bool corners = (bool)(copper->outline == CP_BOARD_OUTLINE_RECT
                          || copper->outline == CP_BOARD_OUTLINE_ROUNDRECT);
    if (copper->outline == CP_BOARD_OUTLINE_TRAPEZOID) {
        cp_say(w, ", delta ");
        cp_say_point(w, copper->delta);
    }
    if (copper->outline == CP_BOARD_OUTLINE_CUSTOM) {
        cp_say(w, ", box ");
        cp_say_box(w, copper->box);
    }
    if (copper->outline == CP_BOARD_OUTLINE_ROUNDRECT && copper->round_ratio > 0.0) {
        cp_say(w, ", corner radius ");
        cp_say_mm(w, cp_view_corner(copper, copper->round_ratio));
    }
    if (corners && copper->chamfer != 0U && copper->chamfer_ratio > 0.0) {
        cp_say(w, ", corners cut by ");
        cp_say_mm(w, cp_view_corner(copper, copper->chamfer_ratio));
        cp_say(w, ":");
        for (uint32_t i = 0U; i < 4U; ++i) {
            cp_say(w, ((copper->chamfer >> i) & 1U) != 0U ? names[i] : "");
        }
    }
}

/* The shown layers where a pad or via lost its copper, because it is not
 * connected there or because of a back drill. */
static CpBoardLayerSet missing_rings(CpViewWriter *w, CpBoardRef ref)
{
    CpBoardLayerSet missing = {{0U, 0U}};
    bool via = (bool)(ref.kind == CP_BOARD_KIND_VIA);
    CpBoardUnused unused = via ? w->index->vias[ref.index].unused : w->index->pads[ref.index].unused;
    CpBoardLayerSet layers = via ? w->index->vias[ref.index].layers : w->index->pads[ref.index].layers;
    CpBoardLayerSet drilled = via ? w->index->vias[ref.index].drills.layers
        : w->index->pads[ref.index].drills.layers;
    for (uint32_t i = 0U; i < w->index->copper_count && w->work <= CP_CANVAS_MAX_WORK; ++i) {
        CpBoardLayer layer = (CpBoardLayer)i;
        if ((unused != CP_BOARD_UNUSED_ALWAYS || cp_board_layer_has(drilled, layer))
            && cp_board_layer_has(layers, layer) && cp_board_layer_has(w->scene->copper, layer)
            && cp_view_ring(w->index, &w->view->table, ref, layer, &w->work) == NULL) {
            missing.bits[i / 64U] |= (uint64_t)1U << (i % 64U);
        }
    }
    return missing;
}

static void say_missing_rings(CpViewWriter *w, CpBoardLayerSet missing)
{
    if ((missing.bits[0] | missing.bits[1]) != 0U) {
        cp_say(w, ", no ring on ");
        cp_say_layers(w, missing);
    }
}

/* The position of a pad is the middle of its hole. Its copper can have another
 * middle. */
static void say_pad_place(CpViewWriter *w, const CpBoardPad *pad)
{
    cp_say_point(w, pad->position);
    if (pad->copper_count > 0U) {
        CpBoardPoint center = w->index->copper[pad->first_copper].center;
        if (center.x != pad->position.x || center.y != pad->position.y) {
            cp_say(w, " with copper around ");
            cp_say_point(w, center);
        }
    }
}

/* The copper and the hole of a pad. The size is before the rotation. */
static void say_pad_form(CpViewWriter *w, const CpBoardPad *pad, CpBoardLayerSet missing)
{
    static const char *const names[6] = {
        "circle ", "rectangle ", "oval ", "trapezoid ", "round rectangle ",
        "special shape around "
    };
    if (pad->copper_count > 0U) {
        const CpBoardCopper *copper = &w->index->copper[pad->first_copper];
        cp_say(w, (size_t)copper->outline < 6U ? names[(size_t)copper->outline] : "");
        cp_say_size(w, copper->size);
        say_outline_details(w, copper);
        cp_say_angle(w, pad->angle);
        cp_say(w, pad->copper_count > 1U ? ", other sizes on other layers" : "");
    } else {
        cp_say(w, "no copper");
    }
    say_hole(w, pad);
    cp_say(w, ", on ");
    cp_say_layers(w, pad->layers);
    say_missing_rings(w, missing);
}

static void say_number(CpViewWriter *w, const CpBoardPad *pad)
{
    if (pad->number.len > 0U) {
        cp_say_text(w, pad->number);
    } else {
        cp_say(w, "(no number)");
    }
}

/* The size of the pads of a part. Pads in sequence with the same form are one
 * entry. */
static void say_pad_forms(CpViewWriter *w, const CpBoardFootprint *part)
{
    const CpBoardPad *pads = w->index->pads + part->first_pad;
    CpBoardRef ref = {CP_BOARD_KIND_PAD, part->first_pad};
    CpBoardLayerSet missing = {{0U, 0U}};
    CpBoardLayerSet next_missing = part->pad_count > 0U ? missing_rings(w, ref) : missing;
    uint32_t next = 0U;
    for (uint32_t i = 0U; i < part->pad_count; i = next) {
        bool same = true;
        missing = next_missing;
        next = i;
        while (same) {
            next++;
            ref.index = part->first_pad + next;
            next_missing = next < part->pad_count ? missing_rings(w, ref) : missing;
            same = (bool)(next < part->pad_count && same_pad(w, &pads[i], &pads[next])
                          && same_layers(missing, next_missing));
        }
        if (!has_copper_layer(w->index, pads[i].layers)) {
            continue;
        }
        cp_say(w, "Pads of ");
        cp_say_text(w, part->reference);
        cp_say(w, ", ");
        say_number(w, &pads[i]);
        if (next > i + 1U) {
            cp_say(w, " to ");
            say_number(w, &pads[next - 1U]);
        }
        cp_say(w, ": ");
        say_pad_form(w, &pads[i], missing);
        cp_say_end(w);
    }
}

/* Start the next pin of a part, in a new line if this one is long. */
static void start_pin(CpViewWriter *w, const CpBoardFootprint *part, bool first)
{
    if (first) {
        cp_say(w, " Pins: ");
    } else if (cp_say_wrap(w, "Pins of ")) {
        cp_say_text(w, part->reference);
        cp_say(w, ": ");
    } else {
        cp_say(w, "; ");
    }
}

/* The pins of a part that are on the picture, with their nets. */
static uint32_t say_pins(CpViewWriter *w, const CpBoardFootprint *part)
{
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < part->pad_count; ++i) {
        const CpBoardRef ref = {CP_BOARD_KIND_PAD, part->first_pad + i};
        const CpBoardPad *pad = &w->index->pads[ref.index];
        if (!cp_view_shows(w->scene, w->index, ref)) {
            continue;
        }
        start_pin(w, part, count == 0U);
        say_number(w, pad);
        cp_say(w, " ");
        cp_say_net(w, pad->net);
        cp_say(w, " ");
        say_pad_place(w, pad);
        count++;
    }
    return count;
}

uint32_t cp_view_count_pins(const CpViewWriter *w, uint32_t part, bool shown)
{
    const CpBoardFootprint *footprint = &w->index->footprints[part];
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < footprint->pad_count; ++i) {
        const CpBoardRef ref = {CP_BOARD_KIND_PAD, footprint->first_pad + i};
        bool counts = shown ? cp_view_shows(w->scene, w->index, ref)
            : has_copper_layer(w->index, w->index->pads[ref.index].layers);
        count += counts ? 1U : 0U;
    }
    return count;
}

void cp_view_say_part(CpViewWriter *w, uint32_t at, bool pads)
{
    const CpBoardFootprint *part = &w->index->footprints[at];
    const CpBoardRef ref = {CP_BOARD_KIND_FOOTPRINT, at};
    CpBoardFacts facts;
    uint32_t pins = cp_view_count_pins(w, at, false);
    cp_say(w, "Part ");
    cp_say_text(w, part->reference);
    cp_say(w, part->value.len > 0U ? " " : "");
    cp_say_text(w, part->value);
    cp_say(w, part->bottom ? ": bottom, at " : ": top, at ");
    cp_say_point(w, part->position);
    cp_say_angle(w, part->angle);
    if (cp_board_facts(w->index, ref, &facts) && facts.box.min.x <= facts.box.max.x) {
        cp_say(w, ", box ");
        cp_say_box(w, facts.box);
    }
    cp_say(w, part->locked ? ", locked, " : ", ");
    cp_say_count(w, pins, "pin");
    cp_say(w, ".");
    cp_say(w, say_pins(w, part) == 0U && pins > 0U ? " No pin is in this area and on these layers." : "");
    cp_say_end(w);
    if (pads) {
        say_pad_forms(w, part);
    }
}

void cp_view_say_track(CpViewWriter *w, uint32_t at)
{
    const CpBoardSegment *track = &w->index->tracks[at];
    cp_say(w, "Track ");
    cp_say_net(w, track->net);
    cp_say(w, " ");
    cp_say_layer(w, track->layer);
    cp_say(w, " width ");
    cp_say_mm(w, track->width);
    cp_say(w, ": ");
    cp_say_point(w, track->start);
    if (track->arc) {
        cp_say(w, " arc by ");
        cp_say_point(w, track->mid);
    }
    cp_say(w, " to ");
    cp_say_point(w, track->end);
    cp_say_end(w);
}

void cp_view_say_via(CpViewWriter *w, uint32_t at)
{
    const CpBoardVia *via = &w->index->vias[at];
    cp_say(w, "Via ");
    cp_say_net(w, via->net);
    cp_say(w, " at ");
    cp_say_point(w, via->position);
    cp_say(w, " size ");
    cp_say_mm(w, via->size);
    cp_say(w, " hole ");
    cp_say_mm(w, via->drill);
    if (via->copper_count > 0U) {
        cp_say(w, " ");
        cp_say_layer(w, via->top);
        cp_say(w, " to ");
        cp_say_layer(w, via->bottom);
    }
    say_drills(w, &via->drills);
    /* This needs a search, so it is only done for a line that the reader gets. */
    if (cp_say_on_page(w)) {
        const CpBoardRef ref = {CP_BOARD_KIND_VIA, at};
        say_missing_rings(w, missing_rings(w, ref));
    }
    cp_say_end(w);
}

/* The corners of a closed line. An arc has its middle after the word "by". */
static void say_corners(CpViewWriter *w, const Corners *line)
{
    uint32_t arc = 0U;
    if (line->point_count > (uint32_t)MAX_CORNERS) {
        cp_say(w, "with ");
        cp_say_count(w, line->point_count, "corner");
        cp_say(w, " in the box ");
        cp_say_box(w, line->box);
        return;
    }
    cp_say(w, "with corners");
    for (uint32_t i = 0U; i < line->point_count; ++i) {
        (void)cp_say_wrap(w, "More corners:");
        bool is_arc = (bool)(arc < line->arc_count && line->arcs[arc] == i
                             && i + 2U < line->point_count);
        cp_say(w, " ");
        cp_say_point(w, line->points[i]);
        if (is_arc) {
            cp_say(w, " arc by ");
            cp_say_point(w, line->points[i + 1U]);
            cp_say(w, " to");
            arc++;
            i++;
        }
    }
}

/* True when the corners are those of the box, so that the box is enough. */
static bool is_box(const Corners *line)
{
    const CpBoardPoint *p = line->points;
    if (line->point_count != 4U || line->arc_count > 0U) {
        return false;
    }
    bool across = (bool)(p[0].y == p[1].y && p[1].x == p[2].x && p[2].y == p[3].y
                         && p[3].x == p[0].x);
    bool down = (bool)(p[0].x == p[1].x && p[1].y == p[2].y && p[2].x == p[3].x
                       && p[3].y == p[0].y);
    return (bool)(across || down);
}

static void say_closed_line(CpViewWriter *w, const Corners *line)
{
    if (is_box(line)) {
        cp_say(w, "rectangle ");
        cp_say_point(w, line->points[0]);
        cp_say(w, " to ");
        cp_say_point(w, line->points[2]);
    } else {
        say_corners(w, line);
    }
}

static void say_keepout(CpViewWriter *w, uint32_t keepout)
{
    static const char *const names[5] = {
        " tracks", " vias", " pads", " copper", " footprints"
    };
    cp_say(w, "; not allowed:");
    for (uint32_t i = 0U; i < 5U; ++i) {
        cp_say(w, (keepout & (1U << i)) != 0U ? names[i] : "");
    }
    cp_say(w, keepout == 0U ? " nothing" : "");
}

static void say_fill(CpViewWriter *w, const CpBoardZone *zone)
{
    CpBoardLayerSet unfilled = cp_view_unfilled(w->scene, w->index, zone);
    if (!cp_board_layer_overlap(zone->layers, w->scene->copper)) {
        return;
    }
    if (cp_board_layer_overlap(unfilled, w->scene->copper)) {
        cp_say(w, "; no filled copper on ");
        cp_say_layers(w, unfilled);
        cp_say(w, ", so the picture has its outline");
    } else {
        cp_say(w, "; filled");
    }
}

static void say_thousandths(CpViewWriter *w, int32_t cover)
{
    if (cover == 0) {
        cp_say(w, "less than 0.1 %");
        return;
    }
    cp_text_uint(&w->line, (unsigned long long)(cover / 10));
    if (cover % 10 != 0) {
        cp_say(w, ".");
        cp_text_uint(&w->line, (unsigned long long)(cover % 10));
    }
    cp_say(w, " %");
}

/* A cell of the area. The cells go from left to right and then down. */
static CpViewArea cell_at(const CpViewArea *all, int64_t at)
{
    int64_t width = all->right - all->left;
    int64_t height = all->bottom - all->top;
    int64_t column = at % COVER_CELLS;
    int64_t row = at / COVER_CELLS;
    const CpViewArea cell = {all->left + ((width * column) / COVER_CELLS),
                             all->top + ((height * row) / COVER_CELLS),
                             all->left + ((width * (column + 1)) / COVER_CELLS),
                             all->top + ((height * (row + 1)) / COVER_CELLS)};
    return cell;
}

/* The copper of a zone in each cell of the area, in whole percent. 0 is only a
 * cell without copper, and 100 only a full one. */
static void say_cells(CpViewWriter *w, const CpBoardZone *zone, CpBoardLayer layer)
{
    cp_say(w, " (4 x 4 cells from the top left, in %:");
    for (int64_t i = 0; i < (int64_t)COVER_CELLS * COVER_CELLS; ++i) {
        const CpViewArea cell = cell_at(&w->scene->frame.area, i);
        int32_t cover = cp_view_cover(w->index, zone, layer, &cell, &w->work);
        cp_say(w, i > 0 && i % COVER_CELLS == 0 ? " / " : " ");
        if (cover >= 0 && cover < 10) {
            cp_say(w, "<1");
        } else {
            cp_text_uint(&w->line, cover < 0 ? 0U : (unsigned long long)(cover / 10));
        }
    }
    cp_say(w, ")");
}

static void say_part_of_area(CpViewWriter *w, const CpBoardZone *zone, CpBoardLayer layer)
{
    int32_t cover = cp_view_cover(w->index, zone, layer, &w->scene->frame.area, &w->work);
    if (cover < 0) {
        cp_say(w, "not in this area");
        return;
    }
    say_thousandths(w, cover);
    cp_say(w, " of this area");
    if (cover < 1000) {
        say_cells(w, zone, layer);
    }
}

/* The picture shows the form of the filled copper. The text says how much of the
 * area it covers and where. The number of lines depends only on the layers, so
 * each page has the same lines. The sum over all points is only for a line that
 * the reader gets. */
void cp_view_say_cover(CpViewWriter *w, uint32_t at)
{
    const CpBoardZone *zone = &w->index->zones[at];
    CpBoardLayerSet unfilled = cp_view_unfilled(w->scene, w->index, zone);
    if (w->scene->crop != CP_VIEW_AREA || zone->rule_area || zone->teardrop) {
        return;
    }
    for (uint32_t i = 0U; i < w->index->copper_count; ++i) {
        CpBoardLayer layer = (CpBoardLayer)i;
        if (!cp_board_layer_has(zone->layers, layer) || cp_board_layer_has(unfilled, layer)
            || !cp_board_layer_has(w->scene->copper, layer)) {
            continue;
        }
        cp_say(w, "Copper of zone ");
        cp_say_net(w, zone->net);
        cp_say(w, " on ");
        cp_say_layer(w, layer);
        cp_say(w, ": ");
        if (cp_say_on_page(w) && w->work <= CP_CANVAS_MAX_WORK) {
            say_part_of_area(w, zone, layer);
        }
        cp_say_end(w);
    }
}

void cp_view_say_zone(CpViewWriter *w, uint32_t at)
{
    const CpBoardIndex *index = w->index;
    const CpBoardZone *zone = &index->zones[at];
    cp_say(w, zone->rule_area ? "Rule area " : zone->teardrop ? "Teardrop " : "Zone ");
    if (zone->rule_area) {
        cp_say_text(w, zone->name);
    } else {
        cp_say_net(w, zone->net);
    }
    cp_say(w, " on ");
    cp_say_layers(w, zone->layers);
    if (zone->rule_area) {
        say_keepout(w, zone->keepout);
    } else {
        say_fill(w, zone);
    }
    for (uint32_t i = 0U; i < zone->outline_count; ++i) {
        const CpBoardPolygon *outline = &index->polygons[zone->first_polygon + i];
        const Corners line = {index->points + outline->first_point,
                              outline->arc_count > 0U ? index->arcs + outline->first_arc : NULL,
                              outline->point_count, outline->arc_count, outline->box};
        cp_say(w, i == 0U ? "; outline " : "; hole in it ");
        say_closed_line(w, &line);
    }
    cp_say_end(w);
}

static void say_line_form(CpViewWriter *w, const CpBoardShape *shape, const CpBoardPoint *points)
{
    if (shape->kind == CP_BOARD_SHAPE_CIRCLE) {
        cp_say(w, "circle around ");
        cp_say_point(w, points[0]);
        cp_say(w, " through ");
        cp_say_point(w, points[1]);
        return;
    }
    cp_say(w, shape->kind == CP_BOARD_SHAPE_ARC ? "arc " : "line ");
    cp_say_point(w, points[0]);
    if (shape->kind == CP_BOARD_SHAPE_ARC) {
        cp_say(w, " by ");
        cp_say_point(w, points[1]);
    }
    cp_say(w, " to ");
    cp_say_point(w, points[shape->kind == CP_BOARD_SHAPE_ARC ? 2U : 1U]);
}

void cp_view_say_form(CpViewWriter *w, const CpBoardShape *shape)
{
    static const uint32_t needed[6] = {2U, 3U, 2U, 4U, 4U, 2U};
    const CpBoardIndex *index = w->index;
    const Corners line = {index->points + shape->first_point,
                          shape->arc_count > 0U ? index->arcs + shape->first_arc : NULL,
                          shape->point_count, shape->arc_count, shape->box};
    if ((size_t)shape->kind >= 6U || shape->point_count < needed[(size_t)shape->kind]) {
        cp_say(w, "shape without a form");
        return;
    }
    if (shape->kind == CP_BOARD_SHAPE_POLYGON || shape->kind == CP_BOARD_SHAPE_RECT) {
        cp_say(w, is_box(&line) ? "" : "polygon ");
        say_closed_line(w, &line);
    } else if (shape->kind == CP_BOARD_SHAPE_CURVE) {
        cp_say(w, "curve with control points ");
        cp_say_point(w, line.points[0]);
        cp_say_point(w, line.points[1]);
        cp_say_point(w, line.points[2]);
        cp_say_point(w, line.points[3]);
    } else {
        say_line_form(w, shape, line.points);
    }
    if (shape->corner_radius > 0) {
        cp_say(w, " corner radius ");
        cp_say_mm(w, shape->corner_radius);
    }
}

void cp_view_say_shape(CpViewWriter *w, uint32_t at)
{
    const CpBoardShape *shape = &w->index->shapes[at];
    cp_say(w, "Shape ");
    if (shape->net != CP_BOARD_NONE) {
        cp_say_net(w, shape->net);
        cp_say(w, " ");
    }
    cp_say(w, "on ");
    cp_say_layer(w, shape->layer);
    cp_say(w, " width ");
    cp_say_mm(w, shape->width);
    cp_say(w, shape->fill == CP_BOARD_FILL_SOLID ? ", filled: "
        : shape->fill == CP_BOARD_FILL_HATCH ? ", hatched (the picture has its outline): " : ": ");
    cp_view_say_form(w, shape);
    cp_say_end(w);
}

void cp_view_say_label(CpViewWriter *w, uint32_t at)
{
    const CpBoardLabel *label = &w->index->labels[at];
    cp_say(w, "Text \"");
    cp_say_text(w, label->text);
    cp_say(w, "\" on ");
    cp_say_layer(w, label->layer);
    cp_say(w, " at ");
    cp_say_point(w, label->position);
    cp_say(w, label->hidden ? ", hidden" : "");
    cp_say(w, " (its letters are not on the picture)");
    cp_say_end(w);
}

/* A pad as "pin 3 of U1". */
static void say_pad(CpViewWriter *w, uint32_t at)
{
    const CpBoardPad *pad = &w->index->pads[at];
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, at};
    cp_say(w, "Pin ");
    say_number(w, pad);
    if (pad->footprint != CP_BOARD_NONE) {
        cp_say(w, " of ");
        cp_say_text(w, w->index->footprints[pad->footprint].reference);
    }
    cp_say(w, " ");
    cp_say_net(w, pad->net);
    cp_say(w, " at ");
    say_pad_place(w, pad);
    cp_say(w, ": ");
    say_pad_form(w, pad, missing_rings(w, ref));
    cp_say_end(w);
}

static void say_other(CpViewWriter *w, uint32_t at)
{
    const CpBoardOther *other = &w->index->others[at];
    cp_say(w, "Object of the type ");
    cp_say_text(w, other->type);
    cp_say(w, ". Copperline does not know its position, so it is not on the picture");
    cp_say_end(w);
}

void cp_view_say_object(CpViewWriter *w, CpBoardRef ref)
{
    if (ref.kind == CP_BOARD_KIND_FOOTPRINT) {
        cp_view_say_part(w, ref.index, true);
    } else if (ref.kind == CP_BOARD_KIND_PAD) {
        say_pad(w, ref.index);
    } else if (ref.kind == CP_BOARD_KIND_TRACK) {
        cp_view_say_track(w, ref.index);
    } else if (ref.kind == CP_BOARD_KIND_VIA) {
        cp_view_say_via(w, ref.index);
    } else if (ref.kind == CP_BOARD_KIND_ZONE) {
        cp_view_say_zone(w, ref.index);
    } else if (ref.kind == CP_BOARD_KIND_SHAPE) {
        cp_view_say_shape(w, ref.index);
    } else if (ref.kind == CP_BOARD_KIND_LABEL) {
        cp_view_say_label(w, ref.index);
    } else {
        say_other(w, ref.index);
    }
}
