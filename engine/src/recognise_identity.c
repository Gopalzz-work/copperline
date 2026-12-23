#include "recognise_circuit.h"
#include "recognise_name.h"
#include "board_workspace.h"

/* The identity of an object: a hash of what it is in the current design. The
 * obligations of the engine and those of an agent use the same hash. */

static uint64_t not_zero(uint64_t hash)
{
    return hash == 0U ? 1U : hash;
}

/* True for the name of a field with a part number, such as "MPN" or
 * "Manufacturer_Part_Number". */
static bool is_part_number(const CpRcCircuit *c, CpBoardText field)
{
    char name[CP_NAME_CAP];
    cp_rc_circuit_upper(c, field, name);
    if (cp_rc_name_has(name, " PRICE* STOCK* URL LINK* ")) {
        return false;
    }
    return (bool)(cp_rc_name_has(name, " MPN* PN PARTNO PARTNUM LCSC* JLCPCB* SKU ")
                  || cp_rc_name_contains(name, "PARTNUMBER")
                  || (cp_rc_name_has(name, " P ") && cp_rc_name_has(name, " N "))
                  || (cp_rc_name_has(name, " PART ")
                      && (cp_rc_name_has(name, " NUMBER NO NUM NR ")
                          || cp_rc_name_contains(name, "#"))));
}

/* The data of a part, without its nets. */
static uint64_t hash_data(const CpRcCircuit *c, uint32_t part)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    uint64_t hash = cp_board_hash_start();
    cp_rc_hash_text(c, &hash, fp->library_id);
    cp_rc_hash_text(c, &hash, fp->value);
    cp_rc_hash_word(&hash, fp->attributes & (uint32_t)CP_BOARD_FOOTPRINT_DNP);
    for (uint32_t i = 0U; i < fp->label_count; ++i) {
        const CpBoardLabel *label = &c->board->labels[fp->first_label + i];
        if (label->name.len > 0U && is_part_number(c, label->name)) {
            cp_rc_hash_text(c, &hash, label->name);
            cp_rc_hash_text(c, &hash, label->text);
        }
    }
    return not_zero(hash);
}

static uint64_t name_identity(const CpRcCircuit *c, uint32_t net)
{
    uint64_t hash = cp_board_hash_start();
    cp_rc_hash_text(c, &hash, c->board->nets[net].name);
    return not_zero(hash);
}

/* Add the data of a part to a hash. */
static void hash_part_data(const CpRcCircuit *c, uint64_t *hash, uint32_t part)
{
    uint64_t data = c->r->part_data[part];
    cp_rc_hash_word(hash, (uint32_t)(data & UINT32_MAX));
    cp_rc_hash_word(hash, (uint32_t)(data >> 32U));
}

/* One pin with its net. */
static uint64_t hash_pin(const CpRcCircuit *c, uint32_t pad)
{
    static const CpBoardText none = {0U, 0U};
    const CpBoardPad *item = cp_rc_pad_of(c, pad);
    uint64_t hash = cp_board_hash_start();
    cp_rc_hash_text(c, &hash, item->number);
    cp_rc_hash_text(c, &hash, item->net < c->board->net_count ? c->board->nets[item->net].name
                                                               : none);
    return hash;
}

/* The data of the part, and the pins with their nets in any order. */
uint64_t cp_rc_part_identity(const CpRcCircuit *c, uint32_t part)
{
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    uint64_t sum = 0U;
    if (c->r->part_data[part] == 0U) {
        return 0U;
    }
    for (uint32_t i = 0U; i < fp->pad_count; ++i) {
        sum += hash_pin(c, fp->first_pad + i);
    }
    hash_part_data(c, &sum, part);
    return not_zero(sum);
}

/* The data of the part and the net of the pin. More than one pad can have the
 * number of the pin. */
uint64_t cp_rc_pin_identity(const CpRcCircuit *c, uint32_t pad)
{
    uint32_t part = cp_rc_pad_of(c, pad)->footprint;
    if (part >= c->board->counts.footprints || c->r->part_data[part] == 0U) {
        return 0U;
    }
    const CpBoardFootprint *fp = cp_rc_part_of(c, part);
    uint64_t sum = 0U;
    for (uint32_t i = fp->first_pad; i < fp->first_pad + fp->pad_count; ++i) {
        if (cp_board_text_equal(c->board, cp_rc_pad_of(c, i)->number, cp_rc_pad_of(c, pad)->number)) {
            sum += hash_pin(c, i);
        }
    }
    hash_part_data(c, &sum, part);
    return not_zero(sum);
}

/* The name and the pins of a net. The order of the pins has no meaning. */
static uint64_t identify_net(const CpRcCircuit *c, uint32_t net)
{
    uint64_t sum = name_identity(c, net);
    uint32_t pads = cp_rc_net_pads(c, net);
    for (uint32_t i = 0U; i < pads; ++i) {
        const CpBoardPad *pad = cp_rc_pad_of(c, cp_rc_net_pad(c, net, i));
        if (pad->footprint == CP_BOARD_NONE || c->r->part_data[pad->footprint] == 0U) {
            return 0U;
        }
        uint64_t hash = cp_board_hash_start();
        cp_rc_hash_text(c, &hash, cp_rc_part_of(c, pad->footprint)->source.uuid);
        cp_rc_hash_text(c, &hash, pad->number);
        hash_part_data(c, &hash, pad->footprint);
        sum += hash;
    }
    return not_zero(sum);
}

/* ---- Parts by UUID ----------------------------------------------------- */

static uint64_t hash_uuid(const char *uuid, size_t len)
{
    uint64_t hash = cp_board_hash_start();
    for (size_t i = 0U; i < len; ++i) {
        cp_rc_hash_word(&hash, (uint32_t)(unsigned char)cp_rc_name_capital(uuid[i]));
    }
    return hash;
}

/* The place of the UUID in the table: its own place or a free one. NULL if the
 * table is full, but it has twice the places that the parts need. */
static uint32_t *uuid_place(const CpRcCircuit *c, const char *uuid, size_t len)
{
    uint64_t start = hash_uuid(uuid, len);
    for (size_t step = 0U; step < (size_t)CP_RECOG_PART_TABLE; ++step) {
        uint32_t *place = &c->r->part_table[(size_t)((start + step) % (uint64_t)CP_RECOG_PART_TABLE)];
        if (*place == 0U) {
            return place;
        }
        CpBoardText other = cp_rc_part_of(c, *place - 1U)->source.uuid;
        bool same = (bool)((size_t)other.len == len);
        for (size_t i = 0U; same && i < len; ++i) {
            same = (bool)(cp_rc_name_capital(c->board->text[other.start + i])
                          == cp_rc_name_capital(uuid[i]));
        }
        if (same) {
            return place;
        }
    }
    return NULL;
}

uint32_t cp_rc_part_by_uuid(const CpRcCircuit *c, const char *uuid)
{
    size_t len = 0U;
    while (len < (size_t)CP_OBL_UUID_CAP && uuid[len] != '\0') {
        len++;
    }
    const uint32_t *place = len == 0U ? NULL : uuid_place(c, uuid, len);
    return place == NULL || *place == 0U ? CP_BOARD_NONE : *place - 1U;
}

/* Two parts with one UUID cannot be told apart, so their identity is 0. */
void cp_rc_circuit_identify(CpRcCircuit *c)
{
    for (size_t i = 0U; i < (size_t)CP_RECOG_PART_TABLE; ++i) {
        c->r->part_table[i] = 0U;
    }
    for (uint32_t part = 0U; part < c->board->counts.footprints; ++part) {
        CpBoardText uuid = cp_rc_part_of(c, part)->source.uuid;
        uint32_t *place = uuid.len == 0U ? NULL
            : uuid_place(c, c->board->text + uuid.start, (size_t)uuid.len);
        c->r->part_data[part] = place == NULL ? 0U : hash_data(c, part);
        if (place != NULL && *place != 0U) {
            c->r->part_data[*place - 1U] = 0U;
            c->r->part_data[part] = 0U;
        } else if (place != NULL) {
            *place = part + 1U;
        }
    }
    for (uint32_t net = 0U; net < c->board->net_count; ++net) {
        c->r->net_identity[net] = identify_net(c, net);
    }
}

/* ---- Objects of an obligation ------------------------------------------ */

uint64_t cp_rc_net_identity(const CpRcCircuit *c, uint32_t net, CpOblRole role)
{
    return role == CP_OBL_ROLE_REFERENCE ? name_identity(c, net) : c->r->net_identity[net];
}

/* A rule area: its name, layers, keepout settings and outline with its holes. */
static uint64_t area_identity(const CpRcCircuit *c, const CpBoardZone *zone)
{
    uint64_t hash = cp_board_hash_start();
    cp_rc_hash_text(c, &hash, zone->name);
    cp_rc_hash_word(&hash, zone->keepout);
    for (uint32_t row = 0U; row < c->board->layer_count; ++row) {
        if (cp_board_layer_has(zone->layers, (CpBoardLayer)row)) {
            cp_rc_hash_text(c, &hash, c->board->layers[row].name);
        }
    }
    for (uint32_t i = 0U; i < zone->outline_count; ++i) {
        const CpBoardPolygon *line = &c->board->polygons[zone->first_polygon + i];
        cp_rc_hash_word(&hash, line->point_count);
        for (uint32_t k = 0U; k < line->point_count; ++k) {
            CpBoardPoint point = c->board->points[line->first_point + k];
            cp_rc_hash_word(&hash, (uint32_t)point.x);
            cp_rc_hash_word(&hash, (uint32_t)point.y);
        }
        for (uint32_t k = 0U; k < line->arc_count; ++k) {
            cp_rc_hash_word(&hash, c->board->arcs[line->first_arc + k]);
        }
    }
    return hash == 0U ? 1U : hash;
}

/* A zone, track or via: its net, or its area if it is a rule area. */
static uint64_t copper_identity(const CpRcCircuit *c, const char *uuid)
{
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    CpBoardFacts facts;
    if (cp_board_uuid_find(c->board, uuid, &ref) != 1U) {
        return 0U;
    }
    if (ref.kind == CP_BOARD_KIND_ZONE && c->board->zones[ref.index].rule_area) {
        return area_identity(c, &c->board->zones[ref.index]);
    }
    if (!cp_board_facts(c->board, ref, &facts) || facts.net >= c->board->net_count) {
        return 0U;
    }
    return name_identity(c, facts.net);
}

static uint64_t object_identity(const CpRcCircuit *c, const CpOblObject *object)
{
    if (object->kind == CP_OBL_OBJECT_NET) {
        uint32_t net = cp_board_net_find(c->board, object->name);
        return net < c->board->net_count ? cp_rc_net_identity(c, net, object->role) : 0U;
    }
    if (object->kind == CP_OBL_OBJECT_PART) {
        uint32_t part = cp_rc_part_by_uuid(c, object->uuid);
        return part == CP_BOARD_NONE ? 0U : cp_rc_part_identity(c, part);
    }
    if (object->kind == CP_OBL_OBJECT_PIN) {
        uint32_t part = cp_rc_part_by_uuid(c, object->uuid);
        uint32_t pad = part == CP_BOARD_NONE ? CP_BOARD_NONE
            : cp_board_pad_find(c->board, part, object->pin, 0U);
        return pad == CP_BOARD_NONE ? 0U : cp_rc_pin_identity(c, pad);
    }
    if (object->kind == CP_OBL_OBJECT_ZONE || object->kind == CP_OBL_OBJECT_TRACK
        || object->kind == CP_OBL_OBJECT_VIA) {
        return copper_identity(c, object->uuid);
    }
    return 0U; /* A symbol is not on the board. */
}

uint64_t cp_recog_identity(CpRecognition *result, const CpBoardIndex *board,
                           const CpOblObject *object)
{
    CpRcCircuit c = {0};
    c.r = result;
    c.board = board;
    return object_identity(&c, object);
}

bool cp_recog_identify(CpRecognition *result, const CpBoardIndex *board, CpOblSet *set,
                       CpError *error)
{
    uint64_t identities[CP_OBL_OBJECTS_EACH];
    for (size_t i = 0U; i < set->count; ++i) {
        const CpObligation *item = &set->items[i];
        size_t count = item->object_count;
        for (size_t k = 0U; k < count && k < (size_t)CP_OBL_OBJECTS_EACH; ++k) {
            identities[k] = cp_recog_identity(result, board, cp_obl_object(set, item, k));
        }
        if (!cp_obl_derive_identity(set, item->number, identities, count, error)) {
            return false;
        }
    }
    return true;
}
