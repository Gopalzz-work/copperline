#ifndef COPPERLINE_CALC_COPPER_H
#define COPPERLINE_CALC_COPPER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "calc.h"
#include "calc_copper_sheet.h"

/* Direct current in the copper of one net: the voltage drop, the power, and the
 * place with the highest current density. Values are in the units of calc.h. */

/* An input with its tolerance. Without given, the results that need it are NOT
 * CHECKED, and they name the input. */
typedef struct {
    bool given;
    double low;
    double high;
} CpCopperRange;

/* Resistivity of annealed copper at 20 degC, by the definition of IEC 60028.
 * Plated copper can be higher. */
#define CP_COPPER_RESISTIVITY 1.7241e-8

/* The room for the losses when they heat the board. Each place then has at most
 * 0.4 % of the power, or it is one square of the solution with less than 0.2 % more. */
enum { CP_COPPER_MIN_LOSSES = 1024 };

/* One copper layer. */
typedef struct {
    CpCopperRange thickness;
    CpCopperRange distance; /* To the middle of the next layer. A hole through
                               the two layers needs it. */
} CpCopperSheet;

/* A pad of a terminal, or a plated hole. All of its area has one potential. */
typedef struct {
    CpCopperShape area; /* For a hole: a disc with the diameter of the drill. */
    uint8_t top;
    uint8_t bottom;
    uint32_t terminal; /* Or CP_SHEET_NO_TERMINAL for a via. A terminal joins its
                          layers fully: the pin and the solder are not in the
                          model. */
    CpCopperRange plating; /* Thickness, on the inside of the drilled wall. */
} CpCopperContact;

typedef struct {
    bool given;
    double current;  /* Out of the copper into the part. Negative at a source. */
    bool reference;  /* The voltage drops are from here. Its current is minus the
                        sum of the others. If it is given, it must agree. */
} CpCopperTerminal;

typedef struct {
    CpCopperDrawing drawing; /* Only the copper of this net. */
    const CpCopperSheet *sheets;
    uint32_t sheet_count;
    const CpCopperContact *contacts;
    uint32_t contact_count;
    const CpCopperTerminal *terminals;
    uint32_t terminal_count;
    CpCopperRange resistivity; /* At 20 degC. */
    CpCopperRange temperature; /* Of the copper, in degC. */
    bool heats; /* For cp_heat_joule: the temperature is an estimate and not an
                   input, so the drops and the power are estimates too. There must
                   be room for the losses. */
    CpCopperRange edge; /* Distance between the drawn and the real edge. Only the
                           high value has an effect, in both directions. At most
                           1 mm. */
    int32_t window_nm;   /* The density is the mean in a square of this size, with
                            the current as the weight. Use at most 0.8 of the
                            length of the shortest neck, and at most the distance
                            between tracks. */
    double target;       /* Range of the power to stop at, or 0 for 2 %. */
    uint32_t max_cells;  /* 0 for the largest number. */
    CpSheetPatch *losses; /* Receives the places of the power, or NULL. Their sum
                             is always the power. With little room, the places
                             are not accurate. */
    uint32_t loss_capacity;
} CpCopperNet;

typedef struct {
    CpCalcResult drop[CP_SHEET_MAX_TERMINALS]; /* From the reference, in V. */
    CpCalcResult power;
    CpCalcResult density; /* The highest one in the layers. */
    CpCopperRange density_guide; /* If density is NOT_CONVERGED: the values of the two
                                    solutions. They can only guide. The real density can be
                                    higher or lower. */
    CpBoardPoint density_at;
    uint32_t density_layer;
    CpCalcResult hole_density; /* The highest one in the plating of a hole. */
    CpCalcResult hole_current; /* The current in the same hole. */
    uint32_t hole;             /* The contact, or CP_SHEET_NO_TERMINAL. */
    uint32_t open_terminal; /* It has no copper path to the reference, or
                               CP_SHEET_NO_TERMINAL. */
    CpSheetResult sheet;
} CpCopperAnswer;

/* A straight piece of copper with the same current everywhere. */
typedef struct {
    CpCopperRange length;
    CpCopperRange width;
    CpCopperRange thickness;
    CpCopperRange resistivity; /* At 20 degC. */
    CpCopperRange temperature;
} CpCopperTrace;

/* Refuse the result if the input is missing or not usable. Then compare both of
 * its ends with a limit of the model. */
bool cp_copper_take(CpCalcResult *result, size_t limit, const CpCopperRange *input);
/* The same without a limit of the model. */
bool cp_copper_have(CpCalcResult *result, const CpCopperRange *input, const char *name);
/* The edge tolerance: refuse the result if it is missing or negative. */
bool cp_copper_have_edge(CpCalcResult *result, const CpCopperRange *edge);
/* The target for the range of the power: refuse the result if it is negative or
 * not a number. */
bool cp_copper_have_target(CpCalcResult *result, double target);
int32_t cp_copper_edge_nm(const CpCopperRange *edge);
/* The area of the plating of a drilled hole, in m2. */
double cp_copper_plating_area(double drill, double plating);

/* Start all results of an answer. They have no reason and no value yet. */
void cp_copper_start(const CpCopperNet *net, CpCopperAnswer *answer);
void cp_copper_trace(CpCalcResult *result, const CpCopperTrace *trace);
void cp_copper_solve(CpSheetWork *work, const CpCopperNet *net, CpCopperAnswer *answer);

#endif
