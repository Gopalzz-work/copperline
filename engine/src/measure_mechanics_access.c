#include "measure_mechanics.h"
#include "board_lex.h"
#include "measure_yard.h"

/* Test points: the nodes that the needles of the test equipment can reach.
 *
 * A target is a pad or a via with an opening in the solder mask on one side, and without a part
 * above it there. A pad of a mounted part is beneath this part. The equipment uses the largest
 * target of each node. */

enum {
    SUBJECT = 1 << CP_OBL_ROLE_SUBJECT,
    FRONT = 1,
    BACK = 2,
    BOTH = FRONT | BACK,
    TOKENS_MAX = 4096, /* In the text of one via, or in the settings of the board. */
    NAMES_MAX = 4      /* Nodes in one sentence of the note. */
};

/* ---- The solder mask on vias --------------------------------------------------------- */

/* The sides that a list names, as bits. */
typedef struct {
    unsigned closed; /* The solder mask covers the via. */
    unsigned stated; /* The list says something about these sides. */
} Tents;

static bool is_word(const CpBoardLexer *lexer, const CpBoardToken *token, const char *word)
{
    size_t i = 0U;
    while (i < token->len && word[i] != '\0' && lexer->text[token->start + i] == word[i]) {
        i++;
    }
    return (bool)(word[i] == '\0' && i == token->len);
}

/* Read "(front yes)", or "front" alone from an older version. The answer has the side. */
static unsigned read_side(CpBoardLexer *lexer, CpBoardToken *token, bool *closed)
{
    const unsigned side = is_word(lexer, token, "front") ? (unsigned)FRONT
        : (is_word(lexer, token, "back") ? (unsigned)BACK : 0U);
    *closed = true;
    cp_board_lex_next(lexer, token);
    if (side != 0U && token->kind == CP_BOARD_SYMBOL
        && (is_word(lexer, token, "yes") || is_word(lexer, token, "no")
            || is_word(lexer, token, "none"))) {
        *closed = is_word(lexer, token, "yes");
        if (is_word(lexer, token, "none")) {
            /* The via takes the setting of the board. */
            return 0U;
        }
    }
    return side;
}

/* Read the sides of the list "tenting" or "covering". The token is the name of the list. */
static Tents read_tents(CpBoardLexer *lexer, CpBoardToken *token)
{
    Tents tents = {0U, 0U};
    uint32_t depth = 1U;
    cp_board_lex_next(lexer, token);
    /* "(tenting none)" of an older version leaves both sides open. */
    if (is_word(lexer, token, "none") || is_word(lexer, token, "no")) {
        tents.stated = (unsigned)BOTH;
    }
    for (uint32_t i = 0U; depth > 0U && i < (uint32_t)TOKENS_MAX; ++i) {
        bool closed = false;
        if (token->kind == CP_BOARD_SYMBOL) {
            const unsigned side = read_side(lexer, token, &closed);
            tents.stated |= side;
            tents.closed |= closed ? side : 0U;
            continue;
        }
        if (token->kind == CP_BOARD_END || token->kind == CP_BOARD_BAD) {
            break;
        }
        depth += token->kind == CP_BOARD_OPEN ? 1U : 0U;
        depth -= token->kind == CP_BOARD_CLOSE ? 1U : 0U;
        if (depth > 0U) {
            cp_board_lex_next(lexer, token);
        }
    }
    return tents;
}

/* Find the lists "tenting" and "covering" in the text of an object. A via with a cover has the
 * solder mask or another material on its pad. */
static Tents find_tents(const CpBoardIndex *index, const CpBoardSource *source, Tents above)
{
    Tents result = above;
    CpBoardLexer lexer;
    CpBoardToken token = {.kind = CP_BOARD_OPEN};
    bool starts = false;
    cp_board_lex_init(&lexer, index->text, source->end);
    lexer.pos = source->start;
    while (token.kind != CP_BOARD_END && token.kind != CP_BOARD_BAD) {
        cp_board_lex_next(&lexer, &token);
        const bool tenting = (bool)(starts && is_word(&lexer, &token, "tenting"));
        const bool covering = (bool)(starts && is_word(&lexer, &token, "covering"));
        starts = (bool)(token.kind == CP_BOARD_OPEN);
        if (tenting) {
            const Tents own = read_tents(&lexer, &token);
            result.closed = (result.closed & ~own.stated) | own.closed;
            result.stated |= own.stated;
        } else if (covering) {
            result.closed |= read_tents(&lexer, &token).closed;
        }
    }
    return result;
}

/* A new board of KiCad has solder mask on its vias. */
static Tents board_tents(const CpBoardIndex *index)
{
    Tents tents = {(unsigned)BOTH, 0U};
    for (uint32_t i = 0U; i < index->counts.others; ++i) {
        const CpBoardOther *other = &index->others[i];
        if (other->footprint == CP_BOARD_NONE && cp_board_text_is(index, other->type, "setup")) {
            tents = find_tents(index, &other->source, tents);
        }
    }
    return tents;
}

/* ---- The nodes ----------------------------------------------------------------------- */

/* What the check found. */
typedef struct {
    Tents tents; /* Of the board. */
    size_t nodes;
    size_t missing;
    size_t one_side[2]; /* Nodes that only the front or only the back reaches. */
    int32_t smallest;   /* The size of the smallest target that the equipment needs. */
} Access;

/* One node. size is the largest target of each side. */
typedef struct {
    uint32_t net;
    int32_t size[2];
} Node;

static CpBoardLayer outer(const CpMeasure *m, bool bottom)
{
    return bottom ? (CpBoardLayer)(m->index->copper_count - 1U) : 0U;
}

/* The smaller side of the target. */
static int32_t size_of(const CpMeasure *m, CpBoardRef ref, CpBoardLayer layer)
{
    const CpBoardCopper *copper = cp_board_copper_at(m->index, ref, layer);
    if (copper == NULL) {
        return 0;
    }
    return copper->size.x < copper->size.y ? copper->size.x : copper->size.y;
}

/* The copper of the pad or via has no solder mask on this side. */
static bool is_open(const CpMeasure *m, const Access *access, CpBoardRef ref, bool bottom)
{
    const CpBoardLayer mask = cp_board_layer_find(m->index, bottom ? "B.Mask" : "F.Mask");
    const unsigned side = bottom ? (unsigned)BACK : (unsigned)FRONT;
    if (cp_board_copper_state(m->index, ref, outer(m, bottom)) == CP_BOARD_COPPER_NONE) {
        return false;
    }
    if (ref.kind == CP_BOARD_KIND_PAD) {
        return cp_board_layer_has(m->index->pads[ref.index].layers, mask);
    }
    const CpBoardSource *source = &m->index->vias[ref.index].source;
    return (bool)((find_tents(m->index, source, access->tents).closed & side) == 0U);
}

/* A part is above the target, or there is no copper: a pad without its ring is no target. The yards have only the parts with a
 * body. */
static bool is_beneath(CpMeasure *m, CpBoardRef ref, bool bottom)
{
    CpMeasureYard target;
    bool beneath = false;
    if (!cp_yard_copper(m, ref, bottom, &target)) {
        return true;
    }
    for (uint32_t i = 0U; !beneath && i < m->yard_count; ++i) {
        CpBoardPoint at = {0, 0};
        beneath = (bool)(m->yards[i].bottom == bottom
                         && cp_yard_overlap(m, &target, &m->yards[i], &at));
    }
    cp_yard_drop(m, &target);
    return beneath;
}

/* Look at one pad or via of the node. A smaller target than the one that is known does not
 * matter. */
static void look_at(CpMeasure *m, const Access *access, Node *node, CpBoardRef ref)
{
    if (ref.kind != CP_BOARD_KIND_PAD && ref.kind != CP_BOARD_KIND_VIA) {
        return;
    }
    for (size_t side = 0U; side < 2U; ++side) {
        const bool bottom = (bool)(side == 1U);
        const int32_t size = size_of(m, ref, outer(m, bottom));
        if (size > node->size[side] && is_open(m, access, ref, bottom)
            && !is_beneath(m, ref, bottom)) {
            node->size[side] = size;
        }
    }
}

static Node read_node(CpMeasure *m, const Access *access, uint32_t net)
{
    const CpBoardNet *record = &m->index->nets[net];
    Node node = {net, {0, 0}};
    for (uint32_t i = 0U; i < record->item_count; ++i) {
        look_at(m, access, &node, m->index->net_items[record->first_item + i]);
    }
    return node;
}

/* The text of the part has a list "model". The index does not have it. */
static bool has_model(const CpMeasure *m, uint32_t part)
{
    const CpBoardSource *source = &m->index->footprints[part].source;
    CpBoardLexer lexer;
    CpBoardToken token = {.kind = CP_BOARD_OPEN};
    bool starts = false;
    bool found = false;
    cp_board_lex_init(&lexer, m->index->text, source->end);
    lexer.pos = source->start;
    while (!found && token.kind != CP_BOARD_END && token.kind != CP_BOARD_BAD) {
        cp_board_lex_next(&lexer, &token);
        found = (bool)(starts && is_word(&lexer, &token, "model"));
        starts = (bool)(token.kind == CP_BOARD_OPEN);
    }
    return found;
}

/* The part is only a drawing or a text on the silk screen, such as a frame or a logo. A part with a 3D
 * model or a height is more than that. */
static bool is_only_ink(const CpMeasure *m, uint32_t part)
{
    const CpBoardFootprint *record = &m->index->footprints[part];
    const CpBoardLayer front = cp_board_layer_find(m->index, "F.SilkS");
    const CpBoardLayer back = cp_board_layer_find(m->index, "B.SilkS");
    bool ink = (bool)(record->pad_count == 0U);
    for (uint32_t i = 0U; ink && i < record->shape_count; ++i) {
        const CpBoardLayer layer = m->index->shapes[record->first_shape + i].layer;
        ink = (bool)(layer != (CpBoardLayer)CP_BOARD_NO_LAYER && (layer == front || layer == back));
    }
    return (bool)(ink && !cp_mech_names_height(m, part) && !has_model(m, part));
}

/* A test point and an edge connector have no body: the equipment reaches their own pads. A drawing
 * on the silk screen has none too, and also a part that is not fitted. Each other part can have one, also
 * if it is not in the list of parts. */
static bool has_body(const CpMeasure *m, uint32_t part)
{
    const CpBoardFootprint *record = &m->index->footprints[part];
    if (!cp_measure_is_fitted(m, part) || is_only_ink(m, part)) {
        return false;
    }
    bool edge = (bool)(record->pad_count > 0U);
    for (uint32_t i = 0U; edge && i < record->pad_count; ++i) {
        edge = (bool)(m->index->pads[record->first_pad + i].type == CP_BOARD_PAD_CONNECT);
    }
    return (bool)(!edge && !cp_measure_reference_is(m, part, "TP,"));
}


/* The body of a part on one side. Without a courtyard, the pads and shapes of a part are its body, but only on its own
 * side: the pins that go through the board are targets on the other side. */
static CpYardState read_body(CpMeasure *m, CpYardSide side)
{
    const bool body = (bool)(m->index->footprints[side.part].bottom == side.bottom || cp_yard_is_drawn(m, side.part));
    return body ? cp_yard_read(m, side) : CP_YARD_EMPTY;
}

static bool read_bodies(CpMeasure *m)
{
    bool good = true;
    cp_yard_clear(m);
    for (uint32_t i = 0U; good && i < m->index->counts.footprints; ++i) {
        const CpBoardFootprint *part = &m->index->footprints[i];
        const CpYardSide front = {i, false};
        const CpYardSide back = {i, true};
        if (!has_body(m, i)) {
            continue;
        }
        const CpYardState one = read_body(m, front);
        const CpYardState two = read_body(m, back);
        good = (bool)(one != CP_YARD_FULL && two != CP_YARD_FULL);
        if (one == CP_YARD_UNKNOWN || two == CP_YARD_UNKNOWN) {
            const bool drawn = (bool)(part->pad_count + part->shape_count > 0U);
            cp_measure_skipped(m, 1U);
            cp_measure_say(m, "The courtyard of ");
            cp_measure_say_object(m, (CpBoardRef){CP_BOARD_KIND_FOOTPRINT, i});
            cp_measure_say(m, drawn ? " is not closed." : " is not drawn, so the place of the part is not known.");
        }
    }
    return good;
}

/* ---- The rule ------------------------------------------------------------------------ */

/* Mark the net of a net object or a pin, or all nets of a part. */
static void mark_object(CpMeasure *m, const CpMeasureObject *object)
{
    if (object->net != CP_BOARD_NONE) {
        m->net_marks[object->net] = m->last_mark;
        return;
    }
    for (uint32_t pad = 0U; cp_measure_pad_next(m, object, &pad); ++pad) {
        const uint32_t net = m->index->pads[pad].net;
        if (net != CP_BOARD_NONE) {
            m->net_marks[net] = m->last_mark;
        }
    }
}

/* Mark the nets of the subjects. Return false without a subject. */
static bool mark_subjects(CpMeasure *m)
{
    bool found = false;
    m->last_mark++;
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        mark_object(m, &m->objects[i]);
        found = true;
    }
    return found;
}

static void place_node(CpMeasure *m, uint32_t net)
{
    const CpBoardNet *record = &m->index->nets[net];
    const CpBoardRef none = {CP_BOARD_KIND_NONE, 0U};
    if (record->pad_count > 0U) {
        const CpBoardRef pad = m->index->net_items[record->first_item];
        const CpMeasurePlace place = {m->index->pads[pad.index].position,
                                      (CpBoardLayer)CP_BOARD_NO_LAYER, pad, none};
        cp_measure_place(m, &place);
    }
}

static void add_node(CpMeasure *m, Access *access, const Node *node)
{
    const int32_t best = node->size[0] > node->size[1] ? node->size[0] : node->size[1];
    access->nodes++;
    if (best == 0) {
        if (access->missing < (size_t)NAMES_MAX) {
            cp_measure_say(m, access->missing == 0U ? "No target for " : ", ");
            cp_measure_say_net(m, node->net);
        }
        access->missing++;
        place_node(m, node->net);
        return;
    }
    access->one_side[0] += node->size[1] == 0 ? 1U : 0U;
    access->one_side[1] += node->size[0] == 0 ? 1U : 0U;
    access->smallest = access->smallest == 0 || best < access->smallest ? best : access->smallest;
}

/* The names of the nodes that only one side reaches. CpMeasure.joined has the side of each net. */
static void say_side(CpMeasure *m, const Access *access, size_t side)
{
    size_t names = 0U;
    if (access->one_side[side] == 0U) {
        return;
    }
    for (uint32_t net = 0U; net < m->index->net_count && names < (size_t)NAMES_MAX; ++net) {
        if (m->joined[net] != (uint32_t)side + 1U) {
            continue;
        }
        const char *const first = side == 0U ? "Only from the top: " : "Only from the bottom: ";
        cp_measure_say(m, names == 0U ? first : ", ");
        cp_measure_say_net(m, net);
        names++;
    }
    if (access->one_side[side] > names) {
        cp_measure_say(m, " and ");
        cp_measure_say_count(m, access->one_side[side] - names, "other node");
    }
    cp_measure_say(m, ".");
}

static void read_nodes(CpMeasure *m, Access *access)
{
    const bool subjects = mark_subjects(m);
    for (uint32_t net = 0U; net < m->index->net_count; ++net) {
        const bool wanted = subjects ? (bool)(m->net_marks[net] == m->last_mark)
                                     : (bool)(m->index->nets[net].pad_count >= 2U);
        m->joined[net] = 0U;
        if (wanted) {
            const Node node = read_node(m, access, net);
            cp_measure_compared_net(m, net);
            const bool one = (bool)((node.size[0] == 0) != (node.size[1] == 0));
            m->joined[net] = one ? (node.size[0] == 0 ? 2U : 1U) : 0U;
            add_node(m, access, &node);
        }
    }
    if (access->missing > (size_t)NAMES_MAX) {
        cp_measure_say(m, " and ");
        cp_measure_say_count(m, access->missing - (size_t)NAMES_MAX, "other node");
    }
    if (access->missing > 0U) {
        cp_measure_say(m, ".");
    }
}

void cp_mech_access(CpMeasure *m)
{
    Access access = {.tents = board_tents(m->index)};
    cp_measure_reads(m, (unsigned)CP_MEASURE_READ_ALL);
    if (!read_bodies(m)) {
        cp_measure_give_up(m, "The courtyards have too many points.");
        return;
    }
    read_nodes(m, &access);
    cp_measure_examined(m, access.nodes);
    cp_measure_count(m, access.missing);
    say_side(m, &access, 0U);
    say_side(m, &access, 1U);
    if (access.smallest > 0) {
        cp_measure_say(m, "The smallest target is ");
        cp_measure_say_mm(m, access.smallest);
        cp_measure_say(m, " wide.");
    }
}
