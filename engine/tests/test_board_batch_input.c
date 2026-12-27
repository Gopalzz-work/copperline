/* The edits of a batch as JSON, the footprints of the libraries that they name,
 * and a rule for each documented refusal.
 * Usage: copperline-board-input-tests <empty directory> <source directory> */
#include <stdio.h>
#include <string.h>
#include "../src/board_batch_cli.h"
#include "../src/board_batch_input.h"
#include "../src/board_index.h"
#include "../src/platform/platform.h"
#include "../src/preview_files.h"
#include "../src/text.h"

#define U "\"uuid\":\"a\""

enum {
    BIG = 8388608,
    DOCUMENT = 65536,
    DEGREE = 1000000000
};

static int failures;
static CpEditInput input;
static CpError error;
static char big[BIG];
static char document[DOCUMENT];
static char root[CP_PATH_CAP];

static void check(bool condition, const char *label)
{
    if (!condition) {
        failures++;
        printf("FAIL %s (%s: %s)\n", label, error.reason, error.message);
    }
}

static bool add(const char *text)
{
    return cp_edit_input_add(&input, text, strlen(text), &error);
}

/* The only edit of a text. */
static const CpBoardOp *one(const char *text)
{
    cp_edit_input_init(&input);
    check(add(text) && input.count == 1U, text);
    return &input.edits[0];
}

static bool same(const char *text, const char *expected)
{
    return text != NULL && strcmp(text, expected) == 0;
}

static bool at(CpBoardPoint point, int32_t x, int32_t y)
{
    return point.x == x && point.y == y;
}

static void test_changes(void)
{
    const CpBoardOp *edit = one("{\"edit\":\"move\"," U ",\"by_nm\":[1000000,-2]}");
    check(edit->kind == CP_EDIT_MOVE && same(edit->uuid, "a") && !edit->absolute
              && at(edit->point, 1000000, -2), "move by");
    edit = one("{\"to_nm\":[2147483647,-2147483647]," U ",\"edit\":\"move\"}");
    check(edit->absolute && at(edit->point, INT32_MAX, -INT32_MAX), "move to");
    edit = one("{\"edit\":\"rotate\"," U ",\"by_deg\":-45.5}");
    check(edit->kind == CP_EDIT_ROTATE && !edit->absolute && !edit->has_center
              && edit->angle == -((int64_t)455 * DEGREE), "rotate by");
    edit = one("{\"edit\":\"rotate\"," U ",\"to_deg\":0.0000000001,\"center_nm\":[3,4]}");
    check(edit->absolute && edit->has_center && at(edit->center, 3, 4) && edit->angle == 1,
          "rotate to");
    edit = one("{\"edit\":\"flip\"," U "}");
    check(edit->kind == CP_EDIT_FLIP && !edit->has_center, "flip");
    edit = one("{\"edit\":\"flip\"," U ",\"center_nm\":[5,6]}");
    check(edit->has_center && at(edit->center, 5, 6), "flip around a point");
    check(one("{\"edit\":\"lock\"," U "}")->kind == CP_EDIT_LOCK, "lock");
    check(one("{\"edit\":\"unlock\"," U "}")->kind == CP_EDIT_UNLOCK, "unlock");
    check(one("{\"edit\":\"delete\"," U "}")->kind == CP_EDIT_DELETE, "delete");
    check(one("{\"edit\":\"hide\"," U "}")->kind == CP_EDIT_HIDE, "hide");
    check(one("{\"edit\":\"show\"," U "}")->kind == CP_EDIT_SHOW, "show");
}

static void test_values(void)
{
    const CpBoardOp *edit = one("{\"edit\":\"set_text\"," U ",\"text\":\"10 k\\u03a9\\n\\\"\"}");
    check(edit->kind == CP_EDIT_SET_TEXT && same(edit->text, "10 k\xCE\xA9\n\""), "set_text");
    check(same(one("{\"edit\":\"set_text\"," U ",\"text\":\"\"}")->text, ""), "an empty text");
    edit = one("{\"edit\":\"set_layer\"," U ",\"layer\":\"B.Cu\"}");
    check(edit->kind == CP_EDIT_SET_LAYER && same(edit->text, "B.Cu"), "set_layer");
    edit = one("{\"edit\":\"set_net\"," U ",\"net\":\"GND\"}");
    check(edit->kind == CP_EDIT_SET_NET && same(edit->text, "GND"), "set_net");
    edit = one("{\"edit\":\"set_width\"," U ",\"width_nm\":250000}");
    check(edit->kind == CP_EDIT_SET_WIDTH && edit->width == 250000, "set_width");
    edit = one("{\"edit\":\"set_via\"," U ",\"size_nm\":600000,\"drill_nm\":300000}");
    check(edit->kind == CP_EDIT_SET_VIA && edit->width == 600000 && edit->drill == 300000,
          "set_via");
    edit = one("{\"edit\":\"set_points\"," U ",\"points_nm\":[[1,2],[3,4],[5,6]]}");
    check(edit->kind == CP_EDIT_SET_POINTS && edit->point_count == 3U
              && at(edit->points[2], 5, 6), "set_points");
    edit = one("{\"edit\":\"replace_footprint\"," U ",\"library\":\"L:N\"}");
    check(edit->kind == CP_EDIT_REPLACE_FOOTPRINT && same(edit->text, "L:N"),
          "replace_footprint");
    edit = one("{\"edit\":\"set_limit\",\"limit\":\"min_clearance\",\"value_nm\":150000}");
    check(edit->kind == CP_EDIT_SET_LIMIT && edit->limit == CP_LIMIT_MIN_CLEARANCE
              && edit->width == 150000, "set_limit");
    for (size_t i = 0U; i < (size_t)CP_LIMIT_COUNT; ++i) {
        char text[256];
        (void)snprintf(text, sizeof text, "{\"edit\":\"set_limit\",\"limit\":\"%s\",\"value_nm\":1}",
                       cp_board_limit_name((CpBoardLimit)i));
        check(one(text)->limit == (CpBoardLimit)i, text);
    }
}

/* A new object with one point, or with the members in more. */
static const CpObjectSpec *created(const char *type, const char *more)
{
    char text[1024];
    (void)snprintf(text, sizeof text, "{\"edit\":\"create\",\"type\":\"%s\",%s}", type, more);
    const CpBoardOp *edit = one(text);
    check(edit->kind == CP_EDIT_CREATE && edit->create == &input.specs[0], type);
    return &input.specs[0];
}

static void test_graphics(void)
{
    static const struct {
        const char *name;
        CpObjectName type;
        bool fill;
    } rows[] = {{"segment", CP_NAME_SEGMENT, false}, {"arc", CP_NAME_ARC, false},
                {"gr_line", CP_NAME_GR_LINE, false}, {"gr_rect", CP_NAME_GR_RECT, true},
                {"gr_circle", CP_NAME_GR_CIRCLE, true}, {"gr_arc", CP_NAME_GR_ARC, false},
                {"gr_poly", CP_NAME_GR_POLY, true}};
    static const char plain[] = "\"points_nm\":[[1,2],[3,4]],\"layer\":\"F.Cu\",\"width_nm\":7";
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        const CpObjectSpec *spec = created(rows[i].name, plain);
        char more[256];
        check(spec->type == rows[i].type && spec->uuid == NULL && same(spec->layer, "F.Cu")
                  && spec->width == 7 && same(spec->net, "") && !spec->filled
                  && spec->point_count == 2U && at(spec->points[1], 3, 4), rows[i].name);
        (void)snprintf(more, sizeof more, "%s,\"net\":\"N\"," U "%s", plain,
                       rows[i].fill ? ",\"filled\":true" : "");
        spec = created(rows[i].name, more);
        check(same(spec->net, "N") && same(spec->uuid, "a") && spec->filled == rows[i].fill,
              rows[i].name);
        (void)snprintf(more, sizeof more, "{\"edit\":\"create\",\"type\":\"%s\",%s,\"filled\":false}",
                       rows[i].name, plain);
        cp_edit_input_init(&input);
        check(add(more) == rows[i].fill, "only an area can be filled");
    }
    const CpObjectSpec *text = created("gr_text", "\"points_nm\":[[1,2]],\"layer\":\"F.SilkS\","
        "\"width_nm\":3,\"size_nm\":4,\"text\":\"T\",\"angle_deg\":90");
    check(text->type == CP_NAME_GR_TEXT && text->size == 4 && same(text->text, "T")
              && text->angle == (int64_t)900 * DEGREE, "gr_text");
}

static void test_copper(void)
{
    static const char area[] = "\"points_nm\":[[0,0],[9,0],[9,9]],\"layer\":\"F.Cu\"";
    char more[512];
    const CpObjectSpec *spec = created("via", "\"points_nm\":[[1,2]],\"size_nm\":6,\"drill_nm\":3");
    check(spec->type == CP_NAME_VIA && spec->size == 6 && spec->drill == 3 && !spec->micro
              && spec->layer == NULL && spec->last_layer == NULL, "via");
    spec = created("via", "\"points_nm\":[[1,2]],\"size_nm\":6,\"drill_nm\":3,\"micro\":true,"
                          "\"layer\":\"F.Cu\",\"last_layer\":\"In1.Cu\",\"net\":\"N\"");
    check(spec->micro && same(spec->last_layer, "In1.Cu") && same(spec->net, "N"), "microvia");
    (void)snprintf(more, sizeof more, "%s,\"net\":\"GND\"", area);
    spec = created("zone", more);
    check(spec->type == CP_NAME_ZONE && spec->keepout == 0U && spec->clearance == 500000
              && spec->min_thickness == 250000 && spec->thermal_gap == 500000
              && spec->thermal_bridge == 500000 && spec->priority == 0U, "zone");
    (void)snprintf(more, sizeof more, "%s,\"net\":\"\",\"last_layer\":\"B.Cu\",\"name\":\"Z\","
        "\"clearance_nm\":0,\"min_thickness_nm\":2,\"thermal_gap_nm\":3,"
        "\"thermal_bridge_nm\":4,\"priority\":5", area);
    spec = created("zone", more);
    check(same(spec->last_layer, "B.Cu") && same(spec->name, "Z") && spec->clearance == 0
              && spec->min_thickness == 2 && spec->thermal_gap == 3
              && spec->thermal_bridge == 4 && spec->priority == 5U, "zone with all values");
    (void)snprintf(more, sizeof more, "%s,\"forbid\":[\"vias\",\"copper\"]", area);
    spec = created("rule_area", more);
    check(spec->type == CP_NAME_ZONE && same(spec->net, "")
              && spec->keepout == (CP_BOARD_KEEPOUT_VIAS | CP_BOARD_KEEPOUT_COPPER), "rule area");
    (void)snprintf(more, sizeof more,
                   "%s,\"forbid\":[\"tracks\",\"pads\",\"footprints\"],\"name\":\"K\"", area);
    spec = created("rule_area", more);
    check(spec->keepout == (CP_BOARD_KEEPOUT_TRACKS | CP_BOARD_KEEPOUT_PADS
                            | CP_BOARD_KEEPOUT_FOOTPRINTS) && same(spec->name, "K"), "other rules");
}

typedef struct {
    const char *text;
    const char *reason;
    const char *member;
    /* A part of the message. */
    const char *says;
} Wrong;

/* Each part of a request that Copperline does not use is an error. */
static void test_wrong_members(void)
{
    static const Wrong rows[] = {
        {"{" U "}", "edit_member", "edit", "is missing"},
        {"{\"edit\":\"fly\"," U "}", "edit_value", "edit", "replace_footprint or set_limit."},
        {"{\"edit\":\"lock\"}", "edit_member", "uuid", "is missing"},
        {"{\"edit\":\"lock\"," U ",\"force\":true}", "edit_member", "force", "is not known"},
        {"{\"edit\":\"lock\"," U ",\"net\":\"N\"}", "edit_member", "net", "is not for this edit"},
        {"{\"edit\":\"lock\"," U "," U "}", "edit_member", "uuid", "two times"},
        {"{\"edit\":\"move\"," U "}", "edit_member", "by_nm", "needs one of by_nm, to_nm."},
        {"{\"edit\":\"move\"," U ",\"by_nm\":[1,1],\"to_nm\":[1,1]}", "edit_member", "by_nm",
         "its other form"},
        {"{\"edit\":\"rotate\"," U ",\"center_nm\":[1,1]}", "edit_member", "by_deg",
         "It can have center_nm."},
        {"{\"edit\":\"set_via\"," U ",\"size_nm\":1}", "edit_member", "drill_nm",
         "This edit needs edit, uuid, size_nm, drill_nm."},
        {"{\"edit\":\"create\",\"points_nm\":[[1,1]]}", "edit_member", "type", "is missing"},
        {"{\"edit\":\"create\",\"type\":\"pad\"}", "edit_value", "type", "gr_poly or gr_text."},
        {"{\"edit\":\"create\",\"type\":\"zone\",\"points_nm\":[],\"layer\":\"F.Cu\",\"net\":\"\","
         "\"forbid\":[\"vias\"]}", "edit_member", "forbid", "is not for this edit"},
        {"{\"edit\":\"create\",\"type\":\"via\",\"points_nm\":[[1,1]],\"size_nm\":2,\"drill_nm\":1,"
         "\"last_layer\":\"B.Cu\"}", "edit_member", "layer", "is missing. It is the first layer."},
        {"{\"edit\":\"set_limit\",\"limit\":\"min_nothing\",\"value_nm\":1}", "edit_value", "limit",
         "min_via_diameter."}
    };
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        cp_edit_input_init(&input);
        check(!add(rows[i].text) && strcmp(error.reason, rows[i].reason) == 0
                  && strcmp(input.member, rows[i].member) == 0 && input.failed == 0U
                  && strstr(error.message, rows[i].says) != NULL, rows[i].text);
    }
}

static void test_wrong_values(void)
{
    static const struct {
        const char *member;
        const char *value;
    } rows[] = {
        {"by_nm", "1"}, {"by_nm", "[1]"}, {"by_nm", "[1,2,3]"}, {"by_nm", "[0.5,1]"},
        {"by_nm", "[1e6,1]"}, {"by_nm", "[2147483648,1]"}, {"by_nm", "[-2147483648,1]"},
        {"by_nm", "[99999999999999999999999,1]"}, {"by_nm", "[\"1\",1]"}, {"by_nm", "{}"},
        {"by_deg", "\"90\""}, {"by_deg", "1.00000000001"}, {"by_deg", "1e2"},
        {"by_deg", "99999999999999999999999.5"}, {"by_deg", "null"},
        {"width_nm", "1.0"}, {"width_nm", "true"}, {"width_nm", "2147483648"},
        {"priority", "-1"}, {"priority", "0.5"}, {"micro", "1"}, {"micro", "\"true\""},
        {"text", "1"}, {"text", "null"}, {"points_nm", "7"},
        {"points_nm", "[1,2]"}, {"points_nm", "[[1,2],[3]]"}, {"forbid", "\"vias\""},
        {"forbid", "[]"}, {"forbid", "[\"holes\"]"}, {"forbid", "[1]"},
        {"forbid", "[\"vias\",\"vias\",\"vias\",\"vias\",\"vias\",\"vias\",\"vias\",\"vias\",\"vias\"]"}
    };
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        char text[256];
        (void)snprintf(text, sizeof text, "{\"%s\":%s}", rows[i].member, rows[i].value);
        cp_edit_input_init(&input);
        check(!add(text) && strcmp(error.reason, "edit_value") == 0
                  && strcmp(input.member, rows[i].member) == 0, text);
    }
}

static void test_json(void)
{
    static const char *const rows[] = {"", " ", "7", "\"move\"", "null", "{", "[", "[] []",
        "{\"text\":\"a\\u0000b\"}",
        "[{\"edit\":\"lock\"," U "},]", "[{\"edit\":\"lock\"," U "}", "{\"edit\":\"lock\"," U ",}",
        "[[{\"edit\":\"lock\"," U "}]]", "{\"edit\":\"lock\"," U "} {\"edit\":\"lock\"," U "}",
        "{\"edit\":\"lock\",\"uuid\":\"\xFF\"}", "{'edit':'lock'}"};
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        cp_edit_input_init(&input);
        check(!add(rows[i]) && strcmp(error.reason, "edits_json") == 0, rows[i]);
    }
    cp_edit_input_init(&input);
    check(add(" [ {\"edit\":\"lock\"," U "} , {\"edit\":\"set_text\"," U ",\"text\":\"one\"} ]\r\n")
              && add("{\"edit\":\"set_text\"," U ",\"text\":\"two\"}") && add("[]")
              && input.count == 3U && same(input.edits[1].text, "one")
              && same(input.edits[2].text, "two") && input.edits[0].text == NULL,
          "the edits of two texts, one after the other");
    check(!add("[{\"edit\":\"lock\"," U "},{\"edit\":\"lock\"}]") && input.failed == 4U,
          "the number of the wrong edit in the batch");
    cp_edit_input_init(&input);
    check(!add("[{\"edit\":\"lock\"," U "},7]") && input.failed == 1U && input.member[0] == '\0',
          "no member of an earlier edit");
    cp_edit_input_init(&input);
    check(!add("{\"edit\":\"lock\"," U "} x") && input.failed == SIZE_MAX
              && input.member[0] == '\0', "text after the edit is not a wrong edit");
}

static size_t repeat(const char *before, const char *item, size_t count)
{
    CpText text;
    cp_text_init(&text, big, sizeof big);
    cp_text_add(&text, before);
    for (size_t i = 0U; i < count; ++i) {
        cp_text_add(&text, i == 0U ? "" : ",");
        cp_text_add(&text, item);
    }
    cp_text_char(&text, ']');
    check(!text.failed, "the text of the test");
    return text.len;
}

static void test_limits(void)
{
    static const char lock[] = "{\"edit\":\"lock\"," U "}";
    static const char points[] = "[{\"edit\":\"set_points\"," U ",\"points_nm\":[";
    size_t len = repeat("[", lock, (size_t)CP_BATCH_MAX_EDITS);
    cp_edit_input_init(&input);
    check(cp_edit_input_add(&input, big, len, &error)
              && input.count == (size_t)CP_BATCH_MAX_EDITS, "16384 edits");
    check(!add(lock) && strcmp(error.reason, "limit_exceeded") == 0 && input.member[0] == '\0',
          "one edit too many");
    len = repeat("[", lock, (size_t)CP_BATCH_MAX_EDITS + 1U);
    cp_edit_input_init(&input);
    check(!cp_edit_input_add(&input, big, len, &error)
              && strcmp(error.reason, "limit_exceeded") == 0, "one edit too many in one text");
    for (size_t more = 0U; more < 2U; ++more) {
        CpText end;
        len = repeat(points, "[1,2]", (size_t)CP_EDIT_INPUT_POINTS + more);
        cp_text_init(&end, big + len, sizeof big - len);
        cp_text_add(&end, "}]");
        cp_edit_input_init(&input);
        check(cp_edit_input_add(&input, big, len + end.len, &error) == (more == 0U)
                  && (more == 0U || strcmp(error.reason, "limit_exceeded") == 0), "262144 points");
    }
}

/* All texts of a batch have one limit. */
static void test_text_limit(void)
{
    static char text[4096];
    size_t len = 0U;
    size_t added = 0U;
    CpText out;
    cp_text_init(&out, text, sizeof text);
    cp_text_add(&out, "{\"edit\":\"set_text\"," U ",\"text\":\"");
    for (size_t i = 0U; i < 4000U; ++i) {
        cp_text_char(&out, 'x');
    }
    cp_text_add(&out, "\"}");
    len = out.len;
    cp_edit_input_init(&input);
    while (added < (size_t)CP_BATCH_MAX_EDITS && cp_edit_input_add(&input, text, len, &error)) {
        added++;
    }
    /* "set_text", "a" and the text, each with a null byte. */
    check(!out.failed && added == (size_t)CP_EDIT_INPUT_BYTES / 4012U
              && strcmp(error.reason, "limit_exceeded") == 0 && input.failed == added,
          "8 MiB of texts");
}

/* Libraries */

static void put(const char *name, const char *text)
{
    check(cp_preview_put(root, name, text, strlen(text), &error), name);
}

static bool find(const char *library)
{
    char text[256];
    char project[CP_PATH_CAP];
    char share[CP_PATH_CAP];
    (void)snprintf(text, sizeof text, "{\"edit\":\"replace_footprint\"," U ",\"library\":\"%s\"}",
                   library);
    return cp_path_join(project, root, "p") && cp_path_join(share, root, "share") && add(text)
        && cp_edit_input_footprints(&input, project, share, &error);
}

static bool finds(const char *library, const char *expected)
{
    cp_edit_input_init(&input);
    return find(library) && input.edits[0].library.len == strlen(expected)
        && memcmp(input.edits[0].library.data, expected, strlen(expected)) == 0;
}

static bool refuses(const char *library, const char *reason)
{
    cp_edit_input_init(&input);
    return !find(library) && strcmp(error.reason, reason) == 0;
}

#define ROW(name, type, uri) "(lib (name \"" name "\") (type \"" type "\") (uri \"" uri "\"))"

static void test_libraries(void)
{
    put("share/template/fp-lib-table", "(fp_lib_table (version 7)\n"
        ROW("Stock", "KiCad", "${KICAD10_FOOTPRINT_DIR}/Stock.pretty")
        ROW("Both", "KiCad", "${KICAD10_FOOTPRINT_DIR}/Both.pretty")
        ROW("Rest", "KiCad", "${KICAD10_FOOTPRINT_DIR}/Rest.pretty")
        ROW("Else", "KiCad", "/tmp/Else.pretty") ")\n");
    put("share/footprints/Stock.pretty/R.kicad_mod", "stock R");
    put("share/footprints/Rest.pretty/R.kicad_mod", "stock Rest");
    put("share/footprints/Both.pretty/R.kicad_mod", "stock Both");
    put("p/x.txt", "");
    check(finds("Stock:R", "stock R"), "a library of KiCad without a table in the project");
    put("p/fp-lib-table", "(fp_lib_table (version 7)\n"
        ROW("Own", "KiCad", "${KIPRJMOD}/own.pretty") ROW("Both", "KiCad", "${KIPRJMOD}/both.pretty")
        ROW("Out", "KiCad", "${KIPRJMOD}/../share/footprints/Stock.pretty")
        ROW("Slash", "KiCad", "${KIPRJMOD}/own.pretty/") ROW("Old", "Legacy", "${KIPRJMOD}/own.pretty")
        "(lib (name \"Off\") (type \"KiCad\") (uri \"${KIPRJMOD}/own.pretty\") (disabled))"
        "(lib (name \"Stock\") (type \"KiCad\") (uri \"${KIPRJMOD}/own.pretty\") (hidden))"
        ROW("Home", "KiCad", "/home/x.pretty") ROW("Bare", "KiCad", "own.pretty") ")\n");
    put("p/own.pretty/A B.kicad_mod", "own A B");
    put("p/both.pretty/R.kicad_mod", "own Both");
    check(finds("Own:A B", "own A B"), "a library of the project");
    check(finds("Both:R", "own Both"), "the library of the project comes first");
    check(finds("Slash:A B", "own A B"), "a slash at the end of the directory");
    check(finds("Stock:A B", "own A B"), "a hidden library");
    check(finds("Rest:R", "stock Rest"), "a library of KiCad");
    check(refuses("Off:A B", "library_unsupported"), "a disabled library");
    check(refuses("Old:A B", "library_unsupported"), "a library of another type");
    check(refuses("Own:C", "footprint_not_found"), "no such footprint");
    check(refuses("None:R", "library_not_found"), "no such library");
    check(refuses("Out:R", "library_unsupported"), "a library outside the project");
    check(refuses("Home:R", "library_unsupported"), "a library at another place");
    check(refuses("Bare:R", "library_unsupported"), "a library without a variable");
    check(refuses("Else:R", "library_unsupported"), "a library of KiCad at another place");
    static const char *const names[] = {"", "R", ":R", "Own:", "Own:A:B", "Own:../x", "Own:.",
                                        "Own:a/b", "Own:a\\\\b", "..:R"};
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        check(refuses(names[i], "library_not_found"), names[i]);
    }
    cp_edit_input_init(&input);
    check(find("Own:A B") && find("Rest:R") && find("Own:A B")
              && input.edits[0].library.data == input.edits[2].library.data, "one text for two edits");
    check(!find("Own:C") && input.failed == 3U, "the number of the wrong edit");
}

static void test_library_tables(void)
{
    static const char *const tables[] = {"", "(sym_lib_table)", "(fp_lib_table (lib (name \"Own\")",
        "(fp_lib_table (lib (name Own (x)) (uri \"${KIPRJMOD}/own.pretty\")))"};
    for (size_t i = 0U; i < sizeof tables / sizeof tables[0]; ++i) {
        put("p/fp-lib-table", tables[i]);
        check(refuses("Own:A B", "library_table"), tables[i]);
    }
    put("p/fp-lib-table", "(fp_lib_table)");
    put("share/template/fp-lib-table", "(fp_lib_table");
    check(refuses("Stock:R", "library_table"), "a damaged table of KiCad");
}

/* The document */

/* Each example of an edit in the document is correct. */
static void test_examples(void)
{
    size_t count = 0U;
    cp_edit_input_init(&input);
    for (const char *line = strstr(document, "{\"edit\""); line != NULL;
         line = strstr(line + 1, "{\"edit\"")) {
        const char *end = strchr(line, '}');
        size_t len = end == NULL ? 0U : (size_t)(end - line) + 1U;
        check(len > 0U && cp_edit_input_add(&input, line, len, &error), "an example");
        count++;
    }
    check(count == 7U && input.count == count, "the examples of the document");
}

/* Each reason of the two tables of docs/board-edits.md has a rule. The report
 * has the check "internal" for an error without a rule. */
static void test_rules(const char *path)
{
    size_t len = 0U;
    size_t count = 0U;
    bool reasons = false;
    check(cp_project_read_bounded(NULL, path, document, sizeof document - 1U, &len) == CP_READ_OK,
          path);
    document[len] = '\0';
    test_examples();
    for (char *line = strtok(document, "\r\n"); line != NULL; line = strtok(NULL, "\r\n")) {
        reasons = strncmp(line, "| Reason |", 10U) == 0 || (reasons && line[0] == '|');
        char *end = reasons && strncmp(line, "| `", 3U) == 0 ? strstr(line, " | ") : NULL;
        char *reason = end == NULL ? NULL : strchr(line, '`');
        while (reason != NULL && reason < end) {
            char *close = strchr(reason + 1, '`');
            CpError found = {0};
            if (close == NULL) {
                break;
            }
            *close = '\0';
            /* These two need a call that the command does not make. */
            bool other = strncmp(reason + 1, "batch_not_", 10U) == 0
                || strcmp(reason + 1, "invalid_\xE2\x80\xA6") == 0;
            cp_error_set(&found, CP_STATUS_INPUT, "invalid_input", reason + 1,
                         "Use smaller batches.", "x");
            check(other || cp_refusal_find(&cp_board_batch_refusals, &found) != NULL, reason + 1);
            count++;
            reason = strchr(close + 1, '`');
        }
    }
    check(count > 40U, "the documented reasons");
}

/* The messages that a file gives with limit_exceeded. A message has a space, but
 * the reasons near it have none. */
static size_t test_messages(const char *source, const char *name)
{
    static const char reason[] = "\"limit_exceeded\"";
    char path[CP_PATH_CAP];
    size_t len = 0U;
    size_t count = 0U;
    check(cp_path_join(path, source, name)
              && cp_project_read_bounded(NULL, path, big, sizeof big - 1U, &len) == CP_READ_OK, name);
    big[len] = '\0';
    for (char *place = strstr(big, reason); place != NULL; place = strstr(place + 1, reason)) {
        char message[CP_ERROR_CAP] = {0};
        CpError found = {0};
        char *start = strchr(place + sizeof reason, '"');
        if (place > big && place[-1] == '{') {
            continue; /* A rule of the table, not a message. */
        }
        for (size_t i = 0U; i < 4U && start != NULL && strchr(message, ' ') == NULL; ++i) {
            char *end = strchr(start + 1, '"');
            if (end != NULL) {
                *end = '\0';
                (void)cp_copy(message, sizeof message, start + 1);
                *end = '"';
            }
            start = end == NULL ? NULL : strchr(end + 1, '"');
        }
        cp_error_set(&found, CP_STATUS_INPUT, "invalid_input", "limit_exceeded", message, "x");
        check(cp_refusal_find(&cp_board_batch_refusals, &found) != NULL, message);
        count++;
    }
    return count;
}

/* The rules for this reason need a part of the message. So compare them with the
 * messages of the files that the command uses. */
static void test_limit_messages(const char *source)
{
    static const char *const names[] = {
        "engine/src/board_batch.c", "engine/src/board_batch_apply.c", "engine/src/board_batch_cli.c",
        "engine/src/board_batch_edit.c", "engine/src/board_batch_group.c",
        "engine/src/board_batch_inner.c", "engine/src/board_batch_input.c",
        "engine/src/board_batch_library.c", "engine/src/board_batch_survey.c",
        "engine/src/board_index.c", "engine/src/board_workspace.c", "engine/src/inspect.c",
        "engine/src/project_files.c"
    };
    size_t count = 0U;
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        count += test_messages(source, names[i]);
    }
    check(count > 20U, "the messages of the limits");
}

int main(int argc, char **argv)
{
    char path[CP_PATH_CAP];
    if (argc != 3 || !cp_platform_canonical(root, argv[1])
        || !cp_path_join(path, argv[2], "docs/board-edits.md")) {
        printf("usage: copperline-board-input-tests <directory> <source directory>\n");
        return 2;
    }
    test_changes();
    test_values();
    test_graphics();
    test_copper();
    test_wrong_members();
    test_wrong_values();
    test_json();
    test_limits();
    test_text_limit();
    test_libraries();
    test_library_tables();
    test_rules(path);
    test_limit_messages(argv[2]);
    printf("%d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
