#include "stock_report.h"
#include "json_write.h"
#include "text.h"

enum { SUMMARY_CAP = 384 };

/* The shared writer keeps the output error until cp_json_write_finish. */

/* A shortage is known, also when another item is unknown. */
static CpStockVerdict overall(const CpStockCheck *check)
{
    if (cp_stock_passed(check)) {
        return CP_STOCK_SUFFICIENT;
    }
    return check->counts[CP_STOCK_INSUFFICIENT] + check->counts[CP_STOCK_ZERO]
            > 0U ? CP_STOCK_INSUFFICIENT : CP_STOCK_UNKNOWN;
}

static const char *result_text(const CpStockCheck *check)
{
    if (!check->ran) {
        return "The stock check did not run.";
    }
    switch (overall(check)) {
    case CP_STOCK_SUFFICIENT:
        return "The response states sufficient stock for each item.";
    case CP_STOCK_INSUFFICIENT:
    case CP_STOCK_ZERO:
        return "The response states less stock than requested for at least one item.";
    case CP_STOCK_UNKNOWN:
    case CP_STOCK_VERDICT_COUNT:
    default:
        return "The stock of at least one item is unknown. Unknown stock is not a pass.";
    }
}

/* A reader of this one line must not take stated or synthetic data for a
 * current answer of the provider. */
static void write_summary(CpJsonWriter *w, const CpStockCheck *check)
{
    char line[SUMMARY_CAP] = {0};
    CpText text;
    cp_text_init(&text, line, sizeof line);
    cp_text_add(&text, result_text(check));
    if (check->ran && check->has_response
        && check->response.origin == CP_STOCK_ORIGIN_SYNTHETIC) {
        cp_text_add(&text, " The response is synthetic, not real stock.");
    }
    if (check->ran && check->has_response
        && check->response.origin == CP_STOCK_ORIGIN_MANUAL_ENTRY) {
        cp_text_add(&text,
            " The response is a manual entry, not a direct answer of the provider.");
    }
    if (check->ran && check->clock.from_argument) {
        cp_text_add(&text,
            " The caller stated the time with --as-of, so this does not show current stock.");
    }
    cp_json_write_text(w, "summary", line);
}

static void write_request(CpJsonWriter *w, const CpStockRequest *request)
{
    cp_json_write_object(w, "request");
    cp_json_write_text(w, "content_hash", request->hash);
    cp_json_write_uint(w, "build_quantity", request->build_quantity);
    cp_json_write_end(w);
}

static void write_response(CpJsonWriter *w, const CpStockCheck *check)
{
    const CpStockResponse *response = &check->response;
    if (!check->has_response) {
        cp_json_write_null(w, "response");
        return;
    }
    cp_json_write_object(w, "response");
    cp_json_write_text(w, "content_hash", response->hash);
    cp_json_write_text(w, "provider", response->provider);
    cp_json_write_text(w, "origin", cp_stock_origin_name(response->origin));
    cp_json_write_text(w, "observed_at", response->observed_text);
    cp_json_write_text(w, "freshness",
                       cp_stock_freshness_name(check->freshness));
    if (check->freshness == CP_STOCK_TIME_FRESH
        || check->freshness == CP_STOCK_TIME_STALE) {
        cp_json_write_uint(w, "age_s", (unsigned long long)check->age_s);
    } else {
        cp_json_write_null(w, "age_s");
    }
    cp_json_write_uint(w, "result_count",
                       (unsigned long long)response->result_count);
    cp_json_write_uint(w, "results_not_requested",
                       (unsigned long long)check->results_not_requested);
    cp_json_write_end(w);
}

static void write_time(CpJsonWriter *w, const CpStockCheck *check)
{
    char as_of[CP_STOCK_TIME_CAP] = {0};
    bool known = (bool)(check->clock.known
                        && cp_stock_time_format(check->clock.seconds, as_of));
    cp_json_write_optional(w, "as_of", known ? as_of : "");
    cp_json_write_text(w, "as_of_source",
        check->clock.from_argument ? "argument" : "system_clock");
    cp_json_write_uint(w, "max_age_hours", check->max_age_hours);
}

static void write_live(CpJsonWriter *w, const CpStockLiveState *live)
{
    cp_json_write_object(w, "live_lookup");
    cp_json_write_bool(w, "enabled", live->enabled);
    cp_json_write_bool(w, "contract_verified", live->contract_verified);
    cp_json_write_end(w);
}

static void write_counts(CpJsonWriter *w, const CpStockCheck *check)
{
    static const CpStockVerdict order[] = {CP_STOCK_SUFFICIENT,
        CP_STOCK_INSUFFICIENT, CP_STOCK_ZERO, CP_STOCK_UNKNOWN};
    cp_json_write_object(w, "counts");
    cp_json_write_uint(w, "items",
                       (unsigned long long)check->request.item_count);
    for (size_t i = 0U; i < sizeof order / sizeof order[0]; ++i) {
        cp_json_write_uint(w, cp_stock_verdict_name(order[i]),
                           (unsigned long long)check->counts[order[i]]);
    }
    cp_json_write_end(w);
}

static void write_price(CpJsonWriter *w, const char *key,
                        const CpStockPrice *price)
{
    cp_json_write_object(w, key);
    cp_json_write_uint(w, "min_quantity", price->min_quantity);
    cp_json_write_text(w, "unit_price", price->unit_price);
    cp_json_write_end(w);
}

/* Each member is there only if the response states it. */
static void write_offer(CpJsonWriter *w, const CpStockResponse *response,
                        const CpStockFinding *finding)
{
    const CpStockPart *part = finding->part;
    if (part == NULL) {
        return;
    }
    if (part->currency[0] != '\0') {
        cp_json_write_text(w, "currency", part->currency);
    }
    if (part->price_count > 0U) {
        cp_json_write_array(w, "price_breaks");
        for (size_t i = 0U; i < part->price_count; ++i) {
            write_price(w, NULL, &response->prices[part->price_start + i]);
        }
        cp_json_write_end(w);
        if (finding->price == NULL) {
            cp_json_write_null(w, "applicable_price_break");
        } else {
            write_price(w, "applicable_price_break", finding->price);
        }
    }
    if (part->assembly_type[0] != '\0') {
        cp_json_write_text(w, "assembly_type", part->assembly_type);
    }
}

static void write_match(CpJsonWriter *w, const CpStockResponse *response,
                        const CpStockFinding *finding)
{
    const CpStockPart *part = finding->part;
    bool answered = (bool)(finding->result_count > 0U);
    cp_json_write_optional(w, "provider", answered ? response->provider : "");
    cp_json_write_optional(w, "provider_part_id",
                           part == NULL ? "" : part->provider_part_id);
    cp_json_write_optional(w, "observed_at",
                           answered ? response->observed_text : "");
    if (part != NULL && part->has_stock) {
        cp_json_write_uint(w, "available_stock", part->stock);
    } else {
        cp_json_write_null(w, "available_stock");
    }
    cp_json_write_uint(w, "result_count",
                       (unsigned long long)finding->result_count);
    cp_json_write_uint(w, "exact_match_count",
                       (unsigned long long)finding->exact_count);
    cp_json_write_uint(w, "other_part_count",
                       (unsigned long long)finding->other_count);
    if (finding->result != NULL && finding->result->has_retry) {
        cp_json_write_uint(w, "retry_after_s", finding->result->retry_after_s);
    }
    write_offer(w, response, finding);
}

static void write_item(CpJsonWriter *w, const CpStockCheck *check, size_t index)
{
    const CpStockItem *item = &check->request.items[index];
    const CpStockFinding *finding = &check->findings[index];
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "manufacturer", item->identity.manufacturer);
    cp_json_write_text(w, "orderable_id", item->identity.orderable_id);
    cp_json_write_text(w, "package", item->identity.package);
    cp_json_write_optional(w, "requested_provider_part_id",
                           item->provider_part_id);
    cp_json_write_array(w, "references");
    for (size_t i = 0U; i < item->reference_count; ++i) {
        cp_json_write_text(w, NULL,
            check->request.references[item->reference_start + i]);
    }
    cp_json_write_end(w);
    cp_json_write_uint(w, "quantity_per_board", item->quantity_per_board);
    cp_json_write_uint(w, "requested_quantity", item->requested);
    cp_json_write_text(w, "verdict", cp_stock_verdict_name(finding->verdict));
    cp_json_write_optional(w, "reason", cp_stock_reason_name(finding->reason));
    write_match(w, &check->response, finding);
    cp_json_write_end(w);
}

static void write_limit(CpJsonWriter *w, const char *code, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *message)
{
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "code", code);
    cp_json_write_text(w, "message", message);
    cp_json_write_end(w);
}

static void write_not_checked(CpJsonWriter *w, const CpStockCheck *check)
{
    cp_json_write_array(w, "not_checked");
    write_limit(w, "electrical",
        "This is not an electrical check. Stock does not show that a part is suitable.");
    write_limit(w, "reservation",
        "This is not a reservation, an order or an approval. Stock can change at any time.");
    write_limit(w, "replacement",
        "Copperline did not select or suggest another part. A different part needs a new check part result.");
    write_limit(w, "live_lookup",
        "Live lookup is off. Nobody verified it with the provider.");
    write_limit(w, "attrition",
        "The requested quantity does not include assembly attrition or spare parts.");
    write_limit(w, "references",
        "The references and the quantities were not compared with a design.");
    if (check->has_response) {
        write_limit(w, "response_source",
            "The response file states its provider, origin and time. Copperline did not verify them.");
    }
    if (check->response.origin == CP_STOCK_ORIGIN_SYNTHETIC) {
        write_limit(w, "synthetic_response",
            "The response is synthetic. It is not evidence of real stock.");
    }
    if (check->clock.from_argument) {
        write_limit(w, "as_of",
            "The caller stated the time of the check. It was not compared with the system clock.");
    }
    cp_json_write_end(w);
}

static void write_error(CpJsonWriter *w, const CpStockCheck *check)
{
    const CpError *error = &check->error;
    if (error->status == CP_STATUS_OK) {
        cp_json_write_null(w, "error");
        return;
    }
    cp_json_write_object(w, "error");
    cp_json_write_text(w, "category", error->category);
    cp_json_write_text(w, "reason", error->reason);
    cp_json_write_text(w, "message", error->message);
    cp_json_write_optional(w, "path", check->error_path);
    cp_json_write_text(w, "recovery", error->recovery);
    cp_json_write_end(w);
}

static void write_body(CpJsonWriter *w, const CpStockCheck *check)
{
    write_time(w, check);
    write_request(w, &check->request);
    write_response(w, check);
    write_live(w, &check->live);
    write_counts(w, check);
    cp_json_write_array(w, "items");
    for (size_t i = 0U; i < check->request.item_count; ++i) {
        write_item(w, check, i);
    }
    cp_json_write_end(w);
    write_not_checked(w, check);
}

bool cp_stock_report_write(const CpStockCheck *check, FILE *out)
{
    CpSink sink;
    cp_sink_file(&sink, out);
    return cp_stock_report_write_sink(check, &sink);
}

bool cp_stock_report_write_sink(const CpStockCheck *check, CpSink *sink)
{
    if (check == NULL || sink == NULL) {
        return false;
    }
    CpJsonWriter w;
    cp_json_write_init_sink(&w, sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", "copperline.stock-check.v1");
    cp_json_write_text(&w, "operation", "check_stock");
    cp_json_write_text(&w, "checker", "copperline.stock-checker.1");
    cp_json_write_bool(&w, "ok", cp_stock_passed(check));
    cp_json_write_bool(&w, "complete",
        (bool)(check->ran && check->counts[CP_STOCK_UNKNOWN] == 0U));
    cp_json_write_bool(&w, "changed", false);
    write_summary(&w, check);
    cp_json_write_optional(&w, "outcome",
        check->ran ? cp_stock_verdict_name(overall(check)) : "");
    if (check->ran) {
        write_body(&w, check);
    }
    write_error(&w, check);
    cp_json_write_end(&w);
    return cp_json_write_finish(&w);
}
