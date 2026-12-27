#include "gerber_read.h"
#include "gerber_form.h"
#include "gerber_macro.h"
#include "status.h"
#include "text.h"
#include <math.h>

enum {
    NAME_CAP = 256,
    /* KiCad rounds the middle and the ends of an arc, so its radius is not exact. */
    ARC_RADIUS_NM = 1000,
    ARC_HEIGHT_NM = 10000
};

typedef struct {
    size_t start;
    size_t len;
    bool extended;
} Statement;

typedef struct {
    const char *text;
    size_t len;
    size_t pos;
    size_t line;
    uint32_t tag;
    CpGerberTables *tables;
    CpGerberStore *store;
    CpGerberFile *file;
    CpGerberError *error;
    unsigned decimals;
    CpGerberPhase phase;
    bool has_polarity;
    bool clear;
    /* The region has its first line. */
    bool contour;
    bool multi_quadrant;
    /* G01, G02 or G03. */
    CpGerberCommand mode;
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
    bool arc;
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

/* KiCad starts each statement on a new line. */
static void skip_lines(Reader *r)
{
    while (r->pos < r->len && (r->text[r->pos] == '\n' || r->text[r->pos] == '\r')) {
        r->line += r->text[r->pos] == '\n' ? 1U : 0U;
        r->pos++;
    }
}

/* Read up to the next asterisk. An extended statement is between percent signs, and only
 * a macro has more than one statement there. Return false at the end of the file and
 * after an error. */
static bool next_statement(Reader *r, Statement *out)
{
    skip_lines(r);
    out->extended = (bool)(r->pos < r->len && r->text[r->pos] == '%');
    r->pos += out->extended ? 1U : 0U;
    out->start = r->pos;
    out->len = 0U;
    if (r->pos >= r->len) {
        return false;
    }
    while (r->pos < r->len && r->text[r->pos] != '*') {
        char c = r->text[r->pos];
        if (c == '%' || c == '\0' || c == '\n') {
            return bad(r, "A statement has no asterisk at its end.");
        }
        r->pos++;
    }
    if (r->pos >= r->len) {
        return bad(r, "The file ends in a statement.");
    }
    out->len = r->pos - out->start;
    r->pos++;
    if (!out->extended || starts(r->text + out->start, out->len, "AM")) {
        return true;
    }
    if (r->pos >= r->len || r->text[r->pos] != '%') {
        return bad(r, "An extended command has no percent sign at its end.");
    }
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

/* TD deletes all attributes, and TD.AperFunction only one. */
static void delete_attributes(Reader *r, size_t len)
{
    r->function = CP_GERBER_FUNCTION_NONE;
    if (len == 2U) {
        r->net = 0U;
        r->pin = 0U;
        r->part = 0U;
    }
}

static CpGerberStatus standard_shape(Reader *r, char name, const CpGerberParams *p,
                                     int32_t *width)
{
    int32_t size[2] = {0, 0};
    CpGerberPoint corner[4];
    bool ok = (bool)(p->count > 0U
        && cp_gerber_to_nm((double)p->values[0], false, &size[0])
        && cp_gerber_to_nm((double)p->values[p->count > 1U ? 1U : 0U], false, &size[1]));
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
            || !cp_gerber_number(text + start, i - start, &out->values[out->count])) {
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
    at += negative ? 1U : 0U;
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
    if (!whole(text, len, &pos, &number) || number < 10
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
        status = cp_gerber_macro_shapes(r->store, r->text, macro, &params);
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
    size_t end = r->pos;
    r->pos++;
    if (t->macro_count >= (size_t)CP_GERBER_MAX_MACROS) {
        return fail(r, CP_GERBER_LIMIT, "The file has too many aperture macros.");
    }
    CpGerberMacro *macro = &t->macros[t->macro_count];
    macro->name = s->start + 2U;
    macro->name_len = s->len - 2U;
    macro->body = body;
    macro->body_len = end - body;
    if (!cp_gerber_macro_known(r->text, macro)) {
        return unknown(r, "An aperture macro is not one of the macros that KiCad writes.");
    }
    t->macro_count++;
    return true;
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

static bool in_region(const Reader *r)
{
    return (bool)(r->phase == CP_GERBER_PHASE_REGION || r->phase == CP_GERBER_PHASE_CONTOUR);
}

/* Nothing says where such an arc is. KiCad writes one only when the middle is too far away for
 * its numbers. Then the arc is almost a straight line between its ends, and its radius does
 * not matter. */
static bool two_radii(const CpGerberArc *arc)
{
    double from_x = (double)arc->start.x - arc->center_x;
    double from_y = (double)arc->start.y - arc->center_y;
    double to_x = (double)arc->end.x - arc->center_x;
    double to_y = (double)arc->end.y - arc->center_y;
    double radius = hypot(from_x, from_y);
    double other = hypot(to_x, to_y);
    double turn = from_x * to_y - from_y * to_x;
    double chord = hypot(to_x - from_x, to_y - from_y);
    /* The height of a flat arc is its chord multiplied by itself, divided by 8 radii. */
    bool flat = (bool)((arc->clockwise ? turn < 0.0 : turn > 0.0)
                       && chord * chord <= 8.0 * (double)ARC_HEIGHT_NM * fmin(radius, other));
    return (bool)(fabs(radius - other) > (double)ARC_RADIUS_NM && !flat);
}

/* Add the segment to the last shape. */
static bool add_segment(Reader *r, const Operation *op)
{
    if (r->mode == CP_GERBER_CMD_LINEAR) {
        return stored(r, cp_gerber_add_point(r->store, op->to));
    }
    CpGerberArc arc;
    arc.start = r->at;
    arc.end = op->to;
    arc.center_x = (double)r->at.x + op->i;
    arc.center_y = (double)r->at.y + op->j;
    arc.clockwise = (bool)(r->mode == CP_GERBER_CMD_CLOCKWISE);
    arc.full = (bool)(r->at.x == op->to.x && r->at.y == op->to.y);
    if (!r->multi_quadrant) {
        return unknown(r, "An arc uses the single quadrant mode.");
    }
    if (!(fabs(op->i) > 0.0) && !(fabs(op->j) > 0.0)) {
        return bad(r, "An arc has no radius.");
    }
    if (!arc.full && two_radii(&arc)) {
        return unknown(r, "The start and the end of an arc have different distances from its middle.");
    }
    return stored(r, cp_gerber_add_arc(r->store, &arc));
}

static bool draw(Reader *r, const Operation *op)
{
    bool region = in_region(r);
    bool line = (bool)(r->mode == CP_GERBER_CMD_LINEAR);
    if (op->arc == line) {
        return bad(r, "A line has the middle of an arc, or an arc has none.");
    }
    if (r->clear) {
        r->file->clear_objects++;
        r->at = op->to;
        r->contour = false;
        return true;
    }
    if (!region && !r->aperture->circle) {
        return unknown(r, "A line uses an aperture that is not a circle.");
    }
    if (!region || !r->contour) {
        CpGerberKind kind = line ? CP_GERBER_LINE : CP_GERBER_ARC;
        int32_t radius = region ? 0 : r->aperture->width / 2;
        bool ok = (bool)(start_object(r, region ? CP_GERBER_REGION : kind, op->to)
            && stored(r, (bool)(cp_gerber_add_shape(r->store, region, radius)
                                && cp_gerber_add_point(r->store, r->at))));
        if (!ok) {
            return false;
        }
        r->contour = region;
    }
    bool dot = (bool)(!region && line && r->at.x == op->to.x && r->at.y == op->to.y);
    bool added = dot ? true : add_segment(r, op);
    r->at = op->to;
    return added;
}

/* A closed contour repeats its first point. Keep each point one time. */
static bool end_contour(Reader *r)
{
    CpGerberStore *store = r->store;
    if (!r->contour) {
        return r->clear ? true : bad(r, "The contour of a region has no lines.");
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

/* Read one part of an operation, such as X-1200, and convert it to nanometres. */
static bool coordinate(Reader *r, const Statement *s, size_t *pos, char axis, double *nm)
{
    const char *text = r->text + s->start;
    int64_t value = 0;
    if (*pos >= s->len || text[*pos] != axis) {
        return bad(r, "An operation has no X, no Y or another word.");
    }
    (*pos)++;
    if (!whole(text, s->len, pos, &value)) {
        return bad(r, "A coordinate is not valid.");
    }
    *nm = (double)value * (r->decimals == 6U ? 1.0 : 10.0);
    return true;
}

/* Read an operation such as X100Y200D01 or X100Y200I10J0D01. */
static bool operate(Reader *r, const Statement *s, CpGerberCommand command)
{
    const char *text = r->text + s->start;
    size_t pos = 0U;
    double x = 0.0;
    double y = 0.0;
    Operation op = {r->at, 0.0, 0.0, false};
    if (!coordinate(r, s, &pos, 'X', &x) || !coordinate(r, s, &pos, 'Y', &y)) {
        return false;
    }
    op.arc = (bool)(pos < s->len && text[pos] == 'I');
    if (op.arc && (!coordinate(r, s, &pos, 'I', &op.i) || !coordinate(r, s, &pos, 'J', &op.j))) {
        return false;
    }
    /* The middle of an arc that is almost straight is far away. */
    bool ok = (bool)(cp_gerber_to_nm(x, false, &op.to.x) && cp_gerber_to_nm(y, false, &op.to.y)
                     && fabs(op.i) <= CP_GERBER_MAX_RADIUS && fabs(op.j) <= CP_GERBER_MAX_RADIUS);
    if (!ok || pos + 3U != s->len || (op.arc && command != CP_GERBER_CMD_DRAW)) {
        return bad(r, "A coordinate is not valid or is above 1 m.");
    }
    if (command == CP_GERBER_CMD_MOVE) {
        r->at = op.to;
        return true;
    }
    if (!in_region(r) && r->aperture == NULL) {
        return bad(r, "No aperture is selected.");
    }
    return command == CP_GERBER_CMD_DRAW ? draw(r, &op) : flash(r, op.to);
}

static bool select_aperture(Reader *r, const char *text, size_t len)
{
    size_t pos = 1U;
    int64_t number = 0;
    if (!search_apertures(r)) {
        return false;
    }
    bool ok = (bool)(whole(text, len, &pos, &number) && pos == len && number >= 0 && number <= INT32_MAX);
    r->aperture = ok ? find_aperture(r, (uint32_t)number) : NULL;
    return r->aperture != NULL ? true : bad(r, "An aperture is not defined.");
}

static bool attribute(Reader *r, const Statement *s, CpGerberCommand command)
{
    const char *text = r->text + s->start;
    if (command == CP_GERBER_CMD_FILE_ATTRIBUTE) {
        return file_attribute(r, text, s->len);
    }
    if (command == CP_GERBER_CMD_OBJECT_ATTRIBUTE) {
        return object_attribute(r, s, text);
    }
    if (command == CP_GERBER_CMD_APERTURE_ATTRIBUTE) {
        r->function = function_of(text + 16U, s->len - 16U);
    } else {
        delete_attributes(r, s->len);
    }
    return true;
}

/* Do a command that is permitted at this place. */
static bool execute(Reader *r, const Statement *s, CpGerberCommand command)
{
    const char *text = r->text + s->start;
    switch (command) {
    case CP_GERBER_CMD_FORMAT:
        r->decimals = (unsigned)(text[6] - '0');
        r->file->decimals = r->decimals;
        return true;
    case CP_GERBER_CMD_DARK:
    case CP_GERBER_CMD_CLEAR:
        r->clear = (bool)(command == CP_GERBER_CMD_CLEAR);
        return true;
    case CP_GERBER_CMD_MACRO:
        return add_macro(r, s);
    case CP_GERBER_CMD_APERTURE:
        return add_aperture(r, text, s->len);
    case CP_GERBER_CMD_FILE_ATTRIBUTE:
    case CP_GERBER_CMD_APERTURE_ATTRIBUTE:
    case CP_GERBER_CMD_OBJECT_ATTRIBUTE:
    case CP_GERBER_CMD_DELETE_ATTRIBUTE:
        return attribute(r, s, command);
    case CP_GERBER_CMD_SELECT:
        return select_aperture(r, text, s->len);
    case CP_GERBER_CMD_LINEAR:
    case CP_GERBER_CMD_CLOCKWISE:
    case CP_GERBER_CMD_COUNTER_CLOCKWISE:
        r->mode = command;
        return true;
    case CP_GERBER_CMD_MULTI_QUADRANT:
        r->multi_quadrant = true;
        return true;
    case CP_GERBER_CMD_REGION:
        r->contour = false;
        return true;
    case CP_GERBER_CMD_REGION_END:
        return end_contour(r);
    case CP_GERBER_CMD_DRAW:
    case CP_GERBER_CMD_MOVE:
    case CP_GERBER_CMD_FLASH:
        return operate(r, s, command);
    default:
        /* The unit, a comment and the end code have no other effect. */
        return true;
    }
}

/* The phase must change before the command: the first line of a region needs it. */
static bool do_statement(Reader *r, const Statement *s)
{
    CpGerberCommand command = cp_gerber_command(r->text + s->start, s->len, s->extended);
    CpGerberPhase next = cp_gerber_next_phase(r->phase, command);
    if (command == CP_GERBER_CMD_OTHER) {
        return unknown(r, "The file has a command that KiCad does not write.");
    }
    if (next == CP_GERBER_PHASE_REFUSED) {
        return bad(r, "The file has a command at a place where KiCad does not write it.");
    }
    r->phase = next;
    return execute(r, s, command);
}

static void start_reader(Reader *r)
{
    r->pos = 0U;
    r->line = 1U;
    r->decimals = 6U;
    r->phase = CP_GERBER_PHASE_START;
    r->has_polarity = false;
    r->clear = false;
    r->contour = false;
    r->multi_quadrant = false;
    r->mode = CP_GERBER_CMD_LINEAR;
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
    bool ok = true;
    while (ok && r.phase != CP_GERBER_PHASE_END && next_statement(&r, &s)) {
        ok = do_statement(&r, &s);
    }
    file->end_object = store->object_count;
    cp_gerber_end_object(store);
    skip_lines(&r);
    if (ok && r.phase == CP_GERBER_PHASE_END && r.pos < len) {
        return bad(&r, "The file has data after its end code.");
    }
    if (r.phase != CP_GERBER_PHASE_END) {
        return bad(&r, "The file has no end code. It can be cut short.");
    }
    return (bool)(error->status == CP_GERBER_OK);
}
