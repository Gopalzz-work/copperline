#include "sheet_marks.h"
#include "index_sort.h"
#include "status.h"
#include "text.h"

static const struct {
    const char *word;
    CpMarkKind kind;
    const char *name;
} kinds[CP_MARK_COUNT] = {
    {"symbol", CP_MARK_SYMBOL, "symbol"},
    {"label", CP_MARK_LABEL, "label"},
    {"global_label", CP_MARK_GLOBAL_LABEL, "global label"},
    {"hierarchical_label", CP_MARK_PORT, "hierarchical label"},
    {"netclass_flag", CP_MARK_DIRECTIVE, "directive label"},
    {"sheet", CP_MARK_SHEET, "sheet"},
    /* A pin is not a child of the file. */
    {"", CP_MARK_SHEET_PIN, "sheet pin"},
    {"junction", CP_MARK_JUNCTION, "junction"},
    {"no_connect", CP_MARK_NO_CONNECT, "no-connect mark"},
    {"bus_entry", CP_MARK_BUS_ENTRY, "bus entry"},
    {"wire", CP_MARK_WIRE, "wire"},
    {"bus", CP_MARK_BUS, "bus"},
    {"text", CP_MARK_TEXT, "text"}
};

/* Store a text, and return its offset, or 0 when it does not fit. */
static size_t store(CpMarks *m, const char *text)
{
    size_t length = 0U;
    while (text[length] != '\0') {
        length++;
    }
    if (length + 1U > (size_t)CP_MARKS_TEXT_BYTES - m->text_used) {
        return 0U;
    }
    const size_t at = m->text_used;
    for (size_t i = 0U; i <= length; ++i) {
        m->text[at + i] = text[i];
    }
    m->text_used += length + 1U;
    return at;
}

static CpKlibStatus read_store(CpMarks *m, size_t *out)
{
    char text[CP_MARKS_TEXT_CAP];
    CpKlibStatus status = cp_walk_text(&m->reader, text, sizeof text);
    /* A long comment is known by its position. */
    if (status == CP_KLIB_LIMIT && m->reader.error == CP_SEXPR_OK) {
        return CP_KLIB_OK;
    }
    if (status == CP_KLIB_OK && text[0] != '\0') {
        *out = store(m, text);
        status = *out == 0U ? CP_KLIB_LIMIT : CP_KLIB_OK;
    }
    return status;
}

/* Identifiers. Each group (uuid ...) at any depth is one. */

static CpKlibStatus add_id(CpMarks *m)
{
    if (m->id_count >= (size_t)CP_MARKS_MAX_IDS) {
        return CP_KLIB_LIMIT;
    }
    char text[CP_UUID_CAP];
    CpKlibStatus status = cp_walk_text(&m->reader, text, sizeof text);
    if (status == CP_KLIB_LIMIT && m->reader.error == CP_SEXPR_OK) {
        status = cp_copy(text, sizeof text, "too long") ? CP_KLIB_OK : status;
    }
    if (status == CP_KLIB_OK) {
        m->ids[m->id_count] = store(m, text);
        status = m->ids[m->id_count] == 0U ? CP_KLIB_LIMIT : CP_KLIB_OK;
        m->id_count++;
    }
    return status;
}

static CpKlibStatus read_ids(CpMarks *m, const char *text, size_t length)
{
    CpKlibStatus status = cp_walk_open(&m->reader, text, length, "kicad_sch");
    bool opened = false;
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_TOKENS
                        && status == CP_KLIB_OK && m->reader.depth > 0U; ++i) {
        CpSexprToken token;
        status = cp_walk_next(&m->reader, &token);
        if (status == CP_KLIB_OK && opened
            && token.kind == CP_SEXPR_TOKEN_ATOM
            && cp_sexpr_token_is(&m->reader, &token, "uuid")) {
            status = add_id(m);
        }
        opened = (bool)(token.kind == CP_SEXPR_TOKEN_OPEN);
    }
    return status == CP_KLIB_OK ? cp_walk_close(&m->reader) : status;
}

/* Objects */

static CpMark *add_mark(CpMarks *m, CpMarkKind kind)
{
    if (m->count >= (size_t)CP_MARKS_MAX) {
        return NULL;
    }
    CpMark *mark = &m->marks[m->count];
    cp_zero_bytes(mark, sizeof *mark);
    mark->kind = kind;
    m->count++;
    return mark;
}

/* The angle is optional. The reader stays in or behind the group. */
static CpKlibStatus read_at(CpSexprReader *r, CpMark *mark)
{
    CpKlibStatus status = cp_walk_point(r, &mark->x, &mark->y);
    if (status != CP_KLIB_OK) {
        return status;
    }
    CpSexprReader probe = *r;
    CpSexprToken token;
    status = cp_walk_next(&probe, &token);
    if (status == CP_KLIB_OK && token.kind == CP_SEXPR_TOKEN_ATOM) {
        return cp_walk_length(r, &mark->angle);
    }
    return status;
}

static CpKlibStatus read_points(CpSexprReader *r, CpMark *mark)
{
    char word[CP_WALK_WORD_CAP];
    const unsigned depth = r->depth;
    CpKlibStatus status = CP_KLIB_OK;
    for (unsigned i = 0U; i < 2U && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(r, word);
        if (status == CP_KLIB_OK) {
            status = i == 0U ? cp_walk_point(r, &mark->x, &mark->y)
                             : cp_walk_point(r, &mark->x2, &mark->y2);
        }
        if (status == CP_KLIB_OK) {
            status = cp_walk_skip(r, depth + 1U);
        }
    }
    return status == CP_KLIB_END ? CP_KLIB_MALFORMED : status;
}

static CpKlibStatus read_letter(CpSexprReader *r, char *out)
{
    CpSexprToken token;
    CpKlibStatus status = cp_walk_next(r, &token);
    if (status == CP_KLIB_OK && token.kind == CP_SEXPR_TOKEN_ATOM) {
        *out = r->text[token.start];
    }
    return status;
}

/* The name and the file of a child sheet make its text. */
static CpKlibStatus read_property(CpMarks *m, CpMark *mark)
{
    char name[CP_MARKS_TEXT_CAP];
    CpKlibStatus status = cp_walk_text(&m->reader, name, sizeof name);
    if (status == CP_KLIB_LIMIT && m->reader.error == CP_SEXPR_OK) {
        return CP_KLIB_OK;
    }
    if (status != CP_KLIB_OK || mark->kind != CP_MARK_SHEET
        || (!cp_text_is(name, "Sheetname") && !cp_text_is(name, "Sheet name"))) {
        return status;
    }
    return read_store(m, &mark->text);
}

static CpKlibStatus read_part(CpMarks *m, const char *word, CpMark *mark)
{
    CpSexprReader *r = &m->reader;
    if (cp_text_is(word, "at")) {
        return read_at(r, mark);
    }
    if (cp_text_is(word, "uuid")) {
        return read_store(m, &mark->uuid);
    }
    if (cp_text_is(word, "pts")) {
        return read_points(r, mark);
    }
    if (cp_text_is(word, "size")) {
        return cp_walk_point(r, &mark->x2, &mark->y2);
    }
    if (cp_text_is(word, "lib_id")) {
        return read_store(m, &mark->text);
    }
    if (cp_text_is(word, "mirror")) {
        return read_letter(r, &mark->mirror);
    }
    if (cp_text_is(word, "unit") && mark->kind == CP_MARK_SYMBOL) {
        return cp_walk_version(r, &mark->unit);
    }
    return cp_text_is(word, "property") ? read_property(m, mark) : CP_KLIB_OK;
}

static bool has_leading_text(CpMarkKind kind)
{
    return (bool)(kind == CP_MARK_LABEL || kind == CP_MARK_GLOBAL_LABEL
                  || kind == CP_MARK_PORT || kind == CP_MARK_DIRECTIVE
                  || kind == CP_MARK_TEXT || kind == CP_MARK_SHEET_PIN);
}

/* depth is the depth inside the group of the object. */
static CpKlibStatus read_simple(CpMarks *m, CpMarkKind kind, // NOLINT(bugprone-easily-swappable-parameters)
                                unsigned depth)
{
    char word[CP_WALK_WORD_CAP];
    CpMark *mark = add_mark(m, kind);
    if (mark == NULL) {
        return CP_KLIB_LIMIT;
    }
    CpKlibStatus status = has_leading_text(kind)
        ? read_store(m, &mark->text) : CP_KLIB_OK;
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_TOKENS
                        && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(&m->reader, word);
        if (status == CP_KLIB_END) {
            return CP_KLIB_OK;
        }
        if (status == CP_KLIB_OK) {
            status = read_part(m, word, mark);
        }
        if (status == CP_KLIB_OK) {
            status = cp_walk_skip(&m->reader, depth + 1U);
        }
    }
    return status == CP_KLIB_OK ? CP_KLIB_LIMIT : status;
}

/* The pins of a child sheet are inside its group. */
static CpKlibStatus read_sheet(CpMarks *m, unsigned depth)
{
    char word[CP_WALK_WORD_CAP];
    CpMark *mark = add_mark(m, CP_MARK_SHEET);
    if (mark == NULL) {
        return CP_KLIB_LIMIT;
    }
    CpKlibStatus status = CP_KLIB_OK;
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_TOKENS
                        && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(&m->reader, word);
        if (status == CP_KLIB_END) {
            return CP_KLIB_OK;
        }
        if (status == CP_KLIB_OK && cp_text_is(word, "pin")) {
            status = read_simple(m, CP_MARK_SHEET_PIN, depth + 1U);
        } else if (status == CP_KLIB_OK) {
            status = read_part(m, word, mark);
        }
        if (status == CP_KLIB_OK) {
            status = cp_walk_skip(&m->reader, depth + 1U);
        }
    }
    return status == CP_KLIB_OK ? CP_KLIB_LIMIT : status;
}

static CpKlibStatus read_object(CpMarks *m, const char *word)
{
    const unsigned depth = m->reader.depth;
    for (size_t i = 0U; i < (size_t)CP_MARK_COUNT; ++i) {
        if (cp_text_is(word, kinds[i].word)) {
            return kinds[i].kind == CP_MARK_SHEET
                ? read_sheet(m, depth) : read_simple(m, kinds[i].kind, depth);
        }
    }
    return CP_KLIB_OK;
}

static CpKlibStatus read_objects(CpMarks *m, const char *text, size_t length)
{
    char word[CP_WALK_WORD_CAP];
    CpKlibStatus status = cp_walk_open(&m->reader, text, length, "kicad_sch");
    for (size_t i = 0U; i < (size_t)CP_KLIB_MAX_TOKENS
                        && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(&m->reader, word);
        if (status == CP_KLIB_END) {
            return CP_KLIB_OK;
        }
        if (status == CP_KLIB_OK) {
            status = read_object(m, word);
        }
        if (status == CP_KLIB_OK) {
            status = cp_walk_skip(&m->reader, 2U);
        }
    }
    return status == CP_KLIB_OK ? CP_KLIB_LIMIT : status;
}

/* Orders */

static int by_number(int64_t left, int64_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (left == right) {
        return 0;
    }
    return left < right ? -1 : 1;
}

static bool same_place(const CpMark *left, const CpMark *right)
{
    return (bool)(left->x == right->x && left->y == right->y
                  && left->x2 == right->x2 && left->y2 == right->y2
                  && left->angle == right->angle
                  && left->mirror == right->mirror);
}

/* An object without a UUID is known by its kind, text and position. */
static int compare_marks(const CpMarks *a, const CpMark *left, // NOLINT(bugprone-easily-swappable-parameters)
                         const CpMarks *b, const CpMark *right)
{
    int order = cp_string_compare(&a->text[left->uuid], &b->text[right->uuid]);
    if (order != 0 || left->uuid != 0U) {
        return order;
    }
    order = by_number((int64_t)left->kind, (int64_t)right->kind);
    order = order != 0 ? order : cp_string_compare(&a->text[left->text],
                                                   &b->text[right->text]);
    order = order != 0 ? order : by_number(left->x, right->x);
    order = order != 0 ? order : by_number(left->y, right->y);
    order = order != 0 ? order : by_number(left->x2, right->x2);
    return order != 0 ? order : by_number(left->y2, right->y2);
}

static int order_mark(const void *context, size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpMarks *m = context;
    const int order = compare_marks(m, &m->marks[left], m, &m->marks[right]);
    return order != 0 ? order : by_number((int64_t)left, (int64_t)right);
}

static int order_id(const void *context, size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpMarks *m = context;
    const int order = cp_string_compare(&m->text[m->ids[left]],
                                        &m->text[m->ids[right]]);
    return order != 0 ? order : by_number((int64_t)left, (int64_t)right);
}

CpKlibStatus cp_marks_read(CpMarks *m, const char *text, size_t length)
{
    if (m == NULL || text == NULL) {
        return CP_KLIB_MALFORMED;
    }
    m->count = 0U;
    m->id_count = 0U;
    m->text[0] = '\0';
    m->text_used = 1U;
    CpKlibStatus status = read_ids(m, text, length);
    if (status == CP_KLIB_OK) {
        status = read_objects(m, text, length);
    }
    if (status == CP_KLIB_OK) {
        cp_index_order(m->order, m->count, order_mark, m);
        cp_index_order(m->id_order, m->id_count, order_id, m);
    }
    return status;
}

/* Results */

static const char *id_at(const CpMarks *m, size_t index)
{
    return &m->text[m->ids[m->id_order[index]]];
}

/* Eight, four, four, four and twelve hexadecimal digits. */
static bool is_uuid(const char *text)
{
    for (size_t i = 0U; i < 36U; ++i) {
        const char c = text[i];
        const bool dash = (bool)(i == 8U || i == 13U || i == 18U || i == 23U);
        const bool digit = (bool)((c >= '0' && c <= '9')
            || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'));
        if (dash ? c != '-' : !digit) {
            return false;
        }
    }
    return (bool)(text[36] == '\0');
}

void cp_marks_check(const CpMarks *m, const char *file, // NOLINT(bugprone-easily-swappable-parameters)
                    CpComparison *comparison)
{
    if (m == NULL || file == NULL || comparison == NULL) {
        return;
    }
    comparison->compared[CP_PART_IDENTIFIERS] += m->id_count;
    for (size_t i = 0U; i < m->id_count; ++i) {
        const char *id = id_at(m, i);
        if (!is_uuid(id)) {
            (void)cp_compare_add(comparison, CP_DIFF_ID_INVALID, file, NULL, id);
        }
        if (i > 0U && cp_text_is(id, id_at(m, i - 1U))) {
            (void)cp_compare_add(comparison, CP_DIFF_ID_REPEATED, file, NULL,
                                 id);
        }
    }
}

bool cp_marks_has_id(const CpMarks *m, const char *uuid)
{
    size_t low = 0U;
    size_t high = m->id_count;
    while (low < high) {
        const size_t middle = low + ((high - low) / 2U);
        const int order = cp_string_compare(id_at(m, middle), uuid);
        if (order == 0) {
            return true;
        }
        if (order < 0) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    return false;
}

static void put_length(CpText *out, int64_t value)
{
    const bool negative = (bool)(value < 0);
    const uint64_t size = negative ? (uint64_t)-value : (uint64_t)value;
    uint64_t rest = size % 1000000U;
    cp_text_add(out, negative ? "-" : "");
    cp_text_uint(out, size / 1000000U);
    if (rest > 0U) {
        cp_text_char(out, '.');
    }
    for (uint64_t scale = 100000U; rest > 0U; scale /= 10U) {
        cp_text_uint(out, rest / scale);
        rest %= scale;
    }
}

/* The text and the position, for a person. */
static void describe(const CpMarks *m, const CpMark *mark,
                     char out[CP_COMPARE_TEXT_CAP])
{
    CpText text;
    cp_text_init(&text, out, (size_t)CP_COMPARE_TEXT_CAP);
    cp_text_add(&text, "at ");
    put_length(&text, mark->x);
    cp_text_char(&text, ' ');
    put_length(&text, mark->y);
    if (mark->x2 != 0 || mark->y2 != 0) {
        cp_text_add(&text, " to ");
        put_length(&text, mark->x2);
        cp_text_char(&text, ' ');
        put_length(&text, mark->y2);
    }
    if (mark->angle != 0) {
        cp_text_add(&text, " angle ");
        put_length(&text, mark->angle);
    }
    if (mark->mirror != '\0') {
        cp_text_add(&text, " mirror ");
        cp_text_char(&text, mark->mirror);
    }
    if (mark->text != 0U) {
        cp_text_add(&text, ": ");
        cp_text_add(&text, &m->text[mark->text]);
    }
}

typedef struct {
    const CpMarks *left;
    const CpMarks *right;
    const char *file;
    CpComparison *c;
} MarkCompare;

static bool is_line(const CpMark *mark)
{
    return (bool)(mark->kind == CP_MARK_WIRE || mark->kind == CP_MARK_BUS);
}

/* left or right is NULL when that file does not have the object. A net does
 * not depend on the number of its wires, so a wire has its own kind. */
static void add_difference(const MarkCompare *m, CpDiffKind kind,
                           const CpMark *left, const CpMark *right)
{
    char before[CP_COMPARE_TEXT_CAP] = "";
    char after[CP_COMPARE_TEXT_CAP] = "";
    char subject[CP_COMPARE_TEXT_CAP];
    const CpMark *mark = left != NULL ? left : right;
    CpText text;
    if (left != NULL) {
        describe(m->left, left, before);
    }
    if (right != NULL) {
        describe(m->right, right, after);
    }
    cp_text_init(&text, subject, sizeof subject);
    cp_text_add(&text, kinds[mark->kind].name);
    cp_text_add(&text, " in ");
    cp_text_add(&text, m->file);
    CpDifference *item = cp_compare_add(m->c,
        is_line(mark) ? CP_DIFF_LINES : kind, subject, before, after);
    (void)cp_copy(item->path, sizeof item->path, left != NULL
        ? &m->left->text[left->uuid] : &m->right->text[right->uuid]);
}

static void compare_pair(const MarkCompare *m, const CpMark *left,
                         const CpMark *right)
{
    m->c->compared[CP_PART_PLACEMENT]++;
    if (left->kind != right->kind || left->unit != right->unit
        || !cp_text_is(&m->left->text[left->text],
                       &m->right->text[right->text])) {
        add_difference(m, CP_DIFF_OBJECT_TEXT, left, right);
    } else if (!same_place(left, right)) {
        add_difference(m, CP_DIFF_OBJECT_MOVED, left, right);
    }
}

static void compare_ids(const MarkCompare *m)
{
    size_t i = 0U;
    size_t k = 0U;
    while (i < m->left->id_count || k < m->right->id_count) {
        int order = i < m->left->id_count ? -1 : 1;
        if (i < m->left->id_count && k < m->right->id_count) {
            order = cp_string_compare(id_at(m->left, i), id_at(m->right, k));
        }
        if (order < 0) {
            (void)cp_compare_add(m->c, CP_DIFF_ID_MISSING, m->file,
                                 id_at(m->left, i), NULL);
        } else if (order > 0) {
            (void)cp_compare_add(m->c, CP_DIFF_ID_ADDED, m->file, NULL,
                                 id_at(m->right, k));
        } else {
            m->c->compared[CP_PART_IDENTIFIERS]++;
        }
        i += order <= 0 ? 1U : 0U;
        k += order >= 0 ? 1U : 0U;
    }
}

void cp_marks_compare(const CpMarks *left, const CpMarks *right,
                      const char *file, CpComparison *comparison)
{
    if (left == NULL || right == NULL || file == NULL || comparison == NULL) {
        return;
    }
    const MarkCompare m = {left, right, file, comparison};
    size_t i = 0U;
    size_t k = 0U;
    while (i < left->count || k < right->count) {
        const CpMark *a = i < left->count
            ? &left->marks[left->order[i]] : NULL;
        const CpMark *b = k < right->count
            ? &right->marks[right->order[k]] : NULL;
        int order = a == NULL ? 1 : -1;
        if (a != NULL && b != NULL) {
            order = compare_marks(left, a, right, b);
        }
        if (order == 0) {
            compare_pair(&m, a, b);
        } else if (order < 0) {
            add_difference(&m, CP_DIFF_OBJECT_MISSING, a, NULL);
        } else {
            add_difference(&m, CP_DIFF_OBJECT_EXTRA, NULL, b);
        }
        i += order <= 0 ? 1U : 0U;
        k += order >= 0 ? 1U : 0U;
    }
    compare_ids(&m);
}
