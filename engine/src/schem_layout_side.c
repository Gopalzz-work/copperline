#include "schem_layout_route.h"
#include "schem_layout_side.h"
#include "text.h"

enum {
    MAX_STEPS = 28,
    ROUNDS = 4,
    /* The new wires of a part and of a connector, first for a direct
     * connection and then for a longer one. */
    PART_WIRES = 2,
    UNIT_WIRES = 5,
    ANGLE_RIGHT = 0,
    ANGLE_LEFT = 180
};

/* A place under the wire has its pin at the end of an upright wire. */
typedef enum {
    PLACE_ABOVE = 0,
    PLACE_BELOW,
    PLACE_LEVEL,
    PLACE_UNDER
} Place;

/* The part in work. from is its first element. x and y are the end of its wire.
 * sign is the direction away from the path. top and bottom are the limits of the
 * wires of the path at this side. */
typedef struct {
    CpPathSet *set;
    CpLayout *layout;
    const CpPathSide *side;
    CpLayoutMark from;
    CpSchemBox box;
    CpLayoutLabel name;
    int64_t x;
    int64_t y;
    int64_t sign;
    int64_t start;
    int64_t line;
    int64_t top;
    int64_t bottom;
    Place place;
} Side;

/* Too large for the stack. One process runs one command. */
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static CpLayout saved_layout;

static int64_t up(int64_t value)
{
    int64_t steps = value / CP_LAYOUT_PITCH;
    return (steps * CP_LAYOUT_PITCH < value ? steps + 1 : steps)
        * CP_LAYOUT_PITCH;
}

static int64_t down(int64_t value)
{
    return -up(-value);
}

/* Nets */

static bool unit_has(const CpPathSet *s, size_t unit, int net) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpPathUnit *u = &s->units[unit];
    size_t i = 0U;
    while (i < u->count && s->pins[u->first + i].net != net) {
        i++;
    }
    return (bool)(i < u->count);
}

static bool part_has(const CpPathSet *s, bool bank, size_t at, int net) // NOLINT(bugprone-easily-swappable-parameters)
{
    return bank ? cp_bank_has(s->bank, &s->ranges[at], net)
                : unit_has(s, at, net);
}

static bool path_has(const CpPathSet *s, const CpPath *path, int net)
{
    for (size_t i = 0U; i < path->count; ++i) {
        if (part_has(s, path->stages[i].bank, path->stages[i].at, net)) {
            return true;
        }
    }
    for (size_t i = 0U; i < path->side_count; ++i) {
        if (part_has(s, path->sides[i].bank, path->sides[i].at, net)) {
            return true;
        }
    }
    return false;
}

static bool others_have(const CpPathSet *s, const CpPath *path, int net)
{
    size_t i = 0U;
    while (i < s->path_count && (s->paths[i].id == path->id
                                 || !path_has(s, &s->paths[i], net))) {
        i++;
    }
    return (bool)(i < s->path_count);
}

/* A supply is a net of the drawing only on a sheet of a regulator. */
static bool counts(const CpPathSet *s, const CpPath *path, int net)
{
    return (bool)(net >= 0 && (path->source
                               || !s->rails[s->design->nets[net].net]));
}

/* The net number index of a bank. */
static bool bank_net(const CpBankSet *bank, const CpBankRange *range,
                     size_t index, int *net)
{
    size_t left = index;
    size_t c = 0U;
    while (c < range->count
           && left >= 2U * bank->columns[range->first + c].count) {
        left -= 2U * bank->columns[range->first + c].count;
        c++;
    }
    if (c >= range->count) {
        return false;
    }
    const size_t own =
        bank->order[bank->columns[range->first + c].first + left / 2U];
    *net = bank->parts[own].nets[left % 2U];
    return true;
}

/* The next net of the part. index is the place of the search. */
static bool next_net(const CpPathSet *s, const CpPathSide *part, size_t *index,
                     int *net)
{
    const size_t at = *index;
    *index += 1U;
    if (part->bank) {
        return bank_net(s->bank, &s->ranges[part->at], at, net);
    }
    const CpPathUnit *u = &s->units[part->at];
    if (at >= u->count) {
        return false;
    }
    *net = s->pins[u->first + at].net;
    return true;
}

bool cp_side_select(const CpPathSet *set, const CpPath *path,
                    const CpPathSide *part, CpPathSide *out)
{
    size_t index = 0U;
    size_t shared = 0U;
    size_t missing = 0U;
    int net = CP_SCHEM_NONE;
    *out = *part;
    out->net = CP_SCHEM_NONE;
    while (next_net(set, part, &index, &net)) {
        if (!counts(set, path, net)) {
            continue;
        }
        if (path_has(set, path, net)) {
            out->net = shared == 0U ? net : out->net;
            shared++;
        } else if (others_have(set, path, net)) {
            return false;
        } else {
            missing++;
        }
    }
    /* A part between two supplies belongs to the path if both are there. */
    const bool supply = (bool)(shared > 0U
        && set->rails[set->design->nets[out->net].net]);
    return (bool)(shared > 0U && !(supply && part->bank && missing > 0U));
}

/* Place */

static bool is_flat(const CpLayoutLabel *label)
{
    return (bool)(label->angle == (unsigned)ANGLE_RIGHT
                  || label->angle == (unsigned)ANGLE_LEFT);
}

/* The name on the wire of the path where the part joins. A flat one shows the
 * direction of the wire. */
static size_t find_name(const Side *p)
{
    const CpLayout *l = p->layout;
    size_t steep = l->label_count;
    for (size_t i = 0U; i < p->from.label; ++i) {
        const CpLayoutLabel *label = &l->labels[i];
        if ((int)label->net != p->side->net || label->port) {
            continue;
        }
        if (is_flat(label)) {
            return i;
        }
        steep = steep == l->label_count ? i : steep;
    }
    return steep;
}

/* The wires of the same item at the same side. */
static bool find_lines(Side *p)
{
    const CpLayout *l = p->layout;
    const size_t at = find_name(p);
    if (at >= l->label_count) {
        return false;
    }
    const CpLayoutLabel *name = &l->labels[at];
    p->name = *name;
    p->sign = name->angle == (unsigned)ANGLE_RIGHT ? 1 : -1;
    p->start = name->x;
    p->line = name->y;
    p->top = name->y;
    p->bottom = name->y;
    for (size_t i = 0U; i < p->from.label; ++i) {
        const CpLayoutLabel *label = &l->labels[i];
        if (label->owner.item == name->owner.item
            && label->angle == name->angle && label->x == name->x) {
            p->top = label->y < p->top ? label->y : p->top;
            p->bottom = label->y > p->bottom ? label->y : p->bottom;
        }
    }
    return true;
}

static void remove_wire(CpLayout *l, size_t index)
{
    for (size_t i = index; i + 1U < l->wire_count; ++i) {
        l->wires[i] = l->wires[i + 1U];
    }
    l->wire_count--;
}

static void remove_label(CpLayout *l, size_t index)
{
    for (size_t i = index; i + 1U < l->label_count; ++i) {
        l->labels[i] = l->labels[i + 1U];
    }
    l->label_count--;
}

/* The first name of the net on the new part, or the label count. */
static size_t own_name(const Side *p)
{
    const CpLayout *l = p->layout;
    size_t i = p->from.label;
    while (i < l->label_count && (int)l->labels[i].net != p->side->net) {
        i++;
    }
    return i;
}

/* One column does not need the short flat wire with the name: its upright wire
 * goes to the wire of the path. */
static void trim(Side *p, size_t name)
{
    CpLayout *l = p->layout;
    for (size_t i = p->from.wire; i < l->wire_count; ++i) {
        const CpLayoutWire w = l->wires[i];
        if (w.y1 == w.y2 && w.x2 == p->x && w.y2 == p->y) {
            p->x = w.x1;
            remove_wire(l, i);
            remove_label(l, name);
            return;
        }
    }
}

static bool put_part(Side *p)
{
    const CpPathSet *s = p->set;
    CpSchemError error;
    cp_zero_bytes(&error, sizeof error);
    if (p->side->bank) {
        return cp_bank_draw(s->bank, &s->ranges[p->side->at], s->design,
                            p->layout, &p->box);
    }
    CpLayoutItem item;
    cp_zero_bytes(&item, sizeof item);
    item.kind = CP_ITEM_UNIT;
    item.index = s->units[p->side->at].component;
    item.unit = s->units[p->side->at].unit;
    if (!cp_layout_cell(s->design, s->sheet, p->layout, &item, &p->box,
                        &error)) {
        return false;
    }
    /* The fields are above the body, so that wires can go up from the pins. */
    CpLayoutItem *own = &p->layout->items[p->from.item];
    const CpSchemBox body = cp_layout_body_box(s->design, own);
    own->text_x = body.left <= body.right ? body.left : own->text_x;
    return true;
}

/* Draw the part at the origin and find how it comes to the wire. */
static bool prepare(Side *p)
{
    if (!put_part(p)) {
        return false;
    }
    const size_t name = own_name(p);
    if (name >= p->layout->label_count) {
        return false;
    }
    const CpLayoutLabel label = p->layout->labels[name];
    p->x = label.x;
    p->y = label.y;
    if (p->side->bank) {
        p->place = p->y * 2 > p->box.top + p->box.bottom ? PLACE_ABOVE
                                                         : PLACE_BELOW;
        if (p->set->ranges[p->side->at].count == 1U) {
            trim(p, name);
        }
        return true;
    }
    const bool faces = (bool)((label.angle == (unsigned)ANGLE_LEFT
                               && p->sign > 0)
                              || (label.angle == (unsigned)ANGLE_RIGHT
                                  && p->sign < 0));
    p->place = faces ? PLACE_LEVEL
        : !is_flat(&label) && label.angle == 270U ? PLACE_ABOVE : PLACE_BELOW;
    return true;
}

/* The distance to the place number step. */
static void find_shift(const Side *p, int step, int64_t *dx, int64_t *dy)
{
    const int64_t x = p->start + p->sign * (step + 1) * CP_LAYOUT_PITCH;
    if (p->place == PLACE_LEVEL) {
        *dx = x - p->x;
        *dy = p->line - p->y;
        return;
    }
    if (p->place == PLACE_UNDER) {
        *dx = x - p->x;
        *dy = up(p->bottom + CP_LAYOUT_PITCH - p->box.top);
        return;
    }
    if (p->side->bank || p->place == PLACE_ABOVE) {
        *dx = x - p->x;
        *dy = p->place == PLACE_ABOVE ? p->top - CP_LAYOUT_PITCH - p->y
                                      : p->bottom + CP_LAYOUT_PITCH - p->y;
        return;
    }
    *dx = down(x - p->box.right);
    *dy = up(p->bottom + CP_LAYOUT_PITCH - p->box.top);
}

/* The name of the wire is still at its place, or it was not flat. */
static bool keeps_name(const Side *p)
{
    const CpLayout *l = p->layout;
    size_t i = 0U;
    while (i < l->label_count
           && !(l->labels[i].net == p->name.net && !l->labels[i].port
                && l->labels[i].x == p->name.x && l->labels[i].y == p->name.y
                && l->labels[i].angle == p->name.angle)) {
        i++;
    }
    return (bool)(i < l->label_count
                  || !is_flat(&p->name));
}

/* Join the net of the place, and then the other nets of the part. The first
 * trials need a direct wire that does not move the name. */
static bool join_part(Side *p, const CpPath *path, size_t trial)
{
    const CpPathSet *s = p->set;
    const size_t wires = p->layout->wire_count;
    if (!cp_route_net(s->design, s->sheet, p->layout, (size_t)p->side->net)) {
        return false;
    }
    const size_t limit = p->side->bank || p->set->units[p->side->at].count == 1U
        ? (size_t)PART_WIRES : (size_t)UNIT_WIRES;
    if (p->layout->wire_count > wires + limit * (trial + 1U)
        || (trial == 0U && !keeps_name(p))) {
        return false;
    }
    size_t index = 0U;
    int net = CP_SCHEM_NONE;
    while (next_net(s, p->side, &index, &net)) {
        if (counts(s, path, net) && net != p->side->net) {
            (void)cp_route_net(s->design, s->sheet, p->layout, (size_t)net);
        }
    }
    return true;
}

static bool touches(const CpLayoutWire *w, const CpSchemBox *body)
{
    const bool beside = (bool)((w->x1 < body->left && w->x2 < body->left)
        || (w->x1 > body->right && w->x2 > body->right));
    const bool over = (bool)((w->y1 < body->top && w->y2 < body->top)
        || (w->y1 > body->bottom && w->y2 > body->bottom));
    return (bool)(!beside && !over);
}

/* The wires of the path are not on the body of the new part or on its edge. */
static bool item_clear(const Side *p, size_t item)
{
    const CpLayout *l = p->layout;
    const CpSchemBox body = cp_layout_body_box(p->set->design,
                                               &l->items[item]);
    size_t i = 0U;
    while (i < p->from.wire && !touches(&l->wires[i], &body)) {
        i++;
    }
    return (bool)(i == p->from.wire);
}

static bool is_clear(const Side *p)
{
    size_t i = p->from.item;
    while (i < p->layout->item_count && item_clear(p, i)) {
        i++;
    }
    return (bool)(i == p->layout->item_count);
}

static bool try_place(Side *p, const CpPath *path, int step, size_t trial) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpSchemError error;
    int64_t dx = 0;
    int64_t dy = 0;
    find_shift(p, step, &dx, &dy);
    const CpLayoutMark end = cp_layout_mark(p->layout);
    cp_layout_shift(p->layout, &p->from, &end, dx, dy);
    cp_zero_bytes(&error, sizeof error);
    return (bool)(cp_layout_check(p->set->design, p->set->sheet, p->layout,
                                  &error)
                  && is_clear(p) && join_part(p, path, trial));
}

/* The odd rounds are for a part that has no place in the line of the wire. */
static bool try_step(Side *p, const CpPath *path, int step)
{
    const int round = step / MAX_STEPS;
    if (round % 2 != 0) {
        if (p->place != PLACE_LEVEL) {
            return false;
        }
        p->place = PLACE_UNDER;
    }
    return try_place(p, path, step % MAX_STEPS, (size_t)(round / 2));
}

bool cp_side_put(CpPathSet *set, const CpPath *path, const CpPathSide *side)
{
    Side p;
    cp_zero_bytes(&p, sizeof p);
    p.set = set;
    p.layout = &set->trial;
    p.side = side;
    p.from = cp_layout_mark(p.layout);
    cp_layout_copy(&saved_layout, p.layout);
    if (!find_lines(&p)) {
        return false;
    }
    for (int step = 0; step < ROUNDS * MAX_STEPS; ++step) {
        if (prepare(&p) && try_step(&p, path, step)) {
            return true;
        }
        cp_layout_copy(p.layout, &saved_layout);
    }
    return false;
}
