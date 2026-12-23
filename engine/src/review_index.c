#include "review.h"
#include "text.h"

/* A pin index on a sheet is text, so an edit of the circuit can make it wrong.
 * This check compares each row with the netlist of KiCad. It knows the tables
 * that Copperline draws: a heading "Pins of R1", the columns Pin, Function, Net
 * and Goes to, and one line for each pin. A name of several components, as in
 * "Pins of R1/R5", belongs to a sheet that the project uses several times. A
 * long table continues beside the first part, with the four heads again but
 * without the heading. The function comes from the record of the part and not
 * from the symbol, so this check does not compare it. */

enum {
    COLUMN_PIN = 0,
    COLUMN_NET = 2,
    COLUMN_ENDS = 3,
    COLUMNS = 4,
    /* The largest distance between a heading, the heads and the lines. */
    LINE_GAP = 5080000,
    /* The step between two lines of a table that Copperline draws, and the
     * part of a step that the next text can be away from its place. */
    LINE_STEP = 2070000,
    LINE_SLACK = 1000000,
    MAX_BLOCKS = 256,
    MAX_LINES = 4096,
    CELL_CAP = 65536
};

/* references counts the components of the heading. A row is complete when the
 * next pin number or the end of the table comes, because it can continue in
 * another text and in another part of the table. */
typedef struct {
    CpReview *review;
    const CpRvMap *map;
    size_t file;
    const CpRvItem *heading;
    size_t references;
    CpText cells[COLUMNS];
    bool row;
    bool good;
    /* One of the pins of the row goes to a pin on another sheet, or the row has
     * a finding. */
    bool outside;
} Index;

/* The heads of each part in reading order, with the heading that each one
 * belongs to. Too large for the stack. One process does one review. */
static struct {
    char cells[COLUMNS][CELL_CAP];
    const CpRvItem *heads[CP_RV_MAX_ITEMS];
    const CpRvItem *owners[CP_RV_MAX_ITEMS];
    size_t order[CP_RV_MAX_ITEMS];
    size_t count;
} parts; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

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
            && cp_text_is(cp_rv_word(map, item->name), word)
            && (best == NULL || item->y < best->y
                || (item->y == best->y && item->x < best->x))) {
            best = item;
        }
    }
    return best;
}

/* The texts that Copperline adds to the references of a heading. */
static bool is_ending(const char *text)
{
    static const char page[] = ", page ";
    if (text[0] == '\0' || text[0] == '\n'
        || cp_text_is(text, ", continued")) {
        return true;
    }
    size_t end = sizeof page - 1U;
    if (!starts(text, page) || text[end] < '0' || text[end] > '9') {
        return false;
    }
    while (text[end] >= '0' && text[end] <= '9') {
        end++;
    }
    return (bool)(text[end] == '\0' || text[end] == ':');
}

/* "Pins of J1 are strong" and "Pins of J1, J2 and J3 carry 5 V" are notes. */
static bool is_heading(const CpRvMap *map, const CpRvItem *item)
{
    const char *text = cp_rv_word(map, item->name);
    if (item->kind != CP_RV_TEXT || !starts(text, title)) {
        return false;
    }
    size_t end = sizeof title - 1U;
    while (text[end] != '\0' && text[end] != ' ' && text[end] != ','
           && text[end] != '\n') {
        end++;
    }
    return (bool)(end >= sizeof title && is_ending(&text[end]));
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

static bool before(const CpRvItem *a, const CpRvItem *b)
{
    return (bool)(a->y != b->y ? a->y < b->y : a->x < b->x);
}

static int order_heads(const void *context, size_t left, size_t right)
{
    (void)context;
    if (before(parts.heads[left], parts.heads[right])) {
        return -1;
    }
    return before(parts.heads[right], parts.heads[left]) ? 1
        : (left < right ? -1 : (int)(left > right));
}

static void find_parts(const CpRvMap *map)
{
    parts.count = 0U;
    for (size_t i = 0U; i < map->item_count; ++i) {
        int64_t places[COLUMNS] = {0};
        if (find_heads(map, &map->items[i], places)) {
            parts.heads[parts.count] = &map->items[i];
            parts.owners[parts.count] = find_heading(map, &map->items[i]);
            parts.count++;
        }
    }
    cp_index_order(parts.order, parts.count, order_heads, NULL);
}

static size_t count_lines(const char *text)
{
    size_t lines = text[0] == '\0' ? 0U : 1U;
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        lines += text[i] == '\n' ? 1U : 0U;
    }
    return lines;
}

/* True when the item is a text of a column of this part. */
static bool in_column(const CpRvItem *item, const int64_t places[COLUMNS])
{
    bool found = false;
    for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
        found = (bool)(found || item->x == places[i]);
    }
    return (bool)(found && item->kind == CP_RV_TEXT);
}

/* The height of the next texts below y, or y when there is none up to the
 * limit. */
static int64_t next_height(const CpRvMap *map, const int64_t places[COLUMNS],
                           int64_t y, int64_t limit) // NOLINT(bugprone-easily-swappable-parameters)
{
    int64_t best = y;
    for (size_t i = 0U; i < map->item_count; ++i) {
        const CpRvItem *item = &map->items[i];
        if (item->y > y && item->y <= limit && (best == y || item->y < best)
            && in_column(item, places)) {
            best = item->y;
        }
    }
    return best;
}

/* The texts of all columns start at one height. An empty column has no text.
 * The result is false at the start of the next table. */
static bool find_columns(const CpRvMap *map, const int64_t places[COLUMNS],
                         int64_t y, const char *columns[COLUMNS])
{
    for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
        columns[i] = "";
    }
    for (size_t i = 0U; i < map->item_count; ++i) {
        const CpRvItem *item = &map->items[i];
        const char *text = cp_rv_word(map, item->name);
        int64_t heads[COLUMNS] = {0};
        if (item->y != y || !in_column(item, places)) {
            continue;
        }
        if (is_heading(map, item) || find_heads(map, item, heads)) {
            return false;
        }
        for (size_t k = 0U; k < (size_t)COLUMNS; ++k) {
            columns[k] = item->x == places[k] ? text : columns[k];
        }
    }
    return true;
}

/* Rows */

static void start_row(Index *x)
{
    for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
        cp_text_init(&x->cells[i], parts.cells[i], (size_t)CELL_CAP);
    }
    x->row = true;
}

/* Add one line of a column to its cell, and go to the next line. */
static const char *take_line(CpText *cell, const char *text)
{
    size_t i = 0U;
    if (cell->len > 0U && text[0] != '\0' && text[0] != '\n') {
        cp_text_char(cell, ' ');
    }
    for (; text[i] != '\0' && text[i] != '\n'; ++i) {
        cp_text_char(cell, text[i]);
    }
    return &text[i + (text[i] == '\n' ? 1U : 0U)];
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

/* The sheet that has the index: the one with the pin, or else the first. */
static int index_instance(const Index *x, size_t pin)
{
    const CpReview *r = x->review;
    const CpRvSpot *spot = &r->spots[pin];
    if (spot->placed && r->instances[spot->instance].file == x->file) {
        return spot->instance;
    }
    for (size_t i = 0U; i < r->instance_count; ++i) {
        if (r->instances[i].file == x->file) {
            return (int)i;
        }
    }
    return CP_RV_NONE;
}

/* The name of the net of a pin that has a line on this sheet. The drawing says
 * it, because KiCad can use the name of a higher sheet. */
static bool own_name_agrees(const CpReview *r, size_t pin, const char *stated)
{
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    const size_t net = r->spots[pin].net;
    const char *name = cp_snap_text(s, s->nets[s->pins[pin].net].name);
    const char *place = cp_review_word(r,
        r->instances[r->spots[pin].instance].place);
    if (!cp_review_net_named(r, net, NULL)) {
        return cp_review_net_is(name, stated);
    }
    /* The netlist has the value of a text variable, and the label does not. */
    return (bool)(cp_review_net_named(r, net, stated)
        || cp_review_same_name(name, stated)
        || (starts(name, place)
            && cp_review_same_name(&name[text_length(place)], stated)));
}

/* True when KiCad has the name of the net from a label on the sheet of the
 * index. */
static bool is_named_here(const Index *x, size_t pin)
{
    const CpReview *r = x->review;
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    const char *name = cp_snap_text(s, s->nets[s->pins[pin].net].name);
    const int instance = index_instance(x, pin);
    const char *place = instance < 0 ? ""
        : cp_review_word(r, r->instances[instance].place);
    return (bool)(place[0] != '\0' && starts(name, place)
                  && cp_review_names_net(r, x->file,
                                         &name[text_length(place)]));
}

/* True for a label of the net on the sheet of the pin, with the path of that
 * sheet: /A/B/OUT. */
static bool is_full_label(const CpReview *r, const CpRvSpot *spot,
                          const char *stated)
{
    const char *place = spot->net == 0U ? ""
        : cp_review_word(r, r->instances[spot->instance].place);
    return (bool)(place[0] != '\0' && starts(stated, place)
                  && cp_review_net_named(r, spot->net,
                                         &stated[text_length(place)]));
}

/* KiCad names a net after its highest sheet. The index can have the name of
 * another sheet. On the sheet of the index, a name is the one of the label
 * there. A name of the sheet of the pin is right if the sheet of the index does
 * not have the net and does not have that name for another one. */
static bool name_agrees(const Index *x, size_t pin, const char *stated)
{
    const CpReview *r = x->review;
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    const size_t net = s->pins[pin].net;
    const CpRvSpot *spot = &r->spots[pin];
    if (spot->net != 0U && r->instances[spot->instance].file == x->file) {
        return own_name_agrees(r, pin, stated);
    }
    const char *name = cp_snap_text(s, s->nets[net].name);
    const int instance = index_instance(x, pin);
    if (cp_review_same_name(name, stated) || is_full_label(r, spot, stated)
        || (instance >= 0
            && cp_review_net_from(r, (size_t)instance, name, stated))) {
        return true;
    }
    if (is_named_here(x, pin) || cp_review_labels_net(r, x->file, stated)) {
        return false;
    }
    return (bool)(cp_review_net_is(name, stated)
        || (spot->net != 0U && cp_review_net_named(r, spot->net, stated)));
}

/* A pin without a net has no ends. A net can have the name "open". */
static bool net_agrees(const Index *x, size_t pin)
{
    const CpReview *r = x->review;
    const size_t net = r->check.sides[0].snapshot.pins[pin].net;
    const char *stated = parts.cells[COLUMN_NET];
    const char *ends = parts.cells[COLUMN_ENDS];
    const bool alone = (bool)(ends[0] == '\0'
                              || cp_text_is(ends, "no other pin"));
    if (alone && cp_text_is(stated, "not used")) {
        return (bool)(cp_review_net_alone(r, net)
                      && !cp_review_pin_open(r, pin));
    }
    if (alone && cp_text_is(stated, "open")) {
        return cp_review_pin_open(r, pin);
    }
    return name_agrees(x, pin, stated);
}

/* One place in the list of ends of a cell. The search for the next end starts
 * there, because the ends are usually in the order of the netlist. */
typedef struct {
    const char *list;
    size_t count;
    size_t at;
    size_t position; /* Of the component in the heading. */
    size_t references;
} Ends;

/* The bytes of the entry at this place, up to the comma. */
static size_t entry_length(const char *entry)
{
    size_t length = 0U;
    while (entry[length] != '\0' && entry[length] != ',') {
        length++;
    }
    return length;
}

static size_t next_entry(const char *list, size_t at)
{
    const size_t end = at + entry_length(&list[at]);
    if (list[end] == '\0') {
        return 0U;
    }
    return end + (list[end + 1U] == ' ' ? 2U : 1U);
}

/* "R202/R302" has the reference at the position of the instance. */
static bool has_reference(const Ends *ends, const char *entry, size_t length,
                          const char *reference)
{
    size_t position = 0U;
    size_t start = 0U;
    bool found = false;
    for (size_t i = 0U; i <= length; ++i) {
        if (i < length && entry[i] != '/') {
            continue;
        }
        const size_t size = i - start;
        found = (bool)(found || (position == ends->position
            && text_length(reference) == size
            && starts(&entry[start], reference)));
        position++;
        start = i + 1U;
    }
    return (bool)(found && position == ends->references);
}

/* The end is "R7.1 p2 (not fitted)". A sheet with several instances has the
 * references of all of them and no page: "R202/R302.1". */
static bool is_end(const CpReview *r, const Ends *ends, const char *entry,
                   size_t pin)
{
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    const CpSnapComponent *c = &s->components[s->pins[pin].component];
    const size_t length = entry_length(entry);
    char tail[CP_NAME_CAP * 2];
    CpText text;
    cp_text_init(&text, tail, sizeof tail);
    cp_text_char(&text, '.');
    cp_text_add(&text, cp_snap_text(s, s->pins[pin].number));
    if (ends->references == 1U && r->spots[pin].placed) {
        cp_text_add(&text, " p");
        cp_text_add(&text, cp_review_page(r, (size_t)r->spots[pin].instance));
    }
    cp_text_add(&text, c->fitted ? "" : " (not fitted)");
    return (bool)(!text.failed && text.len < length
                  && starts(&entry[length - text.len], tail)
                  && has_reference(ends, entry, length - text.len,
                                   cp_snap_text(s, c->reference)));
}

static bool find_end(const CpReview *r, Ends *ends, size_t pin)
{
    size_t at = ends->at;
    for (size_t i = 0U; i < ends->count; ++i) {
        const bool found = is_end(r, ends, &ends->list[at], pin);
        at = next_entry(ends->list, at);
        if (found) {
            ends->at = at;
            return true;
        }
    }
    return false;
}

static size_t count_entries(const char *list)
{
    size_t count = list[0] == '\0' ? 0U : 1U;
    for (size_t i = 0U; list[i] != '\0'; ++i) {
        count += list[i] == ',' ? 1U : 0U;
    }
    return count;
}

/* A sheet with several instances does not name the ends on other sheets. */
static bool ends_with_others(const char *list)
{
    static const char others[] = "other sheets";
    const size_t length = text_length(list);
    const size_t size = sizeof others - 1U;
    return (bool)(cp_text_is(list, others)
                  || (length > size + 2U
                      && cp_text_is(&list[length - size - 2U],
                                    ", other sheets")));
}

static bool on_other_sheet(const CpReview *r, size_t pin, size_t other) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(!r->spots[pin].placed || !r->spots[other].placed
                  || r->spots[pin].instance != r->spots[other].instance);
}

/* "power" is a short text for a net with many ends. The name of the net has the
 * check then. */
static bool ends_agree(Index *x, size_t pin, const char *stated,
                       size_t position)
{
    const CpReview *r = x->review;
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    const size_t net = s->pins[pin].net;
    if (cp_text_is(stated, "power")) {
        return true;
    }
    if (stated[0] == '\0' || cp_text_is(stated, "no other pin")) {
        return cp_review_net_alone(r, net);
    }
    const bool others = (bool)(x->references > 1U && ends_with_others(stated));
    Ends ends = {stated, count_entries(stated), 0U, position, x->references};
    const size_t named = ends.count - (others ? 1U : 0U);
    if (!others && named + 1U != s->nets[net].pins) {
        return false;
    }
    size_t count = 0U;
    for (size_t k = r->net_start[net]; k < r->net_start[net + 1U]; ++k) {
        const size_t other = r->net_pins[k];
        if (other == pin) {
            continue;
        }
        x->outside = (bool)(x->outside || on_other_sheet(r, pin, other));
        if (find_end(r, &ends, other)) {
            count++;
        } else if (!others || !on_other_sheet(r, pin, other)) {
            return false;
        }
    }
    return (bool)(count == named);
}

static CpRvName row_name(CpReview *r, const char *reference, // NOLINT(bugprone-easily-swappable-parameters)
                         const char *number, const char *text)
{
    const CpRvName pin = cp_review_keep_two(r, reference, ".");
    const CpRvName full = cp_review_keep_two(r, cp_review_word(r, pin), number);
    return cp_review_keep_two(r, cp_review_word(r, full), text);
}

/* Compare the row that is complete with one component of the heading. */
static void check_row(Index *x, const char *reference, size_t component, // NOLINT(bugprone-easily-swappable-parameters)
                      size_t position)
{
    CpReview *r = x->review;
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    const char *number = parts.cells[COLUMN_PIN];
    const size_t pin = find_pin(r, component, number);
    if (pin >= s->pin_count) {
        /* The netlist has no line for a pin that the symbol does not have. */
        report(x, CP_RULE_STALE_INDEX, row_name(r, reference, number,
            " is not a pin in the netlist"));
        return;
    }
    r->pin_listed[pin] = true;
    x->outside = (bool)(x->outside || !r->spots[pin].placed);
    if (!net_agrees(x, pin)) {
        const CpRvName note = cp_review_keep_two(r, " is on the net ",
            cp_snap_text(s, s->nets[s->pins[pin].net].name));
        report(x, CP_RULE_STALE_INDEX, row_name(r, reference, number,
            cp_review_word(r, note)));
        x->outside = true;
    } else if (!ends_agree(x, pin, parts.cells[COLUMN_ENDS], position)) {
        report(x, CP_RULE_STALE_INDEX, row_name(r, reference, number,
            " goes to other pins"));
        x->outside = true;
    }
}

/* Pins that the tables of this sheet do not have. A long table continues under
 * a second heading, so this check is after the last table. */
static void check_missing(Index *x, const char *reference, size_t component, // NOLINT(bugprone-easily-swappable-parameters)
                          size_t position)
{
    CpReview *r = x->review;
    const CpSnapshot *s = &r->check.sides[0].snapshot;
    (void)position;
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
                             size_t component, size_t position);

/* The reference at this place of the heading. at moves to the character after
 * it. */
static void take_reference(const char *text, size_t *at,
                           char reference[CP_NAME_CAP])
{
    CpText out;
    cp_text_init(&out, reference, (size_t)CP_NAME_CAP);
    while (text[*at] != '\0' && text[*at] != '/' && text[*at] != ','
           && text[*at] != ':' && text[*at] != '\n') {
        cp_text_char(&out, text[*at]);
        (*at)++;
    }
}

/* Call use for each reference of the heading that the netlist has. NULL only
 * counts the references and reports the other ones. */
static void each_reference(Index *x, UseComponent use)
{
    const char *text = cp_rv_word(x->map, x->heading->name);
    const CpSnapshot *s = &x->review->check.sides[0].snapshot;
    size_t at = sizeof title - 1U;
    size_t position = 0U;
    bool more = true;
    while (more) {
        char reference[CP_NAME_CAP];
        take_reference(text, &at, reference);
        const size_t component = find_component(s, reference);
        const bool known = (bool)(component < s->component_count);
        if (!known && use == NULL) {
            report(x, CP_RULE_STALE_INDEX, cp_review_keep_two(x->review,
                reference, " is not in the netlist"));
        }
        if (known && use != NULL) {
            use(x, reference, component, position);
        }
        more = (bool)(text[at] == '/');
        position++;
        at++;
    }
    x->references = position;
}

/* "other sheets" is right if at least one instance has a pin there. */
static void check_outside(Index *x)
{
    size_t at = sizeof title - 1U;
    char reference[CP_NAME_CAP];
    if (x->outside || x->references < 2U
        || !ends_with_others(parts.cells[COLUMN_ENDS])) {
        return;
    }
    take_reference(cp_rv_word(x->map, x->heading->name), &at, reference);
    report(x, CP_RULE_STALE_INDEX, row_name(x->review, reference,
        parts.cells[COLUMN_PIN], " goes to no other sheet"));
}

static void end_row(Index *x)
{
    bool failed = false;
    for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
        failed = (bool)(failed || x->cells[i].failed);
    }
    x->good = (bool)(x->good && !failed);
    if (x->row && x->good) {
        x->outside = false;
        each_reference(x, check_row);
        check_outside(x);
    }
    x->row = false;
}

/* A line without a pin number continues the row before it. */
static void take_texts(Index *x, const char *columns[COLUMNS], size_t lines)
{
    x->good = (bool)(x->good && lines <= (size_t)MAX_LINES);
    for (size_t line = 0U; line < lines && x->good; ++line) {
        const char first = columns[COLUMN_PIN][0];
        if (first != '\0' && first != '\n') {
            end_row(x);
            start_row(x);
        }
        if (!x->row) {
            x->good = false;
            return;
        }
        for (size_t i = 0U; i < (size_t)COLUMNS; ++i) {
            columns[i] = take_line(&x->cells[i], columns[i]);
        }
    }
}

/* A long column has several texts, one below the other. The texts of all
 * columns start at the same line. */
static void check_part(Index *x, const CpRvItem *head)
{
    int64_t places[COLUMNS] = {0};
    int64_t y = head->y;
    int64_t limit = y + LINE_GAP;
    (void)find_heads(x->map, head, places);
    for (size_t i = 0U; i < (size_t)MAX_BLOCKS && x->good; ++i) {
        const char *columns[COLUMNS];
        const int64_t next = next_height(x->map, places, y, limit);
        if (next == y || !find_columns(x->map, places, next, columns)) {
            x->good = (bool)(x->good && i > 0U);
            return;
        }
        size_t lines = 0U;
        for (size_t k = 0U; k < (size_t)COLUMNS; ++k) {
            const size_t own = count_lines(columns[k]);
            lines = own > lines ? own : lines;
        }
        take_texts(x, columns, lines);
        y = next;
        limit = y + ((int64_t)lines * LINE_STEP) + LINE_SLACK;
    }
    x->good = false;
}

/* The heading of each table must have at least one part that this check can
 * read. */
static void check_heading(Index *x)
{
    bool found = false;
    x->good = true;
    x->row = false;
    each_reference(x, NULL);
    for (size_t i = 0U; i < parts.count && x->good; ++i) {
        const size_t part = parts.order[i];
        if (parts.owners[part] == x->heading) {
            check_part(x, parts.heads[part]);
            found = true;
        }
    }
    if (x->row) {
        end_row(x);
    }
    if (!found || !x->good) {
        report(x, CP_RULE_UNREADABLE_INDEX, 0U);
    }
}

void cp_review_indexes(CpReview *review, size_t file)
{
    const CpRvMap *map = &review->map;
    Index x;
    cp_zero_bytes(&x, sizeof x);
    x.review = review;
    x.map = map;
    x.file = file;
    cp_zero_bytes(review->pin_listed, sizeof review->pin_listed);
    find_parts(map);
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
