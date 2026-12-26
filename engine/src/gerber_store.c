#include "gerber_store.h"
#include "text.h"

void cp_gerber_store_clear(CpGerberStore *store)
{
    store->point_count = 0U;
    store->shape_count = 0U;
    store->object_count = 0U;
    store->open = false;
    store->full = false;
}

void cp_gerber_store_init(CpGerberStore *store)
{
    cp_gerber_store_clear(store);
    for (size_t i = 0U; i < (size_t)CP_GERBER_NAME_SLOTS; ++i) {
        store->slots[i] = 0U;
    }
    store->names[0] = '\0';
    store->name_bytes = 1U;
    store->macro_bytes = 0U;
    store->read_steps = 0U;
    store->names_lost = false;
}

bool cp_gerber_read_step(CpGerberStore *store, uint64_t steps)
{
    if (steps > (uint64_t)CP_GERBER_READ_STEPS - store->read_steps) {
        store->read_steps = (uint64_t)CP_GERBER_READ_STEPS;
        return false;
    }
    store->read_steps += steps;
    return true;
}

static uint32_t lose_name(CpGerberStore *store)
{
    store->full = true;
    store->names_lost = true;
    return 0U;
}

static bool same_name(const char *stored, const char *text, size_t len)
{
    for (size_t i = 0U; i < len; ++i) {
        if (stored[i] == '\0' || stored[i] != text[i]) {
            return false;
        }
    }
    return (bool)(stored[len] == '\0');
}

static uint32_t keep_name(CpGerberStore *store, const char *text, size_t len)
{
    if (len + 1U > (size_t)CP_GERBER_NAME_BYTES - store->name_bytes) {
        return lose_name(store);
    }
    uint32_t at = (uint32_t)store->name_bytes;
    for (size_t i = 0U; i < len; ++i) {
        store->names[store->name_bytes + i] = text[i];
    }
    store->names[store->name_bytes + len] = '\0';
    store->name_bytes += len + 1U;
    return at;
}

uint32_t cp_gerber_name(CpGerberStore *store, const char *text, size_t len)
{
    uint64_t hash = 14695981039346656037ULL;
    if (len == 0U) {
        return 0U;
    }
    if (len > (size_t)CP_GERBER_NAME_CAP) {
        return lose_name(store);
    }
    cp_hash_fnv1a_update(&hash, (const unsigned char *)text, len);
    size_t slot = (size_t)(hash % (uint64_t)CP_GERBER_NAME_SLOTS);
    for (size_t step = 0U; step < (size_t)CP_GERBER_NAME_STEPS
         && cp_gerber_read_step(store, 1U); ++step) {
        uint32_t at = store->slots[slot];
        if (at == 0U) {
            store->slots[slot] = keep_name(store, text, len);
            return store->slots[slot];
        }
        if (same_name(&store->names[at], text, len)) {
            return at;
        }
        slot = (slot + 1U) % (size_t)CP_GERBER_NAME_SLOTS;
    }
    return lose_name(store);
}

bool cp_gerber_add_object(CpGerberStore *store, const CpGerberObject *object)
{
    if (store->object_count >= (size_t)CP_GERBER_MAX_OBJECTS) {
        store->full = true;
        return false;
    }
    CpGerberObject *added = &store->objects[store->object_count];
    *added = *object;
    added->shape = (uint32_t)store->shape_count;
    added->shapes = 0U;
    store->object_count++;
    store->open = true;
    return true;
}

void cp_gerber_end_object(CpGerberStore *store)
{
    store->open = false;
}

bool cp_gerber_add_shape(CpGerberStore *store, bool area, int32_t radius)
{
    if (store->shape_count >= (size_t)CP_GERBER_MAX_SHAPES || radius < 0) {
        store->full = true;
        return false;
    }
    CpGerberShape *shape = &store->shapes[store->shape_count];
    shape->first = (uint32_t)store->point_count;
    shape->count = 0U;
    shape->radius = radius;
    shape->object = CP_GERBER_NO_OBJECT;
    shape->area = area;
    shape->box.left = INT32_MAX;
    shape->box.bottom = INT32_MAX;
    shape->box.right = INT32_MIN;
    shape->box.top = INT32_MIN;
    store->shape_count++;
    if (store->open) {
        store->objects[store->object_count - 1U].shapes++;
        shape->object = (uint32_t)store->object_count - 1U;
    }
    return true;
}

static bool in_range(int32_t value)
{
    return (bool)(value >= -(int32_t)CP_GERBER_MAX_NM && value <= (int32_t)CP_GERBER_MAX_NM);
}

bool cp_gerber_add_point(CpGerberStore *store, CpGerberPoint point)
{
    if (store->point_count >= (size_t)CP_GERBER_MAX_POINTS
        || store->shape_count == 0U || !in_range(point.x) || !in_range(point.y)) {
        store->full = true;
        return false;
    }
    CpGerberShape *shape = &store->shapes[store->shape_count - 1U];
    CpGerberBox *box = &shape->box;
    store->points[store->point_count] = point;
    store->owners[store->point_count] = (uint32_t)store->shape_count - 1U;
    store->point_count++;
    shape->count++;
    box->left = point.x < box->left ? point.x : box->left;
    box->right = point.x > box->right ? point.x : box->right;
    box->bottom = point.y < box->bottom ? point.y : box->bottom;
    box->top = point.y > box->top ? point.y : box->top;
    return true;
}

bool cp_gerber_add_line(CpGerberStore *store, const CpGerberObject *object)
{
    bool added = (bool)(cp_gerber_add_object(store, object)
        && cp_gerber_add_shape(store, false, object->width / 2)
        && cp_gerber_add_point(store, object->a));
    bool dot = (bool)(object->a.x == object->b.x && object->a.y == object->b.y);
    return (bool)(added && (dot || cp_gerber_add_point(store, object->b)));
}
