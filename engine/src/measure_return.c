#include "measure_return.h"

/* The way of the return current: CP_OBL_FAMILY_RETURN. */

/* ---- The rules ---------------------------------------------------------------------------- */

void cp_measure_return(CpMeasure *m, CpOblRuleId rule)
{
    switch (rule) {
    case CP_OBL_RETURN_UNCONNECTED_COPPER:
        cp_measure_unconnected(m);
        break;
    case CP_OBL_RETURN_PLANE_CROSSINGS:
        cp_measure_crossings(m);
        break;
    case CP_OBL_RETURN_MISSING_GROUND_VIA:
        cp_measure_missing_vias(m);
        break;
    case CP_OBL_RETURN_GROUND_VIA_DISTANCE:
        cp_measure_via_distance(m);
        break;
    case CP_OBL_RETURN_GROUND_SPLITS:
        cp_measure_splits(m);
        break;
    default:
        m->answer->value.ran = false;
        break;
    }
}

void cp_measure_fix_return(CpMeasure *m, CpOblRuleId rule, const CpOblLimit *limit)
{
    if (rule == CP_OBL_RETURN_MISSING_GROUND_VIA) {
        cp_measure_fix_missing_vias(m);
    } else if (rule == CP_OBL_RETURN_GROUND_VIA_DISTANCE) {
        cp_measure_fix_via_distance(m, limit);
    }
}
