#include "upgrade_board.h"
#include "command_storage.h"
#include "text.h"
#include "toolchain.h"
#include "upgrade_cli.h"

/* The board of a project in an upgrade. The old KiCad proves the board of the
 * project, and the new one proves the staged copy. A finding is the same if it
 * has the same check and objects. An equal number of findings does not say that
 * they are the same. */

static const char *verdict_name(CpProofVerdict verdict)
{
    switch (verdict) {
    case CP_PROOF_PASS:
        return "pass";
    case CP_PROOF_FAIL:
        return "fail";
    case CP_PROOF_NOT_CHECKED:
    default:
        return "not_checked";
    }
}

/* The next free item, or NULL if the list is full. */
static CpUpgradeBoardItem *next_item(CpUpgradeBoard *board)
{
    if (board->item_count >= (size_t)CP_UPGRADE_BOARD_SHOWN) {
        board->cut = true;
        return NULL;
    }
    CpUpgradeBoardItem *item = &board->items[board->item_count];
    cp_zero_bytes(item, sizeof *item);
    board->item_count++;
    return item;
}

static void format_uuid(const CpDrcItem *item, char out[CP_UUID_CAP])
{
    static const char hex[] = "0123456789abcdef";
    size_t at = 0U;
    for (size_t i = 0U; i < (size_t)CP_DRC_ID_BYTES && item->has_uuid; ++i) {
        if (i == 4U || i == 6U || i == 8U || i == 10U) {
            out[at] = '-';
            at++;
        }
        out[at] = hex[item->id[i] / 16U];
        out[at + 1U] = hex[item->id[i] % 16U];
        at += 2U;
    }
    out[at] = '\0';
}

static CpUpgradeBoardItem *add_finding(const CpProofFinding *source,
                                       const char *change,
                                       CpUpgradeBoard *board)
{
    const CpDrcFinding *finding = source->finding;
    CpUpgradeBoardItem *item = next_item(board);
    if (item == NULL) {
        return NULL;
    }
    item->kind = "finding";
    item->change = change;
    item->blocking = cp_drc_blocks(finding);
    (void)cp_copy(item->check, sizeof item->check,
                  cp_drc_key(source->report, finding->check));
    const size_t length = finding->description.len;
    for (size_t i = 0U; i < length && length < sizeof item->text; ++i) {
        item->text[i] = finding->description.text[i];
    }
    for (size_t i = 0U; i < finding->item_count
         && i < (size_t)CP_UPGRADE_BOARD_OBJECTS; ++i) {
        format_uuid(&source->report->items[finding->first_item + i],
                    item->objects[i]);
    }
    return item;
}

static void add_findings(const CpProofList *list, CpProofChange change,
                         const char *name, CpUpgradeBoard *board)
{
    for (size_t i = 0U; i < list->count; ++i) {
        if (list->items[i].change == change) {
            (void)add_finding(&list->items[i], name, board);
        }
    }
}

/* A finding that only one of the two builds hides is "hidden" there. If both do
 * the same, the severity is the difference. */
static const char *level_name(const CpProofFinding *item, bool other_hidden)
{
    if (item->hidden && !other_hidden) {
        return "hidden";
    }
    if (item->finding->excluded) {
        return "excluded";
    }
    return item->finding->severity == CP_DRC_ERROR ? "error" : "warning";
}

/* The severity of a check without a setting in the project is that of KiCad, and
 * a weaker rule can hide a finding in one build only. The proof compares neither
 * of them, so look at the pairs again. Both lists are sorted in the order that
 * made the pairs. */
static void add_levels(const CpProofResult *result, CpUpgradeBoard *board)
{
    const CpProofList *now = &result->findings;
    const CpProofList *old = &result->earlier;
    size_t a = 0U;
    size_t b = 0U;
    while (a < now->count && b < old->count) {
        const CpProofFinding *after = &now->items[a];
        const CpProofFinding *before = &old->items[b];
        const int order = cp_drc_order(after->report, after->finding,
                                       before->report, before->finding);
        a += order <= 0 ? 1U : 0U;
        b += order >= 0 ? 1U : 0U;
        const char *level = level_name(after, before->hidden);
        const char *earlier = level_name(before, after->hidden);
        if (order != 0 || after->change != CP_PROOF_SAME
            || cp_text_is(level, earlier)) {
            continue;
        }
        board->same--;
        board->changed++;
        CpUpgradeBoardItem *item = add_finding(after, "changed", board);
        if (item != NULL) {
            item->level_before = earlier;
            item->level_after = level;
        }
    }
}

static bool has_problem(const CpProofResult *result, CpProofCode code,
                        const char *subject)
{
    for (size_t i = 0U; i < result->problem_count; ++i) {
        const CpProofProblem *item = &result->problems[i];
        if (item->code == code
            && (subject == NULL || cp_text_is(item->subject, subject))) {
            return true;
        }
    }
    return false;
}

static void add_problem(const CpProofProblem *problem, const char *change,
                        CpUpgradeBoard *board)
{
    CpUpgradeBoardItem *item = next_item(board);
    if (item != NULL) {
        item->kind = cp_proof_code_name(problem->code);
        item->change = change;
        item->blocking = (bool)(problem->verdict == CP_PROOF_FAIL);
        (void)cp_copy(item->check, sizeof item->check, problem->subject);
    }
}

/* CODE_GAP: KiCad did not examine something, cut a list, or Copperline cannot
 * prove that a check has its strictest limit. Nobody knows if the two builds
 * agree there, also when both have the reason. CODE_RESULT: a finding of an
 * examined part, or a state that hides no difference between the two builds. */
typedef enum {
    CODE_NEW = 0,
    CODE_GAP = 1,
    CODE_RESULT = 2
} CodeClass;

/* Each code needs a class. installed_versions_upgrade compares this list with
 * CpProofCode. */
static const CodeClass code_classes[] = {
    [CP_PROOF_RULES_NOT_LOADED] = CODE_GAP,
    [CP_PROOF_MANDATORY_IGNORED] = CODE_GAP,
    [CP_PROOF_VIOLATIONS] = CODE_RESULT,
    [CP_PROOF_EXCLUDED] = CODE_RESULT,
    [CP_PROOF_HIDDEN] = CODE_RESULT,
    [CP_PROOF_LIST_CUT] = CODE_GAP,
    /* The board has no copper, so nothing is left out. */
    [CP_PROOF_NOTHING_TO_CHECK] = CODE_RESULT,
    [CP_PROOF_PARITY_NOT_RUN] = CODE_GAP,
    [CP_PROOF_RULES_NOT_UNDERSTOOD] = CODE_GAP,
    [CP_PROOF_RULE_ORDER] = CODE_GAP,
    [CP_PROOF_STRICTER_NOT_RUN] = CODE_GAP,
    [CP_PROOF_STRICTER_NOT_LOADED] = CODE_GAP,
    [CP_PROOF_FILLS_NOT_COPIED] = CODE_GAP,
    [CP_PROOF_ZONE_RULES] = CODE_GAP,
    [CP_PROOF_ZERO_CLEARANCE] = CODE_GAP,
    [CP_PROOF_TUNING_PROFILE] = CODE_GAP,
    [CP_PROOF_CLASS_PRIORITY] = CODE_GAP,
    [CP_PROOF_MICROVIA_SIZE] = CODE_GAP,
    [CP_PROOF_PAIR_CLEARANCE] = CODE_GAP,
    [CP_PROOF_NEGATIVE_CLEARANCE] = CODE_GAP,
    [CP_PROOF_NOT_EXAMINED] = CODE_GAP,
    /* KiCad examined another text than that of the project. */
    [CP_PROOF_PLACE_TEXT] = CODE_GAP,
    /* Both builds examined the text with the fonts of this computer. */
    [CP_PROOF_FONT_TEXT] = CODE_RESULT,
    /* KiCad examined only the default variant. */
    [CP_PROOF_VARIANT_TEXT] = CODE_GAP,
    /* KiCad gives no finding for this variable. */
    [CP_PROOF_ENVIRONMENT_VARIABLE] = CODE_GAP,
    /* KiCad did not compare a footprint with its library. */
    [CP_PROOF_LIBRARY_MISSING] = CODE_GAP,
    /* The limit of its list and the effect of rules on it are not known. */
    [CP_PROOF_UNKNOWN_CHECK] = CODE_GAP};

_Static_assert(sizeof code_classes / sizeof code_classes[0]
                   == (size_t)CP_PROOF_UNKNOWN_CHECK + 1U,
               "each code needs a class");

/* A code without a class counts as a gap. */
static bool is_gap(const CpProofProblem *problem)
{
    return (bool)(code_classes[problem->code] != CODE_RESULT);
}

static bool has_gap(const CpProofResult *result)
{
    bool found = false;
    for (size_t i = 0U; i < result->problem_count; ++i) {
        found = (bool)(found || is_gap(&result->problems[i]));
    }
    return found;
}

/* Each reason of one proof for a comparison that is not complete. The other proof
 * has it too, or it does not. */
static void add_reasons(const CpProofResult *from, const CpProofResult *other, // NOLINT(bugprone-easily-swappable-parameters)
                        bool shared, const char *change, CpUpgradeBoard *board)
{
    for (size_t i = 0U; i < from->problem_count; ++i) {
        const CpProofProblem *problem = &from->problems[i];
        if (is_gap(problem)
            && has_problem(other, problem->code, problem->subject) == shared) {
            add_problem(problem, change, board);
        }
    }
}

/* A check that is off in one build only finds nothing there, and this can look
 * like the same result. A mandatory check that is off is a problem of the proof. */
static void add_ignored(const CpDrcReport *before, const CpDrcReport *after, // NOLINT(bugprone-easily-swappable-parameters)
                        CpUpgradeBoard *board)
{
    for (size_t i = 0U; i < cp_drc_check_count(); ++i) {
        if (cp_drc_mandatory(i) || before->ignored[i] == after->ignored[i]) {
            continue;
        }
        board->complete = false;
        CpUpgradeBoardItem *item = next_item(board);
        if (item != NULL) {
            item->kind = "check_ignored";
            item->change = after->ignored[i] ? "new" : "resolved";
            (void)cp_copy(item->check, sizeof item->check,
                          cp_drc_check_at(i)->key);
        }
    }
}

/* The reasons against the proof of the new KiCad that the old one did not have.
 * The findings themselves are in the other list. */
static void add_problems(const CpProofResult *before, const CpProofResult *after, // NOLINT(bugprone-easily-swappable-parameters)
                         CpUpgradeBoard *board)
{
    for (size_t i = 0U; i < after->problem_count; ++i) {
        const CpProofProblem *problem = &after->problems[i];
        if (!has_problem(before, problem->code, problem->subject)) {
            board->problems++;
            add_problem(problem, "new", board);
        }
    }
}

static void compare_findings(const CpProofRun *source, CpProofRun *target,
                             CpUpgradeBoard *board)
{
    CpProofResult *result = &target->result;
    target->input.baseline = source->input.reports;
    cp_proof_compare(&target->input, result);
    board->compared = true;
    board->same = result->changes[CP_PROOF_SAME];
    board->changed = result->changes[CP_PROOF_CHANGED];
    board->added = result->changes[CP_PROOF_NEW];
    board->resolved = result->changes[CP_PROOF_RESOLVED];
    board->unknown = result->changes[CP_PROOF_UNKNOWN];
    /* An unknown finding is of a check that is not complete in one build. */
    board->complete = (bool)(result->comparison_complete && board->unknown == 0U
        && !has_gap(&source->result) && !has_gap(result));
    add_problems(&source->result, result, board);
    add_ignored(source->input.reports.saved, target->input.reports.saved, board);
    if (!board->complete) {
        add_reasons(result, &source->result, true, "same", board);
        add_reasons(&source->result, result, false, "resolved", board);
    }
    add_findings(&result->findings, CP_PROOF_NEW, "new", board);
    add_findings(&result->earlier, CP_PROOF_RESOLVED, "resolved", board);
    add_findings(&result->findings, CP_PROOF_UNKNOWN, "unknown", board);
    add_findings(&result->earlier, CP_PROOF_UNKNOWN, "unknown", board);
    add_levels(result, board);
    add_findings(&result->findings, CP_PROOF_CHANGED, "changed", board);
}

void cp_upgrade_board_compare(const CpProofRun *source, CpProofRun *target,
                              CpUpgradeBoard *board)
{
    const CpProofResult *after = target == NULL ? NULL : &target->result;
    if (source != NULL) {
        board->before = verdict_name(source->result.verdict);
        board->rules_wrong = has_problem(&source->result,
                                         CP_PROOF_RULES_NOT_LOADED, NULL);
    }
    if (after == NULL) {
        return;
    }
    const bool loaded = !has_problem(after, CP_PROOF_RULES_NOT_LOADED, NULL);
    board->after = verdict_name(after->verdict);
    board->rules_lost = (bool)(!loaded && !board->rules_wrong);
    board->rules_wrong = (bool)(!loaded && board->rules_wrong);
    if (source != NULL) {
        compare_findings(source, target, board);
        return;
    }
    for (size_t i = 0U; i < after->problem_count; ++i) {
        add_problem(&after->problems[i], "not_compared", board);
    }
}

/* Prove one board with one KiCad. The verdict does not matter here. */
static bool prove(const char *path, const char *tool, CpProofRun *run, // NOLINT(bugprone-easily-swappable-parameters)
                  CpUpgradeBoard *board)
{
    const CpProofRequest request = {path, NULL, NULL};
    cp_toolchain_pin(tool);
    const CpStatus status = cp_proof_run(&request, run);
    cp_toolchain_pin(NULL);
    if (run->error.status != CP_STATUS_OK
        || (status != CP_STATUS_OK && status != CP_STATUS_GATE)) {
        board->error = run->error;
        return false;
    }
    return true;
}

static void prove_both(const CpUpgradeBoardJob *job, CpUpgradeBoard *board)
{
    static const CpUpgradeBoard empty = {0};
    CpProofRun *runs = cp_command_storage.upgrade.work.proofs;
    *board = empty;
    const bool source = (bool)(job->source_tool != NULL
        && prove(job->source_board, job->source_tool, &runs[0], board));
    const bool target = prove(job->target_board, job->target_tool, &runs[1],
                              board);
    cp_upgrade_board_compare(source ? &runs[0] : NULL,
                             target ? &runs[1] : NULL, board);
    /* The check uses this space next, and it expects no value of a proof. */
    cp_zero_bytes(&cp_command_storage.upgrade.work.check,
                  sizeof cp_command_storage.upgrade.work.check);
}

bool cp_upgrade_board_accepts(int argc, char **argv)
{
    return (bool)(argc >= 2 && argv != NULL && cp_text_is(argv[1], "upgrade"));
}

int cp_upgrade_board_cli_run(int argc, char **argv, FILE *out)
{
    const CpUpgradeCliWork work = {&cp_command_storage.upgrade.context,
                                   &cp_command_storage.upgrade.work.check,
                                   prove_both};
    return cp_upgrade_cli_with(argc, argv, &work, out);
}
