#include "relayout_blocks.h"
#include "text.h"

/* The choice of one group of blocks for a placement. All other blocks keep
 * their places. */

typedef struct {
    const char *names[CP_BLOCK_MAX_PARTS + 1];
    size_t count;
} Parts;

static const CpReadSymbol *symbol_at(const CpBlocks *b, size_t element)
{
    return &b->project->symbols[b->file->symbols.start
                                + b->map->elements[element].order];
}

/* A sheet that is used more than once has a reference for each instance. */
static bool has_reference(const CpBlocks *b, size_t element,
                          const char *reference)
{
    const CpReadSymbol *s = symbol_at(b, element);
    for (size_t i = 0U; i < s->uses.count; ++i) {
        if (cp_text_is(b->project->uses[s->uses.start + i].reference,
                       reference)) {
            return true;
        }
    }
    return false;
}

static bool same_group(const CpBlocks *b, int left, int right) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(left == right
        || (b->blocks[left].group != CP_SCHEM_NONE
            && b->blocks[left].group == b->blocks[right].group));
}

/* The block with the part. All units of the part must be in one group. */
static bool find_part(const CpBlocks *b, const char *reference, int *found)
{
    *found = CP_SCHEM_NONE;
    for (size_t i = 0U; i < b->map->element_count; ++i) {
        if (b->map->elements[i].kind != CP_MOVE_SYMBOL
            || !has_reference(b, i, reference)) {
            continue;
        }
        if (*found != CP_SCHEM_NONE && !same_group(b, *found, b->block[i])) {
            return cp_move_refuse(b->error, "divided_part", reference,
                "The units of this part are in more than one group of the sheet.");
        }
        *found = b->block[i];
    }
    return (bool)(*found != CP_SCHEM_NONE
        || cp_move_refuse(b->error, "unknown_reference", reference,
            "The sheet has no part with this reference."));
}

/* Count each part one time, also one with more than one unit. A power symbol
 * is not a part. Return false above the limit. */
static bool count_part(const CpBlocks *b, Parts *parts, size_t element)
{
    const char *name = cp_block_name(b, element);
    if (name[0] == '#') {
        return true;
    }
    for (size_t i = 0U; i < parts->count; ++i) {
        if (cp_text_is(parts->names[i], name)) {
            return true;
        }
    }
    if (parts->count >= (size_t)CP_BLOCK_MAX_PARTS) {
        return false;
    }
    parts->names[parts->count] = name;
    parts->count++;
    return true;
}

static bool small_enough(const CpBlocks *b, int group, const char *reference)
{
    Parts parts;
    cp_zero_bytes(&parts, sizeof parts);
    for (size_t i = 0U; i < b->map->element_count; ++i) {
        if (b->map->elements[i].kind == CP_MOVE_SYMBOL
            && same_group(b, group, b->block[i]) && !count_part(b, &parts, i)) {
            return cp_move_refuse(b->error, "block_too_large", reference,
                "The group of this part has more than 25 parts.");
        }
    }
    return true;
}

bool cp_blocks_only(CpBlocks *b, const char *reference)
{
    int chosen = CP_SCHEM_NONE;
    if (b == NULL || reference == NULL || !cp_blocks_group(b)
        || !find_part(b, reference, &chosen)
        || !small_enough(b, chosen, reference)) {
        return false;
    }
    for (size_t i = 0U; i < b->block_count; ++i) {
        b->blocks[i].locked = (bool)(b->blocks[i].locked
                                     || !same_group(b, chosen, (int)i));
    }
    return true;
}
