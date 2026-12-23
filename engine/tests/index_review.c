/* The review of the generated sheets, without KiCad: the pin index, the links,
 * the references and the contacts of the wires. The generator and the review
 * have separate code, so a design without a finding is
 * evidence for both. */
#include <stdio.h>
#include <string.h>
#include "index_review.h"
#include "schem_harness.h"
#include "../src/drawings.h"
#include "../src/schem_expect.h"
#include "../src/text.h"

static CpContext context;
static CpDrawings drawings;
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
    drawings.context = &context;
    drawings.file_count = 0U;
    drawings.link_count = 0U;
    drawings.reference_count = 0U;
    drawings.instance_count = 0U;
    drawings.finding_count = 0U;
    drawings.listed_warnings = 0U;
    drawings.error_total = 0U;
    drawings.warning_total = 0U;
    drawings.word_used = 1U;
    drawings.words[0] = '\0';
    drawings.has_netlist = true;
    cp_error_clear(&drawings.error);
    return (bool)(cp_copy(drawings.root_dir, sizeof drawings.root_dir,
                          INDEX_REVIEW_WORK)
        && cp_copy(drawings.project, sizeof drawings.project,
                   harness.design.project)
        && cp_schem_expect(&harness.design, &drawings.check.sides[0].snapshot));
}

static bool check(void)
{
    if (!cp_drawings_scan(&drawings)) {
        return false;
    }
    cp_drawings_links(&drawings);
    cp_drawings_references(&drawings);
    cp_drawings_nets(&drawings);
    for (size_t i = 0U; i < drawings.file_count; ++i) {
        if (!cp_drawings_load(&drawings, i)) {
            return false;
        }
        if (!cp_drawings_spots(&drawings, i)) {
            return false;
        }
    }
    cp_drawings_open_pins(&drawings);
    if (!cp_drawings_groups(&drawings)) {
        return false;
    }
    for (size_t i = 0U; i < drawings.file_count; ++i) {
        if (!cp_drawings_load(&drawings, i)) {
            return false;
        }
        cp_drawings_indexes(&drawings, i);
        cp_drawings_contacts(&drawings, i);
    }
    return true;
}

const char *index_review(void)
{
    if (!write_files() || !start()) {
        return "no review";
    }
    if (!check()) {
        return drawings.error.reason;
    }
    for (size_t i = 0U; i < drawings.finding_count; ++i) {
        const CpRvFinding *f = &drawings.findings[i];
        /* A warning is about the form only. */
        if (cp_drawings_rule(f->rule)->error) {
            (void)snprintf(message, sizeof message, "%s: %s, %s in %s",
                           cp_drawings_rule(f->rule)->code,
                           cp_drawings_word(&drawings, f->object),
                           cp_drawings_word(&drawings, f->other),
                           drawings.files[f->file].name);
            return message;
        }
    }
    return "";
}
