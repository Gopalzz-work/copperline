#include "spice_raw.h"
#include <math.h>
#include <stdlib.h>
#include "text.h"

enum { TOKEN_CAP = 64, HEADER_LINES = 64 };

typedef struct {
    const char *text;
    size_t length;
    size_t position;
    char token[TOKEN_CAP];
} Reader;

typedef struct {
    size_t variables;
    size_t points;
    bool complex;
    bool has_flags;
    bool has_variables;
    bool has_points;
    char plot[CP_RAW_NAME_CAP];
} Header;

/* The columns of the request. minus is equal to count if there is none. */
typedef struct {
    size_t count;
    size_t plus;
    size_t minus;
    bool scale;
} Columns;

typedef struct {
    double real;
    double imaginary;
} Number;

/* Lines and tokens */

/* Compare the start of the line. The position moves behind it if it agrees. */
static bool take_text(Reader *r, const char *expected)
{
    size_t i = 0U;
    while (expected[i] != '\0' && r->position + i < r->length
           && r->text[r->position + i] == expected[i]) {
        i++;
    }
    if (expected[i] != '\0') {
        return false;
    }
    r->position += i;
    return true;
}

static bool is_space(char c)
{
    return (bool)(c == ' ' || c == '\t' || c == '\n' || c == '\r');
}

static void skip_line(Reader *r)
{
    while (r->position < r->length && r->text[r->position] != '\n') {
        r->position++;
    }
    r->position += r->position < r->length ? 1U : 0U;
}

static void skip_space(Reader *r)
{
    while (r->position < r->length && is_space(r->text[r->position])) {
        r->position++;
    }
}

static bool next_token(Reader *r)
{
    size_t used = 0U;
    skip_space(r);
    while (r->position < r->length && !is_space(r->text[r->position])) {
        if (used + 1U >= sizeof r->token) {
            return false;
        }
        r->token[used] = r->text[r->position];
        used++;
        r->position++;
    }
    r->token[used] = '\0';
    return (bool)(used > 0U);
}

/* At most nine digits, so that the value cannot overflow. */
static bool read_count(const char *text, size_t *value)
{
    size_t i = 0U;
    *value = 0U;
    while (i < 10U && text[i] >= '0' && text[i] <= '9') {
        *value = *value * 10U + (size_t)(text[i] - '0');
        i++;
    }
    return (bool)(i > 0U && i < 10U && text[i] == '\0');
}

/* Header */

static bool take_count(Reader *r, bool *present, size_t *value)
{
    if (*present || !next_token(r) || !read_count(r->token, value)) {
        return false;
    }
    *present = true;
    skip_line(r);
    return true;
}

static bool take_flags(Reader *r, Header *h)
{
    if (h->has_flags || !next_token(r)) {
        return false;
    }
    h->has_flags = true;
    h->complex = cp_text_is(r->token, "complex");
    skip_line(r);
    return (bool)(h->complex || cp_text_is(r->token, "real"));
}

static bool take_plot(Reader *r, Header *h)
{
    size_t used = 0U;
    while (r->position < r->length && r->text[r->position] != '\n'
           && r->text[r->position] != '\r') {
        if (used + 1U >= sizeof h->plot) {
            return false;
        }
        h->plot[used] = r->text[r->position];
        used++;
        r->position++;
    }
    h->plot[used] = '\0';
    skip_line(r);
    return true;
}

/* Read the lines before the list of the variables. */
static bool read_header(Reader *r, Header *h)
{
    for (unsigned line = 0U; line < (unsigned)HEADER_LINES; ++line) {
        bool good = true;
        if (take_text(r, "Variables:")) {
            return (bool)(h->has_flags && h->has_variables && h->has_points);
        }
        if (take_text(r, "Plotname: ")) {
            good = take_plot(r, h);
        } else if (take_text(r, "Flags:")) {
            good = take_flags(r, h);
        } else if (take_text(r, "No. Variables:")) {
            good = take_count(r, &h->has_variables, &h->variables);
        } else if (take_text(r, "No. Points:")) {
            good = take_count(r, &h->has_points, &h->points);
        } else {
            skip_line(r);
        }
        if (!good) {
            return false;
        }
    }
    return false;
}

static bool header_agrees(const Header *h, CpBenchAnalysis analysis)
{
    static const char *const plots[] = {"Operating Point",
                                        "Transient Analysis", "AC Analysis"};
    return (bool)((size_t)analysis < sizeof plots / sizeof plots[0]
                  && cp_text_is(h->plot, plots[analysis])
                  && h->complex == (bool)(analysis == CP_BENCH_AC)
                  && (analysis != CP_BENCH_OPERATING_POINT || h->points <= 1U));
}

/* Each line has a number, a name and a type. */
static CpRawStatus read_variables(Reader *r, const Header *h,
                                  const CpRawRequest *request, Columns *c)
{
    const char *scale = request->analysis == CP_BENCH_AC ? "frequency" : "time";
    size_t number = 0U;
    c->count = h->variables;
    c->plus = h->variables;
    c->minus = h->variables;
    c->scale = (bool)(request->analysis != CP_BENCH_OPERATING_POINT);
    for (size_t i = 0U; i < h->variables; ++i) {
        if (!next_token(r) || !read_count(r->token, &number) || number != i
            || !next_token(r)
            || (i == 0U && c->scale && !cp_text_is(r->token, scale))) {
            return CP_RAW_MALFORMED;
        }
        c->plus = cp_text_is(r->token, request->plus) ? i : c->plus;
        c->minus = request->minus != NULL
            && cp_text_is(r->token, request->minus) ? i : c->minus;
        skip_line(r);
    }
    return c->plus == c->count
            || (request->minus != NULL && c->minus == c->count)
        ? CP_RAW_MISSING_VARIABLE : CP_RAW_OK;
}

/* Values */

/* Each value that is not finite starts with n or i after its sign: nan, inf
 * and, on Windows, nan(ind). */
static bool is_special(const char *text)
{
    const size_t i = text[0] == '-' || text[0] == '+' ? 1U : 0U;
    const char c = text[i];
    return (bool)(c == 'n' || c == 'N' || c == 'i' || c == 'I');
}

static bool is_decimal(const char *text)
{
    static const char list[] = "0123456789+-.eE";
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        size_t k = 0U;
        while (list[k] != '\0' && list[k] != text[i]) {
            k++;
        }
        if (list[k] == '\0') {
            return false;
        }
    }
    return (bool)(text[0] != '\0');
}

static CpRawStatus read_part(const char *text, double *value)
{
    char *end = NULL;
    *value = 0.0;
    if (is_special(text)) {
        return CP_RAW_NOT_FINITE;
    }
    if (!is_decimal(text)) {
        return CP_RAW_MALFORMED;
    }
    *value = strtod(text, &end);
    if (end == text || end[0] != '\0') {
        return CP_RAW_MALFORMED;
    }
    return isfinite(*value) ? CP_RAW_OK : CP_RAW_NOT_FINITE;
}

/* A complex number has two parts with a comma between them. ngspice does not
 * initialize the imaginary part of the frequency, so it is not used. */
static CpRawStatus read_number(Reader *r, bool complex, bool scale, // NOLINT(bugprone-easily-swappable-parameters)
                               Number *out)
{
    size_t comma = 0U;
    if (!next_token(r)) {
        return CP_RAW_MALFORMED;
    }
    out->imaginary = 0.0;
    while (complex && r->token[comma] != '\0' && r->token[comma] != ',') {
        comma++;
    }
    if (complex && r->token[comma] == '\0') {
        return CP_RAW_MALFORMED;
    }
    if (complex) {
        r->token[comma] = '\0';
    }
    const CpRawStatus status = read_part(r->token, &out->real);
    if (!complex || scale || status != CP_RAW_OK) {
        return status;
    }
    return read_part(&r->token[comma + 1U], &out->imaginary);
}

static CpRawStatus read_point(Reader *r, const Header *h, const Columns *c,
                              CpSpiceWave *wave)
{
    Number values[2] = {{0.0, 0.0}, {0.0, 0.0}};
    size_t number = 0U;
    double x = 0.0;
    if (!next_token(r) || !read_count(r->token, &number)
        || number != wave->count) {
        return CP_RAW_MALFORMED;
    }
    for (size_t i = 0U; i < c->count; ++i) {
        const bool scale = (bool)(i == 0U && c->scale);
        Number value = {0.0, 0.0};
        const CpRawStatus status = read_number(r, h->complex, scale, &value);
        if (status != CP_RAW_OK) {
            return status;
        }
        x = scale ? value.real : x;
        values[0] = i == c->plus ? value : values[0];
        values[1] = i == c->minus ? value : values[1];
    }
    const double real = values[0].real - values[1].real;
    const double y = h->complex
        ? hypot(real, values[0].imaginary - values[1].imaginary) : real;
    if (!isfinite(y)) {
        return CP_RAW_NOT_FINITE;
    }
    if (wave->count > 0U && x < wave->x[wave->count - 1U]) {
        return CP_RAW_MALFORMED;
    }
    wave->x[wave->count] = x;
    wave->y[wave->count] = y;
    wave->count++;
    return CP_RAW_OK;
}

static CpRawStatus read_values(Reader *r, const Header *h, const Columns *c,
                               CpSpiceWave *wave)
{
    if (!next_token(r) || !cp_text_is(r->token, "Values:")) {
        return CP_RAW_MALFORMED;
    }
    for (size_t i = 0U; i < h->points; ++i) {
        const CpRawStatus status = read_point(r, h, c, wave);
        if (status != CP_RAW_OK) {
            wave->count = 0U;
            return status;
        }
    }
    /* A last number without a line end can be a part of the number. */
    const bool ended = (bool)(r->position < r->length);
    skip_space(r);
    if (!ended || r->position != r->length) {
        wave->count = 0U;
        return CP_RAW_MALFORMED;
    }
    return CP_RAW_OK;
}

CpRawStatus cp_spice_raw_read(const char *text, size_t length,
                              const CpRawRequest *request, CpSpiceWave *wave)
{
    if (text == NULL || request == NULL || wave == NULL
        || request->plus == NULL) {
        return CP_RAW_MALFORMED;
    }
    Reader r = {text, length, 0U, {0}};
    Header h = {0U, 0U, false, false, false, false, {0}};
    Columns c = {0U, 0U, 0U, false};
    wave->count = 0U;
    if (!read_header(&r, &h) || !header_agrees(&h, request->analysis)) {
        return CP_RAW_MALFORMED;
    }
    /* ngspice does not write the variables of an analysis without a point. */
    if (h.points == 0U) {
        return CP_RAW_EMPTY;
    }
    if (h.variables > (size_t)CP_RAW_MAX_VARIABLES
        || h.points > (size_t)CP_RAW_MAX_POINTS) {
        return CP_RAW_LIMIT;
    }
    const CpRawStatus status = read_variables(&r, &h, request, &c);
    return status == CP_RAW_OK ? read_values(&r, &h, &c, wave) : status;
}
