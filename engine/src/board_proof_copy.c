#include <string.h>
#include "board_drc.h"
#include "board_lex.h"
#include "board_number.h"
#include "board_proof_copy.h"
#include "board_rules.h"
#include "board_workspace.h"
#include "text.h"

enum {
    /* A clearance of a pad is the fourth level. */
    LEVELS = 5
};

typedef enum {
    NODE_OTHER = 0,
    NODE_BOARD,
    NODE_FOOTPRINT,
    NODE_PAD,
    NODE_ZONE,
    NODE_FILL,
    NODE_CLEARANCE,
    NODE_NET,
    NODE_UUID,
    NODE_LAYER,
    NODE_POINTS,
    NODE_LAYERS,
    NODE_VIA,
    NODE_PADSTACK,
    NODE_DRILL,
    NODE_SIZE,
    NODE_OFFSET,
    NODE_TEXT_BOX,
    NODE_TEXT,
    NODE_KEEPOUT,
    NODE_MASK_EXPANSION,
    NODE_MASK_WEB,
    NODE_FOOTPRINTS,
    NODE_VIAS,
    NODE_PADS,
    NODE_CHAMFER,
    NODE_NO_RINGS,
    NODE_END_RINGS
} Node;

typedef struct {
    size_t start;
    size_t len;
} Span;

/* A walk over the lists of a board. Each step ends a list. */
typedef struct {
    CpBoardLexer lexer;
    CpBoardToken token;
    size_t depth;
    Node nodes[LEVELS];
    size_t starts[LEVELS];
    /* The list that ended. level 1 is the board. */
    size_t level;
    Node node;
    Node parent;
    Span span;
} Walk;

static bool span_is(const char *text, Span span, const char *word)
{
    const size_t len = strlen(word);
    return (bool)(span.len == len && memcmp(text + span.start, word, len) == 0);
}

static Node find_node(const char *text, Span name)
{
    static const struct {
        const char *name;
        Node node;
    } names[] = {{"kicad_pcb", NODE_BOARD}, {"footprint", NODE_FOOTPRINT},
                 {"pad", NODE_PAD}, {"zone", NODE_ZONE},
                 {"filled_polygon", NODE_FILL}, {"clearance", NODE_CLEARANCE},
                 {"net", NODE_NET}, {"uuid", NODE_UUID}, {"layer", NODE_LAYER},
                 {"pts", NODE_POINTS}, {"layers", NODE_LAYERS},
                 {"via", NODE_VIA}, {"padstack", NODE_PADSTACK},
                 {"drill", NODE_DRILL}, {"size", NODE_SIZE},
                 {"offset", NODE_OFFSET}, {"gr_text_box", NODE_TEXT_BOX},
                 {"fp_text_box", NODE_TEXT_BOX}, {"fp_text", NODE_TEXT},
                 {"property", NODE_TEXT}, {"keepout", NODE_KEEPOUT},
                 {"footprints", NODE_FOOTPRINTS}, {"vias", NODE_VIAS},
                 {"pads", NODE_PADS}, {"chamfer", NODE_CHAMFER},
                 {"remove_unused_layers", NODE_NO_RINGS},
                 {"keep_end_layers", NODE_END_RINGS},
                 {"pad_to_mask_clearance", NODE_MASK_EXPANSION},
                 {"solder_mask_margin", NODE_MASK_EXPANSION},
                 {"solder_mask_min_width", NODE_MASK_WEB}};
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        if (span_is(text, name, names[i].name)) {
            return names[i].node;
        }
    }
    return NODE_OTHER;
}

static void open_list(Walk *w)
{
    const size_t start = w->token.start;
    if (w->depth < (size_t)LEVELS) {
        CpBoardLexer ahead = w->lexer;
        CpBoardToken name;
        cp_board_lex_next(&ahead, &name);
        const Span span = {name.start, name.kind == CP_BOARD_SYMBOL ? name.len : 0U};
        w->nodes[w->depth] = find_node(w->lexer.text, span);
        w->starts[w->depth] = start;
    }
    w->depth++;
}

/* Return true if the walk keeps the start of the list that ends. */
static bool close_list(Walk *w)
{
    w->depth--;
    if (w->depth >= (size_t)LEVELS) {
        return false;
    }
    w->level = w->depth + 1U;
    w->node = w->nodes[w->depth];
    w->parent = w->depth == 0U ? NODE_OTHER : w->nodes[w->depth - 1U];
    w->span.start = w->starts[w->depth];
    w->span.len = w->token.start + 1U - w->span.start;
    return true;
}

/* Return false at the end of the text and after an error. */
static bool next_list(Walk *w)
{
    for (size_t i = 0U; i <= w->lexer.len; ++i) {
        cp_board_lex_next(&w->lexer, &w->token);
        if (w->token.kind == CP_BOARD_END || w->token.kind == CP_BOARD_BAD
            || (w->token.kind == CP_BOARD_CLOSE && w->depth == 0U)) {
            return false;
        }
        if (w->token.kind == CP_BOARD_OPEN) {
            open_list(w);
        } else if (w->token.kind == CP_BOARD_CLOSE && close_list(w)) {
            return true;
        }
    }
    return false;
}

static void begin_walk(Walk *w, const char *text, size_t len)
{
    static const Walk none = {0};
    *w = none;
    cp_board_lex_init(&w->lexer, text, len);
}

/* The walk must end at the end of the text, after one complete board. */
static bool complete(const Walk *w, bool board, CpError *error)
{
    if (w->token.kind == CP_BOARD_END && w->depth == 0U && board) {
        return true;
    }
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "invalid_board",
        "The board text is not one complete KiCad board.",
        "Open and save the board in KiCad.");
    return false;
}

static bool is_board(const Walk *w)
{
    return (bool)(w->level == 1U && w->node == NODE_BOARD);
}

static bool is_override(const Walk *w)
{
    return (bool)(w->node == NODE_CLEARANCE
                  && ((w->level == 3U && w->parent == NODE_FOOTPRINT)
                      || (w->level == 4U && w->parent == NODE_PAD
                          && w->nodes[1] == NODE_FOOTPRINT)));
}

bool cp_proof_names_free(const char *text, size_t len, CpError *error)
{
    /* The last two digits of the UUID are different for the texts of the
     * canary. */
    if (!cp_rules_text_has(text, len, CP_DRC_CANARY_NAME,
                           sizeof CP_DRC_CANARY_NAME - 1U)
        && !cp_rules_text_has(text, len, CP_DRC_CANARY_UUID,
                              sizeof CP_DRC_CANARY_UUID - 3U)) {
        return true;
    }
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "canary_name_used",
        "The board or its rules use the name \"" CP_DRC_CANARY_NAME
        "\" or the UUID of the test footprint.",
        "Remove this object. Possibly the file is a test copy of Copperline.");
    return false;
}

static bool names_copper(const Walk *w)
{
    return cp_rules_text_has(w->lexer.text + w->span.start, w->span.len, ".cu", 3U);
}

/* A pad can have only solder paste or solder mask. Its layers list ends before
 * the pad. */
static bool has_copper(const Walk *w)
{
    return (bool)(w->node == NODE_LAYERS && w->level == 4U
                  && w->parent == NODE_PAD && w->nodes[1] == NODE_FOOTPRINT
                  && names_copper(w));
}

/* True if this token of the list that ended is the word. The opening bracket is
 * the first token. */
static bool token_is(const Walk *w, size_t number, const char *word)
{
    CpBoardLexer lexer;
    CpBoardToken token = {0};
    cp_board_lex_init(&lexer, w->lexer.text + w->span.start, w->span.len);
    for (size_t i = 0U; i < number; ++i) {
        cp_board_lex_next(&lexer, &token);
    }
    const Span span = {w->span.start + token.start, token.len};
    return span_is(w->lexer.text, span, word);
}

/* The two values of a list such as (size 1 2). One value counts for the two. */
typedef struct {
    int32_t x;
    int32_t y;
} Pair;

static Pair read_pair(const Walk *w)
{
    CpBoardLexer lexer;
    CpBoardToken token = {0};
    int32_t values[2] = {0, 0};
    size_t count = 0U;
    const char *text = w->lexer.text + w->span.start;
    cp_board_lex_init(&lexer, text, w->span.len);
    /* The bracket, the name and the word "oval" can be before the values. */
    for (size_t i = 0U; i < 5U && count < 2U; ++i) {
        cp_board_lex_next(&lexer, &token);
        if (token.kind == CP_BOARD_CLOSE || (i > 0U && token.kind == CP_BOARD_OPEN)) {
            break;
        }
        if (token.kind == CP_BOARD_NUMBER
            && cp_board_length_nm(text + token.start, token.len, &values[count])) {
            count++;
        }
    }
    const Pair pair = {values[0], count == 1U ? values[0] : values[1]};
    return pair;
}

/* What the lists inside a pad, a via, a footprint or a filled area say. They end
 * before it. */
typedef struct {
    bool copper;
    bool stack;
    bool slot;
    bool courtyard;
    bool no_copper;
    bool sized;
    bool chamfer;
    bool no_rings;
    bool end_rings;
    bool no_front;
    Pair size;
    Pair drill;
    Pair offset;
} Parts;

/* A via can have another size on each layer. The smallest one counts. */
static void read_size(const Walk *w, Parts *parts)
{
    const Pair size = read_pair(w);
    if (!parts->sized || size.x < parts->size.x) {
        parts->size.x = size.x;
    }
    if (!parts->sized || size.y < parts->size.y) {
        parts->size.y = size.y;
    }
    parts->sized = true;
}

static void read_hole_part(const Walk *w, Parts *parts)
{
    const bool direct = (bool)(w->parent == NODE_PAD || w->parent == NODE_VIA);
    const bool layer = (bool)(w->level == 5U && w->parent == NODE_LAYER
                              && w->nodes[1] == NODE_VIA);
    if (w->node == NODE_SIZE && (direct || layer)) {
        read_size(w, parts);
    } else if (w->node == NODE_DRILL && direct) {
        parts->drill = read_pair(w);
    } else if (w->parent == NODE_DRILL && w->node == NODE_OFFSET) {
        parts->offset = read_pair(w);
    } else if (direct && w->node == NODE_CHAMFER) {
        parts->chamfer = true;
    } else if (direct && w->node == NODE_NO_RINGS) {
        parts->no_rings = (bool)!token_is(w, 3U, "no");
    } else if (direct && w->node == NODE_END_RINGS) {
        parts->end_rings = (bool)!token_is(w, 3U, "no");
    } else if (w->parent == NODE_VIA && w->node == NODE_LAYERS) {
        parts->no_front = (bool)!token_is(w, 3U, "\"F.Cu\"");
    } else {
        /* Not in a pad or a via. */
    }
}

static bool is_wider(int32_t size, int32_t drill, int32_t offset) // NOLINT(bugprone-easily-swappable-parameters)
{
    const int64_t shift = offset < 0 ? -(int64_t)offset : (int64_t)offset;
    return (bool)((int64_t)drill + 2 * shift > (int64_t)size);
}

static void forget_hole(Parts *parts)
{
    static const Pair none = {0, 0};
    parts->sized = false;
    parts->chamfer = false;
    parts->no_rings = false;
    parts->end_rings = false;
    parts->no_front = false;
    parts->size = none;
    parts->drill = none;
    parts->offset = none;
}

/* A chamfer or a trapezoid has less copper than its size says. */
static bool has_cut_corners(const Walk *w, const Parts *parts)
{
    return (bool)(w->node == NODE_PAD && (parts->chamfer || token_is(w, 5U, "trapezoid")));
}

/* Count a pad or a via with a hole that is not in its copper, and one without
 * a ring on the front. Then forget its values. */
static void count_hole(const Walk *w, Parts *parts, CpProofCopyFacts *facts)
{
    const bool pad = (bool)(w->node == NODE_PAD && w->level == 3U
                            && token_is(w, 4U, "thru_hole"));
    if (pad || (w->node == NODE_VIA && w->level == 2U)) {
        facts->open_holes += is_wider(parts->size.x, parts->drill.x, parts->offset.x)
            || is_wider(parts->size.y, parts->drill.y, parts->offset.y)
            || has_cut_corners(w, parts) ? 1U : 0U;
        facts->hidden_rings += parts->no_front
            || (parts->no_rings && !parts->end_rings) ? 1U : 0U;
    }
    if (w->node == NODE_PAD || w->node == NODE_VIA) {
        forget_hole(parts);
    } else {
        read_hole_part(w, parts);
    }
}

/* Count the filled areas on copper. A zone can also be on another layer. */
static void count_fill(const Walk *w, Parts *parts, CpProofCopyFacts *facts)
{
    if (w->node == NODE_FILL && w->parent == NODE_ZONE) {
        if (!parts->no_copper) {
            facts->fills += w->level == 3U ? 1U : 0U;
            facts->other_fills += w->level == 3U ? 0U : 1U;
        }
        parts->no_copper = false;
    } else if (w->node == NODE_LAYER && w->parent == NODE_FILL) {
        parts->no_copper = (bool)!names_copper(w);
    } else {
        /* Not in a filled area. */
    }
}

static void read_pad_part(const Walk *w, Parts *parts)
{
    const bool part = (bool)(w->level == 4U && w->parent == NODE_PAD);
    parts->copper = (bool)(parts->copper || has_copper(w));
    parts->stack = (bool)(parts->stack || (part && w->node == NODE_PADSTACK));
    parts->slot = (bool)(parts->slot
        || (part && w->node == NODE_DRILL && token_is(w, 3U, "oval")));
}

/* Count a pad: (pad "" np_thru_hole ...) has a hole without copper. */
static void count_pad(const Walk *w, Parts *parts, CpProofCopyFacts *facts)
{
    if (w->node != NODE_PAD || w->level != 3U || w->parent != NODE_FOOTPRINT) {
        read_pad_part(w, parts);
        return;
    }
    const bool plain = token_is(w, 4U, "np_thru_hole");
    const bool plated = token_is(w, 4U, "thru_hole");
    facts->plain_holes += plain ? 1U : 0U;
    facts->loose_holes += plain && !parts->copper ? 1U : 0U;
    facts->copper_pads += parts->copper && !plain ? 1U : 0U;
    facts->plated_holes += plated ? 1U : 0U;
    facts->pad_stacks += plated && parts->stack ? 1U : 0U;
    facts->slots += (plain || plated) && parts->slot ? 1U : 0U;
    parts->copper = false;
    parts->stack = false;
    parts->slot = false;
}

enum {
    /* The number of B.Cu. It is larger than that of each inner layer. */
    LAST_LAYER = 1000
};

/* The place of a copper layer in the board: 0 for "F.Cu", 1 for "In1.Cu". */
static unsigned layer_place(const Walk *w, size_t token_number)
{
    CpBoardLexer lexer;
    CpBoardToken token = {0};
    unsigned place = 0U;
    cp_board_lex_init(&lexer, w->lexer.text + w->span.start, w->span.len);
    for (size_t i = 0U; i < token_number; ++i) {
        cp_board_lex_next(&lexer, &token);
    }
    const char *name = w->lexer.text + w->span.start + token.start;
    if (token.len < 3U || name[1] == 'F') {
        return 0U;
    }
    if (name[1] != 'I') {
        return (unsigned)LAST_LAYER;
    }
    for (size_t i = 3U; i < token.len && i < 6U && name[i] >= '0' && name[i] <= '9'; ++i) {
        place = place * 10U + (unsigned)(name[i] - '0');
    }
    return place;
}

/* The span of all vias: the lowest first layer and the highest last layer. If
 * the first is below the last, two vias have no common layer. */
typedef struct {
    unsigned first;
    unsigned last;
} Vias;

/* (via micro ... (layers "F.Cu" "In1.Cu")) */
static void count_via(const Walk *w, Vias *vias, CpProofCopyFacts *facts)
{
    if (w->node == NODE_VIA && w->level == 2U) {
        const bool micro = token_is(w, 3U, "micro");
        facts->microvias += micro ? 1U : 0U;
        facts->partial_vias += micro || token_is(w, 3U, "blind")
            || token_is(w, 3U, "buried") ? 1U : 0U;
    } else if (w->node == NODE_LAYERS && w->parent == NODE_VIA) {
        const unsigned first = layer_place(w, 3U);
        const unsigned last = layer_place(w, 4U);
        vias->first = first > vias->first ? first : vias->first;
        vias->last = last < vias->last ? last : vias->last;
        facts->apart_vias = (bool)(vias->last < vias->first);
    } else {
        /* Not a via. */
    }
}

/* Count the footprints without a graphic on a courtyard layer, but not the test
 * footprint. */
static void count_courtyard(const Walk *w, Parts *parts, CpProofCopyFacts *facts)
{
    if (w->node == NODE_FOOTPRINT && w->level == 2U) {
        facts->no_courtyard += parts->courtyard
            || token_is(w, 3U, "\"" CP_DRC_CANARY_NAME "\"") ? 0U : 1U;
        parts->courtyard = false;
    } else if (w->node == NODE_LAYER && w->level == 4U && w->nodes[1] == NODE_FOOTPRINT
               && w->parent != NODE_TEXT && w->parent != NODE_TEXT_BOX) {
        parts->courtyard = (bool)(parts->courtyard
            || cp_rules_text_has(w->lexer.text + w->span.start, w->span.len, ".crtyd", 6U));
    }
}

/* The layer of a text box on copper. */
static bool is_text_box(const Walk *w)
{
    return (bool)(w->node == NODE_LAYER && w->parent == NODE_TEXT_BOX
                  && names_copper(w));
}

/* (solder_mask_margin 0.05) and (solder_mask_min_width 0.1) */
static void read_mask(const Walk *w, CpProofCopyFacts *facts)
{
    CpBoardLexer lexer;
    CpBoardToken token = {0};
    int32_t value = 0;
    if (w->node != NODE_MASK_EXPANSION && w->node != NODE_MASK_WEB) {
        return;
    }
    cp_board_lex_init(&lexer, w->lexer.text + w->span.start, w->span.len);
    for (size_t i = 0U; i < 3U; ++i) {
        cp_board_lex_next(&lexer, &token);
    }
    if (token.kind != CP_BOARD_NUMBER
        || !cp_board_length_nm(w->lexer.text + w->span.start + token.start, token.len, &value)
        || value <= 0) {
        return;
    }
    if (w->node == NODE_MASK_WEB) {
        facts->mask_web = value;
    } else if (facts->mask_expansion == 0 || value < facts->mask_expansion) {
        facts->mask_expansion = value;
    }
}

/* (keepout ... (vias not_allowed) (pads not_allowed) (footprints not_allowed)) */
static void count_area(const Walk *w, CpProofCopyFacts *facts)
{
    if (w->parent == NODE_KEEPOUT && token_is(w, 3U, "not_allowed")) {
        facts->part_areas += w->node == NODE_FOOTPRINTS ? 1U : 0U;
        facts->via_areas += w->node == NODE_VIAS ? 1U : 0U;
        facts->pad_areas += w->node == NODE_PADS ? 1U : 0U;
    }
}

/* The number of bytes of this word at the start of the text, or 0. */
static size_t starts_with(const char *text, size_t len, const char *word) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t at = 0U;
    while (at < len && word[at] != '\0' && text[at] == word[at]) {
        at++;
    }
    return word[at] == '\0' ? at : 0U;
}

/* True if the text starts with one of these words. */
static bool starts_with_one(const char *text, size_t len, const char *const *words,
                            size_t count)
{
    bool found = false;
    for (size_t i = 0U; i < count; ++i) {
        found = (bool)(found || starts_with(text, len, words[i]) > 0U);
    }
    return found;
}

bool cp_proof_place_text(const char *text, size_t len)
{
    static const char *const names[] = {"VCS", "FILEPATH", "CURRENT_TIME",
        "{VARIANT}", ":VARIANT}", "{VARIANT_DESC}", ":VARIANT_DESC}"};
    /* "vcs" starts the name of a function, for example "vcsidentifier". */
    static const char *const functions[] = {"vcs", "now", "random"};
    /* After the start of "@{...}". */
    bool expression = false;
    bool name = false;
    /* In the brackets of "${NAME}". */
    bool open = false;
    for (size_t i = 0U; i < len; ++i) {
        const bool variable = starts_with(&text[i], len - i, "${") > 0U;
        expression = (bool)(expression
                            || starts_with(&text[i], len - i, "@{") > 0U);
        if (open && (text[i] == '$' || text[i] == '@' || text[i] == '"')) {
            return true;
        }
        open = (bool)((open || variable) && text[i] != '}');
        name = (bool)(name
            || ((open || expression)
                && starts_with_one(&text[i], len - i, names, sizeof names / sizeof names[0]))
            || (expression
                && starts_with_one(&text[i], len - i, functions,
                                   sizeof functions / sizeof functions[0])));
    }
    return name;
}

/* The text ends with this word before the place. */
static bool ends_with(const char *text, size_t end, const char *word)
{
    const size_t len = strlen(word);
    return (bool)(end >= len && starts_with(&text[end - len], len, word) > 0U);
}

bool cp_proof_is_text(const char *text, size_t start)
{
    static const char *const words[] = {"(model \"", "(outputdirectory \"",
                                        "(group \""};
    bool found = false;
    for (size_t i = 0U; i < sizeof words / sizeof words[0]; ++i) {
        found = (bool)(found || ends_with(text, start, words[i]));
    }
    return (bool)!found;
}

/* Look at each text in quotes. */
static size_t count_place_texts(const char *text, size_t len)
{
    size_t count = 0U;
    size_t start = 0U;
    bool inside = false;
    for (size_t i = 0U; i < len; ++i) {
        if (inside && text[i] == '\\') {
            i++;
        } else if (text[i] == '"') {
            count += inside && cp_proof_is_text(text, start)
                && cp_proof_place_text(&text[start], i - start) ? 1U : 0U;
            inside = (bool)!inside;
            start = i + 1U;
        }
    }
    return count;
}

/* These layers are for documents. KiCad has no check of its own for them. */
static bool is_document_layer(const char *text, size_t len)
{
    static const char *const names[] = {"F.Fab\"", "B.Fab\"", "Cmts.User\"",
        "Dwgs.User\"", "Eco1.User\"", "Eco2.User\"", "User."};
    return starts_with_one(text, len, names, sizeof names / sizeof names[0]);
}

/* A field of a footprint, or a variable that shows one. */
typedef enum {
    FIELD_NONE = 0,
    /* The reference, or the text "${REFERENCE}". */
    FIELD_REFERENCE,
    FIELD_OTHER,
    FIELD_COUNT
} Field;

typedef struct {
    /* A visible object on a layer with checks. */
    bool checked;
    /* In a dimension, before its text. */
    bool dimension;
    /* The text of the dimension has the unit of the user. */
    bool unit;
    /* The field of the footprint, and the variable in the text. */
    Field field;
    Field variable;
    /* The next name is that of a field with another value in a variant. */
    bool change;
    /* The footprint has a visible field of this type on a layer with checks. */
    bool visible[FIELD_COUNT];
    /* A design variant gives such a field of a footprint another value. */
    bool variant[FIELD_COUNT];
    /* Visible texts with such a variable on layers with checks. */
    size_t variables[FIELD_COUNT];
} Shown;

/* KiCad calculates the text of a dimension with the decimal separator of the
 * user, and with the unit of the user if the dimension has no fixed unit. A value
 * that the user wrote is before the text, and only its unit can be different. A
 * center mark has no text. */
static void count_dimension(const char *text, size_t len, Shown *shown,
                            CpProofCopyFacts *facts)
{
    if (starts_with(text, len, "(dimension") > 0U) {
        shown->dimension = true;
        shown->unit = false;
    } else if (starts_with(text, len, "(type center)") > 0U) {
        shown->dimension = false;
    } else if (starts_with(text, len, "(units 3)") > 0U) {
        shown->unit = true;
    } else if (starts_with(text, len, "(units_format 0)") > 0U) {
        shown->unit = false;
    } else if (starts_with(text, len, "(override_value ") > 0U) {
        shown->dimension = (bool)(shown->dimension && shown->unit);
    } else if (starts_with(text, len, "(gr_text ") > 0U) {
        facts->place_texts += shown->dimension && shown->checked ? 1U : 0U;
        shown->dimension = false;
    } else {
        /* Not a part of a dimension. */
    }
}

/* Start of a text or a field. */
static bool starts_text(const char *text, size_t len)
{
    static const char *const words[] = {"(property ", "(gr_", "(fp_", "(table_cell ",
                                        "(barcode"};
    return starts_with_one(text, len, words, sizeof words / sizeof words[0]);
}

/* Count a footprint one time only. */
static void count_change(Field field, Shown *shown, CpProofCopyFacts *facts)
{
    shown->change = false;
    shown->variant[field] = true;
    if (shown->visible[field]) {
        facts->variant_texts += 1U;
        shown->visible[FIELD_REFERENCE] = false;
        shown->visible[FIELD_OTHER] = false;
    }
}

/* The end of the data of a text that this file uses. */
static void end_text(Shown *shown)
{
    if (shown->checked) {
        shown->variables[shown->variable] += 1U;
        shown->visible[shown->field] = true;
    }
    shown->variable = FIELD_NONE;
    shown->field = FIELD_NONE;
}

/* KiCad examines the default variant of the board only. A variant can give a
 * field of a footprint another value. A text such as "${R2:VALUE}" then has
 * another value too. KiCad writes the variants of a footprint after its fields,
 * and the font of a text or the height of the text of a barcode after its layer. */
static void count_variant(const char *text, size_t len, Shown *shown,
                          CpProofCopyFacts *facts)
{
    if (starts_text(text, len)) {
        shown->variable = FIELD_NONE;
        shown->field = starts_with(text, len, "(property ") == 0U ? FIELD_NONE
            : starts_with(text, len, "(property \"Reference\"") > 0U ? FIELD_REFERENCE
            : FIELD_OTHER;
    } else if (starts_with(text, len, "(footprint ") > 0U) {
        shown->visible[FIELD_REFERENCE] = false;
        shown->visible[FIELD_OTHER] = false;
    } else if (starts_with(text, len, "(effects") > 0U
               || starts_with(text, len, "(text_height ") > 0U) {
        end_text(shown);
    } else if (starts_with(text, len, "(field") > 0U) {
        shown->change = true;
    } else if (shown->change && starts_with(text, len, "(name ") > 0U) {
        count_change(starts_with(text, len, "(name \"Reference\"") > 0U
                     ? FIELD_REFERENCE : FIELD_OTHER, shown, facts);
    } else {
        /* Not a text and not a variant. */
    }
}

/* A character in quotes. A variable that is not "${REFERENCE}" can show each
 * field of a footprint. */
static Field variable_field(const char *text, size_t len)
{
    if (starts_with(text, len, "${REFERENCE}") > 0U) {
        return FIELD_REFERENCE;
    }
    return starts_with(text, len, "${") > 0U || starts_with(text, len, "@{") > 0U
        ? FIELD_OTHER : FIELD_NONE;
}

static void count_variable(const char *text, size_t len, Shown *shown)
{
    const Field field = variable_field(text, len);
    shown->variable = field > shown->variable ? field : shown->variable;
}

/* Look at the start of a list. KiCad writes the layer of a text and "(hide yes)"
 * before its font. The font of KiCad has no name on the board. */
static void count_shown(const char *text, size_t len, Shown *shown,
                        CpProofCopyFacts *facts)
{
    const size_t layer = starts_with(text, len, "(layer \"");
    count_variant(text, len, shown, facts);
    if (layer > 0U) {
        shown->checked = (bool)!is_document_layer(&text[layer], len - layer);
    } else if (starts_with(text, len, "(hide yes)") > 0U) {
        shown->checked = false;
    } else if (starts_with(text, len, "(face \"") > 0U) {
        facts->font_texts += shown->checked ? 1U : 0U;
    } else {
        count_dimension(text, len, shown, facts);
    }
}

/* Count the texts whose shape or value is different on another computer or in a
 * design variant. */
static void count_shown_texts(const char *text, size_t len, CpProofCopyFacts *facts)
{
    static const Shown nothing = {0};
    Shown shown = nothing;
    bool inside = false;
    for (size_t i = 0U; i < len; ++i) {
        if (inside && text[i] == '\\') {
            i++;
        } else if (text[i] == '"') {
            inside = (bool)!inside;
        } else if (!inside && text[i] == '(') {
            count_shown(&text[i], len - i, &shown, facts);
        } else if (inside) {
            count_variable(&text[i], len - i, &shown);
        } else {
            /* A character that is not the start of a list. */
        }
    }
    facts->variant_texts += shown.variant[FIELD_REFERENCE]
        ? shown.variables[FIELD_REFERENCE] : 0U;
    facts->variant_texts += shown.variant[FIELD_REFERENCE] || shown.variant[FIELD_OTHER]
        ? shown.variables[FIELD_OTHER] : 0U;
}

bool cp_proof_scan(const char *text, size_t len, CpProofCopyFacts *facts,
                   CpError *error)
{
    Walk w;
    bool board = false;
    static const CpProofCopyFacts none = {0};
    static const Parts no_parts = {0};
    Parts parts = no_parts;
    Vias vias = {0U, (unsigned)LAST_LAYER};
    cp_error_clear(error);
    *facts = none;
    begin_walk(&w, text, len);
    while (next_list(&w)) {
        board = (bool)(board || is_board(&w));
        facts->overrides += is_override(&w) ? 1U : 0U;
        count_pad(&w, &parts, facts);
        count_courtyard(&w, &parts, facts);
        read_mask(&w, facts);
        count_area(&w, facts);
        facts->text_boxes += is_text_box(&w) ? 1U : 0U;
        count_via(&w, &vias, facts);
        count_hole(&w, &parts, facts);
        count_fill(&w, &parts, facts);
    }
    facts->place_texts = count_place_texts(text, len);
    count_shown_texts(text, len, facts);
    return complete(&w, board, error);
}

/* Canary */

static void put_property(CpSink *sink, const char *name, const char *value,
                         const char *digit)
{
    cp_sink_text(sink, "\t\t(property \"");
    cp_sink_text(sink, name);
    cp_sink_text(sink, "\" \"");
    cp_sink_text(sink, value);
    cp_sink_text(sink, "\" (at 0 0) (layer \"F.Cu\") (hide yes) (uuid \"");
    cp_sink_bytes(sink, CP_DRC_CANARY_UUID, sizeof CP_DRC_CANARY_UUID - 2U);
    cp_sink_text(sink, digit);
    cp_sink_text(sink,
        "\") (effects (font (size 1 1) (thickness 0.15))))\n");
}

/* The footprint has no pad and no shape. KiCad names the objects of a finding
 * for these two texts only, so the footprint has no others. A finding with a name
 * of the canary is not in the result. */
static void put_canary(CpSink *sink)
{
    cp_sink_text(sink, "\n\t(footprint \"" CP_DRC_CANARY_NAME
        "\" (layer \"F.Cu\") (uuid \"" CP_DRC_CANARY_UUID "\") (at 0 0)\n");
    put_property(sink, "Reference", CP_DRC_CANARY_NAME, "a");
    put_property(sink, "Value", "", "b");
    cp_sink_text(sink, "\t)\n");
}

bool cp_proof_copy_canary(const char *text, size_t len, CpSink *sink,
                          CpError *error)
{
    Walk w;
    size_t end = 0U;
    cp_error_clear(error);
    begin_walk(&w, text, len);
    while (next_list(&w)) {
        end = is_board(&w) ? w.token.start : end;
    }
    if (!complete(&w, (bool)(end != 0U), error)) {
        return false;
    }
    cp_sink_bytes(sink, text, end);
    put_canary(sink);
    cp_sink_bytes(sink, text + end, len - end);
    return true;
}

/* Copies of the filled areas */

typedef struct {
    Span net;
    Span uuid;
    Span layer;
    Span points;
    bool no_copper;
} Fill;

/* A zone without a UUID is a teardrop. */
static void put_uuid(const char *text, const Fill *fill, CpSink *sink)
{
    static const char hex[] = "0123456789abcdef";
    uint64_t hash = cp_board_hash_start();
    if (fill->uuid.len > 0U) {
        cp_sink_bytes(sink, text + fill->uuid.start, fill->uuid.len);
        return;
    }
    cp_hash_fnv1a_update(&hash, (const unsigned char *)text + fill->points.start,
                         fill->points.len);
    cp_sink_text(sink, "(uuid \"" CP_DRC_COPY_UUID);
    for (unsigned i = 0U; i < 16U; ++i) {
        if (i == 4U) {
            cp_sink_char(sink, '-');
        }
        cp_sink_char(sink, hex[(hash >> (60U - 4U * i)) & 15U]);
    }
    cp_sink_text(sink, "\")");
}

/* KiCad compares an area on the silkscreen with its copy, so only the areas on
 * copper have one. */
static bool put_fill(const char *text, const Fill *fill, CpSink *sink)
{
    if (fill->no_copper) {
        return true;
    }
    if (fill->layer.len == 0U || fill->points.len == 0U) {
        return false;
    }
    cp_sink_text(sink, "\t(gr_poly ");
    cp_sink_bytes(sink, text + fill->points.start, fill->points.len);
    cp_sink_text(sink, "\n(stroke (width 0) (type solid)) (fill yes) ");
    cp_sink_bytes(sink, text + fill->layer.start, fill->layer.len);
    cp_sink_char(sink, ' ');
    cp_sink_bytes(sink, text + fill->net.start, fill->net.len);
    cp_sink_char(sink, ' ');
    put_uuid(text, fill, sink);
    cp_sink_text(sink, ")\n");
    return true;
}

/* Keep one part of a filled area. */
static void keep_area_part(const Walk *w, Fill *fill)
{
    if (w->node == NODE_LAYER) {
        fill->layer = w->span;
        fill->no_copper = (bool)!names_copper(w);
    } else if (w->node == NODE_POINTS) {
        fill->points = w->span;
    }
}

/* Keep one part of a zone, or write its filled area. Return false for an area
 * with an unknown form. */
static bool keep_zone_part(const Walk *w, Fill *fill, CpSink *sink)
{
    static const Span none = {0U, 0U};
    bool good = true;
    if (w->node == NODE_NET) {
        fill->net = w->span;
    } else if (w->node == NODE_UUID) {
        fill->uuid = w->span;
    } else if (w->node == NODE_FILL) {
        good = put_fill(w->lexer.text, fill, sink);
        fill->layer = none;
        fill->points = none;
        fill->no_copper = false;
    }
    return good;
}

/* KiCad writes the net and the UUID of a zone before its filled areas. */
static bool put_fills(const char *text, size_t len, CpSink *sink)
{
    static const Fill none = {{0U, 0U}, {0U, 0U}, {0U, 0U}, {0U, 0U}, false};
    Fill fill = none;
    bool good = true;
    Walk w;
    begin_walk(&w, text, len);
    while (next_list(&w)) {
        if (w.level == 2U) {
            fill = none;
        } else if (w.level == 3U && w.parent == NODE_ZONE) {
            good = (bool)(keep_zone_part(&w, &fill, sink) && good);
        } else if (w.level == 4U && w.parent == NODE_FILL
                   && w.nodes[1] == NODE_ZONE) {
            keep_area_part(&w, &fill);
        }
    }
    return good;
}

bool cp_proof_copy_limits(const char *text, size_t len, CpSink *sink,
                          CpError *error)
{
    Walk w;
    size_t copied = 0U;
    bool board = false;
    bool fills = true;
    cp_error_clear(error);
    begin_walk(&w, text, len);
    while (next_list(&w)) {
        if (is_override(&w)) {
            cp_sink_bytes(sink, text + copied, w.span.start - copied);
            copied = w.span.start + w.span.len;
        } else if (is_board(&w)) {
            cp_sink_bytes(sink, text + copied, w.token.start - copied);
            copied = w.token.start;
            cp_sink_char(sink, '\n');
            fills = put_fills(text, len, sink);
            board = true;
        }
    }
    cp_sink_bytes(sink, text + copied, len - copied);
    if (complete(&w, board, error) && !fills) {
        cp_error_set(error, CP_STATUS_TOOL, "external_tool_failure",
            "zone_form", "A filled area in the board that KiCad saved has an unknown form.",
            "Use a tested KiCad release.");
    }
    return (bool)(error->status == CP_STATUS_OK);
}
