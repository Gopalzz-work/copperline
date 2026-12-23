#include "fuzz_stock.h"
#include <stdint.h>
#include <stdlib.h>
#include "../src/sink.h"
#include "../src/stock.h"
#include "../src/stock_report.h"

enum { SEPARATOR_LEN = 5, REPORT_CAP = 1024 };

static CpJsonTree stock_tree; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpStockCheck stock_check; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

/* Return the start of the separator, or len. */
static size_t find_separator(const char *text, size_t len)
{
    static const char separator[] = "\n---\n";
    for (size_t i = 0U; i + (size_t)SEPARATOR_LEN <= len; ++i) {
        size_t same = 0U;
        while (same < (size_t)SEPARATOR_LEN
               && text[i + same] == separator[same]) {
            same++;
        }
        if (same == (size_t)SEPARATOR_LEN) {
            return i;
        }
    }
    return len;
}

/* The independent rule: a known verdict needs one result with one exact part,
 * a stated number and a fresh response. */
static void require_evidence(const CpStockCheck *check)
{
    size_t sufficient = 0U;
    for (size_t i = 0U; i < check->request.item_count; ++i) {
        const CpStockFinding *finding = &check->findings[i];
        uint64_t requested = check->request.items[i].requested;
        if (finding->verdict == CP_STOCK_UNKNOWN) {
            if (finding->reason == CP_STOCK_REASON_NONE) {
                abort();
            }
            continue;
        }
        if (!check->has_response || finding->reason != CP_STOCK_REASON_NONE
            || finding->result_count != 1U || finding->exact_count != 1U
            || finding->part == NULL || !finding->part->has_stock
            || check->freshness != CP_STOCK_TIME_FRESH) {
            abort();
        }
        if ((finding->part->stock >= requested)
            != (finding->verdict == CP_STOCK_SUFFICIENT)) {
            abort();
        }
        sufficient += finding->verdict == CP_STOCK_SUFFICIENT ? 1U : 0U;
    }
    if (cp_stock_passed(check)
        != (check->request.item_count > 0U
            && sufficient == check->request.item_count)) {
        abort();
    }
}

static void evaluate(unsigned *sink)
{
    static const int64_t ages[] = {0, 3600, 86400, 86401, -300, -301};
    char report[REPORT_CAP];
    int64_t observed = stock_check.response.observed_at;
    for (size_t i = 0U; i < sizeof ages / sizeof ages[0]; ++i) {
        stock_check.clock = cp_stock_clock_from(observed + ages[i], true);
        stock_check.max_age_hours = (unsigned)CP_STOCK_DEFAULT_AGE_HOURS;
        cp_stock_evaluate(&stock_check);
        require_evidence(&stock_check);
        CpSink out;
        cp_sink_buffer(&out, report, sizeof report);
        if (!cp_stock_report_write_sink(&stock_check, &out)) {
            abort();
        }
        *sink ^= (unsigned)(out.len & 0xFFU);
    }
}

void cp_fuzz_stock(const char *text, size_t len, unsigned *sink)
{
    CpStockLoadError error;
    size_t split = find_separator(text, len);
    size_t second = split == len ? 0U : split + (size_t)SEPARATOR_LEN;
    bool request = cp_stock_request_load(text, split, &stock_tree,
                                         &stock_check.request, &error);
    *sink ^= (unsigned)(unsigned char)error.reason[0];
    stock_check.has_response = cp_stock_response_load(&text[second],
        len - second, &stock_tree, &stock_check.response, &error);
    *sink ^= (unsigned)(unsigned char)error.reason[0];
    if (request) {
        evaluate(sink);
    }
}
