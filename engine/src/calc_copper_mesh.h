#ifndef COPPERLINE_CALC_COPPER_MESH_H
#define COPPERLINE_CALC_COPPER_MESH_H

#include <stdbool.h>
#include <stdint.h>
#include "calc_copper_sheet.h"

/* The triangles of the squares and the two networks on them. Each square is
 * divided from its middle, so all triangles have a right angle and two equal
 * short sides. For one with sheet conductance s:
 *
 * - CP_SHEET_BEST has a node at each corner. A short side is a conductance of
 *   s / 2 between its ends.
 * - CP_SHEET_WORST has a node in the middle of the long side. The way to the
 *   middle of a short side is a resistance of 1 / (2 s). */

/* A slot is a possible place of a node. This slot has no node. */
#define CP_MESH_NO_NODE (UINT32_MAX - 1U)

enum { CP_MESH_TRIANGLES = 8 };

typedef struct {
    uint32_t corner[3]; /* Best slots: the right angle, then the other two. */
    uint32_t node;      /* The worst slot. */
    /* For the short side to corner 1, then to corner 2: the worst slot and the
     * cell on the other side, and whether it is a short side there too. */
    uint32_t across[2];
    uint32_t across_cell[2];
    bool shared[2];
} CpMeshTriangle;

/* Return the number of triangles: 4, and one more for each divided side. */
uint32_t cp_mesh_triangles(const CpTree *tree, uint32_t cell,
                           CpMeshTriangle triangles[CP_MESH_TRIANGLES]);
/* The part of the area of the cell in a triangle. */
double cp_mesh_part(const CpMeshTriangle *triangle);
/* The sheet conductance of a cell, or 0 if the network does not have it. */
double cp_mesh_value(const CpSheetWork *work, const CpSheetProblem *problem,
                     uint32_t cell, uint32_t layer, CpSheetKind kind);
/* Join the contacts that touch and number them. Call it before the next two. */
void cp_mesh_join(CpSheetWork *work, const CpSheetProblem *problem, CpSheetKind kind);
/* Find the node of each slot of a layer. Call it for each layer in order. */
void cp_mesh_number(CpSheetWork *work, const CpSheetProblem *problem, uint32_t layer,
                    CpSheetKind kind, uint32_t *slots);
/* Collect the flow of the patches of a layer in work->heat. */
void cp_mesh_heat(CpSheetWork *work, const CpSheetProblem *problem, uint32_t layer,
                  CpSheetKind kind);
/* Make the network and its flows. */
CpSheetStatus cp_mesh_build(CpSheetWork *work, const CpSheetProblem *problem,
                            CpSheetKind kind);
/* The node of a terminal, CP_NET_GROUND, or CP_MESH_NO_NODE. */
uint32_t cp_mesh_terminal(const CpSheetWork *work, const CpSheetProblem *problem,
                          uint32_t terminal, CpSheetKind kind);
/* The potential of a node, also of the ground. */
double cp_mesh_potential(const CpSheetWork *work, CpSheetKind kind, uint32_t node);

#endif
