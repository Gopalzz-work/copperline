#include "eval.h"
#include "text.h"

/* What the decisions of a person explain. A decision explains a difference
 * only if it is about the object that the difference has. A difference that
 * nothing explains blocks the preview. */

/* Objects */

static size_t length_of(const char *text)
{
    size_t length = 0U;
    while (text[length] != '\0') {
        length++;
    }
    return length;
}

static size_t tail_start(const char *path)
{
    size_t start = 0U;
    for (size_t i = 0U; path[i] != '\0'; ++i) {
        start = path[i] == '/' ? i : start;
    }
    return start;
}

/* True when the path is the same or is below the other one. */
static bool is_below(const char *path, const char *above) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t i = 0U;
    while (above[i] != '\0' && path[i] == above[i]) {
        i++;
    }
    return (bool)(i > 0U && above[i] == '\0'
                  && (path[i] == '\0' || path[i] == '/'));
}

/* True when the path is that of an object with this UUID in this file. Copies
 * of a file can have equal UUIDs. */
static bool is_object(const CpSnapshot *s, const char *path,
                      const CpMergeItem *item)
{
    const size_t end = tail_start(path);
    if (item->uuid[0] == '\0' || path[end] != '/'
        || !cp_text_is(&path[end + 1U], item->uuid)) {
        return false;
    }
    for (size_t i = 0U; i < s->sheet_count; ++i) {
        const char *sheet = cp_snap_text(s, s->sheets[i].path);
        if (is_below(path, sheet) && length_of(sheet) == end
            && cp_text_is(cp_snap_text(s, s->sheets[i].file), item->file)) {
            return true;
        }
    }
    return false;
}

/* True when the part or the sheet with this path is the object of the item, or
 * is in the sheet or the file that the item is about. */
static bool covers(const CpSnapshot *s, const CpMergeItem *item,
                   const char *path)
{
    const bool file = cp_text_is(item->object, "file");
    if (!file && !cp_text_is(item->object, "sheet")) {
        return is_object(s, path, item);
    }
    for (size_t i = 0U; i < s->sheet_count; ++i) {
        const char *sheet = cp_snap_text(s, s->sheets[i].path);
        if (is_below(path, sheet)
            && (file ? cp_text_is(cp_snap_text(s, s->sheets[i].file),
                                  item->file)
                     : is_object(s, sheet, item))) {
            return true;
        }
    }
    return false;
}

/* The side that the result follows for this item, if it is not what both
 * changes together give. An open conflict has the statement of the person. */
CpEvalPick cp_eval_pick_of(const CpMergeItem *item)
{
    if (item == NULL) {
        return CP_PICK_BOTH;
    }
    const bool conflict = (bool)(item->source == CP_MERGE_CONFLICT);
    if (item->decision == CP_MERGE_TAKE) {
        return conflict || item->source == CP_MERGE_CURRENT ? CP_PICK_PROPOSED
                                                            : CP_PICK_BOTH;
    }
    if (conflict || (item->source == CP_MERGE_PROPOSED
                     && item->decision == CP_MERGE_KEEP)) {
        return CP_PICK_CURRENT;
    }
    return CP_PICK_BOTH;
}

/* Pins */

/* A wire, a label or a definition can change the net of each pin, and the
 * files do not show of which one. Only a symbol and a sheet have their own
 * pins. */
static bool has_pins(const CpMergeItem *item)
{
    return (bool)((item->class_of == CP_MERGE_SYMBOL
                   || item->class_of == CP_MERGE_SHEET)
                  && cp_eval_pick_of(item) != CP_PICK_BOTH);
}

/* Two different decisions about one part say nothing about its pins. */
static CpEvalPick pick_unit(const CpEval *e, const CpSnapshot *s,
                            const char *path)
{
    CpEvalPick pick = CP_PICK_BOTH;
    for (size_t i = 0U; i < e->items.count; ++i) {
        const CpMergeItem *item = &e->items.items[i];
        if (!has_pins(item) || !covers(s, item, path)) {
            continue;
        }
        if (pick != CP_PICK_BOTH && pick != cp_eval_pick_of(item)) {
            return CP_PICK_BOTH;
        }
        pick = cp_eval_pick_of(item);
    }
    return pick;
}

/* The netlist does not show the unit of a pin, so the decision must be the
 * same for each unit. */
static CpEvalPick pick_component(const CpEval *e, const CpSnapshot *s,
                                 const CpSnapComponent *item)
{
    CpEvalPick pick = CP_PICK_BOTH;
    for (size_t i = 0U; i < item->units.count; ++i) {
        const CpEvalPick unit = pick_unit(e, s,
            cp_snap_text(s, s->units[item->units.start + i].path));
        if (unit == CP_PICK_BOTH || (i > 0U && unit != pick)) {
            return CP_PICK_BOTH;
        }
        pick = unit;
    }
    return pick;
}

void cp_eval_pick(const CpEval *e, const CpSnapshot *s, CpEvalPick *picks)
{
    bool any = false;
    if (e == NULL || s == NULL || picks == NULL) {
        return;
    }
    for (size_t i = 0U; i < e->items.count; ++i) {
        any = (bool)(any || has_pins(&e->items.items[i]));
    }
    for (size_t i = 0U; i < s->component_count; ++i) {
        picks[i] = any ? pick_component(e, s, &s->components[i])
                       : CP_PICK_BOTH;
    }
}

/* Differences */

static const CpSnapshot *snapshot_of(const CpEval *e, size_t index)
{
    const CpSnapshot *const all[CP_REV_COUNT] = {&e->sides[0].snapshot,
        &e->check->sides[0].snapshot, &e->sides[1].snapshot,
        &e->check->sides[1].snapshot};
    return all[index];
}

/* The name of the field or the number of the pin follows the reference, which
 * can be another one. */
static const char *detail_of(const CpDifference *item)
{
    const bool pin = (bool)(item->kind == CP_DIFF_PIN_MISSING
                            || item->kind == CP_DIFF_PIN_EXTRA
                            || item->kind == CP_DIFF_PIN_DEFINITION
                            || item->kind == CP_DIFF_NO_CONNECT);
    size_t at = 0U;
    if (cp_diff_part(item->kind) != CP_PART_FIELDS && !pin) {
        return "";
    }
    while (item->subject[at] != '\0' && item->subject[at] != ' ') {
        at++;
    }
    return &item->subject[at + (item->subject[at] == ' ' ? 1U : 0U)];
}

/* A text of a part or a field can use a variable of the project settings. */
static bool can_use_settings(const CpDifference *d)
{
    return (bool)(cp_diff_part(d->kind) == CP_PART_FIELDS
                  || d->kind == CP_DIFF_VALUE || d->kind == CP_DIFF_FOOTPRINT);
}

static bool has_unit(const CpSnapshot *s, const CpSnapComponent *part,
                     const char *path)
{
    for (size_t i = 0U; i < part->units.count; ++i) {
        if (cp_text_is(cp_snap_text(s, s->units[part->units.start + i].path),
                       path)) {
            return true;
        }
    }
    return false;
}

static const CpSnapComponent *find_part(const CpSnapshot *s, const char *path)
{
    for (size_t i = 0U; i < s->component_count; ++i) {
        if (has_unit(s, &s->components[i], path)) {
            return &s->components[i];
        }
    }
    return NULL;
}

/* The key of the part with a unit at this path, which is the same in each
 * revision, or 0. */
static uint64_t part_key(const CpEval *e, const char *path)
{
    for (size_t i = 0U; i < (size_t)CP_REV_COUNT; ++i) {
        const CpSnapshot *s = snapshot_of(e, i);
        const CpSnapComponent *part = find_part(s, path);
        if (part != NULL) {
            return cp_eval_keys(&e->parts,
                (CpEvalRevisionId)i)[(size_t)(part - s->components)];
        }
    }
    return 0U;
}

/* True when both subjects start with one reference. */
static bool same_reference(const char *left, const char *right)
{
    size_t i = 0U;
    while (left[i] != '\0' && left[i] != ' ' && left[i] == right[i]) {
        i++;
    }
    return (bool)((left[i] == '\0' || left[i] == ' ')
                  && (right[i] == '\0' || right[i] == ' '));
}

/* The path of a part is that of its first unit, and a side can add another
 * one. */
static bool same_part(const CpEval *e, const CpDifference *left,
                      const CpDifference *right)
{
    if (cp_text_is(left->path, right->path)) {
        return true;
    }
    if (left->path[0] == '\0' || right->path[0] == '\0'
        || !same_reference(left->subject, right->subject)) {
        return false;
    }
    const uint64_t key = part_key(e, left->path);
    return (bool)(key != 0U && key == part_key(e, right->path));
}

static const CpDifference *find_same(const CpEval *e, const CpComparison *list,
                                     const CpDifference *item)
{
    for (size_t i = 0U; i < list->stored; ++i) {
        const CpDifference *other = &list->items[i];
        if (other->kind == item->kind
            && cp_text_is(detail_of(other), detail_of(item))
            && same_part(e, other, item)) {
            return other;
        }
    }
    return NULL;
}

/* The difference that removes the part or the field of this one. */
static bool removes(const CpEval *e, const CpDifference *other,
                    const CpDifference *d)
{
    if (other->kind == CP_DIFF_COMPONENT_MISSING
        || other->kind == CP_DIFF_SHEET_MISSING) {
        return (bool)(is_below(d->path, other->path)
                      || same_part(e, other, d));
    }
    return (bool)(other->kind == CP_DIFF_FIELD_MISSING
                  && cp_diff_part(d->kind) == CP_PART_FIELDS
                  && cp_text_is(detail_of(other), detail_of(d))
                  && same_part(e, other, d));
}

static bool is_gone(const CpEval *e, const CpComparison *list,
                    const CpDifference *d)
{
    for (size_t i = 0U; i < list->stored; ++i) {
        if (removes(e, &list->items[i], d)) {
            return true;
        }
    }
    return false;
}

const char *cp_eval_value_in(const CpEval *e, const CpComparison *list,
                             const CpDifference *d, const char *same)
{
    if (e == NULL || list == NULL || d == NULL || is_gone(e, list, d)) {
        return NULL;
    }
    const CpDifference *found = find_same(e, list, d);
    return found != NULL ? found->actual : same;
}

static bool has_same(const CpEval *e, const CpComparison *list,
                     const CpDifference *item)
{
    return (bool)(find_same(e, list, item) != NULL);
}

/* The file of the sheet that has the object with this path, or NULL. */
static const char *file_of(const CpSnapshot *s, const char *path)
{
    const size_t end = tail_start(path);
    for (size_t i = 0U; i < s->sheet_count; ++i) {
        const char *sheet = cp_snap_text(s, s->sheets[i].path);
        if (is_below(path, sheet) && length_of(sheet) == end) {
            return cp_snap_text(s, s->sheets[i].file);
        }
    }
    return NULL;
}

/* True when both paths are places of one symbol. A sheet file can be in a
 * project more than one time. */
static bool same_symbol(const CpSnapshot *left_side, const char *left,
                        const CpSnapshot *right_side, const char *right)
{
    if (!cp_text_is(&left[tail_start(left)], &right[tail_start(right)])) {
        return false;
    }
    const char *left_file = file_of(left_side, left);
    const char *right_file = file_of(right_side, right);
    return (bool)(left_file != NULL && right_file != NULL
                  && cp_text_is(left_file, right_file));
}

static bool has_symbol(const CpSnapshot *s, const CpSnapComponent *part,
                       const CpSnapshot *other, const char *path)
{
    for (size_t i = 0U; i < part->units.count; ++i) {
        if (same_symbol(s, cp_snap_text(s, s->units[part->units.start + i].path),
                        other, path)) {
            return true;
        }
    }
    return false;
}

/* A part of the current project from the symbol with this path in the merged
 * one, or NULL. */
static const CpSnapComponent *find_symbol(const CpEval *e, const char *path)
{
    const CpSnapshot *s = snapshot_of(e, (size_t)CP_REV_CURRENT);
    const CpSnapshot *merged = snapshot_of(e, (size_t)CP_REV_MERGED);
    for (size_t i = 0U; i < s->component_count; ++i) {
        if (has_symbol(s, &s->components[i], merged, path)) {
            return &s->components[i];
        }
    }
    return NULL;
}

/* The value of a field of a part, or NULL. */
static const char *field_of(const CpSnapshot *s, const CpSnapComponent *part, // NOLINT(bugprone-easily-swappable-parameters)
                            const char *name)
{
    for (size_t i = 0U; part != NULL && i < part->fields.count; ++i) {
        const CpSnapField *field = &s->fields[part->fields.start + i];
        if (cp_text_is(cp_snap_text(s, field->name), name)) {
            return cp_snap_text(s, field->value);
        }
    }
    return NULL;
}

static bool same_text(const char *left, const char *right)
{
    return (bool)(left == NULL || right == NULL ? left == right
                                                : cp_text_is(left, right));
}

/* A new part, and the same symbol at another place of the current project. */
typedef struct {
    const CpSnapshot *sides[3];
    const CpSnapComponent *parts[3];
} NewPart;

/* The text of the result is that of the proposal, or that of the symbol, which
 * the person can have changed. */
static bool good_text(const NewPart *part, const char *const texts[3])
{
    return (bool)(same_text(texts[1], texts[0])
                  || (part->parts[2] != NULL && same_text(texts[1], texts[2])));
}

static bool good_fields(const NewPart *part, size_t from)
{
    const CpSnapshot *s = part->sides[from];
    const CpSnapRange *fields = &part->parts[from]->fields;
    for (size_t i = 0U; i < fields->count; ++i) {
        const char *name = cp_snap_text(s, s->fields[fields->start + i].name);
        const char *texts[3];
        for (size_t k = 0U; k < 3U; ++k) {
            texts[k] = field_of(part->sides[k], part->parts[k], name);
        }
        if (!good_text(part, texts)) {
            return false;
        }
    }
    return true;
}

/* A new part can use a variable in each of its texts. */
static bool same_new_part(const CpEval *e, const char *path)
{
    const NewPart part = {
        {snapshot_of(e, (size_t)CP_REV_PROPOSED),
         snapshot_of(e, (size_t)CP_REV_MERGED),
         snapshot_of(e, (size_t)CP_REV_CURRENT)},
        {find_part(snapshot_of(e, (size_t)CP_REV_PROPOSED), path),
         find_part(snapshot_of(e, (size_t)CP_REV_MERGED), path),
         find_symbol(e, path)}};
    const char *values[3];
    const char *footprints[3];
    if (part.parts[0] == NULL || part.parts[1] == NULL) {
        return false;
    }
    for (size_t i = 0U; i < 3U; ++i) {
        const CpSnapComponent *item = part.parts[i];
        values[i] = item == NULL ? NULL
            : cp_snap_text(part.sides[i], item->value);
        footprints[i] = item == NULL ? NULL
            : cp_snap_text(part.sides[i], item->footprint);
    }
    return (bool)(good_text(&part, values) && good_text(&part, footprints)
                  && good_fields(&part, 0U) && good_fields(&part, 1U));
}

/* The person added a place of a sheet, and the proposal changed a symbol of
 * this sheet. */
static bool has_symbol_change(const CpEval *e, const CpDifference *item)
{
    const CpSnapshot *left = snapshot_of(e, (size_t)CP_REV_PROPOSED);
    const CpSnapshot *right = snapshot_of(e, (size_t)CP_REV_MERGED);
    for (size_t i = 0U; i < e->requested.stored && item->path[0] != '\0';
         ++i) {
        const CpDifference *other = &e->requested.items[i];
        if (other->kind == item->kind && other->path[0] != '\0'
            && cp_text_is(other->actual, item->actual)
            && cp_text_is(detail_of(other), detail_of(item))
            && same_symbol(left, other->path, right, item->path)) {
            return true;
        }
    }
    return false;
}

/* The result has this change of the proposal. Equal statements can give
 * different values, because a text can use a variable of the project
 * settings. */
static bool has_equal(const CpEval *e, const CpDifference *item)
{
    const CpDifference *same = find_same(e, &e->requested, item);
    if (same == NULL) {
        return has_symbol_change(e, item);
    }
    if (item->kind == CP_DIFF_COMPONENT_EXTRA) {
        return same_new_part(e, item->path);
    }
    return (bool)(!can_use_settings(item)
                  || cp_text_is(same->actual, item->actual));
}

/* An attribute explains only the difference that it makes. */
static bool is_about(const CpMergeItem *item, const CpDifference *d)
{
    if (item->attribute[0] == '\0' || item->class_of == CP_MERGE_SHEET) {
        return true;
    }
    switch (item->class_of) {
    case CP_MERGE_VALUE:
        return (bool)(d->kind == CP_DIFF_VALUE);
    case CP_MERGE_FOOTPRINT:
        return (bool)(d->kind == CP_DIFF_FOOTPRINT);
    case CP_MERGE_FIELD:
    case CP_MERGE_PART_NUMBER:
        return (bool)(cp_diff_part(d->kind) == CP_PART_FIELDS
                      && cp_text_is(detail_of(d), item->attribute));
    case CP_MERGE_FITTED:
        return (bool)(d->kind == CP_DIFF_FITTED);
    case CP_MERGE_USE:
        return cp_text_is(item->attribute, d->kind == CP_DIFF_BOM ? "in_bom"
            : (d->kind == CP_DIFF_BOARD_USE ? "on_board" : "-"));
    case CP_MERGE_SYMBOL:
        return (bool)(d->kind == CP_DIFF_UNITS || d->kind == CP_DIFF_LIBRARY
                      || d->kind == CP_DIFF_PIN_DEFINITION);
    case CP_MERGE_GEOMETRY:
    case CP_MERGE_NOTE:
    case CP_MERGE_REFERENCE:
    case CP_MERGE_DEFINITION:
    case CP_MERGE_WIRING:
    case CP_MERGE_SHEET:
    case CP_MERGE_OTHER:
    case CP_MERGE_CLASS_COUNT:
    default:
        return false;
    }
}

/* A difference, and its part in each revision. */
typedef struct {
    const CpDifference *d;
    const CpSnapshot *sides[CP_REV_COUNT];
    const CpSnapComponent *parts[CP_REV_COUNT];
} Place;

static Place place_of(const CpEval *e, const CpDifference *d)
{
    Place place;
    place.d = d;
    for (size_t i = 0U; i < (size_t)CP_REV_COUNT; ++i) {
        place.sides[i] = snapshot_of(e, i);
        place.parts[i] = d->path[0] == '\0' ? NULL
            : find_part(place.sides[i], d->path);
    }
    return place;
}

/* A difference of a part has the path of one unit, and the item can be about
 * another unit of this part. */
static bool covers_place(const CpMergeItem *item, const Place *place,
                         size_t side)
{
    const CpSnapshot *s = place->sides[side];
    const CpSnapComponent *part = place->parts[side];
    if (covers(s, item, place->d->path)) {
        return true;
    }
    for (size_t i = 0U; part != NULL && i < part->units.count; ++i) {
        if (is_object(s, cp_snap_text(s,
                          s->units[part->units.start + i].path), item)) {
            return true;
        }
    }
    return false;
}

static bool is_settings(const CpMergeItem *item)
{
    static const char end[] = ".kicad_pro";
    const size_t length = length_of(item->file);
    return (bool)(cp_text_is(item->object, "file") && length >= sizeof end
                  && cp_text_is(&item->file[length - (sizeof end - 1U)],
                                end));
}

/* The local part of the name of a net, which is the text of its label. */
static const char *local_name(const char *name)
{
    const size_t at = tail_start(name);
    return &name[at + (name[at] == '/' ? 1U : 0U)];
}

/* True when this label of the proposal has the text of the net name. */
static bool is_label(const CpMergeItem *item, const char *name)
{
    const char *local = local_name(name);
    size_t i = 0U;
    if (item->class_of != CP_MERGE_WIRING || item->proposed[0] != '"') {
        return false;
    }
    while (local[i] != '\0' && item->proposed[i + 1U] == local[i]) {
        i++;
    }
    return (bool)(i > 0U && local[i] == '\0'
                  && cp_text_is(&item->proposed[i + 1U], "\""));
}

/* True when the item is a statement that makes this difference. */
static bool explains(const CpMergeItem *item, const Place *place)
{
    const CpDifference *d = place->d;
    if (d->kind == CP_DIFF_NET_NAME_MOVED) {
        return is_label(item, d->actual);
    }
    for (size_t i = 0U; i < (size_t)CP_REV_COUNT && d->path[0] != '\0'; ++i) {
        if (item->class_of == CP_MERGE_DEFINITION
            ? d->kind == CP_DIFF_PIN_DEFINITION && place->parts[i] != NULL
                && cp_text_is(cp_snap_text(place->sides[i],
                                           place->parts[i]->library),
                              item->reference)
            : is_about(item, d) && covers_place(item, place, i)) {
            return true;
        }
    }
    return false;
}

/* True when a statement of a sheet can make the difference. If the result has
 * the statement of the person, only the settings can. */
static bool has_statement(const CpEval *e, const Place *place)
{
    for (size_t i = 0U; i < e->items.count; ++i) {
        if (cp_eval_pick_of(&e->items.items[i]) != CP_PICK_CURRENT
            && explains(&e->items.items[i], place)) {
            return true;
        }
    }
    return false;
}

/* True when a decision for this side made the difference. The settings are the
 * reason only if no statement is. */
static bool is_decided(const CpEval *e, const CpDifference *d, CpEvalPick pick)
{
    const Place place = place_of(e, d);
    const bool settings = can_use_settings(d) && !has_statement(e, &place);
    for (size_t i = 0U; i < e->items.count; ++i) {
        const CpMergeItem *item = &e->items.items[i];
        if (cp_eval_pick_of(item) == pick
            && (explains(item, &place) || (settings && is_settings(item)))) {
            return true;
        }
    }
    return false;
}

bool cp_eval_is_link(CpDiffKind kind)
{
    return (bool)(cp_diff_part(kind) == CP_PART_CONNECTIVITY);
}

/* A decision about the complete settings is enough for all that they change. */
static bool has_open_settings(const CpEval *e)
{
    for (size_t i = 0U; i < e->items.count; ++i) {
        if (is_settings(&e->items.items[i])
            && cp_merge_needs_decision(&e->items.items[i])) {
            return true;
        }
    }
    return false;
}

static bool takes_settings(const CpEval *e)
{
    for (size_t i = 0U; i < e->items.count; ++i) {
        if (is_settings(&e->items.items[i])
            && cp_eval_pick_of(&e->items.items[i]) == CP_PICK_PROPOSED) {
            return true;
        }
    }
    return false;
}

/* The result has another value than the person gave. */
static bool is_replaced(const CpEval *e, const CpDifference *d)
{
    return (bool)(can_use_settings(d) && (has_same(e, &e->effect, d)
                                          || is_gone(e, &e->effect, d)));
}

static bool is_replacement(const CpMergeItem *item, const Place *place)
{
    return (bool)(item->source == CP_MERGE_PROPOSED
                  && !cp_text_is(item->object, "file")
                  && explains(item, place));
}

static bool is_new(const CpMergeItem *item)
{
    return (bool)(item->attribute[0] == '\0' && item->baseline[0] == '\0');
}

/* A unit that the proposal adds or removes has no text to compare. */
bool cp_eval_has_two_decisions(const CpEval *e, const CpDifference *d)
{
    bool found[] = {false, false, false};
    if (e == NULL || d == NULL || !can_use_settings(d)) {
        return false;
    }
    const Place place = place_of(e, d);
    for (size_t i = 0U; i < e->items.count; ++i) {
        const CpMergeItem *item = &e->items.items[i];
        found[item->decision] = (bool)(found[item->decision]
            || (item->attribute[0] != '\0' && is_replacement(item, &place)));
    }
    return (bool)(found[CP_MERGE_KEEP] && found[CP_MERGE_TAKE]);
}

/* KiCad reads the texts of a part from its first unit only. After a decision
 * about one unit, the others need one too. */
static bool is_partly_decided(const CpEval *e, const Place *place)
{
    for (size_t i = 0U; i < e->items.count; ++i) {
        const CpMergeItem *item = &e->items.items[i];
        if (item->decision != CP_MERGE_UNDECIDED
            && is_replacement(item, place)) {
            return true;
        }
    }
    return false;
}

/* An open item for a unit that the current project has. */
static bool has_old_unit(const CpEval *e, const Place *place)
{
    for (size_t i = 0U; i < e->items.count; ++i) {
        const CpMergeItem *item = &e->items.items[i];
        if (item->decision == CP_MERGE_UNDECIDED && !is_new(item)
            && is_replacement(item, place)) {
            return true;
        }
    }
    return false;
}

const CpMergeItem *cp_eval_find_replacement(const CpEval *e,
                                            const CpDifference *d, size_t from)
{
    if (e == NULL || d == NULL || !can_use_settings(d)) {
        return NULL;
    }
    const Place place = place_of(e, d);
    const bool replaced = is_replaced(e, d);
    if (!replaced && !is_partly_decided(e, &place)) {
        return NULL;
    }
    /* A new unit needs a decision only if it is the reason. */
    const bool with_new = (bool)(replaced && !has_old_unit(e, &place));
    for (size_t i = from; i < e->items.count; ++i) {
        const CpMergeItem *item = &e->items.items[i];
        if (item->decision == CP_MERGE_UNDECIDED
            && (with_new || !is_new(item)) && is_replacement(item, &place)) {
            return item;
        }
    }
    return NULL;
}

/* An item shows a change if a person decided or must decide about it, or if
 * only the person made it. Equal statements of both sides can give different
 * values. */
static bool shows(const CpMergeItem *item, const Place *place)
{
    const bool own = (bool)(item->source == CP_MERGE_CURRENT
                            && !cp_text_is(item->object, "file"));
    return (bool)((own || cp_merge_needs_decision(item)
                   || item->decision != CP_MERGE_UNDECIDED)
                  && explains(item, place));
}

bool cp_eval_is_shown(const CpEval *e, const CpDifference *d)
{
    if (e == NULL || d == NULL || cp_eval_find_replacement(e, d, 0U) != NULL) {
        return false;
    }
    if (d->kind == CP_DIFF_NET_CLASS) {
        return (bool)(has_open_settings(e)
                      && !cp_eval_has_directive(&e->items));
    }
    if (cp_eval_is_link(d->kind)) {
        return false;
    }
    const CpDifference *same = find_same(e, &e->requested, d);
    if ((is_replaced(e, d) && takes_settings(e))
        || (can_use_settings(d) && has_open_settings(e))
        || (same != NULL && cp_text_is(same->actual, d->actual))) {
        return true;
    }
    const Place place = place_of(e, d);
    for (size_t i = 0U; i < e->items.count; ++i) {
        if (shows(&e->items.items[i], &place)) {
            return true;
        }
    }
    return false;
}

bool cp_eval_removes_value(const CpEval *e, size_t link)
{
    return (bool)(e != NULL && link < e->link_count && e->links[link].replaced
                  && is_gone(e, &e->effect,
                             &e->human.items[e->links[link].difference]));
}

bool cp_eval_is_repeated(const CpEval *e, size_t link)
{
    for (size_t i = 0U; e != NULL && i < link; ++i) {
        if (cp_text_is(e->links[i].id, e->links[link].id)) {
            return true;
        }
    }
    return false;
}

/* Names of nets */

static uint64_t text_hash(const char *text)
{
    uint64_t hash = 14695981039346656037ULL;
    cp_hash_fnv1a_text(&hash, text);
    return hash;
}

/* The name of the net of a pin. 0 is a missing pin. */
static uint64_t label_of(const CpEval *e, CpEvalRevisionId id, uint64_t pin) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpEvalPin *found = cp_eval_find_pin(&e->pins[id], pin);
    return found != NULL ? found->name : 0U;
}

/* The proposal changed the name of the net of this pin. */
typedef struct {
    bool asked;
    /* The person did not change it, and the result does not have it. */
    bool lost;
    uint64_t wanted;
} NetChange;

static NetChange change_of(const CpEval *e, uint64_t pin)
{
    const uint64_t before = label_of(e, CP_REV_BASELINE, pin);
    const uint64_t wanted = label_of(e, CP_REV_PROPOSED, pin);
    const uint64_t merged = label_of(e, CP_REV_MERGED, pin);
    const bool asked = (bool)(before != 0U && wanted != 0U
                              && before != wanted);
    const NetChange change = {asked, (bool)(asked && merged != 0U
        && merged != wanted
        && label_of(e, CP_REV_CURRENT, pin) == before), wanted};
    return change;
}

/* Look at the pins of the net that is the subject in the first revision.
 * With lost, find a pin without the requested change, and else one with it. */
static bool has_net_change(const CpEval *e, CpEvalRevisionId first,
                           const CpDifference *d, bool lost)
{
    const CpSnapshot *s = snapshot_of(e, (size_t)first);
    const uint64_t result = text_hash(local_name(d->actual));
    for (size_t i = 0U; i < s->pin_count; ++i) {
        if (!cp_text_is(cp_snap_text(s, s->nets[s->pins[i].net].name),
                        d->subject)) {
            continue;
        }
        const NetChange change = change_of(e, e->pins[first].ids[i]);
        if (lost ? change.lost : change.asked && change.wanted == result) {
            return true;
        }
    }
    return false;
}

/* Requests */

typedef enum {
    /* The nets, which the comparison of the pins checks. */
    CHECK_PINS = 0,
    CHECK_NAMES = 1,
    CHECK_LIST = 2,
    /* The comparison of the classes checks them. */
    CHECK_CLASSES = 3
} CheckKind;

static CheckKind check_of(const CpDifference *d)
{
    if (d->kind == CP_DIFF_NET_CLASS) {
        return CHECK_CLASSES;
    }
    if (d->kind == CP_DIFF_NET_NAME || d->kind == CP_DIFF_NET_NAME_MOVED) {
        return CHECK_NAMES;
    }
    return cp_diff_part(d->kind) == CP_PART_CONNECTIVITY
        && d->kind != CP_DIFF_PIN_DEFINITION ? CHECK_PINS : CHECK_LIST;
}

/* The person changed a value by a setting, and the proposal changes its
 * statement. The report shows the value of the result, and the person takes the
 * statement, or the decision is still open. */
static bool is_accepted(const CpEval *e, const CpDifference *d)
{
    if (!has_same(e, &e->human, d)) {
        return false;
    }
    const Place place = place_of(e, d);
    for (size_t i = 0U; i < e->items.count && can_use_settings(d); ++i) {
        const CpMergeItem *item = &e->items.items[i];
        bool open = false;
        for (size_t k = 0U; k < e->link_count; ++k) {
            open = (bool)(open || (e->links[k].replaced
                                   && cp_text_is(e->links[k].id, item->id)));
        }
        if (item->source == CP_MERGE_PROPOSED
            && (open || item->decision == CP_MERGE_TAKE)
            && explains(item, &place)) {
            return true;
        }
    }
    return false;
}

/* True when the proposal or a decision asks for this change of the current
 * project. A direct edit asks for no other connection. */
static bool is_asked(const CpEval *e, const CpDifference *d)
{
    if (e->mode == CP_EVAL_EDIT) {
        return (bool)(cp_diff_part(d->kind) != CP_PART_CONNECTIVITY);
    }
    switch (check_of(d)) {
    case CHECK_PINS:
        return (bool)(e->pin_result.wrong == 0U);
    case CHECK_CLASSES:
        return (bool)!e->wrong_classes;
    case CHECK_NAMES:
        return (bool)(has_net_change(e, CP_REV_CURRENT, d, false)
                      || is_decided(e, d, CP_PICK_PROPOSED));
    case CHECK_LIST:
    default:
        return (bool)(has_equal(e, d) || is_accepted(e, d)
                      || is_decided(e, d, CP_PICK_PROPOSED)
                      || (has_open_settings(e)
                          && has_same(e, &e->requested, d)));
    }
}

/* A part or a sheet that the person removed cannot have a change. */
static bool is_removed(const CpEval *e, const CpDifference *d)
{
    for (size_t i = 0U; i < e->human.stored; ++i) {
        const CpDifference *item = &e->human.items[i];
        if ((item->kind == CP_DIFF_COMPONENT_MISSING
             || item->kind == CP_DIFF_SHEET_MISSING)
            && is_below(d->path, item->path)) {
            return true;
        }
    }
    return false;
}

/* True when the result does not have this change of the proposal, and neither
 * the person nor a decision is the reason. */
static bool is_missing(const CpEval *e, const CpDifference *d)
{
    switch (check_of(d)) {
    case CHECK_PINS:
    case CHECK_CLASSES:
        return false;
    case CHECK_NAMES:
        return (bool)(has_net_change(e, CP_REV_BASELINE, d, true)
                      && !is_decided(e, d, CP_PICK_CURRENT));
    case CHECK_LIST:
    default:
        return (bool)(!has_same(e, &e->effect, d) && !has_same(e, &e->human, d)
                      && !is_removed(e, d)
                      && !is_decided(e, d, CP_PICK_CURRENT));
    }
}

size_t cp_eval_omitted(const CpComparison *c)
{
    size_t stored = 0U;
    if (c == NULL) {
        return 0U;
    }
    for (size_t i = 0U; i < c->stored; ++i) {
        stored += c->items[i].level != CP_LEVEL_NOTE ? 1U : 0U;
    }
    return c->blocking + c->review - stored;
}

/* A person can accept a class of a net after a decision about a statement, which
 * can be the reason. Without one, the merge is not correct. If each pin of the
 * net came from another one, it is not clear if a side took the class away, so
 * a person can always accept that. */
static void judge_classes(CpEval *e)
{
    bool decided = false;
    for (size_t i = 0U; i < e->items.count; ++i) {
        decided = (bool)(decided || cp_eval_pick_of(&e->items.items[i])
                                        != CP_PICK_BOTH);
    }
    for (size_t i = 0U; i < e->classes.count && !decided; ++i) {
        const CpEvalClassChange *change = &e->classes.items[i];
        e->missing += change->certain && change->requested ? 1U : 0U;
        e->incidental += change->certain && !change->requested ? 1U : 0U;
    }
    e->incidental += e->classes.complete ? 0U : 1U;
}

void cp_eval_judge(CpEval *e)
{
    if (e == NULL) {
        return;
    }
    e->incidental = cp_eval_omitted(&e->effect);
    for (size_t i = 0U; i < e->effect.stored; ++i) {
        const CpDifference *d = &e->effect.items[i];
        e->asked[i] = is_asked(e, d);
        if (!e->asked[i] && d->level == CP_LEVEL_BLOCKING
            && (e->mode == CP_EVAL_EDIT || d->kind != CP_DIFF_NET_CLASS)) {
            e->incidental++;
        }
    }
    if (e->mode == CP_EVAL_EDIT) {
        /* KiCad must read the changed statement. */
        e->missing = e->items.count > 0U && e->effect.count == 0U ? 1U : 0U;
        return;
    }
    e->missing = cp_eval_omitted(&e->requested) + e->pin_result.lost;
    judge_classes(e);
    for (size_t i = 0U; i < e->requested.stored; ++i) {
        const CpDifference *d = &e->requested.items[i];
        if (d->level == CP_LEVEL_BLOCKING && is_missing(e, d)) {
            e->missing++;
        }
    }
}

bool cp_eval_is_requested(const CpEval *e, const CpDifference *item)
{
    if (e == NULL || item == NULL) {
        return false;
    }
    const size_t at = (size_t)(item - e->effect.items);
    return (bool)(at < e->effect.stored && e->asked[at]);
}
