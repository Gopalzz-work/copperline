#include "gerber_read.h"
#include "gerber_macro.h"
#include "status.h"
#include "text.h"
#include <math.h>

enum {
    NAME_CAP = 256
};

typedef struct {
    size_t start;
    size_t len;
    size_t line;
    bool extended;
} Statement;

typedef struct {
    const char *text;
    size_t len;
    size_t pos;
    size_t line;
    bool extended;
    uint32_t tag;
    CpGerberTables *tables;
    CpGerberStore *store;
    CpGerberFile *file;
    CpGerberError *error;
    unsigned decimals;
    bool has_format;
    bool has_unit;
    bool has_polarity;
    bool inches;
    bool clear;
    bool region;
    bool contour;
    bool multi_quadrant;
    bool ended;
    int mode;
    CpGerberPoint at;
    const CpGerberAperture *aperture;
    CpGerberFunction function;
    uint32_t net;
    uint32_t part;
    uint32_t pin;
} Reader;

/* The coordinates of one operation in nanometres. */
typedef struct {
    CpGerberPoint to;
    double i;
    double j;
    int code;
} Operation;

static bool fail(Reader *r, CpGerberStatus status, const char *message)
{
    if (r->error->status == CP_GERBER_OK) {
        r->error->status = status;
        r->error->line = r->line;
        r->error->message = message;
    }
    return false;
}

static bool bad(Reader *r, const char *message)
{
    return fail(r, CP_GERBER_MALFORMED, message);
}

static bool unknown(Reader *r, const char *message)
{
    return fail(r, CP_GERBER_UNSUPPORTED, message);
}

static bool stored(Reader *r, bool ok)
{
    return ok ? true : fail(r, CP_GERBER_LIMIT,
        "The image is larger than the documented limits.");
}

static bool starts(const char *text, size_t len, const char *prefix)
{
    size_t i = 0U;
    while (prefix[i] != '\0') {
        if (i >= len || text[i] != prefix[i]) {
            return false;
        }
        i++;
    }
    return true;
}

static bool equals(const char *text, size_t len, const char *expected)
{
    size_t i = 0U;
    while (i < len && expected[i] != '\0' && text[i] == expected[i]) {
        i++;
    }
    return (bool)(i == len && expected[i] == '\0');
}

/* Count the lines and percent signs before the next statement. */
static void skip_separators(Reader *r)
{
    while (r->pos < r->len) {
        char c = r->text[r->pos];
        if (c == '\n') {
            r->line++;
        } else if (c == '%') {
            r->extended = (bool)!r->extended;
        } else if (c != '\r' && c != ' ' && c != '\t') {
            return;
        }
        r->pos++;
    }
}

/* Read up to the next asterisk. Return false at the end of the file and after
 * an error. */
static bool next_statement(Reader *r, Statement *out)
{
    skip_separators(r);
    out->start = r->pos;
    out->line = r->line;
    out->extended = r->extended;
    out->len = 0U;
    if (r->pos >= r->len) {
        return false;
    }
    while (r->pos < r->len && r->text[r->pos] != '*') {
        char c = r->text[r->pos];
        if (c == '%' || c == '\0') {
            return bad(r, "A statement has no asterisk at its end.");
        }
        r->line += c == '\n' ? 1U : 0U;
        r->pos++;
    }
    if (r->pos >= r->len) {
        return bad(r, "The file ends in a statement.");
    }
    out->len = r->pos - out->start;
    r->pos++;
    return true;
}

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

static void put_code(CpText *out, unsigned code)
{
    if (code < 0x80U) {
        cp_text_char(out, (char)code);
    } else if (code < 0x800U) {
        cp_text_char(out, (char)(unsigned char)(0xC0U | (code >> 6U)));
        cp_text_char(out, (char)(unsigned char)(0x80U | (code & 0x3FU)));
    } else {
        cp_text_char(out, (char)(unsigned char)(0xE0U | (code >> 12U)));
        cp_text_char(out, (char)(unsigned char)(0x80U | ((code >> 6U) & 0x3FU)));
        cp_text_char(out, (char)(unsigned char)(0x80U | (code & 0x3FU)));
    }
}

/* Copy the attribute field that starts at *pos, up to the next comma. The
 * format writes special characters as \uXXXX. */
static void field(const char *text, size_t len, size_t *pos, CpText *out)
{
    size_t at = *pos;
    while (at < len && text[at] != ',') {
        unsigned code = 0U;
        size_t digits = 0U;
        while (text[at] == '\\' && at + 5U < len && text[at + 1U] == 'u' && digits < 4U
               && hex_digit(text[at + 2U + digits]) >= 0) {
            code = code * 16U + (unsigned)hex_digit(text[at + 2U + digits]);
            digits++;
        }
        if (digits == 4U && code != 0U) {
            put_code(out, code);
            at += 6U;
        } else {
            cp_text_char(out, text[at]);
            at++;
        }
    }
    *pos = at < len ? at + 1U : at;
}

static bool name_field(Reader *r, const Statement *s, size_t *pos, uint32_t *name)
{
    char value[NAME_CAP];
    CpText out;
    cp_text_init(&out, value, sizeof value);
    field(r->text + s->start, s->len, pos, &out);
    if (out.failed) {
        return fail(r, CP_GERBER_LIMIT, "A name is longer than 255 bytes.");
    }
    *name = cp_gerber_name(r->store, value, out.len);
    return stored(r, (bool)!r->store->full);
}

static CpGerberFunction function_of(const char *text, size_t len)
{
    static const struct {
        const char *name;
        CpGerberFunction function;
    } names[] = {{"Conductor", CP_GERBER_FUNCTION_CONDUCTOR},
                 {"ViaPad", CP_GERBER_FUNCTION_VIA_PAD},
                 {"ComponentPad", CP_GERBER_FUNCTION_COMPONENT_PAD},
                 {"SMDPad", CP_GERBER_FUNCTION_SMD_PAD},
                 {"BGAPad", CP_GERBER_FUNCTION_SMD_PAD},
                 {"HeatsinkPad", CP_GERBER_FUNCTION_SMD_PAD},
                 {"TestPad", CP_GERBER_FUNCTION_TEST_PAD},
                 {"ConnectorPad", CP_GERBER_FUNCTION_OTHER_PAD},
                 {"CastellatedPad", CP_GERBER_FUNCTION_OTHER_PAD},
                 {"FiducialPad", CP_GERBER_FUNCTION_OTHER_PAD},
                 {"WasherPad", CP_GERBER_FUNCTION_OTHER_PAD}};
    size_t end = 0U;
    while (end < len && text[end] != ',') {
        end++;
    }
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        if (equals(text, end, names[i].name)) {
            return names[i].function;
        }
    }
    return CP_GERBER_FUNCTION_OTHER;
}

static bool file_attribute(Reader *r, const char *text, size_t len)
{
    static const char function[] = "TF.FileFunction,";
    static const char project[] = "TF.ProjectId,";
    static const char coordinates[] = "TF.SameCoordinates,";
    CpText out;
    size_t skip = 0U;
    if ((starts(text, len, function) && r->file->function[0] != '\0')
        || (starts(text, len, coordinates) && r->file->coordinates[0] != '\0')
        || (starts(text, len, "TF.FilePolarity,") && r->has_polarity)) {
        return bad(r, "The file defines an attribute two times.");
    }
    if (starts(text, len, function)) {
        skip = sizeof function - 1U;
        cp_text_init(&out, r->file->function, sizeof r->file->function);
    } else if (starts(text, len, project)) {
        skip = sizeof project - 1U;
        cp_text_init(&out, r->file->project, sizeof r->file->project);
    } else if (starts(text, len, coordinates)) {
        skip = sizeof coordinates - 1U;
        cp_text_init(&out, r->file->coordinates, sizeof r->file->coordinates);
    } else {
        if (starts(text, len, "TF.FilePolarity,")) {
            r->has_polarity = true;
            r->file->negative = equals(text, len, "TF.FilePolarity,Negative");
        }
        return true;
    }
    for (size_t i = skip; i < len; ++i) {
        cp_text_char(&out, text[i]);
    }
    return out.failed ? bad(r, "A file attribute is too long.") : true;
}

static bool object_attribute(Reader *r, const Statement *s, const char *text)
{
    size_t pos = 5U;
    if (starts(text, s->len, "TO.N,")) {
        return name_field(r, s, &pos, &r->net);
    }
    if (starts(text, s->len, "TO.C,")) {
        return name_field(r, s, &pos, &r->part);
    }
    if (starts(text, s->len, "TO.P,")) {
        return (bool)(name_field(r, s, &pos, &r->part)
                      && name_field(r, s, &pos, &r->pin));
    }
    return true;
}

static void delete_attributes(Reader *r, const char *text, size_t len)
{
    bool all = (bool)(len == 2U);
    if (all || equals(text, len, "TD.AperFunction")) {
        r->function = CP_GERBER_FUNCTION_NONE;
    }
    if (all || equals(text, len, "TD.N")) {
        r->net = 0U;
    }
    if (all || equals(text, len, "TD.P")) {
        r->pin = 0U;
    }
    if (all || equals(text, len, "TD.C")) {
        r->part = 0U;
    }
}

static bool format(Reader *r, const char *text, size_t len)
{
    /* FSLAX46Y46: absolute coordinates without leading zeros. */
    bool ok = (bool)(len == 10U && starts(text, len, "FSLAX") && text[7] == 'Y'
        && text[5] == text[8] && text[6] == text[9]);
    if (!ok || text[6] < '3' || text[6] > '6') {
        return unknown(r, "The coordinate format must be FSLAX with 3 to 6 decimals.");
    }
    r->decimals = (unsigned)(text[6] - '0');
    r->has_format = true;
    r->file->decimals = r->decimals;
    return true;
}

static CpGerberStatus standard_shape(Reader *r, char name, const CpGerberParams *p,
                                     int32_t *width)
{
    int32_t size[2] = {0, 0};
    CpGerberPoint corner[4];
    bool ok = (bool)(p->count > 0U
        && cp_gerber_to_nm((double)p->values[0], r->inches, &size[0])
        && cp_gerber_to_nm((double)p->values[p->count > 1U ? 1U : 0U], r->inches, &size[1]));
    if (!ok || size[0] < 0 || size[1] < 0) {
        return CP_GERBER_MALFORMED;
    }
    if (p->count != (name == 'C' ? 1U : 2U)) {
        return CP_GERBER_UNSUPPORTED;
    }
    *width = size[0] < size[1] ? size[0] : size[1];
    int32_t half_x = size[0] / 2;
    int32_t half_y = size[1] / 2;
    if (name == 'R') {
        const CpGerberPoint corners[4] = {{-half_x, -half_y}, {half_x, -half_y},
                                          {half_x, half_y}, {-half_x, half_y}};
        ok = cp_gerber_add_shape(r->store, true, 0);
        for (size_t i = 0U; i < 4U && ok; ++i) {
            ok = cp_gerber_add_point(r->store, corners[i]);
        }
        return ok ? CP_GERBER_OK : CP_GERBER_LIMIT;
    }
    int32_t radius = *width / 2;
    corner[0].x = radius - half_x;
    corner[0].y = radius - half_y;
    corner[1].x = half_x - radius;
    corner[1].y = half_y - radius;
    ok = (bool)(cp_gerber_add_shape(r->store, false, radius)
                && cp_gerber_add_point(r->store, corner[0]));
    if (ok && (corner[0].x != corner[1].x || corner[0].y != corner[1].y)) {
        ok = cp_gerber_add_point(r->store, corner[1]);
    }
    return ok ? CP_GERBER_OK : CP_GERBER_LIMIT;
}

static const CpGerberMacro *find_macro(const Reader *r, const char *name, size_t len)
{
    for (size_t i = 0U; i < r->tables->macro_count; ++i) {
        const CpGerberMacro *macro = &r->tables->macros[i];
        bool same = (bool)(macro->name_len == len);
        for (size_t k = 0U; k < len && same; ++k) {
            same = (bool)(r->text[macro->name + k] == name[k]);
        }
        if (same) {
            return macro;
        }
    }
    return NULL;
}

static bool parameters(const char *text, size_t len, CpGerberParams *out)
{
    size_t start = 0U;
    out->count = 0U;
    for (size_t i = 0U; i <= len && len > 0U; ++i) {
        if (i < len && text[i] != 'X') {
            continue;
        }
        if (out->count >= (size_t)CP_GERBER_MAX_PARAMS
            || !cp_gerber_decimal(text + start, i - start, &out->values[out->count])) {
            return false;
        }
        out->count++;
        start = i + 1U;
    }
    return true;
}

/* The list of the apertures has no order, so each search can go through all. */
static bool search_apertures(Reader *r)
{
    return cp_gerber_read_step(r->store, r->tables->aperture_count + 1U) ? true
        : fail(r, CP_GERBER_LIMIT, "The files select their apertures too often.");
}

static CpGerberAperture *find_aperture(const Reader *r, uint32_t number)
{
    for (size_t i = 0U; i < r->tables->aperture_count; ++i) {
        if (r->tables->apertures[i].number == number) {
            return &r->tables->apertures[i];
        }
    }
    return NULL;
}

/* Read a whole number at *pos. */
static bool whole(const char *text, size_t len, size_t *pos, int64_t *value)
{
    bool negative = (bool)(*pos < len && text[*pos] == '-');
    size_t at = *pos;
    if (at < len && (text[at] == '-' || text[at] == '+')) {
        at++;
    }
    size_t first = at;
    int64_t result = 0;
    while (at < len && text[at] >= '0' && text[at] <= '9') {
        if (result > INT64_MAX / 1000000) {
            return false;
        }
        result = result * 10 + (text[at] - '0');
        at++;
    }
    *pos = at;
    *value = negative ? -result : result;
    return (bool)(at > first);
}

static bool add_aperture(Reader *r, const char *text, size_t len)
{
    size_t pos = 3U;
    int64_t number = 0;
    CpGerberParams params;
    CpGerberTables *t = r->tables;
    if (!r->has_unit || !whole(text, len, &pos, &number) || number < 10
        || number > INT32_MAX || find_aperture(r, (uint32_t)number) != NULL) {
        return bad(r, "An aperture definition is not valid.");
    }
    size_t name = pos;
    while (pos < len && text[pos] != ',') {
        pos++;
    }
    size_t name_len = pos - name;
    size_t rest = pos < len ? pos + 1U : pos;
    if (name_len == 0U || !parameters(text + rest, len - rest, &params)) {
        return bad(r, "An aperture has a parameter that is not valid.");
    }
    if (t->aperture_count >= (size_t)CP_GERBER_MAX_APERTURES) {
        return fail(r, CP_GERBER_LIMIT, "The file has too many apertures.");
    }
    CpGerberAperture *a = &t->apertures[t->aperture_count];
    a->number = (uint32_t)number;
    a->shape = (uint32_t)r->store->shape_count;
    a->width = 0;
    a->function = r->function;
    a->circle = (bool)(name_len == 1U && text[name] == 'C');
    CpGerberStatus status = CP_GERBER_UNSUPPORTED;
    const CpGerberMacro *macro = find_macro(r, text + name, name_len);
    cp_gerber_end_object(r->store);
    if (macro != NULL) {
        status = cp_gerber_macro_shapes(r->store, r->text + macro->body,
                                        macro->body_len, &params, r->inches);
    } else if (name_len == 1U && (a->circle || text[name] == 'R' || text[name] == 'O')) {
        status = standard_shape(r, text[name], &params, &a->width);
    }
    a->shapes = (uint32_t)r->store->shape_count - a->shape;
    t->aperture_count++;
    if (status == CP_GERBER_LIMIT) {
        return stored(r, false);
    }
    return status == CP_GERBER_OK ? true
        : fail(r, status, "An aperture has a shape that is not supported or not valid.");
}

/* Keep the position of the macro. Its statements end at the percent sign. */
static bool add_macro(Reader *r, const Statement *s)
{
    CpGerberTables *t = r->tables;
    size_t body = r->pos;
    while (r->pos < r->len && r->text[r->pos] != '%') {
        r->line += r->text[r->pos] == '\n' ? 1U : 0U;
        r->pos++;
    }
    if (r->pos >= r->len || s->len < 3U || s->len > (size_t)NAME_CAP
        || find_macro(r, r->text + s->start + 2U, s->len - 2U) != NULL) {
        return bad(r, "An aperture macro is not valid.");
    }
    if (t->macro_count >= (size_t)CP_GERBER_MAX_MACROS) {
        return fail(r, CP_GERBER_LIMIT, "The file has too many aperture macros.");
    }
    CpGerberMacro *macro = &t->macros[t->macro_count];
    macro->name = s->start + 2U;
    macro->name_len = s->len - 2U;
    macro->body = body;
    macro->body_len = r->pos - body;
    t->macro_count++;
    return true;
}

static bool set_unit(Reader *r, bool inches)
{
    if (r->has_unit && r->inches != inches) {
        return unknown(r, "The file changes its unit.");
    }
    r->inches = inches;
    r->has_unit = true;
    return true;
}

static bool extended(Reader *r, const Statement *s)
{
    const char *text = r->text + s->start;
    if (starts(text, s->len, "FS")) {
        return format(r, text, s->len);
    }
    if (starts(text, s->len, "TF")) {
        return file_attribute(r, text, s->len);
    }
    if (starts(text, s->len, "TA.AperFunction,")) {
        r->function = function_of(text + 16U, s->len - 16U);
        return true;
    }
    if (starts(text, s->len, "TA")) {
        return true;
    }
    if (starts(text, s->len, "TO")) {
        return object_attribute(r, s, text);
    }
    if (starts(text, s->len, "TD")) {
        delete_attributes(r, text, s->len);
        return true;
    }
    if (starts(text, s->len, "AM")) {
        return add_macro(r, s);
    }
    if (starts(text, s->len, "ADD")) {
        return add_aperture(r, text, s->len);
    }
    if (equals(text, s->len, "MOMM") || equals(text, s->len, "MOIN")) {
        return set_unit(r, (bool)(text[2] == 'I'));
    }
    if (equals(text, s->len, "LPD") || equals(text, s->len, "LPC")) {
        r->clear = (bool)(text[2] == 'C');
        return true;
    }
    bool neutral = (bool)(equals(text, s->len, "LMN") || equals(text, s->len, "LR0")
        || equals(text, s->len, "LR0.0") || equals(text, s->len, "LS1")
        || equals(text, s->len, "LS1.0") || equals(text, s->len, "IPPOS"));
    return neutral ? true : unknown(r, "The file has an extended command that is not supported.");
}

/* Add an object for the current aperture. Clear objects are only counted. */
static bool start_object(Reader *r, CpGerberKind kind, CpGerberPoint to)
{
    CpGerberObject object;
    object.kind = kind;
    object.function = kind == CP_GERBER_REGION || r->aperture == NULL
        ? r->function : r->aperture->function;
    object.file = r->tag;
    object.shape = 0U;
    object.shapes = 0U;
    object.a = r->at;
    object.b = to;
    object.width = kind == CP_GERBER_REGION || r->aperture == NULL
        ? 0 : r->aperture->width;
    object.net = r->net;
    object.part = r->part;
    object.pin = r->pin;
    return stored(r, cp_gerber_add_object(r->store, &object));
}

static bool flash(Reader *r, CpGerberPoint to)
{
    CpGerberStore *store = r->store;
    r->at = to;
    if (r->clear) {
        r->file->clear_objects++;
        return true;
    }
    if (r->aperture->shapes == 0U) {
        return bad(r, "An aperture macro has no shape.");
    }
    if (!start_object(r, CP_GERBER_FLASH, to)) {
        return false;
    }
    bool ok = true;
    for (uint32_t i = 0U; i < r->aperture->shapes && ok; ++i) {
        const CpGerberShape from = store->shapes[r->aperture->shape + i];
        ok = cp_gerber_add_shape(store, from.area, from.radius);
        for (uint32_t k = 0U; k < from.count && ok; ++k) {
            CpGerberPoint point = store->points[from.first + k];
            int64_t x = (int64_t)point.x + to.x;
            int64_t y = (int64_t)point.y + to.y;
            ok = (bool)(x >= INT32_MIN && x <= INT32_MAX && y >= INT32_MIN
                        && y <= INT32_MAX);
            point.x = ok ? (int32_t)x : 0;
            point.y = ok ? (int32_t)y : 0;
            ok = (bool)(ok && cp_gerber_add_point(store, point));
        }
    }
    return stored(r, ok);
}

/* Add the segment to the last shape. */
static bool add_segment(Reader *r, const Operation *op)
{
    if (r->mode == 1) {
        return stored(r, cp_gerber_add_point(r->store, op->to));
    }
    CpGerberArc arc;
    arc.start = r->at;
    arc.end = op->to;
    arc.center_x = (double)r->at.x + op->i;
    arc.center_y = (double)r->at.y + op->j;
    arc.clockwise = (bool)(r->mode == 2);
    arc.full = (bool)(r->at.x == op->to.x && r->at.y == op->to.y);
    if (!r->multi_quadrant) {
        return unknown(r, "An arc uses the single quadrant mode.");
    }
    if (!(fabs(op->i) > 0.0) && !(fabs(op->j) > 0.0)) {
        return bad(r, "An arc has no radius.");
    }
    return stored(r, cp_gerber_add_arc(r->store, &arc));
}

static bool draw(Reader *r, const Operation *op)
{
    if (r->clear) {
        r->file->clear_objects++;
        r->at = op->to;
        return true;
    }
    if (!r->region && !r->aperture->circle) {
        return unknown(r, "A line uses an aperture that is not a circle.");
    }
    if (!r->region || !r->contour) {
        CpGerberKind kind = r->mode == 1 ? CP_GERBER_LINE : CP_GERBER_ARC;
        int32_t radius = r->region ? 0 : r->aperture->width / 2;
        bool ok = (bool)(start_object(r, r->region ? CP_GERBER_REGION : kind, op->to)
            && stored(r, (bool)(cp_gerber_add_shape(r->store, r->region, radius)
                                && cp_gerber_add_point(r->store, r->at))));
        if (!ok) {
            return false;
        }
        r->contour = r->region;
    }
    bool dot = (bool)(!r->region && r->mode == 1 && r->at.x == op->to.x
                      && r->at.y == op->to.y);
    bool added = dot ? true : add_segment(r, op);
    r->at = op->to;
    return added;
}

/* A closed contour repeats its first point. Keep each point one time. */
static bool end_contour(Reader *r)
{
    CpGerberStore *store = r->store;
    if (!r->contour) {
        return true;
    }
    r->contour = false;
    CpGerberShape *shape = &store->shapes[store->shape_count - 1U];
    CpGerberPoint first = store->points[shape->first];
    if (shape->count < 4U || first.x != r->at.x || first.y != r->at.y) {
        return bad(r, "The contour of a region is not closed.");
    }
    shape->count--;
    store->point_count--;
    return true;
}

static bool operate(Reader *r, const Operation *op)
{
    if (op->code == 2) {
        bool ok = end_contour(r);
        r->at = op->to;
        return ok;
    }
    if (!r->region && r->aperture == NULL) {
        return bad(r, "No aperture is selected.");
    }
    if (op->code == 1) {
        return draw(r, op);
    }
    return r->region ? bad(r, "A region has a flash.") : flash(r, op->to);
}

/* Convert a number of a coordinate to nanometres or to 0.000001 inch. */
static double scaled(const Reader *r, int64_t value)
{
    double unit = 1.0;
    for (unsigned i = r->decimals; i < 6U; ++i) {
        unit *= 10.0;
    }
    return (double)value * unit;
}

static bool coordinate(Reader *r, const char *text, size_t len, size_t *pos,
                       Operation *op)
{
    char axis = text[*pos];
    int64_t value = 0;
    (*pos)++;
    bool ok = whole(text, len, pos, &value);
    double number = scaled(r, value);
    if (axis == 'X' || axis == 'Y') {
        ok = (bool)(ok && cp_gerber_to_nm(number, r->inches, axis == 'X' ? &op->to.x : &op->to.y));
    } else {
        /* The middle of an arc that is almost straight is far away. */
        double offset = round(r->inches ? number * 25.4 : number);
        ok = (bool)(ok && fabs(offset) <= CP_GERBER_MAX_RADIUS);
        op->i = axis == 'I' ? offset : op->i;
        op->j = axis == 'J' ? offset : op->j;
    }
    return ok ? true : bad(r, "A coordinate is not valid or is above 1 m.");
}

static bool select_aperture(Reader *r, int64_t number)
{
    if (!search_apertures(r)) {
        return false;
    }
    r->aperture = number <= INT32_MAX ? find_aperture(r, (uint32_t)number) : NULL;
    return r->aperture != NULL ? true : bad(r, "An aperture is not defined.");
}

static bool set_mode(Reader *r, int64_t code)
{
    switch (code) {
    case 1:
    case 2:
    case 3:
        r->mode = (int)code;
        return true;
    case 36:
        if (r->region) {
            return bad(r, "A region starts inside another region.");
        }
        r->region = true;
        r->contour = false;
        return true;
    case 37:
        r->region = false;
        return end_contour(r);
    case 74:
    case 75:
        r->multi_quadrant = (bool)(code == 75);
        return true;
    case 54:
    case 90:
        return true;
    case 70:
    case 71:
        return set_unit(r, (bool)(code == 70));
    default:
        return unknown(r, "The file has a G code that is not supported.");
    }
}

static bool has_coordinates(Reader *r)
{
    return r->has_format && r->has_unit
        ? true : bad(r, "A coordinate comes before the format and the unit.");
}

/* Read a function code statement such as G01X100Y200D01. */
static bool function_code(Reader *r, const Statement *s)
{
    const char *text = r->text + s->start;
    size_t pos = 0U;
    Operation op = {r->at, 0.0, 0.0, 0};
    bool moved = false;
    while (pos < s->len) {
        char c = text[pos];
        int64_t code = 0;
        bool axis = (bool)(c == 'X' || c == 'Y' || c == 'I' || c == 'J');
        if (axis && (!has_coordinates(r) || !coordinate(r, text, s->len, &pos, &op))) {
            return false;
        }
        moved = (bool)(moved || axis);
        if (axis) {
            continue;
        }
        pos++;
        if ((c != 'G' && c != 'D') || !whole(text, s->len, &pos, &code) || code < 0) {
            return bad(r, "The file has a word that is not valid.");
        }
        if (c == 'G' && code == 4) {
            return true;
        }
        bool operation = (bool)(c == 'D' && code >= 1 && code <= 3);
        op.code = operation ? (int)code : op.code;
        if (!operation && !(c == 'G' ? set_mode(r, code) : select_aperture(r, code))) {
            return false;
        }
    }
    if (op.code == 0) {
        return moved ? bad(r, "A coordinate has no operation code.") : true;
    }
    return operate(r, &op);
}

static void start_reader(Reader *r)
{
    r->pos = 0U;
    r->line = 1U;
    r->extended = false;
    r->decimals = 6U;
    r->has_format = false;
    r->has_unit = false;
    r->has_polarity = false;
    r->inches = false;
    r->clear = false;
    r->region = false;
    r->contour = false;
    r->multi_quadrant = false;
    r->ended = false;
    r->mode = 1;
    r->at.x = 0;
    r->at.y = 0;
    r->aperture = NULL;
    r->function = CP_GERBER_FUNCTION_NONE;
    r->net = 0U;
    r->part = 0U;
    r->pin = 0U;
    r->tables->aperture_count = 0U;
    r->tables->macro_count = 0U;
    r->file->function[0] = '\0';
    r->file->project[0] = '\0';
    r->file->coordinates[0] = '\0';
    r->file->negative = false;
    r->file->decimals = r->decimals;
    r->file->clear_objects = 0U;
    r->file->first_object = r->store->object_count;
    r->file->end_object = r->store->object_count;
    r->error->status = CP_GERBER_OK;
    r->error->line = 0U;
    r->error->message = "";
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool cp_gerber_read(const char *text, size_t len, uint32_t tag,
                    CpGerberTables *tables, CpGerberStore *store,
                    CpGerberFile *file, CpGerberError *error)
{
    Reader r;
    Statement s;
    r.text = text;
    r.len = len;
    r.tag = tag;
    r.tables = tables;
    r.store = store;
    r.file = file;
    r.error = error;
    start_reader(&r);
    while (!r.ended && next_statement(&r, &s)) {
        if (!s.extended && (equals(text + s.start, s.len, "M02")
                            || equals(text + s.start, s.len, "M00"))) {
            r.ended = true;
        } else if (!(s.extended ? extended(&r, &s) : function_code(&r, &s))) {
            break;
        }
    }
    file->end_object = store->object_count;
    cp_gerber_end_object(store);
    skip_separators(&r);
    if (r.ended && r.pos < len) {
        return bad(&r, "The file has data after its end code.");
    }
    if (error->status == CP_GERBER_OK && (!r.ended || r.region)) {
        return bad(&r, "The file has no end code. It can be cut short.");
    }
    if (error->status == CP_GERBER_OK && (!r.has_format || !r.has_unit)) {
        return bad(&r, "The file has no coordinate format or no unit.");
    }
    return (bool)(error->status == CP_GERBER_OK);
}
