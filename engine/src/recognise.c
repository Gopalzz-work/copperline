#include "recognise.h"
#include "recognise_circuit.h"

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
        && board->net_count <= (uint32_t)CP_RECOG_MAX_NETS) {
        return true;
    }
    cp_error_set(error, CP_STATUS_SCOPE, "unsupported_scope", "limit_exceeded",
        "The board has more than 16384 parts or 65536 nets.",
        "No circuit was recognised. Add the obligations of this board yourself.");
    return false;
}

static void clear(CpRecognition *result, const CpBoardIndex *board)
{
    static const CpRecogExamined nothing = {0};
    result->match_count = 0U;
    result->number_count = 0U;
    result->added = 0U;
    result->examined = nothing;
    result->draft.count = 0U;
    for (uint32_t net = 0U; net < board->net_count && net < (uint32_t)CP_RECOG_MAX_NETS; ++net) {
        result->work[net] = 0U;
    }
}

bool cp_recognise(CpRecognition *result, const CpBoardIndex *board, CpOblSet *set,
                  CpError *error)
{
    CpRcCircuit c = {result, board, set, error, NULL, false};
    cp_error_clear(error);
    clear(result, board);
    if (!fits(board, error)) {
        return false;
    }
    cp_rc_circuit_classify(&c);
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
