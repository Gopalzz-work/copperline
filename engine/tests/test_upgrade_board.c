#include <stdio.h>
#include <string.h>
#include "../src/board_drc.h"
#include "../src/board_proof.h"
#include "../src/command_storage.h"
#include "../src/text.h"
#include "../src/upgrade_board.h"

/* An upgrade needs no review only if each check examined all its objects in both
 * builds, or if the project itself ignores it in both. Each check, each value of
 * its extent and each side is tried, also a check and a value that the code does
 * not know. */
enum {
    OLD = 1,
    NEW = 2,
    BOTH = 3,
    /* Two values after the last one of CpProofExtent. */
    EXTENTS = CP_PROOF_EXTENT_NEW_CHECK + 3
};

static int failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpUpgradeBoard board; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpUpgradeLibraries libraries[2]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void check(bool condition, const char *label, const char *detail, int number)
{
    if (!condition) {
        failures++;
        if (fprintf(stderr, "FAIL %s: %s %d\n", label, detail, number) < 0) {
            failures++;
        }
    }
}

static CpProofRun *run_at(size_t side)
{
    return &cp_command_storage.upgrade.work.proofs[side];
}

/* The proof has this extent for the check. */
static void set_extent(CpProofRun *run, const char *key, CpProofExtent extent)
{
    CpProofResult *result = &run->result;
    size_t at = 0U;
    while (at < result->examined_count && !cp_text_is(result->examined[at].key, key)) {
        at++;
    }
    result->examined[at].key = key;
    result->examined[at].extent = extent;
    result->examined_count += at == result->examined_count ? 1U : 0U;
}

/* Each check examined all its objects and found nothing. */
static void set_clean(CpProofRun *run)
{
    CpDrcReport *report = &run->sides[0].reports[0];
    report->rule_fired = true;
    report->parity_fired = true;
    report->new_count = 0U;
    run->input.reports.saved = report;
    run->result.problem_count = 0U;
    run->result.findings.count = 0U;
    for (size_t i = 0U; i < (size_t)CP_DRC_MAX_CHECKS; ++i) {
        report->ignored[i] = false;
        run->input.project.ignored[i] = false;
    }
    for (size_t i = 0U; i < cp_drc_check_count(); ++i) {
        run->result.examined[i].key = cp_drc_check_at(i)->key;
        run->result.examined[i].extent = CP_PROOF_EXTENT_ALL;
    }
    run->result.examined_count = cp_drc_check_count();
}

static void clear_board(void)
{
    static const CpUpgradeBoard empty = {0};
    board = empty;
}

static void compare(void)
{
    clear_board();
    libraries[0].known = true;
    libraries[1].known = true;
    cp_upgrade_board_compare(run_at(0U), run_at(1U), libraries, &board);
}

/* The state of the upgrade depends on these values only. */
static bool is_ready(void)
{
    return (bool)(board.compared && board.complete && board.problems == 0U
        && board.states.count == 0U
        && board.changed + board.added + board.resolved + board.unknown == 0U);
}

static bool is_full(int extent)
{
    return (bool)(extent == (int)CP_PROOF_EXTENT_ALL
                  || extent == (int)CP_PROOF_EXTENT_NO_OBJECTS
                  || extent == (int)CP_PROOF_EXTENT_NO_RULE);
}

static void set_check(size_t index, int extent, int sides, int deciders) // NOLINT(bugprone-easily-swappable-parameters)
{
    for (size_t side = 0U; side < 2U; ++side) {
        CpProofRun *run = run_at(side);
        const int bit = side == 0U ? OLD : NEW;
        set_clean(run);
        if ((sides & bit) != 0) {
            run->result.examined[index].extent = (CpProofExtent)extent;
            run->sides[0].reports[0].ignored[index] =
                (bool)(extent == (int)CP_PROOF_EXTENT_IGNORED);
        }
        run->input.project.ignored[index] = (bool)((deciders & bit) != 0);
    }
}

static void test_check(size_t index, int extent, int sides, int deciders) // NOLINT(bugprone-easily-swappable-parameters)
{
    const char *key = cp_drc_check_at(index)->key;
    const bool decided = (bool)(extent == (int)CP_PROOF_EXTENT_IGNORED
                                && sides == BOTH && deciders == BOTH);
    const bool full = is_full(extent);
    /* Both builds examined all objects, but not the same ones. */
    const bool other = (bool)(full && sides != BOTH && extent != (int)CP_PROOF_EXTENT_ALL);
    set_check(index, extent, sides, deciders);
    compare();
    check((bool)(is_ready() == ((full && !other) || decided)), key, "ready", extent);
    check((bool)(board.complete == (full || decided)), key, "complete", extent);
    check((bool)((board.states.count == 1U) == (sides != BOTH
                     && extent != (int)CP_PROOF_EXTENT_ALL)), key, "state", extent);
    check((bool)(board.item_count == 0U || !other
                 || (cp_text_is(board.items[0].kind, "check_state")
                     && cp_text_is(board.items[0].check, key)
                     && !cp_text_is(board.items[0].state_before,
                                    board.items[0].state_after))), key, "item", extent);
    check((bool)(!other || board.item_count == 1U), key, "items", extent);
    check((bool)(board.gap_count == (full || decided ? 0U : 1U)), key, "gaps", extent);
    check((bool)(board.ignored_count == (decided ? 1U : 0U)), key, "ignored", extent);
    if (board.gap_count == 1U) {
        const CpUpgradeBoardCheck *gap = &board.gaps[0];
        check(cp_text_is(gap->check, key), key, "name", extent);
        check((bool)(cp_text_is(gap->before, "examined") == ((sides & OLD) == 0)
                     && cp_text_is(gap->after, "examined") == ((sides & NEW) == 0)
                     && gap->before[0] != '\0' && gap->after[0] != '\0'),
              key, "reason", extent);
    }
    if (board.ignored_count == 1U) {
        check(cp_text_is(board.ignored[0], key), key, "ignored name", extent);
    }
}

static void test_checks(void)
{
    size_t cases = 0U;
    for (size_t i = 0U; i < cp_drc_check_count(); ++i) {
        for (int extent = 0; extent < (int)EXTENTS; ++extent) {
            for (int sides = OLD; sides <= BOTH; ++sides) {
                for (int deciders = 0; deciders <= BOTH; ++deciders) {
                    test_check(i, extent, sides, deciders);
                    cases++;
                }
            }
        }
    }
    check((bool)(cases >= 60U * 13U * 12U), "checks", "number", (int)cases);
}

/* A check that the catalog does not have, in one report or in both. */
static void test_new_check(void)
{
    for (int extent = 0; extent < (int)EXTENTS; ++extent) {
        for (int sides = OLD; sides <= BOTH; ++sides) {
            for (size_t side = 0U; side < 2U; ++side) {
                CpProofRun *run = run_at(side);
                set_clean(run);
                if ((sides & (side == 0U ? OLD : NEW)) != 0) {
                    set_extent(run, "zz_new", (CpProofExtent)extent);
                }
            }
            compare();
            const bool ready = (bool)(is_full(extent) && sides == BOTH);
            check((bool)(is_ready() == ready), "new check", "ready", extent);
            check((bool)(ready || (board.gap_count == 1U
                                   && cp_text_is(board.gaps[0].check, "zz_new"))),
                  "new check", "name", sides);
        }
    }
}

/* Each check has a gap, and each of the three reports of both proofs has the
 * largest number of new checks. */
static void test_all_checks(void)
{
    enum { ADDED = 3 * CP_DRC_MAX_NEW_CHECKS };
    static char names[2][ADDED][4];
    for (size_t side = 0U; side < 2U; ++side) {
        CpProofRun *run = run_at(side);
        set_clean(run);
        for (size_t i = 0U; i < cp_drc_check_count(); ++i) {
            set_extent(run, cp_drc_check_at(i)->key, CP_PROOF_EXTENT_SILENT);
        }
        for (size_t i = 0U; i < (size_t)ADDED; ++i) {
            char *name = names[side][i];
            name[0] = side == 0U ? 'o' : 'n';
            name[1] = (char)('a' + (int)(i / 16U));
            name[2] = (char)('a' + (int)(i % 16U));
            name[3] = '\0';
            set_extent(run, name, CP_PROOF_EXTENT_NEW_CHECK);
        }
    }
    compare();
    check((bool)(!is_ready() && board.gap_count
                 == cp_drc_check_count() + 2U * (size_t)ADDED),
          "all checks", "gaps", (int)board.gap_count);
}

/* The three reports of one build, as the judge of the board check reads them */

typedef enum {
    EVENT_NEW = 0,
    EVENT_NEW_IGNORED,
    EVENT_CUT,
    EVENT_IGNORED,
    /* The project has the severity "ignore" too. */
    EVENT_DECIDED,
    EVENTS
} Event;

/* KiCad does not say for these checks if it examined an object. */
static bool is_silent(size_t index)
{
    const CpDrcCheck *known = cp_drc_check_at(index);
    return (bool)(known->objects == 0U && known->constraint == NULL);
}

/* set: false gives back the values of set_reports. */
static void set_event(CpProofRun *run, size_t index, size_t which, Event event, // NOLINT(bugprone-easily-swappable-parameters)
                      bool set)
{
    CpDrcReport *report = &run->sides[0].reports[which];
    const size_t place = event <= EVENT_NEW_IGNORED ? cp_drc_check_count() : index;
    if (event <= EVENT_NEW_IGNORED) {
        report->new_count = set ? 1U : 0U;
        check(cp_copy(report->new_keys[0], sizeof report->new_keys[0], "zz_new"),
              "reports", "key", 0);
    }
    report->ignored[place] = (bool)(set && event != EVENT_CUT && event != EVENT_NEW);
    report->listed[place] = set && event == EVENT_CUT ? cp_drc_limit(index) : 0U;
}

/* A project that ignores each silent check. All else examined all its objects. A
 * report has 2.7 MB, so each case changes only its values and gives them back. */
static void set_reports(CpProofRun *run)
{
    static CpRules rules; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    static const CpProofObjects objects = {.tracks = 1U, .vias = 1U, .pads = 1U,
        .footprints = 1U, .others = 1U, .holes = 1U, .plated = 1U, .copper_pads = 1U};
    rules.understood = true;
    cp_zero_bytes(&run->input, sizeof run->input);
    cp_zero_bytes(&run->copy, sizeof run->copy);
    cp_zero_bytes(&run->facts, sizeof run->facts);
    run->input.board_name = "a.kicad_pcb";
    run->input.rules_name = "a.kicad_dru";
    run->input.rules = &rules;
    run->input.facts = &run->facts;
    run->input.copy = &run->copy;
    run->input.objects = objects;
    for (size_t which = 0U; which < 3U; ++which) {
        CpDrcReport *report = &run->sides[0].reports[which];
        cp_zero_bytes(report, sizeof *report);
        report->rule_fired = true;
        report->parity_fired = true;
        for (size_t i = 0U; i < cp_drc_check_count(); ++i) {
            report->ignored[i] = is_silent(i);
            run->input.project.ignored[i] = is_silent(i);
        }
    }
    run->input.reports.saved = &run->sides[0].reports[0];
    run->input.reports.limits = &run->sides[0].reports[1];
    run->input.reports.strictest = &run->sides[0].reports[2];
}

static bool names_gap(const char *key)
{
    bool found = false;
    for (size_t i = 0U; i < board.gap_count; ++i) {
        found = (bool)(found || cp_text_is(board.gaps[i].check, key));
    }
    return found;
}

static void test_report(size_t index, size_t which, int sides, Event event) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpDrcCheck *known = cp_drc_check_at(index);
    const char *key = event <= EVENT_NEW_IGNORED ? "zz_new" : known->key;
    for (size_t side = 0U; side < 2U; ++side) {
        CpProofRun *run = run_at(side);
        const bool set = (bool)((sides & (side == 0U ? OLD : NEW)) != 0);
        run->input.baseline.saved = NULL;
        run->input.project.ignored[index] = (bool)(event == EVENT_DECIDED);
        set_event(run, index, which, event, set);
        cp_proof_judge(&run->input, &run->result);
    }
    compare();
    for (size_t side = 0U; side < 2U; ++side) {
        set_event(run_at(side), index, which, event, false);
        run_at(side)->input.project.ignored[index] = false;
    }
    /* The saved report has the result of a check that no rule can change. Some
     * checks need "clearance". */
    const bool same = (bool)(which > 0U && event >= EVENT_IGNORED
                             && known->rule == CP_DRC_RULE_NONE);
    const bool decided = (bool)(which == 0U && event == EVENT_DECIDED && sides == BOTH
                                && !cp_text_is(known->key, "clearance"));
    check((bool)(is_ready() == (same || decided)), key, "report", (int)which);
    check((bool)(same || names_gap(key)
                 || (event == EVENT_DECIDED && sides == BOTH && which == 0U)),
          key, "no name", (int)event);
}

/* Each report, each side, and a check that is new, off or cut there. */
static void test_reports(void)
{
    set_reports(run_at(0U));
    set_reports(run_at(1U));
    cp_proof_judge(&run_at(0U)->input, &run_at(0U)->result);
    cp_proof_judge(&run_at(1U)->input, &run_at(1U)->result);
    compare();
    check((bool)(is_ready() && board.gap_count == 0U && board.ignored_count > 0U),
          "reports", "ready", (int)board.gap_count);
    size_t cases = 0U;
    for (size_t i = 0U; i < cp_drc_check_count(); ++i) {
        for (size_t which = 0U; which < 3U && !is_silent(i); ++which) {
            for (int sides = OLD; sides <= BOTH; ++sides) {
                for (int event = 0; event < (int)EVENTS; ++event) {
                    test_report(i, which, sides, (Event)event);
                    cases++;
                }
            }
        }
    }
    /* No case left a value. */
    cp_proof_judge(&run_at(0U)->input, &run_at(0U)->result);
    run_at(1U)->input.baseline.saved = NULL;
    cp_proof_judge(&run_at(1U)->input, &run_at(1U)->result);
    compare();
    check((bool)(is_ready() && cases >= (size_t)40U * 3U * 3U * 5U), "reports", "end",
          (int)cases);
}

/* A code without a check that shows its gap makes the comparison incomplete. */
static void test_unexplained(void)
{
    static const CpProofCode results[] = {CP_PROOF_VIOLATIONS, CP_PROOF_EXCLUDED,
        CP_PROOF_HIDDEN, CP_PROOF_NOTHING_TO_CHECK, CP_PROOF_FONT_TEXT};
    for (int code = 0; code <= (int)CP_PROOF_UNKNOWN_CHECK; ++code) {
        bool result = false;
        for (size_t i = 0U; i < sizeof results / sizeof results[0]; ++i) {
            result = (bool)(result || code == (int)results[i]);
        }
        for (int sides = OLD; sides <= BOTH; ++sides) {
            const CpProofProblem problem = {(CpProofCode)code, CP_PROOF_NOT_CHECKED,
                                            "clearance", 1U, 0U};
            for (size_t side = 0U; side < 2U; ++side) {
                CpProofRun *run = run_at(side);
                set_clean(run);
                if ((sides & (side == 0U ? OLD : NEW)) != 0) {
                    run->result.problems[0] = problem;
                    run->result.problem_count = 1U;
                }
            }
            compare();
            check((bool)(board.complete == result), cp_proof_code_name(problem.code),
                  "unexplained", sides);
            check((bool)((board.reasons.count > 0U) == (sides != BOTH)
                         && (board.gaps_here.count > 0U) == (sides == BOTH && !result)),
                  cp_proof_code_name(problem.code), "text", sides);
        }
    }
}

/* The lists for the summary: what is different, and the equal gaps. */
static void test_lists(void)
{
    const size_t check_at = cp_drc_check_find("silk_overlap");
    set_check(check_at, (int)CP_PROOF_EXTENT_SILENT, BOTH, 0);
    compare();
    check((bool)(board.states.count == 0U && board.gaps_usual.count == 1U
                 && cp_text_is(board.gaps_usual.names[0], "silk_overlap")),
          "lists", "usual", (int)board.gaps_usual.count);
    set_extent(run_at(1U), "silk_overlap", CP_PROOF_EXTENT_IGNORED);
    compare();
    check((bool)(board.states.count == 1U && board.gaps_usual.count == 0U
                 && cp_text_is(board.states.names[0], "silk_overlap")),
          "lists", "another state", (int)board.states.count);
    set_check(check_at, (int)CP_PROOF_EXTENT_CUT, BOTH, 0);
    compare();
    check((bool)(board.states.count == 0U && board.gaps_here.count == 1U
                 && board.gaps_usual.count == 0U), "lists", "cut",
          (int)board.gaps_here.count);
}

/* Forty findings of each of six checks that only one build has. The list of the
 * summary has each check one time. */
static void test_found(void)
{
    static CpDrcFinding findings[240]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    const size_t checks[] = {0U, 1U, 2U, 3U, 4U, 5U};
    for (size_t side = 0U; side < 2U; ++side) {
        CpProofRun *run = run_at(side);
        CpDrcReport *report = &run->sides[0].reports[0];
        set_clean(run_at(0U));
        set_clean(run_at(1U));
        for (size_t i = 0U; i < 240U; ++i) {
            findings[i].check = checks[i / 40U];
            findings[i].severity = CP_DRC_ERROR;
            report->findings[i] = findings[i];
        }
        report->count = 240U;
        cp_proof_collect(&run->input.reports, &run->result.findings, &run->result);
        compare();
        check((bool)(board.added + board.resolved + board.unknown == 240U
                     && board.found.count == 6U), "found", "checks",
              (int)board.found.count);
        report->count = 0U;
        run->result.findings.count = 0U;
    }
}

/* Only the new KiCad examined the board. */
static void test_one_build(void)
{
    set_check(0U, (int)CP_PROOF_EXTENT_SILENT, BOTH, 0);
    clear_board();
    cp_upgrade_board_compare(NULL, run_at(1U), libraries, &board);
    check((bool)(!board.compared && board.gap_count == 1U
                 && board.gaps[0].before == NULL
                 && cp_text_is(board.gaps[0].after, "not_shown")),
          "one build", "gap", (int)board.gap_count);
}

/* A text that KiCad did not examine is a gap without a check, in each build. */
static void test_codes(void)
{
    static const CpProofCode texts[] = {CP_PROOF_PLACE_TEXT, CP_PROOF_VARIANT_TEXT,
                                        CP_PROOF_ENVIRONMENT_VARIABLE};
    for (size_t i = 0U; i < sizeof texts / sizeof texts[0]; ++i) {
        for (int sides = OLD; sides <= BOTH; ++sides) {
            const CpProofProblem problem = {texts[i], CP_PROOF_NOT_CHECKED, "a", 1U, 0U};
            for (size_t side = 0U; side < 2U; ++side) {
                CpProofRun *run = run_at(side);
                set_clean(run);
                if ((sides & (side == 0U ? OLD : NEW)) != 0) {
                    run->result.problems[0] = problem;
                    run->result.problem_count = 1U;
                }
            }
            compare();
            check((bool)(!board.complete && board.item_count == 1U
                         && cp_text_is(board.items[0].kind,
                                       cp_proof_code_name(texts[i]))
                         && cp_text_is(board.items[0].change,
                                sides == BOTH ? "same" : sides == NEW ? "new"
                                                                      : "resolved")),
                  "code", cp_proof_code_name(texts[i]), sides);
        }
    }
}

static void test_libraries(void)
{
    for (int known = 0; known <= BOTH; ++known) {
        for (int missing = 0; missing <= BOTH; ++missing) {
            set_clean(run_at(0U));
            set_clean(run_at(1U));
            clear_board();
            for (size_t side = 0U; side < 2U; ++side) {
                const int bit = side == 0U ? OLD : NEW;
                libraries[side].known = (bool)((known & bit) != 0);
                libraries[side].count = (missing & bit) != 0 ? 1U : 0U;
                check(cp_copy(libraries[side].missing[0], CP_FOOTPRINT_CAP, "a:b"),
                      "libraries", "name", missing);
            }
            cp_upgrade_board_compare(run_at(0U), run_at(1U), libraries, &board);
            const bool ready = (bool)(known == BOTH
                                      && (missing == 0 || missing == BOTH));
            check((bool)(is_ready() == ready), "libraries", "ready", missing);
            check((bool)(ready == (board.item_count == 0U)), "libraries", "items",
                  known);
            check((bool)((board.libraries.count == 1U)
                         == (missing == OLD || missing == NEW)
                         && (board.reasons.count == 1U) == (known == OLD || known == NEW)
                         && (board.gaps_here.count == 1U) == (known == 0)),
                  "libraries", "text", known);
        }
    }
    libraries[0].count = 0U;
    libraries[1].count = 0U;
}

int main(void)
{
    test_checks();
    test_new_check();
    test_all_checks();
    test_reports();
    test_unexplained();
    test_lists();
    test_found();
    test_one_build();
    test_codes();
    test_libraries();
    if (failures == 0) {
        printf("PASS upgrade board\n");
    }
    return failures == 0 ? 0 : 1;
}
