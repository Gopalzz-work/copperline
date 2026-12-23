#include "board_object.h"
#include "text.h"

/* Remove the quotes of a text token. */
static CpObjectText plain_text(CpObjectText token)
{
    if (token.len >= 2U && token.data[0] == '"') {
        token.data++;
        token.len -= 2U;
    }
    return token;
}

static bool ends_with_cu(CpObjectText name)
{
    return (bool)(name.len > 3U && name.data[name.len - 3U] == '.'
                  && name.data[name.len - 2U] == 'C' && name.data[name.len - 1U] == 'u');
}

static bool equal_name(CpObjectText name, const char *other)
{
    size_t i = 0U;
    while (i < name.len && other[i] != '\0' && name.data[i] == other[i]) {
        i++;
    }
    return (bool)(i == name.len && other[i] == '\0');
}

static bool add_layer(CpObjectText row, CpObjectLayers *layers)
{
    CpObjectSpan span;
    CpText text;
    if (!cp_object_value(row, 0U, &span)) {
        return false;
    }
    CpObjectText name = plain_text(cp_object_part(row, span));
    bool copper = ends_with_cu(name);
    if ((copper && layers->copper_count >= (size_t)CP_OBJECT_MAX_COPPER)
        || layers->other_count >= (size_t)CP_BOARD_MAX_LAYERS) {
        return false;
    }
    if (copper) {
        cp_text_init(&text, layers->copper[layers->copper_count], CP_OBJECT_LAYER_CAP);
        layers->copper_count++;
    } else {
        cp_text_init(&text, layers->other[layers->other_count], CP_OBJECT_LAYER_CAP);
        layers->sided[layers->other_count] = (bool)(cp_object_value(row, 1U, &span)
            && (cp_object_is(row, span, "front") || cp_object_is(row, span, "back")));
        layers->other_count++;
    }
    cp_object_add(&text, name.data, 0U, name.len);
    return (bool)!text.failed;
}

bool cp_object_layers_read(CpObjectText table, CpObjectLayers *layers)
{
    CpObjectWalk walk;
    layers->copper_count = 0U;
    layers->other_count = 0U;
    cp_walk_init(&walk, table);
    for (size_t step = 0U; step <= table.len; ++step) {
        CpWalkEvent event = cp_walk_next(&walk);
        if (event == CP_WALK_END) {
            break;
        }
        if (event == CP_WALK_BAD) {
            return false;
        }
        if (event == CP_WALK_OPEN && walk.depth == 2U) {
            CpObjectSpan row = {walk.token.start, 0U};
            if (!cp_walk_skip(&walk)) {
                return false;
            }
            row.end = walk.token.start + 1U;
            if (!add_layer(cp_object_part(table, row), layers)) {
                return false;
            }
        }
    }
    return (bool)(layers->copper_count >= 1U);
}

size_t cp_object_layer_copper(const CpObjectLayers *layers, CpObjectText name)
{
    CpObjectText plain = plain_text(name);
    size_t i = 0U;
    while (i < layers->copper_count && !equal_name(plain, layers->copper[i])) {
        i++;
    }
    return i;
}

static size_t find_other(const CpObjectLayers *layers, CpObjectText name)
{
    CpObjectText plain = plain_text(name);
    size_t i = 0U;
    while (i < layers->other_count && !equal_name(plain, layers->other[i])) {
        i++;
    }
    return i;
}

bool cp_object_layer_known(const CpObjectLayers *layers, CpObjectText name)
{
    return (bool)(cp_object_layer_copper(layers, name) < layers->copper_count
                  || find_other(layers, name) < layers->other_count);
}

bool cp_object_layer_mirror(const CpObjectLayers *layers, CpObjectText name,
                            char out[CP_OBJECT_LAYER_CAP])
{
    CpObjectText plain = plain_text(name);
    CpText text;
    cp_text_init(&text, out, CP_OBJECT_LAYER_CAP);
    size_t copper = cp_object_layer_copper(layers, plain);
    if (copper < layers->copper_count) {
        cp_text_add(&text, layers->copper[layers->copper_count - 1U - copper]);
        return (bool)!text.failed;
    }
    size_t other = find_other(layers, plain);
    if (other < layers->other_count && layers->sided[other]) {
        return false;
    }
    cp_object_add(&text, plain.data, 0U, plain.len);
    if (!text.failed && plain.len > 2U && out[1] == '.' && (out[0] == 'F' || out[0] == 'B')) {
        out[0] = out[0] == 'F' ? 'B' : 'F';
    }
    return (bool)!text.failed;
}
