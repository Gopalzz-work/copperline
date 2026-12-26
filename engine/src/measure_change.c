#include "measure_change.h"
#include "measure_box.h"
#include "measure_text.h"

/* A hash with 64 bits for each object. The hashes stay in this process, so they do
 * not need to be equal on all machines. */

static const uint64_t hash_start = 0x9e3779b97f4a7c15ULL;
static const uint64_t hash_step = 0xff51afd7ed558ccdULL;

enum {
    READS = 5,
    SHIFT = 32,
    PINS = 64 /* After the number of each copper layer. */
};

void cp_measure_zero(void *data, size_t size)
{
    unsigned char *bytes = (unsigned char *)data;
    for (size_t i = 0U; i < size; ++i) {
        bytes[i] = 0U;
    }
}

void cp_measure_clear(uint32_t *list, size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        list[i] = 0U;
    }
}

uint64_t cp_measure_mixed(uint64_t hash, uint64_t value)
{
    uint64_t next = (hash ^ value) * hash_step;
    next ^= next >> SHIFT;
    return next * hash_start;
}

/* Up to 8 bytes as one number, with the same result on each computer. */
static uint64_t word_at(const char *text, size_t len)
{
    uint64_t word = 0U;
    for (size_t i = 0U; i < len; ++i) {
        word |= (uint64_t)(unsigned char)text[i] << (8U * i);
    }
    return word;
}

uint64_t cp_measure_bytes_hash(const char *text, size_t len)
{
    uint64_t hash = cp_measure_mixed(hash_start, len);
    size_t at = 0U;
    for (; at + sizeof(uint64_t) <= len; at += sizeof(uint64_t)) {
        hash = cp_measure_mixed(hash, word_at(text + at, sizeof(uint64_t)));
    }
    hash = cp_measure_mixed(hash, word_at(text + at, len - at));
    hash ^= hash >> SHIFT;
    return hash == 0U ? 1U : hash;
}

uint64_t cp_measure_net_name(const CpBoardIndex *index, uint32_t net)
{
    const CpBoardText name = index->nets[net].name;
    return cp_measure_bytes_hash(index->text + name.start, name.len);
}

/* The bit of a small letter also stays in the digits and in the line between them. */
static uint64_t uuid_hash(const CpBoardIndex *index, CpBoardText uuid)
{
    static const uint64_t small = 0x2020202020202020ULL;
    uint64_t hash = hash_start;
    for (size_t at = 0U; at < uuid.len; at += sizeof small) {
        const size_t len = uuid.len - at < sizeof small ? uuid.len - at : sizeof small;
        hash = cp_measure_mixed(hash, word_at(index->text + uuid.start + at, len) | small);
    }
    return uuid.len == 0U ? 0U : hash;
}

/* A part without a UUID has the place in the file. */
uint64_t cp_measure_part_name(const CpBoardIndex *index, uint32_t part)
{
    const CpBoardText uuid = index->footprints[part].source.uuid;
    const uint64_t name = uuid.len > 0U
        ? cp_measure_bytes_hash(index->text + uuid.start, uuid.len) : part;
    const uint64_t key = cp_measure_mixed(hash_step, name);
    return key == 0U ? 1U : key;
}

/* The name of a part of a net. */
static uint64_t share_name(uint64_t name, uint32_t share)
{
    const uint64_t key = cp_measure_mixed(name, share + 1ULL);
    return key == 0U ? 1U : key;
}

uint64_t cp_measure_layer_name(const CpBoardIndex *index, uint32_t net, CpBoardLayer layer)
{
    return share_name(cp_measure_net_name(index, net), layer);
}

uint64_t cp_measure_pins_name(const CpBoardIndex *index, uint32_t net)
{
    return share_name(cp_measure_net_name(index, net), (uint32_t)PINS);
}

static uint64_t source_hash(const CpBoardIndex *index, const CpBoardSource *source)
{
    return cp_measure_bytes_hash(index->text + source->start, (size_t)source->end - source->start);
}

/* ---- Tables ---------------------------------------------------------------- */

/* The slot of a key, or a free one. The table is never full. */
static uint32_t net_slot(const CpMeasureHistory *history, uint64_t name)
{
    const uint32_t *slots = history->net_slots;
    uint32_t slot = (uint32_t)(name % (uint64_t)CP_MEASURE_NET_SLOTS);
    while (slots[slot] != 0U && history->nets[slots[slot] - 1U].name != name) {
        slot = (slot + 1U) % (uint32_t)CP_MEASURE_NET_SLOTS;
    }
    return slot;
}

static uint32_t item_slot(const CpMeasureHistory *history, uint64_t text)
{
    const uint32_t *slots = history->item_slots;
    uint32_t slot = (uint32_t)(text % (uint64_t)CP_MEASURE_ITEM_SLOTS);
    while (slots[slot] != 0U && history->items[slots[slot] - 1U].text != text) {
        slot = (slot + 1U) % (uint32_t)CP_MEASURE_ITEM_SLOTS;
    }
    return slot;
}

static void add_log(CpMeasureHistory *history, uint64_t uuid, CpBoardLayerSet layers,
                    CpBoardBox box)
{
    CpMeasureLogRow *row = &history->log[history->logged % (uint32_t)CP_MEASURE_LOG];
    row->uuid = uuid;
    row->round = history->round;
    row->layers = layers;
    row->box = box;
    history->logged++;
}

/* Forget all rounds. The tables then have only the current board. */
static void forget(CpMeasureHistory *history)
{
    cp_measure_clear(history->net_slots, (size_t)CP_MEASURE_NET_SLOTS);
    cp_measure_clear(history->item_slots, (size_t)CP_MEASURE_ITEM_SLOTS);
    history->net_used = 0U;
    history->item_used = 0U;
    history->logged = 0U;
    history->start = history->round;
    history->fills[0].complete = false;
    history->fills[1].complete = false;
    history->fills[0].zone_count = 0U;
    history->fills[1].zone_count = 0U;
}

void cp_measure_history_start(CpMeasureHistory *history)
{
    history->round = 0U;
    history->layers = 0U;
    history->fill = 0U;
    history->fills_compared = false;
    cp_measure_clear(history->reads, sizeof history->reads / sizeof history->reads[0]);
    cp_measure_zero(history->hashes, sizeof history->hashes);
    forget(history);
}

/* ---- Filled copper --------------------------------------------------------- */

/* Read the zones of the board. Return true if one of them is new, not there now, or at another
 * place in the file. */
static bool read_zones(CpMeasureHistory *history, const CpBoardIndex *index, CpMeasureFills *now)
{
    const uint32_t most = (uint32_t)CP_MEASURE_FILL_ZONES;
    const CpMeasureFills *last = &history->fills[history->fill];
    bool changed = (bool)(last->zone_count != index->counts.zones);
    now->zone_count = index->counts.zones < most ? index->counts.zones : most;
    for (uint32_t i = 0U; i < now->zone_count; ++i) {
        const CpBoardZone *zone = &index->zones[i];
        const uint64_t text = source_hash(index, &zone->source);
        const uint32_t place = history->item_slots[item_slot(history, text)];
        const bool known = (bool)(place > 0U && history->items[place - 1U].round != 0U);
        now->zones[i] = zone->footprint != CP_BOARD_NONE ? 0U
            : known ? history->items[place - 1U].head : cp_measure_fill_head(index, zone);
        changed = (bool)(changed || last->zones[i] != now->zones[i]
                         || (now->zones[i] != 0U && !known));
    }
    return changed;
}

/* Keep the sides from before if all zones are the same. A side has the number of its zone. */
static void read_fills(CpMeasureHistory *history, const CpBoardIndex *index)
{
    CpMeasureFills *now = &history->fills[1U - history->fill];
    const bool before = history->fills[history->fill].complete;
    history->fills_compared = false;
    if (!read_zones(history, index, now)) {
        return;
    }
    cp_measure_fill_sides(now, index);
    history->fill = 1U - history->fill;
    history->fills_compared = (bool)(before && now->complete
        && cp_measure_fill_changes(history->fills, history->fill, &history->changes));
}

/* The zone is also in the other round, and only its filled copper can be another one. */
static bool is_refilled(const CpMeasureHistory *history, uint64_t head, uint32_t other)
{
    return (bool)(history->fills_compared && cp_measure_fill_has(&history->fills[other], head));
}

/* Log the places where the copper of a zone changed. */
static void log_fills(CpMeasureHistory *history, const CpBoardIndex *index)
{
    CpMeasureFillBoxes list = {.next = 0U};
    while (history->fills_compared
           && cp_measure_fill_next(history->fills, &history->changes, &list)) {
        const uint64_t uuid = list.now
            ? uuid_hash(index, index->zones[list.zone].source.uuid) : 0U;
        CpBoardLayerSet layers = {{0U, 0U}};
        if (list.layer < (CpBoardLayer)CP_BOARD_MAX_LAYERS) {
            layers.bits[list.layer / 64U] = (uint64_t)1U << (list.layer % 64U);
        }
        for (uint32_t i = 0U; i < list.count; ++i) {
            add_log(history, uuid, layers, list.boxes[i]);
        }
    }
}

/* ---- Objects --------------------------------------------------------------- */

bool cp_measure_is_machined(const CpBoardIndex *index, CpBoardRef ref)
{
    return (bool)((ref.kind == CP_BOARD_KIND_PAD && index->pads[ref.index].drills.machined)
                  || (ref.kind == CP_BOARD_KIND_VIA && index->vias[ref.index].drills.machined));
}

/* The object is a counterbore, or a part with one. */
static bool has_machined(const CpBoardIndex *index, CpBoardRef ref)
{
    bool found = cp_measure_is_machined(index, ref);
    if (ref.kind == CP_BOARD_KIND_FOOTPRINT) {
        const CpBoardFootprint *part = &index->footprints[ref.index];
        for (uint32_t i = 0U; !found && i < part->pad_count; ++i) {
            const CpBoardRef pad = {CP_BOARD_KIND_PAD, part->first_pad + i};
            found = cp_measure_is_machined(index, pad);
        }
    }
    return found;
}

static void read_item(CpMeasureHistory *history, const CpBoardIndex *index,
                      const CpBoardItem *item, uint64_t text)
{
    CpBoardFacts facts;
    uint32_t *place = &history->item_slots[item_slot(history, text)];
    const bool is_new = (bool)(*place == 0U);
    if (is_new) {
        history->item_used++;
        *place = history->item_used;
    }
    CpMeasureItemSlot *slot = &history->items[*place - 1U];
    if (is_new) {
        static const CpMeasureItemSlot none = {.round = 0U};
        *slot = none;
        slot->text = text;
        slot->head = item->ref.kind == CP_BOARD_KIND_ZONE
                && item->ref.index < (uint32_t)CP_MEASURE_FILL_ZONES
            ? history->fills[history->fill].zones[item->ref.index] : 0U;
    }
    if (slot->round == 0U && cp_board_facts(index, item->ref, &facts)) {
        slot->layers = facts.layers;
        /* A part can have pads on both sides of the board. */
        if (item->ref.kind == CP_BOARD_KIND_FOOTPRINT) {
            slot->layers.bits[0] = UINT64_MAX;
            slot->layers.bits[1] = UINT64_MAX;
        }
        slot->box = facts.box;
        cp_measure_text_area(index, item->ref, &slot->box);
        if (has_machined(index, item->ref)) {
            slot->box = cp_measure_larger_box(slot->box, (int64_t)CP_MEASURE_MACHINED_MORE);
        }
        if (!is_refilled(history, slot->head, 1U - history->fill)) {
            add_log(history, uuid_hash(index, facts.source->uuid), slot->layers, slot->box);
        }
    }
    slot->round = history->round;
}

/* An object that is not in this round was removed or changed. Its slot stays,
 * because another object can be behind it in the table. */
static void drop_items(CpMeasureHistory *history)
{
    for (uint32_t i = 0U; i < history->item_used; ++i) {
        CpMeasureItemSlot *slot = &history->items[i];
        const bool dropped = (bool)(slot->round != 0U && slot->round != history->round);
        if (dropped && !is_refilled(history, slot->head, history->fill)) {
            add_log(history, 0U, slot->layers, slot->box);
        }
        slot->round = dropped ? 0U : slot->round;
    }
}

/* The hash of a pad or of a shape in a part has the complete part, because its place,
 * its value and its side can also have an effect. */
static uint64_t object_hash(const CpMeasureHistory *history, const CpBoardIndex *index,
                            CpBoardRef ref)
{
    CpBoardFacts facts;
    if (!cp_board_facts(index, ref, &facts)) {
        return 0U;
    }
    if (facts.footprint == CP_BOARD_NONE) {
        return source_hash(index, facts.source);
    }
    return cp_measure_mixed(history->parts[facts.footprint],
                 facts.source->start - index->footprints[facts.footprint].source.start);
}

/* The current state of a net or a part. */
typedef struct {
    uint64_t name;
    uint64_t text;
    uint32_t record;
} Key;

static void read_key(CpMeasureHistory *history, Key key)
{
    static const CpMeasureNetSlot none = {0U, 0U, 0U, 0U, 0U};
    uint32_t *place = &history->net_slots[net_slot(history, key.name)];
    if (*place == 0U) {
        history->nets[history->net_used] = none;
        history->net_used++;
        *place = history->net_used;
    }
    CpMeasureNetSlot *slot = &history->nets[*place - 1U];
    slot->name = key.name;
    slot->changed = slot->text == key.text && slot->round != 0U ? slot->changed : history->round;
    slot->text = key.text;
    slot->net = key.record;
    slot->round = history->round;
}

static uint64_t text_hash(const CpBoardIndex *index, CpBoardText text)
{
    return cp_measure_bytes_hash(index->text + text.start, text.len);
}

/* A pin without its position. */
static uint64_t pin_hash(const CpBoardIndex *index, uint32_t pad)
{
    const uint32_t part = index->pads[pad].footprint;
    uint64_t hash = cp_measure_mixed(text_hash(index, index->pads[pad].pin_type),
                          text_hash(index, index->pads[pad].number));
    if (part == CP_BOARD_NONE) {
        return hash;
    }
    const CpBoardFootprint *footprint = &index->footprints[part];
    hash = cp_measure_mixed(hash, cp_measure_part_name(index, part));
    hash = cp_measure_mixed(hash, footprint->pad_count);
    hash = cp_measure_mixed(hash, footprint->attributes); /* It can be marked as not fitted. */
    hash = cp_measure_mixed(hash, text_hash(index, footprint->reference));
    if (footprint->pad_count == 2U) {
        const uint32_t other = footprint->first_pad == pad ? pad + 1U : footprint->first_pad;
        const uint32_t net = index->pads[other].net;
        hash = cp_measure_mixed(hash, net < index->net_count
                                    ? cp_measure_net_name(index, net) : 0U);
    }
    return hash;
}

/* A net has one text for all objects, one for the objects on each copper layer, and one for its
 * pins. */
static void read_net(CpMeasureHistory *history, const CpBoardIndex *index, uint32_t net)
{
    const CpBoardNet *record = &index->nets[net];
    const uint32_t layers = index->copper_count < (uint32_t)PINS ? index->copper_count
                                                                 : (uint32_t)PINS;
    uint64_t texts[PINS];
    Key all = {cp_measure_net_name(index, net), hash_start, net};
    Key pins = {cp_measure_pins_name(index, net), hash_start, net};
    for (uint32_t i = 0U; i < layers; ++i) {
        texts[i] = hash_start;
    }
    for (uint32_t i = 0U; i < record->item_count; ++i) {
        const CpBoardRef ref = index->net_items[record->first_item + i];
        const uint64_t text = object_hash(history, index, ref);
        CpBoardFacts facts;
        const bool known = cp_board_facts(index, ref, &facts);
        all.text = cp_measure_mixed(all.text, text);
        for (uint32_t k = 0U; k < layers; ++k) {
            texts[k] = !known || cp_board_layer_has(facts.layers, (CpBoardLayer)k)
                ? cp_measure_mixed(texts[k], text) : texts[k];
        }
        pins.text = ref.kind == CP_BOARD_KIND_PAD
            ? cp_measure_mixed(pins.text, pin_hash(index, ref.index)) : pins.text;
    }
    read_key(history, all);
    read_key(history, pins);
    for (uint32_t i = 0U; i < layers; ++i) {
        const Key key = {cp_measure_layer_name(index, net, (CpBoardLayer)i), texts[i], net};
        read_key(history, key);
    }
}

/* The nets and the parts are in one table. */
static void read_nets(CpMeasureHistory *history, const CpBoardIndex *index)
{
    for (uint32_t i = 0U; i < index->net_count; ++i) {
        read_net(history, index, i);
    }
    for (uint32_t i = 0U; i < index->counts.footprints; ++i) {
        const Key key = {cp_measure_part_name(index, i), history->parts[i], i};
        read_key(history, key);
    }
    for (uint32_t i = 0U; i < history->net_used; ++i) {
        CpMeasureNetSlot *slot = &history->nets[i];
        if (slot->round != 0U && slot->round != history->round) {
            slot->round = 0U;
            slot->text = 0U;
            slot->changed = history->round;
        }
    }
}

/* ---- Rounds ---------------------------------------------------------------- */

/* The things that an object belongs to, as CP_MEASURE_READ_ bits. */
static unsigned reads_of(const CpBoardIndex *index, CpBoardRef ref, CpBoardLayer edge)
{
    CpBoardFacts facts;
    if (ref.kind == CP_BOARD_KIND_ZONE) {
        return CP_MEASURE_READ_ZONES;
    }
    if (ref.kind == CP_BOARD_KIND_NONE) {
        return CP_MEASURE_READ_STACK;
    }
    if (ref.kind == CP_BOARD_KIND_OTHER) {
        const CpBoardText type = index->others[ref.index].type;
        return cp_board_text_is(index, type, "setup") || cp_board_text_is(index, type, "general")
            ? (unsigned)CP_MEASURE_READ_STACK : 0U;
    }
    if (ref.kind == CP_BOARD_KIND_FOOTPRINT) {
        const CpBoardFootprint *part = &index->footprints[ref.index];
        unsigned reads = CP_MEASURE_READ_PARTS;
        reads |= part->zone_count > 0U ? (unsigned)CP_MEASURE_READ_ZONES : 0U;
        for (uint32_t i = 0U; i < part->shape_count; ++i) {
            const bool cut = (bool)(index->shapes[part->first_shape + i].layer == edge);
            reads |= cut ? (unsigned)CP_MEASURE_READ_EDGE : 0U;
        }
        return reads;
    }
    if (ref.kind == CP_BOARD_KIND_SHAPE && cp_board_facts(index, ref, &facts)) {
        const bool copper = (bool)(index->shapes[ref.index].layer < index->copper_count);
        return (cp_board_layer_has(facts.layers, edge) ? (unsigned)CP_MEASURE_READ_EDGE : 0U)
            | (copper ? (unsigned)CP_MEASURE_READ_ZONES : 0U);
    }
    return 0U;
}

static void read_items(CpMeasureHistory *history, const CpBoardIndex *index)
{
    const CpBoardLayer edge = cp_board_layer_find(index, "Edge.Cuts");
    uint64_t hashes[READS] = {hash_start, hash_start, hash_start, hash_start, hash_start};
    for (uint32_t i = 0U; i < index->counts.items; ++i) {
        const CpBoardItem *item = &index->items[i];
        const uint64_t text = cp_measure_bytes_hash(index->text + item->start,
                                         (size_t)item->end - item->start);
        const unsigned reads = reads_of(index, item->ref, edge) | (unsigned)CP_MEASURE_READ_ALL;
        for (unsigned bit = 0U; bit < (unsigned)READS; ++bit) {
            hashes[bit] = (reads & (1U << bit)) != 0U
                ? cp_measure_mixed(hashes[bit], text) : hashes[bit];
        }
        if (item->ref.kind == CP_BOARD_KIND_FOOTPRINT) {
            history->parts[item->ref.index] = text;
        }
        read_item(history, index, item, text);
    }
    for (unsigned bit = 0U; bit < (unsigned)READS; ++bit) {
        history->reads[bit] = history->hashes[bit] == hashes[bit]
            ? history->reads[bit] : history->round;
        history->hashes[bit] = hashes[bit];
    }
}

/* The number of a layer is its place in the layer table, so the sets of layers in the tables are
 * only correct for one layer table. */
static uint64_t layers_hash(const CpBoardIndex *index)
{
    uint64_t hash = cp_measure_mixed(hash_start, index->copper_count);
    for (uint32_t i = 0U; i < index->layer_count; ++i) {
        hash = cp_measure_mixed(hash, text_hash(index, index->layers[i].name));
    }
    return hash;
}

void cp_measure_history_read(CpMeasureHistory *history, const CpBoardIndex *index)
{
    const uint64_t layers = layers_hash(index);
    const uint64_t names = (uint64_t)index->net_count * (index->copper_count + 2ULL)
        + index->counts.footprints;
    history->round++;
    /* A round can only add its own objects and nets. */
    if (history->layers != layers
        || history->item_used + (uint64_t)index->counts.items > (uint64_t)CP_MEASURE_ITEM_USED
        || history->net_used + names > (uint64_t)CP_MEASURE_NET_USED) {
        forget(history);
    }
    history->layers = layers;
    if (index->counts.items > (uint32_t)CP_MEASURE_ITEM_USED
        || names > (uint64_t)CP_MEASURE_NET_USED
        || index->net_count > (uint32_t)CP_MEASURE_NETS
        || index->counts.footprints > (uint32_t)CP_MEASURE_PARTS) {
        /* Too large to compare: each round is a new board. */
        forget(history);
        for (int i = 0; i < READS; ++i) {
            history->reads[i] = history->round;
        }
        return;
    }
    read_fills(history, index);
    read_items(history, index);
    drop_items(history);
    log_fills(history, index);
    read_nets(history, index);
}

const CpMeasureNetSlot *cp_measure_net_slot(const CpMeasureHistory *history, uint64_t name)
{
    const uint32_t place = history->net_slots[net_slot(history, name)];
    return place > 0U && history->nets[place - 1U].round != 0U ? &history->nets[place - 1U] : NULL;
}

/* ---- Needs ----------------------------------------------------------------- */

void cp_measure_needs_start(CpMeasureNeeds *needs, const CpMeasureHistory *history)
{
    needs->round = history->round;
    needs->reads = 0U;
    needs->net_count = 0U;
    needs->area_count = 0U;
    needs->uuid_count = 0U;
}

void cp_measure_need_net(CpMeasureNeeds *needs, uint64_t name)
{
    for (uint32_t i = 0U; i < needs->net_count; ++i) {
        if (needs->nets[i] == name) {
            return;
        }
    }
    if (needs->net_count >= (uint32_t)CP_MEASURE_NEED_NETS) {
        needs->reads |= (unsigned)CP_MEASURE_READ_ALL;
        return;
    }
    needs->nets[needs->net_count] = name;
    needs->net_count++;
}

bool cp_measure_needs_net(const CpMeasureNeeds *needs, uint64_t name)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < needs->net_count; ++i) {
        found = (bool)(needs->nets[i] == name);
    }
    return found;
}

/* Make an area larger, so that it has the other one too. */
static void grow_area(CpMeasureNeeds *needs, uint32_t area, CpBoardLayerSet layers, CpBoardBox box)
{
    CpBoardBox *own = &needs->boxes[area];
    needs->layers[area].bits[0] |= layers.bits[0];
    needs->layers[area].bits[1] |= layers.bits[1];
    own->min.x = box.min.x < own->min.x ? box.min.x : own->min.x;
    own->min.y = box.min.y < own->min.y ? box.min.y : own->min.y;
    own->max.x = box.max.x > own->max.x ? box.max.x : own->max.x;
    own->max.y = box.max.y > own->max.y ? box.max.y : own->max.y;
}

static bool has_area(const CpMeasureNeeds *needs, uint32_t area, CpBoardLayerSet layers,
                     CpBoardBox box)
{
    const CpBoardBox *own = &needs->boxes[area];
    return (bool)((layers.bits[0] & ~needs->layers[area].bits[0]) == 0U
                  && (layers.bits[1] & ~needs->layers[area].bits[1]) == 0U
                  && box.min.x >= own->min.x && box.min.y >= own->min.y
                  && box.max.x <= own->max.x && box.max.y <= own->max.y);
}

void cp_measure_need_area(CpMeasureNeeds *needs, CpBoardLayerSet layers, CpBoardBox box)
{
    for (uint32_t i = 0U; i < needs->area_count; ++i) {
        const CpBoardBox old = needs->boxes[i];
        if (has_area(needs, i, layers, box)) {
            return;
        }
        /* The new area has the old one in it. */
        if ((needs->layers[i].bits[0] & ~layers.bits[0]) == 0U
            && (needs->layers[i].bits[1] & ~layers.bits[1]) == 0U
            && old.min.x >= box.min.x && old.min.y >= box.min.y
            && old.max.x <= box.max.x && old.max.y <= box.max.y) {
            grow_area(needs, i, layers, box);
            return;
        }
    }
    if (needs->area_count >= (uint32_t)CP_MEASURE_NEED_AREAS) {
        grow_area(needs, needs->area_count - 1U, layers, box);
        return;
    }
    needs->layers[needs->area_count] = layers;
    needs->boxes[needs->area_count] = box;
    needs->area_count++;
}

void cp_measure_need_uuid(CpMeasureNeeds *needs, const CpBoardIndex *index, CpBoardText uuid)
{
    const uint64_t name = uuid_hash(index, uuid);
    for (uint32_t i = 0U; i < needs->uuid_count; ++i) {
        if (needs->uuids[i] == name) {
            return;
        }
    }
    if (needs->uuid_count >= (uint32_t)CP_MEASURE_NEED_UUIDS) {
        needs->reads |= (unsigned)CP_MEASURE_READ_ALL;
        return;
    }
    needs->uuids[needs->uuid_count] = name;
    needs->uuid_count++;
}

static bool row_touches(const CpMeasureNeeds *needs, const CpMeasureLogRow *row)
{
    for (uint32_t i = 0U; i < needs->uuid_count; ++i) {
        if (needs->uuids[i] == row->uuid) {
            return true;
        }
    }
    for (uint32_t i = 0U; i < needs->area_count; ++i) {
        if (cp_board_layer_overlap(needs->layers[i], row->layers)
            && cp_measure_boxes_touch(needs->boxes[i], row->box)) {
            return true;
        }
    }
    return false;
}

/* No object of the log is in an area or has a UUID of the list. */
static bool areas_same(const CpMeasureNeeds *needs, const CpMeasureHistory *history)
{
    const uint32_t rows = history->logged < (uint32_t)CP_MEASURE_LOG
        ? history->logged : (uint32_t)CP_MEASURE_LOG;
    if (needs->area_count == 0U && needs->uuid_count == 0U) {
        return true;
    }
    for (uint32_t i = 0U; i < rows; ++i) {
        const CpMeasureLogRow *row =
            &history->log[(history->logged - 1U - i) % (uint32_t)CP_MEASURE_LOG];
        if (row->round <= needs->round) {
            return true;
        }
        if (row_touches(needs, row)) {
            return false;
        }
    }
    /* The log is full of later rows, so an older row can be lost. */
    return (bool)(rows < (uint32_t)CP_MEASURE_LOG);
}

bool cp_measure_needs_same(const CpMeasureNeeds *needs, const CpMeasureHistory *history)
{
    if (needs->round == 0U || needs->round < history->start) {
        return false;
    }
    for (unsigned bit = 0U; bit < (unsigned)READS; ++bit) {
        if ((needs->reads & (1U << bit)) != 0U && history->reads[bit] > needs->round) {
            return false;
        }
    }
    for (uint32_t i = 0U; i < needs->net_count; ++i) {
        const uint32_t place = history->net_slots[net_slot(history, needs->nets[i])];
        /* A net that no round had stays without a place. */
        if (place > 0U && history->nets[place - 1U].changed > needs->round) {
            return false;
        }
    }
    return areas_same(needs, history);
}
