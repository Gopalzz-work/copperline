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
        run->result.extents[i] = CP_PROOF_EXTENT_ALL;
    }
}

static void compare(void)
{
    cp_zero_bytes(&board, sizeof board);
    libraries[0].known = true;
    libraries[1].known = true;
    cp_upgrade_board_compare(run_at(0U), run_at(1U), libraries, &board);
}

/* The state of the upgrade depends on these values only. */
static bool is_ready(void)
{
    return (bool)(board.compared && board.complete && board.problems == 0U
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
            run->result.extents[index] = (CpProofExtent)extent;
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
    set_check(index, extent, sides, deciders);
    compare();
    check((bool)(is_ready() == (full || decided)), key, "ready", extent);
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
    const size_t place = cp_drc_check_count();
    for (int extent = 0; extent < (int)EXTENTS; ++extent) {
        for (int sides = OLD; sides <= BOTH; ++sides) {
            for (size_t side = 0U; side < 2U; ++side) {
                CpProofRun *run = run_at(side);
                CpDrcReport *report = &run->sides[0].reports[0];
                set_clean(run);
                if ((sides & (side == 0U ? OLD : NEW)) != 0) {
                    report->new_count = 1U;
                    check(cp_copy(report->new_keys[0], sizeof report->new_keys[0],
                                  "zz_new"), "new check", "key", 0);
                    run->result.extents[place] = (CpProofExtent)extent;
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

/* Each check has a gap, and each report has the largest number of new checks. */
static void test_all_checks(void)
{
    for (size_t side = 0U; side < 2U; ++side) {
        CpProofRun *run = run_at(side);
        CpDrcReport *report = &run->sides[0].reports[0];
        set_clean(run);
        report->new_count = (size_t)CP_DRC_MAX_NEW_CHECKS;
        for (size_t i = 0U; i < (size_t)CP_DRC_MAX_NEW_CHECKS; ++i) {
            const char name[] = {side == 0U ? 'o' : 'n', (char)('a' + (int)i), '\0'};
            check(cp_copy(report->new_keys[i], sizeof report->new_keys[i], name),
                  "all checks", "key", (int)i);
        }
        for (size_t i = 0U; i < (size_t)CP_DRC_MAX_CHECKS; ++i) {
            run->result.extents[i] = CP_PROOF_EXTENT_SILENT;
        }
    }
    compare();
    check((bool)(!is_ready() && board.gap_count
                 == cp_drc_check_count() + 2U * (size_t)CP_DRC_MAX_NEW_CHECKS),
          "all checks", "gaps", (int)board.gap_count);
}

/* Only the new KiCad examined the board. */
static void test_one_build(void)
{
    set_check(0U, (int)CP_PROOF_EXTENT_SILENT, BOTH, 0);
    cp_zero_bytes(&board, sizeof board);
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
            cp_zero_bytes(&board, sizeof board);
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
    test_one_build();
    test_codes();
    test_libraries();
    if (failures == 0) {
        printf("PASS upgrade board\n");
    }
    return failures == 0 ? 0 : 1;
}
