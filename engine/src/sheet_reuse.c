#include <string.h>
#include "sheet_read.h"

/* Copy the records of one unchanged file from an earlier read. Each index into
 * a list moves by the distance between the two starts, so the result is equal to
 * that of the parser for the same text. */

typedef struct {
    CpReadProject *project;
    const CpReadProject *previous;
    const CpReadSheet *old;
    CpReadSheet *file;
} Reuse;

/* The next range of a list. Return false when the list has no space. */
static bool take(CpReadRange *range, size_t *used, size_t count, size_t cap) // NOLINT(bugprone-easily-swappable-parameters)
{
    range->start = *used;
    range->count = count;
    if (count > cap - *used) {
        return false;
    }
    *used += count;
    return true;
}

static void copy_records(void *to, const void *from, size_t count, size_t size) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (count > 0U) {
        (void)memcpy(to, from, count * size);
    }
}

static bool take_definitions(const Reuse *r)
{
    CpReadProject *p = r->project;
    const CpReadRange old = r->old->definitions;
    CpReadRange *now = &r->file->definitions;
    if (!take(now, &p->definition_count, old.count,
              (size_t)CP_READ_MAX_DEFINITIONS)) {
        return false;
    }
    copy_records(&p->definitions[now->start],
                 &r->previous->definitions[old.start], old.count,
                 sizeof p->definitions[0]);
    for (size_t i = 0U; i < old.count; ++i) {
        CpReadDefinition *d = &p->definitions[now->start + i];
        const CpReadRange pins = d->pins;
        if (!take(&d->pins, &p->pin_count, pins.count,
                  (size_t)CP_READ_MAX_PINS)) {
            return false;
        }
        copy_records(&p->pins[d->pins.start], &r->previous->pins[pins.start],
                     pins.count, sizeof p->pins[0]);
    }
    return true;
}

static bool take_symbols(const Reuse *r)
{
    CpReadProject *p = r->project;
    const CpReadRange old = r->old->symbols;
    CpReadRange *now = &r->file->symbols;
    if (!take(now, &p->symbol_count, old.count, (size_t)CP_READ_MAX_SYMBOLS)) {
        return false;
    }
    copy_records(&p->symbols[now->start], &r->previous->symbols[old.start],
                 old.count, sizeof p->symbols[0]);
    for (size_t i = 0U; i < old.count; ++i) {
        CpReadSymbol *s = &p->symbols[now->start + i];
        const CpReadRange uses = s->uses;
        if (!take(&s->uses, &p->use_count, uses.count,
                  (size_t)CP_READ_MAX_USES)) {
            return false;
        }
        copy_records(&p->uses[s->uses.start], &r->previous->uses[uses.start],
                     uses.count, sizeof p->uses[0]);
        s->definition = s->definition - r->old->definitions.start
            + r->file->definitions.start;
    }
    return true;
}

static bool take_points(const Reuse *r)
{
    CpReadProject *p = r->project;
    const CpReadRange old = r->old->points;
    CpReadRange *now = &r->file->points;
    if (!take(now, &p->point_count, old.count, (size_t)CP_READ_MAX_POINTS)) {
        return false;
    }
    copy_records(&p->points[now->start], &r->previous->points[old.start],
                 old.count, sizeof p->points[0]);
    for (size_t i = 0U; i < old.count; ++i) {
        CpReadPoint *point = &p->points[now->start + i];
        if (point->kind == CP_POINT_SHEET_PIN) {
            point->child = point->child - r->old->children.start
                + r->file->children.start;
        }
    }
    return true;
}

static bool take_others(const Reuse *r)
{
    CpReadProject *p = r->project;
    const CpReadProject *q = r->previous;
    const CpReadSheet *old = r->old;
    CpReadSheet *file = r->file;
    if (!take(&file->children, &p->child_count, old->children.count,
              (size_t)CP_READ_MAX_CHILDREN)
        || !take(&file->wires, &p->wire_count, old->wires.count,
                 (size_t)CP_READ_MAX_WIRES)
        || !take(&file->uuids, &p->uuid_count, old->uuids.count,
                 (size_t)CP_READ_MAX_UUIDS)) {
        return false;
    }
    copy_records(&p->children[file->children.start],
                 &q->children[old->children.start], old->children.count,
                 sizeof p->children[0]);
    copy_records(&p->wires[file->wires.start], &q->wires[old->wires.start],
                 old->wires.count, sizeof p->wires[0]);
    copy_records(p->uuids[file->uuids.start], q->uuids[old->uuids.start],
                 old->uuids.count, sizeof p->uuids[0]);
    return true;
}

bool cp_read_reuse(CpReadProject *project, const CpReadProject *previous,
                   int index, CpSchemError *error)
{
    if (project == NULL || previous == NULL || error == NULL || index < 0
        || (size_t)index >= previous->file_count) {
        return false;
    }
    const CpReadSheet *old = &previous->files[index];
    if (project->file_count >= (size_t)CP_READ_MAX_FILES) {
        return cp_schem_limit(error, old->name);
    }
    CpReadSheet *file = &project->files[project->file_count];
    *file = *old;
    file->from = index;
    project->file_count++;
    const Reuse r = {project, previous, old, file};
    return (bool)((take_others(&r) && take_definitions(&r) && take_symbols(&r)
                   && take_points(&r)) || cp_schem_limit(error, old->name));
}
