#ifndef COPPERLINE_CALC_HEAT_H
#define COPPERLINE_CALC_HEAT_H

#include <stdbool.h>
#include <stdint.h>
#include "calc.h"
#include "calc_copper.h"

/* The temperature of a board in a constant state. Values are in the units of
 * calc.h: temperatures in degC, power in W. */

/* Heat through a straight piece with the same section everywhere. */
typedef struct {
    CpCopperRange length; /* In the direction of the heat. */
    CpCopperRange area;
    CpCopperRange conductivity;
} CpHeatSlab;

/* Heat from a surface with the same temperature everywhere to the air. */
typedef struct {
    CpCopperRange area;
    CpCopperRange coefficient;
} CpHeatFace;

typedef enum {
    CP_HEAT_SIDE_VERTICAL = 0,
    CP_HEAT_SIDE_UP = 1,  /* Horizontal, with the air above it. */
    CP_HEAT_SIDE_DOWN = 2 /* Horizontal, with the air below it. */
} CpHeatSide;

/* A warm surface in still air. */
typedef struct {
    CpHeatSide side;
    CpCopperRange size; /* The height of a vertical surface. For the others, the
                           area divided by the length of the edge. */
    CpCopperRange surface; /* Temperature. */
    CpCopperRange ambient; /* Of the air and of the walls around it. */
    CpCopperRange emissivity; /* 0 to 1. About 0.9 for solder mask, and less
                                 than 0.1 for bare copper. */
} CpHeatAir;

typedef struct {
    CpCopperRange thickness;  /* Of the copper. */
    CpCopperRange insulation; /* Board material to the next copper layer. */
} CpHeatSheet;

typedef struct {
    /* All copper of the board, and its outline on CP_COPPER_BOARD_LAYER. */
    CpCopperDrawing drawing;
    const CpHeatSheet *sheets; /* 2 or more. A side without copper is a sheet
                                  without shapes. */
    uint32_t sheet_count;
    /* The solder area of each part, with the number of its source as terminal,
     * and the plated holes. */
    const CpCopperContact *contacts;
    uint32_t contact_count;
    const CpCopperRange *sources; /* The heat of each part into the board. */
    uint32_t source_count;
    const CpSheetPatch *losses; /* The heat of the current, or NULL. With it, the
                                   temperatures are estimates. */
    uint32_t loss_count;
    CpCopperRange loss_scale; /* The real heat divided by losses. */
    CpCopperRange copper;  /* Conductivity. */
    CpCopperRange along;   /* Conductivity of the board material in its plane, */
    CpCopperRange through; /* and through it. */
    CpCopperRange top;    /* Coefficient from each side to the air. */
    CpCopperRange bottom;
    CpCopperRange ambient;
    CpCopperRange edge;   /* As in CpCopperNet. */
    double target;        /* As in CpCopperNet. */
    uint32_t max_cells;
} CpHeatBoard;

typedef struct {
    CpCalcResult source[CP_SHEET_MAX_TERMINALS]; /* Of each solder area. */
    CpCalcResult peak; /* The highest temperature in the board. */
    CpBoardPoint peak_at;
    uint32_t peak_layer;
    CpSheetResult sheet; /* The potentials are the rise above the ambient. */
} CpHeatAnswer;

/* The current and the heat that it makes. */
typedef struct {
    CpCopperAnswer copper;
    CpHeatAnswer heat;
    uint32_t rounds;
} CpHeatJoule;

void cp_heat_slab(CpCalcResult *result, const CpHeatSlab *slab);
void cp_heat_face(CpCalcResult *result, const CpHeatFace *face);
/* The coefficient of a surface, with its radiation. */
void cp_heat_still_air(CpCalcResult *result, const CpHeatAir *air);
void cp_heat_solve(CpSheetWork *work, const CpHeatBoard *board, CpHeatAnswer *answer);
/* Solve both until the temperature of the copper and its resistance agree. The
 * copper of the net is taken between the ambient and the highest temperature of
 * the board. net needs room for CP_COPPER_MIN_LOSSES or more losses. Its temperature
 * is not used. A loss has the number of its layer. So both need the same number of
 * copper layers, also if the net has no copper on some of them. The board must not have
 * losses, because they are those of the net. All results are estimates. If one of the
 * two parts has no result, the other has none. */
void cp_heat_joule(CpSheetWork *work, const CpCopperNet *net, const CpHeatBoard *board,
                   CpHeatJoule *answer);

#endif
