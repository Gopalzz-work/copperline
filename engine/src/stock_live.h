#ifndef COPPERLINE_STOCK_LIVE_H
#define COPPERLINE_STOCK_LIVE_H

#include <stdbool.h>
#include "stock.h"

/* The boundary of a later live adapter. The provider publishes no contract that
 * can be read without an account, so the adapter is disabled. It has no network
 * code, no credentials and no field names of the provider. See
 * docs/stock-check.md before you change it. */
CpStockLiveState cp_stock_live_state(void);

/* Return true when response has an answer. The disabled adapter always clears
 * the response and returns false. */
bool cp_stock_live_lookup(const CpStockRequest *request,
                          CpStockResponse *response);

#endif
