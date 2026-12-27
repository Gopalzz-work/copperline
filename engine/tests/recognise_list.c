#include <stdio.h>
#include <string.h>
#include "recognise_list.h"

enum {
    LINES_MAX = 2048,
    PARTS_MAX = 512
};

size_t test_list_objects(const CpOblSet *set, const CpObligation *item, char *out, size_t cap)
{
    size_t used = 0U;
    out[0] = '\0';
    for (size_t i = 0U; i < item->object_count && used + 128U < cap; ++i) {
        const CpOblObject *object = cp_obl_object(set, item, i);
        char role = 'A';
        if (object->role == CP_OBL_ROLE_SUBJECT) {
            role = 'S';
        } else if (object->role == CP_OBL_ROLE_SERVES) {
            role = 'V';
        } else if (object->role == CP_OBL_ROLE_REFERENCE) {
            role = 'R';
        }
        char rank[8] = "";
        if (object->rank > 0U) {
            (void)snprintf(rank, sizeof rank, "%u", (unsigned)object->rank);
        }
        int written = snprintf(out + used, cap - used, "%s%c%s:%s", i == 0U ? "" : " ", role, rank,
                               object->name);
        used += written > 0 ? (size_t)written : 0U;
    }
    return used;
}

bool test_list_obligations(const CpOblSet *set, bool join, char out[LINES_CAP])
{
    static char objects[LINES_CAP];
    static char next[LINES_CAP];
    size_t used = 0U;
    out[0] = '\0';
    for (size_t i = 0U; i < set->count; ++i) {
        const CpObligation *item = &set->items[i];
        const CpOblRule *rule = cp_obl_rule(item->rule);
        size_t len = test_list_objects(set, item, objects, sizeof objects);
        next[0] = '\0';
        if (join && i + 1U < set->count) {
            (void)test_list_objects(set, &set->items[i + 1U], next, sizeof next);
        }
        bool same = (bool)(next[0] != '\0' && strcmp(objects, next) == 0);
        if (used + len + 128U >= (size_t)LINES_CAP) {
            return false;
        }
        int written = snprintf(out + used, (size_t)LINES_CAP - used, "%s%s%s%s",
                               rule->name, same ? " " : " | ", same ? "" : objects, same ? "" : "\n");
        used += written > 0 ? (size_t)written : 0U;
    }
    return true;
}

/* Find the start of each line. Return the number of lines. */
static size_t find_lines(const char *text, const char *lines[LINES_MAX])
{
    size_t count = 0U;
    const char *at = text;
    while (*at != '\0' && count < (size_t)LINES_MAX) {
        const char *end = strchr(at, '\n');
        lines[count] = at;
        count++;
        at = end == NULL ? at + strlen(at) : end + 1;
    }
    return count;
}

bool test_same_lines(const char *left, const char *right)
{
    static const char *a[LINES_MAX];
    static const char *b[LINES_MAX];
    static bool used[LINES_MAX];
    size_t count = find_lines(left, a);
    if (find_lines(right, b) != count || count == (size_t)LINES_MAX) {
        return false;
    }
    memset(used, 0, sizeof used);
    for (size_t i = 0U; i < count; ++i) {
        size_t len = strcspn(a[i], "\n");
        bool found = false;
        for (size_t k = 0U; k < count && !found; ++k) {
            found = (bool)(!used[k] && strcspn(b[k], "\n") == len && strncmp(a[i], b[k], len) == 0);
            used[k] = (bool)(used[k] || found);
        }
        if (!found) {
            return false;
        }
    }
    return true;
}

/* The place of the part that comes at this position in the new order. */
static size_t place(size_t at, size_t count, unsigned order)
{
    size_t half = count / 2U;
    if (order == 0U) {
        return count - 1U - at;
    }
    if (order == 1U) {
        return (at + half) % count;
    }
    return at < half ? (at * 2U) + 1U : (at - half) * 2U;
}

bool test_reorder(const char *source, unsigned order, char out[LINES_CAP])
{
    static size_t starts[PARTS_MAX + 1];
    size_t count = 0U;
    size_t used = 0U;
    size_t len = strlen(source);
    for (size_t i = 0U; i < len; ++i) {
        bool first = (bool)(i == 0U || source[i - 1U] == '\n');
        if (first && source[i] != '.' && source[i] != '=') {
            if (count == (size_t)PARTS_MAX) {
                return false;
            }
            starts[count] = i;
            count++;
        }
    }
    starts[count] = len;
    if (len + 1U > (size_t)LINES_CAP || (len > 0U && source[len - 1U] != '\n')) {
        return false;
    }
    for (size_t i = 0U; i < count; ++i) {
        size_t part = place(i, count, order);
        size_t size = starts[part + 1U] - starts[part];
        memcpy(out + used, source + starts[part], size);
        used += size;
    }
    out[used] = '\0';
    return true;
}

static bool same_text(const CpBoardIndex *index, CpBoardText text, const char *other)
{
    return (bool)(strlen(other) == text.len && strncmp(index->text + text.start, other, text.len) == 0);
}

/* True if the proven object is this object of an obligation. */
static bool is_object(const CpBoardIndex *index, const CpRecogObject *proven, const CpOblObject *object)
{
    if (proven->kind == CP_BOARD_KIND_NONE) {
        return (bool)(object->kind == CP_OBL_OBJECT_NET
                      && same_text(index, index->nets[proven->index].name, object->name));
    }
    const bool pin = (bool)(proven->kind == CP_BOARD_KIND_PAD);
    const uint32_t part = pin ? index->pads[proven->index].footprint : proven->index;
    return (bool)(object->kind == (pin ? CP_OBL_OBJECT_PIN : CP_OBL_OBJECT_PART)
                  && same_text(index, index->footprints[part].source.uuid, object->uuid)
                  && (!pin || same_text(index, index->pads[proven->index].number, object->pin)));
}

/* True if a resistor connects the two nets. */
static bool has_resistor(const CpBoardIndex *index, const char *left, const char *right)
{
    for (uint32_t i = 0U; i < index->counts.footprints; ++i) {
        const CpBoardFootprint *part = &index->footprints[i];
        bool on[2] = {false, false};
        for (uint32_t k = part->first_pad; k < part->first_pad + part->pad_count; ++k) {
            const uint32_t net = index->pads[k].net;
            on[0] = (bool)(on[0] || (net != CP_BOARD_NONE && same_text(index, index->nets[net].name, left)));
            on[1] = (bool)(on[1] || (net != CP_BOARD_NONE && same_text(index, index->nets[net].name, right)));
        }
        if (on[0] && on[1] && part->reference.len > 0U && index->text[part->reference.start] == 'R') {
            return true;
        }
    }
    return false;
}

/* The next net in the list of the outputs of this switch net. at is the place in the text. Return
 * false after the last one. */
static bool next_output(const char *outputs, const char *sw, size_t *at, char net[CP_OBL_NET_CAP])
{
    const size_t len = strlen(sw);
    if (*at == 0U) {
        const char *item = outputs;
        while (item != NULL && (strncmp(item, sw, len) != 0 || item[len] != '=')) {
            item = strchr(item, ';');
            item = item == NULL ? NULL : item + 1;
        }
        if (item == NULL) {
            return false;
        }
        *at = (size_t)(item - outputs) + len + 1U;
    }
    const size_t size = strcspn(outputs + *at, " ;");
    if (size == 0U || size >= (size_t)CP_OBL_NET_CAP) {
        return false;
    }
    memcpy(net, outputs + *at, size);
    net[size] = '\0';
    *at += size + (outputs[*at + size] == ' ' ? 1U : 0U);
    return true;
}

/* True if the subject of the obligation reads the output of the converter that the test expects: a
 * net with a resistor to it, or a pin on it. */
static bool reads_output(const CpBoardIndex *index, const CpOblSet *set, const CpObligation *item, const char *outputs)
{
    const CpOblObject *subject = cp_obl_object(set, item, 0U);
    const CpOblObject *sw = cp_obl_object(set, item, 1U);
    char net[CP_OBL_NET_CAP];
    size_t at = 0U;
    while (outputs != NULL && next_output(outputs, sw->name, &at, net)) {
        if (subject->kind == CP_OBL_OBJECT_NET) {
            if (has_resistor(index, subject->name, net)) {
                return true;
            }
            continue;
        }
        for (uint32_t pad = 0U; pad < index->counts.pads; ++pad) {
            const CpBoardPad *own = &index->pads[pad];
            if (own->net != CP_BOARD_NONE && same_text(index, index->nets[own->net].name, net)
                && same_text(index, index->footprints[own->footprint].source.uuid, subject->uuid)
                && same_text(index, own->number, subject->pin)) {
                return true;
            }
        }
    }
    return false;
}

static const char *find_unproven(const CpRecognition *result, const CpRecogMatch *match,
                                 const CpBoardIndex *index, const CpOblSet *set, const char *outputs)
{
    for (size_t i = 0U; i < match->number_count; ++i) {
        const CpObligation *item = &set->items[result->numbers[match->first_number + i] - 1U];
        for (size_t k = 0U; k < item->object_count; ++k) {
            bool found = false;
            for (size_t m = 0U; m < match->object_count && !found; ++m) {
                found = is_object(index, &result->objects[match->first_object + m], cp_obl_object(set, item, k));
            }
            if (!found) {
                return "an obligation has an object that is not proven";
            }
        }
        const bool feedback = (bool)(item->rule == CP_OBL_SWITCHING_FEEDBACK_DISTANCE
                                     || (item->rule == CP_OBL_GENERAL_PERSON_CHECK && match->kind == CP_RECOG_CONVERTER));
        if (feedback && !reads_output(index, set, item, outputs)) {
            return "the feedback net does not read the output";
        }
    }
    return NULL;
}

const char *test_find_unproven(const CpRecognition *result, const CpBoardIndex *index, const CpOblSet *set,
                               const char *outputs)
{
    const char *error = result->late > 0U ? "an object was recorded after the proof" : NULL;
    for (size_t i = 0U; i < result->match_count && error == NULL; ++i) {
        const CpRecogMatch *match = &result->matches[i];
        if (match->possible) {
            error = match->object_count > 0U ? "a possible match has proven objects" : NULL;
        } else {
            error = find_unproven(result, match, index, set, outputs);
        }
    }
    return error;
}
