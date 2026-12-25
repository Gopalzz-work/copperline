#include "recognise_circuit.h"

/* The conditions of a certain match. Each match starts as a possible one, and only
 * cp_rc_match_certain in this file makes it certain: it needs each condition of the list
 * of its circuit. A finder proves a condition from the pins, nets and values. What it
 * does not prove keeps the match possible, and the match says so.
 * A finder also records each object that it proved: a pad, a part or a net with its function.
 * The obligations take their objects only from this list, and it is closed after the proof.
 * So a search after the proof cannot give an object to an obligation.
 * Keep docs/circuit-recognition.md in step. */

enum { SLOTS_BACK = 8 }; /* Objects before the last one that a search looks at first. */

typedef struct {
    CpRcList list;
    CpRecogKind kind;
    uint32_t needs;
} ListRule;

static const ListRule list_rules[] = {
    {CP_RC_LIST_CONVERTER, CP_RECOG_CONVERTER,
     CP_RC_PROOF_SWITCH | CP_RC_PROOF_OUTPUT | CP_RC_PROOF_ELEMENTS | CP_RC_PROOF_NET
         | CP_RC_PROOF_CONTROL | CP_RC_PROOF_RAIL | CP_RC_PROOF_LOOP},
    {CP_RC_LIST_INVERTING, CP_RECOG_CONVERTER,
     CP_RC_PROOF_SWITCH | CP_RC_PROOF_OUTPUT | CP_RC_PROOF_ELEMENTS | CP_RC_PROOF_NET
         | CP_RC_PROOF_CONTROL},
    {CP_RC_LIST_BRIDGE, CP_RECOG_CONVERTER,
     CP_RC_PROOF_ELEMENTS | CP_RC_PROOF_NET | CP_RC_PROOF_CONTROL | CP_RC_PROOF_RAIL
         | CP_RC_PROOF_LOOP},
    {CP_RC_LIST_GATE_DRIVER, CP_RECOG_GATE_DRIVER,
     CP_RC_PROOF_DRIVE | CP_RC_PROOF_ELEMENTS | CP_RC_PROOF_INPUT | CP_RC_PROOF_SUPPLY
         | CP_RC_PROOF_RETURN | CP_RC_PROOF_SWITCHES},
    {CP_RC_LIST_SENSE_RESISTOR, CP_RECOG_SENSE_RESISTOR, CP_RC_PROOF_NAME | CP_RC_PROOF_ENDS},
    {CP_RC_LIST_THERMAL_PAD, CP_RECOG_THERMAL_PAD, CP_RC_PROOF_SHAPE | CP_RC_PROOF_NAME},
    {CP_RC_LIST_CRYSTAL, CP_RECOG_CRYSTAL, CP_RC_PROOF_NAME | CP_RC_PROOF_ENDS},
    {CP_RC_LIST_MEMORY_LANE, CP_RECOG_MEMORY_LANE,
     CP_RC_PROOF_NAME | CP_RC_PROOF_ENDS | CP_RC_PROOF_STROBE | CP_RC_PROOF_NET},
    {CP_RC_LIST_PAIR, CP_RECOG_PAIR, CP_RC_PROOF_NAME | CP_RC_PROOF_ENDS | CP_RC_PROOF_NET},
    {CP_RC_LIST_CLOCK, CP_RECOG_CLOCK, CP_RC_PROOF_NAME | CP_RC_PROOF_ENDS},
    {CP_RC_LIST_RESET, CP_RECOG_RESET, CP_RC_PROOF_NAME | CP_RC_PROOF_ENDS},
    {CP_RC_LIST_PROTECTION, CP_RECOG_PROTECTION,
     CP_RC_PROOF_NAME | CP_RC_PROOF_RETURN | CP_RC_PROOF_ENDS},
    {CP_RC_LIST_CHOKE, CP_RECOG_PROTECTION, CP_RC_PROOF_NAME | CP_RC_PROOF_SIDES},
    {CP_RC_LIST_ISOLATION, CP_RECOG_ISOLATION,
     CP_RC_PROOF_NAME | CP_RC_PROOF_SIDES | CP_RC_PROOF_NET},
    {CP_RC_LIST_DECOUPLING, CP_RECOG_DECOUPLING,
     CP_RC_PROOF_NAME | CP_RC_PROOF_ENDS | CP_RC_PROOF_RETURN}
};

/* What the match says for a condition that no finder explained. */
typedef struct {
    uint32_t proof;
    const char *text;
} ProofText;

static const ProofText proof_texts[] = {
    {CP_RC_PROOF_SWITCH, "Nothing shows which part switches the net."},
    {CP_RC_PROOF_OUTPUT, "Nothing shows the output of the converter."},
    {CP_RC_PROOF_ELEMENTS, "The names do not show the pins of each transistor and diode."},
    {CP_RC_PROOF_NET, "The rules cannot explain each part of the circuit."},
    {CP_RC_PROOF_CONTROL, "The names do not show that an IC switches each transistor."},
    {CP_RC_PROOF_RAIL, "The names do not show one supply for the switched current."},
    {CP_RC_PROOF_LOOP, "The names do not show each pin of the loop."},
    {CP_RC_PROOF_DRIVE, "The names do not show the output for the gate."},
    {CP_RC_PROOF_INPUT, "Nothing shows a signal that switches the transistor."},
    {CP_RC_PROOF_SUPPLY, "The names do not show the supply for the output."},
    {CP_RC_PROOF_RETURN, "The names do not show where the current returns."},
    {CP_RC_PROOF_SWITCHES, "Nothing shows that the transistor switches and is not in a power path."},
    {CP_RC_PROOF_NAME, "The names do not show the function of the part."},
    {CP_RC_PROOF_ENDS, "The names do not show the parts at both ends."},
    {CP_RC_PROOF_SHAPE, "The pads do not show the function."},
    {CP_RC_PROOF_STROBE, "No strobe shows the lane."},
    {CP_RC_PROOF_SIDES, "Nothing shows the two sides."}
};

void cp_rc_match_prove(CpRcCircuit *c, uint32_t proof, bool proven)
{
    c->proven |= proven ? proof : 0U;
}

void cp_rc_match_lacks(CpRcCircuit *c, uint32_t proof, const char *text, CpRcItem item)
{
    c->lacking |= proof;
    cp_rc_match_missing(c, text, item);
}

/* The conditions of a list for this kind of match, or all bits for a wrong list. */
static uint32_t needs_of(CpRcList list, CpRecogKind kind)
{
    for (size_t i = 0U; i < sizeof list_rules / sizeof list_rules[0]; ++i) {
        if (list_rules[i].list == list && list_rules[i].kind == kind) {
            return list_rules[i].needs;
        }
    }
    return UINT32_MAX;
}

void cp_rc_prove_object(CpRcCircuit *c, uint32_t slot, CpRcItem item)
{
    CpRecognition *r = c->r;
    if (item.index == CP_BOARD_NONE || c->failed) {
        return;
    }
    if (c->judged) {
        r->late++;
        return;
    }
    if (r->object_count >= (size_t)CP_RECOG_MAX_OBJECTS) {
        cp_rc_limit_error(c, "The circuits of the board have more objects than Copperline can record.");
        return;
    }
    r->objects[r->object_count].slot = slot;
    r->objects[r->object_count].kind = item.kind;
    r->objects[r->object_count].index = item.index;
    r->object_count++;
    c->match->object_count++;
}

/* The objects of one slot are together. The obligations take the slots almost in their order,
 * so the search starts a small distance before the last one. */
CpRcItem cp_rc_proven_object(CpRcCircuit *c, uint32_t slot)
{
    const size_t count = c->match->object_count;
    const CpRecogObject *objects = &c->r->objects[c->match->first_object];
    CpRcItem item = cp_rc_item_none();
    const size_t near = c->cursor > (size_t)SLOTS_BACK ? c->cursor - (size_t)SLOTS_BACK : 0U;
    size_t at = near;
    size_t seen = 0U;
    while (seen < count && objects[at].slot != slot) {
        at = at + 1U < count ? at + 1U : 0U;
        seen++;
        c->r->steps++;
    }
    if (seen == count) {
        return item;
    }
    while (at > 0U && objects[at - 1U].slot == slot) {
        at--;
    }
    c->cursor = at;
    item.kind = objects[at].kind;
    item.index = objects[at].index;
    return item;
}

bool cp_rc_match_certain(CpRcCircuit *c, CpRcList list)
{
    const uint32_t open = needs_of(list, c->match->kind) & (~c->proven | c->lacking);
    for (size_t i = 0U; i < sizeof proof_texts / sizeof proof_texts[0]; ++i) {
        if ((open & ~c->lacking & proof_texts[i].proof) != 0U) {
            cp_rc_match_missing(c, proof_texts[i].text, cp_rc_item_none());
        }
    }
    c->match->possible = (bool)(open != 0U);
    c->judged = true;
    if (c->match->possible) {
        c->r->object_count = c->match->first_object;
        c->match->object_count = 0U;
    }
    return (bool)!c->match->possible;
}
