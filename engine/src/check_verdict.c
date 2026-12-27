#include "check.h"
#include "text.h"

/* The result of each part, the verdict and one summary for a person. A part
 * without a result keeps the check incomplete, and an incomplete check never
 * passes. */

const char *cp_check_result_name(CpCheckResult result)
{
    static const char *const names[] = {"not_checked", "pass", "fail",
                                        "review"};
    return (size_t)result < sizeof names / sizeof names[0]
        ? names[result] : "not_checked";
}

/* An unchanged project must be equal after the save. The save of an upgraded
 * target can have a difference that a person must look at. */
static size_t save_review(const CpCheck *c)
{
    return c->mode == CP_CHECK_UPGRADE ? c->resave.review : 0U;
}

static size_t save_blocking(const CpCheck *c)
{
    return c->resave.blocking + c->resave.review - save_review(c);
}

static CpCheckResult part_result(const CpCheck *c, CpComparePart part)
{
    const CpComparison *from = &c->comparison;
    if (!c->done[part]) {
        return CP_RESULT_NOT_CHECKED;
    }
    if (c->mode == CP_CHECK_DESIGN
        && (part == CP_PART_IDENTIFIERS || part == CP_PART_PLACEMENT)) {
        from = &c->resave;
    }
    if (part == CP_PART_RESAVE) {
        /* The comparison of an upgrade reads the target after the save. */
        const size_t nets = c->mode == CP_CHECK_UPGRADE
            ? from->part_blocking[CP_PART_CONNECTIVITY] : 0U;
        if (nets + save_blocking(c) > 0U) {
            return CP_RESULT_FAIL;
        }
        return save_review(c) > 0U ? CP_RESULT_REVIEW : CP_RESULT_PASS;
    }
    if (from->part_blocking[part] > 0U) {
        return CP_RESULT_FAIL;
    }
    return from->part_review[part] > 0U ? CP_RESULT_REVIEW : CP_RESULT_PASS;
}

/* True when each part of this kind of check has a result, and at least one
 * component and one connected pin was compared. */
static bool find_complete(const CpCheck *c)
{
    const size_t *compared = c->comparison.compared;
    for (size_t i = 0U; i < (size_t)CP_PART_COUNT; ++i) {
        const bool wanted = (bool)(c->mode == CP_CHECK_UPGRADE
                                   || i != (size_t)CP_PART_FILES);
        if (wanted && c->parts[i] == CP_RESULT_NOT_CHECKED) {
            return false;
        }
    }
    return (bool)(c->error.status == CP_STATUS_OK
                  && compared[CP_PART_COMPONENTS] > 0U
                  && compared[CP_PART_CONNECTIVITY] > 0U);
}

static CpVerdict find_verdict(const CpCheck *c)
{
    if (!c->complete) {
        return CP_VERDICT_INCOMPLETE;
    }
    if (c->mode == CP_CHECK_UPGRADE && c->basis == CP_SOURCE_NONE) {
        return CP_VERDICT_INSPECTION;
    }
    if (c->comparison.blocking + save_blocking(c) > 0U) {
        return CP_VERDICT_FAIL;
    }
    return c->comparison.review + save_review(c) > 0U ? CP_VERDICT_REVIEW
                                                      : CP_VERDICT_PASS;
}

bool cp_check_has_board(const CpCheck *c)
{
    return (bool)(c->sides[0].board || c->sides[1].board);
}

/* KiCad 10 opens an older format, but the commands cannot run the KiCad that
 * wrote it. */
const char *cp_check_next_step(const CpCheck *c)
{
    if (c->mode != CP_CHECK_UPGRADE || c->basis != CP_SOURCE_NONE
        || c->evidence_problem[0] == '\0') {
        return NULL;
    }
    if (c->sides[0].older) {
        return "Run 'copperline roundtrip <project> --copy <new-directory> --convert' and let a person compare that copy with the project.";
    }
    if (!c->recorded.present) {
        return "Run 'copperline roundtrip <project> --copy <new-directory> --toolchain-only' to record this KiCad, and check that copy.";
    }
    return "With the recorded KiCad, run 'copperline generate expectation --project <project> --output <file>', and give the file as --evidence.";
}

/* Summary */

static void put_count(CpText *out, size_t count, const char *one, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *more)
{
    cp_text_uint(out, (unsigned long long)count);
    cp_text_add(out, count == 1U ? one : more);
}

static const char *headline(const CpCheck *c)
{
    static const char *const design[] = {
        "The check is not complete. ",
        "The schematic agrees with the expectation. ",
        "The schematic does not agree with the expectation. ",
        "The schematic needs a review. ", ""};
    static const char *const upgrade[] = {
        "The comparison is not complete, so the upgrade stays blocked. ",
        "No design change. ",
        "The upgrade changes the design, so it stays blocked. ",
        "No electrical change, but a person must look at the list. ",
        "Inspection only: no accepted result of the KiCad that wrote the source. "};
    return c->mode == CP_CHECK_UPGRADE ? upgrade[c->verdict]
                                       : design[c->verdict];
}

static void add_counts(const CpCheck *c, CpText *out)
{
    const size_t *compared = c->comparison.compared;
    put_count(out, compared[CP_PART_HIERARCHY], " sheet, ", " sheets, ");
    put_count(out, compared[CP_PART_COMPONENTS], " part and ", " parts and ");
    put_count(out, compared[CP_PART_CONNECTIVITY], " pin compared. ",
              " pins compared. ");
    put_count(out, c->comparison.blocking + save_blocking(c),
              " blocking difference. ", " blocking differences. ");
    if (c->comparison.review + save_review(c) > 0U) {
        put_count(out, c->comparison.review + save_review(c),
                  " difference to review. ",
                  " differences to review. ");
    }
    cp_text_add(out, "KiCad rules: ");
    put_count(out, c->comparison.classes[CP_FINDING_NEW], " new, ", " new, ");
    put_count(out, c->comparison.classes[CP_FINDING_FIXED], " fixed, ",
              " fixed, ");
    put_count(out, c->comparison.classes[CP_FINDING_UNCHANGED]
                       + c->comparison.classes[CP_FINDING_MOVED],
              " unchanged, ", " unchanged, ");
    put_count(out, c->comparison.classes[CP_FINDING_EXCLUDED], " excluded.",
              " excluded.");
}

/* KiCad gives a random identifier to an object without one, and then it can
 * name another pin of the same part in a finding. */
static bool has_added_ids(const CpComparison *c)
{
    for (size_t i = 0U; i < c->stored; ++i) {
        if (c->items[i].kind == CP_DIFF_ID_ADDED) {
            return true;
        }
    }
    return false;
}

static void write_summary(CpCheck *c)
{
    CpText out;
    cp_text_init(&out, c->summary, sizeof c->summary);
    cp_text_add(&out, headline(c));
    if (c->verdict == CP_VERDICT_INCOMPLETE) {
        cp_text_add(&out, c->error.message);
    } else {
        const char *step = cp_check_next_step(c);
        if (step != NULL) {
            cp_text_add(&out, "Next step: ");
            cp_text_add(&out, step);
            cp_text_char(&out, ' ');
        }
        add_counts(c, &out);
        cp_text_add(&out, cp_check_has_board(c) && !c->board_elsewhere
            ? " The board was not compared." : "");
        if (c->verdict != CP_VERDICT_PASS && has_added_ids(&c->comparison)) {
            cp_text_add(&out, " Some objects have no identifier in the source. Save the source with KiCad one time and run the check again.");
        }
    }
    if (out.failed) {
        c->summary[0] = '\0';
        (void)cp_copy(c->summary, sizeof c->summary, headline(c));
    }
}

CpStatus cp_check_conclude(CpCheck *c)
{
    for (size_t i = 0U; i < (size_t)CP_PART_COUNT; ++i) {
        c->parts[i] = part_result(c, (CpComparePart)i);
    }
    c->complete = find_complete(c);
    if (!c->complete && c->error.status == CP_STATUS_OK) {
        cp_error_set(&c->error, CP_STATUS_GATE, "incomplete_check",
            "nothing_to_compare",
            "The two sides have no common part with a connected pin.",
            "Check that the expectation is for this project.");
    }
    c->verdict = find_verdict(c);
    write_summary(c);
    if (c->error.status != CP_STATUS_OK) {
        return c->error.status;
    }
    return c->verdict == CP_VERDICT_PASS ? CP_STATUS_OK : CP_STATUS_GATE;
}
