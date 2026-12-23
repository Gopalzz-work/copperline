#include "tool_run.h"
#include <time.h>
#include "board_json.h"
#include "text.h"

static const char poll_text[] =
    "The work continues. Call inspect_run with this run_id for the result, or cancel_run to stop it.";
static const char stop_text[] =
    "The run stops at its next check. Call inspect_run with this run_id to see that it ended.";
static const char end_text[] = "Call inspect_run with this run_id for the result.";
static const char gone_text[] = "The run has no result. Send the first call again if you need it.";

/* The current time as ISO 8601 text. */
static void date_text(char out[CP_RUN_TIME_CAP])
{
    const time_t now = time(NULL);
    /* The engine has one thread, and the result is used at once. */
    const struct tm *utc = now == (time_t)-1 ? NULL : gmtime(&now); // NOLINT(concurrency-mt-unsafe)
    if (utc == NULL || strftime(out, CP_RUN_TIME_CAP, "%Y-%m-%dT%H:%M:%SZ", utc) == 0U) {
        (void)cp_copy(out, CP_RUN_TIME_CAP, "1970-01-01T00:00:00Z");
    }
}

void cp_run_start(CpRunStore *store, uint64_t now, unsigned time_limit_ms) // NOLINT(bugprone-easily-swappable-parameters)
{
    for (size_t i = 0U; i < (size_t)CP_RUN_COUNT; ++i) {
        store->runs[i].state = CP_RUN_FREE;
    }
    store->start = now;
    store->number = 0U;
    store->time_limit_ms = time_limit_ms;
    store->picture_run = CP_TOOL_RUN_NONE;
    store->picture_size = 0U;
}

bool cp_run_ended(const CpRun *run)
{
    return (bool)(run->state == CP_RUN_COMPLETED || run->state == CP_RUN_FAILED
                  || run->state == CP_RUN_CANCELLED);
}

static bool is_old(const CpRun *run, uint64_t now)
{
    return (bool)(cp_run_ended(run) && now >= run->ended
                  && now - run->ended >= (uint64_t)CP_RUN_KEEP_MS);
}

/* 0 is the first to go. */
static int rank(const CpRun *run, uint64_t now)
{
    if (is_old(run, now)) {
        return 0;
    }
    return run->given ? 1 : 2;
}

static bool goes_first(const CpRun *left, const CpRun *right, uint64_t now)
{
    int a = rank(left, now);
    int b = rank(right, now);
    return (bool)(a < b || (a == b && left->ended < right->ended));
}

/* A slot that is free, or the oldest run that is not kept any more. Without
 * one, a new run takes the place of a result, first of one that the client has.
 * So each long call gets an ID: fewer calls can wait than there are slots. */
static int find_slot(const CpRunStore *store, uint64_t now)
{
    int found = CP_TOOL_RUN_NONE;
    for (int i = 0; i < (int)CP_RUN_COUNT; ++i) {
        const CpRun *run = &store->runs[i];
        if (run->state == CP_RUN_FREE) {
            return i;
        }
        if (cp_run_ended(run)
            && (found == CP_TOOL_RUN_NONE || goes_first(run, &store->runs[found], now))) {
            found = i;
        }
    }
    return found;
}

/* The ID has the start time of the server, so an ID of an earlier server does
 * not find another run. */
static void make_id(const CpRunStore *store, char out[CP_RUN_ID_CAP])
{
    static const char hex[] = "0123456789abcdef";
    CpText text;
    cp_text_init(&text, out, CP_RUN_ID_CAP);
    cp_text_add(&text, "run-");
    for (unsigned shift = 48U; shift > 0U; shift -= 4U) {
        cp_text_char(&text, hex[(store->start >> (shift - 4U)) & 0xFU]);
    }
    cp_text_char(&text, '-');
    cp_text_uint(&text, store->number);
}

int cp_run_open(CpRunStore *store, const CpToolCall *call, CpRunState state, uint64_t now)
{
    int slot = find_slot(store, now);
    if (slot == CP_TOOL_RUN_NONE) {
        return slot;
    }
    CpRun *run = &store->runs[slot];
    if (store->picture_run == slot) {
        store->picture_run = CP_TOOL_RUN_NONE;
    }
    store->number++;
    make_id(store, run->id);
    run->tool = call->tool;
    run->received = call->received;
    run->started = now;
    run->worked = false;
    run->given = false;
    run->ended = 0U;
    run->is_error = false;
    run->picture = false;
    run->length = 0U;
    date_text(run->created);
    cp_run_set(run, state, now);
    return slot;
}

int cp_run_find(const CpRunStore *store, const char *id)
{
    for (int i = 0; i < (int)CP_RUN_COUNT; ++i) {
        if (store->runs[i].state != CP_RUN_FREE && cp_text_is(id, store->runs[i].id)) {
            return i;
        }
    }
    return CP_TOOL_RUN_NONE;
}

void cp_run_set(CpRun *run, CpRunState state, uint64_t now) // NOLINT(bugprone-easily-swappable-parameters)
{
    run->state = state;
    run->worked = (bool)(run->worked || state == CP_RUN_RUNNING);
    date_text(run->updated);
    if (cp_run_ended(run)) {
        run->ended = now;
    }
}

const char *cp_run_state_name(CpRunState state)
{
    switch (state) {
    case CP_RUN_QUEUED: return "queued";
    case CP_RUN_RUNNING: return "running";
    case CP_RUN_STOPPING: return "stopping";
    case CP_RUN_COMPLETED: return "completed";
    case CP_RUN_CANCELLED: return "cancelled";
    case CP_RUN_FAILED:
    case CP_RUN_FREE:
    default: return "failed";
    }
}

static const char *next_text(const CpRun *run)
{
    switch (run->state) {
    case CP_RUN_QUEUED:
    case CP_RUN_RUNNING: return poll_text;
    case CP_RUN_STOPPING: return stop_text;
    case CP_RUN_COMPLETED: return end_text;
    case CP_RUN_CANCELLED:
    case CP_RUN_FAILED:
    case CP_RUN_FREE:
    default: return gone_text;
    }
}

static uint64_t passed(uint64_t from, uint64_t to)
{
    return to > from ? to - from : 0U;
}

void cp_run_write(CpSink *out, const CpRunStore *store, const CpRun *run, // NOLINT(bugprone-easily-swappable-parameters)
                  const char *operation, uint64_t now)
{
    CpBoardJson json;
    uint64_t end = cp_run_ended(run) ? run->ended : now;
    uint64_t ran = run->worked ? passed(run->started, end) : 0U;
    uint64_t limit = store->time_limit_ms;
    cp_board_json_init(&json, out);
    cp_board_json_first(&json, "schema");
    cp_board_json_string(&json, "copperline.board-run.v1");
    cp_board_json_field(&json, "ok");
    cp_board_json_bool(&json, true);
    cp_board_json_field(&json, "operation");
    cp_board_json_string(&json, operation);
    cp_board_json_field(&json, "run");
    cp_board_json_first(&json, "run_id");
    cp_board_json_string(&json, run->id);
    cp_board_json_field(&json, "tool");
    cp_board_json_string(&json, run->tool->name);
    cp_board_json_field(&json, "state");
    cp_board_json_string(&json, cp_run_state_name(run->state));
    cp_board_json_field(&json, "waited_ms");
    cp_board_json_uint(&json, passed(run->received, end) - ran);
    cp_board_json_field(&json, "ran_ms");
    cp_board_json_uint(&json, ran);
    cp_board_json_field(&json, "time_limit_ms");
    cp_board_json_uint(&json, limit);
    cp_board_json_field(&json, "time_left_ms");
    cp_board_json_uint(&json, cp_run_ended(run) ? 0U : passed(ran, limit));
    cp_board_json_field(&json, "poll_ms");
    cp_board_json_uint(&json, cp_run_ended(run) ? 0U : (unsigned long long)CP_RUN_POLL_MS);
    cp_board_json_raw(&json, "}");
    cp_board_json_field(&json, "next");
    cp_board_json_string(&json, next_text(run));
    (void)cp_board_json_finish(&json);
}

/* A report with an error is a completed task, because the tool gave a result. */
void cp_run_write_task(CpJsonWriter *w, const CpRun *run)
{
    const char *status = "working";
    if (run->state == CP_RUN_CANCELLED) {
        status = "cancelled";
    } else if (cp_run_ended(run)) {
        status = "completed";
    }
    cp_json_write_text(w, "taskId", run->id);
    cp_json_write_text(w, "status", status);
    cp_json_write_text(w, "statusMessage", next_text(run));
    cp_json_write_text(w, "createdAt", run->created);
    cp_json_write_text(w, "lastUpdatedAt", run->updated);
    cp_json_write_uint(w, "ttlMs", (unsigned long long)CP_RUN_KEEP_MS);
    cp_json_write_uint(w, "pollIntervalMs", (unsigned long long)CP_RUN_POLL_MS);
}
