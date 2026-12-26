#include "measure_work.h"
#include <string.h>
#include "text.h"

/* The answer of one obligation: numbers, places, the note and the edit. */

enum {
    NM_PER_MM = 1000000,
    DECIMALS = 6,
    NAME_LETTERS = 64,
    MAX_COUNT = 1000000000
};

/* ---- Numbers --------------------------------------------------------------- */

void cp_measure_examined(CpMeasure *m, size_t count)
{
    m->answer->value.examined += count;
}

void cp_measure_step(CpMeasure *m, unsigned step, bool good)
{
    m->shown |= good ? step : 0U;
    m->missed |= good ? 0U : step;
}

void cp_measure_skipped(CpMeasure *m, size_t count)
{
    m->answer->value.skipped += count;
}

void cp_measure_value(CpMeasure *m, CpMeasureRange range)
{
    CpOblMeasurement *value = &m->answer->value;
    value->has_value = true;
    value->low = range.low;
    value->high = range.high;
    value->error = range.error;
}

void cp_measure_count(CpMeasure *m, size_t count)
{
    const size_t fitted = count < (size_t)MAX_COUNT ? count : (size_t)MAX_COUNT;
    const int64_t value = (int64_t)fitted * (int64_t)CP_OBL_SCALE;
    const CpMeasureRange range = {value, value, 0};
    cp_measure_value(m, range);
}

void cp_measure_incomplete(CpMeasure *m, const char *reason)
{
    m->answer->value.incomplete = true;
    if (reason[0] != '\0') {
        cp_measure_say(m, reason);
    }
}

void cp_measure_unknown(CpMeasure *m, unsigned kinds, const char *reason)
{
    m->unknown |= kinds;
    if (!m->answer->value.incomplete) {
        cp_measure_incomplete(m, reason);
    }
}

void cp_measure_give_up(CpMeasure *m, const char *reason)
{
    m->no_value = true;
    cp_measure_incomplete(m, reason);
}

void cp_measure_absent(CpMeasure *m, const char *reason)
{
    m->answer->value.absent = true;
    cp_measure_say(m, reason);
}

void cp_measure_none_found(CpMeasure *m, const char *reason)
{
    m->answer->value.none_found = true;
    cp_measure_say(m, reason);
}

void cp_measure_outside_model(CpMeasure *m, const char *reason)
{
    m->answer->value.outside_model = true;
    cp_measure_say(m, reason);
}

void cp_measure_geom_failed(CpMeasure *m, CpGeomStatus status)
{
    if (status == CP_GEOM_FULL) {
        /* The caller tries again with more memory, and says so if it fails. */
        m->full = true;
        m->answer->value.incomplete = true;
    } else if (status == CP_GEOM_CROSSED) {
        cp_measure_incomplete(m, "An outline of the copper crosses itself.");
    } else if (status == CP_GEOM_OUT_OF_RANGE) {
        cp_measure_incomplete(m, "Copper is more than 1 m from the origin of the board.");
    } else {
        cp_measure_incomplete(m, "The copper could not be measured.");
    }
}

/* ---- The note -------------------------------------------------------------- */

/* A sentence starts after one space. */
void cp_measure_say(CpMeasure *m, const char *text)
{
    const bool sentence = (bool)(m->note.len > 0U && m->note.data[m->note.len - 1U] == '.');
    if (sentence && text[0] != ' ') {
        cp_text_char(&m->note, ' ');
    }
    cp_text_add(&m->note, text);
}

static void say_start(CpMeasure *m)
{
    cp_measure_say(m, "");
}

void cp_measure_say_count(CpMeasure *m, size_t count, const char *one)
{
    say_start(m);
    cp_text_uint(&m->note, count);
    cp_text_char(&m->note, ' ');
    cp_text_add(&m->note, one);
    if (count != 1U) {
        cp_text_char(&m->note, 's');
    }
}

static void add_mm(CpText *text, int64_t nm)
{
    static const char digits[] = "0123456789";
    uint64_t rest = nm < 0 ? (uint64_t)-nm : (uint64_t)nm;
    uint64_t unit = (uint64_t)NM_PER_MM / 10U;
    if (nm < 0) {
        cp_text_char(text, '-');
    }
    cp_text_uint(text, rest / (uint64_t)NM_PER_MM);
    rest %= (uint64_t)NM_PER_MM;
    if (rest > 0U) {
        cp_text_char(text, '.');
    }
    for (int i = 0; i < DECIMALS && rest > 0U; ++i) {
        cp_text_char(text, digits[(rest / unit) % 10U]);
        rest %= unit;
        unit = unit > 1U ? unit / 10U : 1U;
    }
}

void cp_measure_say_mm(CpMeasure *m, int64_t nm)
{
    say_start(m);
    add_mm(&m->note, nm);
    cp_text_add(&m->note, " mm");
}

void cp_measure_say_value(CpMeasure *m, int64_t value, const char *unit)
{
    say_start(m);
    add_mm(&m->note, value);
    cp_text_add(&m->note, unit);
}

/* At most 64 letters that each terminal can show. */
static void say_letters(CpMeasure *m, const char *text)
{
    for (size_t i = 0U; i < (size_t)NAME_LETTERS && text[i] != '\0'; ++i) {
        const bool shown = (bool)(text[i] >= ' ' && text[i] <= '~');
        if (shown) {
            cp_text_char(&m->note, text[i]);
        } else {
            cp_text_char(&m->note, '?');
        }
    }
}

/* A text of the board. */
static void say_data(CpMeasure *m, CpBoardText text)
{
    char buffer[NAME_LETTERS + 1];
    (void)cp_board_text_copy(m->index, text, buffer, sizeof buffer);
    say_letters(m, buffer);
}

void cp_measure_say_name(CpMeasure *m, const char *name)
{
    say_start(m);
    say_letters(m, name);
}

void cp_measure_say_text(CpMeasure *m, CpBoardText text)
{
    say_start(m);
    say_data(m, text);
}

void cp_measure_say_net(CpMeasure *m, uint32_t net)
{
    say_start(m);
    if (net >= m->index->net_count) {
        cp_text_add(&m->note, "no net");
        return;
    }
    say_data(m, m->index->nets[net].name);
}

void cp_measure_say_object(CpMeasure *m, CpBoardRef ref)
{
    static const char *const names[] = {
        "an object", "a part", "a pad", "a track", "a via", "a zone", "a shape", "a text",
        "an object"
    };
    CpBoardFacts facts;
    say_start(m);
    if (ref.kind == CP_BOARD_KIND_NONE || !cp_board_facts(m->index, ref, &facts)) {
        cp_text_add(&m->note, names[0]);
        return;
    }
    if (ref.kind == CP_BOARD_KIND_FOOTPRINT || ref.kind == CP_BOARD_KIND_PAD) {
        const uint32_t part = ref.kind == CP_BOARD_KIND_PAD ? facts.footprint : ref.index;
        say_data(m, m->index->footprints[part].reference);
        if (ref.kind == CP_BOARD_KIND_PAD) {
            cp_text_char(&m->note, '.');
            say_data(m, m->index->pads[ref.index].number);
        }
        return;
    }
    cp_text_add(&m->note, names[ref.kind]);
    if (facts.net != CP_BOARD_NONE) {
        cp_text_add(&m->note, " of ");
        cp_measure_say_net(m, facts.net);
    }
}

void cp_measure_say_layer(CpMeasure *m, CpBoardLayer layer)
{
    cp_measure_say(m, layer < (CpBoardLayer)m->index->copper_count
                   ? m->layer_names[layer] : "no layer");
}

/* ---- Places ---------------------------------------------------------------- */

/* A pad has its own UUID, but a person and an edit know the part. */
static void copy_uuid(const CpMeasure *m, CpBoardRef ref, char out[CP_OBL_UUID_CAP])
{
    CpBoardFacts facts;
    out[0] = '\0';
    if (ref.kind != CP_BOARD_KIND_NONE && cp_board_facts(m->index, ref, &facts)) {
        (void)cp_board_text_copy(m->index, facts.source->uuid, out, CP_OBL_UUID_CAP);
    }
}

/* The next free place, or NULL if there are too many. */
static CpOblPlace *next_place(CpMeasure *m)
{
    CpMeasureAnswer *answer = m->answer;
    const size_t at = answer->value.place_count;
    if (at >= (size_t)CP_MEASURE_PLACES) {
        answer->value.places_cut = true;
        return NULL;
    }
    const CpOblPlace empty = {.has_point = false};
    answer->places[at] = empty;
    answer->value.place_count++;
    return &answer->places[at];
}

static const char *place_layer(const CpMeasure *m, CpBoardLayer layer)
{
    return layer < (CpBoardLayer)m->index->copper_count ? m->layer_names[layer] : NULL;
}

void cp_measure_place(CpMeasure *m, const CpMeasurePlace *place)
{
    CpOblPlace *out = next_place(m);
    if (out == NULL) {
        return;
    }
    CpMeasurePlaceText *text = &m->answer->texts[m->answer->value.place_count - 1U];
    copy_uuid(m, place->one, text->one);
    copy_uuid(m, place->two, text->two);
    out->has_point = true;
    out->x = place->at.x;
    out->y = place->at.y;
    out->layer = place_layer(m, place->layer);
    out->uuid = text->one[0] != '\0' ? text->one : NULL;
    out->other = text->two[0] != '\0' ? text->two : NULL;
}

void cp_measure_layer_place(CpMeasure *m, CpBoardLayer layer)
{
    CpOblPlace *out = next_place(m);
    if (out != NULL) {
        out->layer = place_layer(m, layer);
    }
}
