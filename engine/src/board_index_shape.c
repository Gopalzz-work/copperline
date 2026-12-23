#include "board_index_build.h"

enum {
    /* KiCad gives a line without a width this width. */
    DEFAULT_WIDTH = 200000,
    /* The letter size of a text without a size: 60 mil. */
    DEFAULT_LETTER = 1524000,
    CURVE_POINTS = 4
};

/* The points of a shape as they are in the file. */
typedef struct {
    CpBoardPoint start;
    CpBoardPoint middle;
    CpBoardPoint end;
    CpBoardPoint center;
    CpBoardRun run;
    bool has_fill;
} Draft;

static void read_point_arc(CpBoardBuilder *builder, CpBoardRun *run)
{
    static const char *const names[] = {"start", "mid", "end"};
    CpBoardPoint points[3] = {{0, 0}, {0, 0}, {0, 0}};
    CpBoardField field = cp_board_field_next(builder);
    while (field != CP_BOARD_FIELD_END) {
        size_t name = cp_board_field_pick(builder, names, 3U);
        if (field == CP_BOARD_FIELD_LIST && name < 3U) {
            cp_board_field_point(builder, &points[name]);
        } else if (field == CP_BOARD_FIELD_LIST) {
            cp_board_field_skip(builder);
        }
        field = cp_board_field_next(builder);
    }
    cp_board_put_arc(builder, run->points);
    for (size_t i = 0U; i < 3U; ++i) {
        cp_board_put_point(builder, points[i]);
    }
    run->points += 3U;
    run->arcs++;
}

void cp_board_read_points(CpBoardBuilder *builder, CpBoardRun *run)
{
    CpBoardField field = cp_board_field_next(builder);
    while (field != CP_BOARD_FIELD_END) {
        if (field == CP_BOARD_FIELD_LIST && cp_board_token_is(builder, "xy")) {
            CpBoardPoint point = {0, 0};
            cp_board_field_point(builder, &point);
            cp_board_put_point(builder, point);
            run->points++;
        } else if (field == CP_BOARD_FIELD_LIST && cp_board_token_is(builder, "arc")) {
            read_point_arc(builder, run);
        } else if (field == CP_BOARD_FIELD_LIST) {
            cp_board_field_skip(builder);
        }
        field = cp_board_field_next(builder);
    }
}

static void read_fill(CpBoardBuilder *builder, CpBoardFill *fill)
{
    static const char *const names[] = {
        "yes", "solid", "hatch", "reverse_hatch", "cross_hatch"
    };
    static const CpBoardFill fills[] = {
        CP_BOARD_FILL_SOLID, CP_BOARD_FILL_SOLID, CP_BOARD_FILL_HATCH,
        CP_BOARD_FILL_HATCH, CP_BOARD_FILL_HATCH, CP_BOARD_FILL_NONE
    };
    CpBoardField field = cp_board_field_next(builder);
    while (field != CP_BOARD_FIELD_END) {
        if (field == CP_BOARD_FIELD_LIST) {
            cp_board_field_skip(builder);
        } else {
            *fill = fills[cp_board_field_pick(builder, names,
                                              sizeof names / sizeof names[0])];
        }
        field = cp_board_field_next(builder);
    }
}

static void read_stroke(CpBoardBuilder *builder, int32_t *width)
{
    CpBoardField field = cp_board_field_next(builder);
    while (field != CP_BOARD_FIELD_END) {
        if (field == CP_BOARD_FIELD_LIST && cp_board_token_is(builder, "width")) {
            cp_board_field_length(builder, width);
        } else if (field == CP_BOARD_FIELD_LIST) {
            cp_board_field_skip(builder);
        }
        field = cp_board_field_next(builder);
    }
}

void cp_board_field_mask(CpBoardBuilder *builder, CpBoardLayer *layer, bool *mask)
{
    CpBoardLayerSet layers = {{0U, 0U}};
    cp_board_field_layers(builder, &layers);
    for (uint32_t i = 0U; i < builder->index->layer_count; ++i) {
        if (cp_board_layer_has(layers, (CpBoardLayer)i)) {
            if (*layer == (CpBoardLayer)CP_BOARD_NO_LAYER) {
                *layer = (CpBoardLayer)i;
            } else {
                *mask = true;
            }
        }
    }
}

static void read_place(CpBoardBuilder *builder, CpBoardShape *shape, Draft *draft)
{
    static const char *const names[] = {"start", "mid", "end", "center", "pts"};
    switch (cp_board_field_pick(builder, names, sizeof names / sizeof names[0])) {
    case 0U:
        cp_board_field_point(builder, &draft->start);
        break;
    case 1U:
        cp_board_field_point(builder, &draft->middle);
        break;
    case 2U:
        cp_board_field_point(builder, &draft->end);
        break;
    case 3U:
        cp_board_field_point(builder, &draft->center);
        break;
    case 4U:
        shape->first_point = builder->counts.points;
        shape->first_arc = builder->counts.arcs;
        cp_board_read_points(builder, &draft->run);
        break;
    default:
        cp_board_field_skip(builder);
        break;
    }
}

static void read_shape_field(CpBoardBuilder *builder, CpBoardShape *shape, Draft *draft)
{
    static const char *const names[] = {
        "stroke", "layer", "uuid", "fill", "width", "net", "layers", "locked",
        "radius", "tstamp"
    };
    switch (cp_board_field_pick(builder, names, sizeof names / sizeof names[0])) {
    case 0U:
        read_stroke(builder, &shape->width);
        break;
    case 1U:
        cp_board_field_layer(builder, &shape->layer);
        break;
    case 2U:
    case 9U:
        cp_board_field_text(builder, &shape->source.uuid);
        break;
    case 3U:
        draft->has_fill = true;
        read_fill(builder, &shape->fill);
        break;
    case 4U:
        cp_board_field_length(builder, &shape->width);
        break;
    case 5U:
        cp_board_field_net(builder, &shape->net_name);
        break;
    case 6U:
        cp_board_field_mask(builder, &shape->layer, &shape->mask_open);
        break;
    case 7U:
        cp_board_field_flag(builder, &shape->locked);
        break;
    case 8U:
        cp_board_field_length(builder, &shape->corner_radius);
        break;
    default:
        read_place(builder, shape, draft);
        break;
    }
}

/* Add the points that a shape has in fields of their own. */
static void put_points(CpBoardBuilder *builder, CpBoardShape *shape, Draft *draft)
{
    CpBoardPoint second = {draft->end.x, draft->start.y};
    CpBoardPoint fourth = {draft->start.x, draft->end.y};
    if (shape->kind == CP_BOARD_SHAPE_POLYGON || shape->kind == CP_BOARD_SHAPE_CURVE) {
        return;
    }
    shape->first_point = builder->counts.points;
    shape->first_arc = builder->counts.arcs;
    cp_board_put_point(builder, shape->kind == CP_BOARD_SHAPE_CIRCLE
        ? draft->center : draft->start);
    draft->run.points = 2U;
    if (shape->kind == CP_BOARD_SHAPE_ARC) {
        cp_board_put_point(builder, draft->middle);
        draft->run.points = 3U;
    } else if (shape->kind == CP_BOARD_SHAPE_RECT) {
        cp_board_put_point(builder, second);
        draft->run.points = 4U;
    }
    cp_board_put_point(builder, draft->end);
    if (shape->kind == CP_BOARD_SHAPE_RECT) {
        cp_board_put_point(builder, fourth);
    }
}

/* KiCad fills some shapes without a fill field, and gives each visible line a
 * width. */
static void set_defaults(const CpBoardBuilder *builder, CpBoardShape *shape,
                         const Draft *draft)
{
    if (!draft->has_fill) {
        bool closed = (bool)(shape->kind == CP_BOARD_SHAPE_RECT
                             || shape->kind == CP_BOARD_SHAPE_CIRCLE);
        bool edge = (bool)(shape->layer < builder->index->layer_count
            && cp_board_text_is(builder->index, builder->index->layers[shape->layer].name,
                                "Edge.Cuts"));
        if ((closed && shape->width == 0)
            || (shape->kind == CP_BOARD_SHAPE_POLYGON && !edge)) {
            shape->fill = CP_BOARD_FILL_SOLID;
        }
    }
    if (shape->width <= 0) {
        shape->width = shape->fill == CP_BOARD_FILL_NONE ? DEFAULT_WIDTH : 0;
    }
}

void cp_board_shape_box(const CpBoardIndex *index, CpBoardShape *shape)
{
    shape->box = cp_board_box_empty();
    const CpBoardPoint *points = &index->points[shape->first_point];
    CpBoardRun run = {shape->point_count, shape->arc_count};
    if (shape->kind == CP_BOARD_SHAPE_CIRCLE) {
        cp_board_box_point(&shape->box, points[0]);
        cp_board_box_grow(&shape->box, cp_board_distance(points[0], points[1]));
    } else if (shape->kind == CP_BOARD_SHAPE_ARC) {
        cp_board_box_arc(&shape->box, points);
    } else {
        cp_board_box_line(&shape->box, index, shape->first_point, run, shape->first_arc);
    }
    cp_board_box_grow(&shape->box, ((int64_t)shape->width + 1) / 2);
}

static bool shape_kind(const CpBoardBuilder *builder, CpBoardShapeKind *kind)
{
    static const char *const names[] = {
        "fp_line", "gr_line", "fp_arc", "gr_arc", "fp_circle", "gr_circle",
        "fp_rect", "gr_rect", "fp_curve", "gr_curve", "fp_poly", "gr_poly"
    };
    static const CpBoardShapeKind kinds[] = {
        CP_BOARD_SHAPE_LINE, CP_BOARD_SHAPE_ARC, CP_BOARD_SHAPE_CIRCLE,
        CP_BOARD_SHAPE_RECT, CP_BOARD_SHAPE_CURVE, CP_BOARD_SHAPE_POLYGON
    };
    size_t name = cp_board_field_pick(builder, names, sizeof names / sizeof names[0]);
    if (name >= sizeof names / sizeof names[0]) {
        return false;
    }
    *kind = kinds[name / 2U];
    return true;
}

bool cp_board_read_shape(CpBoardBuilder *builder, CpBoardRef parent,
                         const CpBoardFootprint *footprint)
{
    static const CpBoardShape empty = {0};
    static const Draft none = {{0, 0}, {0, 0}, {0, 0}, {0, 0}, {0U, 0U}, false};
    CpBoardShape shape = empty;
    Draft draft = none;
    if (!shape_kind(builder, &shape.kind)) {
        return false;
    }
    shape.source.start = builder->open;
    shape.parent = parent;
    shape.net = CP_BOARD_NONE;
    shape.layer = (CpBoardLayer)CP_BOARD_NO_LAYER;
    shape.box = cp_board_box_empty();
    shape.first_point = builder->counts.points;
    shape.first_arc = builder->counts.arcs;
    CpBoardField field = cp_board_field_next(builder);
    while (field != CP_BOARD_FIELD_END) {
        if (field == CP_BOARD_FIELD_LIST) {
            read_shape_field(builder, &shape, &draft);
        } else if (cp_board_token_is(builder, "locked")) {
            shape.locked = true;
        }
        field = cp_board_field_next(builder);
    }
    shape.source.end = (uint32_t)builder->lexer.pos;
    if (parent.kind == CP_BOARD_KIND_PAD) {
        /* A primitive is a part of its pad. */
        shape.source = empty.source;
        shape.net_name = empty.net_name;
    }
    put_points(builder, &shape, &draft);
    shape.point_count = draft.run.points;
    shape.arc_count = draft.run.arcs;
    if (shape.kind == CP_BOARD_SHAPE_CURVE && draft.run.points != (uint32_t)CURVE_POINTS) {
        builder->broken = true;
    }
    set_defaults(builder, &shape, &draft);
    if (cp_board_stored(builder)) {
        for (uint32_t i = 0U; footprint != NULL && i < shape.point_count; ++i) {
            CpBoardPoint *point = &builder->index->points[shape.first_point + i];
            *point = cp_board_place(footprint, *point);
        }
        cp_board_shape_box(builder->index, &shape);
    }
    cp_board_put_shape(builder, &shape);
    return true;
}

static void read_font(CpBoardBuilder *builder, CpBoardLabel *label)
{
    CpBoardField field = cp_board_field_next(builder);
    while (field != CP_BOARD_FIELD_END) {
        if (field == CP_BOARD_FIELD_LIST && cp_board_token_is(builder, "size")) {
            /* The file has the height before the width. */
            CpBoardPoint size = {label->size.y, label->size.x};
            cp_board_field_point(builder, &size);
            label->size.x = size.y;
            label->size.y = size.x;
        } else if (field == CP_BOARD_FIELD_LIST
                   && cp_board_token_is(builder, "thickness")) {
            cp_board_field_length(builder, &label->thickness);
        } else if (field == CP_BOARD_FIELD_LIST) {
            cp_board_field_skip(builder);
        }
        field = cp_board_field_next(builder);
    }
}

static void read_justify(CpBoardBuilder *builder, CpBoardLabel *label)
{
    CpBoardField field = cp_board_field_next(builder);
    while (field != CP_BOARD_FIELD_END) {
        if (field == CP_BOARD_FIELD_LIST) {
            cp_board_field_skip(builder);
        } else {
            label->left = (bool)(label->left || cp_board_token_is(builder, "left"));
            label->right = (bool)(label->right || cp_board_token_is(builder, "right"));
            label->top = (bool)(label->top || cp_board_token_is(builder, "top"));
            label->bottom = (bool)(label->bottom || cp_board_token_is(builder, "bottom"));
            label->mirrored = (bool)(label->mirrored
                                     || cp_board_token_is(builder, "mirror"));
        }
        field = cp_board_field_next(builder);
    }
}

static void read_effects(CpBoardBuilder *builder, CpBoardLabel *label)
{
    CpBoardField field = cp_board_field_next(builder);
    while (field != CP_BOARD_FIELD_END) {
        if (field == CP_BOARD_FIELD_VALUE) {
            label->hidden = (bool)(label->hidden || cp_board_token_is(builder, "hide"));
        } else if (cp_board_token_is(builder, "font")) {
            read_font(builder, label);
        } else if (cp_board_token_is(builder, "justify")) {
            read_justify(builder, label);
        } else if (cp_board_token_is(builder, "hide")) {
            cp_board_field_flag(builder, &label->hidden);
        } else {
            cp_board_field_skip(builder);
        }
        field = cp_board_field_next(builder);
    }
}

static void read_label_field(CpBoardBuilder *builder, CpBoardLabel *label)
{
    static const char *const names[] = {
        "at", "layer", "uuid", "tstamp", "effects", "hide"
    };
    switch (cp_board_field_pick(builder, names, sizeof names / sizeof names[0])) {
    case 0U:
        cp_board_field_position(builder, &label->position, &label->angle);
        break;
    case 1U:
        cp_board_field_layer(builder, &label->layer);
        break;
    case 2U:
    case 3U:
        cp_board_field_text(builder, &label->source.uuid);
        break;
    case 4U:
        read_effects(builder, label);
        break;
    case 5U:
        cp_board_field_flag(builder, &label->hidden);
        break;
    default:
        cp_board_field_skip(builder);
        break;
    }
}

/* The first values are the field name and the text. A footprint text has the
 * word "user" instead of a field name. A board text has only the text. */
static void read_label_value(CpBoardBuilder *builder, CpBoardLabel *label, size_t *left)
{
    bool word = (bool)(builder->token.kind == CP_BOARD_SYMBOL);
    if (word && cp_board_token_is(builder, "locked")) {
        return;
    }
    if (*left == 0U) {
        label->hidden = (bool)(label->hidden
                               || (word && cp_board_token_is(builder, "hide")));
        return;
    }
    if (*left == 2U) {
        if (!(word && cp_board_token_is(builder, "user"))) {
            label->name = cp_board_token_text(builder);
        }
    } else {
        label->text = cp_board_token_text(builder);
    }
    (*left)--;
}

void cp_board_read_label(CpBoardBuilder *builder, const CpBoardFootprint *parent,
                         CpBoardLabel *label)
{
    static const CpBoardLabel empty = {0};
    size_t left = cp_board_token_is(builder, "gr_text") ? 1U : 2U;
    *label = empty;
    label->source.start = builder->open;
    label->footprint = parent != NULL ? builder->counts.footprints - 1U : CP_BOARD_NONE;
    label->layer = (CpBoardLayer)CP_BOARD_NO_LAYER;
    label->size.x = DEFAULT_LETTER;
    label->size.y = DEFAULT_LETTER;
    CpBoardField field = cp_board_field_next(builder);
    while (field != CP_BOARD_FIELD_END) {
        if (field == CP_BOARD_FIELD_LIST) {
            read_label_field(builder, label);
        } else {
            read_label_value(builder, label, &left);
        }
        field = cp_board_field_next(builder);
    }
    label->source.end = (uint32_t)builder->lexer.pos;
    if (parent != NULL) {
        label->position = cp_board_place(parent, label->position);
    }
    cp_board_put_label(builder, label);
}
