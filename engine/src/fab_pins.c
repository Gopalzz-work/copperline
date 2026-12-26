#include "fab.h"
#include "text.h"

/* A footprint can have more than one pad for one pin, for example a thermal pad with
 * its vias. When the pin has no connection, KiCad gives each of these pads a net of its
 * own with a generated name. A contact between them is not a short circuit. The DRC of
 * KiCad looks only at the name. Here the net must also have no other pin, because a net
 * of the user can have such a name. */

/* A pad of another pin has this net too. */
#define NET_SHARED (UINT32_MAX - 1U)

static bool is_generated(const char *name)
{
    static const char prefix[] = "unconnected-(";
    size_t i = 0U;
    while (prefix[i] != '\0' && name[i] == prefix[i]) {
        i++;
    }
    return (bool)(prefix[i] == '\0');
}

/* The number of characters, but not more than most. */
static size_t length_of(const CpFabWork *work, uint32_t name, size_t most)
{
    size_t len = 0U;
    while (len < most && work->store.names[name + len] != '\0') {
        len++;
    }
    return len;
}

bool cp_fab_no_net(const CpFabWork *work, uint32_t net)
{
    return (bool)(net == 0U || cp_text_is(&work->store.names[net], "N/C"));
}

/* Keep the first pad of a net, or that the net has more than one pin. */
static void add_owner(CpFabWork *work, uint32_t net, uint32_t pad, bool same) // NOLINT(bugprone-easily-swappable-parameters)
{
    uint32_t *owner = &work->net_pads[net];
    if (*owner == CP_GERBER_NO_OBJECT) {
        *owner = pad;
    } else if (!same) {
        *owner = NET_SHARED;
    }
}

static void add_object(CpFabWork *work, uint32_t index)
{
    const CpGerberObject *object = &work->store.objects[index];
    if (object->pin == 0U) {
        return;
    }
    uint32_t owner = work->net_pads[object->net];
    const CpGerberObject *first = &work->store.objects[owner < work->store.object_count ? owner : index];
    add_owner(work, object->net, index,
              (bool)(first->part == object->part && first->pin == object->pin));
}

static void add_point(CpFabWork *work, uint32_t index)
{
    const CpFabPoint *point = &work->netlist.points[index];
    if (point->via) {
        return;
    }
    uint32_t owner = work->net_pads[point->net];
    const CpFabPoint *first = &work->netlist.points[owner < work->netlist.count ? owner : index];
    add_owner(work, point->net, index,
              (bool)(first->part == point->part && first->pin == point->pin));
}

/* Count the parts of the board for each name. */
static void count_parts(CpFabWork *work)
{
    char name[CP_FAB_OBJECT_CAP];
    for (size_t i = 0U; i < work->store.object_count; ++i) {
        work->part_counts[work->store.objects[i].part] = 0U;
    }
    for (size_t i = 0U; i < work->netlist.count; ++i) {
        work->part_counts[work->netlist.points[i].part] = 0U;
    }
    for (uint32_t i = 0U; work->has_board && i < 2U * work->board.counts.footprints; ++i) {
        uint32_t index = i % work->board.counts.footprints;
        uint32_t part = cp_fab_reference(work, &work->board.footprints[index], name);
        uint8_t count = work->part_counts[part];
        /* The first look also removes the count of a new name. */
        work->part_counts[part] = i < work->board.counts.footprints ? 0U
            : (uint8_t)(count < 2U ? count + 1U : count);
    }
}

/* The board has one part with this name. */
static bool one_part(const CpFabWork *work, uint32_t part)
{
    return (bool)(work->has_board && work->part_counts[part] == 1U);
}

/* The copper files give the complete names. Without the nets in them, use the netlist. */
void cp_fab_find_pins(CpFabWork *work)
{
    size_t objects = work->has_nets ? work->store.object_count : 0U;
    size_t points = work->has_nets ? 0U : work->netlist.count;
    for (size_t i = 0U; i < objects; ++i) {
        work->net_pads[work->store.objects[i].net] = CP_GERBER_NO_OBJECT;
    }
    for (size_t i = 0U; i < points; ++i) {
        work->net_pads[work->netlist.points[i].net] = CP_GERBER_NO_OBJECT;
    }
    for (size_t i = 0U; i < objects; ++i) {
        add_object(work, (uint32_t)i);
    }
    for (size_t i = 0U; i < points; ++i) {
        add_point(work, (uint32_t)i);
    }
    count_parts(work);
}

/* The net is only for one pin without a connection. */
static bool is_open_pin(const CpFabWork *work, uint32_t net)
{
    return (bool)(is_generated(&work->store.names[net]) && work->net_pads[net] != NET_SHARED);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool cp_fab_one_pin(const CpFabWork *work, uint32_t left, uint32_t right)
{
    const CpGerberObject *a = &work->store.objects[left];
    const CpGerberObject *b = &work->store.objects[right];
    if (a->part == 0U || a->pin == 0U || a->part != b->part || a->pin != b->pin) {
        return false;
    }
    return (bool)(a->net == b->net || cp_fab_no_net(work, a->net) || cp_fab_no_net(work, b->net)
                  || (is_open_pin(work, a->net) && is_open_pin(work, b->net)));
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool cp_fab_doubtful_pin(const CpFabWork *work, uint32_t left, uint32_t right)
{
    const CpGerberObject *a = &work->store.objects[left];
    return (bool)(a->net != work->store.objects[right].net && cp_fab_one_pin(work, left, right)
                  && !one_part(work, a->part));
}

const char *cp_fab_pin_input(const CpFabWork *work)
{
    if (!work->has_nets) {
        return "names of the nets in the copper files";
    }
    return work->has_board ? "one part for each reference on the board" : "--board";
}

/* The netlist has only the first characters of a part and of a pin. */
static bool is_complete(const CpFabWork *work, const CpFabPoint *point)
{
    return (bool)(length_of(work, point->part, (size_t)CP_FAB_NETLIST_PART) < (size_t)CP_FAB_NETLIST_PART
                  && length_of(work, point->pin, (size_t)CP_FAB_NETLIST_PIN) < (size_t)CP_FAB_NETLIST_PIN);
}

/* The start of a long name is not in the netlist. */
static CpFabOnePin open_name(const CpFabWork *work, const CpFabPoint *point)
{
    if (work->net_pads[point->net] == NET_SHARED) {
        return CP_FAB_PIN_OTHER;
    }
    if (is_generated(&work->store.names[point->net_name])) {
        return CP_FAB_PIN_SAME;
    }
    return length_of(work, point->net_name, (size_t)CP_FAB_NETLIST_NAME) < (size_t)CP_FAB_NETLIST_NAME
        ? CP_FAB_PIN_OTHER : CP_FAB_PIN_UNKNOWN;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
CpFabOnePin cp_fab_one_point(const CpFabWork *work, uint32_t left, uint32_t right)
{
    const CpFabPoint *a = &work->netlist.points[left];
    const CpFabPoint *b = &work->netlist.points[right];
    if (a->part == 0U || a->pin == 0U || a->part != b->part || a->pin != b->pin) {
        return CP_FAB_PIN_OTHER;
    }
    const CpGerberObject *p = &work->store.objects[work->point_objects[left]];
    const CpGerberObject *q = &work->store.objects[work->point_objects[right]];
    bool named = (bool)(p->pin != 0U && q->pin != 0U);
    if (named && (p->part != q->part || p->pin != q->pin)) {
        return CP_FAB_PIN_OTHER;
    }
    bool known = (bool)((named || is_complete(work, a)) && one_part(work, named ? p->part : a->part));
    CpFabOnePin sure = known ? CP_FAB_PIN_SAME : CP_FAB_PIN_UNKNOWN;
    if (a->net == 0U || b->net == 0U) {
        return sure;
    }
    if (work->has_nets) {
        return is_open_pin(work, p->net) && is_open_pin(work, q->net) ? sure : CP_FAB_PIN_OTHER;
    }
    CpFabOnePin first = open_name(work, a);
    CpFabOnePin second = open_name(work, b);
    if (first == CP_FAB_PIN_OTHER || second == CP_FAB_PIN_OTHER) {
        return CP_FAB_PIN_OTHER;
    }
    return first == CP_FAB_PIN_SAME && second == CP_FAB_PIN_SAME ? sure : CP_FAB_PIN_UNKNOWN;
}
