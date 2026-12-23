#include "measure_text.h"
#include "measure_box.h"

static bool is_copper(const CpBoardIndex *index, CpBoardLayer layer)
{
    return (bool)(layer < (CpBoardLayer)index->copper_count);
}

bool cp_measure_has_copper(const CpBoardIndex *index, const CpBoardOther *other)
{
    return (bool)(is_copper(index, other->layer) && !cp_board_text_is(index, other->type, "point")
                  && !cp_board_text_is(index, other->type, "generated"));
}

/* A letter is not wider than 1.5 times its size, and a variable stands for a longer text. */
CpBoardBox cp_measure_text_box(const CpBoardIndex *index, const CpBoardLabel *label)
{
    enum { VARIABLE = 40, LETTER = 3, LETTER_PARTS = 2 };
    const char *letters = &index->text[label->text.start];
    int64_t count = 1;
    for (uint32_t i = 0U; i < label->text.len; ++i) {
        count += letters[i] == '$' ? (int64_t)VARIABLE : 1;
    }
    const int64_t size = label->size.x > label->size.y ? label->size.x : label->size.y;
    const CpBoardBox place = {label->position, label->position};
    return cp_measure_larger_box(place, count * size * (int64_t)LETTER / (int64_t)LETTER_PARTS
                                            + label->thickness);
}

static void add_label(const CpBoardIndex *index, const CpBoardLabel *label, CpBoardBox *box)
{
    if (label->hidden || !is_copper(index, label->layer)) {
        return;
    }
    const CpBoardBox more = cp_measure_text_box(index, label);
    box->min.x = more.min.x < box->min.x ? more.min.x : box->min.x;
    box->min.y = more.min.y < box->min.y ? more.min.y : box->min.y;
    box->max.x = more.max.x > box->max.x ? more.max.x : box->max.x;
    box->max.y = more.max.y > box->max.y ? more.max.y : box->max.y;
}

void cp_measure_text_area(const CpBoardIndex *index, CpBoardRef ref, CpBoardBox *box)
{
    static const CpBoardBox all = {{INT32_MIN, INT32_MIN}, {INT32_MAX, INT32_MAX}};
    if (ref.kind == CP_BOARD_KIND_LABEL) {
        add_label(index, &index->labels[ref.index], box);
    } else if (ref.kind == CP_BOARD_KIND_FOOTPRINT) {
        const CpBoardFootprint *part = &index->footprints[ref.index];
        for (uint32_t i = 0U; i < part->label_count; ++i) {
            add_label(index, &index->labels[part->first_label + i], box);
        }
    } else if (ref.kind == CP_BOARD_KIND_OTHER
               && cp_measure_has_copper(index, &index->others[ref.index])) {
        *box = all;
    } else {
        /* The other objects have their outline in the index. */
    }
}
