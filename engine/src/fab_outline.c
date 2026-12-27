#include "fab.h"
#include "text.h"
#include <math.h>

enum {
    /* KiCad permits this gap between two lines of an outline. */
    JOINT_NM = 10000
};

static bool same(CpGerberPoint left, CpGerberPoint right)
{
    return (bool)(left.x == right.x && left.y == right.y);
}

static bool near(CpGerberPoint left, CpGerberPoint right)
{
    int64_t x = (int64_t)left.x - right.x;
    int64_t y = (int64_t)left.y - right.y;
    return (bool)(x >= -(int64_t)JOINT_NM && x <= (int64_t)JOINT_NM
                  && y >= -(int64_t)JOINT_NM && y <= (int64_t)JOINT_NM);
}

/* KiCad draws a point before a rectangle with round corners. */
static bool drawn_point(const CpGerberObject *object)
{
    return (bool)(object->kind == CP_GERBER_LINE && object->a.x == object->b.x
                  && object->a.y == object->b.y);
}

/* KiCad writes no area and no flash for an outline. */
static bool other_form(const CpGerberObject *object)
{
    return (bool)(object->kind != CP_GERBER_ARC && object->kind != CP_GERBER_LINE);
}

static bool drawn(const CpGerberObject *object)
{
    return (bool)(object->kind == CP_GERBER_ARC
                  || (object->kind == CP_GERBER_LINE && !drawn_point(object)));
}

/* Each end of a line must touch exactly one other end. Both ends of a very
 * short line are near each other, so ends at the same point are enough. */
static void check_end(CpFabWork *work, size_t index, CpGerberPoint at)
{
    size_t joints = 0U;
    size_t exact = 0U;
    for (size_t i = work->outline.first; i < work->outline.end; ++i) {
        const CpGerberObject *object = &work->store.objects[i];
        if (drawn(object)) {
            joints += near(object->a, at) ? 1U : 0U;
            joints += near(object->b, at) ? 1U : 0U;
            exact += same(object->a, at) ? 1U : 0U;
            exact += same(object->b, at) ? 1U : 0U;
        }
    }
    if (joints != 2U && exact != 2U && index < work->outline.end) {
        CpFabFinding finding;
        cp_fab_finding_init(&finding, CP_FAB_EDGE_CLEARANCE, CP_FAB_OPEN_OUTLINE);
        cp_fab_text(finding.object, "outline");
        cp_fab_place(&finding, at);
        cp_fab_fail(&work->results, &finding);
        work->outline_closed = false;
    }
}

static void measure_board(CpFabWork *work)
{
    CpGerberBox box = {INT32_MAX, INT32_MAX, INT32_MIN, INT32_MIN};
    for (size_t i = work->outline.first; i < work->outline.end; ++i) {
        const CpGerberObject *object = &work->store.objects[i];
        for (uint32_t s = 0U; s < object->shapes && drawn(object); ++s) {
            const CpGerberBox *shape = &work->store.shapes[object->shape + s].box;
            box.left = shape->left < box.left ? shape->left : box.left;
            box.right = shape->right > box.right ? shape->right : box.right;
            box.bottom = shape->bottom < box.bottom ? shape->bottom : box.bottom;
            box.top = shape->top > box.top ? shape->top : box.top;
        }
    }
    int32_t width = box.right - box.left;
    int32_t height = box.top - box.bottom;
    CpFabMeasure length = {CP_FAB_BOARD_LENGTH, width > height ? width : height,
                           {box.left, box.top}, "board", ""};
    CpFabMeasure shorter = {CP_FAB_BOARD_WIDTH, width > height ? height : width,
                            {box.left, box.top}, "board", ""};
    cp_fab_count(work, CP_FAB_BOARD_LENGTH, 1U);
    cp_fab_count(work, CP_FAB_BOARD_WIDTH, 1U);
    cp_fab_judge(work, &length);
    cp_fab_judge(work, &shorter);
}

static void block_outline(CpFabWork *work, CpFabCode reason, const char *object)
{
    work->outline.reason = reason;
    cp_fab_block(&work->results, CP_FAB_BOARD_LENGTH, reason, object);
    cp_fab_block(&work->results, CP_FAB_BOARD_WIDTH, reason, object);
    cp_fab_block(&work->results, CP_FAB_EDGE_CLEARANCE, reason, object);
}

void cp_fab_read_outline(CpFabWork *work)
{
    CpFabLayer *outline = &work->outline;
    CpGerberFile facts = {0};
    outline->file = cp_fab_file_find(&work->files, CP_FAB_ROLE_PROFILE, 0U);
    outline->first = work->store.object_count;
    outline->end = outline->first;
    outline->complete = false;
    outline->reason = CP_FAB_BLOCKED_BY_FILE;
    work->outline_closed = false;
    if (outline->file == (size_t)CP_FAB_MAX_FILES
        || !cp_fab_load_gerber(work, outline->file, &facts)) {
        block_outline(work, CP_FAB_BLOCKED_BY_FILE, "outline");
        return;
    }
    outline->end = work->store.object_count;
    if (facts.clear_objects > 0U || facts.negative) {
        block_outline(work, CP_FAB_CLEAR_IMAGE, work->files.files[outline->file].name);
        return;
    }
    if (outline->end - outline->first > (size_t)CP_FAB_MAX_OUTLINE) {
        block_outline(work, CP_FAB_LIMIT_REACHED, "outline");
        return;
    }
    if (outline->end == outline->first) {
        block_outline(work, CP_FAB_NOTHING_EXAMINED, "outline");
        return;
    }
    bool lines = false;
    for (size_t i = outline->first; i < outline->end; ++i) {
        if (other_form(&work->store.objects[i])) {
            block_outline(work, CP_FAB_OUTLINE_FORM, work->files.files[outline->file].name);
            return;
        }
        lines = (bool)(lines || drawn(&work->store.objects[i]));
    }
    outline->complete = true;
    work->outline_closed = true;
    for (size_t i = outline->first; i < outline->end; ++i) {
        const CpGerberObject *object = &work->store.objects[i];
        if (drawn(object)) {
            check_end(work, i, object->b);
        }
        check_end(work, i, object->a);
    }
    if (lines) {
        measure_board(work);
    } else {
        cp_fab_block(&work->results, CP_FAB_BOARD_LENGTH, CP_FAB_OPEN_OUTLINE, "outline");
        cp_fab_block(&work->results, CP_FAB_BOARD_WIDTH, CP_FAB_OPEN_OUTLINE, "outline");
    }
}

/* Read a mask and its legend one after the other, so that one search grid can
 * have both. Only the image of a mask is negative: it has the openings. */
static void read_side(CpFabWork *work, CpFabRole role, CpFabLayer *layer)
{
    CpGerberFile facts = {0};
    bool mask = (bool)(role == CP_FAB_ROLE_MASK_TOP || role == CP_FAB_ROLE_MASK_BOTTOM);
    layer->file = cp_fab_file_find(&work->files, role, 0U);
    layer->first = work->store.object_count;
    layer->end = layer->first;
    bool loaded = (bool)(layer->file != (size_t)CP_FAB_MAX_FILES
                         && cp_fab_load_gerber(work, layer->file, &facts));
    layer->complete = (bool)(loaded && facts.clear_objects == 0U && facts.negative == mask);
    layer->reason = loaded ? CP_FAB_CLEAR_IMAGE : CP_FAB_BLOCKED_BY_FILE;
    layer->end = layer->complete ? work->store.object_count : layer->first;
}

void cp_fab_block_layer(CpFabWork *work, CpFabCheckId check, const CpFabLayer *layer,
                        const char *name)
{
    cp_fab_block(&work->results, check, layer->reason,
                 layer->reason == CP_FAB_CLEAR_IMAGE || layer->reason == CP_FAB_OUTLINE_FORM ? work->files.files[layer->file].name : name);
}

void cp_fab_read_sides(CpFabWork *work)
{
    static const CpFabRole masks[2] = {CP_FAB_ROLE_MASK_TOP, CP_FAB_ROLE_MASK_BOTTOM};
    static const CpFabRole silks[2] = {CP_FAB_ROLE_SILK_TOP, CP_FAB_ROLE_SILK_BOTTOM};
    static const CpFabRole pastes[2] = {CP_FAB_ROLE_PASTE_TOP, CP_FAB_ROLE_PASTE_BOTTOM};
    for (size_t i = 0U; i < 2U; ++i) {
        read_side(work, masks[i], &work->masks[i]);
        read_side(work, silks[i], &work->silks[i]);
        read_side(work, pastes[i], &work->pastes[i]);
    }
}
