#include "finding_state.h"
#include "erc_report.h"
#include "index_sort.h"
#include "text.h"

typedef enum {
    /* The state of all nets of the objects that KiCad names. */
    MODE_NET = 0,
    /* KiCad gives one finding for each faulty object and names it. */
    MODE_EXACT = 1,
    /* KiCad compares the pins of one part. */
    MODE_PART = 2,
    /* KiCad names three units that the part does not have, at most. */
    MODE_UNITS = 3,
    /* KiCad names one end of the object. */
    MODE_GRID = 4,
    /* KiCad names the object and not the text. */
    MODE_VARIABLES = 5,
    /* The text of KiCad has the fault. */
    MODE_WORDS = 6
} Mode;

/* anywhere is true for a rule that KiCad reports at the root sheet, also for an
 * object of another sheet. */
typedef struct {
    const char *rule;
    Mode mode;
    bool anywhere;
} Rule;

static const Rule rules[] = {
    {"multiple_net_names", MODE_NET, false},
    {"no_connect_dangling", MODE_NET, false},
    {"pin_to_pin", MODE_NET, false},
    {"pin_not_driven", MODE_NET, false},
    {"power_pin_not_driven", MODE_NET, false},
    {"same_local_global_label", MODE_NET, false},
    {"same_local_global_power", MODE_NET, false},
    {"different_unit_net", MODE_PART, false},
    {"duplicate_pins", MODE_PART, false},
    {"missing_unit", MODE_UNITS, false},
    {"missing_input_pin", MODE_UNITS, false},
    {"missing_bidi_pin", MODE_UNITS, false},
    {"missing_power_pin", MODE_UNITS, false},
    {"endpoint_off_grid", MODE_GRID, true},
    {"unresolved_variable", MODE_VARIABLES, true},
    {"generic-warning", MODE_WORDS, true},
    {"generic-error", MODE_WORDS, true},
    {"duplicate_sheet_names", MODE_EXACT, true},
    {"similar_labels", MODE_EXACT, false},
    {"similar_power", MODE_EXACT, false},
    {"similar_label_and_power", MODE_EXACT, false},
    {"single_global_label", MODE_EXACT, false},
    {"different_unit_footprint", MODE_EXACT, true},
    {"ground_pin_not_ground", MODE_EXACT, false},
    {"stacked_pin_name", MODE_EXACT, false},
    {"field_name_whitespace", MODE_EXACT, false},
    {"undefined_netclass", MODE_EXACT, true},
    {"simulation_model_issue", MODE_EXACT, true},
    {"lib_symbol_issues", MODE_EXACT, true},
    {"lib_symbol_mismatch", MODE_EXACT, true},
    {"footprint_link_issues", MODE_EXACT, true},
    {"footprint_filter", MODE_EXACT, true}
};

/* How sure it is that an object of a sheet is the item of KiCad. */
enum {
    LEVEL_NONE = 0,
    /* Any object at the place, because the item has no UUID in the file. */
    LEVEL_PLACE = 1,
    LEVEL_OBJECT = 2,
    /* The object is on the sheet of the finding. */
    LEVEL_SHEET = 3
};

/* The words of a state that is not sure. */
static const struct {
    const char *word;
    const char *reason;
} reasons[] = {
    {"not_followed", "it cannot follow this net"},
    {"text_variable", "a name of a net has a text variable that only KiCad resolves"},
    {"bus_alias", "a sheet file has the bus aliases of an earlier format"},
    {"equal_uuids", "two sheet files have objects with equal UUIDs"},
    {"limit", "a sheet file cannot be read or is over a limit"}
};

enum { REASON_LOST = 0, REASON_VARIABLE, REASON_ALIAS, REASON_TWICE, REASON_LIMIT,
       REASON_COUNT };

static const char reason_start[] = "Copperline cannot find a new fault here, because ";

/* One use of a sheet file. */
typedef struct {
    CpFindingStates *w;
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

/* The rest of a text after this start, or the empty text. */
static const char *text_after(const char *text, const char *start) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t length = 0U;
    while (start[length] != '\0') {
        length++;
    }
    return length > 0U && starts_with(text, start) ? &text[length] : "";
}

/* Reasons */

static size_t reason_of(const CpSnapshot *s, const CpSnapFinding *finding)
{
    size_t i = 0U;
    while (i < (size_t)REASON_COUNT
           && !cp_text_is(cp_snap_text(s, finding->state), reasons[i].word)) {
        i++;
    }
    return i;
}

bool cp_finding_is_unsure(const CpSnapshot *snapshot,
                          const CpSnapFinding *finding)
{
    return (bool)(reason_of(snapshot, finding) < (size_t)REASON_COUNT);
}

void cp_finding_lose(CpSnapshot *snapshot, CpSnapFinding *finding)
{
    if (!cp_finding_is_unsure(snapshot, finding)) {
        finding->state = cp_snap_store(snapshot, reasons[REASON_LOST].word);
    }
}

bool cp_finding_has_reason(const char *text)
{
    return (bool)(text != NULL && starts_with(text, reason_start));
}

void cp_findings_explain(CpSnapshot *snapshot, char *buffer, size_t cap)
{
    for (size_t i = 0U; i < snapshot->finding_count; ++i) {
        CpSnapFinding *finding = &snapshot->findings[i];
        const size_t reason = reason_of(snapshot, finding);
        CpText text;
        if (reason == (size_t)REASON_COUNT) {
            continue;
        }
        cp_text_init(&text, buffer, cap);
        cp_text_add(&text, reason_start);
        cp_text_add(&text, reasons[reason].reason);
        cp_text_add(&text, ". Examine it in KiCad. ");
        cp_text_add(&text, cp_snap_text(snapshot, finding->text));
        finding->text = cp_snap_store(snapshot,
                                      text.failed ? reason_start : buffer);
    }
}

/* Start */

/* The number is in mils, and 50 mils is the default of KiCad. */
static int64_t read_grid(const CpSnapshot *s)
{
    int64_t size = 50000000;
    for (size_t i = 0U; i < s->setting_count; ++i) {
        const char *value = cp_snap_text(s, s->settings[i].value);
        size_t length = 0U;
        if (!cp_text_is(cp_snap_text(s, s->settings[i].name),
                        "connection_grid_size")) {
            continue;
        }
        while (value[length] != '\0') {
            length++;
        }
        size = cp_erc_position(value, length, &size) ? size : 0;
    }
    return size / 10000 * 254;
}

void cp_findings_start(CpFindingStates *work, const CpSnapshot *snapshot)
{
    if (work == NULL || snapshot == NULL) {
        return;
    }
    cp_state_start(&work->net, snapshot);
    work->active = false;
    work->anchor_count = 0U;
    work->key_count = 0U;
    work->file = 0U;
    work->grid = read_grid(snapshot);
    cp_zero_bytes(work->levels, sizeof work->levels);
    cp_zero_bytes(work->files, sizeof work->files);
    cp_zero_bytes(work->twice, sizeof work->twice);
    cp_zero_bytes(work->keys, sizeof work->keys);
    cp_zero_bytes(work->units, sizeof work->units);
    cp_zero_bytes(work->sums, sizeof work->sums);
    cp_zero_bytes(work->doubts, sizeof work->doubts);
    for (size_t i = 0U; i < snapshot->finding_count; ++i) {
        const char *rule = cp_snap_text(snapshot, snapshot->findings[i].rule);
        size_t at = 0U;
        while (at < sizeof rules / sizeof rules[0]
               && !cp_text_is(rule, rules[at].rule)) {
            at++;
        }
        const bool known = (bool)(at < sizeof rules / sizeof rules[0]);
        work->modes[i] = (uint8_t)(known ? rules[at].mode : MODE_NET);
        work->anywhere[i] = (bool)(!known || rules[at].anywhere);
        work->active = (bool)(work->active
                              || snapshot->findings[i].items.count > 0U);
    }
}

bool cp_findings_need(const CpFindingStates *work)
{
    return work->active;
}

void cp_findings_lose(CpFindingStates *work)
{
    work->net.graph.lost = true;
}

void cp_findings_text(CpFindingStates *work, const char *file, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *text, size_t length)
{
    cp_state_text(&work->net, file, text, length);
}

/* The objects that KiCad names */

/* KiCad writes "Symbol U1 [LIBRARY]", and for a pin "Symbol U1 Pin 1 [NAME, TYPE,
 * SHAPE]" or "Symbol U1 Hidden pin 1 [". The report has the UUID of a pin, and
 * the map has only that of its symbol. */
static bool is_named(const CpNetSheet *x, const char *text, size_t node)
{
    static const char symbol[] = "Symbol ";
    static const char *const words[] = {" Pin ", " Hidden pin "};
    const unsigned kinds = (unsigned)(CP_NET_PINS | CP_NET_SYMBOLS);
    if ((cp_net_kind(x, node) & kinds) == 0U || !starts_with(text, symbol)) {
        return false;
    }
    const bool pin = cp_net_is_pin(node);
    const size_t own = pin ? cp_net_pin(x, node)->item : node;
    const char *after = text_after(&text[sizeof symbol - 1U],
                                   cp_net_reference(x, own));
    if (!pin) {
        return starts_with(after, " [");
    }
    after = text_after(after, words[starts_with(after, words[1]) ? 1U : 0U]);
    after = text_after(after, cp_rv_word(x->map, cp_net_pin(x, node)->number));
    return starts_with(after, " ");
}

static bool connects(const CpNetSheet *x, size_t node)
{
    return (bool)((cp_net_kind(x, node) & (unsigned)CP_NET_CONNECTS) != 0U
                  && cp_net_is_used(x, node));
}

static bool add_anchor(const Sheet *x, const CpFindingAnchor *like, size_t node)
{
    CpFindingStates *w = x->w;
    if (!connects(&x->n, node)) {
        return false;
    }
    if (w->anchor_count >= (size_t)CP_FINDINGS_MAX_ANCHORS) {
        cp_findings_lose(w);
        return false;
    }
    w->anchors[w->anchor_count] = *like;
    w->anchors[w->anchor_count].node = cp_graph_node(&w->net.graph, &x->n, node);
    w->anchor_count++;
    return true;
}

/* All pins of the symbol, or of the sheet. */
static bool add_pins(const Sheet *x, const CpFindingAnchor *like, size_t node)
{
    const CpRvMap *map = x->n.map;
    bool added = false;
    if (map->items[node].kind == CP_RV_SYMBOL) {
        for (size_t at = cp_net_first_pin(&x->n, node); at < cp_net_limit(&x->n)
             && cp_net_pin(&x->n, at)->item == node; ++at) {
            added = (bool)(add_anchor(x, like, at) || added);
        }
        return added;
    }
    for (size_t i = 0U; i < map->item_count; ++i) {
        if (map->items[i].kind == CP_RV_SHEET_PIN
            && map->items[i].parent == node) {
            added = (bool)(add_anchor(x, like, i) || added);
        }
    }
    return added;
}

static uint64_t hash_reference(const CpNetSheet *x, size_t item)
{
    uint64_t hash = CP_HASH_START;
    cp_hash_fnv1a_text(&hash, cp_net_reference(x, item));
    return hash;
}

static void add_end(const Sheet *x, uint64_t *hash, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                    int64_t left, int64_t top)
{
    const int64_t grid = x->w->grid;
    const bool off = (bool)(grid == 0 || left % grid != 0 || top % grid != 0);
    cp_hash_fnv1a_text(hash, name);
    cp_hash_fnv1a_text(hash, off ? " off\n" : " on\n");
}

/* Which ends or pins of the object are not on the grid. */
static uint64_t hash_ends(const Sheet *x, size_t node)
{
    const CpNetSheet *n = &x->n;
    const CpRvItem *item = cp_net_item(n, node);
    const size_t own = cp_net_is_pin(node) ? cp_net_pin(n, node)->item : node;
    uint64_t hash = CP_HASH_START;
    if (item->kind != CP_RV_SYMBOL) {
        add_end(x, &hash, "1", item->x, item->y);
        add_end(x, &hash, "2", item->x2, item->y2);
        return hash;
    }
    for (size_t at = cp_net_first_pin(n, own); at < cp_net_limit(n)
         && cp_net_pin(n, at)->item == own; ++at) {
        const CpRvPin *pin = cp_net_pin(n, at);
        if (cp_net_is_used(n, at)) {
            add_end(x, &hash, cp_rv_word(n->map, pin->number), pin->x, pin->y);
        }
    }
    return hash;
}

/* Note one object that can be the item. False if the mode has no use for it. */
static bool note_object(const Sheet *x, const CpFindingAnchor *like,
                        size_t node)
{
    CpFindingStates *w = x->w;
    const unsigned kind = cp_net_kind(&x->n, node);
    const Mode mode = (Mode)w->modes[like->owner];
    const bool part = (bool)((kind & (unsigned)(CP_NET_PINS | CP_NET_SYMBOLS))
                             != 0U);
    if (mode == MODE_NET) {
        return (kind & (unsigned)(CP_NET_SYMBOLS | CP_NET_SHEETS)) != 0U
            ? add_pins(x, like, node) : add_anchor(x, like, node);
    }
    if (mode == MODE_PART || mode == MODE_UNITS) {
        w->keys[like->owner] = part ? hash_reference(&x->n,
            cp_net_is_pin(node) ? cp_net_pin(&x->n, node)->item : node)
            : w->keys[like->owner];
        return part;
    }
    if (mode == MODE_GRID) {
        w->keys[like->owner] = hash_ends(x, node);
    }
    return true;
}

/* Find one item of KiCad on this use of the sheet file. home is true on the
 * sheet of the finding. On another sheet, the place alone says nothing, because
 * each sheet can have an object there. The UUID of the file is good also if only
 * the save of an upgrade added it, because KiCad read the same file. */
static void find_item(const Sheet *x, size_t finding, size_t item, bool home) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpFindingStates *w = x->w;
    const CpSnapItem *own = &x->n.s->items[item];
    const bool place = (bool)(home || x->n.s->sheet_count == 1U);
    const char *uuid = cp_snap_text(x->n.s, own->uuid);
    for (size_t at = cp_net_near(x->n.places, own, 0U);
         at < x->n.places->count;
         at = cp_net_near(x->n.places, own, at + 1U)) {
        const size_t node = x->n.places->spots[x->n.places->order[at]].node;
        const bool same = (bool)(!cp_net_is_pin(node) && uuid[0] != '\0'
            && cp_text_is(uuid, cp_rv_word(x->n.map,
                                           cp_net_item(&x->n, node)->uuid)));
        const bool sure = (bool)(same || is_named(&x->n,
            cp_snap_text(x->n.s, own->text), node));
        const uint32_t level = !sure ? (uint32_t)LEVEL_PLACE
            : home ? (uint32_t)LEVEL_SHEET : (uint32_t)LEVEL_OBJECT;
        const CpFindingAnchor like = {(uint32_t)finding, 0U, (uint32_t)item,
                                      level};
        if (level < w->levels[item] || !cp_net_is_used(&x->n, node)
            || (!sure && (!place || !connects(&x->n, node)))
            || !note_object(x, &like, node)) {
            continue;
        }
        w->levels[item] = (uint8_t)level;
        w->twice[finding] = (bool)(w->twice[finding]
            || (same && w->files[item] != 0U && w->files[item] != w->file));
        w->files[item] = same ? w->file : w->files[item];
    }
}

/* The report has the sheet of the first item only. */
static void find_objects(const Sheet *x, size_t finding, bool home) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSnapRange items = x->n.s->findings[finding].items;
    const Mode mode = (Mode)x->w->modes[finding];
    const bool all = (bool)(mode == MODE_NET || mode == MODE_EXACT);
    const size_t start = home || x->w->anywhere[finding] ? 0U : 1U;
    for (size_t i = start; i < items.count && (i == 0U || all); ++i) {
        find_item(x, finding, items.start + i, home);
    }
}

static void find_findings(const Sheet *x)
{
    const CpSnapshot *s = x->n.s;
    const char *path = cp_snap_text(s, s->sheets[x->n.sheet].path);
    for (size_t i = 0U; i < s->finding_count; ++i) {
        find_objects(x, i, (bool)(!x->w->anywhere[i]
            && cp_text_is(cp_snap_text(s, s->findings[i].sheet), path)));
    }
}

/* Parts */

static int order_key(const void *context, size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpFindingStates *w = context;
    const uint64_t a = w->keys[left];
    const uint64_t b = w->keys[right];
    if (a == b) {
        return cp_net_by_number((int64_t)left, (int64_t)right);
    }
    return a < b ? -1 : 1;
}

/* The first place in the order with this key, or the number of findings. All
 * findings of one part use this place. */
static size_t find_key(const CpFindingStates *w, uint64_t key)
{
    size_t low = 0U;
    size_t high = w->key_count;
    while (low < high) {
        const size_t middle = low + ((high - low) / 2U);
        const bool before = (bool)(w->keys[w->key_order[middle]] < key);
        low = before ? middle + 1U : low;
        high = before ? high : middle;
    }
    return low < w->key_count && w->keys[w->key_order[low]] == key
        ? low : w->key_count;
}

/* The units of each part on this sheet, and the nets of their pins. */
static void read_parts(const Sheet *x)
{
    CpFindingStates *w = x->w;
    for (size_t i = 0U; i < x->n.map->item_count && w->key_count > 0U; ++i) {
        if (x->n.map->items[i].kind != CP_RV_SYMBOL) {
            continue;
        }
        const size_t key = find_key(w, hash_reference(&x->n, i));
        if (key == w->key_count) {
            continue;
        }
        const unsigned char unit = (unsigned char)(cp_net_unit(&x->n, i)
                                                   & 0xFFU);
        uint64_t hash = CP_HASH_START;
        cp_hash_fnv1a_update(&hash, &unit, 1U);
        w->units[key] += hash;
        const CpFindingAnchor like = {(uint32_t)(CP_SNAP_MAX_FINDINGS + key), 0U,
                                      (uint32_t)CP_SNAP_MAX_ITEMS, 0U};
        (void)add_pins(x, &like, i);
    }
}

void cp_findings_read(CpFindingStates *work, const CpNetSheet *x,
                      const char *file, bool second)
{
    const CpSnapshot *s = x->s;
    Sheet sheet = {work, *x};
    if (work->net.graph.lost) {
        return;
    }
    cp_state_follow(&work->net, x);
    if (second) {
        cp_state_touch(&work->net, x);
    }
    work->file += second ? 0U : 1U;
    for (size_t i = 0U; i < s->sheet_count; ++i) {
        sheet.n.sheet = i;
        if (!cp_text_is(cp_snap_text(s, s->sheets[i].file), file)) {
            continue;
        }
        cp_net_read_uses(&sheet.n);
        if (second) {
            cp_state_sum(&work->net, &sheet.n);
            read_parts(&sheet);
        } else {
            cp_state_add(&work->net, &sheet.n);
            find_findings(&sheet);
        }
    }
}

void cp_findings_join(CpFindingStates *work, const CpSnapshot *snapshot)
{
    cp_state_join(&work->net);
    for (size_t i = 0U; i < snapshot->finding_count; ++i) {
        const Mode mode = (Mode)work->modes[i];
        if ((mode == MODE_PART || mode == MODE_UNITS)
            && snapshot->findings[i].items.count > 0U
            && work->levels[snapshot->findings[i].items.start] != 0U) {
            work->key_order[work->key_count] = i;
            work->key_count++;
        }
    }
    cp_index_sort(work->key_order, work->key_count, order_key, work);
}

/* Write */

static int order_anchor(const void *context, size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpFindingStates *w = context;
    const CpFindingAnchor *a = &w->anchors[left];
    const CpFindingAnchor *b = &w->anchors[right];
    const int order = cp_net_by_number((int64_t)a->owner, (int64_t)b->owner);
    return order != 0 ? order : cp_net_by_number((int64_t)a->node,
                                                 (int64_t)b->node);
}

/* The best objects of an item are sufficient. Then each net counts one time,
 * because KiCad can name another object of the same net in the next run. */
static void sum_nets(CpFindingStates *w)
{
    size_t kept = 0U;
    for (size_t i = 0U; i < w->anchor_count; ++i) {
        CpFindingAnchor anchor = w->anchors[i];
        if (anchor.item < (uint32_t)CP_SNAP_MAX_ITEMS
            && anchor.level != w->levels[anchor.item]) {
            continue;
        }
        anchor.node = cp_graph_top(&w->net.graph, anchor.node);
        w->anchors[kept] = anchor;
        kept++;
    }
    cp_index_order(w->anchor_order, kept, order_anchor, w);
    for (size_t i = 0U; i < kept; ++i) {
        const CpFindingAnchor *own = &w->anchors[w->anchor_order[i]];
        const CpFindingAnchor *last = &w->anchors[w->anchor_order[i > 0U
            ? i - 1U : 0U]];
        if (i > 0U && own->owner == last->owner && own->node == last->node) {
            continue;
        }
        const CpDoubt doubt = cp_state_doubt(&w->net, own->node);
        w->sums[own->owner] += cp_state_of(&w->net, own->node);
        w->doubts[own->owner] = doubt != CP_DOUBT_NONE
            ? (uint8_t)doubt : w->doubts[own->owner];
    }
}

static bool is_found(const CpFindingStates *w, const CpSnapFinding *finding,
                     Mode mode)
{
    const size_t count = mode == MODE_NET ? finding->items.count : 1U;
    for (size_t i = 0U; i < count; ++i) {
        if (w->levels[finding->items.start + i] == (uint8_t)LEVEL_NONE) {
            return false;
        }
    }
    return (bool)(finding->items.count > 0U);
}

/* Why the state is not sure, or the number of reasons. */
static size_t doubt_of(const CpFindingStates *w, const CpSnapshot *s,
                       size_t finding, size_t owner) // NOLINT(bugprone-easily-swappable-parameters)
{
    static const size_t words[] = {REASON_COUNT, REASON_VARIABLE, REASON_ALIAS,
                                   REASON_LIMIT};
    const Mode mode = (Mode)w->modes[finding];
    if (w->twice[finding]) {
        return (size_t)REASON_TWICE;
    }
    if (mode == MODE_EXACT || mode == MODE_WORDS) {
        return (size_t)REASON_COUNT;
    }
    if (w->net.graph.lost) {
        return (size_t)REASON_LIMIT;
    }
    if (mode != MODE_VARIABLES
        && !is_found(w, &s->findings[finding], mode)) {
        return (size_t)REASON_LOST;
    }
    return mode == MODE_NET || mode == MODE_PART ? words[w->doubts[owner]]
                                                 : (size_t)REASON_COUNT;
}

static uint64_t hash_finding(const CpFindingStates *w, const CpSnapshot *s,
                             size_t finding, size_t owner) // NOLINT(bugprone-easily-swappable-parameters)
{
    const size_t part = owner - (size_t)CP_SNAP_MAX_FINDINGS;
    uint64_t hash = CP_HASH_START;
    switch ((Mode)w->modes[finding]) {
    case MODE_PART:
        return w->units[part] + w->sums[owner];
    case MODE_UNITS:
        return w->units[part];
    case MODE_GRID:
        return w->keys[finding];
    case MODE_VARIABLES:
        return w->net.variables;
    case MODE_WORDS:
        cp_hash_fnv1a_text(&hash, cp_snap_text(s, s->findings[finding].text));
        return hash;
    default:
        return w->sums[owner];
    }
}

void cp_findings_finish(CpFindingStates *work, CpSnapshot *snapshot)
{
    enum { WORD_CAP = 32 };
    CpFindingStates *w = work;
    char word[WORD_CAP];
    if (!w->net.graph.lost) {
        sum_nets(w);
    }
    for (size_t i = 0U; i < snapshot->finding_count; ++i) {
        CpSnapFinding *finding = &snapshot->findings[i];
        const Mode mode = (Mode)w->modes[i];
        const size_t part = find_key(w, w->keys[i]);
        const bool shared = (bool)((mode == MODE_PART || mode == MODE_UNITS)
                                   && part < w->key_count);
        const size_t owner = shared ? (size_t)CP_SNAP_MAX_FINDINGS + part : i;
        const size_t reason = doubt_of(w, snapshot, i, owner);
        if (reason < (size_t)REASON_COUNT) {
            finding->state = cp_snap_store(snapshot, reasons[reason].word);
        } else if (mode != MODE_EXACT
                   && cp_hash_format(word, hash_finding(w, snapshot, i, owner))) {
            finding->state = cp_snap_store(snapshot, word);
        }
    }
}
