#include "index_sort.h"
#include "route_board_inner.h"

/* Contacts of copper of two nets on the board before the route.
 *
 * The check refuses a board with a certain short circuit (board_short). It accepts an overlap of up
 * to 20 um, and a contact of two pads. For KiCad, each contact is a short circuit. It does not
 * always report it on the old board: a track that touches only a pad gets the net of that pad. After
 * the route, the track is connected to its own net too, and then KiCad reports the short circuit.
 * So a net with such a contact is never complete.
 *
 * A floating track, and a drawing without a net, get the net of a pad or via that they touch. Its hole
 * is sufficient: KiCad looks only at the hole on a layer where it can remove the copper. Then they
 * also have the clearance of that net. The router does not follow the exact rule of KiCad. Each
 * piece of a group of copper that touches has the largest clearance of all nets in the group.
 *
 * The filled copper of a zone is not examined, because KiCad fills it again. A text is not examined
 * either: it has no net, so KiCad reports a contact with it also before the route. */

enum {
    /* No board has such a small distance on purpose. It is larger than each error of a shape. */
    CONTACT_NM = 20000
};

typedef struct {
    CpRouteBoard *work;
    CpBoardBox *boxes;
    /* Copper of a pad that KiCad removed. Other copper can be there. */
    bool *removed;
    size_t *order;
    size_t count;
    /* For each item an earlier item of its group, or itself. The first item of a group has the
     * largest clearance of its nets. */
    uint32_t *group;
    int32_t *largest;
} Contacts;

/* The net of an item. An area of the job can be copper of a net. */
static uint32_t net_of(const CpRouteBoard *work, size_t index)
{
    return index < work->area_count ? work->job.keepouts[index].net : work->items[index].net;
}

/* Find the items for the unused copper of the pads. Each item of a pad has the place of its copper. */
static void find_removed(const CpRouteBoard *work, bool *removed)
{
    const CpDsnJob *job = &work->job;
    uint32_t item = work->pad_first;
    for (uint32_t i = 0U; i < work->item_count; ++i) {
        removed[i] = false;
    }
    for (uint32_t i = 0U; i < job->pad_count; ++i) {
        const CpDsnPad *pad = &job->pads[i];
        for (uint32_t k = 0U; k < pad->copper_count; ++k) {
            removed[item] = job->copper[pad->first_copper + k].hole_only;
            item++;
        }
    }
}

/* Is the item copper that stays, or a hole? */
static bool is_solid(const CpRouteBoard *work, uint32_t index)
{
    const CpRouteItem *item = &work->items[index];
    const uint32_t kind = item->object >> (uint32_t)CP_ROUTE_OBJECT_SHIFT;
    const uint32_t record = item->object & (uint32_t)CP_ROUTE_OBJECT_MASK;
    if (index < work->area_count) {
        /* An area with a clearance is copper: a drawing, a text, or a pad without a position. The
         * area of a text is larger than its letters. */
        return (bool)(work->job.keepouts[index].clearance > 0
                      && kind != (uint32_t)CP_BOARD_KIND_LABEL);
    }
    if (item->kind == CP_ROUTE_COPPER && item->opening == 0) {
        return kind != (uint32_t)CP_BOARD_KIND_ZONE
            || work->source.index->zones[record].teardrop;
    }
    return (bool)(item->kind == CP_ROUTE_HOLE);
}

static int compare_left(const void *context, size_t left, size_t right)
{
    const Contacts *contacts = context;
    const int32_t first = contacts->boxes[left].min.x;
    const int32_t second = contacts->boxes[right].min.x;
    if (first != second) {
        return first < second ? -1 : 1;
    }
    return (left > right) - (left < right);
}

static bool boxes_near(const CpBoardBox *first, const CpBoardBox *second)
{
    const int64_t margin = (int64_t)CONTACT_NM;
    return (bool)((int64_t)first->min.y - margin <= second->max.y
                  && (int64_t)second->min.y - margin <= first->max.y
                  && (int64_t)first->min.x - margin <= second->max.x
                  && (int64_t)second->min.x - margin <= first->max.x);
}

static bool is_contact(const CpRouteItem *first, const CpRouteItem *second)
{
    CpGeomGap gap = {0};
    return (bool)((first->layers & second->layers) != 0U
                  && !(first->kind == CP_ROUTE_HOLE && second->kind == CP_ROUTE_HOLE)
                  && (cp_geom_distance(&first->shape, &second->shape, &gap) != CP_GEOM_OK
                      || gap.distance <= (int64_t)CONTACT_NM));
}

static uint32_t first_of(uint32_t *group, uint32_t index)
{
    uint32_t place = index;
    while (group[place] != place) {
        group[place] = group[group[place]];
        place = group[place];
    }
    return place;
}

static void join(const Contacts *contacts, uint32_t first, uint32_t second)
{
    const uint32_t one = first_of(contacts->group, first);
    const uint32_t other = first_of(contacts->group, second);
    const uint32_t low = one < other ? one : other;
    const uint32_t high = one < other ? other : one;
    if (contacts->largest[high] > contacts->largest[low]) {
        contacts->largest[low] = contacts->largest[high];
    }
    contacts->group[high] = low;
}

/* Each item is a group. The pieces of one pad, via or drawing are one group. */
static void start_groups(const Contacts *contacts)
{
    const CpRouteBoard *work = contacts->work;
    for (uint32_t i = 0U; i < work->item_count; ++i) {
        contacts->group[i] = i;
        contacts->largest[i] = cp_route_net_clearance(work, net_of(work, i));
    }
    for (uint32_t i = 1U; i < work->item_count; ++i) {
        if (work->items[i].object == work->items[i - 1U].object && is_solid(work, i)
            && is_solid(work, i - 1U)) {
            join(contacts, i - 1U, i);
        }
    }
}

static int compare_object(const void *context, size_t left, size_t right)
{
    const Contacts *contacts = context;
    const uint32_t first = contacts->work->items[left].object;
    const uint32_t second = contacts->work->items[right].object;
    if (first != second) {
        return first < second ? -1 : 1;
    }
    return (left > right) - (left < right);
}

/* Raise the openings at these places of the order to this clearance. */
static void raise_object(const Contacts *contacts, size_t start, size_t end, int32_t most) // NOLINT(bugprone-easily-swappable-parameters)
{
    for (size_t i = start; i < end; ++i) {
        CpRouteItem *item = &contacts->work->items[contacts->order[i]];
        if (item->opening > 0 && item->kind == CP_ROUTE_COPPER && item->clearance < most) {
            item->clearance = most;
        }
    }
}

/* The line across the opening of an arc has the clearance of the arc. The items of an object follow each
 * other in the order here. */
static void raise_openings(const Contacts *contacts)
{
    CpRouteBoard *work = contacts->work;
    size_t end = 0U;
    cp_index_order(contacts->order, work->item_count, compare_object, contacts);
    for (size_t start = 0U; start < work->item_count; start = end) {
        const uint32_t object = work->items[contacts->order[start]].object;
        int32_t most = 0;
        for (end = start; end < work->item_count && work->items[contacts->order[end]].object == object; ++end) {
            const uint32_t item = (uint32_t)contacts->order[end];
            const int32_t one = contacts->largest[first_of(contacts->group, item)];
            most = is_solid(work, item) && one > most ? one : most;
        }
        raise_object(contacts, start, end, most);
    }
}

/* The items of pads can have a larger distance than that of their net. */
static void raise_clearances(const Contacts *contacts)
{
    CpRouteBoard *work = contacts->work;
    for (uint32_t i = 0U; i < work->item_count; ++i) {
        const int32_t least = contacts->largest[first_of(contacts->group, i)];
        int32_t *clearance = i < work->area_count ? &work->area_clearances[i]
                                                  : &work->items[i].clearance;
        if (is_solid(work, i) && work->items[i].kind != CP_ROUTE_HOLE && *clearance >= 0
            && *clearance < least) {
            *clearance = least;
        }
    }
}

static void mark_net(CpRouteBoard *work, uint32_t net)
{
    if (net < work->source.index->net_count) {
        work->nets[net].contact = true;
    }
}

/* These two items touch. A hole without a net joins them too: that is only stricter. */
static void note_contact(const Contacts *contacts, uint32_t first, uint32_t second)
{
    CpRouteBoard *work = contacts->work;
    const uint32_t net = net_of(work, first);
    const uint32_t other = net_of(work, second);
    if (net != other) {
        mark_net(work, net);
        mark_net(work, other);
    }
    join(contacts, first, second);
}

/* Compare the item at this place of the order with those that start before its right end. */
static void compare_next(const Contacts *contacts, size_t place)
{
    const CpRouteItem *items = contacts->work->items;
    const size_t one = contacts->order[place];
    const CpBoardBox *box = &contacts->boxes[one];
    const int64_t end = (int64_t)box->max.x + (int64_t)CONTACT_NM;
    for (size_t i = place + 1U; i < contacts->count
         && (int64_t)contacts->boxes[contacts->order[i]].min.x <= end; ++i) {
        const size_t other = contacts->order[i];
        if (boxes_near(box, &contacts->boxes[other])
            && is_contact(&items[one], &items[other])) {
            note_contact(contacts, (uint32_t)one, (uint32_t)other);
        }
    }
}

/* The number of comparisons is limited for copper with a net, because cp_ses_trial compared it before. Many
 * drawings at one place have no such limit, but only CP_ROUTE_MAX_ITEMS. */
bool cp_route_mark_contacts(CpRouteBoard *work, const CpRouteMemory *scratch, CpError *error)
{
    CpRouteArena arena = {scratch->bytes, scratch->size, 0U, false};
    Contacts contacts = {work, NULL, NULL, NULL, 0U, NULL, NULL};
    contacts.boxes = cp_route_reserve(&arena, work->item_count, sizeof *contacts.boxes);
    contacts.removed = cp_route_reserve(&arena, work->item_count, sizeof *contacts.removed);
    contacts.order = cp_route_reserve(&arena, work->item_count, sizeof *contacts.order);
    contacts.group = cp_route_reserve(&arena, work->item_count, sizeof *contacts.group);
    contacts.largest = cp_route_reserve(&arena, work->item_count, sizeof *contacts.largest);
    if (arena.full) {
        return cp_route_refuse(error, "limit_exceeded",
            "The board is too large for the scratch memory of the local router.");
    }
    find_removed(work, contacts.removed);
    start_groups(&contacts);
    for (uint32_t i = 0U; i < work->item_count; ++i) {
        if (!contacts.removed[i] && is_solid(work, i)
            && cp_geom_box(&work->items[i].shape, &contacts.boxes[i]) == CP_GEOM_OK) {
            contacts.order[contacts.count] = i;
            contacts.count++;
        }
    }
    cp_index_sort(contacts.order, contacts.count, compare_left, &contacts);
    for (size_t i = 0U; i < contacts.count; ++i) {
        compare_next(&contacts, i);
    }
    raise_clearances(&contacts);
    raise_openings(&contacts);
    return true;
}
