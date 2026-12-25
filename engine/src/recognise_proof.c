#include "recognise_circuit.h"

/* The conditions of a certain match. Each match starts as a possible one, and only
 * cp_rc_match_certain in this file makes it certain: it needs each condition of the list
 * of its circuit. A finder proves a condition from the pins, nets and values. What it
 * does not prove keeps the match possible, and the match says so.
 * Keep docs/circuit-recognition.md in step. */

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

bool cp_rc_match_certain(CpRcCircuit *c, CpRcList list)
{
    const uint32_t open = needs_of(list, c->match->kind) & (~c->proven | c->lacking);
    for (size_t i = 0U; i < sizeof proof_texts / sizeof proof_texts[0]; ++i) {
        if ((open & ~c->lacking & proof_texts[i].proof) != 0U) {
            cp_rc_match_missing(c, proof_texts[i].text, cp_rc_item_none());
        }
    }
    c->match->possible = (bool)(open != 0U);
    return (bool)!c->match->possible;
}
