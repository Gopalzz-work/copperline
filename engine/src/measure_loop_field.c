#include "measure_loop.h"
#include <math.h>
#include "geom_math.h"

/* The formulas for the inductance of a loop: see measure_loop.h. */

enum {
    POINTS = 4 /* Half of the places of the numeric integral. */
};

static const double PI = 3.14159265358979323846;
/* The magnetic constant divided by 2 pi, in nH for each mm. */
static const double UNIT = 0.2;
/* The impedance of the vacuum in ohm divided by the speed of light in mm/ns gives nH/mm. */
static const double FREE_SPACE = 376.730313 / 299.792458;

/* ---- Pieces of current -------------------------------------------------------------------- */

static double dot(CpLoopPoint one, CpLoopPoint two)
{
    return one.x * two.x + one.y * two.y + one.z * two.z;
}

static CpLoopPoint minus(CpLoopPoint one, CpLoopPoint two)
{
    const CpLoopPoint result = {one.x - two.x, one.y - two.y, one.z - two.z};
    return result;
}

static double length_of(const CpLoopWire *wire)
{
    const CpLoopPoint along = minus(wire->to, wire->from);
    return sqrt(dot(along, along));
}

/* Two parallel pieces of one length beside each other. The distance can be the radius of a
 * wire: the result is then the inductance of the wire alone. */
static double beside(double length, double distance)
{
    return UNIT * (length * asinh(length / distance)
                   - sqrt(length * length + distance * distance) + distance);
}

/* The field of one piece at a point, integrated along the piece, is the logarithm of this number.
 * soft is the square of a small distance that takes the place of the width of both pieces. */
static double field_at(const CpLoopWire *wire, double length, CpLoopPoint at, double soft)
{
    const CpLoopPoint first = minus(at, wire->from);
    const CpLoopPoint second = minus(at, wire->to);
    const double sum = sqrt(dot(first, first) + soft) + sqrt(dot(second, second) + soft);
    return (sum + length) / (sum - length);
}

/* The point at a part of the length of a piece. */
static CpLoopPoint point_of(const CpLoopWire *wire, double part)
{
    const CpLoopPoint along = minus(wire->to, wire->from);
    const CpLoopPoint point = {wire->from.x + part * along.x, wire->from.y + part * along.y,
                               wire->from.z + part * along.z};
    return point;
}

/* The distance between the two pieces is more than about three times their length. */
static bool is_far(const CpLoopWire *one, const CpLoopWire *two, double lengths)
{
    enum { TIMES = 4 };
    const CpLoopPoint apart = minus(point_of(one, 0.5), point_of(two, 0.5));
    return (bool)(dot(apart, apart) > (double)TIMES * (double)TIMES * lengths * lengths / 4.0);
}

/* The square of the distance that takes the place of the widths of two pieces.
 *
 * The product of both radii is too small for currents in opposite directions on two layers: the
 * middle of a wide piece is near to a narrow trace, but most of its current is not. The mean
 * distance from a line above the middle of a flat piece to its current is known exactly. The
 * width of the second piece adds not more than two times the square of its radius. */
static double soft_of(const CpLoopWire *one, const CpLoopWire *two)
{
    const double small = fmin(one->radius, two->radius);
    const double large = fmax(one->radius, two->radius);
    const double high = fabs(two->from.z - one->from.z);
    const bool flat = (bool)(fabs(one->to.z - one->from.z) + fabs(two->to.z - two->from.z) <= 0.0);
    if (!flat || high <= 0.0 || dot(minus(one->to, one->from), minus(two->to, two->from)) > 0.0) {
        return small * large;
    }
    return 2.0 * small * small + large * large
        + high * (sqrt(high * high + 4.0 * large * large) - high) / 2.0;
}

/* The energy between two pieces. The numeric integral has eight places along the second piece, or
 * two if it is far away: the error is then below 1/10000 of the result. soft is that of
 * field_at. */
static double between(const CpLoopWire *one, const CpLoopWire *two, double soft)
{
    static const double places[POINTS + 1] = {
        0.1834346424956498, 0.5255324099163290, 0.7966664774136267, 0.9602898564975363,
        0.5773502691896257};
    static const double weights[POINTS + 1] = {
        0.3626837833783620, 0.3137066458778873, 0.2223810344533745, 0.1012285362903763, 1.0};
    const CpLoopPoint first = minus(one->to, one->from);
    const CpLoopPoint second = minus(two->to, two->from);
    const double length = length_of(one);
    const double turn = dot(first, second);
    double sum = 0.0;
    if (fabs(turn) < 1e-9 * length) {
        return 0.0;
    }
    const bool far = is_far(one, two, length + length_of(two));
    for (int i = far ? (int)POINTS : 0; i < (far ? (int)POINTS + 1 : (int)POINTS); ++i) {
        const double low = field_at(one, length, point_of(two, (1.0 - places[i]) / 2.0), soft);
        const double high = field_at(one, length, point_of(two, (1.0 + places[i]) / 2.0), soft);
        sum += weights[i] / 2.0 * log(low * high);
    }
    return UNIT / 2.0 * turn / length * sum;
}

/* The image of a piece in the mirror. Its current goes back. */
static CpLoopWire image_of(const CpLoopWire *wire)
{
    CpLoopWire image = *wire;
    image.from.z = -wire->from.z;
    image.to.z = -wire->to.z;
    return image;
}

/* The energy of one piece alone. */
static double alone(const CpLoopWire *wire, bool mirror)
{
    const double length = length_of(wire);
    const double own = beside(length, wire->radius);
    if (!mirror) {
        return own;
    }
    if (wire->strip <= 0.0) {
        const CpLoopWire image = image_of(wire);
        return own - between(wire, &image, wire->radius * wire->radius);
    }
    /* The width of a flat piece has an effect on the field between it and the plane, so the
     * formula for a long trace takes the place of that for a wire. The ends stay the same. */
    const double height = wire->from.z;
    const double far = sqrt(4.0 * height * height + wire->radius * wire->radius);
    return own - beside(length, far)
        + length * (wire->strip - UNIT * log(far / wire->radius));
}

double cp_loop_energy(const CpLoopWire *wires, uint32_t count, bool mirror, double *rows)
{
    double sum = 0.0;
    for (uint32_t i = 0U; i < count; ++i) {
        rows[i] = alone(&wires[i], mirror);
    }
    for (uint32_t i = 0U; i < count; ++i) {
        for (uint32_t k = i + 1U; k < count; ++k) {
            const CpLoopWire image = image_of(&wires[k]);
            const double product = wires[i].radius * wires[k].radius;
            const double energy = between(&wires[i], &wires[k], soft_of(&wires[i], &wires[k]))
                - (mirror ? between(&wires[i], &image, product) : 0.0);
            rows[i] += energy;
            rows[k] += energy;
        }
        sum += rows[i];
    }
    return sum;
}

/* ---- Traces above a plane --------------------------------------------------------------- */

/* The formula of Hammerstad and Jensen for a trace in air. Its error is below 0.2 % for a
 * thin trace. The thickness makes the trace wider: this is the formula of Wheeler. */
double cp_loop_strip(const CpLoopStrip *strip)
{
    const double ratio = strip->thickness / strip->height;
    double width = strip->width;
    if (strip->thickness > 0.0) {
        const double side = 1.0 / (PI * (strip->width / strip->thickness + 1.1));
        width += strip->thickness / PI
            * (1.0 + log(4.0 / sqrt(ratio * ratio + side * side)));
    }
    const double wide = width / strip->height;
    const double edge = 6.0 + (2.0 * PI - 6.0) * exp(-pow(30.666 / wide, 0.7528));
    return FREE_SPACE / (2.0 * PI) * log(edge / wide + sqrt(1.0 + 4.0 / (wide * wide)));
}

/* Without the slot, the image of a line current is below the plane at two times the height. The
 * field above a plane with a slot is also known exactly: a map of the plane on a circle shows
 * the distance to an image with the same field. Here x is the distance from the line to the
 * middle of the slot, half is half of its width, and edges is the product of the distances
 * from the line to the two edges. */
double cp_loop_slot(const CpLoopSlot *slot)
{
    const double half = (slot->right - slot->left) / 2.0;
    const double x = (slot->right + slot->left) / 2.0;
    const double up = slot->height * slot->height;
    if (half <= 0.0) {
        return 0.0;
    }
    const double middle = x * x + up;
    const double turn = half * half - 2.0 * (x * x - up);
    const double edges = sqrt(fmax(0.0, middle * middle + half * half * turn));
    const double more = edges * (1.0 + turn / (edges + middle)) / (2.0 * up);
    return more > 1.0 ? UNIT / 2.0 * log(more) : 0.0;
}

/* A strip of copper has a similar map on a circle. It depends only on the distances from the line
 * to the two edges of the strip. */
double cp_loop_neck(const CpLoopSlot *neck)
{
    const double width = neck->right - neck->left;
    const double one = hypot(neck->left, neck->height);
    const double two = hypot(neck->right, neck->height);
    if (width <= 0.0) {
        return INFINITY;
    }
    const double part = width * neck->height;
    const double more = ((one + two) * (one + two) - width * width) * one * two / (part * part);
    return more > 1.0 ? UNIT / 2.0 * log(more) : 0.0;
}

/* ---- The smallest inductance --------------------------------------------------------------- */

/* The field between a trace and each other conductor is larger than zero, and the energies in
 * separate parts of the space add up. 1 / (inductance for each mm) is a capacitance of the
 * same shape in other units, and that of a trace to two conductors together is not larger
 * than the sum of the two capacitances. */

/* The field in a tube around the trace, up to the nearest other copper. A flat trace has the
 * field of a wire with a quarter of its width. */
static double in_tube(const CpLoopSpace *space)
{
    const double wall = fmin(space->left, space->right) + space->width / 2.0;
    const double ratio = 4.0 * fmin(wall, space->reach) / (space->width + space->thickness);
    return ratio > 1.0 ? UNIT * log(ratio) : 0.0;
}

/* The effect of copper at a distance beside a trace above a plane. For a wall of copper from
 * the plane up, the images give UNIT / 2 * log(1 + (height / distance)^2). Copper only on the
 * layer of the trace has less than 0.7 of this effect: a comparison with a calculation of the
 * field for 400 traces shows it. */
static double beside_wall(double height, double distance, double part)
{
    const double ratio = height / distance;
    return distance > 0.0 ? part * UNIT / 2.0 * log(1.0 + ratio * ratio) : INFINITY;
}

double cp_loop_least(const CpLoopSpace *space)
{
    const double tube = in_tube(space);
    const double heights[2] = {space->below, space->above};
    double inverse = 0.0;
    double height = INFINITY;
    for (int i = 0; i < 2; ++i) {
        if (heights[i] > 0.0) {
            const CpLoopStrip strip = {space->width, space->thickness, heights[i]};
            inverse += 1.0 / cp_loop_strip(&strip);
            height = fmin(height, heights[i]);
        }
    }
    if (inverse <= 0.0) {
        return tube;
    }
    const double open = 1.0 / inverse
        - beside_wall(height, space->left, 0.7) - beside_wall(height, space->right, 0.7)
        - 2.0 * beside_wall(height, space->reach - space->width / 2.0, 1.0);
    const double closed = tube > 0.0 ? 1.0 / (inverse + 1.0 / tube) : 0.0;
    return fmax(open, closed);
}
