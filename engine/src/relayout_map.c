#include "relayout_map.h"
#include "schem_layout_parts.h"
#include "schem_symbol.h"
#include "schem_text.h"
#include "sexpr_walk.h"
#include "text.h"

/* The file can be changed by another program, so each step is bounded. */

enum { MAP_CHILDREN = 8192, MAP_ELEMENTS = 4194304 };

typedef struct {
    CpMoveMap *map;
    const char *file;
    CpSexprReader reader;
    CpSchemError *error;
} Mapper;

/* The look of a text. x and y have their own spot. */
typedef struct {
    CpMovePoint at;
    unsigned angle;
    int64_t size;
    int horizontal;
    int vertical;
    bool hidden;
    bool named;
} Look;

bool cp_move_refuse(CpSchemError *error, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                    const char *subject, const char *message)
{
    if (error->error.status == CP_STATUS_OK) {
        CpText text;
        cp_error_set(&error->error, CP_STATUS_INPUT, "invalid_input", reason,
            message,
            "Nothing was written. Correct the sheet or the options and run the command again. See docs/relayout-cli.md.");
        cp_text_init(&text, error->subject, sizeof error->subject);
        cp_text_add(&text, subject);
    }
    return false;
}

static bool malformed(const Mapper *m)
{
    return cp_move_refuse(m->error, "sheet_malformed", m->file,
                          "The sheet cannot be read completely.");
}

static bool full(const Mapper *m)
{
    return cp_move_refuse(m->error, "limit_exceeded", m->file,
        "The sheet exceeds a documented budget of the layout change.");
}

static bool good(const Mapper *m, CpKlibStatus status)
{
    if (status == CP_KLIB_OK) {
        return true;
    }
    return status == CP_KLIB_LIMIT ? full(m) : malformed(m);
}

/* Skip the rest of a child group. depth is the depth of its parent. */
static CpKlibStatus leave(Mapper *m, unsigned depth, CpKlibStatus status)
{
    return status == CP_KLIB_OK ? cp_walk_skip(&m->reader, depth + 1U) : status;
}

/* Places */

/* Read one length and keep its bytes. */
static CpKlibStatus take_length(Mapper *m, size_t *start, size_t *length, // NOLINT(bugprone-easily-swappable-parameters)
                                int64_t *value)
{
    CpSexprReader ahead = m->reader;
    CpSexprToken token;
    CpKlibStatus status = cp_walk_next(&ahead, &token);
    if (status != CP_KLIB_OK) {
        return status;
    }
    *start = token.start;
    *length = token.len;
    return cp_walk_length(&m->reader, value);
}

static CpKlibStatus take_place(Mapper *m, unsigned end, CpMovePoint *at)
{
    CpMoveMap *map = m->map;
    if (map->spot_count >= (size_t)CP_MOVE_MAX_SPOTS) {
        return CP_KLIB_LIMIT;
    }
    CpMoveSpot *spot = &map->spots[map->spot_count];
    cp_zero_bytes(spot, sizeof *spot);
    spot->element = map->element_count - 1U;
    spot->end = end;
    CpKlibStatus status = take_length(m, &spot->x_start, &spot->x_length,
                                      &spot->at.x);
    if (status == CP_KLIB_OK) {
        status = take_length(m, &spot->y_start, &spot->y_length, &spot->at.y);
    }
    map->spot_count++;
    *at = spot->at;
    return status;
}

/* An angle that is not a multiple of 90 degrees is not in the documented
 * subset. */
static CpKlibStatus take_angle(Mapper *m, unsigned *angle)
{
    static const char *const words[] = {"0", "90", "180", "270"};
    CpSexprReader ahead = m->reader;
    CpSexprToken token;
    CpKlibStatus status = cp_walk_next(&ahead, &token);
    if (status != CP_KLIB_OK || token.kind == CP_SEXPR_TOKEN_CLOSE) {
        return status;
    }
    for (size_t i = 0U; i < sizeof words / sizeof words[0]; ++i) {
        if (cp_sexpr_token_is(&ahead, &token, words[i])) {
            *angle = (unsigned)i * 90U;
            m->reader = ahead;
            return CP_KLIB_OK;
        }
    }
    (void)cp_move_refuse(m->error, "unsupported_object", m->file,
        "A text or a label has an angle that is not a multiple of 90 degrees.");
    return CP_KLIB_MALFORMED;
}

/* Keep the place of the element itself. */
static void set_place(Mapper *m, size_t end, const CpMovePoint *at) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpMoveElement *e = &m->map->elements[m->map->element_count - 1U];
    e->at[end] = *at;
    e->places++;
}

/* An element without its place, or with two, cannot move. */
static bool one_place(const Mapper *m, const CpMoveElement *e)
{
    return (bool)(e->places == (e->kind == CP_MOVE_WIRE ? 2U : 1U)
                  || malformed(m));
}

/* Look of a text */

static CpKlibStatus take_yes(Mapper *m, bool *out)
{
    CpSexprToken token;
    CpKlibStatus status = cp_walk_next(&m->reader, &token);
    *out = (bool)(status == CP_KLIB_OK
                  && cp_sexpr_token_is(&m->reader, &token, "yes"));
    if (status == CP_KLIB_OK && token.kind != CP_SEXPR_TOKEN_ATOM) {
        return CP_KLIB_MALFORMED;
    }
    return status;
}

static void take_side(const Mapper *m, const CpSexprToken *token, Look *look)
{
    static const char *const words[] = {"left", "right", "top", "bottom"};
    size_t i = 0U;
    while (i < 4U && !cp_sexpr_token_is(&m->reader, token, words[i])) {
        i++;
    }
    if (i < 2U) {
        look->horizontal = i == 0U ? -1 : 1;
    } else if (i < 4U) {
        look->vertical = i == 2U ? -1 : 1;
    }
}

static CpKlibStatus take_justify(Mapper *m, Look *look)
{
    for (size_t i = 0U; i < 8U; ++i) {
        CpSexprReader ahead = m->reader;
        CpSexprToken token;
        CpKlibStatus status = cp_walk_next(&ahead, &token);
        if (status != CP_KLIB_OK || token.kind != CP_SEXPR_TOKEN_ATOM) {
            return status;
        }
        m->reader = ahead;
        take_side(m, &token, look);
    }
    return CP_KLIB_LIMIT;
}

static CpKlibStatus take_font(Mapper *m, Look *look)
{
    char word[CP_WALK_WORD_CAP];
    const unsigned depth = m->reader.depth;
    int64_t height = 0;
    int64_t width = 0;
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_STACK; ++i) {
        CpKlibStatus status = cp_walk_child(&m->reader, word);
        if (status == CP_KLIB_OK && cp_text_is(word, "size")) {
            status = cp_walk_point(&m->reader, &height, &width);
            look->size = height > width ? height : width;
        }
        status = leave(m, depth, status);
        if (status != CP_KLIB_OK) {
            return status == CP_KLIB_END ? CP_KLIB_OK : status;
        }
    }
    return CP_KLIB_LIMIT;
}

static CpKlibStatus take_effects(Mapper *m, Look *look)
{
    char word[CP_WALK_WORD_CAP];
    const unsigned depth = m->reader.depth;
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_STACK; ++i) {
        CpKlibStatus status = cp_walk_child(&m->reader, word);
        const unsigned inside = m->reader.depth;
        if (status == CP_KLIB_OK && cp_text_is(word, "font")) {
            status = take_font(m, look);
        } else if (status == CP_KLIB_OK && cp_text_is(word, "justify")) {
            status = take_justify(m, look);
        } else if (status == CP_KLIB_OK && cp_text_is(word, "hide")) {
            status = take_yes(m, &look->hidden);
        }
        if (status != CP_KLIB_OK || m->reader.depth >= inside) {
            status = leave(m, depth, status);
        }
        if (status != CP_KLIB_OK) {
            return status == CP_KLIB_END ? CP_KLIB_OK : status;
        }
    }
    return CP_KLIB_LIMIT;
}

static CpKlibStatus take_uuid(Mapper *m)
{
    CpMoveMap *map = m->map;
    CpMoveElement *e = &map->elements[map->element_count - 1U];
    return cp_walk_text(&m->reader, e->uuid, sizeof e->uuid);
}

/* One statement of a text, a label, a field or a mark. own is true when the
 * identifier is the one of the element. */
static CpKlibStatus take_look_item(Mapper *m, const char *word, bool own,
                                   Look *look)
{
    if (cp_text_is(word, "at")) {
        CpKlibStatus status = take_place(m, 0U, &look->at);
        if (own) {
            set_place(m, 0U, &look->at);
        }
        return status == CP_KLIB_OK ? take_angle(m, &look->angle) : status;
    }
    if (cp_text_is(word, "effects")) {
        return take_effects(m, look);
    }
    if (cp_text_is(word, "hide")) {
        return take_yes(m, &look->hidden);
    }
    if (cp_text_is(word, "show_name")) {
        return take_yes(m, &look->named);
    }
    return own && cp_text_is(word, "uuid") ? take_uuid(m) : CP_KLIB_OK;
}

/* Text */

/* Count the characters and lines of the text and add it, if it is visible. */
static CpKlibStatus add_text(Mapper *m, CpMoveTextKind kind,
                             const CpSexprReader *words, const Look *look)
{
    CpMoveMap *map = m->map;
    CpSexprReader reader = *words;
    CpKlibStatus status = cp_walk_text(&reader, map->text, sizeof map->text);
    if (status != CP_KLIB_OK || map->text[0] == '\0' || look->hidden) {
        return status == CP_KLIB_LIMIT && look->hidden ? CP_KLIB_OK : status;
    }
    if (map->text_count >= (size_t)CP_MOVE_MAX_TEXTS || look->size <= 0) {
        return look->size <= 0 ? CP_KLIB_MALFORMED : CP_KLIB_LIMIT;
    }
    CpMoveText *out = &map->texts[map->text_count];
    const CpMoveText text = {kind, map->element_count - 1U, 0U, 1U, look->at,
        look->angle, look->size, look->horizontal, look->vertical};
    *out = text;
    size_t line = 0U;
    for (size_t i = 0U; map->text[i] != '\0'; ++i) {
        const unsigned char byte = (unsigned char)map->text[i];
        out->lines += byte == (unsigned char)'\n' ? 1U : 0U;
        line = byte == (unsigned char)'\n' ? 0U
            : line + ((byte & 0xC0U) != 0x80U ? 1U : 0U);
        out->columns = line > out->columns ? line : out->columns;
    }
    map->text_count++;
    return CP_KLIB_OK;
}

static const Look plain_look = {{0, 0}, 0U, 1270000, 0, 0, false, false};

/* A field of a symbol, a child sheet or a label. */
static CpKlibStatus take_field(Mapper *m)
{
    char name[CP_NAME_CAP * 4];
    char word[CP_WALK_WORD_CAP];
    const unsigned depth = m->reader.depth;
    Look look = plain_look;
    CpKlibStatus status = cp_walk_text(&m->reader, name, sizeof name);
    const CpSexprReader words = m->reader;
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_STACK
                        && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(&m->reader, word);
        const unsigned inside = m->reader.depth;
        if (status == CP_KLIB_OK) {
            status = take_look_item(m, word, false, &look);
        }
        if (status == CP_KLIB_OK && m->reader.depth >= inside) {
            status = leave(m, depth, status);
        }
    }
    if (status != CP_KLIB_END) {
        return status == CP_KLIB_OK ? CP_KLIB_LIMIT : status;
    }
    const size_t before = m->map->text_count;
    status = add_text(m, cp_text_is(name, "Reference") ? CP_MOVE_REFERENCE
                                                       : CP_MOVE_FIELD,
                      &words, &look);
    if (status == CP_KLIB_OK && look.named && m->map->text_count > before) {
        m->map->texts[before].columns += cp_schem_columns(name) + 2U;
    }
    return status;
}

/* Elements */

static CpMoveElement *new_element(Mapper *m, CpMoveKind kind)
{
    CpMoveMap *map = m->map;
    if (map->element_count >= (size_t)CP_MOVE_MAX_ELEMENTS) {
        (void)full(m);
        return NULL;
    }
    CpMoveElement *e = &map->elements[map->element_count];
    cp_zero_bytes(e, sizeof *e);
    e->kind = kind;
    map->element_count++;
    return e;
}

/* The notes of a generated overview give the zones of its blocks. They would be
 * false after a move. The last text is still in the buffer. */
static bool movable_text(const Mapper *m, CpMoveKind kind)
{
    return (bool)(kind != CP_MOVE_TEXT
                  || !cp_text_is(m->map->text, cp_layout_overview_legend)
                  || cp_move_refuse(m->error, "generated_overview", m->file,
        "The sheet is a generated overview. Its notes give the zones of the blocks, and they would be false after a move. Change the plan and generate the sheet again."));
}

/* A label, a mark or a free text. words is before its text. */
static bool take_mark(Mapper *m, CpMoveKind kind, CpMoveTextKind text)
{
    char word[CP_WALK_WORD_CAP];
    const unsigned depth = m->reader.depth;
    const CpSexprReader words = m->reader;
    CpMoveElement *e = new_element(m, kind);
    if (e == NULL) {
        return false;
    }
    Look look = plain_look;
    CpKlibStatus status = CP_KLIB_OK;
    for (size_t i = 0U; i < (size_t)MAP_CHILDREN && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(&m->reader, word);
        const unsigned inside = m->reader.depth;
        if (status == CP_KLIB_OK) {
            status = cp_text_is(word, "property") ? take_field(m)
                : take_look_item(m, word, true, &look);
        }
        if (status == CP_KLIB_OK && m->reader.depth >= inside) {
            status = leave(m, depth, status);
        }
    }
    if (status != CP_KLIB_END) {
        return good(m, status == CP_KLIB_OK ? CP_KLIB_LIMIT : status);
    }
    if (!one_place(m, e)) {
        return false;
    }
    if (kind != CP_MOVE_TEXT) {
        e->order = m->map->point_count;
        m->map->point_count++;
    }
    if (kind == CP_MOVE_JUNCTION || kind == CP_MOVE_NO_CONNECT) {
        return true;
    }
    return (bool)(good(m, add_text(m, text, &words, &look))
                  && movable_text(m, kind));
}

static CpKlibStatus take_ends(Mapper *m)
{
    CpMovePoint at = {0, 0};
    char word[CP_WALK_WORD_CAP];
    const unsigned depth = m->reader.depth;
    CpKlibStatus status = CP_KLIB_OK;
    for (unsigned i = 0U; i < 2U && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(&m->reader, word);
        if (status == CP_KLIB_OK && !cp_text_is(word, "xy")) {
            return CP_KLIB_MALFORMED;
        }
        if (status == CP_KLIB_OK) {
            status = take_place(m, i, &at);
            set_place(m, i, &at);
        }
        status = leave(m, depth, status);
    }
    return status == CP_KLIB_END ? CP_KLIB_MALFORMED : status;
}

/* A statement of a symbol, a child sheet or a wire. */
static CpKlibStatus take_item(Mapper *m, const char *word, CpMoveElement *e)
{
    unsigned angle = 0U;
    if (cp_text_is(word, "uuid")) {
        return take_uuid(m);
    }
    if (e->kind == CP_MOVE_WIRE) {
        return cp_text_is(word, "pts") ? take_ends(m) : CP_KLIB_OK;
    }
    if (cp_text_is(word, "at")) {
        CpMovePoint at = {0, 0};
        CpKlibStatus status = take_place(m, 0U, &at);
        set_place(m, 0U, &at);
        return status == CP_KLIB_OK ? take_angle(m, &angle) : status;
    }
    if (cp_text_is(word, "property")) {
        return take_field(m);
    }
    if (e->kind == CP_MOVE_SHEET && cp_text_is(word, "size")) {
        return cp_walk_point(&m->reader, &e->size.x, &e->size.y);
    }
    return CP_KLIB_OK;
}

/* A pin of a child sheet. Its name is inside the frame. */
static CpKlibStatus take_sheet_pin(Mapper *m, CpMoveElement *e)
{
    char word[CP_WALK_WORD_CAP];
    const unsigned depth = m->reader.depth;
    CpKlibStatus status = CP_KLIB_OK;
    Look look = plain_look;
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_STACK
                        && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(&m->reader, word);
        if (status == CP_KLIB_OK && cp_text_is(word, "at")) {
            status = take_look_item(m, word, false, &look);
        }
        status = leave(m, depth, status);
    }
    e->point = e->point_count == 0U ? m->map->point_count : e->point;
    e->point_count++;
    m->map->point_count++;
    return status == CP_KLIB_END ? CP_KLIB_OK : status;
}

static bool take_element(Mapper *m, CpMoveKind kind, size_t *count)
{
    char word[CP_WALK_WORD_CAP];
    const unsigned depth = m->reader.depth;
    CpMoveElement *e = new_element(m, kind);
    if (e == NULL) {
        return false;
    }
    e->order = *count;
    (*count)++;
    CpKlibStatus status = CP_KLIB_OK;
    for (size_t i = 0U; i < (size_t)MAP_CHILDREN && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(&m->reader, word);
        const unsigned inside = m->reader.depth;
        if (status == CP_KLIB_OK) {
            status = kind == CP_MOVE_SHEET && cp_text_is(word, "pin")
                ? take_sheet_pin(m, e) : take_item(m, word, e);
        }
        if (status == CP_KLIB_OK && m->reader.depth >= inside) {
            status = leave(m, depth, status);
        }
    }
    if (status != CP_KLIB_END) {
        return good(m, status == CP_KLIB_OK ? CP_KLIB_LIMIT : status);
    }
    return one_place(m, e);
}

/* Sheet */

/* The area of the graphics of each unit of each definition. */
static bool take_definitions(Mapper *m)
{
    CpMoveMap *map = m->map;
    char word[CP_WALK_WORD_CAP];
    const unsigned depth = m->reader.depth;
    for (size_t i = 0U; i <= (size_t)CP_MOVE_MAX_DEFINITIONS; ++i) {
        CpSexprReader ahead = m->reader;
        CpSexprToken open;
        CpKlibStatus status = cp_walk_next(&ahead, &open);
        if (status != CP_KLIB_OK) {
            return good(m, status);
        }
        status = cp_walk_child(&m->reader, word);
        if (status == CP_KLIB_END) {
            return true;
        }
        status = leave(m, depth, status);
        if (status != CP_KLIB_OK) {
            return good(m, status);
        }
        if (map->definition_count >= (size_t)CP_MOVE_MAX_DEFINITIONS) {
            return full(m);
        }
        if (!cp_symbol_bodies(&m->reader.text[open.start],
                              m->reader.pos - open.start, &map->part)) {
            return malformed(m);
        }
        CpMoveBodies *out = &map->bodies[map->definition_count];
        for (size_t k = 0U; k <= (size_t)CP_CIRCUIT_MAX_UNITS; ++k) {
            out->units[k] = map->part.bodies[k];
        }
        map->definition_count++;
    }
    return full(m);
}

/* Only a paper name. A portrait page and a page with its own size have more
 * words. */
static bool take_paper(Mapper *m)
{
    CpSexprToken token;
    char name[CP_NAME_CAP];
    if (!good(m, cp_walk_text(&m->reader, name, sizeof name))
        || !good(m, cp_walk_next(&m->reader, &token))) {
        return false;
    }
    if (token.kind != CP_SEXPR_TOKEN_CLOSE
        || !cp_copy(m->map->paper, sizeof m->map->paper, name)) {
        return cp_move_refuse(m->error, "unsupported_paper", name,
            "The page must be A4, A3, A2, A1 or A0 in landscape.");
    }
    return true;
}

typedef struct {
    const char *word;
    CpMoveKind kind;
    CpMoveTextKind text;
} MarkWord;

static bool no_place(const char *word)
{
    static const char *const words[] = {"version", "generator",
        "generator_version", "uuid", "title_block", "sheet_instances",
        "embedded_fonts"};
    for (size_t i = 0U; i < sizeof words / sizeof words[0]; ++i) {
        if (cp_text_is(word, words[i])) {
            return true;
        }
    }
    return false;
}

static bool take_child(Mapper *m, const char *word)
{
    static const MarkWord marks[] = {
        {"label", CP_MOVE_LABEL, CP_MOVE_NET_LABEL},
        {"hierarchical_label", CP_MOVE_LABEL, CP_MOVE_PORT},
        {"global_label", CP_MOVE_LABEL, CP_MOVE_GLOBAL},
        {"junction", CP_MOVE_JUNCTION, CP_MOVE_FIELD},
        {"no_connect", CP_MOVE_NO_CONNECT, CP_MOVE_FIELD},
        {"text", CP_MOVE_TEXT, CP_MOVE_NOTE}};
    CpMoveMap *map = m->map;
    for (size_t i = 0U; i < sizeof marks / sizeof marks[0]; ++i) {
        if (cp_text_is(word, marks[i].word)) {
            return take_mark(m, marks[i].kind, marks[i].text);
        }
    }
    if (cp_text_is(word, "symbol")) {
        return take_element(m, CP_MOVE_SYMBOL, &map->symbol_count);
    }
    if (cp_text_is(word, "sheet")) {
        return take_element(m, CP_MOVE_SHEET, &map->sheet_count);
    }
    if (cp_text_is(word, "wire")) {
        return take_element(m, CP_MOVE_WIRE, &map->wire_count);
    }
    if (cp_text_is(word, "lib_symbols")) {
        return take_definitions(m);
    }
    if (cp_text_is(word, "paper")) {
        return take_paper(m);
    }
    return (bool)(no_place(word)
        ? good(m, cp_walk_skip(&m->reader, 2U))
        : cp_move_refuse(m->error, "unsupported_object", word,
              "The sheet has an element that a layout change does not support."));
}

bool cp_move_map_read(CpMoveMap *map, const char *text, size_t length,
                      const char *file, CpSchemError *error)
{
    if (map == NULL || text == NULL || file == NULL || error == NULL) {
        return false;
    }
    map->element_count = 0U;
    map->spot_count = 0U;
    map->text_count = 0U;
    map->definition_count = 0U;
    map->symbol_count = 0U;
    map->sheet_count = 0U;
    map->wire_count = 0U;
    map->point_count = 0U;
    map->paper[0] = '\0';
    Mapper m;
    cp_zero_bytes(&m, sizeof m);
    m.map = map;
    m.file = file;
    m.error = error;
    if (!good(&m, cp_walk_open(&m.reader, text, length, "kicad_sch"))) {
        return false;
    }
    for (size_t i = 0U; i < (size_t)MAP_ELEMENTS; ++i) {
        char word[CP_WALK_WORD_CAP];
        CpKlibStatus status = cp_walk_child(&m.reader, word);
        if (status == CP_KLIB_END) {
            return good(&m, cp_walk_close(&m.reader));
        }
        if (!good(&m, status) || !take_child(&m, word)) {
            return false;
        }
    }
    return malformed(&m);
}
