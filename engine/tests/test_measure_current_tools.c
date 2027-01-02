#include "test_measure_current.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Shared parts of the tests for the current and for the heat. */

enum {
    ITEMS = 128,
    PAD_CAP = 160
};

CpBoardPoint ct_at(double x, double y)
{
    const CpBoardPoint point = {(int32_t)lround(x * 1e6), (int32_t)lround(y * 1e6)};
    return point;
}

CpBoardBox ct_box(double left, double top, double right, double bottom)
{
    const CpBoardBox box = {ct_at(left, top), ct_at(right, bottom)};
    return box;
}

static double mm(int64_t nm)
{
    return (double)nm / 1e6;
}

/* ---- Parts ------------------------------------------------------------------------- */

static void one_pad(const char *name, CpBoardPoint at, const char *pad, const char *net)
{
    mt_add("(footprint \"T:P1\" (layer \"F.Cu\") (uuid %s) (at %.6f %.6f)\n"
           "(property \"Reference\" \"%s\" (at 0 0) (layer \"F.SilkS\"))\n"
           "(pad \"1\" %s (net \"%s\") (uuid %s_1)))\n",
           name, mm(at.x), mm(at.y), name, pad, net, name);
}

void ct_part(const char *name, CpBoardPoint at, CpBoardPoint size, const char *net)
{
    char pad[PAD_CAP];
    (void)snprintf(pad, sizeof pad,
                   "smd rect (at 0 0) (size %.6f %.6f) (layers \"F.Cu\" \"F.Mask\")",
                   mm(size.x), mm(size.y));
    one_pad(name, at, pad, net);
}

void ct_plated(const char *name, CpBoardPoint at, double size, const char *net)
{
    char pad[PAD_CAP];
    (void)snprintf(pad, sizeof pad, "thru_hole circle (at 0 0) (size %.6f %.6f) (drill %.6f)"
                   " (layers \"*.Cu\" \"*.Mask\")", size, size, 0.5 * size);
    one_pad(name, at, pad, net);
}

/* ---- Tracks and vias ------------------------------------------------------------------ */

/* to and layer belong to a track. */
typedef struct {
    char name[16];
    const char *layer;
    const char *net;
    CpBoardPoint at;
    CpBoardPoint to;
    int32_t width;
} Item;

static Item items[ITEMS];
static size_t count = 0U;
static const char *next_net = "VIN";

void ct_clear(void)
{
    count = 0U;
    next_net = "VIN";
}

void ct_net(const char *net)
{
    next_net = net;
}

static void add(const char *name, Item item)
{
    if (count < (size_t)ITEMS) {
        items[count] = item;
        items[count].net = next_net;
        (void)snprintf(items[count].name, sizeof items[count].name, "%s", name);
        count++;
    }
}

void ct_track(const char *name, const char *layer, CpBoardPoint from, CpBoardPoint to,
              double width)
{
    const Item item = {.layer = layer, .at = from, .to = to,
                       .width = (int32_t)lround(width * 1e6)};
    add(name, item);
}

void ct_via(const char *name, CpBoardPoint at)
{
    const Item item = {.layer = NULL, .at = at, .width = 600 * UM};
    add(name, item);
}

void ct_write(void)
{
    for (size_t i = 0U; i < count; ++i) {
        const Item *item = &items[i];
        if (item->layer == NULL) {
            mt_via(item->name, item->at, item->net);
        } else {
            mt_add("(segment (start %.6f %.6f) (end %.6f %.6f) (width %.6f) (layer \"%s\")"
                   " (net \"%s\") (uuid %s))\n", mm(item->at.x), mm(item->at.y), mm(item->to.x),
                   mm(item->to.y), mm(item->width), item->layer, item->net, item->name);
        }
    }
}

/* ---- The edits of a fix ------------------------------------------------------------------ */

/* The number after a name, in the text of one edit. */
static int32_t number_of(const char *edit, const char *name)
{
    const char *at = strstr(edit, name);
    CHECK(at != NULL && at < strchr(edit, '}'), name);
    return at == NULL ? 0 : (int32_t)strtol(at + strlen(name), NULL, 10);
}

static Item *item_of(const char *edit)
{
    static const char start[] = "\"uuid\":\"";
    const char *at = strstr(edit, start);
    for (size_t i = 0U; at != NULL && i < count; ++i) {
        char uuid[CP_OBL_UUID_CAP];
        mt_uuid(items[i].name, strlen(items[i].name), uuid);
        if (strncmp(at + sizeof start - 1U, uuid, strlen(uuid)) == 0) {
            return &items[i];
        }
    }
    return NULL;
}

static bool make_edit(const char *edit, size_t number)
{
    static const char width[] = "{\"edit\":\"set_width\"";
    static const char move[] = "{\"edit\":\"move\"";
    static const char via[] = "{\"edit\":\"create\",\"type\":\"via\",\"net\":\"";
    Item *item = item_of(edit);
    if (strncmp(edit, width, sizeof width - 1U) == 0 && item != NULL) {
        item->width = number_of(edit, "\"width_nm\":");
        return true;
    }
    if (strncmp(edit, move, sizeof move - 1U) == 0 && item != NULL) {
        item->at.x = number_of(edit, "\"x_nm\":");
        item->at.y = number_of(edit, "\"y_nm\":");
        return true;
    }
    if (strncmp(edit, via, sizeof via - 1U) == 0
        && strncmp(edit + sizeof via - 1U, next_net, strlen(next_net)) == 0) {
        char name[16];
        const CpBoardPoint at = {number_of(edit, "\"x_nm\":"), number_of(edit, "\"y_nm\":")};
        CHECK(number_of(edit, "\"size_nm\":") == 600 * UM
              && number_of(edit, "\"drill_nm\":") == 300 * UM, "the size of the new via");
        (void)snprintf(name, sizeof name, "NEW%zu", number);
        ct_via(name, at);
        return true;
    }
    return false;
}

size_t ct_fix(uint32_t number)
{
    static char fix[CP_MEASURE_FIX_CAP];
    size_t edits = 0U;
    (void)snprintf(fix, sizeof fix, "%s", mt_fix(number));
    for (const char *at = strstr(fix, "{\"edit\""); at != NULL; at = strstr(at + 1, "{\"edit\"")) {
        if (!make_edit(at, edits)) {
            return 0U;
        }
        edits++;
    }
    return edits;
}
