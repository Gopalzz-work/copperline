#include "measure_all.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The obligation of a rule for objects of any board. The example of the rule gives the kinds and
 * the roles. The index of the open board gives the objects: other parts, then pins of these
 * parts with the same place in the part, and nets of these pins. So the objects belong together
 * a little, as those of a circuit do, but the circuit is not the one that the rule expects. */

enum {
    NAME = 256
};

typedef struct {
    CpOblObject objects[CP_OBL_OBJECTS_EACH];
    char names[CP_OBL_OBJECTS_EACH][NAME];
    size_t count;
    uint32_t pads[CP_OBL_OBJECTS_EACH]; /* The pads that were used. */
    size_t pad_count;
    const char *parts[CP_OBL_OBJECTS_EACH]; /* The names of the parts of the example. */
    size_t part_count;
    unsigned nets;
    unsigned shift;
} Picker;

static Picker now;

static void copy(CpBoardText text, char *out, size_t cap)
{
    CHECK(cp_board_text_copy(mt_index(), text, out, cap), "the text fits");
}

/* The example has names such as U1 or U1.7. The same part of the example always gives the same
 * part of the board. */
static uint32_t part_for(const char *name)
{
    const size_t len = strcspn(name, ".");
    size_t place = 0U;
    while (place < now.part_count && (strncmp(now.parts[place], name, len) != 0
                                      || strcspn(now.parts[place], ".") != len)) {
        place++;
    }
    if (place == now.part_count) {
        now.parts[place] = name;
        now.part_count++;
    }
    return ((uint32_t)place + now.shift) % mt_index()->counts.footprints;
}

/* A part. For a pin, it is the pad with this number in the order of the part. A part without a
 * named pad stays a part. */
static bool pick_part(CpOblObject *object, char name[NAME])
{
    const CpBoardIndex *index = mt_index();
    if (index->counts.footprints == 0U) {
        return false;
    }
    const uint32_t part = part_for(object->name);
    const CpBoardFootprint *record = &index->footprints[part];
    const uint32_t pin = (uint32_t)strtoul(object->pin, NULL, 10);
    object->pin[0] = '\0';
    if (object->kind == CP_OBL_OBJECT_PIN && record->pad_count > 0U) {
        const uint32_t pad = record->first_pad + (pin + record->pad_count - 1U) % record->pad_count;
        copy(index->pads[pad].number, object->pin, sizeof object->pin);
        now.pads[now.pad_count] = pad;
        now.pad_count++;
    }
    object->kind = object->pin[0] != '\0' ? CP_OBL_OBJECT_PIN : CP_OBL_OBJECT_PART;
    copy(record->source.uuid, object->uuid, sizeof object->uuid);
    copy(record->reference, name, NAME);
    return (bool)(object->uuid[0] != '\0');
}

/* The net with the most pads, or the next one in this order: probably a ground net. */
static uint32_t large_net(unsigned number)
{
    const CpBoardIndex *index = mt_index();
    uint32_t best = 0U;
    uint32_t last = CP_BOARD_NONE;
    for (unsigned i = 0U; i <= number; ++i) {
        best = CP_BOARD_NONE;
        for (uint32_t k = 0U; k < index->net_count; ++k) {
            const bool after = (bool)(last == CP_BOARD_NONE
                || index->nets[k].pad_count < index->nets[last].pad_count
                || (index->nets[k].pad_count == index->nets[last].pad_count && k > last));
            if (after && (best == CP_BOARD_NONE
                          || index->nets[k].pad_count > index->nets[best].pad_count)) {
                best = k;
            }
        }
        last = best;
    }
    return best;
}

/* A net of the pads before it, or a net with this number. */
static bool pick_net(CpOblObject *object, char name[NAME])
{
    const CpBoardIndex *index = mt_index();
    uint32_t net = CP_BOARD_NONE;
    if (index->net_count == 0U) {
        return false;
    }
    if (object->role == CP_OBL_ROLE_REFERENCE) {
        net = large_net((now.nets + now.shift / 8U) % index->net_count);
    } else if (now.pad_count > 0U) {
        net = index->pads[now.pads[now.nets % now.pad_count]].net;
    } else {
        net = CP_BOARD_NONE;
    }
    net = net < index->net_count ? net : (now.shift + now.nets) % index->net_count;
    now.nets++;
    copy(index->nets[net].name, name, NAME);
    return (bool)(name[0] != '\0');
}

static bool pick_zone(CpOblObject *object, char name[NAME])
{
    const CpBoardIndex *index = mt_index();
    if (index->counts.zones == 0U) {
        return false;
    }
    const CpBoardZone *zone = &index->zones[now.shift % index->counts.zones];
    copy(zone->source.uuid, object->uuid, sizeof object->uuid);
    copy(zone->name, name, NAME);
    return (bool)(object->uuid[0] != '\0');
}

static bool pick(CpOblObject *object, char name[NAME])
{
    if (object->kind == CP_OBL_OBJECT_NET) {
        return pick_net(object, name);
    }
    return object->kind == CP_OBL_OBJECT_ZONE ? pick_zone(object, name) : pick_part(object, name);
}

static bool same(const CpOblObject *one, const CpOblObject *two)
{
    return (bool)(one->kind == two->kind && one->role == two->role
                  && strcmp(one->uuid, two->uuid) == 0 && strcmp(one->pin, two->pin) == 0
                  && (one->kind != CP_OBL_OBJECT_NET || strcmp(one->name, two->name) == 0));
}

/* An obligation has each object one time. */
static bool is_new(const CpOblObject *object)
{
    bool found = false;
    for (size_t i = 0U; i < now.count; ++i) {
        found = (bool)(found || same(&now.objects[i], object));
    }
    return (bool)!found;
}

uint32_t ma_add_any(const MaExample *example, unsigned shift, const CpOblLimit *limit)
{
    static CpOblObject wanted[CP_OBL_OBJECTS_EACH];
    const size_t count = mt_read_objects(example->objects, wanted);
    now.count = 0U;
    now.pad_count = 0U;
    now.part_count = 0U;
    now.nets = 0U;
    now.shift = shift;
    for (size_t i = 0U; i < count; ++i) {
        CpOblObject object = wanted[i];
        if (pick(&object, now.names[now.count])) {
            object.name = now.names[now.count];
            if (is_new(&object)) {
                now.objects[now.count] = object;
                now.count++;
            }
        }
    }
    const uint32_t number = mt_obligation_of(example->rule, now.objects, now.count, limit);
    if (number != 0U) {
        ma_inputs(number, example->rule);
    }
    return number;
}
