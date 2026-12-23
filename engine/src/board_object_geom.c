#include "board_index.h"
#include "board_number.h"
#include "board_object.h"
#include "text.h"

#include <math.h>

enum {
    ANGLE_DECIMALS = 10,
    ANGLE_DIGITS = 10,
    ANGLE_MAX_TEXT = 40,
    ANGLE_MAX_EXPONENT = 20,
    MAX_DEGREES = 1000000
};

typedef struct {
    uint64_t value;
    int decimals;
    bool point;
    bool digits;
} AngleDigits;

/* More than 10 decimals are cut. KiCad writes at most 10 digits. */
static void add_digit(AngleDigits *digits, char c)
{
    digits->digits = true;
    if (!digits->point || digits->decimals < ANGLE_DECIMALS) {
        digits->value = digits->value * 10U + (uint64_t)(unsigned char)(c - '0');
        digits->decimals += digits->point ? 1 : 0;
    }
}

/* Read the digits before an exponent. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static size_t read_digits(const char *text, size_t start, size_t len,
                          AngleDigits *digits)
{
    size_t i = start;
    while (i < len) {
        char c = text[i];
        if (c == '.' && !digits->point) {
            digits->point = true;
        } else if (c >= '0' && c <= '9') {
            add_digit(digits, c);
        } else {
            break;
        }
        if (digits->value > (uint64_t)MAX_DEGREES * (uint64_t)CP_OBJECT_DEGREE) {
            break;
        }
        i++;
    }
    return i;
}

/* Read an exponent such as "e-05". */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool read_exponent(const char *text, size_t start, size_t len, int *exponent)
{
    size_t i = start + 1U;
    bool negative = (bool)(i < len && text[i] == '-');
    int value = 0;
    if (i < len && (text[i] == '-' || text[i] == '+')) {
        i++;
    }
    if (i >= len) {
        return false;
    }
    for (; i < len; ++i) {
        if (text[i] < '0' || text[i] > '9' || value > ANGLE_MAX_EXPONENT) {
            return false;
        }
        value = value * 10 + (text[i] - '0');
    }
    *exponent = negative ? -value : value;
    return true;
}

/* Scale the digits to units of 1e-10 degrees. */
static bool scale_angle(const AngleDigits *digits, int exponent, uint64_t *units)
{
    const uint64_t limit = (uint64_t)MAX_DEGREES * (uint64_t)CP_OBJECT_DEGREE;
    int power = ANGLE_DECIMALS - digits->decimals + exponent;
    *units = digits->value;
    for (int i = 0; i < power && *units <= limit; ++i) {
        *units *= 10U;
    }
    for (int i = 0; i > power; --i) {
        *units /= 10U;
    }
    return (bool)(*units <= limit);
}

bool cp_object_angle_parse(const char *text, size_t len, int64_t *angle)
{
    AngleDigits digits = {0U, 0, false, false};
    int exponent = 0;
    uint64_t units = 0U;
    if (len == 0U || len > (size_t)ANGLE_MAX_TEXT) {
        return false;
    }
    size_t start = text[0] == '-' ? 1U : 0U;
    size_t i = read_digits(text, start, len, &digits);
    if (i < len && (text[i] == 'e' || text[i] == 'E')) {
        if (!read_exponent(text, i, len, &exponent)) {
            return false;
        }
        i = len;
    }
    if (i != len || !digits.digits || !scale_angle(&digits, exponent, &units)) {
        return false;
    }
    *angle = start == 1U ? -(int64_t)units : (int64_t)units;
    return true;
}

bool cp_object_angle_valid(int64_t angle)
{
    return (bool)(angle >= -CP_OBJECT_TURN && angle <= CP_OBJECT_TURN);
}

int64_t cp_object_angle_turn(int64_t angle)
{
    int64_t rest = angle % CP_OBJECT_TURN;
    return rest < 0 ? rest + CP_OBJECT_TURN : rest;
}

/* KiCad writes an angle below 0.0001 degrees with an exponent, as in 1.5e-05. */
static void add_small_angle(CpText *out, uint64_t units)
{
    uint64_t top = 1U;
    unsigned power = (unsigned)ANGLE_DECIMALS;
    while (units / top >= 10U) {
        top *= 10U;
        power--;
    }
    cp_text_uint(out, units / top);
    uint64_t rest = units % top;
    if (rest > 0U) {
        cp_text_char(out, '.');
    }
    for (uint64_t unit = top / 10U; rest > 0U && unit > 0U; unit /= 10U) {
        cp_text_char(out, (char)('0' + (char)(rest / unit)));
        rest %= unit;
    }
    cp_text_add(out, power < 10U ? "e-0" : "e-");
    cp_text_uint(out, power);
}

void cp_object_angle_add(CpText *out, int64_t angle)
{
    uint64_t units = angle < 0 ? (uint64_t)-angle : (uint64_t)angle;
    /* Keep 10 digits in total: round the last decimals of a large angle. */
    uint64_t step = 1U;
    uint64_t limit = 1U;
    for (int i = 0; i < ANGLE_DIGITS; ++i) {
        limit *= 10U;
    }
    while (units / step >= limit) {
        step *= 10U;
    }
    units = (units + step / 2U) / step * step;
    /* An angle just below one turn can become one turn. */
    units = units == (uint64_t)CP_OBJECT_TURN ? 0U : units;
    if (angle < 0 && units > 0U) {
        cp_text_char(out, '-');
    }
    if (units > 0U && units < (uint64_t)CP_OBJECT_DEGREE / 10000U) {
        add_small_angle(out, units);
        return;
    }
    cp_text_uint(out, units / (uint64_t)CP_OBJECT_DEGREE);
    uint64_t rest = units % (uint64_t)CP_OBJECT_DEGREE;
    if (rest > 0U) {
        cp_text_char(out, '.');
    }
    for (uint64_t unit = (uint64_t)CP_OBJECT_DEGREE / 10U; rest > 0U && unit > 0U;
         unit /= 10U) {
        cp_text_char(out, (char)('0' + (char)(rest / unit)));
        rest %= unit;
    }
}

void cp_object_length_add(CpText *out, int32_t nm)
{
    char number[CP_BOARD_LENGTH_CAP];
    if (nm == 0) {
        cp_text_char(out, '0');
        return;
    }
    if (nm < -CP_BOARD_MAX_NM || !cp_board_length_format(number, nm < 0 ? -nm : nm)) {
        out->failed = true;
        return;
    }
    if (nm < 0) {
        cp_text_char(out, '-');
    }
    cp_text_add(out, number);
}

void cp_object_quoted_add(CpText *out, const char *value)
{
    cp_text_char(out, '"');
    for (size_t i = 0U; value[i] != '\0'; ++i) {
        char c = value[i];
        if (c == '\n' || c == '\r') {
            cp_text_add(out, c == '\n' ? "\\n" : "\\r");
            continue;
        }
        if (c == '"' || c == '\\') {
            cp_text_char(out, '\\');
        }
        cp_text_char(out, c);
    }
    cp_text_char(out, '"');
}

static size_t skip_digits(CpObjectText text, size_t start)
{
    size_t i = start;
    while (i < text.len && text.data[i] >= '0' && text.data[i] <= '9') {
        i++;
    }
    return i;
}

/* cp_board_length_nm needs a text with the form of a number. */
static bool is_number(CpObjectText text)
{
    size_t start = text.len > 0U && text.data[0] == '-' ? 1U : 0U;
    size_t end = skip_digits(text, start);
    size_t digits = end - start;
    if (end < text.len && text.data[end] == '.') {
        start = end + 1U;
        end = skip_digits(text, start);
        digits += end - start;
    }
    if (end < text.len && (text.data[end] == 'e' || text.data[end] == 'E')) {
        start = end + 1U;
        start += start < text.len && (text.data[start] == '-' || text.data[start] == '+')
            ? 1U : 0U;
        end = skip_digits(text, start);
        digits = end > start ? digits : 0U;
    }
    return (bool)(digits > 0U && end == text.len);
}

bool cp_object_length_parse(CpObjectText text, int32_t *nm)
{
    return (bool)(is_number(text) && cp_board_length_nm(text.data, text.len, nm));
}

bool cp_object_length_valid(int32_t nm)
{
    return (bool)(nm >= -CP_BOARD_MAX_NM && nm <= CP_BOARD_MAX_NM);
}

bool cp_object_points_valid(const CpBoardPoint *points, size_t count)
{
    bool valid = true;
    for (size_t i = 0U; i < count; ++i) {
        valid = (bool)(valid && cp_object_length_valid(points[i].x)
                       && cp_object_length_valid(points[i].y));
    }
    return valid;
}

bool cp_object_outline_valid(const CpBoardPoint *points, size_t count, bool closed)
{
    bool valid = (bool)(count > 1U);
    for (size_t i = 0U; valid && i < count; ++i) {
        CpBoardPoint next = points[i + 1U < count ? i + 1U : 0U];
        valid = (bool)(points[i].x != next.x || points[i].y != next.y
                       || (!closed && i + 1U == count));
    }
    return valid;
}

/* The square of the distance. */
static double square(CpBoardPoint a, CpBoardPoint b)
{
    double x = (double)b.x - (double)a.x;
    double y = (double)b.y - (double)a.y;
    return x * x + y * y;
}

/* Twice the area on the right of the way from a to c through b, as a sign. */
int cp_object_direction(CpBoardPoint a, CpBoardPoint b, CpBoardPoint c)
{
    double left = ((double)b.x - (double)a.x) * ((double)c.y - (double)a.y);
    double right = ((double)b.y - (double)a.y) * ((double)c.x - (double)a.x);
    double cross = left - right;
    /* The radius is the product of the three sides divided by twice the cross
     * product. KiCad makes a line of an arc whose radius is more than its largest
     * coordinate. This limit is a little smaller. */
    const double largest = 2.0e9;
    if (square(a, b) * square(b, c) * square(a, c)
        >= 4.0 * largest * largest * cross * cross) {
        return 0;
    }
    return left > right ? 1 : -1;
}

bool cp_object_arc_middle(const CpBoardPoint points[3], CpBoardPoint *middle)
{
    double bx = (double)points[1].x - (double)points[0].x;
    double by = (double)points[1].y - (double)points[0].y;
    double cx = (double)points[2].x - (double)points[0].x;
    double cy = (double)points[2].y - (double)points[0].y;
    double cross = bx * cy - by * cx;
    double chord = sqrt(cx * cx + cy * cy);
    if (cp_object_direction(points[0], points[1], points[2]) == 0) {
        return false;
    }
    /* The center, from the start. The real middle is on a line through the center
     * at a right angle to the chord, on the side of the given point. */
    double x = (cy * (bx * bx + by * by) - by * chord * chord) / (2.0 * cross);
    double y = (bx * chord * chord - cx * (bx * bx + by * by)) / (2.0 * cross);
    double radius = sqrt(x * x + y * y) * (cross > 0.0 ? 1.0 : -1.0);
    x += radius * cy / chord;
    y -= radius * cx / chord;
    double distance = (bx - x) * (bx - x) + (by - y) * (by - y);
    *middle = points[1];
    if (distance <= radius * radius / 4.0) {
        return true;
    }
    return cp_object_add_nm(points[0].x, (int64_t)llround(x), &middle->x)
        && cp_object_add_nm(points[0].y, (int64_t)llround(y), &middle->y);
}

bool cp_object_add_nm(int32_t left, int64_t right, int32_t *sum)
{
    const int64_t limit = (int64_t)CP_BOARD_MAX_NM;
    if (right > 3 * limit || right < -3 * limit) {
        return false;
    }
    int64_t value = (int64_t)left + right;
    if (value > limit || value < -limit) {
        return false;
    }
    *sum = (int32_t)value;
    return true;
}

bool cp_object_motion_point(const CpObjectMotion *motion, CpBoardPoint point,
                            CpBoardPoint *out)
{
    CpBoardPoint relative = {0, 0};
    CpBoardPoint moved = point;
    int64_t angle = cp_object_angle_turn(motion->angle);
    if (motion->mirror
        && !cp_object_add_nm(motion->center.x,
                             (int64_t)motion->center.x - (int64_t)point.x, &moved.x)) {
        return false;
    }
    if (angle != 0) {
        if (!cp_object_add_nm(moved.x, -(int64_t)motion->center.x, &relative.x)
            || !cp_object_add_nm(moved.y, -(int64_t)motion->center.y, &relative.y)) {
            return false;
        }
        relative = cp_board_rotate(relative, (double)angle / (double)CP_OBJECT_DEGREE);
        if (!cp_object_add_nm(motion->center.x, relative.x, &moved.x)
            || !cp_object_add_nm(motion->center.y, relative.y, &moved.y)) {
            return false;
        }
    }
    return (bool)(cp_object_add_nm(moved.x, motion->dx, &out->x)
                  && cp_object_add_nm(moved.y, motion->dy, &out->y));
}

static uint64_t mix(uint64_t value)
{
    value ^= value >> 30U;
    value *= UINT64_C(0xbf58476d1ce4e5b9);
    value ^= value >> 27U;
    value *= UINT64_C(0x94d049bb133111eb);
    return value ^ (value >> 31U);
}

/* The version is 8: a UUID with a meaning that its maker defines. */
void cp_object_uuid_make(char out[CP_OBJECT_UUID_CAP], uint64_t seed,
                         CpObjectText label, size_t number)
{
    static const char digits[] = "0123456789abcdef";
    uint64_t parts[2] = {UINT64_C(14695981039346656037), UINT64_C(9600629759793949339)};
    unsigned char head[16];
    CpText text;
    for (size_t i = 0U; i < 8U; ++i) {
        head[i] = (unsigned char)((seed >> (i * 8U)) & 0xffU);
        head[8U + i] = (unsigned char)(((uint64_t)number >> (i * 8U)) & 0xffU);
    }
    for (size_t i = 0U; i < 2U; ++i) {
        cp_hash_fnv1a_update(&parts[i], head, sizeof head);
        cp_hash_fnv1a_update(&parts[i], (const unsigned char *)label.data, label.len);
        parts[i] = mix(parts[i]);
    }
    parts[0] = (parts[0] & ~UINT64_C(0xf000)) | UINT64_C(0x8000);
    parts[1] = (parts[1] & ~(UINT64_C(3) << 62U)) | (UINT64_C(2) << 62U);
    cp_text_init(&text, out, CP_OBJECT_UUID_CAP);
    for (size_t i = 0U; i < 32U; ++i) {
        if (i == 8U || i == 12U || i == 16U || i == 20U) {
            cp_text_char(&text, '-');
        }
        cp_text_char(&text, digits[(parts[i / 16U] >> ((15U - i % 16U) * 4U)) & 0xfU]);
    }
}
