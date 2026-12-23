/* Fuzz mode "router-result" of copperline-fuzz-parser. */
#include <stdbool.h>
#include <stddef.h>
#include "../src/freerouting_result.h"
#include "parts_fuzz.h"

CpPartsFuzz cp_fuzz_router_result;

/* Read the result file of the router. An accepted file changes sink. */
int cp_fuzz_router_result(const CpFuzzInput *input, unsigned *sink)
{
    CpRouterResult result;
    bool ok = cp_router_result_read(input->data, input->len, &result);
    *sink ^= ok ? 1U : 0U;
    return 0;
}
