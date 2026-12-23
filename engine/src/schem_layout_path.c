#include "schem_layout_flow.h"
#include "schem_layout_route.h"
#include "schem_layout_side.h"
#include "text.h"

/* The parts of a wire that this file adds have their own numbers, so that each
 * element keeps its identifier. */
enum {
    PART_JOINT = 40,
    PART_LOOP = 41,
    MAX_PORTS = 256,
    /* The place of the first stage in the trial layout, on the grid. */
    TRIAL_X = 160 * CP_LAYOUT_PITCH,
    FAR = 48 * CP_LAYOUT_PITCH,
    TRIAL_Y = 130 * CP_LAYOUT_PITCH,
    FIELD_STEP = 1905000,
    FIELD_HALF = 952500,
    SIDE_LEFT = 0,
    SIDE_RIGHT = 1,
    ANGLE_RIGHT = 0,
    ANGLE_LEFT = 180,
    ANGLE_UP = 90
};

/* One path in work. start and end are the elements of its last stage. links
 * counts the joints, the feedback wires and the ports. */
typedef struct {
    CpPathSet *set;
    CpPath *path;
    CpLayout *out;
    CpSchemError *error;
    CpLayoutMark first;
    CpLayoutMark first_end;
    CpLayoutMark start;
    CpSchemBox box;
    size_t links;
    size_t loops;
} Draw;

static int64_t larger(int64_t a, int64_t b)
{
    return a > b ? a : b;
}

static int64_t up(int64_t value)
{
    int64_t steps = value / CP_LAYOUT_PITCH;
    return (steps * CP_LAYOUT_PITCH < value ? steps + 1 : steps)
        * CP_LAYOUT_PITCH;
}

/* Search */

static void set_used(CpPathSet *s, const CpPathStage *stage, bool used)
{
    if (stage->bank) {
        s->range_used[stage->at] = used;
    } else {
        s->units[stage->at].used = used;
    }
}

static int entry_of(const CpPathSet *s, size_t range)
{
    return s->ranges[range].entry;
}

/* A free stage that takes the net from the left, or that gives it. */
static bool find_stage(const CpPathSet *s, int net, bool gives,
                       CpPathStage *out)
{
    for (size_t i = 0U; i < s->unit_count; ++i) {
        const CpPathUnit *u = &s->units[i];
        if (!u->used && !u->side && cp_flow_side(s, u, net, gives)
            && (gives || !cp_flow_side(s, u, net, true))) {
            const CpPathStage stage = {false, i, net};
            *out = stage;
            return true;
        }
    }
    for (size_t i = 0U; i < s->range_count; ++i) {
        const int entry = entry_of(s, i);
        const bool match = gives
            ? (bool)(entry != net && cp_bank_has(s->bank, &s->ranges[i], net))
            : (bool)(entry == net);
        if (!s->range_used[i] && !s->range_side[i] && match) {
            const CpPathStage stage = {true, i, net};
            *out = stage;
            return true;
        }
    }
    return false;
}

/* A bank that starts at an output of the same unit is its feedback, for example
 * the resistors that set the gain. It comes after the unit. */
static bool before_unit(const CpPathSet *s, size_t unit, CpPathStage *out)
{
    const CpPathUnit *u = &s->units[unit];
    size_t index = 0U;
    for (int net = cp_flow_next(s, u, false, &index); net >= 0;
         net = cp_flow_next(s, u, false, &index)) {
        if (find_stage(s, net, true, out)
            && (!out->bank || !cp_flow_side(s, u, entry_of(s, out->at), true))) {
            return true;
        }
    }
    return false;
}

static bool after_unit(const CpPathSet *s, size_t unit, CpPathStage *out)
{
    size_t index = 0U;
    for (int net = cp_flow_next(s, &s->units[unit], true, &index); net >= 0;
         net = cp_flow_next(s, &s->units[unit], true, &index)) {
        if (find_stage(s, net, false, out)) {
            return true;
        }
    }
    return false;
}

/* The first free unit that takes a net of the bank other than its entry. */
static bool after_bank(const CpPathSet *s, size_t range, CpPathStage *out)
{
    const int entry = entry_of(s, range);
    for (size_t i = 0U; i < s->unit_count; ++i) {
        size_t index = 0U;
        int net = s->units[i].used || s->units[i].side ? CP_SCHEM_NONE
            : cp_flow_next(s, &s->units[i], false, &index);
        while (net >= 0 && (net == entry
                   || !cp_bank_has(s->bank, &s->ranges[range], net))) {
            net = cp_flow_next(s, &s->units[i], false, &index);
        }
        if (net >= 0) {
            const CpPathStage stage = {false, i, net};
            *out = stage;
            return true;
        }
    }
    return false;
}

static bool before(const CpPathSet *s, const CpPathStage *stage,
                   CpPathStage *out)
{
    if (!stage->bank) {
        return before_unit(s, stage->at, out);
    }
    const int entry = entry_of(s, stage->at);
    return (bool)(entry >= 0 && find_stage(s, entry, true, out)
                  && !out->bank);
}

/* Put the stage at the front. Its link belongs to the joint after it. */
static void add_front(CpPathSet *s, CpPath *path, const CpPathStage *stage)
{
    for (size_t i = path->count; i > 0U; --i) {
        path->stages[i] = path->stages[i - 1U];
    }
    path->stages[1].link = stage->link;
    path->stages[0] = *stage;
    path->stages[0].link = CP_SCHEM_NONE;
    path->count++;
    set_used(s, stage, true);
}

static void add_back(CpPathSet *s, CpPath *path, const CpPathStage *stage)
{
    path->stages[path->count] = *stage;
    path->count++;
    set_used(s, stage, true);
}

/* From this stage to the left up to the source, and then to the right. */
static void extend(CpPathSet *s, CpPath *path, const CpPathStage *stage,
                   size_t limit)
{
    CpPathStage next = {false, 0U, CP_SCHEM_NONE};
    cp_zero_bytes(path, sizeof *path);
    add_back(s, path, stage);
    while (path->count < limit && before(s, &path->stages[0], &next)) {
        add_front(s, path, &next);
    }
    while (path->count < limit) {
        const CpPathStage *last = &path->stages[path->count - 1U];
        if (!(last->bank ? after_bank(s, last->at, &next)
                         : after_unit(s, last->at, &next))) {
            break;
        }
        add_back(s, path, &next);
    }
}

/* Drawing */

static void cover(CpSchemBox *area, const CpSchemBox *box)
{
    if (area->left > area->right) {
        *area = *box;
        return;
    }
    area->left = box->left < area->left ? box->left : area->left;
    area->top = box->top < area->top ? box->top : area->top;
    area->right = larger(area->right, box->right);
    area->bottom = larger(area->bottom, box->bottom);
}

static void cover_unit(const Draw *w, const CpLayoutItem *item, CpSchemBox *box)
{
    const CpSchemBox own = cp_layout_item_box(w->set->design, item);
    cover(box, &own);
    if (item->kind == CP_ITEM_UNIT) {
        const CpSchemBox fields = {item->text_x, item->text_y - FIELD_HALF,
            item->text_x + cp_layout_field_width(w->set->design, w->set->sheet,
                                                 item->index),
            item->text_y + FIELD_STEP + FIELD_HALF};
        cover(box, &fields);
    }
}

/* The area of all elements from the mark. Without ports, the last wires and
 * the names of the ports do not count. */
static CpSchemBox area_of(const Draw *w, const CpLayoutMark *from, bool ports)
{
    const CpLayout *l = w->out;
    CpSchemBox box = {1, 0, 0, 0};
    for (size_t i = from->item; i < l->item_count; ++i) {
        if (ports || l->items[i].kind != CP_ITEM_PORT) {
            cover_unit(w, &l->items[i], &box);
        }
    }
    for (size_t i = from->wire; i < l->wire_count; ++i) {
        if (!ports && l->wires[i].owner.part == 0U
            && l->items[l->wires[i].owner.item].kind == CP_ITEM_PORT) {
            continue;
        }
        const CpSchemBox a = {l->wires[i].x1, l->wires[i].y1, l->wires[i].x1,
                              l->wires[i].y1};
        const CpSchemBox b = {l->wires[i].x2, l->wires[i].y2, l->wires[i].x2,
                              l->wires[i].y2};
        cover(&box, &a);
        cover(&box, &b);
    }
    for (size_t i = from->label; i < l->label_count; ++i) {
        const CpSchemBox own =
            cp_layout_label_box(w->set->design, &l->labels[i]);
        if (ports || !l->labels[i].port) {
            cover(&box, &own);
        }
    }
    return box;
}

/* The outer label of the net with this direction, or the label count. */
static size_t find_label(const CpLayout *l, size_t from, size_t to, int net, // NOLINT(bugprone-easily-swappable-parameters)
                         unsigned angle)
{
    size_t best = l->label_count;
    for (size_t i = from; i < to; ++i) {
        const CpLayoutLabel *label = &l->labels[i];
        if (label->port || (int)label->net != net || label->angle != angle) {
            continue;
        }
        const bool outer = (bool)(best == l->label_count
            || (angle == (unsigned)ANGLE_RIGHT
                    ? label->x > l->labels[best].x
                    : label->x < l->labels[best].x));
        best = outer ? i : best;
    }
    return best;
}

static void remove_label(CpLayout *l, size_t index)
{
    for (size_t i = index; i + 1U < l->label_count; ++i) {
        l->labels[i] = l->labels[i + 1U];
    }
    l->label_count--;
}

static bool put_wire(const Draw *w, const CpLayoutOwner *owner, unsigned part, // NOLINT(bugprone-easily-swappable-parameters)
                     const CpSchemBox *line)
{
    CpLayoutWire wire = {*owner, line->left, line->top, line->right,
                         line->bottom};
    wire.owner.part = part;
    return cp_layout_add_wire(w->out, &wire);
}

/* Feedback */

/* The limits of the pins at one side, in the direction of y: -1 is above the
 * body and 1 is below it. */
typedef struct {
    int64_t own[2];
    int64_t others[2];
    size_t count;
    bool blocked;
} Sides;

static void add_side(Sides *sides, const CpPathPin *pin, int net, int64_t sign) // NOLINT(bugprone-easily-swappable-parameters)
{
    const unsigned angle = pin->pin->angle;
    if (angle != (unsigned)ANGLE_RIGHT && angle != (unsigned)ANGLE_LEFT) {
        const unsigned way = sign > 0 ? 90U : 270U;
        sides->blocked = (bool)(sides->blocked || angle == way);
        return;
    }
    const size_t side = angle == (unsigned)ANGLE_RIGHT ? (size_t)SIDE_LEFT
                                                       : (size_t)SIDE_RIGHT;
    int64_t *place = pin->net == net ? &sides->own[side] : &sides->others[side];
    *place = larger(*place, -pin->pin->y * sign);
    sides->count += pin->net == net ? 1U : 0U;
}

/* A wire around the body can go from the pin at the left to the pin at the right
 * if no other pin is in its way. */
static bool loop_is_free(const CpPathSet *s, const CpPathUnit *u, int net,
                         int64_t sign)
{
    Sides sides = {{INT64_MIN, INT64_MIN}, {INT64_MIN, INT64_MIN}, 0U, false};
    for (size_t i = 0U; i < u->count; ++i) {
        add_side(&sides, &s->pins[u->first + i], net, sign);
    }
    return (bool)(!sides.blocked && sides.count == 2U
                  && sides.own[0] > sides.others[0]
                  && sides.own[1] > sides.others[1]);
}

/* The height of the loop. The fields go above it. */
static int64_t loop_line(const Draw *w, CpLayoutItem *item, int64_t sign)
{
    const CpSchemBox body = cp_layout_item_box(w->set->design, item);
    if (sign > 0) {
        return up(body.bottom + CP_LAYOUT_PITCH);
    }
    const int64_t line = -up(CP_LAYOUT_PITCH - body.top);
    const int64_t fields = line - CP_LAYOUT_GRID - FIELD_STEP - FIELD_HALF;
    item->text_y = item->text_y < fields ? item->text_y : fields;
    return line;
}

/* The wire from the output around the body back to the input. The label of the
 * output goes one step to the right, behind the junction. */
static bool put_loop(Draw *w, size_t left, size_t right, int64_t sign) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpLayout *l = w->out;
    const CpLayoutLabel in = l->labels[left];
    const CpLayoutLabel out = l->labels[right];
    const int64_t line = loop_line(w, &l->items[w->start.item], sign);
    const CpSchemBox lines[4] = {{in.x, in.y, in.x, line},
        {in.x, line, out.x, line}, {out.x, line, out.x, out.y},
        {out.x, out.y, out.x + CP_LAYOUT_PITCH, out.y}};
    for (unsigned i = 0U; i < 4U; ++i) {
        if (!put_wire(w, &out.owner, (unsigned)PART_LOOP + i, &lines[i])) {
            return false;
        }
    }
    CpLayoutPoint dot = {out.owner, out.x, out.y};
    dot.owner.part = PART_LOOP;
    l->labels[right].x += CP_LAYOUT_PITCH;
    remove_label(l, left);
    w->links++;
    w->loops++;
    return cp_layout_add_junction(l, &dot);
}

static bool put_feedback(Draw *w, const CpPathUnit *u)
{
    size_t index = 0U;
    const int net = cp_flow_next(w->set, u, true, &index);
    if (net < 0 || !cp_flow_side(w->set, u, net, false)) {
        return true;
    }
    const bool below = loop_is_free(w->set, u, net, 1);
    if (!below && !loop_is_free(w->set, u, net, -1)) {
        return true;
    }
    const size_t end = w->out->label_count;
    const size_t left = find_label(w->out, w->start.label, end, net,
                                   (unsigned)ANGLE_LEFT);
    const size_t right = find_label(w->out, w->start.label, end, net,
                                    (unsigned)ANGLE_RIGHT);
    return left == end || right == end ? true 
        : put_loop(w, left, right, below ? 1 : -1);
}

/* Stages */

/* The net has a port that no other path has. */
static bool port_is_free(const Draw *w, size_t net)
{
    const CpSchemLocalNet *local = &w->set->design->nets[net];
    const int owner = w->set->ports[net];
    return (bool)(local->port && (w->path->source
                                  || !w->set->rails[local->net])
                  && (owner == 0 || owner == w->path->id));
}

/* The input net of a bank at the right end goes through the bank to its port,
 * for example the output of an amplifier before the resistors of its gain. */
static bool goes_through(const Draw *w)
{
    const CpPathStage *last = &w->path->stages[w->path->count - 1U];
    return (bool)(last->bank && last->link >= 0
                  && port_is_free(w, (size_t)last->link));
}

/* The input port of a unit goes through a bank that is only on its net, for
 * example a pull resistor and a capacitor. */
static bool comes_through(const Draw *w)
{
    const CpPathSet *s = w->set;
    const CpPathStage *first = &w->path->stages[0];
    if (!first->bank || w->path->count < 2U || entry_of(s, first->at) >= 0) {
        return false;
    }
    const int net = w->path->stages[1].link;
    const CpBankRange *range = &s->ranges[first->at];
    return (bool)(!s->driven[net] && port_is_free(w, (size_t)net)
                  && !cp_flow_gives(s, range, net)
                  && cp_bank_starts(s->bank, range, net));
}

static bool put_stage(Draw *w, size_t index)
{
    const CpPathSet *s = w->set;
    const CpPathStage *stage = &w->path->stages[index];
    CpSchemBox area = {0, 0, 0, 0};
    if (stage->bank) {
        CpBankRange range = s->ranges[stage->at];
        const bool comes = (bool)(index == 0U && comes_through(w));
        range.entry = comes ? w->path->stages[1].link : range.entry;
        range.through = (bool)(comes || (index + 1U == w->path->count
                                         && goes_through(w)));
        return cp_bank_draw(s->bank, &range, s->design, w->out, &area);
    }
    const CpPathUnit *u = &s->units[stage->at];
    CpLayoutItem item;
    cp_zero_bytes(&item, sizeof item);
    item.kind = CP_ITEM_UNIT;
    item.index = u->component;
    item.unit = u->unit;
    return (bool)(cp_layout_cell(s->design, s->sheet, w->out, &item, &area,
                                 w->error)
                  && put_feedback(w, u));
}

/* Move the last stage so that its input is at the height of the output before
 * it, and join them with one wire. The name stays at the start of the wire. */
static bool put_joint(Draw *w, size_t index, const CpLayoutMark *previous)
{
    CpLayout *l = w->out;
    const int net = w->path->stages[index].link;
    const size_t from = find_label(l, previous->label, w->start.label, net,
                                   (unsigned)ANGLE_RIGHT);
    const size_t to = find_label(l, w->start.label, l->label_count, net,
                                 (unsigned)ANGLE_LEFT);
    if (from == l->label_count || to == l->label_count) {
        return false;
    }
    const CpLayoutLabel out = l->labels[from];
    const CpLayoutLabel in = l->labels[to];
    remove_label(l, to);
    const CpSchemBox area = area_of(w, &w->start, true);
    const int64_t need = w->box.right - out.x + CP_LAYOUT_PITCH
        + in.x - area.left;
    int64_t *space = &w->path->space[index];
    *space = larger(*space, up(larger(need, CP_LAYOUT_PITCH)));
    const CpLayoutMark end = cp_layout_mark(l);
    cp_layout_shift(l, &w->start, &end, out.x + *space - in.x, out.y - in.y);
    const CpSchemBox line = {out.x, out.y, out.x + *space, out.y};
    w->links++;
    return put_wire(w, &out.owner, (unsigned)PART_JOINT, &line);
}

/* Ports */

/* The place of one port: the net, its side, and the height of its wire. */
typedef struct {
    size_t net;
    size_t side;
    int64_t y;
} Port;

typedef struct {
    Port items[MAX_PORTS];
    size_t count;
} Ports;

/* A signal comes in at the left end, so no output on the sheet gives it. It goes
 * out at the right end: from an output of the unit, from the bank, or through
 * the bank. */
static bool right_direction(const Draw *w, const CpLayoutLabel *label,
                            size_t side)
{
    const CpPathSet *s = w->set;
    const CpPathStage *last = &w->path->stages[w->path->count - 1U];
    const int net = (int)label->net;
    if (side == (size_t)SIDE_LEFT) {
        return !s->driven[net];
    }
    if (!last->bank) {
        return cp_flow_side(s, &s->units[last->at], net, true);
    }
    return net == last->link
        ? (bool)(label->owner.part == (unsigned)CP_BANK_LABEL_THROUGH)
        : cp_flow_gives(s, &s->ranges[last->at], net);
}

/* The first item of the end stage at this side. */
static int64_t origin_of(const Draw *w, size_t side)
{
    return w->out->items[side == (size_t)SIDE_LEFT ? w->first.item
                                                   : w->start.item].x;
}

/* The longest name of a side gives the distance of its ports, so that a port is
 * not on the name of the wire above or below it. x is the start of the name. */
static void add_lead(const Draw *w, size_t side, size_t net, int64_t x) // NOLINT(bugprone-easily-swappable-parameters)
{
    const bool left = (bool)(side == (size_t)SIDE_LEFT);
    const int64_t origin = origin_of(w, side);
    int64_t *lead = &w->path->lead[side];
    *lead = larger(*lead, (left ? origin - x : x - origin)
        + up(cp_layout_text_width(w->set->design->nets[net].name)));
}

/* A net has one port. */
static void add_port(Ports *ports, const Port *port)
{
    for (size_t i = 0U; i < ports->count; ++i) {
        if (ports->items[i].net == port->net) {
            return;
        }
    }
    if (ports->count >= (size_t)MAX_PORTS) {
        return;
    }
    ports->items[ports->count] = *port;
    ports->count++;
}

/* A regulator can have its input at the top. One port can be at this height. */
static bool comes_from_top(const Draw *w, const CpLayoutLabel *label,
                           const Ports *ports)
{
    size_t i = 0U;
    while (i < ports->count && ports->items[i].y != label->y) {
        i++;
    }
    return (bool)(w->path->source && label->angle == (unsigned)ANGLE_UP
                  && i == ports->count);
}

/* The names at one end of the path that get a port. */
static void find_ports(const Draw *w, size_t side, Ports *ports)
{
    const CpLayout *l = w->out;
    const bool left = (bool)(side == (size_t)SIDE_LEFT);
    const size_t from = left ? w->first.label : w->start.label;
    const size_t to = left ? w->first_end.label : l->label_count;
    for (size_t i = from; i < to; ++i) {
        const CpLayoutLabel *label = &l->labels[i];
        const Port port = {label->net, side, label->y};
        if (label->angle != (left ? (unsigned)ANGLE_LEFT
                                  : (unsigned)ANGLE_RIGHT)
            && !(left && comes_from_top(w, label, ports))) {
            continue;
        }
        add_lead(w, side, label->net, label->x);
        if (port_is_free(w, label->net) && right_direction(w, label, side)) {
            add_port(ports, &port);
        }
    }
}

/* The pins at the left of a connector at the side of the path. */
static void find_side_ports(const Draw *w, const CpLayoutItem *item,
                            const CpPathSide *side, Ports *ports)
{
    const CpPathSet *s = w->set;
    const CpPathUnit *u = &s->units[side->at];
    for (size_t i = 0U; i < u->count && !side->bank; ++i) {
        const CpPathPin *pin = &s->pins[u->first + i];
        if (pin->pin->angle == (unsigned)ANGLE_RIGHT && pin->net >= 0
            && port_is_free(w, (size_t)pin->net) && !s->driven[pin->net]) {
            const Port port = {(size_t)pin->net, (size_t)SIDE_LEFT,
                               item->y - pin->pin->y};
            add_lead(w, port.side, port.net, item->x + pin->pin->x);
            add_port(ports, &port);
        }
    }
}

/* The outer end of the wires of the net at this height. */
static bool find_end(const Draw *w, const Port *port, int64_t *x)
{
    const CpLayout *l = w->out;
    const bool left = (bool)(port->side == (size_t)SIDE_LEFT);
    bool found = false;
    for (size_t i = 0U; i < l->wire_count; ++i) {
        const CpLayoutWire *wire = &l->wires[i];
        if (cp_layout_owner_net(w->set->design, w->set->sheet, l, &wire->owner)
            != (int)port->net) {
            continue;
        }
        const int64_t ends[2][2] = {{wire->x1, wire->y1}, {wire->x2, wire->y2}};
        for (size_t e = 0U; e < 2U; ++e) {
            const bool outer = (bool)(!found || (left ? ends[e][0] < *x
                                                      : ends[e][0] > *x));
            *x = ends[e][1] == port->y && outer ? ends[e][0] : *x;
            found = (bool)(found || ends[e][1] == port->y);
        }
    }
    return found;
}

static size_t ends_at(const CpLayout *l, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t count = 0U;
    for (size_t i = 0U; i < l->wire_count; ++i) {
        const CpLayoutWire *w = &l->wires[i];
        count += (w->x1 == x && w->y1 == y) || (w->x2 == x && w->y2 == y)
            ? 1U : 0U;
    }
    return count;
}

static bool put_port(Draw *w, const Port *port, int64_t x)
{
    CpLayout *l = w->out;
    const bool left = (bool)(port->side == (size_t)SIDE_LEFT);
    CpLayoutItem item;
    int64_t end = 0;
    size_t at = 0U;
    if (!find_end(w, port, &end)) {
        return false;
    }
    cp_zero_bytes(&item, sizeof item);
    item.kind = CP_ITEM_PORT;
    item.index = port->net;
    item.x = x;
    item.y = port->y;
    const CpSchemBox line = {item.x, item.y, end, item.y};
    const bool dot = (bool)(ends_at(l, end, item.y) > 1U);
    if (!cp_layout_add_item(l, &item, &at)) {
        return false;
    }
    const CpLayoutOwner owner = {at, 0U, 0U};
    const CpLayoutPoint point = {owner, end, item.y};
    CpLayoutLabel name = {owner, port->net, item.x, item.y,
        left ? (unsigned)ANGLE_LEFT : (unsigned)ANGLE_RIGHT, true};
    name.owner.part = 1U;
    w->links++;
    return (bool)(put_wire(w, &owner, 0U, &line)
                  && (!dot || cp_layout_add_junction(l, &point))
                  && cp_layout_add_label(l, &name));
}

/* The ports are far away while the other parts come to their wires. */
static bool put_far_ports(Draw *w, const Ports *ports)
{
    for (size_t i = 0U; i < ports->count; ++i) {
        const size_t side = ports->items[i].side;
        const int64_t x = origin_of(w, side)
            + (side == (size_t)SIDE_LEFT ? -(int64_t)FAR : (int64_t)FAR);
        if (!put_port(w, &ports->items[i], x)) {
            return false;
        }
    }
    return true;
}

/* Move a port with the end of its wire. */
static void move_port(Draw *w, size_t item, int64_t x)
{
    CpLayout *l = w->out;
    const int64_t old = l->items[item].x;
    l->items[item].x = x;
    for (size_t i = 0U; i < l->wire_count; ++i) {
        CpLayoutWire *wire = &l->wires[i];
        wire->x1 = wire->owner.item == item && wire->x1 == old ? x : wire->x1;
    }
    for (size_t i = 0U; i < l->label_count; ++i) {
        CpLayoutLabel *label = &l->labels[i];
        label->x = label->owner.item == item ? x : label->x;
    }
}

/* The ports come to one line at each side, farther out than all other parts of
 * the path. first is the first port that is not far away. */
static bool put_ports(Draw *w, const Ports *ports, const CpLayoutMark *inner,
                      size_t first)
{
    const CpLayout *l = w->out;
    /* A name of the stages can move to a new wire, so all names count. */
    CpLayoutMark from = *inner;
    from.label = 0U;
    const CpSchemBox box = area_of(w, &from, false);
    int64_t x[2] = {0, 0};
    for (size_t side = 0U; side < 2U; ++side) {
        const int64_t origin = origin_of(w, side);
        const int64_t own = side == (size_t)SIDE_LEFT ? origin - box.left
                                                      : box.right - origin;
        int64_t *lead = &w->path->lead[side];
        *lead = box.left > box.right ? *lead
            : larger(*lead, up(own) + CP_LAYOUT_PITCH);
        x[side] = side == (size_t)SIDE_LEFT ? origin - *lead : origin + *lead;
    }
    const size_t items = l->item_count;
    for (size_t i = inner->item; i < items; ++i) {
        if (l->items[i].kind == CP_ITEM_PORT) {
            move_port(w, i, x[l->items[i].x < l->items[w->first.item].x
                                  ? SIDE_LEFT : SIDE_RIGHT]);
        }
    }
    for (size_t i = first; i < ports->count; ++i) {
        if (!put_port(w, &ports->items[i], x[ports->items[i].side])) {
            return false;
        }
    }
    return true;
}

/* The name of a net that goes through a bank is at the joint, so the wire to its
 * port does not have the name again. */
static void remove_second_name(const Draw *w, int net, unsigned part) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpLayout *l = w->out;
    int64_t y = INT64_MIN;
    size_t names = 0U;
    for (size_t i = w->first.label; i < l->label_count; ++i) {
        const bool own = (bool)((int)l->labels[i].net == net);
        y = l->labels[i].port && own ? l->labels[i].y : y;
        names += own && !l->labels[i].port ? 1U : 0U;
    }
    for (size_t i = w->first.label; i < l->label_count && names > 1U; ++i) {
        const CpLayoutLabel *label = &l->labels[i];
        if (!label->port && (int)label->net == net && label->y == y
            && label->owner.part == part) {
            remove_label(l, i);
            return;
        }
    }
}

/* Path */

static bool put_stages(Draw *w)
{
    CpLayoutMark previous = w->first;
    for (size_t i = 0U; i < w->path->count; ++i) {
        w->start = cp_layout_mark(w->out);
        if (!put_stage(w, i)
            || (i > 0U && !put_joint(w, i, &previous))) {
            return false;
        }
        w->first_end = i == 0U ? cp_layout_mark(w->out) : w->first_end;
        w->box = area_of(w, &w->first, true);
        previous = w->start;
    }
    return true;
}

/* Join the names that are more than one time in the stages, for example the
 * feedback of an amplifier with a gain. */
static void join_names(Draw *w)
{
    const CpLayout *l = w->out;
    const CpPathSet *s = w->set;
    for (size_t i = 0U; i < s->design->sheets[s->sheet].net_count; ++i) {
        const size_t net = s->design->sheets[s->sheet].net_start + i;
        size_t count = 0U;
        for (size_t k = 0U; k < l->label_count; ++k) {
            count += l->labels[k].net == net ? 1U : 0U;
        }
        if (count > 1U && !s->rails[s->design->nets[net].net]) {
            const size_t wires = l->wire_count;
            (void)cp_route_net(s->design, s->sheet, w->out, net);
            w->links += l->wire_count > wires ? 1U : 0U;
        }
    }
}

static bool put_sides(Draw *w, Ports *ports)
{
    for (size_t i = 0U; i < w->path->side_count; ++i) {
        const CpPathSide *side = &w->path->sides[i];
        const size_t item = w->out->item_count;
        if (!cp_side_put(w->set, w->path, side)) {
            return false;
        }
        w->links++;
        find_side_ports(w, &w->out->items[item], side, ports);
    }
    return true;
}

/* Draw the path alone in the trial layout, far from the edges of the page. */
static bool put_path(Draw *w)
{
    Ports ports;
    ports.count = 0U;
    cp_layout_start(w->out, (size_t)CP_LAYOUT_PAPERS - 1U);
    w->first = cp_layout_mark(w->out);
    if (!put_stages(w)) {
        return false;
    }
    const bool through = goes_through(w);
    const CpLayoutMark inner = cp_layout_mark(w->out);
    cp_layout_shift(w->out, &w->first, &inner, TRIAL_X, TRIAL_Y);
    find_ports(w, (size_t)SIDE_LEFT, &ports);
    find_ports(w, (size_t)SIDE_RIGHT, &ports);
    const size_t count = ports.count;
    if (!put_far_ports(w, &ports)) {
        return false;
    }
    join_names(w);
    if (!put_sides(w, &ports) || !put_ports(w, &ports, &inner, count)) {
        return false;
    }
    if (through) {
        remove_second_name(w, w->path->stages[w->path->count - 1U].link,
                           (unsigned)CP_BANK_LABEL_THROUGH);
    }
    if (comes_through(w)) {
        remove_second_name(w, w->path->stages[1].link,
                           (unsigned)CP_BANK_LABEL_LEFT);
    }
    w->box = area_of(w, &w->first, true);
    return true;
}

/* Trial */

/* Equal paths have the same banks and the same parts in the same order, and the
 * same number of feedback wires. A part at the side of one of them does not
 * count, so that all channels stay below each other. */
static uint64_t sign_path(const CpPathSet *s, const CpPath *path,
                          size_t loops)
{
    uint64_t hash = 1469598103934665603ULL + loops;
    for (size_t i = 0U; i < path->count; ++i) {
        const CpPathStage *stage = &path->stages[i];
        const uint64_t own = stage->bank ? s->ranges[stage->at].signature
            : (uint64_t)s->design->components[
                  s->units[stage->at].component].part;
        const uint64_t values[] = {stage->bank ? 1U : 0U, own};
        cp_hash_fnv1a_update(&hash, (const unsigned char *)values,
                             sizeof values);
    }
    return hash;
}

/* The path takes the ports of its drawing. */
static void take_ports(CpPathSet *s, const CpPath *path)
{
    for (size_t i = 0U; i < sizeof s->ports / sizeof s->ports[0]; ++i) {
        s->ports[i] = s->ports[i] == path->id ? 0 : s->ports[i];
    }
    for (size_t i = 0U; i < s->trial.label_count; ++i) {
        if (s->trial.labels[i].port) {
            s->ports[s->trial.labels[i].net] = path->id;
        }
    }
}

/* Draw the path alone and compare it with the rules. */
static bool try_path(CpPathSet *s, CpPath *path)
{
    CpSchemError error;
    Draw w;
    cp_zero_bytes(&error, sizeof error);
    cp_zero_bytes(&w, sizeof w);
    w.set = s;
    w.path = path;
    w.out = &s->trial;
    w.error = &error;
    if (!put_path(&w) || !cp_layout_check(s->design, s->sheet, w.out, &error)) {
        return false;
    }
    path->alone = (bool)(w.links == 0U);
    path->box = w.box;
    path->signature = sign_path(s, path, w.loops);
    return true;
}

/* The only device of a sheet that gives a supply. */
static bool is_source(const CpPathSet *s, const CpPath *path)
{
    size_t devices = 0U;
    for (size_t i = 0U; i < s->unit_count; ++i) {
        devices += s->units[i].side ? 0U : 1U;
    }
    if (devices != 1U || path->count != 1U || path->stages[0].bank) {
        return false;
    }
    const CpPathUnit *u = &s->units[path->stages[0].at];
    size_t i = 0U;
    while (i < u->count
           && s->pins[u->first + i].pin->type != CP_PIN_POWER_OUT) {
        i++;
    }
    return (bool)(!u->side && i < u->count);
}

/* A path must join something. A unit alone waits for a part at its side. */
static void start_at(CpPathSet *s, const CpPathStage *stage)
{
    if (s->path_count >= sizeof s->paths / sizeof s->paths[0]) {
        return;
    }
    CpPath *path = &s->paths[s->path_count];
    for (size_t limit = s->max_stages; limit > 0U; limit /= 2U) {
        extend(s, path, stage, limit);
        path->id = s->last_id + 1;
        path->source = is_source(s, path);
        const bool unit = (bool)(!stage->bank && !s->units[stage->at].side);
        if (try_path(s, path) && (!path->alone || (unit && limit == 1U))) {
            take_ports(s, path);
            s->last_id = path->id;
            s->path_count++;
            return;
        }
        for (size_t i = 0U; i < path->count; ++i) {
            set_used(s, &path->stages[i], false);
        }
    }
}

/* Parts at the side */

static bool attach_to(CpPathSet *s, CpPath *path, const CpPathSide *part)
{
    const CpPath before = *path;
    CpPathSide side = *part;
    if (path->side_count >= (size_t)CP_PATH_MAX_SIDES
        || !cp_side_select(s, path, part, &side)) {
        return false;
    }
    path->sides[path->side_count] = side;
    path->side_count++;
    if (!try_path(s, path)) {
        *path = before;
        return false;
    }
    take_ports(s, path);
    if (side.bank) {
        s->range_used[side.at] = true;
    } else {
        s->units[side.at].used = true;
    }
    return true;
}

static void attach(CpPathSet *s, const CpPathSide *part)
{
    size_t i = 0U;
    while (i < s->path_count && !attach_to(s, &s->paths[i], part)) {
        i++;
    }
}

/* The small parts come first, so that they are near the path. */
static void attach_all(CpPathSet *s)
{
    for (size_t i = 0U; i < s->range_count; ++i) {
        const CpPathSide part = {true, i, CP_SCHEM_NONE};
        if (!s->range_used[i]) {
            attach(s, &part);
        }
    }
    for (size_t i = 0U; i < s->unit_count; ++i) {
        const CpPathSide part = {false, i, CP_SCHEM_NONE};
        if (!s->units[i].used && s->units[i].side) {
            attach(s, &part);
        }
    }
}

/* Remove each unit that is still alone, so that it is free again. */
static void remove_alone(CpPathSet *s)
{
    size_t count = 0U;
    for (size_t i = 0U; i < s->path_count; ++i) {
        const CpPath path = s->paths[i];
        if (path.alone) {
            set_used(s, &path.stages[0], false);
        } else {
            s->paths[count] = path;
            count++;
        }
    }
    s->path_count = count;
}

static bool equal_paths(const CpPath *a, const CpPath *b)
{
    return (bool)(a->signature == b->signature && a->count == b->count);
}

/* Give both paths the longer wires and the space of the higher one. */
static void match_paths(CpPath *a, CpPath *b)
{
    if (!equal_paths(a, b)) {
        return;
    }
    for (size_t i = 0U; i < a->count; ++i) {
        a->space[i] = larger(a->space[i], b->space[i]);
        b->space[i] = a->space[i];
    }
    for (size_t i = 0U; i < 2U; ++i) {
        a->lead[i] = larger(a->lead[i], b->lead[i]);
        b->lead[i] = a->lead[i];
    }
    a->box.top = a->box.top < b->box.top ? a->box.top : b->box.top;
    a->box.bottom = larger(a->box.bottom, b->box.bottom);
    b->box.top = a->box.top;
    b->box.bottom = a->box.bottom;
}

static void move_path(CpPathSet *s, size_t from, size_t to) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpPath moved = s->paths[from];
    for (size_t i = from; i > to; --i) {
        s->paths[i] = s->paths[i - 1U];
    }
    s->paths[to] = moved;
}

/* Move the paths that are equal to the first one behind it. Return their end. */
static size_t gather(CpPathSet *s, size_t first)
{
    size_t next = first + 1U;
    for (size_t i = next; i < s->path_count; ++i) {
        if (equal_paths(&s->paths[first], &s->paths[i])) {
            move_path(s, i, next);
            next++;
        }
    }
    return next;
}

/* Start with the devices, then the banks. A unit that belongs to a side is a path
 * of its own only after no other path takes it. */
static void start_all(CpPathSet *s, bool side)
{
    for (size_t i = 0U; i < s->unit_count; ++i) {
        const CpPathStage stage = {false, i, CP_SCHEM_NONE};
        if (!s->units[i].used && s->units[i].side == side) {
            start_at(s, &stage);
        }
    }
    for (size_t i = 0U; i < s->range_count && !side; ++i) {
        const CpPathStage stage = {true, i, CP_SCHEM_NONE};
        if (!s->range_used[i] && !s->range_side[i]) {
            start_at(s, &stage);
        }
    }
}

/* Equal paths get equal lengths. A path that does not obey the rules with them
 * keeps its own ones. */
static void match_all(CpPathSet *s)
{
    for (size_t i = 0U; i < 2U * s->path_count * s->path_count; ++i) {
        const size_t at = i % (s->path_count * s->path_count);
        match_paths(&s->paths[at / s->path_count],
                    &s->paths[at % s->path_count]);
    }
    for (size_t i = 0U; i < s->path_count; ++i) {
        CpPath *path = &s->paths[i];
        CpPath trial = *path;
        if (!try_path(s, &trial)) {
            cp_zero_bytes(path->space, sizeof path->space);
            cp_zero_bytes(path->lead, sizeof path->lead);
            (void)try_path(s, path);
        }
    }
}

void cp_path_find(CpPathSet *set)
{
    if (set == NULL || set->design == NULL || set->bank == NULL
        || set->rails == NULL
        || set->max_stages > (size_t)CP_PATH_MAX_STAGES) {
        return;
    }
    set->path_count = 0U;
    set->last_id = 0;
    start_all(set, false);
    if (set->with_sides) {
        attach_all(set);
    }
    remove_alone(set);
    start_all(set, true);
    match_all(set);
    for (size_t i = 0U; i < set->path_count; i = gather(set, i)) {
        /* Each turn takes at least one path. */
    }
}

size_t cp_path_rows(const CpPathSet *set, size_t first)
{
    size_t count = 1U;
    while (first + count < set->path_count
           && count < (size_t)CP_PATH_MAX_ROWS
           && equal_paths(&set->paths[first], &set->paths[first + count])) {
        count++;
    }
    return count;
}

bool cp_path_draw(CpPathSet *set, size_t first, size_t count,
                  CpLayout *layout, CpSchemBox *area)
{
    CpSchemError error;
    CpSchemBox all = {1, 0, 0, 0};
    int64_t dy = 0;
    if (set == NULL || layout == NULL || area == NULL
        || first + count > set->path_count) {
        return false;
    }
    cp_zero_bytes(&error, sizeof error);
    for (size_t i = 0U; i < count; ++i) {
        CpPath path = set->paths[first + i];
        Draw w;
        cp_zero_bytes(&w, sizeof w);
        w.set = set;
        w.path = &path;
        w.out = &set->trial;
        w.error = &error;
        if (!put_path(&w)) {
            return false;
        }
        const CpLayoutMark start = cp_layout_mark(layout);
        if (!cp_layout_append(layout, &set->trial)) {
            return false;
        }
        const CpLayoutMark end = cp_layout_mark(layout);
        cp_layout_shift(layout, &start, &end, -(int64_t)TRIAL_X,
                        dy - (int64_t)TRIAL_Y);
        w.box.left -= TRIAL_X;
        w.box.right -= TRIAL_X;
        w.box.top += dy - TRIAL_Y;
        w.box.bottom += dy - TRIAL_Y;
        cover(&all, &w.box);
        dy += up(path.box.bottom - path.box.top + CP_LAYOUT_PITCH);
    }
    *area = all;
    return true;
}

void cp_path_keep_ports(CpPathSet *set)
{
    for (size_t i = 0U; i < sizeof set->ports / sizeof set->ports[0]; ++i) {
        set->ports[i] = set->ports[i] > 0 ? CP_SCHEM_NONE : set->ports[i];
    }
}
