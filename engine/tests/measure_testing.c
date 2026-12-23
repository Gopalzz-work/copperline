#include "measure_testing.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../src/board.h"
#include "../src/measure_work.h"
#include "board_index_helpers.h"

enum {
    TEXT_CAP = 4194304,
    LINES_MAX = 64,
    MEASURED_MAX = CP_OBL_MAX_OBLIGATIONS
};

static CpMeasure measure;
static CpOblSet set;
static CpBoardWorkspace board;
static bool is_open = false;
static CpBoardIndex board_index;
static CpBoardInfo info;
static CpError error;
static CpOblResult result;
static char text[TEXT_CAP];
static size_t text_len = 0U;
static bool text_full = false;
static char work_path[CP_PATH_CAP];
static int failures = 0;
static uint64_t revision = 1U;
static bool fills_old = false;
static int32_t groove = 0;
static unsigned track_number = 0U; /* The same object gets the same name in the next revision. */
static unsigned plane_number = 0U;
static CpMeasureHeights via_heights = CP_MEASURE_HEIGHTS_COUNT;
static double board_time = 0.0;
static bool compared = false; /* Since the last change of the board or the set. */
static CpOblMeasurement before[MEASURED_MAX];
static char notes[MEASURED_MAX][CP_MEASURE_NOTE_CAP];
static char fixes[MEASURED_MAX][CP_MEASURE_FIX_CAP];

void mt_check(bool ok, const char *file, int line, const char *label)
{
    if (!ok) {
        failures++;
        printf("FAIL %s:%d %s\n", file, line, label);
    }
}

int mt_failures(void)
{
    return failures;
}

void mt_start(const char *path)
{
    (void)snprintf(work_path, sizeof work_path, "%s", path);
    cp_measure_init(&measure);
    cp_obl_init(&set);
}

/* ---- Names -------------------------------------------------------------------- */

void mt_uuid(const char *name, size_t len, char out[CP_OBL_UUID_CAP])
{
    static const char digits[] = "0123456789abcdef";
    size_t at = 0U;
    for (size_t i = 0U; i < 16U; ++i) {
        const unsigned char letter = i < len ? (unsigned char)name[i] : 0U;
        if (i == 4U || i == 6U || i == 8U || i == 10U) {
            out[at] = '-';
            at++;
        }
        out[at] = digits[letter / 16U];
        out[at + 1U] = digits[letter % 16U];
        at += 2U;
    }
    out[at] = '\0';
}

/* Give each "(uuid C1)" of the text the UUID of this name. */
static size_t expand_names(char *out, size_t cap)
{
    static const char start[] = "(uuid ";
    size_t len = 0U;
    size_t at = 0U;
    while (at < text_len && len + (size_t)CP_OBL_UUID_CAP < cap) {
        if (strncmp(text + at, start, sizeof start - 1U) != 0) {
            out[len] = text[at];
            len++;
            at++;
            continue;
        }
        char uuid[CP_OBL_UUID_CAP];
        at += sizeof start - 1U;
        const size_t name = strcspn(text + at, ")");
        CHECK(name <= 16U, "a name has at most 16 letters");
        mt_uuid(text + at, name, uuid);
        len += (size_t)snprintf(out + len, cap - len, "%s\"%s\"", start, uuid);
        at += name;
    }
    CHECK(at == text_len, "the board fits");
    return len;
}

/* ---- The text of the board --------------------------------------------------- */

void mt_add(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    const int written = text_full ? -1
        : vsnprintf(text + text_len, sizeof text - text_len, format, args);
    va_end(args);
    if (written < 0 || (size_t)written >= sizeof text - text_len) {
        text_full = true;
        return;
    }
    text_len += (size_t)written;
}

void mt_again_empty(void)
{
    track_number = 0U;
    plane_number = 0U;
    text_len = 0U;
    text_full = false;
}

void mt_again_without_edge(void)
{
    mt_again_empty();
    mt_add("(kicad_pcb (version 20260206) (generator \"pcbnew\") (generator_version \"10.0\")\n"
           "(general (thickness 1.6))\n"
           "(layers (0 \"F.Cu\" signal) (4 \"In1.Cu\" signal) (6 \"In2.Cu\" signal)\n"
           "(2 \"B.Cu\" signal) (1 \"F.Mask\" user) (3 \"B.Mask\" user)\n"
           "(5 \"F.SilkS\" user) (7 \"B.SilkS\" user)\n"
           "(25 \"Edge.Cuts\" user) (31 \"F.CrtYd\" user) (29 \"B.CrtYd\" user)\n"
           "(35 \"F.Fab\" user) (33 \"B.Fab\" user))\n");
    mt_add("(setup (stackup\n"
           "(layer \"F.Mask\" (type \"Top Solder Mask\") (thickness 0.01))\n"
           "(layer \"F.Cu\" (type \"copper\") (thickness 0.035))\n"
           "(layer \"dielectric 1\" (type \"prepreg\") (thickness 0.2) (material \"FR4\")\n"
           " (epsilon_r 4.4) (loss_tangent 0.02))\n"
           "(layer \"In1.Cu\" (type \"copper\") (thickness 0.0175))\n"
           "(layer \"dielectric 2\" (type \"core\") (thickness 1.065) (material \"FR4\")\n"
           " (epsilon_r 4.6) (loss_tangent 0.02))\n"
           "(layer \"In2.Cu\" (type \"copper\") (thickness 0.0175))\n");
    mt_add("(layer \"dielectric 3\" (type \"prepreg\") (thickness 0.2) (material \"FR4\")\n"
           " (epsilon_r 4.4) (loss_tangent 0.02))\n"
           "(layer \"B.Cu\" (type \"copper\") (thickness 0.035))\n"
           "(layer \"B.Mask\" (type \"Bottom Solder Mask\") (thickness 0.01))))\n");
}

void mt_again(void)
{
    mt_again_without_edge();
    mt_add("(gr_rect (start 0 0) (end 100 80) (stroke (width 0.1) (type solid)) (fill no)\n"
           " (layer \"Edge.Cuts\") (uuid edge))\n");
}

void mt_board(void)
{
    cp_measure_init(&measure);
    cp_obl_init(&set);
    fills_old = false;
    groove = 0;
    via_heights = CP_MEASURE_HEIGHTS_COUNT;
    mt_again();
}

static double mm(int64_t nm)
{
    return (double)nm / (double)MM;
}

void mt_two_pads(const char *name, const char *value, CpBoardPoint at, int angle,
                 const char *net_one, const char *net_two)
{
    static const char *const sides[] = {"-0.8", "0.8"};
    const char *const nets[] = {net_one, net_two};
    mt_add("(footprint \"T:P2\" (layer \"F.Cu\") (uuid %s) (at %.6f %.6f %d)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(property \"Value\" \"%s\" (at 0 0) (layer \"F.Fab\"))\n"
           "(fp_rect (start -1.5 -0.75) (end 1.5 0.75) (stroke (width 0.05) (type solid))\n"
           " (fill no) (layer \"F.CrtYd\") (uuid %s_yard))\n",
           name, mm(at.x), mm(at.y), angle, name, value, name);
    for (int i = 0; i < 2; ++i) {
        mt_add("(pad \"%d\" smd rect (at %s 0 %d) (size 0.8 0.9) (layers \"F.Cu\" \"F.Mask\")\n"
               " (net \"%s\") (uuid %s_%d))\n", i + 1, sides[i], angle, nets[i], name, i + 1);
    }
    mt_add(")\n");
}

void mt_via(const char *name, CpBoardPoint at, const char *net)
{
    mt_add("(via (at %.6f %.6f) (size 0.6) (drill 0.3) (layers \"F.Cu\" \"B.Cu\") (net \"%s\")"
           " (uuid %s))\n", mm(at.x), mm(at.y), net, name);
}

void mt_track(const char *layer, CpBoardPoint from, CpBoardPoint to, int32_t width,
              const char *net)
{
    track_number++;
    mt_add("(segment (start %.6f %.6f) (end %.6f %.6f) (width %.6f) (layer \"%s\")"
           " (net \"%s\") (uuid track%u))\n",
           mm(from.x), mm(from.y), mm(to.x), mm(to.y), mm(width), layer, net, track_number);
}

/* ---- A plane with holes ------------------------------------------------------- */

typedef struct {
    int32_t at[LINES_MAX];
    size_t count;
} Lines;

/* Put a value into the list, in order and one time. */
static void add_line(Lines *lines, int32_t value)
{
    size_t place = 0U;
    while (place < lines->count && lines->at[place] < value) {
        place++;
    }
    if (lines->count >= (size_t)LINES_MAX || (place < lines->count && lines->at[place] == value)) {
        return;
    }
    for (size_t i = lines->count; i > place; --i) {
        lines->at[i] = lines->at[i - 1U];
    }
    lines->at[place] = value;
    lines->count++;
}

static bool in_hole(const CpBoardBox *holes, size_t count, CpBoardPoint at)
{
    for (size_t i = 0U; i < count; ++i) {
        if (at.x >= holes[i].min.x && at.x < holes[i].max.x && at.y >= holes[i].min.y
            && at.y < holes[i].max.y) {
            return true;
        }
    }
    return false;
}

static void add_cell(const char *layer, CpBoardBox cell)
{
    mt_add("(filled_polygon (layer \"%s\") (pts (xy %.6f %.6f) (xy %.6f %.6f)"
           " (xy %.6f %.6f) (xy %.6f %.6f)))\n", layer,
           mm(cell.min.x), mm(cell.min.y), mm(cell.max.x), mm(cell.min.y),
           mm(cell.max.x), mm(cell.max.y), mm(cell.min.x), mm(cell.max.y));
}

/* The fill is a set of rectangles that touch. In each strip between two lines, a
 * rectangle goes on until the next hole. */
static void add_cells(const char *layer, const Lines lines[2], const CpBoardBox *holes,
                      size_t hole_count)
{
    for (size_t y = 0U; y + 1U < lines[1].count; ++y) {
        size_t start = 0U;
        for (size_t x = 0U; x + 1U < lines[0].count; ++x) {
            const CpBoardPoint at = {lines[0].at[x], lines[1].at[y]};
            const bool hole = in_hole(holes, hole_count, at);
            const bool last = (bool)(x + 2U == lines[0].count);
            const size_t end = hole ? x : x + 1U;
            if ((hole || last) && end > start) {
                const CpBoardBox cell = {
                    {lines[0].at[start], at.y}, {lines[0].at[end], lines[1].at[y + 1U]}};
                add_cell(layer, cell);
            }
            start = hole ? x + 1U : start;
        }
    }
}

void mt_plane(const char *net, const char *layer, CpBoardBox box, const CpBoardBox *holes,
              size_t hole_count)
{
    Lines lines[2] = {{{0}, 0U}, {{0}, 0U}};
    plane_number++;
    mt_add("(zone (net \"%s\") (layer \"%s\") (uuid plane%u) (hatch edge 0.5)\n"
           "(connect_pads (clearance 0.2)) (min_thickness 0.2) (fill yes (thermal_gap 0.3)\n"
           " (thermal_bridge_width 0.3))\n(polygon (pts (xy %.6f %.6f) (xy %.6f %.6f)"
           " (xy %.6f %.6f) (xy %.6f %.6f)))\n", net, layer, plane_number,
           mm(box.min.x), mm(box.min.y), mm(box.max.x), mm(box.min.y),
           mm(box.max.x), mm(box.max.y), mm(box.min.x), mm(box.max.y));
    add_line(&lines[0], box.min.x);
    add_line(&lines[0], box.max.x);
    add_line(&lines[1], box.min.y);
    add_line(&lines[1], box.max.y);
    for (size_t i = 0U; i < hole_count; ++i) {
        add_line(&lines[0], holes[i].min.x);
        add_line(&lines[0], holes[i].max.x);
        add_line(&lines[1], holes[i].min.y);
        add_line(&lines[1], holes[i].max.y);
    }
    add_cells(layer, lines, holes, hole_count);
    mt_add(")\n");
}

/* ---- The measurement ----------------------------------------------------------- */

void mt_fills_old(bool old)
{
    fills_old = old;
}

void mt_groove(int32_t width)
{
    groove = width;
}

void mt_heights(CpMeasureHeights heights)
{
    via_heights = heights;
}

/* The processor time, so that the other work of a test machine does not change the result. */
static double seconds_since(clock_t start)
{
    return (double)(clock() - start) / (double)CLOCKS_PER_SEC;
}

bool mt_open(void)
{
    static char expanded[2 * TEXT_CAP];
    if (is_open) {
        cp_board_workspace_release(&board);
        is_open = false;
    }
    mt_add(")\n");
    if (text_full || !file_write(work_path, expanded, expand_names(expanded, sizeof expanded))
        || !cp_board_workspace_open_indexed(&board, work_path, 0U, &error)) {
        CHECK(false, "write and open the board");
        return false;
    }
    is_open = true;
    compared = false;
    revision++;
    const CpMeasureRevision now = {cp_obl_board_hash(revision, 1U), fills_old, groove,
                                   via_heights};
    bool good = (bool)(cp_board_read(board.data, board.len, NULL, &info, &error)
                       && cp_board_index_build(&board_index, &board, &error));
    const clock_t start = clock();
    good = (bool)(good && cp_measure_board(&measure, &board_index, &now, &error));
    board_time = seconds_since(start);
    if (!good) {
        printf("The board is refused: %s %s\n", error.reason, error.message);
        CHECK(false, "read the board");
        return false;
    }
    return true;
}

/* ---- Obligations ----------------------------------------------------------------- */

/* The names of the objects of one draft. */
static char names[CP_OBL_OBJECTS_EACH][64];

static CpOblRole role_of(char letter)
{
    const CpOblRole rest = letter == 'A' ? CP_OBL_ROLE_AWAY_FROM : CP_OBL_ROLE_SUBJECT;
    const CpOblRole third = letter == 'R' ? CP_OBL_ROLE_REFERENCE : rest;
    return letter == 'V' ? CP_OBL_ROLE_SERVES : third;
}

static CpOblObjectKind kind_of(const char *name)
{
    switch (name[0]) {
    case '=':
        return CP_OBL_OBJECT_NET;
    case '-':
        return CP_OBL_OBJECT_TRACK;
    case '@':
        return CP_OBL_OBJECT_VIA;
    case '#':
        return CP_OBL_OBJECT_ZONE;
    default:
        return strchr(name, '.') != NULL ? CP_OBL_OBJECT_PIN : CP_OBL_OBJECT_PART;
    }
}

/* Read one word such as "S2:C1.1". */
static CpOblObject read_object(const char *word, size_t len, char name[64])
{
    CpOblObject object;
    memset(&object, 0, sizeof object);
    size_t at = 1U;
    object.role = role_of(word[0]);
    while (at < len && word[at] != ':') {
        object.rank = (uint16_t)(object.rank * 10U + (uint16_t)(word[at] - '0'));
        at++;
    }
    (void)snprintf(name, 64U, "%.*s", (int)(len - at - 1U), word + at + 1U);
    object.kind = kind_of(name);
    object.identity = 1U;
    object.name = object.kind == CP_OBL_OBJECT_NET ? name + 1 : name;
    if (object.kind == CP_OBL_OBJECT_PIN) {
        const size_t dot = (size_t)(strchr(name, '.') - name);
        mt_uuid(name, dot, object.uuid);
        (void)snprintf(object.pin, sizeof object.pin, "%s", name + dot + 1U);
    } else if (object.kind != CP_OBL_OBJECT_NET) {
        const char *own = object.kind == CP_OBL_OBJECT_PART ? name : name + 1;
        mt_uuid(own, strlen(own), object.uuid);
    }
    return object;
}

static size_t read_objects(const char *list, CpOblObject *objects)
{
    size_t count = 0U;
    const char *at = list;
    while (*at != '\0' && count < (size_t)CP_OBL_OBJECTS_EACH) {
        const size_t len = strcspn(at, " ");
        if (len > 0U) {
            objects[count] = read_object(at, len, names[count]);
            count++;
        }
        at += len;
        at += *at == ' ' ? 1 : 0;
    }
    return count;
}

uint32_t mt_obligation(CpOblRuleId rule, const char *objects, int64_t min, int64_t max)
{
    static CpOblObject list[CP_OBL_OBJECTS_EACH];
    CpOblStated limit;
    CpOblDraft draft;
    uint32_t number = 0U;
    memset(&limit, 0, sizeof limit);
    memset(&draft, 0, sizeof draft);
    limit.source = CP_OBL_SOURCE_DATASHEET;
    limit.limit.has_min = (bool)(min >= 0);
    limit.limit.has_max = (bool)(max >= 0);
    limit.limit.min = min >= 0 ? min : 0;
    limit.limit.max = max >= 0 ? max : 0;
    (void)snprintf(limit.evidence, sizeof limit.evidence, "Test data sheet, page 1");
    draft.rule = rule;
    draft.origin = CP_OBL_ORIGIN_AGENT;
    draft.statement = "A test";
    draft.match = "A test";
    draft.objects = list;
    draft.object_count = read_objects(objects, list);
    draft.limits = &limit;
    draft.limit_count = min >= 0 || max >= 0 ? 1U : 0U;
    compared = false;
    if (!cp_obl_add(&set, &draft, &number, &error)) {
        printf("The obligation is refused: %s %s\n", error.reason, error.message);
        CHECK(false, objects);
    }
    return number;
}

void mt_input(uint32_t number, CpOblInputKind kind, int64_t value)
{
    CpOblInput input;
    memset(&input, 0, sizeof input);
    input.kind = kind;
    input.source = CP_OBL_SOURCE_DATASHEET;
    input.value = value;
    (void)snprintf(input.op_case, sizeof input.op_case, "Full load");
    (void)snprintf(input.evidence, sizeof input.evidence, "Test data sheet, page 2");
    compared = false;
    CHECK(cp_obl_state_input(&set, number, &input, &error), "give an input");
}

/* ---- Results ----------------------------------------------------------------------- */

const CpMeasureAnswer *mt_answer(uint32_t number)
{
    static const CpMeasureAnswer nothing; /* A test goes on after a failure. */
    const size_t place = cp_obl_find(&set, number);
    const CpMeasureAnswer *answer = place < set.count
        ? cp_measure_obligation(&measure, &set, &set.items[place]) : NULL;
    CHECK(answer != NULL, "an answer");
    return answer != NULL ? answer : &nothing;
}

static bool same_value(const CpOblMeasurement *one, const CpOblMeasurement *two)
{
    return (bool)(one->ran == two->ran && one->examined == two->examined
                  && one->skipped == two->skipped && one->absent == two->absent
                  && one->incomplete == two->incomplete && one->none_found == two->none_found
                  && one->outside_model == two->outside_model && one->estimate == two->estimate
                  && one->object_missing == two->object_missing
                  && one->has_value == two->has_value && one->low == two->low
                  && one->high == two->high && one->error == two->error
                  && one->place_count == two->place_count
                  && one->has_predicted == two->has_predicted
                  && one->predicted == two->predicted);
}

static void judge_item(size_t place)
{
    cp_measure_judge(&measure, &set, &set.items[place], NULL, &result);
}

static const char *fix_of(const CpOblResult *judged)
{
    return judged->measured.fix != NULL ? judged->measured.fix : "";
}

/* The memory of the earlier boards must have no effect on a result. */
static void compare_with_new(void)
{
    const size_t count = set.count < (size_t)MEASURED_MAX ? set.count : (size_t)MEASURED_MAX;
    const CpMeasureRevision now = measure.revision;
    for (size_t i = 0U; i < count; ++i) {
        judge_item(i);
        before[i] = result.measured;
        (void)snprintf(notes[i], sizeof notes[i], "%s", measure.answers[i].note);
        (void)snprintf(fixes[i], sizeof fixes[i], "%s", fix_of(&result));
    }
    cp_measure_init(&measure);
    (void)cp_measure_board(&measure, &board_index, &now, &error);
    for (size_t i = count; i > 0U; --i) {
        judge_item(i - 1U);
        CHECK(same_value(&before[i - 1U], &result.measured)
              && strcmp(notes[i - 1U], measure.answers[i - 1U].note) == 0
              && strcmp(fixes[i - 1U], fix_of(&result)) == 0,
              "a new measurement gives the same result");
    }
    compared = true;
}

double mt_time_all(void)
{
    const clock_t start = clock();
    for (size_t i = 0U; i < set.count; ++i) {
        judge_item(i);
    }
    return board_time + seconds_since(start);
}

const CpOblResult *mt_judge(uint32_t number)
{
    const size_t place = cp_obl_find(&set, number);
    if (!compared) {
        compare_with_new();
    }
    if (place < set.count) {
        judge_item(place);
    }
    return &result;
}

static void print_result(const CpOblResult *judged, const char *note)
{
    printf("     state %s, reason %s, examined %u, skipped %u, value %.6f to %.6f, error %.6f\n",
           cp_obl_state_name(judged->state), cp_obl_reason_name(judged->reason),
           (unsigned)judged->measured.examined, (unsigned)judged->measured.skipped,
           (double)judged->measured.low / (double)CP_OBL_SCALE,
           (double)judged->measured.high / (double)CP_OBL_SCALE,
           (double)judged->measured.error / (double)CP_OBL_SCALE);
    printf("     note: %s\n     fix: %s\n", note, fix_of(judged));
}

void mt_expect_at(uint32_t number, CpOblState state, int64_t value, int64_t tolerance, int line)
{
    const CpOblResult *judged = mt_judge(number);
    const int64_t low = judged->measured.low - value;
    const bool ok = (bool)(judged->state == state && judged->measured.has_value
                           && low >= -tolerance && low <= tolerance);
    mt_check(ok, "measure test", line, "the state and the value");
    if (!ok) {
        print_result(judged, mt_answer(number)->note);
    }
}

void mt_expect_reason_at(uint32_t number, CpOblState state, CpOblReason reason, int line)
{
    const CpOblResult *judged = mt_judge(number);
    const bool ok = (bool)(judged->state == state && judged->reason == reason);
    mt_check(ok, "measure test", line, "the state and the reason");
    if (!ok) {
        print_result(judged, mt_answer(number)->note);
    }
}

bool mt_place_near(uint32_t number, CpBoardPoint at, int32_t tolerance)
{
    const CpMeasureAnswer *answer = mt_answer(number);
    if (answer->value.place_count == 0U) {
        return false;
    }
    const CpOblPlace *place = &answer->value.places[0];
    const int64_t x = (int64_t)place->x - at.x;
    const int64_t y = (int64_t)place->y - at.y;
    return (bool)(x >= -tolerance && x <= tolerance && y >= -tolerance && y <= tolerance);
}

bool mt_note_has(uint32_t number, const char *part)
{
    return (bool)(strstr(mt_answer(number)->note, part) != NULL);
}

/* The number after a name in the text of the fix. */
static bool fix_number(const char *fix, const char *name, int32_t *value)
{
    const char *at = strstr(fix, name);
    if (at == NULL) {
        return false;
    }
    *value = (int32_t)strtol(at + strlen(name), NULL, 10);
    return true;
}

const char *mt_fix(uint32_t number)
{
    return fix_of(mt_judge(number));
}

bool mt_fix_move(uint32_t number, const char *name, CpBoardPoint *to)
{
    char uuid[CP_OBL_UUID_CAP];
    char start[96];
    mt_uuid(name, strlen(name), uuid);
    (void)snprintf(start, sizeof start, "{\"edit\":\"move\",\"uuid\":\"%s\"", uuid);
    const CpOblResult *judged = mt_judge(number);
    const char *fix = strstr(fix_of(judged), start);
    return (bool)(fix != NULL && judged->measured.has_predicted
                  && fix_number(fix, "\"x_nm\":", &to->x)
                  && fix_number(fix, "\"y_nm\":", &to->y));
}

int64_t mt_predicted(uint32_t number)
{
    return mt_judge(number)->measured.predicted;
}

CpMeasure *mt_work(uint32_t number)
{
    const size_t place = cp_obl_find(&set, number);
    if (place < set.count) {
        measure.set = &set;
        measure.item = &set.items[place];
        measure.answer = &measure.trial;
        cp_measure_answer_start(&measure);
        cp_measure_load_objects(&measure);
    }
    return &measure;
}

uint32_t mt_net(const char *name)
{
    return cp_board_net_find(&board_index, name);
}

/* ---- The board after a fix -------------------------------------------------------- */

/* The text value after a name in one edit. */
static bool fix_text(const char *edit, const char *name, char *out, size_t cap)
{
    const char *at = strstr(edit, name);
    const size_t len = at == NULL ? cap : strcspn(at + strlen(name), "\"");
    if (len >= cap) {
        return false;
    }
    (void)snprintf(out, cap, "%.*s", (int)len, at + strlen(name));
    return true;
}

/* The text of the object with this UUID: from its start to its end. */
static char *object_text(const char *uuid)
{
    static const char start[] = "(uuid ";
    char *line = text;
    for (char *at = strstr(text, start); at != NULL; at = strstr(at + 1, start)) {
        char found[CP_OBL_UUID_CAP];
        const char *name = at + sizeof start - 1U;
        mt_uuid(name, strcspn(name, ")"), found);
        for (char *next = strchr(line, '\n'); next != NULL && next < at;
             next = strchr(line, '\n')) {
            line = next + 1;
        }
        if (strcmp(found, uuid) == 0) {
            return line;
        }
    }
    return NULL;
}

/* Replace the numbers after a name, up to the letter end, in the object. */
static bool put_numbers(char *object, const char *name, const char *numbers, size_t count)
{
    static char rest[TEXT_CAP];
    char *at = object == NULL ? NULL : strstr(object, name);
    if (at == NULL) {
        return false;
    }
    at += strlen(name);
    char *end = at;
    for (size_t i = 0U; i < count; ++i) {
        end += strspn(end, " ");
        end += strcspn(end, " )");
    }
    (void)snprintf(rest, sizeof rest, "%s", end);
    const size_t left = sizeof text - (size_t)(at - text);
    const int written = snprintf(at, left, "%s%s", numbers, rest);
    text_len = strlen(text);
    return (bool)(written >= 0 && (size_t)written < left);
}

static bool add_fix_via(const char *edit, CpBoardPoint at, const char *net)
{
    static unsigned added = 0U;
    int32_t size = 0;
    int32_t drill = 0;
    const bool found = (bool)(fix_number(edit, "\"size_nm\":", &size)
                              && fix_number(edit, "\"drill_nm\":", &drill));
    added++;
    mt_add("(via (at %.6f %.6f) (size %.6f) (drill %.6f) (layers \"F.Cu\" \"B.Cu\")"
           " (net \"%s\") (uuid newvia%u))\n", mm(at.x), mm(at.y), mm(size), mm(drill), net,
           added);
    return found;
}

/* Remove the line of a track or a via. */
static bool remove_object(const char *edit)
{
    char name[CP_OBL_UUID_CAP];
    char *line = fix_text(edit, "\"uuid\":\"", name, sizeof name) ? object_text(name) : NULL;
    char *next = line == NULL ? NULL : strchr(line, '\n');
    if (next == NULL || (strncmp(line, "(segment ", 9U) != 0 && strncmp(line, "(via ", 5U) != 0)) {
        return false;
    }
    memmove(line, next + 1, strlen(next + 1) + 1U);
    text_len = strlen(text);
    return true;
}

static bool apply_edit(const char *edit)
{
    char name[CP_MEASURE_NET_CAP];
    char layer[CP_MEASURE_LAYER_CAP];
    char numbers[96];
    CpBoardPoint at = {0, 0};
    CpBoardPoint end = {0, 0};
    int32_t width = 0;
    const bool placed = (bool)(fix_number(edit, "\"x_nm\":", &at.x)
                               && fix_number(edit, "\"y_nm\":", &at.y));
    if (strncmp(edit, "{\"edit\":\"delete\"", 16U) == 0) {
        return remove_object(edit);
    }
    if (strncmp(edit, "{\"edit\":\"move\"", 14U) == 0) {
        (void)snprintf(numbers, sizeof numbers, "%.6f %.6f", mm(at.x), mm(at.y));
        return (bool)(placed && fix_text(edit, "\"uuid\":\"", name, sizeof name)
                      && put_numbers(object_text(name), "(at ", numbers, 2U));
    }
    if (strncmp(edit, "{\"edit\":\"set_width\"", 19U) == 0) {
        const bool found = fix_number(edit, "\"width_nm\":", &width);
        (void)snprintf(numbers, sizeof numbers, "%.6f", mm(width));
        return (bool)(found && fix_text(edit, "\"uuid\":\"", name, sizeof name)
                      && put_numbers(object_text(name), "(width ", numbers, 1U));
    }
    if (!placed || !fix_text(edit, "\"net\":\"", name, sizeof name)) {
        return false;
    }
    if (fix_text(edit, "\"layer\":\"", layer, sizeof layer)) {
        const bool found = (bool)(fix_number(edit, "\"end_x_nm\":", &end.x)
                                  && fix_number(edit, "\"end_y_nm\":", &end.y)
                                  && fix_number(edit, "\"width_nm\":", &width));
        mt_track(layer, at, end, width, name);
        return found;
    }
    return add_fix_via(edit, at, name);
}

bool mt_open_fixed(uint32_t number)
{
    static char fix[CP_MEASURE_FIX_CAP];
    (void)snprintf(fix, sizeof fix, "%s", mt_fix(number));
    bool done = (bool)(fix[0] != '\0');
    /* mt_open closes the board. */
    CHECK(text_len >= 2U && strcmp(text + text_len - 2U, ")\n") == 0, "the end of the board");
    text_len -= 2U;
    text[text_len] = '\0';
    for (char *edit = strstr(fix, "{\"edit\""); done && edit != NULL;) {
        char *next = strstr(edit + 1, "{\"edit\"");
        if (next != NULL) {
            next[-1] = '\0';
        }
        done = apply_edit(edit);
        edit = next;
    }
    CHECK(done, "each edit of the fix is valid");
    return (bool)(done && mt_open());
}
