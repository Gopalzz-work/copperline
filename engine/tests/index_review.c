/* The review of the generated sheets, without KiCad: the pin index, the links,
 * the references and the contacts of the wires. The generator and the review
 * have separate code, so a design without a finding is
 * evidence for both. */
#include <stdio.h>
#include <string.h>
#include "index_review.h"
#include "schem_harness.h"
#include "../src/review.h"
#include "../src/schem_expect.h"
#include "../src/text.h"

static CpContext context;
static CpReview review;
static char message[8192];

static bool write_files(void)
{
    for (size_t i = 0U; i < harness.file_count; ++i) {
        const HarnessFile *file = &harness.files[i];
        char path[CP_PATH_CAP];
        if (!cp_path_join(path, INDEX_REVIEW_WORK, file->name)) {
            return false;
        }
        FILE *out = fopen(path, "wb");
        if (out == NULL) {
            return false;
        }
        const bool good = fwrite(&harness.store[file->start], 1U, file->length,
                                 out) == file->length;
        if (fclose(out) != 0 || !good) {
            return false;
        }
    }
    return true;
}

static bool start(void)
{
    review.context = &context;
    review.file_count = 0U;
    review.link_count = 0U;
    review.reference_count = 0U;
    review.instance_count = 0U;
    review.finding_count = 0U;
    review.listed_warnings = 0U;
    review.error_total = 0U;
    review.warning_total = 0U;
    review.word_used = 1U;
    review.words[0] = '\0';
    review.has_netlist = true;
    cp_error_clear(&review.error);
    return (bool)(cp_copy(review.root_dir, sizeof review.root_dir,
                          INDEX_REVIEW_WORK)
        && cp_copy(review.project, sizeof review.project,
                   harness.design.project)
        && cp_schem_expect(&harness.design, &review.check.sides[0].snapshot));
}

static bool check(void)
{
    if (!cp_review_scan(&review)) {
        return false;
    }
    cp_review_links(&review);
    cp_review_references(&review);
    cp_review_nets(&review);
    for (size_t i = 0U; i < review.file_count; ++i) {
        if (!cp_review_load(&review, i)) {
            return false;
        }
        if (!cp_review_spots(&review, i)) {
            return false;
        }
    }
    cp_review_open_pins(&review);
    if (!cp_review_groups(&review)) {
        return false;
    }
    for (size_t i = 0U; i < review.file_count; ++i) {
        if (!cp_review_load(&review, i)) {
            return false;
        }
        cp_review_indexes(&review, i);
        cp_review_contacts(&review, i);
    }
    return true;
}

const char *index_review(void)
{
    if (!write_files() || !start()) {
        return "no review";
    }
    if (!check()) {
        return review.error.reason;
    }
    for (size_t i = 0U; i < review.finding_count; ++i) {
        const CpRvFinding *f = &review.findings[i];
        /* A warning is about the form only. */
        if (cp_review_rule(f->rule)->error) {
            (void)snprintf(message, sizeof message, "%s: %s, %s in %s",
                           cp_review_rule(f->rule)->code,
                           cp_review_word(&review, f->object),
                           cp_review_word(&review, f->other),
                           review.files[f->file].name);
            return message;
        }
    }
    return "";
}
