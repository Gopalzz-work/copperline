#include "net_members.h"
#include "finding_state.h"
#include "index_sort.h"
#include "status.h"
#include "text.h"

typedef enum {
    /* Only find if the net can be followed. */
    SCOPE_NAMES = 0,
    SCOPE_WIRES = 1,
    SCOPE_ALL_LINES = 2,
    /* The objects at the place of the finding. */
    SCOPE_PLACE = 3,
    SCOPE_NET = 4
} Scope;

enum {
    PINS = CP_NET_PINS,
    SHEET_PINS = CP_NET_SHEET_PINS,
    WIRES = CP_NET_WIRES,
    BUSES = CP_NET_BUSES,
    ENTRIES = CP_NET_ENTRIES,
    MARKS = CP_NET_MARKS,
    LABELS = CP_NET_LABELS,
    DIRECTIVES = CP_NET_DIRECTIVES
};

/* anchors are the objects that KiCad names, and members those of the list.
 * anywhere is true for a rule that KiCad reports at the root sheet, also for an
 * object of another sheet. driven keeps only the pins that need a driver. */
typedef struct {
    const char *rule;
    const char *text;
    Scope scope;
    unsigned anchors;
    unsigned members;
    bool anywhere;
    bool driven;
} Rule;

enum { RULE_PIN_OPEN = 4, RULE_MARK = 6, RULE_PLACE = 7, RULE_COUNT = 13 };

static const Rule rules[RULE_COUNT] = {
    {"multiple_net_names", "", SCOPE_NAMES, LABELS | PINS, 0U, false, false},
    {"bus_to_net_conflict", "A bus and a net are connected.", SCOPE_ALL_LINES,
     WIRES | BUSES | LABELS | SHEET_PINS, WIRES | BUSES | LABELS | SHEET_PINS,
     true, false},
    {"net_not_bus_member",
     "A net has an entry to a bus that does not have this net.", SCOPE_WIRES,
     ENTRIES, ENTRIES | LABELS | SHEET_PINS, true, false},
    {"wire_dangling", "Wires are not connected to anything.", SCOPE_WIRES,
     WIRES | ENTRIES, WIRES | ENTRIES, true, false},
    {"pin_not_connected", "A pin is not connected.", SCOPE_WIRES, PINS, PINS,
     false, false},
    {"bus_to_bus_conflict", "Buses without a common net are connected.",
     SCOPE_ALL_LINES, LABELS | SHEET_PINS, LABELS | SHEET_PINS, true, false},
    {"no_connect_connected",
     "A net with a no-connect mark has more than one pin.", SCOPE_NET,
     PINS | MARKS, PINS | MARKS, false, false},
    {"no_connect_connected",
     "A pin with the type for no connection is connected.", SCOPE_PLACE, PINS,
     CP_NET_CONNECTS, true, false},
    {"label_dangling", "A label is not connected.", SCOPE_WIRES,
     LABELS | DIRECTIVES, LABELS | DIRECTIVES, true, false},
    {"pin_to_pin", "Pins with types in conflict are connected.", SCOPE_NET, PINS,
     PINS, false, false},
    {"pin_not_driven", "An input pin has no driver.", SCOPE_NET, PINS, PINS,
     false, true},
    {"power_pin_not_driven", "A power input pin has no driver.", SCOPE_NET, PINS,
     PINS, false, true},
    {"no_connect_dangling", "A no-connect mark is not at a pin.", SCOPE_WIRES,
     MARKS, MARKS, false, false}
};

/* One sheet file, and one use of it. */
typedef struct {
    CpNetMembers *w;
    CpNetSheet n;
} Sheet;

static bool starts_with(const char *text, const char *start) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t i = 0U;
    while (start[i] != '\0' && text[i] == start[i]) {
        i++;
    }
    return (bool)(start[i] == '\0');
}

bool cp_members_has_rule(const char *rule)
{
    for (size_t i = 1U; i < (size_t)RULE_COUNT && rule != NULL; ++i) {
        if (cp_text_is(rule, rules[i].rule)) {
            return true;
        }
    }
    return false;
}

/* KiCad looks at one bus entry, at one name of each kind, or at one no-connect
 * mark of the net. */
bool cp_members_is_partial(const char *rule)
{
    static const char *const partial[] = {"net_not_bus_member",
        "bus_to_bus_conflict", "no_connect_connected"};
    for (size_t i = 0U; i < sizeof partial / sizeof partial[0]
                        && rule != NULL; ++i) {
        if (cp_text_is(rule, partial[i])) {
            return true;
        }
    }
    return false;
}

/* The number of rules for a rule that is not in the list. KiCad has two forms of
 * one rule: a net with a no-connect mark, and a pin that must stay open. */
static size_t find_rule(const CpSnapshot *s, const CpSnapFinding *finding)
{
    size_t i = 0U;
    while (i < (size_t)RULE_COUNT
           && !cp_text_is(cp_snap_text(s, finding->rule), rules[i].rule)) {
        i++;
    }
    return i == (size_t)RULE_MARK
            && starts_with(cp_snap_text(s, finding->text), "Pin with ")
        ? (size_t)RULE_PLACE : i;
}

void cp_members_start(CpNetMembers *work, const CpSnapshot *snapshot)
{
    if (work == NULL || snapshot == NULL) {
        return;
    }
    work->group_count = 0U;
    work->net_wide = false;
    for (size_t i = 0U; i < snapshot->finding_count; ++i) {
        const CpSnapFinding *finding = &snapshot->findings[i];
        const size_t rule = find_rule(snapshot, finding);
        const bool keep = (bool)(rule == (size_t)RULE_COUNT
            || finding->items.count == 0U
            || (rules[rule].scope == SCOPE_NAMES
                && (finding->excluded || finding->items.count != 2U)));
        work->rules[i] = rule;
        work->states[i] = keep ? CP_MEMBERS_KEEP : CP_MEMBERS_WAIT;
        work->net_wide = (bool)(work->net_wide
            || (!keep && rules[rule].scope == SCOPE_NET));
    }
    cp_graph_start(&work->graph, snapshot);
}

/* True if the finding can be about an object of this sheet. */
static bool is_on(const CpNetMembers *w, const CpSnapshot *s, size_t finding, // NOLINT(bugprone-easily-swappable-parameters)
                  size_t sheet)
{
    return (bool)(rules[w->rules[finding]].anywhere
        || cp_text_is(cp_snap_text(s, s->findings[finding].sheet),
                      cp_snap_text(s, s->sheets[sheet].path)));
}

static bool is_of(const CpSnapshot *s, size_t sheet, const char *file) // NOLINT(bugprone-easily-swappable-parameters)
{
    return cp_text_is(cp_snap_text(s, s->sheets[sheet].file), file);
}

static bool is_waiting(const CpNetMembers *w, const CpSnapshot *s,
                       size_t sheet)
{
    for (size_t i = 0U; i < s->finding_count; ++i) {
        if (w->states[i] == CP_MEMBERS_WAIT && is_on(w, s, i, sheet)) {
            return true;
        }
    }
    return false;
}

bool cp_members_need(const CpNetMembers *work, const CpSnapshot *snapshot,
                     const char *file, bool second)
{
    if (work->net_wide) {
        return (bool)(!second || !work->graph.lost);
    }
    for (size_t i = 0U; i < snapshot->sheet_count && !second; ++i) {
        if (is_of(snapshot, i, file) && is_waiting(work, snapshot, i)) {
            return true;
        }
    }
    return false;
}

/* An object of another file can still be found. The reader of the names stops the
 * command for a net with more names if that is necessary. */
static void lose_sheet(CpNetMembers *w, const CpSnapshot *s, size_t sheet)
{
    for (size_t i = 0U; i < s->finding_count; ++i) {
        if (w->states[i] == CP_MEMBERS_WAIT && !rules[w->rules[i]].anywhere
            && is_on(w, s, i, sheet)) {
            w->states[i] = rules[w->rules[i]].scope == SCOPE_NAMES
                ? CP_MEMBERS_KEEP : CP_MEMBERS_LOST;
        }
    }
}

void cp_members_lose(CpNetMembers *work, const CpSnapshot *snapshot,
                     const char *file)
{
    work->graph.lost = true;
    for (size_t i = 0U; i < snapshot->sheet_count; ++i) {
        if (is_of(snapshot, i, file)) {
            lose_sheet(work, snapshot, i);
        }
    }
}

/* Objects */

/* The words are near those of KiCad. */
static const char *type_words(CpPinType type)
{
    static const char *const words[CP_PIN_TYPE_COUNT] = {"", "Input", "Output",
        "Bidirectional", "Tri-state", "Passive", "Free", "Unspecified",
        "Power input", "Power output", "Open collector", "Open emitter",
        "Unconnected"};
    return (size_t)type < (size_t)CP_PIN_TYPE_COUNT ? words[type] : "";
}

static void describe_pin(const Sheet *x, size_t node, CpText *text)
{
    const CpRvPin *pin = cp_net_pin(&x->n, node);
    const bool symbol = x->n.map->items[pin->item].power;
    cp_text_add(text, "Symbol ");
    cp_text_add(text, cp_net_reference(&x->n, pin->item));
    cp_text_add(text, pin->hidden ? " Hidden pin " : " Pin ");
    cp_text_add(text, cp_rv_word(x->n.map, pin->number));
    cp_text_add(text, " [");
    cp_text_add(text, symbol && pin->names_net
        ? cp_rv_word(x->n.map, pin->net_name) : cp_net_pin_name(&x->n, node));
    cp_text_add(text, ", ");
    cp_text_add(text, type_words(pin->type));
    cp_text_char(text, ']');
}

static void describe_item(const Sheet *x, const CpRvItem *item, CpText *text)
{
    static const char *const words[CP_RV_GRAPHIC + 1] = {"Symbol", "Sheet",
        "Sheet pin '", "Wire", "Bus", "Bus entry", "Junction", "No-connect mark",
        "Label '", "Global label '", "Hierarchical label '", "Directive label",
        "Text", "Image", "Drawing"};
    const unsigned kind = 1U << (unsigned)item->kind;
    cp_text_add(text, words[item->kind]);
    if ((kind & ((unsigned)LABELS | (unsigned)SHEET_PINS)) != 0U) {
        cp_text_add(text, cp_rv_word(x->n.map, item->name));
        cp_text_char(text, '\'');
    }
}

/* A longer text keeps its start and gets a hash of all of it. */
static void put_text(char out[CP_MEMBER_TEXT_CAP], const char *text)
{
    enum { HASH_CAP = 32 };
    char hash[HASH_CAP];
    uint64_t value = CP_HASH_START;
    if (cp_copy(out, (size_t)CP_MEMBER_TEXT_CAP, text)) {
        return;
    }
    cp_hash_fnv1a_text(&value, text);
    size_t end = (size_t)(CP_MEMBER_TEXT_CAP - HASH_CAP - 8);
    while (end > 0U && ((unsigned char)text[end] & 0xC0U) == 0x80U) {
        end--;
    }
    for (size_t i = 0U; i < end; ++i) {
        out[i] = text[i];
    }
    out[end] = '\0';
    (void)cp_append(out, (size_t)CP_MEMBER_TEXT_CAP, "... ");
    (void)(cp_hash_format(hash, value)
           && cp_append(out, (size_t)CP_MEMBER_TEXT_CAP, hash));
}

static void describe(const Sheet *x, size_t node, CpMember *out)
{
    CpText text;
    const bool pin = cp_net_is_pin(node);
    const CpRvItem *item = cp_net_item(&x->n, node);
    cp_text_init(&text, x->w->text, sizeof x->w->text);
    if (pin) {
        describe_pin(x, node, &text);
    } else {
        describe_item(x, item, &text);
    }
    put_text(out->text, x->w->text);
    if (!cp_copy(out->uuid, sizeof out->uuid, cp_net_uuid(&x->n, node))) {
        out->uuid[0] = '\0';
    }
    out->x = pin ? cp_net_pin(&x->n, node)->x : item->x;
    out->y = pin ? cp_net_pin(&x->n, node)->y : item->y;
    out->sheet = x->n.sheet;
}

/* Groups */

static int compare_members(const CpMember *a, const CpMember *b)
{
    int order = cp_string_compare(a->text, b->text);
    order = order != 0 ? order : cp_net_by_number((int64_t)a->sheet, (int64_t)b->sheet);
    order = order != 0 ? order : cp_string_compare(a->uuid, b->uuid);
    order = order != 0 ? order : cp_net_by_number(a->x, b->x);
    return order != 0 ? order : cp_net_by_number(a->y, b->y);
}

/* An object with a UUID can move, and it stays the same member. */
static uint64_t hash_member(const Sheet *x, const CpMember *member)
{
    const int64_t place[2] = {member->x, member->y};
    uint64_t hash = CP_HASH_START;
    cp_hash_fnv1a_text(&hash, x->w->text);
    cp_hash_fnv1a_text(&hash, "\n");
    cp_hash_fnv1a_text(&hash, member->uuid);
    cp_hash_fnv1a_text(&hash, "\n");
    cp_hash_fnv1a_text(&hash,
                       cp_snap_text(x->n.s, x->n.s->sheets[member->sheet].path));
    for (size_t i = 0U; i < 2U && member->uuid[0] == '\0'; ++i) {
        const uint64_t value = (uint64_t)place[i];
        for (unsigned bit = 0U; bit < 64U; bit += 8U) {
            const unsigned char byte = (unsigned char)((value >> bit) & 0xFFU);
            cp_hash_fnv1a_update(&hash, &byte, 1U);
        }
    }
    return hash;
}

/* Keep the first members of the order. */
static void add_member(const Sheet *x, CpMemberGroup *group, size_t node)
{
    CpMember member;
    describe(x, node, &member);
    group->count++;
    cp_hash_add(&group->sum, hash_member(x, &member));
    group->spread = (bool)(group->spread
        || (group->listed > 0U && group->members[0].sheet != member.sheet));
    if (group->listed == (size_t)CP_MEMBERS_LISTED) {
        if (compare_members(&member, &group->members[group->listed - 1U])
            >= 0) {
            return;
        }
        group->listed--;
    }
    size_t at = group->listed;
    while (at > 0U && compare_members(&member, &group->members[at - 1U]) < 0) {
        group->members[at] = group->members[at - 1U];
        at--;
    }
    group->members[at] = member;
    group->listed++;
}

/* The group of this rule on the net. first is the list of the net. There are not
 * more groups than findings. */
static size_t open_group(CpNetMembers *w, uint32_t *first, size_t rule)
{
    uint32_t at = *first;
    while (at != 0U && w->groups[at - 1U].rule != rule) {
        at = w->groups[at - 1U].next;
    }
    if (at != 0U) {
        return (size_t)at - 1U;
    }
    CpMemberGroup *group = &w->groups[w->group_count];
    cp_zero_bytes(group, sizeof *group);
    group->rule = rule;
    group->next = *first;
    w->group_count++;
    *first = (uint32_t)w->group_count;
    return w->group_count - 1U;
}

static bool concerns(const Sheet *x, size_t rule, size_t node) // NOLINT(bugprone-easily-swappable-parameters)
{
    if ((rules[rule].members & cp_net_kind(&x->n, node)) == 0U) {
        return false;
    }
    const CpPinType type = cp_net_is_pin(node) ? cp_net_pin(&x->n, node)->type
                                        : CP_PIN_TYPE_NONE;
    return (bool)(!rules[rule].driven || type == CP_PIN_INPUT
                  || type == CP_PIN_POWER_IN);
}

/* Add the object to each group of its net. */
static void add_to(const Sheet *x, uint32_t first, size_t node) // NOLINT(bugprone-easily-swappable-parameters)
{
    for (uint32_t at = first; at != 0U; at = x->w->groups[at - 1U].next) {
        CpMemberGroup *group = &x->w->groups[at - 1U];
        if (concerns(x, group->rule, node) && cp_net_is_used(&x->n, node)) {
            add_member(x, group, node);
        }
    }
}

/* What KiCad names. The report has the UUID of a pin, and the map has only that
 * of its symbol. */
typedef enum {
    ANCHOR_NONE = 0,
    ANCHOR_FOUND = 1,
    /* An object that the rule names for itself, such as a pin of a sheet. */
    ANCHOR_OTHER = 2,
    ANCHOR_UNSURE = 3
} Anchor;

static size_t spot_node(const Sheet *x, size_t at)
{
    return x->n.places->spots[x->n.places->order[at]].node;
}

/* The members of a net do not have a symbol or a sheet. */
static bool connects(const Sheet *x, size_t node)
{
    return (bool)((cp_net_kind(&x->n, node) & (unsigned)CP_NET_CONNECTS) != 0U);
}

static Anchor find_by_uuid(const Sheet *x, const CpSnapItem *item,
                           unsigned kinds, size_t *node)
{
    const char *uuid = cp_snap_text(x->n.s, item->uuid);
    for (size_t at = cp_net_near(x->n.places, item, 0U);
         at < x->n.places->count && uuid[0] != '\0';
         at = cp_net_near(x->n.places, item, at + 1U)) {
        const size_t own = spot_node(x, at);
        if (!cp_net_is_pin(own) && connects(x, own) && cp_text_is(uuid,
                cp_rv_word(x->n.map, x->n.map->items[own].uuid))) {
            *node = own;
            return (cp_net_kind(&x->n, own) & kinds) != 0U ? ANCHOR_FOUND
                                                          : ANCHOR_OTHER;
        }
    }
    return ANCHOR_NONE;
}

/* KiCad writes a pin as "Symbol U1 Pin 1 [NAME, TYPE, SHAPE]". */
static bool is_named(const Sheet *x, const CpSnapItem *item, size_t node)
{
    static const char symbol[] = "Symbol ";
    const char *text = cp_snap_text(x->n.s, item->text);
    if (!cp_net_is_pin(node) || !starts_with(text, symbol)) {
        return false;
    }
    const char *reference = cp_net_reference(&x->n,
                                             cp_net_pin(&x->n, node)->item);
    const char *own = &text[sizeof symbol - 1U];
    size_t length = 0U;
    while (reference[length] != '\0') {
        length++;
    }
    return (bool)(length > 0U && starts_with(own, reference)
                  && own[length] == ' ');
}

/* Without a UUID, all objects at the place must be on one net. If the sheet is
 * not certain, only the reference of a pin is sufficient. */
static Anchor find_anchor(const Sheet *x, const CpSnapItem *item,
                          const Rule *rule, size_t *node)
{
    const unsigned kinds = rule->anchors;
    const bool strict = (bool)(rule->anywhere && x->n.s->sheet_count > 1U);
    Anchor found = find_by_uuid(x, item, kinds, node);
    if (found != ANCHOR_NONE) {
        return found;
    }
    for (size_t at = cp_net_near(x->n.places, item, 0U);
         at < x->n.places->count;
         at = cp_net_near(x->n.places, item, at + 1U)) {
        const size_t own = spot_node(x, at);
        if (!connects(x, own) || (strict && !is_named(x, item, own))) {
            continue;
        }
        const bool fits = (bool)((cp_net_kind(&x->n, own) & kinds) != 0U
                                 && cp_net_is_used(&x->n, own));
        if (fits && found == ANCHOR_FOUND
            && cp_rv_group(own) != cp_rv_group(*node)) {
            return ANCHOR_UNSURE;
        }
        *node = fits ? own : *node;
        found = fits ? ANCHOR_FOUND : found;
        found = found == ANCHOR_NONE ? ANCHOR_OTHER : found;
    }
    return found;
}

static const CpSnapItem *item_at(const Sheet *x, size_t finding, size_t index) // NOLINT(bugprone-easily-swappable-parameters)
{
    return &x->n.s->items[x->n.s->findings[finding].items.start + index];
}

/* Findings of one sheet */

/* A power symbol that touches nothing has a finding of its own. One more finding
 * at the same pin is that of its net. */
static bool is_alone(const Sheet *x, const CpSnapItem *item, size_t node)
{
    const CpNetMembers *w = x->w;
    const CpRvPin *pin = cp_net_pin(&x->n, node);
    size_t count = 0U;
    for (size_t at = cp_net_near(x->n.places, item, 0U);
         at < x->n.places->count;
         at = cp_net_near(x->n.places, item, at + 1U)) {
        count += connects(x, spot_node(x, at)) ? 1U : 0U;
    }
    return (bool)(x->n.map->items[pin->item].power && count == 1U
                  && !w->pin_seen[node - (size_t)CP_RV_FIRST_PIN]);
}

static void list_alone(const Sheet *x, size_t finding, size_t node) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpNetMembers *w = x->w;
    uint32_t none = 0U;
    const size_t group = open_group(w, &none, w->rules[finding]);
    w->pin_seen[node - (size_t)CP_RV_FIRST_PIN] = true;
    w->finding_group[finding] = group;
    w->states[finding] = CP_MEMBERS_LIST;
    add_member(x, &w->groups[group], node);
}

/* A place is not a net, so each finding has its own group. The pin has the place,
 * and the other object of KiCad can be a wire that starts at another one. */
static void list_place(const Sheet *x, size_t finding, size_t pin) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpNetMembers *w = x->w;
    const CpRvPin *own = cp_net_pin(&x->n, pin);
    const CpSnapItem place = {0U, 0U, own->x, own->y};
    const CpSnapItem *item = &place;
    uint32_t none = 0U;
    const size_t group = open_group(w, &none, w->rules[finding]);
    w->finding_group[finding] = group;
    w->states[finding] = CP_MEMBERS_LIST;
    for (size_t at = cp_net_near(x->n.places, item, 0U);
         at < x->n.places->count;
         at = cp_net_near(x->n.places, item, at + 1U)) {
        const size_t node = spot_node(x, at);
        if (connects(x, node) && cp_net_is_used(&x->n, node)) {
            add_member(x, &w->groups[group], node);
        }
    }
}

/* Each object that KiCad names and the rule knows must be on one net. */
static Anchor find_net(const Sheet *x, size_t finding, size_t *node)
{
    const Rule *rule = &rules[x->w->rules[finding]];
    const size_t count = rule->scope == SCOPE_NET
        ? 1U : x->n.s->findings[finding].items.count;
    Anchor found = ANCHOR_NONE;
    for (size_t i = 0U; i < count; ++i) {
        size_t own = 0U;
        const Anchor anchor = find_anchor(x, item_at(x, finding, i), rule,
                                          &own);
        if (anchor == ANCHOR_NONE || anchor == ANCHOR_UNSURE) {
            return anchor;
        }
        if (anchor == ANCHOR_FOUND && found == ANCHOR_FOUND
            && cp_rv_group(own) != cp_rv_group(*node)) {
            return ANCHOR_UNSURE;
        }
        *node = anchor == ANCHOR_FOUND ? own : *node;
        found = found == ANCHOR_FOUND ? found : anchor;
    }
    return found;
}

static void settle_finding(const Sheet *x, size_t finding)
{
    CpNetMembers *w = x->w;
    const size_t rule = w->rules[finding];
    size_t node = 0U;
    const Anchor anchor = find_net(x, finding, &node);
    if (rules[rule].scope == SCOPE_NAMES) {
        w->states[finding] = anchor == ANCHOR_FOUND ? CP_MEMBERS_KEEP
                                                    : CP_MEMBERS_WAIT;
        return;
    }
    /* Another sheet can have the object. */
    if (anchor == ANCHOR_NONE) {
        return;
    }
    if (anchor != ANCHOR_FOUND) {
        w->states[finding] = anchor == ANCHOR_OTHER
            && rule == (size_t)RULE_PIN_OPEN ? CP_MEMBERS_KEEP
                                             : CP_MEMBERS_LOST;
        return;
    }
    if (rules[rule].scope == SCOPE_NET) {
        w->finding_node[finding] = cp_graph_node(&w->graph, &x->n, node);
        return;
    }
    if (rules[rule].scope == SCOPE_PLACE) {
        list_place(x, finding, node);
    } else if (rule == (size_t)RULE_PIN_OPEN
               && is_alone(x, item_at(x, finding, 0U), node)) {
        list_alone(x, finding, node);
    } else {
        w->finding_group[finding] = open_group(w,
            &w->first[cp_rv_group(node)], rule);
        w->states[finding] = CP_MEMBERS_LIST;
    }
}

static bool has_scope(const Sheet *x, Scope scope)
{
    for (size_t i = 0U; i < x->n.s->finding_count; ++i) {
        if (x->w->states[i] == CP_MEMBERS_WAIT
            && rules[x->w->rules[i]].scope == scope
            && is_on(x->w, x->n.s, i, x->n.sheet)) {
            return true;
        }
    }
    return false;
}

/* The findings with one of these scopes, and then the members of their nets. */
static void settle_sheet(const Sheet *x, Scope low, Scope high) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpNetMembers *w = x->w;
    for (size_t i = 0U; i < x->n.s->finding_count; ++i) {
        const Scope scope = w->rules[i] < (size_t)RULE_COUNT
            ? rules[w->rules[i]].scope : SCOPE_NAMES;
        if (w->states[i] == CP_MEMBERS_WAIT && scope >= low && scope <= high
            && is_on(x->w, x->n.s, i, x->n.sheet)
            && (scope != SCOPE_NET || !w->graph.lost)) {
            settle_finding(x, i);
        }
    }
    for (size_t node = cp_net_first(&x->n); node < cp_net_limit(&x->n);
         node = cp_net_next(&x->n, node)) {
        add_to(x, w->first[cp_rv_group(node)], node);
    }
    for (size_t node = cp_net_first(&x->n); node < cp_net_limit(&x->n);
         node = cp_net_next(&x->n, node)) {
        w->first[cp_rv_group(node)] = 0U;
    }
}

/* Now each finding of a net gets its group. */
void cp_members_join(CpNetMembers *work, const CpSnapshot *snapshot)
{
    CpNetMembers *w = work;
    if (w->net_wide && !w->graph.lost) {
        cp_graph_finish(&w->graph);
    }
    for (size_t i = 0U; i < w->graph.node_count && w->net_wide; ++i) {
        w->net_first[i] = 0U;
    }
    for (size_t i = 0U; i < snapshot->finding_count; ++i) {
        if (w->states[i] != CP_MEMBERS_WAIT || w->graph.lost
            || rules[w->rules[i]].scope != SCOPE_NET) {
            continue;
        }
        const uint32_t net = cp_graph_top(&w->graph, w->finding_node[i]);
        w->finding_group[i] = open_group(w, &w->net_first[net], w->rules[i]);
        w->states[i] = CP_MEMBERS_LIST;
    }
}

static void collect_nets(const Sheet *x)
{
    CpNetMembers *w = x->w;
    const unsigned kinds = (unsigned)(PINS | MARKS);
    for (size_t node = cp_net_first(&x->n); node < cp_net_limit(&x->n);
         node = cp_net_next(&x->n, node)) {
        if ((cp_net_kind(&x->n, node) & kinds) != 0U) {
            add_to(x, w->net_first[cp_graph_top(&w->graph, cp_graph_node(&w->graph, &x->n, node))], node);
        }
    }
}

/* Each use of the file, with the lines that the scope follows. */
static void settle_file(Sheet *x, const char *file, CpRvLines lines, // NOLINT(bugprone-easily-swappable-parameters)
                        Scope low, Scope high)
{
    bool followed = false;
    for (size_t i = 0U; i < x->n.s->sheet_count; ++i) {
        x->n.sheet = i;
        if (!is_of(x->n.s, i, file)
            || !(has_scope(x, low) || (low != high && has_scope(x, high)))) {
            continue;
        }
        if (!followed) {
            (void)cp_rv_follow(x->n.map, lines);
            followed = true;
        }
        cp_zero_bytes(x->w->pin_seen, sizeof x->w->pin_seen);
        cp_net_read_uses(&x->n);
        settle_sheet(x, low, high);
    }
}

static void read_nets(Sheet *x, const char *file, bool second)
{
    (void)cp_rv_follow(x->n.map, CP_RV_WIRES);
    cp_graph_number(&x->w->graph, &x->n,
                    (unsigned)(PINS | SHEET_PINS | MARKS | LABELS));
    for (size_t i = 0U; i < x->n.s->sheet_count; ++i) {
        x->n.sheet = i;
        if (!is_of(x->n.s, i, file)) {
            continue;
        }
        cp_net_read_uses(&x->n);
        if (second) {
            collect_nets(x);
        } else {
            cp_graph_add(&x->w->graph, &x->n);
        }
    }
}

void cp_members_sheet(CpNetMembers *work, const CpNetSheet *sheet,
                      const char *file, bool second)
{
    Sheet x = {work, *sheet};
    if (work->net_wide && !work->graph.lost) {
        read_nets(&x, file, second);
    }
    if (second) {
        return;
    }
    cp_zero_bytes(work->first, sizeof work->first);
    settle_file(&x, file, CP_RV_WIRES, SCOPE_NAMES, SCOPE_NAMES);
    settle_file(&x, file, CP_RV_WIRES, SCOPE_WIRES, SCOPE_WIRES);
    settle_file(&x, file, CP_RV_WIRES, SCOPE_PLACE, SCOPE_NET);
    settle_file(&x, file, CP_RV_ALL_LINES, SCOPE_ALL_LINES, SCOPE_ALL_LINES);
    settle_file(&x, file, CP_RV_BUSES, SCOPE_NAMES, SCOPE_NAMES);
}

/* Write */

static void store_member(CpSnapshot *s, const CpMemberGroup *group,
                         size_t index, CpSnapItem *out)
{
    const CpMember *member = &group->members[index];
    char line[CP_MEMBER_TEXT_CAP + CP_NAME_CAP + 16];
    CpText text;
    cp_text_init(&text, line, sizeof line);
    cp_text_add(&text, member->text);
    if (group->spread) {
        cp_text_add(&text, " on sheet ");
        cp_text_add(&text, cp_snap_text(s, s->sheets[member->sheet].name));
    }
    out->uuid = cp_snap_store(s, member->uuid);
    out->text = cp_snap_store(s, text.failed ? member->text : line);
    out->x = member->x;
    out->y = member->y;
}

/* The report shows the first item, so this one has the UUID and the place of the
 * last one in the order of the UUIDs. */
static void store_rest(CpSnapshot *s, const CpMemberGroup *group,
                       CpSnapItem *out)
{
    char line[CP_MEMBER_TEXT_CAP];
    char hash[32];
    CpText text;
    size_t last = 0U;
    for (size_t i = 1U; i < group->listed; ++i) {
        last = cp_string_compare(group->members[i].uuid,
                                 group->members[last].uuid) > 0 ? i : last;
    }
    *out = group->items[last];
    cp_text_init(&text, line, sizeof line);
    cp_text_add(&text, "and ");
    cp_text_uint(&text, (unsigned long long)(group->count - group->listed));
    cp_text_add(&text, " more. Hash of all: ");
    cp_text_add(&text, cp_hash_format(hash, group->sum) ? hash : "");
    out->text = cp_snap_store(s, line);
}

static void store_group(CpSnapshot *s, CpMemberGroup *group)
{
    char line[256];
    CpText text;
    cp_text_init(&text, line, sizeof line);
    cp_text_add(&text, rules[group->rule].text);
    if (group->count > 1U) {
        cp_text_add(&text, " The list has all ");
        cp_text_uint(&text, (unsigned long long)group->count);
        cp_text_add(&text, " objects that the rule examines there, also those without a fault.");
    }
    group->text = cp_snap_store(s, line);
    for (size_t i = 0U; i < group->listed; ++i) {
        store_member(s, group, i, &group->items[i]);
    }
    if (group->count > group->listed) {
        store_rest(s, group, &group->items[group->listed]);
    }
    group->stored = true;
}

static void put_item(CpNetMembers *w, CpSnapshot *s, size_t *used,
                     const CpSnapItem *item)
{
    if (*used >= (size_t)CP_SNAP_MAX_ITEMS) {
        s->overflow = true;
        return;
    }
    w->items[*used] = *item;
    (*used)++;
}

static void write_group(CpNetMembers *w, CpSnapshot *s, size_t finding, // NOLINT(bugprone-easily-swappable-parameters)
                        size_t *used)
{
    CpMemberGroup *group = &w->groups[w->finding_group[finding]];
    if (!group->stored) {
        store_group(s, group);
    }
    s->findings[finding].text = group->text;
    const size_t count = group->listed
        + (group->count > group->listed ? 1U : 0U);
    for (size_t i = 0U; i < count; ++i) {
        put_item(w, s, used, &group->items[i]);
    }
}

/* KiCad can name a net two times, and both findings then have all of its members.
 * One of them is sufficient, if nothing else is different. */
static bool is_repeated(CpNetMembers *w, const CpSnapshot *s, size_t finding) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSnapFinding *own = &s->findings[finding];
    CpMemberGroup *group = &w->groups[w->finding_group[finding]];
    for (uint32_t at = group->findings; at != 0U && !cp_finding_is_unsure(s, own);
         at = w->next_finding[at - 1U]) {
        const CpSnapFinding *other = &w->written[at - 1U];
        if (own->excluded == other->excluded
            && cp_text_is(cp_snap_text(s, own->state),
                          cp_snap_text(s, other->state))
            && cp_text_is(cp_snap_text(s, own->sheet),
                          cp_snap_text(s, other->sheet))
            && cp_text_is(cp_snap_text(s, own->severity),
                          cp_snap_text(s, other->severity))) {
            return true;
        }
    }
    w->written[finding] = *own;
    w->next_finding[finding] = group->findings;
    group->findings = (uint32_t)(finding + 1U);
    return false;
}

static void write_items(CpNetMembers *w, CpSnapshot *s, size_t finding, // NOLINT(bugprone-easily-swappable-parameters)
                        bool listed, size_t *used)
{
    const CpSnapRange old = s->findings[finding].items;
    const size_t start = *used;
    if (listed) {
        write_group(w, s, finding, used);
    }
    for (size_t i = 0U; i < old.count && !listed; ++i) {
        put_item(w, s, used, &s->items[old.start + i]);
    }
    s->findings[finding].items.start = start;
    s->findings[finding].items.count = *used - start;
}

void cp_members_finish(CpNetMembers *work, CpSnapshot *snapshot)
{
    CpNetMembers *w = work;
    CpSnapshot *s = snapshot;
    size_t used = 0U;
    size_t count = 0U;
    for (size_t i = 0U; i < s->finding_count; ++i) {
        /* A group without the object that KiCad names is of another net. */
        const bool listed = (bool)(w->states[i] == CP_MEMBERS_LIST
            && w->groups[w->finding_group[i]].count > 0U);
        if (!listed && w->states[i] != CP_MEMBERS_KEEP) {
            cp_finding_lose(s, &s->findings[i]);
        }
        if (listed && is_repeated(w, s, i)) {
            continue;
        }
        write_items(w, s, i, listed, &used);
        s->findings[count] = s->findings[i];
        count++;
    }
    for (size_t i = 0U; i < used; ++i) {
        s->items[i] = w->items[i];
    }
    s->finding_count = count;
    s->item_count = used;
}
