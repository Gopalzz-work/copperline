#include "obligation_check.h"
#include "board_args.h"
#include "layout_obligation_file.h"
#include "platform/platform.h"
#include "text.h"

/* The order of the findings. A pass is only counted. */
static const CpOblState shown[] = {
    CP_OBL_FAIL, CP_OBL_NOT_CHECKED, CP_OBL_NOT_APPLICABLE, CP_OBL_WAIVED
};

enum {
    SHOWN = (int)(sizeof shown / sizeof shown[0]),
    /* states has this for an obligation that an engineer removed. */
    REMOVED = CP_OBL_WAIVED + 1,
    CHECK_ITEMS = 256
};

/* The reader of a file says in the message what is wrong and where. Its reason
 * is the measured value. */
static const CpRefusalRule rules[] = {
    {"missing_obligations", NULL, "obligations_file", CP_REFUSAL_FILE, "no file",
     "a file beside the board with its layout obligations"},
    {"unreadable_obligations", NULL, "obligations_file", CP_REFUSAL_FILE,
     "a file that cannot be read", "a regular file beside the board"},
    {"obligations_too_large", NULL, "obligations_file", CP_REFUSAL_FILE,
     "more bytes than the limit", "50331648 bytes, and 262144 bytes for a layout profile"},
    {"invalid_obligations", NULL, "obligations_content", CP_REFUSAL_FILE, NULL,
     "the format copperline.layout-obligations.v1"},
    {"invalid_profile", NULL, "profile_content", CP_REFUSAL_FILE, NULL,
     "the format copperline.layout-profile.v1"},
    {"unknown_obligation", NULL, "obligation_exists", CP_REFUSAL_QUERY, "0 found",
     "an obligation of this board that is not removed"},
    {"stopped", NULL, "time", CP_REFUSAL_FILE, "a check that was stopped", "a complete check"},
    {"usage", "A page needs", "arguments", CP_REFUSAL_ARGUMENT, NULL,
     "a whole number, and from 1 for --limit"},
    {"usage", "An obligation has", "arguments", CP_REFUSAL_ARGUMENT, NULL,
     "an ID such as OB-014"}
};

const CpRefusalTable cp_obligation_refusals = {
    rules, sizeof rules / sizeof rules[0], &cp_board_refusals
};

/* Files */

static bool fail_file(CpError *error, const char *reason, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", reason, message,
        "Put the file of this board beside it. docs/layout-obligations.md gives its name and content.");
    return false;
}

/* The directory of the board. The file must be in it, also behind a link. */
static bool directory_of(const char *path, char out[CP_PATH_CAP])
{
    char full[CP_PATH_CAP];
    char parent[CP_PATH_CAP];
    char base[CP_NAME_CAP];
    CpText text;
    cp_text_init(&text, full, sizeof full);
    cp_text_add(&text, cp_platform_is_absolute(path) ? "" : "./");
    cp_text_add(&text, path);
    return (bool)(!text.failed && cp_path_split_parent(parent, base, full)
                  && cp_platform_canonical(out, parent));
}

static bool read_all(CpPlatformFile *file, char *text, size_t cap, size_t *len)
{
    size_t got = 1U;
    *len = 0U;
    for (size_t step = 0U; step < cap && got > 0U && *len < cap; ++step) {
        if (cp_platform_file_read(file, text + *len, cap - *len, &got) != CP_FILE_OK) {
            return false;
        }
        *len += got;
    }
    return true;
}

/* Read a file. cap is one byte more than the largest file. */
static bool read_file(const char *path, char *text, size_t cap, size_t *len, CpError *error)
{
    char directory[CP_PATH_CAP];
    CpPlatformFile file = {-1, NULL, false, {0}};
    if (!directory_of(path, directory)
        || cp_platform_file_open(&file, directory, path) != CP_FILE_OK) {
        return fail_file(error, "unreadable_obligations",
            "A file beside the board is not a readable regular file.");
    }
    bool good = read_all(&file, text, cap, len);
    bool closed = cp_platform_file_close(&file);
    if (!good || !closed) {
        return fail_file(error, "unreadable_obligations",
            "A file beside the board cannot be read completely.");
    }
    return *len < cap ? true : fail_file(error, "obligations_too_large",
        "A file beside the board is larger than its documented limit.");
}

/* Keep the reason of the reader as the measured value. */
static bool fail_content(CpOblWork *work, const char *reason, CpRefusalFacts *facts,
                         CpError *error)
{
    (void)cp_copy(work->problem, sizeof work->problem, error->reason);
    (void)cp_copy(error->reason, sizeof error->reason, reason);
    facts->measured = work->problem;
    return false;
}

static bool load_profile(CpOblWork *work, CpRefusalFacts *facts, CpError *error)
{
    size_t len = 0U;
    work->has_profile = (bool)(cp_platform_entry_kind(work->profile_path) != CP_ENTRY_NONE);
    if (!work->has_profile) {
        return true;
    }
    facts->file = work->profile_path;
    if (!read_file(work->profile_path, work->profile_text, sizeof work->profile_text, &len,
                   error)) {
        return false;
    }
    return cp_profile_load(&work->profile, work->profile_text, len, &work->tree, error)
        ? true : fail_content(work, "invalid_profile", facts, error);
}

static bool name_files(CpOblWork *work, const char *board, CpRefusalFacts *facts,
                       CpError *error)
{
    work->has_profile = false;
    facts->file = board;
    if (!cp_board_args_beside(board, CP_OBL_FILE_SUFFIX, work->path)
        || !cp_board_args_beside(board, CP_OBL_PROFILE_SUFFIX, work->profile_path)) {
        return fail_file(error, "unreadable_obligations",
            "The path of the board is too long for the files beside it.");
    }
    return true;
}

bool cp_obligation_load_profile(CpOblWork *work, const char *board, CpRefusalFacts *facts,
                                CpError *error)
{
    if (!name_files(work, board, facts, error) || !load_profile(work, facts, error)) {
        return false;
    }
    facts->file = board;
    return true;
}

bool cp_obligation_load(CpOblWork *work, const char *board, CpRefusalFacts *facts,
                        CpError *error)
{
    size_t len = 0U;
    if (!name_files(work, board, facts, error)) {
        return false;
    }
    facts->file = work->path;
    if (cp_platform_entry_kind(work->path) == CP_ENTRY_NONE) {
        return fail_file(error, "missing_obligations",
            "The board has no file with layout obligations, so there is nothing to check.");
    }
    if (!read_file(work->path, work->text, sizeof work->text, &len, error)) {
        return false;
    }
    if (!cp_obl_load(&work->set, work->text, len, &work->tree, error)) {
        return fail_content(work, "invalid_obligations", facts, error);
    }
    if (!load_profile(work, facts, error)) {
        return false;
    }
    /* Without the approvals, no decision of an engineer has a proof. */
    (void)cp_obl_verify(&work->set, work->has_profile ? &work->profile : NULL, NULL);
    facts->file = board;
    return true;
}

/* States */

/* Judge one obligation. Return false if no checker gave a measurement. */
static bool judge_one(CpOblWork *work, const CpOblQuestion *question, size_t index, // NOLINT(bugprone-easily-swappable-parameters)
                      uint64_t board_hash)
{
    const CpObligation *item = &work->set.items[index];
    const CpOblMeasurement *measured = question->measure == NULL ? NULL
        : question->measure(question->context, &work->set, item);
    cp_obl_judge(&work->set, item, work->has_profile ? &work->profile : NULL, NULL, measured,
                 board_hash, &work->result);
    return (bool)(measured != NULL);
}

bool cp_obligation_judge(CpOblWork *work, const CpOblQuestion *question, uint64_t board_hash)
{
    cp_zero_bytes(work->counts, sizeof work->counts);
    work->removed = 0U;
    work->unmeasured = 0U;
    work->blocking = 0U;
    for (size_t i = 0U; i < work->set.count; ++i) {
        const CpObligation *item = &work->set.items[i];
        if (i % (size_t)CHECK_ITEMS == 0U && cp_platform_interrupted()) {
            return false;
        }
        if (!cp_obl_active(&work->set, item)) {
            work->states[i] = (uint8_t)REMOVED;
            work->removed++;
            continue;
        }
        bool measured = judge_one(work, question, i, board_hash);
        work->states[i] = (uint8_t)work->result.state;
        work->counts[work->result.state]++;
        if (work->result.state == CP_OBL_NOT_CHECKED && !measured) {
            work->unmeasured++;
        }
        if (item->mandatory && work->result.state != CP_OBL_PASS
            && work->result.state != CP_OBL_WAIVED) {
            work->blocking++;
        }
    }
    return true;
}

bool cp_obligation_passed(const CpOblWork *work)
{
    return (bool)(work->counts[CP_OBL_PASS] + work->counts[CP_OBL_WAIVED] > 0U
                  && work->counts[CP_OBL_FAIL] == 0U && work->counts[CP_OBL_NOT_CHECKED] == 0U
                  && work->blocking == 0U);
}

uint32_t cp_obligation_number(const char *id)
{
    uint32_t number = 0U;
    if (id[0] != 'O' || id[1] != 'B' || id[2] != '-'
        || !cp_board_args_number(&id[3], 1U, &number)
        || number > (uint32_t)CP_OBL_NUMBER_MAX) {
        return 0U;
    }
    return number;
}

/* The report */

static void put_profile(CpBoardJson *json, const CpOblWork *work)
{
    if (!work->has_profile) {
        return;
    }
    cp_board_json_field(json, "profile");
    cp_board_json_first(json, "file");
    cp_board_json_string(json, work->profile_path);
    cp_board_json_field(json, "id");
    cp_board_json_string(json, work->profile.id);
    cp_board_json_field(json, "revision");
    cp_board_json_string(json, work->profile.revision);
    cp_board_json_field(json, "unconfirmed_limits");
    cp_board_json_uint(json, work->profile.unconfirmed);
    cp_board_json_field(json, "adopted");
    cp_board_json_bool(json, cp_profile_adopted(&work->profile, &work->set));
    cp_board_json_raw(json, "}");
}

static void put_counts(CpBoardJson *json, const CpOblWork *work)
{
    cp_board_json_field(json, "counts");
    cp_board_json_first(json, "failed");
    cp_board_json_uint(json, work->counts[CP_OBL_FAIL]);
    cp_board_json_field(json, "not_checked");
    cp_board_json_uint(json, work->counts[CP_OBL_NOT_CHECKED]);
    cp_board_json_field(json, "not_applicable");
    cp_board_json_uint(json, work->counts[CP_OBL_NOT_APPLICABLE]);
    cp_board_json_field(json, "waived");
    cp_board_json_uint(json, work->counts[CP_OBL_WAIVED]);
    cp_board_json_field(json, "passed");
    cp_board_json_uint(json, work->counts[CP_OBL_PASS]);
    cp_board_json_field(json, "removed");
    cp_board_json_uint(json, work->removed);
    cp_board_json_raw(json, "}");
}

/* Say what this version cannot measure. A limit or an input that the caller
 * finds does not change it, so this counts each first reason. */
static void put_unmeasured(CpBoardJson *json, const CpOblWork *work)
{
    if (work->unmeasured == 0U) {
        return;
    }
    cp_board_json_field(json, "unmeasured");
    cp_board_json_first(json, "count");
    cp_board_json_uint(json, work->unmeasured);
    cp_board_json_field(json, "message");
    cp_board_json_string(json,
        "This version has no checker for them. A limit or an input does not change that: the reason is then no_measurement. Report them, or ask the engineer to waive the missing check.");
    cp_board_json_raw(json, "}");
}

/* The bytes of a text in a reply. See CpBoardJson. */
static size_t size_of(const char *text)
{
    CpBoardJson json;
    cp_board_json_init(&json, NULL);
    cp_board_json_raw(&json, text);
    return json.bytes;
}

/* Write the finding of work->result to work->finding. Return false if it has no
 * place there. */
static bool write_finding(CpOblWork *work)
{
    CpSink sink;
    CpJsonWriter w;
    cp_sink_buffer(&sink, work->finding, sizeof work->finding - 1U);
    cp_json_write_init_sink(&w, &sink);
    cp_obl_result_write(&w, NULL, &work->set, &work->result);
    if (w.failed || cp_sink_overflowed(&sink) || sink.failed) {
        return false;
    }
    work->finding[sink.len] = '\0';
    return true;
}

/* A finding that is larger than its page: the main facts, and how to get the
 * rest. The texts have a limit, so this is always small. */
static void put_short(CpBoardJson *json, const CpOblWork *work, bool alone)
{
    char id[CP_OBL_ID_CAP];
    const CpOblResult *result = &work->result;
    const CpObligation *item = &work->set.items[cp_obl_find(&work->set, result->number)];
    (void)cp_obl_id(result->number, id, sizeof id);
    cp_board_json_first(json, "obligation");
    cp_board_json_string(json, id);
    cp_board_json_field(json, "rule");
    cp_board_json_string(json, cp_obl_rule(item->rule)->name);
    cp_board_json_field(json, "state");
    cp_board_json_string(json, cp_obl_state_name(result->state));
    cp_board_json_field(json, "reason");
    cp_board_json_string(json, cp_obl_reason_name(result->reason));
    cp_board_json_field(json, "mandatory");
    cp_board_json_bool(json, item->mandatory);
    cp_board_json_field(json, "statement");
    cp_board_json_string(json, item->statement);
    cp_board_json_field(json, "cut");
    cp_board_json_string(json, alone
        ? "This finding is too large for one reply. The obligations file has all its objects."
        : "This finding is too large for this page. Use --obligation with its ID to get all of it.");
    cp_board_json_raw(json, "}");
}

/* Add one finding to the page. Return false if the page is full. */
static bool put_finding(CpBoardJson *json, CpBoardJsonPage *page, const CpOblWork *work,
                        bool complete, bool alone)
{
    size_t bytes = complete ? size_of(work->finding) : SIZE_MAX;
    bool whole = (bool)(bytes <= page->size);
    if (!whole) {
        CpBoardJson size;
        cp_board_json_init(&size, NULL);
        put_short(&size, work, alone);
        bytes = size.bytes;
    }
    if (!cp_board_json_page_take(json, page, bytes)) {
        return false;
    }
    if (whole) {
        cp_board_json_raw(json, work->finding);
    } else {
        put_short(json, work, alone);
    }
    return true;
}

/* What one page needs. skip is the number of findings before the page. */
typedef struct {
    CpBoardJson *json;
    CpOblWork *work;
    const CpOblQuestion *question;
    uint64_t board_hash;
    size_t skip;
} PageWork;

/* Add the findings with one state. */
static void put_state(PageWork *to, CpBoardJsonPage *page, CpOblState state)
{
    CpOblWork *work = to->work;
    for (size_t i = 0U; i < work->set.count && !page->full; ++i) {
        if (work->states[i] != (uint8_t)state) {
            continue;
        }
        if (to->skip > 0U) {
            to->skip--;
            continue;
        }
        (void)judge_one(work, to->question, i, to->board_hash);
        (void)put_finding(to->json, page, work, write_finding(work), false);
    }
}

static void put_findings(CpBoardJson *json, CpOblWork *work, const CpOblQuestion *question,
                         uint64_t board_hash)
{
    CpBoardJsonPage page;
    PageWork to = {json, work, question, board_hash, question->from};
    size_t total = 0U;
    for (int s = 0; s < (int)SHOWN; ++s) {
        total += work->counts[shown[s]];
    }
    cp_board_json_page_open(json, &page, "findings", question->from, question->limit, total);
    for (int s = 0; s < (int)SHOWN; ++s) {
        put_state(&to, &page, shown[s]);
    }
    cp_board_json_page_close(json, &page, total);
}

static void put_one(CpBoardJson *json, CpOblWork *work, const CpOblQuestion *question,
                    uint64_t board_hash)
{
    CpBoardJsonPage page;
    (void)judge_one(work, question, cp_obl_find(&work->set, question->number), board_hash);
    cp_board_json_page_open(json, &page, "findings", 0U, 1U, 1U);
    (void)put_finding(json, &page, work, write_finding(work), true);
    cp_board_json_page_close(json, &page, 1U);
}

bool cp_obligation_report(CpOblWork *work, const CpOblQuestion *question,
                          const CpBoardResult *result, uint64_t board_hash, CpSink *out)
{
    static const CpBoardHeading heading = {
        "copperline.board-obligations.v1", "check obligations"
    };
    CpBoardJson json;
    cp_board_json_init(&json, out);
    if (cp_board_report_heading(&json, &heading, result)) {
        cp_board_json_field(&json, "complete");
        cp_board_json_bool(&json, (bool)(work->counts[CP_OBL_NOT_CHECKED] == 0U));
        cp_board_json_field(&json, "obligations_file");
        cp_board_json_string(&json, work->path);
        put_profile(&json, work);
        put_counts(&json, work);
        put_unmeasured(&json, work);
        if (question->number > 0U) {
            put_one(&json, work, question, board_hash);
        } else {
            put_findings(&json, work, question, board_hash);
        }
    }
    return cp_board_json_finish(&json);
}
