#ifndef COPPERLINE_STOCK_H
#define COPPERLINE_STOCK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "json_tree.h"
#include "status.h"

/* Fixed budgets for one stock check. Keep docs/stock-check.md in step. */
enum {
    CP_STOCK_MAX_BYTES = CP_JSON_TREE_MAX_BYTES,
    CP_STOCK_MAX_ITEMS = 128,
    CP_STOCK_MAX_REFERENCES = 2048,
    CP_STOCK_MAX_RESULTS = 256,
    CP_STOCK_MAX_PARTS = 512,
    CP_STOCK_MAX_PRICES = 4096,
    CP_STOCK_TEXT_CAP = 128,
    CP_STOCK_REFERENCE_CAP = 32,
    CP_STOCK_PRICE_CAP = 24,
    CP_STOCK_CURRENCY_CAP = 4,
    CP_STOCK_HASH_CAP = 32,
    CP_STOCK_PATH_CAP = 96,
    CP_STOCK_TIME_CAP = 21,
    CP_STOCK_DEFAULT_AGE_HOURS = 24,
    CP_STOCK_MAX_AGE_HOURS = 168,
    CP_STOCK_FUTURE_TOLERANCE_S = 300,
    CP_STOCK_MAX_RETRY_S = 604800
};

/* Only an exact match of all three texts is the same part. */
typedef struct {
    char manufacturer[CP_STOCK_TEXT_CAP];
    char orderable_id[CP_STOCK_TEXT_CAP];
    char package[CP_STOCK_TEXT_CAP];
} CpStockIdentity;

typedef struct {
    CpStockIdentity identity;
    char provider_part_id[CP_STOCK_TEXT_CAP];
    uint64_t quantity_per_board;
    uint64_t requested;
    size_t reference_start;
    size_t reference_count;
} CpStockItem;

typedef struct {
    uint64_t build_quantity;
    CpStockItem items[CP_STOCK_MAX_ITEMS];
    size_t item_count;
    char references[CP_STOCK_MAX_REFERENCES][CP_STOCK_REFERENCE_CAP];
    size_t reference_count;
    char hash[CP_STOCK_HASH_CAP];
} CpStockRequest;

/* unit_price is the decimal text of the response, so it is not rounded. */
typedef struct {
    uint64_t min_quantity;
    char unit_price[CP_STOCK_PRICE_CAP];
} CpStockPrice;

/* An empty text or has_stock false says that the response does not state it. */
typedef struct {
    CpStockIdentity identity;
    char provider_part_id[CP_STOCK_TEXT_CAP];
    char currency[CP_STOCK_CURRENCY_CAP];
    char assembly_type[CP_STOCK_TEXT_CAP];
    bool has_stock;
    uint64_t stock;
    size_t price_start;
    size_t price_count;
} CpStockPart;

typedef enum {
    CP_STOCK_STATUS_NONE = 0,
    CP_STOCK_STATUS_OK = 1,
    CP_STOCK_STATUS_NOT_FOUND = 2,
    CP_STOCK_STATUS_RATE_LIMITED = 3,
    CP_STOCK_STATUS_TIMEOUT = 4,
    CP_STOCK_STATUS_UNAVAILABLE = 5,
    CP_STOCK_STATUS_UNAUTHORIZED = 6,
    CP_STOCK_STATUS_COUNT = 7
} CpStockStatus;

typedef enum {
    CP_STOCK_ORIGIN_NONE = 0,
    CP_STOCK_ORIGIN_PROVIDER_API = 1,
    CP_STOCK_ORIGIN_MANUAL_ENTRY = 2,
    CP_STOCK_ORIGIN_SYNTHETIC = 3,
    CP_STOCK_ORIGIN_COUNT = 4
} CpStockOrigin;

typedef struct {
    CpStockIdentity query;
    CpStockStatus status;
    bool has_retry;
    uint64_t retry_after_s;
    size_t part_start;
    size_t part_count;
} CpStockResult;

typedef struct {
    char provider[CP_STOCK_TEXT_CAP];
    CpStockOrigin origin;
    int64_t observed_at;
    char observed_text[CP_STOCK_TIME_CAP];
    CpStockResult results[CP_STOCK_MAX_RESULTS];
    size_t result_count;
    CpStockPart parts[CP_STOCK_MAX_PARTS];
    size_t part_count;
    CpStockPrice prices[CP_STOCK_MAX_PRICES];
    size_t price_count;
    char hash[CP_STOCK_HASH_CAP];
} CpStockResponse;

/* The first error of a file. path names the member. */
typedef struct {
    char reason[40];
    char path[CP_STOCK_PATH_CAP];
} CpStockLoadError;

/* The value 0 is the safe one: nothing passes without a decision. */
typedef enum {
    CP_STOCK_UNKNOWN = 0,
    CP_STOCK_SUFFICIENT = 1,
    CP_STOCK_INSUFFICIENT = 2,
    CP_STOCK_ZERO = 3,
    CP_STOCK_VERDICT_COUNT = 4
} CpStockVerdict;

/* Why a verdict is unknown. docs/stock-check.md gives the order of the tests. */
typedef enum {
    CP_STOCK_REASON_NONE = 0,
    CP_STOCK_REASON_LIVE_LOOKUP_DISABLED = 1,
    CP_STOCK_REASON_NOT_IN_RESPONSE = 2,
    CP_STOCK_REASON_RATE_LIMITED = 3,
    CP_STOCK_REASON_TIMEOUT = 4,
    CP_STOCK_REASON_UNAVAILABLE = 5,
    CP_STOCK_REASON_UNAUTHORIZED = 6,
    CP_STOCK_REASON_NOT_LISTED = 7,
    CP_STOCK_REASON_NO_EXACT_MATCH = 8,
    CP_STOCK_REASON_AMBIGUOUS_MATCH = 9,
    CP_STOCK_REASON_CONFLICTING_PARTS = 10,
    CP_STOCK_REASON_SHARED_PROVIDER_PART = 11,
    CP_STOCK_REASON_STOCK_NOT_REPORTED = 12,
    CP_STOCK_REASON_CLOCK_UNAVAILABLE = 13,
    CP_STOCK_REASON_OBSERVED_IN_FUTURE = 14,
    CP_STOCK_REASON_STALE = 15,
    CP_STOCK_REASON_COUNT = 16
} CpStockReason;

typedef enum {
    CP_STOCK_TIME_UNKNOWN = 0,
    CP_STOCK_TIME_FRESH = 1,
    CP_STOCK_TIME_STALE = 2,
    CP_STOCK_TIME_FUTURE = 3,
    CP_STOCK_TIME_COUNT = 4
} CpStockFreshness;

/* The time of the check, in seconds after 1970-01-01T00:00:00Z. known is false
 * when the clock failed. */
typedef struct {
    bool known;
    bool from_argument;
    int64_t seconds;
} CpStockClock;

/* part is NULL unless exactly one part of one result matches. It points into
 * the response. price is the price break for the requested quantity. */
typedef struct {
    CpStockVerdict verdict;
    CpStockReason reason;
    size_t result_count;
    size_t exact_count;
    size_t other_count;
    const CpStockResult *result;
    const CpStockPart *part;
    const CpStockPrice *price;
} CpStockFinding;

/* The state of the live adapter. See stock_live.h. */
typedef struct {
    bool enabled;
    bool contract_verified;
} CpStockLiveState;

typedef struct {
    bool ran;
    CpStockRequest request;
    bool has_response;
    CpStockResponse response;
    CpStockLiveState live;
    CpStockClock clock;
    unsigned max_age_hours;
    CpStockFreshness freshness;
    int64_t age_s;
    CpStockFinding findings[CP_STOCK_MAX_ITEMS];
    size_t counts[CP_STOCK_VERDICT_COUNT];
    size_t results_not_requested;
    CpError error;
    char error_path[CP_STOCK_PATH_CAP];
} CpStockCheck;

/* Fixed work storage for one input file. */
typedef struct {
    char text[CP_STOCK_MAX_BYTES + 1];
    CpJsonTree tree;
} CpStockWork;

typedef struct {
    const char *request_path;
    const char *response_path;
    unsigned max_age_hours;
    CpStockClock clock;
} CpStockCheckRequest;

/* Read one copperline.stock-request.v1 or copperline.stock-response.v1 file.
 * On failure the output is empty and error has the first error. */
bool cp_stock_request_load(const char *text, size_t len, CpJsonTree *tree,
                           CpStockRequest *request, CpStockLoadError *error);
bool cp_stock_response_load(const char *text, size_t len, CpJsonTree *tree,
                            CpStockResponse *response, CpStockLoadError *error);

/* Convert YYYY-MM-DDTHH:MM:SSZ, for the years 1970 to 9999. No other form is
 * accepted. A leap second is refused. */
bool cp_stock_time_parse(const char *text, int64_t *seconds);
bool cp_stock_time_format(int64_t seconds, char out[CP_STOCK_TIME_CAP]);
/* Read the system clock with ISO C time(). known is false when it fails or
 * when its value is out of range. */
CpStockClock cp_stock_clock_now(void);
CpStockClock cp_stock_clock_from(int64_t seconds, bool from_argument);
/* Compare the time of the observation with the clock. age_s is 0 for an
 * observation inside the future tolerance and when the age is not known. */
CpStockFreshness cp_stock_freshness(const CpStockClock *clock,
                                    int64_t observed_at,
                                    unsigned max_age_hours, int64_t *age_s);

/* Give each item its verdict from the loaded request and response. */
void cp_stock_evaluate(CpStockCheck *check);
/* True only when each item is sufficient and there is at least one item. */
bool cp_stock_passed(const CpStockCheck *check);
/* One bounded, read-only stock check. The return value is the exit status. */
CpStatus cp_stock_check_run(const CpStockCheckRequest *request,
                            CpStockWork *work, CpStockCheck *check);

const char *cp_stock_origin_name(CpStockOrigin origin);
const char *cp_stock_verdict_name(CpStockVerdict verdict);
const char *cp_stock_reason_name(CpStockReason reason);
const char *cp_stock_freshness_name(CpStockFreshness freshness);

#endif
