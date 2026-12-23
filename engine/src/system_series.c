#include "system_sim.h"
#include "text.h"

/* The reader of the CSV file of one run. The first line has the quoted names
 * of the variables in any order. Each other line has one decimal per name. */

enum {
    COLUMN_TIME = -1,
    COLUMN_OTHER = -2,
    NUMBER_CAP = 24
};

static CpSystemStep reject(CpSystemSeries *s, const char *text,
                           const char *name)
{
    CpText out;
    cp_text_init(&out, s->detail, sizeof s->detail);
    cp_text_add(&out, "Line ");
    cp_text_uint(&out, (unsigned long long)s->line);
    cp_text_add(&out, " of the series: ");
    cp_text_add(&out, text);
    cp_text_add(&out, name);
    return CP_SYSTEM_INVALID;
}

static char peek(const CpSystemSeries *s)
{
    return (char)(s->at < s->input.len ? s->input.text[s->at] : '\0');
}

/* Read a line end, with or without a carriage return. */
static bool take_line_end(CpSystemSeries *s)
{
    size_t at = s->at;
    if (at < s->input.len && s->input.text[at] == '\r') {
        at++;
    }
    if (at >= s->input.len || s->input.text[at] != '\n') {
        return false;
    }
    s->at = at + 1U;
    s->line++;
    return true;
}

/* Header */

static int column_of(const CpSystemSeries *s, const char *name)
{
    if (cp_text_is(name, "time")) {
        return COLUMN_TIME;
    }
    for (size_t i = 0U; i < s->input.port_count; ++i) {
        if (cp_text_is(s->input.ports[i].variable, name)) {
            return (int)i;
        }
    }
    return COLUMN_OTHER;
}

/* A name that is too long is not the name of a port. */
static bool take_name(CpSystemSeries *s, char out[CP_SYSTEM_VARIABLE_CAP])
{
    if (peek(s) != '"') {
        return false;
    }
    s->at++;
    const size_t start = s->at;
    size_t used = 0U;
    while (s->at < s->input.len && s->input.text[s->at] != '"'
           && s->input.text[s->at] != '\n') {
        if (used + 1U < (size_t)CP_SYSTEM_VARIABLE_CAP) {
            out[used] = s->input.text[s->at];
            used++;
        }
        s->at++;
    }
    out[used] = '\0';
    if (s->at - start != used) {
        out[0] = '\0';
    }
    if (peek(s) != '"') {
        return false;
    }
    s->at++;
    return true;
}

static bool add_column(CpSystemSeries *s, int column)
{
    if (s->column_count >= (size_t)CP_SYSTEM_SERIES_MAX_COLUMNS) {
        return false;
    }
    for (size_t i = 0U; i < s->column_count; ++i) {
        if (column != (int)COLUMN_OTHER && s->columns[i] == column) {
            return false;
        }
    }
    s->columns[s->column_count] = column;
    s->column_count++;
    return true;
}

static bool has_column(const CpSystemSeries *s, int column)
{
    for (size_t i = 0U; i < s->column_count; ++i) {
        if (s->columns[i] == column) {
            return true;
        }
    }
    return false;
}

static bool read_header(CpSystemSeries *s)
{
    char name[CP_SYSTEM_VARIABLE_CAP];
    bool more = true;
    /* add_column limits the number of names. */
    while (more) {
        if (!take_name(s, name) || !add_column(s, column_of(s, name))) {
            (void)reject(s, "the names of the columns are not valid.", "");
            return false;
        }
        more = (bool)(peek(s) == ',');
        if (more) {
            s->at++;
        }
    }
    if (!take_line_end(s)) {
        (void)reject(s, "the names of the columns are not valid.", "");
        return false;
    }
    if (!has_column(s, (int)COLUMN_TIME)) {
        (void)reject(s, "there is no column time.", "");
        return false;
    }
    for (size_t i = 0U; i < s->input.port_count; ++i) {
        if (!has_column(s, (int)i)) {
            (void)reject(s, "there is no column ", s->input.ports[i].variable);
            return false;
        }
    }
    return true;
}

bool cp_system_series_open(CpSystemSeries *series,
                           const CpSystemSeriesInput *input)
{
    if (series == NULL || input == NULL) {
        return false;
    }
    cp_zero_bytes(series, sizeof *series);
    series->input = *input;
    series->line = 1U;
    if (input->text == NULL || input->ports == NULL || input->len == 0U
        || input->port_count > (size_t)CP_SYSTEM_MAX_PORTS
        || input->stop_steps <= 0) {
        (void)cp_copy(series->detail, sizeof series->detail,
                      "The series is empty.");
        return false;
    }
    if (input->len > (size_t)CP_SYSTEM_SERIES_MAX_BYTES) {
        (void)cp_copy(series->detail, sizeof series->detail,
                      "The series is larger than 16 MiB.");
        return false;
    }
    /* A line without an end was not written completely. */
    if (input->text[input->len - 1U] != '\n') {
        (void)cp_copy(series->detail, sizeof series->detail,
                      "The last line of the series is not complete.");
        return false;
    }
    return read_header(series);
}

/* Rows */

static CpSystemStep take_value(CpSystemSeries *s, int column, CpSystemRow *row)
{
    const size_t start = s->at;
    const char *name = "time";
    CpDimension dimension = CP_DIM_TIME;
    int places = 0;
    int64_t value = 0;
    if (column >= 0) {
        name = s->input.ports[column].variable;
        dimension = s->input.ports[column].dimension;
    }
    while (s->at < s->input.len && peek(s) != ',' && peek(s) != '\r'
           && peek(s) != '\n') {
        s->at++;
    }
    (void)cp_sim_places(dimension, &places);
    const CpSimDecimalStatus status = cp_sim_decimal_parse(
        &s->input.text[start], s->at - start, places, &value);
    if (status == CP_SIM_DECIMAL_MALFORMED) {
        return reject(s, "a value is not a finite decimal number. The column is ",
                      column == (int)COLUMN_OTHER ? "not a port." : name);
    }
    if (column == (int)COLUMN_OTHER) {
        return CP_SYSTEM_ITEM;
    }
    if (status != CP_SIM_DECIMAL_OK) {
        return reject(s, "a value is outside the range of the unit. The column is ",
                      name);
    }
    if (column == (int)COLUMN_TIME) {
        row->time = value;
    } else {
        row->values[column] = value;
    }
    return CP_SYSTEM_ITEM;
}

static CpSystemStep take_row(CpSystemSeries *s, CpSystemRow *row)
{
    for (size_t i = 0U; i < s->column_count; ++i) {
        const CpSystemStep step = take_value(s, s->columns[i], row);
        if (step != CP_SYSTEM_ITEM) {
            return step;
        }
        const bool last = (bool)(i + 1U == s->column_count);
        if (last != (bool)(peek(s) != ',')) {
            return reject(s, "the row has another number of values than the first line.",
                          "");
        }
        if (!last) {
            s->at++;
        }
    }
    if (s->rows == 0U && row->time != 0) {
        return reject(s, "the first time is not 0.", "");
    }
    if (s->rows > 0U && row->time < s->last_time) {
        return reject(s, "the time goes back.", "");
    }
    return take_line_end(s) ? CP_SYSTEM_ITEM
        : reject(s, "the end of the row is not valid.", "");
}

/* The text of a time has at most 17 digits. The difference to the exact time is
 * thus below 1 ps plus one part in 10^12. */
int64_t cp_system_time_margin(int64_t time)
{
    static const int64_t part = INT64_C(1000000000000);
    static const int64_t least = INT64_C(1000);
    return least + time / part;
}

static CpSystemStep check_end(CpSystemSeries *s)
{
    const int64_t permitted = cp_system_time_margin(s->input.stop_steps);
    const int64_t difference = s->input.stop_steps - s->last_time;
    if (s->rows > 0U && difference <= permitted && difference >= -permitted) {
        return CP_SYSTEM_DONE;
    }
    char time[CP_SIM_VALUE_CAP];
    (void)cp_sim_value_text(s->last_time, CP_DIM_TIME, time, sizeof time);
    return reject(s, "the series does not end at the stop time. The last time in seconds is ",
                  time);
}

CpSystemStep cp_system_series_next(CpSystemSeries *series, CpSystemRow *row)
{
    if (series == NULL || row == NULL || series->input.text == NULL
        || series->detail[0] != '\0') {
        return CP_SYSTEM_INVALID;
    }
    if (series->at >= series->input.len) {
        return check_end(series);
    }
    if (series->rows >= (size_t)CP_SYSTEM_SERIES_MAX_ROWS) {
        return reject(series, "there are more than 200000 rows.", "");
    }
    const CpSystemStep step = take_row(series, row);
    if (step == CP_SYSTEM_ITEM) {
        series->rows++;
        series->last_time = row->time;
    }
    return step;
}
