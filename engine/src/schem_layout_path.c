#include "schem_layout_path.h"
#include "text.h"

/* The parts of a wire that this file adds have their own numbers, so that each
 * element keeps its identifier. */
enum {
    PART_JOINT = 40,
    PART_LOOP = 41,
    FIELD_STEP = 1905000,
    FIELD_HALF = 952500,
    SIDE_LEFT = 0,
    SIDE_RIGHT = 1,
    ANGLE_RIGHT = 0,
    ANGLE_LEFT = 180
};

/* One path in work. start and end are the elements of its last stage. links
 * counts the joints, the feedback wires and the ports. */
typedef struct {
    const CpPathSet *set;
    CpPath *path;
    CpLayout *out;
    CpSchemError *error;
    CpLayoutMark first;
    CpLayoutMark first_end;
    CpLayoutMark start;
    CpSchemBox box;
    size_t links;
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

/* Pins */

static bool drives(CpPinType type)
{
    return (bool)(type == CP_PIN_OUTPUT || type == CP_PIN_TRI_STATE
                  || type == CP_PIN_OPEN_COLLECTOR
                  || type == CP_PIN_OPEN_EMITTER);
}

static const CpSchemPart *part_of(const CpPathSet *s, size_t component)
{
    return &s->design->parts[s->design->components[component].part];
}

static CpPathPin take_pin(const CpPathSet *s, size_t component, size_t index) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSchematic *d = s->design;
    const CpSchemPart *part = part_of(s, component);
    CpPathPin out;
    out.pin = &d->symbol_pins[part->symbol_pin_start + index];
    const int graph = cp_schem_graph_pin(d, component,
        d->record_pins[out.pin->record].number);
    const int net = graph < 0 ? CP_SCHEM_NONE : d->graph.pins[graph].net_index;
    out.net = net < 0 ? CP_SCHEM_NONE
        : cp_schem_local_net(d, &d->sheets[s->sheet], (size_t)net);
    out.signal = (bool)(out.net >= 0 && !s->rails[net]);
    out.drives = drives(out.pin->type);
    return out;
}

static void find_driven(CpPathSet *s, size_t component)
{
    const size_t count = part_of(s, component)->symbol_pin_count;
    for (size_t i = 0U; i < count; ++i) {
        const CpPathPin pin = take_pin(s, component, i);
        if (pin.net >= 0 && pin.drives) {
            s->driven[pin.net] = true;
        }
    }
}

void cp_path_start(CpPathSet *set)
{
    const CpSchematic *d = set->design;
    for (size_t i = 0U; i < d->graph.component_count; ++i) {
        if (d->components[i].instance == d->sheets[set->sheet].first) {
            find_driven(set, i);
        }
    }
}

void cp_path_add_unit(CpPathSet *set, size_t component, unsigned unit)
{
    const size_t count = part_of(set, component)->symbol_pin_count;
    if (set->unit_count >= sizeof set->units / sizeof set->units[0]
        || count > sizeof set->pins / sizeof set->pins[0] - set->pin_count) {
        return;
    }
    CpPathUnit own = {component, unit, false, set->pin_count, 0U};
    for (size_t i = 0U; i < count; ++i) {
        const CpPathPin pin = take_pin(set, component, i);
        if (pin.pin->unit == 0U || pin.pin->unit == unit) {
            set->pins[own.first + own.count] = pin;
            own.count++;
        }
    }
    set->pin_count += own.count;
    set->units[set->unit_count] = own;
    set->unit_count++;
}

/* True if the unit gives this net at the right side, or takes it at the left
 * side. A net that the unit gives and takes is a feedback. */
static bool has_side(const CpPathSet *s, const CpPathUnit *u, int net,
                     bool gives)
{
    const unsigned angle = gives ? (unsigned)ANGLE_LEFT : (unsigned)ANGLE_RIGHT;
    for (size_t i = 0U; i < u->count; ++i) {
        const CpPathPin *pin = &s->pins[u->first + i];
        if (pin->net == net && pin->signal && pin->drives == gives
            && pin->pin->angle == angle) {
            return true;
        }
    }
    return false;
}

/* The next net after last, in the order of the pins, that the unit gives or
 * takes. index is the place of the search. */
static int next_net(const CpPathSet *s, const CpPathUnit *u, bool gives,
                    size_t *index)
{
    while (*index < u->count) {
        const CpPathPin *pin = &s->pins[u->first + *index];
        *index += 1U;
        if (pin->signal && pin->drives == gives
            && has_side(s, u, pin->net, gives)
            && (gives || !has_side(s, u, pin->net, true))) {
            return pin->net;
        }
    }
    return CP_SCHEM_NONE;
}

static bool takes(const CpPathSet *s, const CpPathUnit *u, int net)
{
    return (bool)(has_side(s, u, net, false) && !has_side(s, u, net, true));
}

/* True if the unit takes a net of a part of this set. */
static bool takes_from(const CpPathSet *s, const CpPathUnit *u,
                       const CpBankSet *bank, size_t owner)
{
    size_t i = 0U;
    while (i < bank->part_count
           && !(bank->parts[i].set == owner
                && (takes(s, u, bank->parts[i].nets[0])
                    || takes(s, u, bank->parts[i].nets[1])))) {
        i++;
    }
    return (bool)(i < bank->part_count);
}

void cp_path_mark_feedback(const CpPathSet *set, CpBankSet *bank)
{
    for (size_t i = 0U; i < bank->part_count; ++i) {
        const CpBankPart *part = &bank->parts[i];
        const bool driven = (bool)(part->nets[0] >= 0
                                   && set->driven[part->nets[0]]);
        for (size_t k = 0U; k < set->unit_count && driven; ++k) {
            bank->late[i] = (bool)(bank->late[i]
                || (has_side(set, &set->units[k], part->nets[0], true)
                    && takes_from(set, &set->units[k], bank, part->set)));
        }
    }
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
    return cp_bank_entry(s->bank, &s->ranges[range], s->design, s->rails);
}

/* A free stage that takes the net from the left, or that gives it. */
static bool find_stage(const CpPathSet *s, int net, bool gives,
                       CpPathStage *out)
{
    for (size_t i = 0U; i < s->unit_count; ++i) {
        const CpPathUnit *u = &s->units[i];
        if (!u->used && has_side(s, u, net, gives)
            && (gives || !has_side(s, u, net, true))) {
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
        if (!s->range_used[i] && match) {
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
    for (int net = next_net(s, u, false, &index); net >= 0;
         net = next_net(s, u, false, &index)) {
        if (find_stage(s, net, true, out)
            && (!out->bank || !has_side(s, u, entry_of(s, out->at), true))) {
            return true;
        }
    }
    return false;
}

static bool after_unit(const CpPathSet *s, size_t unit, CpPathStage *out)
{
    size_t index = 0U;
    for (int net = next_net(s, &s->units[unit], true, &index); net >= 0;
         net = next_net(s, &s->units[unit], true, &index)) {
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
        int net = s->units[i].used ? CP_SCHEM_NONE
            : next_net(s, &s->units[i], false, &index);
        while (net >= 0 && (net == entry
                   || !cp_bank_has(s->bank, &s->ranges[range], net))) {
            net = next_net(s, &s->units[i], false, &index);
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

/* The area of all elements from the mark. */
static CpSchemBox area_of(const Draw *w, const CpLayoutMark *from)
{
    const CpLayout *l = w->out;
    CpSchemBox box = {1, 0, 0, 0};
    for (size_t i = from->item; i < l->item_count; ++i) {
        cover_unit(w, &l->items[i], &box);
    }
    for (size_t i = from->wire; i < l->wire_count; ++i) {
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
        cover(&box, &own);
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
    return cp_layout_add_junction(l, &dot);
}

static bool put_feedback(Draw *w, const CpPathUnit *u)
{
    size_t index = 0U;
    const int net = next_net(w->set, u, true, &index);
    if (net < 0 || !has_side(w->set, u, net, false)) {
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
    return (bool)(local->port && !w->set->rails[local->net]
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

static bool put_stage(Draw *w, size_t index)
{
    const CpPathSet *s = w->set;
    const CpPathStage *stage = &w->path->stages[index];
    CpSchemBox area = {0, 0, 0, 0};
    if (stage->bank) {
        CpBankRange range = s->ranges[stage->at];
        range.through = (bool)(index + 1U == w->path->count
                               && goes_through(w));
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
    const CpSchemBox area = area_of(w, &w->start);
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

/* A signal comes in at the left end, so no output on the sheet gives it. It goes
 * out at the right end: from an output of the unit, from below a part of the
 * bank, or through the bank. */
static bool right_direction(const Draw *w, int net, size_t side) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpPathSet *s = w->set;
    const CpPathStage *last = &w->path->stages[w->path->count - 1U];
    if (side == (size_t)SIDE_LEFT) {
        return !s->driven[net];
    }
    return last->bank
        ? (bool)(net == last->link
                 || cp_bank_gives(s->bank, &s->ranges[last->at], net))
        : has_side(s, &s->units[last->at], net, true);
}

/* True if this label at the end of the path gets a port. */
static bool takes_port(const Draw *w, size_t index, size_t side) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpLayout *l = w->out;
    const CpLayoutLabel *label = &l->labels[index];
    const unsigned angle = side == (size_t)SIDE_LEFT ? (unsigned)ANGLE_LEFT
                                                     : (unsigned)ANGLE_RIGHT;
    if (label->port || label->angle != angle || !port_is_free(w, label->net)
        || !right_direction(w, (int)label->net, side)) {
        return false;
    }
    for (size_t i = w->first.label; i < l->label_count; ++i) {
        if (l->labels[i].port && l->labels[i].net == label->net) {
            return false;
        }
    }
    return true;
}

static bool put_port(Draw *w, size_t index, int64_t x) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpLayout *l = w->out;
    const CpLayoutLabel label = l->labels[index];
    CpLayoutItem item;
    cp_zero_bytes(&item, sizeof item);
    item.kind = CP_ITEM_PORT;
    item.index = label.net;
    item.x = x;
    item.y = label.y;
    size_t at = 0U;
    const CpSchemBox line = {item.x, item.y, label.x, label.y};
    if (!cp_layout_add_item(l, &item, &at)) {
        return false;
    }
    const CpLayoutOwner owner = {at, 0U, 0U};
    CpLayoutLabel port = {owner, label.net, item.x, item.y, label.angle, true};
    port.owner.part = 1U;
    w->links++;
    return (bool)(put_wire(w, &owner, 0U, &line)
                  && cp_layout_add_label(l, &port));
}

/* A port for each free signal at one end of the path. All ports of one end are
 * below each other, so the longest name gives the distance. */
static bool put_ports(Draw *w, size_t side, size_t from, size_t to) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpLayout *l = w->out;
    const bool left = (bool)(side == (size_t)SIDE_LEFT);
    const int64_t origin = l->items[left ? w->first.item : w->start.item].x;
    int64_t *lead = &w->path->lead[side];
    for (size_t i = from; i < to; ++i) {
        const CpLayoutLabel *label = &l->labels[i];
        const int64_t own = left ? origin - label->x : label->x - origin;
        if (takes_port(w, i, side)) {
            *lead = larger(*lead, own + up(cp_layout_text_width(
                w->set->design->nets[label->net].name)));
        }
    }
    const int64_t x = left ? origin - *lead : origin + *lead;
    for (size_t i = from; i < to; ++i) {
        if (takes_port(w, i, side) && !put_port(w, i, x)) {
            return false;
        }
    }
    return true;
}

/* The name of a net that goes through the last bank is before the bank. */
static void remove_second_name(const Draw *w)
{
    const size_t index = find_label(w->out, w->start.label, w->out->label_count,
        w->path->stages[w->path->count - 1U].link, (unsigned)ANGLE_RIGHT);
    if (index < w->out->label_count) {
        remove_label(w->out, index);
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
        w->box = area_of(w, &w->first);
        previous = w->start;
    }
    return true;
}

static bool put_path(Draw *w)
{
    w->first = cp_layout_mark(w->out);
    if (!put_stages(w)) {
        return false;
    }
    const bool through = goes_through(w);
    const size_t from = w->start.label;
    const size_t to = w->out->label_count;
    if (!put_ports(w, (size_t)SIDE_LEFT, w->first.label, w->first_end.label)
        || !put_ports(w, (size_t)SIDE_RIGHT, from, to)) {
        return false;
    }
    if (through) {
        remove_second_name(w);
    }
    w->box = area_of(w, &w->first);
    return true;
}

/* Trial */

/* Equal paths have the same banks and the same parts in the same order. */
static uint64_t sign_path(const CpPathSet *s, const CpPath *path)
{
    uint64_t hash = 1469598103934665603ULL;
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

/* Compare the drawing alone with the rules, on the largest paper. */
static bool obeys(const Draw *w)
{
    CpLayout *l = w->out;
    const CpLayoutMark end = cp_layout_mark(l);
    cp_layout_shift(l, &w->first, &end,
        up(l->frame.page.left - w->box.left),
        up(l->frame.page.top - w->box.top));
    return cp_layout_check(w->set->design, w->set->sheet, l, w->error);
}

/* Draw the path alone. A path must join something. */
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
    cp_layout_start(w.out, (size_t)CP_LAYOUT_PAPERS - 1U);
    if (!put_path(&w) || w.links == 0U || !obeys(&w)) {
        return false;
    }
    path->box = w.box;
    path->signature = sign_path(s, path);
    for (size_t i = 0U; i < w.out->label_count; ++i) {
        if (w.out->labels[i].port) {
            s->ports[w.out->labels[i].net] = path->id;
        }
    }
    return true;
}

static void start_at(CpPathSet *s, const CpPathStage *stage)
{
    if (s->path_count >= sizeof s->paths / sizeof s->paths[0]) {
        return;
    }
    CpPath *path = &s->paths[s->path_count];
    for (size_t limit = s->max_stages; limit > 0U; limit /= 2U) {
        extend(s, path, stage, limit);
        path->id = (int)s->path_count + 1;
        if (try_path(s, path)) {
            s->path_count++;
            return;
        }
        for (size_t i = 0U; i < path->count; ++i) {
            set_used(s, &path->stages[i], false);
        }
    }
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

void cp_path_find(CpPathSet *set)
{
    if (set == NULL || set->design == NULL || set->bank == NULL
        || set->rails == NULL
        || set->max_stages > (size_t)CP_PATH_MAX_STAGES) {
        return;
    }
    set->path_count = 0U;
    for (size_t i = 0U; i < set->unit_count; ++i) {
        const CpPathStage stage = {false, i, CP_SCHEM_NONE};
        if (!set->units[i].used) {
            start_at(set, &stage);
        }
    }
    for (size_t i = 0U; i < set->range_count; ++i) {
        const CpPathStage stage = {true, i, CP_SCHEM_NONE};
        if (!set->range_used[i]) {
            start_at(set, &stage);
        }
    }
    for (size_t i = 0U; i < 2U * set->path_count * set->path_count; ++i) {
        const size_t at = i % (set->path_count * set->path_count);
        match_paths(&set->paths[at / set->path_count],
                    &set->paths[at % set->path_count]);
    }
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

bool cp_path_draw(const CpPathSet *set, size_t first, size_t count,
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
        w.out = layout;
        w.error = &error;
        if (!put_path(&w)) {
            return false;
        }
        const CpLayoutMark end = cp_layout_mark(layout);
        cp_layout_shift(layout, &w.first, &end, 0, dy);
        w.box.top += dy;
        w.box.bottom += dy;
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
