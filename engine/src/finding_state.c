#include "finding_state.h"
#include "erc_report.h"
#include "index_sort.h"
#include "text.h"

/* The inputs that need the nets of the sheets. */
enum {
    PART_INPUTS = CP_INPUT_PART | CP_INPUT_UNITS | CP_INPUT_PINS,
    NET_INPUTS = CP_INPUT_NETS | CP_INPUT_PART,
    SHEET_INPUTS = CP_INPUT_PART | CP_INPUT_UNITS | CP_INPUT_PINS
        | CP_INPUT_NETS | CP_INPUT_ENDS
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

/* The words of a state that is not sure. The digest of all files follows the word,
 * so the finding is the same one only if the project is the same. */
static const struct {
    const char *word;
    const char *reason;
} reasons[] = {
    {"not_followed", "it cannot find this object or follow its net"},
    {"text_variable", "a name of a net has a text variable that only KiCad resolves"},
    {"bus_alias", "a sheet file has the bus aliases of an earlier format"},
    {"equal_uuids", "two sheet files have objects with equal UUIDs"},
    {"limit", "a file of the project cannot be read or is over a limit"},
    {"text_value", "a text has a variable with a value that only KiCad knows"},
    {"other_library",
     "the library of the symbol or its footprint is not in the project or in KiCad"},
    {"all_files", "it does not know each input of this rule"}
};

enum { REASON_LOST = 0, REASON_VARIABLE, REASON_ALIAS, REASON_TWICE, REASON_LIMIT,
       REASON_VALUE, REASON_LIBRARY, REASON_FILES, REASON_COUNT };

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
    const char *state = cp_snap_text(s, finding->state);
    size_t i = 0U;
    while (i < (size_t)REASON_COUNT
           && !cp_text_is(state, reasons[i].word)
           && !starts_with(text_after(state, reasons[i].word), " ")) {
        i++;
    }
    return i;
}

bool cp_finding_is_unsure(const CpSnapshot *snapshot,
                          const CpSnapFinding *finding)
{
    return (bool)(reason_of(snapshot, finding) < (size_t)REASON_COUNT);
}

/* Without a digest, nobody knows if the files are the same. */
bool cp_finding_is_lost(const CpSnapshot *snapshot,
                        const CpSnapFinding *finding)
{
    const size_t reason = reason_of(snapshot, finding);
    return (bool)(reason < (size_t)REASON_COUNT
        && cp_text_is(cp_snap_text(snapshot, finding->state),
                      reasons[reason].word));
}

static void set_reason(CpSnapshot *s, CpSnapFinding *finding, size_t reason)
{
    enum { STATE_CAP = 64 };
    const char *digest = cp_snap_text(s, s->digest);
    char state[STATE_CAP];
    CpText text;
    cp_text_init(&text, state, sizeof state);
    cp_text_add(&text, reasons[reason].word);
    cp_text_add(&text, digest[0] != '\0' ? " " : "");
    cp_text_add(&text, digest);
    finding->state = cp_snap_store(s, text.failed ? reasons[reason].word
                                                  : state);
}

void cp_finding_lose(CpSnapshot *snapshot, CpSnapFinding *finding)
{
    if (!cp_finding_is_unsure(snapshot, finding)) {
        set_reason(snapshot, finding, (size_t)REASON_LOST);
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

static uint64_t hash_word(const char *text)
{
    uint64_t hash = CP_HASH_START;
    cp_hash_fnv1a_text(&hash, text);
    return hash;
}

static CpObjectSlot *slot_of(CpFindingStates *w, size_t finding, size_t number) // NOLINT(bugprone-easily-swappable-parameters)
{
    return &w->objects.slots[(finding * (size_t)CP_OBJECT_PER_FINDING)
                             + number];
}

/* The objects with texts. KiCad gives an object without a UUID a random one, which
 * no file has. */
static void want_objects(CpFindingStates *w, const CpSnapshot *s,
                         size_t finding)
{
    const CpSnapRange items = s->findings[finding].items;
    for (size_t i = 0U; i < w->rules[finding]->objects && i < items.count;
         ++i) {
        CpObjectSlot *slot = slot_of(w, finding, i);
        slot->inputs = w->rules[finding]->inputs;
        slot->uuid = hash_word(cp_snap_text(s,
            s->items[items.start + i].uuid));
    }
}

void cp_findings_start(CpFindingStates *work, const CpSnapshot *snapshot)
{
    if (work == NULL || snapshot == NULL) {
        return;
    }
    cp_state_start(&work->net, snapshot);
    cp_objects_start(&work->objects);
    cp_pairs_start(&work->pairs);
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
    cp_zero_bytes(work->unknown, sizeof work->unknown);
    cp_zero_bytes(work->sums, sizeof work->sums);
    cp_zero_bytes(work->doubts, sizeof work->doubts);
    for (size_t i = 0U; i < snapshot->finding_count; ++i) {
        const CpSnapFinding *finding = &snapshot->findings[i];
        work->rules[i] = cp_rule_inputs(cp_snap_text(snapshot, finding->rule));
        work->active = (bool)(work->active || (finding->items.count > 0U
            && work->rules[i]->inputs != (unsigned)CP_INPUT_PROJECT));
        want_objects(work, snapshot, i);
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
                      const char *text, size_t length, bool second)
{
    if (second) {
        cp_objects_read(&work->objects, file, text, length);
        return;
    }
    work->file++;
    cp_state_text(&work->net, text, length);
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
    return hash_word(cp_net_reference(x, item));
}

static void add_end(const Sheet *x, uint64_t *hash, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                    int64_t left, int64_t top)
{
    const int64_t grid = x->w->grid;
    const bool off = (bool)(grid == 0 || left % grid != 0 || top % grid != 0);
    cp_hash_fnv1a_text(hash, name);
    cp_hash_fnv1a_text(hash, off ? " off\n" : " on\n");
}

/* Which ends or pins of the object are not on the grid. KiCad does not examine a
 * pin with the type for no connection. */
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
            cp_input_number(&hash, (uint64_t)pin->type);
        }
    }
    return hash;
}

/* Note one object that can be the item. False if the rule has no use for it. */
static bool note_object(const Sheet *x, const CpFindingAnchor *like,
                        size_t node)
{
    CpFindingStates *w = x->w;
    const unsigned kind = cp_net_kind(&x->n, node);
    const unsigned inputs = w->rules[like->owner]->inputs;
    const bool part = (bool)((kind & (unsigned)(CP_NET_PINS | CP_NET_SYMBOLS))
                             != 0U);
    if ((inputs & (unsigned)CP_INPUT_NETS) != 0U) {
        return (kind & (unsigned)(CP_NET_SYMBOLS | CP_NET_SHEETS)) != 0U
            ? add_pins(x, like, node) : add_anchor(x, like, node);
    }
    if ((inputs & (unsigned)PART_INPUTS) != 0U) {
        w->keys[like->owner] = part ? hash_reference(&x->n,
            cp_net_is_pin(node) ? cp_net_pin(&x->n, node)->item : node)
            : w->keys[like->owner];
        return part;
    }
    if ((inputs & (unsigned)CP_INPUT_ENDS) != 0U) {
        w->keys[like->owner] = hash_ends(x, node);
    }
    return true;
}

/* The report has the UUID of a pin, which the file does not always have. The
 * symbol of the pin has the texts. */
static void note_slot(const Sheet *x, const CpFindingAnchor *like, size_t node)
{
    CpFindingStates *w = x->w;
    const size_t number = like->item
        - x->n.s->findings[like->owner].items.start;
    const CpRvItem *item = cp_net_item(&x->n, node);
    const char *uuid = cp_rv_word(x->n.map, item->uuid);
    if (number < w->rules[like->owner]->objects
        && like->level >= (uint32_t)LEVEL_OBJECT) {
        CpObjectSlot *slot = slot_of(w, like->owner, number);
        slot->uuid = uuid[0] != '\0' ? hash_word(uuid)
                                     : cp_objects_place(item->start);
        slot->file = w->file;
    }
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
        note_slot(x, &like, node);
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
    const CpRuleInputs *rule = x->w->rules[finding];
    const bool all = (bool)((rule->inputs & (unsigned)CP_INPUT_NETS) != 0U
                            || rule->objects > 1U);
    const size_t start = home || rule->anywhere ? 0U : 1U;
    for (size_t i = start; i < items.count && (i == 0U || all); ++i) {
        find_item(x, finding, items.start + i, home);
    }
}

static void find_findings(const Sheet *x)
{
    const CpSnapshot *s = x->n.s;
    const char *path = cp_snap_text(s, s->sheets[x->n.sheet].path);
    for (size_t i = 0U; i < s->finding_count; ++i) {
        find_objects(x, i, (bool)(!x->w->rules[i]->anywhere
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

/* The units of each part on this sheet with their definitions, and the nets of
 * their pins. */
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
        const CpRvItem *item = &x->n.map->items[i];
        const uint64_t pins = cp_objects_pins(&w->objects,
            cp_rv_word(x->n.map, item->definition));
        cp_input_number(&hash, pins);
        cp_hash_add(&w->units[key], hash);
        w->unknown[key] = (bool)(w->unknown[key] || pins == 0U);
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
    for (size_t i = 0U; i < s->sheet_count; ++i) {
        sheet.n.sheet = i;
        if (!cp_text_is(cp_snap_text(s, s->sheets[i].file), file)) {
            continue;
        }
        cp_net_read_uses(&sheet.n);
        if (second) {
            cp_state_sum(&work->net, &sheet.n);
            read_parts(&sheet);
            cp_pairs_choose(&work->pairs, &sheet.n);
        } else {
            cp_state_add(&work->net, &sheet.n);
            find_findings(&sheet);
            cp_pairs_find(&work->pairs, &sheet.n);
        }
    }
}

void cp_findings_join(CpFindingStates *work, const CpSnapshot *snapshot)
{
    cp_state_join(&work->net);
    cp_objects_sort(&work->objects);
    cp_pairs_join(&work->pairs, snapshot);
    for (size_t i = 0U; i < snapshot->finding_count; ++i) {
        if ((work->rules[i]->inputs & (unsigned)PART_INPUTS) != 0U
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
        cp_hash_add(&w->sums[own->owner], cp_state_of(&w->net, own->node));
        w->doubts[own->owner] = doubt != CP_DOUBT_NONE
            ? (uint8_t)doubt : w->doubts[own->owner];
    }
}

static bool is_found(const CpFindingStates *w, const CpSnapFinding *finding,
                     unsigned inputs)
{
    const size_t count = (inputs & (unsigned)CP_INPUT_NETS) != 0U
        ? finding->items.count : 1U;
    for (size_t i = 0U; i < count; ++i) {
        if (w->levels[finding->items.start + i] == (uint8_t)LEVEL_NONE) {
            return false;
        }
    }
    return true;
}

/* The finding, or the part of all findings with this reference. */
static size_t owner_of(const CpFindingStates *w, size_t finding)
{
    const bool part =
        (bool)((w->rules[finding]->inputs & (unsigned)PART_INPUTS) != 0U);
    const size_t key = part ? find_key(w, w->keys[finding]) : w->key_count;
    return key < w->key_count ? (size_t)CP_SNAP_MAX_FINDINGS + key : finding;
}

/* Add the objects with texts. The result is the reason that they are not sure, or
 * the number of reasons. */
static size_t add_objects(const CpFindingStates *w, const CpSnapshot *s,
                          size_t finding, uint64_t *hash)
{
    static const size_t words[] = {REASON_COUNT, REASON_LOST, REASON_TWICE,
                                   REASON_VALUE, REASON_LIMIT, REASON_LIBRARY};
    size_t reason = (size_t)REASON_COUNT;
    for (size_t i = 0U; i < w->rules[finding]->objects; ++i) {
        const CpObjectResult result = i < s->findings[finding].items.count
            ? cp_objects_value(&w->objects,
                (finding * (size_t)CP_OBJECT_PER_FINDING) + i, hash)
            : CP_OBJECT_ABSENT;
        reason = result == CP_OBJECT_GOOD ? reason : words[result];
    }
    return reason;
}

/* Why the inputs from the nets are not sure, or the number of reasons. */
static size_t doubt_of(const CpFindingStates *w, const CpSnapshot *s,
                       size_t finding)
{
    static const size_t words[] = {REASON_COUNT, REASON_VARIABLE, REASON_ALIAS,
                                   REASON_LIMIT};
    const unsigned inputs = w->rules[finding]->inputs;
    if (w->twice[finding]) {
        return (size_t)REASON_TWICE;
    }
    if ((inputs & (unsigned)SHEET_INPUTS) == 0U) {
        return (size_t)REASON_COUNT;
    }
    if (w->net.graph.lost || ((inputs & (unsigned)CP_INPUT_PINS) != 0U
                              && w->objects.lost)) {
        return (size_t)REASON_LIMIT;
    }
    const size_t owner = owner_of(w, finding);
    if (!is_found(w, &s->findings[finding], inputs)
        || ((inputs & (unsigned)PART_INPUTS) != 0U
            && w->unknown[owner - (size_t)CP_SNAP_MAX_FINDINGS])) {
        return (size_t)REASON_LOST;
    }
    return (inputs & (unsigned)NET_INPUTS) != 0U ? words[w->doubts[owner]]
                                                 : (size_t)REASON_COUNT;
}

/* The hash of all inputs. The result is as for doubt_of. */
static size_t hash_inputs(const CpFindingStates *w, const CpSnapshot *s,
                          size_t finding, uint64_t *hash)
{
    const unsigned inputs = w->rules[finding]->inputs;
    if (s->findings[finding].items.count == 0U
        || (inputs & (unsigned)CP_INPUT_PROJECT) != 0U) {
        return (size_t)REASON_FILES;
    }
    const size_t reason = doubt_of(w, s, finding);
    if (reason != (size_t)REASON_COUNT) {
        return reason;
    }
    const size_t owner = owner_of(w, finding);
    if ((inputs & (unsigned)NET_INPUTS) != 0U) {
        cp_input_number(hash, w->sums[owner]);
    }
    if ((inputs & (unsigned)PART_INPUTS) != 0U) {
        cp_input_number(hash, w->units[owner - (size_t)CP_SNAP_MAX_FINDINGS]);
    }
    if ((inputs & (unsigned)CP_INPUT_ENDS) != 0U) {
        cp_input_number(hash, w->keys[finding]);
    }
    if ((inputs & (unsigned)CP_INPUT_WORDS) != 0U) {
        cp_hash_fnv1a_text(hash, cp_snap_text(s, s->findings[finding].text));
    }
    return add_objects(w, s, finding, hash);
}

void cp_findings_finish(CpFindingStates *work, CpSnapshot *snapshot)
{
    enum { WORD_CAP = 32 };
    char word[WORD_CAP];
    if (!work->net.graph.lost) {
        sum_nets(work);
    }
    for (size_t i = 0U; i < snapshot->finding_count; ++i) {
        uint64_t hash = CP_HASH_START;
        const size_t reason = hash_inputs(work, snapshot, i, &hash);
        if (reason < (size_t)REASON_COUNT) {
            set_reason(snapshot, &snapshot->findings[i], reason);
        } else if (cp_hash_format(word, hash)) {
            snapshot->findings[i].state = cp_snap_store(snapshot, word);
        }
    }
    cp_pairs_finish(&work->pairs, snapshot);
}
