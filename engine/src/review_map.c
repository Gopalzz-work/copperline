#include "review_map.h"
#include "schem_symbol.h"
#include "sexpr_walk.h"
#include "text.h"

/* Another program can change the file, so each step is bounded. */

enum { RV_CHILDREN = 65536, RV_ELEMENTS = 4194304, RV_JUSTIFY = 8 };

typedef struct {
    CpRvMap *map;
    CpSexprReader reader;
    /* The reference comes from the instances, which are after the fields. */
    CpRvLook reference;
    bool has_reference;
} Mapper;

const char *cp_rv_word(const CpRvMap *map, CpRvWord word)
{
    return &map->store[word];
}

static CpKlibStatus keep(CpRvMap *map, const char *text, CpRvWord *out)
{
    size_t length = 0U;
    while (text[length] != '\0') {
        length++;
    }
    if (length == 0U) {
        *out = 0U;
        return CP_KLIB_OK;
    }
    if (length + 1U > (size_t)CP_RV_STORE_BYTES - map->stored) {
        return CP_KLIB_LIMIT;
    }
    *out = map->stored;
    for (size_t i = 0U; i <= length; ++i) {
        map->store[map->stored + i] = text[i];
    }
    map->stored += length + 1U;
    return CP_KLIB_OK;
}

/* Read a text to the scratch buffer. A longer text keeps its start. */
static CpKlibStatus take_scratch(Mapper *m)
{
    CpKlibStatus status = cp_walk_text(&m->reader, m->map->scratch,
                                       sizeof m->map->scratch);
    if (status == CP_KLIB_LIMIT && m->reader.error == CP_SEXPR_OK) {
        static const char longer[] = "(text of more than 4095 bytes)";
        (void)cp_copy(m->map->scratch, sizeof m->map->scratch, longer);
        status = CP_KLIB_OK;
    }
    return status;
}

static CpKlibStatus take_word(Mapper *m, CpRvWord *out)
{
    CpKlibStatus status = take_scratch(m);
    return status == CP_KLIB_OK ? keep(m->map, m->map->scratch, out) : status;
}

/* Leave the child group, also when its content was read to the end. */
static CpKlibStatus leave(Mapper *m, unsigned depth, CpKlibStatus status)
{
    return status == CP_KLIB_OK && m->reader.depth > depth
        ? cp_walk_skip(&m->reader, depth + 1U) : status;
}

/* True when the next token is an atom or a text. */
static bool has_value(const Mapper *m)
{
    CpSexprReader ahead = m->reader;
    CpSexprToken token;
    return (bool)(cp_walk_next(&ahead, &token) == CP_KLIB_OK
                  && token.kind != CP_SEXPR_TOKEN_CLOSE
                  && token.kind != CP_SEXPR_TOKEN_OPEN);
}

static CpKlibStatus take_yes(Mapper *m, bool *out)
{
    CpSexprToken token;
    if (!has_value(m)) {
        *out = true;
        return CP_KLIB_OK;
    }
    CpKlibStatus status = cp_walk_next(&m->reader, &token);
    *out = (bool)(status == CP_KLIB_OK
                  && cp_sexpr_token_is(&m->reader, &token, "yes"));
    return status;
}

static CpKlibStatus take_count(Mapper *m, unsigned *out)
{
    int64_t value = 0;
    CpKlibStatus status = cp_walk_length(&m->reader, &value);
    *out = value > 0 ? (unsigned)(value / 1000000) : 0U;
    return status;
}

/* Any angle. A text that is not at a right angle keeps the nearest one. */
static CpKlibStatus take_angle(Mapper *m, unsigned *angle)
{
    int64_t value = 0;
    if (!has_value(m)) {
        return CP_KLIB_OK;
    }
    CpKlibStatus status = cp_walk_length(&m->reader, &value);
    const int64_t turn = 360000000;
    value = ((value % turn) + turn) % turn;
    *angle = (unsigned)(((value + 45000000) / 90000000) % 4) * 90U;
    return status;
}

/* Looks of texts */

static const CpRvLook plain_look = {0, 0, 0U, 1270000, 1270000, 0, 0, false,
                                    false, false, 0U};

static CpKlibStatus take_colour(Mapper *m, bool *out)
{
    int64_t part = 0;
    CpKlibStatus status = CP_KLIB_OK;
    for (size_t i = 0U; i < 4U && status == CP_KLIB_OK && has_value(m); ++i) {
        status = cp_walk_length(&m->reader, &part);
    }
    /* The last number is the opacity. 0 means the colour of the theme. */
    *out = (bool)(*out || part != 0);
    return status;
}

static CpKlibStatus take_justify(Mapper *m, CpRvLook *look)
{
    static const char *const words[] = {"left", "right", "top", "bottom"};
    for (size_t i = 0U; i < (size_t)RV_JUSTIFY && has_value(m); ++i) {
        CpSexprToken token;
        CpKlibStatus status = cp_walk_next(&m->reader, &token);
        if (status != CP_KLIB_OK) {
            return status;
        }
        size_t k = 0U;
        while (k < 4U && !cp_sexpr_token_is(&m->reader, &token, words[k])) {
            k++;
        }
        if (k < 2U) {
            look->horizontal = k == 0U ? -1 : 1;
        } else if (k < 4U) {
            look->vertical = k == 2U ? -1 : 1;
        }
    }
    return CP_KLIB_OK;
}

static CpKlibStatus take_font(Mapper *m, CpRvLook *look)
{
    char word[CP_WALK_WORD_CAP];
    const unsigned depth = m->reader.depth;
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_STACK; ++i) {
        CpKlibStatus status = cp_walk_child(&m->reader, word);
        if (status == CP_KLIB_OK && cp_text_is(word, "size")) {
            status = cp_walk_point(&m->reader, &look->size, &look->width);
        } else if (status == CP_KLIB_OK && cp_text_is(word, "color")) {
            status = take_colour(m, &look->colour);
        }
        status = leave(m, depth, status);
        if (status != CP_KLIB_OK) {
            return status == CP_KLIB_END ? CP_KLIB_OK : status;
        }
    }
    return CP_KLIB_LIMIT;
}

static CpKlibStatus take_effects(Mapper *m, CpRvLook *look)
{
    char word[CP_WALK_WORD_CAP];
    const unsigned depth = m->reader.depth;
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_STACK; ++i) {
        CpKlibStatus status = cp_walk_child(&m->reader, word);
        if (status == CP_KLIB_OK && cp_text_is(word, "font")) {
            status = take_font(m, look);
        } else if (status == CP_KLIB_OK && cp_text_is(word, "justify")) {
            status = take_justify(m, look);
        } else if (status == CP_KLIB_OK && cp_text_is(word, "hide")) {
            status = take_yes(m, &look->hidden);
        } else if (status == CP_KLIB_OK && cp_text_is(word, "href")) {
            status = take_word(m, &look->link);
        }
        status = leave(m, depth, status);
        if (status != CP_KLIB_OK) {
            return status == CP_KLIB_END ? CP_KLIB_OK : status;
        }
    }
    return CP_KLIB_LIMIT;
}

static CpKlibStatus take_look(Mapper *m, const char *word, CpRvLook *look)
{
    if (cp_text_is(word, "at")) {
        CpKlibStatus status = cp_walk_point(&m->reader, &look->x, &look->y);
        return status == CP_KLIB_OK ? take_angle(m, &look->angle) : status;
    }
    if (cp_text_is(word, "effects")) {
        return take_effects(m, look);
    }
    bool *slot = cp_text_is(word, "hide") ? &look->hidden : NULL;
    slot = cp_text_is(word, "show_name") ? &look->named : slot;
    return slot == NULL ? CP_KLIB_OK : take_yes(m, slot);
}

/* Texts */

static CpRvItem *last_item(const Mapper *m)
{
    return &m->map->items[m->map->item_count - 1U];
}

/* text is in the scratch buffer or in another buffer of the caller. */
static CpKlibStatus add_text(Mapper *m, CpRvTextKind kind, const char *text,
                             const CpRvLook *look)
{
    CpRvMap *map = m->map;
    if (look->hidden || text[0] == '\0') {
        return CP_KLIB_OK;
    }
    if (look->size <= 0 || look->width <= 0) {
        return CP_KLIB_MALFORMED;
    }
    if (map->text_count >= (size_t)CP_RV_MAX_TEXTS) {
        return CP_KLIB_LIMIT;
    }
    const CpRvItem *item = last_item(m);
    CpRvText *out = &map->texts[map->text_count];
    out->item = map->item_count - 1U;
    out->kind = kind;
    out->size = look->size < look->width ? look->size : look->width;
    const bool label = (bool)(kind == CP_RV_OWN_TEXT
                              && item->kind != CP_RV_TEXT);
    out->box = label ? cp_rv_label_area(text, look, item->kind)
        : cp_rv_text_area(text, look,
                          item->kind == CP_RV_SYMBOL ? item : NULL);
    map->text_count++;
    return keep(map, text, &out->text);
}

static CpKlibStatus add_field(Mapper *m, const char *name, CpRvWord value,
                              const CpRvLook *look)
{
    char text[CP_RV_TEXT_CAP];
    CpText out;
    cp_text_init(&out, text, sizeof text);
    if (last_item(m)->kind == CP_RV_SHEET && last_item(m)->file == value) {
        cp_text_add(&out, "File: ");
    } else if (look->named) {
        cp_text_add(&out, name);
        cp_text_add(&out, ": ");
    }
    cp_text_add(&out, cp_rv_word(m->map, value));
    if (cp_rv_word(m->map, value)[0] == '\0') {
        return CP_KLIB_OK;
    }
    return add_text(m, cp_text_is(name, "Value") ? CP_RV_FIELD_VALUE
                                                 : CP_RV_FIELD_OTHER,
                    text, look);
}

static void settle_field(const Mapper *m, const char *name, CpRvWord value)
{
    CpRvItem *item = last_item(m);
    const bool sheet = item->kind == CP_RV_SHEET;
    const bool named = sheet
        ? (bool)(cp_text_is(name, "Sheetname")
                 || cp_text_is(name, "Sheet name"))
        : (bool)(item->kind == CP_RV_SYMBOL && cp_text_is(name, "Reference"));
    if (cp_text_is(name, "Value")) {
        item->value = value;
    } else if (named) {
        item->name = value;
    } else if (sheet && (cp_text_is(name, "Sheetfile")
                         || cp_text_is(name, "Sheet file"))) {
        item->file = value;
    }
}

static CpKlibStatus take_field(Mapper *m)
{
    char name[CP_TEXT_CAP];
    char word[CP_WALK_WORD_CAP];
    const unsigned depth = m->reader.depth;
    CpRvWord value = 0U;
    CpRvLook look = plain_look;
    CpKlibStatus status = take_scratch(m);
    if (status != CP_KLIB_OK
        || !cp_copy(name, sizeof name, m->map->scratch)) {
        return status == CP_KLIB_OK ? CP_KLIB_LIMIT : status;
    }
    status = take_word(m, &value);
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_STACK
                        && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(&m->reader, word);
        status = status == CP_KLIB_OK ? take_look(m, word, &look) : status;
        status = leave(m, depth, status);
    }
    if (status != CP_KLIB_END) {
        return status == CP_KLIB_OK ? CP_KLIB_LIMIT : status;
    }
    settle_field(m, name, value);
    if (last_item(m)->kind == CP_RV_SYMBOL && cp_text_is(name, "Reference")) {
        m->reference = look;
        m->has_reference = true;
        return CP_KLIB_OK;
    }
    return add_field(m, name, value, &look);
}

/* Instances: (project NAME (path PATH (reference R) (unit N) (page P))) */

static CpKlibStatus take_use(Mapper *m)
{
    CpRvMap *map = m->map;
    char word[CP_WALK_WORD_CAP];
    const unsigned depth = m->reader.depth;
    if (map->use_count >= (size_t)CP_RV_MAX_USES) {
        return CP_KLIB_LIMIT;
    }
    CpRvUse *use = &map->uses[map->use_count];
    cp_zero_bytes(use, sizeof *use);
    use->item = map->item_count - 1U;
    map->use_count++;
    CpKlibStatus status = take_word(m, &use->path);
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_STACK
                        && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(&m->reader, word);
        if (status == CP_KLIB_OK && (cp_text_is(word, "reference")
                                     || cp_text_is(word, "page"))) {
            status = take_word(m, &use->text);
        } else if (status == CP_KLIB_OK && cp_text_is(word, "unit")) {
            status = take_count(m, &use->unit);
        }
        status = leave(m, depth, status);
    }
    return status == CP_KLIB_END ? CP_KLIB_OK : status;
}

static CpKlibStatus take_paths(Mapper *m)
{
    char word[CP_WALK_WORD_CAP];
    const unsigned depth = m->reader.depth;
    CpKlibStatus status = CP_KLIB_OK;
    for (size_t i = 0U; i < (size_t)RV_CHILDREN && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(&m->reader, word);
        if (status == CP_KLIB_OK && cp_text_is(word, "path")) {
            status = take_use(m);
        }
        status = leave(m, depth, status);
    }
    return status == CP_KLIB_END ? CP_KLIB_OK : status;
}

static CpKlibStatus take_instances(Mapper *m)
{
    char word[CP_WALK_WORD_CAP];
    const unsigned depth = m->reader.depth;
    CpKlibStatus status = CP_KLIB_OK;
    for (size_t i = 0U; i < (size_t)RV_CHILDREN && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(&m->reader, word);
        if (status == CP_KLIB_OK && cp_text_is(word, "project")) {
            status = take_paths(m);
        }
        status = leave(m, depth, status);
    }
    return status == CP_KLIB_END ? CP_KLIB_OK : status;
}

/* Objects */

static CpRvItem *new_item(const Mapper *m, CpRvKind kind)
{
    static const CpSchemBox none = {1, 1, 0, 0};
    CpRvMap *map = m->map;
    if (map->item_count >= (size_t)CP_RV_MAX_ITEMS) {
        return NULL;
    }
    CpRvItem *item = &map->items[map->item_count];
    cp_zero_bytes(item, sizeof *item);
    item->kind = kind;
    item->box = none;
    item->style = 1U;
    item->unit = 1U;
    map->item_count++;
    return item;
}

static CpKlibStatus take_ends(Mapper *m, CpRvItem *item)
{
    char word[CP_WALK_WORD_CAP];
    const unsigned depth = m->reader.depth;
    CpKlibStatus status = CP_KLIB_OK;
    for (size_t i = 0U; i < 2U && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(&m->reader, word);
        if (status == CP_KLIB_OK && !cp_text_is(word, "xy")) {
            return CP_KLIB_MALFORMED;
        }
        if (status == CP_KLIB_OK) {
            status = i == 0U ? cp_walk_point(&m->reader, &item->x, &item->y)
                : cp_walk_point(&m->reader, &item->x2, &item->y2);
        }
        status = leave(m, depth, status);
    }
    return status == CP_KLIB_END ? CP_KLIB_MALFORMED : status;
}

static CpKlibStatus take_letter(Mapper *m, char *out)
{
    CpSexprToken token;
    CpKlibStatus status = cp_walk_next(&m->reader, &token);
    if (status == CP_KLIB_OK && token.kind == CP_SEXPR_TOKEN_ATOM) {
        *out = m->reader.text[token.start];
    }
    return status;
}

/* A colour can be in the stroke, in the fill or in the object. */
static CpKlibStatus take_stroke(Mapper *m, CpRvItem *item)
{
    char word[CP_WALK_WORD_CAP];
    const unsigned depth = m->reader.depth;
    CpKlibStatus status = CP_KLIB_OK;
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_STACK
                        && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(&m->reader, word);
        if (status == CP_KLIB_OK && cp_text_is(word, "color")) {
            status = take_colour(m, &item->colour);
        }
        status = leave(m, depth, status);
    }
    return status == CP_KLIB_END ? CP_KLIB_OK : status;
}

static CpKlibStatus take_symbol_word(Mapper *m, const char *word,
                                     CpRvItem *item)
{
    if (cp_text_is(word, "lib_id")) {
        return take_word(m, &item->file);
    }
    /* The definition of this sheet, when it differs from the library. */
    if (cp_text_is(word, "lib_name")) {
        return take_word(m, &item->link);
    }
    if (cp_text_is(word, "mirror")) {
        return take_letter(m, &item->mirror);
    }
    if (cp_text_is(word, "unit")) {
        return take_count(m, &item->unit);
    }
    return cp_text_is(word, "body_style") || cp_text_is(word, "convert")
        ? take_count(m, &item->style) : CP_KLIB_OK;
}

static CpKlibStatus take_item_word(Mapper *m, const char *word, CpRvItem *item,
                                   CpRvLook *look)
{
    if (cp_text_is(word, "at") || cp_text_is(word, "effects")) {
        CpKlibStatus status = take_look(m, word, look);
        item->x = look->x;
        item->y = look->y;
        item->angle = look->angle;
        item->link = look->link;
        return status;
    }
    if (cp_text_is(word, "uuid")) {
        return take_word(m, &item->uuid);
    }
    if (cp_text_is(word, "pts")) {
        return take_ends(m, item);
    }
    if (cp_text_is(word, "size")) {
        return cp_walk_point(&m->reader, &item->x2, &item->y2);
    }
    if (cp_text_is(word, "property")) {
        return take_field(m);
    }
    if (cp_text_is(word, "instances")) {
        return take_instances(m);
    }
    if (cp_text_is(word, "stroke") || cp_text_is(word, "fill")) {
        return take_stroke(m, item);
    }
    if (cp_text_is(word, "color")) {
        return take_colour(m, &item->colour);
    }
    return item->kind == CP_RV_SYMBOL ? take_symbol_word(m, word, item)
                                      : CP_KLIB_OK;
}

static bool own_text(CpRvKind kind)
{
    return (bool)(kind == CP_RV_LABEL || kind == CP_RV_GLOBAL
                  || kind == CP_RV_PORT || kind == CP_RV_TEXT
                  || kind == CP_RV_SHEET_PIN || kind == CP_RV_DIRECTIVE);
}

static bool from_corner(CpRvKind kind)
{
    return (bool)(kind == CP_RV_SHEET || kind == CP_RV_BUS_ENTRY);
}

/* A sheet and a bus entry have a size. The other objects have a place. */
static void settle_item(CpRvItem *item)
{
    if (from_corner(item->kind)) {
        item->x2 += item->x;
        item->y2 += item->y;
    }
    if (item->kind == CP_RV_SHEET) {
        item->box = cp_rv_box_of(item->x, item->y, item->x2, item->y2);
    }
}

static CpKlibStatus take_simple(Mapper *m, CpRvKind kind, size_t parent) // NOLINT(bugprone-easily-swappable-parameters)
{
    char word[CP_WALK_WORD_CAP];
    const unsigned depth = m->reader.depth;
    CpRvItem *item = new_item(m, kind);
    if (item == NULL) {
        return CP_KLIB_LIMIT;
    }
    item->parent = parent;
    CpRvLook look = plain_look;
    CpKlibStatus status = own_text(kind) ? take_word(m, &item->name)
                                         : CP_KLIB_OK;
    for (size_t i = 0U; i < (size_t)RV_CHILDREN && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(&m->reader, word);
        status = status == CP_KLIB_OK ? take_item_word(m, word, item, &look)
                                      : status;
        status = leave(m, depth, status);
    }
    if (status != CP_KLIB_END) {
        return status == CP_KLIB_OK ? CP_KLIB_LIMIT : status;
    }
    settle_item(item);
    item->colour = (bool)(item->colour || look.colour);
    return own_text(kind) && kind != CP_RV_DIRECTIVE
        ? add_text(m, CP_RV_OWN_TEXT, cp_rv_word(m->map, item->name), &look)
        : CP_KLIB_OK;
}

/* One pass over the content of a sheet: its pins, or all other words. */
static CpKlibStatus take_sheet_pass(Mapper *m, size_t own, bool pins)
{
    char word[CP_WALK_WORD_CAP];
    const unsigned depth = m->reader.depth;
    CpRvLook look = plain_look;
    CpKlibStatus status = CP_KLIB_OK;
    for (size_t i = 0U; i < (size_t)RV_CHILDREN && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(&m->reader, word);
        if (status == CP_KLIB_OK && cp_text_is(word, "pin") == pins) {
            status = pins ? take_simple(m, CP_RV_SHEET_PIN, own)
                : take_item_word(m, word, &m->map->items[own], &look);
        }
        status = leave(m, depth, status);
    }
    if (status == CP_KLIB_OK) {
        return CP_KLIB_LIMIT;
    }
    return status == CP_KLIB_END ? CP_KLIB_OK : status;
}

/* The fields and the instances of a sheet belong to the last object, so its
 * pins are read in a second pass and are objects after it. */
static CpKlibStatus take_sheet(Mapper *m)
{
    const size_t own = m->map->item_count;
    const CpSexprReader start = m->reader;
    CpRvItem *item = new_item(m, CP_RV_SHEET);
    if (item == NULL) {
        return CP_KLIB_LIMIT;
    }
    CpKlibStatus status = take_sheet_pass(m, own, false);
    if (status != CP_KLIB_OK) {
        return status;
    }
    settle_item(item);
    m->reader = start;
    return take_sheet_pass(m, own, true);
}

/* Symbols */

static const CpRvDefinition *find_definition(const CpRvMap *map,
                                             const CpRvItem *item)
{
    const char *name = cp_rv_word(map, item->link != 0U ? item->link
                                                        : item->file);
    for (size_t i = 0U; i < map->definition_count; ++i) {
        if (cp_text_is(cp_rv_word(map, map->definitions[i].name), name)) {
            return &map->definitions[i];
        }
    }
    return NULL;
}

static bool pin_in_use(const CpRvDefinitionPin *pin, const CpRvItem *item)
{
    return (bool)((pin->unit == 0U || pin->unit == item->unit)
                  && (pin->style == 0U || pin->style == item->style));
}

static CpKlibStatus place_pins(CpRvMap *map, const CpRvDefinition *definition,
                               const CpRvItem *item)
{
    for (size_t i = 0U; i < definition->pin_count; ++i) {
        const CpRvDefinitionPin *pin =
            &map->definition_pins[definition->pin_start + i];
        if (!pin_in_use(pin, item)) {
            continue;
        }
        if (map->pin_count >= (size_t)CP_RV_MAX_PINS) {
            return CP_KLIB_LIMIT;
        }
        int64_t x = pin->x;
        int64_t y = -pin->y;
        cp_rv_turn(item->angle, item->mirror, &x, &y);
        const CpRvPin out = {map->item_count - 1U, pin->number, item->x + x,
                             item->y + y, pin->hidden};
        map->pins[map->pin_count] = out;
        map->pin_count++;
    }
    return CP_KLIB_OK;
}

static void add_box(CpSchemBox *box, const CpSchemBox *other)
{
    if (cp_rv_box_empty(other)) {
        return;
    }
    if (cp_rv_box_empty(box)) {
        *box = *other;
        return;
    }
    box->left = other->left < box->left ? other->left : box->left;
    box->top = other->top < box->top ? other->top : box->top;
    box->right = other->right > box->right ? other->right : box->right;
    box->bottom = other->bottom > box->bottom ? other->bottom : box->bottom;
}

static void place_body(const CpRvDefinition *definition, CpRvItem *item)
{
    CpSchemBox box = definition->bodies[0];
    if (item->unit > 0U && item->unit <= (unsigned)CP_CIRCUIT_MAX_UNITS) {
        add_box(&box, &definition->bodies[item->unit]);
    }
    if (cp_rv_box_empty(&box) || item->style > 1U) {
        return;
    }
    cp_rv_turn(item->angle, item->mirror, &box.left, &box.top);
    cp_rv_turn(item->angle, item->mirror, &box.right, &box.bottom);
    item->box = cp_rv_box_of(item->x + box.left, item->y + box.top,
                             item->x + box.right, item->y + box.bottom);
}

/* The longest reference of all instances, with the letter of the unit. */
static CpKlibStatus add_reference(Mapper *m, size_t first_use, bool letter)
{
    CpRvMap *map = m->map;
    char text[CP_TEXT_CAP];
    int64_t widest = -1;
    CpRvItem *item = last_item(m);
    for (size_t i = first_use; i < map->use_count; ++i) {
        const char *name = cp_rv_word(map, map->uses[i].text);
        const int64_t width = cp_rv_line_width(name, 1000);
        if (width > widest) {
            widest = width;
            item->name = map->uses[i].text;
        }
    }
    if (!m->has_reference) {
        return CP_KLIB_OK;
    }
    if (!cp_copy(text, sizeof text, cp_rv_word(map, item->name))
        || (letter && !cp_append(text, sizeof text, "A"))) {
        return CP_KLIB_LIMIT;
    }
    return item->name == 0U ? CP_KLIB_OK
        : add_text(m, CP_RV_FIELD_REFERENCE, text, &m->reference);
}

static bool many_units(const CpRvMap *map, const CpRvDefinition *definition)
{
    unsigned most = 0U;
    for (size_t i = 0U; i < definition->pin_count; ++i) {
        const unsigned unit =
            map->definition_pins[definition->pin_start + i].unit;
        most = unit > most ? unit : most;
    }
    return (bool)(most > 1U);
}

/* The turn of the symbol applies to its fields, and it can be after them. */
static CpKlibStatus take_turn(Mapper *m, CpRvItem *item)
{
    char word[CP_WALK_WORD_CAP];
    const CpSexprReader start = m->reader;
    const unsigned depth = m->reader.depth;
    CpKlibStatus status = CP_KLIB_OK;
    CpRvLook look = plain_look;
    for (size_t i = 0U; i < (size_t)RV_CHILDREN && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(&m->reader, word);
        if (status == CP_KLIB_OK && cp_text_is(word, "at")) {
            status = take_look(m, word, &look);
            item->angle = look.angle;
        } else if (status == CP_KLIB_OK && cp_text_is(word, "mirror")) {
            status = take_letter(m, &item->mirror);
        }
        status = leave(m, depth, status);
    }
    m->reader = start;
    return status == CP_KLIB_END ? CP_KLIB_OK : status;
}

static CpKlibStatus take_symbol(Mapper *m)
{
    CpRvMap *map = m->map;
    char word[CP_WALK_WORD_CAP];
    const unsigned depth = m->reader.depth;
    const size_t first_use = map->use_count;
    CpRvItem *item = new_item(m, CP_RV_SYMBOL);
    if (item == NULL) {
        return CP_KLIB_LIMIT;
    }
    m->has_reference = false;
    CpRvLook look = plain_look;
    CpKlibStatus status = take_turn(m, item);
    for (size_t i = 0U; i < (size_t)RV_CHILDREN && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(&m->reader, word);
        status = status == CP_KLIB_OK ? take_item_word(m, word, item, &look)
                                      : status;
        status = leave(m, depth, status);
    }
    if (status != CP_KLIB_END) {
        return status == CP_KLIB_OK ? CP_KLIB_LIMIT : status;
    }
    const CpRvDefinition *definition = find_definition(map, item);
    bool letter = false;
    if (definition != NULL) {
        letter = many_units(map, definition);
        item->power = definition->power;
        place_body(definition, item);
        status = place_pins(map, definition, item);
        if (status != CP_KLIB_OK) {
            return status;
        }
    }
    item->link = 0U;
    return add_reference(m, first_use, letter);
}

/* Definitions */

static CpKlibStatus keep_pins(CpRvMap *map, CpRvDefinition *definition)
{
    definition->pin_start = map->definition_pin_count;
    for (size_t i = 0U; i < map->symbol.pin_count; ++i) {
        const CpKlibPin *pin = &map->symbol.pins[i];
        if (map->definition_pin_count >= (size_t)CP_RV_MAX_DEFINITION_PINS) {
            return CP_KLIB_LIMIT;
        }
        CpRvDefinitionPin *out =
            &map->definition_pins[map->definition_pin_count];
        const CpRvDefinitionPin copy = {0U, pin->unit, pin->style, pin->hidden,
                                        pin->x, pin->y};
        *out = copy;
        CpKlibStatus status = keep(map, pin->number, &out->number);
        if (status != CP_KLIB_OK) {
            return status;
        }
        map->definition_pin_count++;
        definition->pin_count++;
    }
    return CP_KLIB_OK;
}

/* The reader is after the keyword of the definition. */
static CpKlibStatus take_definition(Mapper *m, size_t start)
{
    CpRvMap *map = m->map;
    const unsigned depth = m->reader.depth;
    if (map->definition_count >= (size_t)CP_RV_MAX_DEFINITIONS) {
        return CP_KLIB_LIMIT;
    }
    CpRvDefinition *definition = &map->definitions[map->definition_count];
    cp_zero_bytes(definition, sizeof *definition);
    CpKlibStatus status = take_word(m, &definition->name);
    status = leave(m, depth - 1U, status);
    status = status == CP_KLIB_OK
        ? cp_klib_symbol_at(m->reader.text, m->reader.pos, start, &map->symbol)
        : status;
    if (status != CP_KLIB_OK) {
        return status;
    }
    definition->power = map->symbol.power;
    (void)cp_symbol_bodies(&m->reader.text[start], m->reader.pos - start,
                           &map->part);
    for (size_t i = 0U; i <= (size_t)CP_CIRCUIT_MAX_UNITS; ++i) {
        definition->bodies[i] = map->part.bodies[i];
    }
    map->definition_count++;
    return keep_pins(map, definition);
}

static CpKlibStatus take_definitions(Mapper *m)
{
    char word[CP_WALK_WORD_CAP];
    CpKlibStatus status = CP_KLIB_OK;
    for (size_t i = 0U; i <= (size_t)CP_RV_MAX_DEFINITIONS
                        && status == CP_KLIB_OK; ++i) {
        CpSexprReader ahead = m->reader;
        CpSexprToken open;
        status = cp_walk_next(&ahead, &open);
        status = status == CP_KLIB_OK ? cp_walk_child(&m->reader, word)
                                      : status;
        if (status == CP_KLIB_OK) {
            status = cp_text_is(word, "symbol")
                ? take_definition(m, open.start) : CP_KLIB_MALFORMED;
        }
    }
    if (status == CP_KLIB_OK) {
        return CP_KLIB_LIMIT;
    }
    return status == CP_KLIB_END ? CP_KLIB_OK : status;
}

/* Page */

typedef struct {
    const char *name;
    int64_t width;
    int64_t height;
} Paper;

static CpKlibStatus take_paper(Mapper *m)
{
    static const Paper papers[] = {{"A5", 210, 148}, {"A4", 297, 210},
        {"A3", 420, 297}, {"A2", 594, 420}, {"A1", 841, 594},
        {"A0", 1189, 841}};
    CpRvMap *map = m->map;
    CpKlibStatus status = take_word(m, &map->paper);
    const char *name = cp_rv_word(map, map->paper);
    for (size_t i = 0U; i < sizeof papers / sizeof papers[0]; ++i) {
        if (cp_text_is(name, papers[i].name)) {
            map->width = papers[i].width * 1000000;
            map->height = papers[i].height * 1000000;
        }
    }
    if (status == CP_KLIB_OK && cp_text_is(name, "User") && has_value(m)) {
        return cp_walk_point(&m->reader, &map->width, &map->height);
    }
    if (status == CP_KLIB_OK && has_value(m)) {
        const int64_t width = map->width; /* The word is portrait. */
        map->width = map->height;
        map->height = width;
    }
    return status;
}

static CpKlibStatus take_title(Mapper *m)
{
    char word[CP_WALK_WORD_CAP];
    const unsigned depth = m->reader.depth;
    CpKlibStatus status = CP_KLIB_OK;
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_STACK
                        && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(&m->reader, word);
        if (status == CP_KLIB_OK && cp_text_is(word, "title")) {
            status = take_word(m, &m->map->title);
        } else if (status == CP_KLIB_OK && cp_text_is(word, "rev")) {
            status = take_word(m, &m->map->revision);
        }
        status = leave(m, depth, status);
    }
    return status == CP_KLIB_END ? CP_KLIB_OK : status;
}

/* The page of the root sheet. */
static CpKlibStatus take_root_page(Mapper *m)
{
    const size_t before = m->map->use_count;
    CpKlibStatus status = CP_KLIB_OK;
    if (m->map->item_count == 0U && new_item(m, CP_RV_GRAPHIC) == NULL) {
        return CP_KLIB_LIMIT;
    }
    status = take_paths(m);
    if (status == CP_KLIB_OK && m->map->use_count > before) {
        m->map->root_page = m->map->uses[before].text;
    }
    m->map->use_count = before;
    return status;
}

typedef struct {
    const char *word;
    CpRvKind kind;
} KindWord;

static CpKlibStatus take_child(Mapper *m, const char *word)
{
    static const KindWord kinds[] = {{"wire", CP_RV_WIRE}, {"bus", CP_RV_BUS},
        {"bus_entry", CP_RV_BUS_ENTRY}, {"junction", CP_RV_JUNCTION},
        {"no_connect", CP_RV_NO_CONNECT}, {"label", CP_RV_LABEL},
        {"global_label", CP_RV_GLOBAL}, {"hierarchical_label", CP_RV_PORT},
        {"netclass_flag", CP_RV_DIRECTIVE}, {"directive_label", CP_RV_DIRECTIVE},
        {"text", CP_RV_TEXT}, {"image", CP_RV_IMAGE},
        {"polyline", CP_RV_GRAPHIC}, {"rectangle", CP_RV_GRAPHIC},
        {"circle", CP_RV_GRAPHIC}, {"arc", CP_RV_GRAPHIC},
        {"bezier", CP_RV_GRAPHIC}, {"text_box", CP_RV_GRAPHIC},
        {"table", CP_RV_GRAPHIC}, {"rule_area", CP_RV_GRAPHIC}};
    for (size_t i = 0U; i < sizeof kinds / sizeof kinds[0]; ++i) {
        if (cp_text_is(word, kinds[i].word)
            && kinds[i].kind == CP_RV_GRAPHIC) {
            return new_item(m, CP_RV_GRAPHIC) == NULL ? CP_KLIB_LIMIT
                                                      : CP_KLIB_OK;
        }
        if (cp_text_is(word, kinds[i].word)) {
            return take_simple(m, kinds[i].kind, 0U);
        }
    }
    if (cp_text_is(word, "symbol")) {
        return take_symbol(m);
    }
    if (cp_text_is(word, "sheet")) {
        return take_sheet(m);
    }
    if (cp_text_is(word, "lib_symbols")) {
        return take_definitions(m);
    }
    if (cp_text_is(word, "paper")) {
        return take_paper(m);
    }
    if (cp_text_is(word, "title_block")) {
        return take_title(m);
    }
    if (cp_text_is(word, "sheet_instances")) {
        return take_root_page(m);
    }
    return cp_text_is(word, "uuid") ? take_word(m, &m->map->uuid)
                                    : CP_KLIB_OK;
}

static void start_map(CpRvMap *map)
{
    map->item_count = 0U;
    map->text_count = 0U;
    map->pin_count = 0U;
    map->use_count = 0U;
    map->definition_count = 0U;
    map->definition_pin_count = 0U;
    map->uuid = 0U;
    map->paper = 0U;
    map->title = 0U;
    map->revision = 0U;
    map->root_page = 0U;
    map->width = 0;
    map->height = 0;
    map->store[0] = '\0';
    map->stored = 1U;
}

CpKlibStatus cp_rv_map_read(CpRvMap *map, const char *text, size_t length)
{
    if (map == NULL || text == NULL) {
        return CP_KLIB_MALFORMED;
    }
    start_map(map);
    Mapper m;
    cp_zero_bytes(&m, sizeof m);
    m.map = map;
    CpKlibStatus status = cp_walk_open(&m.reader, text, length, "kicad_sch");
    for (size_t i = 0U; i < (size_t)RV_ELEMENTS && status == CP_KLIB_OK; ++i) {
        char word[CP_WALK_WORD_CAP];
        status = cp_walk_child(&m.reader, word);
        if (status == CP_KLIB_END) {
            return cp_walk_close(&m.reader);
        }
        status = status == CP_KLIB_OK ? take_child(&m, word) : status;
        status = leave(&m, 1U, status);
    }
    return status == CP_KLIB_OK ? CP_KLIB_LIMIT : status;
}
