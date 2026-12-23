#include "board_index_build.h"

static bool same_bytes(const char *text, CpBoardText left, CpBoardText right)
{
    if (left.len != right.len) {
        return false;
    }
    for (uint32_t i = 0U; i < left.len; ++i) {
        if (text[left.start + i] != text[right.start + i]) {
            return false;
        }
    }
    return true;
}

void cp_board_layer_add(CpBoardLayerSet *set, CpBoardLayer layer)
{
    if (layer < CP_BOARD_MAX_LAYERS) {
        set->bits[layer / 64U] |= (uint64_t)1U << (layer % 64U);
    }
}

bool cp_board_layer_has(CpBoardLayerSet set, CpBoardLayer layer)
{
    return (bool)(layer < CP_BOARD_MAX_LAYERS
                  && (set.bits[layer / 64U] >> (layer % 64U) & 1U) != 0U);
}

bool cp_board_layer_overlap(CpBoardLayerSet left, CpBoardLayerSet right)
{
    return (bool)((left.bits[0] & right.bits[0]) != 0U
                  || (left.bits[1] & right.bits[1]) != 0U);
}

/* The rows first to last - 1. */
CpBoardLayerSet cp_board_layer_range(uint32_t first, uint32_t last)
{
    CpBoardLayerSet set = {{0U, 0U}};
    for (uint32_t i = first; i < last && i < (uint32_t)CP_BOARD_MAX_LAYERS; ++i) {
        cp_board_layer_add(&set, (CpBoardLayer)i);
    }
    return set;
}

/* Find the row of the current token. Neighbours in a board often have the same
 * layer, so the last result is the first test. */
static CpBoardLayer find_row(CpBoardBuilder *builder)
{
    CpBoardIndex *index = builder->index;
    CpBoardText name = cp_board_token_text(builder);
    if (builder->last_layer < index->layer_count
        && same_bytes(index->text, name, index->layers[builder->last_layer].name)) {
        return builder->last_layer;
    }
    for (uint32_t i = 0U; i < index->layer_count; ++i) {
        if (same_bytes(index->text, name, index->layers[i].name)) {
            builder->last_layer = (CpBoardLayer)i;
            return (CpBoardLayer)i;
        }
    }
    return (CpBoardLayer)CP_BOARD_NO_LAYER;
}

CpBoardLayer cp_board_layer_row(CpBoardBuilder *builder)
{
    CpBoardLayer layer = find_row(builder);
    if (layer == (CpBoardLayer)CP_BOARD_NO_LAYER) {
        builder->counts.missing_layers++;
    }
    return layer;
}

void cp_board_field_layer(CpBoardBuilder *builder, CpBoardLayer *layer)
{
    CpBoardText name = {0U, 0U};
    CpBoardField field = cp_board_field_next(builder);
    if (field == CP_BOARD_FIELD_VALUE) {
        *layer = cp_board_layer_row(builder);
    } else if (field == CP_BOARD_FIELD_LIST) {
        cp_board_field_text(builder, &name);
    }
    if (field != CP_BOARD_FIELD_END) {
        cp_board_field_skip(builder);
    }
}

/* Add the rows of a pattern: "*.Cu", "*In.Cu", "F&B.Cu", or "*.Mask" and the
 * same form for the other layers with two sides. */
static bool add_pattern(CpBoardBuilder *builder, CpBoardLayerSet *layers)
{
    const CpBoardIndex *index = builder->index;
    CpBoardText name = cp_board_token_text(builder);
    uint32_t copper = index->copper_count;
    if (name.len < 3U) {
        return false;
    }
    if (cp_board_text_is(index, name, "*.Cu")) {
        CpBoardLayerSet all = cp_board_layer_range(0U, copper);
        layers->bits[0] |= all.bits[0];
        layers->bits[1] |= all.bits[1];
        return true;
    }
    if (cp_board_text_is(index, name, "*In.Cu")) {
        CpBoardLayerSet inner = cp_board_layer_range(1U, copper > 0U ? copper - 1U : 0U);
        layers->bits[0] |= inner.bits[0];
        layers->bits[1] |= inner.bits[1];
        return true;
    }
    if (cp_board_text_is(index, name, "F&B.Cu") && copper > 0U) {
        cp_board_layer_add(layers, 0U);
        cp_board_layer_add(layers, (CpBoardLayer)(copper - 1U));
        return true;
    }
    if (index->text[name.start] != '*' || index->text[name.start + 1U] != '.') {
        return false;
    }
    CpBoardText end = {name.start + 1U, name.len - 1U};
    for (uint32_t i = copper; i < index->layer_count; ++i) {
        CpBoardText row = index->layers[i].name;
        if (row.len == end.len + 1U) {
            row.start++;
            row.len--;
            if (same_bytes(index->text, row, end)) {
                cp_board_layer_add(layers, (CpBoardLayer)i);
            }
        }
    }
    return true;
}

void cp_board_field_layers(CpBoardBuilder *builder, CpBoardLayerSet *layers)
{
    CpBoardField field = cp_board_field_next(builder);
    while (field != CP_BOARD_FIELD_END) {
        if (field == CP_BOARD_FIELD_LIST) {
            cp_board_field_skip(builder);
        } else {
            CpBoardLayer layer = find_row(builder);
            if (layer != (CpBoardLayer)CP_BOARD_NO_LAYER) {
                cp_board_layer_add(layers, layer);
            } else if (!add_pattern(builder, layers)) {
                builder->counts.missing_layers++;
            }
        }
        field = cp_board_field_next(builder);
    }
}

static CpBoardLayerType layer_type(const CpBoardBuilder *builder)
{
    static const char *const names[] = {"signal", "power", "mixed", "jumper"};
    static const CpBoardLayerType types[] = {
        CP_BOARD_LAYER_SIGNAL, CP_BOARD_LAYER_POWER, CP_BOARD_LAYER_MIXED,
        CP_BOARD_LAYER_JUMPER, CP_BOARD_LAYER_OTHER
    };
    return types[cp_board_field_pick(builder, names, sizeof names / sizeof names[0])];
}

/* Read one row: (0 "F.Cu" signal "Front"). The current token is its number. */
static void read_row(CpBoardBuilder *builder, CpBoardLayerRow *row)
{
    size_t values = 0U;
    const char *text = builder->lexer.text + builder->token.start;
    for (size_t i = 0U; i < builder->token.len && i < 9U; ++i) {
        if (text[i] >= '0' && text[i] <= '9') {
            row->number = row->number * 10U + (uint32_t)(unsigned char)(text[i] - '0');
        }
    }
    CpBoardField field = cp_board_field_next(builder);
    while (field != CP_BOARD_FIELD_END) {
        if (field == CP_BOARD_FIELD_LIST) {
            cp_board_field_skip(builder);
        } else {
            values++;
            if (values == 1U) {
                row->name = cp_board_token_text(builder);
            } else if (values == 2U) {
                row->type = layer_type(builder);
            } else if (builder->token.kind == CP_BOARD_STRING) {
                row->user_name = cp_board_token_text(builder);
            }
        }
        field = cp_board_field_next(builder);
    }
}

/* As in KiCad, the copper layers are the rows before the first other layer. */
void cp_board_read_layer_table(CpBoardBuilder *builder)
{
    static const CpBoardLayerRow empty = {{0U, 0U}, {0U, 0U}, 0U, CP_BOARD_LAYER_OTHER};
    CpBoardIndex *index = builder->index;
    index->layer_count = 0U;
    index->copper_count = 0U;
    CpBoardField field = cp_board_field_next(builder);
    while (field != CP_BOARD_FIELD_END) {
        if (field == CP_BOARD_FIELD_LIST) {
            CpBoardLayerRow row = empty;
            read_row(builder, &row);
            if (index->layer_count >= (uint32_t)CP_BOARD_MAX_LAYERS) {
                builder->broken = true;
                return;
            }
            if (row.type != CP_BOARD_LAYER_OTHER
                && index->copper_count == index->layer_count) {
                index->copper_count++;
            }
            index->layers[index->layer_count] = row;
            index->layer_count++;
        }
        field = cp_board_field_next(builder);
    }
}
