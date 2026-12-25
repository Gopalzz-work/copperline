#include "test_calc_copper_drawing.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

const double test_pi = 3.14159265358979323846;

CpSheetWork work;
Drawing drawing;
int failures = 0;

void check(bool ok, const char *label)
{
    if (!ok) {
        failures++;
        printf("FAIL %s\n", label);
    }
}

CpCopperRange range(double low, double high) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpCopperRange made = {true, low, high};
    return made;
}

CpCopperRange exactly(double value)
{
    return range(value, value);
}

bool contains(const CpCalcResult *result, double value)
{
    return (bool)(result->state == CP_CALC_CALCULATED && result->low <= value
                  && value <= result->high);
}

bool refused(const CpCalcResult *result, CpCalcReason reason)
{
    return (bool)(result->state == CP_CALC_NOT_CHECKED && result->reason == reason
                  && !result->has_value);
}

CpBoardPoint place(double x, double y) // NOLINT(bugprone-easily-swappable-parameters)
{
    const double c = cos(drawing.turn);
    const double s = sin(drawing.turn);
    const CpBoardPoint point = {(int32_t)lround((x * c - y * s) * 1e6),
                                (int32_t)lround((x * s + y * c) * 1e6)};
    return point;
}

void add_point(double x, double y) // NOLINT(bugprone-easily-swappable-parameters)
{
    drawing.points[drawing.point_count] = place(x, y);
    drawing.point_count++;
}

CpCopperShape polygon(uint8_t layer, const double (*points)[2], uint32_t count) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpCopperShape shape = {CP_COPPER_POLYGON, layer, {0, 0}, {0, 0}, 0,
                                 drawing.point_count, count};
    for (uint32_t i = 0U; i < count; ++i) {
        add_point(points[i][0], points[i][1]);
    }
    return shape;
}

CpCopperShape box(uint8_t layer, double left, double low, double right, double high) // NOLINT(bugprone-easily-swappable-parameters)
{
    const double points[4][2] = {{left, low}, {right, low}, {right, high}, {left, high}};
    return polygon(layer, points, 4U);
}

CpCopperShape disc(uint8_t layer, double x, double y, double diameter) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpBoardPoint middle = place(x, y);
    const CpCopperShape shape = {CP_COPPER_DISC, layer, middle, middle,
                                 (int32_t)lround(diameter * 1e6), 0U, 0U};
    return shape;
}

void add_shape(CpCopperShape shape)
{
    drawing.shapes[drawing.shape_count] = shape;
    drawing.shape_count++;
}

void add_pad(CpCopperShape area, uint8_t layer, uint32_t terminal) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpCopperContact contact = {area, layer, layer, terminal, {false, 0.0, 0.0}};
    drawing.contacts[drawing.contact_count] = contact;
    drawing.contact_count++;
}

void add_hole(double x, double y, double drill, uint8_t bottom, CpCopperRange plating) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpCopperContact contact = {disc(0U, x, y, drill), 0U, bottom, CP_SHEET_NO_TERMINAL,
                                     plating};
    drawing.contacts[drawing.contact_count] = contact;
    drawing.contact_count++;
}

/* The first terminal is the reference. */
void add_terminal(double current)
{
    const bool reference = (bool)(drawing.terminal_count == 0U);
    const CpCopperTerminal terminal = {!reference, current, reference};
    drawing.terminals[drawing.terminal_count] = terminal;
    drawing.terminal_count++;
}

void clear_drawing(double turn)
{
    drawing.shape_count = 0U;
    drawing.point_count = 0U;
    drawing.contact_count = 0U;
    drawing.terminal_count = 0U;
    drawing.turn = turn;
}

/* Copper with a sheet resistance of 1 mohm: 20 degC and 17.241 um. */
CpCopperNet make_net(uint32_t layers, double target)
{
    CpCopperNet net = {0};
    for (uint32_t i = 0U; i < layers; ++i) {
        drawing.sheets[i].thickness = exactly(17.241e-6);
        drawing.sheets[i].distance = exactly(1.5e-3);
    }
    net.drawing.shapes = drawing.shapes;
    net.drawing.shape_count = drawing.shape_count;
    net.drawing.points = drawing.points;
    net.drawing.point_count = drawing.point_count;
    net.sheets = drawing.sheets;
    net.sheet_count = layers;
    net.contacts = drawing.contacts;
    net.contact_count = drawing.contact_count;
    net.terminals = drawing.terminals;
    net.terminal_count = drawing.terminal_count;
    net.resistivity = exactly(CP_COPPER_RESISTIVITY);
    net.temperature = exactly(20.0);
    net.edge = exactly(0.0);
    net.window_nm = 100000;
    net.target = target;
    return net;
}

uint32_t read_number(const char *text)
{
    char *end = NULL;
    errno = 0;
    const unsigned long value = strtoul(text, &end, 10);
    return errno == 0 && end != text && *end == '\0' && value <= 1000000000UL ? (uint32_t)value
                                                                              : 0U;
}
