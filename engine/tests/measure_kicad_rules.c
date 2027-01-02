#include "measure_kicad.h"
#include <string.h>

/* The custom rules of one run of KiCad. */

enum {
    NAME_CAP = 128
};

unsigned mk_round(CpOblRuleId rule, MkSide side)
{
    const unsigned second = side == MK_PASS ? 0U : 1U;
    if (side == MK_READ) {
        return rule == CP_OBL_PAIR_UNCOUPLED_LENGTH ? 5U : (unsigned)MK_NO_ROUND;
    }
    switch (rule) {
    case CP_OBL_GENERAL_TRACE_LENGTH:
    case CP_OBL_GENERAL_VIA_COUNT:
    case CP_OBL_IMPEDANCE_TRACE_WIDTH:
    case CP_OBL_PAIR_GAP:
        return (unsigned)side;
    case CP_OBL_MATCHING_GROUP_SPREAD:
    case CP_OBL_CRITICAL_SPACING:
    case CP_OBL_CURRENT_COPPER_WIDTH:
    case CP_OBL_ISOLATION_CREEPAGE:
        return second;
    case CP_OBL_MATCHING_PAIR_SKEW:
    case CP_OBL_MATCHING_VIA_DIFFERENCE:
    case CP_OBL_PAIR_UNCOUPLED_LENGTH:
    case CP_OBL_ISOLATION_CLEARANCE:
        return 3U + second;
    case CP_OBL_MECHANICS_COURTYARD_OVERLAPS:
        return 0U; /* The rule of KiCad has no limit for the number. */
    default:
        return (unsigned)MK_NO_ROUND;
    }
}

static const char *constraint_of(CpOblRuleId rule)
{
    switch (rule) {
    case CP_OBL_GENERAL_TRACE_LENGTH:
        return "length";
    case CP_OBL_GENERAL_VIA_COUNT:
    case CP_OBL_MATCHING_VIA_DIFFERENCE:
        return "via_count";
    case CP_OBL_IMPEDANCE_TRACE_WIDTH:
        return "track_width";
    case CP_OBL_PAIR_GAP:
        return "diff_pair_gap";
    case CP_OBL_MATCHING_GROUP_SPREAD:
    case CP_OBL_MATCHING_PAIR_SKEW:
        return "skew";
    case CP_OBL_CURRENT_COPPER_WIDTH:
        return "connection_width";
    case CP_OBL_ISOLATION_CREEPAGE:
        return "creepage";
    case CP_OBL_PAIR_UNCOUPLED_LENGTH:
        return "diff_pair_uncoupled";
    default:
        return "clearance";
    }
}

/* ---- One rule -------------------------------------------------------------------------- */

static const char *net_name(const MkBoard *board, uint32_t net, char out[NAME_CAP])
{
    (void)cp_board_text_copy(&board->index, board->index.nets[net].name, out, (size_t)NAME_CAP);
    return out;
}

static void write_condition(const MkBoard *board, const MkCheck *check, FILE *out)
{
    char name[NAME_CAP];
    if (check->rule == CP_OBL_ISOLATION_CLEARANCE || check->rule == CP_OBL_ISOLATION_CREEPAGE) {
        (void)fprintf(out, "A.NetName == 'A%u_*' && B.NetName == 'B%u_*'", check->barrier,
                      check->barrier);
        return;
    }
    if (check->rule == CP_OBL_CRITICAL_SPACING) {
        (void)fprintf(out, "A.NetName == '%s' && B.NetName != '' && B.NetName != 'GND'"
                           " && B.NetName != 'VDD'", net_name(board, check->nets[0], name));
        return;
    }
    for (uint32_t i = 0U; i < check->net_count; ++i) {
        (void)fprintf(out, "%sA.NetName == '%s'", i == 0U ? "" : " || ",
                      net_name(board, check->nets[i], name));
    }
}

static void write_value(const MkCheck *check, const char *name, int64_t value, FILE *out)
{
    if (cp_obl_rule(check->rule)->quantity == CP_OBL_COUNT) {
        (void)fprintf(out, " (%s %lld)", name, (long long)(value / CP_OBL_SCALE));
    } else {
        (void)fprintf(out, " (%s %.6fmm)", name, (double)value / 1e6);
    }
}

static void write_rule(const MkBoard *board, uint32_t number, MkSide side, FILE *out)
{
    const MkCheck *check = &board->checks[number];
    CpOblLimit limit = check->limits[side];
    if (check->rule == CP_OBL_MATCHING_VIA_DIFFERENCE) {
        limit.has_min = true;
        limit.min = check->least;
        limit.max += check->least;
    }
    (void)fprintf(out, "(rule mk%u (condition \"", (unsigned)number);
    write_condition(board, check, out);
    (void)fprintf(out, "\") (constraint %s", constraint_of(check->rule));
    if (limit.has_min) {
        write_value(check, "min", limit.min, out);
    }
    if (limit.has_max) {
        write_value(check, "max", limit.max, out);
    }
    (void)fprintf(out, "%s))\n",
                  check->rule == CP_OBL_MATCHING_PAIR_SKEW ? " (within_diff_pairs)" : "");
}

/* ---- The file -------------------------------------------------------------------------- */

/* The next check of this round in the order of the smallest limit, or CP_BOARD_NONE. KiCad uses
 * the last rule for a pair of nets that two rules match, and that must be the strictest one. */
static uint32_t next_rule(const MkBoard *board, unsigned round, const bool *written, MkSide *side)
{
    uint32_t best = CP_BOARD_NONE;
    int64_t least = INT64_MAX;
    for (uint32_t i = 0U; i < board->count; ++i) {
        const MkCheck *check = &board->checks[i];
        for (int k = 0; !written[i] && check->has_value && k < (int)MK_SIDES; ++k) {
            const int64_t limit = check->limits[k].has_min ? check->limits[k].min : 0;
            if (check->used[k] && mk_round(check->rule, (MkSide)k) == round && limit < least) {
                best = i;
                least = limit;
                *side = (MkSide)k;
            }
        }
    }
    return best;
}

/* The first rules switch off the limits of the project for all other objects. */
static const char base[] =
    "(version 1)\n"
    "(rule mkbase (constraint clearance (min 0mm)) (constraint track_width (min 0mm))\n"
    " (constraint connection_width (min 0mm)))\n";

bool mk_write_rules(const MkBoard *board, unsigned round, FILE *out)
{
    static bool written[MK_CHECKS];
    MkSide side = MK_PASS;
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < board->count; ++i) {
        written[i] = false;
    }
    (void)fputs(base, out);
    for (uint32_t i = next_rule(board, round, written, &side); i != CP_BOARD_NONE;
         i = next_rule(board, round, written, &side)) {
        written[i] = true;
        count++;
        if (board->checks[i].rule != CP_OBL_MECHANICS_COURTYARD_OVERLAPS) {
            write_rule(board, i, side, out);
        }
    }
    (void)fputs("(rule " MK_CANARY " (constraint assertion \"A.Type == 'Nothing'\"))\n", out);
    return (bool)(count > 0U);
}
