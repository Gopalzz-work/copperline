#include "recognise_circuit.h"
#include "recognise_name.h"
#include "board_workspace.h"
#include "text.h"

enum {
    LABEL_CAP = 48,
    GROUND_TRIES = 16, /* Ground nets of one part that are compared. */
    VALUES_LEN = 110 /* The space for part values in the text of a match. */
};

CpRcItem cp_rc_item_none(void)
{
    CpRcItem item = {CP_BOARD_KIND_NONE, CP_BOARD_NONE};
    return item;
}

CpRcItem cp_rc_item_net(uint32_t net)
{
    CpRcItem item = {CP_BOARD_KIND_NONE, net};
    return item;
}

CpRcItem cp_rc_item_part(uint32_t part)
{
    CpRcItem item = {CP_BOARD_KIND_FOOTPRINT, part};
    return item;
}

CpRcItem cp_rc_item_pad(uint32_t pad)
{
    CpRcItem item = {CP_BOARD_KIND_PAD, pad};
    return item;
}

/* ---- Reading ----------------------------------------------------------- */

const CpBoardPad *cp_rc_pad_of(const CpRcCircuit *c, uint32_t pad)
{
    c->r->steps++;
    return &c->board->pads[pad];
}

const CpBoardFootprint *cp_rc_part_of(const CpRcCircuit *c, uint32_t part)
{
    return &c->board->footprints[part];
}

CpRcPartClass cp_rc_class_of(const CpRcCircuit *c, uint32_t part)
{
    c->r->steps++;
    return part < c->board->counts.footprints ? c->r->parts[part].type : CP_RC_PART_OTHER;
}

CpRcNetClass cp_rc_net_class(const CpRcCircuit *c, uint32_t net)
{
    c->r->steps++;
    return net < c->board->net_count ? (CpRcNetClass)c->r->nets[net] : CP_RC_NET_SIGNAL;
}

bool cp_rc_net_real(const CpRcCircuit *c, uint32_t net)
{
    return (bool)(net < c->board->net_count && c->board->nets[net].pad_count > 1U);
}

uint32_t cp_rc_pad_bits(const CpRcCircuit *c, uint32_t pad)
{
    c->r->steps++;
    return c->r->pins[pad];
}

void cp_rc_circuit_upper(const CpRcCircuit *c, CpBoardText text, char out[CP_NAME_CAP])
{
    char raw[CP_NAME_CAP];
    out[0] = '\0';
    c->r->steps++; /* To read a name costs more than to look at a pad. */
    if (text.len > 0U && cp_board_text_copy(c->board, text, raw, sizeof raw)
        && !cp_rc_name_upper(out, (size_t)CP_NAME_CAP, raw)) {
        out[0] = '\0';
    }
}

void cp_rc_part_package(const CpRcCircuit *c, uint32_t part, char out[CP_NAME_CAP])
{
    size_t start = 0U;
    size_t i = 0U;
    cp_rc_circuit_upper(c, cp_rc_part_of(c, part)->library_id, out);
    for (; out[i] != '\0'; ++i) {
        if (out[i] == ':') {
            start = i + 1U;
        }
    }
    for (i = 0U; start > 0U && out[start + i] != '\0'; ++i) {
        out[i] = out[start + i];
    }
    if (start > 0U) {
        out[i] = '\0';
    }
}

void cp_rc_pad_function(const CpRcCircuit *c, uint32_t pad, char out[CP_NAME_CAP])
{
    char number[CP_NAME_CAP];
    cp_rc_circuit_upper(c, cp_rc_pad_of(c, pad)->function, out);
    cp_rc_circuit_upper(c, cp_rc_pad_of(c, pad)->number, number);
    cp_rc_name_remove_number(out, number);
}

bool cp_rc_part_value(const CpRcCircuit *c, uint32_t part, char out[CP_NAME_CAP])
{
    return cp_board_text_copy(c->board, cp_rc_part_of(c, part)->value, out, (size_t)CP_NAME_CAP);
}

bool cp_rc_part_has(const CpRcCircuit *c, uint32_t part, const char *words)
{
    char name[CP_NAME_CAP];
    cp_rc_part_package(c, part, name);
    if (cp_rc_name_has(name, words)) {
        return true;
    }
    cp_rc_circuit_upper(c, cp_rc_part_of(c, part)->value, name);
    return cp_rc_name_has(name, words);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
uint32_t cp_rc_part_pin(const CpRcCircuit *c, uint32_t part, uint32_t bits, uint32_t first)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    uint32_t end = fp->first_pad + fp->pad_count;
    for (uint32_t pad = first > fp->first_pad ? first : fp->first_pad; pad < end; ++pad) {
        if (cp_rc_pad_of(c, pad)->net != CP_BOARD_NONE
            && (cp_rc_pad_bits(c, pad) & bits) != 0U) {
            return pad;
        }
    }
    return CP_BOARD_NONE;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
uint32_t cp_rc_part_pad_on(const CpRcCircuit *c, uint32_t part, uint32_t net)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    uint32_t found = CP_BOARD_NONE;
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count && net != CP_BOARD_NONE; ++pad) {
        if (cp_rc_pad_of(c, pad)->net != net) {
            continue;
        }
        if ((cp_rc_pad_bits(c, pad) & (uint32_t)CP_RC_PIN_DRIVER_SOURCE) == 0U) {
            return pad;
        }
        found = found == CP_BOARD_NONE ? pad : found;
    }
    return found;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
uint32_t cp_rc_part_across(const CpRcCircuit *c, uint32_t part, uint32_t net)
{
    const uint32_t *ends = c->r->parts[part].ends;
    if (net == CP_BOARD_NONE || (ends[0] != net && ends[1] != net)) {
        return CP_BOARD_NONE;
    }
    return ends[0] == net ? ends[1] : ends[0];
}

uint32_t cp_rc_capacitor_ground(const CpRcCircuit *c, uint32_t part, uint32_t net)
{
    if (cp_rc_class_of(c, part) != CP_RC_PART_CAPACITOR) {
        return CP_BOARD_NONE;
    }
    uint32_t other = cp_rc_part_across(c, part, net);
    return cp_rc_net_class(c, other) == CP_RC_NET_GROUND ? other : CP_BOARD_NONE;
}

size_t cp_rc_net_capacitors(const CpRcCircuit *c, uint32_t net)
{
    return net < c->board->net_count ? (size_t)c->r->capacitors[net] : 0U;
}

bool cp_rc_net_has_class(const CpRcCircuit *c, uint32_t net, CpRcPartClass type)
{
    uint32_t pads = cp_rc_net_pads(c, net);
    for (uint32_t i = 0U; i < pads; ++i) {
        if (cp_rc_class_of(c, cp_rc_pad_of(c, cp_rc_net_pad(c, net, i))->footprint) == type) {
            return true;
        }
    }
    return false;
}

/* The length of a symbol path without its last part. */
static uint32_t sheet_length(const CpRcCircuit *c, CpBoardText path)
{
    uint32_t len = path.len;
    while (len > 0U && c->board->text[path.start + len - 1U] != '/') {
        len--;
    }
    return len;
}

bool cp_rc_same_sheet(const CpRcCircuit *c, uint32_t left, uint32_t right)
{
    CpBoardText a = cp_rc_part_of(c, left)->path;
    CpBoardText b = cp_rc_part_of(c, right)->path;
    a.len = sheet_length(c, a);
    b.len = sheet_length(c, b);
    return (bool)(a.len > 0U && cp_board_text_equal(c->board, a, b));
}

uint64_t cp_rc_pad_area(const CpRcCircuit *c, uint32_t pad)
{
    const CpBoardPad *item = cp_rc_pad_of(c, pad);
    if (item->copper_count == 0U) {
        return 0U;
    }
    const CpBoardCopper *copper = &c->board->copper[item->first_copper];
    uint64_t x = copper->size.x > 0 ? (uint64_t)copper->size.x : 0U;
    uint64_t y = copper->size.y > 0 ? (uint64_t)copper->size.y : 0U;
    return x * y;
}

uint64_t cp_rc_pad_distance(const CpRcCircuit *c, uint32_t left, uint32_t right)
{
    CpBoardPoint a = cp_rc_pad_of(c, left)->position;
    CpBoardPoint b = cp_rc_pad_of(c, right)->position;
    int64_t dx = (int64_t)a.x - (int64_t)b.x;
    int64_t dy = (int64_t)a.y - (int64_t)b.y;
    /* Each difference is below 2^32, so half of each square is below 2^63. */
    uint64_t x = dx < 0 ? (uint64_t)(-dx) : (uint64_t)dx;
    uint64_t y = dy < 0 ? (uint64_t)(-dy) : (uint64_t)dy;
    return x * x / 2U + y * y / 2U;
}

/* True if this part is a capacitor between the two nets of the place. */
static bool fits_place(const CpRcCircuit *c, uint32_t part, const CpRcPlace *place)
{
    return (bool)(part != CP_BOARD_NONE && place->ground != CP_BOARD_NONE
                  && cp_rc_capacitor_ground(c, part, place->net) == place->ground);
}

/* The capacitor of the place that is nearest to its pad. The capacitors on the sheet of
 * the pad come first. */
static uint32_t nearest_capacitor(const CpRcCircuit *c, const CpRcPlace *place)
{
    uint32_t best = CP_BOARD_NONE;
    uint64_t best_distance = 0U;
    bool best_sheet = false;
    uint32_t home = cp_rc_pad_of(c, place->pad)->footprint;
    uint32_t pads = cp_rc_net_pads(c, place->net);
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t other = cp_rc_net_pad(c, place->net, i);
        uint32_t part = cp_rc_pad_of(c, other)->footprint;
        if (!fits_place(c, part, place)) {
            continue;
        }
        bool sheet = cp_rc_same_sheet(c, home, part);
        uint64_t distance = cp_rc_pad_distance(c, place->pad, other);
        if (best == CP_BOARD_NONE || (sheet && !best_sheet)
            || (sheet == best_sheet && distance < best_distance)) {
            best = part;
            best_distance = distance;
            best_sheet = sheet;
        }
    }
    return best;
}

/* True if the left text comes first, in the order of its bytes. */
static bool text_before(const CpRcCircuit *c, CpBoardText a, CpBoardText b)
{
    for (uint32_t i = 0U; i < a.len && i < b.len; ++i) {
        unsigned char x = (unsigned char)c->board->text[a.start + i];
        unsigned char y = (unsigned char)c->board->text[b.start + i];
        if (x != y) {
            return (bool)(x < y);
        }
    }
    return (bool)(a.len < b.len);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool cp_rc_net_before(const CpRcCircuit *c, uint32_t left, uint32_t right)
{
    return text_before(c, c->board->nets[left].name, c->board->nets[right].name);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool cp_rc_part_before(const CpRcCircuit *c, uint32_t left, uint32_t right)
{
    const CpBoardFootprint *a = cp_rc_part_of(c, left);
    const CpBoardFootprint *b = cp_rc_part_of(c, right);
    if (text_before(c, a->reference, b->reference)) {
        return true;
    }
    return (bool)(!text_before(c, b->reference, a->reference)
                  && text_before(c, a->source.uuid, b->source.uuid));
}

bool cp_rc_carries_current(const CpRcCircuit *c, uint32_t pad)
{
    static const uint32_t power = (uint32_t)CP_RC_PIN_SOURCE | (uint32_t)CP_RC_PIN_DRAIN
        | (uint32_t)CP_RC_PIN_ANODE | (uint32_t)CP_RC_PIN_CATHODE
        | (uint32_t)CP_RC_PIN_SWITCH | (uint32_t)CP_RC_PIN_POWER_OUT;
    uint32_t part = cp_rc_pad_of(c, pad)->footprint;
    uint32_t net = cp_rc_pad_of(c, pad)->net;
    uint32_t bits = cp_rc_pad_bits(c, pad);
    if (part != CP_BOARD_NONE && c->r->roles[pad].gate != 0U) {
        return false;
    }
    if (part == CP_BOARD_NONE || !c->r->parts[part].named) {
        return (bool)((bits & (uint32_t)CP_RC_PIN_DRIVER_SOURCE) == 0U);
    }
    /* A module can have another name for the pin between its transistors, such as "MID".
     * The driver of the high transistor has its return there. */
    bool middle = (bool)(net < c->board->net_count && (c->r->chips[net] & CP_RC_RETURN) != 0U
                         && cp_rc_net_class(c, net) != CP_RC_NET_GROUND);
    return (bool)((bits & power) != 0U || (middle && (bits & (uint32_t)CP_RC_PIN_DRIVER_SOURCE) == 0U));
}

uint32_t cp_rc_ground_pad(const CpRcCircuit *c, uint32_t part)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    for (uint32_t pad = fp->first_pad; pad < fp->first_pad + fp->pad_count; ++pad) {
        if (cp_rc_net_class(c, cp_rc_pad_of(c, pad)->net) == CP_RC_NET_GROUND
            && cp_rc_carries_current(c, pad)) {
            return pad;
        }
    }
    return CP_BOARD_NONE;
}

/* The ground nets of one part. */
typedef struct {
    uint32_t nets[GROUND_TRIES];
    size_t count;
    bool more; /* The part has more ground nets than this list. */
} Grounds;

static Grounds find_grounds(const CpRcCircuit *c, uint32_t part)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    Grounds found = {{CP_BOARD_NONE}, 0U, false};
    for (uint32_t i = 0U; i < fp->pad_count && !found.more; ++i) {
        uint32_t net = cp_rc_pad_of(c, fp->first_pad + i)->net;
        bool known = (bool)(cp_rc_net_class(c, net) != CP_RC_NET_GROUND);
        for (size_t k = 0U; k < found.count && !known; ++k) {
            known = (bool)(found.nets[k] == net);
        }
        found.more = (bool)(!known && found.count == (size_t)GROUND_TRIES);
        if (!known && !found.more) {
            found.nets[found.count] = net;
            found.count++;
        }
    }
    return found;
}

/* Keep only the ground nets that the part also has. A part without a ground says
 * nothing. */
static void keep_grounds(const CpRcCircuit *c, uint32_t part, Grounds *all)
{
    size_t kept = 0U;
    if (cp_rc_ground_pad(c, part) == CP_BOARD_NONE) {
        return;
    }
    for (size_t i = 0U; i < all->count; ++i) {
        if (cp_rc_part_pad_on(c, part, all->nets[i]) != CP_BOARD_NONE) {
            all->nets[kept] = all->nets[i];
            kept++;
        }
    }
    all->count = kept;
}

/* Keep the ground nets that the ICs, connectors and oscillators of the net have. The first
 * part with a ground starts the list. */
static void look_at_grounds(const CpRcCircuit *c, uint32_t net, Grounds *all, bool *started)
{
    uint32_t pads = cp_rc_net_pads(c, net);
    for (uint32_t i = 0U; i < pads; ++i) {
        uint32_t part = cp_rc_pad_of(c, cp_rc_net_pad(c, net, i))->footprint;
        CpRcPartClass type = cp_rc_class_of(c, part);
        if (type != CP_RC_PART_IC && type != CP_RC_PART_CONNECTOR && type != CP_RC_PART_CRYSTAL) {
            continue;
        }
        if (*started) {
            keep_grounds(c, part, all);
        } else {
            *all = find_grounds(c, part);
            *started = (bool)(all->count > 0U);
        }
    }
}

uint32_t cp_rc_return_net(const CpRcCircuit *c, const uint32_t *nets, size_t count)
{
    Grounds all = {{CP_BOARD_NONE}, 0U, false};
    bool started = false;
    for (size_t i = 0U; i < count; ++i) {
        look_at_grounds(c, nets[i], &all, &started);
    }
    if (!started) {
        return c->r->only_ground;
    }
    return all.count == 1U && !all.more ? all.nets[0] : CP_BOARD_NONE;
}

/* The position of a pad in the footprint, before its rotation. */
CpBoardPoint cp_rc_pad_own(const CpRcCircuit *c, uint32_t pad)
{
    const CpBoardPad *item = cp_rc_pad_of(c, pad);
    const CpBoardFootprint *fp = cp_rc_part_of(c, item->footprint);
    CpBoardPoint at = {item->position.x - fp->position.x, item->position.y - fp->position.y};
    return cp_board_rotate(at, -fp->angle);
}

/* ---- Matches ----------------------------------------------------------- */

/* Copy a text of the board for a person: no control characters, and "..." for
 * a text that is too long. */
static void clean_label(const CpRcCircuit *c, CpBoardText text, char *out, size_t cap)
{
    bool complete = cp_board_text_copy(c->board, text, out, cap);
    size_t len = 0U;
    while (out[len] != '\0') {
        unsigned char byte = (unsigned char)out[len];
        if (byte < 32U || byte == 127U) {
            out[len] = '?';
        }
        len++;
    }
    if (!complete && len > 3U) {
        len -= 3U;
        /* Do not cut a character of more than one byte. */
        while (len > 0U && ((unsigned char)out[len] & 0xC0U) == 0x80U) {
            len--;
        }
        for (size_t i = 0U; i < 3U; ++i) {
            out[len + i] = '.';
        }
        out[len + 3U] = '\0';
    }
}

void cp_rc_net_label(const CpRcCircuit *c, uint32_t net, char out[CP_NAME_CAP])
{
    clean_label(c, c->board->nets[net].name, out, (size_t)LABEL_CAP);
}

static void item_label(const CpRcCircuit *c, CpRcItem item, char out[CP_NAME_CAP])
{
    char part[LABEL_CAP];
    CpText text;
    out[0] = '\0';
    if (item.index == CP_BOARD_NONE) {
        return;
    }
    if (item.kind == CP_BOARD_KIND_NONE) {
        cp_rc_net_label(c, item.index, out);
        return;
    }
    uint32_t owner = item.kind == CP_BOARD_KIND_PAD
        ? cp_rc_pad_of(c, item.index)->footprint : item.index;
    clean_label(c, cp_rc_part_of(c, owner)->reference, part, sizeof part);
    cp_text_init(&text, out, (size_t)CP_NAME_CAP);
    cp_text_add(&text, part[0] == '\0' ? "?" : part);
    if (item.kind == CP_BOARD_KIND_PAD) {
        char number[LABEL_CAP];
        clean_label(c, cp_rc_pad_of(c, item.index)->number, number, sizeof number);
        cp_text_char(&text, '.');
        cp_text_add(&text, number[0] == '\0' ? "?" : number);
    }
}

void cp_rc_limit_error(CpRcCircuit *c, const char *message)
{
    if (!c->failed) {
        cp_error_set(c->error, CP_STATUS_SCOPE, "unsupported_scope", "limit_exceeded", message,
            "Do not save the obligations. Report the size of the board.");
    }
    c->failed = true;
}

/* The part of an item, or CP_BOARD_NONE for a net. */
static uint32_t part_of_item(const CpRcCircuit *c, CpRcItem item)
{
    if (item.index == CP_BOARD_NONE || item.kind == CP_BOARD_KIND_NONE) {
        return CP_BOARD_NONE;
    }
    return item.kind == CP_BOARD_KIND_PAD ? cp_rc_pad_of(c, item.index)->footprint : item.index;
}

/* Add a part to a list if it is not there. */
static void note_part(uint32_t list[CP_RC_NAMED], size_t *count, uint32_t part)
{
    for (size_t i = 0U; i < *count; ++i) {
        if (list[i] == part) {
            return;
        }
    }
    if (part != CP_BOARD_NONE && *count < (size_t)CP_RC_NAMED) {
        list[*count] = part;
        (*count)++;
    }
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool cp_rc_match_begin(CpRcCircuit *c, CpRecogKind kind, uint32_t part, uint32_t net)
{
    CpRecognition *r = c->r;
    if (!c->failed && r->match_count >= (size_t)CP_RECOG_MAX_MATCHES) {
        cp_rc_limit_error(c, "The board has more circuits than Copperline can record.");
    }
    if (c->failed) {
        return false;
    }
    CpRecogMatch *match = &r->matches[r->match_count];
    r->match_count++;
    match->kind = kind;
    match->possible = true;
    c->proven = 0U;
    c->lacking = 0U;
    c->judged = false;
    c->cursor = 0U;
    match->first_object = r->object_count;
    match->object_count = 0U;
    match->part = part;
    match->net = net;
    match->first_number = r->number_count;
    match->number_count = 0U;
    match->fact_count = 0U;
    match->missing[0] = '\0';
    c->match = match;
    c->named_count = 0U;
    c->last_fact[0] = '\0';
    note_part(c->named, &c->named_count, part);
    item_label(c, part != CP_BOARD_NONE ? cp_rc_item_part(part) : cp_rc_item_net(net),
               match->name);
    return true;
}

/* Replace "$1", "$2" and "$3" in the text by the names of the items. */
static void write_text(const CpRcCircuit *c, const char *text, const CpRcItem items[3],
                       char *out, size_t cap)
{
    char label[CP_NAME_CAP];
    CpText line;
    cp_text_init(&line, out, cap);
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        if (text[i] == '$' && text[i + 1U] >= '1' && text[i + 1U] <= '3') {
            i++;
            item_label(c, items[text[i] - '1'], label);
            cp_text_add(&line, label);
        } else {
            cp_text_char(&line, text[i]);
        }
    }
}

void cp_rc_match_fact(CpRcCircuit *c, const char *text, CpRcItem a, CpRcItem b, CpRcItem d)
{
    CpRecogMatch *match = c->match;
    const CpRcItem items[3] = {a, b, d};
    write_text(c, text, items, c->last_fact, sizeof c->last_fact);
    for (size_t i = 0U; i < 3U; ++i) {
        note_part(c->named, &c->named_count, part_of_item(c, items[i]));
    }
    if (match->fact_count < (size_t)CP_RECOG_FACTS) {
        (void)cp_copy(match->facts[match->fact_count], (size_t)CP_RECOG_FACT_CAP, c->last_fact);
        match->fact_count++;
    } else {
        cp_rc_match_missing(c, "There is more evidence than the result can record.", cp_rc_item_none());
    }
}

void cp_rc_match_missing(CpRcCircuit *c, const char *text, CpRcItem a)
{
    static const char more[] = "There is more that the result cannot record.";
    const CpRcItem items[3] = {a, cp_rc_item_none(), cp_rc_item_none()};
    char *missing = c->match->missing;
    char line[CP_RECOG_FACT_CAP];
    size_t used = cp_rc_name_length(missing);
    write_text(c, text, items, line, sizeof line);
    if (cp_rc_name_contains(missing, line)) {
        return;
    }
    const char *next = used + cp_rc_name_length(line) + sizeof more + 2U < (size_t)CP_RECOG_MISSING_CAP
        ? line : more;
    if (used + sizeof more + 1U >= (size_t)CP_RECOG_MISSING_CAP || cp_rc_name_contains(missing, more)) {
        return;
    }
    if (used > 0U) {
        missing[used] = ' ';
        used++;
    }
    (void)cp_copy(missing + used, (size_t)CP_RECOG_MISSING_CAP - used, next);
}

/* ---- Obligations ------------------------------------------------------- */

void cp_rc_draft_begin(CpRcCircuit *c)
{
    c->r->draft.count = 0U;
    c->r->draft.unusable = false;
    c->r->draft.repeated = false;
    c->drawn_count = 0U;
}

static bool copy_whole(const CpRcCircuit *c, CpBoardText text, char *out, size_t cap)
{
    return (bool)(text.len > 0U && cp_board_text_copy(c->board, text, out, cap));
}

/* True if the last object of the draft is also at another place of it. Such an
 * obligation is not valid. */
static bool last_repeats(const CpRecogDraft *draft)
{
    const CpOblObject *last = &draft->objects[draft->count - 1U];
    for (size_t i = 0U; i + 1U < draft->count; ++i) {
        const CpOblObject *item = &draft->objects[i];
        if (item->kind == last->kind && item->role == last->role
            && cp_text_is(item->uuid, last->uuid) && cp_text_is(item->pin, last->pin)
            && (item->kind != CP_OBL_OBJECT_NET || cp_text_is(item->name, last->name))) {
            return true;
        }
    }
    return false;
}

static void draft_add(CpRcCircuit *c, CpOblRole role, CpRcItem item)
{
    static const CpOblObject empty = {0};
    CpRecogDraft *draft = &c->r->draft;
    if (item.index == CP_BOARD_NONE) {
        return;
    }
    if (draft->count >= (size_t)CP_OBL_OBJECTS_EACH) {
        draft->unusable = true;
        return;
    }
    CpOblObject *object = &draft->objects[draft->count];
    char *name = draft->names[draft->count];
    *object = empty;
    object->role = role;
    object->name = name;
    draft->count++;
    if (item.kind == CP_BOARD_KIND_NONE) {
        object->kind = CP_OBL_OBJECT_NET;
        object->identity = cp_rc_net_identity(c, item.index, role);
        if (!copy_whole(c, c->board->nets[item.index].name, name, (size_t)CP_OBL_NET_CAP)) {
            draft->unusable = true;
        }
        draft->repeated = (bool)(draft->repeated || last_repeats(draft));
        return;
    }
    bool pin = (bool)(item.kind == CP_BOARD_KIND_PAD);
    uint32_t part = part_of_item(c, item);
    note_part(c->drawn, &c->drawn_count, part);
    object->kind = pin ? CP_OBL_OBJECT_PIN : CP_OBL_OBJECT_PART;
    object->identity = pin ? cp_rc_pin_identity(c, item.index) : cp_rc_part_identity(c, part);
    item_label(c, item, name);
    if (!copy_whole(c, cp_rc_part_of(c, part)->source.uuid, object->uuid, sizeof object->uuid)
        || (pin && !copy_whole(c, cp_rc_pad_of(c, item.index)->number, object->pin,
                               sizeof object->pin))) {
        draft->unusable = true;
    }
    draft->repeated = (bool)(draft->repeated || last_repeats(draft));
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void cp_rc_draft_proven(CpRcCircuit *c, CpOblRole role, uint32_t slot)
{
    CpRcItem item = cp_rc_proven_object(c, slot);
    const CpRecogObject *objects = &c->r->objects[c->match->first_object];
    const size_t end = item.index == CP_BOARD_NONE ? 0U : c->match->object_count;
    for (size_t at = c->cursor; at < end && objects[at].slot == slot; ++at) {
        item.kind = objects[at].kind;
        item.index = objects[at].index;
        c->r->steps++;
        draft_add(c, role, item);
    }
}

static void record_number(CpRcCircuit *c, uint32_t number)
{
    CpRecognition *r = c->r;
    if (r->number_count >= (size_t)CP_RECOG_MAX_NUMBERS) {
        cp_rc_limit_error(c, "The board has more obligations than Copperline can record.");
        return;
    }
    r->numbers[r->number_count] = number;
    r->number_count++;
    c->match->number_count++;
}

void cp_rc_hash_text(const CpRcCircuit *c, uint64_t *hash, CpBoardText text)
{
    for (uint32_t i = 0U; i < text.len; ++i) {
        const unsigned char byte = (unsigned char)c->board->text[text.start + i];
        cp_hash_fnv1a_update(hash, &byte, 1U);
    }
    cp_hash_fnv1a_text(hash, "\n"); /* It is not in a text of a board file. */
}

/* Add a sentence if it fits completely. */
static bool add_sentence(CpText *text, const char *sentence)
{
    size_t len = 0U;
    while (sentence[len] != '\0') {
        len++;
    }
    if (text->len + len + 2U > text->cap) {
        return false;
    }
    if (text->len > 0U && len > 0U) {
        cp_text_char(text, ' ');
    }
    cp_text_add(text, sentence);
    return true;
}

/* Name the value of each part that the obligation depends on: the parts of its
 * objects, or else the parts of the match. If they do not all fit, the code of
 * all values follows. Thus another value gives another text. */
static void add_values(const CpRcCircuit *c, CpText *text)
{
    const uint32_t *parts = c->drawn_count > 0U ? c->drawn : c->named;
    size_t count = c->drawn_count > 0U ? c->drawn_count : c->named_count;
    uint64_t hash = cp_board_hash_start();
    bool complete = true;
    for (size_t i = 0U; i < count; ++i) {
        char value[LABEL_CAP];
        char line[2U * (size_t)LABEL_CAP + 8U];
        char full[CP_NAME_CAP];
        CpText sentence;
        CpBoardText raw = cp_rc_part_of(c, parts[i])->value;
        cp_rc_hash_text(c, &hash, raw);
        clean_label(c, raw, value, sizeof value);
        cp_text_init(&sentence, line, sizeof line);
        item_label(c, cp_rc_item_part(parts[i]), full);
        cp_text_add(&sentence, full);
        cp_text_add(&sentence, " is ");
        cp_text_add(&sentence, value[0] == '\0' ? "without a value" : value);
        cp_text_char(&sentence, '.');
        complete = (bool)(complete && raw.len < (uint32_t)LABEL_CAP
                          && text->len < (size_t)VALUES_LEN && add_sentence(text, line));
    }
    char code[32];
    if (!complete && cp_hash_format(code, hash)) {
        (void)add_sentence(text, "Code of all values:");
        (void)add_sentence(text, code);
    }
}

/* Say why the circuit needs the obligation. */
static void write_reason(const CpRcCircuit *c, char *out, size_t cap)
{
    const CpRecogMatch *match = c->match;
    CpText text;
    cp_text_init(&text, out, cap);
    add_values(c, &text);
    /* The other capacitors of an IC do not matter for this one. */
    bool one = (bool)(match->kind == CP_RECOG_DECOUPLING);
    if (one) {
        (void)add_sentence(&text, c->last_fact);
    }
    bool fits = !one;
    for (size_t i = 0U; i < match->fact_count && fits; ++i) {
        fits = add_sentence(&text, match->facts[i]);
    }
}

void cp_rc_hash_word(uint64_t *hash, uint32_t value)
{
    const unsigned char bytes[4] = {
        (unsigned char)(value & 255U), (unsigned char)((value >> 8U) & 255U),
        (unsigned char)((value >> 16U) & 255U), (unsigned char)((value >> 24U) & 255U)
    };
    cp_hash_fnv1a_update(hash, bytes, sizeof bytes);
}

/* A hash of the rule and the objects. Two hashes with another start make it
 * hard to give two obligations the same place with names in a board. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static uint64_t draft_key(const CpRcCircuit *c, CpOblRuleId rule, uint32_t start)
{
    const CpRecogDraft *draft = &c->r->draft;
    uint64_t key = cp_board_hash_start();
    cp_rc_hash_word(&key, start);
    cp_rc_hash_word(&key, (uint32_t)rule);
    for (size_t i = 0U; i < draft->count; ++i) {
        const CpOblObject *object = &draft->objects[i];
        cp_rc_hash_word(&key, (uint32_t)object->kind);
        cp_rc_hash_word(&key, (uint32_t)object->role);
        cp_hash_fnv1a_text(&key, object->uuid);
        cp_hash_fnv1a_text(&key, "\n");
        cp_hash_fnv1a_text(&key, object->pin);
        cp_hash_fnv1a_text(&key, "\n");
        cp_hash_fnv1a_text(&key, object->name);
        cp_hash_fnv1a_text(&key, "\n");
    }
    return key;
}

/* The place of the obligation in the table of this run: its own place, or a
 * free one. NULL if the table is full. */
static CpRecogSeen *seen_place(CpRcCircuit *c, CpOblRuleId rule)
{
    uint64_t key = draft_key(c, rule, 0U);
    uint64_t other = draft_key(c, rule, 1U);
    for (size_t step = 0U; step < (size_t)CP_RECOG_SEEN; ++step) {
        CpRecogSeen *place = &c->r->seen[(size_t)((key + step) % (uint64_t)CP_RECOG_SEEN)];
        c->r->steps++;
        if (place->number == 0U || (place->key == key && place->other == other)) {
            place->key = key;
            place->other = other;
            return place;
        }
    }
    return NULL;
}

/* True if the draft has an object with each role that the rule needs. A board
 * without a ground net has no return net, for example. The match then says so. */
static bool has_roles(CpRcCircuit *c, CpOblRuleId id)
{
    const CpOblRule *rule = cp_obl_rule(id);
    const CpRecogDraft *draft = &c->r->draft;
    unsigned roles = 0U;
    for (size_t i = 0U; i < draft->count; ++i) {
        roles |= 1U << (unsigned)draft->objects[i].role;
    }
    if (rule == NULL || (roles & rule->roles) == rule->roles) {
        return true;
    }
    cp_rc_match_missing(c, "Nothing shows one ground net for the return, so some obligations are not proposed.",
                        cp_rc_item_none());
    return false;
}

void cp_rc_draft_rank(CpRcCircuit *c, uint16_t rank)
{
    CpRecogDraft *draft = &c->r->draft;
    if (draft->count > 0U) {
        draft->objects[draft->count - 1U].rank = rank;
    }
}

void cp_rc_draft_propose(CpRcCircuit *c, CpOblRuleId rule, const char *text)
{
    const CpRecogDraft *draft = &c->r->draft;
    char statement[CP_OBL_TEXT_CAP];
    char match[CP_OBL_TEXT_CAP];
    CpText line;
    uint32_t number = 0U;
    if (c->failed || c->set == NULL || c->match->possible) {
        return;
    }
    if (draft->unusable || draft->count == 0U) {
        c->r->examined.unnamed++;
        return;
    }
    if (!has_roles(c, rule)) {
        return;
    }
    if (draft->repeated) {
        cp_rc_match_missing(c, "An obligation has the same pad, part or net two times, so it is not proposed.",
                            cp_rc_item_none());
        return;
    }
    CpRecogSeen *place = seen_place(c, rule);
    const uint32_t own = (uint32_t)c->r->match_count;
    if (place != NULL && place->number != 0U) {
        if (place->match != own) {
            place->match = own;
            record_number(c, place->number);
        }
        return;
    }
    cp_text_init(&line, statement, sizeof statement);
    cp_text_add(&line, c->match->name);
    cp_text_add(&line, ": ");
    cp_text_add(&line, text);
    write_reason(c, match, sizeof match);
    CpOblDraft item = {0};
    item.rule = rule;
    item.origin = CP_OBL_ORIGIN_ENGINE;
    item.unconfirmed = true;
    item.statement = statement;
    item.match = match;
    item.objects = draft->objects;
    item.object_count = draft->count;
    size_t before = c->set->count;
    if (!cp_obl_add(c->set, &item, &number, c->error)) {
        c->failed = true;
        return;
    }
    if (place != NULL) {
        place->number = number;
        place->match = own;
    }
    c->r->added += c->set->count - before;
    record_number(c, number);
}

static bool names_item(const CpRcCircuit *c, const CpOblObject *object, CpRcItem item)
{
    if (item.kind == CP_BOARD_KIND_NONE) {
        return (bool)(object->kind == CP_OBL_OBJECT_NET
                      && cp_board_text_is(c->board, c->board->nets[item.index].name, object->name));
    }
    const CpBoardPad *pad = cp_rc_pad_of(c, item.index);
    return (bool)(object->kind == CP_OBL_OBJECT_PIN
                  && cp_board_text_is(c->board, pad->number, object->pin)
                  && cp_board_text_is(c->board, cp_rc_part_of(c, pad->footprint)->source.uuid,
                                      object->uuid));
}

/* True if the item is the only served object. */
static bool serves_only(const CpRcCircuit *c, const CpObligation *item, CpRcItem serves)
{
    size_t served = 0U;
    for (size_t i = 0U; i < item->object_count; ++i) {
        const CpOblObject *object = cp_obl_object(c->set, item, i);
        if (object->role != CP_OBL_ROLE_SERVES) {
            continue;
        }
        if (!names_item(c, object, serves)) {
            return false;
        }
        served++;
    }
    return (bool)(served == 1U);
}

/* The part of the first object with the role SUBJECT, or CP_BOARD_NONE. */
static uint32_t first_subject(const CpRcCircuit *c, const CpObligation *item)
{
    for (size_t i = 0U; i < item->object_count; ++i) {
        const CpOblObject *object = cp_obl_object(c->set, item, i);
        if (object->role == CP_OBL_ROLE_SUBJECT) {
            return cp_rc_part_by_uuid(c, object->uuid);
        }
    }
    return CP_BOARD_NONE;
}

uint32_t cp_rc_select_capacitor(const CpRcCircuit *c, CpOblRuleId rule, CpRcItem serves,
                                const CpRcPlace *place)
{
    for (size_t i = 0U; i < c->earlier; ++i) {
        const CpObligation *item = &c->set->items[i];
        c->r->steps++;
        if (item->rule != rule || !item->matched || !serves_only(c, item, serves)) {
            continue;
        }
        uint32_t part = first_subject(c, item);
        if (fits_place(c, part, place)) {
            return part;
        }
    }
    return nearest_capacitor(c, place);
}
