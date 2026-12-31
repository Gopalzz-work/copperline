#include "fuzz_reference.h"

#include <stdio.h>
#include <string.h>

#include "../src/reference_report.h"
#include "../src/reference_run.h"

enum { SEPARATOR = 0x1E };

/* The harness runs one input per process. */
static CpRefWork fuzz_work; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static bool load_circuit(const char *text, size_t len)
{
    const CpRefReader reader = {&fuzz_work.tree, "circuit", &fuzz_work.place};
    return (bool)(cp_ref_parse(&reader, &fuzz_work.tree, text, len)
                  && cp_ref_pattern_read(&reader, &fuzz_work.patterns[0]));
}

static bool load_design(const char *text, size_t len)
{
    const CpRefReader reader = {&fuzz_work.design_tree, "", &fuzz_work.place};
    const CpRefContext context = {fuzz_work.patterns,
                                  &fuzz_work.requirements};
    if (!cp_ref_parse(&reader, &fuzz_work.design_tree, text, len)
        || !cp_ref_design_head(&reader, &fuzz_work.design)) {
        return false;
    }
    fuzz_work.has_design = true;
    for (size_t i = 0U; i < fuzz_work.design.instance_count; ++i) {
        char name[CP_REF_FILE_CAP];
        if (!cp_ref_design_circuit(&reader, i, name)
            || !cp_ref_instance_read(&reader, i, &context,
                                     &fuzz_work.design.instances[i])) {
            return false;
        }
    }
    return true;
}

/* A record with the pins of the pattern, so the check can also pass. */
static void check_records(const CpRefSubject *subject)
{
    CpPartRecord *record = &fuzz_work.record;
    for (size_t i = 0U; i < subject->instance->part_count; ++i) {
        const CpRefPartUse *use = &subject->instance->parts[i];
        const CpRefElement *part = &subject->pattern->elements[use->element];
        if (!use->fitted) {
            continue;
        }
        memset(record, 0, sizeof *record);
        for (size_t k = 0U; k < part->count; ++k) {
            const CpRefPin *pin = &subject->pattern->pins[part->first + k];
            memcpy(record->pins[k].number, pin->number, sizeof pin->number);
            memcpy(record->pins[k].function, pin->function,
                   sizeof pin->function);
            record->pins[k].unit = 1U;
            record->pin_count++;
        }
        if (part->orderable.count > 0U) {
            memcpy(record->manufacturer, part->manufacturer,
                   sizeof part->manufacturer);
            memcpy(record->orderable_id,
                   subject->pattern->names[part->orderable.first],
                   sizeof subject->pattern->names[0]);
        }
        if (part->symbols.count > 0U) {
            memcpy(record->generic[0],
                   subject->pattern->names[part->symbols.first],
                   sizeof subject->pattern->names[0]);
            record->generic_count = 1U;
        }
        cp_ref_check_record(subject, use, record, &fuzz_work.issues);
    }
}

static void check_design(unsigned *sink)
{
    for (size_t i = 0U; i < fuzz_work.design.instance_count; ++i) {
        const CpRefSubject subject = {&fuzz_work.patterns[0],
            &fuzz_work.design.instances[i], &fuzz_work.requirements,
            &fuzz_work.results[i], &fuzz_work.blockers, (int)i};
        cp_ref_check_start(&subject);
        check_records(&subject);
        cp_ref_check_instance(&subject);
        cp_ref_binding_add(&subject, &fuzz_work.binding);
        cp_ref_binding_add(&subject, &fuzz_work.reviewed);
    }
    fuzz_work.open_reviews = cp_ref_binding_compare(&fuzz_work.binding,
                                                    &fuzz_work.reviewed);
    *sink ^= (unsigned)(fuzz_work.open_reviews & 0xFFU);
    *sink ^= (unsigned)(fuzz_work.blockers.count & 0xFFU);
}

/* The optional third segment is the requirements file. */
static bool load_requirements(const char *text, size_t len)
{
    const CpRefReader reader = {&fuzz_work.tree, "requirements",
                                &fuzz_work.place};
    return (bool)(cp_ref_parse(&reader, &fuzz_work.tree, text, len)
                  && cp_ref_requirements_read(&reader, text, len,
                                              &fuzz_work.requirements));
}

/* The second segment is the design. Load the requirements before it. */
static bool load_rest(char *text, size_t len)
{
    char *split = memchr(text, SEPARATOR, len);
    size_t first = split == NULL ? len : (size_t)(split - text);
    text[first] = '\0';
    return (bool)((split == NULL
                   || load_requirements(&text[first + 1U], len - first - 1U))
                  && load_design(text, first));
}

void fuzz_reference_design(char *text, size_t len, unsigned *sink)
{
    char *split = memchr(text, SEPARATOR, len);
    size_t first = split == NULL ? len : (size_t)(split - text);
    text[first] = '\0';
    CpStatus status = CP_STATUS_INPUT;
    cp_requirements_document_init(&fuzz_work.requirements.document);
    if (load_circuit(text, first)) {
        fuzz_work.pattern_count = 1U;
        status = CP_STATUS_GATE;
    }
    if (status == CP_STATUS_GATE && split != NULL) {
        if (load_rest(&text[first + 1U], len - first - 1U)) {
            check_design(sink);
        } else {
            status = CP_STATUS_INPUT;
        }
    }
    FILE *out = tmpfile();
    if (out != NULL) {
        *sink ^= (unsigned)cp_ref_report_write(&fuzz_work, status, out);
        if (fuzz_work.has_design && status == CP_STATUS_GATE
            && fuzz_work.blockers.count == 0U) {
            *sink ^= (unsigned)cp_ref_circuit_write(&fuzz_work, out);
        }
        *sink ^= (unsigned)fclose(out);
    }
}

void fuzz_reference_binding(char *text, size_t len, unsigned *sink)
{
    const CpRefReader reader = {&fuzz_work.tree, "", &fuzz_work.place};
    bool loaded = (bool)(cp_ref_parse(&reader, &fuzz_work.tree, text, len)
                         && cp_ref_binding_read(&reader, &fuzz_work.reviewed));
    char digest[32];
    *sink ^= (unsigned)loaded;
    *sink ^= (unsigned)cp_ref_binding_digest(&fuzz_work.reviewed, digest);
    *sink ^= (unsigned)(cp_ref_binding_compare(&fuzz_work.binding,
                                               &fuzz_work.reviewed) & 0xFFU);
}
