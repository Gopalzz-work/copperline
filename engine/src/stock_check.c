#include "inspect.h"
#include "stock.h"
#include "stock_live.h"
#include "text.h"

static const char *const verdict_names[CP_STOCK_VERDICT_COUNT] = {
    "unknown", "sufficient", "insufficient", "zero"
};

static const char *const reason_names[CP_STOCK_REASON_COUNT] = {
    "", "live_lookup_disabled", "not_in_response", "rate_limited", "timeout",
    "unavailable", "unauthorized", "not_listed", "no_exact_match",
    "ambiguous_match", "conflicting_parts", "shared_provider_part_id",
    "stock_not_reported", "clock_unavailable", "observed_in_future", "stale"
};

static const char *const freshness_names[CP_STOCK_TIME_COUNT] = {
    "unknown", "fresh", "stale", "observed_in_future"
};

const char *cp_stock_verdict_name(CpStockVerdict verdict)
{
    size_t index = (size_t)verdict;
    return index < (size_t)CP_STOCK_VERDICT_COUNT ? verdict_names[index]
                                                  : "unknown";
}

const char *cp_stock_reason_name(CpStockReason reason)
{
    size_t index = (size_t)reason;
    return index < (size_t)CP_STOCK_REASON_COUNT ? reason_names[index] : "";
}

const char *cp_stock_freshness_name(CpStockFreshness freshness)
{
    size_t index = (size_t)freshness;
    return index < (size_t)CP_STOCK_TIME_COUNT ? freshness_names[index]
                                               : "unknown";
}

/* Each byte must be the same. No case, prefix or package name is adapted. */
static bool same_identity(const CpStockIdentity *a, const CpStockIdentity *b)
{
    return (bool)(cp_text_is(a->manufacturer, b->manufacturer)
                  && cp_text_is(a->orderable_id, b->orderable_id)
                  && cp_text_is(a->package, b->package));
}

static bool same_part(const CpStockItem *item, const CpStockPart *part)
{
    return (bool)(same_identity(&item->identity, &part->identity)
                  && (item->provider_part_id[0] == '\0'
                      || cp_text_is(item->provider_part_id,
                                    part->provider_part_id)));
}

/* Count the exact and the other parts of one result. */
static void count_parts(const CpStockResponse *response,
                        const CpStockResult *result, const CpStockItem *item,
                        CpStockFinding *finding)
{
    for (size_t i = 0U; i < result->part_count; ++i) {
        const CpStockPart *part = &response->parts[result->part_start + i];
        if (same_part(item, part)) {
            finding->exact_count++;
            finding->part = part;
        } else {
            finding->other_count++;
        }
    }
}

/* Keep the result and the part only if there is exactly one of each. */
static void match_item(CpStockCheck *check, size_t index)
{
    const CpStockItem *item = &check->request.items[index];
    const CpStockResponse *response = &check->response;
    CpStockFinding *finding = &check->findings[index];
    for (size_t i = 0U; i < response->result_count; ++i) {
        const CpStockResult *result = &response->results[i];
        if (same_identity(&item->identity, &result->query)) {
            finding->result_count++;
            finding->result = result;
            count_parts(response, result, item, finding);
        }
    }
    if (finding->result_count != 1U) {
        finding->result = NULL;
    }
    if (finding->result_count != 1U || finding->exact_count != 1U) {
        finding->part = NULL;
    }
}

static CpStockReason status_reason(const CpStockResult *result)
{
    switch (result->status) {
    case CP_STOCK_STATUS_OK:
        return result->part_count == 0U ? CP_STOCK_REASON_NOT_LISTED
                                        : CP_STOCK_REASON_NONE;
    case CP_STOCK_STATUS_NOT_FOUND:
        return CP_STOCK_REASON_NOT_LISTED;
    case CP_STOCK_STATUS_RATE_LIMITED:
        return CP_STOCK_REASON_RATE_LIMITED;
    case CP_STOCK_STATUS_TIMEOUT:
        return CP_STOCK_REASON_TIMEOUT;
    case CP_STOCK_STATUS_UNAUTHORIZED:
        return CP_STOCK_REASON_UNAUTHORIZED;
    case CP_STOCK_STATUS_UNAVAILABLE:
    case CP_STOCK_STATUS_NONE:
    case CP_STOCK_STATUS_COUNT:
    default:
        return CP_STOCK_REASON_UNAVAILABLE;
    }
}

/* One stock number cannot count for two items. */
static bool shares_part(const CpStockCheck *check, size_t index)
{
    const CpStockPart *part = check->findings[index].part;
    for (size_t i = 0U; i < check->request.item_count; ++i) {
        const CpStockPart *other = check->findings[i].part;
        if (i != index && other != NULL
            && cp_text_is(part->provider_part_id, other->provider_part_id)) {
            return true;
        }
    }
    return false;
}

static bool same_stock(const CpStockPart *a, const CpStockPart *b)
{
    return (bool)(a->has_stock == b->has_stock
                  && (!a->has_stock || a->stock == b->stock));
}

/* True if the two entries cannot both be right about the matched part. If the
 * request states the provider part, another provider part is another offer. */
static bool contradicts(const CpStockItem *item, const CpStockPart *part,
                        const CpStockPart *other)
{
    bool same = same_identity(&part->identity, &other->identity);
    if (cp_text_is(part->provider_part_id, other->provider_part_id)) {
        return (bool)(!same || !same_stock(part, other));
    }
    return (bool)(same && item->provider_part_id[0] == '\0');
}

static bool matched_part(const CpStockCheck *check, const CpStockPart *part)
{
    for (size_t i = 0U; i < check->request.item_count; ++i) {
        if (check->findings[i].part == part) {
            return true;
        }
    }
    return false;
}

/* Read each part of the whole response, also in a result that was not
 * requested. shares_part finds the matched part of another item. */
static bool has_conflict(const CpStockCheck *check, size_t index)
{
    const CpStockItem *item = &check->request.items[index];
    const CpStockPart *part = check->findings[index].part;
    for (size_t i = 0U; i < check->response.part_count; ++i) {
        const CpStockPart *other = &check->response.parts[i];
        if (contradicts(item, part, other) && !matched_part(check, other)) {
            return true;
        }
    }
    return false;
}

static CpStockReason time_reason(CpStockFreshness freshness)
{
    switch (freshness) {
    case CP_STOCK_TIME_FRESH:
        return CP_STOCK_REASON_NONE;
    case CP_STOCK_TIME_STALE:
        return CP_STOCK_REASON_STALE;
    case CP_STOCK_TIME_FUTURE:
        return CP_STOCK_REASON_OBSERVED_IN_FUTURE;
    case CP_STOCK_TIME_UNKNOWN:
    case CP_STOCK_TIME_COUNT:
    default:
        return CP_STOCK_REASON_CLOCK_UNAVAILABLE;
    }
}

/* The first reason that applies: the answer, then the match, then the number
 * and then its time. A reason of the time says that all else is known. */
static CpStockReason find_reason(const CpStockCheck *check, size_t index)
{
    const CpStockFinding *finding = &check->findings[index];
    if (!check->has_response) {
        return CP_STOCK_REASON_LIVE_LOOKUP_DISABLED;
    }
    if (finding->result_count == 0U) {
        return CP_STOCK_REASON_NOT_IN_RESPONSE;
    }
    if (finding->result == NULL) {
        return CP_STOCK_REASON_AMBIGUOUS_MATCH;
    }
    CpStockReason answer = status_reason(finding->result);
    if (answer != CP_STOCK_REASON_NONE) {
        return answer;
    }
    if (finding->exact_count == 0U) {
        return CP_STOCK_REASON_NO_EXACT_MATCH;
    }
    if (finding->part == NULL) {
        return CP_STOCK_REASON_AMBIGUOUS_MATCH;
    }
    if (has_conflict(check, index)) {
        return CP_STOCK_REASON_CONFLICTING_PARTS;
    }
    if (shares_part(check, index)) {
        return CP_STOCK_REASON_SHARED_PROVIDER_PART;
    }
    if (!finding->part->has_stock) {
        return CP_STOCK_REASON_STOCK_NOT_REPORTED;
    }
    return time_reason(check->freshness);
}

static CpStockVerdict compare(const CpStockPart *part, const CpStockItem *item)
{
    if (part->stock == 0U) {
        return CP_STOCK_ZERO;
    }
    return part->stock >= item->requested ? CP_STOCK_SUFFICIENT
                                          : CP_STOCK_INSUFFICIENT;
}

/* The last price break that the requested quantity reaches, or NULL. */
static const CpStockPrice *find_price(const CpStockResponse *response,
                                      const CpStockPart *part,
                                      uint64_t requested)
{
    const CpStockPrice *found = NULL;
    for (size_t i = 0U; i < part->price_count; ++i) {
        const CpStockPrice *price = &response->prices[part->price_start + i];
        if (price->min_quantity <= requested) {
            found = price;
        }
    }
    return found;
}

static void judge(CpStockCheck *check, size_t index)
{
    const CpStockItem *item = &check->request.items[index];
    CpStockFinding *finding = &check->findings[index];
    finding->reason = find_reason(check, index);
    if (finding->part != NULL) {
        finding->price = find_price(&check->response, finding->part,
                                    item->requested);
        if (finding->reason == CP_STOCK_REASON_NONE) {
            finding->verdict = compare(finding->part, item);
        }
    }
    check->counts[finding->verdict]++;
}

static size_t count_not_requested(const CpStockCheck *check)
{
    size_t count = 0U;
    for (size_t i = 0U; i < check->response.result_count; ++i) {
        bool requested = false;
        for (size_t k = 0U; k < check->request.item_count && !requested; ++k) {
            requested = same_identity(&check->request.items[k].identity,
                                      &check->response.results[i].query);
        }
        count += requested ? 0U : 1U;
    }
    return count;
}

void cp_stock_evaluate(CpStockCheck *check)
{
    if (check == NULL) {
        return;
    }
    cp_zero_bytes(check->findings, sizeof check->findings);
    cp_zero_bytes(check->counts, sizeof check->counts);
    check->freshness = CP_STOCK_TIME_UNKNOWN;
    check->age_s = 0;
    check->results_not_requested = 0U;
    if (check->has_response) {
        check->freshness = cp_stock_freshness(&check->clock,
            check->response.observed_at, check->max_age_hours, &check->age_s);
        check->results_not_requested = count_not_requested(check);
        for (size_t i = 0U; i < check->request.item_count; ++i) {
            match_item(check, i);
        }
    }
    for (size_t i = 0U; i < check->request.item_count; ++i) {
        judge(check, i);
    }
    check->ran = true;
}

bool cp_stock_passed(const CpStockCheck *check)
{
    return (bool)(check != NULL && check->ran
                  && check->error.status == CP_STATUS_OK
                  && check->request.item_count > 0U
                  && check->counts[CP_STOCK_SUFFICIENT]
                      == check->request.item_count);
}

/* Run */

typedef struct {
    const char *path;
    const char *missing;
    const char *unreadable;
    const char *invalid;
} InputFile;

static bool input_error(CpStockCheck *check, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *message)
{
    cp_error_set(&check->error, CP_STATUS_INPUT, "invalid_input", reason,
        message,
        "Correct the file and run the check again. See docs/stock-check.md.");
    return false;
}

static bool read_input(CpStockCheck *check, const InputFile *input,
                       CpStockWork *work, size_t *length)
{
    CpReadStatus status = cp_project_read_bounded(NULL, input->path,
        work->text, CP_STOCK_MAX_BYTES, length);
    if (status == CP_READ_OK) {
        return true;
    }
    if (status == CP_READ_MISSING) {
        return input_error(check, "missing_file", input->missing);
    }
    return input_error(check, status == CP_READ_LIMIT ? "limit_exceeded"
                                                      : "unreadable_file",
                       input->unreadable);
}

static bool load_error(CpStockCheck *check, const CpStockLoadError *error,
                       const InputFile *input)
{
    if (!cp_copy(check->error_path, sizeof check->error_path, error->path)) {
        check->error_path[0] = '\0';
    }
    return input_error(check, error->reason, input->invalid);
}

static bool load_inputs(const CpStockCheckRequest *request, CpStockWork *work,
                        CpStockCheck *check)
{
    const InputFile wanted = {request->request_path,
        "The stock request does not exist.",
        "The stock request cannot be read in the documented budget.",
        "The stock request is not valid."};
    size_t length = 0U;
    CpStockLoadError error;
    if (!read_input(check, &wanted, work, &length)) {
        return false;
    }
    if (!cp_stock_request_load(work->text, length, &work->tree,
                               &check->request, &error)) {
        return load_error(check, &error, &wanted);
    }
    if (request->response_path == NULL) {
        check->has_response = cp_stock_live_lookup(&check->request,
                                                   &check->response);
        return true;
    }
    const InputFile answer = {request->response_path,
        "The stock response does not exist.",
        "The stock response cannot be read in the documented budget.",
        "The stock response is not valid."};
    if (!read_input(check, &answer, work, &length)) {
        return false;
    }
    if (!cp_stock_response_load(work->text, length, &work->tree,
                                &check->response, &error)) {
        return load_error(check, &error, &answer);
    }
    check->has_response = true;
    return true;
}

CpStatus cp_stock_check_run(const CpStockCheckRequest *request,
                            CpStockWork *work, CpStockCheck *check)
{
    if (request == NULL || request->request_path == NULL || work == NULL
        || check == NULL) {
        return CP_STATUS_INTERNAL;
    }
    cp_zero_bytes(check, sizeof *check);
    check->live = cp_stock_live_state();
    check->clock = request->clock;
    check->max_age_hours = request->max_age_hours;
    if (!load_inputs(request, work, check)) {
        return check->error.status;
    }
    cp_stock_evaluate(check);
    return cp_stock_passed(check) ? CP_STATUS_OK : CP_STATUS_GATE;
}
