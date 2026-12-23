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

/* The row of a layer starts with its number. */
static bool read_number(CpObjectText row, size_t *number)
{
    size_t i = 1U;
    *number = 0U;
    for (; i < row.len && row.data[i] >= '0' && row.data[i] <= '9' && *number < 1000U; ++i) {
        *number = *number * 10U + (size_t)(row.data[i] - '0');
    }
    return (bool)(i > 1U);
}

static bool add_layer(CpObjectText row, CpObjectLayers *layers)
{
    size_t number = 0U;
    CpObjectSpan span;
    CpText text;
    if (!cp_object_value(row, 0U, &span) || !read_number(row, &number)) {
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
        layers->copper_number[layers->copper_count] = number;
        layers->copper_count++;
    } else {
        cp_text_init(&text, layers->other[layers->other_count], CP_OBJECT_LAYER_CAP);
        layers->sided[layers->other_count] = (bool)(cp_object_value(row, 1U, &span)
            && (cp_object_is(row, span, "front") || cp_object_is(row, span, "back")));
        layers->other_number[layers->other_count] = number;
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
    cp_object_init(&walk, table);
    for (size_t step = 0U; step <= table.len; ++step) {
        CpWalkEvent event = cp_object_next(&walk);
        if (event == CP_WALK_END) {
            break;
        }
        if (event == CP_WALK_BAD) {
            return false;
        }
        if (event != CP_WALK_OPEN || walk.depth != 2U) {
            continue;
        }
        CpObjectSpan row = {walk.token.start, 0U};
        if (!cp_object_skip(&walk)) {
            return false;
        }
        row.end = walk.token.start + 1U;
        if (!add_layer(cp_object_part(table, row), layers)) {
            return false;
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

bool cp_object_layer_named(const CpObjectLayers *layers, const char *name)
{
    CpObjectText text = {name, 0U};
    while (name[text.len] != '\0') {
        text.len++;
    }
    return (bool)(name[0] != '"' && cp_object_layer_known(layers, text));
}

bool cp_object_layer_standard(size_t number, char out[CP_OBJECT_LAYER_CAP])
{
    static const char *const names[] = {
        "F.Cu", "F.Mask", "B.Cu", "B.Mask", "", "F.SilkS", "", "B.SilkS", "", "F.Adhes", "",
        "B.Adhes", "", "F.Paste", "", "B.Paste", "", "Dwgs.User", "", "Cmts.User", "",
        "Eco1.User", "", "Eco2.User", "", "Edge.Cuts", "", "Margin", "", "B.CrtYd", "",
        "F.CrtYd", "", "B.Fab", "", "F.Fab"
    };
    const size_t named = sizeof names / sizeof names[0];
    CpText text;
    cp_text_init(&text, out, CP_OBJECT_LAYER_CAP);
    if (number >= 4U && number % 2U == 0U) {
        cp_text_add(&text, "In");
        cp_text_uint(&text, number / 2U - 1U);
        cp_text_add(&text, ".Cu");
        return number <= (size_t)CP_OBJECT_LAST_INNER;
    }
    if (number < named) {
        cp_text_add(&text, names[number]);
        return true;
    }
    cp_text_add(&text, "User.");
    cp_text_uint(&text, (number - named - 1U) / 2U);
    return number > named + 1U && number % 2U == 1U;
}

bool cp_object_layer_number(const CpObjectLayers *layers, CpObjectText name,
                            size_t *number)
{
    size_t copper = cp_object_layer_copper(layers, name);
    if (copper < layers->copper_count) {
        *number = layers->copper_number[copper];
        return true;
    }
    size_t other = find_other(layers, name);
    if (other < layers->other_count) {
        *number = layers->other_number[other];
        return true;
    }
    /* A pad can name a layer that the board does not have. */
    for (size_t i = 0U; i < (size_t)CP_OBJECT_LAYER_NUMBERS; ++i) {
        char standard[CP_OBJECT_LAYER_CAP];
        if (cp_object_layer_standard(i, standard) && equal_name(plain_text(name), standard)) {
            *number = i;
            return true;
        }
    }
    return false;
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
