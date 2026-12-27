#include "recognise_circuit.h"
#include "recognise_name.h"

#include <string.h>

/* Protection parts, common-mode chokes and isolation. */

enum {
    CONNECTOR_PINS = 48, /* Of the 64 objects of an obligation. */
    CHOKE_NETS = 4, /* Two windings. */
    TUBE_PADS = 5, /* A gas discharge tube with three poles has few pads. */
    SIDE_PADS_MIN = 4,
    SIDE_PADS_MAX = 64,
    COIL_NET_PADS = 64, /* A net with more pads is not only for a coil. */
    SIDE_CIRCUITS = 4, /* Circuits on one side of a barrier. */
    CONTACT_NETS = 8, /* Nets that the sentences of one relay name. */
    SECOND_CONTACT = 3, /* Other nets of a relay with a second contact set. */
    CROSSING_PARTS = 62, /* With two nets, the 64 objects of an obligation. */
    /* The two rows of an isolation part are at least 2.5 mm apart. */
    SIDE_GAP = 2500000
};

/* 1 Mohm: a larger resistor does not connect two circuits. */
#define BRIDGE_MICRO UINT64_C(1000000000000)

/* ---- Protection -------------------------------------------------------- */

/* The names of protection parts and of the common series of such parts. */
bool cp_rc_protection_name(const CpRcCircuit *c, uint32_t part)
{
    /* "GDT" is a gas discharge tube or, with more pads, a transformer for gates. */
    if (cp_rc_reference_has(c, part, " TVS ESD ")
        || (cp_rc_part_of(c, part)->pad_count <= (uint32_t)TUBE_PADS && cp_rc_part_has(c, part, " GDT "))) {
        return true;
    }
    return cp_rc_part_has(c, part,
        " TVS* ESD* VARISTOR* MOV SUPPRESSOR* SURGE* SMAJ* SMBJ* SMCJ* SMDJ* P6KE* P4KE*"
        " P6SMB* P4SMA* SM4T* SM6T* SM15T* SMLJ* 5KE* 5SMC* 5KP* 1N62XX* 1N627* 1N628*"
        " 1N629* 1N630* BZW* PTVS* UCLAMP* CDNBS* CM1213* ECMF* PESD* USBLC* TPD* RCLAMP* PRTR* SRV05*"
        " SP05* NUP* SZNUP* IP42* PUSB* SM712* CDSOT* SN6524* SP7538* DT1240* ");
}

/* A diode that limits the voltage: a protection part or a Zener diode. It never
 * carries the current of a converter. */
bool cp_rc_limits_voltage(const CpRcCircuit *c, uint32_t part)
{
    char value[CP_NAME_CAP];
    cp_rc_circuit_upper(c, cp_rc_part_of(c, part)->value, value);
    /* "D_SMF" is also a package, so the series SMF counts only in the value, with
     * its voltage. */
    bool series = (bool)(strncmp(value, "SMF", 3U) == 0 && value[3] >= '0' && value[3] <= '9');
    return (bool)(series || cp_rc_protection_name(c, part)
                  || cp_rc_reference_has(c, part, " ZD DZ VZ ")
                  || cp_rc_part_has(c, part, " ZEN* DZ* ZD~ 1N437* 1N47* 1N52* 1N533* 1N534* 1N535* 1N536* 1N537* 1N538* 1N59* 1N74* 1N75*"
                                    " 1N96* 1N97* 1N98* 2BZX* BZX* BZT* BZV* BZG* BZD* BZM* BZY*"
                                    " MM3Z* MM5Z* MMSZ* MMBZ* SMZ* SMAZ* CMZ* Z1SMA* Z2SMB* Z3SMC*"
                                    " ZMD* ZMM* ZMY* ZPD* ZPY* ZY* PZU* PZM* PDZ* UDZ* TZM* TZX* TZS*"
                                    " DDZ* KDZ* EDZ* GDZ* RLZ* PLZ* 1SMA* 1SMB* 3EZ* 1PMT* SZBZ* SZMM*"
                                    " SZ1SM* SZESD* SZSMF* SM5908* SD05* SD12C* SD15C* SD24C* SD36C* TSM24* "));
}

/* True for a pin of a connector that an obligation can name. */
static bool is_connector_pin(const CpRcCircuit *c, uint32_t pad)
{
    const CpBoardPad *item = cp_rc_pad_of(c, pad);
    return (bool)(cp_rc_class_of(c, item->footprint) == CP_RC_PART_CONNECTOR && item->number.len > 0U);
}

static bool has_connector(const CpRcCircuit *c, uint32_t net)
{
    uint32_t pads = cp_rc_net_pads(c, net);
    for (uint32_t i = 0U; i < pads; ++i) {
        if (is_connector_pin(c, cp_rc_net_pad(c, net, i))) {
            return true;
        }
    }
    return false;
}

/* Record the pins of the connectors on a net. number is that of the line. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void prove_connectors(CpRcCircuit *c, uint32_t net, uint32_t number)
{
    size_t count = 0U;
    uint32_t pads = cp_rc_net_pads(c, net);
    for (uint32_t i = 0U; i < pads && count <= (size_t)CONNECTOR_PINS; ++i) {
        uint32_t pad = cp_rc_net_pad(c, net, i);
        if (!is_connector_pin(c, pad)) {
            continue;
        }
        if (count < (size_t)CONNECTOR_PINS) {
            cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_CONNECTOR + number, cp_rc_item_pad(pad));
        } else {
            cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_MORE + number, cp_rc_item_net(net));
        }
        count++;
    }
}

/* Get the next net of the part that is not ground, in the order of its pads. */
static uint32_t next_line(const CpRcCircuit *c, uint32_t part, uint32_t *at)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    while (*at < fp->pad_count) {
        uint32_t pad = fp->first_pad + *at;
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        (*at)++;
        if (cp_rc_net_real(c, net) && cp_rc_net_class(c, net) != CP_RC_NET_GROUND
            && cp_rc_part_pad_on(c, part, net) == pad) {
            return net;
        }
    }
    return CP_BOARD_NONE;
}

/* Record the pads of the part on a net. number is that of the line. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void prove_part_pads(CpRcCircuit *c, uint32_t part, uint32_t net, uint32_t number)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        if (cp_rc_pad_of(c, pad)->net == net) {
            cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_PAD + number, cp_rc_item_pad(pad));
        }
    }
}

/* Record the pads of the part and of the connectors for each protected line. Return the number
 * of these lines. */
static uint32_t prove_lines(CpRcCircuit *c, uint32_t part)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    uint32_t count = 0U;
    uint32_t at = 0U;
    uint32_t net = next_line(c, part, &at);
    for (uint32_t i = 0U; i < fp->pad_count && net != CP_BOARD_NONE; ++i) {
        if (has_connector(c, net)) {
            prove_part_pads(c, part, net, count);
            prove_connectors(c, net, count);
            count++;
        }
        net = next_line(c, part, &at);
    }
    return count;
}

/* Propose the obligations of the line with this number. */
static void propose_line(CpRcCircuit *c, uint32_t number)
{
    const CpRcItem more = cp_rc_proven_object(c, (uint32_t)CP_RC_SLOT_MORE + number);
    if (more.index != CP_BOARD_NONE) {
        cp_rc_match_missing(c, "$1 has more connector pins than the obligations name.", more);
    }
    cp_rc_draft_begin(c);
    cp_rc_draft_proven(c, CP_OBL_ROLE_SUBJECT, (uint32_t)CP_RC_SLOT_PAD + number);
    cp_rc_draft_proven(c, CP_OBL_ROLE_SERVES, (uint32_t)CP_RC_SLOT_CONNECTOR + number);
    cp_rc_draft_propose(c, CP_OBL_PROTECTION_CONNECTOR_DISTANCE,
                        "The protection part is close to the connector.");
    cp_rc_draft_propose(c, CP_OBL_PROTECTION_PATH_ORDER,
                        "The path goes from the connector through the protection part to the circuit.");
    cp_rc_draft_propose(c, CP_OBL_PROTECTION_SIDE_BRANCH,
                        "The protection part is not on a side branch.");
    cp_rc_draft_propose(c, CP_OBL_PROTECTION_TRACE_WIDTH,
                        "The traces of the protection part are wide enough.");
}

/* Say why a protection part is only a possible match. */
static void protection_missing(CpRcCircuit *c, CpRcItem item, bool named, bool ground)
{
    static const uint32_t all = CP_RC_PROOF_NAME | CP_RC_PROOF_RETURN | CP_RC_PROOF_ENDS;
    if (!named) {
        cp_rc_match_lacks(c, all, "The name of $1 does not say that it is a protection part.", item);
    } else if (!ground) {
        cp_rc_match_lacks(c, all, "No pin of $1 connects to a ground net.", item);
    } else {
        cp_rc_match_lacks(c, all, "No net of $1 goes directly to a connector.", item);
    }
}

static void check_protection(CpRcCircuit *c, uint32_t part)
{
    CpRcItem item = cp_rc_item_part(part);
    uint32_t ground = cp_rc_ground_pad(c, part);
    uint32_t pads = cp_rc_part_of(c, part)->pad_count;
    uint32_t at = 0U;
    uint32_t line = CP_BOARD_NONE;
    uint32_t net = next_line(c, part, &at);
    for (uint32_t i = 0U; i < pads && net != CP_BOARD_NONE && line == CP_BOARD_NONE; ++i) {
        line = has_connector(c, net) ? net : CP_BOARD_NONE;
        net = next_line(c, part, &at);
    }
    bool named = (bool)(cp_rc_protection_name(c, part)
                        || cp_rc_class_of(c, part) == CP_RC_PART_VARISTOR);
    bool simple = (bool)(cp_rc_class_of(c, part) == CP_RC_PART_DIODE && line != CP_BOARD_NONE
                         && cp_rc_net_class(c, line) == CP_RC_NET_SIGNAL);
    if ((ground == CP_BOARD_NONE && !named) || (!named && !simple)
        || !cp_rc_match_begin(c, CP_RECOG_PROTECTION, part, line)) {
        return;
    }
    if (named) {
        cp_rc_match_fact(c, "$1 has the name of a protection part.", item, item, item);
    }
    if (ground != CP_BOARD_NONE) {
        cp_rc_match_fact(c, "$1 connects to $2.", cp_rc_item_pad(ground),
                         cp_rc_item_net(cp_rc_pad_of(c, ground)->net), item);
    }
    if (line != CP_BOARD_NONE) {
        cp_rc_match_fact(c, "$1 goes from $2 to a connector.", cp_rc_item_net(line), item, item);
    }
    if (!named || line == CP_BOARD_NONE || ground == CP_BOARD_NONE) {
        protection_missing(c, item, named, (bool)(ground != CP_BOARD_NONE));
    }
    cp_rc_match_prove(c, CP_RC_PROOF_NAME, named);
    cp_rc_match_prove(c, CP_RC_PROOF_RETURN, (bool)(ground != CP_BOARD_NONE));
    cp_rc_match_prove(c, CP_RC_PROOF_ENDS, (bool)(line != CP_BOARD_NONE));
    if (ground != CP_BOARD_NONE) {
        cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_GROUND_PAD, cp_rc_item_pad(ground));
        cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_PLANE, cp_rc_item_net(cp_rc_pad_of(c, ground)->net));
    }
    const uint32_t lines = prove_lines(c, part);
    if (!cp_rc_match_certain(c, CP_RC_LIST_PROTECTION)) {
        return;
    }
    for (uint32_t i = 0U; i < lines; ++i) {
        propose_line(c, i);
    }
    cp_rc_draft_begin(c);
    cp_rc_draft_proven(c, CP_OBL_ROLE_SUBJECT, (uint32_t)CP_RC_SLOT_GROUND_PAD);
    cp_rc_draft_proven(c, CP_OBL_ROLE_REFERENCE, (uint32_t)CP_RC_SLOT_PLANE);
    cp_rc_draft_propose(c, CP_OBL_PROTECTION_GROUND_VIA_DISTANCE,
                        "The ground pad of the protection part is close to its via.");
}

/* The nets of a choke with two windings. */
typedef struct {
    uint32_t nets[CHOKE_NETS];
    size_t count;
    size_t other; /* The net on the side of the first one. */
} ChokeNets;

/* Collect the nets of the choke. A choke can also have a pin to ground, but in a
 * supply the ground can be one of its four nets. */
static size_t choke_nets(const CpRcCircuit *c, uint32_t part, bool grounds, ChokeNets *n)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    n->count = 0U;
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        bool known = (bool)(!cp_rc_net_real(c, net)
                            || (!grounds && cp_rc_net_class(c, net) == CP_RC_NET_GROUND));
        for (size_t i = 0U; i < n->count && i < (size_t)CHOKE_NETS && !known; ++i) {
            known = (bool)(n->nets[i] == net);
        }
        if (known) {
            continue;
        }
        if (n->count == (size_t)CHOKE_NETS) {
            return n->count + 1U;
        }
        n->nets[n->count] = net;
        n->count++;
    }
    return n->count;
}

/* True if the names say that the nets are a pair. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool pair_names(const CpRcCircuit *c, uint32_t left, uint32_t right)
{
    char a[CP_NAME_CAP];
    char b[CP_NAME_CAP];
    char name[CP_NAME_CAP];
    cp_rc_circuit_upper(c, c->board->nets[left].name, name);
    bool read = cp_rc_name_net(a, sizeof a, name);
    cp_rc_circuit_upper(c, c->board->nets[right].name, name);
    return (bool)(read && cp_rc_name_net(b, sizeof b, name)
                  && (cp_rc_name_pair(a, b) || cp_rc_name_pair(b, a)));
}

/* True if the two nets are on one side of the choke: their names are a pair, or
 * another part has pads on both of them. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool same_side(const CpRcCircuit *c, uint32_t choke, uint32_t left, uint32_t right)
{
    bool swap = (bool)(cp_rc_net_pads(c, left) > cp_rc_net_pads(c, right));
    uint32_t from = swap ? right : left;
    uint32_t to = swap ? left : right;
    uint32_t pads = cp_rc_net_pads(c, from);
    bool found = pair_names(c, left, right);
    for (uint32_t i = 0U; i < pads && !found; ++i) {
        uint32_t part = cp_rc_pad_of(c, cp_rc_net_pad(c, from, i))->footprint;
        found = (bool)(part != choke && part != CP_BOARD_NONE
                       && cp_rc_part_pad_on(c, part, to) != CP_BOARD_NONE);
    }
    return found;
}

/* Find the two sides of a choke. Return false if nothing shows them, or if two
 * answers are possible. */
static bool find_choke_sides(const CpRcCircuit *c, uint32_t part, ChokeNets *n)
{
    size_t found = 0U;
    if (choke_nets(c, part, true, n) != (size_t)CHOKE_NETS
        && choke_nets(c, part, false, n) != (size_t)CHOKE_NETS) {
        return false;
    }
    for (size_t k = 1U; k < (size_t)CHOKE_NETS; ++k) {
        size_t a = k == 1U ? 2U : 1U;
        size_t b = k == 3U ? 2U : 3U;
        if (same_side(c, part, n->nets[0], n->nets[k]) || same_side(c, part, n->nets[a], n->nets[b])) {
            n->other = k;
            found++;
        }
    }
    return (bool)(found == 1U);
}

/* Record the pads of the two sides. The number of the slot is the place of the pad. */
static void prove_choke(CpRcCircuit *c, uint32_t part, const ChokeNets *n)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    for (uint32_t at = 0U; at < fp->pad_count; ++at) {
        uint32_t net = cp_rc_pad_of(c, fp->first_pad + at)->net;
        bool first = (bool)(net == n->nets[0] || net == n->nets[n->other]);
        bool any = first;
        for (size_t i = 0U; i < (size_t)CHOKE_NETS && !any; ++i) {
            any = (bool)(net == n->nets[i]);
        }
        if (any) {
            cp_rc_prove_object(c, (first ? (uint32_t)CP_RC_SLOT_PAD : (uint32_t)CP_RC_SLOT_SERVED) + at,
                               cp_rc_item_pad(fp->first_pad + at));
        }
    }
}

static void check_choke(CpRcCircuit *c, uint32_t part)
{
    ChokeNets n = {{CP_BOARD_NONE, CP_BOARD_NONE, CP_BOARD_NONE, CP_BOARD_NONE}, 0U, 0U};
    CpRcItem item = cp_rc_item_part(part);
    if (!cp_rc_match_begin(c, CP_RECOG_PROTECTION, part, CP_BOARD_NONE)) {
        return;
    }
    cp_rc_match_fact(c, "$1 has the name of a common-mode choke and at least four pads.", item,
                     item, item);
    bool sides = find_choke_sides(c, part, &n);
    if (!sides) {
        cp_rc_match_lacks(c, CP_RC_PROOF_SIDES, "The nets of $1 do not show which pins are on one side.", item);
    }
    cp_rc_match_prove(c, CP_RC_PROOF_NAME, true); /* The class of the part comes from its name. */
    cp_rc_match_prove(c, CP_RC_PROOF_SIDES, sides);
    if (sides) {
        prove_choke(c, part, &n);
    }
    if (!cp_rc_match_certain(c, CP_RC_LIST_CHOKE)) {
        return;
    }
    cp_rc_match_fact(c, "$1 and $2 are on one side.", cp_rc_item_net(n.nets[0]),
                     cp_rc_item_net(n.nets[n.other]), item);
    cp_rc_draft_begin(c);
    for (uint32_t at = 0U; at < cp_rc_part_of(c, part)->pad_count; ++at) {
        cp_rc_draft_proven(c, CP_OBL_ROLE_SUBJECT, (uint32_t)CP_RC_SLOT_PAD + at);
        cp_rc_draft_proven(c, CP_OBL_ROLE_SERVES, (uint32_t)CP_RC_SLOT_SERVED + at);
    }
    cp_rc_draft_propose(c, CP_OBL_PROTECTION_FILTER_COUPLING,
                        "No copper beneath the choke couples its two sides.");
}

void cp_rc_find_protection(CpRcCircuit *c)
{
    for (uint32_t n = 0U; n < c->board->counts.footprints && !c->failed; ++n) {
        uint32_t part = cp_rc_part_at(c, n);
        CpRcPartClass type = cp_rc_class_of(c, part);
        if (type == CP_RC_PART_CHOKE) {
            check_choke(c, part);
        } else if (type == CP_RC_PART_DIODE || type == CP_RC_PART_IC
                   || type == CP_RC_PART_VARISTOR || type == CP_RC_PART_OTHER) {
            check_protection(c, part);
        }
    }
}

/* ---- Isolation --------------------------------------------------------- */

/* What shows the two sides of a part. */
typedef enum {
    SIDES_ROWS = 0,    /* Two rows of pads. */
    SIDES_GROUNDS = 1, /* A supply module with two grounds. Its pads have no side. */
    SIDES_MAINS = 2,   /* The names of the mains pins of a supply module. */
    SIDES_COIL = 3,    /* The coil of a relay. */
    SIDES_UNCLEAR = 4  /* A relay, but nothing shows its coil. */
} SideRule;

/* A part whose pads are on two sides that share no net. */
typedef struct {
    uint32_t part;
    SideRule rule;
    uint64_t second;  /* One bit for each pad on side 1, from the first pad. */
    uint64_t neither; /* Pads on no side, such as the earth pin of a module. */
    uint32_t ground[2];
    uint32_t net[2];  /* The ground, or else the net with the most pads. */
    size_t pads[2];
    bool named;       /* The name or class of an isolation part. */
    bool unnamed;     /* Only its ground pins show that it can isolate. */
    bool many;        /* A supply with more than two grounds and no clear sides. */
    bool line;        /* The rows of its pads do not show its two sides. */
} Barrier;

/* The names of the common series of optocouplers, digital isolators and
 * solid-state relays. Many symbols of such parts have no pin names. */
static bool isolator_name(const CpRcCircuit *c, uint32_t part)
{
    char value[CP_NAME_CAP];
    cp_rc_circuit_upper(c, cp_rc_part_of(c, part)->value, value);
    return (bool)(strncmp(value, "CA-IS", 5U) == 0 || cp_rc_part_has(c, part,
        " OPTO* ISOLAT* ISO* PHOTOCOUPLER* 1EDB* 1EDC* 1EDI* 2EDB* 2EDF* 2EDR* 2EDS* 4N2* 4N3* "
        "6N13* ACNT* ACNW* ACPL* ADN465* ADUM* AMC110* AMC120* AMC13*"
        " AMC33* AQH* AQV* AQY* ASSR* CNY17* CPC1* CPC2* EL302* EL306* EL81* EL82* EL84* FOD* FODM*"
        " H11A* H11L* HCNR* HCNW* HCPL* IL300* ILD1* ILD2* ILD5* ILD6* ILD7* ILQ* LAA1* LBB1* LCA1* LCC1*"
        " LOC11* LTV* MID400* MOC3* MOC8* MOCD* NCD57000* NCD57001* NCD5708* NCD5709* NCD572* "
        "NCD573* NCD575* NCP515* NCV515* NSI66* NSI68* NSI81* NSI82* NSL* PC35* PC3H* PC81* PC82* PC83* PC84* "
        "PS2501*"
        " PS2505* PS2561* PS2701* PS2801* PS2805* PS2811* PS88* S102S* S112S* S116S* S202S* S212S*"
        " S216S* SFH6* SI82* SI84* SI86* SI87* STGAP* TCET* TCLT* TCMT* TIL11* TLP* UCC2022* "
        "UCC2052* UCC215* UCC217* UCC2122* UCC2152* UCC2154* UCC2175* UCC2331* UCC2351* UCC53* "
        "UCC58* VO06* VO26* VO46* VO61*"
        " VOA3* VOS6* VTL5* "));
}

static uint64_t pad_bit(const CpRcCircuit *c, const Barrier *b, uint32_t pad)
{
    return UINT64_C(1) << ((pad - cp_rc_part_of(c, b->part)->first_pad) % (uint32_t)SIDE_PADS_MAX);
}

static size_t side_of(const CpRcCircuit *c, const Barrier *b, uint32_t pad)
{
    return (b->second & pad_bit(c, b, pad)) != 0U ? 1U : 0U;
}

/* True for a pad on one of the two sides with a connection. */
static bool has_side(const CpRcCircuit *c, const Barrier *b, uint32_t pad)
{
    return (bool)((b->neither & pad_bit(c, b, pad)) == 0U
                  && cp_rc_net_real(c, cp_rc_pad_of(c, pad)->net));
}

/* The place of a pad in one direction of its part. */
static int64_t pad_place(const CpRcCircuit *c, uint32_t pad, bool vertical)
{
    CpBoardPoint own = cp_rc_pad_own(c, pad);
    return vertical ? own.y : own.x;
}

/* The distance from a place to the next pads in one direction, or 0. */
static int64_t gap_after(const CpRcCircuit *c, const CpBoardFootprint *fp, int64_t from, bool vertical)
{
    int64_t next = INT64_MAX;
    for (uint32_t k = 0U; k < fp->pad_count; ++k) {
        int64_t at = pad_place(c, fp->first_pad + k, vertical);
        next = at > from && at < next ? at : next;
    }
    return next == INT64_MAX ? 0 : next - from;
}

/* Find the widest gap between two rows of pads. The side with the first pad is
 * side 0, also if the part is on the back of the board, where KiCad mirrors
 * it. If all pads are in one line with equal gaps, no gap shows the sides. */
static bool find_rows(const CpRcCircuit *c, Barrier *b)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, b->part);
    int64_t widest = 0;
    int64_t start = 0;
    bool rows = false;
    for (uint32_t i = 0U; i < fp->pad_count * 2U; ++i) {
        bool vertical = (bool)(i >= fp->pad_count);
        int64_t from = pad_place(c, fp->first_pad + i % fp->pad_count, vertical);
        int64_t gap = gap_after(c, fp, from, vertical);
        if (gap > widest) {
            widest = gap;
            rows = vertical;
            start = from;
        }
    }
    b->line = false;
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        int64_t from = pad_place(c, pad, rows);
        b->line = (bool)(b->line || (from != start && widest >= (int64_t)SIDE_GAP
                                     && gap_after(c, fp, from, rows) > widest / 4 * 3));
    }
    int64_t split = start + widest / 2;
    CpBoardPoint first = cp_rc_pad_own(c, fp->first_pad);
    bool swapped = (bool)((rows ? first.y : first.x) >= split);
    b->second = 0U;
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        CpBoardPoint at = cp_rc_pad_own(c, pad);
        if ((bool)((rows ? at.y : at.x) >= split) != swapped) {
            b->second |= pad_bit(c, b, pad);
        }
    }
    return (bool)(widest >= (int64_t)SIDE_GAP);
}

/* A supply module for the mains: the names of its pins show the two sides. */
static bool find_mains(const CpRcCircuit *c, Barrier *b)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, b->part);
    size_t mains = 0U;
    size_t others = 0U;
    bool certain = false; /* A pin such as "AC/L" is not on a bridge rectifier. */
    bool line = false;
    bool output = false;
    char name[CP_NAME_CAP];
    cp_rc_circuit_upper(c, cp_rc_part_of(c, b->part)->value, name);
    bool named = (bool)(cp_rc_part_has(c, b->part, " CONVERTER* ACDC* ")
                        || cp_rc_name_contains(name, "AC-DC") || cp_rc_name_contains(name, "AC/DC"));
    b->second = 0U;
    b->neither = 0U;
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        cp_rc_pad_function(c, pad, name);
        bool wire = cp_rc_name_has(name, " L N ");
        bool alternating = cp_rc_name_has(name, " AC AC1 AC2 ACL ACN ");
        certain = (bool)(certain || (wire && alternating));
        line = (bool)(line || (wire && (cp_rc_pad_bits(c, pad) & (uint32_t)CP_RC_PIN_MAINS) != 0U));
        output = (bool)(output || cp_rc_name_has(name, " DC+ DC- "));
        if (cp_rc_name_has(name, " FG PE EARTH SHIELD CASE ")) {
            b->neither |= pad_bit(c, b, pad);
        } else if (wire || alternating || cp_rc_name_has(name, " CAP ")) {
            mains++;
        } else {
            b->second |= pad_bit(c, b, pad);
            others++;
        }
    }
    /* A bridge rectifier can have the same pins. */
    certain = (bool)(certain || (line && output && !cp_rc_reference_has(c, b->part, " BR DB ")));
    return (bool)((named || certain) && mains >= 2U && others > 0U);
}

/* True for a net with a transistor or an IC, which can switch a coil. The rules do not examine a
 * net with many pads, so it can have one. */
static bool has_driver(const CpRcCircuit *c, uint32_t net)
{
    uint32_t pads = cp_rc_net_class(c, net) == CP_RC_NET_SIGNAL ? cp_rc_net_pads(c, net) : 0U;
    if (pads > (uint32_t)COIL_NET_PADS) {
        return true;
    }
    for (uint32_t i = 0U; i < pads; ++i) {
        CpRcPartClass type = cp_rc_class_of(c, cp_rc_pad_of(c, cp_rc_net_pad(c, net, i))->footprint);
        if (type == CP_RC_PART_TRANSISTOR || type == CP_RC_PART_IC) {
            return true;
        }
    }
    return false;
}

/* The other pad of the relay behind the diode of a coil, or CP_BOARD_NONE. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static uint32_t across_diode(const CpRcCircuit *c, uint32_t relay, uint32_t net)
{
    uint32_t pads = cp_rc_net_pads(c, net);
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t part = cp_rc_pad_of(c, cp_rc_net_pad(c, net, i))->footprint;
        uint32_t other = cp_rc_class_of(c, part) == CP_RC_PART_DIODE
            ? cp_rc_part_across(c, part, net) : CP_BOARD_NONE;
        if (other != CP_BOARD_NONE && cp_rc_part_pad_on(c, relay, other) != CP_BOARD_NONE) {
            return other;
        }
    }
    return CP_BOARD_NONE;
}

/* What is on the nets of a relay. */
typedef struct {
    uint32_t driven;  /* The last net with a transistor or an IC. */
    uint32_t supply;  /* The last supply net or ground. */
    uint32_t pair[2]; /* The last two nets with a driver and a diode between them. */
    size_t driven_count;
    size_t supply_count;
    size_t pair_count;
} CoilNets;

/* Two driven nets with a diode between them are one pair. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void add_diode_pair(CoilNets *nets, uint32_t net, uint32_t other)
{
    if (other != CP_BOARD_NONE && (nets->pair_count == 0U || other != nets->pair[0])) {
        nets->pair[0] = net;
        nets->pair[1] = other;
        nets->pair_count++;
    }
}

static void look_at_relay(const CpRcCircuit *c, uint32_t part, CoilNets *nets)
{
    static const CoilNets empty = {CP_BOARD_NONE, CP_BOARD_NONE, {CP_BOARD_NONE, CP_BOARD_NONE},
                                   0U, 0U, 0U};
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    *nets = empty;
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        if (!cp_rc_net_real(c, net)) {
            continue;
        }
        if (cp_rc_net_class(c, net) != CP_RC_NET_SIGNAL) {
            nets->supply = net;
            nets->supply_count++;
        } else if (has_driver(c, net)) {
            uint32_t other = across_diode(c, part, net);
            nets->driven = net;
            nets->driven_count++;
            add_diode_pair(nets, net, other);
        }
    }
}

/* Find the coil of a relay: by its names, by its diode, or by its driver and
 * its supply. The place of the pads does not show it. */
static bool find_coil(const CpRcCircuit *c, Barrier *b)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, b->part);
    size_t coil = 0U;
    CoilNets nets;
    b->second = 0U;
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        char name[CP_NAME_CAP];
        char number[CP_NAME_CAP];
        cp_rc_pad_function(c, pad, name);
        cp_rc_circuit_upper(c, cp_rc_pad_of(c, pad)->number, number);
        if (cp_rc_name_has(name, " A1 A2 A3 COIL* ") || cp_rc_name_has(number, " A1 A2 A3 ")) {
            coil++;
        } else {
            b->second |= pad_bit(c, b, pad);
        }
    }
    if (coil >= 2U) {
        return true;
    }
    look_at_relay(c, b->part, &nets);
    if (nets.pair_count != 1U && (nets.driven_count != 1U || nets.supply_count != 1U)) {
        return false;
    }
    const uint32_t ends[2] = {nets.pair_count == 1U ? nets.pair[0] : nets.driven,
                              nets.pair_count == 1U ? nets.pair[1] : nets.supply};
    b->second = 0U;
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        if (net != ends[0] && net != ends[1]) {
            b->second |= pad_bit(c, b, pad);
        } else if (coil < 2U) {
            coil++;
        } else {
            /* A contact on a net of the coil: only one side. */
            b->second = 0U;
            return true;
        }
    }
    return true;
}

/* True if a pad before this one has the same net on the other side. */
static bool on_both_sides(const CpRcCircuit *c, const Barrier *b, uint32_t pad)
{
    uint32_t net = cp_rc_pad_of(c, pad)->net;
    size_t side = side_of(c, b, pad);
    for (uint32_t k = cp_rc_part_of(c, b->part)->first_pad; k < pad; ++k) {
        if (cp_rc_pad_of(c, k)->net == net && has_side(c, b, k) && side_of(c, b, k) != side) {
            return true;
        }
    }
    return false;
}

/* The net that names a side: ground, or else a supply, or else the net with the
 * most pads, or else the first name. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool names_side_better(const CpRcCircuit *c, uint32_t net, uint32_t best)
{
    static const unsigned rank[] = {0U, 2U, 1U}; /* By CpRcNetClass. */
    if (best == CP_BOARD_NONE) {
        return true;
    }
    unsigned own = rank[(size_t)cp_rc_net_class(c, net)];
    unsigned other = rank[(size_t)cp_rc_net_class(c, best)];
    uint32_t pads = cp_rc_net_pads(c, net);
    uint32_t most = cp_rc_net_pads(c, best);
    if (own != other || pads != most) {
        return (bool)(own > other || (own == other && pads > most));
    }
    return cp_rc_net_before(c, net, best);
}

static bool look_at_sides(const CpRcCircuit *c, Barrier *b)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, b->part);
    for (uint32_t i = 0U; i < fp->pad_count; ++i) {
        uint32_t pad = fp->first_pad + i;
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        if (!has_side(c, b, pad)) {
            continue;
        }
        size_t side = side_of(c, b, pad);
        if (on_both_sides(c, b, pad)) {
            return false;
        }
        b->pads[side]++;
        if (cp_rc_net_class(c, net) == CP_RC_NET_GROUND) {
            b->ground[side] = net;
        }
        if (names_side_better(c, net, b->net[side])) {
            b->net[side] = net;
        }
    }
    for (size_t side = 0U; side < 2U; ++side) {
        if (b->ground[side] != CP_BOARD_NONE) {
            b->net[side] = b->ground[side];
        }
    }
    return (bool)(b->pads[0] > 0U && b->pads[1] > 0U);
}

/* Get the first two ground nets of the part. Return the number of ground nets,
 * up to three. */
static size_t find_grounds(const CpRcCircuit *c, uint32_t part, uint32_t grounds[2])
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    size_t count = 0U;
    grounds[0] = CP_BOARD_NONE;
    grounds[1] = CP_BOARD_NONE;
    for (uint32_t i = 0U; i < fp->pad_count && count < 3U; ++i) {
        uint32_t net = cp_rc_pad_of(c, fp->first_pad + i)->net;
        if (cp_rc_net_class(c, net) != CP_RC_NET_GROUND || net == grounds[0] || net == grounds[1]) {
            continue;
        }
        if (count < 2U) {
            grounds[count] = net;
        }
        count++;
    }
    return count;
}

/* An IC or module with more than one ground net can be an isolation part that no
 * rule knows. It is not evidence that its grounds are connected. */
static bool many_grounds(const CpRcCircuit *c, uint32_t part)
{
    uint32_t grounds[2];
    CpRcPartClass type = cp_rc_class_of(c, part);
    return (bool)((type == CP_RC_PART_IC || type == CP_RC_PART_OTHER)
                  && find_grounds(c, part, grounds) > 1U);
}

/* Common series of small isolated supplies. */
static const char supply_series[] =
    " A0505* A1205* A1212* A2405* B0303* B0305* B0503* B0505* B0509* B0512* B0515* B1205* B1212*"
    " B2405* E0505* F0505* G0505* IB0505* CRE1* MEE* MEV* MGJ* NMA* NME* NMV* NTE03* NTE05* NTE1205* NTE1212* NXE* NXJ*"
    " TMA0* TMA1* TMA2* TEN3* TEN5* TEN6* TEN8* R05P* R12P* R24P* R1S* RB05* RO05* ";

/* The part has the name of a supply module. A module has its transistors and its
 * inductor inside, so an IC with a switch pin is another converter. */
static bool supply_name(const CpRcCircuit *c, uint32_t part)
{
    char value[CP_NAME_CAP];
    CpRcPartClass type = cp_rc_class_of(c, part);
    cp_rc_circuit_upper(c, cp_rc_part_of(c, part)->value, value);
    bool spaced = (bool)(strncmp(value, "TEN ", 4U) == 0 || strncmp(value, "TMA ", 4U) == 0);
    return (bool)((type == CP_RC_PART_IC || type == CP_RC_PART_OTHER)
                  && cp_rc_part_pin(c, part, (uint32_t)CP_RC_PIN_SWITCH, 0U) == CP_BOARD_NONE
                  && (cp_rc_part_has(c, part, " CONVERTER* DCDC* ")
                      || cp_rc_part_has(c, part, supply_series)
                      || spaced || cp_rc_name_contains(value, "DC-DC")
                      || cp_rc_name_contains(value, "DC/DC")));
}

/* A supply module with two ground nets, such as an isolated DC/DC converter. Its
 * two rows of pads do not show the two sides: all pads can be in one line, or the
 * input can be at one end of the two rows. */
static bool find_supply(const CpRcCircuit *c, Barrier *b, bool named)
{
    uint32_t grounds[2];
    bool supply = (bool)(named && find_grounds(c, b->part, grounds) == 2U);
    b->named = supply;
    b->rule = supply ? SIDES_GROUNDS : b->rule;
    /* The rows of the part can still show its sides, so keep its nets as they are. */
    b->net[0] = supply ? grounds[0] : b->net[0];
    b->net[1] = supply ? grounds[1] : b->net[1];
    return supply;
}

/* A supply module with more than two ground nets, such as one with two outputs.
 * Its rows do not show its sides, so it is only a possible match. */
static bool find_many(const CpRcCircuit *c, Barrier *b)
{
    b->many = (bool)(find_grounds(c, b->part, b->net) > 2U);
    b->named = b->many;
    b->unnamed = b->many;
    b->rule = b->many ? SIDES_GROUNDS : b->rule;
    return b->many;
}

/* True if a pin of the part on the net has the name of a ground, or a negative name
 * such as "-VIN" or "VOUT-". */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool names_ground(const CpRcCircuit *c, uint32_t part, uint32_t net)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    char name[CP_NAME_CAP];
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        cp_rc_pad_function(c, pad, name);
        size_t len = cp_rc_name_length(name);
        bool negative = (bool)(len > 1U && (name[0] == '-' || name[len - 1U] == '-'));
        if (cp_rc_pad_of(c, pad)->net == net
            && (negative || (cp_rc_pad_bits(c, pad) & (uint32_t)CP_RC_PIN_GROUND) != 0U)) {
            return true;
        }
    }
    return false;
}

/* True if a capacitor connects the two nets. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool has_capacitor(const CpRcCircuit *c, uint32_t net, uint32_t ground)
{
    uint32_t pads = cp_rc_net_pads(c, net);
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t part = cp_rc_pad_of(c, cp_rc_net_pad(c, net, i))->footprint;
        if (cp_rc_class_of(c, part) == CP_RC_PART_CAPACITOR
            && cp_rc_part_across(c, part, net) == ground) {
            return true;
        }
    }
    return false;
}

/* True if a capacitor connects a net of one side to the ground of the other side. It
 * shows that the two rows are not the two sides, because each side has its own
 * capacitors. A capacitor between the two grounds shows nothing. */
static bool feeds_across(const CpRcCircuit *c, const Barrier *b)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, b->part);
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        uint32_t ground = b->ground[1U - side_of(c, b, pad)];
        if (has_side(c, b, pad) && ground != CP_BOARD_NONE
            && cp_rc_net_class(c, net) != CP_RC_NET_GROUND && has_capacitor(c, net, ground)) {
            return true;
        }
    }
    return false;
}

/* True if each row has its own supply: a capacitor connects a net of the row to the
 * ground of the same row. This shows that the rows are the two sides of a part whose
 * name does not say that it isolates. */
static bool feeds_each(const CpRcCircuit *c, const Barrier *b)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, b->part);
    bool feeds[2] = {false, false};
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        size_t side = side_of(c, b, pad);
        if (!feeds[side] && has_side(c, b, pad) && b->ground[side] != CP_BOARD_NONE
            && cp_rc_net_class(c, net) != CP_RC_NET_GROUND) {
            feeds[side] = has_capacitor(c, net, b->ground[side]);
        }
    }
    return (bool)(feeds[0] && feeds[1]);
}

/* True if the names of the pins show that the two rows are not the two sides: a row has
 * the input and the output of a supply. */
static bool mixes_names(const CpRcCircuit *c, const Barrier *b)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, b->part);
    char name[CP_NAME_CAP];
    bool in[2] = {false, false};
    bool out[2] = {false, false};
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        size_t side = side_of(c, b, pad);
        cp_rc_pad_function(c, pad, name);
        if (has_side(c, b, pad)) {
            in[side] = (bool)(in[side] || cp_rc_name_contains(name, "VIN")
                              || cp_rc_name_has(name, " IN IN+ VI VI+ "));
            out[side] = (bool)(out[side] || cp_rc_name_contains(name, "VOUT")
                               || cp_rc_name_has(name, " OUT OUT+ VO VO+ "));
        }
    }
    return (bool)((in[0] && out[0]) || (in[1] && out[1]));
}

/* An IC with two ground nets whose pads do not show its sides, such as a supply
 * module with four pins in one line. Its name does not say that it isolates. */
static bool find_line(const CpRcCircuit *c, Barrier *b)
{
    b->unnamed = (bool)(b->line && cp_rc_class_of(c, b->part) == CP_RC_PART_IC
                        && cp_rc_part_pin(c, b->part, (uint32_t)CP_RC_PIN_SWITCH, 0U) == CP_BOARD_NONE
                        && find_grounds(c, b->part, b->net) == 2U
                        && names_ground(c, b->part, b->net[0]) && names_ground(c, b->part, b->net[1]));
    b->rule = b->unnamed ? SIDES_GROUNDS : b->rule;
    return b->unnamed;
}

/* True if the two rows have the two ground nets, or if there are no two. */
static bool grounds_apart(const CpRcCircuit *c, const Barrier *b)
{
    uint32_t grounds[2];
    return (bool)(find_grounds(c, b->part, grounds) < 2U
                  || (b->ground[0] != CP_BOARD_NONE && b->ground[1] != CP_BOARD_NONE));
}

/* True if the ground pins of an IC are on different nets, on the two sides. An
 * isolated gate driver has such pins, and the ground of its output can be a
 * switch net. */
static bool ground_pins_apart(const CpRcCircuit *c, const Barrier *b)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, b->part);
    char name[CP_NAME_CAP];
    bool side[2] = {false, false};
    bool ground = false;
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        cp_rc_pad_function(c, pad, name);
        bool pin = (bool)((cp_rc_pad_bits(c, pad) & (uint32_t)CP_RC_PIN_GROUND) != 0U
                          || cp_rc_name_has(name, " VEE~ "));
        if (!pin || !has_side(c, b, pad) || cp_rc_net_class(c, net) == CP_RC_NET_SUPPLY) {
            continue;
        }
        side[side_of(c, b, pad)] = true;
        ground = (bool)(ground || cp_rc_net_class(c, net) == CP_RC_NET_GROUND);
    }
    return (bool)(side[0] && side[1] && ground
                  && cp_rc_class_of(c, b->part) == CP_RC_PART_IC);
}

/* An IC or module without any pin name, but with two rows of pads that share no
 * net, can be an isolation part that no rule knows. So it does not show that the
 * two sides are connected. */
static bool can_isolate(const CpRcCircuit *c, uint32_t part)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    CpRcPartClass type = cp_rc_class_of(c, part);
    Barrier b = {part, SIDES_ROWS, 0U, 0U, {CP_BOARD_NONE, CP_BOARD_NONE},
                 {CP_BOARD_NONE, CP_BOARD_NONE}, {0U, 0U}, false, false, false, false};
    if (type == CP_RC_PART_RELAY || many_grounds(c, part)) {
        return true;
    }
    if ((type != CP_RC_PART_IC && type != CP_RC_PART_OTHER)
        || fp->pad_count < (uint32_t)SIDE_PADS_MIN || fp->pad_count > (uint32_t)SIDE_PADS_MAX) {
        return false;
    }
    bool names = false;
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        names = (bool)(names || cp_rc_pad_of(c, pad)->function.len > 0U);
    }
    return (bool)(find_rows(c, &b) && look_at_sides(c, &b) && (!names || ground_pins_apart(c, &b)));
}

/* True for two grounds of one circuit, such as "AGND" and "DGND" at a converter
 * from analog to digital. They are usually connected at another place. */
static bool split_ground(const CpRcCircuit *c, const Barrier *b)
{
    char name[CP_NAME_CAP];
    for (size_t side = 0U; side < 2U; ++side) {
        cp_rc_net_label(c, b->ground[side], name);
        if (cp_rc_name_has(name, " AGND* DGND* SGND* PGND* GNDA* GNDD* GNDS GNDP* ")) {
            return true;
        }
    }
    return false;
}

/* True for a current sensor with an isolated path for the current: all pads of
 * the first or the second side have the names "IP+" and "IP-". */
static bool has_current_path(const CpRcCircuit *c, const Barrier *b)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, b->part);
    size_t path[2] = {0U, 0U};
    size_t others[2] = {0U, 0U};
    char name[CP_NAME_CAP];
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        cp_rc_pad_function(c, pad, name);
        size_t side = side_of(c, b, pad);
        if (cp_rc_name_has(name, " IP+ IP- ")) {
            path[side]++;
        } else {
            others[side]++;
        }
    }
    return (bool)((path[0] >= 2U && others[0] == 0U && path[1] == 0U)
                  || (path[1] >= 2U && others[1] == 0U && path[0] == 0U));
}

/* The two rows of an optocoupler, a transformer or another isolation part. */
static bool find_isolator(const CpRcCircuit *c, Barrier *b)
{
    CpRcPartClass type = cp_rc_class_of(c, b->part);
    bool isolated = (bool)((type == CP_RC_PART_IC || type == CP_RC_PART_OTHER)
                           && cp_rc_part_has(c, b->part, " ISOLAT* ISO* "));
    if (find_supply(c, b, supply_name(c, b->part))) {
        return true;
    }
    if (!find_rows(c, b) || !look_at_sides(c, b) || !grounds_apart(c, b)) {
        bool module = (bool)(isolated || supply_name(c, b->part));
        return (bool)(find_supply(c, b, isolated) || (module && find_many(c, b)) || find_line(c, b));
    }
    uint32_t anode = cp_rc_part_pin(c, b->part, (uint32_t)CP_RC_PIN_ANODE, 0U);
    uint32_t cathode = cp_rc_part_pin(c, b->part, (uint32_t)CP_RC_PIN_CATHODE, 0U);
    bool coupler = (bool)(type == CP_RC_PART_IC && anode != CP_BOARD_NONE
                          && cathode != CP_BOARD_NONE
                          && side_of(c, b, anode) == side_of(c, b, cathode));
    bool grounds = (bool)(b->ground[0] != CP_BOARD_NONE && b->ground[1] != CP_BOARD_NONE);
    b->named = (bool)(coupler || type == CP_RC_PART_TRANSFORMER || isolator_name(c, b->part)
                      || (type == CP_RC_PART_IC && has_current_path(c, b)));
    b->line = (bool)(b->line || (!b->named && (feeds_across(c, b) || mixes_names(c, b))));
    if (!b->named && b->line) {
        return find_line(c, b);
    }
    b->unnamed = (bool)(!b->named && (grounds ? type == CP_RC_PART_IC && (split_ground(c, b) || !feeds_each(c, b))
                                              : ground_pins_apart(c, b)));
    return (bool)(b->named || b->unnamed || (grounds && type == CP_RC_PART_IC));
}

static bool find_barrier(const CpRcCircuit *c, uint32_t part, Barrier *b)
{
    static const Barrier empty = {
        .ground = {CP_BOARD_NONE, CP_BOARD_NONE}, .net = {CP_BOARD_NONE, CP_BOARD_NONE}
    };
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    CpRcPartClass type = cp_rc_class_of(c, part);
    *b = empty;
    b->part = part;
    if ((type != CP_RC_PART_IC && type != CP_RC_PART_TRANSFORMER && type != CP_RC_PART_RELAY
         && type != CP_RC_PART_OTHER)
        || fp->pad_count < (uint32_t)SIDE_PADS_MIN || fp->pad_count > (uint32_t)SIDE_PADS_MAX) {
        return false;
    }
    if (type == CP_RC_PART_RELAY && !isolator_name(c, part)) {
        b->rule = find_coil(c, b) ? SIDES_COIL : SIDES_UNCLEAR;
        b->named = true;
        return (bool)((b->rule == SIDES_COIL || find_rows(c, b)) && look_at_sides(c, b));
    }
    if (type != CP_RC_PART_TRANSFORMER && find_mains(c, b)) {
        b->rule = SIDES_MAINS;
        b->named = true;
        return look_at_sides(c, b);
    }
    b->neither = 0U;
    return find_isolator(c, b);
}

/* The first net of the group of a net. Each step makes the way shorter. */
static uint32_t group_of(const CpRcCircuit *c, uint32_t *parent, uint32_t net)
{
    uint32_t at = net;
    for (uint32_t step = 0U; step < c->board->net_count && parent[at] != at; ++step) {
        parent[at] = parent[parent[at]];
        at = parent[at];
    }
    return at;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void join(const CpRcCircuit *c, uint32_t *parent, uint32_t left, uint32_t right)
{
    uint32_t a = group_of(c, parent, left);
    uint32_t b = group_of(c, parent, right);
    if (a < b) {
        parent[b] = a;
    } else {
        parent[a] = b;
    }
}

/* True if current can flow from one pad of the part to another. */
static bool conducts(const CpRcCircuit *c, uint32_t part)
{
    char value[CP_NAME_CAP];
    uint64_t micro = 0U;
    CpRcPartClass type = cp_rc_class_of(c, part);
    if (type == CP_RC_PART_CAPACITOR || type == CP_RC_PART_CONNECTOR
        || type == CP_RC_PART_NOT_FITTED) {
        return false;
    }
    return (bool)(type != CP_RC_PART_RESISTOR || !cp_rc_part_value(c, part, value)
                  || !cp_rc_value_ohms(value, &micro) || micro < BRIDGE_MICRO);
}

/* True if a side of the barrier has more than one ground net, such as the two
 * outputs of an isolated gate driver. The part does not connect them. */
static bool several_grounds(const CpRcCircuit *c, const Barrier *b, size_t side)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, b->part);
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        if (cp_rc_net_class(c, net) == CP_RC_NET_GROUND && net != b->ground[side]
            && has_side(c, b, pad) && side_of(c, b, pad) == side) {
            return true;
        }
    }
    return false;
}

/* Join the nets of a part in the table more. The two sides of a barrier stay
 * apart, and also the circuits of a side with more than one ground net. The table work has only the connections that are sure: not those in a
 * part that can be an isolation part. */
static void join_part(CpRcCircuit *c, uint32_t part)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    uint32_t first[2] = {CP_BOARD_NONE, CP_BOARD_NONE};
    Barrier barrier;
    if (!conducts(c, part)) {
        return;
    }
    bool split = find_barrier(c, part, &barrier);
    if (split && barrier.rule == SIDES_GROUNDS && barrier.named) {
        return;
    }
    split = (bool)(split && barrier.rule != SIDES_UNCLEAR && !barrier.unnamed);
    bool sure = (bool)(split || !can_isolate(c, part));
    bool several[2] = {(bool)(split && several_grounds(c, &barrier, 0U)),
                       (bool)(split && several_grounds(c, &barrier, 1U))};
    for (uint32_t i = 0U; i < fp->pad_count; ++i) {
        uint32_t net = cp_rc_pad_of(c, fp->first_pad + i)->net;
        if (!cp_rc_net_real(c, net) || (split && !has_side(c, &barrier, fp->first_pad + i))) {
            continue;
        }
        size_t side = split ? side_of(c, &barrier, fp->first_pad + i) : 0U;
        if (several[side]) {
            continue;
        }
        if (first[side] == CP_BOARD_NONE) {
            first[side] = net;
        } else {
            join(c, c->r->more, first[side], net);
            join(c, c->r->work, first[side], sure ? net : first[side]);
        }
    }
}

/* True if no net of one side connects to the other side through other parts. */
static bool separated(const CpRcCircuit *c, uint32_t *parent, const Barrier *b)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, b->part);
    if (b->rule == SIDES_GROUNDS) {
        return (bool)(group_of(c, parent, b->net[0]) != group_of(c, parent, b->net[1]));
    }
    for (uint32_t i = 0U; i < fp->pad_count; ++i) {
        uint32_t net = cp_rc_pad_of(c, fp->first_pad + i)->net;
        size_t other = 1U - side_of(c, b, fp->first_pad + i);
        if (has_side(c, b, fp->first_pad + i) && group_of(c, parent, net) == group_of(c, parent, b->net[other])) {
            return false;
        }
    }
    return true;
}

/* A barrier between two sides, with all parts that go across it. */
typedef struct {
    uint32_t net[2]; /* One net for each side, in the order of their names. */
    uint32_t parts[CROSSING_PARTS];
    size_t count;
    bool too_many;
} Crossing;

/* The net that names the side with this net. */
static uint32_t side_net(const CpRcCircuit *c, uint32_t *parent, uint32_t net)
{
    uint32_t group = group_of(c, parent, net);
    uint32_t best = net;
    for (uint32_t i = 0U; i < c->board->net_count; ++i) {
        if (cp_rc_net_real(c, i) && group_of(c, parent, i) == group
            && names_side_better(c, i, best)) {
            best = i;
        }
    }
    return best;
}

static void add_crossing(Crossing *x, uint32_t part)
{
    if (x->count >= (size_t)CROSSING_PARTS) {
        x->too_many = true;
        return;
    }
    x->parts[x->count] = part;
    x->count++;
}

/* Two optocouplers and a capacitor between the same two sides are one barrier.
 * The distance between the sides is only correct if all of them have it. */
static void find_crossing(const CpRcCircuit *c, uint32_t *parent, const uint32_t nets[2], Crossing *x)
{
    static const Crossing empty = {0};
    *x = empty;
    uint32_t first = side_net(c, parent, nets[0]);
    uint32_t second = side_net(c, parent, nets[1]);
    bool swap = cp_rc_net_before(c, second, first);
    x->net[0] = swap ? second : first;
    x->net[1] = swap ? first : second;
    first = group_of(c, parent, first);
    second = group_of(c, parent, second);
    for (uint32_t n = 0U; n < c->board->counts.footprints; ++n) {
        uint32_t part = cp_rc_part_at(c, n);
        const CpBoardFootprint *fp = cp_rc_part_of(c, part);
        bool on[2] = {false, false};
        for (uint32_t i = 0U; i < fp->pad_count; ++i) {
            uint32_t net = cp_rc_pad_of(c, fp->first_pad + i)->net;
            uint32_t group = net == CP_BOARD_NONE ? net : group_of(c, parent, net);
            on[0] = (bool)(on[0] || group == first);
            on[1] = (bool)(on[1] || group == second);
        }
        if (on[0] && on[1]) {
            add_crossing(x, part);
        }
    }
}

/* The circuits of the two sides: one net of each. */
typedef struct {
    uint32_t nets[2][SIDE_CIRCUITS];
    size_t count[2];
    bool too_many;
} Circuits;

/* The circuits of the two sides, and the barrier between each two of them. */
typedef struct {
    Circuits sides;
    Crossing x[SIDE_CIRCUITS * SIDE_CIRCUITS];
    size_t count;
} Barriers;

/* Find the circuits on each side of the barrier: the net that names the side, and
 * each other ground net that no part connects to it. */
static void find_circuits(const CpRcCircuit *c, uint32_t *parent, const Barrier *b, Circuits *sides)
{
    static const Circuits empty = {0};
    const CpBoardFootprint *fp = cp_rc_part_of(c, b->part);
    *sides = empty;
    for (size_t side = 0U; side < 2U; ++side) {
        sides->nets[side][0] = b->net[side];
        sides->count[side] = 1U;
    }
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        if (b->rule == SIDES_GROUNDS || !has_side(c, b, pad)
            || cp_rc_net_class(c, net) != CP_RC_NET_GROUND) {
            continue;
        }
        size_t side = side_of(c, b, pad);
        bool known = false;
        for (size_t i = 0U; i < sides->count[side]; ++i) {
            known = (bool)(known || group_of(c, parent, sides->nets[side][i]) == group_of(c, parent, net));
        }
        if (!known && sides->count[side] < (size_t)SIDE_CIRCUITS) {
            sides->nets[side][sides->count[side]] = net;
            sides->count[side]++;
        } else if (!known) {
            sides->too_many = true;
        }
    }
}

/* Propose the obligations between two circuits. number is that of the barrier. */
static void propose_barrier(CpRcCircuit *c, const Barrier *b, const Crossing *x, uint32_t number)
{
    if (x->too_many) {
        cp_rc_match_missing(c, "More parts go across the barrier at $1 than one obligation can name.",
                            cp_rc_item_part(b->part));
        return;
    }
    cp_rc_draft_begin(c);
    cp_rc_draft_proven(c, CP_OBL_ROLE_SUBJECT, (uint32_t)CP_RC_SLOT_PART + number);
    cp_rc_draft_proven(c, CP_OBL_ROLE_REFERENCE, (uint32_t)CP_RC_SLOT_PLANE + number);
    cp_rc_draft_propose(c, CP_OBL_ISOLATION_CLEARANCE, "The two sides are far apart through air.");
    cp_rc_draft_propose(c, CP_OBL_ISOLATION_CREEPAGE, "The two sides are far apart along the surface.");
    cp_rc_draft_propose(c, CP_OBL_ISOLATION_BRIDGES, "No copper is between the two sides on any layer.");
}

/* The contacts of a relay with two or more contact sets can be in different
 * circuits. The names do not show it, so sentences name the other nets. */
static void other_contacts(CpRcCircuit *c, const Barrier *b, const Crossing *x)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, b->part);
    uint32_t nets[CONTACT_NETS];
    size_t count = 0U;
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        uint32_t net = cp_rc_pad_of(c, pad)->net;
        bool known = (bool)(!has_side(c, b, pad) || side_of(c, b, pad) == 0U
                            || !cp_rc_net_real(c, net) || net == x->net[0] || net == x->net[1]);
        for (size_t i = 0U; i < count && !known; ++i) {
            known = (bool)(nets[i] == net);
        }
        if (!known && count < (size_t)CONTACT_NETS) {
            nets[count] = net;
            count++;
        }
    }
    for (size_t i = 0U; i < count && count >= (size_t)SECOND_CONTACT; ++i) {
        cp_rc_match_missing(c, "$1 is also at the contacts. If it belongs to another circuit, no obligation names its barrier.",
                            cp_rc_item_net(nets[i]));
    }
}

/* A ground of the part that its obligation does not name, because the net with
 * the most pads names a side. */
static void joined_grounds(CpRcCircuit *c, const Barrier *b, const Crossing *x)
{
    for (size_t side = 0U; side < 2U; ++side) {
        uint32_t own = b->ground[side];
        if (own != CP_BOARD_NONE && own != x->net[0] && own != x->net[1]) {
            cp_rc_match_missing(c, "A connector or another part joins $1 to another ground, so no obligation names the barrier between them.",
                                cp_rc_item_net(own));
        }
    }
}

/* Find the barrier between each two circuits, and record its parts and its two nets. */
static void prove_isolation(CpRcCircuit *c, const Barrier *b, Barriers *all)
{
    /* A connector joins its nets, unless it has pins on both sides. */
    uint32_t *parent = separated(c, c->r->wide, b) ? c->r->wide : c->r->more;
    const Circuits *sides = &all->sides;
    find_circuits(c, parent, b, &all->sides);
    all->count = sides->count[0] * sides->count[1];
    for (size_t i = 0U; i < all->count; ++i) {
        const uint32_t nets[2] = {sides->nets[0][i / sides->count[1]],
                                  sides->nets[1][i % sides->count[1]]};
        Crossing *x = &all->x[i];
        find_crossing(c, parent, nets, x);
        for (size_t k = 0U; k < x->count; ++k) {
            cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_PART + (uint32_t)i, cp_rc_item_part(x->parts[k]));
        }
        cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_PLANE + (uint32_t)i, cp_rc_item_net(x->net[0]));
        cp_rc_prove_object(c, (uint32_t)CP_RC_SLOT_PLANE + (uint32_t)i, cp_rc_item_net(x->net[1]));
    }
}

static void propose_isolation(CpRcCircuit *c, const Barrier *b, const Barriers *all)
{
    const size_t circuits = all->sides.count[0] + all->sides.count[1];
    if (all->sides.too_many) {
        cp_rc_match_missing(c, "$1 has more circuits on one side than its obligations name.",
                            cp_rc_item_part(b->part));
    } else if (circuits > 2U) {
        cp_rc_match_missing(c, "$1 connects to more than two circuits. Each of its obligations names only two of them.",
                            cp_rc_item_part(b->part));
    }
    for (size_t i = 0U; i < all->count; ++i) {
        propose_barrier(c, b, &all->x[i], (uint32_t)i);
        if (b->rule == SIDES_COIL) {
            other_contacts(c, b, &all->x[i]);
        }
        if (circuits == 2U) {
            joined_grounds(c, b, &all->x[i]);
        }
    }
}

static const char *side_fact(SideRule rule)
{
    switch (rule) {
    case SIDES_GROUNDS:
        return "Its pads connect to two grounds: $1 and $2.";
    case SIDES_MAINS:
        return "Its mains pins and its output pins have no common net: $1 and $2.";
    case SIDES_COIL:
        return "Its coil and its contacts have no common net: $1 and $2.";
    case SIDES_ROWS:
    case SIDES_UNCLEAR:
    default:
        return "Its pads are in two rows without a common net: $1 and $2.";
    }
}

static void check_isolation(CpRcCircuit *c, uint32_t part)
{
    Barrier b;
    Barriers all = {0};
    CpRcItem item = cp_rc_item_part(part);
    if (!find_barrier(c, part, &b)) {
        return;
    }
    bool clear = (bool)(b.rule != SIDES_UNCLEAR && !b.unnamed);
    bool apart = (bool)(clear && separated(c, c->r->more, &b));
    bool unsure = (bool)(!apart && separated(c, c->r->work, &b));
    bool known = (bool)(b.named || (b.unnamed && b.rule != SIDES_GROUNDS));
    if ((!apart && !unsure && !known) || !cp_rc_match_begin(c, CP_RECOG_ISOLATION, part, CP_BOARD_NONE)) {
        return;
    }
    if (b.named) {
        cp_rc_match_fact(c, "$1 has the name or the pins of an isolation part.", item, item, item);
    }
    cp_rc_match_fact(c, side_fact(b.rule), cp_rc_item_net(b.net[0]), cp_rc_item_net(b.net[1]), item);
    if (!apart) {
        const char *reason = unsure
            ? "The names do not show if other parts connect the two sides of $1."
            : "Other parts connect the two sides of $1.";
        reason = b.rule == SIDES_UNCLEAR ? "Nothing shows which pins of $1 are its coil." : reason;
        reason = b.unnamed ? "The name of $1 does not say that it isolates its two grounds." : reason;
        reason = b.many ? "$1 has more than two grounds, and its pads do not show its two sides." : reason;
        cp_rc_match_lacks(c, CP_RC_PROOF_NAME | CP_RC_PROOF_SIDES | CP_RC_PROOF_NET, reason, item);
    }
    cp_rc_match_prove(c, CP_RC_PROOF_NAME, (bool)(b.named || (b.rule == SIDES_ROWS && !b.unnamed && feeds_each(c, &b))));
    cp_rc_match_prove(c, CP_RC_PROOF_SIDES, clear);
    cp_rc_match_prove(c, CP_RC_PROOF_NET, apart);
    if (apart) {
        prove_isolation(c, &b, &all);
    }
    if (!cp_rc_match_certain(c, CP_RC_LIST_ISOLATION)) {
        return;
    }
    cp_rc_match_fact(c, "No other part connects the two sides.", item, item, item);
    propose_isolation(c, &b, &all);
}

/* Join all nets of a connector. */
static void join_all(CpRcCircuit *c, uint32_t part)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    uint32_t first = CP_BOARD_NONE;
    for (uint32_t i = 0U; i < fp->pad_count; ++i) {
        uint32_t net = cp_rc_pad_of(c, fp->first_pad + i)->net;
        if (cp_rc_net_real(c, net)) {
            first = first == CP_BOARD_NONE ? net : first;
            join(c, c->r->wide, first, net);
        }
    }
}

/* The table wide is the table more, with the nets of each connector joined. */
static void join_connectors(CpRcCircuit *c)
{
    for (uint32_t net = 0U; net < c->board->net_count; ++net) {
        c->r->wide[net] = c->r->more[net];
    }
    for (uint32_t n = 0U; n < c->board->counts.footprints; ++n) {
        uint32_t part = cp_rc_part_at(c, n);
        if (cp_rc_class_of(c, part) == CP_RC_PART_CONNECTOR) {
            join_all(c, part);
        }
    }
}

void cp_rc_find_isolation(CpRcCircuit *c)
{
    for (uint32_t net = 0U; net < c->board->net_count; ++net) {
        c->r->work[net] = net;
        c->r->more[net] = net;
    }
    for (uint32_t n = 0U; n < c->board->counts.footprints; ++n) {
        uint32_t part = cp_rc_part_at(c, n);
        join_part(c, part);
    }
    join_connectors(c);
    for (uint32_t n = 0U; n < c->board->counts.footprints && !c->failed; ++n) {
        uint32_t part = cp_rc_part_at(c, n);
        check_isolation(c, part);
    }
}
