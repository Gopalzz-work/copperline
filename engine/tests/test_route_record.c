#include "route_own_testing.h"

#include <stdlib.h>

/* The record of own tracks: the strict reading, and the same content after a write. */

#define ID(end) "0a0b0c0d-1111-4222-8333-0000000000" end
#define HEAD "{\"schema\":\"copperline.board-routes.v1\",\"router\":\"1\",\"board\":\"b.kicad_pcb\",\"routes\":["
#define REQUEST "\"request\":{\"pads\":[\"U3.7\",\"L1.1\"],\"width\":500000,\"min_width\":300000," \
    "\"layers\":[\"F.Cu\"],\"no_vias\":false,\"via_in_pad\":true}"
#define ONE_TRACK "{\"uuid\":\"" ID("01") "\",\"layer\":\"F.Cu\",\"from\":[1,-2],\"to\":[3000000,4],\"width\":500000}"
#define ONE_VIA "{\"uuid\":\"" ID("02") "\",\"at\":[-2147483647,2147483647],\"size\":600000,\"drill\":300000}"
#define ROUTE "{\"net\":\"/a \\\"b\\\"\"," REQUEST ",\"tracks\":[" ONE_TRACK "],\"vias\":[" ONE_VIA "]}"
#define GOOD HEAD ROUTE "]}\n"

static union {
    uint64_t align;
    unsigned char bytes[65536];
} space;
static char text[RECORD_CAP];

static CpRouteRecordState parse(const char *value)
{
    const CpRouteMemory memory = {space.bytes, sizeof space.bytes};
    return cp_route_record_parse(&record, value, strlen(value), "b.kicad_pcb", &memory);
}

static bool is_empty(CpRouteRecordState state)
{
    return record.state == state && record.route_count == 0U && record.object_count == 0U
        && record.name_count == 0U;
}

static bool write_text(char *out, size_t size)
{
    CpSink sink;
    cp_sink_buffer(&sink, out, size - 1U);
    const bool good = cp_route_record_write(&record, &sink);
    out[sink.len < size ? sink.len : 0U] = '\0';
    return good;
}

static void test_good(void)
{
    check(parse(GOOD) == CP_ROUTE_RECORD_GOOD && record.route_count == 1U && record.object_count == 2U
          && record.name_count == 3U && strcmp(record.board, "b.kicad_pcb") == 0, "record: read");
    const CpRouteRecordRoute *route = &record.routes[0];
    check(strcmp(route->net, "/a \"b\"") == 0 && route->pad_count == 2U && route->layer_count == 1U
          && route->width == 500000 && route->min_width == 300000 && !route->no_vias
          && route->via_in_pad && strcmp(record.names[1], "L1.1") == 0
          && strcmp(record.names[route->first_layer], "F.Cu") == 0, "record: the request");
    const CpRouteRecordObject *track = &record.objects[0];
    const CpRouteRecordObject *via = &record.objects[1];
    check(strcmp(track->uuid, ID("01")) == 0 && track->drill == 0 && track->size == 500000
          && track->points[0].x == 1 && track->points[0].y == -2 && track->points[1].x == 3000000
          && track->points[1].y == 4 && strcmp(track->layer, "F.Cu") == 0, "record: the track");
    check(strcmp(via->uuid, ID("02")) == 0 && via->drill == 300000 && via->size == 600000
          && via->points[0].x == -2147483647 && via->points[1].y == 2147483647, "record: the via");
    check(write_text(text, sizeof text) && strcmp(text, GOOD) == 0, "record: the same bytes again");
    check(!write_text(text, strlen(GOOD)), "record: no space for the last byte");
    check(parse(HEAD "]}") == CP_ROUTE_RECORD_GOOD && record.route_count == 0U,
          "record: no route is a good record");
}

/* Replace the first part of the good text, and read it. */
static CpRouteRecordState parse_with(const char *from, const char *to)
{
    const char *found = strstr(GOOD, from);
    if (found == NULL) {
        check(false, from);
        return CP_ROUTE_RECORD_NOT_READ;
    }
    (void)snprintf(text, sizeof text, "%.*s%s%s", (int)(found - GOOD), GOOD, to, found + strlen(from));
    return parse(text);
}

/* Each change of the text makes the complete file invalid. */
static void test_strict(void)
{
    static const char *const changes[][2] = {
        {"]}\n", "]"}, {"]}\n", "]} x"}, {"]}\n", "],\"more\":1}"}, {"\"router\":\"1\",", ""},
        {"\"board\":\"b.kicad_pcb\",", ""}, {",\"routes\"", ",\"board\":\"b.kicad_pcb\",\"routes\""},
        {"\"routes\"", "\"paths\""}, {"\"net\":\"/a \\\"b\\\"\",", ""}, {"\"net\":\"/a \\\"b\\\"\"", "\"net\":\"\""},
        {"\"net\":", "\"net\":\"x\",\"net\":"}, {"\"net\":\"/a", "\"net\":\"\\u0000a"}, {REQUEST ",", ""},
        {"\"pads\":[\"U3.7\",\"L1.1\"]", "\"pads\":[\"U3.7\"]"}, {"\"pads\":[\"U3.7\",\"L1.1\"],", ""},
        {"\"U3.7\"", "3"}, {"\"U3.7\"", "\"\""}, {"\"width\":500000,\"min", "\"min"},
        {"\"width\":500000,\"min", "\"width\":-1,\"min"}, {"\"width\":500000,\"min", "\"width\":20000001,\"min"},
        {"\"width\":500000,\"min", "\"width\":5e5,\"min"}, {"\"width\":500000,\"min", "\"width\":\"5\",\"min"},
        {"\"min_width\":300000,", ""}, {"\"min_width\":300000", "\"min_width\":3.5"}, {"\"layers\":[\"F.Cu\"],", ""},
        {"\"no_vias\":false", "\"no_vias\":0"}, {"\"no_vias\":false,", ""}, {",\"via_in_pad\":true", ""},
        {"\"via_in_pad\":true", "\"via_in_pad\":true,\"seed\":1"}, {"\"via_in_pad\":true", "\"via_in_pad\":true,\"via_in_pad\":true"},
        {"\"tracks\":[" ONE_TRACK "],", ""}, {",\"vias\":[" ONE_VIA "]", ""},
        {"\"tracks\":[" ONE_TRACK "],\"vias\":[" ONE_VIA "]", "\"tracks\":[],\"vias\":[]"},
        {"\"tracks\":[" ONE_TRACK "],\"vias\":[" ONE_VIA "]", "\"vias\":[" ONE_VIA "],\"tracks\":[" ONE_TRACK "]"},
        {"\"vias\":[", "\"arcs\":[],\"vias\":["}, {ID("01"), "0a0b0c0d-1111-4222-8333-00000000000"},
        {ID("01"), "0a0b0c0d-1111-4222-8333-0000000000011"}, {ID("01"), "0A0B0C0D-1111-4222-8333-000000000001"},
        {ID("01"), "0a0b0c0d11111-4222-8333-000000000001"}, {ID("01"), "0a0b0c0d-1111-4222-8333-00000000000g"},
        {"\"uuid\":\"" ID("01") "\",", ""}, {"\"layer\":\"F.Cu\",", ""}, {"\"layer\":\"F.Cu\"", "\"layer\":\"\""},
        {"[1,-2]", "[1]"}, {"[1,-2]", "[1,-2,3]"}, {"[1,-2]", "[1,-0]"}, {"[1,-2]", "[1,2147483648]"},
        {"[1,-2]", "[1,-2147483648]"}, {"[1,-2]", "[1,99999999999999999999]"}, {"[1,-2]", "{}"}, {"[1,-2]", "[1,-2.0]"},
        {"[1,-2]", "[3000000,4]"}, {"\"from\":[1,-2],", ""}, {"\"to\":[3000000,4],", ""}, {",\"width\":500000}", "}"},
        {",\"width\":500000}", ",\"width\":0}"}, {",\"width\":500000}", ",\"width\":500000,\"locked\":false}"},
        {",\"width\":500000}", ",\"width\":500000,\"width\":500000}"}, {"\"drill\":300000", "\"drill\":600000"},
        {"\"drill\":300000", "\"drill\":0"}, {",\"drill\":300000", ""}, {"\"size\":600000,", ""},
        {"\"at\":[-2147483647,2147483647],", ""}, {"\"drill\":300000", "\"drill\":300000,\"layer\":\"F.Cu\""},
        {"\"uuid\":\"" ID("02") "\",", ""}
    };
    for (size_t i = 0U; i < sizeof changes / sizeof changes[0]; ++i) {
        const CpRouteRecordState state = parse_with(changes[i][0], changes[i][1]);
        check(state == CP_ROUTE_RECORD_INVALID && is_empty(state), changes[i][1]);
    }
    /* Each shorter text is damaged. */
    for (size_t length = 0U; length + 2U < sizeof GOOD; ++length) {
        (void)memcpy(text, GOOD, length);
        text[length] = '\0';
        const CpRouteRecordState state = parse(text);
        check((state == CP_ROUTE_RECORD_INVALID) && is_empty(state), "record: a cut file");
    }
}

/* The end of a JSON value. */
static const char *value_end(const char *at)
{
    uint32_t depth = 0U;
    bool quoted = false;
    for (; *at != '\0'; ++at) {
        if (quoted) {
            at += *at == '\\' ? 1 : 0;
            quoted = *at != '"' || at[-1] == '\\';
        } else if (*at == '"') {
            quoted = true;
        } else if (*at == '[' || *at == '{') {
            depth++;
        } else if (depth == 0U && (*at == ',' || *at == ']' || *at == '}')) {
            return at;
        } else if (*at == ']' || *at == '}') {
            depth--;
        } else {
            /* A part of a number or a word. */
        }
    }
    return at;
}

/* Each member two times, without its value, and with each wrong kind of a value. */
static void test_members(void)
{
    static const char *const values[] = {"null", "{}", "[]", "7", "\"x\"", "true", "[7]", "[\"\"]", "[[]]"};
    static const char good[] = GOOD;
    uint32_t members = 0U;
    for (const char *at = good; *at != '\0'; ++at) {
        const char *name = at + 1;
        while (*at == '"' && ((*name >= 'a' && *name <= 'z') || *name == '_')) {
            name++;
        }
        if (*at != '"' || name[0] != '"' || name[1] != ':') {
            continue;
        }
        const char *value = name + 2;
        const char *end = value_end(value);
        members++;
        (void)snprintf(text, sizeof text, "%.*s,%s", (int)(end - good), good, at);
        const CpRouteRecordState twice = parse(text);
        check(twice == CP_ROUTE_RECORD_INVALID && is_empty(twice), "record: a member two times");
        for (size_t i = 0U; i < sizeof values / sizeof values[0]; ++i) {
            const char *kinds = strchr("0123456789-", *value) != NULL ? "7" : *value == 't' || *value == 'f' ? "t" : value;
            const bool same = values[i][0] == kinds[0] && (values[i][0] != '[' || values[i][1] == ']');
            (void)snprintf(text, sizeof text, "%.*s%s%s", (int)(value - good), good, values[i], end);
            const CpRouteRecordState state = parse(text);
            check(same || (state != CP_ROUTE_RECORD_GOOD && is_empty(state)), "record: a value of another kind");
        }
    }
    check(members == 23U, "record: each member");
}

/* A file of another program has its own reason, also when its other members are not known. */
static void test_versions(void)
{
    static const struct {
        const char *text;
        CpRouteRecordState state;
        const char *reason;
    } files[] = {
        {"{\"schema\":\"copperline.board-routes.v2\",\"router\":\"9\",\"new\":[{}]}",
         CP_ROUTE_RECORD_OTHER_SCHEMA, "record_other_schema"},
        {"{\"routes\":[]}", CP_ROUTE_RECORD_OTHER_SCHEMA, "record_other_schema"},
        {"{\"schema\":7}", CP_ROUTE_RECORD_OTHER_SCHEMA, "record_other_schema"},
        {"{\"schema\":\"copperline.board-routes.v1\\u0000\"}", CP_ROUTE_RECORD_OTHER_SCHEMA, "record_other_schema"},
        {"{\"board\":\"x\",\"router\":\"2\",\"seed\":1,\"schema\":\"copperline.board-routes.v1\"}",
         CP_ROUTE_RECORD_OTHER_ROUTER, "record_other_router"},
        {"{\"schema\":\"copperline.board-routes.v1\",\"router\":\"1\",\"board\":\"c.kicad_pcb\",\"routes\":[]}",
         CP_ROUTE_RECORD_OTHER_BOARD, "record_other_board"},
        {"[]", CP_ROUTE_RECORD_INVALID, "record_invalid"},
        {"{\"schema\":\"x\",\"schema\":\"y\"}", CP_ROUTE_RECORD_INVALID, "record_invalid"},
        {"{\"schema\":\"x\"} {}", CP_ROUTE_RECORD_INVALID, "record_invalid"}
    };
    for (size_t i = 0U; i < sizeof files / sizeof files[0]; ++i) {
        const CpRouteRecordState state = parse(files[i].text);
        check(state == files[i].state && is_empty(state)
              && strcmp(cp_route_record_reason(state), files[i].reason) == 0
              && !cp_route_record_can_replace(state), files[i].text);
    }
    check(cp_route_record_can_replace(CP_ROUTE_RECORD_GOOD) && cp_route_record_can_replace(CP_ROUTE_RECORD_NONE)
          && !cp_route_record_can_replace(CP_ROUTE_RECORD_NOT_READ)
          && !cp_route_record_can_replace(CP_ROUTE_RECORD_UNREADABLE)
          && !cp_route_record_can_replace(CP_ROUTE_RECORD_LIMIT), "record: which file can be replaced");
    check(strcmp(cp_route_record_reason(CP_ROUTE_RECORD_NONE), "no_record") == 0
          && cp_route_record_reason(CP_ROUTE_RECORD_GOOD)[0] == '\0'
          && strcmp(cp_route_record_reason(CP_ROUTE_RECORD_LIMIT), "record_too_large") == 0
          && strcmp(cp_route_record_reason((CpRouteRecordState)99), "record_not_read") == 0,
          "record: the reasons");
}

static void test_sizes(void)
{
    static char large[RECORD_CAP];
    size_t used = (size_t)snprintf(large, sizeof large, "%s", HEAD "{\"net\":\"n\",\"request\":{\"pads\":[");
    for (uint32_t i = 0U; i < (uint32_t)CP_ROUTE_MAX_GROUPS + 1U; ++i) {
        used += (size_t)snprintf(&large[used], sizeof large - used, "%s\"P.%u\"", i == 0U ? "" : ",", (unsigned)i);
    }
    (void)snprintf(&large[used], sizeof large - used, "%s", "],\"width\":0,\"min_width\":0,\"layers\":[],"
        "\"no_vias\":true,\"via_in_pad\":false},\"tracks\":[" ONE_TRACK "],\"vias\":[]}]}");
    check(parse(large) == CP_ROUTE_RECORD_INVALID, "record: too many pads");
    char *first = strstr(large, "\"P.0\",");
    (void)memmove(first, first + 6, strlen(first + 6) + 1U);
    check(parse(large) == CP_ROUTE_RECORD_GOOD && record.routes[0].pad_count == (uint32_t)CP_ROUTE_MAX_GROUPS
          && record.routes[0].layer_count == 0U && record.routes[0].width == 0, "record: the largest number of pads");
    /* The memory is one step too small at each place. */
    bool limit = false;
    bool good = false;
    for (size_t size = 0U; size < sizeof space.bytes; size += 64U) {
        const CpRouteMemory memory = {space.bytes, size};
        const CpRouteRecordState state = cp_route_record_parse(&record, GOOD, sizeof GOOD - 1U, "b.kicad_pcb", &memory);
        check(good ? state == CP_ROUTE_RECORD_GOOD
                   : state == CP_ROUTE_RECORD_GOOD || is_empty(CP_ROUTE_RECORD_LIMIT), "record: small memory");
        limit = limit || state == CP_ROUTE_RECORD_LIMIT;
        good = good || state == CP_ROUTE_RECORD_GOOD;
    }
    check(limit && good, "record: a limit of the memory");
    const CpRouteMemory memory = {space.bytes, sizeof space.bytes};
    check(cp_route_record_parse(&record, GOOD, (size_t)CP_ROUTE_RECORD_MAX_BYTES + 1U, "b.kicad_pcb", &memory)
              == CP_ROUTE_RECORD_LIMIT, "record: a file above the limit");
}

/* Put a part of the text many times between two others. */
static size_t repeat(char *out, size_t size, const char *part, uint32_t count)
{
    const size_t length = strlen(part);
    size_t used = 0U;
    for (uint32_t i = 0U; i < count && used + length + 2U < size; ++i) {
        out[used] = ',';
        used += i == 0U ? 0U : 1U;
        (void)memcpy(&out[used], part, length);
        used += length;
    }
    out[used] = '\0';
    return used;
}

/* The largest numbers of layers, routes, objects and names, and one more of each. The memory is that of the
 * comment in route_record.h. */
static void test_counts(void)
{
    enum { FILE_BYTES = 6000000, MEMORY_BYTES = 6 * FILE_BYTES + 1024, LAYERS = 32, PADS_EACH = 63 };
    static const char start[] = "{\"net\":\"n\",\"request\":{\"pads\":[";
    static const char middle[] = "],\"width\":0,\"min_width\":0,\"layers\":[";
    static const char last[] = "],\"no_vias\":true,\"via_in_pad\":true},\"tracks\":[],\"vias\":[";
    static const char via[] = "{\"uuid\":\"" ID("02") "\",\"at\":[0,0],\"size\":2,\"drill\":1}";
    static const struct {
        const char *label;
        uint32_t routes;
        uint32_t names;
        uint32_t layers;
        uint32_t objects;
        CpRouteRecordState state;
    } cases[] = {
        {"record: all layers", 1U, 0U, (uint32_t)LAYERS, 1U, CP_ROUTE_RECORD_GOOD},
        {"record: one layer too many", 1U, 0U, (uint32_t)LAYERS + 1U, 1U, CP_ROUTE_RECORD_INVALID},
        {"record: all routes", (uint32_t)CP_ROUTE_RECORD_MAX_ROUTES, 0U, 0U, 1U, CP_ROUTE_RECORD_GOOD},
        {"record: one route too many", (uint32_t)CP_ROUTE_RECORD_MAX_ROUTES + 1U, 0U, 0U, 1U, CP_ROUTE_RECORD_LIMIT},
        {"record: all objects", 1U, 0U, 0U, (uint32_t)CP_ROUTE_RECORD_MAX_OBJECTS, CP_ROUTE_RECORD_GOOD},
        {"record: one object too many", 1U, 0U, 0U, (uint32_t)CP_ROUTE_RECORD_MAX_OBJECTS + 1U, CP_ROUTE_RECORD_LIMIT},
        /* 1,024 routes with 64 names, and then one more route with one name. */
        {"record: all names", 1024U, (uint32_t)PADS_EACH, 1U, 1U, CP_ROUTE_RECORD_GOOD},
        {"record: one name too many", 1024U, (uint32_t)PADS_EACH, 1U, 1U, CP_ROUTE_RECORD_LIMIT}
    };
    const size_t last_case = sizeof cases / sizeof cases[0] - 1U;
    char *const large = malloc((size_t)FILE_BYTES);
    char *const list = malloc((size_t)FILE_BYTES);
    const CpRouteMemory memory = {malloc((size_t)MEMORY_BYTES), (size_t)MEMORY_BYTES};
    char pads[1024];
    char layers[512];
    char route[2048];
    for (size_t i = 0U; large != NULL && list != NULL && memory.bytes != NULL
             && i < sizeof cases / sizeof cases[0]; ++i) {
        (void)repeat(pads, sizeof pads, "\"P.1\"", cases[i].names);
        (void)repeat(layers, sizeof layers, "\"F.Cu\"", cases[i].layers);
        (void)repeat(list, (size_t)FILE_BYTES, via, cases[i].objects);
        size_t used = (size_t)snprintf(large, (size_t)FILE_BYTES, "%s", HEAD);
        (void)snprintf(route, sizeof route, "%s%s%s%s%s", start, pads, middle, layers, last);
        for (uint32_t k = 0U; k < cases[i].routes; ++k) {
            used += (size_t)snprintf(&large[used], (size_t)FILE_BYTES - used, "%s%s%s]}", k == 0U ? "" : ",", route, list);
        }
        if (i == last_case) {
            used += (size_t)snprintf(&large[used], (size_t)FILE_BYTES - used, ",%s%s\"F.Cu\"%s%s]}", start, middle, last, via);
        }
        used += (size_t)snprintf(&large[used], (size_t)FILE_BYTES - used, "]}");
        const CpRouteMemory exact = {memory.bytes, 6U * used + 1024U};
        const CpRouteRecordState state = cp_route_record_parse(&record, large, used, "b.kicad_pcb", &exact);
        check(state == cases[i].state && (state == CP_ROUTE_RECORD_GOOD || is_empty(state)), cases[i].label);
        check(state != CP_ROUTE_RECORD_GOOD || (record.route_count == cases[i].routes
              && record.object_count == cases[i].routes * cases[i].objects
              && record.name_count == cases[i].routes * (cases[i].names + cases[i].layers)), cases[i].label);
    }
    check(large != NULL && list != NULL && memory.bytes != NULL, "record: no memory");
    free(large);
    free(list);
    free(memory.bytes);
    const CpRouteMemory small = {space.bytes, 6U * (sizeof GOOD - 1U) + 1024U};
    check(cp_route_record_parse(&record, GOOD, sizeof GOOD - 1U, "b.kicad_pcb", &small) == CP_ROUTE_RECORD_GOOD,
          "record: the memory for a small file");
}

/* The texts of a new record stay in its memory. */
static void test_texts(void)
{
    enum { LENGTH = 1000, AROUND = 256 };
    const CpRouteMemory memory = {space.bytes, sizeof space.bytes};
    uint32_t count = 0U;
    (void)memset(space.bytes, 0x5A, sizeof space.bytes);
    if (!cp_route_record_init(&record, (size_t)LENGTH, &memory)) {
        check(false, "record: the memory for the texts");
        return;
    }
    const unsigned char *after = (const unsigned char *)&record.text[record.text_capacity];
    const char *first = cp_route_record_text(&record, "first");
    while (count < (uint32_t)LENGTH && cp_route_record_text(&record, "0123456789") != NULL) {
        count++;
    }
    bool good = true;
    for (size_t i = 0U; i < (size_t)AROUND; ++i) {
        good = good && after[i] == 0x5AU;
    }
    check(good && count == ((uint32_t)LENGTH + 1U - 6U) / 11U && record.text_capacity == (size_t)LENGTH + 1U && first != NULL && strcmp(first, "first") == 0,
          "record: a text after the end of the memory");
}

static void test_names(void)
{
    static const char *const bad[] = {"", ".kicad_pcb", "b.kicad_pro", "b.kicad_pcb2"};
    char name[CP_SHEET_FILE_CAP];
    char longest[CP_SHEET_FILE_CAP + 16];
    check(cp_route_record_name("panel.kicad_pcb", name) && strcmp(name, "panel.routes.json") == 0
          && cp_route_record_name("a/b.kicad_pcb", name) && strcmp(name, "a/b.routes.json") == 0,
          "record: the name of the file");
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        check(!cp_route_record_name(bad[i], name) && name[0] == '\0', "record: a wrong name of a board");
    }
    (void)memset(longest, 'x', sizeof longest);
    (void)memcpy(&longest[(size_t)CP_SHEET_FILE_CAP - 11U], ".kicad_pcb", 11U);
    check(!cp_route_record_name(longest, name) && name[0] == '\0', "record: a name without space for its end");
}

void test_records(void)
{
    test_good();
    test_strict();
    test_members();
    test_versions();
    test_sizes();
    test_counts();
    test_texts();
    test_names();
}
