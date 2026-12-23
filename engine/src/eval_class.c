#include "eval.h"
#include "text.h"

/* The classes of the nets in the merged project, compared with those that both
 * changes together give. A sheet does not show the net of a directive, so the
 * comparison uses only the netlists. */

/* One name in the class list of a net, for example "HV" in "HV,Default". */
typedef struct {
    const char *text;
    size_t length;
} Name;

/* One pin and the class list of its net in each revision that has it. */
typedef struct {
    const CpEvalRow *row;
    const char *lists[CP_REV_COUNT];
    size_t nets[CP_REV_COUNT];
} Place;

static bool next_name(const char *list, size_t *at, Name *out)
{
    out->text = &list[*at];
    out->length = 0U;
    while (out->text[out->length] != '\0' && out->text[out->length] != ',') {
        out->length++;
    }
    *at += out->length + (out->text[out->length] == ',' ? 1U : 0U);
    return (bool)(out->length > 0U);
}

static bool same_name(const Name *left, const Name *right)
{
    size_t i = 0U;
    while (i < left->length && i < right->length
           && left->text[i] == right->text[i]) {
        i++;
    }
    return (bool)(i == left->length && i == right->length);
}

/* Each net has this class below its other ones, so it shows no change. */
static bool is_default(const Name *name)
{
    static const Name other = {"Default", 7U};
    return same_name(name, &other);
}

static bool lists(const char *list, const Name *name)
{
    size_t at = 0U;
    Name item;
    while (next_name(list, &at, &item)) {
        if (same_name(&item, name)) {
            return true;
        }
    }
    return false;
}

/* The state of one revision. A side without the pin has no change. */
static bool state_of(const Place *p, CpEvalRevisionId id, const Name *name)
{
    if (p->lists[id] != NULL) {
        return lists(p->lists[id], name);
    }
    return (bool)(id != CP_REV_BASELINE && p->lists[CP_REV_BASELINE] != NULL
                  && lists(p->lists[CP_REV_BASELINE], name));
}

static bool is_expected(const Place *p, const Name *name)
{
    const bool current = state_of(p, CP_REV_CURRENT, name);
    return current == state_of(p, CP_REV_BASELINE, name)
        ? state_of(p, CP_REV_PROPOSED, name) : current;
}

/* A decided part can follow one side. */
static bool is_allowed(const Place *p, const Name *name)
{
    return (bool)(is_expected(p, name)
        || (p->row->pick == CP_PICK_CURRENT
            && state_of(p, CP_REV_CURRENT, name))
        || (p->row->pick == CP_PICK_PROPOSED
            && state_of(p, CP_REV_PROPOSED, name)));
}

static const CpEvalClassNet *net_of(const Place *p, const CpEvalClassWork *w,
                                    CpEvalRevisionId id)
{
    return &w->nets[id][p->nets[id]];
}

/* The position of the name in the list, or CP_EVAL_MAX_CLASSES. */
static size_t bit_of(const char *list, const Name *name)
{
    size_t at = 0U;
    Name item;
    for (size_t bit = 0U; bit < (size_t)CP_EVAL_MAX_CLASSES
         && next_name(list, &at, &item); ++bit) {
        if (same_name(&item, name)) {
            return bit;
        }
    }
    return (size_t)CP_EVAL_MAX_CLASSES;
}

/* The pin has the class on this side only because the side joined its net with
 * a net that already had the class. */
static bool is_inherited(const Place *p, const CpEvalClassWork *w,
                         CpEvalRevisionId side, const Name *name)
{
    if (p->lists[side] == NULL || state_of(p, CP_REV_BASELINE, name)) {
        return false;
    }
    const size_t bit = bit_of(p->lists[side], name);
    return (bool)(bit < (size_t)CP_EVAL_MAX_CLASSES
                  && (net_of(p, w, side)->inherited >> bit & 1U) != 0U);
}

/* True when the pin shows the class of the net of this side: the side did not
 * put the pin on another net, or the side gave this class to a new net. */
static bool shows_side(const Place *p, const CpEvalClassWork *w,
                       CpEvalRevisionId side, const Name *name)
{
    if (p->lists[side] == NULL) {
        return true;
    }
    const bool state = state_of(p, side, name);
    if (!p->row->away[side]
        && state == state_of(p, CP_REV_BASELINE, name)) {
        return true;
    }
    const bool added = (bool)(state && p->row->pick == CP_PICK_BOTH
                              && !net_of(p, w, side)->home);
    return (bool)((p->row->home[side] || added)
                  && !is_inherited(p, w, side, name));
}

static bool shows_net(const Place *p, const CpEvalClassWork *w,
                      const Name *name)
{
    return (bool)(shows_side(p, w, CP_REV_CURRENT, name)
                  && shows_side(p, w, CP_REV_PROPOSED, name));
}

static bool read_place(const CpSnapshot *const sides[CP_REV_COUNT],
                       const CpEvalPins pins[CP_REV_COUNT],
                       const CpEvalRow *row, Place *out)
{
    out->row = row;
    for (size_t i = 0U; i < (size_t)CP_REV_COUNT; ++i) {
        const CpEvalPin *pin = cp_eval_find_pin(&pins[i], row->id);
        const CpSnapshot *s = sides[i];
        out->nets[i] = pin != NULL ? s->pins[pin->at].net : 0U;
        out->lists[i] = pin != NULL
            ? cp_snap_text(s, s->nets[out->nets[i]].net_class) : NULL;
    }
    return (bool)(out->lists[CP_REV_MERGED] != NULL);
}

/* The nets of the sides. */
static void read_sides(const Place *p, CpEvalClassWork *w, CpEvalClasses *out)
{
    for (size_t i = 0U; i < (size_t)CP_REV_COUNT; ++i) {
        CpEvalClassNet *net = &w->nets[i][p->nets[i]];
        size_t at = 0U;
        size_t bit = 0U;
        Name name;
        for (; bit < (size_t)CP_EVAL_MAX_CLASSES && p->lists[i] != NULL
             && next_name(p->lists[i], &at, &name); ++bit) {
            net->inherited |= p->row->home[i]
                && state_of(p, CP_REV_BASELINE, &name)
                ? (uint64_t)1U << bit : 0U;
        }
        net->home = (bool)(net->home || p->row->home[i]);
        out->complete = (bool)(out->complete
            && (p->lists[i] == NULL || p->lists[i][at] == '\0'));
    }
}

/* What the pin expects from the merged net. */
static void read_merged(const Place *p, CpEvalClassWork *w)
{
    CpEvalClassNet *net = &w->nets[CP_REV_MERGED][p->nets[CP_REV_MERGED]];
    size_t at = 0U;
    Name name;
    for (size_t bit = 0U; bit < (size_t)CP_EVAL_MAX_CLASSES
         && next_name(p->lists[CP_REV_MERGED], &at, &name); ++bit) {
        const uint64_t mask = (uint64_t)1U << bit;
        const bool shown = shows_net(p, w, &name);
        if (is_allowed(p, &name)) {
            net->expected |= shown ? mask : 0U;
            net->moved |= shown ? 0U : mask;
        } else if (shown && state_of(p, CP_REV_BASELINE, &name)) {
            net->removed |= mask;
        }
    }
}

/* The bit of the change of this class, or 0 if there are too many changes. */
static uint64_t add_change(const CpEvalClassChange *change, CpEvalClasses *out)
{
    size_t at = 0U;
    while (at < out->count
           && !(out->items[at].missing == change->missing
                && cp_text_is(out->items[at].name, change->name))) {
        at++;
    }
    if (at >= (size_t)CP_EVAL_MAX_CLASSES || change->name[0] == '\0') {
        out->complete = false;
        return 0U;
    }
    if (at == out->count) {
        out->items[at] = *change;
        out->count++;
    }
    out->items[at].requested = (bool)(out->items[at].requested
                                      || change->requested);
    return (uint64_t)1U << at;
}

static CpEvalClassChange change_of(const Name *name, bool missing)
{
    CpEvalClassChange change;
    cp_zero_bytes(&change, sizeof change);
    change.missing = missing;
    for (size_t i = 0U; i < name->length && name->length < sizeof change.name;
         ++i) {
        change.name[i] = name->text[i];
    }
    return change;
}

/* A side put the pin on another net, which does not have the class there. */
static bool is_left(const Place *p, const Name *name)
{
    return (bool)((p->row->away[CP_REV_CURRENT]
                   && !state_of(p, CP_REV_CURRENT, name))
                  || (p->row->away[CP_REV_PROPOSED]
                      && !state_of(p, CP_REV_PROPOSED, name)));
}

static void test_missing(const Place *p, const Name *name, CpEvalClassWork *w,
                         CpEvalClasses *out)
{
    CpEvalClassNet *net = &w->nets[CP_REV_MERGED][p->nets[CP_REV_MERGED]];
    if (is_default(name) || lists(p->lists[CP_REV_MERGED], name)
        || !is_expected(p, name)) {
        return;
    }
    const bool shown = shows_net(p, w, name);
    if (!shown && is_left(p, name)) {
        return;
    }
    const bool asked = (bool)!state_of(p, CP_REV_CURRENT, name);
    CpEvalClassChange change = change_of(name, true);
    change.requested = (bool)(shown && asked);
    const uint64_t bit = add_change(&change, out);
    net->wrong |= shown ? bit : 0U;
    net->doubtful |= bit;
    net->asked |= asked ? bit : 0U;
}

static void find_missing(const Place *p, CpEvalClassWork *w,
                         CpEvalClasses *out)
{
    for (size_t i = 0U; i < (size_t)CP_REV_MERGED; ++i) {
        size_t at = 0U;
        Name name;
        while (p->lists[i] != NULL && next_name(p->lists[i], &at, &name)) {
            test_missing(p, &name, w, out);
        }
    }
}

/* A pin that shows the net does not expect the class, for example because the
 * other side took it away from this net. */
static void deny(const Place *p, CpEvalClassWork *w, const CpEvalClasses *out)
{
    CpEvalClassNet *net = &w->nets[CP_REV_MERGED][p->nets[CP_REV_MERGED]];
    for (size_t i = 0U; i < out->count; ++i) {
        const uint64_t bit = (uint64_t)1U << i;
        size_t at = 0U;
        Name name;
        if ((net->doubtful & bit) != 0U
            && next_name(out->items[i].name, &at, &name)
            && !is_allowed(p, &name) && shows_net(p, w, &name)) {
            net->denied |= bit;
        }
    }
}

static void find_extra(const Place *p, CpEvalClassWork *w, CpEvalClasses *out)
{
    CpEvalClassNet *net = &w->nets[CP_REV_MERGED][p->nets[CP_REV_MERGED]];
    const uint64_t good = net->expected | (net->moved & ~net->removed);
    size_t at = 0U;
    Name name;
    for (size_t bit = 0U; bit < (size_t)CP_EVAL_MAX_CLASSES
         && next_name(p->lists[CP_REV_MERGED], &at, &name); ++bit) {
        if (!is_default(&name) && (good >> bit & 1U) == 0U) {
            const CpEvalClassChange change = change_of(&name, false);
            net->wrong |= add_change(&change, out);
        }
    }
}

/* Count the nets of one change and make its identity, which has each name. */
static void list_nets(const CpSnapshot *s, const CpEvalClassWork *w,
                      size_t index, CpEvalClassChange *change)
{
    char digest[CP_SHA256_CAP];
    CpSha256 hash;
    cp_sha256_init(&hash);
    cp_sha256_line(&hash, change->missing ? "class missing" : "class extra");
    cp_sha256_line(&hash, change->name);
    for (size_t i = 0U; i < s->net_count; ++i) {
        const CpEvalClassNet *net = &w->nets[CP_REV_MERGED][i];
        const uint64_t doubtful = net->doubtful & ~(net->denied | net->wrong);
        if (((net->wrong | doubtful) >> index & 1U) == 0U) {
            continue;
        }
        change->certain = (bool)(change->certain
                                 || (net->wrong >> index & 1U) != 0U);
        change->requested = (bool)(change->requested
            || (doubtful & net->asked) >> index & 1U);
        cp_sha256_line(&hash, cp_snap_text(s, s->nets[i].name));
        if (change->net_count < (size_t)CP_EVAL_CLASS_NETS) {
            change->nets[change->net_count] = i;
        }
        change->net_count++;
    }
    cp_sha256_final(&hash, digest);
    for (size_t i = 0U; i + 1U < sizeof change->id; ++i) {
        change->id[i] = digest[i];
    }
}

/* A change that a pin denied on each net is none. */
static void list_changes(const CpSnapshot *s, const CpEvalClassWork *w,
                         CpEvalClasses *out)
{
    size_t count = 0U;
    for (size_t i = 0U; i < out->count; ++i) {
        list_nets(s, w, i, &out->items[i]);
        if (out->items[i].net_count > 0U) {
            out->items[count] = out->items[i];
            count++;
        }
    }
    out->count = count;
}

void cp_eval_check_classes(const CpSnapshot *const sides[CP_REV_COUNT],
                           const CpEvalPins pins[CP_REV_COUNT],
                           const CpEvalPinWork *rows, CpEvalClassWork *w,
                           CpEvalClasses *out)
{
    Place place;
    if (sides == NULL || pins == NULL || rows == NULL || w == NULL
        || out == NULL) {
        return;
    }
    cp_zero_bytes(out, sizeof *out);
    out->complete = true;
    /* Only the nets that exist, because the storage is large. */
    for (size_t i = 0U; i < (size_t)CP_REV_COUNT; ++i) {
        cp_zero_bytes(w->nets[i], sides[i]->net_count * sizeof w->nets[i][0]);
    }
    for (size_t i = 0U; i < rows->row_count; ++i) {
        (void)read_place(sides, pins, &rows->rows[i], &place);
        read_sides(&place, w, out);
    }
    for (size_t i = 0U; i < rows->row_count; ++i) {
        if (read_place(sides, pins, &rows->rows[i], &place)) {
            read_merged(&place, w);
        }
    }
    for (size_t i = 0U; i < rows->row_count; ++i) {
        if (read_place(sides, pins, &rows->rows[i], &place)) {
            find_missing(&place, w, out);
            find_extra(&place, w, out);
        }
    }
    for (size_t i = 0U; i < rows->row_count; ++i) {
        if (read_place(sides, pins, &rows->rows[i], &place)) {
            deny(&place, w, out);
        }
    }
    list_changes(sides[CP_REV_MERGED], w, out);
}

bool cp_eval_has_directive(const CpMergeList *items)
{
    for (size_t i = 0U; items != NULL && i < items->count; ++i) {
        const CpMergeItem *item = &items->items[i];
        if (item->source != CP_MERGE_PROPOSED
            && (item->class_of == CP_MERGE_WIRING
                || cp_text_is(item->object, "rule_area"))) {
            return true;
        }
    }
    return false;
}
