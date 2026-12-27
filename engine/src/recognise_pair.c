#include "recognise_circuit.h"
#include "recognise_name.h"
#include "text.h"

/* Differential pairs. A pair starts with two names that differ only in their
 * polarity. It then goes on through equal series parts and chokes. */

enum {
    CHAIN_CAP = 16,
    CHAIN_ENDS = 8,
    LINE_PADS = 64
};

typedef struct {
    uint32_t nets[CHAIN_CAP][2]; /* Positive and negative net. */
    bool crossed[CHAIN_CAP];     /* The first net is on the second line. */
    size_t count;
    uint32_t ends[CHAIN_ENDS];   /* ICs and connectors with both nets. */
    size_t end_count;
    size_t named_ends;           /* Ends with a pair of pin names. */
    uint32_t pins[2];            /* One such pair of pins. */
    bool interface;              /* A name of a fast interface. */
    bool too_long;
    bool unclear; /* Nothing shows which nets on a choke are one line. */
} Chain;

static bool free_signal(const CpRcCircuit *c, uint32_t net)
{
    return (bool)(cp_rc_net_real(c, net) && cp_rc_net_class(c, net) == CP_RC_NET_SIGNAL
                  && c->r->work[net] == 0U);
}

/* True for a name of a fast interface, such as "USB_DP" or "TRD0_P". Names
 * such as "IN+" or "SENSE_N" are analog. */
static bool fast_name(const char *name)
{
    static const char *const parts[] = {
        "USB", "HDMI", "TMDS", "LVDS", "PCIE", "SATA", "MIPI", "SGMII", "TRD", "MDI", "DQS",
        "CANH", "CANL", "SSTX", "SSRX", "CLK"
    };
    char base[CP_NAME_CAP];
    CpRcPolarity polarity;
    if (!cp_rc_name_polarity(name, &polarity) || !cp_copy(base, sizeof base, name)) {
        return false;
    }
    for (size_t i = 0U; i < sizeof parts / sizeof parts[0]; ++i) {
        if (cp_rc_name_contains(name, parts[i])) {
            return true;
        }
    }
    for (size_t i = polarity.at; base[i] != '\0'; ++i) {
        base[i] = base[i + 1U];
    }
    return cp_rc_name_has(base, " D~ TX~ RX~ TD~ RD~ CK~ TXD~ RXD~ PET~ PER~ AUX* ETH* DSI* CSI* ");
}

/* The small letter of a polarity letter. */
static char small_letter(char c)
{
    static const char capitals[] = "PNMTCHL";
    static const char letters[] = "pnmtchl";
    for (size_t i = 0U; capitals[i] != '\0'; ++i) {
        if (capitals[i] == c) {
            return letters[i];
        }
    }
    return c;
}

/* Find the net with the same name and the other polarity. */
static uint32_t partner_by_name(const CpRcCircuit *c, uint32_t net)
{
    char name[CP_OBL_NET_CAP];
    char upper[CP_OBL_NET_CAP];
    CpRcPolarity polarity;
    if (!cp_board_text_copy(c->board, c->board->nets[net].name, name, sizeof name)) {
        return CP_BOARD_NONE;
    }
    size_t i = 0U;
    for (; name[i] != '\0'; ++i) {
        upper[i] = cp_rc_name_capital(name[i]);
    }
    upper[i] = '\0';
    if (!cp_rc_name_polarity(upper, &polarity) || !polarity.positive) {
        return CP_BOARD_NONE;
    }
    bool lower = (bool)(name[polarity.at] != upper[polarity.at]);
    for (size_t k = 0U; polarity.others[k] != '\0'; ++k) {
        char other = polarity.others[k];
        name[polarity.at] = other;
        if (lower) {
            name[polarity.at] = small_letter(other);
        }
        uint32_t found = cp_board_net_find(c->board, name);
        if (found != CP_BOARD_NONE && free_signal(c, found)) {
            return found;
        }
    }
    return CP_BOARD_NONE;
}

/* Find the pad of the same part with the same pin name and the other polarity. */
static uint32_t partner_pad(const CpRcCircuit *c, uint32_t pad)
{
    char name[CP_NAME_CAP];
    char other[CP_NAME_CAP];
    CpRcPolarity polarity;
    uint32_t part = cp_rc_pad_of(c, pad)->footprint;
    cp_rc_pad_function(c, pad, name);
    if (part == CP_BOARD_NONE || !cp_rc_name_polarity(name, &polarity) || !polarity.positive) {
        return CP_BOARD_NONE;
    }
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    for (uint32_t i = 0U; i < fp->pad_count; ++i) {
        uint32_t next = fp->first_pad + i;
        cp_rc_pad_function(c, next, other);
        if (free_signal(c, cp_rc_pad_of(c, next)->net) && cp_rc_name_pair(name, other)) {
            return next;
        }
    }
    return CP_BOARD_NONE;
}

/* A line of a pair has few pads. */
static uint32_t partner_by_pins(const CpRcCircuit *c, uint32_t net)
{
    uint32_t pads = cp_rc_net_pads(c, net);
    for (uint32_t i = 0U; i < pads && pads <= (uint32_t)LINE_PADS; ++i) {
        uint32_t other = partner_pad(c, cp_rc_net_pad(c, net, i));
        uint32_t found = other == CP_BOARD_NONE ? CP_BOARD_NONE : cp_rc_pad_of(c, other)->net;
        if (found != net && found != CP_BOARD_NONE) {
            return found;
        }
    }
    return CP_BOARD_NONE;
}

static bool in_chain(const Chain *chain, uint32_t net)
{
    for (size_t i = 0U; i < chain->count; ++i) {
        if (chain->nets[i][0] == net || chain->nets[i][1] == net) {
            return true;
        }
    }
    return false;
}

/* True if the net has a name from a person that says nothing about a pair. */
static bool other_name(const CpRcCircuit *c, uint32_t net)
{
    char name[CP_NAME_CAP];
    char full[CP_OBL_NET_CAP];
    CpRcPolarity polarity;
    return (bool)(cp_board_text_copy(c->board, c->board->nets[net].name, full, sizeof full)
                  && cp_rc_name_net(name, sizeof name, full) && name[0] != '\0'
                  && !cp_rc_name_polarity(cp_rc_name_member(name), &polarity));
}

/* True if the names of the nets say that the first net is the negative one. If
 * they do not show a polarity, the names of the pins decide. An IC can swap the
 * two lines, so its pins can have the other polarity. */
static bool reversed(const CpRcCircuit *c, uint32_t first, uint32_t second)
{
    return (bool)(partner_by_name(c, second) == first
                  || (partner_by_name(c, first) != second && partner_by_pins(c, second) == first));
}

/* Add the next step. crossed is true if its first net goes on from the second
 * line. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void append(const CpRcCircuit *c, Chain *chain, uint32_t first, uint32_t second, bool crossed)
{
    if (first == second || in_chain(chain, first) || in_chain(chain, second)
        || !free_signal(c, first) || !free_signal(c, second)) {
        return;
    }
    if (chain->count >= (size_t)CHAIN_CAP) {
        chain->too_long = true;
        return;
    }
    bool swap = reversed(c, first, second);
    chain->nets[chain->count][0] = swap ? second : first;
    chain->nets[chain->count][1] = swap ? first : second;
    chain->crossed[chain->count] = (bool)(crossed != swap);
    chain->count++;
}

/* A resistor, capacitor or bead in series. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static uint32_t across_series(const CpRcCircuit *c, uint32_t pad, uint32_t net)
{
    uint32_t part = cp_rc_pad_of(c, pad)->footprint;
    CpRcPartClass type = cp_rc_class_of(c, part);
    if (type != CP_RC_PART_RESISTOR && type != CP_RC_PART_CAPACITOR && type != CP_RC_PART_BEAD
        && type != CP_RC_PART_INDUCTOR) {
        return CP_BOARD_NONE;
    }
    uint32_t other = cp_rc_part_across(c, part, net);
    return other != CP_BOARD_NONE && free_signal(c, other) ? other : CP_BOARD_NONE;
}

/* The pad on the other net of the pair that leads to the partner of a net. If the
 * names do not say it, only one equal part can be there. */
static uint32_t matching_net(const CpRcCircuit *c, uint32_t part, uint32_t from, uint32_t first)
{
    uint32_t pads = cp_rc_net_pads(c, from);
    uint32_t found = CP_BOARD_NONE;
    size_t count = 0U;
    for (uint32_t k = 0U; k < pads; ++k) {
        uint32_t pad = cp_rc_net_pad(c, from, k);
        uint32_t other = cp_rc_pad_of(c, pad)->footprint;
        uint32_t second = other == part ? CP_BOARD_NONE : across_series(c, pad, from);
        if (second == CP_BOARD_NONE || second == first
            || cp_rc_class_of(c, other) != cp_rc_class_of(c, part)
            || !cp_board_text_equal(c->board, cp_rc_part_of(c, part)->value,
                                    cp_rc_part_of(c, other)->value)) {
            continue;
        }
        if (reversed(c, first, second) || reversed(c, second, first)) {
            return second;
        }
        found = second;
        count++;
    }
    return count == 1U ? found : CP_BOARD_NONE;
}

/* The other two nets of a choke with both nets of the pair. The nets with the
 * same polarity are one line. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void follow_choke(const CpRcCircuit *c, Chain *chain, uint32_t part, size_t at)
{
    const uint32_t pair[2] = {chain->nets[at][0], chain->nets[at][1]};
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    uint32_t nets[2] = {CP_BOARD_NONE, CP_BOARD_NONE};
    size_t count = 0U;
    if (cp_rc_class_of(c, part) != CP_RC_PART_CHOKE
        || cp_rc_part_pad_on(c, part, pair[1]) == CP_BOARD_NONE) {
        return;
    }
    for (uint32_t i = 0U; i < fp->pad_count; ++i) {
        uint32_t net = cp_rc_pad_of(c, fp->first_pad + i)->net;
        if (!cp_rc_net_real(c, net) || net == pair[0] || net == pair[1] || net == nets[0]) {
            continue;
        }
        if (count < 2U) {
            nets[count] = net;
        }
        count++;
    }
    if (count != 2U) {
        return;
    }
    bool swap = reversed(c, nets[0], nets[1]);
    size_t before = chain->count;
    append(c, chain, nets[0], nets[1], (bool)(chain->crossed[at] != swap));
    chain->unclear = (bool)(chain->unclear
                            || (chain->count > before
                                && ((!swap && !reversed(c, nets[1], nets[0]))
                                    || !reversed(c, pair[1], pair[0]))));
}

/* Follow two equal parts in series, or one choke, from one pair of nets. */
static void follow(const CpRcCircuit *c, Chain *chain, size_t at)
{
    const uint32_t pair[2] = {chain->nets[at][0], chain->nets[at][1]};
    uint32_t left_pads = cp_rc_net_pads(c, pair[0]);
    for (uint32_t i = 0U; i < left_pads; ++i) {
        uint32_t left = cp_rc_net_pad(c, pair[0], i);
        uint32_t part = cp_rc_pad_of(c, left)->footprint;
        if (part == CP_BOARD_NONE) {
            continue;
        }
        follow_choke(c, chain, part, at);
        uint32_t first = across_series(c, left, pair[0]);
        uint32_t second = first == CP_BOARD_NONE ? CP_BOARD_NONE
            : matching_net(c, part, pair[1], first);
        if (second != CP_BOARD_NONE) {
            append(c, chain, first, second, chain->crossed[at]);
        }
    }
}

static void add_end(const CpRcCircuit *c, Chain *chain, uint32_t pad)
{
    uint32_t part = cp_rc_pad_of(c, pad)->footprint;
    for (size_t i = 0U; i < chain->end_count; ++i) {
        if (chain->ends[i] == part) {
            return;
        }
    }
    if (chain->end_count >= (size_t)CHAIN_ENDS) {
        return;
    }
    /* In the order of the references, not in the order of the file. */
    size_t at = chain->end_count;
    while (at > 0U && cp_rc_part_before(c, part, chain->ends[at - 1U])) {
        chain->ends[at] = chain->ends[at - 1U];
        at--;
    }
    chain->ends[at] = part;
    chain->end_count++;
    uint32_t other = partner_pad(c, pad);
    if (other != CP_BOARD_NONE && in_chain(chain, cp_rc_pad_of(c, other)->net)) {
        char name[CP_NAME_CAP];
        cp_rc_pad_function(c, pad, name);
        chain->named_ends++;
        chain->interface = (bool)(chain->interface || fast_name(name));
        if (chain->named_ends == 1U
            || cp_rc_part_before(c, part, cp_rc_pad_of(c, chain->pins[0])->footprint)) {
            chain->pins[0] = pad;
            chain->pins[1] = other;
        }
    }
}

/* Find the ICs and connectors with both nets of one step of the chain. */
static void find_ends_of(const CpRcCircuit *c, Chain *chain, const uint32_t pair[2])
{
    uint32_t pads = cp_rc_net_pads(c, pair[0]);
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t pad = cp_rc_net_pad(c, pair[0], i);
        uint32_t part = cp_rc_pad_of(c, pad)->footprint;
        CpRcPartClass type = cp_rc_class_of(c, part);
        bool end = (bool)(type == CP_RC_PART_IC || type == CP_RC_PART_CONNECTOR
                          || type == CP_RC_PART_TRANSFORMER || type == CP_RC_PART_CRYSTAL);
        if (end && !cp_rc_protection_name(c, part)
            && cp_rc_part_pad_on(c, part, pair[1]) != CP_BOARD_NONE) {
            add_end(c, chain, pad);
        }
    }
}

static void find_ends(const CpRcCircuit *c, Chain *chain)
{
    char name[CP_NAME_CAP];
    char full[CP_OBL_NET_CAP];
    for (size_t at = 0U; at < chain->count; ++at) {
        const uint32_t pair[2] = {chain->nets[at][0], chain->nets[at][1]};
        if (cp_board_text_copy(c->board, c->board->nets[pair[0]].name, full, sizeof full)
            && cp_rc_name_net(name, sizeof name, full)) {
            chain->interface = (bool)(chain->interface || fast_name(name));
        }
        find_ends_of(c, chain, pair);
    }
}

/* The step with the first name, from the position from. */
static size_t first_step(const CpRcCircuit *c, const Chain *chain, size_t from)
{
    size_t first = from;
    for (size_t k = from + 1U; k < chain->count; ++k) {
        if (cp_rc_net_before(c, chain->nets[k][0], chain->nets[first][0])) {
            first = k;
        }
    }
    return first;
}

/* Sort by name. The obligation then does not depend on the order in the file. */
static void sort_chain(const CpRcCircuit *c, Chain *chain)
{
    for (size_t i = 0U; i + 1U < chain->count; ++i) {
        size_t first = first_step(c, chain, i);
        for (size_t side = 0U; side < 2U; ++side) {
            uint32_t net = chain->nets[i][side];
            chain->nets[i][side] = chain->nets[first][side];
            chain->nets[first][side] = net;
        }
        bool crossed = chain->crossed[i];
        chain->crossed[i] = chain->crossed[first];
        chain->crossed[first] = crossed;
    }
}

/* True if this net is on the second line. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool on_second_line(const Chain *chain, size_t at, size_t side)
{
    return (bool)((side == 1U) != chain->crossed[at]);
}

/* True if the net with the first name of all is on the second line. */
static bool second_line_first(const CpRcCircuit *c, const Chain *chain)
{
    uint32_t best = chain->nets[0][0];
    bool second = on_second_line(chain, 0U, 0U);
    for (size_t i = 0U; i < chain->count * 2U; ++i) {
        uint32_t net = chain->nets[i / 2U][i % 2U];
        if (cp_rc_net_before(c, net, best)) {
            best = net;
            second = on_second_line(chain, i / 2U, i % 2U);
        }
    }
    return second;
}

/* Record the nets of the pair and their return net. */
static void prove_pair(CpRcCircuit *c, const Chain *chain)
{
    uint32_t nets[CHAIN_CAP * 2];
    for (size_t i = 0U; i < chain->count * 2U; ++i) {
        nets[i] = chain->nets[i / 2U][i % 2U];
        cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_LINE + (uint32_t)i, cp_rc_item_net(nets[i]));
    }
    cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_PLANE,
                       cp_rc_item_net(cp_rc_return_net(c, nets, chain->count * 2U)));
}

/* Name the nets of the pair. With parts in series, a net has the rank of its
 * line if the rule compares the two lines. */
static void add_pair(CpRcCircuit *c, const Chain *chain, bool ranks)
{
    bool second_first = second_line_first(c, chain);
    cp_rc_draft_begin(c);
    for (size_t i = 0U; i < chain->count * 2U; ++i) {
        bool first = (bool)(on_second_line(chain, i / 2U, i % 2U) == second_first);
        cp_rc_draft_proven(c, CP_OBL_ROLE_SUBJECT, (uint32_t)CP_RC_SLOT_LINE + (uint32_t)i);
        if (ranks && chain->count > 1U) {
            cp_rc_draft_rank(c, first ? 1U : 2U);
        }
    }
}

static void propose_pair(CpRcCircuit *c, const Chain *chain)
{
    if (chain->unclear) {
        cp_rc_match_missing(c, "The names do not show which nets after the choke belong to $1, so nothing compares the two lines.",
                            cp_rc_item_net(chain->nets[0][0]));
    } else {
        add_pair(c, chain, true);
        cp_rc_draft_propose(c, CP_OBL_PAIR_WIDTH, "The traces of the pair have the correct width.");
        cp_rc_draft_propose(c, CP_OBL_PAIR_GAP, "The traces of the pair have the correct gap.");
        cp_rc_draft_propose(c, CP_OBL_PAIR_UNCOUPLED_LENGTH, "The traces of the pair run side by side.");
        cp_rc_draft_propose(c, CP_OBL_PAIR_UNPAIRED_VIAS, "The vias of the pair are in pairs.");
        cp_rc_draft_propose(c, CP_OBL_MATCHING_PAIR_SKEW, "The two nets of the pair have equal lengths.");
        cp_rc_draft_propose(c, CP_OBL_IMPEDANCE_DIFFERENTIAL, "The pair has the correct differential impedance.");
        cp_rc_draft_proven(c, CP_OBL_ROLE_REFERENCE, (uint32_t)CP_RC_SLOT_PLANE);
        cp_rc_draft_propose(c, CP_OBL_PAIR_SPACING, "The pair is away from other signals.");
    }
    add_pair(c, chain, false);
    cp_rc_draft_propose(c, CP_OBL_RETURN_PLANE_CROSSINGS, "The pair does not cross a split of its plane.");
    cp_rc_draft_proven(c, CP_OBL_ROLE_REFERENCE, (uint32_t)CP_RC_SLOT_PLANE);
    cp_rc_draft_propose(c, CP_OBL_RETURN_MISSING_GROUND_VIA, "Each layer change of the pair has a ground via.");
    cp_rc_draft_propose(c, CP_OBL_RETURN_GROUND_VIA_DISTANCE,
                        "Each ground via is close to the layer change of the pair.");
}

/* Return false if the two nets are not a pair. */
static bool write_pair(CpRcCircuit *c, const Chain *chain)
{
    CpRcItem positive = cp_rc_item_net(chain->nets[0][0]);
    CpRcItem negative = cp_rc_item_net(chain->nets[0][1]);
    bool two_ends = (bool)(chain->end_count >= 2U);
    if (!two_ends && !chain->interface) {
        return false;
    }
    if (!chain->interface && chain->named_ends < 2U) {
        return false;
    }
    if (!cp_rc_match_begin(c, CP_RECOG_PAIR, CP_BOARD_NONE, chain->nets[0][0])) {
        return false;
    }
    if (reversed(c, chain->nets[0][1], chain->nets[0][0])) {
        cp_rc_match_fact(c, "$1 and $2 are nets with opposite polarity.", positive, negative, positive);
    }
    if (chain->named_ends > 0U) {
        cp_rc_match_fact(c, "$1 and $2 have pin names with opposite polarity.",
                         cp_rc_item_pad(chain->pins[0]), cp_rc_item_pad(chain->pins[1]), positive);
    }
    if (chain->interface) {
        cp_rc_match_fact(c, "The names are those of a fast interface.", positive, positive, positive);
    }
    if (two_ends) {
        cp_rc_match_fact(c, "Both nets connect $1 and $2.", cp_rc_item_part(chain->ends[0]),
                         cp_rc_item_part(chain->ends[1]), positive);
    }
    if (chain->count > 1U) {
        cp_rc_match_fact(c, "The pair goes on through series parts to $1 and $2.",
                         cp_rc_item_net(chain->nets[1][0]), cp_rc_item_net(chain->nets[1][1]),
                         positive);
    }
    if (!two_ends || !chain->interface || chain->too_long) {
        cp_rc_match_lacks(c, CP_RC_PROOF_NAME | CP_RC_PROOF_ENDS | CP_RC_PROOF_NET, !two_ends ? "$1 and its partner do not go to a second IC or connector."
                                : (chain->too_long ? "$1 goes through more series parts than Copperline follows."
                                   : "The names of $1 do not say that the pair is a fast interface."),
                            positive);
    }
    cp_rc_match_prove(c, CP_RC_PROOF_NAME, chain->interface);
    cp_rc_match_prove(c, CP_RC_PROOF_ENDS, two_ends);
    cp_rc_match_prove(c, CP_RC_PROOF_NET, (bool)!chain->too_long);
    prove_pair(c, chain);
    if (cp_rc_match_certain(c, CP_RC_LIST_PAIR)) {
        propose_pair(c, chain);
    }
    return true;
}

void cp_rc_find_pairs(CpRcCircuit *c)
{
    for (uint32_t n = 0U; n < c->board->net_count && !c->failed; ++n) {
        uint32_t net = cp_rc_net_at(c, n);
        Chain chain = {0};
        bool by_pins = false;
        if (!free_signal(c, net)) {
            continue;
        }
        uint32_t other = partner_by_name(c, net);
        if (other == CP_BOARD_NONE) {
            other = partner_by_pins(c, net);
            by_pins = true;
        }
        if (other == CP_BOARD_NONE || (by_pins && partner_by_name(c, other) == net)
            || (by_pins && (other_name(c, net) || other_name(c, other)))) {
            continue;
        }
        chain.nets[0][0] = net;
        chain.nets[0][1] = other;
        chain.count = 1U;
        for (size_t at = 0U; at < chain.count; ++at) {
            follow(c, &chain, at);
        }
        find_ends(c, &chain);
        sort_chain(c, &chain);
        bool written = write_pair(c, &chain);
        for (size_t i = 0U; written && i < chain.count; ++i) {
            c->r->work[chain.nets[i][0]] = 1U;
            c->r->work[chain.nets[i][1]] = 1U;
        }
    }
}
