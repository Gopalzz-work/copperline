#include "measure_heat.h"
#include <math.h>
#include "measure_current.h"

/* The heat of a part: CP_OBL_FAMILY_HEAT.
 *
 * Four rules need only the geometry. The temperature needs the cooling of the board, and nobody
 * gives it. */

enum {
    /* The value of an area is in millionths of a square millimetre: one is this many square
     * nanometres. */
    AREA_UNIT = 1000000,
    /* A via of the net this near to the thermal pad was probably meant to be in it. */
    NEAR = 2000000
};

static const CpBoardRef no_object = {CP_BOARD_KIND_NONE, 0U};

/* ---- The two rules for the thermal pad -------------------------------------------------- */

static bool is_subject(CpMeasure *m, const CpMeasureObject *object)
{
    if (object->object->kind == CP_OBL_OBJECT_PIN || object->object->kind == CP_OBL_OBJECT_PART) {
        return true;
    }
    cp_measure_incomplete(m, "This rule needs a part or its thermal pin as the subject.");
    return false;
}

bool cp_measure_thermal_pad(CpMeasure *m, const CpMeasureObject *object, CpMeasurePad *pad)
{
    CpMeasureLargest best;
    if (!is_subject(m, object)) {
        return false;
    }
    cp_measure_largest_pad(m, object, &best);
    if (!best.found || !best.single) {
        cp_measure_say_object(m, object->ref);
        cp_measure_incomplete(m, best.found ? " has several largest pads. Name its thermal pin."
                                            : " has no pad with copper.");
        return false;
    }
    *pad = best.pad;
    return true;
}

bool cp_measure_find_contact(CpMeasure *m, bool count, CpMeasureThermal *worst)
{
    const CpMeasureThermal none = {.found = false};
    *worst = none;
    for (uint32_t i = 0U; cp_measure_object_next(m, 1U << CP_OBL_ROLE_SUBJECT, &i); ++i) {
        CpMeasureHeatVias *vias = &m->heat_vias[0];
        CpMeasureContact contact = {.found = false};
        CpMeasurePad pad;
        if (!cp_measure_thermal_pad(m, &m->objects[i], &pad)
            || !cp_measure_pad_vias(m, &pad, vias)
            || !cp_measure_contact(m, &pad, vias, &contact)) {
            cp_measure_skipped(m, 1U);
            continue;
        }
        cp_measure_examined(m, 1U);
        cp_measure_compared(m, &m->objects[i]);
        /* The range of the number is that of all areas that can be the largest one. */
        const uint32_t more = contact.most - contact.vias;
        const uint32_t less = contact.vias - contact.least;
        const CpMeasureRange number = {contact.vias, contact.vias, more > less ? more : less};
        cp_measure_spread_range(&worst->all, count ? number : contact.range);
        const int64_t value = count ? (int64_t)contact.vias : contact.size.area;
        const int64_t least = count ? (int64_t)worst->contact.vias : worst->contact.size.area;
        if (!worst->found || value < least) {
            worst->found = true;
            worst->pad = pad;
            worst->vias = *vias;
            worst->contact = contact;
        }
    }
    return worst->found;
}

/* Three digits after the point are enough for a person. */
/* The area with three digits behind the point, as cp_measure_say_mm needs it. */
static int64_t shown_area(int64_t area)
{
    return (area / AREA_UNIT + 500) / 1000 * 1000;
}

static void say_area(CpMeasure *m, int64_t area)
{
    cp_measure_say_mm(m, shown_area(area));
    cp_measure_say(m, "2");
}

static void say_neck(CpMeasure *m, const CpMeasureAreaSize *size)
{
    if (size->has_neck) {
        cp_measure_say(m, " Behind a neck of ");
        cp_measure_say_mm(m, (int64_t)llround(size->neck));
        cp_measure_say(m, " are ");
        say_area(m, size->behind);
        cp_measure_say(m, " more, which do not count.");
    }
}

static void say_between(CpMeasure *m, const int64_t between[2])
{
    if (shown_area(between[0]) != shown_area(between[1])) {
        cp_measure_say(m, " It is not clear if this copper is a neck: the relief of another pad joins an opening there, or a "
                          "clearance hole is large. So the area is from ");
        say_area(m, between[0]);
        cp_measure_say(m, " to ");
        say_area(m, between[1]);
        cp_measure_say(m, ".");
    }
}

static void say_contact(CpMeasure *m, const CpMeasureThermal *thermal)
{
    const CpMeasureContact *contact = &thermal->contact;
    if (!contact->found) {
        cp_measure_say(m, thermal->vias.count == 0U
            ? "No via has its center in the thermal pad "
            : "No via reaches filled copper that is as wide as the thermal pad ");
        cp_measure_say_object(m, thermal->pad.ref);
        cp_measure_say(m, ".");
        return;
    }
    cp_measure_say_count(m, contact->vias, "via");
    cp_measure_say(m, " in the thermal pad ");
    cp_measure_say_object(m, thermal->pad.ref);
    cp_measure_say(m, contact->vias == 1U ? " connects to " : " connect to ");
    say_area(m, contact->size.area);
    cp_measure_say(m, " of ");
    cp_measure_say_net(m, thermal->pad.net);
    cp_measure_say(m, " on ");
    cp_measure_say_layer(m, contact->layer);
    cp_measure_say(m, ".");
}

static void place_pad(CpMeasure *m, const CpMeasurePad *pad, CpBoardRef other)
{
    const CpMeasurePlace place = {pad->center, pad->layer, pad->ref, other};
    cp_measure_place(m, &place);
}

/* Name the vias of the net directly beside the pad. */
static size_t place_near_vias(CpMeasure *m, const CpMeasurePad *pad)
{
    size_t count = 0U;
    if (pad->net >= m->index->net_count) {
        return 0U;
    }
    const CpBoardNet *net = &m->index->nets[pad->net];
    const CpBoardBox box =
        cp_measure_larger_box(m->index->pads[pad->ref.index].box, (int64_t)NEAR);
    for (uint32_t i = 0U; i < net->item_count; ++i) {
        const CpBoardRef ref = m->index->net_items[net->first_item + i];
        if (ref.kind != CP_BOARD_KIND_VIA) {
            continue;
        }
        const CpBoardPoint at = m->index->vias[ref.index].position;
        if (cp_measure_box_has(box, at) && !cp_measure_in_pad(m, pad, at)) {
            const CpMeasurePlace place = {at, pad->layer, ref, pad->ref};
            cp_measure_place(m, &place);
            count++;
        }
    }
    return count;
}

static void measure_pad_vias(CpMeasure *m)
{
    CpMeasureThermal thermal;
    if (!cp_measure_find_contact(m, true, &thermal)) {
        return;
    }
    const uint32_t others = thermal.vias.count - thermal.contact.vias;
    CpMeasureRange range = cp_measure_spread_smallest(&thermal.all);
    range.low *= (int64_t)CP_OBL_SCALE;
    range.high *= (int64_t)CP_OBL_SCALE;
    range.error *= (int64_t)CP_OBL_SCALE;
    cp_measure_value(m, range);
    say_contact(m, &thermal);
    if (others > 0U && thermal.contact.found) {
        cp_measure_say(m, " ");
        cp_measure_say_count(m, others, "via");
        cp_measure_say(m, others == 1U ? " in it reaches only other copper."
                                       : " in it reach only other copper.");
    }
    place_pad(m, &thermal.pad, no_object);
    const size_t near = place_near_vias(m, &thermal.pad);
    if (near > 0U) {
        cp_measure_say(m, " ");
        cp_measure_say_count(m, near, "via");
        cp_measure_say(m, near == 1U ? " of its net is beside the pad."
                                     : " of its net are beside the pad.");
    }
}

CpMeasureRange cp_measure_area_value(CpMeasureRange area)
{
    const CpMeasureRange range = {area.low / AREA_UNIT, area.high / AREA_UNIT,
                                  area.error > 0 ? area.error / AREA_UNIT + 1 : 0};
    return range;
}

static void place_neck(CpMeasure *m, const CpMeasureAreaSize *size, CpBoardLayer layer,
                       CpBoardRef pad)
{
    if (size->has_neck) {
        const CpMeasurePlace place = {size->neck_at, layer, pad, no_object};
        cp_measure_place(m, &place);
    }
}

static void measure_plane_contact(CpMeasure *m)
{
    CpMeasureThermal thermal;
    if (!cp_measure_find_contact(m, false, &thermal)) {
        return;
    }
    const CpMeasureContact *contact = &thermal.contact;
    cp_measure_value(m, cp_measure_area_value(cp_measure_spread_smallest(&thermal.all)));
    say_contact(m, &thermal);
    if (contact->spokes > 0U) {
        cp_measure_say(m, " ");
        cp_measure_say_count(m, contact->spokes, "via");
        cp_measure_say(m, contact->spokes == 1U ? " connects" : " connect");
        cp_measure_say(m, " only through spokes. Then also use heat.temperature.");
    }
    say_neck(m, &contact->size);
    say_between(m, contact->between);
    place_pad(m, &thermal.pad, contact->found ? contact->first : no_object);
    place_neck(m, &contact->size, contact->layer, thermal.pad.ref);
}

/* ---- The copper of the pad ---------------------------------------------------------------- */

typedef struct {
    bool found;
    CpMeasurePad pad;
    CpMeasureAreaSize size;
    CpMeasureRange range; /* In square nanometres. */
    int64_t between[2]; /* The two areas if it is not clear what is a neck. They are equal if it is clear. */
} Copper;

static CpMeasureRange range_of_size(const CpMeasureAreaSize *size)
{
    const CpMeasureRange range = {size->area, size->area, size->error};
    return range;
}

/* The copper of a pad on one layer, with one answer to each place where it is not clear if it is a neck. */
static bool measure_area(CpMeasure *m, const CpMeasurePad *pad, CpMeasureAreas *areas, CpMeasureAreaSize *size)
{
    const CpMeasureAreaSize alone = {.area = (int64_t)llround(pad->area)};
    *size = alone;
    if (!cp_measure_areas(m, areas)) {
        return false;
    }
    const uint32_t area = cp_measure_area_at(m, areas, pad->center);
    return (bool)(area == CP_BOARD_NONE || cp_measure_area_size(m, areas, area, size));
}

/* The copper of a pad on one layer. width is that of the thermal pad. */
static bool measure_copper(CpMeasure *m, int64_t width, Copper *copper)
{
    const CpMeasurePad *pad = &copper->pad;
    CpMeasureAreas areas = {.net = pad->net, .layer = pad->layer, .pin = pad->ref.index,
                            .pad = pad->ref, .width = width};
    const CpMeasureAreaSize alone = {.area = (int64_t)llround(pad->area)};
    CpMeasureAreaSize more;
    copper->size = alone;
    copper->range = range_of_size(&alone);
    copper->between[0] = alone.area;
    copper->between[1] = alone.area;
    if (pad->net >= m->index->net_count) {
        return true; /* Without a net, no other copper connects. */
    }
    if (!cp_measure_is_known(m, pad->net, pad->layer)) {
        return false;
    }
    areas.part = cp_measure_bare_part(m, pad->net, pad->layer, pad->center);
    if (areas.part <= 0) {
        return true;
    }
    if (!measure_area(m, pad, &areas, &copper->size)) {
        return false;
    }
    copper->range = range_of_size(&copper->size);
    copper->between[0] = copper->size.area;
    copper->between[1] = copper->size.area;
    if (!areas.unsure) {
        return true;
    }
    areas.all = true;
    if (!measure_area(m, pad, &areas, &more)) {
        return false;
    }
    if (more.area != copper->size.area) {
        copper->range = cp_measure_range_of(copper->range, range_of_size(&more));
        copper->between[1] = more.area;
    }
    return true;
}

/* For a plated pin, take the layer with the largest area. largest is the thermal pad. */
static bool measure_pad(CpMeasure *m, const CpMeasureLargest *largest, uint32_t pad, Copper *best)
{
    const bool plated = (bool)(m->index->pads[pad].type == CP_BOARD_PAD_THRU_HOLE);
    const CpBoardLayer side = cp_measure_pad_side(m, pad);
    const uint32_t end = plated ? m->index->copper_count : (uint32_t)side + 1U;
    const Copper none = {.found = false};
    CpMeasureSpread layers = {.found = false};
    *best = none;
    for (uint32_t i = plated ? 0U : (uint32_t)side; i < end; ++i) {
        Copper next = {.found = true};
        if (!cp_measure_read_pad(m, pad, (CpBoardLayer)i, &next.pad)) {
            continue;
        }
        if (!measure_copper(m, largest->pad.width, &next)) {
            return false;
        }
        cp_measure_spread_range(&layers, next.range);
        if (!best->found || next.size.area > best->size.area) {
            *best = next;
        }
    }
    best->range = cp_measure_spread_largest(&layers);
    return best->found;
}

static bool is_plated(CpMeasure *m, uint32_t pad)
{
    bool plated = false;
    for (uint32_t i = 0U; !plated && cp_measure_own_next(m, pad, &i); ++i) {
        plated = (bool)(m->index->pads[i].type == CP_BOARD_PAD_THRU_HOLE);
    }
    return plated;
}

/* A thermal pad with vias in the footprint can have a pad on the other side of the board. The two are one plated pin, so
 * take the side with the largest area. */
static bool measure_sides(CpMeasure *m, uint32_t pad, const CpMeasureLargest *largest, Copper *best)
{
    const bool plated = is_plated(m, pad);
    const Copper none = {.found = false};
    CpMeasureSpread sides = {.found = false};
    *best = none;
    for (uint32_t i = 0U; cp_measure_pin_next(m, pad, &i); ++i) {
        Copper next;
        if (i != pad && (!plated || !cp_measure_is_opposite(m, i, largest))) {
            continue;
        }
        if (!measure_pad(m, largest, i, &next)) {
            return false;
        }
        cp_measure_spread_range(&sides, next.range);
        if (!best->found || next.size.area > best->size.area) {
            *best = next;
        }
    }
    best->range = cp_measure_spread_largest(&sides);
    return best->found;
}

/* The smallest area of the largest pads. */
static bool measure_subject(CpMeasure *m, const CpMeasureObject *object, Copper *least)
{
    CpMeasureLargest largest;
    const Copper none = {.found = false};
    CpMeasureSpread pads = {.found = false};
    *least = none;
    if (!is_subject(m, object)) {
        return false;
    }
    cp_measure_largest_pad(m, object, &largest);
    if (!largest.found) {
        cp_measure_say_object(m, object->ref);
        cp_measure_incomplete(m, " has no pad with copper.");
        return false;
    }
    for (uint32_t i = 0U; cp_measure_pad_next(m, object, &i); ++i) {
        Copper next;
        if (!cp_measure_is_largest(m, i, &largest)) {
            continue;
        }
        if (!measure_sides(m, i, &largest, &next)) {
            return false;
        }
        cp_measure_spread_range(&pads, next.range);
        if (!least->found || next.size.area < least->size.area) {
            *least = next;
        }
    }
    least->range = cp_measure_spread_smallest(&pads);
    return least->found;
}

static void measure_copper_area(CpMeasure *m)
{
    Copper worst = {.found = false};
    CpMeasureSpread all = {.found = false};
    for (uint32_t i = 0U; cp_measure_object_next(m, 1U << CP_OBL_ROLE_SUBJECT, &i); ++i) {
        Copper next;
        if (!measure_subject(m, &m->objects[i], &next)) {
            cp_measure_skipped(m, 1U);
            continue;
        }
        cp_measure_examined(m, 1U);
        cp_measure_compared(m, &m->objects[i]);
        cp_measure_spread_range(&all, next.range);
        if (!worst.found || next.size.area < worst.size.area) {
            worst = next;
        }
    }
    if (!worst.found) {
        return;
    }
    cp_measure_value(m, cp_measure_area_value(cp_measure_spread_smallest(&all)));
    cp_measure_say_object(m, worst.pad.ref);
    cp_measure_say(m, " has ");
    say_area(m, worst.size.area);
    cp_measure_say(m, " of copper on ");
    cp_measure_say_layer(m, worst.pad.layer);
    cp_measure_say(m, ". The pad itself has ");
    say_area(m, (int64_t)llround(worst.pad.area));
    cp_measure_say(m, ".");
    say_neck(m, &worst.size);
    say_between(m, worst.between);
    place_pad(m, &worst.pad, no_object);
    place_neck(m, &worst.size, worst.pad.layer, worst.pad.ref);
}

/* ---- Sensitive parts --------------------------------------------------------------------- */

static CpBoardRef part_ref(uint32_t part)
{
    const CpBoardRef ref = {CP_BOARD_KIND_FOOTPRINT, part};
    return ref;
}

/* The distance of the areas of two parts. Return false if one of them has no area. */
static bool compare_parts(CpMeasure *m, uint32_t hot, uint32_t other, CpMeasureGap *best)
{
    CpMeasureArea areas[2];
    CpGeomGap gap = {0, {0, 0}, {0, 0}};
    cp_geom_shapes_clear(&m->others);
    const bool has_hot = cp_measure_area(m, hot, &areas[0]);
    cp_geom_shapes_clear(&m->others);
    if (!has_hot || !cp_measure_area(m, other, &areas[1])) {
        cp_measure_say_object(m, part_ref(has_hot ? other : hot));
        cp_measure_say(m, " has neither a courtyard nor shapes, so it has no area.");
        return false;
    }
    if (cp_geom_distance(&areas[0].shape, &areas[1].shape, &gap) != CP_GEOM_OK) {
        cp_measure_geom_failed(m, CP_GEOM_FULL);
        return false;
    }
    if (!best->found || gap.distance < best->distance) {
        const CpMeasureGap next = {.found = true, .distance = gap.distance, .from = gap.from,
                                   .to = gap.to, .layer = (CpBoardLayer)CP_BOARD_NO_LAYER,
                                   .one = part_ref(hot), .two = part_ref(other)};
        *best = next;
    }
    return true;
}

/* Compare one hot part with all sensitive parts. */
static void compare_all(CpMeasure *m, uint32_t hot, CpMeasureGap *best)
{
    const unsigned away = 1U << CP_OBL_ROLE_AWAY_FROM;
    for (uint32_t i = 0U; cp_measure_object_next(m, away, &i); ++i) {
        const uint32_t part = m->objects[i].part;
        if (part == CP_BOARD_NONE) {
            cp_measure_incomplete(m, "Only a part can be sensitive to heat.");
        } else if (part == hot || !cp_measure_first_of_part(m, away, i)) {
            continue; /* The part itself, or one more pin of a part. */
        } else if (compare_parts(m, hot, part, best)) {
            cp_measure_examined(m, 1U);
            cp_measure_compared_part(m, 1U << CP_OBL_ROLE_SUBJECT,
                                     (CpBoardRef){CP_BOARD_KIND_FOOTPRINT, hot});
            cp_measure_compared_part(m, away, (CpBoardRef){CP_BOARD_KIND_FOOTPRINT, part});
        } else {
            cp_measure_skipped(m, 1U);
        }
    }
}

static void measure_sensitive_distance(CpMeasure *m)
{
    const unsigned subject = 1U << CP_OBL_ROLE_SUBJECT;
    CpMeasureGap best = {.found = false};
    for (uint32_t i = 0U; cp_measure_object_next(m, subject, &i); ++i) {
        if (m->objects[i].part == CP_BOARD_NONE) {
            cp_measure_incomplete(m, "This rule needs a part as the subject.");
        } else if (cp_measure_first_of_part(m, subject, i)) {
            compare_all(m, m->objects[i].part, &best);
        } else {
            continue; /* An earlier pin of this part was compared. */
        }
    }
    if (!best.found) {
        return;
    }
    /* A round shape in an area can have the error of its lines. */
    const CpMeasureRange range = {best.distance, best.distance,
                                  2 * (int64_t)CP_GEOM_ROUND_ERROR_NM};
    cp_measure_value(m, range);
    cp_measure_say(m, "The area of ");
    cp_measure_say_object(m, best.two);
    cp_measure_say(m, " is ");
    cp_measure_say_mm(m, best.distance);
    cp_measure_say(m, " from that of ");
    cp_measure_say_object(m, best.one);
    cp_measure_say(m, ".");
    cp_measure_gap_place(m, &best);
}

/* ---- The temperature --------------------------------------------------------------------- */

static bool has_copper(CpMeasure *m, const CpMeasureObject *object)
{
    CpMeasureLargest largest;
    if (!is_subject(m, object)) {
        return false;
    }
    cp_measure_largest_pad(m, object, &largest);
    if (!largest.found) {
        cp_measure_say_object(m, object->ref);
        cp_measure_incomplete(m, " has no pad with copper.");
    }
    return largest.found;
}

/* Only a lower limit: see cp_measure_least_temperature. */
static void measure_temperature(CpMeasure *m)
{
    const CpOblInput *power = cp_obl_input(m->set, m->item, CP_OBL_INPUT_POWER);
    size_t count = 0U;
    for (uint32_t i = 0U; cp_measure_object_next(m, 1U << CP_OBL_ROLE_SUBJECT, &i); ++i) {
        if (has_copper(m, &m->objects[i])) {
            cp_measure_compared(m, &m->objects[i]);
            count++;
        } else {
            cp_measure_skipped(m, 1U);
        }
    }
    if (power == NULL || power->value <= 0) {
        cp_measure_incomplete(m, "The obligation gives no power.");
    } else if (count > 0U) {
        cp_measure_examined(m, count);
        cp_measure_least_temperature(m);
    } else {
        /* The note already gives the reason. */
    }
}

/* ---- The rules --------------------------------------------------------------------------- */

void cp_measure_heat(CpMeasure *m, CpOblRuleId rule)
{
    switch (rule) {
    case CP_OBL_HEAT_PAD_VIAS:
        measure_pad_vias(m);
        break;
    case CP_OBL_HEAT_PLANE_CONTACT:
        measure_plane_contact(m);
        break;
    case CP_OBL_HEAT_COPPER_AREA:
        measure_copper_area(m);
        break;
    case CP_OBL_HEAT_SENSITIVE_DISTANCE:
        measure_sensitive_distance(m);
        break;
    case CP_OBL_HEAT_TEMPERATURE:
        measure_temperature(m);
        break;
    default:
        m->answer->value.ran = false;
        break;
    }
}
