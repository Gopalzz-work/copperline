#include "stock_live.h"
#include "text.h"

CpStockLiveState cp_stock_live_state(void)
{
    CpStockLiveState state;
    state.enabled = false;
    state.contract_verified = false;
    return state;
}

bool cp_stock_live_lookup(const CpStockRequest *request,
                          CpStockResponse *response)
{
    if (request == NULL || response == NULL) {
        return false;
    }
    cp_zero_bytes(response, sizeof *response);
    return false;
}
