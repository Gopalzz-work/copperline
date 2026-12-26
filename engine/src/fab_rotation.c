#include "fab.h"
#include "text.h"
#include <math.h>

enum {
    DEGREE = 1000000,
    /* A quarter turn is the least error that a wrong record has. */
    DIRECTION_STEP = 20,
    CENTER_NM = 50000
};

static void hash_number(uint64_t *hash, int32_t value)
{
    char digits[24];
    CpText text;
    int64_t wide = value;
    cp_text_init(&text, digits, sizeof digits);
    cp_text_add(&text, wide < 0 ? "-" : "");
    cp_text_uint(&text, (unsigned long long)(wide < 0 ? -wide : wide));
    cp_hash_fnv1a_text(hash, digits);
    cp_hash_fnv1a_text(hash, "\n");
}

static void hash_line(uint64_t *hash, const char *text)
{
    cp_hash_fnv1a_text(hash, text);
    cp_hash_fnv1a_text(hash, "\n");
}

/* The digest of the content that a person reviews. The zero position of a part
 * is a choice of the assembler. */
static bool rotation_digest(const char *assembler, CpFabRotation *record)
{
    uint64_t hash = 14695981039346656037ULL;
    hash_line(&hash, assembler);
    hash_line(&hash, record->footprint);
    hash_line(&hash, record->value);
    hash_line(&hash, record->top ? "top" : "");
    hash_line(&hash, record->bottom ? "bottom" : "");
    hash_number(&hash, record->correction);
    hash_line(&hash, record->pin);
    hash_number(&hash, record->pin_angle);
    hash_line(&hash, record->clockwise ? "clockwise" : "counterclockwise");
    hash_line(&hash, record->source);
    hash_line(&hash, record->evidence);
    return cp_hash_format(record->digest, hash);
}

static bool read_choice(const CpFabJson *json, int item, const char *key, const char *choices,
                        char out[CP_FAB_ID_CAP])
{
    if (!cp_fab_json_text(json, item, key, out, (size_t)CP_FAB_ID_CAP)) {
        return false;
    }
    size_t pos = 0U;
    while (choices[pos] != '\0') {
        size_t i = 0U;
        while (choices[pos] != '\0' && choices[pos] != ' ' && choices[pos] == out[i]) {
            pos++;
            i++;
        }
        if (out[i] == '\0' && (choices[pos] == '\0' || choices[pos] == ' ')) {
            return true;
        }
        while (choices[pos] != '\0' && choices[pos] != ' ') {
            pos++;
        }
        pos += choices[pos] == ' ' ? 1U : 0U;
    }
    char message[96];
    CpText text;
    cp_text_init(&text, message, sizeof message);
    cp_text_add(&text, key);
    cp_text_add(&text, " must be one of these: ");
    cp_text_add(&text, choices);
    return cp_fab_json_fail(json, item, message);
}

/* A record without a review is valid, but it is not used. */
static bool read_review(const CpFabJson *json, int item, CpFabRotation *record)
{
    char date[CP_FAB_DATE_CAP];
    char digest[CP_FAB_ID_CAP];
    int review = cp_json_tree_member(json->tree, item, "review");
    record->reviewed = false;
    record->reviewer[0] = '\0';
    if (review == CP_JSON_TREE_NONE) {
        return true;
    }
    if (!cp_fab_json_known(json, review, "reviewer date digest")
        || !cp_fab_json_text(json, review, "reviewer", record->reviewer, sizeof record->reviewer)
        || !cp_fab_json_text(json, review, "date", date, sizeof date)
        || !cp_fab_json_text(json, review, "digest", digest, sizeof digest)) {
        return false;
    }
    if (!cp_fab_json_date(date)) {
        return cp_fab_json_fail(json, review, "The date must be a date such as 2026-12-23.");
    }
    record->reviewed = cp_text_is(digest, record->digest);
    return true;
}

static bool read_angles(const CpFabJson *json, int item, CpFabRotation *record)
{
    CpFabNumber correction = {0, false};
    CpFabNumber pin_angle = {0, false};
    if (!cp_fab_json_number(json, item, "correction", &correction)
        || !cp_fab_json_number(json, item, "pin_angle", &pin_angle)) {
        return false;
    }
    int32_t most = 360 * (int32_t)DEGREE;
    if (!correction.given || !pin_angle.given || correction.value <= -most
        || correction.value >= most || pin_angle.value <= -most || pin_angle.value >= most) {
        return cp_fab_json_fail(json, item,
            "The record needs correction and pin_angle in degrees, between -360 and 360.");
    }
    record->correction = correction.value;
    record->pin_angle = pin_angle.value;
    return true;
}

static bool read_rotation(const CpFabJson *json, int item, const char *assembler,
                          CpFabRotation *record)
{
    char side[CP_FAB_ID_CAP];
    char turns[CP_FAB_ID_CAP];
    record->value[0] = '\0';
    if (!cp_fab_json_known(json, item,
            "footprint value side correction pin pin_angle turns source evidence review")
        || !cp_fab_json_text(json, item, "footprint", record->footprint, sizeof record->footprint)
        || (cp_json_tree_member(json->tree, item, "value") != CP_JSON_TREE_NONE
            && !cp_fab_json_text(json, item, "value", record->value, sizeof record->value))
        || !read_choice(json, item, "side", "top bottom", side)
        || !cp_fab_json_text(json, item, "pin", record->pin, sizeof record->pin)
        || !read_choice(json, item, "turns", "clockwise counterclockwise", turns)
        || !cp_fab_json_text(json, item, "source", record->source, sizeof record->source)
        || !cp_fab_json_text(json, item, "evidence", record->evidence, sizeof record->evidence)
        || !read_angles(json, item, record)) {
        return false;
    }
    record->top = cp_text_is(side, "top");
    record->bottom = (bool)!record->top;
    record->clockwise = cp_text_is(turns, "clockwise");
    return (bool)(rotation_digest(assembler, record) && read_review(json, item, record));
}

static bool same_part(const CpFabRotation *left, const CpFabRotation *right)
{
    return (bool)(left->top == right->top && cp_text_is(left->footprint, right->footprint)
                  && cp_text_is(left->value, right->value));
}

static bool new_rotation(const CpFabWork *work, const CpFabRotation *record)
{
    for (size_t i = 0U; i < work->rotation_count; ++i) {
        if (same_part(&work->rotations[i], record)) {
            return false;
        }
    }
    return true;
}

bool cp_fab_load_rotations(CpFabWork *work, const char *path, CpError *error)
{
    CpFabJson json = {&work->tree, "Rotation records", error};
    size_t len = 0U;
    work->rotation_count = 0U;
    work->has_rotations = (bool)(path != NULL);
    if (path == NULL) {
        return true;
    }
    if (!cp_fab_read_input(work, path, &len, error)
        || !cp_fab_json_open(&json, &work->tree, work->text, len, "copperline.rotation-records.v1")
        || !cp_fab_json_known(&json, 0, "schema assembler records")) {
        return false;
    }
    int list = cp_fab_json_list(&json, 0, "records");
    if (list == CP_JSON_TREE_NONE
        || !cp_fab_json_text(&json, 0, "assembler", work->assembler, sizeof work->assembler)) {
        return false;
    }
    int item = cp_json_tree_node(&work->tree, list)->first;
    while (item != CP_JSON_TREE_NONE) {
        if (work->rotation_count >= (size_t)CP_FAB_MAX_ROTATIONS) {
            return cp_fab_json_fail(&json, item, "The document has too many records.");
        }
        CpFabRotation *record = &work->rotations[work->rotation_count];
        if (!read_rotation(&json, item, work->assembler, record)) {
            return false;
        }
        if (!new_rotation(work, record)) {
            return cp_fab_json_fail(&json, item, "Two records have the same footprint, value and side.");
        }
        work->rotation_count++;
        item = cp_json_tree_node(&work->tree, item)->next;
    }
    return true;
}

const CpFabRotation *cp_fab_rotation_find(const CpFabWork *work, const CpFabPlaced *placed)
{
    const char *footprint = &work->store.names[placed->footprint];
    const char *value = &work->store.names[placed->value];
    const CpFabRotation *found = NULL;
    for (size_t i = 0U; i < work->rotation_count; ++i) {
        const CpFabRotation *record = &work->rotations[i];
        if (record->bottom != placed->bottom || !cp_text_is(record->footprint, footprint)) {
            continue;
        }
        if (record->value[0] != '\0' && cp_text_is(record->value, value)) {
            return record;
        }
        found = record->value[0] == '\0' ? record : found;
    }
    return found;
}

int32_t cp_fab_correction(const CpFabWork *work, const CpFabPlaced *placed)
{
    const CpFabRotation *record = cp_fab_rotation_find(work, placed);
    return record != NULL && record->reviewed ? record->correction : 0;
}

/* The pad of the pin in the Gerber file of the side of the part. Two pads with
 * this number at different places give no direction. */
static bool find_pin(CpFabWork *work, const CpFabPlaced *placed, const char *pin,
                     CpGerberPoint *at)
{
    if (!work->copper_ready) {
        return false;
    }
    const CpFabLayer *layer = &work->layers[placed->bottom ? work->layer_count - 1U : 0U];
    size_t found = 0U;
    if (!cp_gerber_step(&work->grid, layer->end - layer->first)) {
        return false;
    }
    for (size_t i = layer->first; i < layer->end; ++i) {
        const CpGerberObject *object = &work->store.objects[i];
        if (object->kind == CP_GERBER_FLASH && object->part == placed->reference
            && cp_text_is(&work->store.names[object->pin], pin)) {
            bool same = (bool)(at->x == object->a.x && at->y == object->a.y);
            found += found == 0U || !same ? 1U : 0U;
            *at = object->a;
        }
    }
    return (bool)(found == 1U);
}

typedef enum { FITS, WRONG, UNKNOWN } Direction;

/* Compare the pin of the board with the pin of the model of the assembler. */
static Direction pin_direction(CpFabWork *work, const CpFabPlaced *placed,
                               const CpFabRotation *record)
{
    CpGerberPoint pin = {0, 0};
    if (!find_pin(work, placed, record->pin, &pin)) {
        return UNKNOWN;
    }
    double x = (double)pin.x - (double)placed->at.x;
    double y = (double)pin.y - (double)placed->at.y;
    if (hypot(x, y) < (double)CENTER_NM) {
        return UNKNOWN;
    }
    double turn = (double)placed->angle / (double)DEGREE;
    double expected = (double)record->pin_angle / (double)DEGREE
        + (record->clockwise ? -turn : turn);
    double difference = fmod(atan2(y, x) * 180.0 / 3.14159265358979323846 - expected, 360.0);
    difference = difference < 0.0 ? difference + 360.0 : difference;
    return difference <= (double)DIRECTION_STEP || difference >= 360.0 - (double)DIRECTION_STEP
        ? FITS : WRONG;
}

static bool same_kind(const CpFabPlaced *left, const CpFabPlaced *right)
{
    return (bool)(left->footprint == right->footprint && left->bottom == right->bottom
                  && left->record == right->record);
}

/* List a footprint without a usable record one time, with its parts. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void skip_kind(CpFabWork *work, size_t index, CpFabCode code)
{
    const CpFabPlaced *placed = &work->placed[index];
    size_t more = 0U;
    CpFabFinding finding;
    CpText text;
    for (size_t i = 0U; i < index; ++i) {
        if (same_kind(&work->placed[i], placed)) {
            return;
        }
    }
    cp_fab_finding_init(&finding, CP_FAB_ROTATION, code);
    cp_text_init(&text, finding.object, sizeof finding.object);
    cp_text_add(&text, &work->store.names[placed->footprint]);
    cp_text_add(&text, placed->bottom ? " on the bottom" : " on the top");
    cp_text_init(&text, finding.other, sizeof finding.other);
    for (size_t i = index; i < work->placed_count; ++i) {
        if (!same_kind(&work->placed[i], placed)) {
            continue;
        }
        if (text.len + 40U < sizeof finding.other) {
            cp_text_add(&text, i == index ? "" : ", ");
            cp_text_add(&text, &work->store.names[work->placed[i].reference]);
        } else {
            more++;
        }
    }
    if (more > 0U) {
        cp_text_add(&text, " and ");
        cp_text_uint(&text, more);
        cp_text_add(&text, " more");
    }
    cp_fab_skip(&work->results, &finding);
}

static void check_part(CpFabWork *work, size_t index)
{
    const CpFabPlaced *placed = &work->placed[index];
    const CpFabRotation *record = cp_fab_rotation_find(work, placed);
    if (record == NULL || !record->reviewed) {
        skip_kind(work, index, record == NULL ? CP_FAB_UNKNOWN_ROTATION : CP_FAB_NO_REVIEW);
        return;
    }
    Direction direction = pin_direction(work, placed, record);
    if (direction == FITS) {
        return;
    }
    CpFabFinding finding;
    cp_fab_finding_init(&finding, CP_FAB_ROTATION,
                        direction == WRONG ? CP_FAB_PIN_1 : CP_FAB_NO_DIRECTION);
    cp_fab_text(finding.object, &work->store.names[placed->reference]);
    cp_fab_text(finding.other, record->footprint);
    if (direction == WRONG) {
        cp_fab_place(&finding, placed->at);
        cp_fab_fail(&work->results, &finding);
    } else {
        cp_fab_skip(&work->results, &finding);
    }
}

void cp_fab_check_rotation(CpFabWork *work)
{
    if (!work->placed_ready) {
        cp_fab_block(&work->results, CP_FAB_ROTATION, CP_FAB_BLOCKED_BY_FILE, "placement");
        return;
    }
    cp_fab_count(work, CP_FAB_ROTATION, work->placed_count);
    for (size_t i = 0U; i < work->placed_count; ++i) {
        const CpFabRotation *record = cp_fab_rotation_find(work, &work->placed[i]);
        work->placed[i].record = record == NULL ? UINT32_MAX : (uint32_t)(record - work->rotations);
    }
    for (size_t i = 0U; i < work->placed_count; ++i) {
        check_part(work, i);
    }
}
