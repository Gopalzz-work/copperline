#include "board_index_build.h"

enum {
    /* One outline for each copper layer. */
    STACK_CAP = 33,
    /* KiCad gives an object without the field these sizes. */
    DEFAULT_TRACK = 200000,
    DEFAULT_PAD = 1524000,
    DEFAULT_PAD_DRILL = 762000,
    DEFAULT_VIA_DRILL = 300000,
    DEFAULT_MICRO_DRILL = 100000,
    SMALLEST_PAD = 1000
};

/* A back drill as it is in the file: its first and last layer, in any order. */
typedef struct {
    CpBoardLayerSet ends;
    int32_t size;
} BackDrill;

/* The outlines of a pad or via before its position is known. center has the
 * offset. parts[0] is the outline outside a pad stack. */
typedef struct {
    CpBoardCopper parts[STACK_CAP];
    size_t count;
    CpBoardUnused unused;
    /* The back drills. A pad or via can have two of them. */
    BackDrill second;
    BackDrill third;
    bool machined;
    /* The file has a size for the hole of the pad. */
    bool drilled;
} Stack;

static CpBoardOutline read_outline(const CpBoardBuilder *builder, CpBoardOutline current)
{
    static const char *const names[] = {
        "circle", "rect", "oval", "trapezoid", "roundrect", "custom"
    };
    static const CpBoardOutline outlines[] = {
        CP_BOARD_OUTLINE_CIRCLE, CP_BOARD_OUTLINE_RECT, CP_BOARD_OUTLINE_OVAL,
        CP_BOARD_OUTLINE_TRAPEZOID, CP_BOARD_OUTLINE_ROUNDRECT, CP_BOARD_OUTLINE_CUSTOM
    };
    size_t name = cp_board_field_pick(builder, names, sizeof names / sizeof names[0]);
    return name < sizeof names / sizeof names[0] ? outlines[name] : current;
}

static void init_copper(CpBoardCopper *copper)
{
    static const CpBoardCopper empty = {0};
    *copper = empty;
    copper->outline = CP_BOARD_OUTLINE_CIRCLE;
    copper->anchor = CP_BOARD_OUTLINE_RECT;
    copper->box = cp_board_box_empty();
}

static void read_chamfer(CpBoardBuilder *builder, uint32_t *chamfer)
{
    static const char *const names[] = {
        "top_left", "top_right", "bottom_left", "bottom_right"
    };
    while (cp_board_next_value(builder)) {
        size_t name = cp_board_field_pick(builder, names, sizeof names / sizeof names[0]);
        if (name < sizeof names / sizeof names[0]) {
            *chamfer |= (uint32_t)1U << name;
        }
    }
}

/* Read a list with one outline name, for example (shape rect). */
static void read_outline_list(CpBoardBuilder *builder, CpBoardOutline *outline)
{
    if (cp_board_next_value(builder)) {
        *outline = read_outline(builder, *outline);
        cp_board_field_skip(builder);
    }
}

static void read_options(CpBoardBuilder *builder, CpBoardCopper *copper)
{
    while (cp_board_next_list(builder)) {
        if (cp_board_token_is(builder, "anchor")) {
            read_outline_list(builder, &copper->anchor);
        } else {
            cp_board_field_skip(builder);
        }
    }
}

/* A pad can have more than one list of primitives. They are one range of records
 * only if no other outline of the pad has its primitives between them. */
static void read_primitives(CpBoardBuilder *builder, CpBoardCopper *copper)
{
    CpBoardRef parent = {CP_BOARD_KIND_PAD, builder->counts.pads};
    if (copper->primitive_count == 0U) {
        copper->first_primitive = builder->counts.shapes;
    } else if (copper->first_primitive + copper->primitive_count != builder->counts.shapes) {
        builder->broken = true;
    }
    while (cp_board_next_list(builder)) {
        if (cp_board_read_shape(builder, parent, NULL)) {
            copper->primitive_count++;
        } else {
            cp_board_field_skip(builder);
        }
    }
    if (copper->primitive_count == 0U) {
        copper->first_primitive = 0U;
    }
}

/* The radius of a corner is at most half of the smaller side. */
static double ratio_limit(double ratio)
{
    if (ratio > 0.5) {
        return 0.5;
    }
    return ratio > 0.0 ? ratio : 0.0;
}

/* KiCad then has a rectangle with round and cut corners, for each earlier form of the pad. */
static void read_cut(CpBoardCopper *copper, bool cut)
{
    if (cut) {
        copper->outline = CP_BOARD_OUTLINE_ROUNDRECT;
    }
}

/* Read a field that a pad and a layer of its pad stack both have. */
static void read_copper_field(CpBoardBuilder *builder, CpBoardCopper *copper)
{
    static const char *const names[] = {
        "size", "roundrect_rratio", "options", "primitives", "chamfer_ratio",
        "chamfer", "rect_delta", "offset", "shape"
    };
    switch (cp_board_field_pick(builder, names, sizeof names / sizeof names[0])) {
    case 0U:
        cp_board_field_point(builder, &copper->size);
        break;
    case 1U:
        cp_board_field_number(builder, &copper->round_ratio);
        copper->round_ratio = ratio_limit(copper->round_ratio);
        break;
    case 2U:
        read_options(builder, copper);
        break;
    case 3U:
        read_primitives(builder, copper);
        break;
    case 4U:
        cp_board_field_number(builder, &copper->chamfer_ratio);
        read_cut(copper, (bool)(copper->chamfer_ratio > 0.0));
        break;
    case 5U:
        read_chamfer(builder, &copper->chamfer);
        read_cut(copper, (bool)(copper->chamfer != 0U));
        break;
    case 6U:
        cp_board_field_point(builder, &copper->delta);
        break;
    case 7U:
        cp_board_field_point(builder, &copper->center);
        break;
    case 8U:
        read_outline_list(builder, &copper->outline);
        break;
    default:
        cp_board_field_skip(builder);
        break;
    }
}

/* The mask and paste layers of a side use the outline of its copper layer. */
static void add_side(const CpBoardIndex *index, CpBoardLayerSet *layers)
{
    uint32_t copper = index->copper_count;
    if (copper == 0U || !cp_board_layer_has(*layers, (CpBoardLayer)(copper - 1U))) {
        return;
    }
    for (uint32_t i = copper; i < index->layer_count; ++i) {
        CpBoardText name = index->layers[i].name;
        if (name.len > 1U && index->text[name.start] == 'B'
            && index->text[name.start + 1U] == '.') {
            cp_board_layer_add(layers, (CpBoardLayer)i);
        }
    }
}

/* Read the name of a layer in a pad stack. "Inner" is each inner layer. */
static void read_stack_name(CpBoardBuilder *builder, CpBoardLayerSet *layers)
{
    const CpBoardIndex *index = builder->index;
    if (cp_board_text_is(index, cp_board_token_text(builder), "Inner")) {
        *layers = cp_board_layer_range(1U,
            index->copper_count > 0U ? index->copper_count - 1U : 0U);
    } else {
        cp_board_layer_add(layers, cp_board_layer_row(builder));
    }
}

/* Read one layer of a pad stack: (layer "Inner" (shape rect) (size 1 1)). A via
 * has only a diameter. */
static void read_stack_layer(CpBoardBuilder *builder, Stack *stack, bool via)
{
    CpBoardCopper copper;
    init_copper(&copper);
    copper.size.x = via ? INT32_MIN : copper.size.x;
    CpBoardField field = cp_board_field_next(builder);
    while (field != CP_BOARD_FIELD_END) {
        if (field == CP_BOARD_FIELD_VALUE) {
            read_stack_name(builder, &copper.layers);
        } else if (via && cp_board_token_is(builder, "size")) {
            cp_board_field_length(builder, &copper.size.x);
            copper.size.y = copper.size.x;
        } else if (via) {
            cp_board_field_skip(builder);
        } else {
            read_copper_field(builder, &copper);
        }
        field = cp_board_field_next(builder);
    }
    add_side(builder->index, &copper.layers);
    if (stack->count >= (size_t)STACK_CAP) {
        builder->broken = true;
        return;
    }
    stack->parts[stack->count] = copper;
    stack->count++;
}

static void read_stack(CpBoardBuilder *builder, Stack *stack, bool via)
{
    while (cp_board_next_list(builder)) {
        if (cp_board_token_is(builder, "layer")) {
            read_stack_layer(builder, stack, via);
        } else {
            cp_board_field_skip(builder);
        }
    }
}

typedef struct {
    CpBoardLayer top;
    CpBoardLayer bottom;
} Pair;

/* The first and the last copper layer of a set, or no layer. */
static Pair copper_pair(const CpBoardIndex *index, CpBoardLayerSet layers)
{
    Pair pair = {(CpBoardLayer)CP_BOARD_NO_LAYER, (CpBoardLayer)CP_BOARD_NO_LAYER};
    for (uint32_t i = 0U; i < index->copper_count; ++i) {
        if (cp_board_layer_has(layers, (CpBoardLayer)i)) {
            pair.top = pair.top == (CpBoardLayer)CP_BOARD_NO_LAYER ? (CpBoardLayer)i : pair.top;
            pair.bottom = (CpBoardLayer)i;
        }
    }
    return pair;
}

/* Read a drill that removes the copper of some layers:
 * (backdrill (size 0.5) (layers "B.Cu" "In2.Cu")). A field of a second list
 * replaces the same field of the first one. */
static void read_back_drill(CpBoardBuilder *builder, BackDrill *drill)
{
    static const CpBoardLayerSet none = {{0U, 0U}};
    while (cp_board_next_list(builder)) {
        if (cp_board_token_is(builder, "size")) {
            cp_board_field_length(builder, &drill->size);
        } else if (cp_board_token_is(builder, "layers")) {
            drill->ends = none;
            cp_board_field_layers(builder, &drill->ends);
        } else {
            cp_board_field_skip(builder);
        }
    }
}

/* The drill goes through each layer between its two ends. */
static void add_drill(const CpBoardIndex *index, const BackDrill *drill, bool tertiary,
                      CpBoardDrills *drills)
{
    Pair pair = copper_pair(index, drill->ends);
    if (drill->size > 0 && pair.top != (CpBoardLayer)CP_BOARD_NO_LAYER) {
        CpBoardLayerSet removed = cp_board_layer_range(pair.top, pair.bottom + 1U);
        drills->layers.bits[0] |= removed.bits[0];
        drills->layers.bits[1] |= removed.bits[1];
        if (drill->size > drills->size) {
            drills->size = drill->size;
            drills->tertiary = tertiary;
        }
    }
}

static CpBoardDrills all_drills(const CpBoardIndex *index, const Stack *stack)
{
    CpBoardDrills drills = {{{0U, 0U}}, 0, stack->machined, false};
    add_drill(index, &stack->second, false, &drills);
    add_drill(index, &stack->third, true, &drills);
    return drills;
}

/* Read (front_post_machining counterbore (size 1) (depth 0.5)). */
static void read_machining(CpBoardBuilder *builder, Stack *stack)
{
    int32_t size = 0;
    while (cp_board_next_list(builder)) {
        if (cp_board_token_is(builder, "size")) {
            cp_board_field_length(builder, &size);
        } else {
            cp_board_field_skip(builder);
        }
    }
    stack->machined = (bool)(stack->machined || size > 0);
}

/* Set how KiCad removes unused copper. Each field replaces the earlier ones. A
 * via ignores a field with the value "no". */
static void read_unused(CpBoardBuilder *builder, Stack *stack, const CpBoardUnused modes[2],
                        bool via)
{
    bool flag = false;
    cp_board_field_flag(builder, &flag);
    if (flag) {
        stack->unused = modes[1];
    } else if (!via) {
        stack->unused = modes[0];
    }
}

/* Read a field about the layers with copper. Return false for another field. */
static bool read_layer_field(CpBoardBuilder *builder, Stack *stack,
                             CpBoardLayerSet *zones, bool via)
{
    static const char *const names[] = {
        "remove_unused_layers", "keep_end_layers", "start_end_only",
        "zone_layer_connections", "backdrill", "tertiary_drill",
        "front_post_machining", "back_post_machining"
    };
    static const CpBoardUnused remove[2] = {
        CP_BOARD_UNUSED_ALWAYS, CP_BOARD_UNUSED_REMOVE_ALL
    };
    static const CpBoardUnused keep[2] = {
        CP_BOARD_UNUSED_REMOVE_ALL, CP_BOARD_UNUSED_KEEP_ENDS
    };
    static const CpBoardUnused ends[2] = {
        CP_BOARD_UNUSED_ALWAYS, CP_BOARD_UNUSED_ENDS_ONLY
    };
    switch (cp_board_field_pick(builder, names, sizeof names / sizeof names[0])) {
    case 0U:
        read_unused(builder, stack, remove, via);
        return true;
    case 1U:
        read_unused(builder, stack, keep, via);
        return true;
    case 2U:
        read_unused(builder, stack, ends, via);
        return true;
    case 3U:
        cp_board_field_layers(builder, zones);
        return true;
    case 4U:
        read_back_drill(builder, &stack->second);
        return true;
    case 5U:
        read_back_drill(builder, &stack->third);
        return true;
    case 6U:
    case 7U:
        read_machining(builder, stack);
        return true;
    default:
        return false;
    }
}

/* Move the primitives from the pad to the board. */
static void place_primitives(CpBoardIndex *index, CpBoardCopper *copper, double angle)
{
    for (uint32_t i = 0U; i < copper->primitive_count; ++i) {
        CpBoardShape *shape = &index->shapes[copper->first_primitive + i];
        for (uint32_t j = 0U; j < shape->point_count; ++j) {
            CpBoardPoint *point = &index->points[shape->first_point + j];
            *point = cp_board_add(copper->center, cp_board_rotate(*point, angle));
        }
        cp_board_shape_box(index, shape);
        cp_board_box_merge(&copper->box, shape->box);
    }
}

/* Find the center and box of an outline and its place in the arrays. */
static void place_copper(CpBoardBuilder *builder, CpBoardCopper *copper,
                         CpBoardPoint position, double angle)
{
    CpBoardOutline outline = copper->outline == CP_BOARD_OUTLINE_CUSTOM
        ? copper->anchor : copper->outline;
    int32_t half_x = copper->size.x / 2 + copper->size.x % 2;
    int32_t half_y = copper->size.y / 2 + copper->size.y % 2;
    copper->center = cp_board_add(position, cp_board_rotate(copper->center, angle));
    cp_board_box_point(&copper->box, copper->center);
    if (outline == CP_BOARD_OUTLINE_CIRCLE) {
        cp_board_box_grow(&copper->box, half_x);
    } else if (outline == CP_BOARD_OUTLINE_OVAL) {
        int32_t radius = half_x < half_y ? half_x : half_y;
        CpBoardPoint end = {half_x - radius, half_y - radius};
        CpBoardPoint start = {-end.x, -end.y};
        cp_board_box_point(&copper->box,
            cp_board_add(copper->center, cp_board_rotate(end, angle)));
        cp_board_box_point(&copper->box,
            cp_board_add(copper->center, cp_board_rotate(start, angle)));
        cp_board_box_grow(&copper->box, radius);
    } else {
        CpBoardPoint delta = {copper->outline == CP_BOARD_OUTLINE_TRAPEZOID
            ? copper->delta.x / 2 : 0, copper->outline == CP_BOARD_OUTLINE_TRAPEZOID
            ? copper->delta.y / 2 : 0};
        const CpBoardPoint corners[4] = {
            {-half_x - delta.y, half_y + delta.x}, {half_x + delta.y, half_y - delta.x},
            {half_x - delta.y, -half_y + delta.x}, {-half_x + delta.y, -half_y - delta.x}
        };
        for (size_t i = 0U; i < 4U; ++i) {
            cp_board_box_point(&copper->box,
                cp_board_add(copper->center, cp_board_rotate(corners[i], angle)));
        }
    }
    if (cp_board_stored(builder)) {
        place_primitives(builder->index, copper, angle);
    }
}

typedef struct {
    CpBoardPoint position;
    double angle;
    CpBoardLayerSet layers;
} Place;

/* Give each layer to one outline and add the outlines. The first outline has
 * the layers that no other one has. */
static uint32_t put_stack(CpBoardBuilder *builder, Stack *stack, const Place *place,
                          CpBoardBox *box)
{
    uint32_t added = 0U;
    CpBoardLayerSet left = place->layers;
    for (size_t i = stack->count; i > 0U; --i) {
        CpBoardCopper *copper = &stack->parts[i - 1U];
        if (i == 1U) {
            copper->layers = left;
        }
        for (size_t j = 0U; j < 2U; ++j) {
            copper->layers.bits[j] &= left.bits[j];
            left.bits[j] &= ~copper->layers.bits[j];
        }
    }
    for (size_t i = 0U; i < stack->count; ++i) {
        CpBoardCopper *copper = &stack->parts[i];
        place_copper(builder, copper, place->position, place->angle);
        if (cp_board_layer_overlap(copper->layers, place->layers)) {
            cp_board_box_merge(box, copper->box);
            cp_board_put_copper(builder, copper);
            added++;
        }
    }
    return added;
}

static void init_stack(Stack *stack)
{
    static const BackDrill no_drill = {{{0U, 0U}}, 0};
    init_copper(&stack->parts[0]);
    stack->count = 1U;
    stack->unused = CP_BOARD_UNUSED_ALWAYS;
    stack->second = no_drill;
    stack->third = no_drill;
    stack->machined = false;
    stack->drilled = false;
}

/* Read (drill oval 1 2 (offset 0.5 0)). One value is a round hole. */
static void read_drill(CpBoardBuilder *builder, CpBoardPad *pad, Stack *stack)
{
    size_t values = 0U;
    CpBoardField field = cp_board_field_next(builder);
    while (field != CP_BOARD_FIELD_END) {
        if (field == CP_BOARD_FIELD_LIST) {
            read_copper_field(builder, &stack->parts[0]);
        } else if (cp_board_token_is(builder, "oval")) {
            pad->drill_oval = true;
        } else {
            int32_t length = 0;
            cp_board_token_length(builder, &length);
            pad->drill.y = length;
            pad->drill.x = values == 0U ? length : pad->drill.x;
            stack->drilled = true;
            values++;
        }
        field = cp_board_field_next(builder);
    }
}

static void read_pad_field(CpBoardBuilder *builder, CpBoardPad *pad, Stack *stack)
{
    static const char *const names[] = {
        "at", "drill", "layers", "net", "pinfunction", "pintype", "uuid", "tstamp",
        "padstack", "zone_connect", "thermal_gap"
    };
    switch (cp_board_field_pick(builder, names, sizeof names / sizeof names[0])) {
    case 0U:
        cp_board_field_position(builder, &pad->position, &pad->angle);
        break;
    case 1U:
        read_drill(builder, pad, stack);
        break;
    case 2U:
        cp_board_field_layers(builder, &pad->layers);
        break;
    case 3U:
        cp_board_field_net(builder, &pad->net_name);
        break;
    case 4U:
        cp_board_field_text(builder, &pad->function);
        break;
    case 5U:
        cp_board_field_text(builder, &pad->pin_type);
        break;
    case 6U:
    case 7U:
        cp_board_field_text(builder, &pad->source.uuid);
        break;
    case 8U:
        read_stack(builder, stack, false);
        break;
    case 9U:
        cp_board_field_connect(builder, &pad->connect);
        break;
    case 10U:
        cp_board_field_length(builder, &pad->thermal_gap);
        break;
    default:
        if (!read_layer_field(builder, stack, &pad->zone_layers, false)) {
            read_copper_field(builder, &stack->parts[0]);
        }
        break;
    }
}

/* The values of a pad are its number, its type and its outline. */
static void read_pad_value(CpBoardBuilder *builder, CpBoardPad *pad, Stack *stack,
                           size_t position)
{
    static const char *const names[] = {"thru_hole", "smd", "connect", "np_thru_hole"};
    static const CpBoardPadType types[] = {
        CP_BOARD_PAD_THRU_HOLE, CP_BOARD_PAD_SMD, CP_BOARD_PAD_CONNECT,
        CP_BOARD_PAD_NP_THRU_HOLE
    };
    if (position == 0U) {
        pad->number = cp_board_token_text(builder);
    } else if (position == 1U) {
        size_t name = cp_board_field_pick(builder, names, sizeof names / sizeof names[0]);
        pad->type = name < sizeof names / sizeof names[0] ? types[name] : pad->type;
    } else if (position == 2U) {
        stack->parts[0].outline = read_outline(builder, stack->parts[0].outline);
    }
}

static void add_hole(CpBoardPad *pad)
{
    int32_t half_x = pad->drill.x / 2 + pad->drill.x % 2;
    int32_t half_y = pad->drill.y / 2 + pad->drill.y % 2;
    int32_t radius = half_x < half_y ? half_x : half_y;
    CpBoardPoint end = {half_x - radius, half_y - radius};
    CpBoardPoint start = {-end.x, -end.y};
    CpBoardBox hole = cp_board_box_empty();
    cp_board_box_point(&hole, cp_board_add(pad->position, cp_board_rotate(end, pad->angle)));
    cp_board_box_point(&hole, cp_board_add(pad->position, cp_board_rotate(start, pad->angle)));
    cp_board_box_grow(&hole, radius);
    cp_board_box_merge(&pad->box, hole);
}

/* A back drill can be larger than the outline. */
static void add_back_drill(CpBoardBox *box, CpBoardPoint position, int32_t size)
{
    CpBoardBox hole = cp_board_box_empty();
    if (size > 0) {
        cp_board_box_point(&hole, position);
        cp_board_box_grow(&hole, size / 2 + size % 2);
        cp_board_box_merge(box, hole);
    }
}

/* KiCad has these values for a pad without the fields. */
static void init_pad_stack(Stack *stack)
{
    init_stack(stack);
    stack->parts[0].anchor = CP_BOARD_OUTLINE_CIRCLE;
    stack->parts[0].round_ratio = 0.25;
    stack->parts[0].chamfer_ratio = 0.2;
    stack->parts[0].size.x = DEFAULT_PAD;
    stack->parts[0].size.y = DEFAULT_PAD;
}

/* KiCad corrects a size that is not positive, and it gives a hole a size if the
 * file has none: 1 nm for a plated hole. A pad on one side has no hole. */
static void correct_pad(CpBoardPad *pad, Stack *stack)
{
    static const CpBoardPoint smallest = {SMALLEST_PAD, SMALLEST_PAD};
    static const CpBoardPoint no_drill = {0, 0};
    static const CpBoardPoint drill = {DEFAULT_PAD_DRILL, DEFAULT_PAD_DRILL};
    static const CpBoardPoint plated = {1, 1};
    if (pad->type == CP_BOARD_PAD_SMD || pad->type == CP_BOARD_PAD_CONNECT) {
        pad->drill = no_drill;
    } else if (!stack->drilled) {
        pad->drill = pad->type == CP_BOARD_PAD_NP_THRU_HOLE ? drill : plated;
    }
    if (stack->parts[0].size.x <= 0 || stack->parts[0].size.y <= 0) {
        stack->parts[0].size = smallest;
    }
}

/* KiCad gives a plated hole copper on each copper layer, also when the file has
 * only some of them. */
static void add_plated_layers(const CpBoardIndex *index, CpBoardPad *pad)
{
    if (pad->type == CP_BOARD_PAD_THRU_HOLE) {
        CpBoardLayerSet copper = cp_board_layer_range(0U, index->copper_count);
        pad->layers.bits[0] |= copper.bits[0];
        pad->layers.bits[1] |= copper.bits[1];
    }
}

void cp_board_read_pad(CpBoardBuilder *builder, uint32_t footprint,
                       const CpBoardFootprint *parent)
{
    static const CpBoardPad empty = {0};
    CpBoardPad pad = empty;
    Stack stack;
    size_t values = 0U;
    init_pad_stack(&stack);
    pad.source.start = builder->open;
    pad.footprint = footprint;
    pad.net = CP_BOARD_NONE;
    pad.box = cp_board_box_empty();
    CpBoardField field = cp_board_field_next(builder);
    while (field != CP_BOARD_FIELD_END) {
        if (field == CP_BOARD_FIELD_VALUE) {
            read_pad_value(builder, &pad, &stack, values);
            values++;
        } else {
            read_pad_field(builder, &pad, &stack);
        }
        field = cp_board_field_next(builder);
    }
    pad.source.end = (uint32_t)builder->lexer.pos;
    pad.position = cp_board_place(parent, pad.position);
    correct_pad(&pad, &stack);
    add_plated_layers(builder->index, &pad);
    Place place = {pad.position, pad.angle, pad.layers};
    pad.unused = stack.unused;
    pad.drills = all_drills(builder->index, &stack);
    pad.first_copper = builder->counts.copper;
    pad.copper_count = put_stack(builder, &stack, &place, &pad.box);
    if (pad.drill.x > 0) {
        add_hole(&pad);
    }
    add_back_drill(&pad.box, pad.position, pad.drills.size);
    cp_board_put_pad(builder, &pad);
}

static void read_via_layers(CpBoardBuilder *builder, CpBoardVia *via)
{
    CpBoardLayerSet layers = {{0U, 0U}};
    cp_board_field_layers(builder, &layers);
    Pair pair = copper_pair(builder->index, layers);
    via->top = pair.top;
    if (pair.top != (CpBoardLayer)CP_BOARD_NO_LAYER) {
        via->bottom = pair.bottom;
    }
}

static void read_via_field(CpBoardBuilder *builder, CpBoardVia *via, Stack *stack)
{
    static const char *const names[] = {
        "at", "size", "drill", "layers", "net", "uuid", "tstamp", "locked", "padstack"
    };
    switch (cp_board_field_pick(builder, names, sizeof names / sizeof names[0])) {
    case 0U:
        cp_board_field_point(builder, &via->position);
        break;
    case 1U:
        cp_board_field_length(builder, &via->size);
        break;
    case 2U:
        cp_board_field_length(builder, &via->drill);
        break;
    case 3U:
        read_via_layers(builder, via);
        break;
    case 4U:
        cp_board_field_net(builder, &via->net_name);
        break;
    case 5U:
    case 6U:
        cp_board_field_text(builder, &via->source.uuid);
        break;
    case 7U:
        cp_board_field_flag(builder, &via->locked);
        break;
    case 8U:
        read_stack(builder, stack, true);
        break;
    default:
        if (!read_layer_field(builder, stack, &via->zone_layers, true)) {
            cp_board_field_skip(builder);
        }
        break;
    }
}

static void read_via_word(const CpBoardBuilder *builder, CpBoardVia *via)
{
    if (cp_board_token_is(builder, "locked")) {
        via->locked = true;
    } else if (cp_board_token_is(builder, "blind")) {
        via->type = CP_BOARD_VIA_BLIND;
    } else if (cp_board_token_is(builder, "buried")) {
        via->type = CP_BOARD_VIA_BURIED;
    } else if (cp_board_token_is(builder, "micro")) {
        via->type = CP_BOARD_VIA_MICRO;
    }
}

/* KiCad corrects a size or drill that is not positive. An outline without a size
 * has INT32_MIN here, and it gets the size of the via. */
static void correct_via(CpBoardVia *via, Stack *stack)
{
    via->size = via->size > 0 ? via->size : 0;
    if (via->drill <= 0) {
        via->drill = via->type == CP_BOARD_VIA_MICRO ? DEFAULT_MICRO_DRILL
                                                     : DEFAULT_VIA_DRILL;
    }
    stack->parts[0].size.x = via->size;
    for (size_t i = 0U; i < stack->count; ++i) {
        CpBoardPoint *size = &stack->parts[i].size;
        size->x = size->x == INT32_MIN ? via->size : size->x;
        size->x = size->x > 0 ? size->x : 0;
        size->y = size->x;
    }
}

void cp_board_read_via(CpBoardBuilder *builder)
{
    static const CpBoardVia empty = {0};
    uint32_t copper = builder->index->copper_count;
    CpBoardVia via = empty;
    Stack stack;
    init_stack(&stack);
    via.source.start = builder->open;
    via.net = CP_BOARD_NONE;
    via.top = (CpBoardLayer)CP_BOARD_NO_LAYER;
    via.box = cp_board_box_empty();
    CpBoardField field = cp_board_field_next(builder);
    while (field != CP_BOARD_FIELD_END) {
        if (field == CP_BOARD_FIELD_LIST) {
            read_via_field(builder, &via, &stack);
        } else {
            read_via_word(builder, &via);
        }
        field = cp_board_field_next(builder);
    }
    via.source.end = (uint32_t)builder->lexer.pos;
    if (copper > 0U && (via.type == CP_BOARD_VIA_THROUGH
                        || via.top == (CpBoardLayer)CP_BOARD_NO_LAYER)) {
        via.top = 0U;
        via.bottom = (CpBoardLayer)(copper - 1U);
    }
    via.layers = cp_board_layer_range(via.top, copper > 0U ? via.bottom + 1U : 0U);
    correct_via(&via, &stack);
    Place place = {via.position, 0.0, via.layers};
    via.unused = stack.unused;
    via.drills = all_drills(builder->index, &stack);
    via.first_copper = builder->counts.copper;
    via.copper_count = put_stack(builder, &stack, &place, &via.box);
    add_back_drill(&via.box, via.position, via.drills.size);
    cp_board_put_via(builder, &via);
}

static void read_track_field(CpBoardBuilder *builder, CpBoardSegment *track)
{
    static const char *const names[] = {
        "start", "end", "width", "layer", "net", "uuid", "tstamp", "mid", "locked",
        "layers"
    };
    switch (cp_board_field_pick(builder, names, sizeof names / sizeof names[0])) {
    case 0U:
        cp_board_field_point(builder, &track->start);
        break;
    case 1U:
        cp_board_field_point(builder, &track->end);
        break;
    case 2U:
        cp_board_field_length(builder, &track->width);
        break;
    case 3U:
        cp_board_field_layer(builder, &track->layer);
        break;
    case 4U:
        cp_board_field_net(builder, &track->net_name);
        break;
    case 5U:
    case 6U:
        cp_board_field_text(builder, &track->source.uuid);
        break;
    case 7U:
        cp_board_field_point(builder, &track->mid);
        break;
    case 8U:
        cp_board_field_flag(builder, &track->locked);
        break;
    case 9U:
        cp_board_field_mask(builder, &track->layer, &track->mask_open);
        break;
    default:
        cp_board_field_skip(builder);
        break;
    }
}

void cp_board_read_track(CpBoardBuilder *builder, bool arc)
{
    static const CpBoardSegment empty = {0};
    CpBoardSegment track = empty;
    track.source.start = builder->open;
    track.net = CP_BOARD_NONE;
    track.layer = (CpBoardLayer)CP_BOARD_NO_LAYER;
    track.arc = arc;
    track.width = DEFAULT_TRACK;
    track.box = cp_board_box_empty();
    CpBoardField field = cp_board_field_next(builder);
    while (field != CP_BOARD_FIELD_END) {
        if (field == CP_BOARD_FIELD_LIST) {
            read_track_field(builder, &track);
        } else if (cp_board_token_is(builder, "locked")) {
            track.locked = true;
        }
        field = cp_board_field_next(builder);
    }
    track.source.end = (uint32_t)builder->lexer.pos;
    if (arc) {
        const CpBoardPoint points[3] = {track.start, track.mid, track.end};
        cp_board_box_arc(&track.box, points);
    } else {
        track.mid = track.start;
        cp_board_box_point(&track.box, track.start);
        cp_board_box_point(&track.box, track.end);
    }
    cp_board_box_grow(&track.box, ((int64_t)track.width + 1) / 2);
    cp_board_put_track(builder, &track);
}
