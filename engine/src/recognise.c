#include "recognise.h"
#include "recognise_circuit.h"
#include "board_workspace.h"

static const char *const kind_names[CP_RECOG_KIND_COUNT] = {
    "converter", "gate_driver", "sense_resistor", "thermal_pad", "crystal", "memory_lane",
    "pair", "clock", "reset", "protection", "isolation", "decoupling"
};

const char *cp_recog_kind_name(CpRecogKind kind)
{
    size_t at = (size_t)kind;
    return at < (size_t)CP_RECOG_KIND_COUNT ? kind_names[at] : "unknown";
}

/* Check the size before the work starts. */
static bool fits(const CpBoardIndex *board, CpError *error)
{
    if (board->counts.footprints <= (uint32_t)CP_RECOG_MAX_PARTS
        && board->counts.pads <= (uint32_t)CP_RECOG_MAX_PADS
        && board->net_count <= (uint32_t)CP_RECOG_MAX_NETS) {
        return true;
    }
    cp_error_set(error, CP_STATUS_SCOPE, "unsupported_scope", "limit_exceeded",
        "The board has more than 16384 parts, 262144 pads or 65536 nets.",
        "No circuit was recognised. Add the obligations of this board yourself.");
    return false;
}

/* All that the rules read of one part, but not its position. */
static uint64_t hash_part(const CpRcCircuit *c, uint32_t part)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    uint64_t hash = cp_board_hash_start();
    cp_rc_hash_text(c, &hash, fp->source.uuid);
    cp_rc_hash_text(c, &hash, fp->path);
    cp_rc_hash_text(c, &hash, fp->reference);
    cp_rc_hash_text(c, &hash, fp->library_id);
    cp_rc_hash_text(c, &hash, fp->value);
    cp_rc_hash_word(&hash, (uint32_t)(c->r->part_data[part] & UINT32_MAX));
    for (uint32_t i = 0U; i < fp->pad_count; ++i) {
        const CpBoardPad *pad = cp_rc_pad_of(c, fp->first_pad + i);
        cp_rc_hash_text(c, &hash, pad->number);
        cp_rc_hash_text(c, &hash, pad->function);
        cp_rc_hash_text(c, &hash, pad->pin_type);
        cp_rc_hash_word(&hash, (uint32_t)pad->type);
        cp_rc_hash_text(c, &hash, pad->net_name);
        if (pad->copper_count > 0U) {
            CpBoardPoint size = c->board->copper[pad->first_copper].size;
            cp_rc_hash_word(&hash, size.x > 0 ? (uint32_t)size.x : 0U);
            cp_rc_hash_word(&hash, size.y > 0 ? (uint32_t)size.y : 0U);
        }
    }
    return hash;
}

/* The sum does not depend on the order of the parts in the file. */
static uint64_t hash_design(const CpRcCircuit *c)
{
    uint64_t sum = 0U;
    for (uint32_t part = 0U; part < c->board->counts.footprints; ++part) {
        sum += hash_part(c, part);
    }
    return sum == 0U ? 1U : sum;
}

static void clear(CpRecognition *result, const CpBoardIndex *board)
{
    static const CpRecogExamined nothing = {0};
    static const CpRecogSeen unseen = {0};
    result->match_count = 0U;
    result->number_count = 0U;
    result->added = 0U;
    result->examined = nothing;
    result->draft.count = 0U;
    result->design_hash = 0U;
    result->steps = 0U;
    result->object_count = 0U;
    result->late = 0U;
    result->crowded_net = CP_BOARD_NONE;
    result->crowded_part = CP_BOARD_NONE;
    for (size_t i = 0U; i < (size_t)CP_RECOG_SEEN; ++i) {
        result->seen[i] = unseen;
    }
    for (uint32_t net = 0U; net < board->net_count && net < (uint32_t)CP_RECOG_MAX_NETS; ++net) {
        result->work[net] = 0U;
    }
}

bool cp_recognise(CpRecognition *result, const CpBoardIndex *board, CpOblSet *set,
                  CpError *error)
{
    CpRcCircuit c = {0};
    c.r = result;
    c.board = board;
    c.set = set;
    c.earlier = set == NULL ? 0U : set->count;
    c.error = error;
    cp_error_clear(error);
    clear(result, board);
    if (!fits(board, error)) {
        return false;
    }
    cp_rc_circuit_order(&c);
    cp_rc_circuit_identify(&c);
    result->design_hash = hash_design(&c);
    cp_rc_circuit_read_pins(&c);
    cp_rc_circuit_classify(&c);
    cp_rc_circuit_read_diodes(&c);
    /* The order of CpRecogKind. The crystals, lanes and pairs come before the
     * clocks, because their nets are not ordinary clock lines. */
    cp_rc_find_converters(&c);
    cp_rc_find_gate_drivers(&c);
    cp_rc_find_sense(&c);
    cp_rc_find_thermal(&c);
    cp_rc_find_crystals(&c);
    cp_rc_find_memory(&c);
    cp_rc_find_pairs(&c);
    cp_rc_find_clocks(&c);
    cp_rc_find_resets(&c);
    cp_rc_find_protection(&c);
    cp_rc_find_isolation(&c);
    cp_rc_find_decoupling(&c);
    return (bool)!c.failed;
}
