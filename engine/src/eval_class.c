#include "eval.h"
#include "text.h"

/* The directives that give a net a class. A sheet does not show the net of a
 * directive. So one decision about a directive explains the class of one net,
 * and only if the directive has this class. */

static size_t length_of(const char *text)
{
    size_t length = 0U;
    while (text[length] != '\0') {
        length++;
    }
    return length;
}

/* The place after the first occurrence, or NULL. */
static const char *after(const char *text, const char *part) // NOLINT(bugprone-easily-swappable-parameters)
{
    const size_t length = length_of(part);
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        size_t k = 0U;
        while (k < length && text[i + k] == part[k]) {
            k++;
        }
        if (k == length) {
            return &text[i + k];
        }
    }
    return NULL;
}

/* True when the list, for example "HV,Default", has the name that ends with a
 * quotation mark. */
static bool lists_class(const char *list, const char *name) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t start = 0U;
    for (size_t i = 0U; name[0] != '"'; ++i) {
        if (list[i] != ',' && list[i] != '\0') {
            continue;
        }
        size_t k = 0U;
        while (start + k < i && name[k] == list[start + k]) {
            k++;
        }
        if (start + k == i && name[k] == '"') {
            return true;
        }
        if (list[i] == '\0') {
            return false;
        }
        start = i + 1U;
    }
    return false;
}

/* The class in the text of a field, or of a complete directive. A text that is
 * cut before the class has none. */
static bool has_class(const CpMergeItem *item, const char *text, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *list)
{
    const char *name = after(text, item->attribute[0] == '\0'
        ? "(property \"Netclass\" \"" : "\"");
    return (bool)(name != NULL && lists_class(list, name));
}

/* Each label can have the field of a directive. */
static bool is_directive(const CpMergeItem *item)
{
    return (bool)(cp_text_is(item->attribute, "Netclass")
                  || (item->attribute[0] == '\0'
                      && item->class_of == CP_MERGE_WIRING));
}

static bool is_about_class(const CpMergeItem *item, const CpDifference *d)
{
    return (bool)(is_directive(item)
        && (has_class(item, item->baseline, d->expected)
            || has_class(item, item->current, d->expected)
            || has_class(item, item->current, d->actual)
            || has_class(item, item->proposed, d->actual)));
}

bool cp_eval_has_directive(const CpMergeList *items, const CpDifference *d,
                           CpEvalPick pick)
{
    for (size_t i = 0U; items != NULL && d != NULL && i < items->count; ++i) {
        if (cp_eval_pick_of(&items->items[i]) != pick
            && is_about_class(&items->items[i], d)) {
            return true;
        }
    }
    return false;
}

bool cp_eval_use_directive(CpEval *e, const CpDifference *d)
{
    if (e == NULL || d == NULL || d->kind != CP_DIFF_NET_CLASS) {
        return false;
    }
    for (size_t i = 0U; i < e->items.count; ++i) {
        const CpMergeItem *item = &e->items.items[i];
        if (!e->used_items[i] && cp_eval_pick_of(item) == CP_PICK_CURRENT
            && is_about_class(item, d)) {
            e->used_items[i] = true;
            return true;
        }
    }
    return false;
}
