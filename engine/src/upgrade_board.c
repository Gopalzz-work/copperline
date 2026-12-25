#include "upgrade_board.h"
#include "command_storage.h"
#include "text.h"
#include "toolchain.h"
#include "upgrade_cli.h"
#include <string.h>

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

/* more is "", or a second word. */
static void note_name(CpUpgradeBoardNames *list, const char *name, const char *more) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (list->count < (size_t)CP_UPGRADE_BOARD_NAMES) {
        char *place = list->names[list->count];
        const bool fits = (bool)(cp_utf8_valid(name, strlen(name))
            && cp_copy(place, CP_FOOTPRINT_CAP, name)
            && (more[0] == '\0' || (cp_append(place, CP_FOOTPRINT_CAP, " ")
                                    && cp_append(place, CP_FOOTPRINT_CAP, more))));
        if (!fits) {
            place[0] = '\0';
        }
    }
    list->count++;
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
 * made the pairs. A pair with another severity is a change. */
static void add_levels(CpProofResult *result, CpUpgradeBoard *board)
{
    CpProofList *now = &result->findings;
    const CpProofList *old = &result->earlier;
    size_t a = 0U;
    size_t b = 0U;
    while (a < now->count && b < old->count) {
        CpProofFinding *after = &now->items[a];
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
        after->change = CP_PROOF_CHANGED;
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

/* CODE_CHECK: the reason why a check has no complete result. The extent of the
 * check decides, and the code explains it. CODE_GAP: KiCad examined another text
 * than that of the project, and no check shows it. CODE_RESULT: a finding of an
 * examined part, or a state that hides no difference between the two builds. */
typedef enum {
    CODE_NEW = 0,
    CODE_CHECK = 1,
    CODE_GAP = 2,
    CODE_RESULT = 3
} CodeClass;

/* Each code needs a class. unit_versions_board_checks and
 * installed_versions_upgrade compare this list with CpProofCode. */
static const CodeClass code_classes[] = {
    [CP_PROOF_RULES_NOT_LOADED] = CODE_CHECK,
    [CP_PROOF_MANDATORY_IGNORED] = CODE_CHECK,
    [CP_PROOF_VIOLATIONS] = CODE_RESULT,
    [CP_PROOF_EXCLUDED] = CODE_RESULT,
    [CP_PROOF_HIDDEN] = CODE_RESULT,
    [CP_PROOF_LIST_CUT] = CODE_CHECK,
    /* The board has no copper, so nothing is left out. */
    [CP_PROOF_NOTHING_TO_CHECK] = CODE_RESULT,
    [CP_PROOF_PARITY_NOT_RUN] = CODE_CHECK,
    [CP_PROOF_RULES_NOT_UNDERSTOOD] = CODE_CHECK,
    [CP_PROOF_RULE_ORDER] = CODE_CHECK,
    [CP_PROOF_STRICTER_NOT_RUN] = CODE_CHECK,
    [CP_PROOF_STRICTER_NOT_LOADED] = CODE_CHECK,
    [CP_PROOF_FILLS_NOT_COPIED] = CODE_CHECK,
    [CP_PROOF_ZONE_RULES] = CODE_CHECK,
    [CP_PROOF_ZERO_CLEARANCE] = CODE_CHECK,
    [CP_PROOF_TUNING_PROFILE] = CODE_CHECK,
    [CP_PROOF_CLASS_PRIORITY] = CODE_CHECK,
    [CP_PROOF_MICROVIA_SIZE] = CODE_CHECK,
    [CP_PROOF_PAIR_CLEARANCE] = CODE_CHECK,
    [CP_PROOF_NEGATIVE_CLEARANCE] = CODE_CHECK,
    [CP_PROOF_NOT_EXAMINED] = CODE_CHECK,
    [CP_PROOF_PLACE_TEXT] = CODE_GAP,
    /* Both builds examined the text with the fonts of this computer. */
    [CP_PROOF_FONT_TEXT] = CODE_RESULT,
    [CP_PROOF_VARIANT_TEXT] = CODE_GAP,
    [CP_PROOF_ENVIRONMENT_VARIABLE] = CODE_GAP,
    [CP_PROOF_LIBRARY_MISSING] = CODE_CHECK,
    [CP_PROOF_UNKNOWN_CHECK] = CODE_CHECK};

_Static_assert(sizeof code_classes / sizeof code_classes[0]
                   == (size_t)CP_PROOF_UNKNOWN_CHECK + 1U,
               "each code needs a class");

/* A code without a class counts as a gap, and so does a code that no check of the
 * proof explains. */
static bool is_gap(const CpProofResult *result, const CpProofProblem *problem)
{
    const CodeClass kind = code_classes[problem->code];
    return (bool)(kind != CODE_RESULT
                  && (kind != CODE_CHECK || !cp_proof_explained(result, problem)));
}

static bool has_gap(const CpProofResult *result)
{
    bool found = false;
    for (size_t i = 0U; i < result->problem_count; ++i) {
        found = (bool)(found || is_gap(result, &result->problems[i]));
    }
    return found;
}

static bool is_unexamined(const CpUpgradeBoard *board, const char *check)
{
    bool found = false;
    for (size_t i = 0U; !found && i < board->gap_count; ++i) {
        found = cp_text_is(board->gaps[i].check, check);
    }
    return found;
}

/* A mandatory check that the project ignores in both builds is not a reason: the
 * report has it in another list. */
static bool explains(const CpProofProblem *problem, const CpUpgradeBoard *board)
{
    return (bool)(code_classes[problem->code] != CODE_RESULT
                  && (problem->code != CP_PROOF_MANDATORY_IGNORED
                      || is_unexamined(board, problem->subject)));
}

/* Each reason of one proof for a comparison that is not complete. The other proof
 * has it too, or it does not. */
static void add_reasons(const CpProofResult *from, const CpProofResult *other, // NOLINT(bugprone-easily-swappable-parameters)
                        bool shared, const char *change, CpUpgradeBoard *board)
{
    for (size_t i = 0U; i < from->problem_count; ++i) {
        const CpProofProblem *problem = &from->problems[i];
        if (explains(problem, board)
            && has_problem(other, problem->code, problem->subject) == shared) {
            add_problem(problem, change, board);
        }
    }
}

/* The checks */

_Static_assert((size_t)CP_UPGRADE_BOARD_CHECKS
                   >= (size_t)CP_PROOF_MAX_CHECKS + 3U * (size_t)CP_DRC_MAX_NEW_CHECKS,
               "each check of the two proofs needs a place");

/* The name of each value of CpProofExtent. A value without a row is "unknown". */
static const char *const extents[] = {
    [CP_PROOF_EXTENT_UNKNOWN] = "unknown",
    [CP_PROOF_EXTENT_ALL] = "examined",
    [CP_PROOF_EXTENT_NO_OBJECTS] = "no_objects",
    [CP_PROOF_EXTENT_NO_RULE] = "no_rule",
    [CP_PROOF_EXTENT_IGNORED] = "ignored",
    [CP_PROOF_EXTENT_CUT] = "list_cut",
    [CP_PROOF_EXTENT_NOT_PROVEN] = "not_proven",
    [CP_PROOF_EXTENT_LEFT_OUT] = "objects_left_out",
    [CP_PROOF_EXTENT_SILENT] = "not_shown",
    [CP_PROOF_EXTENT_LIBRARY] = "library_missing",
    [CP_PROOF_EXTENT_NEW_CHECK] = "unknown_check"};

static const char *extent_name(CpProofExtent extent)
{
    const size_t row = (size_t)extent;
    return row < sizeof extents / sizeof extents[0] ? extents[row] : "unknown";
}

/* A person decided that this check is off, and the build does not do it. */
static bool project_ignores(const CpProofRun *run, const char *key)
{
    const size_t check = cp_drc_check_find(key);
    return (bool)(check < cp_drc_check_count() && run->input.project.ignored[check]
                  && cp_proof_extent(&run->result, key) == CP_PROOF_EXTENT_IGNORED);
}

/* The reader sees first what is different. An equal gap is one that KiCad has for
 * each board, or one of this board. */
static void note_gap(CpUpgradeBoard *board, const CpUpgradeBoardCheck *item,
                     CpProofExtent after)
{
    const bool usual = (bool)(after == CP_PROOF_EXTENT_SILENT
        || (after == CP_PROOF_EXTENT_IGNORED
            && !cp_drc_mandatory(cp_drc_check_find(item->check))));
    if (!cp_text_is(item->before, item->after)) {
        note_name(&board->states, item->check, "");
    } else {
        note_name(usual ? &board->gaps_usual : &board->gaps_here, item->check, "");
    }
}

/* The place of a check in the list of a proof, or the length of the list. Both
 * lists have the known checks in the same order, so the search starts at the place
 * in the other list. */
static size_t find_examined(const CpProofResult *result, const char *key, size_t first)
{
    for (size_t i = 0U; i < result->examined_count; ++i) {
        const size_t at = (first + i) % result->examined_count;
        if (cp_text_is(result->examined[at].key, key)) {
            return at;
        }
    }
    return result->examined_count;
}

static CpProofExtent extent_at(const CpProofResult *result, size_t at)
{
    return at < result->examined_count ? result->examined[at].extent
                                       : CP_PROOF_EXTENT_UNKNOWN;
}

/* Both builds examined all objects of the check, but not the same objects. For
 * example only the new KiCad has no filled area. */
static void add_state(const char *key, CpProofExtent before, CpProofExtent after, // NOLINT(bugprone-easily-swappable-parameters)
                      CpUpgradeBoard *board)
{
    CpUpgradeBoardItem *item = next_item(board);
    note_name(&board->states, key, "");
    if (item != NULL) {
        item->kind = "check_state";
        item->change = "changed";
        (void)cp_copy(item->check, sizeof item->check, key);
        item->state_before = extent_name(before);
        item->state_after = extent_name(after);
    }
}

/* source is NULL if only the new KiCad examined the board. at is the place of the
 * check in one of the two lists. */
static void add_check(const CpProofRun *source, const CpProofRun *target, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *key, size_t at, CpUpgradeBoard *board)
{
    const CpProofExtent after = extent_at(&target->result,
                                          find_examined(&target->result, key, at));
    const CpProofExtent before = source == NULL ? after
        : extent_at(&source->result, find_examined(&source->result, key, at));
    if (cp_proof_extent_full(after) && cp_proof_extent_full(before)) {
        if (before != after) {
            add_state(key, before, after, board);
        }
        return;
    }
    if (project_ignores(target, key)
        && (source == NULL || project_ignores(source, key))) {
        board->ignored[board->ignored_count] =
            cp_drc_check_at(cp_drc_check_find(key))->key;
        board->ignored_count++;
        note_name(&board->ignored_names, key, "");
        return;
    }
    CpUpgradeBoardCheck *item = &board->gaps[board->gap_count];
    (void)cp_copy(item->check, sizeof item->check, key);
    item->before = source == NULL ? NULL : extent_name(before);
    item->after = extent_name(after);
    board->gap_count++;
    if (source != NULL) {
        note_gap(board, item, after);
    }
}

/* Each check that a report of one of the two proofs has. */
static void add_checks(const CpProofRun *source, const CpProofRun *target, // NOLINT(bugprone-easily-swappable-parameters)
                       CpUpgradeBoard *board)
{
    const CpProofResult *after = &target->result;
    for (size_t i = 0U; i < after->examined_count; ++i) {
        add_check(source, target, after->examined[i].key, i, board);
    }
    for (size_t i = 0U; source != NULL && i < source->result.examined_count; ++i) {
        const char *key = source->result.examined[i].key;
        if (find_examined(after, key, i) == after->examined_count) {
            add_check(source, target, key, i, board);
        }
    }
}

/* A gap of the libraries. footprint is "" for a table that cannot be read. */
static void add_library(const char *kind, const char *change, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *footprint, CpUpgradeBoard *board)
{
    board->complete = false;
    CpUpgradeBoardItem *item = next_item(board);
    if (item != NULL) {
        item->kind = kind;
        item->change = change;
        (void)cp_copy(item->check, sizeof item->check, "lib_footprint_issues");
        if (cp_utf8_valid(footprint, strlen(footprint))) {
            (void)cp_copy(item->footprint, sizeof item->footprint, footprint);
        }
    }
}

/* The footprints that only one of the two builds does not find. KiCad does not
 * say it if the project ignores the check. */
static void add_libraries(const CpUpgradeLibraries *from, // NOLINT(bugprone-easily-swappable-parameters)
                          const CpUpgradeLibraries *other, const char *change,
                          CpUpgradeBoard *board)
{
    for (size_t i = 0U; i < from->count; ++i) {
        if (!cp_upgrade_libraries_miss(other, from->missing[i])) {
            add_library("library_missing", change, from->missing[i], board);
            note_name(&board->libraries, from->missing[i], "");
        }
    }
    if (!from->known && other->known) {
        add_library("libraries_not_read", change, "", board);
        note_name(&board->reasons, "libraries_not_read", "");
    }
}

static void compare_libraries(const CpUpgradeLibraries libraries[2],
                              CpUpgradeBoard *board)
{
    add_libraries(&libraries[1], &libraries[0], "new", board);
    add_libraries(&libraries[0], &libraries[1], "resolved", board);
    if (!libraries[0].known && !libraries[1].known) {
        add_library("libraries_not_read", "same", "", board);
        note_name(&board->gaps_here, "libraries_not_read", "");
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

static bool list_differs(const CpProofList *list, const char *key)
{
    bool found = false;
    for (size_t i = 0U; !found && i < list->count; ++i) {
        const CpProofFinding *item = &list->items[i];
        found = (bool)(item->change != CP_PROOF_SAME
                       && item->change != CP_PROOF_NO_COMPARISON
                       && cp_text_is(cp_drc_key(item->report, item->finding->check), key));
    }
    return found;
}

static void note_check(const CpProofResult *result, const char *key,
                       CpUpgradeBoard *board)
{
    if (list_differs(&result->findings, key) || list_differs(&result->earlier, key)) {
        note_name(&board->found, key, "");
    }
}

/* Each check with a finding that is not the same in both builds, one time. */
static void note_found(const CpProofResult *before, const CpProofResult *result, // NOLINT(bugprone-easily-swappable-parameters)
                       CpUpgradeBoard *board)
{
    for (size_t i = 0U; i < result->examined_count; ++i) {
        note_check(result, result->examined[i].key, board);
    }
    for (size_t i = 0U; i < before->examined_count; ++i) {
        const char *key = before->examined[i].key;
        if (find_examined(result, key, i) == result->examined_count) {
            note_check(result, key, board);
        }
    }
}

/* The codes for the summary. A result is there only if no finding shows it. */
static void note_reasons(const CpProofResult *from, const CpProofResult *other, // NOLINT(bugprone-easily-swappable-parameters)
                         CpUpgradeBoard *board)
{
    for (size_t i = 0U; i < from->problem_count; ++i) {
        const CpProofProblem *problem = &from->problems[i];
        if (!has_problem(other, problem->code, problem->subject)
            && (code_classes[problem->code] != CODE_RESULT || board->found.count == 0U)) {
            note_name(&board->reasons, cp_proof_code_name(problem->code),
                      problem->subject);
        }
    }
}

/* The gaps of both builds that no check shows. */
static void note_shared(const CpProofResult *after, const CpProofResult *before, // NOLINT(bugprone-easily-swappable-parameters)
                        CpUpgradeBoard *board)
{
    for (size_t i = 0U; i < after->problem_count; ++i) {
        const CpProofProblem *problem = &after->problems[i];
        if (is_gap(after, problem)
            && has_problem(before, problem->code, problem->subject)) {
            note_name(&board->gaps_here, cp_proof_code_name(problem->code), "");
        }
    }
}

static void compare_findings(const CpProofRun *source, CpProofRun *target,
                             const CpUpgradeLibraries libraries[2],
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
    add_checks(source, target, board);
    board->complete = (bool)(board->gap_count == 0U && !has_gap(&source->result)
                             && !has_gap(result));
    add_problems(&source->result, result, board);
    add_ignored(source->input.reports.saved, target->input.reports.saved, board);
    compare_libraries(libraries, board);
    if (!board->complete) {
        add_reasons(result, &source->result, true, "same", board);
        add_reasons(&source->result, result, false, "resolved", board);
    }
    add_findings(&result->findings, CP_PROOF_NEW, "new", board);
    add_findings(&result->earlier, CP_PROOF_RESOLVED, "resolved", board);
    add_findings(&result->findings, CP_PROOF_UNKNOWN, "unknown", board);
    add_findings(&result->earlier, CP_PROOF_UNKNOWN, "unknown", board);
    add_findings(&result->findings, CP_PROOF_CHANGED, "changed", board);
    add_levels(result, board);
    note_found(&source->result, result, board);
    note_reasons(result, &source->result, board);
    note_reasons(&source->result, result, board);
    note_shared(result, &source->result, board);
}

void cp_upgrade_board_compare(const CpProofRun *source, CpProofRun *target,
                              const CpUpgradeLibraries libraries[2],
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
        compare_findings(source, target, libraries, board);
        return;
    }
    add_checks(NULL, target, board);
    for (size_t i = 0U; i < after->problem_count; ++i) {
        add_problem(&after->problems[i], "not_compared", board);
    }
}

/* Prove one board with one KiCad. The verdict does not matter here. */
static bool prove(const char *path, const char *tool, CpProofRun *run, // NOLINT(bugprone-easily-swappable-parameters)
                  CpUpgradeLibraries *libraries, CpUpgradeBoard *board)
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
    cp_upgrade_libraries_read(path, run, libraries);
    return true;
}

static void prove_both(const CpUpgradeBoardJob *job, CpUpgradeBoard *board)
{
    static const CpUpgradeBoard empty = {0};
    static CpUpgradeLibraries libraries[2]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    CpProofRun *runs = cp_command_storage.upgrade.work.proofs;
    *board = empty;
    const bool source = (bool)(job->source_tool != NULL
        && prove(job->source_board, job->source_tool, &runs[0],
                 &libraries[0], board));
    /* The error of the second proof replaces that of the first one. */
    const bool stays = (bool)(job->source_tool != NULL && runs[0].stays);
    const bool target = prove(job->target_board, job->target_tool, &runs[1],
                              &libraries[1], board);
    if (stays && !target) {
        cp_error_add_directory(&board->error, runs[0].kicad.path);
    }
    cp_upgrade_board_compare(source ? &runs[0] : NULL,
                             target ? &runs[1] : NULL, libraries, board);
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
