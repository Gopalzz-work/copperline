#include "review.h"
#include "text.h"

/* A pin index on a sheet is text, so an edit of the circuit can make it wrong.
 * This check compares each row with the netlist of KiCad. It knows the tables
 * that Copperline draws: a heading "Pins of R1", the columns Pin, Function, Net
 * and Goes to, and one line for each pin. A name of several components, as in
 * "Pins of R1/R5", belongs to a sheet that the project uses several times. A
 * long table continues beside the first part, with the four heads again but
 * without the heading. */

enum {
    COLUMN_PIN = 0,
    COLUMN_FUNCTION = 1,
    COLUMN_NET = 2,
    COLUMN_ENDS = 3,
    COLUMNS = 4,
    /* The largest distance between a heading, the heads and the lines. */
    LINE_GAP = 5080000,
    /* The step between two lines of one text, for a size of 1000. */
    LINE_STEP = 1610,
    MAX_BLOCKS = 256,
    MAX_LINES = 1024,
    CELL_CAP = 1024
};

typedef struct {
    CpReview *review;
    const CpRvMap *map;
    size_t file;
    const CpRvItem *heading;
    const char *columns[COLUMNS];
    bool good;
} Index;

static const char title[] = "Pins of ";

static bool starts(const char *text, const char *start)
{
    size_t i = 0U;
    while (start[i] != '\0' && text[i] == start[i]) {
        i++;
    }
    return (bool)(start[i] == '\0');
}

static size_t text_length(const char *text)
{
    size_t length = 0U;
    while (text[length] != '\0') {
        length++;
    }
    return length;
}

static void report(const Index *x, CpRvRule rule, CpRvName other)
{
    const CpRvFinding finding = {rule, x->file, CP_RV_NONE,
        cp_review_keep(x->review, cp_rv_word(x->map, x->heading->uuid)),
        cp_review_object(x->review, x->heading), other, x->heading->x,
        x->heading->y, true};
    cp_review_find(x->review, &finding);
}

/* Table */

/* The nearest text with this word below a place. left is the first place of the
 * line that can have it. */
static const CpRvItem *find_below(const CpRvMap *map, const char *word,
                                  int64_t left, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpRvItem *best = NULL;
    for (size_t i = 0U; i < map->item_count; ++i) {
        const CpRvItem *item = &map->items[i];
        if (item->kind == CP_RV_TEXT && item->x >= left && item->y > y
            && item->y <= y + LINE_GAP
            && (word == NULL ? item->x == left
                             : cp_text_is(cp_rv_word(map, item->name), word))
            && (best == NULL || item->y < best->y
                || (item->y == best->y && item->x < best->x))) {
            best = item;
        }
    }
    return best;
}

static bool is_heading(const CpRvMap *map, const CpRvItem *item)
{
    return (bool)(item->kind == CP_RV_TEXT
                  && starts(cp_rv_word(map, item->name), title));
}

/* The heads of one part of a table are on one line. */
static bool find_heads(const CpRvMap *map, const CpRvItem *first,
                       int64_t places[COLUMNS])
{
    static const char *const heads[COLUMNS] = {"Pin", "Function", "Net",
                                               "Goes to"};
    int64_t left = first->x;
    if (first->kind != CP_RV_TEXT
        || !cp_text_is(cp_rv_word(map, first->name), heads[0])) {
        return false;
    }
    for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
        const CpRvItem *head = find_below(map, heads[i], left, first->y - 1);
        if (head == NULL || head->y != first->y) {
            return false;
        }
        places[i] = head->x;
        left = head->x;
    }
    return true;
}

/* A heading is above its first heads. The other parts are to the right of it or
 * below it, so the nearest heading before them in reading order has them. */
static bool is_nearer(const CpRvItem *heading, const CpRvItem *best,
                      const CpRvItem *head)
{
    const bool same_row = (bool)(head->y - heading->y <= LINE_GAP);
    if (heading->y >= head->y || (same_row && heading->x > head->x)) {
        return false;
    }
    if (best == NULL || heading->y != best->y) {
        return (bool)(best == NULL || heading->y > best->y);
    }
    return (bool)(heading->x > best->x);
}

static const CpRvItem *find_heading(const CpRvMap *map, const CpRvItem *head)
{
    const CpRvItem *best = NULL;
    for (size_t i = 0U; i < map->item_count; ++i) {
        if (is_heading(map, &map->items[i])
            && is_nearer(&map->items[i], best, head)) {
            best = &map->items[i];
        }
    }
    return best;
}

/* The space of a text with several lines. */
static int64_t text_height(const CpRvMap *map, const CpRvItem *item)
{
    const char *text = cp_rv_word(map, item->name);
    int64_t lines = 1;
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        lines += text[i] == '\n' ? 1 : 0;
    }
    return lines * (int64_t)CP_RV_GRID * LINE_STEP / 1000;
}

/* The texts of the columns at one height. An empty column has no text. */
static void find_columns(Index *x, const int64_t places[COLUMNS], int64_t y)
{
    for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
        const CpRvItem *body = find_below(x->map, NULL, places[i], y - 1);
        x->columns[i] = body == NULL || body->y != y ? ""
            : cp_rv_word(x->map, body->name);
    }
}

/* Take one line of a column, without the line feed. */
static bool take_line(const char **rest, char out[CELL_CAP])
{
    size_t length = 0U;
    const char *text = *rest;
    while (text[length] != '\0' && text[length] != '\n') {
        if (length + 1U >= (size_t)CELL_CAP) {
            return false;
        }
        out[length] = text[length];
        length++;
    }
    out[length] = '\0';
    *rest = &text[length + (text[length] == '\n' ? 1U : 0U)];
    return true;
}

/* A row can continue on the next lines, which have no pin number. */
static bool continues(const char *const rest[COLUMNS])
{
    const char *pin = rest[COLUMN_PIN];
    return (bool)(pin[0] == '\n'
                  || (pin[0] == '\0' && (rest[COLUMN_FUNCTION][0] != '\0'
                                         || rest[COLUMN_NET][0] != '\0'
                                         || rest[COLUMN_ENDS][0] != '\0')));
}

static bool add_line(const char **rest, char cell[CELL_CAP])
{
    char more[CELL_CAP];
    if (!take_line(rest, more)) {
        return false;
    }
    const bool space = (bool)(cell[0] != '\0' && more[0] != '\0');
    return (bool)((!space || cp_append(cell, CELL_CAP, " "))
                  && cp_append(cell, CELL_CAP, more));
}

static bool take_row(const char *rest[COLUMNS], char cells[COLUMNS][CELL_CAP])
{
    for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
        if (!take_line(&rest[i], cells[i])) {
            return false;
        }
    }
    bool good = true;
    while (good && continues((const char *const *)rest)) {
        for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
            good = (bool)(good && add_line(&rest[i], cells[i]));
        }
    }
    return good;
}

/* Components */

static size_t find_component(const CpSnapshot *s, const char *reference)
{
    for (size_t i = 0U; i < s->component_count; ++i) {
        if (cp_text_is(cp_snap_text(s, s->components[i].reference),
                       reference)) {
            return i;
        }
    }
    return s->component_count;
}

static size_t find_pin(const CpReview *r, size_t component, const char *number)
{
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    for (size_t k = r->pin_start[component]; k < r->pin_start[component + 1U];
         ++k) {
        const size_t pin = r->pin_order[k];
        if (cp_text_is(cp_snap_text(s, s->pins[pin].number), number)) {
            return pin;
        }
    }
    return s->pin_count;
}

/* Comparison */

static bool is_other_net(const CpSnapshot *s, const char *name)
{
    for (size_t i = 0U; i < s->net_count; ++i) {
        if (cp_text_is(cp_review_net_tail(cp_snap_text(s, s->nets[i].name)),
                       name)) {
            return true;
        }
    }
    return false;
}

/* KiCad names a net after its highest sheet. The index can have the name of
 * another sheet. Such a name is right if a sheet has it and no other net of
 * KiCad has it. The ends of the net decide the rest. */
static bool net_agrees(const CpReview *r, size_t pin, const char *stated)
{
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    const CpSnapNet *net = &s->nets[s->pins[pin].net];
    if (cp_text_is(stated, "not used")) {
        return (bool)(net->pins < 2U && !cp_review_pin_open(r, pin));
    }
    if (cp_text_is(stated, "open")) {
        return cp_review_pin_open(r, pin);
    }
    if (cp_text_is(cp_review_net_tail(cp_snap_text(s, net->name)), stated)) {
        return true;
    }
    return (bool)(!is_other_net(s, stated) && cp_review_names_net(r, stated));
}

/* The text of one end: "U4.10 p3" or "R7.1 p2 (not fitted)". */
static bool add_end(const CpReview *r, size_t pin, CpText *out)
{
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    const CpSnapComponent *c = &s->components[s->pins[pin].component];
    cp_text_add(out, cp_snap_text(s, c->reference));
    cp_text_char(out, '.');
    cp_text_add(out, cp_snap_text(s, s->pins[pin].number));
    if (r->spots[pin].placed) {
        cp_text_add(out, " p");
        cp_text_add(out, cp_review_page(r, (size_t)r->spots[pin].instance));
    }
    cp_text_add(out, c->fitted ? "" : " (not fitted)");
    return (bool)!out->failed;
}

/* True when the list has the end between two commas. */
static bool has_end(const char *list, const char *end)
{
    const size_t length = text_length(end);
    for (size_t i = 0U; list[i] != '\0'; ++i) {
        const bool first = (bool)(i == 0U
            || (i > 1U && list[i - 1U] == ' ' && list[i - 2U] == ','));
        if (first && starts(&list[i], end)
            && (list[i + length] == '\0' || list[i + length] == ',')) {
            return true;
        }
    }
    return false;
}

static size_t count_ends(const char *list)
{
    size_t count = list[0] == '\0' ? 0U : 1U;
    for (size_t i = 0U; list[i] != '\0'; ++i) {
        count += list[i] == ',' ? 1U : 0U;
    }
    return count;
}

/* "power" is a short text for a net with many ends. The name of the net has the
 * check then. "other sheets" belongs to a sheet with several instances. */
static bool ends_agree(const CpReview *r, size_t pin, const char *stated)
{
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    const size_t net = s->pins[pin].net;
    if (cp_text_is(stated, "power") || cp_text_is(stated, "other sheets")) {
        return true;
    }
    if (stated[0] == '\0' || cp_text_is(stated, "no other pin")) {
        return (bool)(s->nets[net].pins < 2U);
    }
    size_t count = 0U;
    for (size_t k = r->net_start[net]; k < r->net_start[net + 1U]; ++k) {
        char end[CP_NAME_CAP * 2];
        CpText text;
        if (r->net_pins[k] == pin) {
            continue;
        }
        cp_text_init(&text, end, sizeof end);
        if (!add_end(r, r->net_pins[k], &text) || !has_end(stated, end)) {
            return false;
        }
        count++;
    }
    return (bool)(count == count_ends(stated));
}

static CpRvName row_name(CpReview *r, const char *reference, // NOLINT(bugprone-easily-swappable-parameters)
                         const char *number, const char *text)
{
    const CpRvName pin = cp_review_keep_two(r, reference, ".");
    const CpRvName full = cp_review_keep_two(r, cp_review_word(r, pin), number);
    return cp_review_keep_two(r, cp_review_word(r, full), text);
}

static void check_row(const Index *x, const char *reference, // NOLINT(bugprone-easily-swappable-parameters)
                      size_t component, char cells[COLUMNS][CELL_CAP])
{
    CpReview *r = x->review;
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    const size_t pin = find_pin(r, component, cells[COLUMN_PIN]);
    if (pin >= s->pin_count) {
        /* The netlist has no line for a pin that the symbol does not have. */
        report(x, CP_RULE_STALE_INDEX, row_name(r, reference,
            cells[COLUMN_PIN], " is not a pin in the netlist"));
        return;
    }
    r->pin_listed[pin] = true;
    if (!net_agrees(r, pin, cells[COLUMN_NET])) {
        const CpRvName note = cp_review_keep_two(r, " is on the net ",
            cp_snap_text(s, s->nets[s->pins[pin].net].name));
        report(x, CP_RULE_STALE_INDEX, row_name(r, reference,
            cells[COLUMN_PIN], cp_review_word(r, note)));
    } else if (!ends_agree(r, pin, cells[COLUMN_ENDS])) {
        report(x, CP_RULE_STALE_INDEX, row_name(r, reference,
            cells[COLUMN_PIN], " goes to other pins"));
    }
}

static void check_rows(Index *x, const char *reference, size_t component)
{
    char cells[COLUMNS][CELL_CAP];
    const char *rest[COLUMNS];
    for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
        rest[i] = x->columns[i];
    }
    for (size_t row = 0U; row < (size_t)MAX_LINES
                          && rest[COLUMN_PIN][0] != '\0'; ++row) {
        if (!take_row(rest, cells)) {
            x->good = false;
            return;
        }
        check_row(x, reference, component, cells);
    }
    x->good = (bool)(x->good && rest[COLUMN_PIN][0] == '\0');
}

/* Pins that the tables of this sheet do not have. A long table continues under
 * a second heading, so this check is after the last table. */
static void check_missing(Index *x, const char *reference, size_t component)
{
    CpReview *r = x->review;
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    for (size_t k = r->pin_start[component]; k < r->pin_start[component + 1U];
         ++k) {
        const size_t pin = r->pin_order[k];
        if (!r->pin_listed[pin]) {
            report(x, CP_RULE_STALE_INDEX, row_name(r, reference,
                cp_snap_text(s, s->pins[pin].number), " is not in the index"));
            r->pin_listed[pin] = true;
        }
    }
}

typedef void (*UseComponent)(Index *x, const char *reference,
                             size_t component);

/* Call use for each reference of the heading. */
static void each_reference(Index *x, UseComponent use)
{
    const char *text = cp_rv_word(x->map, x->heading->name);
    const CpSnapshot *s = &x->review->check.sides[0].snapshot;
    size_t at = sizeof title - 1U;
    bool more = true;
    while (more) {
        char reference[CP_NAME_CAP];
        CpText out;
        cp_text_init(&out, reference, sizeof reference);
        for (; text[at] != '\0' && text[at] != '/' && text[at] != ','
               && text[at] != ':' && text[at] != '\n'; ++at) {
            cp_text_char(&out, text[at]);
        }
        const size_t component = find_component(s, reference);
        if (component < s->component_count) {
            use(x, reference, component);
        } else if (use == check_rows) {
            report(x, CP_RULE_STALE_INDEX, cp_review_keep_two(x->review,
                reference, " is not in the netlist"));
        }
        more = (bool)(text[at] == '/');
        at++;
    }
}

/* A long column has several texts, one below the other. */
static void check_part(Index *x, const CpRvItem *head,
                       const int64_t places[COLUMNS])
{
    int64_t y = head->y;
    int64_t height = 0;
    for (size_t i = 0U; i < (size_t)MAX_BLOCKS; ++i) {
        const CpRvItem *body = find_below(x->map, NULL, places[COLUMN_PIN],
                                          y + height);
        if (body == NULL
            || cp_text_is(cp_rv_word(x->map, body->name), "Pin")
            || is_heading(x->map, body)) {
            x->good = (bool)(x->good && i > 0U);
            return;
        }
        find_columns(x, places, body->y);
        each_reference(x, check_rows);
        y = body->y;
        height = text_height(x->map, body) - (int64_t)CP_RV_GRID;
    }
    x->good = false;
}

/* The heading of each table must have at least one part that this check can
 * read. */
static void check_heading(Index *x)
{
    bool found = false;
    x->good = true;
    for (size_t i = 0U; i < x->map->item_count; ++i) {
        const CpRvItem *head = &x->map->items[i];
        int64_t places[COLUMNS] = {0};
        if (find_heads(x->map, head, places)
            && find_heading(x->map, head) == x->heading) {
            check_part(x, head, places);
            found = true;
        }
    }
    if (!found || !x->good) {
        report(x, CP_RULE_UNREADABLE_INDEX, 0U);
    }
}

void cp_review_indexes(CpReview *review, size_t file)
{
    const CpRvMap *map = &review->map;
    Index x = {review, map, file, NULL, {NULL}, true};
    cp_zero_bytes(review->pin_listed, sizeof review->pin_listed);
    for (size_t i = 0U; i < map->item_count; ++i) {
        if (is_heading(map, &map->items[i])) {
            x.heading = &map->items[i];
            check_heading(&x);
        }
    }
    for (size_t i = 0U; i < map->item_count; ++i) {
        if (is_heading(map, &map->items[i])) {
            x.heading = &map->items[i];
            each_reference(&x, check_missing);
        }
    }
}
