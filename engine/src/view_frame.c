#include "view_frame.h"

enum {
    /* The longer side of the map is at most 5/2 of the shorter side. */
    LONG_PART = 5,
    SHORT_PART = 2
};

static const int64_t area_limit = 8589934592LL;

/* Make a range at least as long as wanted, with the same middle. */
static void widen(int64_t *low, int64_t *high, int64_t wanted)
{
    int64_t missing = wanted - (*high - *low);
    if (missing > 0) {
        *low -= missing / 2;
        *high += missing - (missing / 2);
    }
}

static int64_t divide_up(int64_t value, int64_t by)
{
    return (value + by - 1) / by;
}

static bool area_ok(const CpViewArea *area)
{
    return (bool)(area->left >= -area_limit && area->top >= -area_limit
                  && area->right <= area_limit && area->bottom <= area_limit
                  && area->left <= area->right && area->top <= area->bottom);
}

bool cp_view_frame_fit(CpViewFrame *frame, const CpViewArea *wanted, int32_t size)
{
    if (size < CP_VIEW_MIN_SIZE || size > CP_VIEW_MAX_SIZE || !area_ok(wanted)) {
        return false;
    }
    CpViewArea area = *wanted;
    widen(&area.left, &area.right, CP_VIEW_MIN_AREA);
    widen(&area.top, &area.bottom, CP_VIEW_MIN_AREA);
    widen(&area.left, &area.right, divide_up((area.bottom - area.top) * SHORT_PART, LONG_PART));
    widen(&area.top, &area.bottom, divide_up((area.right - area.left) * SHORT_PART, LONG_PART));
    int64_t across = area.right - area.left;
    int64_t down = area.bottom - area.top;
    int64_t map_width = (int64_t)size - CP_VIEW_RULER_WIDTH;
    int64_t map_height = (int64_t)size - CP_VIEW_RULER_HEIGHT - CP_VIEW_LEGEND_HEIGHT;
    /* Use the largest scale that fits, then give the free pixels of the other
     * direction back. */
    if (across * map_height >= down * map_width) {
        map_height = divide_up(down * map_width, across);
    } else {
        map_width = divide_up(across * map_height, down);
        widen(&area.left, &area.right, divide_up(map_width * down, map_height));
        across = area.right - area.left;
    }
    widen(&area.top, &area.bottom, divide_up(map_height * across, map_width));
    frame->area = area;
    frame->map.left = CP_VIEW_RULER_WIDTH;
    frame->map.top = 0;
    frame->map.right = CP_VIEW_RULER_WIDTH + (int32_t)map_width;
    frame->map.bottom = (int32_t)map_height;
    frame->width = frame->map.right;
    frame->height = frame->map.bottom + CP_VIEW_RULER_HEIGHT + CP_VIEW_LEGEND_HEIGHT;
    frame->units = map_width * CP_CANVAS_UNIT;
    frame->span = across;
    return true;
}

/* A distance in units, rounded to the nearest unit. */
static int64_t scaled(const CpViewFrame *frame, int64_t nm)
{
    int64_t product = (nm * frame->units) + (frame->span / 2);
    int64_t result = product / frame->span;
    return (product % frame->span) < 0 ? result - 1 : result;
}

static int32_t limited(int64_t value)
{
    if (value > CP_CANVAS_MAX_COORD) {
        return CP_CANVAS_MAX_COORD;
    }
    return value < -CP_CANVAS_MAX_COORD ? -CP_CANVAS_MAX_COORD : (int32_t)value;
}

CpCanvasPoint cp_view_point(const CpViewFrame *frame, CpBoardPoint point)
{
    int64_t x = scaled(frame, (int64_t)point.x - frame->area.left);
    int64_t y = scaled(frame, (int64_t)point.y - frame->area.top);
    CpCanvasPoint result = {
        limited(x + ((int64_t)frame->map.left * CP_CANVAS_UNIT)),
        limited(y + ((int64_t)frame->map.top * CP_CANVAS_UNIT))
    };
    return result;
}

int32_t cp_view_length(const CpViewFrame *frame, int64_t nm)
{
    if (nm < -area_limit || nm > area_limit) {
        return nm < 0 ? -CP_CANVAS_MAX_COORD : CP_CANVAS_MAX_COORD;
    }
    return limited(scaled(frame, nm));
}

bool cp_view_touches(const CpViewFrame *frame, CpBoardBox box)
{
    return (bool)(box.min.x <= box.max.x && box.min.y <= box.max.y
                  && box.max.x >= frame->area.left && box.min.x <= frame->area.right
                  && box.max.y >= frame->area.top && box.min.y <= frame->area.bottom);
}

static int32_t pixel_down(int32_t units)
{
    int32_t pixel = units / CP_CANVAS_UNIT;
    return (units % CP_CANVAS_UNIT) < 0 ? pixel - 1 : pixel;
}

CpCanvasRect cp_view_pixels(const CpViewFrame *frame, CpBoardBox box)
{
    CpCanvasRect result = {0, 0, 0, 0};
    if (!cp_view_touches(frame, box)) {
        return result;
    }
    CpCanvasPoint low = cp_view_point(frame, box.min);
    CpCanvasPoint high = cp_view_point(frame, box.max);
    result.left = pixel_down(low.x);
    result.top = pixel_down(low.y);
    result.right = pixel_down(high.x) + 1;
    result.bottom = pixel_down(high.y) + 1;
    result.left = result.left < frame->map.left ? frame->map.left : result.left;
    result.top = result.top < frame->map.top ? frame->map.top : result.top;
    result.right = result.right > frame->map.right ? frame->map.right : result.right;
    result.bottom = result.bottom > frame->map.bottom ? frame->map.bottom : result.bottom;
    return result;
}

int64_t cp_view_pixel_pm(const CpViewFrame *frame)
{
    return ((frame->span * CP_CANVAS_UNIT * 1000) + (frame->units / 2)) / frame->units;
}
