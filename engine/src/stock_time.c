#include <time.h>
#include "stock.h"
#include "text.h"

/* Calendar arithmetic for UTC, with integers only. ISO C has no function that
 * converts a UTC date to seconds. */
enum {
    DAY_S = 86400,
    HOUR_S = 3600,
    MINUTE_S = 60,
    FIRST_YEAR = 1970,
    LAST_YEAR = 9999,
    MONTHS = 12,
    TIME_LENGTH = CP_STOCK_TIME_CAP - 1,
    FIELD_COUNT = 6
};

/* 9999-12-31T23:59:59Z */
static const int64_t last_second = INT64_C(253402300799);

static bool leap_year(int year)
{
    return (bool)((year % 4 == 0 && year % 100 != 0) || year % 400 == 0);
}

static int month_days(int year, int month)
{
    static const int days[MONTHS] = {31, 28, 31, 30, 31, 30,
                                     31, 31, 30, 31, 30, 31};
    if (month < 1 || month > (int)MONTHS) {
        return 0;
    }
    return days[month - 1] + (month == 2 && leap_year(year) ? 1 : 0);
}

static int64_t days_before_year(int year)
{
    int64_t past = (int64_t)year - 1;
    int64_t origin = (int64_t)FIRST_YEAR - 1;
    return (past * 365 + past / 4 - past / 100 + past / 400)
        - (origin * 365 + origin / 4 - origin / 100 + origin / 400);
}

/* The form has a digit at each place marked with '0'. */
static bool form_ok(const char *text)
{
    static const char form[] = "0000-00-00T00:00:00Z";
    for (size_t i = 0U; i < (size_t)TIME_LENGTH; ++i) {
        bool digit = (bool)(text[i] >= '0' && text[i] <= '9');
        bool same = (bool)(form[i] == '0' ? digit : text[i] == form[i]);
        if (!same) {
            return false;
        }
    }
    return (bool)(text[TIME_LENGTH] == '\0');
}

typedef struct {
    size_t at;
    size_t len;
} Field;

static const Field fields[FIELD_COUNT] = {{0U, 4U}, {5U, 2U}, {8U, 2U},
                                          {11U, 2U}, {14U, 2U}, {17U, 2U}};

bool cp_stock_time_parse(const char *text, int64_t *seconds)
{
    if (seconds == NULL) {
        return false;
    }
    *seconds = 0;
    if (text == NULL || !form_ok(text)) {
        return false;
    }
    int value[FIELD_COUNT] = {0};
    for (size_t i = 0U; i < (size_t)FIELD_COUNT; ++i) {
        for (size_t k = 0U; k < fields[i].len; ++k) {
            value[i] = value[i] * 10 + (text[fields[i].at + k] - '0');
        }
    }
    if (value[0] < (int)FIRST_YEAR || value[2] < 1
        || value[2] > month_days(value[0], value[1]) || value[3] > 23
        || value[4] > 59 || value[5] > 59) {
        return false;
    }
    int64_t days = days_before_year(value[0]) + value[2] - 1;
    for (int month = 1; month < value[1]; ++month) {
        days += month_days(value[0], month);
    }
    *seconds = days * DAY_S + (int64_t)value[3] * HOUR_S
        + (int64_t)value[4] * MINUTE_S + value[5];
    return true;
}

static void put_field(char *out, const Field *field, int value)
{
    int rest = value;
    for (size_t i = field->len; i > 0U; --i) {
        out[field->at + i - 1U] = (char)('0' + rest % 10);
        rest /= 10;
    }
}

bool cp_stock_time_format(int64_t seconds, char out[CP_STOCK_TIME_CAP])
{
    if (out == NULL) {
        return false;
    }
    out[0] = '\0';
    if (seconds < 0 || seconds > last_second
        || !cp_copy(out, CP_STOCK_TIME_CAP, "0000-00-00T00:00:00Z")) {
        return false;
    }
    int64_t days = seconds / DAY_S;
    int rest = (int)(seconds % DAY_S);
    /* A year has at least 365 days, so the estimate is never too small. The
     * range has 1947 leap days, so at most six steps are necessary. */
    int year = (int)FIRST_YEAR + (int)(days / 365);
    for (int step = 0; step < 6 && days_before_year(year) > days; ++step) {
        year--;
    }
    int day = (int)(days - days_before_year(year));
    int month = 1;
    while (month < (int)MONTHS && day >= month_days(year, month)) {
        day -= month_days(year, month);
        month++;
    }
    const int value[FIELD_COUNT] = {year, month, day + 1, rest / HOUR_S,
                                    rest % HOUR_S / MINUTE_S, rest % MINUTE_S};
    for (size_t i = 0U; i < (size_t)FIELD_COUNT; ++i) {
        put_field(out, &fields[i], value[i]);
    }
    return true;
}

CpStockClock cp_stock_clock_from(int64_t seconds, bool from_argument)
{
    CpStockClock clock;
    clock.known = (bool)(seconds >= 0 && seconds <= last_second);
    clock.from_argument = from_argument;
    clock.seconds = clock.known ? seconds : 0;
    return clock;
}

CpStockClock cp_stock_clock_now(void)
{
    /* On each supported platform, time_t counts the seconds after
     * 1970-01-01T00:00:00Z. A failure is (time_t)-1, which is out of range. */
    return cp_stock_clock_from((int64_t)time(NULL), false);
}

CpStockFreshness cp_stock_freshness(const CpStockClock *clock,
                                    int64_t observed_at,
                                    unsigned max_age_hours, int64_t *age_s)
{
    if (age_s == NULL) {
        return CP_STOCK_TIME_UNKNOWN;
    }
    *age_s = 0;
    if (clock == NULL || !clock->known || observed_at < 0
        || observed_at > last_second || max_age_hours < 1U
        || max_age_hours > (unsigned)CP_STOCK_MAX_AGE_HOURS) {
        return CP_STOCK_TIME_UNKNOWN;
    }
    int64_t age = clock->seconds - observed_at;
    if (age < -(int64_t)CP_STOCK_FUTURE_TOLERANCE_S) {
        return CP_STOCK_TIME_FUTURE;
    }
    *age_s = age > 0 ? age : 0;
    return *age_s > (int64_t)max_age_hours * HOUR_S ? CP_STOCK_TIME_STALE
                                                    : CP_STOCK_TIME_FRESH;
}
